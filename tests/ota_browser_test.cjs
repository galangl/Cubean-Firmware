const {chromium}=require('playwright');const http=require('http'),fs=require('fs'),path=require('path'),assert=require('assert');
const root=path.resolve(__dirname,'..'),image=fs.readFileSync(process.env.CUBEAN_OTA_IMAGE||'/tmp/cubean-build-v04/cubean_touch.bin');
const version=image.subarray(48,80).toString().split('\0')[0],sha=image.subarray(176,208).toString('hex');let uploaded=0,outcome='reject',runningVersion='0.4.1',runningSha='old';
const failure='writing image: ESP_ERR_FLASH_OP_FAIL (8192/2951952 bytes). Current firmware retained.';
const server=http.createServer((req,res)=>{
 if(req.url==='/'){res.setHeader('Content-Type','text/html');res.end(fs.readFileSync(path.join(root,'main/web/index.html')));return}
 if(req.url==='/layout.js'){res.setHeader('Content-Type','application/javascript');res.end(fs.readFileSync(path.join(root,'main/web/layout.js')));return}
 res.setHeader('Content-Type','application/json');
 if(req.url==='/api/network'){res.end(JSON.stringify({version:runningVersion,firmwareSha:runningSha,status:'Connected'}));return}
 if(req.url==='/api/update'){
  let chunks=[];req.on('data',d=>chunks.push(d));req.on('end',()=>{uploaded++;assert(Buffer.concat(chunks).equals(image));
   if(outcome==='reject'){res.statusCode=400;res.end(JSON.stringify({error:failure}))}
   else{res.end('{"ok":true}');setTimeout(()=>{runningVersion=version;runningSha=sha},2500)}
  });return;
 }
 res.end('{}');
});
(async()=>{
 await new Promise(r=>server.listen(0,'127.0.0.1',r));const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH,headless:true,args:['--no-sandbox','--disable-dev-shm-usage']});const page=await browser.newPage();const errors=[];page.on('pageerror',e=>errors.push(String(e)));
 await page.routeWebSocket('**/ws',ws=>{ws.onMessage(raw=>{const q=JSON.parse(raw);ws.send(JSON.stringify({id:q.id,data:{BT:25,ET:-1,RoR:0,Heat:0,Fan:0,Drum:0,Cool:0},sharedControl:true,canControl:true,controlEpoch:1,controlRevision:1,fresh:true,layoutIdle:true,running:false,fault:false,updating:false,otaAllowed:true,theme:3,step:5,elapsed:0,session:1,mode:0,owner:'Standalone',notice:'Ready',events:[-1,-1,-1,-1,-1,-1],offset:0,samples:[]}))})});
 await page.goto(`http://127.0.0.1:${server.address().port}`);await page.getByRole('tab',{name:'Update',exact:true}).click();
 await page.locator('#firmware').setInputFiles({name:'Cubean_Touch_S31_v0.5.2_ota.bin',mimeType:'application/octet-stream',buffer:image});await page.waitForFunction(()=>!document.querySelector('#upload').disabled);await page.locator('#upload').click();
 await page.waitForFunction(msg=>document.querySelector('#updateResult').textContent===msg,failure);await page.waitForTimeout(1800);assert.strictEqual(await page.locator('#updateResult').textContent(),failure);assert.strictEqual(uploaded,1);
 outcome='success';await page.locator('#firmware').setInputFiles({name:'Cubean_Touch_S31_v0.5.2_ota.bin',mimeType:'application/octet-stream',buffer:image});await page.waitForFunction(()=>!document.querySelector('#upload').disabled);await page.locator('#upload').click();
 await page.waitForFunction(()=>document.querySelector('#updateResult').textContent.includes('checking the installed'));
 await page.waitForTimeout(1000);assert(!(await page.locator('#updateResult').textContent()).includes('Update complete'));
 await page.waitForFunction(()=>document.querySelector('#updateResult').textContent.includes('Update complete'),{},{timeout:15000});assert.strictEqual(uploaded,2);assert((await page.locator('#updateResult').textContent()).includes(version));assert.strictEqual(runningSha,sha);
 assert.deepStrictEqual(errors,[]);await browser.close();server.close();console.log('PASS: actual built OTA image uploaded byte-for-byte; detailed rejection persists after reconnect; success waits for installed version AND image hash; no premature success or page errors (device simulated)');
})().catch(e=>{console.error(e);server.close();process.exit(1)});
