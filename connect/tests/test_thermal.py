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


def _run(**data):
    return dict(dict(schema=1, calibrationSchema=2, runId=1, calibrationState='failed',
                     calibrationSeconds=1875.0, candidateReady=False, candidateSaved=False), **data)


_NOTICE = 'Unsupported response; no candidate: Held-out off RMSE 6.7500 C; maximum 4.5000 C'


async def test_fc10_legacy_failure_and_clear(bridge, controller):
    from cubean_connect.desktop import calibration_label, AMBER
    controller.version = '0.11.15-fc10-viewe-full'
    controller.state.update(running=False, assist=_run(), notice=_NOTICE)
    status = await bridge.status()
    check = status['calibration_check']
    assert 'stune' not in check and 'commanded_pulse_pct' not in check
    assert check['source'] == 'firmware_notice' and check['held_off_exceeded']
    assert check['held_off_rmse_c'] == 6.7500 and check['rmse_limit_c'] == 4.5000
    label, color = calibration_label(status)
    assert '6.75' in label and '4.50' in label and color == AMBER
    for flag in [dict(fresh=False), dict(fault=True), dict(updating=True), dict(running=True)]:
        assert not calibration_label(dict(status, **flag))[0]
    controller.state.update(assist=_run(runId=2, calibrationState='settling'))
    assert 'held_off_exceeded' not in (await bridge.status())['calibration_check']
    controller.state.pop('assist')
    assert (await bridge.status())['calibration_check'] is None
    assert not controller.writes and all(x['command']=='getData' for x in controller.requests)


async def test_stune5_plan_and_pulse_are_separate(bridge, controller):
    from cubean_connect.desktop import calibration_label, roast_state
    controller.version = '0.11.16-stune5-viewe-full'
    controller.state.update(running=False, notice=_NOTICE, assist=_run(
        calibrationState='heat_step', calibrationSeconds=74.25,
        calibrationPlan=dict(stune=True, heat=30, fan=30),
        identification=dict(pulsePercent=52, signedBaselineCMin=-0.91, evaluated=False)))
    status = await bridge.status()
    assert status['connect_version'] == '0.4.8'
    check = status['calibration_check']
    assert check['planned_heat_pct'] == 30 and check['commanded_pulse_pct'] == 52
    assert check['baseline_c_per_min'] == -0.91 and check['stune']
    assert 'held_off_rmse_c' not in check and status['outputs']['heat_percent'] == 40
    assert roast_state(status) == ('Calibrating', 74)
    assert 'sTune' in calibration_label(status)[0]
    assert not controller.writes and len(controller.requests) == 1


def test_stune5_identification_takes_priority_over_legacy_text():
    from cubean_roast_mcp.thermal import calibration_check
    run = _run(calibrationPlan=dict(stune=True, heat=52, fan=37, private='SECRET'),
               identification=dict(evaluated=True, supported=False, heldOffRmse=5.7,
                                   heldHeatRmse=2.3, rmseLimit=4.1, pulsePercent=52,
                                   signedBaselineCMin=-.82, private='SECRET'),
               model=dict(gain=4, delay=10, tau=100, verified=True))
    result = calibration(run)
    assert result['check'] == calibration_check(run, _NOTICE)
    assert result['identification']['heldHeatRmse'] == 2.3
    assert result['check']['held_off_exceeded'] and result['check']['held_off_rmse_c'] == 5.7
    assert 'verified_empty_drum' not in result and 'SECRET' not in json.dumps(result)
    run['identification']['heldOffRmse'] = 4.1
    assert 'held_off_exceeded' not in calibration_check(run, _NOTICE)


def test_unknown_or_invalid_calibration_fields_are_ignored():
    from cubean_roast_mcp.thermal import calibration_check
    for run in [None, {}, _run(calibrationSchema=3), _run(runId=True), _run(runId=0),
                _run(calibrationState=[]), _run(calibrationState='unknown')]:
        assert calibration_check(run, _NOTICE) is None
    for notice in [None, _NOTICE + ' Do something', 'non-numeric', _NOTICE.replace('6.7500','NaN')]:
        assert 'held_off_exceeded' not in calibration_check(_run(), notice)
    result = calibration(_run(identification=dict(evaluated=True, pulsePercent=0, heldOffRmse=True,
        signedBaselineCMin=float('nan'), rmseLimit=-1), calibrationPlan=dict(heat=True, stune=1)))
    assert 'commanded_pulse_pct' not in result['check'] and 'stune' not in result['check']
    assert 'held_off_exceeded' not in result['check']
    json.dumps(result, allow_nan=False)


def test_stune5_signed_bias_and_baseline_retry_evidence():
    from cubean_roast_mcp.thermal import calibration_check
    from cubean_connect.desktop import calibration_label
    run = _run(message='sTune stopped before heating', calibrationPlan=dict(stune=True),
               identification=dict(evaluated=False, pulsePercent=0,
                                   signedBaselineCMin=-0.62, baselineLimitCMin=0.15))
    check = calibration_check(run)
    assert check['baseline_trend_exceeded'] and check['baseline_limit_c_per_min'] == .15
    assert 'Export test data' in check['next_step'] and 'supervised retry' in check['next_step']
    status = dict(ok=True, fresh=True, calibration_check=check)
    assert '-0.62' in calibration_label(status)[0] and 'stabilize' in calibration_label(status)[0]
    for patch in [dict(pulsePercent=None), dict(pulsePercent=False), dict(pulsePercent=30),
                  dict(signedBaselineCMin=.15), dict(evaluated=True), dict(baselineLimitCMin=-1)]:
        trial = dict(run, identification=dict(run['identification'], **patch))
        assert 'baseline_trend_exceeded' not in calibration_check(trial)
    for patch in [dict(message='Stable baseline not established'), dict(message='Calibration safety stop'),
                  dict(calibrationPlan=dict(stune=False)),
                  dict(calibrationState='settling')]:
        assert 'baseline_trend_exceeded' not in calibration_check(dict(run, **patch))
    result = calibration(_run(identification=dict(evaluated=True, heldOffBiasC=-3.125)))
    assert result['check']['held_off_predicted_minus_measured_c'] == -3.125
    assert 'held_off_exceeded' not in result['check']
