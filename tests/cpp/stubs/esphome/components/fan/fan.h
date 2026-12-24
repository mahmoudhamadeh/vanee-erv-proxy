#pragma once
// PC stand-in for an ESPHome fan (API of 2026.11): the parts ErvFan uses. user_*() play what Home
// Assistant sends, including ESPHome's own rules (a speed drops the preset; "on" with speed 0 = full speed).
#include <cstring>
#include <optional>
#include <string>
#include <vector>
namespace esphome {
namespace fan {
class FanTraits {
 public:
  FanTraits() = default;
  FanTraits(bool, bool speed, bool, int count) : speed_(speed), count_(count) {}
  int supported_speed_count() const { return count_; }

 protected:
  bool speed_{false};
  int count_{0};
};
class FanCall {
 public:
  std::optional<bool> state;
  std::optional<int> speed;
  const char *preset{nullptr};
  std::optional<bool> get_state() const { return state; }
  std::optional<int> get_speed() const { return speed; }
  const char *get_preset_mode() const { return preset; }
};
class Fan {
 public:
  virtual ~Fan() = default;
  bool state{false};
  int speed{0};
  int publishes{0};
  std::string preset;
  virtual FanTraits get_traits() = 0;
  void publish_state() { publishes++; }
  void user_on() {
    FanCall c;
    c.state = true;
    if (!state && preset.empty() && speed == 0) c.speed = get_traits().supported_speed_count();
    control(c);
  }
  void user_off() { FanCall c; c.state = false; control(c); }
  void user_percent(int p) { FanCall c; c.state = true; c.speed = p; control(c); }
  void user_preset(const char *p) { FanCall c; c.preset = p; control(c); }

 protected:
  virtual void control(const FanCall &call) = 0;
  void wire_preset_modes_(FanTraits &) {}
  bool set_preset_mode_(const char *p) { preset = p; return true; }
  void clear_preset_mode_() { preset.clear(); }
};
}  // namespace fan
}  // namespace esphome
