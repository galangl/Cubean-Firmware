"""Pass the compiled host driver and optionally an original roast file."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

BOOT = 'abcdef0123456789'
EXE = Path(sys.argv[1]).resolve()
SOURCE = Path(sys.argv[2]) if len(sys.argv)>2 else None
NAME = SOURCE.name if SOURCE else 'Reference_200g.json'
BODY = SOURCE.read_bytes() if SOURCE else json.dumps({'cubean_schema':2,'mode':'C','cubean_rows':[
    [i,100+i*.2,None,0,0,0,False,-1] for i in range(498)]}).encode()

def call(root,method='POST',name=NAME,body=BODY,mode='',boot=BOOT,mime='application/json',encoding=''):
    out=subprocess.run([EXE,root,method,name,mode,boot,mime,encoding],input=body,stdout=subprocess.PIPE,check=True)
    code,raw=out.stdout.split(b'\n',1)
    return int(code),raw

with TemporaryDirectory() as d:
    mount=Path(d)
    keep=mount/'roast_original.json'
    keep.write_bytes(b'protected')
    f=mount/'roast_files'
    for mode in ('none','armed','active','artisan','pid','panel','fault','network','heat','cool','drum','fan','race'):
        assert call(d,mode=mode)[0]==409,mode
    assert call(d,boot='wrong')[0]==409
    assert call(d,mode='cross')[0]==403
    assert call(d,mime='text/plain')[0]==415 and call(d,encoding='gzip')[0]==415
    assert call(d,mode='slow')[0]==408 and call(d,mode='partial')[0]==408
    for name in ('../file.json','/file.json','E:tmp.json','A\\B.json','file.json.exe','nul.json','.json','a'*68+'.json'):
        assert call(d,name=name)[0]==400,name
    for invalid in (b'{}{}',b'{',b'[]\0',b'[NaN]',b'[01]',b'["\xff"]',b'[1.]',b'{"a":true,}',
                    b'["\\u0000"]',b'["\\uD834"]',b'[false,]',b'['*15+b']'*15,b'{"a":1}garbage'):
        assert call(d,body=invalid)[0]==400,invalid
    assert call(d,body=b'[]'+b' '*524288)[0]==413
    assert not f.exists()
    assert json.loads(call(d,'GET','')[1])['files']==[]
    code,raw=call(d)
    assert code==200 and json.loads(raw)==dict(name=NAME,bytes=len(BODY),verified=True,duplicate=False),raw
    assert (f/NAME).read_bytes()==BODY
    assert call(d,'GET')==(200,BODY)
    assert call(d,'GET','../roast_original.json')[0]==400
    assert json.loads(call(d,'GET','')[1])['files']==[{'name':NAME,'bytes':len(BODY)}]
    assert json.loads(call(d,name=NAME.upper())[1])['duplicate']
    assert call(d,name=NAME.lower(),body=b'{}')[0]==409 and (f/NAME).read_bytes()==BODY
    assert call(d,'CURVE')==(200,b'498 0 497')
    print(f'Exact round trip + overlay: {NAME}, {len(BODY)} bytes, SHA256 {hashlib.sha256(BODY).hexdigest()}, 498 samples at 0..497s')
    blob=b'["\\uD83D\\uDE00",{"note":"\\u00e9"}, 3.4e-3]'
    assert call(d,name='recipe.json',body=blob)[0]==200
    assert call(d,'CURVE',body=blob)[0]==400
    assert call(d,'CURVE',body=BODY.replace(b'"cubean_schema"',b'"cubean_schema":2,"cubean_schema"',1))[0]==400
    assert call(d,name='bound.json',body=b'[]'+b' '*524286)[0]==200
    tmp=f/'upload_456.part'
    tmp.write_bytes(b'stale')
    assert call(d,name='extra.json')[0]==507 and tmp.read_bytes()==b'stale'
    for i in range(97):(f/f'{i}.json').write_bytes(b'[]')
    assert call(d,name='overflow.json')[0]==507 and not (f/'overflow.json').exists()
    assert keep.read_bytes()==b'protected'
    print('PASS: endpoint, idle races, SD errors, short/slow body, paths, extension, media, stale boot, malformed JSON, boundaries, duplicate, conflict, storage-only, overlay, history isolation.')
