"""Read-only retrospective thermal identification. No actuator or profile APIs."""
import json
from math import isfinite
from statistics import fmean


def numeric(x):
    return type(x) in (int, float) and abs(x) < 1e7 and isfinite(x)


def response(trace):
    """First sustained +1 C after an isolated empty-drum step, not plant dead time."""
    rows = trace.get("samples", [])
    for i in range(10, len(rows)-2):
        base, step = rows[i-10:i], rows[i]
        if any(r[2] != 0 for r in base) or step[2] < 10:
            continue
        if max(r[1] for r in base)-min(r[1] for r in base) > 0.6:
            continue
        for j in range(i+1, min(i+121, len(rows)-1)):
            r = rows[j]
            if (not 0 < r[0]-rows[j-1][0] <= 3 or r[2:4] != step[2:4]
                    or r[3] != base[-1][3] or r[0]-step[0] > 60):
                break
            if min(r[1], rows[j+1][1]) >= step[1]+1:
                return max(1, round(r[0]-step[0]))
    return None


def timing(traces):
    for trace in traces:
        try:
            detail = trace.get("detail", trace.get("details", {}))
            verified = (detail.get("calibrationState") == "complete"
                        and detail.get("model", {}).get("verified") is True)
            lag = response(trace)
            if lag:
                return {"lag_s": lag, "source": "empty drum +1 C proxy",
                        "verified_calibration": verified,
                        "state": detail.get("calibrationState", "unknown")}
        except (KeyError, ValueError, TypeError, IndexError, AttributeError, OverflowError):
            continue
    return {"lag_s": 10, "source": "default, no usable step", "verified_calibration": False}


def windows(rows, lag):
    data = {}
    last = -1
    for r in rows:
        if len(r) < 5 or not numeric(r[0]) or r[0] <= last or int(r[0]) != r[0]:
            return []
        last = r[0]
        if (all(numeric(r[k]) for k in (1, 3, 4)) and 0 < r[1] < 300
                and 0 <= r[3] <= 100 and 0 <= r[4] <= 100):
            data[int(last)] = r
    result = []
    for t in range(120, int(min(last, 3600))-9, 5):
        if not all(k in data for k in range(t-max(10,lag), t+11)):
            continue
        bt = data[t][1]
        rise = bt-data[t-10][1]
        heat, fan = data[t-lag][3:5]
        # Fit the correction to a constant-slope ten-second extrapolation.
        x = [1., (bt-150)/50, rise/5, (heat-50)/25, (fan-50)/25]
        result.append((t, x, data[t+10][1]-bt-rise))
    return result


def ridge(train):
    # Small regularized normal system, intercept unpenalized.
    a = [[sum(x[i]*x[j] for _, x, _ in train) + (1 if i == j and i else 0)
          for j in range(5)] + [sum(x[i]*y for _, x, y in train)] for i in range(5)]
    for i in range(5):
        pivot = a[i][i]
        a[i] = [z/pivot for z in a[i]]
        for j in range(5):
            if i != j:
                a[j] = [v-a[j][i]*u for v, u in zip(a[j], a[i])]
    return [row[-1] for row in a]


def replay(batches, traces):
    """Newest first. Keep the latest batch separate or purge overlapping time windows."""
    proxy = timing(traces)
    lag = proxy["lag_s"]
    runs = [(key, windows(rows, lag)) for key, rows in batches]
    report = {"timing": proxy, "available": False, "scope": "Offline 10 s replay from 120 s onward only",
              "limitations": "Conditional associations only. No PID, control changes or live forecasts."}
    if not runs or len(runs[0][1]) < 20:
        return dict(report, reason="Need a complete target with at least 20 usable windows")
    key, test = runs[0]
    prior = [(k, w) for k, w in runs[1:] if len(w) >= 20]
    if prior:
        train = [r for _, w in prior for r in w]
        mode = "whole roast"
    else:
        cut = test[int(len(test)*.7)][0]
        train = [r for r in test if r[0]+10 < cut-max(10,lag)]
        test = [r for r in test if r[0] >= cut]
        mode = "single roast chronological holdout"
    if len(train) < 12 or len(test) < 6:
        return dict(report, reason="Too few independent training and test windows")
    beta = ridge(train)
    errors = [abs(y-sum(a*b for a,b in zip(x,beta))) for _,x,y in test]
    baseline = fmean(abs(y) for _,_,y in test)
    return dict(report, available=True, target=key, validation=mode,
                training_roasts=[k for k,_ in prior] or [key],
                training_windows=len(train), test_windows=len(test), test_start_s=test[0][0],
                mae_c=round(fmean(errors),4), constant_slope_mae_c=round(baseline,4),
                beats_baseline=fmean(errors)<baseline, worst_error_c=round(max(errors),4),
                correction_c=dict(zip(["offset","bt_above_150_per_50","rise_per_5",
                                       "heat_above_50_per_25","fan_above_50_per_25"],
                                      [round(b,6) for b in beta])),
                fixed_inputs=[name for i,name in [(3,"heat"),(4,"fan")]
                              if len({x[i] for _,x,_ in train}) == 1])


def archived(store, roast_id=None):
    if store is None:
        raise ValueError("Start Connect with persistent recording enabled")
    with store.lock, store.db() as db:
        records = db.execute("SELECT id,controller,context,observations FROM roasts "
                             "WHERE status='complete' ORDER BY created DESC,id DESC LIMIT 100").fetchall()
        batches = []
        for key, controller, context, observations in records:
            if not batches and roast_id and key != roast_id:
                continue
            ctx = json.loads(context)
            batch = ctx.get("batch") or {}
            group = (controller, ctx.get("decoder"), ctx.get("firmware"),
                     batch.get("weight"), batch.get("beans"))
            if not batches:
                target = group
            elif group != target or not all(target) or "unknown" in target:
                continue
            if any(o.get("fault") for o in json.loads(observations)):
                if not batches:
                    raise ValueError("Target has a recorded fault")
                continue
            rows = db.execute("SELECT row FROM samples WHERE roast=? ORDER BY sec LIMIT 3601", (key,))
            batches.append((key, [json.loads(r[0]) for r in rows]))
            if len(batches) == 12:
                break
        if not batches:
            raise ValueError("No matching complete roast among the latest 100")
        traces = [json.loads(r[0]) for r in db.execute(
            "SELECT body FROM calibrations WHERE controller=? ORDER BY created DESC LIMIT 8", (target[0],))]
    traces.sort(key=lambda t: t.get("detail", {}).get("calibrationState") != "complete")
    return replay(batches, traces)
