"""Exercise only loopback history fixtures, never a roaster or a tunnel."""
import os
from contextlib import asynccontextmanager
import json
import shutil

import pytest
from aiohttp import ClientSession, web

from cubean_roast_mcp.bridge import Bridge
from cubean_roast_mcp.learning import Store
from cubean_roast_mcp.review import create_review_app
from cubean_roast_mcp.sd_history import MAX_BYTES, parse_roast

NAME = 'roast_9643cd05.json'


def roaster_file():
    rows = [[s, round(110 + s*.25, 2), None, 45, 35, 2, False, -1] for s in range(301)]
    rows[0][-1] = 0
    rows[180][-1] = 1
    rows[-1][3:] = [0, 100, 2, True, 5]
    return dict(cubean_rows=rows, mode='C', cubean_schema=2, weight=[180,0,'g'],
                beans='Antigua • filter', roastingnotes='Test batch',timeindex=[0,180,0,0,0,0,300,0])


def data(f):
    return json.dumps(f).encode()


@asynccontextmanager
async def serve(app):
    runner = web.AppRunner(app)
    await runner.setup()
    site = web.TCPSite(runner,'127.0.0.1',0)
    await site.start()
    try:
        yield '127.0.0.1:'+str(site._server.sockets[0].getsockname()[1])
    finally:
        await runner.cleanup()


@asynccontextmanager
async def setup(tmp_path):
    store=Store(tmp_path)
    requests=[]
    device={'ap':'Cubean-test','version':'0.9.2-viewe-full'}
    async def respond(req):
        requests.append((req.method,req.path_qs))
        if req.path=='/api/network':return web.json_response(device)
        if req.path=='/api/history':return web.json_response({'sd':True,'files':[NAME,'../unsafe.json']})
        if req.path=='/api/download' and req.query.get('name')==NAME:
            return web.json_response(roaster_file())
        raise web.HTTPNotFound()
    screen=web.Application()
    screen.router.add_route('*','/{p:.*}',respond)
    async with serve(screen) as address:
        bridge=Bridge(address,expected_identity='Cubean-test')
        async with serve(create_review_app(bridge,store)) as host:
            yield 'http://'+host,store,requests,device


def test_unobserved_import_is_separate_and_idempotent(tmp_path):
    store=Store(tmp_path)
    sample=roaster_file()
    item=parse_roast(data(sample),NAME,'Cubean-test')
    saved=store.save_import(item)
    rid=saved['id']
    assert not saved['duplicate'] and len(store.profile_from_roast(rid)['points'])==64
    store.feedback(rid,'Peach and cocoa',8)
    store=Store(tmp_path)
    assert store.save_import(parse_roast(data(sample),'different-name.json'))['duplicate']
    r=store.roast(rid,True)
    assert r['feedback']['rating']==8 and r['samples']==sample['cubean_rows']
    assert r['context']['import']['milestones']['Dry end']==180
    assert not store.analyse(rid)['learning_eligible'] and not store.candidates() and not store.models()
    assert len(store.list_roasts())==1 and not r['observations'] and not r['profile']


def test_missing_incomplete_wrong_units_and_corrupt_data(tmp_path):
    store=Store(tmp_path)
    sample=roaster_file()
    sample['cubean_rows'][30][1]=None
    item=parse_roast(data(sample),NAME)
    assert item['quality']['missing_bt']==1
    rid=store.save_import(item)['id']
    with pytest.raises(ValueError,match='Missing BT'):store.profile_from_roast(rid)
    sample=roaster_file()
    sample['cubean_rows'][-1][-1]=-2
    assert parse_roast(data(sample),NAME)['source']['draft_blocked']
    for wrong in [b'{}', b'not json', b' '* (MAX_BYTES+1), data(dict(sample,mode='F'))]:
        with pytest.raises(ValueError):parse_roast(wrong,NAME)
    for i,value in [(0,0),(1,float('nan')),(3,130),(4,-1),(6,1)]:
        sample=roaster_file()
        sample['cubean_rows'][1][i]=value
        with pytest.raises(ValueError):parse_roast(data(sample),NAME)


async def test_preview_identity_origin_and_roast_selection(tmp_path):
    async with setup(tmp_path) as (url,store,requests,device):
        async with ClientSession() as client:
            for route in ['/action','/preview-file']:
                async with client.post(url+route,json={'action':'screenHistory'}) as response:
                    assert response.status==403
            assert not requests
            async def post(action,**kw):
                async with client.post(url+'/action',json=dict(action=action,**kw),headers={'Origin':url}) as res:
                    return res.status,await res.json()
            assert (await post('previewHistory',name='../x.json'))[0]==400
            assert not requests
            assert (await post('screenHistory'))[1]['files']==[NAME]
            device['ap']='Other'
            assert (await post('previewHistory',name=NAME))[0]==400
            assert requests[-1][1]=='/api/network'
            device['ap']='Cubean-test'
            assert (await post('previewHistory',name='roast_missing.json'))[0]==400
            status,preview=await post('previewHistory',name=NAME)
            assert status==200 and len(preview['curve'])==301 and not store.list_roasts()
            before=len(requests)
            assert (await post('saveImport',token='not-a-preview'))[0]==400
            status,result=await post('saveImport',token=preview['token'],samples=[])
            assert status==200 and len(store.roast(result['id'],True)['samples'])==301
            assert (await post('saveImport',token=preview['token']))[0]==400
            async with client.post(url+'/preview-file',data=b' '*(MAX_BYTES+1),
                    headers={'Content-Type':'application/json','Origin':url}) as res:
                assert res.status==413
            assert len(requests)==before and all(method=='GET' for method,path in requests)
            assert sum(path.startswith('/api/download?') for _,path in requests)==1


async def test_import_both_routes_in_browser(tmp_path):
    pw=pytest.importorskip('playwright.async_api')
    browser_path=os.getenv('CHROMIUM_PATH') or shutil.which('chromium')
    if not browser_path:pytest.skip('Needs Chromium')
    async with setup(tmp_path) as (url,store,requests,device),pw.async_playwright() as manager:
        browser=await manager.chromium.launch(executable_path=browser_path,args=['--no-sandbox'])
        try:
            page=await browser.new_page(viewport={'width':390,'height':844})
            page.set_default_timeout(5000)
            errors=[]
            page.on('pageerror',lambda exc:errors.append(str(exc)))
            await page.goto(url+'/review')
            await page.click('#importOpen')
            assert not requests
            await page.click('#fromScreen')
            await page.select_option('#fileChoice',NAME)
            await page.wait_for_selector('#preview')
            assert '180 g' in await page.inner_text('#previewStats')
            assert await page.evaluate('document.querySelector("#importBox").scrollWidth <= document.querySelector("#importBox").clientWidth')
            assert not store.list_roasts()
            await page.click('#saveImport')
            await page.wait_for_selector('#detail')
            assert 'Antigua' in await page.inner_text('#roastTitle')
            assert 'Dry end 3:00' in await page.inner_text('#importSummary')
            await page.fill('#notes','Apricot')
            await page.click('#saveTaste')
            await page.wait_for_selector('#detail',state='hidden')
            count=len(requests)
            await page.click('#importOpen')
            async def upload(sample):
                await page.set_input_files('#fileInput',{'name':'my-copy.json','mimeType':'application/json','buffer':data(sample)})
                await page.wait_for_selector('#preview')
                await page.click('#saveImport')
                await page.wait_for_selector('#detail')
            await upload(roaster_file())
            assert 'Already imported' in await page.inner_text('#importSummary')
            assert await page.input_value('#notes')=='Apricot'
            await page.click('#close')
            await page.click('#importOpen')
            sample=roaster_file()
            sample['cubean_rows'][80][1]=None
            await upload(sample)
            assert 'Missing BT' in await page.inner_text('#importSummary')
            assert not await page.is_visible('#draft')
            assert len(store.list_roasts())==2 and not errors and len(requests)==count
        finally:
            await browser.close()
