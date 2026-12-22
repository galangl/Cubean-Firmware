"""Exercise the actual probe worker, parser, CSV and HTTP handler on a host.
SPI, RTOS time, HTTP and SD mount are simulated. No device access.
"""
from pathlib import Path
import csv, json, os, tempfile, subprocess, io
root=Path(__file__).resolve().parents[1]
log=(root/'main/probe_log.cpp').read_text()
log=log[log.index('namespace probe {'):].replace('"/sdcard/%s"','"./%s"')
net=(root/'main/network.cpp').read_text()
net=net[net.index('esp_err_t probeData('):net.index('esp_err_t diagnostics(')]
shim=r'''
#include "core.hpp"
#include "probe_log.hpp"
#include "cJSON.h"
#include <cassert>
#include <fcntl.h>
#include <unistd.h>
#include <new>
#include <fstream>
#include <iostream>
#include <map>
cubean::Core core;
cubean::Parser parser;
static uint64_t ms=1000;
bool sdReady=true;
void app_sound(int,bool){}
uint64_t app_now(){return ms;}
const char* app_boot_id(){return "bead1234ffff0000";}
int coreMutex=0,portMAX_DELAY=0;
void xSemaphoreTake(int,int){assert(!coreMutex);coreMutex=1;}
void xSemaphoreGive(int){assert(coreMutex);coreMutex=0;}
void *heap_caps_malloc(size_t n,int){return malloc(n);}
constexpr int MALLOC_CAP_SPIRAM=1,MALLOC_CAP_8BIT=2,pdPASS=1;
void (*task)(void*)=nullptr;
int xTaskCreate(void(*fn)(void*),const char*,int,void*,int,void*){task=fn;return pdPASS;}
void vTaskDelete(void*){}
int pdMS_TO_TICKS(int ms){return ms;}
using gpio_num_t=int;
using esp_err_t=int;
constexpr int GPIO_NUM_35=35,GPIO_NUM_53=53,GPIO_NUM_55=55,GPIO_NUM_56=56,ESP_OK=0,GPIO_MODE_INPUT=0,GPIO_MODE_OUTPUT=1,GPIO_PULLDOWN_ONLY=2;
int gpio_reset_pin(int p){assert(p==35||p==53||p==55||p==56);return 0;}
int gpio_set_direction(int p,int d){assert((p==56)==(d==GPIO_MODE_INPUT));return 0;}
int gpio_set_pull_mode(int p,int){assert(p==56);return 0;}
void esp_rom_delay_us(int){}
bool cs=true,clk=true,di=true;
int pos,resp,addr,mosi,reg0,stuck=-1,fault=0,rt=0,reg7;
unsigned reads=0,limit=66;
bool drop=false,leave=false;
std::vector<int> config;
int gpio_set_level(int p,int v){
 assert(!coreMutex);
 if(p==35){
  if(!v){assert(clk&&cs);pos=0;addr=-1;mosi=0;}
  else if(!cs){
   assert(clk&&(pos==16||pos==24));
   if(addr==128){
    reg0=mosi&0xff;config.push_back(reg0);
    if(reg0&2)reg0&=~2;
    if((reg0&12)==12)reg0&=~12;
   }
  }
  cs=v;
 }else if(p==53)di=v;
 else if(p==55){
  if(!cs&&clk&&!v){
   int byte=pos<8?0:addr==0?reg0:addr==7?fault:addr==1?(pos<16?rt>>8:rt&255):0;
   resp=(byte>>(7-pos%8))&1;
  }
  if(!cs&&!clk&&v){
   mosi=(mosi<<1)|int(di);++pos;
   if(pos==8){addr=mosi;assert(addr==128||addr==0||addr==1||addr==7);}
  }
  clk=v;
 }else assert(false);
 return 0;
}
int gpio_get_level(int p){assert(p==56&&clk&&!cs);return stuck<0?resp:stuck;}
int counts(double ohms,int ref=430){return int(std::lround(ohms*32768/ref))<<1;}
void feed(int raw,bool bad=false){
 uint8_t b[]={254,239,uint8_t(raw>>8),uint8_t(raw),0,0,0,0,170,85,0};
 for(int j=0;j<10;j++)b[10]+=b[j];
 if(bad)b[10]^=1;
 for(auto x:b)parser.feed(x,[](const uint8_t*frame){core.receive(frame,ms);probe::observe(frame,ms);});
}
void vTaskDelay(int duration){
 assert(!coreMutex);ms+=duration;
 if(reg0&32){assert(duration>=65);reg0&=~32;++reads;}
 if(!probe::state.active)return;
 auto n=probe::state.total;
 if(n>=limit){probe::stop();return;}
 if(leave&&n>=3){core.fan=40;return;}
 int raw=n<32?3600:n<40?3597-(int(n)-32)*3:3573;
 rt=counts(probe::resistance(n<32?23.71:n<40?23.8+(n-32)*.14:24.84));
 if(!drop&&n!=34&&(ms-core.packetAt>=300||!core.packetAt))feed(raw);
}
struct Lock {Lock(){xSemaphoreTake(0,0);}~Lock(){xSemaphoreGive(0);}};
struct httpd_req_t {std::string query;bool origin=true;std::string out;};
bool localRequestAllowed(httpd_req_t*r){return r->origin;}
int httpd_req_get_url_query_len(httpd_req_t*r){return r->query.size();}
int httpd_req_get_url_query_str(httpd_req_t*r,char*b,size_t n){return snprintf(b,n,"%s",r->query.c_str())>=int(n)?1:0;}
int httpd_query_key_value(const char*q,const char*k,char*b,size_t n){
 auto s=std::string(q),key=std::string(k)+"=";auto i=s.find(key);
 if(i==s.npos)return 1;
 i+=key.size();return snprintf(b,n,"%s",s.substr(i,s.find("&",i)-i).c_str())>=int(n)?1:0;
}
int error(httpd_req_t*,const char*code,const char*){assert(!coreMutex);return atoi(code);}
void number(cJSON*j,const char*k,double v){cJSON_AddNumberToObject(j,k,v);}
void boolean(cJSON*j,const char*k,bool v){cJSON_AddBoolToObject(j,k,v);}
int json(httpd_req_t*r,cJSON*j){assert(!coreMutex);auto s=cJSON_PrintUnformatted(j);r->out=s;cJSON_free(s);cJSON_Delete(j);return 0;}
'''
main=r'''
int main(){
 using namespace probe;
 Config cfg;assert(cfg.wires==4&&cfg.rref==430&&cfg.hz==60);
 for(auto pt:std::map<double,double>{{-20,92.16},{0,100},{25,109.735},{80,130.897},{100,138.506},{125,147.951},{185,170.325}}){
  auto r=convert(counts(pt.second),0,cfg);
  assert(r.status==Code::Good&&std::abs(r.c-pt.first)<.055);
 }
 for(int ref:{400,430})for(double t=-49;t<300;t+=.25){
  auto r=convert(counts(resistance(t),ref),0,Config{4,unsigned(ref),60});
  assert(r.status==Code::Good&&fabs(r.c-t)<.020);
 }
 assert(convert(0,0,cfg).status==Code::OutOfRange);
 assert(convert(65534,0,cfg).status==Code::OutOfRange);
 assert(convert(15001,0,cfg).status==Code::Fault);
 assert(convert(15000,0x20,cfg).status==Code::Fault);
 assert(!Config({4,4300,60}).valid());
 Spi spi;assert(spi.begin());rt=counts(100);
 assert(std::abs(readMax(spi,cfg).c)<.02&&reg0==0&&cs&&di&&clk);
 assert((config==std::vector<int>{0x82,0x88,0x8c,0xa0,0}));
 config.clear();assert(std::isfinite(readMax(spi,{3,400,50}).c));
 assert((config==std::vector<int>{0x93,0x99,0x9d,0xb1,0x11}));
 for(int i:{0,1}){stuck=i;assert(readMax(spi,cfg).status==Code::NoSPI&&reg0==0);}
 stuck=-1;fault=0x08;assert(readMax(spi,cfg).status==Code::Fault&&reg0==0);fault=0;spi.release();
 Packet p;p.at=500;p.seq=8;p.bt=23.8;p.frame[2]=14;p.frame[3]=16;
 auto ref=convert(counts(resistance(23.5)),0,cfg);
 assert(pair(p,ref,1000,7).paired());assert(!pair(p,ref,1001,7).paired());
 assert(!pair(p,ref,1000,8).paired());assert(std::isnan(pair({},ref,1000,0).delta()));
 Packet next=p;next.seq++;next.at=600;
 assert(atShot(p,next,ref,605,520,7).ntc.seq==8);
 assert(atShot(p,next,ref,605,580,7).ntc.seq==9);
 assert(atShot(p,next,ref,605,520,8).ntc.seq==9);
 auto row=pair(p,ref,1000,1);assert(std::abs(row.delta()-.3)<.02);
 Row window[30];for(int i=0;i<30;++i){window[i]=row;window[i].tick=1000*i;}
 assert(stable(window,30)&&!stable(window,29));window[5].ntc.family=true;assert(!stable(window,30));
 window[5].ntc.family=false;window[5].ntc.bt+=.31;assert(!stable(window,30));
 p.bt=NAN;assert(pair(p,ref,900,7).rx==Code::BadRX);
 TraceQueue q;TraceEntry x;Packet a;q.start();
 for(unsigned i=0;i<30;i++){a.seq=i;q.push(a,core.decoder);}
 assert(q.count==24&&q.lost==6);
 for(unsigned i=0;i<24;i++)assert(q.pop(x)&&x.packet.seq==i);
 assert(!q.pop(x));q.push(a,core.decoder);assert(q.pop(x)&&x.lost==6);
 q.start();assert(!q.lost&&!q.count);
 feed(3600,true);assert(!core.validPackets&&parser.badChecksums==1);
 assert(!start(cfg,false,false)&&!state.active);
 core.heat=10;assert(!start(cfg,true,false)&&core.heat==10);core.heat=0;
 core.maintenance=true;assert(!start(cfg,true,false));core.maintenance=false;
 core.armed=true;assert(!start(cfg,true,false));core.armed=false;
 assert(start(cfg,true,false));assert(!start(cfg,true,true));task(nullptr);
 assert(!state.active&&state.total==66&&state.pairs==65&&state.storage==Storage::Saved&&rows[29].steady);
 assert(!rows[34].paired()&&rows[34].rx==Code::OldRX&&std::isnan(rows[34].ntc.bt));
 assert(rows[0].ntc.raw()==3600&&rows[0].ntc.frame[0]==254&&rows[0].ntc.frame[1]==239);
 assert(!core.heat&&!core.drum&&!core.fan&&!core.running&&!core.cooling&&!core.pid&&!core.fault);
 httpd_req_t r;
 r.origin=false;assert(probeData(&r)==403);r.origin=true;r.query="boot=x&run=1&from=-1";assert(probeData(&r)==400);
 for(int i:{0,24,48,66}){
  r.query="boot=bead1234ffff0000&run=1&from="+std::to_string(i);assert(!probeData(&r));
  std::ofstream("page"+std::to_string(i)+".json")<<r.out;
 }
 r.query="boot=old&run=1&from=24";assert(!probeData(&r));
 std::ofstream("restart.json")<<r.out;
 assert(!start(cfg,true,false));sdReady=false;limit=4;drop=true;
 assert(start(cfg,true,true));task(nullptr);assert(state.total==4&&state.pairs==0&&state.storage==Storage::Memory);
 assert(rows[0].rx==Code::NoRX&&std::isfinite(rows[0].pt.c));
 char blank[LineSize];assert(csv(blank,0,rows[0],state,app_boot_id()));std::ofstream("blank.csv")<<Header<<"\n"<<blank;
 sdReady=true;drop=false;stuck=1;std::ofstream("probe_bead1234ffff0000_3.csv")<<"original";
 assert(start(cfg,true,true));task(nullptr);assert(state.storage==Storage::Error&&state.pairs==0&&state.total==4);
 assert(rows[2].pt.status==Code::NoSPI&&std::isnan(rows[2].delta()));
 stuck=-1;leave=true;sdReady=false;assert(start(cfg,true,true));task(nullptr);assert(!state.active&&state.total==3&&core.fan==40);
 core.fan=0;leave=false;limit=15000;assert(start(cfg,true,true));task(nullptr);assert(!state.active&&state.total==Capacity);
 std::cout<<"PASS PT100 conversion, SPI transfers, RTD fault, missing module, checksum, timing, steady windows, controller idle guard, SD collision, RAM fallback and 14400-row stop\n";
 free(rows);
}
'''
with tempfile.TemporaryDirectory() as tmp:
 d=Path(tmp)
 def run(*args):subprocess.run(args,check=True,cwd=d)
 (d/'test.cpp').write_text(shim+log+net+main)
 c=root/'managed_components/espressif__cjson/cJSON'
 run('gcc','-fsanitize=address,undefined','-c',c/'cJSON.c','-o','json.o')
 run('g++','-std=c++17','-I',root/'main','-I',c,'-no-pie','-fsanitize=address,undefined','test.cpp',root/'main/vendor/pid_v1/PID_v1.cpp','json.o','-o','test')
 run('./test')
 pages=[json.loads((d/f'page{i}.json').read_text()) for i in (0,24,48,66)]
 assert json.loads((d/'restart.json').read_text())==pages[0]
 assert [p['from'] for p in pages]==[0,24,48,66] and not pages[-1]['csv']
 assert (d/'probe_bead1234ffff0000_3.csv').read_text()=='original'
 text=(d/pages[0]['file']).read_text()
 assert text==pages[0]['header']+'\n'+''.join(p['csv'] for p in pages)
 records=list(csv.DictReader(io.StringIO(text)))
 assert len(records)==66 and all(len(r)==27 and None not in r.values() for r in records)
 trace=list(csv.DictReader((d/'range_bead1234ffff0000_1.csv').open()))
 assert len(trace)>len(records) and all(len(r)==13 and None not in r.values() and r['queue_drops']=='0' for r in trace)
 assert [int(r['rx_seq']) for r in trace]==list(range(1,len(trace)+1))
 for entry in trace:
  frame=bytes.fromhex(entry['packet_hex'])
  assert int.from_bytes(frame[2:4],'big')==int(entry['ntc_raw']) and sum(frame[:-1])%256==frame[-1]
 for r in records:
  if r['ntc_status']!='ok':continue
  evt=trace[int(r['rx_seq'])-1]
  for name in ['packet_hex','rx_ms','atom_family','next_request','atom_curve_C','ntc_C']:
   assert r[name]==evt[name],(name,r,evt)
 assert not (d/'range_bead1234ffff0000_2.csv').exists()
 assert not (d/'range_bead1234ffff0000_3.csv').exists()
 print('PASS range trace',len(trace),'ordered frames, checksums, queue bounds and cross-check of every paired reading')
 for rec in records:
  assert int(rec['pt_read_ms'])-int(rec['pt_sample_ms'])==81
  assert int(rec['rx_minus_pt_ms'])==int(rec['rx_ms'])-int(rec['pt_sample_ms'])
 assert records[34]['ntc_C']==records[34]['ntc_minus_pt100_C']=='' and records[34]['pt100_C']
 assert records[0]['ntc_raw']=='3600' and records[0]['packet_hex'].startswith('FE EF 0E 10 ')
 assert abs(float(records[0]['atom_curve_C'])-float(records[0]['ntc_C']))<.0002
 empty=list(csv.DictReader((d/'blank.csv').open()))[0]
 assert len(empty)==27 and not empty['ntc_raw'] and empty['ntc_status']=='no_packet' and empty['pt100_C']
 assert 'nan' not in text.lower()
 out=root/'build/host';out.mkdir(parents=True,exist_ok=True)
 (out/'probes.json').write_text(json.dumps(pages))
 print('PASS all 66 simulated rows match SD and paged HTTP byte for byte, including an unpaired row. Empty packet fields verified.')
