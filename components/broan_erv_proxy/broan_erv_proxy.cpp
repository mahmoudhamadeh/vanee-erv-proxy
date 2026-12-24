#include "broan_erv_proxy.h"

namespace esphome {
namespace broan_erv_proxy {

void BroanErvProxy::setup() {
  this->boot_.t0 = millis();
  this->high_freq_.start();
  this->seed_defaults_();
  this->build_poll_batches_();
  if (this->fan_ != nullptr) this->load_last_mode_();

  const uint32_t now = millis();
  this->bus_a_last_ms_ = now;
  this->bus_b_last_ms_ = now;
  this->last_summary_ms_ = now;
  this->last_sensor_pub_ms_ = now;

  ESP_LOGI(TAG, "Broan Dual-Bus ERV Proxy initialized (Bus A=Controller 0x12, Bus B=ERV 0x10).");
}

float BroanErvProxy::get_filter_life_percent() const {
  if (!this->has_erv_value(0x0830) || !this->has_erv_value(0x0930)) return NAN;
  const uint32_t interval = this->get_u32_reg_(0x0930);
  if (interval == 0) return NAN;
  const float pct = 100.0f * static_cast<float>(this->get_u32_reg_(0x0830)) / static_cast<float>(interval);
  return pct < 0.0f ? 0.0f : (pct > 100.0f ? 100.0f : pct);
}

uint8_t BroanErvProxy::get_selected_mode_byte() const {
  uint8_t m = this->get_current_mode_byte();
  if (is_selectable_mode(m)) return m;
  if (m == 0 || !this->has_erv_value(0x0220)) return 0;
  uint8_t base = this->get_u8_reg_(0x0220);
  return is_selectable_mode(base) ? base : 0;
}

uint8_t BroanErvProxy::get_fan_speed_level() const {
  uint8_t m = this->get_current_mode_byte();
  if (m == 0x09) return 1; // Continuous Low
  if (m == 0x0B) return 2; // Continuous Medium
  if (m == 0x0A || m == 0x0C) return 3; // Continuous High or Turbo

  // SMART, Away, OFF: the ERV picks the speed itself, so show what it is actually running,
  // from the fan state 0x0720 (1=LOW, 4=MED, 2=HIGH, 3=TURBO, 0=stopped).
  if (m != 0x08) {
    auto st = this->regs_.find(0x0720);
    if (st != this->regs_.end() && !st->second.value.empty()) {
      switch (st->second.value[0]) {
        case 0x01: return 1;
        case 0x04: return 2;
        case 0x02: case 0x03: return 3;
        default: break;
      }
    }
    return 1;   // stopped (slider minimum)
  }

  // Intermittent speed 0x0E22 uses the same order as the mode bytes 09/0A/0B (LOW/HIGH/MED):
  //   0x00 = LOW, 0x01 = HIGH, 0x02 = MED   (i.e. 0x0E22 == continuous mode byte - 0x09)
  // Evidence: 0E22=01 runs at the same ~85 CFM as Continuous HIGH, and the ERV reports
  // 0x0720=02 (HIGH) while in INT with 0E22=01.
  auto it = this->regs_.find(0x0E22);
  if (it != this->regs_.end() && !it->second.value.empty()) {
    uint8_t spd = it->second.value[0];
    if (spd == 0x00) return 1; // Low
    if (spd == 0x02) return 2; // Med
    if (spd == 0x01) return 3; // High
  }
  return 1;
}

void BroanErvProxy::write_fan_speed_from_ha(uint8_t level) {
  GroupScope group(this);   // one command = one write group
  if (level < 1) level = 1;
  if (level > 3) level = 3;
  uint8_t m = this->get_current_mode_byte();

  // If currently in a Continuous mode, switch continuous speed directly
  if (m == 0x09 || m == 0x0B || m == 0x0A) {
    uint8_t new_mode = (level == 1) ? 0x09 : ((level == 2) ? 0x0B : 0x0A);
    ESP_LOGI(TAG, "[HA -> ERV] Changing Continuous Fan Speed to level %u (mode 0x%02X)", level, new_mode);
    this->enqueue_bus_a_write_(0x0020, {new_mode});
    this->enqueue_bus_a_write_(0x0820, {0x00});
    return;
  }

  // Only Intermittent has a stored speed to change. In SMART / Away / Turbo / OFF the ERV decides the
  // speed; writing 0x0E22 there would silently change the Intermittent preset instead.
  if (m != 0x08) {
    if (m == 0) ESP_LOGW(TAG, "[HA -> ERV] ERV mode not known yet; ignoring fan speed level %u", level);
    else ESP_LOGW(TAG, "[HA -> ERV] Fan speed is set by the ERV in mode 0x%02X; ignoring level %u", m, level);
    return;
  }

  // Map level (1=Low, 2=Med, 3=High) to 0x0E22 (0x00=Low, 0x02=Med, 0x01=High), see get_fan_speed_level()
  uint8_t e22_val = (level == 1) ? 0x00 : ((level == 2) ? 0x02 : 0x01);
  ESP_LOGI(TAG, "[HA -> ERV] Setting Intermittent Fan Speed 0x0E22 = 0x%02X (level %u)", e22_val, level);
  this->enqueue_bus_a_write_(0x0322, {0x00});
  this->enqueue_bus_a_write_(0x0E22, {e22_val});
  this->enqueue_bus_a_write_(0x0222, u32_le_(this->get_intermittent_seconds()));
  this->enqueue_bus_a_write_(0x0020, {0x08});
  this->enqueue_bus_a_write_(0x0820, {0x00});
}

void BroanErvProxy::write_mode_from_ha(uint8_t mode_byte) {
  GroupScope group(this);   // one command = one write group
  if (mode_byte == 0x0C) {
    uint32_t sec = this->get_turbo_timeout_hours() * 3600;
    const auto dur_bytes = u32_le_(sec);
    ESP_LOGI(TAG, "[HA -> ERV] Setting Turbo Mode (0x0C) with duration 0x0022 = %u s", (unsigned) sec);
    this->enqueue_bus_a_write_(0x0020, {0x0C});
    this->enqueue_bus_a_write_(0x0022, dur_bytes);
    return;
  }

  if (mode_byte == 0x08) {
    uint32_t sec = this->get_intermittent_seconds();
    const auto t_bytes = u32_le_(sec);
    // Same final frame the VTTOUCHW sends when you pick Intermittent: 0222, 0322, 0020, 0820.
    // (The screen sets the speed in a separate, earlier 0322+0E22 write.) 0x0E22 is left
    // untouched here, so the stored intermittent speed is kept; HA changes it via Fan Speed.
    ESP_LOGI(TAG, "[HA -> ERV] Setting Intermittent Mode (0x08) with time=%us", (unsigned) sec);
    this->enqueue_bus_a_write_(0x0222, t_bytes);
    this->enqueue_bus_a_write_(0x0322, {0x00});
    this->enqueue_bus_a_write_(0x0020, {0x08});
    this->enqueue_bus_a_write_(0x0820, {0x00});
    return;
  }

  ESP_LOGI(TAG, "[HA -> ERV] Setting Operating Mode 0x0020 = 0x%02X", mode_byte);
  this->enqueue_bus_a_write_(0x0020, {mode_byte});
  this->enqueue_bus_a_write_(0x0820, {0x00});
}

void BroanErvProxy::write_intermittent_minutes_from_ha(uint32_t minutes_per_hour) {
  GroupScope group(this);   // one command = one write group
  uint32_t sec = minutes_per_hour * 60;
  if (this->get_intermittent_seconds() == sec) return;
  const auto bytes = u32_le_(sec);
  ESP_LOGI(TAG, "[HA -> ERV] Setting intermittent time 0x0222 = %u s (%u min/hr)", (unsigned) sec, (unsigned) minutes_per_hour);
  this->enqueue_bus_a_write_(0x0222, bytes);
  this->enqueue_bus_a_write_(0x0820, {0x00});
  this->enqueue_bus_a_write_(0x0322, {0x00});
  if (this->get_current_mode_byte() == 0x08) {
    this->enqueue_bus_a_write_(0x0020, {0x08});
  }
}

void BroanErvProxy::write_humidity_setpoint_from_ha(float rh_percent) {
  GroupScope group(this);   // one command = one write group
  if (std::fabs(this->get_humidity_setpoint() - rh_percent) < 0.5f) return;
  const auto bytes = f32_le_(rh_percent);
  ESP_LOGI(TAG, "[HA -> ERV] Setting humidity setpoint 0x0A22/0x0C22 = %.0f%%", rh_percent);
  this->enqueue_bus_a_write_(0x0A22, bytes);
  this->enqueue_bus_a_write_(0x0C22, bytes);
}

void BroanErvProxy::write_humidity_mode_from_ha(uint8_t mode) {
  GroupScope group(this);   // one command = one write group
  // Same four writes the screen sends when you save its Humidity Control page.
  static const char *const NAMES[] = {"OFF", "DEHUM", "HUMIDISTAT"};
  if (mode > HUMIDITY_HUMIDISTAT) mode = HUMIDITY_OFF;
  const auto sp = f32_le_(this->get_humidity_setpoint());
  ESP_LOGI(TAG, "[HA -> ERV] Humidity control %s", NAMES[mode]);
  this->enqueue_bus_a_write_(0x0A22, sp);
  this->enqueue_bus_a_write_(0x0C22, sp);
  this->enqueue_bus_a_write_(0x0F22, {static_cast<uint8_t>(mode == HUMIDITY_DEHUM ? 0x01 : 0x00)});
  this->enqueue_bus_a_write_(0x1022, {static_cast<uint8_t>(mode == HUMIDITY_HUMIDISTAT ? 0x01 : 0x00)});
}

void BroanErvProxy::write_turbo_timeout_hours_from_ha(uint32_t hours) {
  GroupScope group(this);   // one command = one write group
  this->turbo_hours_pref_ = hours;
  uint32_t sec = hours * 3600;
  const auto bytes = u32_le_(sec);
  ESP_LOGI(TAG, "[HA -> ERV] Setting Turbo/Override duration 0x0022 = %u s (%u h)", (unsigned) sec, (unsigned) hours);
  this->enqueue_bus_a_write_(0x0022, bytes);
  if (this->get_current_mode_byte() == 0x0C) {
    this->enqueue_bus_a_write_(0x0020, {0x0C});
  }
}

void BroanErvProxy::reset_filter_timer_from_ha() {
  GroupScope group(this);   // one command = one write group
  uint32_t interval = this->get_u32_reg_(0x0930, 7776000);
  const auto bytes = u32_le_(interval);
  ESP_LOGI(TAG, "[HA -> ERV] Resetting filter timer to %u s (%.0f days)", (unsigned) interval, interval / 86400.0f);
  this->enqueue_bus_a_write_(0x0930, bytes);
  this->enqueue_bus_a_write_(0x0130, {0x01});
  this->enqueue_bus_a_write_(0x0830, bytes);
}

void BroanErvProxy::dump_status() {
  this->print_summary_();
  this->print_boot_report_();
  ESP_LOGI(TAG, "================ PROXY REGISTER DUMP (%u regs) ================", (unsigned) this->regs_.size());
  this->dump_active_ = true;
  this->dump_next_key_ = 0;
}

void BroanErvProxy::quiesce_for_disconnect(uint32_t max_ms) {
  this->link_active_ = false;
  this->pending_tx_a_.clear();
  this->pending_tx_b_.clear();
  const uint32_t start = millis();
  uint32_t last_byte = start;
  uint8_t b;
  while (millis() - start < max_ms) {
    bool got = false;
    while (this->uart_a_ != nullptr && this->uart_a_->available() && this->uart_a_->read_byte(&b)) got = true;
    while (this->uart_b_ != nullptr && this->uart_b_->available() && this->uart_b_->read_byte(&b)) got = true;
    const uint32_t t = millis();
    if (got) last_byte = t;
    else if (t - last_byte >= 12) break;   // both buses idle between frames
    delay(1);
  }
  ESP_LOGI(TAG, "[Link] Buses quiet after %u ms -> relays can drop", (unsigned) (millis() - start));
}

void BroanErvProxy::set_link_active(bool on) {
  const uint32_t now = millis();
  this->link_active_ = on;
  this->pending_tx_a_.clear();
  this->pending_tx_b_.clear();
  this->rx_buf_a_.clear();
  this->rx_buf_b_.clear();
  this->urgent_poll_keys_.clear();
  this->refresh_keys_.clear();
  this->dynamic_extra_keys_.clear();
  this->bus_b_held_read_keys_.clear();
  // Writes queued before the bypass are dropped: they would land on top of whatever the screen
  // set while it was in control.
  this->bus_a_write_queue_.clear();
  this->building_.writes.clear();
  this->inflight_n_ = 0;
  this->write_guard_.clear();
  if (!on) {
    this->erv_fault_ = false;
    // Off the buses the proxy no longer sees fresh values: show them as unknown in HA instead of
    // leaving the last readings frozen. They come back once the ERV and the screen report again.
    this->publish_unknown_();
    ESP_LOGI(TAG, "[Link] DOWN: proxy off the buses (screen <-> ERV direct)");
    return;
  }
  this->bus_a_state_ = BusAState::LISTEN_FOR_ERV;
  this->bus_a_last_ms_ = now;
  this->bus_a_initial_sweep_done_ = false;
  this->current_batch_idx_ = 0;
  this->resync_pending_ = this->boot_.sweep != 0;   // not the first link-up since boot
  this->bus_b_state_ = BusBState::WAIT_BUS_A_INIT;
  this->bus_b_last_ms_ = now;
  this->bus_b_missed_offers_ = 0;
  this->bus_b_ping_candidate_ = 0x12;
  this->last_rx_a_ms_ = now;
  this->last_rx_b_ms_ = now;
  this->link_up_ms_ = now;
  this->link_up_cycles_ = this->bus_a_cycles_;
  // Nothing in the cache counts as "from the ERV" until it has been read again.
  for (auto &kv : this->regs_) kv.second.from_erv = false;
  this->erv_ref_ms_ = now;
  this->erv_heard_ = false;
  this->erv_fault_ = false;
  ESP_LOGI(TAG, "[Link] UP: re-reading the ERV before serving the screen");
}

void BroanErvProxy::loop() {
  this->controls_tick_(millis());
  const uint32_t now = millis();
  // If the loop itself was stalled (Wi-Fi reconnect, flash write), the ERV was not silent: we just
  // weren't listening. Restart the 5 s silence window instead of blaming the bus.
  if (now - this->last_loop_ms_ > 1000) this->erv_ref_ms_ = now;
  this->last_loop_ms_ = now;

  if (!this->link_active_) {
    // Off the buses: just discard anything the UARTs pick up (relay bounce, noise).
    uint8_t b;
    while (this->uart_a_ != nullptr && this->uart_a_->available()) this->uart_a_->read_byte(&b);
    while (this->uart_b_ != nullptr && this->uart_b_->available()) this->uart_b_->read_byte(&b);
    this->rx_buf_a_.clear();
    this->rx_buf_b_.clear();
    if (now - this->last_summary_ms_ >= 15000) {
      this->last_summary_ms_ = now;
      ESP_LOGI(TAG, "PROXY | Link DOWN: screen <-> ERV direct, HA keeps the last known values");
    }
    if (this->dump_active_) this->dump_some_registers_();
    return;
  }

  // ---- BUS A (Real ERV) RX + TX + State Machine ----
  this->drain_uart_(this->uart_a_, this->rx_buf_a_, this->last_rx_a_ms_, this->bus_a_rx_bytes_, now);
  if (!this->rx_buf_a_.empty() && (now - this->last_rx_a_ms_ > 60)) {
    this->rx_buf_a_.clear();
  }
  this->process_rx_a_(now);
  // ERV fault: silent for 5 s, or the first full read never completed within 5 s of link up.
  if (!this->erv_fault_ && (now - this->erv_ref_ms_ >= 5000 ||
                            (!this->bus_a_initial_sweep_done_ && now - this->link_up_ms_ >= 5000))) {
    this->erv_fault_ = true;
    ESP_LOGW(TAG, "[Bus A] ERV fault: %s", now - this->erv_ref_ms_ >= 5000
                 ? "no frame from the ERV for 5 s" : "first full read not completed 5 s after link up");
  }
  this->expire_writes_(now);

  // Signed difference: still correct when millis() wraps after 49.7 days.
  if (!this->pending_tx_a_.empty() && (int32_t) (now - this->tx_ready_a_ms_) >= 0) {
    this->uart_a_->write_array(this->pending_tx_a_);
    this->uart_a_->flush();
    uint32_t done_ms = millis();
    if (this->recent_tx_a_.size() >= 4) this->recent_tx_a_.pop_front();
    this->recent_tx_a_.push_back(SentFrameRecord{this->pending_tx_a_, done_ms});
    this->pending_tx_a_.clear();
    this->drain_uart_(this->uart_a_, this->rx_buf_a_, this->last_rx_a_ms_, this->bus_a_rx_bytes_, done_ms);
  }
  this->run_bus_a_state_machine_(now);

  // ---- BUS B (VTTOUCHW Wall Screen) RX + TX + State Machine ----
  this->drain_uart_(this->uart_b_, this->rx_buf_b_, this->last_rx_b_ms_, this->bus_b_rx_bytes_, now);
  if (!this->rx_buf_b_.empty() && (now - this->last_rx_b_ms_ > 60)) {
    // Right after the relays close, a fragment of a frame already on the wire is expected.
    if (now - this->link_up_ms_ < 200) {
      ESP_LOGD(TAG, "[Bus B] Dropping %u bytes caught as the relays closed", (unsigned) this->rx_buf_b_.size());
    } else {
      ESP_LOGW(TAG, "[Bus B] Dropping %u unparsed RX bytes: [%s]",
               (unsigned) this->rx_buf_b_.size(),
               format_hex_(this->rx_buf_b_.data(), std::min<size_t>(this->rx_buf_b_.size(), 16)).c_str());
    }
    this->rx_buf_b_.clear();
  }
  this->process_rx_b_(now);

  // Listen before talk: never start a frame while the VTTOUCHW is still sending one
  // (that collision is what corrupts its frames and makes it fall back to Ping re-discovery).
  bool bus_b_busy = this->uart_b_->available() > 0 || !this->rx_buf_b_.empty() ||
                    (millis() - this->last_rx_b_ms_ < 3);
  const int32_t b_late_ms = (int32_t) (now - this->tx_ready_b_ms_);   // wrap-safe
  if (!this->pending_tx_b_.empty() && b_late_ms >= 0 && (!bus_b_busy || b_late_ms > 100)) {
    if (bus_b_busy) ESP_LOGW(TAG, "[Bus B] Line still busy after 100 ms, sending anyway");
    this->uart_b_->write_array(this->pending_tx_b_);
    this->uart_b_->flush();
    uint32_t done_ms = millis();
    if (this->recent_tx_b_.size() >= 4) this->recent_tx_b_.pop_front();
    this->recent_tx_b_.push_back(SentFrameRecord{this->pending_tx_b_, done_ms});
    this->pending_tx_b_.clear();
    this->drain_uart_(this->uart_b_, this->rx_buf_b_, this->last_rx_b_ms_, this->bus_b_rx_bytes_, done_ms);
  }
  this->run_bus_b_state_machine_(now);

  // ---- Periodic HA Sensor Publish (every 10s) ----
  if (now - this->last_sensor_pub_ms_ >= 10000) {
    this->last_sensor_pub_ms_ = now;
    this->publish_sensors_();
  }

  // ---- Periodic 15s Status Line ----
  if (now - this->last_summary_ms_ >= 15000) {
    this->last_summary_ms_ = now;
    this->print_summary_();
  }

  if (this->dump_active_) this->dump_some_registers_();
}

void BroanErvProxy::drain_uart_(uart::UARTComponent *u, RxFifo &buf, uint32_t &last_ms, uint32_t &byte_counter, uint32_t now) {
  if (u == nullptr) return;
  while (u->available()) {
    uint8_t b;
    if (u->read_byte(&b)) {
      buf.push_back(b);
      last_ms = now;
      byte_counter++;
    }
  }
}

std::string BroanErvProxy::format_hex_(const uint8_t *data, size_t len) {
  char buf[16];
  std::string out;
  for (size_t i = 0; i < len; i++) {
    snprintf(buf, sizeof(buf), "%s%02X", (i == 0 ? "" : " "), data[i]);
    out += buf;
  }
  return out;
}

bool BroanErvProxy::match_and_consume_echo_(std::deque<SentFrameRecord> &recent, const uint8_t *frame_ptr, size_t total_len, uint32_t now) {
  while (!recent.empty() && (now - recent.front().sent_ms) > 50) {
    recent.pop_front();
  }
  for (auto it = recent.begin(); it != recent.end(); ++it) {
    if (it->bytes.size() == total_len && std::equal(it->bytes.begin(), it->bytes.end(), frame_ptr)) {
      recent.erase(it);
      return true;
    }
  }
  return false;
}

void BroanErvProxy::queue_frame_a_(uint8_t target, const std::vector<uint8_t> &payload, uint32_t delay_ms) {
  if (payload.size() > MAX_PAYLOAD) {
    ESP_LOGW(TAG, "[Bus A] Payload of %u bytes to 0x%02X is too long, frame dropped",
             (unsigned) payload.size(), target);
    return;
  }
  std::vector<uint8_t> frame;
  frame.reserve(payload.size() + 7);
  frame.push_back(0x01);
  frame.push_back(target);
  frame.push_back(this->bus_a_addr_);
  frame.push_back(0x01);
  frame.push_back(static_cast<uint8_t>(payload.size()));
  frame.insert(frame.end(), payload.begin(), payload.end());
  frame.push_back(calc_checksum_(frame.data(), frame.size()));
  frame.push_back(0x04);
  this->pending_tx_a_ = std::move(frame);
  this->tx_ready_a_ms_ = millis() + delay_ms;
}

void BroanErvProxy::queue_frame_b_(uint8_t target, const std::vector<uint8_t> &payload, uint32_t delay_ms) {
  if (payload.size() > MAX_PAYLOAD) {
    ESP_LOGW(TAG, "[Bus B] Payload of %u bytes to 0x%02X is too long, frame dropped",
             (unsigned) payload.size(), target);
    return;
  }
  std::vector<uint8_t> frame;
  frame.reserve(payload.size() + 7);
  frame.push_back(0x01);
  frame.push_back(target);
  frame.push_back(0x10);
  frame.push_back(0x01);
  frame.push_back(static_cast<uint8_t>(payload.size()));
  frame.insert(frame.end(), payload.begin(), payload.end());
  frame.push_back(calc_checksum_(frame.data(), frame.size()));
  frame.push_back(0x04);
  this->pending_tx_b_ = std::move(frame);
  this->tx_ready_b_ms_ = millis() + delay_ms;
}

void BroanErvProxy::enqueue_bus_a_write_(uint16_t key, const std::vector<uint8_t> &val) {
  if (key == 0x0050) return;
  if (!this->link_active_) {
    ESP_LOGW(TAG, "[HA -> ERV] Write to 0x%04X ignored: the proxy is off the ERV's bus (screen in control)", key);
    return;
  }
  if (!val.empty()) {
    // Show the new value right away and ignore older ERV values until it applies the write
    // (safety expiry 3 s if the write is ever lost).
    // Only the written register is predicted. 0x0220 is not: in Turbo the ERV keeps the mode it returns
    // to there. 0x0720 (fan state) is not either. 0x0120 is not a mode mirror (it reads 00 in every mode
    // on the reference unit). All three are re-read after the ERV's ack.
    const uint32_t dl = millis() + 3000;
    auto &rec = this->regs_[key];
    rec.key = key;
    rec.fetched_from_erv = true;
    if (!no_write_guard_(key)) this->write_guard_[key] = WriteGuard{dl, val};
    rec.value = val;
  }
  this->building_.writes.push_back(PendingWrite{key, val});
  if (!this->group_open_) this->commit_group_();
}

void BroanErvProxy::commit_group_() {
  if (this->building_.writes.empty()) return;
  this->building_.queued_ms = millis();
  this->building_.done = 0;
  this->building_.attempts = 0;
  // Coalesce only a whole command with the same command right behind it (e.g. a dragged slider):
  // same keys in the same order, last in the queue, not sent yet. Order between commands never changes.
  if (!this->bus_a_write_queue_.empty()) {
    auto &last = this->bus_a_write_queue_.back();
    bool same = last.done == 0 && last.attempts == 0 && last.writes.size() == this->building_.writes.size();
    for (size_t i = 0; same && i < last.writes.size(); i++)
      same = last.writes[i].key == this->building_.writes[i].key;
    if (same) {
      last = this->building_;
      this->building_.writes.clear();
      return;
    }
  }
  this->bus_a_write_queue_.push_back(this->building_);
  this->building_.writes.clear();
}

bool BroanErvProxy::key_still_queued_(uint16_t key, size_t from_group) const {
  for (size_t gi = from_group; gi < this->bus_a_write_queue_.size(); gi++) {
    const auto &g = this->bus_a_write_queue_[gi];
    for (size_t i = g.done; i < g.writes.size(); i++)
      if (g.writes[i].key == key) return true;
  }
  return false;
}

void BroanErvProxy::drop_front_group_(const char *why) {
  if (this->bus_a_write_queue_.empty()) return;
  const WriteGroup g = this->bus_a_write_queue_.front();
  this->bus_a_write_queue_.pop_front();
  this->inflight_n_ = 0;
  this->writes_dropped_++;
  std::string keys;
  for (size_t i = g.done; i < g.writes.size(); i++) {
    char buf[8];
    snprintf(buf, sizeof(buf), "%s%04X", keys.empty() ? "" : " ", g.writes[i].key);
    keys += buf;
    const uint16_t k = g.writes[i].key;
    if (this->key_still_queued_(k)) continue;        // a newer command for this key is still waiting
    std::vector<uint16_t> ks{k};
    if (k == 0x0020) ks = {0x0020, 0x0220, 0x0720};
    for (uint16_t gk : ks) {
      this->write_guard_.erase(gk);
      this->refresh_keys_.insert(gk);                // re-read the real value
    }
  }
  ESP_LOGW(TAG, "[Bus A] Write dropped (%s): %s", why, keys.c_str());
}

void BroanErvProxy::process_rx_a_(uint32_t now) {
  while (this->rx_buf_a_.size() >= 7) {
    if (this->rx_buf_a_[0] != 0x01) {
      this->rx_buf_a_.drop_front(1);
      continue;
    }
    uint8_t target = this->rx_buf_a_[1];
    uint8_t sender = this->rx_buf_a_[2];
    uint8_t proto  = this->rx_buf_a_[3];
    uint8_t plen   = this->rx_buf_a_[4];

    if (proto != 0x01 || plen == 0 || target > 0x1F || sender > 0x1F) {
      this->rx_buf_a_.drop_front(1);
      continue;
    }
    size_t total_len = 5 + size_t(plen) + 2;
    if (this->rx_buf_a_.size() < total_len) return;

    uint8_t expected_chk = calc_checksum_(this->rx_buf_a_.data(), total_len - 2);
    uint8_t actual_chk   = this->rx_buf_a_[total_len - 2];
    uint8_t eot          = this->rx_buf_a_[total_len - 1];

    if (eot != 0x04) {
      this->rx_buf_a_.drop_front(1);
      continue;
    }
    if (expected_chk != actual_chk) {
      this->bus_a_chk_err_++;
      this->rx_buf_a_.drop_front(1);
      continue;
    }
    if (match_and_consume_echo_(this->recent_tx_a_, this->rx_buf_a_.data(), total_len, now)) {
      this->rx_buf_a_.drop_front(total_len);
      continue;
    }

    std::vector<uint8_t> payload(this->rx_buf_a_.data() + 5, this->rx_buf_a_.data() + 5 + plen);
    this->rx_buf_a_.drop_front(total_len);

    if (sender == 0x10) {
      this->erv_ref_ms_ = now;      // the ERV is alive
      this->erv_heard_ = true;
    }
    if (sender == 0x10 && target == this->bus_a_addr_) {
      this->handle_frame_from_erv_(payload, now);
    }
  }
}

void BroanErvProxy::handle_frame_from_erv_(const std::vector<uint8_t> &payload, uint32_t now) {
  uint8_t msg_type = payload[0];

  switch (msg_type) {
    case 0x02: {
      ESP_LOGI(TAG, "[Bus A] ERV pinged 0x%02X -> replying 03 'Ping'", this->bus_a_addr_);
      this->queue_frame_a_(0x10, {0x03, 'P', 'i', 'n', 'g'}, 3);
      this->bus_a_state_ = BusAState::LISTEN_FOR_ERV;
      this->bus_a_last_ms_ = now;
      break;
    }

    case 0x04: {
      if (!this->boot_.erv_token) this->boot_.erv_token = now;
      this->queue_frame_a_(0x10, {0x05}, 3);
      this->bus_a_cycles_++;
      this->bus_a_last_ms_ = now;

      if (now - this->bus_a_last_hb_ms_ >= 10000) {
        this->bus_a_state_ = BusAState::HAVE_TOKEN_SEND_HB;
      } else if (!this->bus_a_write_queue_.empty()) {
        this->bus_a_state_ = BusAState::HAVE_TOKEN_SEND_WRITE;
      } else {
        this->bus_a_state_ = BusAState::HAVE_TOKEN_SEND_READ;
      }
      break;
    }

    case 0x41: {
      this->bus_a_last_ms_ = now;
      if (this->bus_a_state_ == BusAState::WAIT_HB_ACK) {
        this->bus_a_last_hb_ms_ = now;
        if (!this->bus_a_write_queue_.empty()) {
          this->bus_a_state_ = BusAState::HAVE_TOKEN_SEND_WRITE;
        } else {
          this->bus_a_state_ = BusAState::HAVE_TOKEN_SEND_READ;
        }
      } else if (this->bus_a_state_ == BusAState::WAIT_WRITE_ACK) {
        // The frame in flight is acked: only now do its writes leave the queue.
        if (!this->bus_a_write_queue_.empty() && this->inflight_n_ > 0) {
          auto &grp = this->bus_a_write_queue_.front();
          grp.done += this->inflight_n_;
          grp.attempts = 0;
          if (grp.done >= grp.writes.size()) this->bus_a_write_queue_.pop_front();
        }
        this->inflight_n_ = 0;
        // The ERV accepted these keys. It applies them a little later, so keep the guard until it
        // reports the new value (max 1.5 s from now) and re-read them on the next READ.
        for (size_t i = 1; i + 1 < payload.size(); i += 2) {
          uint16_t k = (uint16_t(payload[i]) << 8) | payload[i + 1];
          if (this->key_still_queued_(k)) continue;   // a newer value for this key is still waiting to be sent
          std::vector<uint16_t> keys{k};
          if (k == 0x0020) keys = {0x0020, 0x0220, 0x0720};
          for (uint16_t gk : keys) {
            auto g = this->write_guard_.find(gk);
            if (g != this->write_guard_.end()) g->second.deadline = now + 1500;
            this->refresh_keys_.insert(gk);
          }
        }
        if (!this->bus_a_write_queue_.empty()) {
          this->bus_a_state_ = BusAState::HAVE_TOKEN_SEND_WRITE;
        } else {
          this->bus_a_state_ = BusAState::HAVE_TOKEN_SEND_READ;
        }
      }
      break;
    }

    case 0x21: {
      this->bus_a_last_ms_ = now;
      size_t idx = 1;
      while (idx + 2 < payload.size()) {
        uint16_t k = (uint16_t(payload[idx]) << 8) | payload[idx + 1];
        uint8_t vlen = payload[idx + 2];
        idx += 3;
        if (idx + vlen > payload.size()) break;

        auto g = this->write_guard_.find(k);
        if (g != this->write_guard_.end()) {
          bool matches = g->second.expect.size() == vlen &&
                         std::equal(g->second.expect.begin(), g->second.expect.end(), payload.begin() + idx);
          if (matches) {
            this->write_guard_.erase(g);                 // ERV now reports what we wrote
          } else if ((int32_t) (now - g->second.deadline) < 0) {
            idx += vlen;                                 // old value, ERV hasn't applied the write yet
            continue;
          } else {
            ESP_LOGW(TAG, "[Bus A] ERV kept 0x%04X = %s instead of the value written; using the ERV's value", k,
                     format_hex_(payload.data() + idx, std::min<size_t>(vlen, 8)).c_str());
            this->write_guard_.erase(g);
          }
        }
        auto &rec = this->regs_[k];
        rec.key = k;
        if ((k == 0x0020 || k == 0x0620 || k == 0x0720 || k == 0x0E22 || k == 0x0322 || k == 0x0F22 ||
             k == 0x1022) && vlen == 1 &&
            (rec.value.size() != 1 || rec.value[0] != payload[idx])) {
          ESP_LOGI(TAG, "[ERV state] 0x%04X: %s -> %02X  (supply %.1f CFM)", k,
                   rec.value.size() == 1 ? format_hex_(rec.value.data(), 1).c_str() : "--",
                   payload[idx], this->get_f32_reg_(0x0510));
        }
        // Only registers outside the poll batches are worth checking: the polled ones carry live values
        // (temperatures, airflow, mode, timers) that are expected to differ from any snapshot.
        if (rec.seeded && !rec.fetched_from_erv && !rec.value.empty() && !this->in_poll_batches_(k) &&
            (rec.value.size() != vlen || !std::equal(rec.value.begin(), rec.value.end(), payload.begin() + idx))) {
          ESP_LOGI(TAG, "[Bus A] 0x%04X: ERV value differs from the built-in starting value (now using the ERV's)", k);
          if (this->boot_.differs.size() < 24) this->boot_.differs.push_back(k);
        }
        // Change watcher: any other polled register that changes is logged (max once a minute per
        // register). Meant to catch status flags we haven't mapped yet, e.g. defrost on a cold night.
        if (this->bus_a_initial_sweep_done_ && rec.fetched_from_erv && !rec.value.empty() &&
            this->in_poll_batches_(k) && !watch_ignored_(k) &&
            (rec.value.size() != vlen || !std::equal(rec.value.begin(), rec.value.end(), payload.begin() + idx))) {
          uint32_t &last = this->watch_last_ms_[k];
          if (last == 0 || now - last >= 60000) {
            last = now;
            ESP_LOGI(TAG, "[Watch] 0x%04X: %s -> %s | intake %.1f C (raw) | supply %.1f / exhaust %.1f CFM", k,
                     format_hex_(rec.value.data(), std::min<size_t>(rec.value.size(), 8)).c_str(),
                     format_hex_(payload.data() + idx, std::min<size_t>(vlen, 8)).c_str(),
                     this->get_f32_reg_(0x01E0), this->get_f32_reg_(0x0510), this->get_f32_reg_(0x0610));
          } else {
            this->watch_suppressed_++;
          }
        }
        if (k == 0x0020 && vlen == 1) {
          if (payload[idx] == 0x14) this->boot_.startup_mode = true;
          else if (this->boot_.startup_mode && !this->boot_.startup_end) this->boot_.startup_end = now;
        }
        rec.value.assign(payload.begin() + idx, payload.begin() + idx + vlen);
        rec.fetched_from_erv = true;
        rec.from_erv = true;
        this->urgent_poll_keys_.erase(k);
        idx += vlen;
      }

      if (this->bus_b_state_ == BusBState::HOLD_FOR_CACHE_MISS && this->urgent_poll_keys_.empty()) {
        this->note_hold_(now, false);
        this->send_bus_b_read_response_(this->bus_b_held_sender_, this->bus_b_held_read_keys_);
        this->bus_b_state_ = BusBState::CONTROLLER_HAS_TOKEN;
        this->bus_b_last_ms_ = now;
      }

      this->bus_a_state_ = BusAState::HAVE_TOKEN_YIELD;
      break;
    }

    case 0x05: {
      this->bus_a_state_ = BusAState::LISTEN_FOR_ERV;
      this->bus_a_last_ms_ = now;
      break;
    }

    default:
      break;
  }
}

void BroanErvProxy::run_bus_a_state_machine_(uint32_t now) {
  if (!this->pending_tx_a_.empty()) return;

  if (this->bus_a_state_ != BusAState::LISTEN_FOR_ERV && (now - this->bus_a_last_ms_ >= 150)) {
    if (this->bus_a_state_ == BusAState::WAIT_WRITE_ACK && !this->bus_a_write_queue_.empty()) {
      // No ack: the writes are still in the queue. Resend on the next turn, 3 tries in all.
      auto &grp = this->bus_a_write_queue_.front();
      this->inflight_n_ = 0;
      this->write_retries_++;
      if (grp.attempts >= 3) {
        this->drop_front_group_("no ack from the ERV after 3 tries");
      } else {
        ESP_LOGW(TAG, "[Bus A] No ack for a write frame (try %u of 3), resending on the next turn",
                 (unsigned) grp.attempts);
      }
    }
    this->bus_a_state_ = BusAState::HAVE_TOKEN_YIELD;
  }

  switch (this->bus_a_state_) {
    case BusAState::LISTEN_FOR_ERV:
      break;

    case BusAState::HAVE_TOKEN_SEND_HB: {
      this->queue_frame_a_(0x10, {0x40, 0x00, 0x50, 0x00}, 3);
      this->bus_a_state_ = BusAState::WAIT_HB_ACK;
      this->bus_a_last_ms_ = now;
      break;
    }

    case BusAState::HAVE_TOKEN_SEND_WRITE: {
      if (this->bus_a_write_queue_.empty()) {
        this->bus_a_state_ = BusAState::HAVE_TOKEN_SEND_READ;
        break;
      }
      // Next frame of the command at the front. Its writes stay queued until the ERV acks them.
      auto &grp = this->bus_a_write_queue_.front();
      std::vector<uint8_t> pl = {0x40};
      size_t count = 0;
      for (size_t i = grp.done; i < grp.writes.size() && count < 4; i++) {
        const auto &w = grp.writes[i];
        if (count > 0 && pl.size() + 3 + w.value.size() > 200) break;
        pl.push_back((w.key >> 8) & 0xFF);
        pl.push_back(w.key & 0xFF);
        pl.push_back(static_cast<uint8_t>(w.value.size()));
        pl.insert(pl.end(), w.value.begin(), w.value.end());
        count++;
      }
      grp.attempts++;
      this->inflight_n_ = count;
      this->queue_frame_a_(0x10, pl, 3);
      this->bus_a_state_ = BusAState::WAIT_WRITE_ACK;
      this->bus_a_last_ms_ = now;
      break;
    }

    case BusAState::HAVE_TOKEN_SEND_READ: {
      std::vector<uint8_t> pl = {0x20};
      // Keys the screen asked for (info pages) are polled for 60 s after its last request, then dropped.
      if (!this->dynamic_extra_keys_.empty() && (int32_t) (now - this->dynamic_extra_expire_ms_) >= 0)
        this->dynamic_extra_keys_.clear();

      if (this->urgent_poll_keys_.empty() && !this->refresh_keys_.empty()) {
        size_t count = 0;
        for (auto it = this->refresh_keys_.begin(); it != this->refresh_keys_.end() && count < 16; count++) {
          pl.push_back((*it >> 8) & 0xFF);
          pl.push_back(*it & 0xFF);
          it = this->refresh_keys_.erase(it);
        }
      } else if (!this->urgent_poll_keys_.empty()) {
        size_t count = 0;
        for (uint16_t k : this->urgent_poll_keys_) {
          pl.push_back((k >> 8) & 0xFF);
          pl.push_back(k & 0xFF);
          if (++count >= 16) break;
        }
      } else if (!this->dynamic_extra_keys_.empty() &&
                 (this->bus_a_cycles_ % 2 == 1)) {
        size_t count = 0;
        for (uint16_t k : this->dynamic_extra_keys_) {
          pl.push_back((k >> 8) & 0xFF);
          pl.push_back(k & 0xFF);
          if (++count >= 18) break;
        }
      } else {
        const auto &batch = this->poll_batches_[this->current_batch_idx_];
        for (uint16_t k : batch) {
          pl.push_back((k >> 8) & 0xFF);
          pl.push_back(k & 0xFF);
        }
        this->current_batch_idx_ = (this->current_batch_idx_ + 1) % this->poll_batches_.size();
        if (this->current_batch_idx_ == 0 && !this->bus_a_initial_sweep_done_) {
          this->bus_a_initial_sweep_done_ = true;
          // Starting values for registers outside the poll batches (boot-only IDs, installer menu)
          // are read once from the ERV, so the cache holds this unit's live values from the start.
          // 0x1600 is the fault-log clear trigger: never touched by the proxy itself.
          // After a bypass, every register outside the poll batches is re-read too (installer and
          // humidity settings may have been changed on the screen while it talked to the ERV directly).
          const bool resync = this->resync_pending_;
          this->resync_pending_ = false;
          size_t n = 0;
          for (const auto &kv : this->regs_) {
            if ((resync ? !this->in_poll_batches_(kv.first) : !kv.second.fetched_from_erv) &&
                kv.first != 0x1600 && kv.first != 0x0450 && kv.first != 0x0550) {
              this->refresh_keys_.insert(kv.first);
              n++;
            }
          }
          if (resync) {
            ESP_LOGI(TAG, "[Bus A] Re-sync after bypass: poll sweep done, re-reading %u more registers "
                          "before the screen is served.", (unsigned) n);
          } else {
            this->boot_.sweep = now;
            this->boot_.refreshed = n;
            ESP_LOGI(TAG, "[Bus A] Initial register sweep from real ERV complete! Enabling Bus B. "
                          "Reading %u more starting-value registers once.", (unsigned) n);
          }
        }
      }

      this->queue_frame_a_(0x10, pl, 3);
      this->bus_a_state_ = BusAState::WAIT_READ_ACK;
      this->bus_a_last_ms_ = now;
      break;
    }

    case BusAState::WAIT_HB_ACK:
    case BusAState::WAIT_WRITE_ACK:
    case BusAState::WAIT_READ_ACK:
      break;

    case BusAState::HAVE_TOKEN_YIELD: {
      this->queue_frame_a_(0x10, {0x04}, 3);
      this->bus_a_state_ = BusAState::LISTEN_FOR_ERV;
      this->bus_a_last_ms_ = now;
      break;
    }
  }
}

void BroanErvProxy::process_rx_b_(uint32_t now) {
  while (this->rx_buf_b_.size() >= 7) {
    if (this->rx_buf_b_[0] != 0x01) {
      this->rx_buf_b_.drop_front(1);
      continue;
    }
    uint8_t target = this->rx_buf_b_[1];
    uint8_t sender = this->rx_buf_b_[2];
    uint8_t proto  = this->rx_buf_b_[3];
    uint8_t plen   = this->rx_buf_b_[4];

    if (proto != 0x01 || plen == 0 || target > 0x1F || sender > 0x1F) {
      this->rx_buf_b_.drop_front(1);
      continue;
    }
    size_t total_len = 5 + size_t(plen) + 2;
    if (this->rx_buf_b_.size() < total_len) return;

    uint8_t expected_chk = calc_checksum_(this->rx_buf_b_.data(), total_len - 2);
    uint8_t actual_chk   = this->rx_buf_b_[total_len - 2];
    uint8_t eot          = this->rx_buf_b_[total_len - 1];

    if (eot != 0x04) {
      this->rx_buf_b_.drop_front(1);
      continue;
    }
    if (expected_chk != actual_chk) {
      this->bus_b_chk_err_++;
      this->rx_buf_b_.drop_front(1);
      continue;
    }
    if (match_and_consume_echo_(this->recent_tx_b_, this->rx_buf_b_.data(), total_len, now)) {
      this->rx_buf_b_.drop_front(total_len);
      this->bus_b_echoes_++;
      continue;
    }

    std::vector<uint8_t> payload(this->rx_buf_b_.data() + 5, this->rx_buf_b_.data() + 5 + plen);
    this->rx_buf_b_.drop_front(total_len);

    if (target == 0x10) {
      // Until the cache holds fresh ERV values (boot, or right after a bypass while the screen may
      // still be mid-turn from talking to the ERV directly) the screen gets no answers at all.
      // It times out and waits for our token offer, which comes as soon as the re-read is done.
      if (this->bus_b_state_ == BusBState::WAIT_BUS_A_INIT) continue;
      this->handle_frame_from_wall_(sender, payload, now);
    }
  }
}

void BroanErvProxy::send_bus_b_read_response_(uint8_t target, std::vector<uint16_t> req_keys) {
  std::stable_sort(req_keys.begin(), req_keys.end(), [](uint16_t a, uint16_t b) {
    return (a & 0xFF) > (b & 0xFF);
  });

  std::vector<uint8_t> resp;
  resp.push_back(0x21);
  for (uint16_t k : req_keys) {
    auto it = this->regs_.find(k);
    if (it != this->regs_.end()) {
      resp.push_back((k >> 8) & 0xFF);
      resp.push_back(k & 0xFF);
      resp.push_back(static_cast<uint8_t>(it->second.value.size()));
      resp.insert(resp.end(), it->second.value.begin(), it->second.value.end());
    }
  }
  this->queue_frame_b_(target, resp, 3);
}

void BroanErvProxy::handle_frame_from_wall_(uint8_t sender, const std::vector<uint8_t> &payload, uint32_t now) {
  uint8_t msg_type = payload[0];
  if (!this->boot_.screen_frame) this->boot_.screen_frame = now;
  if (msg_type == 0x03 && !this->boot_.screen_accept) this->boot_.pings++;

  switch (msg_type) {
    case 0x03: {
      this->bus_b_ctrl_addr_ = sender;
      this->bus_b_missed_offers_ = 0;
      ESP_LOGI(TAG, ">>> [Bus B] VTTOUCHW answered Ping at 0x%02X! Starting Bus B token loop.", sender);
      this->bus_b_state_ = BusBState::OFFER_TOKEN;
      this->bus_b_last_ms_ = now;
      break;
    }

    case 0x05: {
      if (this->bus_b_state_ == BusBState::WAIT_TOKEN_ACCEPT) {
        uint32_t lat = now - this->bus_b_offer_ms_;
        if (lat > this->bus_b_accept_max_ms_) this->bus_b_accept_max_ms_ = lat;
        if (lat > 50) this->bus_b_accept_late_++;
        if (lat > this->accept_max_since_take_ms_) this->accept_max_since_take_ms_ = lat;
        this->accept_seen_since_take_ = true;
        if (!this->boot_.screen_accept) this->boot_.screen_accept = now;
        if (this->bus_b_cycles_ == 0) {
          ESP_LOGI(TAG, ">>> [Bus B] VTTOUCHW (0x%02X) accepted first token offer!", sender);
        }
        this->bus_b_missed_offers_ = 0;
        this->bus_b_state_ = BusBState::CONTROLLER_HAS_TOKEN;
        this->bus_b_last_ms_ = now;
      }
      break;
    }

    case 0x04: {
      this->queue_frame_b_(sender, {0x05}, 3);
      this->bus_b_cycles_++;
      this->bus_b_state_ = BusBState::OFFER_TOKEN;
      this->bus_b_last_ms_ = now;
      break;
    }

    case 0x20: {
      // The screen is using its turn even if we never saw its 0x05 (lost or late): don't re-offer.
      if (this->bus_b_state_ == BusBState::WAIT_TOKEN_ACCEPT) this->bus_b_state_ = BusBState::CONTROLLER_HAS_TOKEN;
      this->bus_b_last_ms_ = now;
      std::vector<uint16_t> req_keys;
      bool any_missing = false;

      for (size_t i = 1; i + 1 < payload.size(); i += 2) {
        uint16_t k = (uint16_t(payload[i]) << 8) | payload[i + 1];
        req_keys.push_back(k);

        if (!this->is_in_core_batches_(k)) {
          this->dynamic_extra_keys_.insert(k);
          this->dynamic_extra_expire_ms_ = now + 60000;
        }

        auto it = this->regs_.find(k);
        if (it == this->regs_.end()) {
          RegisterRecord rec;
          rec.key = k;
          rec.value.assign(guess_len_(k), 0x00);
          rec.fetched_from_erv = false;
          this->regs_[k] = std::move(rec);
          this->urgent_poll_keys_.insert(k);
          any_missing = true;
          this->bus_b_cache_misses_++;
          ESP_LOGW(TAG, "[Bus B] Cache miss on unknown reg 0x%04X -> holding Bus B reply for Bus A urgent fetch", k);
        } else {
          it->second.read_count_wall++;
        }
      }

      if (any_missing && this->bus_a_cycles_ > 0) {
        this->bus_b_held_sender_ = sender;
        this->bus_b_held_read_keys_ = std::move(req_keys);
        this->bus_b_hold_start_ms_ = now;
        this->bus_b_state_ = BusBState::HOLD_FOR_CACHE_MISS;
      } else {
        this->send_bus_b_read_response_(sender, std::move(req_keys));
      }
      break;
    }

    case 0x40: {
      if (this->bus_b_state_ == BusBState::WAIT_TOKEN_ACCEPT) this->bus_b_state_ = BusBState::CONTROLLER_HAS_TOKEN;
      this->bus_b_last_ms_ = now;
      std::vector<uint8_t> ack = {0x41};
      GroupScope group(this);   // one screen frame = one write group to the ERV

      size_t idx = 1;
      while (idx + 2 < payload.size()) {
        uint16_t k   = (uint16_t(payload[idx]) << 8) | payload[idx + 1];
        uint8_t vlen = payload[idx + 2];
        idx += 3;
        if (idx + vlen > payload.size()) break;

        std::vector<uint8_t> val(payload.begin() + idx, payload.begin() + idx + vlen);
        idx += vlen;

        ack.push_back((k >> 8) & 0xFF);
        ack.push_back(k & 0xFF);

        if (k != 0x0050) {
          this->regs_[k].write_count_wall++;
          if (k != 0x0450 && k != 0x0550) {
            ESP_LOGI(TAG, "[VTTOUCHW -> ERV] Forwarding write reg 0x%04X (len=%u): [%s]",
                     k, vlen, format_hex_(val.data(), val.size()).c_str());
          }
          this->enqueue_bus_a_write_(k, val);
        }
      }

      this->queue_frame_b_(sender, ack, 3);
      break;
    }

    default:
      break;
  }
}

void BroanErvProxy::run_bus_b_state_machine_(uint32_t now) {
  if (!this->pending_tx_b_.empty()) return;

  switch (this->bus_b_state_) {
    case BusBState::WAIT_BUS_A_INIT: {
      // Serve the screen only once the cache holds fresh ERV values: the poll sweep is done and the
      // one-off re-reads are through. The 1.5 s fallback keeps the screen from waiting forever.
      const bool ready = this->bus_a_initial_sweep_done_ && this->refresh_keys_.empty();
      // Fallback after 1.5 s only once the poll sweep is done (the live registers are real; only
      // one-off reads are still pending). Without a sweep the screen gets no answers at all: the
      // cache would be built-in starting values, and the ERV fault check drops the relays at 5 s.
      if (ready || (this->bus_a_initial_sweep_done_ && now - this->bus_b_last_ms_ >= 1500)) {
        if (ready) {
          ESP_LOGI(TAG, "[Bus B] Cache ready %u ms after link up (%u ERV turns)",
                   (unsigned) (now - this->link_up_ms_), (unsigned) (this->bus_a_cycles_ - this->link_up_cycles_));
        } else {
          // Normal on a slow boot: every live register is fresh, only static one-off reads remain. The
          // limit stays at 1.5 s so the screen is never left without an ERV for long.
          ESP_LOGI(TAG, "[Bus B] Serving the screen after 1.5 s: live registers read, %u static one-off reads and "
                        "%u urgent reads still finishing, %u ERV turns since link up, Bus A state %d",
                   (unsigned) this->refresh_keys_.size(),
                   (unsigned) this->urgent_poll_keys_.size(),
                   (unsigned) (this->bus_a_cycles_ - this->link_up_cycles_), (int) this->bus_a_state_);
        }
        ESP_LOGI(TAG, "[Bus B] Starting VTTOUCHW discovery/token loop (target 0x12)");
        this->bus_b_missed_offers_ = 0;
        this->bus_b_state_ = BusBState::OFFER_TOKEN;
        this->bus_b_last_ms_ = now;
      }
      break;
    }

    case BusBState::DISCOVERY_PING: {
      this->queue_frame_b_(this->bus_b_ping_candidate_, {0x02, 'P', 'i', 'n', 'g'}, 2);
      this->bus_b_state_ = BusBState::WAIT_PING_REPLY;
      this->bus_b_last_ms_ = now;
      break;
    }

    case BusBState::WAIT_PING_REPLY: {
      if (now - this->bus_b_last_ms_ >= 100) {
        if (this->bus_b_ping_candidate_ == 0x12) {
          this->bus_b_ping_candidate_ = 0x11;
          this->bus_b_state_ = BusBState::DISCOVERY_PING;
        } else {
          this->bus_b_ping_candidate_ = 0x12;
          this->bus_b_state_ = BusBState::OFFER_TOKEN;
        }
        this->bus_b_last_ms_ = now;
      }
      break;
    }

    case BusBState::OFFER_TOKEN: {
      if (now - this->bus_b_last_ms_ >= 15) {
        this->queue_frame_b_(this->bus_b_ctrl_addr_, {0x04}, 2);
        if (!this->boot_.screen_accept) this->boot_.offers++;
        this->bus_b_state_ = BusBState::WAIT_TOKEN_ACCEPT;
        this->bus_b_last_ms_ = now;
        this->bus_b_offer_ms_ = now;
      }
      break;
    }

    case BusBState::WAIT_TOKEN_ACCEPT: {
      // The screen normally accepts within a few ms, but it can be slow (e.g. while redrawing after
      // a mode change). Re-offering after only 50 ms made our 0x04 collide with its late 0x05.
      uint32_t last = this->bus_b_last_ms_;
      if ((int32_t) (this->last_rx_b_ms_ - last) > 0) last = this->last_rx_b_ms_;
      if (now - last >= 250) {
        this->bus_b_missed_offers_++;
        if (this->bus_b_missed_offers_ >= 3) {
          this->bus_b_missed_offers_ = 0;
          this->bus_b_ping_candidate_ = 0x12;
          this->bus_b_state_ = BusBState::DISCOVERY_PING;
        } else {
          this->bus_b_state_ = BusBState::OFFER_TOKEN;
        }
        this->bus_b_last_ms_ = now;
      }
      break;
    }

    case BusBState::HOLD_FOR_CACHE_MISS: {
      // The ERV offers us a turn about every 90 ms, so a fetch can take ~150 ms in the worst case.
      // 250 ms leaves room for that and still answers well inside the screen's ~450 ms timeout.
      if (now - this->bus_b_hold_start_ms_ >= 250) {
        this->note_hold_(now, true);
        this->urgent_poll_keys_.clear();
        this->send_bus_b_read_response_(this->bus_b_held_sender_, this->bus_b_held_read_keys_);
        this->bus_b_state_ = BusBState::CONTROLLER_HAS_TOKEN;
        this->bus_b_last_ms_ = now;
      }
      break;
    }

    case BusBState::CONTROLLER_HAS_TOKEN: {
      // Count from the last byte heard, not just the last complete frame, and give the screen
      // more time: it has been measured holding the token for 800+ ms.
      uint32_t last = this->bus_b_last_ms_;
      if ((int32_t) (this->last_rx_b_ms_ - last) > 0) last = this->last_rx_b_ms_;
      if (now - last >= 1200) {
        ESP_LOGI(TAG, "[Bus B] VTTOUCHW silent for %u ms while holding the token -> offering it again",
                 (unsigned) (now - last));
        this->bus_b_state_ = BusBState::OFFER_TOKEN;
        this->bus_b_last_ms_ = now;
      }
      break;
    }
  }
}

void BroanErvProxy::build_poll_batches_() {
  this->poll_batches_.push_back({
    0x0020, 0x0022, 0x0120, 0x0122, 0x0220, 0x0620, 0x0720, 0x0820,
    0x01E0, 0x0222, 0x0322, 0x0A22, 0x0C22, 0x0E22,
    0x0F22, 0x1022, 0x0830, 0x0930
  });
  this->poll_batches_.push_back({
    0x0030, 0x0230, 0x0330, 0x0430, 0x0421, 0x0521,
    0x0621, 0x0C21, 0x0D21, 0x0850, 0x0950, 
    0x1250, 0x1350, 0x1450, 0x1950, 0x2050, 0x2150
  });
  this->poll_batches_.push_back({
    0x1200, 0x1400, 0x1A00, 0x0AF0, 0x0510, 0x0610, 0x0100
  });
}

bool BroanErvProxy::watch_ignored_(uint16_t k) {
  switch (k) {
    case 0x0510: case 0x0610: case 0x01E0: case 0x0450: case 0x0550: case 0x0830:
    case 0x1400:   // counts up once a second (ERV time since power-on)
    case 0x0020: case 0x0120: case 0x0620: case 0x0720: case 0x0E22: case 0x0322: case 0x0F22: case 0x1022:
      return true;
    default:
      return false;
  }
}

bool BroanErvProxy::is_in_core_batches_(uint16_t key) const {
  if (key == 0x0BF0) return true;
  for (const auto &b : this->poll_batches_) {
    for (uint16_t k : b) {
      if (k == key) return true;
    }
  }
  return false;
}

size_t BroanErvProxy::guess_len_(uint16_t key) {
  switch (key & 0xFF) {
    case 0x20: case 0x21: return 1;
    case 0x00: case 0x10: case 0x50: case 0xE0: return 4;
    case 0x22: return (key == 0x0322 || key == 0x0E22 || key == 0x0F22 || key == 0x1022) ? 1 : 4;
    case 0x30: return (key == 0x0030 || key == 0x0130 || key == 0x0230) ? 1 : 4;
    default:   return 1;
  }
}

void BroanErvProxy::seed_reg_(uint16_t key, std::initializer_list<uint8_t> bytes) {
  RegisterRecord rec;
  rec.key = key;
  rec.value.assign(bytes.begin(), bytes.end());
  rec.seeded = true;
  this->regs_[key] = std::move(rec);
}

void BroanErvProxy::seed_defaults_() {
  seed_reg_(0x0020, {0x08});
  seed_reg_(0x0022, {0x00, 0x00, 0x00, 0x00});
  seed_reg_(0x0030, {0x00});
  seed_reg_(0x0100, {0x01, 0xCC, 0x28});
  seed_reg_(0x0120, {0x00});   // reads 00 in every mode on the reference unit
  seed_reg_(0x01E0, {0x95, 0x3A, 0x85, 0x41});
  seed_reg_(0x0220, {0x08});
  seed_reg_(0x0222, {0x60, 0x09, 0x00, 0x00});
  seed_reg_(0x0230, {0x01});
  seed_reg_(0x0322, {0x00});
  seed_reg_(0x0330, {0x00, 0x00, 0x00, 0x00});
  seed_reg_(0x0421, {0x00});
  seed_reg_(0x0422, {0x00, 0x00, 0x9E, 0x42});
  seed_reg_(0x0430, {0x00, 0x00, 0x00, 0x00});
  seed_reg_(0x0450, {0x79, 0x4C, 0x3A, 0x42});
  seed_reg_(0x0510, {0xCA, 0xEC, 0xA9, 0x42});
  seed_reg_(0x0521, {0x00});
  seed_reg_(0x0550, {0x44, 0x6C, 0xBA, 0x41});
  seed_reg_(0x0610, {0xCA, 0x02, 0xAA, 0x42});
  seed_reg_(0x0620, {0x00});
  seed_reg_(0x0621, {0x00});
  seed_reg_(0x0622, {0x00, 0x00, 0x9E, 0x42});
  seed_reg_(0x0720, {0x02});
  seed_reg_(0x0820, {0x00});
  seed_reg_(0x0822, {0x00, 0x00, 0x9E, 0x42});
  seed_reg_(0x0830, {0x69, 0xBB, 0x6F, 0x00});
  seed_reg_(0x0850, {0x01});
  seed_reg_(0x0930, {0x00, 0xA7, 0x76, 0x00});
  seed_reg_(0x0950, {0x28, 0x00, 0x00, 0x00});
  seed_reg_(0x0A22, {0x00, 0x00, 0x20, 0x42});
  seed_reg_(0x0A50, {0x00, 0x00, 0x96, 0x42});
  seed_reg_(0x0AF0, {
    0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
  });
  seed_reg_(0x0B50, {0x00, 0x00, 0x96, 0x42});
  seed_reg_(0x0BF0, {
    0x53, 0x54, 0x44, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
  });
  seed_reg_(0x0C21, {0x01});
  seed_reg_(0x0C22, {0x00, 0x00, 0x20, 0x42});
  seed_reg_(0x0C50, {0x00, 0x00, 0x0C, 0x42});
  seed_reg_(0x0D21, {0x01});
  seed_reg_(0x0D50, {0x00, 0x00, 0x96, 0x42});
  seed_reg_(0x0E22, {0x01});
  seed_reg_(0x0E50, {0x00, 0x00, 0xAA, 0x42});
  seed_reg_(0x0F22, {0x00});
  seed_reg_(0x0F50, {0x00, 0x00, 0xAA, 0x42});
  seed_reg_(0x1022, {0x00});
  seed_reg_(0x1050, {0x00, 0x00, 0x34, 0x42});
  seed_reg_(0x1150, {0x38, 0x0C, 0xF1, 0x42});
  seed_reg_(0x1200, {0xFF, 0xFF, 0xFF, 0xFF});
  seed_reg_(0x1250, {0x02});
  seed_reg_(0x1350, {0x03});
  seed_reg_(0x1400, {0x78, 0x00, 0x00, 0x00});
  seed_reg_(0x1450, {0x00});
  seed_reg_(0x1600, {});
  seed_reg_(0x1610, {0x37, 0xCC, 0x04, 0x43});
  seed_reg_(0x1650, {0x00});
  seed_reg_(0x1710, {0x38, 0x0C, 0xF1, 0x42});
  seed_reg_(0x1750, {0x00, 0x00, 0xAA, 0x42});
  seed_reg_(0x1850, {0x00, 0x00, 0xAA, 0x42});
  seed_reg_(0x1950, {0x00});
  seed_reg_(0x1A00, {0xFF, 0xFF, 0xFF, 0xFF});
  seed_reg_(0x2050, {0x01});
  seed_reg_(0x2150, {0x01});
}

float BroanErvProxy::get_f32_reg_(uint16_t key, float fallback) const {
  auto it = this->regs_.find(key);
  if (it != this->regs_.end() && it->second.value.size() == 4) {
    float f = 0.0f;
    std::memcpy(&f, it->second.value.data(), 4);
    return f;
  }
  return fallback;
}

uint32_t BroanErvProxy::get_u32_reg_(uint16_t key, uint32_t fallback) const {
  auto it = this->regs_.find(key);
  if (it != this->regs_.end() && it->second.value.size() == 4) {
    const auto &v = it->second.value;
    return uint32_t(v[0]) | (uint32_t(v[1]) << 8) | (uint32_t(v[2]) << 16) | (uint32_t(v[3]) << 24);
  }
  return fallback;
}

void BroanErvProxy::publish_sensors_() {
  // Room humidity / temperature come from the screen (it writes them), not from the ERV. Until it
  // has, the cache only holds the built-in starting values, so nothing is published (HA keeps the
  // last real value through a reboot).
  if (this->wall_humidity_sensor_ != nullptr && this->regs_[0x0450].write_count_wall > 0) {
    this->wall_humidity_sensor_->publish_state(this->get_f32_reg_(0x0450));
  }
  if (this->wall_temp_sensor_ != nullptr && this->regs_[0x0550].write_count_wall > 0) {
    this->wall_temp_sensor_->publish_state(this->get_f32_reg_(0x0550));
  }
  // Everything else: only values the ERV itself has reported (never a built-in starting value).
  if (this->erv_temp_sensor_ != nullptr && this->has_erv_value(0x01E0)) {
    this->erv_temp_sensor_->publish_state(this->get_f32_reg_(0x01E0));
  }
  if (this->supply_cfm_sensor_ != nullptr && this->has_erv_value(0x0510)) {
    this->supply_cfm_sensor_->publish_state(this->get_f32_reg_(0x0510));
  }
  if (this->exhaust_cfm_sensor_ != nullptr && this->has_erv_value(0x0610)) {
    this->exhaust_cfm_sensor_->publish_state(this->get_f32_reg_(0x0610));
  }
  if (this->filter_days_sensor_ != nullptr && this->has_erv_value(0x0830)) {
    uint32_t sec = this->get_u32_reg_(0x0830);
    this->filter_days_sensor_->publish_state(static_cast<float>(sec) / 86400.0f);
  }
  if (this->filter_life_sensor_ != nullptr) {
    const float pct = this->get_filter_life_percent();
    if (!std::isnan(pct)) this->filter_life_sensor_->publish_state(pct);
  }
}

void BroanErvProxy::publish_unknown_() {
  for (sensor::Sensor *s : {this->wall_temp_sensor_, this->wall_humidity_sensor_, this->erv_temp_sensor_,
                            this->supply_cfm_sensor_, this->exhaust_cfm_sensor_, this->filter_days_sensor_,
                            this->filter_life_sensor_}) {
    if (s != nullptr && !std::isnan(s->state)) s->publish_state(NAN);
  }
}

void BroanErvProxy::note_hold_(uint32_t now, bool timed_out) {
  uint32_t ms = now - this->bus_b_hold_start_ms_;
  this->bus_b_holds_++;
  if (ms > this->bus_b_hold_max_ms_) this->bus_b_hold_max_ms_ = ms;
  if (timed_out) {
    this->bus_b_hold_timeouts_++;
    ESP_LOGW(TAG, "[Bus B] ERV did not answer a cache-miss fetch within %u ms; replying with cached/placeholder bytes",
             (unsigned) ms);
  }
}

void BroanErvProxy::print_boot_report_() {
  const auto &b = this->boot_;
  auto rel = [&](uint32_t t) -> std::string {
    if (!t) return "not yet";
    char buf[16];
    snprintf(buf, sizeof(buf), "+%u ms", (unsigned) (t - b.t0));
    return buf;
  };
  ESP_LOGI(TAG, "BOOT | ERV first turn %s | first full read %s, %u extra registers read once, %u static values differed | "
                "screen first frame %s, first token accepted %s after %u offers / %u ping replies",
           rel(b.erv_token).c_str(), rel(b.sweep).c_str(), (unsigned) b.refreshed, (unsigned) b.differs.size(),
           rel(b.screen_frame).c_str(), rel(b.screen_accept).c_str(), (unsigned) b.offers, (unsigned) b.pings);
  if (b.startup_mode) {
    ESP_LOGI(TAG, "BOOT | ERV reported start-up mode 0x14 until %s", rel(b.startup_end).c_str());
  }
  if (!b.differs.empty()) {
    std::string list;
    for (uint16_t k : b.differs) { char buf[8]; snprintf(buf, sizeof(buf), " %04X", k); list += buf; }
    ESP_LOGI(TAG, "BOOT | starting values that differed from this ERV:%s", list.c_str());
  }
}

void BroanErvProxy::print_summary_() {
  ESP_LOGI(TAG, "PROXY | BusA(ERV) Cyc:%u RxB:%u Err:%u | BusB(Wall) Cyc:%u RxB:%u Echo:%u Err:%u Miss:%u | Mode:0x%02X",
           (unsigned) this->bus_a_cycles_, (unsigned) this->bus_a_rx_bytes_, (unsigned) this->bus_a_chk_err_,
           (unsigned) this->bus_b_cycles_, (unsigned) this->bus_b_rx_bytes_, (unsigned) this->bus_b_echoes_,
           (unsigned) this->bus_b_chk_err_, (unsigned) this->bus_b_cache_misses_, this->get_current_mode_byte());
  if (millis() - this->boot_.t0 < 180000) this->print_boot_report_();
  ESP_LOGI(TAG, "       BusB token accept: slowest %u ms, %u slower than 50 ms (last 15 s)",
           (unsigned) this->bus_b_accept_max_ms_, (unsigned) this->bus_b_accept_late_);
  if (this->watch_suppressed_ > 0) {
    ESP_LOGI(TAG, "       Watch: %u more register changes not logged (max 1 per register per minute)",
             (unsigned) this->watch_suppressed_);
    this->watch_suppressed_ = 0;
  }
  if (this->bus_b_holds_ > 0) {
    ESP_LOGI(TAG, "       BusB cache-miss holds: %u, longest %u ms, %u timed out (last 15 s)",
             (unsigned) this->bus_b_holds_, (unsigned) this->bus_b_hold_max_ms_, (unsigned) this->bus_b_hold_timeouts_);
  }
  this->bus_b_accept_max_ms_ = 0;
  this->bus_b_accept_late_ = 0;
  this->bus_b_holds_ = 0;
  this->bus_b_hold_max_ms_ = 0;
  this->bus_b_hold_timeouts_ = 0;
}

void BroanErvProxy::dump_some_registers_() {
  auto it = this->regs_.lower_bound(this->dump_next_key_);
  for (int n = 0; n < 4 && it != this->regs_.end(); n++, ++it) {
    const auto &r = it->second;
    // Full value, so long registers (fault log 0x0AF0, 120 bytes) can be read and turned into a snapshot.
    ESP_LOGI(TAG, "  Reg 0x%04X | ERV:%s | Wall R:%4u W:%2u | Len:%3u | [%s]",
             it->first, r.fetched_from_erv ? "YES " : "SEED",
             (unsigned) r.read_count_wall, (unsigned) r.write_count_wall, (unsigned) r.value.size(),
             format_hex_(r.value.data(), r.value.size()).c_str());
  }
  if (it == this->regs_.end()) {
    ESP_LOGI(TAG, "===============================================================");
    this->dump_active_ = false;
  } else {
    this->dump_next_key_ = it->first;
  }
}

// ---- Native controls ----

void ErvSelect::control(const std::string &value) {
  if (this->parent_ != nullptr) this->parent_->on_select_control(this->what_, value);
}

void ErvNumber::control(float value) {
  if (this->parent_ != nullptr) this->parent_->on_number_control(this->what_, value);
}

void ErvFan::control(const fan::FanCall &call) {
  if (this->parent_ == nullptr) return;
  const auto on = call.get_state();
  const auto speed = call.get_speed();
  this->parent_->on_fan_control(on.has_value() ? (*on ? 1 : 0) : -1, speed.has_value() ? *speed : 0,
                                call.get_preset_mode());
}

void ErvFan::show(bool on, int percent, const char *preset) {
  this->state = on;
  this->speed = percent;
  if (preset == nullptr) this->clear_preset_mode_();
  else this->set_preset_mode_(preset);
  this->publish_state();
}

namespace {
struct ModeOption {
  uint8_t byte;
  const char *name;
};
// Only the modes a user can pick on the screen. Automatic states (starting up, dehumidifying,
// humidistat hold) are shown by "ERV Status"; the select keeps showing the selected mode.
const ModeOption MODE_OPTIONS[] = {
    {0x01, "Standby (OFF)"},     {0x08, "Intermittent (Timer)"}, {0x09, "Continuous (LOW)"},
    {0x0B, "Continuous (MED)"},  {0x0A, "Continuous (HIGH)"},    {0x0C, "Turbo / Override"},
    {0x11, "SMART / Auto"},      {0x0F, "Away"},
};
const char *const HUMIDITY_OPTIONS[] = {"Off", "Dehumidify", "Humidistat"};
// Fan presets and their mode bytes. The names must match FAN_PRESETS in __init__.py.
const ModeOption FAN_PRESETS[] = {{0x11, "auto"}, {0x08, "intermittent"}, {0x0F, "away"}, {0x0C, "turbo"}};

bool is_normal_mode(uint8_t m) { return m == 0x08 || m == 0x09 || m == 0x0A || m == 0x0B || m == 0x11; }
uint8_t continuous_mode(uint8_t level) { return level <= 1 ? 0x09 : (level == 2 ? 0x0B : 0x0A); }
}  // namespace

const char *BroanErvProxy::mode_option(uint8_t mode_byte) {
  for (const auto &o : MODE_OPTIONS)
    if (o.byte == mode_byte) return o.name;
  return nullptr;
}

uint8_t BroanErvProxy::mode_byte_for(const std::string &option) {
  for (const auto &o : MODE_OPTIONS)
    if (option == o.name) return o.byte;
  return 0;
}

void BroanErvProxy::on_select_control(ErvControl what, const std::string &option) {
  if (what == ErvControl::MODE) {
    const uint8_t m = mode_byte_for(option);
    if (m == 0) return;
    this->pending_mode_ = m;   // sent after 400 ms, so only the last of several quick choices goes out
    this->pending_since_ms_ = millis();
  } else if (what == ErvControl::HUMIDITY_CONTROL) {
    for (uint8_t i = 0; i < 3; i++)
      if (option == HUMIDITY_OPTIONS[i]) this->write_humidity_mode_from_ha(i);
  }
}

void BroanErvProxy::on_number_control(ErvControl what, float value) {
  if (std::isnan(value)) return;
  switch (what) {
    case ErvControl::FAN_SPEED:
      this->pending_fan_speed_ = (uint8_t) std::lround(value);   // sent after 400 ms (slider drag)
      this->pending_since_ms_ = millis();
      break;
    case ErvControl::INTERMITTENT_MINUTES:
      this->write_intermittent_minutes_from_ha((uint32_t) std::lround(value));
      break;
    case ErvControl::HUMIDITY_SETPOINT:
      this->write_humidity_setpoint_from_ha(value);
      break;
    case ErvControl::TURBO_HOURS:
      this->write_turbo_timeout_hours_from_ha((uint32_t) std::lround(value));
      break;
    default:
      break;
  }
}

void BroanErvProxy::load_last_mode_() {
  this->last_mode_pref_ = global_preferences->make_preference<uint8_t>(0x45525631);   // "ERV1"
  uint8_t m = 0;
  if (this->last_mode_pref_.load(&m) && is_normal_mode(m)) this->last_normal_mode_ = m;
}

void BroanErvProxy::on_fan_control(int on, int percent, const char *preset) {
  FanCommand cmd = FanCommand::NONE;
  uint8_t value = 0;
  if (on == 0) {
    cmd = FanCommand::OFF;
  } else if (preset != nullptr) {
    for (const auto &p : FAN_PRESETS) {
      if (std::strcmp(p.name, preset) != 0) continue;
      cmd = FanCommand::PRESET;
      value = p.byte;
    }
  } else if (percent == 1) {
    cmd = FanCommand::OFF;   // the bottom of a Matter slider
  } else if (percent > 1) {
    cmd = FanCommand::SPEED;
    value = percent <= 33 ? 1 : (percent <= 67 ? 2 : 3);
  } else if (on == 1) {
    // A plain "on" adds nothing to a speed or preset that is already waiting.
    if (this->pending_fan_ == FanCommand::SPEED || this->pending_fan_ == FanCommand::PRESET) return;
    cmd = FanCommand::ON;
  }
  if (cmd == FanCommand::NONE) return;
  this->pending_fan_ = cmd;
  this->pending_fan_value_ = value;
  this->pending_fan_since_ms_ = millis();
}

void BroanErvProxy::apply_fan_command_(uint32_t now) {
  const FanCommand cmd = this->pending_fan_;
  const uint8_t value = this->pending_fan_value_;
  this->pending_fan_ = FanCommand::NONE;
  this->fan_shown_ = false;   // publish the result even if nothing changed, so HA never keeps a refused request

  if (!this->mode_known()) {
    ESP_LOGW(TAG, "[HA -> ERV] Fan command ignored: the proxy is off the ERV's bus or the ERV mode is not known yet");
    return;
  }
  const uint8_t cur = this->get_selected_mode_byte();
  const bool just_on = this->fan_just_on_ && now - this->fan_on_ms_ < 6000;
  this->fan_just_on_ = false;
  // Coming from Standby, a request continues from the last normal mode.
  const bool from_off = cur == 0x01 || just_on;
  const uint8_t base = from_off ? this->last_normal_mode_ : cur;

  uint8_t target = 0;
  switch (cmd) {
    case FanCommand::OFF:
      target = 0x01;
      break;
    case FanCommand::ON:
      if (cur != 0x01) {
        this->fan_just_on_ = just_on;
        return;
      }
      target = this->last_normal_mode_;
      this->fan_just_on_ = true;
      this->fan_on_ms_ = now;
      break;
    case FanCommand::PRESET:
      target = value;
      break;
    case FanCommand::SPEED:
      if (base == 0x08) {
        // Intermittent stays Intermittent and only changes its speed.
        if (cur != 0x08) this->write_mode_from_ha(0x08);
        if (this->get_fan_speed_level() != value) this->write_fan_speed_from_ha(value);
        return;
      }
      // Turning on into SMART: the ERV picks the speed. Otherwise: Continuous at that speed.
      target = (from_off && base == 0x11) ? 0x11 : continuous_mode(value);
      break;
    default:
      return;
  }
  if (target != 0 && target != cur) this->write_mode_from_ha(target);
}

// Shows the ERV's mode and speed on the fan when they change. In Standby the last speed is kept, like any
// other fan, so an assistant that restores "the last speed" on power-on gets the right one.
void BroanErvProxy::publish_fan_() {
  if (!this->mode_known()) return;
  const uint8_t mode = this->get_selected_mode_byte();
  if (mode == 0) return;
  if (is_normal_mode(mode) && mode != this->last_normal_mode_) {
    this->last_normal_mode_ = mode;
    if (this->fan_ != nullptr) this->last_mode_pref_.save(&this->last_normal_mode_);
  }
  if (this->fan_ == nullptr) return;

  const bool on = mode != 0x01;
  int percent = this->pub_fan_percent_;
  if (on || percent == 0) {
    uint8_t level = this->get_fan_speed_level();
    if (!on) level = this->last_normal_mode_ == 0x0A ? 3 : (this->last_normal_mode_ == 0x0B ? 2 : 1);
    percent = level >= 3 ? 100 : (level == 2 ? 66 : 33);
  }
  const char *preset = nullptr;
  for (const auto &p : FAN_PRESETS)
    if (p.byte == mode) preset = p.name;
  if (this->fan_shown_ && on == this->pub_fan_on_ && percent == this->pub_fan_percent_ && preset == this->pub_fan_preset_)
    return;
  this->fan_shown_ = true;
  this->pub_fan_on_ = on;
  this->pub_fan_percent_ = percent;
  this->pub_fan_preset_ = preset;
  this->fan_->show(on, percent, preset);
}

// Runs every loop: sends commands whose 400 ms wait is over, and publishes the ERV's values to the
// controls when they change (checked every 250 ms). Nothing is published until the ERV itself has
// reported the value, so no built-in starting value ever reaches HA.
void BroanErvProxy::controls_tick_(uint32_t now) {
  if ((this->pending_mode_ != 0 || this->pending_fan_speed_ != 0) && now - this->pending_since_ms_ >= 400) {
    if (this->pending_mode_ != 0) {
      this->write_mode_from_ha(this->pending_mode_);
      this->pending_mode_ = 0;
    }
    if (this->pending_fan_speed_ != 0) {
      const uint8_t level = this->pending_fan_speed_;
      this->pending_fan_speed_ = 0;
      if (this->fan_speed_adjustable()) {
        this->write_fan_speed_from_ha(level);
      } else if (this->fan_speed_number_ != nullptr) {
        // SMART / Away / Turbo / Standby: the ERV picks the speed. HA only redraws the slider when the
        // state changes, so report unknown now and the real speed 300 ms later.
        ESP_LOGW(TAG, "Fan speed is set by the ERV in this mode; ignoring %u", (unsigned) level);
        this->fan_speed_number_->publish_state(NAN);
        this->pub_fan_speed_ = NAN;
        this->fan_speed_snap_back_ms_ = now + 300;
      }
    }
  }

  if (this->pending_fan_ != FanCommand::NONE && now - this->pending_fan_since_ms_ >= 400) this->apply_fan_command_(now);

  if (now - this->last_controls_pub_ms_ < 250) return;
  this->last_controls_pub_ms_ = now;
  this->publish_fan_();

  auto publish_number = [](ErvNumber *n, float &last, float v) {
    if (n == nullptr || std::isnan(v) || v == last) return;
    last = v;
    n->publish_state(v);
  };

  if (this->mode_select_ != nullptr && this->mode_known()) {
    const char *opt = mode_option(this->get_selected_mode_byte());
    if (opt != nullptr && this->pub_mode_ != opt) {
      this->pub_mode_ = opt;
      this->mode_select_->publish_state(this->pub_mode_);
    }
  }
  if (this->humidity_control_select_ != nullptr && this->has_erv_value(0x0F22) && this->has_erv_value(0x1022)) {
    const std::string opt = HUMIDITY_OPTIONS[std::min<uint8_t>(this->get_humidity_mode(), 2)];
    if (this->pub_humidity_control_ != opt) {
      this->pub_humidity_control_ = opt;
      this->humidity_control_select_->publish_state(opt);
    }
  }
  if (this->has_erv_value(0x0222))
    publish_number(this->intermittent_minutes_number_, this->pub_int_minutes_,
                   (float) (this->get_intermittent_seconds() / 60));
  if (this->has_erv_value(0x0A22))
    publish_number(this->humidity_setpoint_number_, this->pub_hum_setpoint_, this->get_humidity_setpoint());
  if (this->has_erv_value(0x0022))
    publish_number(this->turbo_hours_number_, this->pub_turbo_hours_, (float) this->get_turbo_timeout_hours());
  if (this->fan_speed_snap_back_ms_ != 0 && (int32_t) (now - this->fan_speed_snap_back_ms_) < 0) return;
  this->fan_speed_snap_back_ms_ = 0;
  if (this->mode_known())
    publish_number(this->fan_speed_number_, this->pub_fan_speed_, (float) this->get_fan_speed_level());
}

}  // namespace broan_erv_proxy
}  // namespace esphome
