"""Desktop connection management. This module never sends a roast adjustment."""
from __future__ import annotations
from concurrent.futures import ThreadPoolExecutor, as_completed
from dataclasses import asdict, dataclass, fields
from datetime import datetime, timezone
import ipaddress
import json
import os
from pathlib import Path
import re
import socket
import subprocess
import sys
import threading
import time
import urllib.error
import urllib.request
from cubean_roast_mcp.firmware import supports_full, reported_version
from . import __version__

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get('LOCALAPPDATA', str(Path.home() / '.local/share'))) / 'CubeanConnect'
MCP_PORT, HEALTH_PORT = 8879, 8080
TUNNEL_PATTERN = re.compile(r'tunnel_(?:[a-z0-9]{4}_)?[a-z0-9]{32}')
PRIVATE = tuple(ipaddress.ip_network(s) for s in ('10.0.0.0/8', '172.16.0.0/12', '192.168.0.0/16'))


class ConnectError(Exception):
    pass


def private_host(text):
    try:
        parts = text.strip().split(':')
        ip = ipaddress.IPv4Address(parts[0])
        port = int(parts[1]) if len(parts) == 2 else 80
        if len(parts) > 2 or not any(ip in n for n in PRIVATE) or not 1 <= port <= 65535:
            raise ValueError
    except (ValueError, AttributeError):
        raise ConnectError('Enter the screen IP from its Network page, such as 192.168.8.194.') from None
    return str(ip) if port == 80 else f'{ip}:{port}'


def check_key(value):
    value = value.strip()
    if not value:
        raise ConnectError('Add your OpenAI secret key in Connection settings first.')
    if not re.fullmatch(r'[0-9A-Za-z_-]+', value) or value.startswith('tunnel_'):
        raise ConnectError('Copy the full secret from the new-key popup. A shortened key, tracking ID or tunnel ID will not work.')
    if len(value.encode('utf-8')) > 2560:
        raise ConnectError('The pasted text is too long for a runtime key. Copy only the secret key.')
    return value


def redact(text, secret=''):
    text = str(text)
    if secret:
        text = text.replace(secret, '[secret removed]')
    text = re.sub(r'(?i)sk-[A-Za-z0-9_.*-]+', '[secret removed]', text)
    text = re.sub(r'(?i)(authorization["\s:=]+(?:bearer\s+)?)[^\s",}]+', r'\1[removed]', text)
    return text[:4000]


@dataclass
class Settings:
    host: str = ''
    tunnel_id: str = ''
    controller_id: str = ''
    start_with_windows: bool = False
    connect_on_start: bool = False

    @classmethod
    def load(cls, folder=DATA):
        try:
            p = folder / 'settings.json'
            if p.stat().st_size > 8192:
                raise ValueError
            raw = json.loads(p.read_text(encoding='utf-8'))
            settings = cls(**{f.name: raw[f.name] for f in fields(cls) if f.name in raw})
            settings.validate(complete=False)
            return settings
        except (OSError, ValueError, TypeError, ConnectError):
            return cls.import_previous()

    @classmethod
    def import_previous(cls):
        out = cls()
        candidates = [ROOT.parent / 'Cubean_Roast_MCP_v0.1.0', Path.home() / 'Downloads/Cubean_Roast_MCP_v0.1.0']
        for base in candidates:
            for p in (base / 'controller.json', base / 'Cubean_Roast_MCP_v0.1.0/controller.json'):
                try:
                    if p.stat().st_size < 2048:
                        out.host = private_host(json.loads(p.read_text())['host'])
                except (OSError, ValueError, TypeError, KeyError, ConnectError):
                    pass
        profile = Path(os.environ.get('APPDATA', str(Path.home()))) / 'tunnel-client/cubean-roast.yaml'
        try:
            if profile.stat().st_size < 65536:
                match = re.search(r'(?m)^\s*tunnel_id:\s*[\"\']?(' + TUNNEL_PATTERN.pattern + r')', profile.read_text())
                if match:
                    out.tunnel_id = match[1]
        except (OSError, UnicodeError):
            pass
        return out

    def validate(self, complete=True):
        if not all(isinstance(getattr(self, name), str) for name in ('host', 'tunnel_id', 'controller_id')):
            raise ConnectError('Connection settings are not valid.')
        if self.host or complete:
            self.host = private_host(self.host)
        if (self.tunnel_id or complete) and not TUNNEL_PATTERN.fullmatch(self.tunnel_id):
            raise ConnectError('Choose your existing tunnel ID in Connection settings.')
        if self.controller_id and not re.fullmatch(r'[A-Za-z0-9_-]{1,64}', self.controller_id):
            raise ConnectError('The saved screen identity is invalid. Find and select the screen again.')
        if type(self.start_with_windows) is not bool or type(self.connect_on_start) is not bool:
            raise ConnectError('Startup settings are invalid.')

    def save(self, folder=DATA):
        self.validate(complete=False)
        folder.mkdir(parents=True, exist_ok=True)
        temp = folder / 'settings.tmp'
        temp.write_text(json.dumps(asdict(self), indent=2) + '\n', encoding='utf-8')
        temp.replace(folder / 'settings.json')


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        return None


def request_json(url, data=None, timeout=3, limit=262144):
    headers = {'Accept': 'application/json, text/event-stream', 'Content-Type': 'application/json',
               'MCP-Protocol-Version': '2025-11-25'}
    req = urllib.request.Request(url, data=None if data is None else json.dumps(data).encode(), headers=headers)
    # LAN and loopback requests must not go through a corporate/public HTTP proxy.
    opener = urllib.request.build_opener(urllib.request.ProxyHandler({}), NoRedirect())
    with opener.open(req, timeout=timeout) as response:
        raw = response.read(limit + 1)
    if len(raw) > limit:
        raise ConnectError('A connection response was larger than expected.')
    return json.loads(raw)


def identify(host, timeout=2):
    raw = request_json(f'http://{private_host(host)}/api/network', timeout=timeout, limit=16384)
    if not isinstance(raw, dict):
        raise ConnectError('This address did not return a Cubean screen identity.')
    version = raw.get('version', '')
    if not isinstance(version, str):
        raise ConnectError('This address did not return a Cubean firmware version.')
    if not supports_full(version):
        raise ConnectError(f'Screen at {host} reports {reported_version(version)}. '
                           'Cubean Connect needs VIEWE Full 0.8.0 or a supported newer Full release. '
                           'Check the installed firmware and selected screen address.')
    name = raw.get('ap', '')
    if not isinstance(name, str) or not re.fullmatch(r'[A-Za-z0-9_-]{1,64}', name):
        raise ConnectError('The screen did not return a usable device identity.')
    return {'host': host, 'controller_id': name, 'version': version}


def discovery_addresses(host='', local_ips=None):
    ips = [host.split(':')[0]] if host else []
    if local_ips is None:
        try:
            local_ips = [v[4][0] for v in socket.getaddrinfo(socket.gethostname(), None, socket.AF_INET)]
        except OSError:
            local_ips = []
    ips.extend(local_ips)
    networks = []
    for text in ips:
        try:
            ip = ipaddress.IPv4Address(text)
            net = ipaddress.ip_network(f'{ip}/24', strict=False)
            if any(ip in p for p in PRIVATE) and net not in networks:
                networks.append(net)
        except ValueError:
            pass
    return [str(ip) for net in networks[:3] for ip in net.hosts()]


def discover(host='', cancel=None):
    cancel = cancel or threading.Event()
    def probe(address):
        if cancel.is_set():
            return None
        try:
            return identify(address, timeout=.65)
        except (OSError, ValueError, ConnectError, AttributeError):
            return None
    results = []
    with ThreadPoolExecutor(max_workers=12) as pool:
        futures = [pool.submit(probe, address) for address in discovery_addresses(host)]
        for f in as_completed(futures):
            if cancel.is_set():
                for pending in futures:
                    pending.cancel()
                break
            if item := f.result():
                results.append(item)
    return sorted(results, key=lambda x: x['host'])


def same_screen(devices, controller_id):
    matches = [d for d in devices if d.get('controller_id') == controller_id]
    return matches[0] if len(matches) == 1 else None


def port_in_use(port):
    with socket.socket() as sock:
        sock.settimeout(.2)
        return sock.connect_ex(('127.0.0.1', port)) == 0


def tunnel_status(snapshot, now=None):
    """Never treat startup readiness or a connected log stream as authentication."""
    component = snapshot.get('components', {}).get('control-plane', {})
    details = component.get('details', {})
    if details.get('http_status') == 401 and details.get('consecutive_failures', 0):
        return 'error', 'Key rejected', 'Replace the secret key in Connection settings.'
    if details.get('http_status') == 403 and details.get('consecutive_failures', 0):
        return 'error', 'Access denied', 'Check Tunnels Read + Use and the tunnel organization.'
    success = details.get('last_success')
    if success and not details.get('consecutive_failures', 0) and snapshot.get('ready') is True:
        try:
            age = ((now or datetime.now(timezone.utc)) - datetime.fromisoformat(success.replace('Z', '+00:00'))).total_seconds()
            if 0 <= age <= 100:
                return 'good', 'Connected', 'OpenAI has accepted a recent tunnel poll.'
        except (ValueError, TypeError):
            pass
    if details.get('consecutive_failures', 0):
        return 'waiting', 'Reconnecting', 'Waiting for the internet or OpenAI tunnel service.'
    return 'waiting', 'Connecting', 'Waiting for a successful OpenAI tunnel poll.'


def clean_env(secret=None):
    env = dict(os.environ)
    for name in list(env):
        if name.startswith(('CONTROL_PLANE_', 'MCP_', 'HEALTH_', 'OPENAI_', 'OAUTH_', 'TUNNEL_CLIENT_', 'CLOUDFLARED_', 'ADMIN_UI_', 'TRACING_', 'LOG_')) or name in ('ALLOW_REMOTE_UI', 'OPEN_WEB_UI'):
            env.pop(name)
    env['PYTHONUNBUFFERED'] = '1'
    if secret:
        env['CONTROL_PLANE_API_KEY'] = secret
    return env


def tunnel_command(binary, tunnel_id):
    if not TUNNEL_PATTERN.fullmatch(tunnel_id):
        raise ConnectError('Invalid tunnel ID.')
    return [str(binary), 'run', '--control-plane.tunnel-id', tunnel_id,
            '--control-plane.api-key', 'env:CONTROL_PLANE_API_KEY',
            '--mcp.server-url', f'http://127.0.0.1:{MCP_PORT}/mcp',
            '--health.listen-addr', f'127.0.0.1:{HEALTH_PORT}', '--log.format', 'json']


def read_status():
    url = f'http://127.0.0.1:{MCP_PORT}/mcp'
    raw = request_json(url, {'jsonrpc': '2.0', 'id': 2, 'method': 'tools/call',
                             'params': {'name': 'get_roast_status', 'arguments': {}}}, timeout=6)
    result = raw.get('result', {})
    data = result.get('structuredContent')
    if not isinstance(data, dict):
        blocks = result.get('content', [])
        data = json.loads(next(b['text'] for b in blocks if b.get('type') == 'text'))
    # Internal concurrency tokens are never displayed or persisted by the desktop.
    data.pop('state_key', None)
    return data


class ConnectionManager:
    def __init__(self, emit, data=DATA, root=ROOT):
        self.emit, self.data, self.root = emit, data, root
        self.stop_event = threading.Event()
        self.thread = None
        self.children = []
        self.secret = ''
        self.lock = threading.Lock()
        from .winutil import ChildJob
        self.job = ChildJob()

    @property
    def active(self):
        return self.thread is not None and self.thread.is_alive()

    def log(self, line):
        self.emit('log', redact(line, self.secret))

    def spawn(self, args, *, env=None):
        if Path(args[0]).name == 'tunnel-client.exe' and not Path(args[0]).is_file():
            raise ConnectError('Missing bin/tunnel-client.exe. Extract the complete Windows ZIP into a fresh folder and check Windows Security protection history.')
        flags = subprocess.CREATE_NO_WINDOW if os.name == 'nt' else 0
        child = subprocess.Popen(args, cwd=self.root, env=env or clean_env(), stdin=subprocess.DEVNULL,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                                 encoding='utf-8', errors='replace', creationflags=flags)
        with self.lock:
            self.children.append(child)
        self.job.add(child)
        captured_secret = self.secret
        def drain():
            try:
                for line in child.stdout:
                    self.emit('log', redact(line.rstrip(), captured_secret))
            finally:
                child.stdout.close()
        threading.Thread(target=drain, daemon=True).start()
        return child

    def wait_child(self, child, timeout):
        deadline = time.monotonic() + timeout
        while child.poll() is None:
            if self.stop_event.wait(.15):
                raise ConnectError('Connection cancelled.')
            if time.monotonic() > deadline:
                raise ConnectError('Setup took too long. Check the internet connection and try again.')
        if child.returncode:
            raise ConnectError('A background program could not start. Open Details for its message.')

    def prepare_python(self):
        python = self.data / 'python' / ('Scripts/python.exe' if os.name == 'nt' else 'bin/python')
        stamp = self.data / 'dependencies.sha256'
        import hashlib
        digest = hashlib.sha256((self.root / 'requirements.lock').read_bytes()).hexdigest()
        if python.exists() and stamp.exists() and stamp.read_text() == digest:
            return python
        self.emit('phase', 'Preparing Cubean on this computer. This is needed only once.')
        self.data.mkdir(parents=True, exist_ok=True)
        base = Path(sys.executable)
        if base.name.lower() == 'pythonw.exe':
            base = base.with_name('python.exe')
        if not python.exists():
            self.wait_child(self.spawn([str(base), '-m', 'venv', str(python.parent.parent)]), 120)
        self.wait_child(self.spawn([str(python), '-m', 'pip', 'install', '--disable-pip-version-check',
                                   '--no-input', '-r', str(self.root / 'requirements.lock')]), 420)
        stamp.write_text(digest)
        return python

    def start(self, settings, key):
        if self.active:
            return False
        settings.validate()
        self.secret = check_key(key)
        self.stop_event.clear()
        self.thread = threading.Thread(target=self.run, args=(settings,), daemon=True)
        self.thread.start()
        return True

    def disconnect(self):
        self.stop_event.set()

    def stop_children(self):
        with self.lock:
            children, self.children = self.children, []
        for child in reversed(children):
            if child.poll() is None:
                child.terminate()
        for child in children:
            try:
                child.wait(timeout=3)
            except subprocess.TimeoutExpired:
                child.kill()
                child.wait(timeout=3)

    def run(self, settings):
        from .preheat_log import PreheatLog
        preheat_log = PreheatLog(self.data)
        try:
            for port in (MCP_PORT, HEALTH_PORT, 8880):
                if port_in_use(port):
                    raise ConnectError('Another connection is already running. Close the old Cubean PowerShell windows or other Cubean Connect window, then click Connect.')
            self.emit('phase', 'Checking your screen…')
            try:
                device = identify(settings.host)
            except (OSError, ValueError):
                device = None
                if settings.controller_id:
                    self.emit('phase', 'Looking for your saved screen at its new address…')
                    device = same_screen(discover(settings.host, self.stop_event), settings.controller_id)
                if not device:
                    raise ConnectError('Screen not reachable. Check its power and Wi-Fi, or use Find screen.') from None
                settings.host = device['host']
            if settings.controller_id and device['controller_id'] != settings.controller_id:
                raise ConnectError('A different screen answered at the saved address. Use Find screen to select the correct device.')
            settings.controller_id = device['controller_id']
            settings.save(self.data)
            self.emit('settings', settings)
            python = self.prepare_python()
            if self.stop_event.is_set():
                return
            self.emit('phase', 'Starting the Cubean connection…')
            bridge_args = [str(python), '-m', 'cubean_roast_mcp', '--host', settings.host,
                           '--port', str(MCP_PORT), '--controller-id', settings.controller_id]
            bridge = self.spawn(bridge_args)
            initialized = False
            for _ in range(80):
                if self.stop_event.wait(.25):
                    return
                if bridge.poll() is not None:
                    raise ConnectError('The Cubean connection could not start. Open Details for its message.')
                try:
                    init = request_json(f'http://127.0.0.1:{MCP_PORT}/mcp', {'jsonrpc': '2.0', 'id': 1,
                        'method': 'initialize', 'params': {'protocolVersion': '2025-11-25', 'capabilities': {},
                        'clientInfo': {'name': 'Cubean Connect', 'version': __version__}}}, timeout=1)
                    initialized = isinstance(init.get('result', {}).get('serverInfo'), dict)
                    if initialized:
                        break
                except (OSError, ValueError):
                    pass
            if not initialized:
                raise ConnectError('The local Cubean service did not become ready. Open Details for its message.')
            tunnel = self.spawn(tunnel_command(self.root / 'bin/tunnel-client.exe', settings.tunnel_id), env=clean_env(self.secret))
            self.emit('phase', 'Connecting to ChatGPT…')
            restart_count = 0
            lost_reads = 0
            last_scan = 0.0
            while not self.stop_event.is_set():
                if bridge.poll() is not None or tunnel.poll() is not None:
                    restart_count += 1
                    if restart_count > 3:
                        raise ConnectError('A background program keeps stopping. Open Details, fix the reported issue, then reconnect.')
                    self.emit('phase', 'Restoring the connection…')
                    if self.stop_event.wait(min(2 ** restart_count, 15)):
                        break
                    if bridge.poll() is not None:
                        bridge = self.spawn(bridge_args)
                    if tunnel.poll() is not None:
                        tunnel = self.spawn(tunnel_command(self.root / 'bin/tunnel-client.exe', settings.tunnel_id), env=clean_env(self.secret))
                try:
                    status = read_status()
                    preheat_log.update(status)
                    self.emit('status', status)
                    lost_reads = 0 if status.get('ok') else lost_reads + 1
                except (OSError, ValueError, KeyError, StopIteration, ConnectError):
                    self.emit('status', {'ok': False, 'message': 'Waiting for the screen. Check its power and Wi-Fi.'})
                    lost_reads += 1
                if lost_reads >= 3 and time.monotonic() - last_scan >= 90:
                    last_scan = time.monotonic()
                    self.emit('phase', 'Looking for your saved screen after the connection changed…')
                    device = same_screen(discover(settings.host, self.stop_event), settings.controller_id)
                    if device and device['host'] != settings.host:
                        # Restore only connectivity. Never replay an old roast adjustment.
                        bridge.terminate()
                        try:
                            bridge.wait(timeout=3)
                        except subprocess.TimeoutExpired:
                            bridge.kill()
                            bridge.wait(timeout=3)
                        settings.host = device['host']
                        settings.save(self.data)
                        self.emit('settings', settings)
                        bridge_args[bridge_args.index('--host') + 1] = settings.host
                        if self.stop_event.is_set():
                            break
                        bridge = self.spawn(bridge_args)
                        lost_reads = 0
                try:
                    snapshot = request_json(f'http://127.0.0.1:{HEALTH_PORT}/health?details=true')
                    state = tunnel_status(snapshot)
                    self.emit('tunnel', state)
                    if state[0] == 'error':
                        raise ConnectError(state[1] + '. ' + state[2])
                except (OSError, ValueError):
                    self.emit('tunnel', ('waiting', 'Connecting', 'Waiting for the tunnel client.'))
                if self.stop_event.wait(8):
                    break
        except ConnectError as exc:
            if not self.stop_event.is_set():
                self.emit('error', str(exc))
        except Exception as exc:
            self.log(f'{type(exc).__name__}: {exc}')
            self.emit('error', 'Connection could not complete. Open Details for the diagnostic message.')
        finally:
            self.stop_children()
            self.secret = ''
            self.emit('stopped', None)
