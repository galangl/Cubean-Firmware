"""Exercise production handshake callbacks without ESP hardware.

The ESP-IDF 6.1 handshake path invokes pre/post callbacks, not the URI frame
handler. Extract those production functions to a small host shim and verify
session initialization, origin checking, ownership and disconnect handling.
The full cross-build separately checks SDK callback types and registration.
"""
from pathlib import Path
import subprocess, tempfile
root=Path(__file__).resolve().parents[1]
source=(root/'main/network.cpp').read_text()
def function(name):
    import re
    match=re.search(r'^(?:bool|void|esp_err_t) '+name+r'\([^\n]*\) \{',source,re.M)
    assert match, 'Missing production callback: '+name
    start=match.start();pos=source.index('{',start);depth=1;end=pos+1
    while depth:
        if source[end]=='{': depth+=1
        elif source[end]=='}': depth-=1
        end+=1
    return source[start:end]
assert 'u.ws_pre_handshake_cb = websocketPreHandshake;' in source
assert 'u.ws_post_handshake_cb = websocketPostHandshake;' in source
for key in ['HTTPD_WS_PRE_HANDSHAKE_CB_SUPPORT','HTTPD_WS_POST_HANDSHAKE_CB_SUPPORT']:
    assert 'CONFIG_'+key+'=y' in (root/'sdkconfig').read_text()
shim=r'''
#include "core.hpp"
#include <cassert>
#include <cstring>
#include <atomic>
#include <iostream>
using namespace cubean;
using esp_err_t=int;
constexpr int ESP_OK=0,ESP_FAIL=-1;
struct httpd_req_t {void*user_ctx=nullptr;void*sess_ctx=nullptr;void(*free_ctx)(void*)=nullptr;int fd=0;std::string origin,host;};
size_t httpd_req_get_hdr_value_len(httpd_req_t*r,const char*){return r->origin.size();}
int httpd_req_get_hdr_value_str(httpd_req_t*r,const char*k,char*b,size_t n){auto&s=std::string(k)=="Origin"?r->origin:r->host;if(s.size()+1>n)return ESP_FAIL;strcpy(b,s.c_str());return ESP_OK;}
int httpd_req_to_sockfd(httpd_req_t*r){return r->fd;}
Core core;struct Lock{};std::atomic<bool>changingNetwork{false};uint64_t app_now(){return 10000;}
struct Client{Source source;int fd;uint32_t epoch=0,session=0;std::array<int32_t,EventCount>events{{-1,-1,-1,-1,-1,-1}};};
'''
shim+='\n'.join(function(n) for n in ['localRequestAllowed','owns','claim','closeClient','websocketPreHandshake','websocketPostHandshake'])
shim+=r'''
int main(){

 for(Source mode:{Source::Web,Source::ArtisanWS}){
  core=Core{};core.select(mode,app_now());core.session=4;core.events[Charge]=0;
  httpd_req_t owner;owner.fd=7;owner.user_ctx=reinterpret_cast<void*>(intptr_t(mode));owner.host="192.168.8.108";owner.origin=mode==Source::Web?"http://192.168.8.108":"";
  assert(websocketPreHandshake(&owner)==ESP_OK);assert(!owner.sess_ctx);
  assert(websocketPostHandshake(&owner)==ESP_OK);assert(owner.sess_ctx&&owner.free_ctx);
  auto*c=static_cast<Client*>(owner.sess_ctx);assert(c->source==mode&&c->fd==7&&c->session==4&&c->events[Charge]==0);
  assert(claim(c)==(mode==Source::ArtisanWS));
  httpd_req_t observer;observer.fd=8;observer.user_ctx=owner.user_ctx;observer.host=owner.host;
  assert(websocketPostHandshake(&observer)==ESP_OK);auto*o=static_cast<Client*>(observer.sess_ctx);assert(!claim(o));
  core.heat=50;observer.free_ctx(observer.sess_ctx);assert(core.heat==50);
  owner.free_ctx(owner.sess_ctx);assert(core.owner==Source::Local);
  if(mode==Source::Web)assert(core.heat==50&&!core.cooling);else assert(core.heat==0&&core.cooling);
 }
 httpd_req_t foreign;foreign.host="192.168.8.108";foreign.origin="http://unrelated.example";assert(websocketPreHandshake(&foreign)==ESP_FAIL);assert(!foreign.sess_ctx);
 foreign.origin="null";assert(websocketPreHandshake(&foreign)==ESP_FAIL);
 std::cout<<"PASS: production pre/post handshake, Web and Artisan initialization, origin rejection, browser close retains heat, Artisan exclusive lease and disconnect cooling\n";
}
'''
with tempfile.TemporaryDirectory() as temp:
    cpp=Path(temp)/'handshake.cpp';exe=Path(temp)/'handshake_test';cpp.write_text(shim)
    subprocess.run(['g++','-std=c++17','-fsanitize=address,undefined','-I',str(root/'main'),str(cpp),str(root/'main/vendor/pid_v1/PID_v1.cpp'),'-o',str(exe)],check=True)
    import os
    subprocess.run([str(exe)],check=True,env={**os.environ,'ASAN_OPTIONS':'detect_leaks=0'})
