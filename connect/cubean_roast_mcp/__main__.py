from __future__ import annotations
import argparse
import asyncio
import json
import os
from .bridge import Bridge, BridgeError, validate_host
from .server import create_server
from .learning import Store, observe_loop
from .review import serve_review


def main():
    parser = argparse.ArgumentParser(description='Cubean Roast MCP for ChatGPT — VIEWE Full 0.8.0+')
    parser.add_argument('--host', default=os.environ.get('CUBEAN_HOST'), help='Controller private IPv4 address (not the Pi/computer address)')
    parser.add_argument('--port', type=int, default=8879, help='Loopback MCP port (default 8879)')
    parser.add_argument('--transport', choices=['streamable-http', 'stdio'], default='streamable-http')
    parser.add_argument('--check', action='store_true', help='Read controller status once; no actuator changes')
    parser.add_argument('--controller-id', help='Expected screen AP identity; rejects a different screen after reconnect')
    parser.add_argument('--data-dir', help='Persistent roast history directory')
    parser.add_argument('--review-host', default='127.0.0.1', choices=['127.0.0.1','0.0.0.0'], help='Review UI bind address; Pi can expose it on the trusted LAN')
    parser.add_argument('--review-port', type=int, default=8880)
    args = parser.parse_args()
    if not args.host:
        parser.error('--host is required, e.g. --host 192.168.8.108')
    try:
        host = validate_host(args.host)
    except ValueError as exc:
        parser.error(str(exc))
    if not 1024 <= args.port <= 65535:
        parser.error('--port must be 1024–65535')
    bridge = Bridge(host, expected_identity=args.controller_id)
    if args.check:
        async def check():
            try:
                snapshot = await bridge.status()
                snapshot.pop('state_key', None)
                print(json.dumps(snapshot, indent=2, allow_nan=False))
                return 0
            except BridgeError as exc:
                print(json.dumps(exc.result(), indent=2))
                return 1
            finally:
                await bridge.close()
        raise SystemExit(asyncio.run(check()))
    async def serve():
        store = Store(args.data_dir)
        server = create_server(bridge, args.port, store)
        review = await serve_review(bridge, store, args.review_host, args.review_port)
        observer = asyncio.create_task(observe_loop(bridge, store))
        try:
            if args.transport == 'stdio':
                await server.run_stdio_async()
            else:
                await server.run_streamable_http_async()
        finally:
            observer.cancel()
            await asyncio.gather(observer, return_exceptions=True)
            await review.cleanup()
            await bridge.close()
    asyncio.run(serve())


if __name__ == '__main__':
    main()
