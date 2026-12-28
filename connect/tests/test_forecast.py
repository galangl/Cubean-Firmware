import asyncio
import sqlite3
import threading
import json
from cubean_roast_mcp.forecast import live, evaluate, predict
from cubean_roast_mcp.server import create_server

rows = [[i, 100+i/5, 12, 60, 45] for i in range(1,418)]
state = dict(session=3, fresh=True, running=True, elapsed=417)


def test_live():
    result = live(state, 3, rows)
    assert result["as_of_s"] == 417
    for p,h in zip(result["points"], [15,30,45,60], strict=True):
        assert p == dict(ahead_s=h, bt_c=round(183.4+h/5,2), ror_c_per_min=12)
    for field,value in dict(session=4, fresh=False, running=False, fault=True,
                            elapsed=420, more=True, updating=True).items():
        assert not live({**state,field:value},3,rows)["available"]
    assert not predict(rows[:119])
    assert not predict(rows[:-2]+rows[-1:])
    for bad in [None,float('nan'),float('inf')]:
        assert not predict(rows[:-1]+[[417,183,bad]])


def test_causal_scores():
    scores = evaluate(rows)
    assert [s["windows"] for s in scores] == [57,54,51,48]
    assert all(s["bt_mae_c"] == s["ror_mae_c_per_min"] == 0 for s in scores)
    w = [[i, 135, 20-.1*(i-120)] for i in range(80,121)]
    pts = predict(w)
    assert 17 < pts[-1][2] < 18 and 152 < pts[-1][1] < 155
    assert all(p[1] < q[1] and p[2] > q[2] for p,q in zip(pts,pts[1:]))


def test_mcp(tmp_path):
    path = tmp_path/"roasts.db"
    with sqlite3.connect(path) as db:
        db.executescript("""CREATE TABLE roasts(id,status,observations,created);
        CREATE TABLE samples(roast,sec,row);
        INSERT INTO roasts VALUES('a','complete','[]',1);
        INSERT INTO roasts VALUES('b','recording','[]',2);""")
        db.executemany("INSERT INTO samples VALUES('a',?,?)",[(r[0],json.dumps(r)) for r in rows])
    class Store:
        lock = threading.Lock()
        def db(self):
            return sqlite3.connect(path.as_uri()+"?mode=ro",uri=True)
    class Device:
        async def forecast(self):
            return {"ok": True, "forecast": live(state,3,rows)}
    async def check():
        server = create_server(Device(), store=Store())
        a = await server.call_tool("get_live_forecast", {})
        assert a.structuredContent["forecast"]["available"]
        b = await server.call_tool("backtest_forecasts", {})
        assert b.structuredContent["roasts"] == [{"id":"a","scores":evaluate(rows)}]
    asyncio.run(check())


def test_windows_panel():
    import sys
    if sys.platform != "win32":
        import pytest
        pytest.skip("Windows desktop")
    import tkinter as tk
    from cubean_connect.desktop import Desktop
    root = tk.Tk()
    try:
        view = Desktop(root, demo=True)
        view.open_forecast()
        view.show_forecast({"ok": True, "forecast": live(state,3,rows)})
        root.update_idletasks()
        assert all(f"+{h} s" in view.forecast_text.get() for h in [15,30,45,60])
        root.after_cancel(view.forecast_timer)
        view.expire_forecast()
        assert "expired" in view.forecast_text.get()
        view.show_forecast({"ok": True, "forecast": live(dict(state, running=False),3,rows)})
        assert "No active roast" in view.forecast_text.get()
    finally:
        root.destroy()
