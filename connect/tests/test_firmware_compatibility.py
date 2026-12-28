"""Firmware recognition regression tests; all HTTP/WebSocket traffic is loopback."""
import copy

import pytest
from aiohttp import web
from aiohttp.test_utils import TestServer

from cubean_connect import core
from cubean_roast_mcp import arc_supervision
from cubean_roast_mcp.bridge import Bridge, BridgeError
from cubean_roast_mcp.firmware import full_version, reported_version, supports_full
from cubean_roast_mcp.roast_files import Files

FC = [f'0.11.2-fc{i}-viewe-full' for i in range(1, 5)]
KNOWN = [f'0.11.{tag}-viewe-full' for tag in
         ('9-fc6', '9-fc6-web1', '10-stune1', '10-stune2', '10-stune3', '10-stune4', '11-fc7', '12-fc8', '13-stune4-fc9', '14-pre1', '15-fc10', '16-stune5', '17-stune6', '18-stune7', '19-stune8', '20-stune9', '21-stune9-obs','22-stune9-hd')]
SUPPORTED = [*KNOWN, '0.8.0-viewe-full', '0.9.4-viewe-full', '0.10.0-viewe-full',
             '0.11.1-viewe-full', *FC, '0.11.3-viewe-full', '0.11.10-viewe-full']
REJECTED = ['0.11.17-stune6-viewe-lite', '0.11.17-stune5-viewe-full', '0.11.16-stune6-viewe-full',
            '0.11.16-stune5-viewe-lite', '0.11.16-stune4-viewe-full',
            '0.11.14-fc10-viewe-full', '0.11.15-fc10-viewe-lite',
            '0.11.15-fc11-viewe-full', '0.11.10-stune5-viewe-full', '0.11.10-stune1-viewe-lite',
            '0.11.9-stune1-viewe-full', '0.11.11-fc8-viewe-full',
            '0.7.9-viewe-full', '0.7.2-viewe-mcp', '0.11.3-viewe',
            '0.11.3-waveshare-full', '0.11.2-fc5-viewe-full',
            '0.11.2-debug-viewe-full', '0.7.2-fc4-viewe-full',
            '0.11.2-fc4-viewe-full-extra', '0.11.3-viewe-full\n',
            '0.１１.3-viewe-full', '', None, 113, {'version': '0.11.3-viewe-full'}]


@pytest.mark.parametrize('version', SUPPORTED)
def test_desktop_accepts_releases_and_reports_exact_version(monkeypatch, version):
    calls = []
    def network(url, **kwargs):
        calls.append(url)
        return {'version': version, 'ap': 'Cubean-fixture'}
    monkeypatch.setattr(core, 'request_json', network)
    assert core.identify('192.168.8.194') == {
        'host': '192.168.8.194', 'version': version, 'controller_id': 'Cubean-fixture'}
    assert calls == ['http://192.168.8.194/api/network']


@pytest.mark.parametrize('version', REJECTED)
def test_desktop_rejects_wrong_board_layout_or_unknown_build(monkeypatch, version):
    monkeypatch.setattr(core, 'request_json', lambda *a, **k: {'version': version, 'ap': 'Cubean-fixture'})
    with pytest.raises(core.ConnectError) as error:
        core.identify('192.168.8.194')
    if isinstance(version, str):
        assert 'Screen at 192.168.8.194 reports ' in str(error.value)
        assert reported_version(version) in str(error.value)


@pytest.mark.parametrize('version', SUPPORTED)
async def test_bridge_connects_reads_and_does_not_adjust(bridge, controller, version):
    controller.version = version
    before = copy.deepcopy(controller.state)
    status = await bridge.status()
    assert status['ok'] and status['firmware'] == version and status['bt_c'] == 183.2
    assert controller.state == before and controller.writes == []
    assert controller.requests and all(q['command'] == 'getData' for q in controller.requests)


@pytest.mark.parametrize('version', REJECTED)
async def test_bridge_rejects_before_opening_control_socket(bridge, controller, version):
    controller.version = version
    with pytest.raises(BridgeError) as error:
        await bridge.status()
    assert error.value.code == 'unsupported_firmware'
    assert reported_version(version) in str(error.value)
    assert not controller.requests and not controller.writes and not controller.sockets


@pytest.mark.parametrize('version', [*KNOWN, *FC, '0.11.3-viewe-full'])
def test_arc_retains_its_protocol_gate(version):
    assert arc_supervision.supported({'assist': {'schema': 1, 'arc': {}}}, version)
    for state in [{}, {'assist': {}}, {'assist': {'schema': 2, 'arc': {}}},
                  {'assist': {'schema': 1}}, {'assist': {'schema': 1, 'arc': None}}]:
        assert not arc_supervision.supported(state, version)
    assert not arc_supervision.supported({'assist': {'schema': 1, 'arc': {}}}, '0.9.4-viewe-full')


@pytest.mark.parametrize('version,feature,boot,expected', [
    *((v, True, '1234567890abcdef', True) for v in [*KNOWN, *FC, '0.11.3-viewe-full']),
    ('0.11.2-fc4-viewe-full', False, '1234567890abcdef', False),
    ('0.11.2-fc4-viewe-full', True, 'bad-boot', False),
    ('0.9.3-viewe-full', True, '1234567890abcdef', False),
    ('0.11.2-debug-viewe-full', True, '1234567890abcdef', False),
])
async def test_roast_file_read_accepts_fc_with_capability_and_boot(version, feature, boot, expected):
    requests = []
    async def network(request):
        requests.append((request.method, request.path))
        return web.json_response({'ap': 'chosen', 'version': version, 'roastFiles': feature, 'bootId': boot})
    async def read(request):
        requests.append((request.method, request.path))
        return web.Response(body=b'{"fixture":true}')
    app = web.Application()
    app.router.add_get('/api/network', network)
    app.router.add_get('/api/roast-files', read)
    async with TestServer(app) as server:
        bridge = Bridge(f'127.0.0.1:{server.port}', expected_identity='chosen')
        try:
            if expected:
                result = await Files(bridge).read('roast.json')
                assert result['json_text'] == '{"fixture":true}'
                assert requests == [('GET', '/api/network'), ('GET', '/api/roast-files')]
            else:
                with pytest.raises(BridgeError) as error:
                    await Files(bridge).read('roast.json')
                assert error.value.code == 'unsupported_firmware'
                assert requests == [('GET', '/api/network')]
        finally:
            await bridge.close()


def test_version_comparison_and_diagnostics_are_bounded():
    assert full_version('0.11.2-fc4-viewe-full') == (0, 11, 2)
    assert supports_full('0.11.3-viewe-full', (0, 10, 0))
    assert not supports_full('0.9.9-viewe-full', (0, 10, 0))
    assert not supports_full('1' * 4096 + '.0.0-viewe-full')
    assert '\n' not in reported_version('broken\nversion\x1b')
    assert len(reported_version('x' * 4096)) < 100
