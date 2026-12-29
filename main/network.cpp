#include "app.hpp"
#include "crack_web.hpp"
#include "roast_audio.hpp"
#include "recording_files.hpp"
#include "probe_log.hpp"
#include "roastsense.hpp"
#include "assist_protocol.hpp"
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_bt_device.h"
#include "esp_app_format.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "obs_rle.hpp"
extern bool board_native_copy(uint8_t *,bool &);
extern bool board_cast_copy(uint8_t *out);
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nvs.h"
#include <algorithm>
#include <atomic>
#include <memory>
#include <new>
#include <cstdio>
#include <cstring>
#include <sys/socket.h>
using namespace cubean;
std::string networkStatus = "Wi-Fi starting", networkAddress, networkAPName,
            networkPassword;
bool networkAP = false;
static std::atomic<bool> firstUiTick{false};
static bool candidateBoot=false;
void boot_ui_ready(){
  if(!firstUiTick.load(std::memory_order_relaxed))firstUiTick.store(true,std::memory_order_release);
}
void boot_begin(){
  // Called by app_main before enabling controls or creating the other tasks.
  esp_ota_img_states_t state=ESP_OTA_IMG_UNDEFINED;
  const auto *app=esp_ota_get_running_partition();
  candidateBoot=app&&esp_ota_get_state_partition(app,&state)==ESP_OK&&state==ESP_OTA_IMG_PENDING_VERIFY;
  if(candidateBoot){
    core.maintenance=true;
    core.notice="Checking update - heat locked";
    diagnostics_note("OTA candidate boot");
  }
}
extern std::string sdMount;
extern const char web_start[] asm("_binary_index_html_start");
extern const char web_end[] asm("_binary_index_html_end");
extern const char layout_start[] asm("_binary_layout_js_start");
extern const char layout_end[] asm("_binary_layout_js_end");
namespace {
struct Lock {
  Lock() { xSemaphoreTake(coreMutex, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(coreMutex); }
};
// Experimental LAN-only cast: demand-driven, no persistent capture task.
esp_err_t castPage(httpd_req_t *r) {
  static const char page[] = R"CAST(<!doctype html><meta charset="utf-8"><style>body{margin:0;background:#000}canvas{width:100vw;height:100vh;object-fit:contain}</style><canvas width="400" height="240"></canvas><script>
let lastOK=performance.now();const c=document.querySelector('canvas').getContext('2d'), im=c.createImageData(400,240);
setInterval(()=>{if(performance.now()-lastOK>4000){c.fillStyle='#10151c';c.fillRect(0,0,400,240);c.fillStyle='#fff';c.font='18px sans-serif';c.fillText('Waiting for Cubean screen',85,124);}},1000);
async function tick(){try{const r=await fetch('/cast/frame',{cache:'no-store',signal:AbortSignal.timeout(3000)});if(r.ok){const b=new Uint8Array(await r.arrayBuffer());if(b.length===288000){for(let i=0,j=0;i<b.length;i+=3,j+=4){im.data[j]=b[i+2];im.data[j+1]=b[i+1];im.data[j+2]=b[i];im.data[j+3]=255;}c.putImageData(im,0,0);lastOK=performance.now();}}}catch(e){}setTimeout(tick,500);}tick();
</script>)CAST";
  httpd_resp_set_hdr(r,"Cache-Control","no-store");
  httpd_resp_set_type(r,"text/html");
  return httpd_resp_send(r,page,HTTPD_RESP_USE_STRLEN);
}
static int64_t lastCastUs=0;
esp_err_t nativeFrame(httpd_req_t *r) {
  const auto start=esp_timer_get_time();
  if(start-lastCastUs<500000) {
    httpd_resp_set_status(r,"429 Too Many Requests");
    return httpd_resp_send(r,nullptr,0);
  }
  lastCastUs=start;
  const uint32_t caps=MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT;
  const size_t cap=obs::bytes-1;
  auto *raw=static_cast<uint8_t*>(heap_caps_malloc(obs::bytes,caps));
  auto *packed=static_cast<uint8_t*>(heap_caps_malloc(cap,caps));
  bool flip=false;
  const auto before=esp_timer_get_time();
  if(!raw || !packed || !board_native_copy(raw,flip)){
    free(raw); free(packed);
    httpd_resp_set_status(r,"503 Service Unavailable");
    return httpd_resp_send(r,nullptr,0);
  }
  const auto copied=esp_timer_get_time();
  const size_t n=obs::encode(raw,packed,cap);
  char stats[112];
  snprintf(stats,sizeof(stats),"%lld,%lld,%u,%u",(long long)(copied-before),
      (long long)(esp_timer_get_time()-copied),unsigned(heap_caps_get_free_size(caps)),
      unsigned(heap_caps_get_largest_free_block(caps)));
  httpd_resp_set_type(r,"application/octet-stream");
  httpd_resp_set_hdr(r,"Cache-Control","no-store");
  httpd_resp_set_hdr(r,"X-Cubean-Encoding",n?"rle1":"bgr");
  httpd_resp_set_hdr(r,"X-Cubean-Flip",flip?"1":"0");
  httpd_resp_set_hdr(r,"X-Cubean-Stats",stats);
  free(n?raw:packed);
  auto *payload=n?packed:raw;
  const auto result=httpd_resp_send(r,reinterpret_cast<const char*>(payload),n?n:obs::bytes);
  free(payload);
  return result;
}
esp_err_t castFrame(httpd_req_t *r) {
  auto &last=lastCastUs;
  const int64_t now=esp_timer_get_time();
  if(now-last<500000){httpd_resp_set_status(r,"429 Too Many Requests");return httpd_resp_send(r,nullptr,0);}
  last=now;
  constexpr size_t n=400*240*3;
  auto *p=static_cast<uint8_t *>(heap_caps_malloc(n,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
  if(!p || !board_cast_copy(p)){
    free(p);httpd_resp_set_status(r,"503 Service Unavailable");return httpd_resp_send(r,nullptr,0);
  }
  httpd_resp_set_type(r,"application/octet-stream");
  httpd_resp_set_hdr(r,"Cache-Control","no-store");
  const auto e=httpd_resp_send(r,reinterpret_cast<const char *>(p),n);
  free(p);return e;
}
struct Config {
  char ssid[33]{}, password[65]{};
  bool toggle = false;
};
QueueHandle_t configQueue;
httpd_handle_t server = nullptr;
std::atomic<bool> staConfigured{false}, changingNetwork{false};
struct Client {
  Source source;
  int fd;
  uint32_t epoch = 0, session = 0;
  std::array<int32_t, EventCount> events{{-1, -1, -1, -1, -1, -1}};
};
std::string encode(cJSON *j) {
  char *p = cJSON_PrintUnformatted(j);
  std::string s = p ? p : "{}";
  cJSON_free(p);
  cJSON_Delete(j);
  return s;
}
const char *str(cJSON *j, const char *k) {
  auto *v = cJSON_GetObjectItemCaseSensitive(j, k);
  return cJSON_IsString(v) ? v->valuestring : "";
}
void number(cJSON *j, const char *k, double n) {
  if (std::isfinite(n))
    cJSON_AddNumberToObject(j, k, n);
  else
    cJSON_AddNullToObject(j, k);
}
void boolean(cJSON *j, const char *k, bool b) {
  cJSON_AddBoolToObject(j, k, b);
}
// No pairing token: devices on the connected LAN can use this service.
// Reject browser requests originating from unrelated websites; Artisan may omit
// Origin.
bool localRequestAllowed(httpd_req_t *r) {
  if (httpd_req_get_hdr_value_len(r, "Origin") == 0)
    return true;
  char origin[192]{}, host[128]{};
  if (httpd_req_get_hdr_value_str(r, "Origin", origin, sizeof origin) !=
          ESP_OK ||
      httpd_req_get_hdr_value_str(r, "Host", host, sizeof host) != ESP_OK)
    return false;
  return std::string(origin) == std::string("http://") + host;
}
esp_err_t json(httpd_req_t *r, cJSON *j) {
  auto s = encode(j);
  httpd_resp_set_type(r, "application/json");
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  return httpd_resp_send(r, s.data(), s.size());
}
esp_err_t error(httpd_req_t *r, const char *status, const char *msg) {
  httpd_resp_set_status(r, status);
  auto *j = cJSON_CreateObject();
  cJSON_AddStringToObject(j, "error", msg);
  return json(r, j);
}
cJSON *body(httpd_req_t *r) {
  if (r->content_len <= 0 || r->content_len > 1024)
    return nullptr;
  std::string s(r->content_len, '\0');
  size_t n = 0;
  while (n < s.size()) {
    int z = httpd_req_recv(r, s.data() + n, s.size() - n);
    if (z <= 0)
      return nullptr;
    n += z;
  }
  return cJSON_ParseWithLength(s.data(), s.size());
}
#include "recordings_http.inc"
bool owns(Client *c) { return core.ownsNetwork(c->source, c->fd, c->epoch); }
bool claim(Client *c) {
  Lock l;
  if (changingNetwork || !core.claimNetwork(c->source, c->fd, app_now()))
    return false;
  c->epoch = core.controlEpoch;
  core.notice = "Network controller connected";
  return true;
}
// Called while holding the core lock, alongside the readiness flag.
const char *controlBlock(uint64_t now) {
  if (changingNetwork || core.maintenance)
    return "Wait for the network change or firmware update to finish.";
  if (core.panelLive(now))
    return "The original roaster panel is active; web adjustments are unavailable.";
  if (core.fault&&!core.faultRestartReady(now))
    return "Heat stopped. Wait for three seconds of healthy BT and cooling, then retry.";
  if (!core.fresh(now))
    return "Waiting for a fresh bean-temperature reading.";
  return "";
}
void closeClient(void *p) {
  auto *c = static_cast<Client *>(p);
  {
    Lock l;
    core.disconnectNetwork(c->source, c->fd, c->epoch);
  }
  delete c;
}
esp_err_t send(httpd_req_t *r, cJSON *j) {
  auto s = encode(j);
  httpd_ws_frame_t f{};
  f.type = HTTPD_WS_TYPE_TEXT;
  f.payload = (uint8_t *)s.data();
  f.len = s.size();
  return httpd_ws_send_frame(r, &f);
}
cJSON *state(Client *c, cJSON *request) {
  auto *j = cJSON_CreateObject();
  auto *id = cJSON_GetObjectItemCaseSensitive(request, "id");
  if (id)
    cJSON_AddItemToObject(j, "id", cJSON_Duplicate(id, true));
  auto *d = cJSON_AddObjectToObject(j, "data");
  std::vector<Sample> samples;
  std::vector<rsp::Reading> optical;
  std::array<int32_t, EventCount> events;
  size_t start = 0;
  bool more = false;
  uint32_t session = 0;
  {
    Lock l;
    bool own = owns(c);
    if (own)
      core.lastRemote = app_now();
    bool fresh = core.fresh(app_now());
    number(d, "BT", fresh ? core.temp : -1);
    number(d, "ET", -1);
    number(d, "RoR",
           std::isfinite(core.ror)    ? core.ror
           : c->source == Source::Web ? NAN
                                      : -1);
    number(d, "Heat", core.heat);
    number(d, "Fan", core.fan);
    number(d, "Drum", core.drum ? 100 : 0);
    number(d, "Cool", core.cooling ? 100 : 0);
    if (c->source == Source::Web) {
      boolean(j,"decoderReady",core.trace.rows!=nullptr);
      number(j,"decoderRows",core.trace.total);
      number(j,"decoderLost",core.trace.lost);
      boolean(j, "fresh", fresh);
      boolean(j, "sharedControl", true);
      crack::webStatus(j,crack::panel,core,app_now(),app_boot_id(),audioReady);
      recordingStatus(j);
      cJSON_AddStringToObject(j,"bootId",app_boot_id());
      number(j,"uptimeSeconds",app_now()/1000);
      cJSON_AddStringToObject(j,"resetReason",app_reset_reason());
      cJSON_AddStringToObject(j,"decoderId",cubean::DecoderId);
      cJSON_AddStringToObject(j,"arcController",networkAPName.c_str());
      cJSON_AddItemToObject(j,"assist",wire::status(core,app_now()));
      auto*meta=cJSON_AddObjectToObject(j,"batch");wire::s(meta,"beans",core.beans.c_str());wire::s(meta,"notes",core.notes.c_str());wire::n(meta,"weight",core.weight);
      boolean(j, "canControl", !changingNetwork && core.canUseWeb(app_now()));
      // Older pages must reload rather than submit unversioned adjustments.
      boolean(j, "controller", false);
      boolean(j, "canTakeover", false);
      number(j, "controlEpoch", core.controlEpoch);
      number(j, "controlRevision", core.controlRevision);
      cJSON_AddStringToObject(j, "controlBlock", controlBlock(app_now()));
      auto *ac=cJSON_AddObjectToObject(j,"autoControl");
      boolean(ac,"active",core.pid);boolean(ac,"preheating",core.preheating);boolean(ac,"ready",core.preheatReady);
      boolean(ac,"canPreheat",!core.running&&!core.cooling&&!core.assist.busy()&&core.controllerReady(app_now()));
      boolean(ac,"fast",core.preheating?core.warmup.fast:core.warmup.preferFast);
      boolean(ac,"ramping",core.warmup.ramping);
      boolean(ac,"predictive",core.preheating&&core.warmup.predictive);
      boolean(ac,"quickPI",core.preheating&&core.warmup.quick);
      if(core.preheating&&(core.warmup.predictive||core.warmup.quick)){
        cJSON_AddStringToObject(ac,"preheatPhase",core.preheatReady?"ready":core.warmup.ramping?"ramp":core.preheatInBand?"hold":"coast");
        number(ac,"filteredRiseCMin",60.f*core.warmup.rise);
        number(ac,"coastEstimateC",core.warmup.quick?core.warmup.quickCoast(core.slew,core.heat):core.warmup.forecast(core.slew,core.heat));
      }
      number(ac,"holdMinutes",core.preheating?core.warmup.minutes:core.warmup.preferredMinutes);
      number(ac,"holdRemaining",core.warmup.remaining(app_now()));
      boolean(j,"hiBeanHeating",core.bleHeating);
      boolean(ac,"canStart",core.controllerReady(app_now()));
      number(ac,"target",core.setpoint);number(ac,"preheatTarget",core.preheatTarget);number(ac,"kind",core.control.kind);
      cJSON_AddStringToObject(ac,"name",controllerName(ControllerKind(core.control.kind)));
      number(ac,"kp",core.kp);number(ac,"ki",core.ki);number(ac,"kd",core.kd);number(ac,"limit",core.pidMax);number(ac,"slew",core.slew);
      number(ac,"period",core.control.periodMs);number(ac,"b0",core.control.b0);number(ac,"wc",core.control.wc);number(ac,"wo",core.control.wo);
      number(ac,"fan",core.control.preheatFan);number(ac,"band",core.control.readyBand);number(ac,"dwell",core.control.readySeconds);number(ac,"timeout",core.control.timeoutMinutes);
      boolean(j, "pid", core.pid);
      boolean(j, "running", core.running);
      boolean(j,"doorOnline",core.beanDoor.online(app_now()));
      boolean(j,"doorChecked",core.beanDoor.confirmed);
      boolean(j,"doorCheckNeeded",core.beanDoor.missed);
      number(j,"doorOutput",core.beanDoor.position);
      boolean(j, "layoutIdle",
              !core.running && !core.heat && !core.fan && !core.drum &&
                  !core.cooling && !core.pid && !core.maintenance &&
                  !core.armed && !core.fault && !core.panelLive(app_now()));
      boolean(j, "fault", core.fault);
      boolean(j, "faultRestartReady", core.faultRestartReady(app_now()));
      boolean(j, "updating", core.maintenance);
      boolean(j, "otaAllowed",
              !core.maintenance && core.updateAllowed(app_now()));
      boolean(j, "fahrenheit", displayF);
      boolean(j, "showRor", showRor);
      boolean(j, "sd", sdReady);
      number(j, "theme", themeId);
      number(j, "step", controlStep);
      number(j, "elapsed", core.elapsed(app_now()));
      number(j, "session", core.session);
      number(j, "mode", int(core.owner));
      cJSON_AddStringToObject(j, "owner", sourceName(core.owner));
      cJSON_AddStringToObject(j, "notice", core.notice.c_str());
      auto *since = cJSON_GetObjectItemCaseSensitive(request, "since");
      auto *rs = cJSON_GetObjectItemCaseSensitive(request, "session");
      if (cJSON_IsNumber(since) && cJSON_IsNumber(rs) &&
          rs->valuedouble == core.session && since->valuedouble >= 0 &&
          since->valuedouble <= core.count)
        start = size_t(since->valuedouble);
      size_t finish=std::min(core.count,start+size_t(120));
      more=finish<core.count;
      samples.assign(core.samples.begin()+start,core.samples.begin()+finish);
      if(rsp::history&&finish>start)optical.assign(rsp::history+start,rsp::history+finish);
      events = core.events;
      session = core.session;
    }
  }
  if (c->source == Source::Web) {
    auto view=rsp::view(app_now());
    crack::opticalContext(j,view);
    auto* sensor=cJSON_AddObjectToObject(j,"roastSense");
    cJSON_AddStringToObject(sensor,"state",view.state);
    if(view.reconnecting)boolean(sensor,"reconnecting",true);
    auto meterRow=[](const rsp::Reading&r,int sec)->cJSON*{
     double v[]={double(sec),r.ag10/10.,double(r.crack),double(r.yellow),double(r.distance),r.rate10/10.,r.time10/10.};
     return sec<0?cJSON_CreateDoubleArray(v+1,6):cJSON_CreateDoubleArray(v,7);
    };
    if(view.reading.valid())cJSON_AddItemToObject(sensor,"values",meterRow(view.reading,-1));
    cJSON* rows=nullptr;
    for(size_t i=0;i<optical.size();++i)if(optical[i].valid()){
     if(!rows)rows=cJSON_AddArrayToObject(sensor,"rows");
     cJSON_AddItemToArray(rows,meterRow(optical[i],samples[i].sec));
    }
    number(j, "offset", start);
    boolean(j, "more", more);
    number(j, "session", session);
    auto *a = cJSON_AddArrayToObject(j, "samples");
    for (auto &s : samples) {
      auto *p = cJSON_CreateArray();
      for (double v : {double(s.sec), double(s.temp), double(s.ror),
                       double(s.heat), double(s.fan)})
        cJSON_AddItemToArray(p, std::isfinite(v) ? cJSON_CreateNumber(v)
                                                 : cJSON_CreateNull());
      cJSON_AddItemToArray(a, p);
    }
    auto *e = cJSON_AddArrayToObject(j, "events");
    for (auto t : events)
      cJSON_AddItemToArray(e, cJSON_CreateNumber(t));
  }
  return j;
}
void publishEvents(httpd_req_t *r, Client *c) {
  std::array<int32_t, EventCount> ev;
  uint32_t session;
  {
    Lock l;
    ev = core.events;
    session = core.session;
  }
  if (session != c->session) {
    c->session = session;
    c->events.fill(-1);
  }
  const char *tags[] = {"CHARGE", "DRY", "FCs", "FCe", "SCs", "DROP"};
  for (int i = 0; i < EventCount; ++i)
    if (ev[i] >= 0 && ev[i] != c->events[i]) {
      auto *j = cJSON_CreateObject();
      if (i == Charge || i == Drop)
        cJSON_AddStringToObject(j, "message", tags[i]);
      else {
        cJSON_AddStringToObject(j, "message", "EVENT");
        auto *d = cJSON_AddObjectToObject(j, "data");
        cJSON_AddStringToObject(d, "event", tags[i]);
      }
      send(r, j);
    }
  c->events = ev;
}
// ESP-IDF 6.1 does not invoke the URI handler for the upgrade request.
// Validate before the 101 response and allocate session state in the explicit
// post-handshake callback; the frame handler receives only established frames.
esp_err_t websocketPreHandshake(httpd_req_t *r) {
  return localRequestAllowed(r) ? ESP_OK : ESP_FAIL;
}
esp_err_t websocketPostHandshake(httpd_req_t *r) {
  auto *c = new Client{};
  c->source = static_cast<Source>(reinterpret_cast<intptr_t>(r->user_ctx));
  c->fd = httpd_req_to_sockfd(r);
  {
    Lock l;
    c->session = core.session;
    c->events = core.events;
  }
  r->sess_ctx = c;
  r->free_ctx = closeClient;
  return ESP_OK;
}
esp_err_t websocket(httpd_req_t *r) {
  auto *c = static_cast<Client *>(r->sess_ctx);
  if (!c)
    return ESP_FAIL;
  httpd_ws_frame_t f{};
  f.type = HTTPD_WS_TYPE_TEXT;
  auto err = httpd_ws_recv_frame(r, &f, 0);
  if (err != ESP_OK)
    return err;
  if (f.len > 16384)
    return ESP_FAIL;
  std::string payload(f.len + 1, '\0');
  f.payload = (uint8_t *)payload.data();
  if ((err = httpd_ws_recv_frame(r, &f, f.len)) != ESP_OK)
    return err;
  if (f.type != HTTPD_WS_TYPE_TEXT)
    return ESP_OK;
  // Bound nesting before cJSON recursion on the HTTP task stack.
  int depth=0;bool quoted=false,escaped=false;
  for(size_t i=0;i<f.len;i++){char ch=payload[i];if(quoted){if(escaped)escaped=false;else if(ch=='\\')escaped=true;else if(ch=='"')quoted=false;}else if(ch=='"')quoted=true;else if(ch=='{'||ch=='['){if(++depth>10)return ESP_FAIL;}else if(ch=='}'||ch==']'){if(--depth<0)return ESP_FAIL;}}
  if(depth||quoted)return ESP_FAIL;
  auto *req = cJSON_ParseWithLength(payload.data(), f.len);
  if (!cJSON_IsObject(req)) {
    cJSON_Delete(req);
    return ESP_FAIL;
  }
  std::string command = str(req, "command"), result;
  bool ok = true;
  if (command == "getData") {
    if (c->source == Source::ArtisanWS) {
      bool active;
      {
        Lock l;
        active = core.networkActive;
      }
      if (!active)
        claim(c);
    }
    auto out = send(r, state(c, req));
    if (c->source == Source::ArtisanWS)
      publishEvents(r, c);
    cJSON_Delete(req);
    return out;
  }
  if(command=="assist" && c->source==Source::Web){cJSON*out;{Lock l;out=wire::request(core,req,app_now(),false,networkAPName.c_str());}cJSON_Delete(req);return send(r,out);}
  if (command == "claim" && c->source == Source::ArtisanWS)
    ok = claim(c);
  else if (command == "release" && c->source == Source::ArtisanWS) {
    Lock l;
    ok = owns(c);
    if(ok){core.stop(true);core.takeLocalControl(app_now(),false);}
  } else {
    { Lock l; ok = c->source == Source::Web || owns(c); }
    std::string tc;
    auto *v = cJSON_GetObjectItemCaseSensitive(req, "value");
    if (command == "setHeat" || command == "setFan" ||
        command == "setDrum" || command == "setCool") {
      if (!cJSON_IsNumber(v) || !std::isfinite(v->valuedouble) ||
          v->valuedouble < 0 || v->valuedouble > 100 ||
          floor(v->valuedouble) != v->valuedouble)
        ok = false;
      else
        tc = std::string(command == "setHeat" ? "OT1;"
                         : command == "setFan" ? "OT2;"
                         : command == "setDrum" ? "DRUM;" : "COOL;") +
             std::to_string(v->valueint);
    } else if(command=="preheat"){
      if(!cJSON_IsNumber(v)||!std::isfinite(v->valuedouble)||v->valuedouble<80||v->valuedouble>220)ok=false;
      else {
        tc="PREHEAT;"+std::to_string(v->valuedouble);
        auto *fast=cJSON_GetObjectItemCaseSensitive(req,"fast");
        auto *hold=cJSON_GetObjectItemCaseSensitive(req,"holdMinutes");
        auto *quick=cJSON_GetObjectItemCaseSensitive(req,"quickPI");
        if(quick&&(!cJSON_IsTrue(quick)||!cJSON_IsTrue(fast)||c->source!=Source::Web))ok=false;
        if(fast||hold){
          if(!cJSON_IsBool(fast)||!cJSON_IsNumber(hold)||!std::isfinite(hold->valuedouble)||
             hold->valuedouble!=hold->valueint||hold->valueint<0||hold->valueint>PreheatPlan::MaxMinutes)ok=false;
          else tc+=std::string(cJSON_IsTrue(fast)?";80;":";0;")+std::to_string(hold->valueint)+(quick?";QUICK":"");
        }
      }
    } else if(command=="newRoast"&&c->source==Source::Web&&cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(req,"confirm"))){
      tc="NEWROAST";
    } else if(command=="cancelPreheat")tc="PREHEAT;CANCEL";
    else if(command=="automatic"){
      if(!cJSON_IsBool(v))ok=false;else tc=cJSON_IsTrue(v)?"PID;ON":"PID;OFF";
    } else if(command=="setTarget"){
      if(!cJSON_IsNumber(v)||!std::isfinite(v->valuedouble)||v->valuedouble<=0||v->valuedouble>220)ok=false;
      else tc="PID;SV;"+std::to_string(v->valuedouble);
    } else if(command=="controlConfig"){
      const char*fields[]={"kind","kp","ki","kd","limit","slew","period","b0","wc","wo","fan","band","dwell","timeout"};
      tc="CONTROL;CONFIG";
      for(auto key:fields){auto*n=cJSON_GetObjectItemCaseSensitive(req,key);if(!cJSON_IsNumber(n)||!std::isfinite(n->valuedouble)){ok=false;break;}char buf[32];std::snprintf(buf,sizeof buf,";%.9g",n->valuedouble);tc+=buf;}
    } else if (command == "stop") tc = "ESTOP";
    else if (command == "off") tc = "OFF";
    else if ((command=="confirmCrack" || command=="falseCrack" || command=="dismissCrack") && c->source==Source::Web) {
      std::string key=str(req,"key");
      if(key.empty() || key.size()>55)ok=false;
      else tc=(command=="confirmCrack"?"FC_ACCEPT;":command=="falseCrack"?"FC_FALSE!;":"FC_REJECT;")+key;
    }
    else if (command == "mark") {
      const char *tags[] = {"CHARGE", "DRY", "FCs", "FCe", "SCs", "DROP"};
      for (int i = 0; i < EventCount; ++i)
        if (std::string(str(req, "event")) == tags[i])
          tc = std::string("MARK;") + eventNames[i];
      if (tc.empty()) ok = false;
    } else {
      ok = false;
      result = "Reload the dashboard. Web and touchscreen now share control.";
    }
    uint32_t epoch=c->epoch,revision=0;
    if (ok && c->source == Source::Web && tc!="ESTOP" && tc!="OFF" && tc!="COOL;100" && tc!="PREHEAT;CANCEL") {
      auto readCounter=[&](const char *key,uint32_t &out){
        auto *n=cJSON_GetObjectItemCaseSensitive(req,key);
        if(!cJSON_IsNumber(n)||!std::isfinite(n->valuedouble)||n->valuedouble<0||
           n->valuedouble>UINT32_MAX||floor(n->valuedouble)!=n->valuedouble)return false;
        out=uint32_t(n->valuedouble);return true;
      };
      ok=readCounter("epoch",epoch)&&readCounter("revision",revision);
      if(!ok)result="Reload the dashboard before adjusting controls.";
    }
    if(ok){result=app_command(tc,c->source,epoch,revision);ok=result.empty();}
  }
  auto *j = cJSON_CreateObject();
  auto *id = cJSON_GetObjectItemCaseSensitive(req, "id");
  if (id)
    cJSON_AddItemToObject(j, "id", cJSON_Duplicate(id, true));
  boolean(j, "ok", ok);
  if (!ok)
    cJSON_AddStringToObject(
        j, "error",
        result.empty()
            ? "Control unavailable. Review the current values and device status."
            : result.c_str());
  cJSON_Delete(req);
  return send(r, j);
}
esp_err_t index(httpd_req_t *r) {
  httpd_resp_set_type(r, "text/html");
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  httpd_resp_set_hdr(r, "X-Content-Type-Options", "nosniff");
  httpd_resp_set_hdr(r, "Content-Security-Policy",
                     "default-src 'self'; script-src 'self' 'unsafe-inline'; "
                     "style-src 'unsafe-inline'; connect-src 'self' ws:; "
                     "img-src 'self' data:; frame-ancestors 'none'");
  return httpd_resp_send(r, web_start, web_end - web_start - 1);
}
esp_err_t layoutScript(httpd_req_t *r) {
  httpd_resp_set_type(r, "application/javascript");
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  httpd_resp_set_hdr(r, "X-Content-Type-Options", "nosniff");
  return httpd_resp_send(r, layout_start, layout_end - layout_start - 1);
}
esp_err_t info(httpd_req_t *r) {
  if (!localRequestAllowed(r))
    return error(r, "403 Forbidden",
                 "Open the dashboard directly from the roaster address");
  auto *j = cJSON_CreateObject();
  {
    Lock l;
    cJSON_AddStringToObject(j, "status", networkStatus.c_str());
    cJSON_AddStringToObject(j, "ip", networkAddress.c_str());
    cJSON_AddStringToObject(j, "ap", networkAP ? networkAPName.c_str() : "");
    boolean(j, "otaAllowed",
            !core.maintenance && core.updateAllowed(app_now()));
  }
  cJSON_AddStringToObject(j, "version", esp_app_get_description()->version);
  char firmwareSha[65]{};esp_app_get_elf_sha256(firmwareSha,sizeof firmwareSha);
  cJSON_AddStringToObject(j,"firmwareSha",firmwareSha);
  if(auto *addr=esp_bt_dev_get_address()){
    char ble[18];snprintf(ble,sizeof ble,"%02X:%02X:%02X:%02X:%02X:%02X",addr[0],addr[1],addr[2],addr[3],addr[4],addr[5]);
    cJSON_AddStringToObject(j,"hiBeanAddress",ble);
  }
  cJSON_AddStringToObject(j,"bootId",app_boot_id());number(j,"assistSchema",1);
  boolean(j,"roastFiles",true);
  cJSON_AddStringToObject(j,"resetReason",app_reset_reason());
  number(j,"uptimeSeconds",app_now()/1000);
  cJSON_AddStringToObject(j, "artisanPath", "/artisan");
  return json(r, j);
}
// Snapshot only immutable rows under the controller lock. A download is
// pinned to the boot and charge, even when another roast starts mid-fetch.
esp_err_t decoderData(httpd_req_t *r) {
  if(!localRequestAllowed(r))
    return error(r,"403 Forbidden","Open the dashboard directly on the S31");
  char query[96]{},boot[24]{},run[16]{},from[16]{};
  if(httpd_req_get_url_query_str(r,query,sizeof query)!=ESP_OK||
     httpd_query_key_value(query,"boot",boot,sizeof boot)!=ESP_OK||
     httpd_query_key_value(query,"run",run,sizeof run)!=ESP_OK||
     httpd_query_key_value(query,"from",from,sizeof from)!=ESP_OK||
     !run[0]||!from[0]||strspn(run,"0123456789")!=strlen(run)||
     strspn(from,"0123456789")!=strlen(from))
    return error(r,"400 Bad Request","Expected boot, run and from");
  const auto id=strtoull(run,nullptr,10),cursor=strtoull(from,nullptr,10);
  constexpr unsigned Limit=64;
  DecoderLog::Row page[Limit];
  unsigned n=0;
  {
    Lock l;
    const auto &log=core.trace;
    if(!strcmp(boot,app_boot_id())&&id==core.session&&cursor<log.total&&log.rows){
      n=std::min(Limit,log.total-unsigned(cursor));
      std::copy_n(log.rows+unsigned(cursor),n,page);
    }
  }
  if(!n)return error(r,"409 Conflict","Decoder log changed. Refresh the dashboard.");
  std::string data;
  data.reserve(n*150+320);
  if(!cursor)data+=DecoderLog::header;
  for(unsigned i=0;i<n;++i)DecoderLog::append(data,page[i]);
  httpd_resp_set_hdr(r,"Cache-Control","no-store");
  httpd_resp_set_type(r,"text/csv");
  return httpd_resp_send(r,data.data(),data.size());
}
// Read-only, bounded pages. No SD access, JSON allocations or socket writes
// while the real-time controller lock is held.
esp_err_t probeData(httpd_req_t *r) {
  if(!localRequestAllowed(r))
    return error(r,"403 Forbidden","Open the dashboard directly from the roaster address");
  constexpr unsigned Limit=24;
  char query[96]{},boot[24]{},run[16]{},from[16]{};
  if(httpd_req_get_url_query_len(r)){
    if(httpd_req_get_url_query_str(r,query,sizeof query)!=ESP_OK||
       httpd_query_key_value(query,"boot",boot,sizeof boot)!=ESP_OK||
       httpd_query_key_value(query,"run",run,sizeof run)!=ESP_OK||
       httpd_query_key_value(query,"from",from,sizeof from)!=ESP_OK||
       !run[0]||!from[0]||strspn(run,"0123456789")!=strlen(run)||
       strspn(from,"0123456789")!=strlen(from))
      return error(r,"400 Bad Request","Expected boot, run and from");
  }
  unsigned long cursor=strtoul(from,nullptr,10),id=strtoul(run,nullptr,10);
  probe::Row page[Limit];
  probe::State snapshot;
  unsigned first=0,n=0;
  {
    Lock l;
    snapshot=probe::state;
    if(!strcmp(boot,app_boot_id())&&id==snapshot.run&&cursor<=snapshot.total)first=unsigned(cursor);
    n=std::min(Limit,snapshot.total-first);
    if(n)std::copy_n(probe::rows+first,n,page);
  }
  std::string data;
  data.reserve(n*200);
  for(unsigned i=0;i<n;++i){
    char line[probe::LineSize];
    if(!probe::csv(line,first+i,page[i],snapshot,app_boot_id()))
      return error(r,"500 Internal Server Error","Cannot format sample");
    data+=line;
  }
  auto *j=cJSON_CreateObject();
  cJSON_AddStringToObject(j,"boot",app_boot_id());
  cJSON_AddStringToObject(j,"header",probe::Header);
  cJSON_AddStringToObject(j,"csv",data.c_str());
  cJSON_AddStringToObject(j,"file",snapshot.file);
  cJSON_AddStringToObject(j,"status",snapshot.stopping?"Finishing log":snapshot.message);
  cJSON_AddStringToObject(j,"storage",probe::storageName(snapshot.storage));
  boolean(j,"active",snapshot.active);
  const auto &w=snapshot.wizard;
  if(w.plan){
    char line[128];w.describe(line,sizeof line);
    cJSON_AddStringToObject(j,"wizard",line);
    number(j,"passed",w.done);number(j,"skipped",w.skipped);
    std::string results;
    for(unsigned i=0;i<w.count();++i){
      const char* status=w.ends[i]?"passed":i<w.index?"skipped":i==w.index?"incomplete":"pending";
      snprintf(line,sizeof line,"%u,%s,%u,%u",w.targetAt(i),status,w.starts[i],w.ends[i]);
      if(i)results+='\n';
      results+=line;
    }
    cJSON_AddStringToObject(j,"targets",results.c_str());
  }
  number(j,"from",first);number(j,"run",snapshot.run);number(j,"total",snapshot.total);
  number(j,"pairs",snapshot.pairs);number(j,"sum",snapshot.sum);
  number(j,"age",snapshot.total?app_now()-snapshot.last.tick:0);
  return json(r,j);
}
esp_err_t diagnostics(httpd_req_t *r) {
  if(!localRequestAllowed(r))return error(r,"403 Forbidden","Open the dashboard directly from the roaster address");
  auto report=app_diagnostics_json();
  httpd_resp_set_type(r,"application/json");
  httpd_resp_set_hdr(r,"Cache-Control","no-store");
  httpd_resp_set_hdr(r,"Content-Disposition","attachment; filename=Cubean_restart_report.json");
  return httpd_resp_send(r,report.data(),report.size());
}
esp_err_t configure(httpd_req_t *r) {
  if (!localRequestAllowed(r))
    return error(r, "403 Forbidden",
                 "Open the dashboard directly from the roaster address");
  auto *j = body(r);
  if (!j)
    return error(r, "400 Bad Request", "Invalid JSON");
  Config cfg;
  std::string ssid = str(j, "ssid"), pass = str(j, "password");
  cJSON_Delete(j);
  if (ssid.empty() || ssid.size() > 32 || pass.size() > 63 ||
      (!pass.empty() && pass.size() < 8))
    return error(r, "400 Bad Request",
                 "SSID 1-32 bytes; password empty or 8-63 bytes");
  bool allowed;
  {
    Lock l;
    allowed = core.networkSetupAllowed(app_now());
    if (allowed)
      changingNetwork = true;
  }
  if (!allowed)
    return error(r, "409 Conflict",
                 "Stop the roast and outputs; use Standalone or unclaimed "
                 "Standalone Web before changing Wi-Fi");
  snprintf(cfg.ssid, sizeof cfg.ssid, "%s", ssid.c_str());
  snprintf(cfg.password, sizeof cfg.password, "%s", pass.c_str());
  if (xQueueSend(configQueue, &cfg, 0) != pdTRUE) {
    changingNetwork = false;
    return error(r, "503 Service Unavailable", "Network change already queued");
  }
  auto *out = cJSON_CreateObject();
  boolean(out, "ok", true);
  return json(r, out);
}
#include "roast_files_http.inc"
esp_err_t history(httpd_req_t *r) {
  if (!localRequestAllowed(r))
    return error(r, "403 Forbidden",
                 "Open the dashboard directly from the roaster address");
  auto *j = cJSON_CreateObject();
  auto *a = cJSON_AddArrayToObject(j, "files");
  {
    Lock l;
    boolean(j, "sd", sdReady);
    for (auto &n : historyFiles)
      cJSON_AddItemToArray(a, cJSON_CreateString(n.c_str()));
  }
  app_history(-1);
  return json(r, j);
}
esp_err_t download(httpd_req_t *r) {
  if (!localRequestAllowed(r))
    return error(r, "403 Forbidden",
                 "Open the dashboard directly from the roaster address");
  char q[128]{}, name[80]{};
  if (httpd_req_get_url_query_str(r, q, sizeof q) != ESP_OK ||
      httpd_query_key_value(q, "name", name, sizeof name) != ESP_OK)
    return error(r, "400 Bad Request", "Missing filename");
  std::string path;
  {
    Lock l;
    if (sdReady &&
        std::find(historyFiles.begin(), historyFiles.end(), name) !=
            historyFiles.end() &&
        strchr(name, '/') == nullptr && strchr(name, '\\') == nullptr)
      path = sdMount + "/" + name;
  }
  if (path.empty())
    return error(r, "404 Not Found", "Roast unavailable");
  FILE *f = fopen(path.c_str(), "rb");
  if (!f)
    return error(r, "404 Not Found", "Roast unavailable");
  httpd_resp_set_type(r, "application/json");
  char buf[2048];
  size_t n;
  esp_err_t e = ESP_OK;
  while ((n = fread(buf, 1, sizeof buf, f)) > 0) {
    e = httpd_resp_send_chunk(r, buf, n);
    if (e != ESP_OK)
      break;
  }
  bool failed = ferror(f);
  fclose(f);
  if (failed)
    return ESP_FAIL;
  if (e == ESP_OK)
    e = httpd_resp_send_chunk(r, nullptr, 0);
  return e;
}
void restartTask(void *) {
  diagnostics_note("OTA restart requested");
  vTaskDelay(pdMS_TO_TICKS(1800));
  esp_restart();
}
esp_err_t update(httpd_req_t *r) {
  if (!localRequestAllowed(r))
    return error(r, "403 Forbidden",
                 "Open the dashboard directly from the roaster address");
  const esp_partition_t *p = esp_ota_get_next_update_partition(nullptr);
  if (!p || r->content_len < 1024 || size_t(r->content_len) > p->size)
    return error(r, "400 Bad Request",
                 "Upload the application OTA .bin (not merged USB image)");
  bool allowed;
  {
    Lock l;
    allowed = !changingNetwork && core.beginUpdate(app_now());
    if (allowed)
      core.notice = "Uploading firmware - controls locked";
  }
  if (!allowed)
    return error(r, "409 Conflict",
                 "OTA requires local Standalone, no roast, outputs off, no "
                 "fault or original panel");
  // Read and check the actual application header before erasing the inactive
  // slot.
  constexpr size_t prefixSize = sizeof(esp_image_header_t) +
                                sizeof(esp_image_segment_header_t) +
                                sizeof(esp_app_desc_t);
  uint8_t prefix[prefixSize];
  size_t prefixRead = 0, received = 0;
  esp_err_t e = ESP_OK;
  const char *stage = "receiving header";
  std::string reason;
  uint64_t started = app_now();
  // A single socket timeout can be a Wi-Fi pause. Retry within the overall
  // deadline, checking the idle interlock before every receive/flash write.
  auto receive = [&](char *data,size_t len)->int {
    for (;;) {
      { Lock l;
        if(!core.updateAllowed(app_now())){
          e=ESP_ERR_INVALID_STATE;reason="Roaster is no longer idle";return -1;
        }
      }
      if(app_now()-started>180000){e=ESP_ERR_TIMEOUT;reason="Upload exceeded 180 seconds";return -1;}
      int n=httpd_req_recv(r,data,len);
      if(n==HTTPD_SOCK_ERR_TIMEOUT)continue;
      if(n<=0){e=ESP_FAIL;reason="Upload connection ended before the complete image arrived";}
      return n;
    }
  };
  while (prefixRead < prefixSize) {
    int n=receive(reinterpret_cast<char *>(prefix)+prefixRead,prefixSize-prefixRead);
    if(n<=0)break;
    prefixRead+=n;
  }
  received=prefixRead;
  if (e == ESP_OK) {
    stage="validating header";
    esp_image_header_t ih{};esp_app_desc_t desc{};
    memcpy(&ih,prefix,sizeof ih);
    memcpy(&desc,prefix+sizeof(esp_image_header_t)+sizeof(esp_image_segment_header_t),sizeof desc);
    if(ih.magic!=ESP_IMAGE_HEADER_MAGIC){e=ESP_ERR_INVALID_ARG;reason="Use the application _ota.bin, not the merged _full.bin";}
    else if(ih.chip_id!=CONFIG_IDF_FIRMWARE_CHIP_ID){e=ESP_ERR_INVALID_ARG;reason="Image targets a different chip; ESP32-S31 is required";}
    else if(desc.magic_word!=ESP_APP_DESC_MAGIC_WORD){e=ESP_ERR_INVALID_ARG;reason="Application descriptor is missing or invalid";}
    else if(strncmp(desc.project_name,esp_app_get_description()->project_name,sizeof desc.project_name)!=0){e=ESP_ERR_INVALID_ARG;reason="Image is not a Cubean VIEWE Full application";}
  }
  esp_ota_handle_t handle=0;
  bool begun=false;
  char buf[2048];
  if(e==ESP_OK){
    stage="opening OTA slot";
    e=esp_ota_begin(p,OTA_WITH_SEQUENTIAL_WRITES,&handle);
    begun=e==ESP_OK;
  }
  if(e==ESP_OK){stage="writing header";e=esp_ota_write(handle,prefix,prefixRead);}
  while(e==ESP_OK&&received<size_t(r->content_len)){
    stage="receiving image";
    int n=receive(buf,std::min(sizeof buf,size_t(r->content_len)-received));
    if(n<=0)break;
    received+=n;stage="writing image";
    e=esp_ota_write(handle,buf,n);
  }
  if(e==ESP_OK){stage="verifying image";e=esp_ota_end(handle);begun=false;}
  if(begun)esp_ota_abort(handle);
  // Hold the idle interlock through the boot-target change.
  if(e==ESP_OK){
    Lock l;stage="selecting boot image";
    if(!core.updateAllowed(app_now())){e=ESP_ERR_INVALID_STATE;reason="Roaster is no longer idle";}
    else e=esp_ota_set_boot_partition(p);
  }
  if(e!=ESP_OK){
    std::string detail=std::string(stage)+": "+(reason.empty()?esp_err_to_name(e):reason)+
      " ("+std::to_string(received)+"/"+std::to_string(r->content_len)+" bytes). Current firmware retained.";
    {Lock l;core.endUpdate();core.notice="Update failed at "+std::string(stage)+": "+esp_err_to_name(e);}
    return error(r,"400 Bad Request",detail.c_str());
  }
  {
    Lock l;
    core.notice = "Firmware verified - restarting";
  }
  auto *j = cJSON_CreateObject();
  boolean(j, "ok", true);
  cJSON_AddStringToObject(j, "message",
                          "Image verified; restarting. Reconnect after boot.");
  auto out = json(r, j);
  if(xTaskCreate(restartTask, "ota_restart", 4096, nullptr, 1, nullptr)!=pdPASS)
    restartTask(nullptr); // selection already succeeded; don't leave a locked server
  return out;
}
void wifiEvent(void *, esp_event_base_t base, int32_t id, void *data) {
  if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    auto *e = static_cast<ip_event_got_ip_t *>(data);
    char ip[20];
    snprintf(ip, sizeof ip, IPSTR, IP2STR(&e->ip_info.ip));
    Lock l;
    networkAddress = ip;
    networkStatus = "Home Wi-Fi connected";
  } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
    {
      Lock l;
      networkAddress.clear();
      networkStatus =
          staConfigured
              ? "Home Wi-Fi reconnecting; hotspot available if enabled"
              : "Home Wi-Fi not configured";
    }
    if (staConfigured && !changingNetwork)
      esp_wifi_connect();
  }
}
std::string randomHex(size_t bytes) {
  std::string s;
  char b[3];
  for (size_t i = 0; i < bytes; ++i) {
    snprintf(b, sizeof b, "%02x", unsigned(esp_random() & 255));
    s += b;
  }
  return s;
}
// Keep the old slot available throughout first boot. No home Wi-Fi, SD,
 // Bluetooth client or hot roaster is needed to pass this self-check.
bool checkStartup(){
  if(!candidateBoot)return true;
  boot_checkpoint("Waiting for UI and control loop");
  uint64_t initial;
  {Lock l;initial=core.lastLive;}
  for(int n=0;n<100;n++){
    vTaskDelay(pdMS_TO_TICKS(100));
    if(!firstUiTick.load(std::memory_order_acquire))continue;
    Lock l;
    if(core.lastLive>initial&&app_now()>=2000&&!core.heat&&!core.pid&&!core.running)return true;
  }
  return false;
}
void finishStartup(bool ready){
  if(!candidateBoot)return;
  if(ready){
    boot_checkpoint("Confirming OTA candidate");
    ready=esp_ota_mark_app_valid_cancel_rollback()==ESP_OK;
  }
  {
    Lock l;
    if(ready){
      core.endUpdate();
      core.notice="Update confirmed - verify BT before heating";
    }else{
      core.notice="Update unconfirmed - restart when cool to restore";
    }
  }
  boot_checkpoint(ready?"OTA confirmed":"OTA not confirmed; heat locked");
}
void task(void *) {
  boot_checkpoint("Reading Wi-Fi settings");
  nvs_handle_t n;
  Config saved;
  bool haveNvs = nvs_open("cubean_net", NVS_READWRITE, &n) == ESP_OK;
  const std::string pass = "Capybara1";
  char value[48]{};
  size_t z = sizeof value;
  std::string apName;
  if (haveNvs && nvs_get_str(n, "ap_name", value, &z) == ESP_OK)
    apName = value;
  else
    apName = "Cubean-" + randomHex(2);
  if (haveNvs) {
    z = sizeof saved.ssid;
    nvs_get_str(n, "ssid", saved.ssid, &z);
    z = sizeof saved.password;
    nvs_get_str(n, "password", saved.password, &z);
    nvs_set_str(n, "ap_name", apName.c_str());
    nvs_erase_key(n, "key");
    nvs_erase_key(n, "ap_pass");
    nvs_commit(n);
    nvs_close(n);
  }
  {
    Lock l;
    networkPassword = pass;
    networkAPName = apName;
  }
  boot_checkpoint("Network interfaces");
  esp_err_t err = esp_netif_init();
  if (err == ESP_OK)
    err = esp_event_loop_create_default();
  if (err != ESP_OK) {
    {
      Lock l;
      networkStatus = "Wi-Fi initialization failed";
    }
    vTaskDelete(nullptr);
    return;
  }
  boot_checkpoint("Wi-Fi station and hotspot");
  esp_netif_create_default_wifi_sta();
  esp_netif_create_default_wifi_ap();
  wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
  boot_checkpoint("Wi-Fi driver init");
  err = esp_wifi_init(&init);
  if (err == ESP_OK)
    err = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifiEvent,
                                     nullptr);
  if (err == ESP_OK)
    err = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifiEvent,
                                     nullptr);
  wifi_config_t ap{};
  snprintf((char *)ap.ap.ssid, sizeof ap.ap.ssid, "%s", networkAPName.c_str());
  snprintf((char *)ap.ap.password, sizeof ap.ap.password, "%s", pass.c_str());
  ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
  ap.ap.max_connection = 4;
  ap.ap.channel = 1;
  if (err == ESP_OK)
    err = esp_wifi_set_storage(WIFI_STORAGE_RAM);
  if (err == ESP_OK)
    err = esp_wifi_set_mode(WIFI_MODE_APSTA);
  if (err == ESP_OK)
    err = esp_wifi_set_config(WIFI_IF_AP, &ap);
  staConfigured = saved.ssid[0] != 0;
  wifi_config_t sta{};
  memcpy(sta.sta.ssid, saved.ssid, strlen(saved.ssid));
  memcpy(sta.sta.password, saved.password, strlen(saved.password));
  if (err == ESP_OK && staConfigured)
    err = esp_wifi_set_config(WIFI_IF_STA, &sta);
  boot_checkpoint("Starting Wi-Fi radio");
  if (err == ESP_OK)
    err = esp_wifi_start();
  if (err != ESP_OK) {
    {
      Lock l;
      networkStatus = std::string("Wi-Fi failed: ") + esp_err_to_name(err);
    }
    vTaskDelete(nullptr);
    return;
  }
  {
    Lock l;
    networkAP = true;
    networkStatus = staConfigured
                        ? "Connecting to home Wi-Fi"
                        : "Hotspot ready - configure home Wi-Fi in browser";
  }
  esp_wifi_set_ps(WIFI_PS_NONE); // The powered display favors responsive controls.
  if (staConfigured)
    esp_wifi_connect();
  if(!checkStartup()){
    finishStartup(false);
    vTaskDelete(nullptr);
    return;
  }
  boot_checkpoint("Starting web server");
  httpd_config_t hc = HTTPD_DEFAULT_CONFIG();
  hc.max_uri_handlers = 18;
  hc.max_open_sockets = 7;
  hc.stack_size = 12288;
  hc.keep_alive_enable = true;
  hc.keep_alive_idle = 10;
  hc.keep_alive_interval = 5;
  hc.keep_alive_count = 3;
  hc.recv_wait_timeout = 5;
  hc.send_wait_timeout = 3;
  hc.lru_purge_enable = false;
  err = httpd_start(&server, &hc);
  if (err == ESP_OK) {
    auto route = [](const char *uri, httpd_method_t method,
                    esp_err_t (*fn)(httpd_req_t *), bool ws = false,
                    Source src = Source::Local) {
      httpd_uri_t u{};
      u.uri = uri;
      u.method = method;
      u.handler = fn;
      u.is_websocket = ws;
      if (ws) {
        u.ws_pre_handshake_cb = websocketPreHandshake;
        u.ws_post_handshake_cb = websocketPostHandshake;
      }
      u.user_ctx = reinterpret_cast<void *>(intptr_t(src));
      return httpd_register_uri_handler(server, &u);
    };
    err = route("/", HTTP_GET, index);
    if (err == ESP_OK) err = route("/cast", HTTP_GET, castPage);
    if (err == ESP_OK) err = route("/cast/native", HTTP_GET, nativeFrame);
    if (err == ESP_OK) err = route("/cast/frame", HTTP_GET, castFrame);
    if (err == ESP_OK)
      err = route("/layout.js", HTTP_GET, layoutScript);
    if (err == ESP_OK)
      err = route("/ws", HTTP_GET, websocket, true, Source::Web);
    if (err == ESP_OK)
      err = route("/artisan", HTTP_GET, websocket, true, Source::ArtisanWS);
    if (err == ESP_OK)
      err = route("/api/network", HTTP_GET, info);
    if (err == ESP_OK)
      err = route("/api/network", HTTP_POST, configure);
    if (err == ESP_OK)
      err = route("/api/history", HTTP_GET, history);
    if (err == ESP_OK)
      err = route("/api/download", HTTP_GET, download);
    if (err == ESP_OK)
      err = route("/api/recordings", HTTP_GET, recordings);
    if (err == ESP_OK)
      err = route("/api/update", HTTP_POST, update);
    if (err == ESP_OK)
      err = route("/api/diagnostics", HTTP_GET, diagnostics);
    if (err == ESP_OK)
      err = route("/api/probes", HTTP_GET, probeData);
    if (err == ESP_OK)
      err = route("/api/decoder", HTTP_GET, decoderData);
    if (err == ESP_OK)
      err = route("/api/roast-files", HTTP_GET, roastFiles);
    if (err == ESP_OK)
      err = route("/api/roast-files", HTTP_POST, uploadRoastFile);
  }
  if (err != ESP_OK) {
    Lock l;
    networkStatus = "Web server failed to start";
  }
  finishStartup(err==ESP_OK);
  for (;;) {
    Config cfg;
    if (xQueueReceive(configQueue, &cfg, portMAX_DELAY) != pdTRUE)
      continue;
    bool allowed;
    {
      Lock l;
      allowed = core.beginNetworkSetup(app_now());
    }
    if (!allowed) {
      changingNetwork = false;
      continue;
    }
    if (cfg.toggle) {
      bool enabled;
      {
        Lock l;
        enabled = networkAP;
      }
      esp_err_t e =
          esp_wifi_set_mode(enabled ? WIFI_MODE_STA : WIFI_MODE_APSTA);
      {
        Lock l;
        if (e == ESP_OK)
          networkAP = !enabled;
        else
          networkStatus = "Hotspot change failed";
      }
    } else {
      bool stored = nvs_open("cubean_net", NVS_READWRITE, &n) == ESP_OK;
      if (stored) {
        stored = nvs_set_str(n, "ssid", cfg.ssid) == ESP_OK &&
                 nvs_set_str(n, "password", cfg.password) == ESP_OK &&
                 nvs_commit(n) == ESP_OK;
        nvs_close(n);
      }
      if (stored) {
        esp_wifi_disconnect();
        wifi_config_t sc{};
        memcpy(sc.sta.ssid, cfg.ssid, strlen(cfg.ssid));
        memcpy(sc.sta.password, cfg.password, strlen(cfg.password));
        auto e = esp_wifi_set_config(WIFI_IF_STA, &sc);
        staConfigured = true;
        changingNetwork = false;
        if (e == ESP_OK)
          e = esp_wifi_connect();
        Lock l;
        networkStatus = e == ESP_OK ? "Connecting to home Wi-Fi"
                                    : "Could not apply Wi-Fi settings";
      } else {
        Lock l;
        networkStatus = "Wi-Fi settings could not be saved";
      }
    }
    {
      Lock l;
      core.endUpdate();
    }
    changingNetwork = false;
  }
}
} // namespace
void network_start() {
  configQueue = xQueueCreate(1, sizeof(Config));
  if (configQueue)
    if(xTaskCreate(task, "cubean_net", 12288, nullptr, 2, nullptr)==pdPASS)return;
  boot_checkpoint("Failed to start network task");
  Lock l;
  networkStatus = "Not enough memory to start Wi-Fi";
  core.notice = candidateBoot?"Update unconfirmed - restart when cool to restore":"Wi-Fi could not start";
}
void network_toggle_ap() {
  if (!configQueue)
    return;
  bool allowed;
  {
    Lock l;
    allowed = core.networkSetupAllowed(app_now());
    if (!allowed)
      core.notice =
          "Use idle Standalone or unclaimed Standalone Web for Wi-Fi setup";
  }
  if (allowed) {
    Config c;
    c.toggle = true;
    xQueueSend(configQueue, &c, 0);
  }
}
