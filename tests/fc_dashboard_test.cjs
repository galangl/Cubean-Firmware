// Exercise the actual dashboard renderer with sparse and legacy observations.
const assert=require('node:assert/strict'),fs=require('node:fs'),vm=require('node:vm');
const html=fs.readFileSync(__dirname+'/../main/web/index.html','utf8');
const nodes={};
for(const id of ['fcLive','fcSupport','fcThermal','fcAcoustic','fcAux']){
 assert(html.includes('id="'+id+'"'));nodes['#'+id]={};
}
const env={$:id=>nodes[id],putText:(id,val)=>nodes[id].textContent=val,time:t=>String(t)};
vm.runInNewContext(html.slice(html.indexOf('function paintCrackContext('),html.indexOf('function paintCrackMeter(')),env);
const draw=env.paintCrackContext;
draw(undefined,false,false);assert(nodes['#fcLive'].hidden);
const row={btC:190,rorCMin:6,rorChangeCMin:-1,sinceDrySec:60,pressurePa:-40,
 pops:2,requiredPops:5,levelDbfs:-20,agtron:80,opticalCrack:0,support:'near_typical'};
draw(row,false,false);
assert(!nodes['#fcLive'].hidden);
assert.match(nodes['#fcThermal'].textContent,/BT 190.0°C.*6.0°C\/min.*-1.0°C\/min/);
assert.match(nodes['#fcAux'].textContent,/-40 Pa.*80.0.*signal 0/);
assert.match(nodes['#fcAcoustic'].textContent,/Cluster target 5/);
draw(row,true,true);
assert.match(nodes['#fcThermal'].textContent,/374.0°F.*10.8°F\/min.*-1.8°F\/min/);
assert.match(nodes['#fcAcoustic'].textContent,/2 pops at prompt/);
assert.doesNotMatch(nodes['#fcAcoustic'].textContent,/target/);
draw({support:'collecting'},false,false);
for(const id of ['#fcAux','#fcThermal','#fcAcoustic'])assert.equal(nodes[id].textContent,'');
draw(null,false,false);assert(nodes['#fcLive'].hidden);
console.log('FC context renderer passed');
