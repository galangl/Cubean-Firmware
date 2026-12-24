"""Read-only ARC checks. Only the S31 evaluates and applies predictive corrections."""
from __future__ import annotations

import hashlib
import json
import re

from .arc import DECODER, finite
from .models import Profile, at
from .firmware import supports_full

MODES = ('heat', 'hybrid')
ID = re.compile(r'[a-f0-9]{24}')
MODEL_FIELDS = ('modelId', 'beans', 'weight', 'charge', 'dual', 'lh', 'lf', 'runs', 'rmse')
MANUAL_NOTE = ('Changing heat, fan or drum pauses a running profile and disarms ARC. '
               'Pause can leave heat on. Resume uses standard control at the current roast time.')


def supported(state, version):
    a = state.get('assist')
    return bool(supports_full(version, (0, 10, 0))
                and isinstance(a, dict) and a.get('schema') == 1 and isinstance(a.get('arc'), dict))


def live(state, version):
    """Distinguish selected mode, actual evaluation and a simple trend fallback."""
    if not supported(state, version):
        return {'available': False, 'reason': 'ARC requires VIEWE Full 0.10.0 with ARC telemetry.'}
    a = state['assist']
    arc = a['arc']
    mode = arc.get('mode')
    usable = (state['running'] and state['fresh'] and not state['fault']
              and not state['updating'] and not state['data']['Cool'])
    predictive = (usable and arc.get('loaded') is True and mode in MODES
                  and a.get('profileState') == 'running' and state['pid'])
    model = usable and arc.get('loaded') is True and arc.get('modelForecast') is True
    evaluating = predictive and model and arc.get('optimizing') is True
    hybrid_window = (predictive and mode == 'hybrid' and arc.get('dual') is True
                     and state['events'][1] >= 0 and state['events'][2] < 0)
    info = {'available': True, 'mode': mode, 'profile_state': a.get('profileState'),
            'profile_name': a.get('profileName'), 'model_loaded': arc.get('loaded') is True,
            'model_id': arc.get('modelId'), 'reason': str(arc.get('reason', ''))[:200],
            'predictive_profile_running': bool(predictive), 'evaluating_corrections': bool(evaluating),
            'hybrid_fan_window': bool(hybrid_window), 'manual_adjustment_effect': MANUAL_NOTE,
            'forecast_source': 'unavailable', 'forecast_gap_c': None,
            'heat_trim_points': None, 'fan_trim_points': None}
    if evaluating:
        for source, dest, low, high in [('dh','heat_trim_points',-3,3), ('df','fan_trim_points',0,2)]:
            n = arc.get(source)
            if type(n) is int and low <= n <= high and (source != 'df' or n == 0 or hybrid_window):
                info[dest] = n
    if usable and finite(arc.get('bt30')):
        info['forecast_source'] = 'model_held_outputs' if model else 'recent_BT_trend'
        for src, dest in [('bt15','bt_15s_c'),('bt30','bt_30s_c'),('bt60','bt_60s_c'),
                          ('ror30','ror_30s_c_per_min'),('target30','target_30s_c')]:
            info[dest] = arc[src] if finite(arc.get(src)) else None
        if info['target_30s_c'] is not None:
            info['forecast_gap_c'] = round(info['bt_30s_c'] - info['target_30s_c'], 2)
    return info


def local_model(store, roast_id, model_id):
    """Rebuild the candidate from original recordings. No client-supplied coefficients."""
    if store is None:
        raise ValueError('Open Cubean Connect with the original recording database.')
    if not ID.fullmatch(roast_id) or not ID.fullmatch(model_id):
        raise ValueError('Choose the exact roast and model from get_arc_evidence.')
    run = store.roast(roast_id)
    if run['status'] != 'complete':
        raise ValueError('A complete live recording is required. Imports are for replay only.')
    evidence = store.arc_report(roast_id, True)
    model = evidence.get('model')
    if evidence.get('status') != 'review' or not model or model.get('id') != model_id:
        raise ValueError('The reviewed model no longer matches a passing replay. Review the evidence again.')
    return model, run['context']['firmware']


def interlocks(state, version, identity):
    if not supported(state, version):
        return ['This screen needs VIEWE Full 0.10.0 with ARC telemetry.']
    checks = [
        (state.get('bootId') and identity and state.get('arcController') == identity
         and state.get('decoderId') == DECODER, 'Check the screen identity and BT decoder.'),
        (state.get('owner') == 'Standalone' and state.get('mode') == 0, 'Select Standalone on the S31.'),
        (state['fresh'], 'Wait for fresh BT.'),
        (not state['fault'] and not state['updating'] and state['canControl'],
         'Check faults, maintenance and control availability on the screen.'),
        (not state['data']['Cool'], 'Cooling is active.'),
    ]
    return [why for passed, why in checks if not passed]


def matching(model, batch):
    return (isinstance(batch, dict) and isinstance(model.get('beans'), str) and model['beans']
            and model['beans'] == batch.get('beans') and finite(model.get('weight'))
            and finite(batch.get('weight')) and abs(model['weight'] - batch['weight']) < .05)


def check_load(state, model, source_version, version, identity):
    if (state.get('otaAllowed') is not True or state['running'] or state['pid']
            or state['assist'].get('busy') is not False or any(state['data'][k] for k in ('Heat','Fan','Drum','Cool'))):
        raise ValueError('Load only while idle with all outputs off.')
    if (model['controller'] != identity or model['decoder'] != state['decoderId']
            or source_version != version or not matching(model, state.get('batch'))):
        raise ValueError('The model must match this screen, firmware, decoder, bean name and weight.')


def review(state, detail, mode, version, identity):
    """Bind the review to the actual recipe, model, controller, session and command revision."""
    if mode not in MODES:
        raise ValueError('Choose heat or hybrid.')
    blockers = interlocks(state, version, identity)
    if not supported(state, version):
        return {'ok': True, 'physical_change': False, 'ready': False, 'blockers': blockers}
    a, cfg = state['assist'], state['autoControl']
    x = a['arc']
    profile = detail.get('profile')
    if profile is not None:
        profile = Profile.model_validate(profile).model_dump()
    batch = state.get('batch') or {}
    model = {k:x.get(k) for k in MODEL_FIELDS}
    charged = state['running'] and state['events'][0] == 0 and state['events'][5] == -1
    if not charged:
        blockers.append('A physical CHARGE and its mark are required before starting.')
    if state['pid'] or cfg.get('preheating') is not False or cfg.get('canStart') is not True:
        blockers.append('Check that automatic control is off and the controller is ready.')
    if cfg.get('period') != 1000:
        blockers.append('Check the controller period. ARC uses 1,000 ms.')
    if a.get('busy') is not False or a.get('profileState') != 'staged' or not profile:
        blockers.append('A staged profile is required. Paused sessions resume in standard mode only.')
    if a.get('persistPending') is not False or a.get('persistFailed') is not False:
        blockers.append('Verify the profile was saved successfully.')
    if (x.get('mode') != 'observe' or x.get('loaded') is not True
            or not ID.fullmatch(str(x.get('modelId', ''))) or not matching(x, batch)):
        blockers.append('Check the loaded model, bean name and green weight.')
    if mode == 'hybrid' and x.get('dual') is not True:
        blockers.append('Hybrid requires separate fan response evidence.')
    if charged and (not finite(a.get('chargeBT')) or not finite(x.get('charge'))
                    or abs(a['chargeBT'] - x['charge']) > 5):
        blockers.append('The charge reading must be within 5 °C of the model.')
    if profile:
        if (profile['id'],profile['revision']) != (a.get('profileId'),a.get('profileRevision')):
            blockers.append('The profile changed during review.')
        if not finite(x.get('weight')) or abs(profile['weight']-x['weight']) > .05 or profile['trim'] <= 0:
            blockers.append('Check the profile weight and heat trim.')
        if state['elapsed'] >= min(profile['maxSeconds'], profile['points'][-1][0]):
            blockers.append('The profile endpoint has passed.')
        if (not finite(cfg.get('limit')) or cfg['limit'] < profile['heatLimit']
                or state['data']['Heat'] > profile['heatLimit'] or
                (state['fresh'] and state['data']['BT'] >= profile['tempLimit'])):
            blockers.append('The temperature or heat limits are incompatible. Review the plan.')
    settings = {k: cfg.get(k) for k in ('kind','kp','ki','kd','limit','slew','period','b0','wc','wo')}
    scope = {'controller': identity, 'firmware': version, 'mode': mode, 'profile': profile,
             'model': model, 'batch': {k:batch.get(k) for k in ('beans','weight')},
             'charge_bt_c': a.get('chargeBT'), 'settings': settings,
             **{k:state[k] for k in ('session','controlEpoch','controlRevision','events','bootId')}}
    # This digest detects edits between review and start. The independent state key still applies.
    review_id = hashlib.sha256(json.dumps(scope, sort_keys=True, allow_nan=False).encode()).hexdigest()[:24]
    return {'ok': True, 'physical_change': False, **scope, 'ready': not blockers, 'blockers': blockers,
            'review_id': None if blockers else review_id, 'elapsed_seconds': state['elapsed'],
            'bt_c': state['data']['BT'] if state['fresh'] else None,
            'heat_percent': state['data']['Heat'], 'fan_percent': state['data']['Fan'],
            'current_plan': at(profile,state['elapsed']) if charged and profile else None,
            'plan_columns': ['seconds','target_bt_c','base_heat_percent','fan_percent'],
            'effect': 'Starting runs the staged profile on the S31. ARC can trim heat by up to 3 points within its limits.'
                      + (' Hybrid can add up to 2 exhaust points between Dry end and FC start.' if mode == 'hybrid' else ''),
            'operator_note': 'Confirm the loaded model came from a trusted Connect installation and supervise locally. '
                             'The model ID is a reference only. ' + MANUAL_NOTE}


def guidance(snapshot, profile):
    """One snapshot of measured and predicted error. No actuator recommendation loop."""
    out = {'ok': True, 'state': snapshot, 'physical_change': False, 'limit': MANUAL_NOTE}
    if (not snapshot['fresh'] or snapshot['fault'] or snapshot['updating']
            or snapshot['outputs']['cooling_on'] or not snapshot['running']):
        return dict(out, guidance='Live guidance requires a charged roast, fresh BT, no faults and no cooling or update.')
    live_arc = snapshot['arc_status']
    gap = live_arc.get('forecast_gap_c')
    if live_arc.get('bt_30s_c') is not None:
        out['arc_forecast'] = snapshot['assist']['arc']
        out['forecast_note'] = ('The model assumes current commands continue. The running controller can change them.'
                                if live_arc['forecast_source'] == 'model_held_outputs' else
                                'Projection of the last 15 seconds of BT. Changes to heat or airflow may alter it.')
    if not profile:
        return dict(out, guidance='No staged target curve. Report the readings and any available forecast only.')
    profile = Profile.model_validate(profile).model_dump()
    t = snapshot['elapsed_seconds']
    a = snapshot['assist']
    if (profile['id'] != a.get('profileId') or profile['revision'] != a.get('profileRevision')
            or a.get('profileState') not in ('staged','running','paused') or t >= profile['points'][-1][0]):
        return dict(out, guidance='No matching current profile within its planned time window.')
    _, target, heat, fan = at(profile, t)
    error = round(target - snapshot['bt_c'], 2)
    out.update(target_bt_c=round(target,2), error_c=error, current_gap_c=-error,
               reviewed_base_heat=round(heat,2), reviewed_fan=round(fan,2),
               gap_sign='Positive current_gap_c and forecast_gap_c mean above target. Legacy error_c is target minus BT.')
    if gap is not None and t + 30 <= profile['points'][-1][0]:
        out['forecast_gap_c'] = gap
    else:
        gap = None
    if a['profileState'] == 'paused':
        note = 'Profile paused. Check current output settings. Heat may still be on.'
    elif t < profile['trackAfter']:
        note = 'Early charge recovery. Compare the reviewed schedule and wait for tracking before interpreting a BT gap.'
    elif live_arc.get('predictive_profile_running'):
        note = ('The S31 is evaluating predictive corrections within the profile limits.'
                if live_arc['evaluating_corrections'] else
                'ARC is selected. The standard profile is currently controlling outputs. Check the reported ARC reason.')
    elif gap is not None and abs(error) <= 2 and abs(gap) > 2:
        note = ('BT is close to target. The 30-second forecast is ' + ('above' if gap > 0 else 'below')
                + ' the plan. Check recent command changes and probe delay before adjusting.')
    elif gap is not None and abs(error) > 2 and abs(gap) < abs(error):
        note = 'The forecast gap is smaller than the current gap. Review the delayed response before adding another correction.'
    elif abs(error) <= 2:
        note = 'BT is within the 2 °C review band. Check the trend before changing settings.'
    else:
        note = ('BT is below the curve.' if error > 0 else 'BT is above the curve.') + ' Review recent heat, airflow and delay.'
    return dict(out, guidance=note)
