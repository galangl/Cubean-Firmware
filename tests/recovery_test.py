import importlib.util,json,tempfile,pathlib
spec=importlib.util.spec_from_file_location('recover',pathlib.Path(__file__).parents[1]/'tools/recover_roast.py');m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
with tempfile.TemporaryDirectory() as d:
    p=pathlib.Path(d)/'partial.jsonl'
    rows=[dict(sec=0,bt=190,heat=50,fan=60,drum=2,cool=False,event=0,beans='Bean "A"',notes='test',weight=400),dict(sec=1,bt=None,heat=0,fan=100,drum=2,cool=True,event=-1)]
    p.write_text('\n'.join(json.dumps(r) for r in rows)+'\n{"sec":')
    obj=m.recover(p);assert obj['timeindex'][0]==0;assert obj['temp2']==[190,-1];assert obj['beans']=='Bean "A"';assert obj['weight'][0]==400
    p.write_text(json.dumps(rows[0])+'\nbroken\n'+json.dumps(rows[1]))
    try:m.recover(p)
    except ValueError:pass
    else:raise AssertionError('Interior corruption was silently ignored')
print('PASS: truncated journal recovery, metadata, missing temperature, corruption rejection')
