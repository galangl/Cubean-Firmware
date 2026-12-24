"""Run with a matching S31 firmware source tree, host executable & 498-row JSON.
Only 127.0.0.1 sockets, simulated radio and SD. See ROAST_FILES.md."""
import asyncio, hashlib, json, os, socket, sys, tempfile
from pathlib import Path
from contextlib import asynccontextmanager
from aiohttp import web
from playwright.async_api import async_playwright, expect
import httpx, uvicorn
from mcp import ClientSession
from mcp.client.streamable_http import streamable_http_client
from cubean_roast_mcp.bridge import Bridge
from cubean_roast_mcp.review import create_review_app
from cubean_roast_mcp.learning import Store
from cubean_roast_mcp.server import create_server

FW, DRIVER, FILE = (Path(p).resolve() for p in sys.argv[1:])
BOOT = 'abcdef0123456789'
IDENTITY = 'Cubean-test'
CONTENT = FILE.read_bytes()
NAME = FILE.name
DIGEST = hashlib.sha256(CONTENT).hexdigest()
COMMANDS, OTHER, POSTS = [], [], []


def screen(folder):
    app = web.Application()
    async def simulator(r):
        if r.path=='/':return web.FileResponse(FW/'main/web/index.html')
        if r.path=='/layout.js':return web.FileResponse(FW/'main/web/layout.js')
        if r.path=='/api/network':
            return web.json_response(dict(ap=IDENTITY, bootId=BOOT, roastFiles=True, version='0.9.4-viewe-full'))
        if r.path=='/ws':
            ws = web.WebSocketResponse()
            await ws.prepare(r)
            async for packet in ws:
                q=json.loads(packet.data)
                if q['command']=='assist' and q.get('op')=='get':
                    continue
                if q['command']!='getData':
                    COMMANDS.append(q)
                    continue
                if isinstance(q['id'],str):
                    await ws.send_json(dict(id=q['id'],sharedControl=True,session=3,controlEpoch=1,controlRevision=1,
                        running=True,fresh=True,fault=False,updating=False,canControl=True,pid=False,bootId=BOOT,
                        elapsed=236,events=[0,-1,-1,-1,-1,-1],autoControl={},offset=0,more=False,samples=[],
                        data=dict(BT=161,Heat=45,Fan=65,Drum=100,Cool=0,RoR=8)))
                    continue
                await ws.send_json(dict(id=q['id'],sharedControl=True,mode=0,theme=2,
                    bootId=BOOT,fresh=True,session=2,elapsed=0,samples=[],more=False,offset=0,
                    layoutIdle=True,sd=True,autoControl={},events=[-1]*6,running=False,
                    data=dict(BT=24,ET=-1,Heat=0,Fan=0,Drum=0,Cool=0,RoR=0),step=5))
            return ws
        if r.path!='/api/roast-files':
            if r.path!='/favicon.ico':OTHER.append(r.path)
            raise web.HTTPNotFound()
        h=r.headers
        name=h.get('X-Cubean-File',r.query.get('name',''))
        if r.method=='POST':POSTS.append(name)
        child=await asyncio.create_subprocess_exec(DRIVER,folder,r.method,name,'',h.get('X-Cubean-Boot',''),
            h.get('Content-Type',''),h.get('Content-Encoding',''),
            env={**os.environ,'ASAN_OPTIONS':'detect_leaks=0'},
            stdin=asyncio.subprocess.PIPE,stdout=asyncio.subprocess.PIPE)
        result,_=await child.communicate(await r.read())
        assert child.returncode==0
        code,data=result.split(b'\n',1)
        return web.Response(body=data,content_type='application/json',status=int(code))
    app.router.add_route('*','/{path:.*}',simulator)
    return app


@asynccontextmanager
async def http(app):
    runner=web.AppRunner(app)
    await runner.setup()
    await web.TCPSite(runner,'127.0.0.1',0).start()
    try:yield '127.0.0.1:'+str(runner.addresses[0][1])
    finally:await runner.cleanup()

@asynccontextmanager
async def mcp(bridge,store):
    sock=socket.socket()
    sock.bind(('127.0.0.1',0))
    port=sock.getsockname()[1]
    server=create_server(bridge,port,store)
    uv=uvicorn.Server(uvicorn.Config(server.streamable_http_app(),log_level='error',lifespan='on'))
    task=asyncio.create_task(uv.serve(sockets=[sock]))
    try:
        async with asyncio.timeout(4):
            while not uv.started:
                if task.done():await task
                await asyncio.sleep(.02)
        async with httpx.AsyncClient(trust_env=False) as client:
            async with streamable_http_client(f'http://127.0.0.1:{port}/mcp',http_client=client) as (rx,tx,_):
                async with ClientSession(rx,tx) as session:
                    await session.initialize()
                    yield session
    finally:
        uv.should_exit=True
        await task
        sock.close()

async def verify(browser,host,review,session,store,mount):
    errs=[]
    async def open_page(url,width):
        p=await browser.new_page(viewport={'width':width,'height':900},accept_downloads=True)
        p.set_default_timeout(4500)
        p.on('pageerror',lambda e:errs.append(str(e)))
        await p.goto('http://'+url)
        return p

    desk=await open_page(review+'/review',1040)
    await desk.click('#filesOpen')
    await expect(desk.locator('#diskList')).to_have_text('No files saved yet.')
    await desk.set_input_files('#diskFile',FILE)
    await desk.click('#prepareFile')
    await expect(desk.locator('#diskStatus')).to_contain_text('Ready for 30 minutes')
    assert not POSTS and not (mount/'roast_files').exists()
    tools={t.name:t for t in (await session.list_tools()).tools}
    assert tools['list_roast_files'].annotations.readOnlyHint and tools['read_roast_file'].annotations.readOnlyHint
    assert not tools['upload_roast_file'].annotations.readOnlyHint

    async def run(name,**params):
        res=await session.call_tool(name,params)
        assert not res.isError, res.content
        return res.structuredContent

    start=await run('list_roast_files')
    assert not start['files'] and start['staged'][0]['sha256']==DIGEST
    ack=await run('upload_roast_file',staged_id=start['staged'][0]['staged_id'])
    assert ack['outcome']=='saved' and ack['sha256']==DIGEST
    ack=await run('upload_roast_file',filename=NAME,json_text=CONTENT.decode())
    assert ack['outcome']=='already_saved'
    comparison=await run('compare_roast_to_file',filename=NAME)
    testrow=json.loads(CONTENT)['cubean_rows'][236]
    assert comparison['live_minus_reference']['bt_c']==round(161-testrow[1],3)
    assert comparison['elapsed_seconds']==236 and comparison['sha256']==DIGEST
    draft=await run('prepare_profile_from_roast_file',filename=NAME)
    points=draft['profile']['points']
    assert draft['outcome']=='draft_only' and len(points)<=64
    rawrows=json.loads(CONTENT)['cubean_rows']
    table={p[0]:p for p in points}
    for i,row in enumerate(rawrows):
        if i and row[3:5]!=rawrows[i-1][3:5]:
            assert table[i][2:]==row[3:5] and table[i-1][2:]==rawrows[i-1][3:5]
        if row[-1]>=0:assert table[i][1]==row[1]
    print('PASS read-only live comparison at second 236 and draft; maximum curve error',draft['max_bt_interpolation_error_c'])
    item=(await run('list_roast_files'))['files']
    assert item==[dict(name=NAME,bytes=len(CONTENT))]
    result,offset='',0
    while offset is not None:
        part=await run('read_roast_file',filename=NAME,offset=offset)
        assert part['sha256']==DIGEST
        result+=part['json_text']
        offset=part['next_offset']
    assert result.encode()==CONTENT
    print('PASS real HTTP MCP session: list, prepared file, direct JSON, exact paginated read-back with SHA256',DIGEST,flush=True)
    webui=await open_page(host,1280)
    await webui.click('[data-tab=storage]')
    await expect(webui.locator('#rfList')).to_contain_text(NAME)
    await webui.set_input_files('#rfPick',FILE)
    await expect(webui.locator('#rfPreview')).to_contain_text('498 samples')
    await expect(webui.locator('#rfPreview')).to_contain_text('08:17')
    await webui.fill('#rfName','Web_copy.json')
    await webui.click('#rfUpload')
    await expect(webui.locator('#rfStatus')).to_contain_text('Saved and verified')
    assert (mount/'roast_files/Web_copy.json').read_bytes()==CONTENT
    await webui.set_input_files('#rfPick',dict(name=NAME,mimeType='application/json',buffer=b'[]'))
    await webui.click('#rfUpload')
    await expect(webui.locator('#rfStatus')).to_contain_text('different file')
    assert (mount/'roast_files'/NAME).read_bytes()==CONTENT
    async with webui.expect_download() as event:
        await webui.locator('#rfList .historyrow').filter(has_text=NAME).locator('a').click()
    assert (await (await event.value).path()).read_bytes()==CONTENT
    for p in (webui,desk):
        await p.set_viewport_size({'width':390,'height':844})
        assert await p.evaluate('document.documentElement.scrollWidth<=innerWidth+1')
    await webui.locator('#rfList .historyrow').filter(has_text=NAME).get_by_role('button',name='Overlay').click()
    await expect(webui.locator('#refLabel')).to_be_visible()
    await webui.click('[data-tab=storage]')
    await webui.get_by_text('Create draft',exact=True).first.click()
    await expect(webui.locator('#fileDraftReview')).to_be_visible()
    web_points=[[float(v) for v in line.split(',')] for line in (await webui.input_value('#profilePoints')).splitlines()]
    assert web_points==points
    assert float(await webui.input_value('#profileWeight'))==draft['profile']['weight']
    print('PASS draft data and batch match across MCP and web without staging or starting')
    await desk.fill('#diskName','Desktop_copy.json')
    await desk.click('#directSave')
    await expect(desk.locator('#diskStatus')).to_contain_text('Saved and verified')
    async with desk.expect_download() as d:
        await desk.locator('#diskList .bar').filter(has_text='Desktop_copy').locator('button').click()
    assert (await (await d.value).path()).read_bytes()==CONTENT
    assert store.list_roasts()==[] and not COMMANDS and not OTHER and not errs,(COMMANDS,OTHER,errs)
    assert POSTS==[NAME,NAME,'Web_copy.json',NAME,'Desktop_copy.json'],POSTS
    assert list(mount.glob('*.json'))==[]
    print('PASS dashboard and Connect browser UI: prepare, preview, upload, collision, download, overlay, phone width, zero control or history writes')
    await webui.close()
    await desk.close()


async def main():
    with tempfile.TemporaryDirectory() as d:
        store=Store(Path(d)/'user')
        mount=Path(d)/'sd'
        mount.mkdir()
        async with http(screen(mount)) as host, async_playwright() as pw:
            bridge=Bridge(host,expected_identity=IDENTITY)
            browser=await pw.chromium.launch(executable_path=os.environ.get('CHROMIUM_PATH'),args=['--no-sandbox'])
            try:
                async with http(create_review_app(bridge,store)) as review, mcp(bridge,store) as session:
                    await verify(browser,host,review,session,store,mount)
            finally:
                await browser.close()
                await bridge.close()

if __name__=='__main__':asyncio.run(main())
