"""Read-only forecasts and causal replay. No device I/O."""
import json
from math import exp, isfinite
from statistics import fmean

HORIZONS = (15, 30, 45, 60)


def valid(row):
    return (isinstance(row, (list, tuple)) and len(row) >= 3
            and all(type(x) in (int, float) and abs(x) < 1e8 and isfinite(x) for x in row[:3])
            and int(row[0]) == row[0] and 0 < row[1] < 300 and abs(row[2]) <= 100)


def predict(rows):
    """Damp a measured RoR slope exponentially and integrate it for BT."""
    w = rows[-41:]
    if (len(w) < 41 or not all(map(valid, w)) or w[-1][0] < 120
            or any(b[0]-a[0] != 1 for a, b in zip(w, w[1:]))):
        return []
    _, bt, rate = w[-1][:3]
    slope = (fmean(r[2] for r in w[-5:])-fmean(r[2] for r in w[:5]))/36
    slope = min(.2, max(-.2, slope))
    points = []
    for h in HORIZONS:
        u = 35*(1-exp(-h/35))
        points.append((h, bt+(rate*h+slope*35*(h-u))/60, rate+slope*u))
    return points


def live(state, session, rows):
    if not state.get("running"):
        return {"available": False, "reason": "No active roast"}
    if (not state.get("fresh") or state.get("fault") or state.get("updating")
            or state.get("more") or session is None or session != state.get("session")
            or not rows or not valid(rows[-1]) or type(state.get("elapsed")) != int
            or not 0 <= state["elapsed"]-rows[-1][0] <= 2):
        return {"available": False, "reason": "Waiting for a current, fault-free graph"}
    points = predict(rows)
    if not points:
        return {"available": False, "reason": "Requires 2 min elapsed and 41 consecutive one-second readings"}
    return {"available": True, "session": session, "as_of_s": rows[-1][0],
            "method": "Damped RoR trend. Future heat, fan changes and crack events are not modeled.",
            "points": [{"ahead_s": h, "bt_c": round(bt, 2), "ror_c_per_min": round(ror, 2)}
                       for h, bt, ror in points]}


def evaluate(rows):
    errors = {h: [] for h in HORIZONS}
    for i, row in enumerate(rows):
        if not valid(row) or row[0] % 5 or i < 40:
            continue
        t, bt, rate = row[:3]
        for h, b, r in predict(rows[i-40:i+1]):
            future = rows[i+1:i+h+1]
            if len(future) != h or any(not valid(y) or y[0] != t+j
                                        for j,y in enumerate(future, 1)):
                continue
            _, actual, measured = future[-1][:3]
            errors[h].append([abs(b-actual), abs(r-measured),
                              abs(bt+rate*h/60-actual), abs(rate-measured)])
    names = ("bt_mae_c", "ror_mae_c_per_min", "constant_ror_bt_mae_c", "constant_ror_mae_c_per_min")
    return [{"ahead_s": h, "windows": len(e),
             **{k: round(fmean(v), 4) for k,v in zip(names,zip(*e))}}
            for h,e in errors.items()]


def history(store, limit):
    if store is None:
        raise ValueError("Start Connect with persistent recording enabled")
    with store.lock, store.db() as db:
        saved = db.execute("SELECT id, observations FROM roasts WHERE status='complete' "
                           "ORDER BY created DESC, id DESC LIMIT ?", (limit,)).fetchall()
        records = []
        for key, obs in saved:
            if any(o.get("fault") for o in json.loads(obs)):
                records.append((key, None))
                continue
            rows = db.execute("SELECT row FROM samples WHERE roast=? ORDER BY sec LIMIT 3601", (key,))
            records.append((key, [json.loads(r[0]) for r in rows]))
    return {"ok": True, "method": "Overlapping five-second origins from 120 s. MAE vs constant RoR.",
            "roasts": [{"id": key, "scores": evaluate(rows)} if rows is not None else
                       {"id": key, "skipped": "Recorded fault"} for key,rows in records]}
