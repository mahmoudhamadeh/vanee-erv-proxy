#pragma once
// PC stand-in for ESPHome's component.h: just enough for BroanErvProxy to compile.
namespace esphome {
class Component {
 public:
  virtual ~Component() = default;
  virtual void setup() {}
  virtual void loop() {}
};
class HighFrequencyLoopRequester {
 public:
  void start() {}
  void stop() {}
};
}  // namespace esphome
