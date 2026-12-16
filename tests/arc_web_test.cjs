// Real S31 dashboard. Only a loopback socket fixture and synthetic model.
const {chromium}=require('playwright');
const fs=require('fs'),path=require('path'),http=require('http'),assert=require('assert');
const fixture=path.join(__dirname,'arc_dual_fixture.json');
const m=JSON.parse(fs.readFileSync(fixture));
const server=http.createServer((q,r)=>{
 const js=q.url==='/layout.js';r.setHeader('Content-Type',js?'application/javascript':'text/html');
 r.end(fs.readFileSync(path.join(__dirname,'../main/web',js?'layout.js':'index.html')));
});
(async()=>{
 await new Promise(done=>server.listen(0,'127.0.0.1',done));
 const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH,args:['--no-sandbox']});
 try{
  const page=await browser.newPage({viewport:{width:1280,height:960}}),errors=[],writes=[];
  page.setDefaultTimeout(6000);page.on('pageerror',e=>errors.push(String(e)));
  const x={mode:'observe',reason:'Waiting for CHARGE',loaded:false,bt30:null};
  const a={arc:x,schema:1,profileState:'staged',profileName:'Simulated roast',profileId:'abc',profileRevision:1,calibrationState:'idle',message:'Profile staged',presets:[],model:{}};
  const state={data:{BT:25,ET:-1,RoR:null,Heat:0,Fan:0,Drum:0,Cool:0},controlEpoch:2,controlRevision:3,
   canControl:true,sharedControl:true,layoutIdle:true,fresh:true,running:false,otaAllowed:true,theme:3,
   bootId:'test',arcController:m.controller,decoderId:m.decoder,mode:0,session:0,elapsed:0,events:[-1,-1,-1,-1,-1,-1],batch:{beans:m.beans,weight:200},
   assist:a,autoControl:{period:1000,kind:1},step:5,samples:[],offset:0,more:false};
  let ws;
  await page.routeWebSocket('**/ws',socket=>{ws=socket;ws.onMessage(data=>{
   const q=JSON.parse(data);
   if(q.command==='getData'){ws.send(JSON.stringify({...state,id:q.id}));return}
   if(q.op!=='get')writes.push(q);
   if(q.op==='arcLoad'){Object.assign(x,m,{loaded:true,modelId:m.id});state.controlRevision++}
   if(q.op==='arcStart'){x.mode=q.mode;x.optimizing=true;x.dh=-2;x.df=1;x.reason='Predictive profile trim';a.profileState='running';state.controlRevision++}
   ws.send(JSON.stringify({ok:true,id:q.id,assist:a}));
  })});
  const send=()=>ws.send(JSON.stringify(state));
  await page.goto('http://127.0.0.1:'+server.address().port);
  await page.getByRole('tab',{name:'Roast Assist',exact:true}).click();
  await page.locator('#arcBox summary').click();
  assert(await page.isDisabled('#arcLoad'));
  await page.setInputFiles('#arcFile',{name:'bad.json',mimeType:'application/json',buffer:Buffer.from('{}')});
  await page.getByText('Choose a reviewed ARC model.').waitFor();
  assert(await page.isDisabled('#arcLoad'));
  await page.setInputFiles('#arcFile',fixture);assert.equal(writes.length,0);
  await page.click('#arcLoad');await page.locator('#arcReady').waitFor({state:'visible'});
  assert.deepStrictEqual(writes[0].model,m);assert(await page.isDisabled('#arcStart'));
  a.chargeBT=198;Object.assign(state,{running:true,layoutIdle:false,session:1,elapsed:235,otaAllowed:false});
  Object.assign(x,{bt15:162.8,bt30:165.7,bt60:171.2,target30:164.8,ror30:11.5,modelForecast:true,reason:'Model forecast at held outputs'});
  send();
  await page.getByText('165.7°C',{exact:true}).waitFor();assert(await page.isDisabled('#arcStart'));
  assert.equal(await page.innerText('#arcGap'),'+0.9°C');
  await page.selectOption('#arcChoice','hybrid');await page.check('#arcReviewed');
  assert(await page.isEnabled('#arcStart'));
  state.controlRevision++;send();await page.waitForFunction(()=>document.querySelector('#arcStart').disabled);
  assert(!(await page.isChecked('#arcReviewed')));
  await page.check('#arcReviewed');await page.click('#arcStart');await page.getByText('ARC heat + fan',{exact:true}).waitFor();
  assert(await page.isDisabled('#arcStart'));assert.equal(writes.length,2);
  const q=writes[1];assert(q.op==='arcStart'&&q.reviewed&&q.supervised&&q.mode==='hybrid'&&q.revision===5&&q.modelId===m.id);
  await page.locator('#arcBox summary').click();
  await page.locator('#arcBox').evaluate(e=>e.scrollIntoView({block:'center'}));
  if(process.env.ARC_SCREENSHOT)await page.locator('#arcBox').screenshot({path:process.env.ARC_SCREENSHOT});
  await page.locator('#arcBox summary').click();
  await page.setViewportSize({width:390,height:844});
  for(let i=0;i<4;i++){
   state.theme=i;send();await page.waitForTimeout(100);
   assert(await page.evaluate(()=>document.body.scrollWidth<=innerWidth));
  }
  state.fresh=false;send();await page.waitForFunction(()=>document.querySelector('#arc30').textContent==='—');
  assert.deepStrictEqual(errors,[]);assert.equal(writes.length,2);
  console.log('PASS ARC dashboard: bad JSON, read-only selection, loading, confirmation reset, hybrid start, stale BT, four themes on mobile');
 }finally{await browser.close();server.close()}
})().catch(e=>{console.error(e);process.exit(1)});
