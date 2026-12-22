// Exercise actual dashboard logic against the mock server pages from probe_host_test.py.
const fs=require('fs'),assert=require('assert'),vm=require('vm')
const html=fs.readFileSync('main/web/index.html','utf8')
const pages=JSON.parse(fs.readFileSync('build/host/probes.json'))
const nodes={},document={hidden:true,getElementById(id){
 assert(html.includes('id="'+id+'"'),id)
 return nodes[id]??={}
}}
const source=html.slice(html.indexOf(';(()=>{',html.indexOf('// A read-only tab')),html.indexOf(' async function poll(){'))
const ctx={document}
vm.runInNewContext(source+'globalThis.step=accept;save=(header,rows)=>globalThis.lines=rows;})()',ctx)
for(let p of pages)ctx.step({...p,wizard:'Target 80',targets:'80,passed,1,30\n110,skipped,0,0\n150,incomplete,0,0',passed:1,skipped:1})
assert(!nodes.pGuide.hidden&&!nodes.pTargets.disabled)
nodes.pTargets.onclick()
assert.equal(ctx.lines[0],'80,passed,1,30,23.7050,23.7065,3600.0000,low')
assert.equal(ctx.lines[1],'110,skipped,0,0,,,,')
ctx.step({...pages[0],boot:'new',csv:'',from:0,run:0,total:0})
assert(nodes.pGuide.hidden)
ctx.step({...pages[0],total:14400})
assert.throws(()=>ctx.step({...pages[0],total:14401}))
console.log('PASS read-only dashboard progress, target export and reboot reset')
