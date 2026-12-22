#pragma once
#include <cstdint>
#include <cstdio>
#include <algorithm>
namespace crack {
// Prospective replay. Each column is the first cluster decision at a fixed
// sensitivity on the same PCM. A manual onset is a weak timing reference.
struct Trial {
    uint32_t at[3]{}, mark=0, rejected=0;
    int loss(int i) const {
        if(rejected & (1u<<i))return 3;
        if(!mark)return 0;
        if(!at[i])return 2;
        if(at[i]+12000<mark)return 3;
        return at[i]>mark+3000?2:0;
    }
};
struct Book {
    uint32_t magic=0x46434c31, count=0;
    Trial rows[12]{};
    uint32_t check=0;
    uint32_t checksum()const{
        uint32_t h=2166136261u;
        auto p=reinterpret_cast<const unsigned char*>(this);
        for(size_t i=0;i<sizeof(Book)-4;i++)h=(h^p[i])*16777619u;
        return h;
    }
    bool valid()const{return magic==0x46434c31 && count<=12 && check==checksum();}
    void add(Trial t){
        if(count==12){for(int i=1;i<12;i++)rows[i-1]=rows[i];--count;}
        rows[count++]=t;
        check=checksum();
    }
    int choose()const{
        if(count<4)return 1;
        int best=1, gain=1;
        for(int k:{0,2}){
            int wins=0,marks=0;
            bool worse=false;
            for(unsigned i=0;i<count;i++){
                const auto& r=rows[i];
                marks+=r.mark!=0;
                wins+=r.loss(k)<r.loss(1);
                worse|=r.loss(k)>r.loss(1);
            }
            if(!worse && marks>=2 && wins>gain){gain=wins;best=k;}
        }
        return best;
    }
};
inline Book book;
inline bool dirty=false,saveError=false;
inline const char* levelName(int k){return k==0?"Sensitive":k==2?"Strict":"Standard";}
inline Book loadBook(){
    Book loaded;
    Book b;
    if(auto f=std::fopen("/sdcard/fclearn.dat","rb")){
        if(std::fread(&b,1,sizeof b,f)==sizeof b && std::fgetc(f)==EOF && b.valid())loaded=b;
        std::fclose(f);
    }
    return loaded;
}
inline bool writeBook(const Book& b){
    auto f=std::fopen("/sdcard/fclearn.dat","wb");
    if(!f)return false;
    bool ok=std::fwrite(&b,1,sizeof b,f)==sizeof b;
    return std::fclose(f)==0 && ok;
}
}
