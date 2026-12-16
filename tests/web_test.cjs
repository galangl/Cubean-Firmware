// UI integration tests against a simulated device; not a radio/hardware test.
const {chromium}=require('playwright');
const http=require('http'),fs=require('fs'),path=require('path'),assert=require('assert');
const root=path.resolve(__dirname,'..'),out=path.join(root,'docs/v052');fs.mkdirSync(out,{recursive:true});
const html=fs.readFileSync(path.join(root,'main/web/index.html'));
let wifiRequest=null,uploads=0;
const server=http.createServer((req,res)=>{
 if(req.url==='/'){res.setHeader('Content-Type','text/html');res.setHeader('Content-Security-Policy',"default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'unsafe-inline'; connect-src 'self' ws:; img-src 'self' data:; frame-ancestors 'none'");res.end(html);return;}
 if(req.url==='/layout.js'){res.setHeader('Content-Type','application/javascript');res.end(fs.readFileSync(path.join(root,'main/web/layout.js')));return;}
 res.setHeader('Content-Type','application/json');
 assert.strictEqual(req.headers["x-cubean-key"],undefined);
 if(req.url==='/api/network'&&req.method==='GET')res.end(JSON.stringify({status:'Home Wi-Fi connected',ip:'192.168.1.42',ap:'Cubean-1234',version:'0.5.2',resetReason:'Task watchdog',uptimeSeconds:125}));
 else if(req.url==='/api/network'){let body='';req.on('data',d=>body+=d);req.on('end',()=>{wifiRequest=JSON.parse(body);res.end('{"ok":true}')});}
 else if(req.url==='/api/history')res.end(JSON.stringify({sd:true,files:['roast_12345678.json']}));
 else if(req.url.startsWith('/api/download'))res.end(JSON.stringify({cubean_rows:[[0,190,0],[60,110,4],[120,140,12]]}));
 else if(req.url==='/api/diagnostics'){res.setHeader('Content-Disposition','attachment; filename=Cubean_restart_report.json');res.end(JSON.stringify({schema:1,resetReason:'Task watchdog',previousBoot:{actions:[{action:'COOL;0',stage:'applied'}]}}));}
 else if(req.url==='/api/update'){uploads++;req.resume();req.on('end',()=>res.end('{"ok":true}'));}
 else {res.statusCode=404;res.end('{}')}
});
(async()=>{await new Promise(r=>server.listen(0,'127.0.0.1',r));const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH||undefined,headless:true,args:['--no-sandbox','--disable-dev-shm-usage']});
 const page=await browser.newPage({viewport:{width:1440,height:1080},deviceScaleFactor:1});
 const cdp=await page.context().newCDPSession(page);
 async function screenshot(name){
  await page.evaluate(()=>window.scrollTo(0,0));
  await page.evaluate(()=>new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve))));
  const clip=await page.evaluate(()=>({x:0,y:0,width:innerWidth,height:document.documentElement.scrollHeight,scale:1}));
  const {data}=await cdp.send('Page.captureScreenshot',{format:'png',captureBeyondViewport:true,fromSurface:true,clip});
  fs.writeFileSync(path.join(out,name),Buffer.from(data,'base64'));
 }
 const errors=[];page.on('pageerror',e=>errors.push(String(e)));
 let model={data:{BT:204.6,ET:-1,RoR:6.2,Heat:55,Fan:70,Drum:100,Cool:0},sharedControl:true,canControl:true,controlRevision:1,layoutIdle:false,fresh:true,controller:false,canClaim:true,canTakeover:true,controlEpoch:1,takeoverBlock:"",running:true,fault:false,updating:false,otaAllowed:false,fahrenheit:false,showRor:true,sd:true,theme:3,step:5,elapsed:600,session:1,mode:0,owner:'Standalone',notice:'Recording roast — first crack marked',events:[0,240,510,-1,-1,-1]};
 let rows=Array.from({length:601},(_,sec)=>[sec,sec<60?190-1.6*sec:94+121*(1-Math.exp(-(sec-60)/240)),sec<60?-96:121/240*60*Math.exp(-(sec-60)/240),55,70]);
 let sockets=[],commands=[];
 await page.routeWebSocket('**/ws',ws=>{sockets.push(ws);ws.onMessage(raw=>{const q=JSON.parse(raw);commands.push(q);if(q.command==='getData'){let offset=q.session===model.session?q.since:0;ws.send(JSON.stringify({...model,id:q.id,offset,samples:rows.slice(offset)}));}else if(q.command==='takeover'){model.controller=true;model.controlEpoch++;ws.send(JSON.stringify({id:q.id,ok:true}));}else if(q.command==='returnLocal'){model.controller=false;model.canClaim=false;model.mode=0;model.owner='Standalone';ws.send(JSON.stringify({id:q.id,ok:true}));}else {ws.send(JSON.stringify({id:q.id,ok:true}));}})});
 const push=()=>sockets.at(-1).send(JSON.stringify({...model,offset:0,samples:rows}));
 await page.goto(`http://127.0.0.1:${server.address().port}`);await page.locator('#connection').filter({hasText:'Connected'}).waitFor();assert.strictEqual(await page.locator('#pairform').count(),0);
 assert.strictEqual(await page.locator('#claim,#release').count(),0);assert(await page.locator('#stop').isEnabled());await screenshot('web-shared-controls.png');
 await page.getByRole('button',{name:'Increase heat',exact:true}).click();assert(commands.some(x=>x.command==='setHeat'&&x.value===60));
 await page.getByRole('button',{name:'Decrease fan',exact:true}).click();assert(commands.some(x=>x.command==='setFan'&&x.value===65));
 await page.locator('[data-mark="FCe"]').click();assert(commands.some(x=>x.command==='mark'&&x.event==='FCe'));
 await page.locator('#stop').click();assert(commands.some(x=>x.command==='stop'));
 for(let theme=0;theme<4;theme++){model.theme=theme;push();await page.waitForTimeout(150);await screenshot(`web-theme-${theme}.png`);assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));}
 await page.getByRole('tab',{name:'History',exact:true}).click();await page.getByRole('button',{name:'Overlay',exact:true}).click();await page.locator('#refLabel').waitFor({state:'visible'});assert(await page.locator('#refLabel').isVisible());
 await page.getByRole('tab',{name:'History',exact:true}).click();await screenshot('web-history.png');
 await page.getByRole('tab',{name:'Network',exact:true}).click();await page.locator('#artisanAddress').waitFor();await page.waitForTimeout(100);assert((await page.locator('#artisanAddress').inputValue()).includes('/artisan'));
 await page.locator('#ssid').fill('Home Wi-Fi');await page.locator('#wifiPassword').fill('test-password');await page.getByRole('button',{name:'Join network'}).click();await page.waitForTimeout(100);assert.deepStrictEqual(wifiRequest,{ssid:'Home Wi-Fi',password:'test-password'});assert.strictEqual(await page.locator('#wifiPassword').inputValue(),'');await screenshot('web-network.png');
 await page.getByRole('tab',{name:'Update',exact:true}).click();await page.locator('#restartInfo').filter({hasText:'Task watchdog'}).waitFor();const nextDownload=page.waitForEvent('download');await page.locator('#downloadRestart').click();const download=await nextDownload;assert.strictEqual(download.suggestedFilename(),'Cubean_restart_report.json');const report=JSON.parse(fs.readFileSync(await download.path(),'utf8'));assert.strictEqual(report.previousBoot.actions[0].action,'COOL;0');assert.strictEqual(uploads,0);await page.locator('#firmware').setInputFiles({name:'Cubean_Touch_S31_v0.5.2_ota.bin',mimeType:'application/octet-stream',buffer:Buffer.alloc(2048)});assert(await page.locator('#upload').isDisabled());
 model.otaAllowed=true;model.controller=false;model.canClaim=false;model.running=false;model.owner='Standalone';model.mode=0;push();await page.waitForTimeout(100);assert(await page.locator('#upload').isEnabled());await screenshot('web-update.png');
 await page.locator('#firmware').setInputFiles({name:'wrong_full.bin',mimeType:'application/octet-stream',buffer:Buffer.alloc(2048)});await page.locator('#upload').click();assert.strictEqual(uploads,0);assert(await page.locator('#toast').isVisible());
 await page.getByRole('tab',{name:'Roast',exact:true}).click();await page.evaluate(()=>document.querySelector('#toast').hidden=true);model.controller=true;model.running=true;model.owner='Standalone';model.mode=0;model.otaAllowed=false;push();await page.waitForTimeout(100);await page.setViewportSize({width:390,height:844});await page.waitForTimeout(100);assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));await screenshot('web-mobile.png');
 sockets.at(-1).close();await page.waitForTimeout(650);assert(await page.locator('#stop').isDisabled());assert(await page.locator('[data-mark="CHARGE"]').isDisabled());
 assert.deepStrictEqual(errors,[]);await browser.close();server.close();console.log('PASS: four themes, responsive graph, controls, milestone dispatch, history overlay, network form, restart reason and JSON download, OTA gating, wrong-file rejection, disconnect disables controls; no browser errors');
})().catch(e=>{console.error(e);server.close();process.exit(1)});
