#pragma once

#include "esphome/core/log.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace esphome {
namespace broan_erv_proxy {

// ---------------------------------------------------------------------------------------------
// "Nest in charge" decisions (used from the YAML). Pure logic, no bus access, so it is testable
// on a PC. Mode bytes: 0x01 Standby, 0x09 Continuous LOW, 0x0B MED, 0x0A HIGH, 0x0C Turbo.
//
//  - While the Nest calls: speed by outdoor temperature (>= 5 C HIGH, 5..-10 C MED, < -10 C LOW,
//    1 C either side of each threshold as hysteresis). Call ends: Standby.
//  - Summer band, the mirror image: hot or humid outdoor air also lowers the speed. MED from 28 C or a dew
//    point of 18 C, LOW from 32 C or a dew point of 21 C (1 C either side as hysteresis). The lower of
//    the winter and summer speeds wins. Temperature and dew point come from Home Assistant's weather
//    (set_weather); without it only temperature is used, estimated from the intake reading.
//  - Outdoor temperature = intake temperature, but only once both fans have moved air for 2 min
//    (when idle the intake sensor reads warm air sitting in the unit). Until the first reading: MED
//    when starting from Standby or another mode; a Continuous speed already running is kept.
//    Each time the fans have run 2 min after a stop, the reading is fresh: the speed is corrected
//    at once and straight to the right band (the 5-min limit is only there to stop flapping).
//  - Call edges (and enabling "Nest in charge", boot, end of a bypass or an ERV fault) act at once.
//    During a call the speed is re-checked periodically and changed at most every 5 min.
//  - A change only counts as done once the ERV has been seen in that mode (8 s or more after the
//    write, when the proxy no longer shows its own prediction). Until then it is sent again every
//    10 s, 6 tries. After that, a different mode means someone changed it by hand: respected until
//    the next call edge.
//  - Nothing changes while the ERV is defrosting; the pending change runs when the defrost ends
//    (at most 15 min later), so a defrost is never cut short by Standby.
//  - A Turbo is never interrupted: whatever is due waits and runs when the Turbo ends.
// ---------------------------------------------------------------------------------------------
class NestVentController {
 public:
  static constexpr uint32_t SETTLE_MS = 120000;
  static constexpr uint32_t MIN_CHANGE_MS = 300000;
  static constexpr uint32_t DEFROST_MAX_HOLD_MS = 900000;
  static constexpr uint32_t CONFIRM_MS = 8000;
  static constexpr uint32_t REISSUE_MS = 10000;
  static constexpr uint8_t MAX_TRIES = 6;

  // Call every ~10 s with the offset-corrected intake temperature and both airflows
  // (NAN for all three while the proxy is off the buses).
  void observe(uint32_t now, float intake_c, float supply_cfm, float exhaust_cfm) {
    const bool flowing = !std::isnan(intake_c) && !std::isnan(supply_cfm) && !std::isnan(exhaust_cfm) &&
                         supply_cfm > 20.0f && exhaust_cfm > 20.0f;
    if (flowing && !this->flowing_) this->flow_since_ = now;
    this->flowing_ = flowing;
    if (!flowing) this->settled_ = false;
    if (flowing && now - this->flow_since_ >= SETTLE_MS) {
      if (!this->settled_) {
        // First trustworthy reading of this run (the remembered one may be hours old).
        this->settled_ = true;
        this->fresh_outdoor_ = true;      // the next speed decision may skip the 5-min limit once
        this->band_provisional_ = true;   // ...and goes straight to the right band
        ESP_LOGI("nest", "Outdoor temperature: %.1f C (intake, fans running 2 min)", intake_c);
      }
      this->outdoor_c_ = intake_c;
    }
  }

  // Outdoor temperature and dew point from Home Assistant, NAN when not available. Call before decide().
  void set_weather(float temp_c, float dew_point_c) {
    this->weather_c_ = temp_c;
    this->dew_point_c_ = dew_point_c;
  }

  // Returns the mode byte to write now, or 0 for "nothing to do".
  // current_mode: the selected mode from the ERV (0 = not known right now).
  uint8_t decide(uint32_t now, bool call, bool edge, uint8_t current_mode, bool defrost) {
    if (defrost && !this->defrost_prev_) this->defrost_since_ = now;
    this->defrost_prev_ = defrost;
    const bool hold = defrost && (now - this->defrost_since_ < DEFROST_MAX_HOLD_MS);
    if (edge) this->pending_ = true;

    // Mode not known (ERV starting up): wait. Turbo: never interrupted.
    if (current_mode == 0 || current_mode == 0x0C) {
      if (this->last_target_ != 0 && !this->confirmed_) this->pending_ = true;   // redo our last change afterwards
      if (current_mode == 0x0C && this->pending_ && !this->turbo_logged_) {
        ESP_LOGI("nest", "Turbo running: the Nest change waits until it ends");
        this->turbo_logged_ = true;
      }
      return 0;
    }
    this->turbo_logged_ = false;

    const bool continuous = current_mode == 0x09 || current_mode == 0x0B || current_mode == 0x0A;
    uint8_t target;
    if (!call) target = 0x01;
    else if (std::isnan(this->outdoor_c_) && continuous) target = current_mode;   // keep it until known
    else target = this->band_mode_();

    if (this->pending_) {
      if (hold) {
        if (!this->hold_logged_) {
          ESP_LOGI("nest", "Defrost running: %s waits until it ends", mode_name(target));
          this->hold_logged_ = true;
        }
        return 0;
      }
      this->pending_ = false;
      this->hold_logged_ = false;
      if (current_mode != target)
        ESP_LOGI("nest", "Ventilation call %s -> %s (outdoor %s)", call ? "ON" : "OFF", mode_name(target),
                 this->outdoor_str_().c_str());
      return this->issue_(now, target, current_mode);
    }

    // Our last change has not been seen on the ERV yet.
    if (this->last_target_ != 0 && !this->confirmed_) {
      if (current_mode == this->last_target_) {
        if (now - this->issued_ms_ >= CONFIRM_MS) this->confirmed_ = true;
        return 0;
      }
      if (hold || now - this->issued_ms_ < REISSUE_MS) return 0;
      if (this->tries_ >= MAX_TRIES) {
        if (!this->gave_up_) {
          ESP_LOGW("nest", "ERV did not go to %s after %u tries; waiting for the next Nest call change",
                   mode_name(this->last_target_), (unsigned) MAX_TRIES);
          this->gave_up_ = true;
        }
        return 0;
      }
      const uint8_t tries = this->tries_ + 1;
      ESP_LOGW("nest", "ERV is not in %s yet: sending it again (try %u of %u)", mode_name(target),
               (unsigned) tries, (unsigned) MAX_TRIES);
      const uint8_t out = this->issue_(now, target, current_mode);
      this->tries_ = tries;
      return out;
    }

    // Periodic re-check: only adjust the speed of a call we are running ourselves. A mode that
    // differs from a confirmed change was set by hand.
    if (!call || this->last_target_ == 0x01 || current_mode != this->last_target_) return 0;
    if (target == current_mode) {
      this->fresh_outdoor_ = false;   // already right: nothing to correct
      return 0;
    }
    if (hold) return 0;
    if (!this->fresh_outdoor_ && now - this->last_change_ms_ < MIN_CHANGE_MS) return 0;
    ESP_LOGI("nest", "Outdoor %s -> speed %s%s", this->outdoor_str_().c_str(), mode_name(target),
             this->fresh_outdoor_ ? " (fresh outdoor reading)" : "");
    this->fresh_outdoor_ = false;
    return this->issue_(now, target, current_mode);
  }

  float outdoor_c() const { return this->outdoor_c_; }
  bool pending() const { return this->pending_; }
  bool confirmed() const { return this->confirmed_; }

  static const char *mode_name(uint8_t m) {
    switch (m) {
      case 0x01: return "Standby";
      case 0x09: return "Continuous LOW";
      case 0x0B: return "Continuous MED";
      case 0x0A: return "Continuous HIGH";
      default:   return "?";
    }
  }

 protected:
  uint8_t issue_(uint32_t now, uint8_t target, uint8_t current_mode) {
    this->last_target_ = target;
    this->last_change_ms_ = now;
    this->issued_ms_ = now;
    this->tries_ = 0;
    this->gave_up_ = false;
    this->confirmed_ = current_mode == target;   // nothing to write: already there
    return this->confirmed_ ? 0 : target;
  }

  uint8_t band_mode_() {
    const float t = this->outdoor_c_;
    if (std::isnan(t)) {
      this->band_ = 1;                // MED until the outdoor temperature is known
      this->band_provisional_ = true;
    } else if (this->band_ < 0 || this->band_provisional_) {
      this->band_ = t >= 5.0f ? 0 : (t >= -10.0f ? 1 : 2);
      this->band_provisional_ = false;
    } else if (this->band_ == 0 && t < 4.0f) {
      this->band_ = 1;
    } else if (this->band_ == 1 && t >= 6.0f) {
      this->band_ = 0;
    } else if (this->band_ == 1 && t < -11.0f) {
      this->band_ = 2;
    } else if (this->band_ == 2 && t >= -9.0f) {
      this->band_ = 1;
    }
    const int level = std::max(this->band_, this->summer_band_());
    return level == 0 ? 0x0A : (level == 1 ? 0x0B : 0x09);
  }

  // 0 = no limit, 1 = at most MED, 2 = at most LOW.
  int summer_band_() {
    float t = this->weather_c_;
    // The intake reading drifts with the difference to the room (about 20 % of it) and carries a fixed
    // -3.1 C winter offset, so in summer it reads about 5 C low. This undoes both for a 24 C room.
    if (std::isnan(t) && !std::isnan(this->outdoor_c_)) t = (this->outdoor_c_ - 1.7f) / 0.8f;
    const int prev = this->summer_;
    auto over = [prev](float value, float limit, int level) {
      const float hysteresis = prev < 0 ? 0.0f : (prev >= level ? -1.0f : 1.0f);
      return !std::isnan(value) && value >= limit + hysteresis;
    };
    if (over(t, 32.0f, 2) || over(this->dew_point_c_, 21.0f, 2)) this->summer_ = 2;
    else if (over(t, 28.0f, 1) || over(this->dew_point_c_, 18.0f, 1)) this->summer_ = 1;
    else this->summer_ = 0;
    if (this->summer_ != prev && (this->summer_ > 0 || prev > 0))
      ESP_LOGI("nest", "Summer band: %s (outdoor %.1f C, dew point %.1f C)",
               this->summer_ == 0 ? "off" : (this->summer_ == 1 ? "at most MED" : "at most LOW"), t, this->dew_point_c_);
    return this->summer_;
  }

  std::string outdoor_str_() const {
    if (std::isnan(this->outdoor_c_)) return "unknown";
    char buf[16];
    snprintf(buf, sizeof(buf), "%.1f C", this->outdoor_c_);
    return buf;
  }

  float outdoor_c_{NAN};
  bool flowing_{false};
  bool settled_{false};          // the fans have run 2 min in the current run
  uint32_t flow_since_{0};
  int band_{-1};                 // 0 HIGH, 1 MED, 2 LOW
  bool band_provisional_{false};
  float weather_c_{NAN};
  float dew_point_c_{NAN};
  int summer_{-1};               // last summer band, -1 = not decided yet
  bool fresh_outdoor_{false};    // fresh outdoor reading: the next correction skips the 5-min limit
  bool pending_{false};
  bool hold_logged_{false};
  bool turbo_logged_{false};
  uint8_t last_target_{0};
  uint32_t last_change_ms_{0};
  uint32_t issued_ms_{0};        // when the last change was (re)sent
  bool confirmed_{false};        // the ERV has been seen in last_target_
  uint8_t tries_{0};
  bool gave_up_{false};
  bool defrost_prev_{false};
  uint32_t defrost_since_{0};
};

}  // namespace broan_erv_proxy
}  // namespace esphome
