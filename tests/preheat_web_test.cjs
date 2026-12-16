// Actual shipped browser UI, simulated controller transport. Core tests separately
// verify the commands' heater/state transitions; this is not a hardware test.
const {chromium}=require('playwright');
const http=require('http'),fs=require('fs'),path=require('path'),assert=require('assert');
const root=path.resolve(__dirname,'..'),out=path.join(root,'build/web095');fs.mkdirSync(out,{recursive:true});
const server=http.createServer((req,res)=>{
 if(req.url==='/layout.js'){res.setHeader('Content-Type','application/javascript');res.end(fs.readFileSync(path.join(root,'main/web/layout.js')));return}
 if(req.url==='/api/network'){res.setHeader('Content-Type','application/json');res.end('{"version":"0.9.5-viewe-full","hiBeanAddress":"02:AB:CD:EF:12:34"}');return}
 res.setHeader('Content-Type','text/html');res.setHeader('Content-Security-Policy',"default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'unsafe-inline'; connect-src 'self' ws:; img-src 'self' data:; frame-ancestors 'none'");res.end(fs.readFileSync(path.join(root,'main/web/index.html')));
});
(async()=>{
 await new Promise(r=>server.listen(0,'127.0.0.1',r));
 const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH,headless:true,args:['--no-sandbox','--disable-dev-shm-usage']});
 const page=await browser.newPage({viewport:{width:1440,height:1100}}),errors=[];page.on('pageerror',e=>errors.push(String(e)));
 const ac={active:false,preheating:false,ready:false,canStart:true,canPreheat:true,target:180,preheatTarget:200,kind:0,name:'Cubean PID',kp:12,ki:1.5,kd:5,limit:70,slew:10,period:1000,b0:0,wc:0.03,wo:0.15,fan:30,band:2,dwell:15,timeout:30};
 const state={data:{BT:25,ET:-1,RoR:0,Heat:0,Fan:0,Drum:0,Cool:0},autoControl:ac,sharedControl:true,canControl:true,controlEpoch:1,controlRevision:1,fresh:true,layoutIdle:true,running:false,fault:false,updating:false,otaAllowed:true,theme:3,step:5,elapsed:0,session:0,mode:0,owner:'Standalone',notice:'Ready',events:[-1,-1,-1,-1,-1,-1]};
 let sockets=[],messages=[],rejects=0;
 function eligibility(){ac.canStart=state.fresh&&(!state.fault||state.faultRestartReady)&&(ac.kind!==2||ac.b0>0);ac.canPreheat=ac.canStart&&!state.running&&!state.data.Cool}
 function payload(id){eligibility();return JSON.stringify({...state,id,offset:0,samples:[]})}
 function push(){sockets.at(-1).send(payload())}
 const commands=()=>messages.filter(q=>q.command!=='getData');
 await page.routeWebSocket('**/ws',ws=>{
  sockets.push(ws);ws.onMessage(raw=>{
   const q=JSON.parse(raw);messages.push(q);
   if(q.command==='getData'){ws.send(payload(q.id));return}
   let error='';const emergency=['stop','cancelPreheat'].includes(q.command);
   if(!emergency&&(q.epoch!==state.controlEpoch||q.revision!==state.controlRevision)){error='Controls changed. Review the current values and adjust again.';rejects++}
   if(!error){
    if(q.command==='preheat'){ac.active=ac.preheating=true;ac.ready=false;ac.target=ac.preheatTarget=q.value;state.data.Fan=Math.max(ac.fan,state.data.Fan);state.data.Drum=100;state.layoutIdle=false}
    else if(q.command==='newRoast'&&q.confirm){state.events.fill(-1);state.running=false;state.data.Heat=0;state.data.Cool=100}
    else if(q.command==='setCool')state.data.Cool=q.value;
    else if(q.command==='mark'&&q.event==='CHARGE'){ac.active=ac.preheating=ac.ready=false;state.running=true;state.session++;state.events[0]=0}
    else if(q.command==='stop'||q.command==='cancelPreheat'){ac.active=ac.preheating=ac.ready=false;state.data.Heat=0;if(q.command==='stop'){state.data.Cool=100;state.data.Fan=100}}
    else if(q.command==='controlConfig'){for(const k of ['kind','kp','ki','kd','limit','slew','period','b0','wc','wo','fan','band','dwell','timeout'])ac[k]=q[k];ac.name=['Cubean PID','PID_v1 standard','LADRC experimental'][ac.kind]}
    else if(q.command==='setTarget')ac.target=q.value;
    else if(q.command==='automatic')ac.active=q.value;
    state.controlRevision++;
   }
   ws.send(JSON.stringify({id:q.id,ok:!error,...(error?{error}:{})}));
  });
 });
 await page.goto(`http://127.0.0.1:${server.address().port}`);await page.waitForFunction(()=>!document.querySelector('#preheat').disabled);
 assert.deepStrictEqual(await page.locator('#marks > button').evaluateAll(bs=>bs.map(b=>b.id||b.dataset.mark)),['preheat','CHARGE','DRY','FCs','FCe','SCs','DROP']);
 await page.locator('#preheat').click();assert.strictEqual(await page.locator('#preheatTarget').inputValue(),'200');
 await page.locator('[data-preheat-preset="210"]').click();await page.locator('#preheatTarget').fill('205');assert.strictEqual(commands().length,0);
 await page.locator('#preheatTarget').fill('221');await page.locator('#startPreheat').click();assert.strictEqual(commands().length,0);
 await page.locator('#preheatTarget').fill('205');await page.screenshot({path:path.join(out,'web-preheat-desktop.png')});await page.locator('#startPreheat').click();
 await page.waitForFunction(()=>!document.querySelector('#preheatDialog').open);assert.strictEqual(commands().at(-1).command,'preheat');assert.strictEqual(commands().at(-1).value,205);assert(ac.preheating&&!state.running);
 await page.waitForFunction(()=>document.querySelector('#preheatStatus').textContent.includes('205'));
 ac.ready=true;state.data.Heat=42;push();await page.waitForFunction(()=>document.querySelector('#preheatStatus').textContent.includes('Ready'));
 await page.locator('#preheat').click();await page.locator('#closePreheat').click();assert(ac.preheating&&state.data.Heat===42);
 await page.locator('[data-mark="CHARGE"]').click();await page.waitForFunction(()=>document.querySelector('#heatAction').textContent==='NEW ROAST');assert(state.running&&!ac.active&&state.data.Heat===42);
 assert(commands().find(q=>q.command==='preheat'&&q.fast===true&&q.holdMinutes===3));
 await page.click('#preheat');await page.click('#keepBatch');assert(state.running);
 await page.click('#preheat');await page.click('#endBatch');
 await page.waitForSelector('#finishCool');assert(!state.running&&state.data.Heat===0&&state.data.Cool===100);
 await page.click('#finishCool');await page.waitForSelector('#startPreheat');assert(!state.data.Cool&&!ac.preheating);
 await page.click('#closePreheat');
 // Settings are independent from enabling heat, and use the form's revision.
 state.running=false;state.events.fill(-1);state.data.Heat=0;state.controlRevision++;push();
 await page.getByRole('tab',{name:'Control',exact:true}).click();
 await page.locator('#control-kind').selectOption('1');await page.locator('#control-kp').fill('2');await page.locator('#control-ki').fill('0.01');await page.locator('#control-kd').fill('0');await page.locator('#saveControl').click();
 await page.waitForFunction(()=>document.querySelector('#autoStatus').textContent.includes('PID_v1 standard'));assert(ac.kind===1&&!ac.active&&state.data.Heat===0);assert.strictEqual(await page.locator('#control-kind').inputValue(),'1');assert.strictEqual(await page.locator('#control-kp').inputValue(),'2');
 await page.locator('#control-kp').fill('3');state.controlRevision++;ac.kp=4;push();await page.waitForTimeout(80);await page.locator('#saveControl').click();
 await page.waitForFunction(()=>document.querySelector('#controlFormStatus').textContent.includes('Controls changed'));assert(rejects===1&&ac.kp===4);
 await page.locator('#reloadControl').click();assert.strictEqual(await page.locator('#control-kp').inputValue(),'4');
 await page.locator('#control-kind').selectOption('2');await page.locator('#saveControl').click();await page.waitForFunction(()=>document.querySelector('#autoStatus').textContent.includes('LADRC'));assert(await page.locator('#toggleHold').isDisabled());
 await page.locator('#openPreheat').click();assert(await page.locator('#startPreheat').isDisabled());assert((await page.locator('#preheatAvailability').textContent()).includes('process gain'));await page.locator('#closePreheat').click();
 await page.locator('#control-b0').fill('0.03');await page.locator('#saveControl').click();await page.waitForFunction(()=>!document.querySelector('#toggleHold').disabled);assert(ac.b0===0.03&&!ac.active);
 await page.locator('#holdTarget').fill('195');await page.locator('#setHoldTarget').click();await page.waitForFunction(()=>document.querySelector('#autoStatus').textContent.includes('195'));assert(ac.target===195&&!ac.active);
 await page.locator('#toast').waitFor({state:'hidden',timeout:7000});
 for(let theme=0;theme<4;theme++){
  state.theme=theme;push();await page.waitForTimeout(80);
  await page.screenshot({path:path.join(out,`web-control-theme${theme}.png`),fullPage:true});
 }
 await page.setViewportSize({width:390,height:844});await page.screenshot({path:path.join(out,'web-control-mobile.png'),fullPage:true});
 assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
 await page.locator('#openPreheat').click();await page.screenshot({path:path.join(out,'web-preheat-mobile.png')});
 const stopBox=await page.locator('#preheatStop').boundingBox();assert(stopBox.x>=0&&stopBox.x+stopBox.width<=390);await page.locator('#preheatStop').click();await page.waitForFunction(()=>document.querySelector('#startPreheat').disabled);assert(state.data.Cool===100&&state.data.Heat===0);
 await page.locator('#closePreheat').click();state.data.Cool=0;state.fault=true;state.faultRestartReady=false;state.canControl=false;state.controlRevision++;push();await page.locator('#openPreheat').click();assert(await page.locator('#startPreheat').isDisabled());assert((await page.locator('#preheatAvailability').textContent()).includes('Heat stopped'));
 const beforeRecovery=commands().length;state.faultRestartReady=true;state.canControl=true;push();await page.waitForFunction(()=>!document.querySelector('#startPreheat').disabled);assert.strictEqual(commands().length,beforeRecovery);assert(!ac.active);await page.locator('#closePreheat').click();state.fault=false;state.canControl=true;push();await page.waitForTimeout(80);
 // Dropped connections never submit drafts or replay a start command.
 await page.locator('#openPreheat').click();await page.locator('#preheatTarget').fill('199');const count=commands().length;
 sockets.at(-1).close();await page.waitForFunction(()=>document.querySelector('#startPreheat').disabled);await page.waitForFunction(()=>!document.querySelector('#startPreheat').disabled,{},{timeout:12000});assert.strictEqual(commands().length,count);assert(!ac.active);
 await page.click('#closePreheat');
 await page.getByRole('tab',{name:'Network',exact:true}).click();
 await page.click('#network summary');
 await page.waitForFunction(()=>document.querySelector('#hiBeanId').value==='02:AB:CD:EF:12:34');
 const [download]=await Promise.all([page.waitForEvent('download'),page.click('#hiBeanProfile')]);
 const json=JSON.parse(fs.readFileSync(await download.path(),'utf8')).config;
 assert.strictEqual(json.transport.identifier,'02:AB:CD:EF:12:34');
 assert.strictEqual(json.statusPolling.command,'READ;POLL');
 assert.deepStrictEqual(json.statusPolling.fields.map(f=>f.index),[2,3,4]);
 assert.strictEqual(json.actuators.heater.commandTemplate,'OT1;{value}');
 assert.strictEqual(json.actuators.fan.commandTemplate,'OT2;{value}');
 assert.deepStrictEqual(errors,[]);await browser.close();server.close();
 console.log('PASS: PREHEAT before CHARGE, default/custom/preset target, explicit start, no heating on edit/open/close, target validation, ready display, manual Charge keeps heat, atomic config and stale-edit rejection, real PID/ADRC choices, ADRC gain and automatic temperature/fault guards, modal STOP, all themes/mobile without overflow, reconnect never replays draft or start; no page errors (device simulated)');
})().catch(e=>{console.error(e);server.close();process.exit(1)});
