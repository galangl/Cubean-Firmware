const vm = require('node:vm'), assert = require('node:assert/strict');
const src = require('fs').readFileSync('main/network.cpp','utf8');
const script = src.split('R"CAST(')[1].split('<script>')[1].split('</script>')[0];
let frame=new Uint8Array(288000), rendered=0, next, timer, now=1, stale=false;
frame.set([1,2,3]);frame.set([7,8,9],287997);
const ctx={createImageData:(w,h)=>({data:new Uint8ClampedArray(w*h*4)}),
 putImageData(image){assert.deepEqual([...image.data.slice(0,4)],[3,2,1,255]);
 assert.deepEqual([...image.data.slice(-4)],[9,8,7,255]);rendered++;},
 fillRect(){},fillText(){stale=true;}};
const page={document:{querySelector:()=>({getContext:()=>ctx})},
 performance:{now:()=>now},AbortSignal,
 fetch:async url=>({ok:url==='/cast/frame',arrayBuffer:async()=>frame.buffer}),
 setTimeout(fn,delay){assert.equal(delay,500);next=fn;},setInterval(fn){timer=fn;}};
(async()=>{
 await vm.runInNewContext(script,page);
 assert.equal(rendered,1);
 frame=new Uint8Array(17); await next(); assert.equal(rendered,1);
 now+=4100; timer(); assert(stale);
 frame=new Uint8Array(288000);frame.set([1,2,3]);frame.set([7,8,9],287997);
 await next();assert.equal(rendered,2);
})().catch(e=>{console.error(e); process.exit(1);});
