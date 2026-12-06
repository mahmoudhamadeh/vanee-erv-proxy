#pragma once
// PC stand-in for an ESPHome number: records what the component publishes; user_set() plays a value
// set in Home Assistant.
#include <cmath>
namespace esphome {
namespace number {
class Number {
 public:
  virtual ~Number() = default;
  float state{NAN};
  int publishes{0};
  void publish_state(float v) { state = v; publishes++; }
  void user_set(float v) { this->control(v); }

 protected:
  virtual void control(float value) = 0;
};
}  // namespace number
}  // namespace esphome
