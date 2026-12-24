"""Negative cases for the ARC MCP bridge. No physical controller access."""
import copy
import pytest
from cubean_roast_mcp import arc_supervision as arc
from cubean_roast_mcp.bridge import BridgeError
from cubean_roast_mcp.server import create_server
from test_learning import profile

VERSION = '0.10.0-viewe-full'
SCREEN = 'Cubean-test'
MID = 'b' * 24


def enable(bridge, controller):
    controller.version=VERSION
    bridge.identity=SCREEN
    p=profile()
    a=dict(schema=1,chargeBT=197,busy=False,persistPending=False,persistFailed=False,
           profileId=p['id'],profileName=p['name'],profileRevision=1,profileState='staged',
           arc=dict(loaded=True,mode='observe',modelId=MID,dual=True,weight=150,beans='Test',
                    lh=12,lf=6,charge=198,rmse=1.0,runs=3,modelForecast=True,optimizing=False,
                    bt15=185,bt30=188,bt60=193,target30=186,ror30=8,dh=0,df=0))
    controller.state.update(bootId='boot1',arcController=SCREEN,decoderId=arc.DECODER,
                            mode=0,batch={'beans':'Test','weight':150},assist=a)
    controller.state['autoControl'].update(canStart=True,period=1000,limit=70)
    return p


def review(state,p,mode='hybrid'):
    return arc.review(state,dict(profile=p),mode,VERSION,SCREEN)


@pytest.mark.parametrize('section,key,val', [
    ('','bootId',''), ('','arcController','Cubean-other'), ('','decoderId','other'),
    ('','owner','HiBean BLE'), ('','mode',1), ('','fresh',False), ('','fault',True),
    ('','updating',True), ('','canControl',False), ('','running',False),
    ('','events',[0,50,70,110,140,200]), ('','pid',True),
    ('data','Cool',100), ('data','BT',231), ('data','Heat',80),
    ('autoControl','limit',60), ('autoControl','period',500), ('autoControl','canStart',False),
    ('autoControl','preheating',True), ('assist','profileState','paused'),
    ('assist','profileState','running'), ('assist','busy',True), ('assist','persistPending',True),
    ('assist','persistFailed',True), ('assist','chargeBT',None), ('assist','chargeBT',191),
    ('assist','profileRevision',2), ('assist','profileId','replaced'), ('','elapsed',400),
    ('batch','beans','different'), ('batch','weight',151), ('arc','loaded',False),
    ('arc','mode','hybrid'), ('arc','dual',False), ('arc','modelId','missing'),
    ('arc','weight',180), ('arc','charge',None), ('profile','trim',0), ('profile','weight',200)
])
async def test_preflight_rejects(bridge,controller,section,key,val):
    p=enable(bridge,controller)
    s=controller.state
    assert review(s,p)['ready']
    section_obj = {'':s, 'profile':p, 'arc':s['assist']['arc'], **s}[section]
    section_obj[key]=val
    r=review(s,p)
    assert not r['ready'] and r['blockers'] and r['review_id'] is None
    assert not controller.writes


async def test_review_bound_to_exact_plan_and_mode(bridge,controller):
    p=enable(bridge,controller)
    s=controller.state
    initial=review(s,p)['review_id']
    s['data']['BT']-=.5
    s['elapsed']+=1
    assert initial==review(s,p)['review_id']
    assert initial!=review(s,p,'heat')['review_id']
    for field in ['controlEpoch','controlRevision','session']:
        assert review(dict(s,**{field:s[field]+1}),p)['review_id']!=initial
    assert review(dict(s,bootId='other'),p)['review_id']!=initial
    p['points'][1][2]+=1
    assert initial!=review(s,p)['review_id']
    s['assist']['arc']['dual']=False
    assert review(s,p,'heat')['ready'] and not review(s,p)['ready']
    assert not controller.requests


async def test_arc_unknown_ack_never_repeated(bridge,controller):
    enable(bridge,controller)
    key=(await bridge.status())['state_key']
    controller.lose_ack=True
    with pytest.raises(BridgeError) as err:
        await bridge.arc_command('arcUnload',key,model_id=MID)
    assert err.value.outcome=='unknown'
    with pytest.raises(BridgeError,match='expired'):
        await bridge.arc_command('arcUnload',key,model_id=MID)
    assert len(controller.writes)==1
    assert bridge.recent_actions()['actions'][-2]['outcome']=='unknown'


async def test_arc_invalid_ack(bridge,controller):
    enable(bridge,controller)
    key=(await bridge.status())['state_key']
    # This fake returns just ok=true, without an applied operation or ARC readback.
    with pytest.raises(BridgeError) as err:
        await bridge.arc_command('arcUnload',key,model_id=MID)
    assert err.value.outcome=='unknown' and len(controller.writes)==1


@pytest.mark.parametrize('action',['reboot','revision','stale','expired','fault','unsupported','session','control'])
async def test_arc_change_before_send(bridge,controller,action):
    enable(bridge,controller)
    if action=='unsupported':controller.version='0.9.7-viewe-full'
    key=(await bridge.status())['state_key']
    if action=='reboot':controller.state['bootId']='boot2'
    if action=='revision':controller.state['controlRevision']+=1
    if action=='session':controller.state['session']+=1
    if action=='stale':controller.state['fresh']=False
    if action=='fault':controller.state['fault']=True
    if action=='expired':bridge._tickets[key].observed-=31
    if action=='control':controller.state['canControl']=False
    with pytest.raises(BridgeError):
        await bridge.arc_command('arcUnload',key,model_id=MID)
    assert not controller.writes


@pytest.mark.parametrize('test',['stale','fault','idle','update','cooling'])
async def test_suppress_stale_forecasts(bridge,controller,test):
    enable(bridge,controller)
    s=controller.state
    if test=='stale':s['fresh']=False
    if test=='fault':s['fault']=True
    if test=='idle':s['running']=False
    if test=='update':s['updating']=True
    if test=='cooling':s['data']['Cool']=100
    snap=await bridge.status()
    assert snap['arc_status']['forecast_source']=='unavailable'
    assert snap['assist']['arc']['bt30'] is None
    assert not snap['arc_status']['evaluating_corrections']
    assert not controller.writes


async def test_forecast_and_mode_are_distinct(bridge,controller):
    p=enable(bridge,controller)
    s=controller.state
    a=s['assist']
    x=a['arc']
    orig=copy.deepcopy(s)
    status=await bridge.status()
    x0=status['arc_status']
    assert x0['forecast_source']=='model_held_outputs' and x0['forecast_gap_c']==2
    assert not x0['predictive_profile_running'] and x0['heat_trim_points'] is None
    assert s==orig
    x.update(mode='hybrid',modelForecast=False)
    a.update(profileState='running')
    s['pid']=True
    advice=arc.guidance(await bridge.status(),p)
    x1=advice['state']['arc_status']
    assert x1['predictive_profile_running'] and not x1['evaluating_corrections']
    assert x1['forecast_source']=='recent_BT_trend' and 'standard profile' in advice['guidance']
    x.update(modelForecast=True,optimizing=True,dh=-2,df=1)
    x2=(await bridge.status())['arc_status']
    assert x2['heat_trim_points']==-2 and x2['fan_trim_points']==1
    s['events'][2]=210
    x3=(await bridge.status())['arc_status']
    assert not x3['hybrid_fan_window'] and x3['fan_trim_points'] is None
    assert not controller.writes


async def test_old_readonly_and_no_arbitrary_operations(bridge,controller):
    server=create_server(bridge)
    old=(await server.call_tool('review_arc_profile',{'mode':'heat'})).structuredContent
    assert not old['ready'] and '0.10.0' in old['blockers'][0]
    guidance=(await server.call_tool('get_roast_guidance',{})).structuredContent
    assert not guidance['physical_change'] and not guidance['state']['arc_status']['available']
    key=(await bridge.status())['state_key']
    for op in ['arcLoad','arcStart','arcUnload']:
        with pytest.raises(BridgeError):
            await bridge.assist_adjust(op,{},key)
    with pytest.raises(BridgeError):
        await bridge.arc_command('setHeat',key)
    with pytest.raises(BridgeError):
        await bridge.arc_command('arcLoad',key,roast_id=MID,model_id=MID,reviewed=True)
    assert not controller.writes


async def test_interrupt_during_start_recheck(bridge,controller,monkeypatch):
    p=enable(bridge,controller)
    key=(await bridge.status())['state_key']
    rid=review(controller.state,p)['review_id']
    async def stop_during_read(s):
        await bridge.emergency()
        return {'profile':p}
    monkeypatch.setattr(bridge,'_profile_detail',stop_during_read)
    with pytest.raises(BridgeError):
        await bridge.arc_command('arcStart',key,mode='hybrid',review_id=rid,reviewed=True,supervised=True)
    assert [q['command'] for q in controller.writes]==['stop']


async def test_missing_local_model_and_incompatible_loads(bridge,controller):
    enable(bridge,controller)
    s=controller.state
    s.update(running=False,otaAllowed=True)
    s['data'].update(Heat=0,Fan=0,Drum=0)
    model=dict(controller=SCREEN,decoder=arc.DECODER,weight=150,beans='Test')
    arc.check_load(s,model,VERSION,VERSION,SCREEN)
    for swap in [dict(weight=151),dict(beans='other'),dict(decoder='other'),dict(controller='other')]:
        with pytest.raises(ValueError):
            arc.check_load(s,dict(model,**swap),VERSION,VERSION,SCREEN)
    with pytest.raises(ValueError):
        arc.check_load(s,model,'0.9.7-viewe-full',VERSION,SCREEN)
    for key in ('Heat','Fan','Cool','Drum'):
        with pytest.raises(ValueError):
            arc.check_load(dict(s,data=dict(s['data'],**{key:10})),model,VERSION,VERSION,SCREEN)
    assert not controller.writes


async def test_guidance_rejects_mixed_versions_and_review_changes(bridge,controller,monkeypatch):
    p=enable(bridge,controller)
    server=create_server(bridge)
    request=bridge._request
    async def mismatch(ws,q,**kw):
        if q.get('op')=='get':
            s=controller.state
            return dict(ok=True,epoch=s['controlEpoch'],revision=s['controlRevision']+1,assist={'profile':p})
        return await request(ws,q,**kw)
    monkeypatch.setattr(bridge,'_request',mismatch)
    for tool,args in [('get_roast_guidance',{}),('review_arc_profile',{'mode':'hybrid'})]:
        response=await server.call_tool(tool,args)
        assert response.isError and response.structuredContent['code']=='controls_changed'
    assert not controller.writes


async def test_start_ack_lost_is_unknown_and_key_consumed(bridge,controller,monkeypatch):
    p=enable(bridge,controller)
    key=(await bridge.status())['state_key']
    rid=review(controller.state,p)['review_id']
    async def reading(s):
        return {'profile':p}
    monkeypatch.setattr(bridge,'_profile_detail',reading)
    controller.lose_ack=True
    for kind in ('unknown','not_sent'):
        with pytest.raises(BridgeError) as err:
            await bridge.arc_command('arcStart',key,mode='hybrid',review_id=rid,reviewed=True,supervised=True)
        assert err.value.outcome==kind
    assert [q['op'] for q in controller.writes]==['arcStart']
