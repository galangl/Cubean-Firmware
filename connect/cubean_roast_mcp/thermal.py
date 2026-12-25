"""Passive, process-local BT observations. Never polls or writes the controller."""
from collections import deque
from math import isfinite
import re

def number(v):
    return type(v) in (int, float) and -1e6 < v < 1e6 and isfinite(v)

class Thermal:
    def __init__(self):
        self.rows = deque(maxlen=901)
        self.context = None

    def observe(self, s, now, generation):
        a = s.get('autoControl') or {}
        d = s['data']
        assist = s.get('assist') or {}
        target = a.get('target', a.get('preheatTarget')) if a.get('preheating') else None
        if not number(target):
            target = None
        phase = ('calibration' if assist.get('busy') and assist.get('calibrationState') not in (None, 'idle')
                 else 'cooling' if d['Cool'] else 'preheat' if a.get('preheating')
                 else 'roast' if s['running'] else 'other')
        self.preheat = {}
        mode = None
        if phase == 'preheat':
            mode = ('predictive' if a.get('predictive') is True else
                    'fast' if a.get('fast') is True else
                    'pid' if a.get('fast') is False else 'unknown')
            self.preheat['preheat_mode'] = mode
            if mode == 'predictive':
                stage = a.get('preheatPhase')
                if stage in ('ramp', 'coast', 'hold', 'ready'):
                    self.preheat['preheat_stage'] = stage
                for source, dest in [('filteredRiseCMin','filtered_rise_c_min'),
                                     ('coastEstimateC','estimated_coast_rise_c')]:
                    if number(a.get(source)):
                        self.preheat[dest] = a[source]
        context = (generation, s.get('bootId'), s['session'], phase, target, assist.get('runId'), mode)
        r = self.rows
        if context != self.context or (r and not 0 <= now-r[-1][0] <= 25):
            r.clear()
        self.context = context
        if not s['fresh'] or s['fault'] or s['updating'] or not all(number(d.get(k)) for k in ('BT','Heat','Fan','Drum')):
            r.clear()
            return
        if not r or now-r[-1][0] >= 1:
            r.append((now,d['BT'],d['Heat'],d['Fan'],d['Drum']))

    def report(self, trace=False):
        if not self.rows:
            return {'available':False}
        r = list(self.rows)
        start, end = r[0][0], r[-1][0]
        target = self.context[4]
        peak = max(x[1] for x in r)
        out = dict(available=True, phase=self.context[3], observations=len(r),
                   span_s=round(end-start,2), start_c=r[0][1], peak_c=peak,
                   target_c=target, observed_overshoot_c=None if target is None else round(max(0,peak-target),2),
                   max_gap_s=round(max((b[0]-a[0] for a,b in zip(r,r[1:])),default=0),2),
                   source='Up to 901 passive status reads. Commands are settings. Peaks between reads may be missed. No causal fit.')
        out.update(self.preheat)
        for window in (30,60):
            w=[x for x in r if end-x[0]<=window]
            if len(w)>=4 and end-w[0][0]>=window*.65:
                mean=sum(x[0]-end for x in w)/len(w)
                dx=[x[0]-end-mean for x in w]
                out[f'bt_slope_{window}s_c_min']=round(60*sum(t*x[1] for t,x in zip(dx,w))/sum(t*t for t in dx),3)
        changes=[i for i in range(1,len(r)) if r[i][2:]!=r[i-1][2:]]
        if changes:
            i=changes[-1]
            out['latest_step']=dict(age_s=round(end-r[i][0],2), heat_pct=[r[i-1][2],r[i][2]],
                fan_pct=[r[i-1][3],r[i][3]],drum_changed=r[i-1][4]!=r[i][4],
                bt_change_since_first_observation_c=round(r[-1][1]-r[i][1],2))
            if r[i-1][2]>0 and r[i][2]==0 and r[i-1][3:]==r[i][3:] and i+1<len(r):
                p=max(r[i:],key=lambda x:x[1])
                out['observed_coast']=dict(rise_c=round(p[1]-r[i][1],2),peak_after_s=round(p[0]-r[i][0],2),
                    peak_at_latest_sample=p==r[-1])
        if trace:
            out['columns']=['seconds','bt_c','heat_pct','fan_pct','drum_setting']
            out['samples']=[[round(x[0]-start,2),*x[1:]] for x in r]
        return out

# FC10 supplies the first failure in the controller notice. Read only the
# known numerical diagnostic from a failed run. Never interpret arbitrary text.
_LEGACY_OFF = re.compile(
    r'Unsupported response; no candidate: Held-out off RMSE '
    r'([0-9]{1,3}\.[0-9]{4}) C; maximum ([0-9]{1,3}\.[0-9]{4}) C'
)
_PHASES = ('settling', 'heat_step', 'heater_off', 'analysing', 'review_verification',
           'verifying', 'cooling', 'complete', 'failed', 'cancelled')


def calibration_check(assist, notice=None):
    """Summarize one firmware run without an extra request or cached history."""
    if not isinstance(assist, dict) or assist.get('calibrationSchema') != 2:
        return None
    run, state = assist.get('runId'), assist.get('calibrationState')
    if type(run) is not int or not 0 < run <= 0xffffffff or state not in _PHASES:
        return None
    result = {'run_id': run, 'phase': state}
    elapsed = assist.get('calibrationSeconds')
    if number(elapsed) and elapsed >= 0:
        result['elapsed_s'] = elapsed
    plan = assist.get('calibrationPlan')
    if isinstance(plan, dict):
        if type(plan.get('stune')) is bool:
            result['stune'] = plan['stune']
        for key in ('heat', 'fan'):
            if number(plan.get(key)) and 0 < plan[key] <= 100:
                result['planned_' + key + '_pct'] = plan[key]
    details = assist.get('identification')
    pulse = details.get('pulsePercent') if isinstance(details, dict) else None
    if isinstance(details, dict):
        if number(pulse) and 0 < pulse <= 100:
            result['commanded_pulse_pct'] = pulse
        if number(details.get('signedBaselineCMin')):
            result['baseline_c_per_min'] = details['signedBaselineCMin']
        limit = details.get('baselineLimitCMin')
        if number(limit) and limit > 0:
            result['baseline_limit_c_per_min'] = limit
        if details.get('evaluated') is True:
            if number(details.get('heldOffBiasC')):
                result['held_off_predicted_minus_measured_c'] = details['heldOffBiasC']
            for key, name in [('heldOffRmse', 'held_off_rmse_c'), ('heldHeatRmse', 'held_heat_rmse_c'),
                              ('rmseLimit', 'rmse_limit_c')]:
                if number(details.get(key)) and 0 <= details[key] < 1000:
                    result[name] = details[key]
    elif state == 'failed' and isinstance(notice, str):
        match = _LEGACY_OFF.fullmatch(notice.strip())
        if match:
            result.update(held_off_rmse_c=float(match[1]), rmse_limit_c=float(match[2]),
                          source='firmware_notice')
    if state == 'failed':
        result['next_step'] = 'Export test data in the S31 dashboard before another test or reboot.'
        trend = result.get('baseline_c_per_min')
        if (assist.get('message') == 'sTune stopped before heating'
                and result.get('stune') and isinstance(details, dict)
                and details.get('evaluated') is False and number(pulse) and pulse == 0
                and trend is not None and abs(trend) > result.get('baseline_limit_c_per_min', float('inf'))):
            result['baseline_trend_exceeded'] = True
            result['next_step'] += ' Let the empty drum stabilize before reviewing a supervised retry.'
        error, limit = result.get('held_off_rmse_c'), result.get('rmse_limit_c')
        if error is not None and limit is not None and error > limit > 0:
            result['held_off_exceeded'] = True
            result['explanation'] = 'The model missed the heater-off temperature data reserved for validation.'
    return result


def calibration(detail):
    keys={'model':'gain tau delay r2 rmse verified verificationPeak',
          'identification':('evaluated supported baselineC baselineSdC baselineDriftC signedBaselineCMin '
                            'peakC offPeakC pulsePercent onsetDelaySeconds riseC heatR2 heatRmse offRmse '
                            'heldHeatRmse heldOffRmse heldOffBiasC rmseLimit baselineLimitCMin '
                            'offObservedSeconds windowSeconds'),
          'stune':'gain tau delay seconds predictedPeak baselinePeak predictedHold baselineHold kp ki',
          'calibrationPlan':'fan heat verifyTarget tempLimit baselineSeconds stepSeconds stune'}
    out={}
    for section, names in keys.items():
        raw=detail.get(section)
        if isinstance(raw,dict):
            flags = ('evaluated', 'supported', 'predictedHold', 'baselineHold', 'verified', 'stune')
            out[section]={k:raw[k] for k in names.split()
                          if (type(raw.get(k)) is bool if k in flags else number(raw.get(k)))}
    summary = calibration_check(detail)
    if summary:
        out['check'] = summary
    m=out.get('model',{})
    if (detail.get('calibrationState') in (None, 'complete')
        and m.get('verified') is True and all(number(m.get(k)) for k in ('gain','delay','tau'))
        and m['tau']>0 and m['gain']>0 and m['delay']>=0):
        out['verified_empty_drum']={'gain_c_per_heat_point':m['gain'],'delay_s':m['delay'],'tau_s':m['tau'],
                                     'time_to_63pct_s':round(m['delay']+m['tau'],2)}
    else:
        out['limitation']='No verified model in this read. Do not infer gain or lag from a cooling trace or PID settings.'
    return out
