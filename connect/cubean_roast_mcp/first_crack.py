"""Allowlisted, advisory S31 evidence from a single validated getData reply.

Never copy the screen's action key, infer a mark from sound, or carry a
candidate across polls. Unknown optional fields must not interrupt BT/status.
"""
from __future__ import annotations

STATES = ('off', 'armed', 'settling', 'quiet', 'clipping', 'unavailable',
          'listening', 'candidate', 'marked')
SENSITIVITY = ('Sensitive', 'Standard', 'Strict')
TIMING = ('FC off', 'Marked', 'Awaiting roast', 'Paused', 'No live BT',
          'Confirm FC', 'Too early', 'No match yet', 'Wide spread',
          'Waiting for RoR', 'At typical BT', 'Near typical BT', 'Estimated')
STAGES = ('Off', 'FC marked', 'Idle', 'Paused', 'Waiting for BT', 'Both paths agree',
          'Possible FC', 'Monitoring', 'Approaching', 'Mic unavailable', 'Mic quiet',
          'Mic clipping', 'Settling', 'Machine knocks', 'Multiple pops', 'Possible pop')
SUPPORT = ('audio_only', 'near_typical', 'early_for_history', 'above_typical',
           'unstable_ror', 'drive_change', 'check_mic', 'collecting')


def _copy_fields(src, numbers=(), choices=(), flags=()):
    out = {}
    if not isinstance(src, dict):
        return out
    for wire, name, low, high, types in numbers:
        value = src.get(wire)
        # Strict types exclude booleans. Comparisons also reject NaN and infinity.
        if type(value) in types and low <= value <= high:
            out[name] = value
    for wire, name, allowed in choices:
        if src.get(wire) in allowed:
            out[name] = src[wire]
    for wire, name in flags:
        if type(src.get(wire)) is bool:
            out[name] = src[wire]
    return out


_NUM = (int, float)
_INT = (int,)
_REFERENCE = (('samples', 'reference_batches', 0, 100, _INT),
              ('typicalC', 'typical_c', 165, 225, _NUM))
_CONTEXT = (
    ('btC', 'bt_c', -50, 400, _NUM),
    ('rorCMin', 'ror_c_per_min', -400, 400, _NUM),
    ('rorChangeCMin', 'ror_change_15s_c_per_min', -800, 800, _NUM),
    ('elapsedSec', 'elapsed_seconds', 0, 3601, _INT),
    ('sinceDrySec', 'since_dry_seconds', 0, 3601, _INT),
    ('driveAgeMs', 'drive_age_ms', 0, 3601000, _INT),
    ('heatPct', 'heat_percent', 0, 100, _INT),
    ('fanPct', 'fan_percent', 0, 100, _INT),
    ('filter', 'filter', 1, 5, _INT),
    ('pressurePa', 'pressure_pa', -2000, 2000, _INT),
    ('agtron', 'agtron', 0, 200, _NUM),
    ('opticalCrack', 'optical_crack_signal', 0, 65535, _INT),
    ('opticalRate', 'optical_rate', 0, 6553.5, _NUM),
    ('gapC', 'typical_minus_bt_c', -400, 400, _NUM),
    ('levelDbfs', 'level_dbfs', -120, 0, _NUM),
    ('pops', 'pops', 0, 32, _INT),
    ('requiredPops', 'required_pops', 2, 255, _INT),
    *_REFERENCE,
)


def live(state):
    """The event list stays authoritative even when the detector is disabled."""
    src = state.get('firstCrack')
    if src is None:
        return {'status': 'not_reported'}
    if not isinstance(src, dict) or src.get('status') not in STATES:
        return {'status': 'invalid'}
    status = src['status']
    marked = state['events'][2] >= 0
    active = (state['running'] and state['fresh'] and not state['fault'] and
              not state['updating'] and not marked and state['events'][5] < 0 and
              state['data']['Cool'] == 0)
    if status == 'marked' and not marked:
        return {'status': 'invalid'}
    if status not in ('off', 'marked', 'unavailable', 'armed') and not active:
        return {'status': 'paused'}
    out = {'status': status, 'advisory_only': True}
    out.update(_copy_fields(src, [('batches', 'learning_batches', 0, 12, _INT)],
                            [('sensitivity', 'sensitivity', SENSITIVITY)],
                            [('rawOnly', 'raw_only')]))
    if not active or status == 'off':
        return out

    if status == 'candidate':
        signal = _copy_fields(src, [('popCount', 'pop_count', 2, 32, _INT),
                                    ('firstMs', 'first_pop_ms', 1, 3601000, _INT),
                                    ('alertMs', 'alert_ms', 1, 3601000, _INT)],
                              flags=[('agreement', 'paths_agree')])
        first, alert = signal.get('first_pop_ms'), signal.get('alert_ms')
        if (first is None or alert is None or first > alert
                or alert >= (state['elapsed'] + 1) * 1000):
            return {'status': 'invalid'}
        out.update(signal)

    meter = _copy_fields(src.get('meter'),
                         [('percent', 'evidence_percent', 0, 100, _INT),
                          ('etaSeconds', 'eta_seconds', 0, 240, _INT), *_REFERENCE],
                         [('stage', 'stage', STAGES), ('timing', 'timing', TIMING)],
                         [('unnamed', 'unnamed')])
    if meter:
        out['meter'] = meter
    # The S31 only emits this object while its acoustic window is open.
    if status == 'armed':
        return out
    raw = src.get('context')
    context = _copy_fields(raw, _CONTEXT, [('audio', 'audio', STATES),
                                          ('timing', 'timing', TIMING),
                                          ('support', 'support', SUPPORT)],
                           [('settling', 'settling')])
    if isinstance(raw, dict) and type(raw.get('drum')) is int and raw['drum'] in (0, 2):
        context['drum'] = raw['drum']
    if context.get('audio') != status:
        context.pop('audio', None)
    if context:
        if context.get('support') != 'collecting' and status != 'candidate' and not context.get('pops'):
            context.pop('support', None)
        out['context'] = context
    return out
