#pragma once
// PC stand-in for ESPHome logging. Lines go to the simulation log (harness.h), which tests can
// search, and are printed when SIM_VERBOSE is set in the environment.
#include <cstdio>
namespace esphome { void sim_log(char level, const char *tag, const char *fmt, ...); }
#define ESP_LOGE(tag, ...) ::esphome::sim_log('E', tag, __VA_ARGS__)
#define ESP_LOGW(tag, ...) ::esphome::sim_log('W', tag, __VA_ARGS__)
#define ESP_LOGI(tag, ...) ::esphome::sim_log('I', tag, __VA_ARGS__)
#define ESP_LOGD(tag, ...) ::esphome::sim_log('D', tag, __VA_ARGS__)
#define ESP_LOGV(tag, ...) ::esphome::sim_log('V', tag, __VA_ARGS__)
