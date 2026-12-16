// Shipped UI with slow/stalled/closed WebSocket simulation. No ESP radio is emulated.
const {chromium}=require('playwright');
const http=require('http'),fs=require('fs'),path=require('path'),assert=require('assert');
const root=path.resolve(__dirname,'..'),html=fs.readFileSync(path.join(root,'main/web/index.html'));
const server=http.createServer((req,res)=>{if(req.url==='/layout.js'){res.setHeader('Content-Type','application/javascript');res.end(fs.readFileSync(path.join(root,'main/web/layout.js')))}else if(req.url==='/api/network'){res.setHeader('Content-Type','application/json');res.end('{"version":"0.5.1"}')}else{res.setHeader('Content-Type','text/html');res.end(html)}});
(async()=>{
 await new Promise(r=>server.listen(0,'127.0.0.1',r));
 const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH,headless:true,args:['--no-sandbox','--disable-dev-shm-usage']});
 const page=await browser.newPage({viewport:{width:1440,height:1100}}),errors=[];page.on('pageerror',e=>errors.push(String(e)));
 await page.addInitScript(()=>{window.canvasWrites=0;for(const key of ['width','height']){const d=Object.getOwnPropertyDescriptor(HTMLCanvasElement.prototype,key);Object.defineProperty(HTMLCanvasElement.prototype,key,{...d,set(v){window.canvasWrites++;d.set.call(this,v)}})}});
 const model={data:{BT:184.5,ET:-1,RoR:7,Heat:55,Fan:70,Drum:100,Cool:0},sharedControl:true,canControl:true,controlEpoch:1,controlRevision:1,fresh:true,layoutIdle:false,running:true,fault:false,updating:false,otaAllowed:false,theme:3,step:5,elapsed:3600,session:5,mode:0,owner:'Standalone',notice:'Recording',events:[0,240,510,-1,-1,-1]};
 const rows=Array.from({length:3601},(_,i)=>[i,100+i/30,7,55,70]);
 let delay=15,stall=false,connections=[],maxPending=0,messages=[],chunkCounts=[];
 await page.routeWebSocket('**/ws',ws=>{
  const connection={ws,open:true,pending:0};connections.push(connection);
  ws.onClose(()=>{connection.open=false});
  ws.onMessage(raw=>{
   const q=JSON.parse(raw);messages.push(q);
   if(q.command!=='getData'){ws.send(JSON.stringify({id:q.id,ok:true}));return}
   connection.pending++;maxPending=Math.max(maxPending,connection.pending);
   if(stall)return;
   setTimeout(()=>{if(!connection.open)return;connection.pending--;const offset=q.session===model.session?q.since:0,chunk=rows.slice(offset,offset+240);chunkCounts.push(chunk.length);ws.send(JSON.stringify({...model,id:q.id,offset,samples:chunk,more:offset+chunk.length<rows.length}));},delay);
  });
 });
 await page.goto(`http://127.0.0.1:${server.address().port}`);
 await page.waitForFunction(()=>document.querySelector('#graphHint').textContent.includes('3601 samples'));
 assert(chunkCounts.length>=16&&Math.max(...chunkCounts)<=240);assert.strictEqual(maxPending,1);
 const draws=await page.evaluate(()=>{const start=canvasWrites,t=[];for(let i=0;i<50;i++){const a=performance.now();draw();t.push(performance.now()-a)}return {canvasAllocations:canvasWrites-start,meanMs:t.reduce((a,b)=>a+b)/t.length,maxMs:Math.max(...t)}});
 assert.strictEqual(draws.canvasAllocations,0);
 await page.getByRole('tab',{name:'Network',exact:true}).click();assert.strictEqual(await page.evaluate(()=>{const start=canvasWrites;draw();return canvasWrites-start}),0);
 await page.getByRole('tab',{name:'Roast',exact:true}).click();
 // Response latency exceeds polling period: keep one request in flight, no backlog.
 delay=1600;await page.waitForTimeout(5500);assert.strictEqual(maxPending,1);assert(await page.locator('#heatSlider').isEnabled());
 // A silent socket disables stale controls, then the watchdog opens a new connection.
 stall=true;const before=connections.length;await page.waitForFunction(()=>document.querySelector('#heatSlider').disabled,{},{timeout:7000});
 const deadline=Date.now()+14000;while(connections.length===before&&Date.now()<deadline)await page.waitForTimeout(200);assert(connections.length>before);
 stall=false;delay=15;connections.at(-1).ws.close();
 await page.waitForFunction(()=>!document.querySelector('#heatSlider').disabled,{},{timeout:12000});
 // Repeated close/reconnect does not replay commands or reset the retained roast.
 for(let i=0;i<3;i++){connections.at(-1).ws.close();await page.waitForFunction(()=>document.querySelector('#heatSlider').disabled);await page.waitForFunction(()=>!document.querySelector('#heatSlider').disabled,{},{timeout:12000})}
 assert.strictEqual(messages.filter(q=>q.command!=='getData').length,0);assert.strictEqual(await page.locator('#clock').textContent(),'60:00');assert.strictEqual(await page.locator('#heat').textContent(),'55%');assert.strictEqual(await page.locator('#fan').textContent(),'70%');
 assert.deepStrictEqual(errors,[]);
 console.log('PASS: complete 3601-sample graph in bounded 240-sample chunks, one in-flight poll under 1.6s latency, stale controls disabled, silent-socket watchdog and repeated reconnects, no command replay, record retained, unchanged graph dimensions reuse canvas');
 console.log(JSON.stringify({htmlBytes:html.length,graph3601Samples:draws,connections:connections.length,maxPending},null,2));
 await browser.close();server.close();
})().catch(e=>{console.error(e);server.close();process.exit(1)});
