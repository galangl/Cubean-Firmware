"""Use actual 0.9.6 startup checks; stub time, IDF OTA metadata and UI tick."""
from pathlib import Path
import subprocess, tempfile, os
root=Path(__file__).resolve().parents[1]
src=(root/'main/network.cpp').read_text()
probe=src[src.index("static std::atomic<bool> firstUiTick"):src.index("extern std::string sdMount")]
gate=src[src.index("bool checkStartup()"):src.index("void task(void *) {")]
cpp=r'''
#include "core.hpp"
#include <atomic>
#include <cassert>
#include <cstdio>
using namespace cubean;
Core core;
int apiCalls=0,ret=0,app=1;
enum esp_ota_img_states_t {ESP_OTA_IMG_UNDEFINED,ESP_OTA_IMG_PENDING_VERIFY,ESP_OTA_IMG_VALID};
esp_ota_img_states_t state=ESP_OTA_IMG_PENDING_VERIFY;
int*esp_ota_get_running_partition(){return &app;}
int esp_ota_get_state_partition(const int*,esp_ota_img_states_t*s){*s=state;return 0;}
int esp_ota_mark_app_valid_cancel_rollback(){++apiCalls;return ret;}
struct Lock{};
void diagnostics_note(const char*){}
void boot_checkpoint(const char*){}
constexpr int ESP_OK=0;
uint64_t now=0;
uint64_t app_now(){return now;}
bool ui=true,control=true;
void boot_ui_ready();
void vTaskDelay(int ms){now+=ms;if(ui)boot_ui_ready();if(control)core.tick(now);}
int pdMS_TO_TICKS(int ms){return ms;}
''' + probe + gate + r'''
int main(){
 for(int n=0;n<6;n++){
  core=Core{};now=0;firstUiTick.store(false);apiCalls=0;
  state=n==5?ESP_OTA_IMG_VALID:ESP_OTA_IMG_PENDING_VERIFY;
  control=n!=1;ui=n!=2;ret=n==4?-1:0;boot_begin();
  if(n==5){
   assert(!core.maintenance&&checkStartup()&&now==0);
   finishStartup(true);assert(apiCalls==0);continue;
  }
  core.temp=35;core.lastRx=0;
  assert(core.maintenance&&!core.command("OT1;55",Source::Local,0).empty());
  assert(!core.command("PREHEAT;200",Source::Web,0).empty()&&!core.pid);
  bool pass=checkStartup();assert(pass==(ui&&control));
  finishStartup(pass&&n!=3);
  assert(now>=2000&&apiCalls==int(n==0||n==4));
  assert(core.maintenance==(n!=0));
  assert(core.heat==0&&!core.pid&&!core.running);
  // The emergency path must still work while acceptance is blocked.
  assert(core.command("ESTOP",Source::Local,now).empty()&&core.cooling);
 }
 puts("PASS: ordinary boot, pending image, UI/control stall, server rejection, mark-valid failure, heat inhibited during checks, STOP available.");
}
'''
with tempfile.TemporaryDirectory() as td:
 p=Path(td)/'gate.cpp';p.write_text(cpp);exe=p.with_suffix('')
 subprocess.run(['g++','-std=c++17','-no-pie','-fsanitize=address,undefined','-I',root/'main',p,root/'main/vendor/pid_v1/PID_v1.cpp','-o',exe],check=True)
 subprocess.run([exe],check=True,env={**os.environ,'ASAN_OPTIONS':'detect_leaks=0'})
