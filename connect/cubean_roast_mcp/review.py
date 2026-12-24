"""Small companion review UI. No unattended actuation; read-only by default."""
from __future__ import annotations
import asyncio
import time
import sqlite3
import secrets
from pathlib import Path
from aiohttp import web
from .bridge import BridgeError, validate_host
from .sd_history import MAX_BYTES, from_screen, parse_roast
from .roast_files import MAX as FILE_MAX, for_bridge, filename
import socket


def create_review_app(bridge,store):
    @web.middleware
    async def host_guard(request, handler):
        host=request.host.split(':')[0].lower()
        names={'localhost',socket.gethostname().lower(),socket.gethostname().lower()+'.local'}
        if host not in names:
            try:validate_host(request.host)
            except ValueError:raise web.HTTPForbidden(text='Use the companion LAN address or localhost')
        return await handler(request)
    app=web.Application(client_max_size=32768, middlewares=[host_guard])
    async def index(request):
        return web.Response(text=Path(__file__).with_name('review.html').read_text(encoding='utf-8'),content_type='text/html',headers={'Cache-Control':'no-store','Content-Security-Policy':"default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline'; frame-ancestors 'none'"})
    async def meter(request):
        return web.json_response(store.meter(),headers={'Cache-Control':'no-store'})
    async def arc_live(request):
        return web.json_response(store.arc_live(),headers={'Cache-Control':'no-store'})
    async def data(request):
        if request.query.get('roast'):
            return web.json_response(await asyncio.to_thread(store.roast,request.query['roast'],True))
        roasts,candidates,models=await asyncio.gather(asyncio.to_thread(store.list_roasts,50),asyncio.to_thread(store.candidates),asyncio.to_thread(store.models,bridge.identity))
        return web.json_response({'roasts':roasts,'candidates':candidates,'models':models,'lastSeen':store.last_seen,'observerError':store.last_error,'controller':bridge.identity,'host':bridge.host})
    previews = {}
    screen_busy = asyncio.Lock()

    async def screen_file(name=None):
        if screen_busy.locked():
            raise ValueError('Another history download is in progress. Try again shortly.')
        async with screen_busy:
            return await from_screen(bridge, name)

    async def preview(data, name, screen=None):
        item = await asyncio.to_thread(parse_roast, data, name, screen)
        token = secrets.token_hex(16)
        # Never save rows supplied by a confirmation request. Preview the
        # exact validated bytes once; do not fetch another copy on save.
        while len(previews) >= 3:
            previews.pop(next(iter(previews)))
        previews[token] = time.monotonic() + 600, item
        return {'token': token, 'batch': item['batch'], 'source': item['source'],
                'quality': item['quality'], 'curve': [[r[0],r[1]] for r in item['samples']]}

    def check_origin(request):
        if request.headers.get('Origin')!=f'{request.scheme}://{request.host}':
            raise web.HTTPForbidden(text='Open the review page directly')

    async def file_preview(request):
        check_origin(request)
        try:
            if request.content_type != 'application/json' or request.headers.get('Content-Encoding'):
                raise ValueError('Choose an uncompressed Cubean roast JSON.')
            body = await request.clone(client_max_size=MAX_BYTES).read()
            return web.json_response(await preview(body, request.query.get('name','roast.json')))
        except web.HTTPRequestEntityTooLarge:
            return web.json_response({'error':'Choose a Cubean JSON up to 2 MB.'}, status=413)
        except ValueError as exc:
            return web.json_response({'error':str(exc)},status=400)

    async def select_file(request):
        check_origin(request)
        try:
            if request.content_type != 'application/json' or request.headers.get('Content-Encoding'):
                raise ValueError('Choose an uncompressed .json file.')
            data = await request.clone(client_max_size=FILE_MAX+1).read()
            return web.json_response(for_bridge(bridge).stage(request.query.get('name'), data))
        except web.HTTPRequestEntityTooLarge:
            return web.json_response({'error':'Choose a file up to 512 KiB.'}, status=413)
        except ValueError as exc:
            return web.json_response({'error':str(exc)},status=400)

    async def action(request):
        # Same-origin only: a third-party page cannot submit local control requests.
        check_origin(request)
        try:
            q=await request.json()
            if not isinstance(q,dict):raise ValueError('Invalid review request')
            op=q.get('action')
            if op=='storedFiles':
                result = await for_bridge(bridge).request()
            elif op=='saveFile':
                files = for_bridge(bridge)
                key = q['staged_id']
                if not isinstance(key, str):
                    raise ValueError('Choose a JSON file first.')
                try:
                    result = await files.send(staged_id=key)
                finally:
                    files.pending.pop(key, None)
            elif op=='downloadFile':
                name = filename(q['name'])
                content = await for_bridge(bridge).request(name)
                return web.Response(body=content, content_type='application/json',
                    headers={'Content-Disposition':f'attachment; filename="{name}"','Cache-Control':'no-store'})
            elif op=='screenHistory':
                result={'files':await screen_file()}
            elif op=='previewHistory':
                if not isinstance(q.get('name'),str):raise ValueError('Choose a saved roast.')
                result=await preview(await screen_file(q['name']),q['name'],bridge.expected_identity)
            elif op=='saveImport':
                token=q.get('token')
                pending=previews.get(token) if isinstance(token,str) else None
                if not pending or time.monotonic()>=pending[0]:
                    raise ValueError('Preview expired. Select the roast again.')
                result=await asyncio.to_thread(store.save_import,pending[1])
                previews.pop(token,None)
            elif op=='arc':
                if not isinstance(q.get('roast'),str) or len(q['roast'])!=24:raise ValueError('Select a roast.')
                result=await asyncio.to_thread(store.arc_report,q['roast'],True)
            elif op=='feedback':result=await asyncio.to_thread(store.feedback,q['roast'],q['notes'],q.get('rating'))
            elif op=='review':result=await asyncio.to_thread(store.decide,q['candidate'],q['decision'])
            elif op=='draft':result={'profile':await asyncio.to_thread(store.profile_from_roast,q['roast'])}
            elif op=='assess':result=await asyncio.to_thread(store.assess,q['profile'],bridge.identity)
            else:raise ValueError('Unknown review operation')
            return web.json_response(result)
        except sqlite3.Error:
            return web.json_response({'error':'Local history could not be saved. Check disk space and retry.'},status=500)
        except (ValueError,KeyError,TypeError,BridgeError) as exc:return web.json_response({'error':str(exc)[:1024]},status=400)
    app.router.add_get('/',index);app.router.add_get('/review',index);app.router.add_get('/data',data);app.router.add_post('/action',action)
    app.router.add_post('/select-file',select_file)
    app.router.add_post('/preview-file',file_preview)
    app.router.add_get('/meter',meter)
    app.router.add_get('/arc',arc_live)
    return app

async def serve_review(bridge,store,host='127.0.0.1',port=8880):
    runner=web.AppRunner(create_review_app(bridge,store));await runner.setup()
    try:
        await web.TCPSite(runner,host,port).start()
    except BaseException:
        await runner.cleanup();raise
    return runner
