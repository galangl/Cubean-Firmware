"""Offline only. Pass original probe_ CSV paths. The PT100 is comparison data,
never an input to either decoder. The file may start on a hot machine."""
from pathlib import Path
import csv,sys,subprocess,tempfile
root=Path(__file__).resolve().parents[1]
assert sys.argv[1:], "Usage: python tests/replay_range.py probe_a.csv [probe_b.csv ...]"
def replay(src,exe):
 with src.open(encoding='utf-8-sig',newline='') as f:
  entries=[r for r in csv.DictReader(f) if r['ntc_status']=='ok']
 assert entries
 buf=[]
 for i,r in enumerate(entries):
  frame=bytes.fromhex(r['packet_hex'])
  assert len(frame)==11 and frame[:2]==b'\xfe\xef' and sum(frame[:-1])%256==frame[-1]
  assert (frame[2]<<8)+frame[3]==int(r['ntc_raw'])
  assert r['atom_family'] in ('high','low')
  if i:assert int(r['rx_seq'])>int(entries[i-1]['rx_seq'])
  buf.append(f"{i} {r['rx_ms']} {r['ntc_raw']} {int(r['atom_family']=='high')} {int(r['next_request']=='high')} {r['ntc_C']}")
 out=subprocess.check_output([str(exe)],input='\n'.join(buf)+'\n',text=True)
 results=[list(map(float,row.split())) for row in out.splitlines()]
 assert len(results)==len(entries)
 switches=0;correct=0
 print(f"{src.name}: {len(entries)} valid NTC frames, {sum(e['pt_status']=='ok' for e in entries)} PT100 pairs")
 for i,(row,res) in enumerate(zip(entries,results)):
  if res[4]: print(f"  Guarded raw {row['ntc_raw']} at sample {row['sample']}")
  if not i or row['atom_family']==entries[i-1]['atom_family']:continue
  old=entries[i-1];switches+=1
  sign=1 if row['atom_family']=='high' else -1
  d0=res[0]-results[i-1][0];d1=res[1]-results[i-1][1]
  dref=float(row['pt100_C'])-float(old['pt100_C']) if row['pt100_C'] and old['pt100_C'] else float('nan')
  shown=float(row['ntc_C'])-float(old['ntc_C'])
  correct+=d1*dref>0
  print(f"  {old['sample']}->{row['sample']} {old['atom_family']}->{row['atom_family']}  PT100 {dref:+.3f}  measured S31 {shown:+.3f}  replay old {d0:+.3f}  replay new {d1:+.3f} C")
 if not switches:print('  Largest replay difference, C:',round(max(abs(z[1]-z[0]) for z in results),6))
 return switches,correct,len(entries)
with tempfile.TemporaryDirectory() as work:
 exe=Path(work)/'replay'
 subprocess.run(['g++','-std=c++17','-O2',root/'tests/replay_range.cpp','-o',exe],check=True)
 print('Sampled-packet replay. Unlogged frames and closed-loop range responses cannot be reconstructed.')
 rows=[replay(Path(p),exe) for p in sys.argv[1:]]
 print('Total NTC frames',sum(r[2] for r in rows),'| direction matches on switch intervals',sum(r[1] for r in rows),'of',sum(r[0] for r in rows))
