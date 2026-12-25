#include "../main/crack_monitor.hpp"
#include <cassert>
using namespace crack;
int main(){
 Book b;
 Trial good{{300000,300000,300000},302000,0};
 Trial noise{{220000,220000,0},0,3};
 b.add(good); b.add(good); b.add(noise);assert(b.choose()==1);
 b.add(noise);assert(b.choose()==2 && b.valid());
 b.add({{300000,300000,0},301000,0});assert(b.choose()==1);
 b={};
 for(int i=0;i<18;i++)b.add({{300000,0,0},301000,0});
 assert(b.count==12 && b.choose()==0 && b.valid());
 b.rows[0].mark++;assert(!b.valid());
 Panel p;p.batch=noise;p.batch.rejected=0;p.reject();
 assert(p.batch.rejected==3);p.finish();assert(book.count==1 && dirty);
 p.finish();assert(book.count==1);
 Stream s; Request req{Mode::Roast,1,1,0,false,1};
 int16_t pcm[frames*2]{};
 for(int i=0;i<frames;i++)pcm[i*2]=(i%5)*13;
 for(unsigned t=15000;t<22000;t+=4){
  req.eligible=t>=19000;
  pcm[70]=(t%1600==0||t%1600==400||t%1600==1000)?16000:0;
  s.input(req,t,0,pcm);
  if(!req.eligible)assert(!s.value.alert && !s.value.pops);
 }
 assert(s.value.alert>=19000 && s.value.trial.at[1]==s.value.alert);
 // A touch masks its own sound. It does not withdraw a published alert.
 s.input(req,22000,1,pcm);assert(s.value.alert);
 // Dismiss (a new revision) does.
 ++req.revision;s.input(req,22004,1,pcm);assert(!s.value.alert);
}
