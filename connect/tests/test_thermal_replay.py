import asyncio
import json
import sqlite3
import threading
from cubean_roast_mcp.thermal_replay import replay, archived
from cubean_roast_mcp.server import create_server


def samples(offset=0):
    return [[t, 95+offset+t*.2, 12, 70 if t < 250 else 45, 50] for t in range(418)]


trace = {"detail":{"calibrationState":"failed"},
         "samples":[[t, 20 if t < 19 else 21, 0 if t < 10 else 30, 30, 2] for t in range(30)]}


def test_single():
    out = replay([("target",samples())], [trace])
    assert out["timing"]["lag_s"] == 9 and not out["timing"]["verified_calibration"]
    assert (out["training_windows"],out["test_windows"],out["test_start_s"]) == (36,18,320)
    assert out["mae_c"] < .001 and out["fixed_inputs"] == ["fan"]
    assert not replay([("bad",samples()[::2])], [])["available"]
    assert not replay([], [])["available"]
    assert replay([("target",samples())], [])["timing"]["lag_s"] == 10


def test_archive(tmp_path):
    path = tmp_path/"test.sqlite"
    class Store:
        lock = threading.Lock()
        def db(self):
            return sqlite3.connect(path.as_uri()+"?mode=ro", uri=True)
    with sqlite3.connect(path) as db:
        db.executescript("""CREATE TABLE roasts(id,controller,context,observations,status,created);
            CREATE TABLE samples(roast,sec,row);
            CREATE TABLE calibrations(controller,body,created);""")
        db.execute("INSERT INTO calibrations VALUES(?,?,1)", ("machine",json.dumps(trace)))
        for i, weight in enumerate([180,200,180]):
            ctx = dict(batch=dict(weight=weight,beans="test"),decoder="d",firmware="f")
            db.execute("INSERT INTO roasts VALUES(?,?,?,?,'complete',?)",
                       (str(i)*24,"machine",json.dumps(ctx),"[]",i))
            db.executemany("INSERT INTO samples VALUES(?,?,?)",[(str(i)*24,r[0],json.dumps(r)) for r in samples(i)])
    result = archived(Store())
    assert result["training_roasts"] == ["0"*24] and result["target"] == "2"*24
    assert result["timing"]["lag_s"] == 9
    assert archived(Store(),"0"*24)["validation"].startswith("single")
    async def check():
        server = create_server(object(), store=Store())
        out = await server.call_tool("thermal_replay", {})
        assert out.structuredContent == result
    asyncio.run(check())
