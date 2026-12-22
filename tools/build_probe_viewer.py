"""Build the offline review file from the on-device renderer. No dependencies."""
from pathlib import Path
import re
base=Path(__file__).resolve().parents[1]
source=(base/'main/web/index.html').read_text()
header=re.search(r'const char \*Header="([^"]+)"',(base/'main/probe_log.hpp').read_text())[1]
style=source[source.index('#probes{'):source.index('#pStats{overflow-wrap:anywhere}')+len('#pStats{overflow-wrap:anywhere}')]
view=source[source.index('<section id="probes"'):source.index('<p>Start and stop on the S31')]
view=view.replace('role="tabpanel" hidden','role="region"').replace('Checking the S31…','Choose a full S31 probe CSV or try the simulated run.').replace('Bench comparison · Read only','CUBEAN   /   Offline review').replace('>Probe log<','>Probe log review<')
view=view.replace('<button id="pSave" disabled>', '<button id="pSave" hidden disabled>')
js=source[source.index(';(()=>{',source.index('// A read-only tab')):source.index(' async function poll(){')]
js+=source[source.index(" for(const id of ['pRecent','pAll'])"):source.index('})()',source.index(" for(const id of ['pRecent','pAll'])"))]
sample=(base/'examples/probe_simulated.csv').read_text().strip()
assert sample.splitlines()[0]==header and re.fullmatch(r'[-_a-zA-Z0-9,.\n ]+',sample)
html='''<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; connect-src 'none'; base-uri 'none'; form-action 'none'">
<title>Cubean · Offline probe review</title>
<style>
:root{--ink:#332821;--bg:#fcfaf6;--panel:#f5ede3;--line:#39201628;--accent:#b94a17;--other:#067f79}
body{max-width:1120px;margin:36px auto;padding:0 18px 36px;background:var(--bg);color:var(--ink);font:16px/1.45 system-ui,sans-serif}
*{box-sizing:border-box}h1{font-size:30px;letter-spacing:-1px}h2{font-size:18px}.eyebrow{font-size:12px;letter-spacing:.13em;font-weight:700}
button,input::file-selector-button{cursor:pointer;font:inherit;font-weight:650;font-size:14px;color:var(--ink);background:#fff;border:1px solid var(--line);border-radius:10px;padding:10px 14px}
button:disabled{opacity:.55;cursor:default}#pPoints{background:#145849;color:white}
.card{background:var(--panel);border-radius:15px;border:1px solid var(--line)}
#files{display:flex;flex-wrap:wrap;gap:14px;align-items:center;padding:12px;margin:0 0 18px;border-bottom:2px solid var(--line)}
input{max-width:100%;min-width:0}#files span{font-size:13px;flex:1;min-width:205px}
canvas{display:block}#grid{max-width:100%;overflow:auto}table{font-size:14px;font-variant-numeric:tabular-nums;width:100%;border-collapse:collapse;text-align:right;white-space:nowrap}
th,td{padding:9px;border-bottom:1px solid var(--line)}th:first-child,td:first-child{text-align:left}
#warning{color:#981737;font-weight:bold}#warning:empty{display:none}
</style><style>'''+style+'''</style>
<div id="files"><input type="file" accept=".csv,text/csv" aria-label="Full probe CSV" id="file"><button id="demo">Try simulated run</button><span>Files stay in this browser. Open the original full CSV from the screen or SD card.</span></div>
<p role="alert" id="warning"></p>
'''+view+'''</section>
<h2>Steady windows</h2>
<div id="grid"><table><thead><tr><th>Samples</th><th>PT100 °C</th><th>NTC °C</th><th>Difference °C</th><th>Mean raw</th><th>Atom</th><th>Next request</th></tr></thead><tbody id="means"></tbody></table></div>
<p>Each row covers 30 distinct pairs. Compare windows at matched temperatures and repeat on the way down. A changing gap during a ramp can reflect sensor lag.</p>
<script>'''+js+r'''
 const header="HEADER_HERE",sampleText="SAMPLE_HERE"
 function load(fileContent,name){
  const lines=fileContent.trim().split(/\r?\n/),h=lines.shift()
  if(h!==header||!lines.length||lines.length>14400)throw Error('Choose a full Cubean probe_ CSV with 1 to 14400 rows. Use the paired file for this viewer.')
  let boot,run,n=0,sum=0,prior=-1
  const size=h.split(',').length
  for(const [i,line] of lines.entries()){
   const a=line.split(',')
   const fail=()=>{throw Error('Check CSV row '+(i+2)+'. The file may be incomplete or edited.')}
   if(a.length!==size||+a[0]!==i+1||!a[1]||+a[1]<=prior||!a[23].match(/^[a-f0-9]{16}$/i)||!a[24].match(/^[1-9]\d*$/))fail()
   prior=+a[1]
   if(i===0){boot=a[23];run=+a[24]}
   if(a[23]!==boot||+a[24]!==run)fail()
   for(const k of [0,1,2,3,4,5,7,10,11,12,13,14,15,19,20,21,22,24,25,26]){
    if(a[k]!==''&&(!/^-?\d+(\.\d+)?$/.test(a[k])||!Number.isFinite(+a[k])))fail()
   }
   if(a[6]){
    if(!/^FE EF( [0-9A-F]{2}){9}$/.test(a[6]))fail()
    const b=a[6].split(' ').map(v=>parseInt(v,16))
    if((b.slice(0,10).reduce((x,y)=>x+y,0)&255)!==b[10]||256*b[2]+b[3]!==+a[7])fail()
   }
   if(!['low','high','panel','unknown',''].includes(a[8])||!['low','high',''].includes(a[9]))fail()
   if(!['ok','rejected','stale','no_packet'].includes(a[16])||
      !['ok','rtd_fault','slow_read','check_spi','out_of_range'].includes(a[17]))fail()
   if((a[16]==='ok')!==(a[11]!=='')||(a[17]==='ok')!==(a[14]!=='')||
      ((a[11]!==''&&a[14]!=='')!==(a[15]!=='')))fail()
   if(a[15]!==''){
    if(Math.abs(+a[11]-Number(a[14])-Number(a[15]))>.0003)fail()
    ++n;sum+=+a[15]
   }
  }
  last=null;raw=[];data=[];points=[];full=true;el('pAll').setAttribute('aria-pressed','true');el('pRecent').setAttribute('aria-pressed','false')
  accept({boot,run,header,csv:lines.join('\n'),from:0,total:lines.length,pairs:n,sum,active:false,age:0,status:name,storage:'Offline',file:'probe_'+boot+'_'+run+'.csv'})
  const body=el('means');body.replaceChildren()
  for(const p of points){
   const tr=document.createElement('tr')
   for(const part of [p[0]+'–'+p[1],p[2],p[3],signed(+p[4],4),p[5],p[6],p[7]]){
    const cell=document.createElement('td');cell.textContent=part;tr.append(cell)
   }
   body.append(tr)
  }
  txt('warning','')
 }
 el('file').onchange=async e=>{
  const f=e.target.files[0];if(!f)return
  try{
   if(f.size>2000000)throw Error('This file is larger than a single probe run.')
   load(await f.text(),f.name)
  }catch(error){txt('warning',error.message+' No new data loaded.')}
  e.target.value=''
 }
 el('demo').onclick=()=>load(sampleText,'Simulation only')
 window.addEventListener('resize',draw)
 draw()
})()
</script></html>'''.replace('HEADER_HERE',header).replace('SAMPLE_HERE',sample.replace('\n',r'\n'))
(base/'Probe_Review.html').write_text(html)
