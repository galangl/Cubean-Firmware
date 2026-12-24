"""Loopback end-to-end optics, including reboots, lost values and SD import."""
import os
import shutil

import pytest

from cubean_roast_mcp.learning import Store
from cubean_roast_mcp.sd_history import parse_roast
from test_history_import import setup, data, roaster_file

VALUES=[73.6, 7, 1, 103, 2.5, 205.1]
ROWS=[[1, 146.2, 0, 0, 108, 3.6, 1.3], [205, *VALUES]]


@pytest.mark.asyncio
async def test_auxiliary_stream_and_persistence(tmp_path, bridge, controller):
    controller.state.update(bootId="one", roastSense=dict(state='live', values=VALUES, rows=ROWS))
    status = await bridge.status()
    assert status['roast_sense']['agtron'] == 73.6 and status['bt_c'] == 183.2
    assert status['roast_sense']['crack_signal'] == 7
    controller.state['roastSense'] = dict(state='stale', values=VALUES)
    recent = await bridge.recent_data(10)
    assert recent['roast_sense']['rows'] == ROWS[1:]
    assert (await bridge.status())['roast_sense'] == {'state': 'stale'}
    observation = await bridge.observe()
    store = Store(tmp_path)
    rid = store.ingest(observation)
    assert store.meter()['curve'][1][2] == 146.2
    assert store.meter()['curve'][2][2] is None
    store.last_error = "screen unavailable"
    assert store.meter() == {'state':'offline'}
    saved = Store(tmp_path).roast(rid, True)
    assert saved['roast_sense']['rows'] == ROWS and saved['samples'] == controller.samples
    controller.state.update(bootId="two", roastSense=dict(state='ready'))
    assert not (await bridge.recent_data())['roast_sense']['rows']
    assert not controller.writes


@pytest.mark.asyncio
async def test_bad_meter_cannot_break_bt(bridge, controller):
    controller.state.update(bootId='one',roastSense=dict(state='live', values=[False]*6,rows=[[400,*VALUES]]))
    s=await bridge.status()
    assert s['roast_sense']=={'state':'invalid'} and s['bt_c']==183.2 and s['fresh']
    assert not bridge._optical and not controller.writes


def test_sd_optics_id_and_alignment(tmp_path):
    d=roaster_file()
    original=parse_roast(data(d),'a.json')
    d['cubean_roastsense']=ROWS
    with_color=parse_roast(data(d),'b.json')
    assert original['id']!=with_color['id']
    store=Store(tmp_path)
    rid=store.save_import(with_color)['id']
    assert store.save_import(with_color)['duplicate']
    saved=store.roast(rid,True)
    assert saved['roast_sense']['rows']==ROWS
    assert not saved['analysis']['learning_eligible'] and not store.candidates()
    for bad in [ROWS[::-1],ROWS+ROWS, [[400,*VALUES]], [[3,-1,*VALUES[1:]]], [[3,*VALUES,4]]]:
        d['cubean_roastsense']=bad
        with pytest.raises(ValueError,match='RoastSense'):
            parse_roast(data(d),'bad.json')


@pytest.mark.asyncio
async def test_review_live_and_import(tmp_path,bridge,controller):
    pw=pytest.importorskip("playwright.async_api")
    path=os.getenv("CHROMIUM_PATH") or shutil.which("chromium")
    if not path:pytest.skip('Needs Chromium')
    controller.state.update(bootId="one", roastSense=dict(state='live', values=VALUES, rows=ROWS))
    async with setup(tmp_path) as (url,store,requests,_),pw.async_playwright() as mgr:
        observed=await bridge.observe()
        store.ingest(observed)
        browser=await mgr.chromium.launch(executable_path=path,args=['--no-sandbox'])
        try:
            p=await browser.new_page(viewport={'width':1150,'height':950})
            p.set_default_timeout(6000)
            errors=[]
            p.on('pageerror',lambda exc:errors.append(str(exc)))
            await p.goto(url+'/review')
            await p.wait_for_selector('#meterPlot')
            assert '73.6' in await p.inner_text('#meterValue')
            assert '103 mm' in await p.inner_text('#meterMetrics')
            store.last_error="unplugged"
            await p.get_by_text("Screen offline",exact=True).wait_for()
            assert await p.is_hidden('#meterPlot') and not await p.inner_text('#meterMetrics')
            await p.set_viewport_size({'width':390,'height':805})
            await p.click('#importOpen')
            d=roaster_file()
            d['cubean_roastsense']=ROWS
            async with p.expect_file_chooser() as chooser:
                await p.click('#fromPC')
            await (await chooser.value).set_files({'name':'color.json','mimeType':'application/json','buffer':data(d)})
            await p.click('#saveImport')
            await p.wait_for_selector('#opticalLegend')
            await p.locator('#sampleIndex').fill('205')
            assert 'Agtron 73.6' in await p.inner_text('#sampleLabel')
            await p.locator('#sampleIndex').fill('204')
            assert 'No meter sample' in await p.inner_text('#sampleLabel')
            assert await p.evaluate("document.querySelector('#detail').scrollWidth<=document.querySelector('#detail').clientWidth")
            assert not requests and not errors and not controller.writes
        finally:
            await browser.close()
