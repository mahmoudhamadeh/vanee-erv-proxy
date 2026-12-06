#pragma once
#include <cmath>
namespace esphome {
namespace sensor {
class Sensor {
 public:
  float state{NAN};
  int publishes{0};
  void publish_state(float v) { state = v; publishes++; }
};
}  // namespace sensor
}  // namespace esphome
