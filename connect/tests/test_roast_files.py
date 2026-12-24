from contextlib import asynccontextmanager

import pytest
from aiohttp import web
from aiohttp.test_utils import TestServer

from cubean_roast_mcp.bridge import Bridge, BridgeError
from cubean_roast_mcp.roast_files import Files, filename, validate


@asynccontextmanager
async def simulated(kind):
    app = web.Application()
    posts = []
    async def network(request):
        return web.json_response(dict(ap='another' if kind=='wrong' else 'chosen',
            version='0.9.4-viewe-full',bootId='efcdab8912345678',roastFiles=kind!='old'))
    async def post(request):
        assert request.headers['X-Cubean-Boot']=='efcdab8912345678'
        data = await request.read()
        posts.append(data)
        if kind=='conflict':
            return web.json_response({'error':'Choose another name.'},status=409)
        if kind=='redirect':
            raise web.HTTPTemporaryRedirect('/redirected')
        if kind=='lost':
            request.transport.close()
        return web.json_response({'name':'roast.json','verified':True,'duplicate':False,'bytes':len(data)})
    async def get(request):
        return web.Response(body=b'{}' if kind=='changed' else posts[0])
    app.router.add_get('/api/network',network)
    app.router.add_post('/api/roast-files',post)
    app.router.add_post('/redirected',post)
    app.router.add_get('/api/roast-files',get)
    async with TestServer(app) as srv:
        bridge=Bridge(f'127.0.0.1:{srv.port}',expected_identity='chosen')
        try:yield Files(bridge),posts
        finally:await bridge.close()


@pytest.mark.parametrize('name',['../../a.json',r'c:\roast.json','https://example.com/a.json','X.json\r\nHost:bad.json',
                                 'aux.json','A..json','bad.txt','a'*68+'.json'])
def test_bad_name(name):
    with pytest.raises(ValueError):filename(name)


@pytest.mark.parametrize('data',[b'null',b'[NaN]',b'[1',b'\xff{}',b'[]'+b' '*524287])
def test_invalid_file(data):
    with pytest.raises(ValueError):validate(data)


@pytest.mark.parametrize('kind,outcome',[
    ('wrong','not_sent'),('old','not_sent'),('conflict','rejected'),
    ('lost','unknown'),('changed','unknown'),('redirect','unknown')])
async def test_no_replay_or_false_success(kind,outcome):
    async with simulated(kind) as (files,posts):
        with pytest.raises(BridgeError) as exc:
            await files.send('roast.json','[]')
        assert exc.value.outcome==outcome
        assert posts==([] if outcome=='not_sent' else [b'[]'])
        assert not exc.value.result()['automatic_retry']


async def test_only_selected_original_bytes():
    async with simulated('ok') as (files,posts):
        data=b'\xef\xbb\xbf{\n "roastingnotes":"{not commands}"\n}\r\n'
        key=files.stage('roast.json',data)['staged_id']
        with pytest.raises(ValueError):await files.send('substitute.json','[]',key)
        assert not posts and (await files.send(staged_id=key))['verified']
        assert posts==[data]
        files.pending[key]=(0,'roast.json',data)
        with pytest.raises(ValueError):await files.send(staged_id=key)
        assert posts==[data] and files.staged()==[]


@pytest.mark.parametrize('key,value',[('running',False),('fault',True),('fresh',False),('elapsed_seconds',120),('boot_id','reboot')])
async def test_no_comparison_without_matching_live_sample(key,value):
    class Screen:
        async def status(self):
            state=dict(boot_id='one',running=True,fresh=True,fault=False,elapsed_seconds=1,bt_c=140)
            state[key]=value
            return state
    f=Files(Screen())
    async def reference(name):
        return dict(source={'milestones':{'Charge':0}},samples=[[1,130]]), {}, 'one'
    f.reference=reference
    with pytest.raises(ValueError):await f.compare('test.json')


def test_draft_rejects_unrepresentable_heat_steps_and_incomplete_history():
    from cubean_roast_mcp.roast_files import draft_curve
    raw={'samples':[[i,100,None,i%2*50,30,1,False,-1] for i in range(150)],
         'source':{'draft_blocked':'','milestones':{}},'batch':{}}
    with pytest.raises(ValueError,match='64 points'):draft_curve(raw)
    raw['source']['draft_blocked']='Incomplete history'
    with pytest.raises(ValueError,match='Incomplete'):draft_curve(raw)
