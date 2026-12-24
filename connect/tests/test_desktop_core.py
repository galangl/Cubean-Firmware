from datetime import datetime, timedelta, timezone
from pathlib import Path
import json
import os
import subprocess
from types import SimpleNamespace
from unittest.mock import Mock

import pytest

from cubean_connect import core
from cubean_roast_mcp.bridge import Bridge, BridgeError

TUNNEL = 'tunnel_' + 'a' * 32
KEY = 'sk-test-NotARealKey_1234'


@pytest.mark.parametrize('host', ['8.8.8.8', 'example.com', 'http://192.168.8.1', '127.0.0.1',
                                 '169.254.1.1', '192.168.1.1:0', '192.168.1.1:99999', '192.168.1.1:80:1'])
def test_only_private_controller_addresses(host):
    with pytest.raises(core.ConnectError):
        core.private_host(host)


def test_saved_settings_have_no_credentials_and_round_trip(tmp_path):
    settings = core.Settings(host='192.168.8.194', tunnel_id=TUNNEL, controller_id='Cubean-test')
    settings.save(tmp_path)
    assert core.Settings.load(tmp_path) == settings
    raw = json.loads((tmp_path / 'settings.json').read_text())
    assert set(raw) == {'host', 'tunnel_id', 'controller_id', 'start_with_windows', 'connect_on_start'}
    assert not list(tmp_path.glob('*.tmp'))


def test_import_keeps_existing_tunnel_and_address(monkeypatch, tmp_path):
    app = tmp_path / 'app'
    previous = tmp_path / 'Cubean_Roast_MCP_v0.1.0'
    previous.mkdir()
    (previous / 'controller.json').write_text('{"host":"192.168.8.194"}')
    profile = tmp_path / 'AppData/tunnel-client'
    profile.mkdir(parents=True)
    (profile / 'cubean-roast.yaml').write_text('control_plane:\n  tunnel_id: "' + TUNNEL + '"\n  api_key: env:CONTROL_PLANE_API_KEY\n')
    monkeypatch.setattr(core, 'ROOT', app)
    monkeypatch.setenv('APPDATA', str(tmp_path / 'AppData'))
    imported = core.Settings.import_previous()
    assert imported.host == '192.168.8.194'
    assert imported.tunnel_id == TUNNEL


def test_discovery_is_bounded_and_skips_public_networks():
    addresses = core.discovery_addresses('192.168.8.194', ['192.168.8.2', '10.20.30.1', '8.8.8.8', '127.0.0.1'])
    assert len(addresses) == 508
    assert '192.168.8.194' in addresses
    assert not any(a.startswith(('8.', '127.')) for a in addresses)
    many = core.discovery_addresses('', ['10.1.1.1', '10.2.2.2', '10.3.3.3', '10.4.4.4'])
    assert len(many) == 762


def test_rediscovery_never_selects_another_or_ambiguous_screen():
    good = {'host': '192.168.8.195', 'controller_id': 'Cubean-saved'}
    other = {'host': '192.168.8.194', 'controller_id': 'Cubean-other'}
    assert core.same_screen([good, other], 'Cubean-saved') == good
    assert core.same_screen([other], 'Cubean-saved') is None
    assert core.same_screen([good, dict(good, host='192.168.8.196')], 'Cubean-saved') is None


def snapshot(now, **details):
    return {'ready': True, 'components': {'control-plane': {'details': {
        'last_success': now.isoformat(), 'consecutive_failures': 0, **details}}}}


def test_readiness_alone_is_not_authenticated():
    assert core.tunnel_status({'ready': True})[0] == 'waiting'


def test_only_recent_successful_poll_is_green():
    now = datetime.now(timezone.utc)
    assert core.tunnel_status(snapshot(now), now)[0] == 'good'
    assert core.tunnel_status(snapshot(now - timedelta(minutes=5)), now)[0] == 'waiting'
    assert core.tunnel_status(snapshot(now, consecutive_failures=1), now)[0] == 'waiting'
    assert core.tunnel_status(snapshot(now, last_success='invalid'), now)[0] == 'waiting'


@pytest.mark.parametrize('http_status,title', [(401, 'Key rejected'), (403, 'Access denied')])
def test_authentication_errors_override_old_success(http_status, title):
    now = datetime.now(timezone.utc)
    result = core.tunnel_status(snapshot(now, http_status=http_status, consecutive_failures=2), now)
    assert result[:2] == ('error', title)


def test_key_does_not_enter_command_arguments(monkeypatch):
    monkeypatch.setenv('OPENAI_API_KEY', 'old-private-key')
    monkeypatch.setenv('CONTROL_PLANE_BASE_URL', 'https://wrong.example')
    monkeypatch.setenv('TUNNEL_CLIENT_PROFILE', 'different-profile')
    monkeypatch.setenv('ALLOW_REMOTE_UI', 'true')
    args = core.tunnel_command(Path('tunnel-client.exe'), TUNNEL)
    env = core.clean_env(KEY)
    assert KEY not in ' '.join(args)
    assert 'env:CONTROL_PLANE_API_KEY' in args
    assert env['CONTROL_PLANE_API_KEY'] == KEY
    assert 'OPENAI_API_KEY' not in env
    assert 'CONTROL_PLANE_BASE_URL' not in env
    assert 'TUNNEL_CLIENT_PROFILE' not in env
    assert 'ALLOW_REMOTE_UI' not in env


def test_diagnostics_remove_literal_and_masked_keys():
    assert KEY not in core.redact('invalid key: ' + KEY, KEY)
    assert 'sk-' not in core.redact('invalid key: sk-proj-abc********abc')


def test_busy_port_does_not_start_or_stop_an_existing_process(monkeypatch, tmp_path):
    events = []
    manager = core.ConnectionManager(lambda *v: events.append(v), data=tmp_path)
    runner = Mock()
    monkeypatch.setattr(core.subprocess, 'Popen', runner)
    monkeypatch.setattr(core, 'port_in_use', lambda _port: True)
    manager.run(core.Settings(host='192.168.8.194', tunnel_id=TUNNEL))
    runner.assert_not_called()
    assert any(kind == 'error' and 'already running' in text for kind, text in events)


def test_read_status_only_calls_read_tool_and_hides_state_key(monkeypatch):
    request = Mock(return_value={'result': {'structuredContent': {'ok': True, 'state_key': 'opaque-internal-token', 'fresh': False}}})
    monkeypatch.setattr(core, 'request_json', request)
    assert core.read_status() == {'ok': True, 'fresh': False}
    payload = request.call_args.args[1]
    assert payload['method'] == 'tools/call'
    assert payload['params'] == {'name': 'get_roast_status', 'arguments': {}}


def test_lifecycle_starts_two_owned_processes_and_cleans_up(monkeypatch, tmp_path):
    events = []
    manager = core.ConnectionManager(lambda *v: events.append(v), data=tmp_path)
    children = []
    def spawn(args, env=None):
        p = Mock()
        p.poll.return_value = None
        p.wait.return_value = 0
        children.append((args, env, p))
        manager.children.append(p)
        return p
    monkeypatch.setattr(manager, 'spawn', spawn)
    monkeypatch.setattr(manager, 'prepare_python', lambda: Path('python.exe'))
    monkeypatch.setattr(core, 'port_in_use', lambda _port: False)
    monkeypatch.setattr(core, 'identify', lambda _host: {'host': _host, 'controller_id': 'Cubean-saved', 'version': '0.8.0-viewe-full'})
    def request(url, *args, **kwargs):
        if url.endswith('/mcp'):
            return {'result': {'serverInfo': {'name': 'Cubean Roast Control'}}}
        manager.stop_event.set()
        return snapshot(datetime.now(timezone.utc))
    monkeypatch.setattr(core, 'request_json', request)
    monkeypatch.setattr(core, 'read_status', lambda: {'ok': True, 'fresh': False})
    manager.secret = KEY
    manager.run(core.Settings(host='192.168.8.194', tunnel_id=TUNNEL))
    assert len(children) == 2
    assert '--controller-id' in children[0][0]
    assert children[1][1]['CONTROL_PLANE_API_KEY'] == KEY
    for args, _env, child in children:
        assert KEY not in ' '.join(args)
        child.terminate.assert_called_once()
    assert manager.secret == ''
    assert events[-1] == ('stopped', None)


@pytest.mark.asyncio
async def test_identity_mismatch_blocks_before_any_websocket(controller):
    bridge = Bridge(controller.host, expected_identity='Cubean-saved')
    try:
        with pytest.raises(BridgeError, match='different screen') as err:
            await bridge.status()
        assert err.value.code == 'wrong_controller'
        assert controller.requests == []
        assert controller.writes == []
    finally:
        await bridge.close()


def test_native_launcher_has_windows_gui_subsystem():
    import struct
    raw = (core.ROOT / 'CubeanConnect.exe').read_bytes()
    pe = struct.unpack_from('<I', raw, 0x3c)[0]
    assert raw[:2] == b'MZ' and raw[pe:pe+4] == b'PE\0\0'
    assert struct.unpack_from('<H', raw, pe + 4)[0] == 0x8664
    assert struct.unpack_from('<H', raw, pe + 24 + 68)[0] == 2
