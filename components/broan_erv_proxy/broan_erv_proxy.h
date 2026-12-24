#pragma once

#include "esphome/core/component.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"
#include "esphome/core/preferences.h"
#include "esphome/components/uart/uart.h"
#include "esphome/components/sensor/sensor.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "erv_comm_watchdog.h"
#include "nest_vent_controller.h"
#include "rx_fifo.h"
#include "erv_entities.h"

namespace esphome {
namespace broan_erv_proxy {

static const char *const TAG = "broan_proxy";

struct RegisterRecord {
  uint16_t key{0};
  std::vector<uint8_t> value;
  bool fetched_from_erv{false};
  bool from_erv{false};  // the ERV itself has reported this value since the proxy last joined the bus
  bool seeded{false};   // value came from seed_defaults_(), not from a cache-miss placeholder
  uint32_t read_count_wall{0};
  uint32_t write_count_wall{0};
};

struct PendingWrite {
  uint16_t key{0};
  std::vector<uint8_t> value;
};

// The writes of one command (one HA action, or one write frame from the screen). They go to the ERV
// in order, at most 4 per frame (the most the screen has been seen to send), and stay queued until
// the ERV acks them.
struct WriteGroup {
  std::vector<PendingWrite> writes;
  size_t done{0};          // writes the ERV has acked so far
  uint8_t attempts{0};     // times the current frame has been sent
  uint32_t queued_ms{0};
};

struct SentFrameRecord {
  std::vector<uint8_t> bytes;
  uint32_t sent_ms{0};
};

class BroanErvProxy : public Component {
 public:
  void set_uart_erv(uart::UARTComponent *u) { this->uart_a_ = u; }
  void set_uart_wall(uart::UARTComponent *u) { this->uart_b_ = u; }

  void set_wall_temp_sensor(sensor::Sensor *s) { this->wall_temp_sensor_ = s; }
  void set_wall_humidity_sensor(sensor::Sensor *s) { this->wall_humidity_sensor_ = s; }
  void set_erv_temp_sensor(sensor::Sensor *s) { this->erv_temp_sensor_ = s; }
  void set_supply_cfm_sensor(sensor::Sensor *s) { this->supply_cfm_sensor_ = s; }
  void set_exhaust_cfm_sensor(sensor::Sensor *s) { this->exhaust_cfm_sensor_ = s; }
  void set_filter_days_sensor(sensor::Sensor *s) { this->filter_days_sensor_ = s; }
  void set_filter_life_sensor(sensor::Sensor *s) { this->filter_life_sensor_ = s; }

  // Native controls (optional). The proxy publishes the ERV's values to them when they change and
  // receives the user's choices through on_control_().
  void set_mode_select(ErvSelect *s) { this->mode_select_ = s; }
  void set_humidity_control_select(ErvSelect *s) { this->humidity_control_select_ = s; }
  void set_fan_speed_number(ErvNumber *n) { this->fan_speed_number_ = n; }
  void set_intermittent_minutes_number(ErvNumber *n) { this->intermittent_minutes_number_ = n; }
  void set_humidity_setpoint_number(ErvNumber *n) { this->humidity_setpoint_number_ = n; }
  void set_turbo_hours_number(ErvNumber *n) { this->turbo_hours_number_ = n; }
  void set_fan(ErvFan *f) { this->fan_ = f; }

  // Called by ErvSelect / ErvNumber when the user changes a value in HA.
  void on_select_control(ErvControl what, const std::string &option);
  void on_number_control(ErvControl what, float value);
  // From ErvFan. on: 1 / 0, -1 = not given. percent: 0 = not given. preset: nullptr = not given.
  void on_fan_control(int on, int percent, const char *preset);

  // Mode options in the order the select shows them, and their mode bytes.
  static const char *mode_option(uint8_t mode_byte);
  static uint8_t mode_byte_for(const std::string &option);

  void setup() override;

  // True once the ERV itself has reported this register since the proxy last joined the bus. Until
  // then the cache only holds a built-in starting value (or one from before a bypass).
  bool has_erv_value(uint16_t key) const {
    auto it = this->regs_.find(key);
    return it != this->regs_.end() && it->second.from_erv && !it->second.value.empty();
  }
  bool mode_known() const { return this->link_active_ && this->has_erv_value(0x0020); }

  // ERV fault while linked: no valid frame from the ERV for 5 s, or it never completed the first
  // full read within 5 s of joining the bus. The YAML drops the relays on this.
  bool erv_comm_fault() const { return this->link_active_ && this->erv_fault_; }
  // True once the ERV has answered and the cache is fresh after the last link up.
  bool erv_comm_ok() const { return this->link_active_ && this->erv_heard_ && this->bus_a_initial_sweep_done_; }

  // Filter life in percent (time remaining / filter interval), NAN until both are known.
  float get_filter_life_percent() const;

  // The ERV's current mode byte (0x0020), or 0 while the ERV has not reported it since the proxy last
  // joined the bus (boot, after a bypass). Callers treat 0 as "unknown" and change nothing.
  uint8_t get_current_mode_byte() const {
    if (!this->has_erv_value(0x0020)) return 0;
    return this->get_u8_reg_(0x0020);
  }

  // Modes a user can pick on the screen (or in HA).
  static bool is_selectable_mode(uint8_t m) {
    return m == 0x01 || m == 0x08 || m == 0x09 || m == 0x0A || m == 0x0B || m == 0x0C || m == 0x0F || m == 0x11;
  }

  // The mode the user selected. While the ERV runs an automatic state instead (0x14 starting up,
  // 0x0D dehumidifying, 0x0E humidistat hold), 0x0020 shows that state; the selected mode is then
  // taken from 0x0220 (the mode the ERV returns to, seen during turbo) if it holds a selectable mode.
  // Returns 0 when neither register holds one (caller keeps showing the last known mode).
  uint8_t get_selected_mode_byte() const;

  // Raw fan state reported by the ERV (0x0720): 0 = stopped, 1 = LOW, 4 = MED, 2 = HIGH, 3 = TURBO.
  uint8_t get_fan_state() const {
    auto it = this->regs_.find(0x0720);
    return (it != this->regs_.end() && !it->second.value.empty()) ? it->second.value[0] : 0x00;
  }

  // True when HA's Fan Speed slider does something in the current mode (Intermittent or Continuous).
  bool fan_speed_adjustable() const {
    uint8_t m = this->get_current_mode_byte();
    return m == 0x08 || m == 0x09 || m == 0x0A || m == 0x0B;
  }

  // Returns unified Fan Speed: 1 = Low, 2 = Medium, 3 = High
  uint8_t get_fan_speed_level() const;

  uint32_t get_intermittent_seconds() const { return this->get_u32_reg_(0x0222, 1800); }
  // Humidity control, as the VTTOUCHW writes it (captured 2026-11-02 10:48 and 11:31):
  //   0x0A22 and 0x0C22 = setpoint, float %RH (the screen always writes both, same value)
  //   0x0F22 = 01 when "DEHUM." is selected
  //   0x1022 = 01 when "HUMIDISTAT" is selected
  //   both 00 = humidity control off
  // Observed ERV modes: 0x0D = dehumidifying (fan forced to HIGH while RH > setpoint),
  // 0x0E = humidistat active (fans stopped while RH > setpoint). 0x0950 (int 40) is unrelated.
  enum HumidityMode : uint8_t { HUMIDITY_OFF = 0, HUMIDITY_DEHUM = 1, HUMIDITY_HUMIDISTAT = 2 };

  float get_humidity_setpoint() const { return this->get_f32_reg_(0x0A22, 40.0f); }
  uint8_t get_humidity_mode() const {
    if (this->get_u8_reg_(0x0F22)) return HUMIDITY_DEHUM;
    if (this->get_u8_reg_(0x1022)) return HUMIDITY_HUMIDISTAT;
    return HUMIDITY_OFF;
  }

  void write_fan_speed_from_ha(uint8_t level);

  void write_mode_from_ha(uint8_t mode_byte);

  void write_intermittent_minutes_from_ha(uint32_t minutes_per_hour);

  void write_humidity_setpoint_from_ha(float rh_percent);

  void write_humidity_mode_from_ha(uint8_t mode);

  uint32_t get_turbo_timeout_hours() const {
    uint32_t sec = this->get_u32_reg_(0x0022);
    if (sec >= 3600) return std::min<uint32_t>((sec + 1800) / 3600, 4);
    return this->turbo_hours_pref_;
  }

  void write_turbo_timeout_hours_from_ha(uint32_t hours);

  // Same sequence the screen sends for a filter reset (captured 2026-11-02 10:50):
  // 0x0930 = filter interval (s), then 0x0130 = 1 (reset trigger), then 0x0830 = interval (time remaining).
  void reset_filter_timer_from_ha();

  // Register dump, printed a few lines per loop so it never stalls the buses (a one-shot dump of
  // ~70 registers blocked the loop for 100+ ms, close to the screen's ~450 ms reply timeout).
  void dump_status();

  // ---- Relay link control (D-229 on G7). Called from YAML around every relay switch. ----
  //
  // Relays OFF = the ESP is physically off both buses (screen wired straight to the ERV).
  // While the link is down the proxy sends nothing, refuses HA writes and only discards RX noise.

  // Call right BEFORE the relays drop. Stops all transmitting, then waits (max max_ms) until both
  // lines have been quiet for 12 ms, so the contacts open between frames instead of mid-frame.
  // Our own frames are never cut: write_array() + flush() return only once the last byte is out.
  void quiesce_for_disconnect(uint32_t max_ms = 150);

  // Call right AFTER the relays switch (true = ESP back in the path). Going up resets both buses to
  // their start-up state: the screen is not served until Bus A has re-read the ERV, so it never
  // sees values from before the bypass (the screen may have changed modes while it was direct).
  void set_link_active(bool on);

  bool is_link_active() const { return this->link_active_; }

  // Cumulative health counters since boot, for diagnostic sensors in the YAML.
  uint32_t bus_a_checksum_errors() const { return this->bus_a_chk_err_; }
  uint32_t bus_b_checksum_errors() const { return this->bus_b_chk_err_; }
  uint32_t write_retries() const { return this->write_retries_; }
  uint32_t writes_dropped() const { return this->writes_dropped_; }
  uint32_t screen_cache_misses() const { return this->bus_b_cache_misses_; }
  // Slowest token accept by the screen (ms) since the last call; resets the measurement. NAN if the
  // screen accepted no token in that time.
  float take_token_accept_max_ms() {
    const float v = this->accept_seen_since_take_ ? (float) this->accept_max_since_take_ms_ : NAN;
    this->accept_max_since_take_ms_ = 0;
    this->accept_seen_since_take_ = false;
    return v;
  }

  void loop() override;

 protected:
  HighFrequencyLoopRequester high_freq_;
  uart::UARTComponent *uart_a_{nullptr};
  uart::UARTComponent *uart_b_{nullptr};

  sensor::Sensor *wall_temp_sensor_{nullptr};
  sensor::Sensor *wall_humidity_sensor_{nullptr};
  sensor::Sensor *erv_temp_sensor_{nullptr};
  sensor::Sensor *supply_cfm_sensor_{nullptr};
  sensor::Sensor *exhaust_cfm_sensor_{nullptr};
  sensor::Sensor *filter_days_sensor_{nullptr};
  sensor::Sensor *filter_life_sensor_{nullptr};

  ErvSelect *mode_select_{nullptr};
  ErvSelect *humidity_control_select_{nullptr};
  ErvNumber *fan_speed_number_{nullptr};
  ErvNumber *intermittent_minutes_number_{nullptr};
  ErvNumber *humidity_setpoint_number_{nullptr};
  ErvNumber *turbo_hours_number_{nullptr};
  ErvFan *fan_{nullptr};
  // Last values published to the controls (so only changes go out).
  std::string pub_mode_, pub_humidity_control_;
  float pub_fan_speed_{NAN}, pub_int_minutes_{NAN}, pub_hum_setpoint_{NAN}, pub_turbo_hours_{NAN};
  uint32_t last_controls_pub_ms_{0};
  // Mode and fan-speed commands wait 400 ms, so a dragged slider or quick re-selection sends only the last.
  uint8_t pending_mode_{0};
  uint8_t pending_fan_speed_{0};
  uint32_t pending_since_ms_{0};
  // Fan command waiting 400 ms. A newer one replaces it, except that a plain "on" never hides a speed or
  // preset, so "on" followed at once by a speed (as Matter sends it) is handled as one request.
  enum class FanCommand : uint8_t { NONE, OFF, ON, SPEED, PRESET };
  FanCommand pending_fan_{FanCommand::NONE};
  uint8_t pending_fan_value_{0};          // SPEED: level 1-3. PRESET: mode byte
  uint32_t pending_fan_since_ms_{0};
  // Last normal mode (Intermittent, Continuous or SMART): what "on" returns to. Kept across restarts.
  uint8_t last_normal_mode_{0x11};
  ESPPreferenceObject last_mode_pref_;
  // Set when a plain "on" started the ERV. For 6 s the first speed or preset still belongs to that "on".
  bool fan_just_on_{false};
  uint32_t fan_on_ms_{0};
  bool fan_shown_{false};                 // false = publish again even if nothing changed
  bool pub_fan_on_{false};
  int pub_fan_percent_{0};
  const char *pub_fan_preset_{nullptr};
  uint32_t fan_speed_snap_back_ms_{0};   // when to republish the real speed after a refused change

  std::map<uint16_t, RegisterRecord> regs_;
  std::deque<WriteGroup> bus_a_write_queue_;
  WriteGroup building_;            // command being collected (see GroupScope)
  bool group_open_{false};
  size_t inflight_n_{0};           // writes in the frame waiting for its ack
  uint32_t write_retries_{0};      // write frames resent (no ack)
  uint32_t writes_dropped_{0};     // commands given up on
  uint32_t erv_ref_ms_{0};         // last valid frame from the ERV (or link up / end of a loop stall)
  uint32_t last_loop_ms_{0};
  bool erv_heard_{false};          // a valid ERV frame since link up
  bool erv_fault_{false};          // see erv_comm_fault()
  // While a write to `key` is in progress, ERV read replies that still carry the old value are
  // ignored. The ERV acknowledges a write immediately but applies it 100-450 ms later (measured on
  // the reference unit), so the guard lasts until the ERV reports the written value, with a deadline:
  // 3 s while queued, then 1.5 s after the ERV's ack. After the deadline the ERV's value wins.
  struct WriteGuard { uint32_t deadline; std::vector<uint8_t> expect; };
  std::map<uint16_t, WriteGuard> write_guard_;
  std::set<uint16_t> urgent_poll_keys_;
  std::set<uint16_t> refresh_keys_;   // re-read right after an acknowledged write
  std::set<uint16_t> dynamic_extra_keys_;
  uint32_t dynamic_extra_expire_ms_{0};
  std::vector<std::vector<uint16_t>> poll_batches_;
  size_t current_batch_idx_{0};
  uint32_t turbo_hours_pref_{2};

  enum class BusAState {
    LISTEN_FOR_ERV,
    HAVE_TOKEN_SEND_HB,
    WAIT_HB_ACK,
    HAVE_TOKEN_SEND_WRITE,
    WAIT_WRITE_ACK,
    HAVE_TOKEN_SEND_READ,
    WAIT_READ_ACK,
    HAVE_TOKEN_YIELD,
  };

  BusAState bus_a_state_{BusAState::LISTEN_FOR_ERV};
  uint8_t bus_a_addr_{0x12};
  uint32_t bus_a_last_ms_{0};
  uint32_t bus_a_last_hb_ms_{0};
  uint32_t bus_a_cycles_{0};
  uint32_t bus_a_chk_err_{0};
  uint32_t bus_a_rx_bytes_{0};
  bool bus_a_initial_sweep_done_{false};
  std::map<uint16_t, uint32_t> watch_last_ms_;   // change watcher: last log time per register
  uint32_t watch_suppressed_{0};                  // changes not logged (rate limit) since the last status line
  bool link_active_{false};
  uint32_t link_up_ms_{0};
  uint32_t link_up_cycles_{0};   // Bus A cycle count at link up       // when the relays last connected (fragment caught then is expected)      // off until YAML switches the relays on (set_link_active(true))
  bool resync_pending_{false};   // next sweep follows a bypass: re-read non-polled registers too
  RxFifo rx_buf_a_;
  std::vector<uint8_t> pending_tx_a_;
  std::deque<SentFrameRecord> recent_tx_a_;
  uint32_t last_rx_a_ms_{0};
  uint32_t tx_ready_a_ms_{0};

  enum class BusBState {
    WAIT_BUS_A_INIT,
    DISCOVERY_PING,
    WAIT_PING_REPLY,
    OFFER_TOKEN,
    WAIT_TOKEN_ACCEPT,
    CONTROLLER_HAS_TOKEN,
    HOLD_FOR_CACHE_MISS,
  };

  BusBState bus_b_state_{BusBState::WAIT_BUS_A_INIT};
  uint8_t bus_b_ctrl_addr_{0x12};
  uint8_t bus_b_ping_candidate_{0x12};
  uint8_t bus_b_missed_offers_{0};
  uint32_t bus_b_last_ms_{0};
  uint32_t bus_b_cycles_{0};
  uint32_t bus_b_chk_err_{0};
  uint32_t bus_b_rx_bytes_{0};
  uint32_t bus_b_echoes_{0};
  uint32_t bus_b_cache_misses_{0};
  uint32_t bus_b_offer_ms_{0};
  uint32_t bus_b_accept_max_ms_{0};   // slowest token accept since the last status line
  uint32_t bus_b_accept_late_{0};     // accepts slower than 50 ms since the last status line
  uint32_t accept_max_since_take_ms_{0};   // slowest accept since take_token_accept_max_ms()
  bool accept_seen_since_take_{false};
  uint32_t bus_b_holds_{0};           // cache-miss holds since the last status line
  uint32_t bus_b_hold_max_ms_{0};     // longest of them
  uint32_t bus_b_hold_timeouts_{0};   // holds that ended without the ERV's answer

  // Boot milestones. Logged on every status line for the first 3 minutes (and in the register dump),
  // because the log viewer usually connects a few seconds after boot and misses the live lines.
  struct BootReport {
    uint32_t t0{0}, erv_token{0}, sweep{0}, screen_frame{0}, screen_accept{0}, startup_end{0};
    uint32_t refreshed{0}, offers{0}, pings{0};
    bool startup_mode{false};
    std::vector<uint16_t> differs;
  } boot_;
  std::vector<uint16_t> bus_b_held_read_keys_;
  uint8_t bus_b_held_sender_{0x12};
  uint32_t bus_b_hold_start_ms_{0};
  RxFifo rx_buf_b_;
  std::vector<uint8_t> pending_tx_b_;
  std::deque<SentFrameRecord> recent_tx_b_;
  uint32_t last_rx_b_ms_{0};
  uint32_t tx_ready_b_ms_{0};

  uint32_t last_summary_ms_{0};
  bool dump_active_{false};
  uint16_t dump_next_key_{0};
  uint32_t last_sensor_pub_ms_{0};

  static void drain_uart_(uart::UARTComponent *u, RxFifo &buf, uint32_t &last_ms, uint32_t &byte_counter, uint32_t now);

  static std::string format_hex_(const uint8_t *data, size_t len);

  // 32-bit little-endian value as the 4 bytes the ERV uses for integer registers.
  static std::vector<uint8_t> u32_le_(uint32_t v) {
    return {uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16), uint8_t(v >> 24)};
  }
  // 32-bit little-endian IEEE float, as used for setpoints and sensor readings.
  static std::vector<uint8_t> f32_le_(float f) {
    uint32_t v;
    std::memcpy(&v, &f, 4);
    return u32_le_(v);
  }

  // Registers the ERV changes by itself right after a write: a countdown timer and one-shot
  // triggers. Holding back older values for them would only produce a false "ERV kept" warning.
  static bool no_write_guard_(uint16_t key) { return key == 0x0830 || key == 0x0130 || key == 0x1600; }

  static uint8_t calc_checksum_(const uint8_t *data, size_t len) {
    uint8_t sum = 0;
    for (size_t i = 0; i < len; i++) sum += data[i];
    return static_cast<uint8_t>(1 - sum);
  }

  static bool match_and_consume_echo_(std::deque<SentFrameRecord> &recent, const uint8_t *frame_ptr, size_t total_len, uint32_t now);

  // The length field is one byte: a payload over this would wrap it and put a malformed frame on the bus.
  static constexpr size_t MAX_PAYLOAD = 250;

  void queue_frame_a_(uint8_t target, const std::vector<uint8_t> &payload, uint32_t delay_ms = 3);

  void queue_frame_b_(uint8_t target, const std::vector<uint8_t> &payload, uint32_t delay_ms = 3);

  void enqueue_bus_a_write_(uint16_t key, const std::vector<uint8_t> &val);

  // Collects the writes of one command into one group (see WriteGroup).
  struct GroupScope {
    BroanErvProxy *p;
    bool outer;
    explicit GroupScope(BroanErvProxy *proxy) : p(proxy), outer(proxy->group_open_) { p->group_open_ = true; }
    ~GroupScope() {
      if (!this->outer) {
        p->group_open_ = false;
        p->commit_group_();
      }
    }
  };

  void commit_group_();

  bool key_still_queued_(uint16_t key, size_t from_group = 0) const;

  // Gives up on the group at the front: the cache goes back to what the ERV reports.
  void drop_front_group_(const char *why);

  // A command that could not be sent for 5 s is stale: sending it later would surprise everyone.
  void expire_writes_(uint32_t now) {
    while (!this->bus_a_write_queue_.empty() && this->bus_a_state_ != BusAState::WAIT_WRITE_ACK &&
           now - this->bus_a_write_queue_.front().queued_ms >= 5000) {
      this->drop_front_group_("waited 5 s without reaching the ERV");
    }
  }

  // ---- BUS A PARSER & STATE MACHINE ----
  void process_rx_a_(uint32_t now);

  void handle_frame_from_erv_(const std::vector<uint8_t> &payload, uint32_t now);

  void run_bus_a_state_machine_(uint32_t now);

  // ---- BUS B PARSER & STATE MACHINE (Impersonates ERV 0x10 to VTTOUCHW) ----
  void process_rx_b_(uint32_t now);

  void send_bus_b_read_response_(uint8_t target, std::vector<uint16_t> req_keys);

  void handle_frame_from_wall_(uint8_t sender, const std::vector<uint8_t> &payload, uint32_t now);

  void run_bus_b_state_machine_(uint32_t now);

  void build_poll_batches_();

  // Registers the change watcher skips: they move all the time (airflow, temperatures, humidity,
  // filter countdown) or already have their own "[ERV state]" line.
  static bool watch_ignored_(uint16_t k);

  bool in_poll_batches_(uint16_t key) const {
    for (const auto &b : this->poll_batches_)
      for (uint16_t k : b)
        if (k == key) return true;
    return false;
  }

  bool is_in_core_batches_(uint16_t key) const;

  static size_t guess_len_(uint16_t key);

  void seed_reg_(uint16_t key, std::initializer_list<uint8_t> bytes);

  void seed_defaults_();

  float get_f32_reg_(uint16_t key, float fallback = 0.0f) const;

  uint8_t get_u8_reg_(uint16_t key, uint8_t fallback = 0) const {
    auto it = this->regs_.find(key);
    return (it != this->regs_.end() && !it->second.value.empty()) ? it->second.value[0] : fallback;
  }

  uint32_t get_u32_reg_(uint16_t key, uint32_t fallback = 0) const;

  void publish_sensors_();
  void controls_tick_(uint32_t now);
  void load_last_mode_();
  void apply_fan_command_(uint32_t now);
  void publish_fan_();

  // Publish NAN (unknown) on every native sensor that currently shows a value.
  void publish_unknown_();

  void note_hold_(uint32_t now, bool timed_out);

  void print_boot_report_();

  void print_summary_();

  void dump_some_registers_();
};

}  // namespace broan_erv_proxy
}  // namespace esphome