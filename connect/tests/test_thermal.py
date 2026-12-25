import json
from cubean_roast_mcp.thermal import Thermal,calibration
from cubean_connect.preheat_log import PreheatLog

def test_step_and_gaps(tmp_path):
    t=Thermal()
    s=dict(autoControl=dict(preheating=True,target=200),session=1,fresh=True,fault=False,updating=False,
           data=dict(Heat=30,Fan=50,Cool=0,Drum=1,BT=195))
    for i in range(8):
        s['data'].update(BT=195+i,Heat=30 if i<4 else 0)
        t.observe(s,i*8,1)
    a=t.report()
    assert a['observed_coast']['rise_c']==3 and a['bt_slope_60s_c_min']==7.5
    assert a['observed_overshoot_c']==2
    log=PreheatLog(tmp_path)
    log.update(dict(ok=True,fresh=True,thermal_dynamics=a,state_key='PRIVATE',bt_c=202,
                    outputs=dict(heat_percent=0,fan_percent=50)))
    assert 'PRIVATE' not in log.path.read_text() and json.loads(log.path.read_text())['rows']==[[0,202,0,50]]
    t.observe(s,90,1)
    assert t.report()['observations']==1
    t.observe(s,98,2)
    assert t.report()['observations']==1
    for key,val in [('fault',True),('fresh',False),('updating',True)]:
        t.observe(dict(s,**{key:val}),105,2)
        assert not t.report()['available']
        t.observe(s,106,2)
    t.observe(dict(s,session=2),110,2)
    assert t.report()['observations']==1

def test_fit():
    model=dict(gain=4,delay=10,tau=100,verified=False)
    assert 'verified_empty_drum' not in calibration(dict(model=model))
    model['verified']=True
    assert calibration(dict(model=model))['verified_empty_drum']['time_to_63pct_s']==110
    model['tau']=0
    assert 'verified_empty_drum' not in calibration(dict(model=model))

async def test_readonly(bridge,controller):
    status=await bridge.status()
    assert status['thermal_dynamics']['available']
    detail=await bridge.thermal_dynamics()
    assert detail['thermal_dynamics']['samples'] and 'state_key' not in detail
    assert not controller.writes

async def test_detail_read_matches_revision(bridge,controller,monkeypatch):
    import pytest
    from cubean_roast_mcp.bridge import BridgeError
    controller.state['assist']={'schema':1}
    original=bridge._request
    revision=40
    async def reply(ws,request,**kw):
        if request.get('command')=='assist':
            assert request=={'command':'assist','op':'get'} and not kw.get('write')
            return dict(ok=True,epoch=16,revision=revision,assist=dict(stune=dict(tau=91),
                        model=dict(verified=True,gain=4,delay=10,tau=100),profile={'name':'private'}))
        return await original(ws,request,**kw)
    monkeypatch.setattr(bridge,'_request',reply)
    data=await bridge.thermal_dynamics()
    assert data['calibration']['stune']['tau']==91 and 'private' not in json.dumps(data)
    revision=41
    with pytest.raises(BridgeError):
        await bridge.thermal_dynamics()
    assert not controller.writes

def test_predictive_stages_and_mode_change(tmp_path):
    t = Thermal()
    log = PreheatLog(tmp_path)
    a = dict(preheating=True, target=200, predictive=True, fast=True,
             filteredRiseCMin=3.4, coastEstimateC=1.6)
    s = dict(autoControl=a,session=1,fresh=True,fault=False,updating=False,
             data=dict(Heat=30,Fan=50,Cool=0,Drum=1,BT=195))
    def record(n):
        t.observe(s,n,1)
        log.update(dict(ok=True,fresh=True,thermal_dynamics=t.report(),bt_c=195,
                        outputs=dict(heat_percent=30,fan_percent=50)))
        return json.loads(log.path.read_text())
    for i,stage in enumerate(('ramp','coast','hold','ready')):
        a['preheatPhase']=stage
        doc=record(i*8)
        assert t.report()['preheat_stage']==stage
        assert doc['predictive_rows'][i]==[stage,3.4,1.6]
        assert len(doc['rows'][i])==4
    assert len(doc['rows'])==4
    a.pop('predictive')
    doc=record(32)
    assert doc['preheat_mode']=='fast' and doc['predictive_rows']==[]
    assert len(doc['rows'])==1 and 'preheat_stage' not in t.report()
