const {chromium}=require('playwright');
const http=require('http'),fs=require('fs'),path=require('path'),assert=require('assert');
const html=fs.readFileSync(path.join(__dirname,'../main/web/index.html'));
const server=http.createServer((req,res)=>{res.setHeader('Content-Type',req.url==='/layout.js'?'application/javascript':'text/html');res.end(req.url==='/layout.js'?fs.readFileSync(path.join(__dirname,'../main/web/layout.js')):html)});
(async()=>{await new Promise(r=>server.listen(0,'127.0.0.1',r));const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH||'/tmp/chromium',headless:true,args:['--no-sandbox','--disable-dev-shm-usage']});const page=await browser.newPage({viewport:{width:1440,height:1000}});let errors=[];page.on('pageerror',e=>errors.push(String(e)));
const ac={kind:1,kp:1,ki:.02,kd:0,limit:70,slew:5,period:1000,b0:.08,wc:.03,wo:.15,fan:30,band:2,dwell:15,timeout:30,target:200,preheatTarget:200,active:false};let a={schema:1,profileState:'empty',profileName:'',profileId:'',profileRevision:0,calibrationState:'idle',runId:0,savedRevision:0,manualChanges:0,busy:false,message:'Prepare a profile or test',model:{},presets:[],currentPreset:{schema:1,revision:1,name:'Current',scope:'preheat',...ac}};
let model={sharedControl:true,canControl:true,controlEpoch:55,controlRevision:1,session:0,bootId:'boot-test',running:false,fresh:true,pid:false,fault:false,updating:false,otaAllowed:true,layoutIdle:true,mode:0,owner:'Standalone',theme:0,step:5,elapsed:0,events:[-1,-1,-1,-1,-1,-1],data:{BT:25,RoR:null,Heat:0,Fan:0,Drum:0,Cool:0},batch:{beans:'Test',weight:150},autoControl:ac,notice:'Idle',samples:[],offset:0,more:false,assist:a};let requests=[],socket;
let delayDetails=false,delayedReply;
await page.routeWebSocket('**/ws',ws=>{socket=ws;ws.onMessage(raw=>{const q=JSON.parse(raw);requests.push(q);if(q.command==='getData'){ws.send(JSON.stringify({...model,id:q.id}));return}if(q.command==='assist'){
 if(delayDetails&&q.op==='get'){delayedReply=JSON.stringify({id:q.id,ok:true,assist:a});return}
 if(q.op==='profileStage'){a.profile=q.profile;a.profileId=q.profile.id;a.profileRevision=q.profile.revision;a.profileName=q.profile.name;a.profileState='staged';model.controlRevision++}
 if(q.op==='profileStart'){a.profileState='running';a.busy=true;model.controlRevision++}
 if(q.op==='profilePause'){a.profileState='paused';model.controlRevision++}
 if(q.op==='profileResume'){a.profileState='running';model.controlRevision++}
 if(q.op==='calibrationStart'){a.calibrationState='settling';a.runId=a.runId?a.runId+1:8;a.busy=true;a.calibrationPlan=q.plan;a.failedChecks=[];model.controlRevision++}
 if(q.op==='calibrationVerify'){a.calibrationState='verifying';a.canVerify=false;model.controlRevision++}
 if(q.op==='calibrationData'){
  const end=Math.min(4801,q.offset+180);
  ws.send(JSON.stringify({id:q.id,ok:true,offset:q.offset,more:end<4801,assist:a,samples:Array.from({length:end-q.offset},(_,i)=>[q.offset+i+.017,30,0,30,10,2])}));return;
 }
 ws.send(JSON.stringify({id:q.id,ok:true,assist:a}));return}
 if(q.command==='stop'){a.profileState='ended';a.calibrationState='cancelled';a.busy=false;model.controlRevision++}ws.send(JSON.stringify({id:q.id,ok:true}));})});
await page.goto('http://127.0.0.1:'+server.address().port);await page.waitForFunction(()=>document.querySelector('#connection').textContent.includes('Connected'));assert(!requests.some(q=>q.command!=='getData'&&q.op!=='get'));
await page.getByRole('tab',{name:'Roast Assist',exact:true}).click();await page.locator('#profileName').fill('Custom test');await page.locator('#profileContext').fill('150 g same beans');await page.locator('#profilePoints').fill('0, 180, 30, 30\n90, 100, 50, 30\n600, 200, 40, 40');await page.locator('#profilePreview').click();assert((await page.locator('#profileReview').textContent()).includes('3 points'));assert(!requests.some(q=>q.op==='profileStage'));
await page.locator('#profileStage').click();await page.waitForFunction(()=>document.querySelector('#assistStatus').textContent.includes('staged'));const stage=requests.find(q=>q.op==='profileStage');assert(stage.profile.points.length===3&&stage.epoch===55&&stage.operationId);assert(await page.locator('[data-assist-op="profileStart"]').isDisabled());
model.running=true;model.session=1;socket.send(JSON.stringify(model));await page.locator('[data-assist-op="profileStart"]').click();await page.waitForFunction(()=>document.querySelector('#assistStatus').textContent.includes('running'));await page.locator('[data-assist-op="profilePause"]').click();await page.waitForFunction(()=>document.querySelector('#assistStatus').textContent.includes('paused'));await page.locator('[data-assist-op="profileResume"]').click();await page.locator('#assistStop').click();assert(requests.some(q=>q.command==='stop'));
model.running=false;model.data.Heat=0;a.busy=false;socket.send(JSON.stringify(model));await page.locator('#calStart').click();assert(!requests.some(q=>q.op==='calibrationStart'));const startCount=()=>requests.filter(q=>q.op==='calibrationStart').length;
const approved=async()=>{await page.locator('#calEmpty').check();await page.locator('#calSupervised').check();await page.locator('#calStart').click();};
for(const [key,bad,valid] of [['baselineSeconds','29','60'],['stepSeconds','601','600'],['heat','40.2','30'],['fan','9','30'],['verifyTarget','126','90'],['maxSeconds','4109','4200'],['maxSeconds','4801','4200']]){
 const field=page.locator('#cal-'+key);
 await field.fill(bad);await approved();assert.equal(startCount(),0);
 await field.fill(valid);assert(!await page.locator('#calSupervised').isChecked());
}
const summary=await page.locator('#calReview').textContent();
assert(summary.includes('Stop above 100°C'));
for(const word of ['4200 s','300 s','1200 s','600 s','90 s','420 s','135°C','140°C'])assert(summary.includes(word),word);
await approved();await page.waitForFunction(()=>document.querySelector('#assistStatus').textContent.includes('settling'));
const start=requests.find(q=>q.op==='calibrationStart');assert.deepStrictEqual(start.plan,{settleSeconds:300,observeSeconds:1200,computeSeconds:90,reviewSeconds:300,verifySeconds:420,coolSeconds:1200,kind:1,baselineSeconds:60,stepSeconds:600,heat:30,fan:30,tempLimit:140,verifyTarget:90,band:2,dwellSeconds:30,maxSeconds:4200});
assert(start.emptyDrumConfirmed&&start.supervised);
Object.assign(a,{calibrationState:'review_verification',phaseRemaining:285,candidateReady:true,canVerify:true,candidate:{...ac,verified:false},model:{tau:1000,gain:7,delay:15},identification:{evaluated:true,heldHeatRmse:1,heldOffRmse:.9}});
socket.send(JSON.stringify(model));
await page.locator('#calVerifyCheck').waitFor({state:'visible'});
assert(!requests.some(q=>q.op==='calibrationVerify'));
assert(await page.locator('#calVerify').isDisabled()&&await page.locator('[data-assist-op="calibrationSave"]').isDisabled());
assert((await page.locator('#calVerifyPlan').textContent()).includes('90 ±2°C'));
await page.locator('#calVerifyCheck').check();await page.locator('#calVerify').click();
await page.waitForFunction(()=>document.querySelector('#assistStatus').textContent.includes('verifying'));
const verify=requests.find(q=>q.op==='calibrationVerify');assert(verify.runId===8&&verify.emptyDrumConfirmed&&verify.supervised&&verify.verificationReviewed);
Object.assign(a,{calibrationState:'failed',calibrationSeconds:4160.55,calibrationSamples:4801,failedChecks:['Verification 420 s; limit 420 s'],candidateReady:false,message:'Verification timed out',busy:false});
delete a.candidate;socket.send(JSON.stringify(model));
await page.waitForFunction(()=>document.querySelector('#calResult').textContent.includes('Verification 420 s; limit 420 s'));
assert((await page.locator('#calResult').textContent()).includes('No usable candidate'));
assert(await page.locator('[data-assist-op="calibrationSave"]').isDisabled());
const file=page.waitForEvent('download');await page.locator('#calExport').click();
const exp=JSON.parse(fs.readFileSync(await (await file).path(),'utf8'));
assert(exp.runId===8&&exp.samples.length===4801&&exp.samples[4800][0]===4800.017);
assert(exp.columns.length===6&&requests.filter(q=>q.op==='calibrationData').length===27);
assert(exp.details.failedChecks.length===1&&!exp.details.candidate);
console.log('PASS: timing/plan guardrails, separate review, failed verification, disabled Save, 4801-row JSON download with 27 pages');
const method=page.locator('#calKind');
assert.equal(await method.inputValue(),'1');
assert(await page.locator('#calTuneHint').isHidden());
await page.locator('#calEmpty').check();await page.locator('#calSupervised').check();
await method.selectOption('stune');
assert(!await page.locator('#calEmpty').isChecked()&&!await page.locator('#calSupervised').isChecked());
assert(await page.locator('#calTuneHint').isVisible());
assert((await page.locator('#calReview').textContent()).includes('sTune PI (test)'));
const total=page.locator('#cal-maxSeconds');
const checkTime=async(sec,min)=>{
 assert.equal(await total.inputValue(),String(sec));
 assert((await page.locator('#calReview').textContent()).includes('up to '+min+' min ('+min*60+' s)'));
};
await checkTime(4800,15);
await total.fill('4709');await checkTime(4709,5);
await method.selectOption('1');await checkTime(4709,5);
await method.selectOption('stune');await checkTime(4709,5);
await page.locator('#cal-stepSeconds').fill('599');await checkTime(4709,15);
await page.locator('#cal-stepSeconds').fill('600');await total.fill('4800');
await method.selectOption('1');await checkTime(4200,5);
await method.selectOption('stune');await checkTime(4800,15);
assert((await page.locator('#calReview').textContent()).includes('Stop above 92°C'));
await page.locator('#cal-band').fill('1');
assert((await page.locator('#calReview').textContent()).includes('Stop above 91°C'));
await page.locator('#cal-band').fill('2');
await page.locator('#calStart').click();assert.equal(startCount(),1);
const step=page.locator('#cal-heat'),review=page.locator('#calReview');
assert.equal(await step.inputValue(),'30');
assert.equal(await step.getAttribute('max'),'80');
await step.fill('81');await approved();assert.equal(startCount(),1);
assert((await review.textContent()).includes('5 to 80'));
await step.fill('80');await approved();assert.equal(startCount(),1);
assert((await review.textContent()).includes('Heat ceiling is 70%'));
assert(!requests.some(q=>q.command==='controlConfig'));
model.autoControl.limit=80;socket.send(JSON.stringify(model));
await page.waitForFunction(()=>document.querySelector('#calReview').textContent.includes('Heat 80%'));
assert(!await page.locator('#calSupervised').isChecked());
for(const kind of ['0','1','2']){
 await page.locator('#calEmpty').check();await page.locator('#calSupervised').check();
 await method.selectOption(kind);
 assert.equal(await step.getAttribute('max'),'40');assert.equal(await step.inputValue(),'30');
 assert(!await page.locator('#calEmpty').isChecked()&&!await page.locator('#calSupervised').isChecked());
 await step.fill('40');assert((await review.textContent()).includes('Heat 40%'));
 await step.fill('41');await approved();assert.equal(startCount(),1);
 await step.fill('30');await method.selectOption('stune');await step.fill('80');
}
assert((await review.textContent()).includes('or earlier based on measured temperature rise'));
assert((await review.textContent()).includes('Unused pulse time adds to heat-off'));
await approved();await page.waitForFunction(()=>document.querySelector('#assistStatus').textContent.includes('settling'));
assert.equal(startCount(),2);
const stunePlan={...start.plan,stune:true,heat:80,reviewSeconds:900,maxSeconds:4800};
assert.deepStrictEqual(requests.filter(q=>q.op==='calibrationStart')[1].plan,stunePlan);
assert((await page.locator('#calTuneHint').textContent()).includes('±0.15°C/min'));
a.identification={evaluated:false,signedBaselineCMin:-.375,baselineLimitCMin:.15,pulsePercent:0};
socket.send(JSON.stringify(model));
await page.waitForFunction(()=>document.querySelector('#assistStatus').textContent.includes('BT trend -0.375°C/min'));
assert((await page.locator('#assistStatus').textContent()).includes('Planned heat 80%'));
await method.selectOption('0'); // Viewing another draft cannot change the reviewed run.
const prompt=page.locator('#calPrompt'),confirm=page.locator('#calVerifyCheck'),verifyButton=page.locator('#calVerify');
const roast=page.getByRole('tab',{name:'Roast',exact:true});
await roast.click();
assert(await prompt.isHidden());
Object.assign(a,{calibrationState:'review_verification',phaseRemaining:899,candidateReady:true,canVerify:true,
 identification:{evaluated:true,onsetDelaySeconds:6},
 candidate:{...ac,verified:false,kp:1.7,ki:.003},stune:{baselineKp:.7,baselineKi:.002,kp:1.7,ki:.003,gain:6,tau:220,delay:8,seconds:103,baselinePeak:93.1,predictedPeak:90.9}});
socket.send(JSON.stringify(model));
await prompt.waitFor({state:'visible'});
assert((await prompt.textContent()).includes('sTune · Review now 14:59'));
assert((await prompt.textContent()).includes('Cooling can block verification sooner.'));
assert(await page.locator('#roast').isVisible()&&await page.locator('#stop').isEnabled());
await prompt.click();
await page.locator('#calVerifyCheck').waitFor({state:'visible'});
assert.equal(await page.evaluate(()=>document.activeElement.id),'calDecision');
assert(await page.locator('[data-assist-op="calibrationCancel"]').isEnabled());
assert((await page.locator('#calVerifyPlan').textContent()).includes('forecast must pass again at current BT'));
assert((await page.locator('#calVerifyPlan').textContent()).includes('sTune PI (test)'));
assert((await page.locator('#calVerifyPlan').textContent()).includes('Stop above 92°C'));
assert((await page.locator('#calVerifyPlan').textContent()).includes('heat capped at 80%'));
const comparison=await page.locator('#calResult').textContent();
assert(comparison.includes('Standard rule · Kp 0.7000')&&comparison.includes('sTune PI (test) · Kp 1.7000'));
assert(comparison.includes('Predicted peak · sTune 90.9°C · Standard 93.1°C'));
assert(comparison.includes('first sustained rise at 6.0 s')&&comparison.includes('higher prediction'));
assert(await page.locator('#calVerify').isDisabled()&&await page.locator('[data-assist-op="calibrationSave"]').isDisabled());
assert.equal(requests.filter(q=>q.op==='calibrationVerify').length,1);
await confirm.check();await roast.click();await prompt.click();
assert(!await confirm.isChecked()&&await verifyButton.isDisabled());
await confirm.check();await total.fill('4300');
assert(!await confirm.isChecked()&&await verifyButton.isDisabled());
await confirm.check();
model.controlRevision++;a.phaseRemaining=898;socket.send(JSON.stringify(model));
await page.waitForFunction(()=>document.querySelector('#calClock').textContent==='14:58');
assert(!await confirm.isChecked()&&await verifyButton.isDisabled());
await confirm.check();
model.controlEpoch++;a.phaseRemaining=897;socket.send(JSON.stringify(model));
await page.waitForFunction(()=>document.querySelector('#calClock').textContent==='14:57');
assert(!await confirm.isChecked()&&await verifyButton.isDisabled());
await confirm.check();
model.fresh=false;a.phaseRemaining=880;socket.send(JSON.stringify(model));
await page.waitForFunction(()=>document.querySelector('#calClock').textContent==='14:40');
assert(!await confirm.isChecked()&&await confirm.isDisabled()&&await verifyButton.isDisabled());
model.fresh=true;a.canVerify=false;a.phaseRemaining=875;socket.send(JSON.stringify(model));
await page.waitForFunction(()=>document.querySelector('#calClock').textContent==='14:35');
assert(await confirm.isDisabled()&&await verifyButton.isDisabled());
a.canVerify=true;socket.send(JSON.stringify(model));
await page.locator('#calVerifyCheck').check();await page.locator('#calVerify').click();
await page.waitForFunction(()=>document.querySelector('#assistStatus').textContent.includes('verifying'));
assert(await prompt.isHidden());
a.model.verificationPeak=90.3;socket.send(JSON.stringify(model));
await page.waitForFunction(()=>document.querySelector('#assistStatus').textContent.includes('Verification peak 90.3°C'));
Object.assign(a,{calibrationState:'cancelled',busy:false,canVerify:false,candidateReady:false});
delete a.candidate;socket.send(JSON.stringify(model));
await page.waitForFunction(()=>document.querySelector('#assistStatus').textContent.includes('cancelled'));
await page.waitForFunction(()=>document.querySelector('#calResult').textContent.includes('Measured verification peak 90.3°C'));
const secondFile=page.waitForEvent('download');await page.locator('#calExport').click();
const secondRun=JSON.parse(fs.readFileSync(await (await secondFile).path(),'utf8'));
assert.equal(secondRun.runId,9);assert.deepStrictEqual(secondRun.details.stune,a.stune);
assert.equal(secondRun.details.identification.onsetDelaySeconds,6);
assert.deepStrictEqual(secondRun.details.calibrationPlan,stunePlan);
console.log('PASS: sTune is opt-in, preserves limits, requires fresh supervision and exports both sets of gains');
Object.assign(a,{calibrationState:'failed',runId:10,message:'Unsupported response; no candidate',
 identification:{evaluated:true,heldOffRmse:6.75,heldHeatRmse:1,rmseLimit:4.5,heldOffBiasC:-5.25,pulsePercent:80,
 signedBaselineCMin:-.0625,baselineLimitCMin:.15}});
delete a.stune;socket.send(JSON.stringify(model));
await page.waitForFunction(()=>document.querySelector('#calResult').textContent.includes('Heater-off error exceeds 4.50°C'));
const rejection=await page.locator('#calResult').textContent();
assert(rejection.includes('Reviewed heat 80% · Pulse command 80%')&&rejection.includes('minus measured BT -5.25°C'));
assert(rejection.includes('Export test data')&&await page.locator('[data-assist-op="calibrationSave"]').isDisabled());
assert.equal(startCount(),2);
// No profile overlay or full details on Roast. A delayed response for a previous
// run must never put the old candidate behind an active confirmation button.
await page.setViewportSize({width:390,height:844});
await roast.click();
const readOnlyFrom=requests.length;
delete a.profile;
Object.assign(a,{profileId:'',profileRevision:0,profileState:'empty',busy:true,runId:11,
 calibrationState:'review_verification',phaseRemaining:299,calibrationPlan:{...stunePlan,reviewSeconds:300,maxSeconds:4200},
 identification:{evaluated:true},candidateReady:true,canVerify:true,candidate:{...ac,verified:false},failedChecks:[]});
const broadcast=()=>socket.send(JSON.stringify({...model,assist:{...a,candidate:undefined,calibrationPlan:{stune:true,heat:80,fan:30}}}));
delayDetails=true;broadcast();
await prompt.waitFor({state:'visible'});
assert((await prompt.textContent()).includes('04:59'));
await page.evaluate(()=>window.scrollTo(0,document.body.scrollHeight));
const checkPinned=()=>page.evaluate(()=>['calPrompt','stop'].every(id=>{
 const el=document.getElementById(id),r=el.getBoundingClientRect();
 return r.top>=0&&r.bottom<=innerHeight&&r.left>=0&&r.right<=innerWidth&&el.contains(document.elementFromPoint(r.x+r.width/2,r.y+r.height/2));
}));
assert(await checkPinned());
await prompt.click();
await page.waitForFunction(()=>document.querySelector('#assistRefresh').disabled);
assert(await confirm.isHidden()&&await verifyButton.isDisabled());
assert(await page.evaluate(()=>document.querySelector('#calDecision').getBoundingClientRect().top>=document.querySelector('header').getBoundingClientRect().bottom));
assert(await checkPinned());
a.runId=12;a.phaseRemaining=250;broadcast();
await page.waitForFunction(()=>document.querySelector('#calClock').textContent==='04:10');
assert(delayedReply);delayDetails=false;socket.send(delayedReply);
broadcast();
await page.waitForFunction(()=>document.querySelector('#calVerifyPlan').textContent.includes('Run 12 · sTune'));
await confirm.check();
a.runId=13;broadcast();
await page.waitForFunction(()=>document.querySelector('#calVerifyPlan').textContent.includes('Run 13 · sTune'));
assert(!await confirm.isChecked()&&await verifyButton.isDisabled());
await confirm.check();
model.bootId='new-boot';a.phaseRemaining=245;broadcast();
await page.waitForFunction(()=>document.querySelector('#calClock').textContent==='04:05');
assert(!await confirm.isChecked()&&await verifyButton.isDisabled());
await confirm.check();
a.phaseRemaining=0;broadcast();
await prompt.waitFor({state:'hidden'});
assert(!await confirm.isChecked()&&await verifyButton.isDisabled());
Object.assign(a,{calibrationState:'failed',busy:false,canVerify:false,candidateReady:false,
 message:'Review expired. No verification or save.',identification:{evaluated:true,reviewExpired:true},
 failedChecks:['Review 300.0 s; limit 300 s']});
delete a.candidate;broadcast();
await page.waitForFunction(()=>document.querySelector('#calDecision').textContent==='Review expired');
assert((await page.locator('#calVerifyPlan').textContent()).includes('Verification never started'));
assert(await confirm.isHidden()&&await page.locator('[data-assist-op="calibrationSave"]').isDisabled());
model.autoControl.preheating=true;broadcast();await prompt.waitFor({state:'hidden'});
model.autoControl.preheating=false;
Object.assign(a,{calibrationState:'complete',runId:14,identification:{evaluated:true},failedChecks:[],
 message:'Empty-drum hold verified',candidateReady:true,canSaveCalibration:true,candidate:{...ac,verified:true}});
broadcast();
await page.waitForFunction(()=>document.querySelector('#calDecision').textContent==='Verified and cooled');
await prompt.click();
assert(await confirm.isHidden()&&await page.locator('[data-assist-op="calibrationSave"]').isEnabled());
assert(await page.locator('[data-assist-op="calibrationSave"]').evaluate(el=>el.getBoundingClientRect().top>=document.querySelector('header').getBoundingClientRect().bottom));
assert(requests.slice(readOnlyFrom).every(q=>q.command==='getData'||q.op==='get'));
assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
a.candidateSaved=true;a.canSaveCalibration=false;broadcast();await prompt.waitFor({state:'hidden'});
await page.setViewportSize({width:1440,height:1000});
console.log('PASS: pinned mobile review and stop, late details, new run and boot, review expiry and separate verified save');
fs.mkdirSync(path.join(__dirname,'../docs/v092'),{recursive:true});await page.evaluate(()=>{window.scrollTo(0,0);document.querySelector('#toast').hidden=true});for(let t=0;t<4;t++){model.theme=t;socket.send(JSON.stringify(model));await page.waitForTimeout(100);await page.screenshot({path:path.join(__dirname,`../docs/v092/web-assist-theme-${t}.png`),fullPage:true});assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));}
await page.setViewportSize({width:390,height:844});await page.waitForTimeout(150);assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));await page.screenshot({path:path.join(__dirname,'../docs/v092/web-assist-mobile.png'),fullPage:true});assert(await page.locator('#profileChart').evaluate(e=>e.getBoundingClientRect().height===210));assert.deepStrictEqual(errors,[]);console.log('PASS web assist: no startup writes, preview/stage/start/pause/resume, confirmed bounded calibration, shared STOP, four themes, mobile layout');await browser.close();server.close();})().catch(e=>{console.error(e);process.exit(1)});
