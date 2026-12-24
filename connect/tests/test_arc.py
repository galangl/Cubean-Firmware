"""Known synthetic inputs and tests for evidence rejection. No device access."""
import copy
import json
import math
import random
from pathlib import Path
import pytest
from cubean_roast_mcp import arc
from cubean_roast_mcp.learning import Store

def plant(seed=1, dual=True):
    rand=random.Random(seed)
    temp=109.; h=55; f=40; rows=[]
    for i in range(1,841):
        if i%77==0:h=rand.choice((42,47,52,58,63,68))
        if dual and i%97==0:f=rand.choice((30,35,40,45,50,55))
        rows.append([i,round(temp+rand.uniform(-.022,.022),3),None,h,f])
        u=rows[max(0,i-1-12)][3]
        v=rows[max(0,i-1-6)][4]
        temp+=.17-.0035*temp+.011*u-.003*v
    obs=[dict(sec=t,outputs=dict(Cool=0,Drum=100),chargeBT=198,fault=False) for t in range(2,841,2)]
    return dict(id=f'{seed:024x}',controller='Cubean-test',status='complete',samples=rows,
                observations=obs,context=dict(batch=dict(weight=200,beans='Fixture'),decoder=arc.DECODER,firmware='0.10.0-viewe-full'))

@pytest.mark.parametrize('dual',[False,True])
def test_separate_validation(dual):
    a,b=plant(1,dual),plant(2,dual)
    before=copy.deepcopy(a)
    result=arc.summary(b,[a])
    assert a==before
    assert result['status']=='review',result['reason']
    m=result['model']
    assert m['lh']==12 and m['dual']==dual and m['lf']==(6 if dual else 0)
    assert m['bh']==pytest.approx(.011,abs=.0005)
    assert m['bf']==pytest.approx(-.003 if dual else 0,abs=.0005)
    assert m['rmse']<.9*m['trendRmse'] and m['rmse']<2
    assert m['runs']==2 and m['tests']>=15 and len(m['id'])==24
    assert result['physical_change'] is False
    assert arc.summary(a,[])['status']=='observer'
    d={q[0]:q for q in b['samples']}
    t=result['curve'][5][0]-30
    assert arc.forecast(d,t,m)==arc.forecast({i:q for i,q in d.items() if i<=t},t,m)

def test_ineligible_evidence_and_comparability():
    a,b=plant(),plant(2)
    def blocked(r):assert 'model' not in arc.summary(r,[a])
    for status in ('recording','interrupted','imported','ended_without_drop'):
        blocked(dict(b,status=status))
    for prop,value in [('beans','Different'),('weight',150)]:
        p=copy.deepcopy(b);p['context']['batch'][prop]=value;blocked(p)
    for prop,value in [('arcScreen','Cubean-other'),('firmware','other'),('decoder','other')]:
        p=copy.deepcopy(b);p['context'][prop]=value;blocked(p)
    for prop,value in [('fresh',False),('fault',True),('profileState','paused'),('batchChanged',True)]:
        p=copy.deepcopy(b);p['observations'][100][prop]=value;blocked(p)
    p=copy.deepcopy(b);p['observations'][0]['chargeBT']=190;blocked(p)
    p=copy.deepcopy(b);p['samples'][123][1]=None;blocked(p)
    p=copy.deepcopy(b);del p['samples'][82:85];blocked(p)
    p=copy.deepcopy(b);del p['observations'][12:20];blocked(p)
    p=copy.deepcopy(b)
    for q in p['samples']:q[4]=100-q[3]
    blocked(p)
    assert arc.fit([p])[0] is None
    for q in p['samples']:q[3:]=[55,40]
    assert arc.fit([p])[0] is None

def record(store, run, primary=1):
    r=plant(run)
    for t in [2,*range(8,840,6),840]:
        running=t<840
        s=dict(session=run,bootId='test',decoderId=arc.DECODER,arcController='Cubean-test',
               batch=r['context']['batch'],running=running,events=[0,-1,-1,-1,-1,-1 if running else 840],
               elapsed=t,pid=False,fault=False,fresh=True,more=False,autoControl={},
               data=dict(BT=r['samples'][t-1][1],Heat=50,Fan=40,Drum=100,Cool=0),
               assist={'manualChanges':2,'profileState':'empty','chargeBT':198})
        rid=store.ingest(dict(state=s,details={},controller=r['controller'],firmware=r['context']['firmware'],
                              rows=r['samples'][max(0,t-6):t]))
        if t==200:assert store.arc_live()['state']=='live'
    return rid

def test_db(tmp_path):
    store=Store(tmp_path)
    a=record(store,1);b=record(store,2)
    assert store.arc_live()['state']=='idle'
    assert 'model' not in store.arc_report(a,True)
    result=store.arc_report(b)
    assert result['status']=='review',result['reason']
    assert result['sources']==[a,b]
    assert Store(tmp_path).arc_report(b,True)['model']==result['model']
    assert not store.candidates()
    store.last_error='offline'
    assert store.arc_live()['state']=='offline'

@pytest.mark.asyncio
async def test_arc_browser(tmp_path):
    import os, shutil
    from test_history_import import setup
    pw=pytest.importorskip('playwright.async_api')
    browser_path=os.getenv('CHROMIUM_PATH') or shutil.which('chromium')
    if not browser_path:pytest.skip('Needs Chromium')
    async with setup(tmp_path) as (url,store,requests,device),pw.async_playwright() as manager:
        record(store,1);rid=record(store,2)
        browser=await manager.chromium.launch(executable_path=browser_path,args=['--no-sandbox'])
        try:
            page=await browser.new_page(viewport={'width':1150,'height':900})
            page.set_default_timeout(7000)
            errors=[];page.on('pageerror',lambda exc:errors.append(str(exc)))
            await page.goto(url+'/review')
            await page.get_by_text('Review roast',exact=True).first.click()
            await page.click('#arcReplay')
            await page.wait_for_selector('#arcPlot',state='visible')
            assert 'Model RMSE' in await page.inner_text('#arcStats')
            async with page.expect_download() as pending:
                await page.click('#arcDownload')
            dl=await pending.value
            assert json.loads((await dl.path()).read_text())==store.arc_report(rid)['model']
            if os.environ.get('REPLAY_SCREENSHOT'):
                await page.locator('#replayPanel').screenshot(path=os.environ['REPLAY_SCREENSHOT'])
            await page.set_viewport_size({'width':390,'height':844})
            assert await page.evaluate('document.querySelector("#detail").scrollWidth<=document.querySelector("#detail").clientWidth')
            assert not errors and not requests
        finally:
            await browser.close()

def test_arc_delay_aware_schedule_proposal(tmp_path):
    from test_learning import profile,roast
    from cubean_roast_mcp.learning import pack
    s=Store(tmp_path)
    first=roast(s,1);second=roast(s,2)
    # Exercise delay-aware ILC on two repeated five-degree tracking errors.
    report=s.roast(second)['analysis']
    report['arc']={'model':dict(id='fixture',low=140,high=210,hMin=35,hMax=60,fMin=30,fMax=40,lh=12)}
    with s.db() as db:
        db.execute('DELETE FROM candidates')
        db.execute('UPDATE roasts SET analysis=? WHERE id=?',(pack(report),second))
    s.learn(second)
    draft=s.candidates()[0]
    assert draft['lookahead']==[[200,222]]
    assert dict(draft['changes'])[200]==2.5
    assert draft['source_roasts']==[second,first]
    assert draft['profile']['points'][0]==profile()['points'][0]
    for q,old in zip(draft['profile']['points'],profile()['points']):
        assert q[:2]==old[:2] and q[3]==old[3] and abs(q[2]-old[2])<=3

@pytest.mark.asyncio
async def test_readonly_mcp_arc_tool(tmp_path,bridge,controller):
    from cubean_roast_mcp.server import create_server
    s=Store(tmp_path);rid=record(s,1)
    server=create_server(bridge,store=s)
    tools={t.name:t for t in await server.list_tools()}
    assert tools['get_arc_evidence'].annotations.readOnlyHint
    response=await server.call_tool('get_arc_evidence',dict(roast_id=rid))
    assert not response.isError
    assert response.structuredContent['data']['status']=='observer'
    assert not controller.requests
