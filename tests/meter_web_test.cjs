// Real dashboard; synthetic socket. Never contacts a roaster.
const {chromium}=require('playwright');
const http=require('http'),fs=require('fs'),path=require('path'),assert=require('assert');
const server=http.createServer((q,r)=>{
 const js=q.url==='/layout.js';
 r.setHeader('Content-Type',js?'application/javascript':'text/html');
 r.end(fs.readFileSync(path.join(__dirname,'../main/web',js?'layout.js':'index.html')));
});
(async()=>{
 await new Promise(done=>server.listen(0,'127.0.0.1',done));
 const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH,headless:true,args:['--no-sandbox']});
 try{
  const page=await browser.newPage({viewport:{width:1360,height:950}}),errors=[],writes=[];
  page.setDefaultTimeout(6000);page.on('pageerror',e=>errors.push(String(e)));
  const state={data:{BT:185,ET:-1,RoR:7,Heat:50,Fan:65,Drum:100,Cool:0},controlEpoch:1,controlRevision:1,
   canControl:true,sharedControl:true,fresh:true,running:true,theme:2,mode:0,session:2,elapsed:4,events:[0,-1,-1,-1,-1,-1],
   roastSense:{state:'live',values:[74.8,9,1,104,5.3,4.0]},autoControl:{},step:5};
  let samples=[1,2,3,4].map(s=>[s,145+s,6,50,65]);
  await page.routeWebSocket('**/ws',ws=>ws.onMessage(data=>{
   const q=JSON.parse(data);
   if(q.command!=='getData'){writes.push(q);return}
   const offset=q.session===state.session?q.since:0;
   const rows=samples.slice(offset).filter(r=>r[0]!==3).map(r=>[r[0],...state.roastSense.values]);
   ws.send(JSON.stringify({...state,offset,id:q.id,samples:samples.slice(offset),more:false,roastSense:{...state.roastSense,rows}}));
  }));
  await page.goto('http://127.0.0.1:'+server.address().port);
  await page.getByText('RoastSense · Agtron 74.8',{exact:true}).waitFor();
  assert((await page.innerText('#meterStats')).includes('104 mm'));
  assert.deepEqual(await page.evaluate(()=>meterCurve),[[1,74.8],[2,74.8],[3,null],[4,74.8]]);
  state.roastSense.state='stale';state.theme=3;
  await page.getByText('RoastSense · No fresh data',{exact:true}).waitFor();
  assert(!(await page.innerText('#meterStats')).includes('104 mm'));
  state.roastSense.state='lost';state.roastSense.reconnecting=true;
  await page.getByText('RoastSense · Reconnecting',{exact:true}).waitFor();
  assert(!(await page.innerText('#meterStats')).includes('104 mm'));
  samples.push([5,150,5,50,65],[6,151,5,50,65]);
  state.roastSense.state='live';state.roastSense.reconnecting=false;
  await page.getByText('RoastSense · Agtron 74.8',{exact:true}).waitFor();
  assert.deepEqual(await page.evaluate(()=>meterCurve),[[1,74.8],[2,74.8],[3,null],[4,74.8],[5,74.8],[6,74.8]]);
  state.firstCrack={status:'listening',sensitivity:'Standard',batches:4,
   meter:{stage:'Multiple pops',percent:65,timing:'Estimated',etaSeconds:20,samples:4,typicalC:191},
   context:{btC:190,rorCMin:6,rorChangeCMin:-0.5,support:'near_typical',pops:2,requiredPops:5,
    levelDbfs:-23,pressurePa:-50,agtron:74.8,opticalCrack:9}};
  await page.locator('#fcLive').waitFor();
  assert((await page.innerText('#fcLive')).includes('Cluster target 5'));
  assert((await page.innerText('#fcAux')).includes('pressure -50 Pa'));
  await page.setViewportSize({width:390,height:844});
  assert(await page.evaluate(()=>document.body.scrollWidth<=innerWidth));
  delete state.firstCrack.context;
  await page.locator('#fcLive').waitFor({state:'hidden'});
  state.session++;samples=[];state.roastSense.state='ready';
  await page.getByText('RoastSense · Ready for CHARGE',{exact:true}).waitFor();
  assert.equal(await page.evaluate(()=>meterCurve.length),0);
  assert.deepEqual(errors,[]);assert.deepEqual(writes,[]);
  console.log('PASS dashboard: meter data, color gaps, stale values hidden, reconnect without resetting the roast, mobile width, session reset, no writes');
 } finally {await browser.close();server.close()}
})().catch(e=>{console.error(e);process.exit(1)});
