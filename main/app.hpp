#pragma once
#include "core.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
extern cubean::Core core;
extern SemaphoreHandle_t coreMutex;
uint64_t app_now();
std::string app_command(const std::string &s,cubean::Source source,uint32_t epoch=0,uint32_t revision=0);
void app_select(cubean::Source source);
void runtime_start();
void board_init();
void board_run_ui();
bool board_flipped();
bool board_flip(bool flipped);
bool board_save_orientation();
bool board_mount_sd();
void ui_start();
void ble_start();
void publishOutputs();
void ble_reply(const std::string &s);
void ble_disconnected();
extern bool sdReady,sdFailed;

#include <vector>
extern int themeId;
extern std::vector<std::string> historyFiles;
#include "roast_files.hpp"
extern std::vector<roast_files::Entry> storedFiles;
void app_files(const char *name);
extern std::vector<cubean::Sample> referenceSamples;
extern std::string referenceName;
void app_save_settings();
void app_history(int index);

extern bool displayF,showRor;
extern int brightness,controlStep;
void app_brightness();

extern int soundVolume;
extern bool soundMuted,audioReady;
void audio_start();
void app_sound(int kind,bool preview=false);

extern std::string audioStatus;

void network_start();
void boot_checkpoint(const char *label);
void boot_begin();
void boot_ui_ready();
void network_toggle_ap();
extern std::string networkStatus,networkAddress,networkAPName,networkPassword;
extern bool networkAP;

void diagnostics_boot();
void diagnostics_load();
void diagnostics_note(const char*label,int source=255,int stage=3);
bool diagnostics_control(const std::string&line,cubean::Source source,int stage);
void diagnostics_sample(const cubean::Core&state);
const char*app_reset_reason();
std::string app_diagnostics_text();
std::string app_diagnostics_json();

const char* app_boot_id();
