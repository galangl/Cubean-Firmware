#pragma once
#include "fc_context.hpp"
#include "roastsense.hpp"
#include "cJSON.h"

namespace crack {
// Optional optical evidence from the same fresh BLE snapshot the dashboard uses.
// Crack is a device signal with no calibrated count or cut-off.
inline void opticalContext(cJSON* state,const rsp::View& view){
    if(view.testing || std::strcmp(view.state,"live") || !view.reading.valid())return;
    auto* fc=cJSON_GetObjectItemCaseSensitive(state,"firstCrack");
    auto* j=cJSON_GetObjectItemCaseSensitive(fc,"context");
    if(!j)return;
    cJSON_AddNumberToObject(j,"agtron",view.reading.ag10/10.);
    cJSON_AddNumberToObject(j,"opticalRate",view.reading.rate10/10.);
    cJSON_AddNumberToObject(j,"opticalCrack",view.reading.crack);
}
inline void webContext(cJSON* fc,const Panel& mic,const cubean::Core& c,uint64_t now,
                       bool audioReady,const Gauge& g,const char* status){
    const auto& ref=g.reference;
    auto x=context(mic,c,now,audioReady,ref);
    if(!x.valid)return;
    auto* j=cJSON_AddObjectToObject(fc,"context");
    if(!j)return;
    auto num=[j](const char* key,double v){
        if(std::isfinite(v))cJSON_AddNumberToObject(j,key,std::round(v*100.)/100.);
    };
    num("elapsedSec",c.elapsed(now));
    num("btC",c.temp);num("rorCMin",c.ror);num("rorChangeCMin",x.rorChange);
    if(x.sinceDry>=0)num("sinceDrySec",x.sinceDry);
    num("heatPct",c.heat);num("fanPct",c.fan);num("drum",c.drum);num("filter",c.filter);
    if(x.driveAge>=0)num("driveAgeMs",x.driveAge);
    cJSON_AddBoolToObject(j,"settling",x.settling);
    int pa=pressure.read(now,c.started);
    if(pa!=Pressure::unknown)num("pressurePa",pa);
    num("samples",ref.count);
    if(ref.bt>0){num("typicalC",ref.bt);num("gapC",ref.bt-c.temp);}
    cJSON_AddStringToObject(j,"timing",g.timing);
    cJSON_AddStringToObject(j,"support",x.support);
    cJSON_AddStringToObject(j,"audio",status);
    if(x.hasAudio){
        num("levelDbfs",mic.reading.level);
        num("pops",x.pops);num("requiredPops",x.required);
    }
}
// Called under coreMutex. No audio or learned-profile data crosses the socket.
inline std::string alertKey(const Panel& mic,const char* boot) {
    char key[56]{};
    std::snprintf(key,sizeof key,"%.16s-%08lx-%08lx-%08lx",boot,
        (unsigned long)mic.session,(unsigned long)mic.revision,(unsigned long)mic.reading.alert);
    return key;
}
inline void webStatus(cJSON* state,const Panel& mic,const cubean::Core& c,
                      uint64_t now,const char* boot,bool audioReady) {
    auto *j=cJSON_AddObjectToObject(state,"firstCrack");
    if(!j)return;
    bool pending=mic.suggested(c,now);
    const auto& r=mic.reading;
    bool current=mic.session==c.session && r.updated && now>=r.updated && now-r.updated<1000;
    const char* status=pending?"candidate":!mic.enabled?"off":
      c.events[cubean::FCs]>=0?"marked":mic.error||!audioReady?"unavailable":
      !window(c,now)?"armed":!current?"settling":r.silent?"quiet":
      r.clipped?"clipping":r.ready?"listening":"settling";
    cJSON_AddStringToObject(j,"status",status);
    cJSON_AddNumberToObject(j,"batches",book.count);
    cJSON_AddStringToObject(j,"sensitivity",levelName(c.running?mic.level:book.choose()));
    auto g=gauge(mic,c,now,audioReady);
    if(auto* meter=cJSON_AddObjectToObject(j,"meter")){
        cJSON_AddNumberToObject(meter,"percent",g.percent);
        cJSON_AddStringToObject(meter,"stage",g.stage);
        cJSON_AddStringToObject(meter,"timing",g.timing);
        cJSON_AddNumberToObject(meter,"samples",g.reference.count);
        if(g.eta>=0)cJSON_AddNumberToObject(meter,"etaSeconds",g.eta);
        if(g.reference.bt>0)cJSON_AddNumberToObject(meter,"typicalC",g.reference.bt);
        if(g.reference.general)cJSON_AddBoolToObject(meter,"unnamed",true);
    }
    webContext(j,mic,c,now,audioReady,g,status);
    cJSON_AddBoolToObject(j,"rawOnly",r.rawOnly);
    if(!pending)return;
    cJSON_AddBoolToObject(j,"agreement",r.agreement);
    cJSON_AddNumberToObject(j,"popCount",r.heard());
    cJSON_AddStringToObject(j,"key",alertKey(mic,boot).c_str());
    cJSON_AddNumberToObject(j,"firstMs",r.first);
    cJSON_AddNumberToObject(j,"alertMs",r.alert);
}
// Re-check under the same mutex as the subsequent mark. Dismissal resets
// evidence only. Confirmation goes through normal manual FC command handling.
inline std::string respond(Panel& mic,cubean::Core& c,bool accept,const std::string& key,
                           const char* boot,uint32_t epoch,uint32_t revision,uint64_t now,
                           cubean::Source source=cubean::Source::Web,bool negative=false) {
    if((source!=cubean::Source::Web && source!=cubean::Source::Local) ||
       (source==cubean::Source::Web && !c.canUseWeb(now)) ||
       !mic.suggested(c,now) || key!=alertKey(mic,boot) ||
       epoch!=c.controlEpoch || revision!=c.controlRevision)
        return "First crack or controls changed. Check the current roast.";
    if(accept)return source==cubean::Source::Web?c.webCommand("MARK;FC start",epoch,revision,now):
      c.command("MARK;FC start",source,now);
    if(negative)mic.reject();
    else {mic.excluded=true;mic.clear();}
    return {};
}
} // namespace crack
