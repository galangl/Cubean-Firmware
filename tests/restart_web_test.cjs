// Real v0.10.1 browser code, loopback HTTP and a controlled WebSocket stand-in only.
const {chromium}=require('playwright');
const http=require('http'),fs=require('fs'),path=require('path'),assert=require('assert/strict');
const root=path.join(__dirname,'../main/web');
const server=http.createServer((req,res)=>{
 const js=req.url==='/layout.js';
 res.setHeader('Content-Type',js?'application/javascript':'text/html');
 res.end(fs.readFileSync(path.join(root,js?'layout.js':'index.html')));
});
(async()=>{
 await new Promise(done=>server.listen(0,'127.0.0.1',done));
 const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH,headless:true,args:['--no-sandbox','--disable-dev-shm-usage']});
 try{
  const page=await browser.newPage({viewport:{width:390,height:844}}),errors=[],requests=[];
  page.on('pageerror',e=>errors.push(String(e)));page.setDefaultTimeout(13000);
  const a={schema:1,profileId:'',profileState:'empty',calibrationState:'idle',runId:0,savedRevision:0,busy:false,message:'Idle',lastOperation:'',lastOutcome:'',presets:[],model:{}};
  const m={data:{BT:24.7,ET:-1,RoR:0,Heat:0,Fan:0,Drum:0,Cool:0},sharedControl:true,canControl:true,controlEpoch:1,controlRevision:1,fresh:true,layoutIdle:true,running:false,fault:false,updating:false,otaAllowed:true,theme:1,step:5,elapsed:0,session:0,mode:0,owner:'Standalone',notice:'Idle',events:[-1,-1,-1,-1,-1,-1],offset:0,samples:[],bootId:'123456789abcdef0',uptimeSeconds:661,resetReason:'Software restart',arcController:'Cubean-fixture',assist:a};
  let ws,reads=false,silent=false,connections=0;
  const all=op=>requests.filter(q=>q.op===op);
  const send=()=>ws.send(JSON.stringify(m));
  const writes=()=>requests.filter(q=>q.command!=='getData'&&q.op!=='get'&&q.op!=='calibrationData');
  await page.routeWebSocket('**/ws',s=>{
   ws=s;connections++;
   s.onMessage(raw=>{
    const q=JSON.parse(raw);requests.push(q);
    if(q.command==='getData'&&!silent)s.send(JSON.stringify({...m,id:q.id}));
    if(q.op==='get'&&reads)s.send(JSON.stringify({ok:true,id:q.id,assist:a}));
    if(q.command==='stop')s.send(JSON.stringify({ok:true,id:q.id}));
   });
  });
  await page.goto('http://127.0.0.1:'+server.address().port);
  await page.waitForFunction(()=>document.querySelector('#connection').textContent==='Connected');
  await page.waitForTimeout(1160);
  assert.equal(all('get').length,0);assert.equal(writes().length,0);
  await page.click('[data-tab=assist]');
  await page.click('[data-tab=roast]');await page.click('[data-tab=assist]');
  await page.waitForFunction(()=>document.querySelector('#assistReadNote').textContent.includes('unavailable'));
  assert.equal(all('get').length,1);assert.equal(writes().length,0);
  assert(await page.isHidden('#toast'));assert(await page.isHidden('#assistUnknown'));
  assert.equal(connections,1);
  await page.waitForTimeout(1250);assert.equal(all('get').length,1);
  reads=true;await page.click('#assistRefresh');await page.waitForSelector('#assistReadNote',{state:'hidden'});
  assert.equal(all('get').length,2);
  console.log('PASS dropped read and duplicate tab openings, quiet idle startup, one manual detail refresh, no false command warning');
  // Lose a read during a socket close. The restored connection must get fresh details.
  reads=false;await page.click('#assistRefresh');await page.waitForFunction(()=>document.querySelector('#assistRefresh').disabled);
  await page.check('#calSupervised');await page.check('#calEmpty');
  const first=ws;await first.close();
  await page.waitForFunction(()=>document.querySelector('#connection').textContent==='Disconnected');
  assert(await page.isDisabled('#calStart'));assert(await page.isDisabled('#profileStage'));assert(await page.isDisabled('#assistRefresh'));
  assert(!(await page.isChecked('#calSupervised')));assert(!(await page.isChecked('#calEmpty')));
  reads=true;await page.waitForFunction(()=>document.querySelector('#linkEvent').textContent.includes('same S31 boot'));
  await page.waitForFunction(()=>!!assistDetail&&!assistPending.size);
  assert.equal(all('get').length,4);assert.equal(writes().length,0);assert(await page.isHidden('#assistUnknown'));
  console.log('PASS interrupted detail read, stale controls and reviews cleared, same boot and new detail on reconnect');
  // Hold an acknowledgement while continuing live polling. A different operation must not clear the warning.
  await page.click('#assistBatch');await page.waitForSelector('#assistUnknown',{state:'visible'});
  const batch=all('batch')[0];assert.equal(writes().length,1);assert(await page.isDisabled('#assistBatch'));assert(await page.isEnabled('#assistStop'));
  assert((await page.innerText('#assistUnknownText')).includes('Save batch'));
  assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
  Object.assign(a,{lastOperation:'unrelated',lastOutcome:'applied'});send();await page.waitForTimeout(150);
  assert(await page.isVisible('#assistUnknown'));
  a.lastOperation=batch.operationId;send();await page.waitForSelector('#assistUnknown',{state:'hidden'});
  assert((await page.innerText('#toast')).includes('applied'));assert.equal(all('batch').length,1);
  console.log('PASS lost write, no replay, unrelated operation ignored, exact same-boot operation readback');
  // A matching ID from a new boot may never settle an earlier write.
  await page.click('#assistBatch');await page.waitForFunction(()=>document.querySelector('#assistBatch').disabled);
  const before=ws;await before.close();await page.waitForSelector('#assistUnknown',{state:'visible'});
  assert(await page.isDisabled('#assistChecked'));
  a.lastOperation=all('batch')[1].operationId;
  m.bootId='fedcba9876543210';m.uptimeSeconds=4;m.resetReason='CPU lockup';m.controlEpoch=11;
  await page.waitForFunction(()=>document.querySelector('#linkEvent').textContent.includes('New S31 boot'));
  assert(await page.isVisible('#assistUnknown'));assert(await page.isDisabled('#profileStage'));
  assert((await page.textContent('#bootInfo')).includes('New boots seen on this page 1'));
  assert((await page.textContent('#restartInfo')).includes('CPU lockup'));
  assert.equal(all('batch').length,2);assert.equal(writes().length,2);
  await page.click('#assistStop');await page.waitForTimeout(180);
  assert.equal(writes().length,3);assert.equal(writes()[2].command,'stop');
  await page.click('#assistChecked');assert(await page.isHidden('#assistUnknown'));
  assert(await page.isEnabled('#profileStage'));assert.equal(all('batch').length,2);
  console.log('PASS new boot ID, unconfirmed action retained, STOP remains accessible, explicit review does not send anything');
  a.runId=1;send();await page.waitForFunction(()=>document.querySelector('#calExport').disabled===false);
  await page.click('#calExport');await page.waitForFunction(()=>document.querySelector('#toast').textContent.includes('Export interrupted'));
  assert(await page.isHidden('#assistUnknown'));assert.equal(all('calibrationData').length,1);
  silent=true;
  await page.waitForFunction(()=>document.querySelector('#connection').textContent==='Disconnected');
  assert(await page.isDisabled('#profileStage'));assert(await page.isDisabled('#calStart'));
  assert(await page.isDisabled('#assistBatch'));assert(await page.isDisabled('#presetSave'));assert(await page.isDisabled('#assistRefresh'));
  assert.equal(writes().length,3);assert.deepEqual(errors,[]);
  console.log('PASS export interruption and stale socket, no automatic writes, no JavaScript exceptions');
 }finally{await browser.close();server.close()}
})().catch(e=>{console.error(e);process.exit(1)});
