// Run probe_host_test.py first. Only local simulated state and the unmodified web assets.
const {chromium}=require('playwright')
const fs=require('fs'),path=require('path'),http=require('http'),assert=require('assert')
const pages=JSON.parse(fs.readFileSync(path.join(__dirname,'../build/host/probes.json')))
const expected=pages[0].header+'\n'+pages.map(p=>p.csv).join('')
const p0=pages[0], status={data:{BT:25.3679,ET:-1,RoR:null,Heat:0,Fan:0,Drum:0,Cool:0},
 controlEpoch:2,controlRevision:3,canControl:true,sharedControl:true,layoutIdle:true,fresh:true,
 running:false,otaAllowed:true,theme:3,bootId:p0.boot,mode:0,session:0,elapsed:0,events:[-1,-1,-1,-1,-1,-1],
 batch:{beans:'',weight:0},autoControl:{period:1000,kind:1},step:5,samples:[],offset:0,more:false}
let logs=[],mode='live',writes=[],errors=[]
const server=http.createServer((q,r)=>{
 const u=new URL(q.url,'http://localhost')
 if(q.method!=='GET')writes.push(q.method)
 if(u.pathname==='/api/probes'){
  logs.push(q.url);r.setHeader('Content-Type','application/json')
  if(mode==='offline'){r.statusCode=503;return r.end('{}')}
  if(mode==='reboot')return r.end(JSON.stringify({...p0,boot:'aabbccddeeff0000',run:0,active:false,status:'Ready',from:0,total:0,pairs:0,sum:0,csv:'',file:''}))
  const page=pages.find(p=>p.from===Number(u.searchParams.get('from')||0))
  if(!page){r.statusCode=400;return r.end('{}')}
  return r.end(JSON.stringify({...page,active:true,age:mode==='stale'?4001:10,storage:'Writing SD',status:'Recording'}))
 }
 const js=u.pathname==='/layout.js'
 r.setHeader('Content-Type',js?'application/javascript':'text/html')
 r.setHeader('Content-Security-Policy',"default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'unsafe-inline'; connect-src 'self' ws:; img-src 'self' data:; frame-ancestors 'none'")
 r.end(fs.readFileSync(path.join(__dirname,'../main/web',js?'layout.js':'index.html')))
})
;(async()=>{
 await new Promise(done=>server.listen(0,'127.0.0.1',done))
 const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH,args:['--no-sandbox']})
 try{
  const page=await browser.newPage({viewport:{width:1230,height:1120}})
  page.setDefaultTimeout(7000);page.on('pageerror',e=>errors.push(String(e)))
  await page.routeWebSocket('**/ws',ws=>ws.onMessage(d=>{
   let q=JSON.parse(d)
   if(q.command==='getData')ws.send(JSON.stringify({...status,id:q.id}))
   else if(q.op!=='get')writes.push(q)
  }))
  const wait=async(id,s)=>page.waitForFunction(([i,v])=>document.getElementById(i).innerText.includes(v),[id,s])
  async function save(id){
   const [d]=await Promise.all([page.waitForEvent('download'),page.locator('#'+id).click()])
   return fs.readFileSync(await d.path(),'utf8')
  }
  await page.goto('http://127.0.0.1:'+server.address().port)
  assert.equal(logs.length,0)
  await page.getByRole('tab',{name:'Probe log',exact:true}).click()
  await wait('pDelta','+0.51 °C')
  assert.equal(await page.innerText('#pBT'),'25.37 °C')
  assert.equal(await page.innerText('#pPT'),'24.85 °C')
  assert((await page.innerText('#pStats')).startsWith('65 valid pairs / 66 rows'))
  assert.equal(await save('pSave'),expected)
  const steady=(await save('pPoints')).trim().split('\n')
  assert(steady[1].startsWith('1,30,23.7050,23.7065,0.0015,3600.0000,low,low,'))
  await page.click('#pAll');assert.equal(await page.getAttribute('#pAll','aria-pressed'),'true')
  for(const w of [1230,375,320]){
   await page.setViewportSize({width:w,height:1120})
   await page.waitForTimeout(150)
   assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth))
   if(process.env.PROBE_SHOTS)await page.screenshot({path:path.join(process.env.PROBE_SHOTS,'web'+w+'.png'),fullPage:true})
  }
  mode='stale';await wait('pStatus','Waiting for a new sample')
  assert.equal(await page.innerText('#pDelta'),'—')
  mode='offline';await wait('pStatus','unreachable')
  assert.equal(await page.innerText('#pBT'),'—');assert.equal(await save('pSave'),expected)
  mode='reboot';await wait('pStatus','Start a log')
  assert(await page.isDisabled('#pSave'));assert.equal(await save('pPrevious'),expected)
  await page.getByRole('tab',{name:'Roast',exact:true}).click()
  const n=logs.length;await page.waitForTimeout(1200);assert.equal(n,logs.length)
  assert.deepEqual(writes,[]);assert.deepEqual(errors,[])
  console.log('PASS three-page CSV round trip, 30-pair averages, signed readings, zoom, widths 1230/375/320, stale readings, offline cache, reboot isolation, no hidden GETs or control writes')
 }finally{await browser.close();server.close()}
})().catch(e=>{console.error(e);process.exitCode=1;server.close()})
