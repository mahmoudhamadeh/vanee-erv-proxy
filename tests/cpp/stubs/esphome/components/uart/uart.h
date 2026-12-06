#pragma once
// PC stand-in for an ESPHome UART: rx holds bytes that have "arrived" from the wire; tx collects
// what the component writes (the harness moves it onto the simulated bus).
#include <cstdint>
#include <deque>
#include <vector>
namespace esphome {
namespace uart {
class UARTComponent {
 public:
  std::deque<uint8_t> rx;
  std::vector<uint8_t> tx;
  int available() { return (int) rx.size(); }
  bool read_byte(uint8_t *b) {
    if (rx.empty()) return false;
    *b = rx.front();
    rx.pop_front();
    return true;
  }
  void write_array(const std::vector<uint8_t> &d) { tx.insert(tx.end(), d.begin(), d.end()); }
  void flush() {}
};
}  // namespace uart
}  // namespace esphome
