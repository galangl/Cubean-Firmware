#pragma once
#include "crack_detector.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace roast_audio {
using Feature=std::array<int8_t,7>;
// The optional, bounded, non-executable profile contains examples only.
// It can write comparison rows to the recording, never a control or FC mark.
struct Profile {
    static constexpr int maxEach=64, minEach=8;
    Feature ref[2][maxEach]{};
    int count[2]{};
    bool valid=false, invalid=false;
    bool load(FILE* file){
        count[0]=count[1]=0;valid=false;invalid=file!=nullptr;
        if(!file)return false;
        char s[60];
        if(!fgets(s,sizeof s,file) || strcmp(s,"CUBEAN_FC2_7\n")!=0)return false;
        while(fgets(s,sizeof s,file)){
            if(!strcmp(s,"END\n")){
                valid=fgetc(file)==EOF && feof(file) && !ferror(file) &&
                      count[0]>=minEach && count[1]>=minEach;
                invalid=!valid;return valid;
            }
            if(s[0]!='0' && s[0]!='1')return false;
            int k=s[0]-'0';
            if(count[k]==maxEach)return false;
            char* p=s+1;
            for(auto& v:ref[k][count[k]]){
                if(*p++!=',')return false;
                char* end=nullptr;long n=strtol(p,&end,10);
                if(end==p || n< -63 || n>63)return false;
                v=int8_t(n);p=end;
            }
            if(strcmp(p,"\n"))return false;
            ++count[k];
        }
        return false;
    }
    // Sum the three nearest squared distances per class. Reject distant
    // and ambiguous sounds. Include neither timestamp nor temperature.
    int distance(const Feature& x,int k) const {
        int a=1000000,b=a,c=a;
        for(int i=0;i<count[k];i++){
            int d=0;
            for(size_t j=0;j<x.size();j++){int delta=x[j]-ref[k][i][j];d+=delta*delta;}
            if(d<a){c=b;b=a;a=d;}else if(d<b){c=b;b=d;}else if(d<c)c=d;
        }
        return a+b+c;
    }
    bool bean(const Feature& x)const{
        if(!valid)return false;
        int yes=distance(x,1),no=distance(x,0);
        return yes<=3*7*64 && 3*yes<2*no;
    }
};
inline Profile profile; // initialized once, before the card becomes ready
} // namespace roast_audio
