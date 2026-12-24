// Test fixture only. In-memory S31 core, no network, radio or physical outputs.
#include "assist_protocol.hpp"
#include <cassert>
#include <iostream>
#include <memory>
using namespace cubean;
namespace {
const char *device="Cubean-test";
uint64_t now=1000;

cJSON *snapshot(const Core& c) {
    using namespace wire;
    auto *r=cJSON_CreateObject();
    b(r,"sharedControl",true); s(r,"bootId","fixture-boot"); s(r,"decoderId","atom-s3-lite-v0.8");
    s(r,"arcController",device); n(r,"session",c.session); n(r,"elapsed",c.elapsed(now));
    n(r,"controlEpoch",c.controlEpoch); n(r,"controlRevision",c.controlRevision);
    b(r,"canControl",c.canUseWeb(now)); b(r,"otaAllowed",c.updateAllowed(now)); b(r,"fresh",c.fresh(now));
    b(r,"running",c.running); b(r,"pid",c.pid); b(r,"fault",c.fault); b(r,"updating",c.maintenance);
    n(r,"mode",int(c.owner)); s(r,"owner",sourceName(c.owner));
    auto *d=cJSON_AddObjectToObject(r,"data");
    n(d,"Heat",c.heat); n(d,"Fan",c.fan); n(d,"Cool",c.cooling?100:0);
    n(d,"Drum",c.drum?100:0); n(d,"BT",c.temp); n(d,"RoR",c.ror);
    auto *ac=cJSON_AddObjectToObject(r,"autoControl");
    n(ac,"period",c.control.periodMs); n(ac,"limit",c.pidMax); n(ac,"kind",c.control.kind);
    b(ac,"canStart",c.controllerReady(now)); b(ac,"preheating",c.preheating);
    auto *batch=cJSON_AddObjectToObject(r,"batch");
    s(batch,"beans",c.beans.c_str()); n(batch,"weight",c.weight);
    auto *e=cJSON_AddArrayToObject(r,"events");
    for(auto t:c.events)cJSON_AddItemToArray(e,cJSON_CreateNumber(t));
    cJSON_AddItemToObject(r,"assist",wire::status(c,now));
    n(r,"offset",0); b(r,"more",false); cJSON_AddArrayToObject(r,"samples");
    return r;
}
}
int main() {
    auto core=std::make_unique<Core>();
    Core &c=*core;
    c.temp=25; c.lastRx=now; c.beans="Fixture"; c.weight=200; c.slew=5; c.pidMax=70;
    c.kp=c.ki=c.kd=0;
    RoastProfile f;
    f.weight=200; f.count=3; f.maxSeconds=400; f.trackAfter=120;
    strcpy(f.id,"host-test"); strcpy(f.name,"Host test");
    f.points[0]={0,198,55,40}; f.points[1]={120,146,55,40}; f.points[2]={400,188,55,40};
    assert(c.assist.stage(c,f).empty());
    c.assist.persistDirty=false;
    std::string line;
    while(std::getline(std::cin,line)) {
        auto *q=cJSON_Parse(line.c_str()); assert(q);
        auto *cmd=wire::get(q,"command"); assert(cJSON_IsString(cmd));
        std::string verb=cmd->valuestring;
        cJSON *out=nullptr;
        if(verb=="assist")out=wire::request(c,q,now,false,device);
        else {
            if(verb=="fixtureCharge"){
                c.temp=198; c.lastRx=now;
                assert(c.mark(Charge,now));
            } else if(verb=="fixtureDry"){
                for(int sec=1;sec<=151;++sec){
                    now=1000+sec*1000; c.lastRx=now; c.temp=sec<100?198-.48f*sec:150.f+.125f*(sec-100);
                    if(sec==130)assert(c.mark(Dry,now));
                    c.tick(now);
                }
            } else if(verb=="fixtureCrack"){
                assert(c.mark(FCs,now));
                now+=1000; c.lastRx=now; c.tick(now);
            } else if(verb=="fixtureDrop")assert(c.mark(Drop,now));
            else if(verb=="setFan"){
                assert(wire::get(q,"epoch")->valueint==int(c.controlEpoch));
                assert(wire::get(q,"revision")->valueint==int(c.controlRevision));
                assert(c.command("OT2;"+std::to_string(wire::get(q,"value")->valueint),Source::Web,now).empty());
            } else assert(verb=="getData");
            out=snapshot(c);
            wire::b(out,"ok",true);
            if(auto *id=wire::get(q,"id"))cJSON_AddItemToObject(out,"id",cJSON_Duplicate(id,true));
        }
        char *raw=cJSON_PrintUnformatted(out);
        std::cout<<raw<<std::endl;
        cJSON_free(raw); cJSON_Delete(out); cJSON_Delete(q);
    }
}
