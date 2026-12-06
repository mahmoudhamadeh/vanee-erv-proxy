#pragma once
// PC stand-in for an ESPHome select: records what the component publishes; user_select() plays a
// choice made in Home Assistant.
#include <string>
namespace esphome {
namespace select {
class Select {
 public:
  virtual ~Select() = default;
  std::string state;
  int publishes{0};
  void publish_state(const std::string &s) { state = s; publishes++; }
  void user_select(const std::string &v) { this->control(v); }

 protected:
  virtual void control(const std::string &value) = 0;
};
}  // namespace select
}  // namespace esphome
