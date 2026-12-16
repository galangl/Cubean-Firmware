// Shipped browser UI, actual pointer/touch/keyboard input; device responses simulated.
const {chromium}=require('playwright');
const http=require('http'),fs=require('fs'),path=require('path'),assert=require('assert');
const root=path.resolve(__dirname,'..'),out=path.join(root,'docs/v052');fs.mkdirSync(out,{recursive:true});
const server=http.createServer((req,res)=>{
 if(req.url==='/'){res.setHeader('Content-Type','text/html');res.setHeader('Content-Security-Policy',"default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'unsafe-inline'; connect-src 'self' ws:; img-src 'self' data:; frame-ancestors 'none'");res.end(fs.readFileSync(path.join(root,'main/web/index.html')));}
 else if(req.url==='/layout.js'){res.setHeader('Content-Type','application/javascript');res.end(fs.readFileSync(path.join(root,'main/web/layout.js')));}
 else {res.setHeader('Content-Type','application/json');res.end('{"version":"0.5.1","files":[],"sd":true}');}
});
(async()=>{
 await new Promise(r=>server.listen(0,'127.0.0.1',r));
 const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH||undefined,headless:true,args:['--no-sandbox','--disable-dev-shm-usage']});
 const context=await browser.newContext({viewport:{width:1440,height:1100},deviceScaleFactor:1});
 const model={data:{BT:184.5,ET:-1,RoR:7.5,Heat:55,Fan:70,Drum:100,Cool:0},sharedControl:true,canControl:true,controlRevision:1,layoutIdle:false,fresh:true,canClaim:false,canTakeover:true,controlEpoch:1,takeoverBlock:'',running:true,fault:false,updating:false,otaAllowed:false,fahrenheit:false,showRor:true,sd:true,theme:3,step:5,elapsed:600,session:4,mode:0,owner:'Standalone',notice:'Recording roast',events:[0,240,510,-1,-1,-1]};
 const rows=Array.from({length:601},(_,sec)=>[sec,100+sec/7,8,55,70]);
 let sockets=[],commands=[],errors=[],rejectNext=false,silent=false;
 const state=(ws,q={})=>{
  if(silent)return;
  const offset=q.session===model.session?(q.since||0):0;
  ws.send(JSON.stringify({...model,id:q.id,offset,samples:rows.slice(offset)}));
 };
 const push=()=>sockets.forEach(ws=>state(ws));
 await context.routeWebSocket('**/ws',ws=>{
  sockets.push(ws);ws.onMessage(raw=>{
   const q=JSON.parse(raw);commands.push({...q,socket:sockets.indexOf(ws)});
   if(q.command==='getData'){state(ws,q);return;}
   const emergency=q.command==='stop'||q.command==='off'||(q.command==='setCool'&&q.value===100);
   if(!emergency&&(!model.canControl||q.epoch!==model.controlEpoch||q.revision!==model.controlRevision)){
    ws.send(JSON.stringify({id:q.id,ok:false,error:'Controls changed. Review the current values and adjust again.'}));return;
   }
   if(q.command==='setHeat'||q.command==='setFan'){
    if(rejectNext){rejectNext=false;ws.send(JSON.stringify({id:q.id,ok:false,error:'Rejected test adjustment'}));return;}
    assert(Number.isInteger(q.value)&&q.value>=0&&q.value<=100);
    model.data[q.command==='setHeat'?'Heat':'Fan']=q.value;
   }
   if(q.command==='stop'){model.data.Heat=0;model.data.Fan=100;model.data.Cool=100;}
   if(q.command==='mark'&&q.event==='DROP'){model.data.Heat=0;model.data.Fan=100;model.data.Cool=100;model.running=false;model.events[5]=model.elapsed;}
   model.controlRevision++;ws.send(JSON.stringify({id:q.id,ok:true}));
  });
 });
 const page=await context.newPage();page.on('pageerror',e=>errors.push(String(e)));
 const cdp=await context.newCDPSession(page);
 const base=`http://127.0.0.1:${server.address().port}`;
 const sent=command=>commands.filter(q=>q.command===command);
 const settled=async kind=>page.waitForFunction(k=>document.querySelector('#'+k+'Preview').textContent===document.querySelector('#'+k).textContent,kind);
 async function dragStart(kind,value){
  const slider=page.locator('#'+kind+'Slider');await slider.scrollIntoViewIfNeeded();const b=await slider.boundingBox(),current=Number(await slider.inputValue());
  const x=v=>b.x+14+(b.width-28)*v/100,y=b.y+b.height/2;
  await page.mouse.move(x(current),y);await page.mouse.down();await page.mouse.move(x(value),y,{steps:12});return Number(await slider.inputValue());
 }
 await page.goto(base);await page.waitForFunction(()=>!document.querySelector('#heatSlider').disabled);
 assert.strictEqual(await page.locator('#claim,#release').count(),0);
 assert(await page.locator('#fanSlider').isEnabled());assert.strictEqual(model.mode,0);
 assert.strictEqual(await page.locator('#clock').textContent(),'10:00');assert.strictEqual(sent('mark').length,0);
 assert((await page.locator('#controlHint').textContent()).includes('Web and touchscreen work together'));
 assert.strictEqual(commands.filter(q=>q.command!=='getData').length,0); // opening a page does not change any output or mode
 sockets[0].send('{"ok":true}');await page.waitForTimeout(50);assert.deepStrictEqual(errors,[]);
 const heatBox=await page.locator('#heatSlider').boundingBox(),plusBox=await page.locator('[data-adjust="heat:1"]').boundingBox();assert(heatBox.y>=plusBox.y+plusBox.height);
 // Mouse preview survives telemetry updates and sends exactly once upon release.
 let n=sent('setHeat').length,value=await dragStart('heat',82);assert(value>=81&&value<=83);
 assert.strictEqual(sent('setHeat').length,n);assert((await page.locator('#heatPreview').textContent()).includes('release to apply'));
 model.data.BT=185;push();await page.waitForTimeout(100);assert.strictEqual(Number(await page.locator('#heatSlider').inputValue()),value);assert.strictEqual(await page.locator('#heat').textContent(),'55%');
 await page.mouse.up();await settled('heat');assert.strictEqual(sent('setHeat').length,n+1);assert.strictEqual(sent('setHeat').at(-1).value,value);
 // Keyboard, endpoints and +/- all stay in sync with the device.
 await page.locator('#fanSlider').focus();await page.keyboard.press('ArrowRight');await settled('fan');assert.strictEqual(model.data.Fan,71);
 await page.keyboard.press('End');await settled('fan');assert.strictEqual(model.data.Fan,100);
 await page.keyboard.press('Home');await settled('fan');assert.strictEqual(model.data.Fan,0);
 await page.locator('[data-adjust="fan:1"]').click();await page.waitForFunction(()=>document.querySelector('#fanSlider').value==='5');
 // Rejected change returns to actual telemetry instead of showing a false applied value.
 rejectNext=true;n=sent('setHeat').length;await dragStart('heat',20);await page.mouse.up();await settled('heat');assert.strictEqual(sent('setHeat').length,n+1);assert.strictEqual(model.data.Heat,value);assert((await page.locator('#toast').textContent()).includes('Rejected'));
 // Escape and emergency stop cancel an in-progress drag.
 n=sent('setHeat').length;await dragStart('heat',90);await page.keyboard.press('Escape');await page.mouse.up();await page.waitForTimeout(100);assert.strictEqual(sent('setHeat').length,n);
 await dragStart('heat',95);await page.locator('#stop').dispatchEvent('click');await page.waitForFunction(()=>document.querySelector('#heat').textContent==='0%');await page.mouse.up();await page.waitForTimeout(100);assert.strictEqual(sent('setHeat').length,n);
 // A real screen adjustment is reported with a new epoch: cancel the browser draft.
 model.data.Heat=55;model.data.Fan=70;model.data.Cool=0;push();await page.waitForTimeout(100);
 await dragStart('heat',90);model.data.Heat=60;model.controlRevision++;push();
 await page.waitForFunction(()=>document.querySelector('#heatSlider').value==='60');await page.mouse.up();await page.waitForTimeout(100);
 assert(await page.locator('#heatSlider').isEnabled());assert.strictEqual(sent('setHeat').length,n);assert.strictEqual(await page.locator('#heat').textContent(),'60%');assert.strictEqual(await page.locator('#heatSlider').inputValue(),'60');
 assert.strictEqual(model.elapsed,600);assert.strictEqual(model.session,4);assert.strictEqual(model.running,true);
 // A web Drop cancels a pending drag instead of applying it after cooling starts.
 await dragStart('heat',95);await page.locator('[data-mark="DROP"]').dispatchEvent('click');await page.waitForFunction(()=>document.querySelector('#heat').textContent==='0%');await page.mouse.up();await page.waitForTimeout(100);
 assert.strictEqual(sent('setHeat').length,n);assert.strictEqual(model.running,false);assert.strictEqual(model.data.Cool,100);
 model.running=true;model.events[5]=-1;
 // Two browsers remain enabled. A second UI's accepted adjustment cancels an old draft.
 model.data.Heat=55;model.data.Fan=70;model.data.Cool=0;push();await page.waitForTimeout(100);
 const other=await context.newPage();other.on('pageerror',e=>errors.push(String(e)));await other.goto(base);await other.waitForFunction(()=>!document.querySelector('#heatSlider').disabled);
 n=sent('setHeat').length;await dragStart('heat',88);await other.locator('[data-adjust="heat:1"]').click();
 push();await page.waitForFunction(()=>document.querySelector('#heatSlider').value==='60');await page.mouse.up();await page.waitForTimeout(100);
 assert.strictEqual(sent('setHeat').length,n+1);assert.strictEqual(model.data.Heat,60);assert(await page.locator('#heatSlider').isEnabled());assert(await other.locator('#heatSlider').isEnabled());
 // An unseen screen update is rejected by the server when releasing an old draft.
 n=sent('setHeat').length;await dragStart('heat',90);model.data.Heat=65;model.controlRevision++;await page.mouse.up();await settled('heat');
 assert.strictEqual(sent('setHeat').length,n+1);assert.strictEqual(model.data.Heat,65);assert((await page.locator('#toast').textContent()).includes('Controls changed'));
 // Status guards disable ordinary controls while leaving emergency cooling available.
 model.canControl=false;model.controlBlock='Waiting for a fresh bean-temperature reading.';push();await page.waitForFunction(()=>document.querySelector('#heatSlider').disabled);
 assert((await page.locator('#controlHint').textContent()).includes('fresh bean-temperature'));assert(await page.locator('#stop').isEnabled());
 model.canControl=true;model.controlBlock='';push();await page.waitForFunction(()=>!document.querySelector('#heatSlider').disabled);
 // Touch range input uses the same release-to-apply behavior on mobile.
 await page.setViewportSize({width:390,height:844});await page.waitForFunction(()=>document.querySelector('#layoutBoard').dataset.profile==='mobile');
 await page.locator('#fanSlider').scrollIntoViewIfNeeded();await cdp.send('Emulation.setTouchEmulationEnabled',{enabled:true,maxTouchPoints:1});
 let b=await page.locator('#fanSlider').boundingBox(),sx=b.x+14+(b.width-28)*model.data.Fan/100,tx=b.x+14+(b.width-28)*40/100,y=b.y+b.height/2;
 n=sent('setFan').length;await cdp.send('Input.dispatchTouchEvent',{type:'touchStart',touchPoints:[{x:sx,y,id:1}]});
 for(let i=1;i<=10;i++)await cdp.send('Input.dispatchTouchEvent',{type:'touchMove',touchPoints:[{x:sx+(tx-sx)*i/10,y,id:1}]});
 assert.strictEqual(sent('setFan').length,n);await cdp.send('Input.dispatchTouchEvent',{type:'touchEnd',touchPoints:[]});await settled('fan');assert.strictEqual(sent('setFan').length,n+1);assert(Math.abs(model.data.Fan-40)<=1);
 // A cancelled touch must not issue an adjustment.
 b=await page.locator('#fanSlider').boundingBox();sx=b.x+14+(b.width-28)*model.data.Fan/100;tx=b.x+14+(b.width-28)*90/100;y=b.y+b.height/2;n=sent('setFan').length;
 await cdp.send('Input.dispatchTouchEvent',{type:'touchStart',touchPoints:[{x:sx,y,id:1}]});await cdp.send('Input.dispatchTouchEvent',{type:'touchMove',touchPoints:[{x:tx,y,id:1}]});await cdp.send('Input.dispatchTouchEvent',{type:'touchCancel',touchPoints:[]});await page.waitForTimeout(100);assert.strictEqual(sent('setFan').length,n);
 await cdp.send('Emulation.setTouchEmulationEnabled',{enabled:false});assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
 // Layout customization disables the sliders as well as the existing controls.
 model.running=false;model.layoutIdle=true;model.data.Heat=0;model.data.Fan=0;model.data.Drum=0;push();await page.waitForFunction(()=>!document.querySelector('#customizeLayout').disabled);await page.locator('#customizeLayout').click();assert(await page.locator('#heatSlider').isDisabled());assert(await page.locator('#fanSlider').isDisabled());await page.locator('#cancelLayout').click();
 // No live responses: controls become disabled and reconnect does not replay a draft.
 await page.setViewportSize({width:1440,height:1100});await page.waitForFunction(()=>document.querySelector('#layoutBoard').dataset.profile==='desktop');
 n=sent('setHeat').length;await dragStart('heat',75);silent=true;await page.waitForFunction(()=>document.querySelector('#heatSlider').disabled,{},{timeout:6000});await page.mouse.up();assert.strictEqual(sent('setHeat').length,n);
 silent=false;push();await page.waitForFunction(()=>!document.querySelector('#heatSlider').disabled);
 await dragStart('heat',80);sockets[0].close();await page.waitForFunction(()=>document.querySelector('#heatSlider').disabled);await page.mouse.up();await page.waitForTimeout(200);assert.strictEqual(sent('setHeat').length,n);
 assert.strictEqual(sent('claim').length+sent('takeover').length+sent('returnLocal').length,0);assert(await other.locator('#heatSlider').isEnabled());
 assert.deepStrictEqual(errors,[]);await browser.close();server.close();console.log('PASS: no control handoff buttons, controls available on page open, two browsers remain active, physical/other-browser changes cancel old slider drag, unseen stale changes rejected, roast retained, mouse/touch release-only dispatch, keyboard/endpoints, telemetry sync, rejected values, Escape/STOP/Drop/cancelled-touch/disconnect/stale-data cancellation, mobile fit and layout gating');
})().catch(e=>{console.error(e);server.close();process.exit(1)});
