import asyncio
import pytest
from cubean_roast_mcp.bridge import BridgeError, validate_host


async def test_status_is_live_and_read_only(bridge, controller):
    state = await bridge.status()
    assert state['bt_c'] == 183.2
    assert state['outputs']['heat_percent'] == 40
    assert state['temperature_units'] == 'C'
    assert state['state_key']
    assert not controller.writes
    controller.state['fresh'] = False
    controller.state['data']['BT'] = -1
    stale = await bridge.status()
    assert stale['bt_c'] is None and stale['ror_c_per_min'] is None


@pytest.mark.parametrize('action,value,wire', [
    ('setHeat', 55, {'command':'setHeat','value':55}),
    ('setFan', 65, {'command':'setFan','value':65}),
    ('setDrum', False, {'command':'setDrum','value':0}),
    ('setDrum', True, {'command':'setDrum','value':100}),
    ('setCool', True, {'command':'setCool','value':100}),
    ('automatic', False, {'command':'automatic','value':False}),
    ('automatic', True, {'command':'automatic','value':True}),
    ('preheat', 200, {'command':'preheat','value':200.0}),
    ('setTarget', 195.5, {'command':'setTarget','value':195.5}),
    ('mark', 'CHARGE', {'command':'mark','event':'CHARGE'}),
    ('mark', 'DRY_END', {'command':'mark','event':'DRY'}),
    ('mark', 'FC_START', {'command':'mark','event':'FCs'}),
    ('mark', 'FC_END', {'command':'mark','event':'FCe'}),
    ('mark', 'SC_START', {'command':'mark','event':'SCs'}),
    ('mark', 'DROP', {'command':'mark','event':'DROP'}),
])
async def test_command_mapping_and_revision(bridge, controller, action, value, wire):
    if value == 'CHARGE':
        controller.version = '0.11.10-stune4-viewe-full'
    key = (await bridge.status())['state_key']
    response = await bridge.adjust(action, value, key)
    assert response['outcome'] == 'accepted' and response['state']['state_key'] != key
    assert len(controller.writes) == 1
    assert {k:v for k,v in controller.writes[0].items() if k != 'id'} == dict(wire, epoch=16, revision=40)
    with pytest.raises(BridgeError, match='state key'):
        await bridge.adjust(action, value, key)
    assert len(controller.writes) == 1


@pytest.mark.parametrize('action,value', [('setHeat',101),('setFan',-1),('setHeat',True),('setFan',12.5),
    ('setHeat','50'),('setDrum',1),('automatic','true'),('preheat',79),('preheat',221),
    ('preheat',float('nan')),('setTarget',float('inf')),('setTarget',0),('mark','BOGUS'),('off',0)])
async def test_invalid_values_never_send(bridge, controller, action, value):
    with pytest.raises(BridgeError) as error:
        await bridge.adjust(action, value, 'invalid')
    assert error.value.code == 'invalid_input'
    assert not controller.requests


@pytest.mark.parametrize('change', ['revision','epoch','session','event','running'])
async def test_local_edits_invalidate_pending_adjustment(bridge, controller, change):
    key = (await bridge.status())['state_key']
    if change == 'revision': controller.state['controlRevision'] += 1
    elif change == 'epoch': controller.state['controlEpoch'] += 1
    elif change == 'session': controller.state['session'] += 1
    elif change == 'event': controller.state['events'][2] = 210
    else: controller.state['running'] = False
    with pytest.raises(BridgeError) as error:
        await bridge.adjust('setHeat', 80, key)
    assert error.value.code == 'controls_changed'
    assert not controller.writes


async def test_firmware_rejects_race_after_preflight(bridge, controller):
    key = (await bridge.status())['state_key']
    controller.before_write = lambda c: c.state.update(controlRevision=41)
    with pytest.raises(BridgeError) as error:
        await bridge.adjust('setHeat', 80, key)
    assert error.value.outcome == 'rejected'
    assert controller.state['data']['Heat'] == 40


async def test_state_key_expires(bridge, controller):
    now = [100.0]
    bridge.clock = lambda: now[0]
    key = (await bridge.status())['state_key']
    now[0] += 31
    with pytest.raises(BridgeError) as error:
        await bridge.adjust('setHeat', 80, key)
    assert error.value.code == 'stale_state' and not controller.writes


async def test_reconnect_does_not_reuse_state_or_replay(bridge, controller):
    key = (await bridge.status())['state_key']
    await bridge._ws.close()
    with pytest.raises(BridgeError) as error:
        await bridge.adjust('setHeat', 80, key)
    assert error.value.code == 'stale_state'
    assert not controller.writes
    assert (await bridge.status())['connected']


async def test_lost_ack_is_unknown_and_not_resent(bridge, controller):
    key = (await bridge.status())['state_key']
    controller.lose_ack = True
    with pytest.raises(BridgeError) as error:
        await bridge.adjust('setHeat', 60, key)
    assert error.value.code == 'outcome_unknown' and error.value.outcome == 'unknown'
    assert controller.state['data']['Heat'] == 60
    controller.lose_ack = False
    assert (await bridge.status())['outputs']['heat_percent'] == 60
    assert len(controller.writes) == 1


async def test_accepted_command_with_failed_readback(bridge, controller):
    key = (await bridge.status())['state_key']
    controller.fail_readback = True
    response = await bridge.adjust('setFan', 60, key)
    assert response['outcome'] == 'accepted' and response['state'] is None
    assert response['readback_available'] is False and len(controller.writes) == 1


async def test_blocked_control_does_not_write(bridge, controller):
    key = (await bridge.status())['state_key']
    controller.state.update(canControl=False, fault=True, fresh=False, controlBlock='Waiting for healthy BT')
    with pytest.raises(BridgeError) as error:
        await bridge.adjust('setHeat', 80, key)
    assert error.value.code == 'control_blocked'
    assert not controller.writes
    stopped = await bridge.emergency()
    assert stopped['ok'] and controller.state['data']['Heat'] == 0
    assert controller.state['running'] is True  # STOP isn't DROP
    assert 'epoch' not in controller.writes[-1]


async def test_stop_bypasses_pending_read_and_cancels_adjustment(bridge, controller):
    key = (await bridge.status())['state_key']
    controller.hold_reads = True
    pending = asyncio.create_task(bridge.adjust('setHeat', 80, key))
    await asyncio.wait_for(controller.read_entered.wait(), .5)
    response = await asyncio.wait_for(bridge.emergency(), .5)
    assert response['ok'] and not pending.done()
    controller.release_read.set()
    with pytest.raises(BridgeError):
        await pending
    assert [r['command'] for r in controller.writes] == ['stop']


async def test_cancel_preheat_retains_fans(bridge, controller):
    response = await bridge.emergency('cancelPreheat')
    assert response['ok'] and controller.state['data']['Heat'] == 0
    assert controller.state['data']['Fan'] == 50 and controller.state['data']['Drum'] == 100


async def test_history_paging_bounded_and_new_roast_reset(bridge, controller):
    controller.samples = [[i, 170.0, None, 30, 50] for i in range(3601)]
    data = await bridge.recent_data(120)
    assert data['total_available'] == 3601 and len(data['samples']) == 120
    assert data['samples'][0][0] == 3481
    assert len(controller.requests) == 16
    controller.state['session'] += 1
    controller.samples = [[0, 150, 2, 40, 50]]
    data = await bridge.recent_data()
    assert data['samples'] == controller.samples and data['total_available'] == 1
    assert not controller.writes


async def test_history_session_change_mid_fetch_rejected(bridge, controller):
    controller.samples *= 4
    def reset(c):
        c.state['session'] += 1
        c.samples = [[0,150,2,40,50]]
        c.after_read = None
    controller.after_read = reset
    with pytest.raises(BridgeError) as error:
        await bridge.recent_data()
    assert error.value.code == 'history_changed'


@pytest.mark.parametrize('version',['0.7.2-viewe','0.7.1-viewe-mcp','0.5.2','nonsense'])
async def test_unsupported_firmware_is_read_only(bridge, controller, version):
    controller.version = version
    with pytest.raises(BridgeError) as error:
        await bridge.status()
    assert error.value.code == 'unsupported_firmware' and not controller.requests


async def test_bad_telemetry_invalidates_state(bridge, controller):
    key = (await bridge.status())['state_key']
    controller.bad_reply = True
    with pytest.raises(BridgeError) as error:
        await bridge.adjust('setHeat', 60, key)
    assert error.value.code == 'invalid_telemetry' and not controller.writes
    assert not bridge._tickets


@pytest.mark.parametrize('host',['8.8.8.8','http://192.168.1.1','192.168.1.1/path','169.254.169.254','example.com','192.168.1.1:99999','192.168.1.1@evil'])
def test_host_is_fixed_private_address(host):
    with pytest.raises(ValueError):
        validate_host(host)


async def test_parallel_writes_cannot_reuse_key(bridge, controller):
    key = (await bridge.status())['state_key']
    results = await asyncio.gather(bridge.adjust('setHeat',55,key), bridge.adjust('setFan',60,key), return_exceptions=True)
    assert sum(isinstance(r,BridgeError) for r in results) == 1
    assert len(controller.writes) == 1


async def test_read_timeout_invalidates_keys_without_commands(bridge, controller):
    await bridge.status()
    controller.hold_reads = True
    bridge.timeout = .05
    with pytest.raises(BridgeError) as error:
        await bridge.status()
    assert error.value.code == 'unavailable' and not bridge._tickets
    assert not controller.writes


async def test_stop_lost_ack_reports_unknown_once(bridge, controller):
    controller.lose_ack = True
    with pytest.raises(BridgeError) as error:
        await bridge.emergency()
    assert error.value.outcome == 'unknown'
    assert controller.state['data']['Heat'] == 0
    assert len(controller.writes) == 1


async def test_long_elapsed_time_does_not_invalidate_real_telemetry(bridge, controller):
    controller.state['elapsed'] = 3800
    controller.state['events'][-1] = 3800
    controller.samples = [[3799, 150.0, None, 0, 100]]
    assert (await bridge.status())['elapsed_seconds'] == 3800
    assert (await bridge.recent_data())['samples'][0][0] == 3799
