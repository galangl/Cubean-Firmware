"""Private SD file transport. No control socket, device commands, paths or remote URLs."""
from __future__ import annotations

import asyncio
import hashlib
import json
import re
import secrets
import time
import aiohttp

from .bridge import BridgeError, validate_host
from .firmware import supports_full, reported_version

MAX = 512 * 1024
ROUTE = '/api/roast-files'
NAME = re.compile(r'[A-Za-z0-9][A-Za-z0-9._-]{0,66}\.[Jj][Ss][Oo][Nn]')
RESERVED = re.compile(r'(con|prn|aux|nul|com\d|lpt\d)\.', re.I)


def filename(name):
    if not isinstance(name, str) or not NAME.fullmatch(name) or '..' in name or RESERVED.match(name):
        raise ValueError('Use a .json name up to 72 characters, starting with a letter or digit. No paths or URLs.')
    return name


def validate(data):
    if not 0 < len(data) <= MAX:
        raise ValueError('Choose a nonempty JSON file up to 512 KiB.')

    def reject(_):
        raise ValueError
    try:
        value = json.loads(data.decode('utf-8-sig'), parse_constant=reject)
        if not isinstance(value, (dict, list)):
            raise ValueError
    except (ValueError, RecursionError) as exc:
        raise ValueError('Choose a UTF-8 JSON object or array.') from exc


def describe(name, data):
    return dict(name=name, bytes=len(data), sha256=hashlib.sha256(data).hexdigest())


async def limited(response, limit):
    result = bytearray()
    async for chunk in response.content.iter_chunked(8192):
        if len(result)+len(chunk) > limit:
            raise ValueError('Oversized screen response.')
        result.extend(chunk)
    return bytes(result)


class Files:
    def __init__(self, bridge):
        self.bridge = bridge
        self.pending = {}
        self.lock = asyncio.Lock()

    def expire(self):
        self.pending = {k: v for k, v in self.pending.items() if v[0] > time.monotonic()}

    def stage(self, name, data):
        filename(name)
        validate(data)
        self.expire()
        if len(self.pending) >= 8:
            self.pending.pop(next(iter(self.pending)))
        key = secrets.token_hex(16)
        self.pending[key] = (time.monotonic() + 1800, name, data)
        return dict(staged_id=key, **describe(name, data))

    def staged(self):
        self.expire()
        return [dict(staged_id=k, **describe(name, data)) for k, (_, name, data) in self.pending.items()]

    async def send(self, name=None, json_text=None, staged_id=None):
        if staged_id is not None:
            if json_text is not None or name is not None:
                raise ValueError('Specify just staged_id, or filename and json_text.')
            self.expire()
            if staged_id not in self.pending:
                raise ValueError('Selection unavailable. Choose the file again in Roast Files.')
            _, name, data = self.pending[staged_id]
        else:
            filename(name)
            if not isinstance(json_text, str):
                raise ValueError('Provide the complete JSON text or a staged_id.')
            data = json_text.encode('utf-8')
        validate(data)
        return await self.request(name, data)

    async def read(self, name, offset=0, count=12000):
        data = await self.request(filename(name))
        try:
            text = data.decode('utf-8')
        except UnicodeError as exc:
            raise ValueError('This is not a UTF-8 file.') from exc
        if not 0 <= offset <= len(text) or not 1 <= count <= 32000:
            raise ValueError('Choose an offset in this file and 1–32000 characters.')
        end = min(offset+count, len(text))
        return dict(ok=True, **describe(name, data), offset=offset, characters=len(text),
                    next_offset=end if end < len(text) else None, json_text=text[offset:end])

    async def reference(self, name):
        from .sd_history import decode, parse_roast
        data = await self.request(filename(name))
        boot = self.last_boot
        raw = decode(data)
        if raw.get('cubean_schema') != 2 or 'dataList' in raw:
            raise ValueError('Choose a Cubean schema 2 roast in °C with elapsed-time rows.')
        item = parse_roast(data, name)
        return item, describe(name, data), boot

    async def compare(self, name):
        """Only compare simultaneous charge-relative rows; never extrapolate or use stale BT."""
        item, meta, boot = await self.reference(name)
        state = await self.bridge.status()
        if state.get('boot_id') != boot:
            raise ValueError('Screen changed or restarted. Recheck the live session.')
        if not state['running'] or not state['fresh'] or state['fault'] or state['bt_c'] is None:
            raise ValueError('Comparison needs a running roast with fresh BT and no fault.')
        sec = state['elapsed_seconds']
        if type(sec) is not int or item['source']['milestones'].get('Charge') != 0:
            raise ValueError('Need a common CHARGE time of zero.')
        row = next((r for r in item['samples'] if r[0] == sec), None)
        if row is None or row[1] is None:
            raise ValueError('No valid reference temperature at the current elapsed second.')
        live = dict(bt_c=state['bt_c'], ror_c_per_min=state['ror_c_per_min'], **state['outputs'])
        ref = dict(bt_c=row[1],ror_c_per_min=row[2],heat_percent=row[3],fan_percent=row[4])
        drift = {k:round(live[k]-v,3) if v is not None and live[k] is not None else None for k,v in ref.items()}
        return dict(ok=True, **meta, session=state['session'], elapsed_seconds=sec, live=live,
                    reference=ref, live_minus_reference=drift, observed_at=state['observed_at'],
                    reference_weight_g=item['batch']['weight'], live_weight_g=(state.get('batch') or {}).get('weight'),
                    profile_state=(state.get('assist') or {}).get('profileState'),
                    note='One comparison, not a control instruction. Read fresh status before a requested change. Adjustments pause automatic following.')

    async def draft(self, name):
        item, meta, _ = await self.reference(name)
        return dict(ok=True, **meta, **draft_curve(item))

    async def request(self, name=None, data=None):
        if name is not None:
            filename(name)
        if self.lock.locked():
            raise ValueError('Another file transfer is in progress.')
        base = 'http://' + validate_host(self.bridge.host)
        expected = self.bridge.expected_identity
        writing = data is not None
        if writing and not expected:
            raise BridgeError('unidentified', 'Use Find screen or check status first to identify this screen.')
        sent = False
        try:
            async with self.lock, asyncio.timeout(32), aiohttp.ClientSession(trust_env=False) as client:
                async with client.get(base+'/api/network', allow_redirects=False) as response:
                    if response.status != 200:
                        raise ValueError('Cannot identify the configured screen.')
                    info = json.loads(await limited(response, 16384))
                if not isinstance(info, dict) or not expected or info.get('ap') != expected:
                    raise BridgeError('wrong_controller', 'Check the selected screen in Cubean Connect.')
                boot = info.get('bootId')
                if (not supports_full(info.get('version'), (0, 9, 4)) or
                        info.get('roastFiles') is not True or not isinstance(boot, str) or
                        not re.fullmatch('[a-fA-F0-9]{16}', boot)):
                    raise BridgeError('unsupported_firmware', f"Screen reports {reported_version(info.get('version'))}. "
                                      'Roast Files requires VIEWE Full 0.9.4 or newer with file support and a valid boot ID.')
                self.last_boot = boot
                url = base+ROUTE
                if writing:
                    headers = {'Content-Type': 'application/json', 'X-Cubean-File': name, 'X-Cubean-Boot': boot}
                    sent = True
                    async with client.post(url, data=data, headers=headers, allow_redirects=False) as response:
                        ack = json.loads(await limited(response, 4096))
                        if not isinstance(ack, dict):
                            raise ValueError
                        if response.status in (400, 403, 408, 409, 413, 415, 507):
                            raise BridgeError('rejected', str(ack.get('error', 'File rejected.'))[:240], 'rejected')
                        if (response.status != 200 or ack.get('verified') is not True or
                                filename(ack.get('name')).lower() != name.lower() or
                                ack.get('bytes') != len(data) or type(ack.get('duplicate')) is not bool):
                            raise ValueError
                        name = ack['name']
                async with client.get(url, params={'name':name} if name else {}, allow_redirects=False) as response:
                    if response.status != 200:
                        raise ValueError('File not found or SD unavailable. Refresh Roast Files.')
                    raw = await limited(response, MAX if name else 32768)
                if writing:
                    if raw != data:
                        raise ValueError
                    return dict(ok=True, outcome='already_saved' if ack['duplicate'] else 'saved',
                                verified=True, **describe(name, data))
                if name:
                    return raw
                result = json.loads(raw)
                if not isinstance(result, dict) or result.get('sd') is not True:
                    raise ValueError('No SD card mounted on the screen.')
                files = result.get('files')
                if not isinstance(files, list) or len(files)>100:
                    raise ValueError('Invalid file listing.')
                out = []
                for item in files:
                    if not isinstance(item,dict) or type(item.get('bytes')) is not int or item['bytes']<0:
                        raise ValueError('Invalid file listing.')
                    out.append({'name': filename(item.get('name')), 'bytes':item['bytes']})
                return dict(ok=True, files=out, staged=self.staged(), max_bytes=MAX, capacity=100)
        except (aiohttp.ClientError, TimeoutError, ValueError, RecursionError) as exc:
            if sent:
                raise BridgeError('unverified', 'Save unconfirmed. Check Roast Files before trying again.', 'unknown') from exc
            if isinstance(exc,ValueError) and not isinstance(exc,json.JSONDecodeError):
                raise
            raise BridgeError('unavailable', 'Cannot read Roast Files. Check Wi-Fi and the selected screen.') from exc



def draft_curve(item):
    """Charge, events and both sides of each output step are non-negotiable.
    Spend remaining firmware points on the largest linear BT error first."""
    from .models import Profile
    source, rows, batch = item['source'], item['samples'], item['batch']
    if source.get('draft_blocked') != '' or any(r[6] is None for r in rows):
        raise ValueError('Overlay only: '+(source.get('draft_blocked') or 'Incomplete control history.'))
    marks = set(source['milestones'].values())
    keep = {0, len(rows)-1, min(range(len(rows)),key=lambda i:rows[i][1])}
    for i,row in enumerate(rows):
        if row[0] in marks or row[7]>=0:
            keep.add(i)
        if i and row[3:5]!=rows[i-1][3:5]:
            keep.update((i-1,i))
    if len(keep)>64:
        raise ValueError('Overlay only: more than 64 points needed to preserve output changes and events.')
    while True:
        keys=sorted(keep)
        worst, index = 0., None
        for a,b in zip(keys,keys[1:]):
            for i in range(a+1,b):
                bt = rows[a][1]+(rows[b][1]-rows[a][1])*(i-a)/(b-a)
                error = abs(rows[i][1]-bt)
                if error>worst:
                    index, worst = i,error
        if len(keys)==64 or index is None or worst<.001:
            break
        keep.add(index)
    points=[[rows[i][0],rows[i][1],rows[i][3],rows[i][4]] for i in keys]
    title=' '.join(batch['beans'].split()).encode()[:60].decode(errors='ignore') or 'Roast file'
    profile=Profile.model_validate(dict(schema=1,revision=1,id='file-'+item['id'],name=title,context=title,
        weight=batch['weight'],trackAfter=90,maxSeconds=rows[-1][0],heatLimit=max(1,max(r[3] for r in rows)),
        trim=10,fanMinimum=min(r[4] for r in rows),tempLimit=min(240,max(80,max(r[1] for r in rows)+10)),
        points=points)).model_dump()
    return dict(profile=profile,source_samples=len(rows),max_bt_interpolation_error_c=round(worst,3),
                milestones=source['milestones'],outcome='draft_only',
                review_heat_steps=[{'second':i,'from_percent':rows[i-1][3],'to_percent':r[3]}
                                   for i,r in enumerate(rows) if i and abs(r[3]-rows[i-1][3])>=30],
                review='Review batch, early heat steps, fan, heat and temperature limits and controller preset. The original schedule is not a recommendation. No changes applied.')


def for_bridge(bridge):
    # Both local review and the MCP server run on the same loop and Bridge.
    if not hasattr(bridge, '_roast_files'):
        bridge._roast_files = Files(bridge)
    return bridge._roast_files
