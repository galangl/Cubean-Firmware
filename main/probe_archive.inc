// Read-only archive in the existing single SD download worker.
// Only the logger's exact SD-root naming scheme is accepted.
namespace probe_archive {
using recording_files::fileSize;
using recording_files::Kind;
bool valid(const std::string& n){
 if(n.size()<28||n.size()>37||(n.compare(0,6,"probe_")&&n.compare(0,6,"range_"))||
    n[22]!='_'||n.substr(n.size()-4)!=".csv"||n[23]=='0')return false;
 for(size_t i=6;i<22;++i)if(!strchr("0123456789abcdefABCDEF",n[i]))return false;
 for(size_t i=23;i<n.size()-4;++i)if(n[i]<'0'||n[i]>'9')return false;
 return true;
}
std::string blocked(){
 if(probe::state.active||probe::state.stopping)return "Stop the probe log and wait for saving to finish.";
 return recordingBlockLocked();
}
void u16(std::string& b,uint16_t n){b+=char(n);b+=char(n>>8);}
void u32(std::string& b,uint32_t n){u16(b,n);u16(b,n>>16);}
struct ZipEntry {
 std::string name;
 uint32_t size=0,offset=0,crc=0;
 std::string header(bool central)const{
  std::string b;
  u32(b,central?0x02014b50:0x04034b50);
  if(central)u16(b,20);
  u16(b,20);u16(b,8);u16(b,0);u16(b,0);u16(b,33);
  u32(b,central?crc:0);u32(b,central?size:0);u32(b,central?size:0);
  u16(b,name.size());u16(b,0);
  if(central){u16(b,0);u16(b,0);u16(b,0);u32(b,0);u32(b,offset);}
  return b+name;
 }
};
esp_err_t work(httpd_req_t* r,const std::string& query){
 std::string mount,reason;
 {Lock l;mount=sdMount;reason=blocked();}
 if(!reason.empty())return error(r,"409 Conflict",reason.c_str());
 const bool list=query.rfind("archive=",0)==0,zip=query.rfind("bundle=",0)==0;
 const auto start=app_now();
 auto allowed=[&](){Lock l;return blocked().empty()&&app_now()-start<(list?20000:1800000);};
 if(list){
  const auto value=query.substr(8);
  if(value.empty()||value.size()>7||value.find_first_not_of("0123456789")!=std::string::npos)
   return error(r,"400 Bad Request","Invalid cursor.");
  const unsigned from=unsigned(strtoul(value.c_str(),nullptr,10));
  DIR* dir=opendir(mount.c_str());
  if(!dir)return error(r,"503 Service Unavailable","Cannot open the SD card.");
  auto* j=cJSON_CreateObject();auto* files=cJSON_AddArrayToObject(j,"sessions");
  unsigned count=0,cursor=0;bool more=false,ok=true;
  for(;;){
   if((cursor%16)==0){vTaskDelay(1);if(!allowed()){ok=false;break;}}
   errno=0;auto* e=readdir(dir);
   if(!e){ok=errno==0;break;}
   ++cursor;if(cursor<=from)continue;
   std::string name=e->d_name;
   if(!valid(name))continue;
   const auto tail=name.substr(6);
   const auto p=fileSize(mount+"/probe_"+tail,Kind::Csv);
   if(name[0]=='r'&&p)continue;
   const auto t=fileSize(mount+"/range_"+tail,Kind::Csv);
   if(!p&&!t)continue;
   auto* item=cJSON_CreateObject();
   cJSON_AddStringToObject(item,"id",tail.substr(0,tail.size()-4).c_str());
   number(item,"probe",p);number(item,"range",t);cJSON_AddItemToArray(files,item);
   if(++count==24){more=true;break;}
  }
  closedir(dir);
  if(!ok){cJSON_Delete(j);return error(r,"409 Conflict","Scan interrupted. Refresh when idle.");}
  number(j,"next",more?cursor:0);return json(r,j);
 }
 const auto name=query.substr(zip?7:4);
 if(!valid(name)||(zip&&name[0]!='p'))return error(r,"400 Bad Request","Invalid calibration file.");
 const auto tail=name.substr(6);
 ZipEntry entries[2]={{name},{"range_"+tail}};
 const unsigned n=zip?2:1;
 for(unsigned i=0;i<n;i++){
  entries[i].size=fileSize(mount+"/"+entries[i].name,Kind::Csv);
  if(!entries[i].size)return error(r,"404 Not Found","CSV missing or empty. Refresh the SD list.");
 }
 const std::string download=zip?"calibration_"+tail.substr(0,tail.size()-4)+".zip":name;
 const std::string disposition="attachment; filename=\""+download+"\"";
 httpd_resp_set_type(r,zip?"application/zip":"text/csv");
 httpd_resp_set_hdr(r,"Content-Disposition",disposition.c_str());
 httpd_resp_set_hdr(r,"Cache-Control","no-store");
 httpd_resp_set_hdr(r,"X-Content-Type-Options","nosniff");
 uint32_t pos=0;
 auto send=[&](const char* data,size_t len){
  if(!allowed()||httpd_resp_send_chunk(r,data,len)!=ESP_OK)return false;
  pos+=len;vTaskDelay(1);return true;
 };
 auto emit=[&](const std::string& b){return send(b.data(),b.size());};
 std::string central;
 for(unsigned i=0;i<n;++i){
  auto& item=entries[i];item.offset=pos;
  FILE* f=fopen((mount+"/"+item.name).c_str(),"rb");
  if(!f)return ESP_FAIL;
  uint32_t crc=0xffffffffu;
  bool ok=(!zip||emit(item.header(false)))&&recording_files::stream(f,item.size,allowed,[&](const char* data,size_t len){
   if(zip)for(size_t k=0;k<len;k++){
    crc^=uint8_t(data[k]);
    for(int b=0;b<8;b++)crc=(crc>>1)^((crc&1)?0xedb88320u:0u);
   }
   return send(data,len);
  });
  fclose(f);if(!ok)return ESP_FAIL;
  if(zip){
   item.crc=~crc;std::string desc;u32(desc,0x08074b50);u32(desc,item.crc);u32(desc,item.size);u32(desc,item.size);
   if(!emit(desc))return ESP_FAIL;
   central+=item.header(true);
  }
 }
 if(zip){
  std::string end;u32(end,0x06054b50);u16(end,0);u16(end,0);u16(end,n);u16(end,n);
  u32(end,central.size());u32(end,pos);u16(end,0);
  if(!emit(central)||!emit(end))return ESP_FAIL;
 }
 return httpd_resp_send_chunk(r,nullptr,0);
}
}
