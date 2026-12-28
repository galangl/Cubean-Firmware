"""Pure summaries of recorded graph rows. No device or database access."""
from math import isfinite
from statistics import fmean


def number(x):
    return type(x) in (float, int) and abs(x) < 1e10 and isfinite(x)


def summarize(rows):
    valid = []
    for row in rows:
        if not isinstance(row, (list, tuple)) or len(row) < 5 or not number(row[0]):
            return {"available": False, "reason": "Invalid graph row"}
        if valid and row[0] <= valid[-1][0]:
            return {"available": False, "reason": "Non-increasing time or session reset"}
        valid.append(row)
    if len(valid) < 2:
        return {"available": False, "reason": "Need two or more samples"}

    start, end = valid[0][0], valid[-1][0]
    gaps = [b[0] - a[0] for a, b in zip(valid, valid[1:])]
    report = dict(available=True, samples=len(valid), start_s=start, end_s=end,
                  duration_s=end-start, largest_gap_s=max(gaps),
                  gaps_over_2s=sum(g > 2 for g in gaps),
                  source_note="Recorded samples only. Means are sample weighted.")
    for i, name in enumerate(("bt_c", "ror_c_per_min", "heat_pct", "fan_pct"), 1):
        values = [r[i] if number(r[i]) and (i < 3 or 0 <= r[i] <= 100)
                  else None for r in valid]
        good = [v for v in values if v is not None]
        stats = dict(start=values[0], end=values[-1], missing=len(valid)-len(good))
        if good:
            stats.update(min=min(good), max=max(good), mean=round(fmean(good), 3))
        if i >= 3:
            stats["observed_changes"] = sum(
                a != b for a, b in zip(values, values[1:])
                if a is not None and b is not None)
        report[name] = stats

    # Compare disjoint ten-second windows only with adequate graph coverage.
    report["ror_windows"] = None
    if end-start >= 20 and max(gaps) <= 2:
        first = [r[2] for r in valid if r[0] < start+10 and number(r[2])]
        last = [r[2] for r in valid if r[0] > end-10 and number(r[2])]
        if min(len(first), len(last)) >= 8:
            report["ror_windows"] = dict(first_10s=round(fmean(first), 3),
                                         last_10s=round(fmean(last), 3),
                                         delta_c_per_min=round(fmean(last)-fmean(first), 3))
    return report
