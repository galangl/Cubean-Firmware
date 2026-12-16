#pragma once
#include "core.hpp"
#include "roastsense.hpp"
#include <vector>
namespace cubean {
struct LogRow { uint32_t session,sec; float temp,ror; uint8_t heat,fan,drum; bool cooling; int event; bool end; char beans[64]={};char notes[128]={};float weight=0; rsp::Reading meter{}; };
inline void number(FILE*f,float v,float missing=-1){fprintf(f,"%.3f",std::isfinite(v)?v:missing);}
inline void jsonString(FILE*f,const char*s){fputc('"',f);for(auto*p=(const unsigned char*)s;*p;p++){if(*p=='"'||*p=='\\'){fputc('\\',f);fputc(*p,f);}else if(*p<32)fprintf(f,"\\u%04x",*p);else fputc(*p,f);}fputc('"',f);}
// Artisan JSON uses sample indices for milestones and values=(percent/10)+1 for events.
inline bool writeArtisan(FILE*f,const std::vector<LogRow>&journal){
 if(journal.empty())return false;
 std::vector<LogRow> rows;
 for(auto&r:journal){if(!rows.empty()&&rows.back().sec==r.sec)rows.back()=r;else rows.push_back(r);}

 fprintf(f,"{\"title\":\"Cubean roast\",\"roastertype\":\"Cubean ESP32\",\"mode\":\"C\",\"samplinginterval\":1,\"timex\":[");
 for(size_t i=0;i<rows.size();i++)fprintf(f,"%s%u",i?",":"",unsigned(rows[i].sec));
 fprintf(f,"],\"temp1\":[");for(size_t i=0;i<rows.size();i++)fprintf(f,"%s-1",i?",":"");
 fprintf(f,"],\"temp2\":[");for(size_t i=0;i<rows.size();i++){if(i)fputc(',',f);number(f,rows[i].temp);}
 int ti[8]={-1,0,0,0,0,0,0,0};int mapping[EventCount]={0,1,2,3,4,6};
 for(auto&r:journal)if(r.event>=0&&r.event<EventCount){auto it=std::lower_bound(rows.begin(),rows.end(),r.sec,[](const LogRow&a,uint32_t t){return a.sec<t;});ti[mapping[r.event]]=int(it-rows.begin());}
 fprintf(f,"],\"timeindex\":[%d,%d,%d,%d,%d,%d,%d,%d]",ti[0],ti[1],ti[2],ti[3],ti[4],ti[5],ti[6],ti[7]);
 struct Change{size_t i;int type;float value;};std::vector<Change> changes;
 for(size_t i=0;i<rows.size();i++){
  if(!i||rows[i].heat!=rows[i-1].heat)changes.push_back({i,3,rows[i].heat/10.f+1});
  if(!i||rows[i].fan!=rows[i-1].fan)changes.push_back({i,0,rows[i].fan/10.f+1});
 }
 fprintf(f,",\"beans\":");jsonString(f,journal.front().beans);fprintf(f,",\"roastingnotes\":");jsonString(f,journal.front().notes);fprintf(f,",\"weight\":[%.1f,0,\"g\"]",journal.front().weight);
 fprintf(f,",\"etypes\":[\"Fan\",\"Drum\",\"Damper\",\"Heat\",\"--\"],\"specialevents\":[");
 for(size_t i=0;i<changes.size();i++)fprintf(f,"%s%u",i?",":"",unsigned(changes[i].i));
 fprintf(f,"],\"specialeventstype\":[");for(size_t i=0;i<changes.size();i++)fprintf(f,"%s%d",i?",":"",changes[i].type);
 fprintf(f,"],\"specialeventsvalue\":[");for(size_t i=0;i<changes.size();i++)fprintf(f,"%s%.2f",i?",":"",changes[i].value);
 fprintf(f,"],\"specialeventsStrings\":[");for(size_t i=0;i<changes.size();i++)fprintf(f,"%s\"%s\"",i?",":"",changes[i].type==3?"Heat":"Fan");
 fprintf(f,"],\"cubean_schema\":2,\"cubean_rows\":[");
 for(size_t i=0;i<rows.size();i++){auto&r=rows[i];fprintf(f,"%s[%u,",i?",":"",unsigned(r.sec));if(std::isfinite(r.temp))number(f,r.temp);else fprintf(f,"null");fprintf(f,",");if(std::isfinite(r.ror))number(f,r.ror);else fprintf(f,"null");fprintf(f,",%u,%u,%u,%s,%d]",r.heat,r.fan,r.drum,r.cooling?"true":"false",r.event);}
 bool wrote=false;
 for(const auto&r:rows)if(r.meter.valid()){
  fprintf(f,"%s",wrote?",":"],\"cubean_roastsense\":[");
  r.meter.print(f,r.sec);wrote=true;
 }
 fprintf(f,"]}\n");return !ferror(f);
}
}
