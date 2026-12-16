// Test driver: stdin -> actual HTTP handlers -> temporary test SD directory.
#include "file_overlay.hpp"
#include <cassert>
#include <iostream>
#include <map>
#include <sstream>
using namespace cubean;
Core core;
struct Lock {};
bool sdReady=true,changingNetwork=false;
std::string sdMount;
std::vector<roast_files::Entry> storedFiles;
uint64_t tick=10000;
uint64_t app_now(){return tick;}
unsigned esp_random(){return 456;}
const char *app_boot_id(){return "abcdef0123456789";}
using esp_err_t=int;
constexpr int ESP_OK=0,ESP_FAIL=-1;
struct httpd_req_t {
 std::string bytes,query,mode,out;
 int status=200;
 size_t content_len=0, pos=0;
 std::map<std::string,std::string> headers;
};
bool localRequestAllowed(httpd_req_t *r){return r->mode!="cross";}
int httpd_resp_set_hdr(httpd_req_t*,const char*,const char*){return 0;}
int httpd_resp_set_type(httpd_req_t*,const char*){return 0;}
int httpd_resp_send_chunk(httpd_req_t*r,const char*b,size_t n){if(n)r->out.append(b,n);return 0;}
int httpd_req_recv(httpd_req_t *r,char *b,size_t n){
 if(r->mode=="race")core.running=true;
 if(r->mode=="slow")tick+=16000;
 n=std::min({n,r->bytes.size()-r->pos,size_t(317)});
 memcpy(b,r->bytes.data()+r->pos,n);r->pos+=n;return int(n);
}
int copy(const std::string &v,char *buf,size_t sz){
 if(v.size()>=sz)return -1;
 strcpy(buf,v.c_str());return 0;
}
int httpd_req_get_hdr_value_str(httpd_req_t*r,const char*k,char*b,size_t n){return copy(r->headers[k],b,n);}
size_t httpd_req_get_hdr_value_len(httpd_req_t*r,const char*k){return r->headers[k].size();}
size_t httpd_req_get_url_query_len(httpd_req_t*r){return r->query.size();}
int httpd_req_get_url_query_str(httpd_req_t*r,char*b,size_t n){return copy(r->query,b,n);}
int httpd_query_key_value(const char*q,const char*,char*b,size_t n){return copy(q,b,n);}
void boolean(cJSON*j,const char*k,bool v){cJSON_AddBoolToObject(j,k,v);}
void number(cJSON*j,const char*k,double v){cJSON_AddNumberToObject(j,k,v);}
int json(httpd_req_t*r,cJSON*j){auto p=cJSON_PrintUnformatted(j);r->out=p;cJSON_free(p);cJSON_Delete(j);return 0;}
int error(httpd_req_t*r,const char*s,const char*m){
 r->status=atoi(s);auto j=cJSON_CreateObject();cJSON_AddStringToObject(j,"error",m);return json(r,j);
}
#include "roast_files_http.inc"

int main(int argc,char**argv){
 assert(argc==8);
 sdMount=argv[1];httpd_req_t r;
 std::string method=argv[2],name=argv[3];
 r.mode=argv[4];
 r.headers={{"X-Cubean-File",name},{"X-Cubean-Boot",argv[5]},{"Content-Type",argv[6]},{"Content-Encoding",argv[7]}};
 std::ostringstream buf;buf<<std::cin.rdbuf();r.bytes=buf.str();r.content_len=r.bytes.size();
 if(r.mode=="partial")++r.content_len;
 if(r.mode=="none")sdReady=false;
 if(r.mode=="armed")core.armed=true;
 if(r.mode=="active")core.running=true;
 if(r.mode=="artisan")core.owner=Source::ArtisanWS;
 if(r.mode=="pid")core.pid=true;
 if(r.mode=="panel"){core.panelPresent=true;core.panelSeen=tick;}
 if(r.mode=="fault")core.fault=true;
 if(r.mode=="network")changingNetwork=true;
 if(r.mode=="heat")core.heat=22;
 if(r.mode=="cool")core.cooling=true;
 if(r.mode=="drum")core.drum=100;
 if(r.mode=="fan")core.fan=50;
 auto before=std::make_tuple(core.heat,core.fan,core.drum,core.cooling,core.controlRevision,core.pid,core.armed,core.owner,core.session,core.count);
 if(method=="POST")uploadRoastFile(&r);
 else if(method=="CURVE"){
  std::vector<Sample> points;
  if(roast_files::curve(r.bytes,points)){
   std::cout<<"200\n"<<points.size()<<" "<<points.front().sec<<" "<<points.back().sec;
  }else std::cout<<"400\n";
  return 0;
 }else{r.query=name;roastFiles(&r);}
 assert(!core.maintenance&&before==std::make_tuple(core.heat,core.fan,core.drum,core.cooling,core.controlRevision,core.pid,core.armed,core.owner,core.session,core.count));
 std::cout<<r.status<<"\n"<<r.out;
}
