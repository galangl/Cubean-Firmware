"""Exercise the production NVS settings function with an in-memory NVS.
Checks migration, validation and restart state; does not simulate flash durability.
"""
from pathlib import Path
import os, subprocess, tempfile
root=Path(__file__).resolve().parents[1]
source=(root/'main/runtime.cpp').read_text()
start=source.index('static void settings_io(bool load){')
pos=source.index('{',start)+1;depth=1
while depth:
    if source[pos]=='{':depth+=1
    elif source[pos]=='}':depth-=1
    pos+=1
shim=r'''
#include "core.hpp"
#include <cassert>
#include <cstring>
#include <iostream>
#include <map>
#include <memory>
#include <vector>
using namespace cubean;
Core core;int themeId=3,brightness=60,controlStep=5,soundVolume=40;
bool saveRequested=false;bool displayF=false,showRor=true,soundMuted=false;
int coreMutex=0;constexpr int portMAX_DELAY=0,ESP_OK=0,NVS_READONLY=0,NVS_READWRITE=1;
void xSemaphoreTake(int,int){}void xSemaphoreGive(int){}
using nvs_handle_t=int;
std::map<std::string,std::vector<unsigned char>> blobs;
std::map<std::string,int32_t> ints;
bool failCommit=false,failOpen=false;
int nvs_open(const char*name,int,nvs_handle_t*n){assert(std::string(name)=="cubean");*n=1;return failOpen?-1:ESP_OK;}
int nvs_get_blob(int,const char*key,void*value,size_t*size){auto it=blobs.find(key);if(it==blobs.end()||*size<it->second.size())return -1;*size=it->second.size();memcpy(value,it->second.data(),*size);return ESP_OK;}
int nvs_set_blob(int,const char*key,const void*value,size_t size){auto*p=static_cast<const unsigned char*>(value);blobs[key]={p,p+size};return ESP_OK;}
int nvs_get_i32(int,const char*key,int32_t*value){auto i=ints.find(key);if(i==ints.end())return -1;*value=i->second;return ESP_OK;}
int nvs_set_i32(int,const char*key,int32_t value){ints[key]=value;return ESP_OK;}
int nvs_commit(int){return failCommit?-1:ESP_OK;}void nvs_close(int){}
'''+source[start:pos]+r'''
void reboot(){core=Core{};themeId=3;displayF=false;soundMuted=false;settings_io(true);assert(!core.pid&&!core.preheating&&!core.heat&&!core.fan&&!core.drum);}
int main(){
 settings_io(true);assert(core.preheatTarget==200&&core.control.kind==0&&!core.pid);
 core.control.kind=2;core.control.b0=.025;core.control.wc=.02;core.control.wo=.1;
 core.warmup.preferredMinutes=5;core.warmup.preferFast=false;core.control.preheatFan=50;core.control.readySeconds=30;core.preheatTarget=205;
 core.kp=3;core.ki=.02;core.kd=0;core.pidMax=60;core.slew=4;core.setpoint=205;
 core.pid=core.preheating=true;core.heat=45;core.fan=50;core.drum=2;
 themeId=1;displayF=true;soundMuted=true;settings_io(false);auto saved=blobs;
 reboot();assert(core.warmup.preferredMinutes==5&&!core.warmup.preferFast&&!core.warmup.fast);assert(core.control.kind==2&&core.control.b0==.025f&&core.control.preheatFan==50&&core.control.readySeconds==30&&core.preheatTarget==205);
 assert(core.kp==3&&core.ki==.02f&&core.pidMax==60&&core.slew==4&&core.setpoint==205&&themeId==1&&displayF&&soundMuted);
 // Persisted staged profile and presets cannot arm/restart outputs.
 RoastProfile p;strcpy(p.id,"saved-profile");strcpy(p.name,"Saved");p.count=2;p.points[0]={0,100,20,30};p.points[1]={600,200,40,30};assert(core.assist.stage(core,p).empty());settings_io(false);reboot();assert(core.assist.saved.hasProfile&&core.assist.profileState==ProfileState::Staged&&!core.assist.busy());
 // Pending settings writes must never commit the temporary test gains. Use
 // the production writer and reader at the point where verification heats.
 auto enterHold=[](){
  auto &a=core.assist;core.temp=45;core.lastRx=10000;
  assert(a.calibrate(core,{},10000).empty());
  a.phase(CalibrationState::Review,10000,"review");a.modelGain=7.4;a.modelTau=1000;a.modelDelay=18;
  a.baselineTemp=25;a.propose();a.candidateReady=true;
  assert(a.verify(core,10000,a.runId).empty());assert(core.control.kind==1&&core.kp!=3&&core.pid);
 };
 auto committed=blobs;enterHold();core.heat=15;settings_io(false);
 assert(saveRequested&&blobs==committed);reboot();saveRequested=false;
 assert(core.kp==3&&core.control.kind==2&&!core.assist.busy()&&!core.assist.canSave()&&core.assist.saved.hasProfile);
 enterHold();
 for(unsigned i=0;i<=30;i++){core.temp=90;core.lastRx=11000+1000*i;core.tick(core.lastRx);}
 assert(core.assist.calState==CalibrationState::Cooling&&core.kp==3&&!core.assist.canSave());
 core.temp=49;core.lastRx=42000;core.tick(core.lastRx);
 assert(core.assist.saveCandidate(core).empty());settings_io(false);reboot();
 assert(core.control.kind==1&&core.assist.saved.active.verified&&core.assist.saved.active.testedLow==88);
 assert(core.assist.saved.presetCount==1&&core.assist.saved.presets[0].verified&&core.assist.saved.hasProfile);
 assert(core.assist.rollback(core).empty());settings_io(false);reboot();
 assert(core.control.kind==2&&core.kp==3&&!core.assist.saved.active.verified&&core.assist.saved.previous.verified);
 assert(core.assist.saved.previous.testedHigh==92&&core.assist.saved.previous.testedFan==30);
 std::cout<<"PASS: interrupted hold did not persist test gains; verified Save and rollback retained tested ranges over simulated restarts\n";
 core.assist.saved.schema=99;settings_io(false);assert(core.assist.persistFailed);core.assist.saved.schema=1;
 // v0.4.2 has the same v3 settings and no separate control blob.
 blobs.erase("control");blobs.erase("assist_v1");reboot();assert(core.kp==3&&themeId==1&&core.control.kind==0&&core.preheatTarget==200&&core.control.b0==0);
 // Future/unknown versions and corrupt sizes/values use safe defaults.
 blobs=saved;blobs.erase("assist_v1");blobs["control"][0]=99;reboot();assert(core.control.kind==0&&core.preheatTarget==200);
 blobs=saved;blobs.erase("assist_v1");blobs["control"].resize(3);reboot();assert(core.control.kind==0);
 blobs=saved;blobs.erase("assist_v1");float invalid=NAN;memcpy(blobs["control"].data()+blobs["control"].size()-4,&invalid,4);reboot();assert(core.control.kind==0&&core.preheatTarget==200);
 blobs=saved;failCommit=true;settings_io(false);assert(core.assist.persistFailed&&core.notice.find("not saved")!=std::string::npos);
 failCommit=false;failOpen=true;core.assist.persistDirty=true;settings_io(false);assert(core.assist.persistFailed&&!core.assist.persistDirty);
 std::cout<<"PASS: production settings round trip, v0.4.2 migration, selected controller/gains/limits/preheat target retained, invalid blobs rejected, commit failure shown, PID/preheat/output never restored after restart (NVS simulated)\n";
}
'''
with tempfile.TemporaryDirectory() as temp:
    cpp=Path(temp)/'settings.cpp';exe=Path(temp)/'test';cpp.write_text(shim)
    subprocess.run(['g++','-std=c++17','-fsanitize=address,undefined','-I',str(root/'main'),str(cpp),str(root/'main/vendor/pid_v1/PID_v1.cpp'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True,env={**os.environ,'ASAN_OPTIONS':'detect_leaks=0'})
