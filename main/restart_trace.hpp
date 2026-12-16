#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace cubean::restart {
// Plain, fixed-size data: no allocations or constructors in retained memory.
constexpr uint32_t Magic=0x43525431, CrashMagic=0x43524331, Schema=1;
constexpr size_t ActionCount=8;
struct Snapshot {
 uint64_t uptimeMs;
 uint32_t session,elapsed,samples,freeHeap,minFreeHeap,freeInternal,minFreeInternal,largestInternal;
 float temperature;
 uint8_t heat,fan,drum,cooling,running,pid,fault,owner;
 uint32_t reserved;
};
struct Action { uint64_t uptimeMs; char label[48]; uint8_t source,stage; uint8_t reserved[6]; };
struct Record {
 uint32_t magic,schema,sequence,count;
 char firmware[32];
 Snapshot snapshot;
 Action actions[ActionCount];
 uint32_t reserved;
 uint32_t checksum;
};
struct Store { Record slots[2]; };
struct Crash {
 uint32_t magic,schema,reason,traceAvailable;
 Record trace;
 uint32_t reserved;
 uint32_t checksum;
};
static_assert(std::is_trivially_default_constructible_v<Store> && std::is_trivially_copyable_v<Store> && sizeof(Store)<2048);
static_assert(offsetof(Record,checksum)+sizeof(uint32_t)==sizeof(Record));
static_assert(offsetof(Crash,checksum)+sizeof(uint32_t)==sizeof(Crash));
inline uint32_t hash(const void*data,size_t n){
 auto*p=static_cast<const uint8_t*>(data);uint32_t h=2166136261u;
 for(size_t i=0;i<n;i++)h=(h^p[i])*16777619u;
 return h;
}
inline void seal(Record&r){r.magic=Magic;r.schema=Schema;r.checksum=hash(&r,offsetof(Record,checksum));}
inline bool valid(const Record&r){
 if(r.magic!=Magic||r.schema!=Schema||r.count>ActionCount||r.firmware[31])return false;
 for(size_t i=0;i<r.count;i++)if(r.actions[i].label[47])return false;
 return r.checksum==hash(&r,offsetof(Record,checksum));
}
inline int latest(const Store&s){
 bool a=valid(s.slots[0]),b=valid(s.slots[1]);
 if(!a)return b?1:-1;
 if(!b)return 0;
 return int32_t(s.slots[1].sequence-s.slots[0].sequence)>0?1:0;
}
// The previous slot stays valid if reset interrupts this publication.
// Caller serializes writers and readers; publish the magic word last.
inline void commit(Store&s,Record &r){
 int old=latest(s),next=old<0?0:1-old;
 r.sequence=old<0?1:s.slots[old].sequence+1;seal(r);
 s.slots[next].magic=0;
 std::memcpy(reinterpret_cast<uint8_t*>(&s.slots[next])+sizeof(uint32_t),
             reinterpret_cast<const uint8_t*>(&r)+sizeof(uint32_t),sizeof r-sizeof(uint32_t));
 __sync_synchronize();s.slots[next].magic=Magic;
}
inline void append(Record&r,const char*label,uint8_t source,uint8_t stage,uint64_t now){
 if(r.count==ActionCount){std::memmove(r.actions,r.actions+1,sizeof(Action)*(ActionCount-1));--r.count;}
 auto&a=r.actions[r.count++];std::memset(&a,0,sizeof a);a.uptimeMs=now;a.source=source;a.stage=stage;
 for(size_t i=0;i<sizeof a.label-1&&label[i];i++)a.label[i]=label[i]>=32&&label[i]<127?label[i]:' ';
}
inline void seal(Crash&c){c.magic=CrashMagic;c.schema=Schema;c.checksum=hash(&c,offsetof(Crash,checksum));}
inline bool valid(const Crash&c){return c.magic==CrashMagic&&c.schema==Schema&&c.reason<=15&&c.traceAvailable<=1&&(!c.traceAvailable||valid(c.trace))&&c.checksum==hash(&c,offsetof(Crash,checksum));}
}
