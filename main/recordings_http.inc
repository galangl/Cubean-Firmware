// Included after the HTTP helpers. One background reader leaves the HTTP/WebSocket
// task free. It never reserves, changes or waits on roaster controls during SD I/O.
std::atomic<bool> recordingTransfer{false};
const char* recordingBlockLocked() {
  if(!sdReady)return "Insert an SD card in the touchscreen.";
  if(changingNetwork || core.maintenance)return "Wait for the update or network change to finish.";
  if(roast_audio::capture.pending())return "Wait for the recording to show Saved to SD.";
  if(core.running)return "Finish the roast before downloading recordings.";
  if(core.heat || core.pid || core.assist.calBusy())return "Finish heating or calibration before downloading recordings.";
  return "";
}
#include "probe_archive.inc"
#include "fc_preview.hpp"
void recordingStatus(cJSON* parent) { // Caller holds coreMutex.
  auto* j=cJSON_AddObjectToObject(parent,"roastAudio");
  const auto& rec=roast_audio::capture;
  const char* phase="off";
  switch(rec.phase){
    case roast_audio::Phase::Armed:phase="armed";break;
    case roast_audio::Phase::Recording:phase="recording";break;
    case roast_audio::Phase::Closing:phase="saving";break;
    case roast_audio::Phase::Saved:phase="saved";break;
    case roast_audio::Phase::Error:phase="error";break;
    default:break;
  }
  cJSON_AddStringToObject(j,"phase",phase);
  cJSON_AddStringToObject(j,"name",rec.name);
  cJSON_AddStringToObject(j,"error",rec.marks.error?rec.marks.error:"");
  cJSON_AddStringToObject(j,"blocked",recordingBlockLocked());
  boolean(j,"available",!*recordingBlockLocked());
  boolean(j,"transferring",recordingTransfer.load());
}
esp_err_t recordingsWork(httpd_req_t* r) {
  using namespace recording_files;
  char query[64]{},filename[24]{};
  const bool single=httpd_req_get_url_query_len(r)>0;
  if(single && httpd_req_get_url_query_str(r,query,sizeof query)==ESP_OK &&
      (!strncmp(query,"archive=",8)||!strncmp(query,"csv=",4)||!strncmp(query,"bundle=",7)))
    return probe_archive::work(r,query);
  unsigned second=0;
  const bool preview=single && strstr(query,"&clip=")!=nullptr;
  if(preview){
    const char* t=strstr(query,"&clip=")+6;
    if(!*t || strlen(t)>4)return error(r,"400 Bad Request","Invalid clip start.");
    for(;*t;t++){
      if(*t<'0'||*t>'9')return error(r,"400 Bad Request","Invalid clip start.");
      second=second*10+unsigned(*t-'0');
    }
  }
  if(single && (httpd_req_get_url_query_str(r,query,sizeof query)!=ESP_OK ||
      httpd_query_key_value(query,"name",filename,sizeof filename)!=ESP_OK ||
      kind(filename)==Kind::None || (preview && kind(filename)!=Kind::Wav) ||
      std::string(query)!="name="+std::string(filename)+(preview?"&clip="+std::to_string(second):"")))
    return error(r,"400 Bad Request","Choose a WAV, crack CSV or JSON from Roast recordings.");
  std::string mount,latest,blocked;
  {Lock l;mount=sdMount;latest=roast_audio::capture.name;blocked=recordingBlockLocked();}
  if(!blocked.empty())return error(r,"409 Conflict",blocked.c_str());
  const auto started=app_now();
  const auto allowed=[&](){
    Lock l;
    return !*recordingBlockLocked() && app_now()-started<(single?30*60000:15000);
  };
  unsigned scanChecks=0;
  const auto proceed=[&](){if((++scanChecks%16)==0)vTaskDelay(1);return allowed();};
  if(!single){
    std::vector<Entry> entries;bool truncated=false;
    const auto result=list(mount,latest,entries,truncated,proceed);
    if(result==Result::Interrupted)return error(r,"409 Conflict","Listing stopped. Refresh after the roaster is idle.");
    if(result!=Result::Ok)return error(r,"503 Service Unavailable","Cannot read recordings. Check the SD card.");
    auto* j=cJSON_CreateObject();boolean(j,"sd",true);boolean(j,"truncated",truncated);
    cJSON_AddStringToObject(j,"latest",latest.c_str());
    auto* files=cJSON_AddArrayToObject(j,"files");
    for(const auto& e:entries){
      auto* f=cJSON_CreateObject();
      cJSON_AddStringToObject(f,"name",e.name.c_str());
      number(f,"bytes",e.bytes);number(f,"csvBytes",e.csvBytes);number(f,"jsonBytes",e.jsonBytes);
      boolean(f,"complete",e.complete);boolean(f,"validWav",e.validWav);
      number(f,"seconds",e.validWav?e.durationMs/1000.0:NAN);
      cJSON_AddItemToArray(files,f);
    }
    return json(r,j);
  }
  const std::string name=filename,base=name.substr(0,14),path=mount+"/"+name;
  // Only recorder families can be fetched; arbitrary SD files are never exposed.
  if(!fileSize(mount+"/"+base+".wav",Kind::Wav))
    return error(r,"404 Not Found","Recording not found on the SD card.");
  const Kind type=kind(name);const uint64_t bytes=fileSize(path,type);
  if(!bytes)return error(r,"404 Not Found","Recording file is missing or unavailable.");
  FILE* f=fopen(path.c_str(),"rb");
  if(!f)return error(r,"404 Not Found","Cannot open the recording file.");
  struct stat s{};
  if(fstat(fileno(f),&s)!=0 || !S_ISREG(s.st_mode) || uint64_t(s.st_size)!=bytes || !proceed()){
    fclose(f);return error(r,"409 Conflict","The recording changed or the roaster became busy. Refresh and retry.");
  }
  httpd_resp_set_type(r,type==Kind::Wav?"audio/wav":type==Kind::Csv?"text/csv":"application/json");
  httpd_resp_set_hdr(r,"Cache-Control","no-store");
  httpd_resp_set_hdr(r,"X-Content-Type-Options","nosniff");
  if(preview){
    uint8_t h[44];uint32_t left=0;
    if(!fc_clip::previewHeader(f,bytes,second,h,left)||!allowed()){
      fclose(f);return error(r,"409 Conflict","Select a time within a complete recording while idle.");
    }
    bool ok=httpd_resp_send_chunk(r,reinterpret_cast<const char*>(h),44)==ESP_OK;
    char buffer[4096];
    while(ok && left){
      const auto n=std::min<size_t>(sizeof buffer,left);
      ok=allowed() && fread(buffer,1,n,f)==n && allowed() && httpd_resp_send_chunk(r,buffer,n)==ESP_OK;
      left-=n;
      vTaskDelay(1);
    }
    fclose(f);
    return ok?httpd_resp_send_chunk(r,nullptr,0):ESP_FAIL;
  }
  const std::string disposition="attachment; filename=\""+name+"\"";
  httpd_resp_set_hdr(r,"Content-Disposition",disposition.c_str());
  const bool ok=stream(f,bytes,allowed,[&](const char* data,size_t n){
    const bool sent=httpd_resp_send_chunk(r,data,n)==ESP_OK;
    vTaskDelay(1);return sent;
  });
  fclose(f);
  return ok?httpd_resp_send_chunk(r,nullptr,0):ESP_FAIL;
}
void recordingsWorker(void* context) {
  auto* r=static_cast<httpd_req_t*>(context);
  const esp_err_t result=recordingsWork(r);
  // A truncated transfer must fail in the browser, never appear complete.
  if(result!=ESP_OK)shutdown(httpd_req_to_sockfd(r),SHUT_RDWR);
  httpd_req_async_handler_complete(r);
  recordingTransfer.store(false);
  vTaskDelete(nullptr);
}
esp_err_t recordings(httpd_req_t* r) {
  char site[32]{};
  const bool foreign=httpd_req_get_hdr_value_len(r,"Sec-Fetch-Site") &&
    (httpd_req_get_hdr_value_str(r,"Sec-Fetch-Site",site,sizeof site)!=ESP_OK || !strcmp(site,"cross-site"));
  if(!localRequestAllowed(r)||foreign)return error(r,"403 Forbidden","Open Roast recordings directly on the Cubean dashboard.");
  if(recordingTransfer.exchange(true))return error(r,"429 Too Many Requests","A recording transfer is already in progress. Wait and retry.");
  httpd_req_t* copy=nullptr;
  if(httpd_req_async_handler_begin(r,&copy)!=ESP_OK){
    recordingTransfer.store(false);return error(r,"503 Service Unavailable","Cannot start download. Try again when the connection is free.");
  }
  if(xTaskCreate(recordingsWorker,"roast_download",12288,copy,2,nullptr)!=pdPASS){
    error(copy,"503 Service Unavailable","Not enough memory to start download. Try again.");
    httpd_req_async_handler_complete(copy);recordingTransfer.store(false);
  }
  return ESP_OK;
}
