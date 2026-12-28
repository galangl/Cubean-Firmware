#include "obs_pair.hpp"
#include <cassert>
#include <vector>
int main(){
 uint8_t b[4127],key[16]{};
 for(size_t offset: {0u,4065u,4095u,4096u,8192u}){
  std::vector<uint8_t> image(offset+32);
  auto read=[&](size_t i,uint8_t *p,size_t n){assert(i+n<=image.size()); memcpy(p,image.data()+i,n); return true;};
  memcpy(image.data()+offset,"CUBEAN-LMK-SLOT:UNPAIRED-000000",32);
  assert(!obs_pair::recover(read,image.size(),b,key));
  for(int j=0;j<16;++j)image[offset+16+j]=j;
  assert(obs_pair::recover(read,image.size(),b,key));
  assert(!memcmp(key,image.data()+offset+16,16));
  assert(!obs_pair::recover(read,image.size()-1,b,key));
  image.resize(offset+64);
  memcpy(image.data()+offset+32,image.data()+offset,32);
  assert(!obs_pair::recover(read,image.size(),b,key));
 }
}