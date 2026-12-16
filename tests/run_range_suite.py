"""Host tests only. Run from the root after IDF has resolved cJSON."""
from pathlib import Path
import subprocess as sp,os,concurrent.futures
root=Path(__file__).resolve().parents[1]
os.chdir(root)
out=Path('build/host')
out.mkdir(exist_ok=True,parents=True)
os.environ.setdefault('ASAN_OPTIONS','detect_leaks=0')
c=Path('managed_components/espressif__cjson/cJSON')
san=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-g','-no-pie']
sp.run(['gcc',*san,'-c',c/'cJSON.c','-o',out/'json.o'],check=True)
sp.run(['g++','-std=c++17',*san,'-c','main/vendor/pid_v1/PID_v1.cpp','-o',out/'pid.o'],check=True)
def test(f):
 name=f.stem
 exe=out/name
 extra={'calibration_safety_test':['tests/run3_samples.txt'],'export_test':[out/'export.json'],'roastsense_test':[out/'roastsense.json']}.get(name,[])
 args=['g++','-std=c++17',*san,'-I','main','-I',c,f,out/'pid.o',out/'json.o','-o',exe]
 msg=''
 for cmd in [args,[exe,*extra]]:
  p=sp.run(cmd,stdout=sp.PIPE,stderr=sp.STDOUT,text=True)
  msg+=p.stdout
  if p.returncode:break
 return p.returncode, name,msg
tests=sorted(Path('tests').glob('*_test.cpp'))
with concurrent.futures.ThreadPoolExecutor(max_workers=4) as ex:
 failures=[]
 for status,name,msg in ex.map(test,tests):
  print('FAIL' if status else 'OK',name,flush=True)
  if msg:print(msg.strip()[:2000],flush=True)
  if status:failures.append(name)
 if failures:raise SystemExit('Failed: '+str(failures))
 print(len(tests),'host tests passed')
