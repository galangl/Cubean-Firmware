#!/usr/bin/env python3
"""Recover a Cubean .jsonl journal to Artisan JSON (ignores a truncated final line)."""
import argparse,json,pathlib

def recover(path):
    rows=[]
    lines=path.read_text().splitlines()
    for i,line in enumerate(lines):
        try:r=json.loads(line)
        except json.JSONDecodeError:
            if i==len(lines)-1:break
            raise ValueError(f'Corrupt journal at line {i+1}')
        rows.append(r)
    if not rows:raise ValueError('No complete records')
    samples={r['sec']:r for r in rows};times=sorted(samples);samples=[samples[t] for t in times]
    ti=[-1,0,0,0,0,0,0,0];mapping=[0,1,2,3,4,6]
    for r in rows:
        if 0<=r['event']<6:ti[mapping[r['event']]]=times.index(r['sec'])
    events=[];types=[];values=[];strings=[]
    for i,r in enumerate(samples):
        for key,typ in [('heat',3),('fan',0)]:
            if i==0 or r[key]!=samples[i-1][key]:
                events.append(i);types.append(typ);values.append(r[key]/10+1);strings.append(key.title())
    sensor=[r['roastSense'] for r in samples if r.get('roastSense')]
    return dict(title='Recovered Cubean roast',roastertype='Cubean ESP32',mode='C',timex=times,
        temp1=[-1]*len(times),temp2=[r['bt'] if r['bt'] is not None else -1 for r in samples],
        timeindex=ti,etypes=['Fan','Drum','Damper','Heat','--'],specialevents=events,
        specialeventstype=types,specialeventsvalue=values,specialeventsStrings=strings,
        beans=rows[0].get('beans',''),weight=[rows[0].get('weight',0),0,'g'],
        roastingnotes=rows[0].get('notes','')+' [Recovered journal; verify completeness.]',
        **({'cubean_roastsense':sensor} if sensor else {}),
        cubean_schema=2,cubean_rows=[[r['sec'],r['bt'],None,r['heat'],r['fan'],r['drum'],r['cool'],r['event']] for r in samples])
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('journal',type=pathlib.Path);p.add_argument('--output',type=pathlib.Path);a=p.parse_args()
    dest=a.output or a.journal.with_suffix('.recovered.json')
    with dest.open('x') as f:json.dump(recover(a.journal),f,allow_nan=False)
    print(dest)
