"""Persistent, read-only observation and conservative BETWEEN-roast learning.

No method in Store sends a control command. Candidate generation is deliberately
separate from staging/applying a candidate. SQLite WAL commits retain evidence
across application restarts; interrupted data never becomes a completed roast.
"""
from __future__ import annotations
import asyncio
import hashlib
import json
import math
import os
from pathlib import Path
import sqlite3
import statistics as stats
import threading
import time
from . import roastsense, arc
from contextlib import contextmanager
from .bridge import BridgeError, utc
from .models import Profile, at


def pack(x): return json.dumps(x, allow_nan=False, sort_keys=True, separators=(',', ':'))
def digest(x): return hashlib.sha256(pack(x).encode()).hexdigest()[:24]
def average(xs): return sum(xs)/len(xs) if xs else 0.0

def default_directory():
    root = Path(os.environ.get('LOCALAPPDATA', Path.home() / '.local/share'))
    return root / 'CubeanConnect' / 'roasts'


def solve3(rows):
    """Small normalized least-squares system; reject poorly excited data."""
    if len(rows)<90:return None
    means=[average([r[i] for r in rows]) for i in range(3)]
    scales=[stats.pstdev([r[i] for r in rows]) for i in range(2)]
    if scales[0]<2 or scales[1]<3:return None
    correlation=average([(r[0]-means[0])*(r[1]-means[1]) for r in rows])/scales[0]/scales[1]
    if abs(correlation)>.97:return None
    xx=xy=yy=xz=yz=0
    for t,h,v in rows:
        x=(t-means[0])/scales[0];y=(h-means[1])/scales[1];z=v-means[2]
        xx+=x*x;yy+=y*y;xy+=x*y;xz+=x*z;yz+=y*z
    det=xx*yy-xy*xy
    if det<.03*xx*yy:return None
    a=(xz*yy-yz*xy)/det/scales[0];b=(yz*xx-xz*xy)/det/scales[1]
    c=means[2]-a*means[0]-b*means[1]
    return a,b,c


def fit_loaded(rows):
    """Provisional local dT/dt=a*T+b*heat+c model; fixed-fan regions only.

    Normal roasts often do not excite independent inputs. In that case no model
    is returned. The held-out error is a derivative prediction, NOT proof of a
    full-roast prediction, causal identification or PID validation.
    """
    samples={int(r[0]):r for r in rows if len(r)>=5 and all(isinstance(r[i],(int,float)) and math.isfinite(r[i]) for i in (0,1,3,4))}
    best=None
    for delay in range(0,61,5):
        train=[];meta=[]
        for t,r in samples.items():
            if t<180 or t-5 not in samples or t-delay not in samples:continue
            prev=samples[t-5];heat=samples[t-delay][3]
            fan_window=[samples[k][4] for k in range(t-max(delay,5),t+1) if k in samples]
            if len(fan_window)!=max(delay,5)+1 or max(fan_window)-min(fan_window)>1:continue
            derivative=(r[1]-prev[1])/5
            if not 60<r[1]<220 or abs(derivative)>1.5:continue
            train.append((prev[1],heat,derivative));meta.append((r[1],r[4]))
        cut=int(len(train)*.7)
        if cut<100 or len(train)-cut<45:continue
        coef=solve3(train[:cut])
        if not coef:continue
        a,b,c=coef
        if not -1/15<a<-1/600 or not .0001<b<1:continue
        tau=-1/a;gain=b*tau
        if not .01<gain<30:continue
        test=train[cut:];rmse=math.sqrt(average([(v-(a*t+b*h+c))**2 for t,h,v in test]))
        baseline=math.sqrt(average([(v-average([r[2] for r in train[:cut]]))**2 for _,_,v in test]))
        if baseline<.01 or rmse>.7*baseline or rmse>.12:continue
        if best is None or rmse<best['validation_rmse_c_per_s']:
            best=dict(kind='loaded_local_provisional',gain=gain,tau=tau,delay=delay,b0=b,offset=c,
                      validation_rmse_c_per_s=rmse,validation_rows=len(test),training_rows=cut,
                      low=min(m[0] for m in meta),high=max(m[0] for m in meta),
                      fan_min=min(m[1] for m in meta),fan_max=max(m[1] for m in meta),
                      verified=False,limitations='Passive correlation; changing beans, losses and fan can remain confounded. Not a PID tuning or causal validation.')
    # A fit pushed to a search boundary has unresolved delay.
    if best and best['delay']==60:return None
    return best


class Store:
    def __init__(self, directory=None):
        self.directory=Path(directory or default_directory());self.directory.mkdir(parents=True,exist_ok=True)
        self.path=self.directory/'cubean.sqlite3';self.lock=threading.RLock()
        with self.db() as db:
            db.executescript('''
            PRAGMA journal_mode=WAL;
            CREATE TABLE IF NOT EXISTS roasts(id TEXT PRIMARY KEY, controller TEXT, boot TEXT, session INTEGER, created TEXT, updated TEXT, status TEXT, context TEXT, profile TEXT, settings TEXT, observations TEXT, analysis TEXT, feedback TEXT DEFAULT '{}');
            CREATE TABLE IF NOT EXISTS samples(roast TEXT, sec INTEGER, row TEXT, PRIMARY KEY(roast,sec));
            CREATE TABLE IF NOT EXISTS optical(roast TEXT, sec INTEGER, row TEXT, PRIMARY KEY(roast,sec));
            CREATE TABLE IF NOT EXISTS candidates(id TEXT PRIMARY KEY, roast TEXT, created TEXT, status TEXT, body TEXT);
            CREATE TABLE IF NOT EXISTS models(id TEXT PRIMARY KEY, controller TEXT, created TEXT, context TEXT, body TEXT);
            CREATE TABLE IF NOT EXISTS calibrations(id TEXT PRIMARY KEY, controller TEXT, created TEXT, body TEXT);
            ''')
        self.last_error=None;self.last_seen=None
        self._arc_cache = (0., {})
        self._sensor_cache = (0., {'state': 'unavailable'})

    def arc_live(self):
        stamp, result = self._arc_cache
        if self.last_error or time.monotonic()-stamp > 5:
            return {'state':'offline' if stamp else 'unavailable'}
        return result

    def arc_report(self, rid, curve=False):
        r=self.roast(rid,True)
        if not curve and 'arc' in r['analysis']:
            return r['analysis']['arc']
        earlier=[]
        if not arc.reason(r):
            with self.lock,self.db() as db:
                ids=db.execute("""SELECT id FROM roasts WHERE status='complete'
                        AND controller=? AND rowid < (SELECT rowid FROM roasts WHERE id=?)
                        ORDER BY rowid DESC LIMIT 60""",(r['controller'],rid)).fetchall()
            for row in ids:
                prev=self.roast(row[0],True)
                if arc.key(prev)==arc.key(r) and not arc.reason(prev) and abs(arc.charge(prev)-arc.charge(r))<=5:
                    earlier.append(prev)
                    if len(earlier)>=7:break
        report=arc.summary(r,earlier)
        if not curve:report.pop('curve',None)
        return report

    def meter(self):
        stamp, result = self._sensor_cache
        if self.last_error or time.monotonic()-stamp > 5:
            return {'state':'offline'} if stamp else {'state':'unavailable'}
        return result

    @staticmethod
    def save_optical(db, rid, rows):
        if not rows:
            return
        last = db.execute('SELECT MAX(sec) FROM optical WHERE roast=?', (rid,)).fetchone()[0]
        db.executemany('INSERT OR IGNORE INTO optical VALUES(?,?,?)',
                       ((rid, r[0], pack(r)) for r in rows if last is None or r[0]>last))

    @contextmanager
    def db(self):
        conn=sqlite3.connect(self.path,timeout=10);conn.row_factory=sqlite3.Row
        try:
            with conn: yield conn
        finally: conn.close()

    def ingest(self, observation):
        s=observation['state'];controller=observation['controller'];boot=s.get('bootId')
        if not boot: return None # Old firmware has no reliable reboot identity.
        self.last_seen=utc();self.last_error=None
        optical=observation.get('optical', [])
        live=roastsense.live(s)
        if optical:
            # Shared immutable snapshot. Local review never polls the screen.
            ag={r[0]:r[1] for r in optical}
            live['curve']=[[r[0],r[1],ag.get(r[0])] for r in observation['rows']]
            live['recorded']=len(optical)
        self._sensor_cache=(time.monotonic(),live)
        a=s.get('assist',{})
        sample=a.get('arc')
        if s.get('running') and s.get('fresh') and not s.get('fault') and not s.get('more'):
            if not isinstance(sample,dict):
                rows=observation['rows'][-18:]
                d={q[0]:q for q in rows if arc.valid(q)}
                latest=max(d,default=0)
                bt=arc.trend30(d,latest) if latest and 0<=s['elapsed']-latest<=2 else None
                sample=dict(mode='observe',bt30=bt,ror30=(bt-d[latest][1])*2 if bt is not None else None,
                            reason='Connect BT trend' if bt is not None else 'Waiting for post-charge BT')
            self._arc_cache=(time.monotonic(),dict(sample,state='live',sec=s['elapsed'],bt=s['data'].get('BT')))
        else:
            self._arc_cache=(time.monotonic(),{'state':'idle' if not s.get('running') else 'unavailable'})
        if s['session']==0 or not observation['rows']:return None
        roast_id=digest([controller,boot,s['session']]);details=observation.get('details',{});a=s.get('assist',{})
        context={'batch':s.get('batch',{}),'firmware':observation['firmware'],'decoder':s.get('decoderId','unknown'),'controller':controller}
        if isinstance(s.get('arcController'),str) and s['arcController']:
            context['arcScreen']=s['arcController']
        profile=details.get('profile');config=s.get('autoControl',{})
        settings={k:config.get(k) for k in ['kind','kp','ki','kd','limit','slew','period','b0','wc','wo']}
        status='recording' if s['running'] else 'complete' if s['events'][5]>=0 else 'ended_without_drop'
        if s.get('more'):status='backfilling'
        with self.lock,self.db() as db:
            # Any earlier still-recording session on this screen ended unobserved.
            stale=db.execute("SELECT id FROM roasts WHERE controller=? AND id!=? AND status IN ('recording','backfilling')",(controller,roast_id)).fetchall()
            for row in stale:db.execute("UPDATE roasts SET status='interrupted',analysis=? WHERE id=?",(pack({'decision':'inconclusive','reason':'Controller restarted or session changed before its ending was observed.'}),row['id']))
            old=db.execute('SELECT * FROM roasts WHERE id=?',(roast_id,)).fetchone()
            if old and old['status'] not in ('recording','backfilling'):
                return roast_id  # Finalized evidence is immutable; later setup/calibration uses a different context.
            events=json.loads(old['observations']) if old else []
            obs={'sec':s['elapsed'],'pid':s['pid'],'profileState':a.get('profileState'),'fault':s['fault'],'manualChanges':a.get('manualChanges',0),'target':a.get('target'),'tracking':a.get('tracking',False),'outputs':s['data']}
            if 'fresh' in s:obs['fresh']=s['fresh']
            if 'chargeBT' in a:obs['chargeBT']=a.get('chargeBT')
            if isinstance(a.get('arc'),dict):
                obs['arc']={k:a['arc'].get(k) for k in ('mode','modelId','bt30','ror30','dh','df','optimizing','modelForecast')}
            if old and json.loads(old['context']).get('batch')!=context.get('batch'):obs['batchChanged']=True
            if not events or obs['sec']!=events[-1]['sec']:events.append(obs)
            elif obs!=events[-1]:events[-1]=obs
            events=events[-4000:]
            if not old:
                db.execute('INSERT INTO roasts(id,controller,boot,session,created,updated,status,context,profile,settings,observations,analysis) VALUES(?,?,?,?,?,?,?,?,?,?,?,?)',(roast_id,controller,boot,s['session'],utc(),utc(),status,pack(context),pack(profile),pack(settings),pack(events),'{}'))
            else:
                # Once an actual profile run starts, keep its exact target and gains.
                existing=json.loads(old['profile'])
                if not any(x.get('profileState') in ('running','paused','ended') for x in json.loads(old['observations'])):
                    db.execute('UPDATE roasts SET profile=?,settings=?,context=? WHERE id=?',(pack(profile),pack(settings),pack(context),roast_id))
                db.execute('UPDATE roasts SET updated=?,status=?,observations=? WHERE id=?',(utc(),status,pack(events),roast_id))
            self.save_optical(db, roast_id, optical)
            for row in observation['rows']:
                db.execute('INSERT OR IGNORE INTO samples VALUES(?,?,?)',(roast_id,int(row[0]),pack(row)))
        if status not in ('recording','backfilling') and (not old or old['status']!=status):self.analyse(roast_id)
        return roast_id

    def save_import(self, item):
        """Commit only the previewed history record. Never synthesize an observed session."""
        rid, rows, source = item['id'], item['samples'], item['source']
        context = {'batch': item['batch'], 'import': source, 'controller': source['screen']}
        analysis = {'schema': 1, 'decision': 'imported_history', 'learning_eligible': False,
                    'quality': item['quality'], 'pid_validation': 'Not established',
                    'reason': 'Saved curve for review. Imported history cannot verify PID activity, faults or profile tracking.'}
        now = utc()
        with self.lock, self.db() as db:
            added = db.execute('''INSERT INTO roasts
                (id,controller,boot,session,created,updated,status,context,profile,settings,observations,analysis)
                VALUES(?,?,?,?,?,?,?,?,?,?,?,?) ON CONFLICT(id) DO NOTHING''',
                (rid,source['screen'] or 'file','import',0,now,now,'imported',pack(context),
                 'null','{}','[]',pack(analysis))).rowcount
            if added:
                self.save_optical(db, rid, item.get('optical', []))
                db.executemany('INSERT INTO samples VALUES(?,?,?)',
                               ((rid, row[0], pack(row)) for row in rows))
        return {'id': rid, 'duplicate': not added}

    def roast(self, roast_id, samples=False):
        with self.lock,self.db() as db:
            r=db.execute('SELECT * FROM roasts WHERE id=?',(roast_id,)).fetchone()
            if not r:raise ValueError('Roast not found')
            out=dict(r)
            for k in ('context','profile','settings','observations','analysis','feedback'):out[k]=json.loads(out[k])
            if samples:
                sensor=[json.loads(r[0]) for r in db.execute('SELECT row FROM optical WHERE roast=? ORDER BY sec',(roast_id,))]
                if sensor:
                    out['roast_sense']=roastsense.packet(sensor)
            if samples:out['samples']=[json.loads(r[0]) for r in db.execute('SELECT row FROM samples WHERE roast=? ORDER BY sec',(roast_id,))]
            return out

    def list_roasts(self, limit=50):
        with self.lock,self.db() as db:
            rs=db.execute('SELECT id,created,status,context,analysis,feedback FROM roasts ORDER BY created DESC LIMIT ?',(min(200,max(1,limit)),)).fetchall()
        return [{**dict(r),'context':json.loads(r['context']),'analysis':json.loads(r['analysis']),'feedback':json.loads(r['feedback'])} for r in rs]

    def comparable_key(self,r):
        p=r.get('profile')
        if not p:return None
        # Identical target/fan/limits and gains, exact bean/context, nominal weight;
        # heat schedule/revision intentionally omitted for candidate evaluation.
        arc_modes=sorted({(o['arc']['mode'],o['arc'].get('modelId') or '') for o in r.get('observations',[])
                          if o.get('arc',{}).get('mode') in ('heat','hybrid')})
        return digest([r['controller'],r['context'],r['settings'],*([arc_modes] if arc_modes else []),p['context'],p['weight'],p['trackAfter'],p['heatLimit'],p['trim'],p['tempLimit'],[[q[0],q[1],q[3]] for q in p['points']]])

    def analyse(self, roast_id):
        r=self.roast(roast_id,True);rows=r['samples'];valid=[q for q in rows if q[1] is not None]
        if r['status']=='imported':return r['analysis']
        duration=rows[-1][0] if rows else 0
        gap=max([b[0]-a[0] for a,b in zip(valid,valid[1:])]+[rows[0][0] if rows else 999])
        coverage=len(valid)/max(1,duration)
        obs=r['observations'];p=r['profile'];manual=max([o.get('manualChanges',0) for o in obs]+[0]);fault=any(o['fault'] for o in obs)
        analysis={'schema':1,'analysed_at':utc(),'quality':{'coverage':min(1,coverage),'largest_gap_seconds':gap,'samples':len(rows),'fault':fault,'manual_adjustments':manual},'decision':'inconclusive','reason':'Insufficient or interrupted data','pid_validation':'Not established','taste_is_separate':True}
        eligible=r['status']=='complete' and len(valid)>=180 and coverage>=.98 and gap<=3 and not fault
        if eligible:
            model=fit_loaded(valid)
            if model:
                model_id=digest([roast_id,model]);model.update(id=model_id,source_roasts=[roast_id],weight=r['context'].get('batch',{}).get('weight'),firmware=r['context'].get('firmware'),decoder=r['context'].get('decoder'),profile_context=r['profile']['context'] if r.get('profile') else r['context'].get('batch',{}).get('beans',''))
                with self.lock,self.db() as db:db.execute('INSERT OR REPLACE INTO models VALUES(?,?,?,?,?)',(model_id,r['controller'],utc(),pack(r['context']),pack(model)))
                analysis['model_id']=model_id
            else:analysis['model_note']='A normal roast did not identify gain, delay and response time independently; no gains inferred.'
        actual_auto=bool(p) and any(o.get('profileState')=='running' for o in obs)
        if not actual_auto:
            analysis.update(decision='observed_manual',reason='Roast saved without evidence of active profile following. Response evidence may help future plans; inactive or unobserved PID was not validated.')
        elif p:
            tracked=[q for q in valid if p['trackAfter']<=q[0]<=p['points'][-1][0]]
            if tracked:
                errors=[at(p,q[0])[1]-q[1] for q in tracked]
                analysis['tracking']={'mae_c':average([abs(e) for e in errors]),'peak_overshoot_c':max(0,-min(errors)),'rmse_c':math.sqrt(average([e*e for e in errors])),'evaluated_seconds':[tracked[0][0],tracked[-1][0]],'at_heat_limit_fraction':average([float(q[3]>=p['heatLimit']-1) for q in tracked]),'heat_variation':sum(abs(b[3]-a[3]) for a,b in zip(tracked,tracked[1:]))}
                complete_window=tracked[-1][0]>=p['points'][-1][0]-2 and tracked[0][0]<=p['trackAfter']+2
                active_window=[o for o in obs if p['trackAfter']<=o['sec']<p['points'][-1][0]-2]
                controlled=bool(active_window) and all(o.get('profileState')=='running' and o.get('pid') for o in active_window)
                if eligible and manual==0 and complete_window and controlled:
                    analysis.update(decision='needs_comparable_roast',reason='Valid supervised profile run. Repeat with the same context before schedule learning.',pid_validation='Observed with beans for this profile/context; not a general stability certification')
                    analysis['learning_eligible']=True
                else:analysis.update(decision='inconclusive',reason='Manual intervention, incomplete tracking window, missing data or a fault excludes this roast from automatic schedule learning.')
        if not eligible:analysis['learning_eligible']=False
        # Isolate observer analysis from the classic learner and the recording loop.
        if r['status']=='complete':
            try:analysis['arc']=self.arc_report(roast_id)
            except (ValueError,TypeError,ArithmeticError,KeyError,IndexError) as e:
                analysis['arc']={'status':'observer','reason':'ARC analysis unavailable: '+str(e)[:120]}
        with self.lock,self.db() as db:db.execute('UPDATE roasts SET analysis=? WHERE id=?',(pack(analysis),roast_id))
        if analysis.get('learning_eligible'):self.learn(roast_id)
        return self.roast(roast_id)['analysis']

    def comparable(self,r):
        key=self.comparable_key(r);result=[]
        if not key:return result
        with self.lock,self.db() as db:ids=[row[0] for row in db.execute("SELECT id FROM roasts WHERE controller=? AND status='complete' ORDER BY created DESC LIMIT 100",(r['controller'],))]
        for rid in ids:
            other=self.roast(rid,True)
            if other['analysis'].get('learning_eligible') and self.comparable_key(other)==key and other['samples'] and r['samples'] and other['samples'][0][1] is not None and r['samples'][0][1] is not None and abs(other['samples'][0][1]-r['samples'][0][1])<=5:result.append(other)
        return result

    def learn(self,roast_id):
        r=self.roast(roast_id,True);p=r['profile'];analysis=r['analysis'];peers=self.comparable(r)
        same=[x for x in peers if x['profile']==p]
        with self.lock,self.db() as db:
            candidates=[json.loads(x[0]) for x in db.execute('SELECT body FROM candidates WHERE status!=?',('rejected',))]
        parent_candidate=next((x for x in candidates if x['profile']==p and x['context_key']==self.comparable_key(r)),None)
        if parent_candidate:
            baseline=[self.roast(x,True) for x in parent_candidate['source_roasts']]
            baseline=[x for x in baseline if self.comparable_key(x)==self.comparable_key(r)]
            if baseline:
                old=average([x['analysis']['tracking']['mae_c'] for x in baseline]);new=average([x['analysis']['tracking']['mae_c'] for x in same])
                overshoot=average([x['analysis']['tracking']['peak_overshoot_c'] for x in same]);old_overshoot=average([x['analysis']['tracking']['peak_overshoot_c'] for x in baseline])
                analysis['comparison']={'source_roasts':[x['id'] for x in baseline],'candidate_roasts':[x['id'] for x in same],'baseline_mae_c':old,'candidate_mae_c':new,'status':'candidate_not_improved' if new>old*1.05 or overshoot>old_overshoot+2 else 'observed_improvement' if len(same)>=3 and new<old*.95 else 'more_repeats_needed','threshold_note':'5% error and 2 C overshoot are review heuristics, not hardware acceptance limits.'}
                if analysis['comparison']['status']=='candidate_not_improved':
                    analysis.update(decision='candidate_not_improved',reason='No further revision generated. Review or stage the retained parent profile to roll back.')
                    with self.lock,self.db() as db:db.execute('UPDATE roasts SET analysis=? WHERE id=?',(pack(analysis),roast_id))
                    return
        if len(same)<(3 if parent_candidate else 2):
            if parent_candidate:
                with self.lock,self.db() as db:db.execute('UPDATE roasts SET analysis=? WHERE id=?',(pack(analysis),roast_id))
            return
        pending=next((x for x in candidates if x['parent_profile']==p and x['context_key']==self.comparable_key(r)),None)
        if pending:
            analysis.update(decision='candidate_ready',candidate_id=pending['id'],reason='An existing proposal for this exact parent profile is awaiting supervised evaluation; no duplicate revision generated.')
            with self.lock,self.db() as db:db.execute('UPDATE roasts SET analysis=? WHERE id=?',(pack(analysis),roast_id))
            return
        mae=average([x['analysis']['tracking']['mae_c'] for x in same[:3]])
        if mae<=2:
            analysis.update(decision='no_change',reason='Mean tracking error is within the initial 2 C review threshold; retain the settings. This is a review heuristic, not a cup-quality score.')
        elif any(x['analysis']['tracking']['at_heat_limit_fraction']>.1 for x in same[:3]):
            analysis.update(decision='review_limits_or_target',reason='Heat saturation suggests insufficient authority. No automatic increase to limits or gain changes proposed.')
        else:
            candidate=json.loads(pack(p));candidate['revision']=p['revision']+1
            changes=[]
            arc_model=analysis.get('arc',{}).get('model')
            shifted=[]
            for point in candidate['points']:
                t=point[0]
                if t<p['trackAfter']:continue
                correction=[]
                for peer in same[:3]:
                    nearby=[q[3]-at(p,q[0])[2] for q in peer['samples'] if abs(q[0]-t)<=15 and q[0]>=p['trackAfter'] and q[1] is not None]
                    if nearby:correction.append(average(nearby))
                delta=.25*average(correction)
                if arc_model and arc_model['low']<=point[1]<=arc_model['high'] and arc_model['hMin']<=point[2]<=arc_model['hMax'] and arc_model['fMin']<=point[3]<=arc_model['fMax']:
                    # Error AFTER the learned transport delay and 10 s of response.
                    look=t+arc_model['lh']+10
                    if look<=p['points'][-1][0]-5:
                        errs=[]
                        for peer in same[:3]:
                            window=[at(p,q[0])[1]-q[1] for q in peer['samples']
                                    if abs(q[0]-look)<=4 and q[1] is not None]
                            if len(window)>=7:errs.append(average(window))
                        if len(errs)==len(same[:3]) and (min(errs)>1 or max(errs)<-1):
                            delta+=max(-1,min(1,.2*average(errs)))
                            shifted.append([t,look])
                delta=max(-3,min(3,delta))
                delta=max(0,min(p['heatLimit'],point[2]+delta))-point[2]
                point[2]=round(max(0,min(p['heatLimit'],point[2]+delta)),2)
                changes.append([t,round(delta,2)])
            if max([abs(c[1]) for c in changes]+[0])<.25:
                analysis.update(decision='no_change',reason='Feedback corrections do not support a meaningful schedule change; keep the current revision.')
            else:
                Profile.model_validate(candidate)
                cid=digest([p['id'],p['revision'],[x['id'] for x in same[:3]],candidate])
                proposal={'id':cid,'profile':candidate,'parent_profile':p,'source_roasts':[x['id'] for x in same[:3]],'context_key':self.comparable_key(r),'changes':changes,'gain_and_fan_unchanged':True,'expected_improvement':'Unmeasured; requires a supervised comparison roast.','method':'Move 25% of repeatable feedback heat correction into the next base schedule, capped at 3 percentage points. No extrapolated timing shift without identified delay.','model_id':analysis.get('model_id')}
                if shifted:
                    proposal.update(arc_id=arc_model['id'],lookahead=shifted,
                        method='25% of feedback plus up to one point from same-sign errors after the fitted heater delay plus 10 s. Total change limited to 3 points. Review separately.')
                with self.lock,self.db() as db:db.execute('INSERT OR IGNORE INTO candidates VALUES(?,?,?,?,?)',(cid,roast_id,utc(),'draft',pack(proposal)))
                analysis.update(decision='candidate_ready',candidate_id=cid,reason='A bounded next-roast heater schedule is ready for review. Target, fan, heat ceiling and PID/ADRC gains remain unchanged.')
        with self.lock,self.db() as db:db.execute('UPDATE roasts SET analysis=? WHERE id=?',(pack(analysis),roast_id))

    def candidates(self):
        with self.lock,self.db() as db:return [{'status':r['status'],**json.loads(r['body'])} for r in db.execute('SELECT status,body FROM candidates ORDER BY created DESC LIMIT 50')]

    def candidate(self,cid):
        return next((x for x in self.candidates() if x['id']==cid),None)

    def decide(self,cid,decision):
        if decision not in ('reviewed','rejected'):raise ValueError('Decision is reviewed or rejected; this does not stage or start anything')
        if not self.candidate(cid):raise ValueError('Candidate not found')
        with self.lock,self.db() as db:db.execute('UPDATE candidates SET status=? WHERE id=?',(decision,cid))
        return {'ok':True,'decision':decision,'physical_change':False}

    def feedback(self,rid,notes,rating=None):
        self.roast(rid)
        if not isinstance(notes,str) or len(notes)>2000 or rating is not None and (type(rating) is not int or not 1<=rating<=10):raise ValueError('Taste notes: up to 2000 characters; optional rating 1–10')
        with self.lock,self.db() as db:db.execute('UPDATE roasts SET feedback=? WHERE id=?',(pack({'notes':notes,'rating':rating,'recorded':utc(),'separate_from_tracking':True}),rid))
        return {'ok':True,'physical_change':False}

    def models(self,controller=None):
        with self.lock,self.db() as db:
            rows=db.execute('SELECT * FROM models ORDER BY created DESC LIMIT 50').fetchall()
        return [{'controller':r['controller'],'context':json.loads(r['context']),**json.loads(r['body'])} for r in rows if controller is None or r['controller']==controller]

    def calibration(self,controller,boot,detail,rows):
        cid=digest([controller,boot,detail.get('runId')]);body={'id':cid,'boot':boot,'detail':detail,'samples':rows,'columns':['sec','bt','heat','fan','phase']}
        with self.lock,self.db() as db:
            db.execute('INSERT OR REPLACE INTO calibrations VALUES(?,?,?,?)',(cid,controller,utc(),pack(body)))
            m=detail.get('model',{});p=detail.get('candidate',{})
            if m.get('verified') and detail.get('calibrationState')=='complete':
                model={**m,'id':cid,'kind':'empty_drum_verified','source_calibration':cid,'low':p.get('testedLow'),'high':p.get('testedHigh'),'fan_min':p.get('testedFan'),'fan_max':p.get('testedFan'),'weight':0,'b0':p.get('b0'),'limitations':'Empty drum at this fan and temperature range; not bean validated.'}
                db.execute('INSERT OR REPLACE INTO models VALUES(?,?,?,?,?)',(cid,controller,utc(),pack({'scope':'empty_drum'}),pack(model)))

    def assess(self,p,controller=None):
        p=Profile.model_validate(p).model_dump();models=self.models(controller);usable=[m for m in models if m.get('kind')=='loaded_local_provisional' and m.get('weight')==p['weight'] and m.get('profile_context')==p['context']]
        issues=[];coverage=0;total=max(1,p['points'][-1][0]-p['trackAfter'])
        for a,b in zip(p['points'],p['points'][1:]):
            if b[0]<=p['trackAfter']:continue
            slope=(b[1]-a[1])/(b[0]-a[0])
            model=next((m for m in usable if m['low']<=min(a[1],b[1]) and m['high']>=max(a[1],b[1]) and m['fan_min']<=min(a[3],b[3]) and m['fan_max']>=max(a[3],b[3])),None)
            if model:
                coverage+=b[0]-max(a[0],p['trackAfter']);needed=(slope+(a[1]+b[1])/2/model['tau']-model['offset'])/model['b0']
                if needed<0 or needed>p['heatLimit']:issues.append({'segment':[a[0],b[0]],'reason':'Model estimates output outside profile heat limits','estimated_heat_percent':round(needed,1)})
            else:issues.append({'segment':[a[0],b[0]],'reason':'No matching loaded model covers this temperature, batch and fan region; supervised test needed'})
        return {'ok':True,'assessment':'needs_review' if issues else 'plausible_within_provisional_model','coverage_fraction':min(1,coverage/total),'issues':issues,'limits':'Passive models do not prove feasibility or cup quality; no automatic curve edits or outputs were applied.'}

    def pid_candidate(self,model_id,kind=1):
        from .models import Preset
        model=next((m for m in self.models() if m.get('id')==model_id),None)
        if not model or model.get('kind')!='loaded_local_provisional':raise ValueError('Choose an identified loaded model; empty-drum settings come from its verified calibration result')
        source=self.roast(model['source_roasts'][0]);old=source['settings'];tau=model['tau'];gain=model['gain'];delay=model['delay']
        lag=max(30,tau*.5,delay*3);kp=tau/(gain*(lag+delay));ki=kp/min(tau,4*(lag+delay));period=int(old.get('period') or 1000)
        draft=Preset.model_validate(dict(schema=1,revision=1,name='Loaded model proposal '+model_id[:8],scope='beans',kind=kind,kp=kp,ki=ki,kd=0.0,limit=float(old.get('limit') or 70),slew=min(float(old.get('slew') or 5),5.0),period=period,b0=model['b0'],wc=max(.001,min(.03,1/lag)),wo=min(.5/(period/1000),max(.001,min(.03,1/lag))*5),fan=int(round(model['fan_min'])),band=2.0,dwell=30.0,timeout=30.0)).model_dump()
        return {'preset':draft,'source_model':model_id,'source_roasts':model['source_roasts'],'status':'unverified_candidate','comparison':{'previous':old,'proposed':draft},'requirements':'Review while idle, save as a separate preset, then validate during a supervised matching batch. Passive fit does not establish stability; no deliberate bean oscillation test is started.','method':'Conservative delayed first-order PI proposal; Kd=0; b0=K/tau; sample-time observer bound applied.'}


    def profile_from_roast(self,rid):
        r=self.roast(rid,True);rows=r['samples']
        if r['status']=='imported':
            issue=r['context']['import'].get('draft_blocked')
            if issue != '' or not rows or len(rows)!=r['analysis']['quality']['samples']:
                raise ValueError('Review only: '+(issue or 'Incomplete saved roast.'))
        elif r['status']!='complete' or len(rows)<2 or any(x[1] is None for x in rows):raise ValueError('Use a complete roast with valid BT and applied heat/fan')
        n=min(64,len(rows));pts=[]
        for i in range(n):
            q=rows[round(i*(len(rows)-1)/(n-1))];pts.append([q[0],q[1],q[3],q[4]])
        pts[0][0]=0
        p=dict(schema=1,revision=1,id='saved-'+rid,name='Saved roast '+r['created'][:16],context=str(r['context'].get('batch',{}).get('beans',''))[:128],weight=r['context'].get('batch',{}).get('weight',0),trackAfter=90,maxSeconds=int(pts[-1][0]),heatLimit=max(1,max(x[2] for x in pts)),trim=10,fanMinimum=max(10,min(x[3] for x in pts)),tempLimit=min(240,max(x[1] for x in pts)+10),points=pts)
        if r['status']=='imported':
            p['name']='Imported '+rid[:8]
            p['context']=' '.join(p['context'].split())
        return Profile.model_validate(p).model_dump()


async def observe_loop(bridge,store):
    completed=set();cal_key=None;cal_rows=[]
    while True:
        try:
            observation=await bridge.observe()
            await asyncio.to_thread(store.ingest,observation)
            d=observation.get('details',{});key=(observation['controller'],observation['state'].get('bootId'),d.get('runId'))
            if d.get('runId') and key not in completed:
                if key!=cal_key:cal_key=key;cal_rows=[]
                rows=cal_rows
                for _ in range(1):
                    page=await bridge.assist_read('calibrationData',len(rows))
                    if page.get('assist',{}).get('runId')!=key[2] or bridge.boot_id!=key[1]:raise ValueError('Calibration changed during export')
                    rows.extend(page.get('samples',[]))
                    if not page.get('more'):break
                await asyncio.to_thread(store.calibration,key[0],key[1],d,rows)
                if not page.get("more") and d.get("calibrationState") in ("complete","failed","cancelled"):completed.add(key)
            delay=.2 if observation['state'].get('more') else 2
        except asyncio.CancelledError:raise
        except Exception as exc:
            store.last_error=str(exc)[:512];delay=3
        await asyncio.sleep(delay)
