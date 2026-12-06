#pragma once

#include "esphome/components/number/number.h"
#include "esphome/components/select/select.h"

#include <string>

namespace esphome {
namespace broan_erv_proxy {

class BroanErvProxy;

// Which ERV setting a native select or number controls.
enum class ErvControl : uint8_t {
  MODE,                  // select: operating mode
  HUMIDITY_CONTROL,      // select: Off / Dehumidify / Humidistat
  FAN_SPEED,             // number 1-3
  INTERMITTENT_MINUTES,  // number 10-55 min/hr
  HUMIDITY_SETPOINT,     // number 20-60 %RH
  TURBO_HOURS,           // number 1-4 h
};

// Native select. The proxy publishes the ERV's value when it changes; a user choice goes to the proxy.
class ErvSelect : public select::Select {
 public:
  void set_parent(BroanErvProxy *parent, ErvControl what) {
    this->parent_ = parent;
    this->what_ = what;
  }

 protected:
  void control(const std::string &value) override;
  BroanErvProxy *parent_{nullptr};
  ErvControl what_{ErvControl::MODE};
};

// Native number, same idea as ErvSelect.
class ErvNumber : public number::Number {
 public:
  void set_parent(BroanErvProxy *parent, ErvControl what) {
    this->parent_ = parent;
    this->what_ = what;
  }

 protected:
  void control(float value) override;
  BroanErvProxy *parent_{nullptr};
  ErvControl what_{ErvControl::FAN_SPEED};
};

}  // namespace broan_erv_proxy
}  // namespace esphome
