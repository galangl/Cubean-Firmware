from cubean_roast_mcp.analysis import summarize


def test_trends():
    rows = [[i, 120+i, 12-i/10, 55 if i < 20 else 45, 80] for i in range(60)]
    out = summarize(rows)
    assert out["ror_windows"] == dict(first_10s=11.55, last_10s=6.55, delta_c_per_min=-5)
    assert out["heat_pct"]["observed_changes"] == 1
    assert out["bt_c"]["end"] == 179
    assert summarize(rows[:15] + rows[20:])["ror_windows"] is None
    assert not summarize(rows[::-1])["available"]
    assert not summarize([])["available"]
    rows[0][1] = None
    rows[-1][2] = float("nan")
    assert summarize(rows)["bt_c"]["start"] is None
    assert summarize(rows)["ror_c_per_min"]["missing"] == 1
