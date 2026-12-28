#pragma once
#include <cstdint>
#include <cstring>
namespace obs {
constexpr size_t pixels=800*480, bytes=3*pixels;
// Each tag encodes 1..128 BGR pixels. High bit marks a repeated color.
// Return zero if encoding cannot beat raw, without writing beyond capacity.
inline size_t encode(const uint8_t *in,uint8_t *out,size_t capacity){
 size_t i=0,n=0;
 while(i<pixels){
  const size_t at=i++;
  while(i<pixels && i-at<128 && !memcmp(in+3*at,in+3*i,3)) ++i;
  if(i-at>=2){
   if(n+4>capacity) return 0;
   out[n++]=uint8_t(128+i-at-1);
   memcpy(out+n,in+3*at,3); n+=3;
  }else{
   while(i<pixels && i-at<128){
    if(i+1<pixels && !memcmp(in+3*i,in+3*i+3,3)) break;
    ++i;
   }
   const size_t count=3*(i-at);
   if(n+1+count>capacity) return 0;
   out[n++]=uint8_t(i-at-1);
   memcpy(out+n,in+3*at,count); n+=count;
  }
 }
 return n;
}
}
