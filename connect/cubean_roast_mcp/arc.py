"""Cubean ARC observer and between-batch identification. Pure local calculations.

Rows are [elapsed second, BT in C, RoR, commanded heater %, exhaust %].
A model predicts the indicated BT. It is never a measured air or drum temperature.
"""
from __future__ import annotations
import hashlib
import json
import math
import statistics as st

DECODER = 'atom-s3-lite-v0.8'
LAGS = range(0, 27, 2)
WINDOW = 10
HORIZON = 30
START = 120


def finite(x):
    return type(x) in (int, float) and math.isfinite(x)


def valid(row):
    return (len(row) >= 5 and type(row[0]) is int and 0 <= row[0] <= 3600 and
            all(finite(row[i]) for i in (1,3,4)) and 1 <= row[1] <= 240 and
            0 <= row[3] <= 100 and 0 <= row[4] <= 100)


def trend30(d, t):
    """Fit the trailing 15 s of real BT. Do not cross a missing interval."""
    if t < 90 or t not in d:
        return None
    window = [(i-t, d[i][1]) for i in range(t-15,t+1) if i in d]
    if len(window)<13 or window[0][0]>-14 or any(b[0]-a[0]>2 for a,b in zip(window,window[1:])):
        return None
    n=len(window)
    sx=sum(x for x,_ in window)
    sy=sum(y for _,y in window)
    slope=(n*sum(x*y for x,y in window)-sx*sy)/(n*sum(x*x for x,_ in window)-sx*sx)
    if not -.15 <= slope <= .85:
        return None
    return d[t][1]+HORIZON*slope


def forecast(d, t, model):
    """A causal forecast: the commands at t are held, never look ahead at future settings."""
    temp=d[t][1]
    for j in range(HORIZON):
        h=d.get(min(t,t+j-model['lh']))
        f=d.get(min(t,t+j-model['lf']))
        if h is None or f is None:
            return None
        u,v=h[3],f[4]
        if not (model['low']<=temp<=model['high'] and model['hMin']<=u<=model['hMax']
                and model['fMin']<=v<=model['fMax']):
            return None
        rate=model['offset']-model['loss']*temp+model['bh']*u+model['bf']*v
        if not -.2 <= rate <= .85:
            return None
        temp+=rate
    return temp if model['low']<=temp<=model['high'] else None


def replay(rows, model=None):
    d={r[0]:r for r in rows if valid(r)}
    points=[]
    for t in sorted(d):
        if t < START or t+HORIZON not in d:
            continue
        tr=trend30(d,t)
        if tr is None:
            continue
        pred=forecast(d,t,model) if model else tr
        if pred is None:
            continue
        points.append([t+HORIZON,d[t+HORIZON][1],round(pred,4),round(tr,4)])
    def error(idx):
        return round(math.sqrt(st.fmean((p[1]-p[idx])**2 for p in points)),4) if points else None
    return {'n':len(points),'rmse':error(2),'trendRmse':error(3),'curve':points}


def reason(roast):
    """Control evidence is narrower than the collection of viewable files."""
    if roast['status']=='imported':
        return 'Imported history supports replay only. Connect did not observe faults or control changes.'
    if roast['status']!='complete':
        return 'A completed recording with DROP is required.'
    ctx=roast['context']
    batch=ctx.get('batch',{})
    if not batch.get('beans','').strip() or not finite(batch.get('weight')) or batch['weight']<1:
        return 'Save a bean name and weight before recording.'
    if ctx.get('decoder')!=DECODER or not ctx.get('arcScreen',roast['controller']).startswith('Cubean-'):
        return 'The screen identity or decoder is unknown.'
    obs=roast['observations']
    rows=roast['samples']
    if len(rows)<300 or not all(valid(r) for r in rows):
        return 'Need at least 300 valid seconds with output commands.'
    if rows[0][0]>2 or any(not 1<=b[0]-a[0]<=2 for a,b in zip(rows,rows[1:])) or len(rows)<.98*rows[-1][0]:
        return 'BT coverage is incomplete or has gaps over two seconds.'
    if not obs or obs[0]['sec']>8 or obs[-1]['sec']<rows[-1][0]-5 or any(
            b['sec']-a['sec']>8 for a,b in zip(obs,obs[1:])):
        return 'Control history is incomplete. Keep Connect running from CHARGE through DROP.'
    if any(o.get('fault') or o.get('fresh') is False or o.get('batchChanged') for o in obs):
        return 'A fault, stale telemetry or batch change excludes this roast.'
    if any((o['outputs'].get('Cool') or not o['outputs'].get('Drum')) for o in obs if START<=o['sec']<rows[-1][0]-2):
        return 'A cooling interval or stopped drum interrupted the loaded roast.'
    if any(o.get('profileState')=='paused' for o in obs):
        return 'Interrupted profiles are excluded. A consistently observed manual roast is eligible.'
    return ''


def key(r):
    c=r['context']
    b=c.get('batch',{})
    return (c.get('arcScreen',r['controller']), c.get('decoder'), c.get('firmware'),
            b.get('beans'), b.get('weight'))


def charge(r):
    x=r['observations'][0].get('chargeBT') if r['observations'] else None
    return x if finite(x) else r['samples'][0][1]


def design(roasts):
    """Integrate the local BT balance over 10 s windows. No imputed readings."""
    out=[]
    for roast in roasts:
        rows=roast['samples']
        # Only contiguous windows since each independent CHARGE.
        for i in range(26,len(rows)-WINDOW,3):
            t=rows[i][0]
            if t<START or rows[i+WINDOW][0]-rows[i-26][0]!=26+WINDOW:
                continue
            part=rows[i-26:i+WINDOW+1]
            if not all(60<=q[1]<=220 and q[4]>=10 for q in part):
                continue
            slope=(rows[i+WINDOW][1]-rows[i][1])/WINDOW
            if not -.2<=slope<=.85:
                continue
            mean_bt=st.fmean(q[1] for q in rows[i:i+WINDOW])
            def means(col):
                x=[0.]
                for q in part:
                    x.append(x[-1]+q[col])
                return [(x[26-lag+WINDOW]-x[26-lag])/WINDOW for lag in LAGS]
            out.append((mean_bt,slope,means(3),means(4)))
    return out


def dot(a,b):
    return sum(x*y for x,y in zip(a,b))


def fit(roasts):
    """Eliminate BT and intercept before testing delayed input combinations."""
    rows=design(roasts)
    if len(rows)<40:
        return None,'Too few post-charge windows with uninterrupted BT, heat and fan readings.'
    def centered(values):
        m=st.fmean(values)
        return m,[v-m for v in values]
    tx,bt=centered([r[0] for r in rows])
    ty,y=centered([r[1] for r in rows])
    ss=dot(bt,bt)
    if ss<len(rows)*9:
        return None,'Too little BT range to distinguish heat loss.'
    bt_y=dot(bt,y)/ss
    def column(values):
        mean,v=centered(values)
        k=dot(bt,v)/ss
        v=[a-b*k for a,b in zip(v,bt)]
        return mean,k,v,dot(v,v),dot(y,v)
    heat=[column([r[2][j] for r in rows]) for j in range(len(LAGS))]
    fan=[column([r[3][j] for r in rows]) for j in range(len(LAGS))]
    samples=[q for r in roasts for q in r['samples'] if q[0]>=START and 60<=q[1]<=220 and q[4]>=10]
    limits={}
    for col,lo,hi in ((1,'low','high'),(3,'hMin','hMax'),(4,'fMin','fMax')):
        values=[q[col] for q in samples]
        limits[lo],limits[hi]=min(values),max(values)
    dual=limits['fMax']-limits['fMin']>1
    if limits['high']-limits['low']<10 or limits['hMax']-limits['hMin']<5:
        return None,'The loaded range is too narrow to isolate heater response.'
    if dual and limits['fMax']-limits['fMin']<5:
        return None,'Airflow varied too little to estimate a separate fan effect.'
    # Require meaningful moves in both directions or independently timed changes.
    def moves(r,col):
        xs=r['samples']
        return sum(abs(q[col]-a[col])>=3 and abs(q[7-col]-a[7-col])<=1
                   for a,q in zip(xs[::10],xs[10::10]) if a[0]>=START)
    if sum(moves(r,3) for r in roasts)<3 or (dual and sum(moves(r,4) for r in roasts)<3):
        return None,'Heat and fan changes were not sufficiently independent to estimate their effects.'
    scored=[]
    for lh,(mh,kh,h,hh,hy) in zip(LAGS,heat):
        if hh<4*len(rows):
            continue
        for lf,(mf,kf,f,ff,fy) in zip(LAGS,fan):
            if not dual:
                bh=hy/hh
                bf=0.
            else:
                hf=dot(h,f)
                det=hh*ff-hf*hf
                if ff<4*len(rows) or det<.12*hh*ff:
                    continue
                bh=(hy*ff-fy*hf)/det
                bf=(fy*hh-hy*hf)/det
            loss=bh*kh+bf*kf-bt_y
            offset=ty+loss*tx-bh*mh-bf*mf
            score=bh*hy+bf*fy
            scored.append((score,dict(offset=offset,loss=loss,bh=bh,bf=bf,lh=lh,lf=lf,dual=dual,**limits)))
            if not dual:
                break
    if not scored:
        return None,'BT, heat and fan commands are too correlated to separate.'
    score,best=max(scored,key=lambda x:x[0])
    if not (2<=best['lh']<=24 and (not dual or 2<=best['lf']<=24)):
        return None,'The best delay reaches a search boundary. Its timing is unresolved.'
    if not (.0004<=best['loss']<=.04 and .0005<=best['bh']<=.04 and abs(best['offset'])<=4 and
            (not dual or .0003<=abs(best['bf'])<=.03)):
        return None,'The fitted response is outside the supported bounds.'
    # Reject essentially equivalent delay estimates separated by more than 6 s.
    if any(s>=score*.995 and (abs(m['lh']-best['lh'])>6 or abs(m['lf']-best['lf'])>6)
           for s,m in scored):
        return None,'Several different delays fit equally well. More independent changes are needed.'
    return best,''


def summary(r, earlier):
    """Freeze the fitted model before the most recent run is opened for scoring."""
    out={'status':'observer','reason':reason(r),'sources':[], 'horizon':HORIZON,
         'physical_change':False, 'roast':r['id']}
    def finish(model=None, test=None):
        stats=test if test else replay(r['samples'],model)
        out.update(stats)
        return out
    if out['reason']:
        return finish()
    peers=[p for p in earlier if key(p)==key(r) and not reason(p) and
           abs(charge(p)-charge(r))<=5 and p['id']!=r['id']][:7]
    out['sources']=[p['id'] for p in peers]+[r['id']]
    if not peers:
        m,issue=fit([r])
        out['reason']=issue or 'A preliminary fit needs a second matching roast for a separate forecast test.'
        if m:
            out['preliminary']={k:m[k] for k in ('lh','lf','dual','bh','bf')}
        return finish()
    model,issue=fit(peers)
    if not model:
        out['reason']=issue
        return finish()
    independent,issue=fit([r])
    if not independent or any(abs(independent[k]-model[k])>4 for k in ('lh','lf')) or (
        model['dual']!=independent['dual'] or any(abs(independent[k]-model[k])>abs(model[k])*.45
        for k in ('loss','bh','bf'))):
        out['reason']=issue or 'Delays or gains disagree between batches. Keeping ARC in observation.'
        return finish()
    test=replay(r['samples'],model)
    # Use a spaced subset for the gate, all available points for the displayed curve.
    times=[]
    for point in test['curve']:
        if not times or point[0]-times[-1][0]>=5:
            times.append(point)
    if len(times)<15 or len(test['curve'])<.4*max(1,r['samples'][-1][0]-START-HORIZON):
        out['reason']='Insufficient 30-second forecast coverage inside the learned range.'
        return finish()
    if (test['trendRmse']<.05 or test['rmse']>min(2,.90*test['trendRmse']) or
            max(abs(q[1]-q[2]) for q in times)>5):
        out['reason']='The model did not pass the held-batch error or improvement threshold.'
        out['failedTest']={k:test[k] for k in ('n','rmse','trendRmse')}
        return finish()
    screen,decoder,_,beans,weight=key(r)
    packet=dict(schema=1,kind='cubean-arc-1',controller=screen,decoder=decoder,beans=beans,
                weight=weight,charge=charge(r),runs=len(peers)+1,tests=len(times),
                rmse=test['rmse'],trendRmse=test['trendRmse'],sources=out['sources'],**model)
    packet['id']=hashlib.sha256(json.dumps(packet,allow_nan=False,sort_keys=True).encode()).hexdigest()[:24]
    out.update(status='review',model=packet,
               reason='The model passed a separate batch replay. Review before supervised use. Passive data cannot prove causality or control stability.')
    return finish(model,test)
