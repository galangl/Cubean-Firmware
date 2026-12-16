#!/usr/bin/env python3
"""Reuse the existing 56px touchscreen cat, pixel-for-pixel, in the web page.

This only re-encodes existing LVGL BGRA pixels as PNG; no artwork is redrawn.
"""
from pathlib import Path
import base64,io,re
from PIL import Image
root=Path(__file__).resolve().parents[1]
s=(root/'main/cat_asset.h').read_text()
raw=bytes(map(int,re.search(r'catPixels\[\]=\{([^}]+)',s)[1].split(',')))
assert len(raw)==56*56*4
im=Image.frombytes('RGBA',(56,56),raw,'raw','BGRA');out=io.BytesIO();im.save(out,format='PNG',optimize=True)
assert Image.open(io.BytesIO(out.getvalue())).tobytes()==im.tobytes()
p=root/'main/web/index.html';html=p.read_text();html,n=re.subn(r'data:image/png;base64,[^\"]+','data:image/png;base64,'+base64.b64encode(out.getvalue()).decode(),html,count=1);assert n==1;p.write_text(html)
print(f'Web cat: {len(out.getvalue())} bytes; exact touchscreen pixels retained')
