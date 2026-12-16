// Real browser interactions with the shipped layout editor; device telemetry is simulated.
const {chromium}=require('playwright');
const http=require('http'),fs=require('fs'),path=require('path'),assert=require('assert');
const root=path.resolve(__dirname,'..'),out=path.join(root,'docs/v052');fs.mkdirSync(out,{recursive:true});
const html=fs.readFileSync(path.join(root,'main/web/index.html'));
const script=fs.readFileSync(path.join(root,'main/web/layout.js'));
const server=http.createServer((req,res)=>{
 if(req.url==='/'){res.setHeader('Content-Type','text/html');res.setHeader('Content-Security-Policy',"default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'unsafe-inline'; connect-src 'self' ws:; img-src 'self' data:; frame-ancestors 'none'");res.end(html)}
 else if(req.url==='/layout.js'){res.setHeader('Content-Type','application/javascript');res.end(script)}
 else {res.setHeader('Content-Type','application/json');res.end(JSON.stringify({status:'Home Wi-Fi connected',ip:'192.168.8.108',ap:'Cubean-1234',version:'0.5.1',files:[],sd:true}))}
});
(async()=>{
 await new Promise(r=>server.listen(0,'127.0.0.1',r));
 const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH||undefined,headless:true,args:['--no-sandbox','--disable-dev-shm-usage']});
 const context=await browser.newContext({viewport:{width:1440,height:1100},deviceScaleFactor:1});
 let model={data:{BT:55.2,ET:-1,RoR:-2.1,Heat:0,Fan:0,Drum:0,Cool:0},sharedControl:true,canControl:true,controlRevision:1,layoutIdle:true,fresh:true,controller:true,canClaim:true,canTakeover:true,controlEpoch:1,takeoverBlock:"",running:false,fault:false,updating:false,otaAllowed:false,fahrenheit:false,showRor:true,sd:true,theme:3,step:5,elapsed:600,session:1,mode:3,owner:'Standalone Web',notice:'Ready — outputs off',events:[0,240,510,570,-1,600]};
 const rows=Array.from({length:601},(_,sec)=>[sec,sec<60?190-1.6*sec:94+121*(1-Math.exp(-(sec-60)/240)),sec<60?-96:121/240*60*Math.exp(-(sec-60)/240),55,70]);
 let messages=[],sockets=[],errors=[];
 await context.routeWebSocket('**/ws',ws=>{sockets.push(ws);ws.onMessage(raw=>{const q=JSON.parse(raw);messages.push(q);if(q.command==='getData'){const offset=q.session===model.session?q.since:0;ws.send(JSON.stringify({...model,id:q.id,offset,samples:rows.slice(offset)}));}else ws.send('{"ok":true}');});});
 const page=await context.newPage();page.on('pageerror',e=>errors.push(String(e)));
 const base=`http://127.0.0.1:${server.address().port}`;
 const cdp=await context.newCDPSession(page);
 // Direct capture keeps the viewport stable. Some headless Chromium/Playwright
 // fullPage combinations transiently resize to 1x1, correctly cancelling an edit.
 async function screenshot(name){
  await page.evaluate(()=>window.scrollTo(0,0));
  await page.evaluate(()=>new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve))));
  const clip=await page.evaluate(()=>({x:0,y:0,width:innerWidth,height:document.documentElement.scrollHeight,scale:1}));
  const {data}=await cdp.send('Page.captureScreenshot',{format:'png',captureBeyondViewport:true,fromSurface:true,clip});
  fs.writeFileSync(path.join(out,name),Buffer.from(data,'base64'));
 }

 const push=()=>sockets.at(-1).send(JSON.stringify({...model,offset:0,samples:rows}));
 const zone=id=>page.locator(`[data-module="${id}"]`).evaluate(e=>e.closest('[data-zone]').dataset.zone);
 const layout=()=>page.evaluate(()=>Object.fromEntries([...document.querySelectorAll('[data-zone]')].map(e=>[e.dataset.zone,[...e.querySelector('.zone-contents').children].map(c=>c.dataset.module)])));
 const storage=()=>page.evaluate(()=>JSON.parse(localStorage.getItem('cubean.layout.v1')));
 const nonPoll=()=>messages.filter(m=>m.command!=='getData');
 const editable=()=>page.locator('#layoutActions').waitFor({state:'visible'});
 const begin=async()=>{await page.locator('#customizeLayout').click();await editable()};
 const choose=async(id,target)=>{await page.locator(`[data-module="${id}"] .move-select`).selectOption(target);assert.strictEqual(await zone(id),target)};
 async function stopInViewport(){const r=await page.locator('#stop').boundingBox();assert(r&&r.y>=0&&r.y+r.height<=page.viewportSize().height);assert.strictEqual(await page.locator('[data-module] #stop').count(),0)}
 await page.goto(base);await page.waitForFunction(()=>document.querySelector('#customizeLayout').disabled===false);
 assert.strictEqual(await zone('graph'),'right');assert.strictEqual(await zone('heatfan'),'left');assert.strictEqual(await zone('metrics'),'right');
 await screenshot('layout-default-cat.png');
 const defaultDesktop=await layout();await begin();
 assert(await page.locator('[data-adjust="heat:1"]').isDisabled());assert(await page.locator('[data-mark="CHARGE"]').isDisabled());assert(await page.locator('#stop').isEnabled());
 assert.strictEqual(await page.locator('[data-module="milestones"] .move-select option').count(),2);
 await page.locator('[data-module="drumcool"] [data-order="up"]').click();assert.deepStrictEqual((await layout()).left,['drumcool','heatfan']);
 await page.locator('[data-module="drumcool"] [data-order="down"]').click();assert.deepStrictEqual((await layout()).left,['heatfan','drumcool']);
 // Actual pointer drag: graph to the left side, with the graph automatically receiving the wider column.
 const handle=page.locator('[data-module="graph"] .drag-handle');await handle.scrollIntoViewIfNeeded();let h=await handle.boundingBox();
 const left=await page.locator('[data-zone="left"] .zone-title').boundingBox();
 await page.mouse.move(h.x+h.width/2,h.y+h.height/2);await page.mouse.down();await page.mouse.move(left.x+40,left.y+15,{steps:20});assert(await page.locator('.layout-ghost').isVisible());await page.mouse.up();
 assert.strictEqual(await zone('graph'),'left');assert.strictEqual(await page.locator('.layout-ghost').count(),0);
 await choose('heatfan','right');await choose('drumcool','right');await choose('metrics','top');
 await page.locator('#saveLayout').click();assert((await storage()).desktop.top.includes('metrics'));assert.strictEqual(nonPoll().length,0);
 await page.reload();await page.waitForFunction(()=>!document.querySelector('#customizeLayout').disabled);
 assert.strictEqual(await zone('graph'),'left');assert.strictEqual(await zone('heatfan'),'right');assert.strictEqual(await zone('metrics'),'top');
 await page.waitForTimeout(100);let widths=await page.evaluate(()=>({canvas:document.querySelector('#graph').width,rect:document.querySelector('#graph').getBoundingClientRect().width,ratio:devicePixelRatio,left:document.querySelector('[data-zone="left"]').getBoundingClientRect().width,right:document.querySelector('[data-zone="right"]').getBoundingClientRect().width}));
 assert(widths.left>widths.right);assert(Math.abs(widths.canvas-widths.rect*widths.ratio)<2);
 const savedDesktop=await layout();await begin();await choose('graph','bottom');await page.locator('#cancelLayout').click();assert.deepStrictEqual(await layout(),savedDesktop);
 await begin();await page.locator('#resetLayout').click();assert.deepStrictEqual(await layout(),defaultDesktop);await page.locator('#cancelLayout').click();assert.deepStrictEqual(await layout(),savedDesktop);
 // Keyboard selection plus a highlighted destination supports users who do not drag.
 await begin();await page.locator('[data-module="metrics"] .drag-handle').focus();await page.keyboard.press('Enter');await page.locator('[data-zone="bottom"] .zone-target').focus();await page.keyboard.press('Enter');assert.strictEqual(await zone('metrics'),'bottom');assert.strictEqual(nonPoll().length,0);
 await page.locator('#cancelLayout').click();
 // Invalid drop outside the board leaves the layout untouched.
 await begin();await handle.scrollIntoViewIfNeeded();h=await handle.boundingBox();await page.mouse.move(h.x+15,h.y+15);await page.mouse.down();await page.mouse.move(6,10,{steps:12});await page.mouse.up();assert.deepStrictEqual(await layout(),savedDesktop);await page.locator('#cancelLayout').click();
 // Save default, then screenshot the editor in each theme. No command is emitted by the editor.
 await begin();await page.locator('#resetLayout').click();await page.locator('#saveLayout').click();await begin();
 for(let t=0;t<4;t++){model.theme=t;push();await page.waitForTimeout(100);await page.evaluate(()=>window.scrollTo(0,0));assert(await page.locator('#layoutActions').isVisible());await screenshot(`layout-editor-theme-${t}.png`);assert(await page.locator('#layoutActions').isVisible());assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth))}
 assert.strictEqual(nonPoll().length,0);
 // Emergency cooling stays fixed and works during customization.
 await page.evaluate(()=>window.scrollTo(0,document.body.scrollHeight));await stopInViewport();await page.locator('#stop').click();assert.strictEqual(nonPoll().at(-1).command,'stop');
 model.layoutIdle=false;model.data.Cool=100;push();await page.locator('#layoutActions').waitFor({state:'hidden'});assert(await page.locator('#customizeLayout').isDisabled());assert.deepStrictEqual(await layout(),defaultDesktop);
 model.layoutIdle=true;model.data.Cool=0;push();await page.waitForFunction(()=>!document.querySelector('#customizeLayout').disabled);
 // Activity from a different controller cancels unsaved changes.
 await begin();await choose('graph','top');model.running=true;model.layoutIdle=false;push();await page.locator('#layoutActions').waitFor({state:'hidden'});assert.strictEqual(await zone('graph'),'right');
 model.running=false;model.layoutIdle=true;push();await page.waitForFunction(()=>!document.querySelector('#customizeLayout').disabled);
 await begin();await choose('metrics','bottom');sockets.at(-1).close();await page.locator('#layoutActions').waitFor({state:'hidden'});assert.strictEqual(await zone('metrics'),'right');assert(await page.locator('#stop').isDisabled());
 await page.waitForFunction(()=>!document.querySelector('#customizeLayout').disabled,{},{timeout:10000});
 // Mobile profile starts independently, saves independently, and never overflows the screen.
 await page.setViewportSize({width:390,height:844});await page.waitForFunction(()=>document.querySelector('#layoutBoard').dataset.profile==='mobile');assert.strictEqual(await zone('metrics'),'top');assert.strictEqual(await zone('graph'),'left');
 await begin();await choose('drumcool','top');await page.locator('#saveLayout').click();const both=await storage();assert.deepStrictEqual(both.desktop,defaultDesktop);assert(both.mobile.top.includes('drumcool'));
 await page.reload();await page.waitForFunction(()=>!document.querySelector('#customizeLayout').disabled);assert.strictEqual(await zone('drumcool'),'top');
 await page.evaluate(()=>window.scrollTo(0,document.body.scrollHeight));await stopInViewport();assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
 await begin();await page.evaluate(()=>window.scrollTo(0,0));await screenshot('layout-mobile-editor.png');assert(await page.locator('#layoutActions').isVisible());

 // Real touch input drags the temperature section after the other top-area card.
 await page.evaluate(()=>window.scrollTo(0,document.querySelector('[data-zone="top"]').getBoundingClientRect().top+scrollY-95));
 await cdp.send('Emulation.setTouchEmulationEnabled',{enabled:true,maxTouchPoints:1});
 const th=await page.locator('[data-module="metrics"] .drag-handle').boundingBox(),tt=await page.locator('[data-zone="top"] .zone-target').boundingBox();
 assert(th.y>=95&&tt.y+tt.height<page.viewportSize().height);
 const tx=th.x+th.width/2,ty=th.y+th.height/2,dx=tt.x+tt.width/2,dy=tt.y+tt.height/2;
 await cdp.send('Input.dispatchTouchEvent',{type:'touchStart',touchPoints:[{x:tx,y:ty,id:1}]});
 for(let step=1;step<=12;step++)await cdp.send('Input.dispatchTouchEvent',{type:'touchMove',touchPoints:[{x:tx+(dx-tx)*step/12,y:ty+(dy-ty)*step/12,id:1}]});
 assert(await page.locator('.layout-ghost').isVisible());await cdp.send('Input.dispatchTouchEvent',{type:'touchEnd',touchPoints:[]});
 assert.deepStrictEqual((await layout()).top,['drumcool','metrics']);
 await cdp.send('Emulation.setTouchEmulationEnabled',{enabled:false});
 // Resizing across profiles cancels an unsaved draft without overwriting either profile.
 await choose('graph','bottom');await page.setViewportSize({width:1440,height:1100});await page.waitForFunction(()=>document.querySelector('#layoutBoard').dataset.profile==='desktop');await page.locator('#layoutActions').waitFor({state:'hidden'});assert.deepStrictEqual(await layout(),defaultDesktop);assert.deepStrictEqual((await storage()).mobile,both.mobile);
 // Leaving Roast cancels editing. Unsaved changes never leak into the saved profile.
 await begin();await choose('graph','top');await page.getByRole('tab',{name:'Network',exact:true}).click();await page.getByRole('tab',{name:'Roast',exact:true}).click();assert.deepStrictEqual(await layout(),defaultDesktop);
 // Corrupt/incompatible stored layouts fall back safely and cannot remove a required section.
 await page.evaluate(()=>localStorage.setItem('cubean.layout.v1',JSON.stringify({version:1,desktop:{top:['graph','graph'],left:['milestones'],right:[],bottom:[]}})));await page.reload();await page.waitForFunction(()=>!document.querySelector('#customizeLayout').disabled);assert.deepStrictEqual(await layout(),defaultDesktop);assert.strictEqual(await page.locator('[data-module]').count(),5);
 // Storage failure is reported; Save must not pretend persistence succeeded.
 await begin();await choose('metrics','top');await page.evaluate(()=>{window.originalSet=Storage.prototype.setItem;Storage.prototype.setItem=function(){throw Error('blocked')}});await page.locator('#saveLayout').click();assert(await page.locator('#layoutActions').isVisible());assert((await page.locator('#layoutStatus').textContent()).includes('not saved'));await page.evaluate(()=>Storage.prototype.setItem=window.originalSet);await page.locator('#cancelLayout').click();
 assert.deepStrictEqual(errors,[]);
 await browser.close();server.close();console.log('PASS: real mouse/touch drag/drop, within-area reorder, compatible zones, graph resizing, keyboard move, save/reload, cancel/reset, four themes, mobile profile, fixed emergency stop, activity/disconnect cancellation, corrupt/blocked storage, no layout control commands');
})().catch(e=>{console.error(e);server.close();process.exit(1)});
