import asyncio
from contextlib import asynccontextmanager
from pathlib import Path
import socket
import sys
import httpx
import pytest
import pytest_asyncio
import uvicorn
from mcp import ClientSession, StdioServerParameters
from mcp.client.stdio import stdio_client
from mcp.client.streamable_http import streamable_http_client
from cubean_roast_mcp.server import create_server


@pytest_asyncio.fixture
async def endpoint(bridge):
    sock = socket.socket()
    sock.bind(('127.0.0.1', 0))
    port = sock.getsockname()[1]
    server = create_server(bridge, port)
    app = server.streamable_http_app()
    uv = uvicorn.Server(uvicorn.Config(app, log_level='error', lifespan='on'))
    task = asyncio.create_task(uv.serve(sockets=[sock]))
    try:
        async with asyncio.timeout(3):
            while not uv.started:
                if task.done():
                    await task
                await asyncio.sleep(.01)
        yield f'http://127.0.0.1:{port}/mcp'
    finally:
        uv.should_exit = True
        await asyncio.wait_for(task, 3)
        sock.close()


@asynccontextmanager
async def client(url):
    async with httpx.AsyncClient(trust_env=False) as http:
        async with streamable_http_client(url, http_client=http) as (read, write, _):
            async with ClientSession(read, write) as session:
                await session.initialize()
                yield session


async def test_real_http_tool_discovery_and_control(endpoint, controller):
    async with client(endpoint) as session:
        tools = {t.name:t for t in (await session.list_tools()).tools}
        assert {'stage_roast_profile','start_empty_drum_calibration','list_roast_history','get_learning_candidates'} <= set(tools)
        assert len(tools) >= 32
        assert tools['get_roast_status'].annotations.readOnlyHint
        assert not tools['set_heat'].annotations.readOnlyHint
        assert tools['set_heat'].annotations.destructiveHint
        assert tools['stop_and_cool'].annotations.idempotentHint
        assert 'expected_state' in tools['set_heat'].inputSchema['required']
        assert tools['start_preheat'].inputSchema['properties']['target_c']['default'] == 200
        assert not controller.requests  # Discovery/import has no roaster side effects.
        status = await session.call_tool('get_roast_status', {})
        assert not status.isError
        key = status.structuredContent['state_key']
        changed = await session.call_tool('set_heat', {'percent':55, 'expected_state':key})
        assert not changed.isError and changed.structuredContent['outcome'] == 'accepted'
        assert controller.state['data']['Heat'] == 55
        replay = await session.call_tool('set_heat', {'percent':70, 'expected_state':key})
        assert replay.isError and replay.structuredContent['code'] == 'stale_state'
        assert len(controller.writes) == 1
        actions = await session.call_tool('get_recent_control_actions', {})
        assert actions.structuredContent['actions'][0]['value'] == 55


async def test_http_keys_work_across_separate_mcp_connections(endpoint, controller):
    async with client(endpoint) as session:
        key = (await session.call_tool('get_roast_status', {})).structuredContent['state_key']
    async with client(endpoint) as session:
        result = await session.call_tool('set_fan', {'percent':60,'expected_state':key})
        assert not result.isError and controller.state['data']['Fan'] == 60


async def test_desktop_status_monitor_is_read_only(endpoint, controller, monkeypatch):
    from cubean_connect import core
    from urllib.parse import urlsplit
    monkeypatch.setattr(core, 'MCP_PORT', urlsplit(endpoint).port)
    await asyncio.to_thread(core.request_json, endpoint, {'jsonrpc': '2.0', 'id': 1,
        'method': 'initialize', 'params': {'protocolVersion': '2025-11-25', 'capabilities': {},
        'clientInfo': {'name': 'Cubean Connect test', 'version': 'test'}}})
    for _ in range(2):
        result = await asyncio.to_thread(core.read_status)
        assert result['ok'] and result['bt_c'] == 183.2
        assert 'state_key' not in result
    assert controller.writes == []
    assert all(r['command'] == 'getData' for r in controller.requests)


async def test_official_client_accepts_desktop_arguments(endpoint, controller, monkeypatch):
    from cubean_connect import core
    from urllib.parse import urlsplit
    binary = Path('/tmp/cubean-tunnel-linux/tunnel-client')
    if not binary.exists():
        pytest.skip('Optional official Linux tunnel binary not installed')
    monkeypatch.setattr(core, 'MCP_PORT', urlsplit(endpoint).port)
    args = core.tunnel_command(binary, 'tunnel_' + 'a' * 32)
    args[1] = 'doctor'
    process = await asyncio.create_subprocess_exec(*args, env=core.clean_env('sk-test-only-no-account'),
        stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.STDOUT)
    output, _ = await asyncio.wait_for(process.communicate(), 15)
    assert process.returncode == 0, output.decode()
    assert b'RESULT ok' in output
    assert controller.writes == []


@pytest.mark.parametrize('tool,args', [
    ('set_heat', {'percent':True}), ('set_heat', {'percent':'50'}),
    ('set_fan', {'percent':50.1}), ('set_fan', {'percent':101}),
    ('set_cooling', {'enabled':1}), ('set_drum', {'enabled':'false'}),
    ('start_preheat', {'target_c':True}), ('start_preheat', {'target_c':250}),
    ('set_temperature_target', {'target_c':'200'}),
    ('mark_roast_event', {'event':'BOGUS'}),
])
async def test_http_schema_rejects_coercion(endpoint, controller, tool, args):
    async with client(endpoint) as session:
        key = (await session.call_tool('get_roast_status', {})).structuredContent['state_key']
        result = await session.call_tool(tool, dict(args, expected_state=key))
        assert result.isError and not controller.writes


async def test_http_lost_ack_is_mcp_error_not_success(endpoint, controller):
    async with client(endpoint) as session:
        key = (await session.call_tool('get_roast_status', {})).structuredContent['state_key']
        controller.lose_ack = True
        result = await session.call_tool('set_heat', {'percent':61, 'expected_state':key})
        assert result.isError and result.structuredContent['outcome'] == 'unknown'
        assert len(controller.writes) == 1


async def test_dns_rebinding_protection(endpoint):
    async with httpx.AsyncClient(trust_env=False) as client:
        host_response = await client.post(endpoint, headers={'Host':'attacker.example'}, json={})
        assert host_response.status_code == 421
        origin_response = await client.post(endpoint, headers={'Origin':'https://attacker.example'}, json={})
        assert origin_response.status_code == 403


async def test_stdio_actual_process(controller):
    params = StdioServerParameters(command=sys.executable,
        args=['-m','cubean_roast_mcp','--host',controller.host,'--transport','stdio','--review-port','0'],
        cwd=str(Path(__file__).resolve().parents[1]))
    async with stdio_client(params) as (read, write):
        async with ClientSession(read, write) as session:
            await session.initialize()
            assert len((await session.list_tools()).tools) >= 32
            assert not controller.writes  # Startup recorder performs reads only.
            status = await session.call_tool('get_roast_status', {})
            key = status.structuredContent['state_key']
            result = await session.call_tool('set_fan', {'percent':62,'expected_state':key})
            assert not result.isError and controller.state['data']['Fan'] == 62
            stop = await session.call_tool('stop_and_cool', {})
            assert not stop.isError and controller.state['data']['Heat'] == 0

async def test_thermal_read(endpoint,controller):
    async with client(endpoint) as session:
        tools={t.name:t for t in (await session.list_tools()).tools}
        assert tools['get_thermal_dynamics'].annotations.readOnlyHint
        result=await session.call_tool('get_thermal_dynamics',{})
        assert not result.isError and result.structuredContent['thermal_dynamics']['available']
        assert not controller.writes


async def test_first_crack_snapshot_is_advisory(endpoint, controller):
    controller.version = '0.11.15-fc10-viewe-full'
    controller.state['firstCrack'] = dict(status='candidate', popCount=2, alertMs=192230,
        firstMs=180235, agreement=False, key='NOT-FOR-MCP', context=dict(
            pops=2, support='audio_only', pressurePa=0, opticalCrack=0))
    async with client(endpoint) as session:
        reply = await session.call_tool('get_roast_status', {})
        assert not reply.isError
        data = reply.structuredContent
        assert data['first_crack']['context']['support'] == 'audio_only'
        assert data['first_crack']['context']['pressure_pa'] == 0
        assert data['events_seconds']['FC_START'] == -1
        assert 'NOT-FOR-MCP' not in str(reply) and not controller.writes


async def test_stune5_status_result_read_only(endpoint, controller):
    controller.version = '0.11.16-stune5-viewe-full'
    controller.state.update(running=False, assist=dict(
        schema=1, calibrationSchema=2, runId=1, calibrationState='failed',
        calibrationPlan=dict(stune=True, heat=52, fan=37),
        identification=dict(evaluated=True, supported=False, pulsePercent=52,
                            heldOffRmse=6.7500, rmseLimit=4.5000)))
    async with client(endpoint) as session:
        reply = await session.call_tool('get_roast_status', {})
        assert not reply.isError and reply.structuredContent['connect_version'] == '0.4.11'
        check = reply.structuredContent['calibration_check']
        assert check['held_off_exceeded'] and check['stune']
        assert check['planned_heat_pct'] == check['commanded_pulse_pct'] == 52
        assert len(controller.requests) == 1 and not controller.writes


async def test_stune6_review_hint_is_read_only(endpoint, controller):
    controller.version = '0.11.17-stune6-viewe-full'
    controller.state['data'].update(Heat=0)
    controller.state.update(running=False, assist=dict(
        schema=1, calibrationSchema=2, runId=1, calibrationState='review_verification',
        phaseRemaining=234, candidateReady=True, candidateSaved=False, canVerify=True, busy=True,
        identification=dict(evaluated=True, supported=True, reviewExpired=False)))
    async with client(endpoint) as session:
        reply = await session.call_tool('get_roast_status', {})
        check = reply.structuredContent['calibration_check']
        assert check['can_verify'] and check['review_required'] and check['phase_remaining_s'] == 234
        assert 'supervision' in check['next_step'] and not controller.writes
        assert len(controller.requests) == 1 and controller.requests[0]['command'] == 'getData'
