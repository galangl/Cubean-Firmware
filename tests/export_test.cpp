#include "../main/roast_file.hpp"
#include <cassert>
int main(int argc,char**argv){
 std::vector<cubean::LogRow> r;
 r.push_back({1,0,196.4f,NAN,50,60,2,false,cubean::Charge,false});
 for(int i=1;i<=600;i++)r.push_back({1,uint32_t(i),i==20?NAN:float(100+i*.16),6,50,60,2,false,i==240?cubean::Dry:i==500?cubean::FCs:-1,false});
 r.push_back({1,600,196,5,0,100,2,true,cubean::Drop,true});
 FILE*f=fopen(argc>1?argv[1]:"sample_artisan.json","w");assert(f);assert(cubean::writeArtisan(f,r));assert(fclose(f)==0);
 cubean::Core c;c.temp=170;c.lastRx=1000;
 assert(c.command("PID;ON",cubean::Source::Local,1000).empty());
 for(int i=2;i<20;i++){c.lastRx=i*1000;c.tick(i*1000);assert(c.heat<=70);}
 c.command("PID;MAX;10",cubean::Source::Local,19000);c.lastRx=20000;c.tick(20000);assert(c.heat<=10);
 c.tick(24000);assert(c.fault&&!c.pid&&c.heat==0&&c.cooling);
 c.lastRx=25000;c.tick(25000);assert(!c.pid&&!c.heat);
}
