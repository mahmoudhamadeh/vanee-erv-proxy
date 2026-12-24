#pragma once
// PC stand-in for ESPHome preferences: one map that survives a simulated restart.
#include <cstdint>
#include <cstring>
#include <map>
#include <vector>
namespace esphome {
inline std::map<uint32_t, std::vector<uint8_t>> sim_flash;
class ESPPreferenceObject {
 public:
  ESPPreferenceObject() = default;
  explicit ESPPreferenceObject(uint32_t key) : key_(key) {}
  template<typename T> bool save(const T *v) {
    auto *b = reinterpret_cast<const uint8_t *>(v);
    sim_flash[key_].assign(b, b + sizeof(T));
    return true;
  }
  template<typename T> bool load(T *v) {
    auto it = sim_flash.find(key_);
    if (it == sim_flash.end() || it->second.size() != sizeof(T)) return false;
    std::memcpy(v, it->second.data(), sizeof(T));
    return true;
  }

 protected:
  uint32_t key_{0};
};
struct ESPPreferences {
  template<typename T> ESPPreferenceObject make_preference(uint32_t key) { return ESPPreferenceObject(key); }
};
inline ESPPreferences sim_preferences;
inline ESPPreferences *global_preferences = &sim_preferences;
}  // namespace esphome
