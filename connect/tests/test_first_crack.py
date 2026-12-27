"""S31 advisory messages. Only loopback fixtures are used."""
import copy
import json

import pytest

from cubean_connect.desktop import first_crack_label, AMBER, GREEN
from cubean_roast_mcp.bridge import BridgeError

FC10 = '0.11.15-fc10-viewe-full'
CANDIDATE = dict(status='candidate', key='DO-NOT-EXPOSE', popCount=3, agreement=True,
                 firstMs=171000, alertMs=178400, sensitivity='Standard', rawOnly=False,
                 batches=8, meter=dict(stage='Both paths agree', timing='Confirm FC', percent=100))
CONTEXT = dict(btC=183.2, rorCMin=8.3, rorChangeCMin=-1.3, elapsedSec=210, heatPct=40,
               fanPct=50, drum=2, filter=5, samples=4, typicalC=185.0, gapC=1.8,
               timing='Near typical BT', audio='candidate', levelDbfs=-23, pops=3,
               requiredPops=3, settling=False, support='near_typical', driveAgeMs=7600,
               sinceDrySec=50, pressurePa=-42, agtron=77.1, opticalCrack=418, opticalRate=2.5)


@pytest.mark.parametrize('sensitivity', ['Standard', 'Sensitive', 'Strict'])
async def test_candidate_is_unmarked_and_read_only(controller, bridge, sensitivity):
    controller.version = FC10
    controller.state['firstCrack'] = dict(CANDIDATE, sensitivity=sensitivity, context=dict(
        CONTEXT, key='DO-NOT-EXPOSE', private='DO-NOT-EXPOSE'))
    before = copy.deepcopy(controller.state)
    status = await bridge.status()
    fc = status['first_crack']
    assert status['connect_version'] == '0.4.12' and status['events_seconds']['FC_START'] == -1
    assert fc['sensitivity'] == sensitivity and fc['advisory_only'] and fc['status'] == 'candidate'
    assert (fc['first_pop_ms'], fc['alert_ms'], fc['pop_count']) == (171000, 178400, 3)
    assert fc['paths_agree'] and fc['meter']['evidence_percent'] == 100
    assert fc['context'] == dict(
        bt_c=183.2, ror_c_per_min=8.3, ror_change_15s_c_per_min=-1.3, elapsed_seconds=210,
        heat_percent=40, fan_percent=50, drum=2, filter=5, reference_batches=4,
        typical_c=185.0, typical_minus_bt_c=1.8, timing='Near typical BT',
        audio='candidate', level_dbfs=-23, pops=3, required_pops=3, settling=False,
        support='near_typical', drive_age_ms=7600, since_dry_seconds=50,
        pressure_pa=-42, agtron=77.1, optical_crack_signal=418, optical_rate=2.5)
    assert 'DO-NOT-EXPOSE' not in json.dumps(status)
    label, color = first_crack_label(status)
    assert 'Possible first crack' in label and '3 pops' in label and color == AMBER
    assert 'Alert 02:58' in label
    assert before == controller.state and not controller.writes
    assert [r['command'] for r in controller.requests] == ['getData']


@pytest.mark.parametrize('version', ['0.11.13-stune4-fc9-viewe-full', '0.11.14-pre1-viewe-full', FC10])
async def test_clear_and_mark_are_separate(controller, bridge, version):
    controller.version = version
    controller.state['firstCrack'] = dict(CANDIDATE, popCount=2, agreement=False)
    fc = (await bridge.status())['first_crack']
    assert fc['pop_count'] == 2 and 'context' not in fc and not fc['paths_agree']
    controller.state['firstCrack'] = dict(status='settling')
    cleared = await bridge.status()
    assert 'pop_count' not in cleared['first_crack'] and 'Possible' not in first_crack_label(cleared)[0]
    controller.state['events'][2] = 207
    controller.state['firstCrack'] = dict(status='marked')
    status = await bridge.status()
    assert first_crack_label(status) == ('First crack marked at 03:27', GREEN)
    assert not controller.writes


@pytest.mark.parametrize('changes', [dict(fresh=False), dict(updating=True), dict(running=False),
                                     dict(fault=True), dict(events=[0, 160, 201, -1, -1, -1]),
                                     dict(events=[0, 160, -1, -1, -1, 207])])
async def test_unusable_state_hides_candidate(controller, bridge, changes):
    controller.state.update(changes, firstCrack=dict(CANDIDATE, context=CONTEXT))
    status = await bridge.status()
    assert status['first_crack'] == {'status': 'paused'}
    assert 'Possible' not in first_crack_label(status)[0]
    assert not controller.writes


@pytest.mark.parametrize('value', [None, {}, False, [], {'status': []}, {'status': 'marked'},
                                   dict(CANDIDATE, firstMs=178401), dict(CANDIDATE, alertMs=211000),
                                   dict(CANDIDATE, firstMs=True), dict(CANDIDATE, alertMs='100')])
async def test_optional_data_does_not_break_bt(controller, bridge, value):
    controller.state['firstCrack'] = value
    status = await bridge.status()
    assert status['bt_c'] == 183.2 and status['first_crack']['status'] in ('not_reported', 'invalid')
    assert status['state_key'] and not controller.writes


async def test_absent_context_is_not_reused(controller, bridge):
    controller.state['firstCrack'] = dict(CANDIDATE, context=CONTEXT)
    assert (await bridge.status())['first_crack']['status'] == 'candidate'
    controller.state.pop('firstCrack')
    controller.state['session'] += 1
    status = await bridge.status()
    assert status['first_crack'] == {'status': 'not_reported'}
    assert not first_crack_label(status)[0] and not controller.writes


async def test_malformed_fields_are_dropped_individually(controller, bridge):
    controller.state['firstCrack'] = dict(status='listening', meter={'percent': 999, 'stage': {}},
        context=dict(btC=183.2, heatPct=True, fanPct=-1, pressurePa=2001, opticalRate=-1,
                     agtron=201, opticalCrack=False, levelDbfs=3, audio=['unexpected'],
                     drum=1, filter=6, support='near_typical', timing='unexpected', pops=0))
    fc = (await bridge.status())['first_crack']
    assert fc['context'] == {'bt_c': 183.2, 'pops': 0} and 'meter' not in fc
    assert not controller.writes


async def test_stale_candidate_is_not_replayed_after_timeout(controller, bridge):
    controller.state['firstCrack'] = dict(CANDIDATE, context=CONTEXT)
    assert (await bridge.status())['first_crack']['status'] == 'candidate'
    controller.hold_reads = True
    bridge.timeout = .05
    with pytest.raises(BridgeError) as error:
        await bridge.status()
    assert error.value.code == 'unavailable' and not first_crack_label(error.value.result())[0]
    controller.release_read.set()
    controller.state['firstCrack'] = dict(status='listening')
    bridge.timeout = .8
    fresh = await bridge.status()
    assert 'context' not in fresh['first_crack'] and 'alert_ms' not in fresh['first_crack']
    assert not controller.writes


@pytest.mark.parametrize('support', ['collecting', 'near_typical', 'audio_only',
    'early_for_history', 'above_typical', 'check_mic', 'drive_change', 'unstable_ror'])
async def test_acoustic_window_reports_context_without_a_mark(controller, bridge, support):
    controller.version = FC10
    controller.state['firstCrack'] = dict(status='listening', sensitivity='Strict',
        context=dict(CONTEXT, support=support, audio='listening', pops=1))
    result = await bridge.status()
    ctx = result['first_crack']['context']
    assert ctx['support'] == support and ctx['pops'] == 1 and ctx['audio'] == 'listening'
    label, _ = first_crack_label(result)
    assert '1 pop' in label and 'Strict' in label and 'Alert' not in label
    assert result['events_seconds']['FC_START'] == -1 and not controller.writes
