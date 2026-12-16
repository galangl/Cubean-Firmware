#include "app.hpp"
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
 while(true){
  if(xQueueReceive(cues,&cue,portMAX_DELAY)!=pdTRUE)continue;
  const int16_t*pcm=cue.kind==1?rawrPcm:meowPcm;
  const size_t sourceCount=cue.kind==1?sizeof(rawrPcm)/2:sizeof(meowPcm)/2;
  const size_t count=cue.kind==2?48000:sourceCount*2;
  int lastVolume=-1;bool completed=true;unsigned buffers=0;
  for(size_t pos=0;pos<count;){
   xSemaphoreTake(coreMutex,portMAX_DELAY);bool enabled=!soundMuted&&soundVolume>0&&(cue.preview||themeId==3);int vol=soundVolume;xSemaphoreGive(coreMutex);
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
void audio_start(){cues=xQueueCreate(1,sizeof(Cue));if(!cues){status("Audio queue",-1);return;}if(xTaskCreate(worker,"cat_audio",4096,nullptr,2,nullptr)!=pdPASS){vQueueDelete(cues);cues=nullptr;status("Audio task",-1);}}
