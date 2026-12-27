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
    a['quickPI']=True
    doc=record(40)
    assert doc['preheat_mode']=='quick_pi' and doc['predictive_rows']==[['ready',3.4,1.6]]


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
    assert status['connect_version'] == '0.4.12'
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


_FC10 = '0.11.15-fc10-viewe-full'
_STUNE5 = '0.11.16-stune5-viewe-full'
_STUNE6 = '0.11.17-stune6-viewe-full'
_REVIEW = 'Verification unavailable; cooling: Review 300.1 s; limit 300 s'


def _review(**changes):
    return _run(**dict(dict(calibrationState='review_verification', candidateReady=True,
                      phaseRemaining=157, canVerify=True, busy=True, calibrationPlan=dict(stune=True),
                      identification=dict(evaluated=True, supported=True, reviewExpired=False),
                      model=dict(verified=False, verificationPeak=0)), **changes))


async def test_stune6_review_live_and_stale(bridge, controller):
    from cubean_connect.desktop import calibration_label, AMBER
    controller.version = _STUNE6
    s = controller.state
    s['data'].update(Heat=0)
    s.update(running=False, assist=_review())
    status = await bridge.status()
    check = status['calibration_check']
    assert check['review_required'] and check['candidate_ready'] and check['can_verify']
    assert check['phase_remaining_s'] == 157 and 'explicit confirmation' in check['next_step']
    label, color = calibration_label(status)
    assert 'REVIEW REQUIRED' in label and '157 s' in label and 'starts heat' in label and color == AMBER
    assert 'Review promptly' in check['next_step']
    s['assist']['canVerify'] = False
    status = await bridge.status()
    assert not status['calibration_check']['can_verify'] and 'Verify unavailable' in calibration_label(status)[0]
    s['assist']['canVerify'] = True
    for change in [dict(fresh=False), dict(fault=True), dict(updating=True), dict(running=True),
                   dict(pid=True), dict(canControl=False), dict(autoControl=dict(active=True)),
                   dict(data=dict(s['data'], Heat=1)), dict(data=dict(s['data'], Drum=0)),
                   dict(data=dict(s['data'], Cool=100))]:
        before = s.copy()
        s.update(change)
        status = await bridge.status()
        assert not status['calibration_check']['can_verify']
        assert 'REVIEW REQUIRED' not in calibration_label(status)[0]
        s.update(before)
    for change in [dict(phaseRemaining=0), dict(phaseRemaining=True), dict(phaseRemaining=-1),
                   dict(phaseRemaining=901), dict(candidateReady=1), dict(candidateSaved=True),
                   dict(identification=dict(evaluated=True,supported=False)),
                   dict(calibrationState='verifying'), dict(calibrationState='failed')]:
        s['assist'] = _review(**change)
        status = await bridge.status()
        assert not status['calibration_check']['can_verify']
        assert 'review_required' not in status['calibration_check']
    assert not controller.writes and all(x['command'] == 'getData' for x in controller.requests)


def test_review_alert_once_and_clear_on_stall_or_disconnect():
    from unittest.mock import Mock
    from cubean_connect.desktop import Desktop
    ui = Desktop.__new__(Desktop)
    ui.root = Mock()
    ui.crack_line = Mock()
    ui.review_timer = ui.announced_review = None
    check = dict(run_id=1, phase='review_verification', review_required=True, candidate_ready=True,
                 phase_remaining_s=32, can_verify=True)
    packet = dict(ok=True, fresh=True, calibration_check=check)
    ui.show_advisory(packet)
    assert ui.root.after.call_args.args[0] == 12000
    check['phase_remaining_s'] = 5
    ui.show_advisory(packet)
    ui.root.bell.assert_called_once()
    assert ui.root.after.call_args.args[0] == 5000
    ui.root.after.call_args.args[1]()
    assert 'REVIEW REQUIRED' not in ui.crack_line.configure.call_args.kwargs['text']
    ui.show_advisory(dict(packet, boot_id='new'))
    assert ui.root.bell.call_count == 2
    ui.show_advisory({})
    assert ui.crack_line.configure.call_args.kwargs['text'] == '' and ui.review_timer is None
    # Companion without the new fields cannot claim verification eligibility.
    ui.show_advisory(dict(packet, calibration_check=dict(phase='review_verification')))
    assert 'REVIEW REQUIRED' not in ui.crack_line.configure.call_args.kwargs['text']


def _expired_run(**changes):
    return _review(**dict(dict(calibrationState='failed', candidateReady=False, phaseRemaining=0,
                           canVerify=False, busy=False, message='Review expired. No verification or save.',
                           identification=dict(evaluated=True, supported=True, reviewExpired=True)), **changes))


async def test_stune6_review_expiry_detail_and_status(bridge, controller, monkeypatch):
    from cubean_connect.desktop import calibration_label
    controller.version = _STUNE6
    controller.state.update(running=False, assist=_expired_run())
    async def read_detail(state):
        return state['assist']
    monkeypatch.setattr(bridge, '_profile_detail', read_detail)
    status = await bridge.status()
    check = status['calibration_check']
    assert check['review_expired'] and 'Export test data' in check['next_step']
    assert 'review expired' in calibration_label(status)[0] and not check['can_verify']
    detail = (await bridge.thermal_dynamics())['calibration']
    assert detail['identification']['reviewExpired'] is True and detail['check'] == check
    assert 'verified_empty_drum' not in detail and not controller.writes


def test_review_timeout_requires_consistent_evidence():
    from cubean_roast_mcp.thermal import calibration_check
    run = _expired_run()
    for change in [dict(calibrationState='cooling'), dict(message='Verification timed out; settings restored'),
                   dict(identification=dict(run['identification'], reviewExpired=1)),
                   dict(identification=dict(run['identification'], supported=False)),
                   dict(model=dict(verified=False, verificationPeak=72)),
                   dict(candidateReady=True), dict(canVerify=True), dict(candidateSaved=True)]:
        assert 'review_expired' not in calibration_check(dict(run, **change), _REVIEW, firmware=_STUNE6)
    run['identification'].update(heldOffRmse=7, rmseLimit=6)
    check = calibration_check(run, _REVIEW, firmware=_STUNE6)
    assert 'review_expired' not in check and check['held_off_exceeded']


def test_legacy_review_uses_only_exact_failure_for_that_version():
    from cubean_roast_mcp.thermal import calibration_check
    old = _expired_run(message='Verification unavailable; cooling',
                       identification=dict(evaluated=True, supported=True))
    assert calibration_check(old, _REVIEW, firmware=_STUNE5)['review_expired']
    assert 'review_expired' not in calibration_check(old, _REVIEW, firmware=_STUNE6)
    detail = dict(old, failedChecks=['Review 300.0 s; limit 300 s'])
    assert calibration(detail, firmware=_STUNE5)['check']['review_expired']
    detail['failedChecks'].append('Verification start 91.00 C; need <= 88.00 C')
    assert 'review_expired' not in calibration_check(detail, _REVIEW, firmware=_STUNE5)
    for notice in [None, 5, _REVIEW + '\n', _REVIEW + ' Start now', _REVIEW.replace('300.1', '299.9'),
                   _REVIEW.replace('Review', 'Verification'), _REVIEW.replace('300 s', '400 s')]:
        assert 'review_expired' not in calibration_check(old, notice, firmware=_STUNE5)
    old['identification']['reviewExpired'] = False
    assert 'review_expired' not in calibration_check(old, _REVIEW, firmware=_STUNE5)
    old.pop('identification')
    assert calibration_check(old, _REVIEW, firmware=_FC10)['review_expired']
    assert 'review_expired' not in calibration_check(old, _REVIEW, firmware=_STUNE5)

def test_quick_pi_mode():
    t=Thermal()
    s=dict(autoControl=dict(preheating=True,target=200,quickPI=True,fast=True,
                           preheatPhase='coast',filteredRiseCMin=2,coastEstimateC=1),
           session=1,fresh=True,fault=False,updating=False,
           data=dict(Heat=30,Fan=30,Cool=0,Drum=1,BT=190))
    t.observe(s,1,1)
    assert t.report()['preheat_mode']=='quick_pi'
    assert t.report()['preheat_stage']=='coast'
