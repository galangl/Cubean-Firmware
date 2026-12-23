#pragma once
#include "crack_gauge.hpp"
#include "cJSON.h"

namespace crack {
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
    cJSON_AddBoolToObject(j,"rawOnly",r.rawOnly);
    if(!pending)return;
    cJSON_AddBoolToObject(j,"agreement",r.agreement);
    cJSON_AddNumberToObject(j,"popCount",r.sparseAlert?2:3);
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
