// Runs on the existing HTTP task. No SD calls while the control mutex is held.
esp_err_t roastFiles(httpd_req_t *r) {
  using namespace roast_files;
  if(!localRequestAllowed(r))
    return error(r,"403 Forbidden","Open Roast Files directly on the screen's dashboard.");
  std::string mount;
  {Lock l; if(sdReady)mount=sdMount;}
  bool single=httpd_req_get_url_query_len(r)>0;
  if(mount.empty()&&single)return error(r,"409 Conflict","No SD card mounted.");
  std::vector<Entry> entries;
  if(!mount.empty()&&!list(mount,entries))
    return error(r,"503 Service Unavailable","Cannot read the Roast Files folder. Check the card and 100-file limit.");
  if(!single){
    auto *j=cJSON_CreateObject();
    boolean(j,"sd",!mount.empty());
    number(j,"maxBytes",MaxBytes); number(j,"capacity",MaxFiles);
    auto *a=cJSON_AddArrayToObject(j,"files");
    for(const auto &e:entries){
      auto *item=cJSON_CreateObject();
      cJSON_AddStringToObject(item,"name",e.name.c_str());number(item,"bytes",e.bytes);
      cJSON_AddItemToArray(a,item);
    }
    return json(r,j);
  }
  char q[128]{}, name[MaxName+1]{};
  if(httpd_req_get_url_query_str(r,q,sizeof q)!=ESP_OK||
     httpd_query_key_value(q,"name",name,sizeof name)!=ESP_OK||!validName(name))
    return error(r,"400 Bad Request","Choose a valid JSON filename.");
  auto it=std::find_if(entries.begin(),entries.end(),[&](const Entry &e){return e.name==name;});
  if(it==entries.end())return error(r,"404 Not Found","File not found in Roast Files.");
  if(it->bytes>MaxBytes)return error(r,"413 Content Too Large","File exceeds 512 KiB.");
  FILE *f=fopen((mount+Folder+"/"+name).c_str(),"rb");
  if(!f)return error(r,"404 Not Found","File unavailable.");
  httpd_resp_set_type(r,"application/json");
  httpd_resp_set_hdr(r,"X-Content-Type-Options","nosniff");
  httpd_resp_set_hdr(r,"Cache-Control","no-store");
  std::string disposition="attachment; filename=\""+it->name+"\"";
  httpd_resp_set_hdr(r,"Content-Disposition",disposition.c_str());
  char buf[2048]; size_t n=0,total=0; esp_err_t status=ESP_OK;
  while((n=fread(buf,1,sizeof buf,f))>0){
    total+=n;
    if(total>it->bytes||(status=httpd_resp_send_chunk(r,buf,n))!=ESP_OK)break;
  }
  bool ok=!ferror(f)&&total==it->bytes&&status==ESP_OK;
  fclose(f);
  return ok?httpd_resp_send_chunk(r,nullptr,0):ESP_FAIL;
}

esp_err_t uploadRoastFile(httpd_req_t *r) {
  using namespace roast_files;
  auto refuse=[r](const char *code,const char *reason){
    httpd_resp_set_hdr(r,"Connection","close");
    error(r,code,reason);
    return ESP_FAIL; // do not drain an untrusted or partial body
  };
  if(!localRequestAllowed(r))return refuse("403 Forbidden","Open the dashboard directly.");
  if(!r->content_len||r->content_len>MaxBytes)return refuse("413 Content Too Large","Choose a file from 1 byte through 512 KiB.");
  char type[64]{},filename[MaxName+1]{},boot[20]{};
  if(httpd_req_get_hdr_value_str(r,"Content-Type",type,sizeof type)!=ESP_OK||
     fold(type)!="application/json"||httpd_req_get_hdr_value_len(r,"Content-Encoding"))
    return refuse("415 Unsupported Media Type","Send raw application/json.");
  if(httpd_req_get_hdr_value_str(r,"X-Cubean-File",filename,sizeof filename)!=ESP_OK||!validName(filename))
    return refuse("400 Bad Request","Invalid JSON filename. Use letters, digits, dots, hyphens or underscores.");
  if(httpd_req_get_hdr_value_str(r,"X-Cubean-Boot",boot,sizeof boot)!=ESP_OK||strcmp(boot,app_boot_id()))
    return refuse("409 Conflict","Screen restarted or changed. Refresh before uploading.");
  std::string mount;bool allowed=false;
  {Lock l;if(sdReady)mount=sdMount;allowed=!changingNetwork&&core.networkSetupAllowed(app_now());}
  if(mount.empty())return refuse("409 Conflict","No SD card mounted.");
  constexpr auto busy="Use Standalone with the roaster idle, no faults, and all outputs off.";
  if(!allowed)return refuse("409 Conflict",busy);
  std::unique_ptr<char[]> data(new(std::nothrow) char[r->content_len]);
  if(!data)return refuse("503 Service Unavailable","Not enough memory. Try a smaller file.");
  size_t pos=0;auto start=app_now();
  while(pos<r->content_len){
    int n=httpd_req_recv(r,data.get()+pos,std::min(size_t(8192),size_t(r->content_len)-pos));
    if(n<=0||app_now()-start>15000)return refuse("408 Request Timeout","Incomplete file. Nothing saved.");
    pos+=n;
  }
  // Recheck at the point of mutation. A slow sender never reserves the controls.
  {Lock l;allowed=sdReady&&!changingNetwork&&core.beginNetworkSetup(app_now());}
  if(!allowed)return error(r,"409 Conflict",busy);
  std::string name=filename;
  std::vector<Entry> entries;
  auto outcome=save(mount,name,{data.get(),pos},esp_random(),entries);
  {
    Lock l;
    core.endUpdate();
    if(outcome==Result::Created||outcome==Result::Duplicate)storedFiles=std::move(entries);
  }
  if(outcome==Result::Invalid)return error(r,"400 Bad Request","Expected a bounded UTF-8 JSON object or array.");
  if(outcome==Result::Full)return error(r,"507 Insufficient Storage","Roast Files holds 100 files. Move some files off the SD card.");
  if(outcome==Result::Conflict)return error(r,"409 Conflict","This name is already used by a different file. Choose another name.");
  if(outcome==Result::Error)return error(r,"507 Insufficient Storage","SD storage failed. Check the card and free space.");
  auto *j=cJSON_CreateObject();
  cJSON_AddStringToObject(j,"name",name.c_str());
  number(j,"bytes",pos);boolean(j,"duplicate",outcome==Result::Duplicate);
  boolean(j,"verified",true);
  return json(r,j);
}
