"""Read stored Cubean SD and app roasts without opening a control channel."""
import asyncio
import json
import math
import re

import aiohttp

from .bridge import validate_host
from .learning import digest

MAX_BYTES = 2_000_000
NAME = re.compile(r"roast_[A-Za-z0-9_-]{1,64}\.json")
EVENTS = ("Charge", "Dry end", "FC start", "FC end", "SC start", "Drop")


def decode(data):
    if not 0 < len(data) <= MAX_BYTES:
        raise ValueError("Choose a nonempty Cubean JSON file up to 2 MB.")
    try:
        result = json.loads(data.decode("utf-8-sig"))
    except (ValueError, RecursionError) as exc:
        raise ValueError("Cannot read this JSON. Download the roast again from History.") from exc
    if not isinstance(result, dict):
        raise ValueError("Choose the original roast JSON from Cubean History.")
    return result


async def from_screen(bridge, filename=None):
    """Only the configured, identified controller. One short-lived HTTP session per click."""
    if filename is not None and (not isinstance(filename, str) or not NAME.fullmatch(filename)):
        raise ValueError("Choose a file listed on the screen.")
    host = validate_host(bridge.host)
    expected = bridge.expected_identity
    if not expected:
        raise ValueError("Wait until Connect identifies your screen, or choose a downloaded file.")

    async def read(path, limit, **params):
        async with session.get("http://" + host + path, params=params,
                               allow_redirects=False) as response:
            if response.status != 200:
                raise ValueError("Screen history is unavailable. Refresh the list or choose a JSON file.")
            data = bytearray()
            async for chunk in response.content.iter_chunked(16384):
                if len(data) + len(chunk) > limit:
                    raise ValueError("Screen response exceeds the import size limit.")
                data.extend(chunk)
            return bytes(data)

    try:
        async with asyncio.timeout(12), aiohttp.ClientSession(trust_env=False) as session:
            network = decode(await read("/api/network", 16384))
            if network.get("ap") != expected or not str(network.get("version", "")).endswith("-viewe-full"):
                raise ValueError("Screen identity does not match. Check Find screen or choose a local JSON.")
            history = decode(await read("/api/history", 262144))
            if history.get("sd") is not True:
                raise ValueError("No SD card is mounted on the screen. You can choose a downloaded JSON file.")
            names = history.get("files")
            if not isinstance(names, list):
                raise ValueError("The screen returned an unreadable history list.")
            names = [n for n in names if isinstance(n, str) and NAME.fullmatch(n)]
            if filename is None:
                return names
            if filename not in names:
                raise ValueError("That roast is no longer listed. Refresh the list.")
            return await read("/api/download", MAX_BYTES, name=filename)
    except (TimeoutError, aiohttp.ClientError) as exc:
        raise ValueError("Screen not responding. Retry when idle, or choose a downloaded JSON file.") from exc


def number(x, low, high, label, whole=False):
    if (type(x) not in (int, float) or not low <= x <= high or
            not math.isfinite(x) or (whole and x != int(x))):
        raise ValueError("Invalid " + label + " in this roast.")
    return int(x) if whole else float(x)


def label(value, limit):
    if not isinstance(value, str) or len(value) > limit:
        raise ValueError("Invalid name or notes in this file.")
    try:
        value.encode('utf-8')
    except UnicodeError as exc:
        raise ValueError("Invalid text in this file.") from exc
    return value.strip()


def app_history(raw):
    """Translate a native Cubean log, anchored by its marked Charge and Drop.

    Build the same comparison key as the 0.2.1-compatible file. The old row
    format has no 'unknown' cooling state; the native record keeps it unknown.
    """
    device = raw.get('deviceInfo')
    frames, events = raw.get('dataList'), raw.get('eventList')
    if (not isinstance(device, dict) or device.get('model') != 'roaster.skywalker.cubean'
            or raw.get('temperatureUnit') != 'C' or raw.get('sampleInterval') != 1
            or isinstance(raw.get('sampleInterval'), bool)
            or not isinstance(frames, list) or not isinstance(events, list) or len(events)>128):
        raise ValueError("Choose a Cubean app roast in Celsius with one-second samples and charge/drop markers.")
    # App event IDs are not the firmware's zero-based event numbers.
    # Only translate the confirmed milestones.
    stamps, temps = {}, {}
    for e in events:
        if not isinstance(e, dict):
            raise ValueError('Invalid Cubean event.')
        code = number(e.get('event'), 0, 255, 'event code', True)
        if code not in (1, 2, 3, 4, 8):
            continue
        sec = number(e.get('time'), -86400, 86400, 'event time', True)
        if code in stamps:
            raise ValueError('Repeated roast milestone. Choose a single roast.')
        stamps[code] = sec
        if e.get('temperature') is not None:
            if e.get('temperatureUnit', 'C') != 'C':
                raise ValueError('Expected milestone temperatures in Celsius.')
            temps[code] = number(e['temperature'], -10, 300, 'milestone temperature')
    start, end = stamps.get(1), stamps.get(8)
    if start is None or end is None or not 0 < end-start <= 3600:
        raise ValueError('The app file needs Charge and Drop no more than an hour apart.')
    ordered = [stamps[k] for k in (1,2,3,4,8) if k in stamps]
    if any(b <= a for a,b in zip(ordered,ordered[1:])):
        raise ValueError('Cubean milestones are out of order.')
    mapped = {stamps[k]:v for k,v in ((1,0),(3,1),(4,2),(8,5)) if k in stamps}
    rows, before, after, stale = [], 0, 0, 0
    for frame in frames:
        if not isinstance(frame, dict):
            raise ValueError('Invalid Cubean sample.')
        sec = number(frame.get('duration'), -86400, 86400, 'sample time', True)
        if sec < start:
            before += 1
            continue
        if sec > end:
            after += 1
            continue
        params = frame.get('roasterParams')
        if not isinstance(params, list):
            raise ValueError('Missing recorded roast controls.')
        controls = {}
        for pair in params:
            if not isinstance(pair, dict) or not isinstance(pair.get('key'), str):
                raise ValueError('Invalid Cubean control entry.')
            key = pair['key']
            if key in ('HP','FC','RC'):
                if key in controls:
                    raise ValueError('Duplicate Cubean control entry.')
                controls[key] = number(pair.get('value'), 0, 100, key, True)
        if len(controls) != 3:
            raise ValueError('Missing recorded heat, fan or drum. No outputs were inferred.')
        ror = frame.get('ror')
        if ror is not None and (frame.get('rorTempUnit') != 'C' or frame.get('rorPeriodSeconds') != 60):
            raise ValueError('Use a Cubean export with rate of rise in °C/min.')
        meta = frame.get('sampleMeta')
        if not isinstance(meta, dict) or meta.get('sampleState') != 'fresh':
            stale += 1
        # bt is the plotted bean curve. primary_device_bt is a separate channel.
        rows.append([sec-start,frame.get('bt'),ror,controls['HP'],controls['FC'],
                     controls['RC'],False,mapped.get(sec,-1)])
    if not rows or rows[0][0] != 0 or rows[-1][0] != end-start:
        raise ValueError('Missing a Charge or Drop reading. Check the original export.')
    context = raw.get('roastContext', {})
    beans = raw.get('beanList', [])
    if not isinstance(context, dict) or not isinstance(beans, list) or any(not isinstance(b,dict) for b in beans):
        raise ValueError('Invalid batch information.')
    name = ' + '.join(label(b.get('beanName',''),256) for b in beans if b.get('beanName'))
    def grams(key):
        value = context.get(key)
        if value is None:
            return None
        if not isinstance(value, dict) or value.get('unit') != 'g':
            raise ValueError('Use an app export with batch weights in grams.')
        return number(value.get('value'),0,5000,'batch weight')
    green, roasted = grams('greenBeanWeight'), grams('roastedBeanWeight')
    version = label(raw.get('version',''),32)
    date = label(raw.get('dateTime',''),48)
    event_names = {1:'Charge',2:'Turning point',3:'Dry end',4:'FC start',8:'Drop'}
    marks = {event_names[k]:t-start for k,t in stamps.items()}
    event_bt = {event_names[k]:bt for k,bt in temps.items()}
    info = dict(format='Cubean app '+version, recorded=date, milestones=marks,
                event_bt=event_bt, roasted_g=roasted, precharge_samples=before,
                postdrop_samples=after, unconfirmed_samples=stale, cooling_recorded=False)
    notes = ['Cubean app '+version+' · '+date]
    if green and roasted:
        info['loss_pct'] = round(100*(green-roasted)/green,2)
        notes.append(f"Roasted {roasted:g} g · loss {info['loss_pct']:.1f}%")
    if 2 in stamps:
        tp = marks['Turning point']
        notes.append(f"Turning point {tp//60:02d}:{tp%60:02d}" + (f" at {temps[2]:g}°C" if 2 in temps else ''))
    if 4 in stamps:
        dev = end-stamps[4]
        info.update(development_s=dev,development_pct=round(100*dev/(end-start),2))
        notes.append(f"Development {dev//60:02d}:{dev%60:02d} ({info['development_pct']:.1f}%)")
    notes.append('Cooling state not logged; false in legacy files is a placeholder.')
    notes.append(label(raw.get('notes',''),1600))
    compatible = dict(cubean_schema=2, mode='C', beans=name, weight=[green or 0,roasted or 0,'g'],
                      roastingnotes=' | '.join(n for n in notes if n), cubean_rows=rows)
    return compatible, info


def parse_roast(data, name, controller=None):
    from . import roastsense
    raw = decode(data)
    app = None
    if 'dataList' in raw:
        if 'cubean_rows' in raw:
            raise ValueError('Ambiguous roast file. Choose the original Cubean export.')
        original_notes = label(raw.get('notes',''),1600)
        raw, app = app_history(raw)
    rows = raw.get("cubean_rows")
    if (raw.get("cubean_schema") != 2 or raw.get("mode") != "C" or
            not isinstance(rows, list) or not 2 <= len(rows) <= 3601):
        raise ValueError("Choose a Cubean app roast or a Cubean History JSON (schema 2), not a calibration, profile or generic Artisan file.")
    weight = raw.get("weight", [0, 0, "g"])
    if not isinstance(weight, list) or len(weight) != 3 or weight[2] != "g":
        raise ValueError("The Cubean batch weight must be recorded in grams.")
    batch = dict(beans=label(raw.get("beans", ""), 256), notes=label(raw.get("roastingnotes", ""), 2048),
                 weight=number(weight[0], 0, 5000, "batch weight"))
    samples, marks, valid = [], {}, []
    for row in rows:
        if not isinstance(row, list) or len(row) != 8 or type(row[6]) is not bool:
            raise ValueError("An incomplete sample was found. Download the original Cubean JSON.")
        t = number(row[0], 0, 3600, "elapsed time", True)
        if samples and t <= samples[-1][0]:
            raise ValueError("Sample times must increase, with no repeated seconds.")
        bt = None if row[1] is None else number(row[1], -10, 300, "bean temperature")
        if bt is not None:
            valid.append(t)
        ror = None if row[2] is None else number(row[2], -100000, 100000, "rate of rise")
        h = number(row[3], 0, 100, "heat", True)
        f = number(row[4], 0, 100, "fan", True)
        drum = number(row[5], 0, 100, "drum", True)
        event = number(row[7], -2, 5, "event", True)
        if event >= 0:
            marks[EVENTS[event]] = t
        samples.append([t, bt, ror, h, f, drum, row[6], event])
    if len(valid) < 2:
        raise ValueError("The roast needs at least two bean temperature readings.")
    # Two events in a single second can overwrite a row marker. The firmware
    # also records original milestone indices in Artisan order (DROP = 6).
    idx = raw.get("timeindex")
    if isinstance(idx, list) and len(idx) == 8:
        for event, i in zip(EVENTS, (0, 1, 2, 3, 4, 6)):
            pos = idx[i]
            if type(pos) is int and 0 <= pos < len(samples) and (i == 0 or pos > 0):
                marks.setdefault(event, samples[pos][0])
    end = samples[-1][0]
    gap = max([valid[0], end - valid[-1]] + [b-a for a,b in zip(valid, valid[1:])])
    quality = {"samples": len(samples), "coverage": len(valid)/(end+1), "largest_gap_seconds": gap,
               "missing_bt": end + 1 - len(valid)}
    if len(valid) < end+1:
        issue = f"Missing BT at {end + 1 - len(valid)} second(s). The graph preserves gaps."
    elif marks.get("Charge") != 0 or marks.get("Drop") != end or end <= 90 or any(x[7]==-2 for x in samples):
        issue = "A draft needs a complete charge-to-drop recording longer than 90 seconds."
    elif any(not 1 <= x[1] <= 220 or x[4] < 10 for x in samples) or any(x[6] for x in samples[:-1]):
        issue = "Recorded temperature, airflow or cooling falls outside the allowed profile limits."
    else:
        issue = ""
    # Neither a filename nor the current connection tells us the historical
    # PID state, firmware version, faults or the original roast date.
    source = {"file": label(name, 255), "format": "Cubean SD v2", "milestones": marks,
              "duration": end, "screen": controller, "draft_blocked": issue}
    rid = digest(["cubean-sd-v2", batch, samples, marks])
    if app:
        source.update(app)
        batch['notes'] = original_notes
        for row in samples:
            row[6] = None
        if app['unconfirmed_samples']:
            source['draft_blocked'] = "Some samples were stale or unconfirmed in the original log."
    optical = roastsense.aligned(raw.get('cubean_roastsense', []), samples)
    if optical:
        source['roast_sense_count'] = len(optical)
        rid = digest([rid, 'roastsense-v1', optical])
    return dict(id=rid, batch=batch, source=source, optical=optical,
                samples=samples, quality=quality)
