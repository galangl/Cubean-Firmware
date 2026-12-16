from pathlib import Path
import http.server,json,subprocess,sys,tempfile,threading
root=Path(__file__).resolve().parents[1]
class Handler(http.server.BaseHTTPRequestHandler):
    idle=False;reject=False;uploads=0
    def log_message(self,*a):pass
    def do_GET(self):
        self.send_response(200);self.end_headers();self.wfile.write(json.dumps({'version':'0.3.1','otaAllowed':Handler.idle}).encode())
    def do_POST(self):
        Handler.uploads+=1
        data=self.rfile.read(int(self.headers['Content-Length']));assert data[0]==0xe9
        self.send_response(400 if Handler.reject else 200);self.end_headers();self.wfile.write(json.dumps({'error':'test rejection'} if Handler.reject else {'ok':True}).encode())
server=http.server.ThreadingHTTPServer(('127.0.0.1',0),Handler)
thread=threading.Thread(target=server.serve_forever,daemon=True);thread.start()
with tempfile.TemporaryDirectory() as temp:
    image=Path(temp)/'test_ota.bin';image.write_bytes(bytes([0xe9])+bytes(1023))
    cmd=[sys.executable,str(root/'tools/ota_update.py'),'http://127.0.0.1:'+str(server.server_port),str(image)]
    def run():return subprocess.run(cmd,capture_output=True,text=True)
    result=run();assert result.returncode!=0 and Handler.uploads==0
    Handler.idle=True;result=run();assert result.returncode==0 and Handler.uploads==1
    Handler.reject=True;result=run();assert result.returncode!=0 and 'rejected' in result.stderr and Handler.uploads==2
server.shutdown();server.server_close()
print('PASS: recovery updater refuses non-idle device, uploads when idle, reports server rejection')
