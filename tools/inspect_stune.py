#!/usr/bin/env python3
"""Inspect an exported Cubean calibration JSON offline. No fitting or device access."""
import argparse
import json
import math
from pathlib import Path

TREND_LIMIT = 0.15  # C/min, sTune5 only
COLUMNS = ["sec", "bt", "heat", "fan", "phase", "drum"]


def number(value, field, lo=-1e6, hi=1e6):
    if type(value) not in (float, int) or not lo <= value <= hi:
        raise ValueError(f"Missing or invalid {field}")
    return value


def read_rows(data, details):
    rows = data.get("samples")
    if data.get("columns") != COLUMNS or not isinstance(rows, list) or len(rows) > 4801:
        raise ValueError("Expected a schema 2 calibration sample table")
    if details.get("calibrationSamples", len(rows)) != len(rows):
        raise ValueError("Sample count disagrees with calibrationSamples")
    result = []
    for i, row in enumerate(rows):
        if not isinstance(row, list) or len(row) != 6:
            raise ValueError(f"Malformed sample {i}")
        t, bt, heat, fan, phase, drum = (number(v, f"sample {i} {k}") for k, v in zip(COLUMNS, row))
        ms = round(t * 1000)
        if not 0 <= ms <= 4800000 or (result and ms // 1000 <= result[-1][0] // 1000):
            raise ValueError(f"Out-of-order or duplicate timestamp at sample {i}")
        if not (0 <= heat <= 100 and 0 <= fan <= 100 and phase in (1, 2, 3, 4, 5, 6, 10)
                and drum in (0, 1, 2)):
            raise ValueError(f"Invalid controls or phase at sample {i}")
        result.append((ms, bt, heat, fan, phase, drum))
    return result


def baseline_trend(rows, seconds):
    # Mirror stableBaseline's backwards scan. A skipped bucket resets the window.
    window = []
    for ms, bt, _, _, phase, _ in reversed(rows):
        if phase != 1:
            continue
        if window and ms // 1000 + 1 != window[-1][0] // 1000:
            break
        window.append((ms, bt))
        if window[0][0] - ms >= seconds * 1000:
            mean = sum(t for t, _ in window) / len(window)
            xy = sum((t - mean) * y for t, y in window)
            return 60000 * xy / sum((t - mean)**2 for t, _ in window)
    return None


def tail_report(rows, d, pulse):
    # Only the training fit predicted the withheld data. Never use details.model.
    fields = ("heaterStartMs", "heaterOffMs", "heldOffFromMs", "baselineC",
              "trainGain", "trainTau", "trainDelay")
    if not pulse or d.get("evaluated") is not True or any(d.get(k) is None for k in fields):
        return "Held-out replay unavailable. No evaluated training fit or pulse."
    on, off, cut, base, gain, tau, delay = [number(d[k], k, -1e7, 1e7) for k in fields]
    if not 0 <= on < off <= cut or tau <= 0 or delay < 0:
        raise ValueError("Invalid training fit or command timestamps")
    errors = []
    duration = (off - on) / 1000
    for ms, bt, heat, _, phase, _ in rows:
        if phase != 10 or ms < cut:
            continue
        if heat:
            raise ValueError("Nonzero heat in withheld heater-off samples")
        elapsed = max(0, (ms - on) / 1000 - delay)
        rise = -math.expm1(-min(elapsed, duration) / tau)
        predicted = base + gain * pulse * rise * math.exp(-max(0, elapsed - duration) / tau)
        errors.append(predicted - bt)
    if not errors:
        return "Held-out replay unavailable. No withheld phase-10 samples."
    bias = sum(errors) / len(errors)
    rmse = math.sqrt(sum(e * e for e in errors) / len(errors))
    direction = "near zero" if abs(bias) < 0.00005 else ("too warm" if bias > 0 else "too cool")
    line = f"Held-out off ({len(errors)} samples) RMSE {rmse:.4f} C"
    if d.get("rmseLimit") is not None:
        line += f", firmware limit {number(d['rmseLimit'], 'rmseLimit', 0):.4f} C"
    if d.get("heldOffRmse") is not None:
        line += f", firmware RMSE {number(d['heldOffRmse'], 'heldOffRmse', 0):.4f} C"
    return f"{line}\nMean prediction minus measured BT {bias:+.4f} C ({direction})."


def inspect(data):
    if not isinstance(data, dict) or data.get("schema") != 2:
        raise ValueError("Expected Cubean calibration schema 2")
    details = data.get("details")
    run = data.get("runId")
    if (not isinstance(details, dict) or type(run) is not int or not 0 < run <= 0xffffffff
            or type(details.get("runId")) is not int or run != details["runId"]):
        raise ValueError("Missing calibration details or conflicting run IDs")
    plan, d = details.get("calibrationPlan"), details.get("identification")
    if not isinstance(plan, dict) or not isinstance(d, dict):
        raise ValueError("Missing calibrationPlan or identification")
    rows = read_rows(data, details)
    reviewed = number(plan.get("heat"), "heat", 5, 80)
    pulse = number(d.get("pulsePercent"), "pulsePercent", 0, 80)
    steps = sorted({r[2] for r in rows if r[4] == 2})
    if not pulse and not steps:
        comparison = "no pulse"
    elif pulse == reviewed and steps == [pulse]:
        comparison = "match"
    else:
        comparison = "check discrepancy or missing rows"
    commands = ", ".join(f"{h:g}%" for h in steps) or "none"
    lines = [f"Reviewed heat {reviewed:g}%, commanded pulse {pulse:g}%, "
             f"heat-step samples {commands} ({comparison})."]
    trend = baseline_trend(rows, number(plan.get("baselineSeconds"), "baselineSeconds", 30, 120))
    if trend is None:
        lines.append("No complete consecutive baseline window.")
    else:
        line = f"Baseline trend {trend:+.4f} C/min"
        if plan.get("stune") is True:
            result = "outside" if abs(trend) > TREND_LIMIT else "within"
            line += f" ({result} sTune5 +/-{TREND_LIMIT} C/min trend limit)"
        lines.append(line)
    lines.append(tail_report(rows, d, pulse))
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("export", type=Path)
    args = parser.parse_args()
    try:
        print(inspect(json.loads(args.export.read_text(encoding="utf-8-sig"))))
    except (ValueError, OSError, RecursionError, OverflowError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
