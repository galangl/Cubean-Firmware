"""Demand-driven, loopback-only OBS mirror. One upstream viewer per desktop."""
import http.client
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

from .core import private_host

SIZE = 400*240*3
PAGE = b"""<!doctype html><meta charset=utf-8><style>
body{margin:0;background:#10151c;color:white;overflow:hidden;font:16px system-ui}
canvas{display:block;width:100vw;height:100vh;object-fit:contain}
span{position:fixed;right:2%;bottom:3%;padding:4px 9px;background:#211b16ed;color:#ffba76}
</style><canvas width=800 height=480></canvas><span>Connecting</span><script>
const canvas=document.querySelector('canvas'),ctx=canvas.getContext('2d');let im=ctx.createImageData(800,480);
const label=document.querySelector('span');
let last=null, seq='';
function age(){
 if(last===null)return;
 const seconds=Math.floor((performance.now()-last)/1000);
 label.hidden=seconds<4;
 if(!label.hidden) label.textContent='Delayed '+seconds+'s';
}
setInterval(age,500);
async function poll(){
 const abort=new AbortController(), timer=setTimeout(()=>abort.abort(),2500);
 try{
 const r=await fetch('frame',{cache:'no-store',signal:abort.signal});
 if(r.status===200 && seq!==r.headers.get('X-Frame')){
 const b=new Uint8Array(await r.arrayBuffer());
 if(b.length===1152000 || b.length===288000){
 if(im.data.length!==b.length/3*4){
 canvas.width=b.length===1152000?800:400;canvas.height=canvas.width*3/5;
 im=ctx.createImageData(canvas.width,canvas.height);
 }
 for(let i=0,j=0;i<b.length;i+=3,j+=4){
 im.data[j]=b[i+2];im.data[j+1]=b[i+1];im.data[j+2]=b[i];im.data[j+3]=255;
 }
 ctx.putImageData(im,0,0);seq=r.headers.get('X-Frame');
 last=performance.now()-Number(r.headers.get('X-Age'));age();
 }
 }else if(last===null) label.textContent=r.headers.get('X-State')||'Connecting';
 }catch(e){if(last===null) label.textContent='Open OBS in Cubean Connect';}
 finally{clearTimeout(timer);setTimeout(poll,500);}
}poll();
</script>"""


def read_frame(host):
    conn = http.client.HTTPConnection(host, timeout=5)
    try:
        conn.request('GET','/cast/frame',headers={'Connection':'close'})
        r = conn.getresponse()
        if r.status != 200:
            return None, {429:'Another viewer active',503:'Display busy',404:'Check OBS firmware'}.get(r.status,'HTTP '+str(r.status))
        data = r.read(SIZE+1)
        return (data,'Live') if len(data)==SIZE else (None,'Incomplete frame')
    finally:
        conn.close()


NATIVE = 800*480*3


def decode(data, encoding, flip):
    if encoding=='bgr' and len(data)==NATIVE:
        pixels=data
    elif encoding=='rle1':
        pixels=bytearray()
        i=0
        while i<len(data):
            tag=data[i]
            i+=1
            count=(tag&127)+1
            n=3 if tag&128 else count*3
            if i+n>len(data) or len(pixels)+count*3>NATIVE:
                raise ValueError('Malformed packet')
            pixels.extend(data[i:i+n]*(count if tag&128 else 1))
            i+=n
        if len(pixels)!=NATIVE:
            raise ValueError('Incomplete frame')
    else:
        raise ValueError('Unknown frame')
    if flip=='1':
        result=bytearray(NATIVE)
        for k in range(3):
            result[k::3]=pixels[k::3][::-1]
        return bytes(result)
    if flip!='0':
        raise ValueError('Invalid orientation')
    return bytes(pixels)


class NativeReader:
    def __init__(self):
        self.retry=0
        self.details='Waiting for OBS'
        self.previous=None

    def __call__(self,host):
        if time.monotonic()<self.retry:
            return read_frame(host)
        conn=http.client.HTTPConnection(host,timeout=4)
        try:
            conn.request('GET','/cast/native',headers={'Connection':'close'})
            r=conn.getresponse()
            if r.status==404:
                self.retry=time.monotonic()+30
                self.details='400 × 240 compatibility mode'
                return read_frame(host)
            if r.status!=200:
                return None,{429:'Another viewer active',503:'Display busy or low memory'}.get(r.status,'HTTP '+str(r.status))
            data=r.read(NATIVE+1)
            if len(data)>NATIVE:
                return None,'Oversize frame'
            frame=decode(data,r.getheader('X-Cubean-Encoding'),r.getheader('X-Cubean-Flip'))
            copy,encode,free,big=map(int,r.getheader('X-Cubean-Stats','0,0,0,0').split(','))
            now=time.monotonic()
            fps=1/max(.001,now-self.previous) if self.previous else 0
            self.previous=now
            self.details=(f'800 × 480   {fps:.1f} fps   {len(data)/1024:.0f} KiB/frame   '
                          f'{len(data)*8*fps/1e6:.2f} Mbps\n'
                          f'Copy {copy/1000:.1f} ms   Encode {encode/1000:.1f} ms   '
                          f'Free PSRAM {free/1048576:.1f} MiB   Largest {big/1048576:.1f} MiB')
            return frame,'Live'
        except ValueError:
            return None,'Invalid native frame'
        finally:
            conn.close()


class Relay:
    def __init__(self, host, port=8891, reader=None):
        self.host = private_host(host)
        self.reader = reader or NativeReader()
        self.lock = threading.Lock()
        self.frame = None
        self.stamp = self.until = 0
        self.state = 'Connecting'
        self.stop = threading.Event()
        relay = self

        class Handler(BaseHTTPRequestHandler):
            def log_message(self,*args):
                pass

            def do_GET(self):
                origin = 'http://'+self.headers.get('Host','')
                if (origin != relay.origin or self.headers.get('Origin', origin) != origin
                    or self.headers.get('Sec-Fetch-Site') == 'cross-site'):
                    self.send_error(403)
                    return
                if self.path == '/cast/':
                    data, mime = PAGE, 'text/html'
                    stamp, state = 0, 'Ready'
                elif self.path == '/cast/frame':
                    with relay.lock:
                        relay.until = time.monotonic()+1.5
                        data, stamp, state = relay.frame, relay.stamp, relay.state
                    mime = 'application/octet-stream'
                else:
                    self.send_error(404)
                    return
                self.send_response(200 if data else 204)
                self.send_header('Cache-Control','no-store')
                self.send_header('Cross-Origin-Resource-Policy','same-origin')
                self.send_header('X-Frame-Options','DENY')
                self.send_header('X-Frame',str(stamp))
                self.send_header('X-State',state)
                self.send_header('X-Age',str(int((time.monotonic()-stamp)*1000)))
                self.send_header('Content-Type',mime)
                if data:
                    self.send_header('Content-Length',str(len(data)))
                self.end_headers()
                if data:
                    self.wfile.write(data)

        self.http = ThreadingHTTPServer(('127.0.0.1',port),Handler)
        self.origin = 'http://127.0.0.1:'+str(self.http.server_port)
        self.url = self.origin+'/cast/'
        threading.Thread(target=self.http.serve_forever,args=(.1,),daemon=True).start()
        threading.Thread(target=self.capture,daemon=True).start()

    def capture(self):
        while not self.stop.is_set():
            start = time.monotonic()
            if start >= self.until:
                self.stop.wait(.15)
                continue
            try:
                data, state = self.reader(self.host)
            except (OSError,http.client.HTTPException):
                data, state = None, 'Screen unreachable'
            with self.lock:
                self.state = state
                if data and len(data) in (SIZE,NATIVE):
                    self.frame,self.stamp = data,start
            self.stop.wait(max(.15, start+(1.15 if not data else (.56 if len(data)==NATIVE else .8))-time.monotonic()))

    def close(self):
        self.stop.set()
        self.http.shutdown()
        self.http.server_close()
