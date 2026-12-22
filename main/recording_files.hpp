#pragma once
// Read-only access to the recorder's existing SD-root files. No controls or writes.
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <dirent.h>
#include <string>
#include <sys/stat.h>
#include <vector>

namespace recording_files {
constexpr size_t MaxFiles=100, MaxDirectoryEntries=4096;
constexpr uint64_t MaxWavBytes=44+uint64_t(3602000)*96;
enum class Kind { None, Wav, Csv, Json };
inline Kind kind(const std::string& name) {
    if(name.size()<18 || name.compare(0,6,"roast_"))return Kind::None;
    for(size_t i=6;i<14;i++){
        const char c=name[i];
        if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F')))return Kind::None;
    }
    const auto suffix=name.substr(14);
    return suffix==".wav"?Kind::Wav:suffix=="_fc.csv"?Kind::Csv:
           suffix==".json"?Kind::Json:Kind::None;
}
inline uint64_t limit(Kind k) {
    return k==Kind::Wav?MaxWavBytes:k==Kind::Csv?32*1024*1024:4*1024*1024;
}
inline uint64_t fileSize(const std::string& path,Kind k,time_t* modified=nullptr) {
    struct stat s{};
    if(stat(path.c_str(),&s)!=0 || !S_ISREG(s.st_mode) || s.st_size<=0 ||
       uint64_t(s.st_size)>limit(k))return 0;
    if(modified)*modified=s.st_mtime;
    return uint64_t(s.st_size);
}
struct Entry {
    std::string name;
    uint64_t bytes=0,csvBytes=0,jsonBytes=0;
    time_t modified=0;
    uint32_t durationMs=0;
    bool validWav=false,complete=false;
};
inline uint32_t le32(const unsigned char* p) {
    return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);
}
inline bool completeCsv(const std::string& path,uint32_t ms) {
    FILE* f=fopen(path.c_str(),"rb");if(!f)return false;
    char tail[256]{};
    bool ok=fseek(f,0,SEEK_END)==0;
    long end=ok?ftell(f):-1;
    if(end<=0 || fseek(f,std::max(0L,end-255),SEEK_SET)!=0){fclose(f);return false;}
    size_t n=fread(tail,1,sizeof tail-1,f);ok=!ferror(f);fclose(f);
    if(!ok || !n || tail[n-1]!='\n')return false;
    std::string text(tail,n);
    const std::string footer="\n"+std::to_string(ms)+",COMPLETE,,,,,0\n";
    return text.size()>=footer.size() && text.compare(text.size()-footer.size(),footer.size(),footer)==0;
}
inline void inspect(const std::string& mount,Entry& e) {
    const std::string base=mount+"/"+e.name.substr(0,14);
    e.csvBytes=fileSize(base+"_fc.csv",Kind::Csv);
    e.jsonBytes=fileSize(base+".json",Kind::Json);
    FILE* f=fopen((base+".wav").c_str(),"rb");if(!f)return;
    unsigned char h[44]{};
    const bool read=fread(h,1,sizeof h,f)==sizeof h && !ferror(f);fclose(f);
    e.validWav=read && !memcmp(h,"RIFF",4) && !memcmp(h+8,"WAVEfmt ",8) &&
        le32(h+16)==16 && h[20]==1 && h[21]==0 && h[22]==1 && h[23]==0 &&
        le32(h+24)==48000 && le32(h+28)==96000 && h[32]==2 && h[33]==0 &&
        h[34]==16 && h[35]==0 && !memcmp(h+36,"data",4) &&
        uint64_t(le32(h+4))+8==e.bytes && uint64_t(le32(h+40))+44==e.bytes;
    if(e.validWav){
        e.durationMs=le32(h+40)/96;
        e.complete=e.csvBytes && le32(h+40)%96==0 && completeCsv(base+"_fc.csv",e.durationMs);
    }
}
enum class Result { Ok, Unavailable, Interrupted };
// Bounded memory, bounded directory work, and a caller-supplied yield/cancel check.
template<class Continue>
Result list(const std::string& mount,const std::string& latest,std::vector<Entry>& out,
            bool& truncated,Continue proceed) {
    out.clear();truncated=false;
    DIR* d=opendir(mount.c_str());if(!d)return Result::Unavailable;
    auto newer=[&](const Entry& a,const Entry& b){
        if((a.name==latest)!=(b.name==latest))return a.name==latest;
        return a.modified!=b.modified?a.modified>b.modified:a.name>b.name;
    };
    // The current boot's last recording wins even if directory enumeration is capped.
    if(kind(latest)==Kind::Wav){
        Entry e;e.name=latest;e.bytes=fileSize(mount+"/"+latest,Kind::Wav,&e.modified);
        if(e.bytes)out.push_back(e);
    }
    Result result=Result::Ok;size_t scanned=0;
    for(;;){
        if(!proceed()){result=Result::Interrupted;break;}
        errno=0;auto* item=readdir(d);
        if(!item){if(errno)result=Result::Unavailable;break;}
        if(++scanned>MaxDirectoryEntries){truncated=true;break;}
        std::string name=item->d_name;
        if(name==latest || kind(name)!=Kind::Wav)continue;
        Entry e;e.name=name;e.bytes=fileSize(mount+"/"+name,Kind::Wav,&e.modified);
        if(!e.bytes)continue;
        out.push_back(e);
        if(out.size()>MaxFiles){std::sort(out.begin(),out.end(),newer);out.pop_back();truncated=true;}
    }
    closedir(d);
    if(result!=Result::Ok)return result;
    std::sort(out.begin(),out.end(),newer);
    for(auto& e:out){if(!proceed())return Result::Interrupted;inspect(mount,e);}
    return Result::Ok;
}
// No successful terminator after cancellation, a short read or a send failure.
template<class Continue,class Send>
bool stream(FILE* f,uint64_t bytes,Continue proceed,Send send) {
    std::array<char,4096> buffer{};
    uint64_t sent=0;
    while(sent<bytes){
        if(!proceed())return false;
        const size_t wanted=size_t(std::min<uint64_t>(buffer.size(),bytes-sent));
        const size_t got=fread(buffer.data(),1,wanted,f);
        if(got!=wanted || ferror(f) || !proceed() || !send(buffer.data(),got))return false;
        sent+=got;
    }
    return proceed() && fgetc(f)==EOF && !ferror(f);
}
} // namespace recording_files
