#pragma once
#include "roast_files.hpp"
#include "core.hpp"
#include "cJSON.h"
#include <memory>

namespace roast_files {
// An explicit overlay reads plotted fields only. No profile staging, events,
// settings, learning or replay of previous control commands.
inline bool curve(std::string_view data, std::vector<cubean::Sample> &out){
    if(!Document(data).valid())return false;
    using Tree=std::unique_ptr<cJSON,decltype(&cJSON_Delete)>;
    Tree root(cJSON_ParseWithLength(data.data(),data.size()),cJSON_Delete);
    if(!cJSON_IsObject(root.get()))return false;
    auto field=[&](const char *key)->cJSON*{
        cJSON *found=nullptr;
        for(auto *p=root->child;p;p=p->next)if(p->string&&!strcmp(p->string,key)){
            if(found)return nullptr;
            found=p;
        }
        return found;
    };
    auto number=[](cJSON *v, double lo, double hi, bool integer=true){
        return cJSON_IsNumber(v)&&v->valuedouble>=lo&&v->valuedouble<=hi&&
            (!integer||std::floor(v->valuedouble)==v->valuedouble);
    };
    auto *mode=field("mode"), *rows=field("cubean_rows");
    if(!number(field("cubean_schema"),2,2)||!cJSON_IsString(mode)||strcmp(mode->valuestring,"C")||
       !cJSON_IsArray(rows)||cJSON_GetArraySize(rows)>3601)return false;
    std::vector<cubean::Sample> tmp;
    int last=-1;
    for(auto *r=rows->child;r;r=r->next){
        if(!cJSON_IsArray(r)||cJSON_GetArraySize(r)!=8)return false;
        auto get=[r](int idx){return cJSON_GetArrayItem(r,idx);};
        if(!number(get(0),last+1,3600)||!(cJSON_IsNull(get(1))||number(get(1),-10,300,false))||
            !(cJSON_IsNull(get(2))||number(get(2),-100000,100000,false))||
            !number(get(3),0,100)||!number(get(4),0,100)||!number(get(5),0,100)||
            !cJSON_IsBool(get(6))||!number(get(7),-2,5))return false;
        last=get(0)->valueint;
        if(!cJSON_IsNull(get(1)))tmp.push_back({uint32_t(last),float(get(1)->valuedouble),NAN,
                                            uint8_t(get(3)->valueint),uint8_t(get(4)->valueint)});
    }
    if(tmp.size()<2)return false;
    out=std::move(tmp);
    return true;
}
}
