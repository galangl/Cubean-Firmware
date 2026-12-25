#include "app.hpp"
#include "esp_timer.h"
#include "crack_monitor.hpp"
#include "roast_audio.hpp"
#include "driver/i2s_std.h"
#include "bsp/esp-bsp.h"
#include "esp_codec_dev.h"
#include "board_pins.hpp"
#include "driver/gpio.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "meow_pcm.h"
#include "rawr_pcm.h"
int soundVolume=40;
bool soundMuted=false,audioReady=false;
std::string audioStatus="Starting audio";
namespace {
struct Cue{int kind;bool preview;};
QueueHandle_t cues=nullptr;
// One owner for both sides of the ES8389. The BSP microphone constructor
// writes shared codec registers: call it only once, with the PA gated.
struct Mic {
 esp_codec_dev_handle_t device=nullptr;
 i2s_chan_handle_t rx=nullptr;
 bool attempted=false;
 int error=0;
 crack::Stream stream{};
 int open(esp_codec_dev_sample_info_t& fs,esp_codec_dev_handle_t speaker) {
  if(attempted) return error;
  attempted=true;
  error=bsp_audio_poweramp_enable(false);
  if(!error) {
   device=bsp_audio_codec_microphone_init();
   error=device?esp_codec_dev_open(device,&fs):-1;
  }
  if(!error)error=esp_codec_dev_set_in_gain(device,24.5f);
  if(!error)error=bsp_i2s_get_handles(nullptr,&rx);
  if(!error&&!rx)error=-2;
  int dac=esp_codec_dev_set_out_mute(speaker,false);
  int pa=bsp_audio_poweramp_enable(true);
  if(!error)error=dac?dac:pa;
  return error;
 }
};
void status(const char*stage,int err=0,bool ready=true){
 char b[112];if(err)snprintf(b,sizeof b,"%s failed: %d",stage,err);else snprintf(b,sizeof b,"%s",stage);
 xSemaphoreTake(coreMutex,portMAX_DELAY);audioStatus=b;audioReady=ready&&!err;xSemaphoreGive(coreMutex);
}
void worker(void*){
 static_assert(BSP_POWER_AMP_IO == cubean::board::amplifierEnable);
 esp_codec_dev_handle_t codec=bsp_audio_codec_speaker_init();int err;
 if(!codec){status("VIEWE DAC init",-1);vTaskDelete(nullptr);return;}
 // ES8389 no-MCLK coefficient table supports 48 kHz/16 bit (ratio 64,
 // 3.072 MHz); 24 kHz/16 bit has no matching entry in this driver.
 esp_codec_dev_sample_info_t fs{};fs.sample_rate=48000;fs.channel=2;fs.bits_per_sample=16;
 if((err=esp_codec_dev_open(codec,&fs))!=ESP_CODEC_DEV_OK){status("Open 48k/16bit",err);vTaskDelete(nullptr);return;}
 if((err=esp_codec_dev_set_out_mute(codec,false))!=ESP_CODEC_DEV_OK){status("DAC unmute",err);vTaskDelete(nullptr);return;}
 if((err=bsp_audio_poweramp_enable(true))!=ESP_OK){status("PA GPIO47 enable",err);vTaskDelete(nullptr);return;}
 status("Codec open; audio not yet verified");
 Cue cue;int16_t stereo[512];
 static Mic mic;
 bool reading=false;uint32_t taps=0;
 while(true){
  if(xQueueReceive(cues,&cue,reading?0:pdMS_TO_TICKS(100))!=pdTRUE) {
   if(xSemaphoreTake(coreMutex,pdMS_TO_TICKS(3))!=pdTRUE)continue;
   auto& rec=roast_audio::capture;
   const bool record=rec.active();
   const uint32_t session=core.session;
   auto req=crack::panel.request(core,app_now(),record);
   xSemaphoreGive(coreMutex);
   reading=record || req.mode!=crack::Mode::Idle;
   if(!reading){mic.stream.interrupt(); continue;}
   size_t bytes=0;
   int rc=mic.open(fs,codec);
   if(!rc)rc=i2s_channel_read(mic.rx,stereo,crack::frames*4,&bytes,60);
   if(!rc && bytes!=crack::frames*4)rc=-3;
   const auto firstTouch=crack::touches.take();
   if(firstTouch)++taps;
   const auto now=app_now();
   const int64_t beforeDSP=esp_timer_get_time();
   bool publish=rc || mic.stream.input(req,now,taps,stereo,{firstTouch});
   if(!rc)mic.stream.accountCost(uint32_t(esp_timer_get_time()-beforeDSP));
   if(publish || record) {
    xSemaphoreTake(coreMutex,portMAX_DELAY);
    if(publish)crack::panel.publish(req,mic.stream.value,rc,core,app_now(),rec.active());
    if(record)rec.push(session,now,core,crack::panel.reading,taps,rc?nullptr:stereo);
    xSemaphoreGive(coreMutex);
   }
   if(rc){reading=false;mic.stream.interrupt();}
   continue;
  }
  xSemaphoreTake(coreMutex,portMAX_DELAY);
  bool skip=roast_audio::capture.active();
  xSemaphoreGive(coreMutex);
  if(skip)continue;
  // Stop analyzing for the entire cue and drain the speaker tail on resume.
  mic.stream.pause();
  const int16_t*pcm=cue.kind==1?rawrPcm:meowPcm;
  const size_t sourceCount=cue.kind==1?sizeof(rawrPcm)/2:sizeof(meowPcm)/2;
  const size_t count=cue.kind==2?48000:sourceCount*2;
  int lastVolume=-1;bool completed=true;unsigned buffers=0;
  for(size_t pos=0;pos<count;){
   xSemaphoreTake(coreMutex,portMAX_DELAY);bool enabled=!soundMuted&&soundVolume>0&&(cue.preview||themeId==3);int vol=soundVolume;skip=roast_audio::capture.active();xSemaphoreGive(coreMutex);
   if(skip){completed=false;break;}
   if(!enabled){status("Silent: muted, zero volume or theme");completed=false;break;}
   if(vol!=lastVolume){if((err=esp_codec_dev_set_out_vol(codec,vol))!=ESP_CODEC_DEV_OK){status("Volume",err);completed=false;break;}lastVolume=vol;}
   size_t n=std::min(size_t(256),count-pos);
   for(size_t i=0;i<n;i++){
    size_t k=pos+i;int16_t sample;
    if(cue.kind==2){float fade=std::min(1.f,std::min(k/480.f,(count-1-k)/480.f));sample=int16_t(6000.f*fade*std::sin(6.283185307f*440.f*k/48000.f));}
    else {size_t j=k/2;sample=(k&1)?int16_t((int(pcm[j])+int(pcm[std::min(j+1,sourceCount-1)]))/2):pcm[j];}
    stereo[2*i]=stereo[2*i+1]=sample; // Identical audio on both VIEWE speaker outputs.
   }
   if((err=esp_codec_dev_write(codec,stereo,n*4))!=ESP_CODEC_DEV_OK){status("I2S write",err);completed=false;break;}
   pos+=n;++buffers;
  }
  if(completed){char b[112];snprintf(b,sizeof b,"%u buffers sent; listen to verify",buffers);status(b);}
 }
}
}
void app_sound(int kind,bool preview){if(cues){Cue c{kind,preview};xQueueOverwrite(cues,&c);}}
void audio_start(){cues=xQueueCreate(1,sizeof(Cue));if(!cues){status("Audio queue",-1);return;}if(xTaskCreate(worker,"cat_audio",6144,nullptr,2,nullptr)!=pdPASS){vQueueDelete(cues);cues=nullptr;status("Audio task",-1);}}
