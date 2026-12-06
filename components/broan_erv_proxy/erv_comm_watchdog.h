#pragma once

#include "esphome/core/log.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace esphome {
namespace broan_erv_proxy {

// ---------------------------------------------------------------------------------------------
// ERV communication watchdog (used from the YAML, called once a second). Pure logic.
//
//  - ERV fault while linked (5 s silence, or no first full read): DROP -> the YAML drops the relays,
//    so the screen talks to the ERV directly and shows its own fault if the ERV really is dead.
//  - RETRY -> the YAML switches the relays back on: 1 min after the first fault, 5 min after the
//    second, then every 15 min. A retry that faults again drops again.
//  - RECOVERED once the ERV answers again after a retry.
//  - wanted = the proxy should be in the path (boot finished, bypass switch off, no OTA running).
// ---------------------------------------------------------------------------------------------
class ErvCommWatchdog {
 public:
  enum Action : uint8_t { NONE = 0, DROP = 1, RETRY = 2, RECOVERED = 3 };

  Action tick(uint32_t now, bool wanted, bool link_active, bool fault, bool ok) {
    if (!wanted) {
      this->lost_ = false;
      this->fails_ = 0;
      return NONE;
    }
    if (link_active) {
      if (fault) {
        this->lost_ = true;
        this->lost_at_ = now;
        if (this->fails_ < 250) this->fails_++;
        ESP_LOGW("erv_comm", "No communication with the ERV: relays off (screen <-> ERV direct). Retry in %u min",
                 (unsigned) (retry_delay_ms(this->fails_) / 60000));
        return DROP;
      }
      if (this->lost_ && ok) {
        this->lost_ = false;
        this->fails_ = 0;
        ESP_LOGI("erv_comm", "ERV communication is back");
        return RECOVERED;
      }
      return NONE;
    }
    if (this->lost_ && now - this->lost_at_ >= retry_delay_ms(this->fails_)) {
      ESP_LOGI("erv_comm", "Retrying the ERV link (attempt %u)", (unsigned) this->fails_);
      this->lost_at_ = now;   // if the relays don't come on for any reason, wait a full delay again
      return RETRY;
    }
    return NONE;
  }

  bool lost() const { return this->lost_; }
  static uint32_t retry_delay_ms(uint8_t fails) { return fails <= 1 ? 60000u : (fails == 2 ? 300000u : 900000u); }

 protected:
  bool lost_{false};
  uint8_t fails_{0};
  uint32_t lost_at_{0};
};

}  // namespace broan_erv_proxy
}  // namespace esphome
