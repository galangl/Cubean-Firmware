#pragma once
// General JSON storage. Only the separate graph reader interprets Cubean rows.
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace roast_files {
constexpr size_t MaxBytes=512*1024, MaxName=72, MaxFiles=100;
constexpr const char *Folder="/roast_files";
struct Entry { std::string name; size_t bytes; };
inline std::string fold(std::string s) {
    for (char &c:s) if(c>='A'&&c<='Z') c+='a'-'A';
    return s;
}
inline bool validName(const std::string &s) {
    auto alnum=[](char c){return (c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9');};
    if(s.size()<6 || s.size()>MaxName || !alnum(s[0]) ||
       fold(s.substr(s.size()-5))!=".json" || s.find("..")!=s.npos) return false;
    for(char c:s) if(!alnum(c)&&c!='_'&&c!='-'&&c!='.') return false;
    auto b=fold(s.substr(0,s.find('.')));
    return b!="con"&&b!="prn"&&b!="aux"&&b!="nul"&&
        !(b.size()==4&&(b.substr(0,3)=="com"||b.substr(0,3)=="lpt")&&b[3]>='0'&&b[3]<='9');
}

// Validate the JSON syntax without building an unbounded in-memory tree.
// This also bounds work on files supplied on a card without the web app.
class Document {
    std::string_view s;
    size_t i=0, items=0;
    char peek() const {return i<s.size()?s[i]:0;}
    bool eat(char c){if(peek()!=c)return false; ++i;return true;}
    void ws(){while(eat(' ')||eat('\t')||eat('\r')||eat('\n')){}}
    bool digits(){
        size_t start=i;
        while(peek()>='0'&&peek()<='9') ++i;
        return i>start;
    }
    int hex4(){
        int v=0;
        for(int k=0;k<4;++k){
            char c=peek();
            if(c>='0'&&c<='9') v=v*16+c-'0';
            else if(c>='a'&&c<='f') v=v*16+10+c-'a';
            else if(c>='A'&&c<='F') v=v*16+10+c-'A';
            else return -1;
            ++i;
        }
        return v;
    }
    bool quoted(){
        if(!eat('"')) return false;
        while(!eat('"')){
            unsigned c=static_cast<unsigned char>(peek());
            if(c<32) return false;
            ++i;
            if(c=='\\'){
                if(eat('u')){
                    int u=hex4();
                    if(u<=0 || (u>=0xdc00&&u<=0xdfff)) return false;
                    if(u>=0xd800&&u<=0xdbff){
                        if(!eat('\\')||!eat('u')) return false;
                        int v=hex4(); if(v<0xdc00||v>0xdfff)return false;
                    }
                }else{
                    if(!peek()||!strchr("\"\\/bfnrt",peek())) return false;
                    ++i;
                }
            }else if(c>=128){
                if(c<194||c>244)return false;
                int n=c<224?1:c<240?2:3;
                auto d=static_cast<unsigned char>(peek());
                if((c==224&&d<160)||(c==237&&d>=160)||(c==240&&d<144)||(c==244&&d>=144))return false;
                while(n--){if((peek()&0xc0)!=0x80)return false; ++i;}
            }
        }
        return true;
    }
    bool value(unsigned depth){
        if(depth>12||++items>80000)return false;
        ws();
        bool obj=peek()=='{';
        if(obj||peek()=='['){
            ++i; ws(); char end=obj?'}':']';
            if(eat(end))return true;
            do{
                ws();
                if(obj){if(!quoted())return false;ws();if(!eat(':'))return false;}
                if(!value(depth+1))return false;
                ws();
            }while(eat(','));
            return eat(end);
        }
        if(peek()=='"')return quoted();
        for(auto word:{"true","false","null"}){
            size_t n=strlen(word);
            if(s.substr(i,n)==word){i+=n;return true;}
        }
        size_t start=i;
        eat('-');
        if(!eat('0')&&!digits())return false;
        if(eat('.')&&!digits())return false;
        if(eat('e')||eat('E')){
            if(!eat('+'))eat('-');
            if(!digits())return false;
        }
        return i-start<=64;
    }
public:
    explicit Document(std::string_view text):s(text){}
    bool valid(){
        if(s.empty()||s.size()>MaxBytes)return false;
        if(s.substr(0,3)=="\xef\xbb\xbf")i=3;
        ws();
        if((peek()!='{'&&peek()!='[')||!value(0))return false;
        ws();return i==s.size();
    }
};

inline bool list(const std::string &mount, std::vector<Entry> &out){
    out.clear();
    auto dir=mount+Folder;
    DIR *d=opendir(dir.c_str());
    if(!d)return errno==ENOENT;
    bool ok=true;
    for(;;){
        errno=0;
        auto *e=readdir(d);
        if(!e){ok=errno==0;break;}
        std::string name=e->d_name;
        if(!validName(name))continue;
        struct stat st{};
        if(stat((dir+"/"+name).c_str(),&st)!=0){ok=false;break;}
        if(S_ISREG(st.st_mode)){
            if(out.size()==MaxFiles){ok=false;break;}
            out.push_back({name,size_t(st.st_size)});
        }
    }
    if(closedir(d)!=0)ok=false;
    std::sort(out.begin(),out.end(),[](const Entry&a,const Entry&b){return a.name<b.name;});
    return ok;
}
inline bool equal(const std::string &path, std::string_view body){
    auto *f=fopen(path.c_str(),"rb");
    if(!f)return false;
    char buf[1024];
    while(!body.empty()){
        size_t n=std::min(sizeof(buf),body.size());
        if(fread(buf,1,n,f)!=n||memcmp(buf,body.data(),n))break;
        body.remove_prefix(n);
    }
    bool ok=body.empty() && fgetc(f)==EOF && !ferror(f);
    return fclose(f)==0 && ok;
}
enum class Result { Created, Duplicate, Conflict, Invalid, Full, Error };
// HTTP server serializes all writers. FAT f_rename also rejects existing names.
inline Result save(const std::string &mount, std::string &name, std::string_view body,
                   unsigned nonce, std::vector<Entry>&entries){
    if(!validName(name)||!Document(body).valid())return Result::Invalid;
    auto dir=mount+Folder;
    if(mkdir(dir.c_str(),0755)&&errno!=EEXIST)return Result::Error;
    if(!list(mount,entries))return Result::Error;
    for(auto &e:entries)if(fold(name)==fold(e.name)){
        if(e.bytes!=body.size()||!equal(dir+"/"+e.name,body))return Result::Conflict;
        name=e.name;return Result::Duplicate;
    }
    if(entries.size()>=MaxFiles)return Result::Full;
    std::string finalPath=dir+"/"+name;
    std::string tmp=dir+"/upload_"+std::to_string(nonce)+".part";
    int fd=open(tmp.c_str(),O_WRONLY|O_CREAT|O_EXCL,0644);
    if(fd<0)return Result::Error;
    size_t n=0;
    while(n<body.size()){
        auto w=write(fd,body.data()+n,std::min(size_t(8192),body.size()-n));
        if(w<=0)break;
        n+=size_t(w);
    }
    bool ok=n==body.size()&&fsync(fd)==0;
    if(close(fd))ok=false;
    struct stat st{};
    if(!ok||!equal(tmp,body)||stat(finalPath.c_str(),&st)==0||errno!=ENOENT||
       rename(tmp.c_str(),finalPath.c_str())!=0){
        unlink(tmp.c_str());return Result::Error;
    }
    entries.push_back({name,body.size()});
    std::sort(entries.begin(),entries.end(),[](const Entry&a,const Entry&b){return a.name<b.name;});
    return Result::Created;
}
} // namespace roast_files
