#pragma once
#include "crack_history.hpp"
#include "roast_files.hpp"
#include "cJSON.h"
#include <memory>

namespace crack {
// Decode only bounded native Cubean history. timeindex refers to sample
// indices, not seconds; an event can share a row with a later control edit.
inline Example pastRoast(const cJSON* root){
    auto get=[&](const char* name){return cJSON_GetObjectItemCaseSensitive(root,name);};
    auto num=[](const cJSON* value){
        return cJSON_IsNumber(value)&&std::isfinite(value->valuedouble)?value->valuedouble:-1.;
    };
    const auto *times=get("timex"),*bt=get("temp2"),*marks=get("timeindex"),*name=get("beans"),*weight=get("weight");
    if(num(get("cubean_schema"))!=2 || !cJSON_IsString(name) || !cJSON_IsArray(times) ||
       !cJSON_IsArray(bt)|| !cJSON_IsArray(marks)|| !cJSON_IsArray(weight))return {};
    auto* units=cJSON_GetArrayItem(weight,2);
    if(!cJSON_IsString(units)||std::strcmp(units->valuestring,"g"))return {};
    int n=cJSON_GetArraySize(times);
    if(n<3 || n>10000 || cJSON_GetArraySize(bt)!=n || num(cJSON_GetArrayItem(marks,0))!=0 ||
       num(cJSON_GetArrayItem(times,0))!=0)return {};
    const double index=num(cJSON_GetArrayItem(marks,2)),drop=num(cJSON_GetArrayItem(marks,6));
    if(index<1 || index>=drop || drop!=n-1 || index!=std::floor(index))return {};
    const double start=num(cJSON_GetArrayItem(times,int(index))),end=num(cJSON_GetArrayItem(times,int(drop)));
    if(start<120 || start>=end || end>3600)return {};
    return Example::make(name->valuestring,num(cJSON_GetArrayItem(weight,0)),num(cJSON_GetArrayItem(bt,int(index))));
}
inline Example readPast(const std::string& path){
    // One file at a time on the storage task only. Limit the size and JSON
    // nesting before handing local files to the allocating JSON parser.
    FILE* f=std::fopen(path.c_str(),"rb");if(!f)return {};
    long len=fseek(f,0,SEEK_END)==0?ftell(f):-1;
    if(len<=0 || len>128*1024){fclose(f);return {};}
    rewind(f);
    std::unique_ptr<char[]> buf(new(std::nothrow) char[len+1]);
    bool ok=buf && fread(buf.get(),1,len,f)==size_t(len);
    fclose(f);
    if(!ok || !roast_files::Document(std::string_view(buf.get(),size_t(len))).valid())return {};
    buf[len]=0;
    auto* json=cJSON_ParseWithLength(buf.get(),len+1);
    auto result=pastRoast(json);
    cJSON_Delete(json);
    return result;
}
} // namespace crack
