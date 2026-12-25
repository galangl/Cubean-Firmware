#include "crack_web.hpp"
#include "audio_file.hpp"
#include "fc_replay_rows.hpp"
#include <cassert>
#include <fstream>
#include <string>
#include <unistd.h>
using namespace crack;
static cJSON* field(cJSON* j,const char* key){return cJSON_GetObjectItemCaseSensitive(j,key);}
static double num(cJSON* j,const char* key){auto v=field(j,key);assert(cJSON_IsNumber(v));return v->valuedouble;}
static void eq(cJSON* j,const char* key,const char* want){
    auto v=field(j,key);assert(cJSON_IsString(v) && !std::strcmp(v->valuestring,want));
}
int main(){
    cubean::Core c;c.started=1000;c.session=2;c.running=true;c.lastRx=201000;
    uint64_t now=c.lastRx;c.temp=194;c.ror=6.25f;c.heat=30;c.fan=60;c.drum=2;
    c.beans="A";c.weight=200;c.events[cubean::Dry]=150;
    c.samples[0]={185,192,8,40,60};c.count=1;
    Panel p;p.toggle();p.request(c,now);
    auto& r=p.reading;r.updated=r.lastPop=now;r.ready=true;r.pops=2;r.needed=6;r.level=-28;
    pressure={now,-90};
    auto verify=[&](const char* label,bool pending=false){
        auto j=cJSON_CreateObject();webStatus(j,p,c,now,"test",true);
        auto fc=field(j,"firstCrack"),x=field(fc,"context");
        assert(x && num(x,"btC")==194 && num(x,"rorChangeCMin")==-1.75);
        assert(num(x,"sinceDrySec")==50 && num(x,"pressurePa")==-90);
        assert(num(x,"pops")== (pending?5:2) && num(x,"requiredPops")== (pending?5:6));
        eq(x,"support",label);
        assert(bool(field(fc,"key"))==pending);
        rsp::View v;v.reading.ag10=723;v.reading.crack=5;v.state="stale";
        opticalContext(j,v);assert(!field(x,"agtron"));
        v.state="live";v.testing=true;opticalContext(j,v);assert(!field(x,"agtron"));
        v.testing=false;opticalContext(j,v);
        assert(num(x,"agtron")==72.3 && num(x,"opticalCrack")==5);
        cJSON_Delete(j);
        assert(c.heat==30 && !c.cooling && c.events[cubean::FCs]<0);
    };
    verify("audio_only");
    for(int i=0;i<2;i++)history.add(Example::make("a",195,195));
    verify("audio_only");history.add(Example::make("a",195,196));verify("near_typical");
    r.first=197000;r.alert=199000;r.alertPops=5;verify("near_typical",true);
    assert(gauge(p,c,now,true).pops==5);r.alert=0;
    c.temp=187;assert(!strcmp(context(p,c,now,true,history.estimate(c)).support,"early_for_history"));
    c.temp=202;assert(!strcmp(context(p,c,now,true,history.estimate(c)).support,"above_typical"));
    c.temp=194;
    assert(!strcmp(context(p,c,now,true,{195,4,true,false}).support,"audio_only"));
    assert(!strcmp(context(p,c,now,true,{0,4,false,true}).support,"audio_only"));
    c.ror=NAN;assert(!strcmp(context(p,c,now,true,history.estimate(c)).support,"unstable_ror"));c.ror=6.25f;
    c.fan+=4;p.request(c,now);assert(!p.driveChanged);
    c.fan++;p.request(c,now);verify("drive_change");
    r.clipped=true;verify("check_mic");r.clipped=false;
    r.updated=now-1000;assert(!context(p,c,now,true,{}).hasAudio);
    assert(!context(p,c,now,false,{}).hasAudio);
    assert(!context(p,c,now+3001,true,{}).valid);
    c.samples[0].sec=184;assert(!std::isfinite(context(p,c,now,true,{}).rorChange));
    assert(pressure.read(now+449,c.started)==-90 && pressure.read(now+450,c.started)==9999);
    assert(pressure.read(now,now+1)==9999);
    pressure={now,9999};assert(pressure.read(now,0)==9999);
    pressure={now,-2001};assert(pressure.read(now,0)==9999);
    for(bool rec:{false,true}){
        Panel m;m.toggle();c.events[cubean::FCs]=-1;
        auto q=m.request(c,now,rec);assert(q.eligible);
        c.events[cubean::FCs]=200;m.batch.mark=200000;
        assert(m.scoring(c,now));
        Reading after;after.alert=200300;after.first=199900;after.trial.at[1]=200300;
        m.publish(q,after,0,c,now,rec);assert(!m.suggested(c,now) && m.reading.alert==200300);
        assert(m.batch.at[1]==200300 && !m.batch.loss(1));
        assert(!m.scoring(c,now+4000));assert(!context(m,c,now,true,{}).valid);
        m.excluded=true;assert(!m.scoring(c,now));
    }
    // Exercise the real writer, including a filter-only change within 250 ms.
    char tmp[]="/tmp/fc10-test-XXXXXX";assert(mkdtemp(tmp));
    const std::string path=std::string(tmp)+"/roast_01234567";
    roast_audio::Writer w;assert(!w.begin(path,32000000));
    roast_audio::Block b{};b.bt=191;b.heat=30;b.fan=60;b.drum=2;b.filter=5;b.ror=5.5f;b.pressurePa=-112;
    assert(!w.writeBlock(b));b.ms=4;b.filter=3;b.pressurePa=9999;b.ror=NAN;
    assert(!w.writeBlock(b));roast_audio::Marks end;end.end=8;assert(!w.end(end));
    std::ifstream f(path+"_fc.csv");std::string line;int sample=0;
    while(std::getline(f,line))if(line.find(",SAMPLE,")!=std::string::npos){
        assert(std::count(line.begin(),line.end(),',')==17);
        assert(line.substr(line.find(",2,0,")+5)==(sample?",,,,,,,,3,,":",,,,,,,,5,5.50,-112"));++sample;
    }
    assert(sample==2);unlink((path+"_fc.csv").c_str());unlink((path+".wav").c_str());rmdir(tmp);
    ReplayRows rows;c.filter=5;
    std::vector<Row> events={{0,0,190,60,2,0},{4,0,190,60,2,0,3}};
    rows.advance(events,0,c,now);assert(c.filter==5);rows.advance(events,4,c,now);assert(c.filter==3);
}
