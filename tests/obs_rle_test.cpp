#include "obs_rle.hpp"
#include <algorithm>
#include <vector>
#include <cassert>
#include <cstdio>
int main(){
 std::vector<uint8_t> in(obs::bytes),packed(obs::bytes),out;
 for(int test=0;test<3;test++){
  for(size_t i=0;i<in.size();i++) in[i]=test==0?0:test==1?(i%401<250?i%3:i%253):i%251;
  size_t n=obs::encode(in.data(),packed.data(),obs::bytes-1);
  if(test==2){assert(!n);continue;}
  assert(n);
  out.clear();
  for(size_t j=0;j<n;){
   int tag=packed.at(j++),count=(tag&127)+1;
   for(int i=0;i<count;i++)for(int k=0;k<3;k++)out.push_back(packed.at(j+(tag>=128?0:i*3)+k));
   j+=tag>=128?3:count*3;
  }
  assert(out==in);
  printf("RLE fixture %d: %zu bytes\n",test,n);
 }
}