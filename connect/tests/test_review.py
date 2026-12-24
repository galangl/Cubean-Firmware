import asyncio
import pytest
from aiohttp import web, ClientSession
from cubean_roast_mcp.learning import Store, observe_loop
from cubean_roast_mcp.review import create_review_app
from test_learning import roast

@pytest.mark.asyncio
async def test_review_server_no_physical_actions(tmp_path,bridge,controller):
    store=Store(tmp_path);rid=roast(store)
    runner=web.AppRunner(create_review_app(bridge,store));await runner.setup();site=web.TCPSite(runner,'127.0.0.1',0);await site.start();url='http://127.0.0.1:'+str(site._server.sockets[0].getsockname()[1])
    try:
        async with ClientSession(trust_env=False) as c:
            async with c.get(url+'/review') as r:assert r.status==200 and 'Learn from each roast' in await r.text()
            async with c.get(url+'/data') as r:assert len((await r.json())['roasts'])==1
            async with c.post(url+'/action',json={'action':'feedback','roast':rid,'notes':'test'}) as r:assert r.status==403
            async with c.post(url+'/action',headers={'Origin':url},json={'action':'feedback','roast':rid,'notes':'nice','rating':8}) as r:assert r.status==200
            async with c.get(url+'/data',headers={'Host':'attacker.example'}) as r:assert r.status==403
            async with c.post(url+'/action',headers={'Origin':url},json={'action':'setHeat','value':100}) as r:assert r.status==400
        assert store.roast(rid)['feedback']['rating']==8
        assert not controller.writes and not controller.requests
    finally:await runner.cleanup()
