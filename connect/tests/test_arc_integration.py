"""Loopback MCP to simulated WebSocket transport to production C++ Assist logic."""
import asyncio
from contextlib import asynccontextmanager
import json
import os
import socket
import uvicorn
import pytest
from aiohttp import web
from cubean_roast_mcp.bridge import Bridge
from cubean_roast_mcp.learning import Store
from cubean_roast_mcp.server import create_server
from test_mcp import client
from test_arc import record

HOST = os.environ.get('CUBEAN_ARC_HOST')
pytestmark = pytest.mark.skipif(not HOST, reason='Optional host driver built from VIEWE 0.10.0 sources')


@asynccontextmanager
async def host_device():
    proc = await asyncio.create_subprocess_exec(HOST, stdin=asyncio.subprocess.PIPE,
        stdout=asyncio.subprocess.PIPE, env={**os.environ,'ASAN_OPTIONS':'detect_leaks=0'})
    log = []
    async def send(q):
        proc.stdin.write((json.dumps(q)+'\n').encode())
        await proc.stdin.drain()
        return json.loads(await asyncio.wait_for(proc.stdout.readline(),2))

    async def net(r):
        return web.json_response(dict(ap='Cubean-test', version='0.10.0-viewe-full'))

    async def ws(r):
        conn = web.WebSocketResponse()
        await conn.prepare(r)
        async for packet in conn:
            q = packet.json()
            assert q['command'] in ('assist','getData','setFan')
            if q['command']=='setFan' or q.get('op') not in ('get',None):
                log.append(q.get('op',q['command']))
            await conn.send_json(await send(q))
        return conn

    app = web.Application()
    app.router.add_get('/api/network', net)
    app.router.add_get('/ws', ws)
    server = web.AppRunner(app, shutdown_timeout=.4)
    await server.setup()
    await web.TCPSite(server,'127.0.0.1',0).start()
    b=Bridge('127.0.0.1:'+str(server.addresses[0][1]),expected_identity='Cubean-test')
    try:
        yield b, send, log
    finally:
        await b.close()
        await server.cleanup()
        proc.stdin.close()
        assert await asyncio.wait_for(proc.wait(),2)==0


@asynccontextmanager
async def service(bridge,store):
    sock=socket.socket()
    sock.bind(('127.0.0.1',0))
    port=sock.getsockname()[1]
    mcp=create_server(bridge,port,store)
    runner=uvicorn.Server(uvicorn.Config(mcp.streamable_http_app(),log_level='error',lifespan='on'))
    task=asyncio.create_task(runner.serve(sockets=[sock]))
    try:
        async with asyncio.timeout(4):
            while not runner.started:
                if task.done():
                    await task
                await asyncio.sleep(.02)
        async with client(f'http://127.0.0.1:{port}/mcp') as session:
            yield session
    finally:
        runner.should_exit=True
        await task
        sock.close()


@pytest.mark.parametrize('mode',['heat','hybrid'])
async def test_arc_complete_path(tmp_path, mode):
    store=Store(tmp_path)
    rid1=record(store,1)
    rid=record(store,2)
    async with host_device() as (bridge,device,writes), service(bridge,store) as session:
        async def call(tool, fail=False, **args):
            reply=await session.call_tool(tool,args)
            assert bool(reply.isError)==fail, (tool,reply.content)
            return reply.structuredContent
        async def key():
            return (await call('get_roast_status'))['state_key']
        tools={t.name:t for t in (await session.list_tools()).tools}
        assert tools['review_arc_profile'].annotations.readOnlyHint
        assert tools['get_roast_guidance'].annotations.readOnlyHint
        for name in ['load_arc_model','unload_arc_model','start_arc_profile']:
            t=tools[name]
            assert not t.annotations.readOnlyHint and t.annotations.destructiveHint
            assert 'expected_state' in t.inputSchema['required']
        assert (await call('get_controller_capabilities'))['connect_version']=='0.4.11'
        assert 'calibration' in await call('get_thermal_dynamics')
        model=(await call('get_arc_evidence',roast_id=rid))['data']['model']
        assert model['sources']==[rid1,rid]
        mid=model['id']
        assert (await call('review_arc_profile',mode=mode))['ready'] is False
        assert not (await call('get_roast_guidance'))['physical_change']
        load={'roast_id':rid,'model_id':mid,'reviewed':True}
        for swap in [dict(roast_id=rid1),dict(model_id='a'*24),dict(reviewed=False)]:
            await call('load_arc_model', True, **dict(load,**swap),expected_state=await key())
        assert not writes
        response=await call('load_arc_model',**load,expected_state=await key())
        assert response['acknowledged_model']==mid and response['state']['outputs']['heat_percent']==0
        await call('unload_arc_model',True,model_id='a'*24,expected_state=await key())
        response=await call('unload_arc_model',model_id=mid,expected_state=await key())
        assert not response['state']['arc_status']['model_loaded']
        await call('load_arc_model',**load,expected_state=await key())
        assert writes==['arcLoad','arcUnload','arcLoad']
        await call('start_arc_profile',True,mode=mode,review_id='a'*24,reviewed=True,supervised=True,expected_state=await key())
        assert len(writes)==3
        await device(dict(command='fixtureCharge'))
        await call('load_arc_model',True,**load,expected_state=await key())
        review=await call('review_arc_profile',mode=mode)
        assert review['ready'] and not review['physical_change'],review
        start={'mode':mode,'review_id':review['review_id'],'reviewed':True,'supervised':True}
        for swap in [dict(mode='hybrid' if mode=='heat' else 'heat'),dict(supervised=False),dict(reviewed=False),dict(review_id='b'*24)]:
            await call('start_arc_profile',True,**dict(start,**swap),expected_state=await key())
        assert len(writes)==3
        token=await key()
        begun=await call('start_arc_profile',**start,expected_state=token)
        assert begun['state']['arc_status']['predictive_profile_running']
        assert not begun['state']['arc_status']['evaluating_corrections']
        assert begun['acknowledged_mode']==mode
        await call('start_arc_profile',True,**start,expected_state=token)
        await call('unload_arc_model',True,model_id=mid,expected_state=await key())
        assert writes.count('arcStart')==1
        await device(dict(command='fixtureDry'))
        advice=await call('get_roast_guidance')
        a=advice['state']['arc_status']
        assert a['mode']==mode and a['forecast_source']=='model_held_outputs',a
        assert a['evaluating_corrections'] and abs(a['heat_trim_points'])<=3
        assert a['hybrid_fan_window']==(mode=='hybrid')
        assert 0<=a['fan_trim_points']<=(2 if mode=='hybrid' else 0)
        assert abs(advice['current_gap_c']+advice['error_c'])<.00001
        assert advice['forecast_gap_c']==round(a['bt_30s_c']-a['target_30s_c'],2)
        await device(dict(command='fixtureCrack'))
        a=(await call('get_roast_status'))['arc_status']
        assert not a['hybrid_fan_window'] and a['fan_trim_points'] in (0,None)
        await call('set_fan',percent=44,expected_state=await key())
        a=(await call('get_roast_status'))['arc_status']
        assert a['profile_state']=='paused' and a['mode']=='observe'
        assert not (await call('review_arc_profile',mode=mode))['ready']
        await call('run_roast_profile',action='resume',expected_state=await key())
        a=(await call('get_roast_status'))['arc_status']
        assert a['profile_state']=='running' and a['mode']=='observe'
        await device(dict(command='fixtureDrop'))
        result=await call('get_roast_status')
        assert not result['arc_status']['model_loaded'] and result['outputs']['cooling_on']
        assert result['outputs']['heat_percent']==0
        assert writes==['arcLoad','arcUnload','arcLoad','arcStart','setFan','profileResume']
