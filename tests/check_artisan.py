#!/usr/bin/env python3
"""Validate exported JSON, plus supplied upstream atypes.py field annotations.
Usage: python check_artisan.py sample.json [path/to/Artisan/src/artisanlib/atypes.py]
This does not replace a GUI import test.
"""
import ast,json,sys
from typing_extensions import TypedDict
from pydantic import TypeAdapter
p=json.load(open(sys.argv[1]),parse_constant=lambda x:(_ for _ in ()).throw(ValueError(x)))
t=p['timex'];assert len(t)==len(p['temp1'])==len(p['temp2'])
assert all(a<b for a,b in zip(t,t[1:]));assert len(p['timeindex'])==8
assert all(-1<=i<len(t) for i in p['timeindex'])
assert len({len(p[k]) for k in ['specialevents','specialeventstype','specialeventsvalue','specialeventsStrings']})==1
assert all(0<=i<len(t) for i in p['specialevents'])
assert all(v==-1 for v in p['temp1'])
if 'cubean_roastsense' in p:
    extra=p['cubean_roastsense']
    seconds=[row[0] for row in extra]
    assert seconds==sorted(set(seconds)) and set(seconds)<=set(t)
    assert all(len(r)==7 and 0<=r[1]<=200 for r in extra)
if len(sys.argv)>2:
    tree=ast.parse(open(sys.argv[2]).read());cls=next(n for n in tree.body if isinstance(n,ast.ClassDef) and n.name=='ProfileData')
    # Evaluate the real upstream annotations for every exported standard field.
    fields={n.target.id:eval(ast.unparse(n.annotation),{}) for n in cls.body if isinstance(n,ast.AnnAssign) and n.target.id in p}
    custom={'cubean_schema','cubean_rows'}
    if 'cubean_roastsense' in p:
        custom.add('cubean_roastsense')
    assert set(p)-set(fields)==custom
    schema=TypedDict('ExportedProfileFields',fields)
    TypeAdapter(schema).validate_python(p)
print('PASS: Artisan field types, parallel arrays, timestamps, indices, missing ET')
