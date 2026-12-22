"""Run the shipped recording HTTP handlers with real SD files and HTTP/task shims.

Socket delivery and scheduling are simulated. WAV fixtures use Python's standard
wave writer, independently of the firmware implementation.
"""
from pathlib import Path
import json, os, subprocess, tempfile, wave

root=Path(__file__).resolve().parents[1]
shim=r'''
#include "core.hpp"
#include "probe_log.hpp"
namespace probe { State state; }
#include "roast_audio.hpp"
#include "recording_files.hpp"
#include "cJSON.h"
#include <cassert>
#include <atomic>
#include <map>
#include <fstream>
#include <iostream>
#include <iterator>
using namespace cubean;
using esp_err_t=int;
constexpr int ESP_OK=0,ESP_FAIL=-1,pdPASS=1,SHUT_RDWR=2;
Core core;
bool sdReady=true;
std::string sdMount;
std::atomic<bool> changingNetwork{false};
uint64_t clockMs=0;
int lockDepth=0;
struct Lock {Lock(){++lockDepth;}~Lock(){--lockDepth;}};
uint64_t app_now(){return clockMs;}
void vTaskDelay(int){assert(!lockDepth);++clockMs;}
void vTaskDelete(void*){}
struct Response {
 std::string query,status="200 OK",type,body;
 std::map<std::string,std::string> headers,incoming;
 bool origin=true,terminated=false,completed=false,closed=false;
 size_t stopAfter=SIZE_MAX,failAfter=SIZE_MAX;
};
struct httpd_req_t {Response* out;};
Response* active=nullptr;
int shutdown(int,int){assert(active);active->closed=true;return 0;}
int httpd_req_to_sockfd(httpd_req_t*){return 123;}
bool localRequestAllowed(httpd_req_t* r){return r->out->origin;}
int copystr(const std::string& s,char* out,size_t n){if(s.size()>=n)return ESP_FAIL;memcpy(out,s.c_str(),s.size()+1);return ESP_OK;}
size_t httpd_req_get_url_query_len(httpd_req_t* r){return r->out->query.size();}
int httpd_req_get_url_query_str(httpd_req_t* r,char* out,size_t n){return copystr(r->out->query,out,n);}
int httpd_query_key_value(const char* query,const char* key,char* out,size_t n){
 std::string q=query,prefix=std::string(key)+"=";if(q.rfind(prefix,0))return ESP_FAIL;
 return copystr(q.substr(prefix.size(),q.find('&')==q.npos?q.npos:q.find('&')-prefix.size()),out,n);
}
size_t httpd_req_get_hdr_value_len(httpd_req_t* r,const char* key){return r->out->incoming[key].size();}
int httpd_req_get_hdr_value_str(httpd_req_t* r,const char* key,char* out,size_t n){return copystr(r->out->incoming[key],out,n);}
int httpd_resp_set_type(httpd_req_t* r,const char* s){r->out->type=s;return ESP_OK;}
int httpd_resp_set_hdr(httpd_req_t* r,const char* key,const char* val){r->out->headers[key]=val;return ESP_OK;}
int httpd_resp_send_chunk(httpd_req_t* r,const char* data,size_t n){
 assert(!lockDepth);auto& out=*r->out;
 if(out.body.size()>=out.failAfter)return ESP_FAIL;
 if(!data){assert(!n);out.terminated=true;return ESP_OK;}
 out.body.append(data,n);if(out.body.size()>=out.stopAfter)core.running=true;
 return ESP_OK;
}
void boolean(cJSON* j,const char* key,bool value){cJSON_AddBoolToObject(j,key,value);}
void number(cJSON* j,const char* key,double value){if(std::isfinite(value))cJSON_AddNumberToObject(j,key,value);else cJSON_AddNullToObject(j,key);}
int json(httpd_req_t* r,cJSON* j){char* s=cJSON_PrintUnformatted(j);r->out->body=s;cJSON_free(s);cJSON_Delete(j);return ESP_OK;}
int error(httpd_req_t* r,const char* code,const char* text){r->out->status=code;auto* j=cJSON_CreateObject();cJSON_AddStringToObject(j,"error",text);return json(r,j);}
bool failBegin=false,failTask=false;
void(*queued)(void*)=nullptr;void* queuedArg=nullptr;
int httpd_req_async_handler_begin(httpd_req_t* r,httpd_req_t** out){if(failBegin)return ESP_FAIL;*out=new httpd_req_t(*r);return ESP_OK;}
int httpd_req_async_handler_complete(httpd_req_t* r){r->out->completed=true;delete r;return ESP_OK;}
int xTaskCreate(void(*fn)(void*),const char*,int stack,void* arg,int priority,void*){
 assert(stack==12288&&priority==2);if(failTask)return 0;assert(!queued);queued=fn;queuedArg=arg;return pdPASS;
}
'''
shim+=(root/'main/recordings_http.inc').read_text()
shim+=r'''
std::string bytes(const std::string& name){std::ifstream f(sdMount+"/"+name,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
void reset(){assert(!queued);core=Core{};sdReady=true;changingNetwork=false;clockMs=0;roast_audio::capture=roast_audio::State{};recordingTransfer=false;failBegin=failTask=false;}
void start(Response& r){httpd_req_t req{&r};assert(recordings(&req)==ESP_OK);}
void finish(Response& r){assert(queued);auto fn=queued;auto arg=queuedArg;queued=nullptr;queuedArg=nullptr;active=&r;fn(arg);assert(r.completed&&!recordingTransfer);active=nullptr;}
Response get(std::string query=""){Response r;r.query=query;start(r);if(queued&&static_cast<httpd_req_t*>(queuedArg)->out==&r)finish(r);return r;}
void rejected(std::string query,const char* status){auto r=get(query);assert(r.status==status&&!r.terminated&&!r.closed);}
int main(int argc,char** argv){
 assert(argc==2);sdMount=argv[1];reset();
 const std::string key="b59cafa9f0d7e48a_1.csv";
 const auto pn="probe_"+key,rn="range_"+key;
 auto history=get("archive=0");
 assert(history.body.find("b59cafa9f0d7e48a_1")!=std::string::npos);
 assert(history.body.find("b59cafa9f0d7e48a_2")!=std::string::npos);
 assert(history.body.find("unrelated")==std::string::npos);
 assert(get("csv="+pn).body==bytes(pn)&&get("csv="+rn).body==bytes(rn));
 auto z=get("bundle="+pn);assert(z.type=="application/zip"&&z.terminated);
 std::ofstream("result.zip",std::ios::binary)<<z.body;
 rejected("csv=../"+pn,"400 Bad Request");
 rejected("csv="+pn+"&foo","400 Bad Request");
 rejected("bundle="+rn,"400 Bad Request");
 rejected("bundle=probe_b59cafa9f0d7e48a_2.csv","404 Not Found");
 probe::state.active=true;rejected("archive=0","409 Conflict");probe::state.active=false;
 Response archCancel;archCancel.query="bundle="+pn;archCancel.stopAfter=4096;start(archCancel);finish(archCancel);
 assert(!archCancel.terminated&&archCancel.closed);reset();
 for(int i=3;i<=40;++i)std::ofstream(sdMount+"/probe_b59cafa9f0d7e48a_"+std::to_string(i)+".csv")<<"test";
 auto* page=cJSON_Parse(get("archive=0").body.c_str());
 assert(cJSON_GetArraySize(cJSON_GetObjectItem(page,"sessions"))==24);
 int cursor=cJSON_GetObjectItem(page,"next")->valueint;cJSON_Delete(page);
 page=cJSON_Parse(get("archive="+std::to_string(cursor)).body.c_str());
 assert(cJSON_GetArraySize(cJSON_GetObjectItem(page,"sessions"))==16);
 cJSON_Delete(page);
 const std::string wav="roast_aa00bb11.wav";
 strcpy(roast_audio::capture.name,wav.c_str());roast_audio::capture.phase=roast_audio::Phase::Saved;
 auto listing=get();assert(listing.status=="200 OK");
 cJSON* j=cJSON_Parse(listing.body.c_str());assert(j);
 auto* files=cJSON_GetObjectItem(j,"files");assert(cJSON_GetArraySize(files)==2);
 auto* first=cJSON_GetArrayItem(files,0);assert(std::string(cJSON_GetObjectItem(first,"name")->valuestring)==wav);
 assert(cJSON_IsTrue(cJSON_GetObjectItem(first,"complete")));
 assert(cJSON_GetObjectItem(first,"seconds")->valuedouble==2);
 auto* second=cJSON_GetArrayItem(files,1);assert(cJSON_IsFalse(cJSON_GetObjectItem(second,"complete")));
 cJSON_Delete(j);
 // Handler returns before any SD read or payload, and rejects a second reader.
 Response stream;stream.query="name="+wav;start(stream);assert(queued&&stream.body.empty()&&recordingTransfer);
 rejected("","429 Too Many Requests");finish(stream);
 assert(stream.body==bytes(wav)&&stream.terminated&&stream.type=="audio/wav");
 assert(stream.headers["Content-Disposition"]=="attachment; filename=\""+wav+"\"");
 assert(stream.headers["Cache-Control"]=="no-store"&&stream.headers["X-Content-Type-Options"]=="nosniff");
 for(const auto& name:{"roast_aa00bb11_fc.csv","roast_aa00bb11.json"}){
  auto r=get(std::string("name=")+name);assert(r.terminated&&r.body==bytes(name));
 }
 for(const auto& bad:{"name=../secret.wav","name=%2e%2e%2fsecret.wav","name=roast_aa00bb11.wav/other","name=roast_aa00bb11.wav&name=else","name=roast_aa00bb11.WAV","name=roast_aa00bb11.jsonl","name=fc_model.txt","name=roast_aa00bb1g.wav","foo=roast_aa00bb11.wav"})rejected(bad,"400 Bad Request");
 rejected("name=roast_00000000.wav","404 Not Found");
 rejected("name=roast_00000000.json","404 Not Found");
 for(int blocked=0;blocked<7;blocked++){
  reset();if(blocked==0)sdReady=false;if(blocked==1)core.running=true;if(blocked==2)core.heat=30;
  if(blocked==3)core.pid=true;
  if(blocked==4)core.maintenance=true;
  if(blocked==5)roast_audio::capture.phase=roast_audio::Phase::Recording;
  if(blocked==6)roast_audio::capture.phase=roast_audio::Phase::Closing;
  rejected("name="+wav,"409 Conflict");
 }
 reset();Response foreign;foreign.origin=false;start(foreign);assert(foreign.status=="403 Forbidden"&&!queued);
 foreign=Response{};foreign.incoming["Sec-Fetch-Site"]="cross-site";start(foreign);assert(foreign.status=="403 Forbidden"&&!queued);
 // Physical/UI CHARGE during streaming is respected without altering any output.
 reset();Response cancel;cancel.query="name="+wav;cancel.stopAfter=8192;start(cancel);finish(cancel);
 assert(cancel.closed&&!cancel.terminated&&cancel.body.size()==8192&&core.running&&core.heat==0);
 reset();Response failed;failed.query="name="+wav;failed.failAfter=4096;start(failed);finish(failed);assert(failed.closed&&!failed.terminated);
 reset();failTask=true;auto task=get();assert(task.status=="503 Service Unavailable"&&task.completed&&!recordingTransfer);
 reset();failBegin=true;auto begin=get();assert(begin.status=="503 Service Unavailable"&&!begin.completed&&!recordingTransfer);
 reset();std::vector<recording_files::Entry> entries;bool truncated=false;int steps=0;
 auto result=recording_files::list(sdMount,wav,entries,truncated,[&](){return ++steps<2;});
 assert(result==recording_files::Result::Interrupted);
 FILE* shortFile=tmpfile();assert(shortFile);fputs("short",shortFile);rewind(shortFile);
 assert(!recording_files::stream(shortFile,20,[]{return true;},[](const char*,size_t){return true;}));fclose(shortFile);
 // Bound enumeration and keep the last recorded file despite random identifiers.
 for(int i=0;i<105;i++){char name[64];snprintf(name,sizeof name,"/roast_%08x.wav",i);std::ofstream(sdMount+name)<<"partial";}
 result=recording_files::list(sdMount,wav,entries,truncated,[]{return true;});
 assert(result==recording_files::Result::Ok&&entries.size()==100&&truncated&&entries[0].name==wav);
 assert(!core.running&&!core.heat&&!core.pid&&!core.maintenance);
 std::cout<<"PASS: production async handler; byte-exact WAV/CSV/JSON, MIME and filenames; SD-root discovery and incomplete-file labels; 100-file bound; origin/path/active-recording guards; one reader; CHARGE cancellation, short read, send failure and allocation/task cleanup. Controls unchanged. Hardware/socket I/O simulated.\n";
}
'''
with tempfile.TemporaryDirectory() as temp:
    out=Path(temp);sd=out/'sd';sd.mkdir()
    key='b59cafa9f0d7e48a_1.csv'
    (sd/('probe_'+key)).write_bytes((root/'examples/probe_simulated.csv').read_bytes())
    (sd/('range_'+key)).write_bytes(bytes(range(256))*513)
    (sd/'range_b59cafa9f0d7e48a_2.csv').write_bytes(b'test')
    with wave.open(str(sd/'roast_aa00bb11.wav'),'wb') as f:
        f.setparams((1,2,48000,0,'NONE','not compressed'))
        f.writeframes(bytes(range(256))*750)
    (sd/'roast_aa00bb11_fc.csv').write_text('ms,event,bt_c,heat_pct,fan_pct,drum,duration_ms\n0,CHARGE,,,,,0\n2000,COMPLETE,,,,,0\n')
    (sd/'roast_aa00bb11.json').write_text('{"beans":"test"}')
    (sd/'roast_bb00cc22.wav').write_bytes(b'interrupted')
    (sd/'unrelated.wav').write_bytes(b'private')
    (sd/'roast_00000000.json').write_text('{}')
    (out/'test.cpp').write_text(shim)
    cj=root/'managed_components/espressif__cjson/cJSON'
    san=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie','-g']
    subprocess.run(['gcc',*san,'-c',str(cj/'cJSON.c'),'-o',str(out/'json.o')],check=True)
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror',*san,'-I',str(root/'main'),'-I',str(cj),str(out/'test.cpp'),str(root/'main/vendor/pid_v1/PID_v1.cpp'),str(out/'json.o'),'-o',str(out/'test')],check=True)
    subprocess.run([str(out/'test'),str(sd)],cwd=out,check=True,env={**os.environ,'ASAN_OPTIONS':os.environ.get('ASAN_OPTIONS','detect_leaks=0')})

    import zipfile
    with zipfile.ZipFile(out/'result.zip') as z:
        assert z.testzip() is None
        assert z.namelist()==['probe_'+key,'range_'+key]
        for name in z.namelist():assert z.read(name)==(sd/name).read_bytes()
    print('PASS archive paging, orphan CSV, busy and aborted transfers, exact original bytes and ZIP CRC')
