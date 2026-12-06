#pragma once
// PC stand-in for ESPHome's hal.h: time comes from the simulation clock (see harness.h).
#include <cstdint>
namespace esphome {
uint32_t millis();
void delay(uint32_t ms);
}  // namespace esphome
