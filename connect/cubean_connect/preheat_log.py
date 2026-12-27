"""Only the latest observed preheat. No identities, tickets or network details."""
import json
import time
from collections import deque
from math import isfinite

class PreheatLog:
    def __init__(self, folder):
        self.path = folder / 'preheat.json'
        self.rows = deque(maxlen=901)
        self.key = None

    def update(self, s):
        try:
            summary = s.get('thermal_dynamics', {})
            if not (s.get('ok') and s.get('fresh') and not s.get('fault') and
                    summary.get('available') and summary.get('phase')=='preheat'):
                self.rows.clear()
                return
            target = summary['target_c']
            outputs = s['outputs']
            values = [s['bt_c'],outputs['heat_percent'],outputs['fan_percent']]
            if not all(type(v) in (float,int) and isfinite(v) for v in [target,*values]):
                self.rows.clear()
                return
            mode = summary.get('preheat_mode')
            if mode not in ('fast','pid','predictive','quick_pi'):
                mode = 'unknown'
            stage = summary.get('preheat_stage')
            if stage not in ('ramp','coast','hold','ready'):
                stage = None
            key = (s.get('boot_id'),s.get('session'),target,mode)
            now = time.monotonic()
            if self.key != key or (self.rows and now-self.rows[-1][0]>25):
                self.rows.clear()
            self.key = key
            def safe(name):
                v = summary.get(name)
                return v if type(v) in (int,float) and isfinite(v) else None
            self.rows.append((now,*values,stage,safe('filtered_rise_c_min'),safe('estimated_coast_rise_c')))
            temp = self.path.with_suffix('.json.tmp')
            temp.write_text(json.dumps(dict(format='cubean-preheat-1',target_c=target,
                columns=['seconds','bt_c','heat_pct','fan_pct'],observed_at=s.get('observed_at'),
                preheat_mode=mode,
                predictive_columns=['stage','filtered_rise_c_min','estimated_coast_rise_c'],
                predictive_rows=[r[4:] for r in self.rows] if mode in ('predictive','quick_pi') else [],
                rows=[[round(r[0]-self.rows[0][0],2),*r[1:4]] for r in self.rows])),encoding='utf8')
            temp.replace(self.path)
        except (OSError,TypeError,ValueError,KeyError,AttributeError):
            self.rows.clear()
