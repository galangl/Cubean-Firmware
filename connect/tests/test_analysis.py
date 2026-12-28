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


def test_read_only_mcp_paths():
    import asyncio
    from cubean_roast_mcp.server import create_server

    rows = [[i, 120+i, 6, 50, 80] for i in range(80)]
    calls = []

    class Graph:
        async def recent_data(self, samples):
            calls.append(samples)
            return {"ok": True, "session": 3, "samples": rows[-samples:]}

    class Archive:
        def roast(self, rid, include):
            assert rid == "a"*24 and include
            return {"samples": rows, "status": "incomplete"}

    async def check():
        server = create_server(Graph(), store=Archive())
        async def call(name, **params):
            result = await server.call_tool(name, params)
            assert not result.isError
            return result.structuredContent

        saved = await call("analyze_roast", roast_id="a"*24)
        assert saved["summary"]["samples"] == 80 and saved["status"] == "incomplete"
        assert calls == []
        recent = await call("analyze_roast", samples=30)
        packet = await call("get_recent_roast_data", samples=30)
        assert packet["samples"] == rows[-30:]
        assert recent["summary"] == packet["window_analysis"]
        assert recent["summary"]["start_s"] == 50 and calls == [30, 30]

    asyncio.run(check())
