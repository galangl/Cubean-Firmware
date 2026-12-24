"""Read-only auxiliary optics. These values are never control inputs."""
from __future__ import annotations

COLUMNS = ['elapsed_seconds', 'agtron', 'crack_signal', 'yellow_signal',
           'distance_mm', 'color_ror', 'meter_seconds']
STATES = {'off', 'scanning', 'select', 'connecting', 'ready', 'starting',
          'live', 'stale', 'stopping', 'lost'}


def values_ok(values):
    if type(values) is not list or len(values) != 6:
        return False
    for i, (num, limit) in enumerate(zip(values, (200, 65535, 65535, 65535, 6553.5, 6553.5))):
        if type(num) not in (int, float) or not 0 <= num <= limit:
            return False
        if i in (1, 2, 3) and type(num) is not int:
            return False
    return True


def live(state):
    src = state.get('roastSense')
    if src is None:
        return {'state': 'unavailable'}
    if not isinstance(src, dict) or not isinstance(src.get('state'), str) or src['state'] not in STATES:
        return {'state': 'invalid'}
    result = {'state': src['state']}
    if src['state'] == 'live':
        if not values_ok(src.get('values')):
            return {'state': 'invalid'}
        result.update(zip(COLUMNS[1:], src['values']))
    return result


def aligned(rows, samples):
    """Accept a sparse ordered subset of exactly this page of the BT timeline."""
    if type(rows) is not list or len(rows) > len(samples):
        raise ValueError('Unexpected RoastSense sample count.')
    seconds = {r[0] for r in samples}
    previous = -1
    for r in rows:
        if (type(r) is not list or len(r) != 7 or type(r[0]) is not int or r[0] <= previous
                or r[0] not in seconds or not values_ok(r[1:])):
            raise ValueError('Invalid or misaligned RoastSense sample.')
        previous = r[0]
    return rows


def packet(rows):
    return {'columns': COLUMNS, 'rows': rows}
