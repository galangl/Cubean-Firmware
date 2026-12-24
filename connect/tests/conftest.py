import asyncio
import copy
import pytest_asyncio
from aiohttp import web
from cubean_roast_mcp.bridge import Bridge


class FakeController:
    """Loopback-only /api/network + /ws fixture based on Full 0.8.0 wire format."""
    def __init__(self):
        self.version = '0.8.0-viewe-full'
        self.state = dict(sharedControl=True, session=7, controlEpoch=16, controlRevision=40,
                          running=True, fresh=True, fault=False, updating=False, canControl=True,
                          pid=False, data=dict(BT=183.2, RoR=8.3, Heat=40, Fan=50, Drum=100, Cool=0),
                          events=[0, 160, -1, -1, -1, -1], autoControl=dict(active=False, target=200, preheating=False),
                          elapsed=210, owner='Standalone', notice='Ready', controlBlock='')
        self.samples = [[i, 150 + i * .01, 8.0, 40, 50] for i in range(211)]
        self.requests, self.writes, self.sockets = [], [], []
        self.lose_ack = False
        self.fail_readback = False
        self.reject = False
        self.before_write = None
        self.bad_reply = False
        self.hold_reads = False
        self.read_entered, self.release_read = asyncio.Event(), asyncio.Event()
        self.after_read = None

    async def identity(self, request):
        return web.json_response({'version': self.version, 'firmwareSha': 'test'})

    async def websocket(self, request):
        assert request.headers.get('Origin') == f'http://{request.host}'
        ws = web.WebSocketResponse()
        await ws.prepare(request)
        self.sockets.append(ws)
        try:
            async for msg in ws:
                req = msg.json()
                self.requests.append(req)
                command = req['command']
                if command == 'getData':
                    if self.fail_readback and self.writes:
                        await ws.close()
                        break
                    if self.hold_reads:
                        self.read_entered.set()
                        await self.release_read.wait()
                    if self.bad_reply:
                        await ws.send_json({'id': req['id'], 'sharedControl': True})
                        continue
                    offset = req.get('since', 0) if req.get('session') == self.state['session'] else 0
                    if offset > len(self.samples):
                        offset = 0
                    payload = copy.deepcopy(self.state)
                    payload.update(id=req['id'], offset=offset, samples=self.samples[offset:offset+240], more=offset+240<len(self.samples))
                    await ws.send_json(payload)
                    if self.after_read:
                        self.after_read(self)
                    continue
                self.writes.append(req)
                if self.before_write:
                    self.before_write(self)
                emergency = command in ('stop', 'cancelPreheat') or (command == 'setCool' and req['value'] == 100)
                if self.reject or (not emergency and (req['epoch'] != self.state['controlEpoch'] or req['revision'] != self.state['controlRevision'])):
                    await ws.send_json({'id': req['id'], 'ok': False, 'error': 'Controls changed'})
                    continue
                if command in ('setHeat', 'setFan', 'setDrum', 'setCool'):
                    self.state['data'][command[3:]] = req['value']
                if command == 'setHeat':
                    self.state['pid'] = False
                if command == 'automatic':
                    self.state['pid'] = req['value']
                    if not req['value']:
                        self.state['data']['Heat'] = 0
                if command in ('preheat', 'setTarget'):
                    self.state['autoControl']['target'] = req['value']
                    if command == 'preheat':
                        self.state['pid'] = True
                if command in ('stop', 'cancelPreheat'):
                    self.state['data']['Heat'] = 0
                    self.state['pid'] = False
                    if command == 'stop':
                        self.state['data'].update(Fan=100, Drum=100, Cool=100)
                if command == 'mark':
                    i = ['CHARGE','DRY','FCs','FCe','SCs','DROP'].index(req['event'])
                    self.state['events'][i] = self.state['elapsed']
                    if i == 5:
                        self.state['running'] = False
                        self.state['data'].update(Heat=0, Fan=100, Drum=100, Cool=100)
                self.state['controlRevision'] += 1
                if self.lose_ack:
                    await ws.close()
                    break
                await ws.send_json({'id': req['id'], 'ok': True})
        finally:
            self.sockets.remove(ws)
        return ws


@pytest_asyncio.fixture
async def controller():
    fake = FakeController()
    app = web.Application()
    app.router.add_get('/api/network', fake.identity)
    app.router.add_get('/ws', fake.websocket)
    runner = web.AppRunner(app, shutdown_timeout=.2)
    await runner.setup()
    site = web.TCPSite(runner, '127.0.0.1', 0)
    await site.start()
    fake.host = f'127.0.0.1:{site._server.sockets[0].getsockname()[1]}'
    try:
        yield fake
    finally:
        fake.release_read.set()
        await asyncio.gather(*(ws.close() for ws in list(fake.sockets)))
        await runner.cleanup()


@pytest_asyncio.fixture
async def bridge(controller):
    b = Bridge(controller.host, timeout=.8)
    try:
        yield b
    finally:
        await b.close()
