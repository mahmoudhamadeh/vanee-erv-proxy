// PC test harness for broan_erv_proxy.h
// ---------------------------------------------------------------------------------------------
// Runs the real component header on a PC, on a simulated millisecond clock, with:
//   - FakeErv:    the ERV (address 0x10) on Bus A. Offers the token to 0x12 every ~90 ms, answers
//                 reads (0x20 -> 0x21), acks writes (0x40 -> 0x41) and applies them 200 ms later.
//                 Faults can be injected: silent, lost write frames, lost acks, bad checksums.
//   - FakeScreen: the VTTOUCHW (address 0x12) on Bus B. Answers pings, accepts the token, reads a
//                 few registers, sends writes when asked, returns the token.
//   - Rig:        the proxy plus both devices, wired through the fail-safe relays exactly like the
//                 board: relays on = ERV <-> proxy UART A and screen <-> proxy UART B; relays off =
//                 screen <-> ERV directly. Bytes travel at 38400 baud (0.26 ms per byte).
//                 The Rig also mirrors the YAML glue: 5 s boot delay then link_up, the 1 s watchdog
//                 tick (ErvCommWatchdog), and the 10 s "Nest in charge" tick (NestVentController).
// Each test file includes this header once and is built as its own program.
// ---------------------------------------------------------------------------------------------
#pragma once
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <tuple>
#include <algorithm>
#include <deque>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "broan_erv_proxy.h"

namespace sim {
inline uint32_t now = 1000;                       // simulated millis()
inline std::vector<std::string> log_lines;        // everything the component logged
inline std::function<void()> on_delay;            // runs the devices while the component blocks in delay()
inline bool verbose = std::getenv("SIM_VERBOSE") != nullptr;
inline int passed = 0, failed = 0;

inline void check(bool ok, const std::string &name) {
  (ok ? passed : failed)++;
  std::printf("%s  %s\n", ok ? "PASS" : "FAIL", name.c_str());
}
inline int finish(const char *suite) {
  std::printf("\n%s: %d passed, %d failed\n", suite, passed, failed);
  return failed == 0 ? 0 : 1;
}
inline size_t log_count(const std::string &needle, size_t from = 0) {
  size_t n = 0;
  for (size_t i = from; i < log_lines.size(); i++)
    if (log_lines[i].find(needle) != std::string::npos) n++;
  return n;
}
inline void section(const char *s) { std::printf("\n== %s\n", s); }
}  // namespace sim

#define CHECK(cond, name) ::sim::check((cond), (name))

namespace esphome {
uint32_t millis() { return sim::now; }
void delay(uint32_t ms) {
  for (uint32_t i = 0; i < ms; i++) {
    sim::now++;
    if (sim::on_delay) sim::on_delay();
  }
}
void sim_log(char level, const char *tag, const char *fmt, ...) {
  char buf[512];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  char line[600];
  snprintf(line, sizeof(line), "%9.3fs %c [%s] %s", sim::now / 1000.0, level, tag, buf);
  sim::log_lines.push_back(line);
  if (sim::verbose) std::printf("      %s\n", line);
}
}  // namespace esphome

namespace sim {
using esphome::broan_erv_proxy::BroanErvProxy;
using esphome::broan_erv_proxy::ErvCommWatchdog;
using esphome::broan_erv_proxy::NestVentController;

// Mode bytes
constexpr uint8_t STANDBY = 0x01, INTERMITTENT = 0x08, LOW = 0x09, HIGH = 0x0A, MED = 0x0B, TURBO = 0x0C,
                  SMART = 0x11;
constexpr uint32_t S = 1000, M = 60000;

// ---- Frames: 01 target sender 01 len payload chk 04, chk = 1 - sum(all bytes before it) ----
inline std::vector<uint8_t> make_frame(uint8_t target, uint8_t sender, const std::vector<uint8_t> &pl) {
  std::vector<uint8_t> f = {0x01, target, sender, 0x01, (uint8_t) pl.size()};
  f.insert(f.end(), pl.begin(), pl.end());
  uint8_t sum = 0;
  for (uint8_t b : f) sum += b;
  f.push_back((uint8_t) (1 - sum));
  f.push_back(0x04);
  return f;
}

struct Frame {
  uint8_t target, sender;
  std::vector<uint8_t> payload;
};

// Byte-stream frame parser used by the fake devices (same rules as the component's).
struct Parser {
  std::vector<uint8_t> buf;
  uint32_t bad_checksums = 0;
  template <typename F> void feed(uint8_t b, F &&on_frame) {
    buf.push_back(b);
    while (buf.size() >= 7) {
      if (buf[0] != 0x01 || buf[3] != 0x01 || buf[4] == 0) { buf.erase(buf.begin()); continue; }
      size_t total = 5 + buf[4] + 2;
      if (buf.size() < total) return;
      uint8_t sum = 0;
      for (size_t i = 0; i < total - 2; i++) sum += buf[i];
      if (buf[total - 1] != 0x04) { buf.erase(buf.begin()); continue; }
      if ((uint8_t) (1 - sum) != buf[total - 2]) { bad_checksums++; buf.erase(buf.begin()); continue; }
      Frame f{buf[1], buf[2], std::vector<uint8_t>(buf.begin() + 5, buf.begin() + 5 + buf[4])};
      buf.erase(buf.begin(), buf.begin() + total);
      on_frame(f);
    }
  }
};

// One direction of a wire: bytes arrive one by one at 38400 baud.
struct Wire {
  std::deque<std::pair<uint32_t, uint8_t>> q;
  uint32_t free_at = 0;
  void send(const std::vector<uint8_t> &bytes, uint32_t t) {
    uint32_t start = std::max(t, free_at);
    for (size_t i = 0; i < bytes.size(); i++) q.push_back({start + (uint32_t) (((i + 1) * 260 + 999) / 1000), bytes[i]});
    if (!q.empty()) free_at = q.back().first;
  }
  bool busy(uint32_t t) const { return !q.empty() && q.front().first <= t + 1; }
  template <typename F> void deliver(uint32_t t, F &&sink) {
    while (!q.empty() && q.front().first <= t) { sink(q.front().second); q.pop_front(); }
  }
};

// ---------------------------------------------------------------------------------------------
struct FakeErv {
  std::map<uint16_t, std::vector<uint8_t>> regs;
  uint8_t ctrl = 0x12;
  uint32_t cycle_ms = 90, apply_ms = 200, reply_ms = 4;
  // fault injection
  bool silent = false;
  int lose_write_frames = 0;   // next N write frames vanish (not applied, not acked)
  int lose_acks = 0;           // next N write frames are applied but the ack is lost
  int corrupt_replies = 0;     // next N replies go out with a bad checksum
  bool ignore_mode_writes = false;   // acks writes to 0x0020 but never applies them
  // counters / records
  uint32_t offers = 0, accepts = 0, reads = 0, write_frames = 0, pings_sent = 0, pings_answered = 0;
  std::vector<std::vector<uint8_t>> write_payloads;   // every write frame received (incl. heartbeats)
  std::vector<std::pair<uint32_t, uint8_t>> mode_history;

  enum { IDLE, OFFERED, CTRL_TOKEN } state = IDLE;
  uint32_t state_ms = 0, next_cycle = 0;
  Parser parser;
  std::vector<std::pair<uint32_t, std::vector<uint8_t>>> out;   // frames waiting to be sent
  std::vector<std::tuple<uint32_t, uint16_t, std::vector<uint8_t>>> applies;

  FakeErv() {
    // A plausible V150H75NS in Standby (values from the reference unit where known)
    regs[0x0020] = {0x01}; regs[0x0120] = {0x00};   // 0x0120 reads 00 in every mode
    regs[0x0220] = {0x01}; regs[0x0720] = {0x00};
    regs[0x0620] = {0x00}; regs[0x0820] = {0x00};
    regs[0x0022] = {0x00, 0x00, 0x00, 0x00}; regs[0x0122] = {0x00, 0x00, 0x00, 0x00};
    regs[0x0222] = u32(1200); regs[0x0322] = {0x00}; regs[0x0E22] = {0x02};
    regs[0x0A22] = f32(40.0f); regs[0x0C22] = f32(40.0f); regs[0x0F22] = {0x00}; regs[0x1022] = {0x00};
    regs[0x0830] = u32(7776000); regs[0x0930] = u32(7776000);
    regs[0x01E0] = f32(2.0f);                         // intake temperature
    regs[0x0510] = f32(0.0f); regs[0x0610] = f32(0.0f);   // supply / exhaust airflow
    regs[0x1200] = f32(21.5f); regs[0x1400] = f32(45.0f); regs[0x1A00] = f32(0.0f);
    regs[0x0AF0] = {0x00, 0x00, 0x00, 0x00}; regs[0x0100] = {0x01, 0xCC, 0x28, 0x00};
    regs[0x0BF0] = {'S', 'T', 'D', 0x00};
  }
  static std::vector<uint8_t> u32(uint32_t v) { return {(uint8_t) v, (uint8_t) (v >> 8), (uint8_t) (v >> 16), (uint8_t) (v >> 24)}; }
  static std::vector<uint8_t> f32(float f) { uint32_t v; std::memcpy(&v, &f, 4); return u32(v); }
  uint8_t mode() const { auto it = regs.find(0x0020); return it == regs.end() ? 0 : it->second[0]; }
  static uint8_t fan_state(uint8_t m) {
    switch (m) { case 0x09: return 1; case 0x0B: return 4; case 0x0A: case 0x08: return 2; case 0x0C: return 3; case 0x11: return 1; default: return 0; }
  }
  std::vector<uint8_t> value_of(uint16_t k) const {
    auto it = regs.find(k);
    if (it != regs.end()) return it->second;
    return std::vector<uint8_t>(((k & 0xFF) == 0x20 || (k & 0xFF) == 0x21) ? 1 : 4, 0x00);
  }
  void reply(uint32_t t, const std::vector<uint8_t> &pl) {
    auto f = make_frame(ctrl, 0x10, pl);
    if (corrupt_replies > 0) { corrupt_replies--; f[f.size() - 2] ^= 0x5A; }
    out.push_back({t + reply_ms, f});
  }
  void on_frame(const Frame &f, uint32_t t) {
    if (silent || f.target != 0x10 || f.payload.empty()) return;
    const auto &p = f.payload;
    switch (p[0]) {
      case 0x03: pings_answered++; break;
      case 0x05: if (state == OFFERED) { state = CTRL_TOKEN; state_ms = t; accepts++; } break;
      case 0x20: {
        if (state != CTRL_TOKEN) break;
        reads++;
        std::vector<uint8_t> r = {0x21};
        for (size_t i = 1; i + 1 < p.size(); i += 2) {
          uint16_t k = (uint16_t(p[i]) << 8) | p[i + 1];
          auto v = value_of(k);
          r.push_back(p[i]); r.push_back(p[i + 1]); r.push_back((uint8_t) v.size());
          r.insert(r.end(), v.begin(), v.end());
        }
        reply(t, r);
        state_ms = t;
        break;
      }
      case 0x40: {
        if (state != CTRL_TOKEN) break;
        state_ms = t;
        if (lose_write_frames > 0) { lose_write_frames--; break; }
        write_frames++;
        write_payloads.push_back(p);
        std::vector<uint8_t> ack = {0x41};
        size_t i = 1;
        while (i + 3 <= p.size()) {
          uint16_t k = (uint16_t(p[i]) << 8) | p[i + 1];
          uint8_t n = p[i + 2];
          std::vector<uint8_t> v(p.begin() + i + 3, p.begin() + i + 3 + n);
          i += 3 + n;
          ack.push_back((uint8_t) (k >> 8)); ack.push_back((uint8_t) k);
          if (k != 0x0050 && !(k == 0x0020 && ignore_mode_writes)) applies.push_back({t + apply_ms, k, v});
        }
        if (lose_acks > 0) { lose_acks--; break; }
        reply(t, ack);
        break;
      }
      case 0x04:   // controller hands the token back
        out.push_back({t + reply_ms, make_frame(ctrl, 0x10, {0x05})});
        state = IDLE;
        next_cycle = t + cycle_ms;
        break;
      default: break;
    }
  }
  // Called every simulated ms. Returns frames to put on the wire.
  std::vector<std::vector<uint8_t>> step(uint32_t t) {
    for (auto it = applies.begin(); it != applies.end();) {
      if (std::get<0>(*it) <= t) {
        uint16_t k = std::get<1>(*it);
        regs[k] = std::get<2>(*it);
        if (k == 0x0020) {
          uint8_t m = regs[k][0];
          regs[0x0720] = {fan_state(m)};
          if (m != 0x0C) regs[0x0220] = {m};
          float cfm = m == 0x01 ? 0.f : (m == 0x09 ? 40.f : (m == 0x0B ? 60.f : 85.f));
          regs[0x0510] = f32(cfm); regs[0x0610] = f32(cfm);
          mode_history.push_back({t, m});
        }
        it = applies.erase(it);
      } else ++it;
    }
    std::vector<std::vector<uint8_t>> send;
    if (silent) { out.clear(); state = IDLE; return send; }
    if (state == IDLE && t >= next_cycle) {
      if (offers % 40 == 0) {   // address scan now and then: ping the controller address
        out.push_back({t, make_frame(ctrl, 0x10, {0x02, 'P', 'i', 'n', 'g'})});
        pings_sent++;
        next_cycle = t + 30;
        offers++;   // count the slot so the next one is a token offer
      } else {
        out.push_back({t, make_frame(ctrl, 0x10, {0x04})});
        offers++;
        state = OFFERED;
        state_ms = t;
      }
    } else if (state == OFFERED && t - state_ms > 60) {
      state = IDLE; next_cycle = t + cycle_ms;               // controller didn't take it
    } else if (state == CTRL_TOKEN && t - state_ms > 300) {
      state = IDLE; next_cycle = t + cycle_ms;               // controller went quiet holding it
    }
    for (auto it = out.begin(); it != out.end();) {
      if (it->first <= t) { send.push_back(it->second); it = out.erase(it); } else ++it;
    }
    return send;
  }
};

// ---------------------------------------------------------------------------------------------
struct FakeScreen {
  uint8_t addr = 0x12;
  std::vector<uint16_t> read_keys = {0x0020, 0x0120, 0x0720, 0x1200, 0x1400, 0x01E0};
  std::deque<std::vector<uint8_t>> writes_to_send;   // payloads after the 0x40 byte
  uint32_t accept_ms = 20, gap_ms = 8;
  bool silent = false;
  uint32_t offers_seen = 0, accepts = 0, pings_seen = 0, pings_answered = 0, reads_answered = 0, acks = 0;
  std::map<uint16_t, std::vector<uint8_t>> seen;      // last value served for each key
  std::vector<std::pair<uint32_t, std::vector<uint8_t>>> out;
  enum { IDLE, ACCEPTING, WAIT_REPLY, RETURNING } state = IDLE;
  uint32_t state_ms = 0;
  Parser parser;

  void on_frame(const Frame &f, uint32_t t) {
    if (f.target == addr && !f.payload.empty() && f.payload[0] == 0x02) pings_seen++;
    if (silent || f.target != addr || f.payload.empty()) return;
    const auto &p = f.payload;
    switch (p[0]) {
      case 0x02:
        out.push_back({t + 5, make_frame(0x10, addr, {0x03, 'P', 'i', 'n', 'g'})});
        pings_answered++;
        break;
      case 0x04:
        offers_seen++;
        if (state != IDLE && t - state_ms < 400) break;
        accepts++;
        out.push_back({t + accept_ms, make_frame(0x10, addr, {0x05})});
        if (!writes_to_send.empty()) {
          std::vector<uint8_t> pl = {0x40};
          pl.insert(pl.end(), writes_to_send.front().begin(), writes_to_send.front().end());
          writes_to_send.pop_front();
          out.push_back({t + accept_ms + gap_ms, make_frame(0x10, addr, pl)});
        } else {
          std::vector<uint8_t> pl = {0x20};
          for (uint16_t k : read_keys) { pl.push_back((uint8_t) (k >> 8)); pl.push_back((uint8_t) k); }
          out.push_back({t + accept_ms + gap_ms, make_frame(0x10, addr, pl)});
        }
        state = WAIT_REPLY;
        state_ms = t;
        break;
      case 0x21: {
        if (state != WAIT_REPLY) break;
        reads_answered++;
        size_t i = 1;
        while (i + 3 <= p.size()) {
          uint16_t k = (uint16_t(p[i]) << 8) | p[i + 1];
          uint8_t n = p[i + 2];
          if (i + 3 + n > p.size()) break;
          seen[k] = std::vector<uint8_t>(p.begin() + i + 3, p.begin() + i + 3 + n);
          i += 3 + n;
        }
        out.push_back({t + gap_ms, make_frame(0x10, addr, {0x04})});
        state = RETURNING; state_ms = t;
        break;
      }
      case 0x41:
        if (state != WAIT_REPLY) break;
        acks++;
        out.push_back({t + gap_ms, make_frame(0x10, addr, {0x04})});
        state = RETURNING; state_ms = t;
        break;
      case 0x05:
        state = IDLE; state_ms = t;
        break;
      default: break;
    }
  }
  std::vector<std::vector<uint8_t>> step(uint32_t t) {
    std::vector<std::vector<uint8_t>> send;
    if (silent) { out.clear(); return send; }
    if (state != IDLE && t - state_ms > 1000) state = IDLE;
    for (auto it = out.begin(); it != out.end();) {
      if (it->first <= t) { send.push_back(it->second); it = out.erase(it); } else ++it;
    }
    return send;
  }
};

// The proxy with its protected state readable by tests.
struct TestProxy : BroanErvProxy {
  using BroanErvProxy::bus_a_chk_err_;
  using BroanErvProxy::bus_a_initial_sweep_done_;
  using BroanErvProxy::bus_a_write_queue_;
  using BroanErvProxy::bus_b_cycles_;
  using BroanErvProxy::load_last_mode_;
  using BroanErvProxy::regs_;
  using BroanErvProxy::write_retries_;
  using BroanErvProxy::writes_dropped_;
  bool cached(uint16_t k, std::vector<uint8_t> *v = nullptr) const {
    auto it = regs_.find(k);
    if (it == regs_.end()) return false;
    if (v) *v = it->second.value;
    return true;
  }
};

// ---------------------------------------------------------------------------------------------
struct Rig {
  TestProxy p;
  esphome::uart::UARTComponent ua, ub;
  esphome::sensor::Sensor s_wall_t, s_wall_h, s_erv_t, s_sup, s_exh, s_fdays, s_flife;
  FakeErv erv;
  FakeScreen scr;
  Wire to_erv, to_scr, to_pa, to_pb;
  bool relays = false;
  uint32_t collisions_b = 0;          // a frame started on Bus B while the other side was still sending
  // YAML glue state
  bool boot_done = false, bypass = false, ota = false;
  bool nest_in_charge = false, call = false, defrost = false, missed_edge = false;
  float intake_c = NAN;              // what the 10 s tick feeds the Nest controller (NAN = use the ERV's)
  ErvCommWatchdog wd;
  NestVentController nest;
  uint32_t t_boot, next_wd, next_nest, nest_edge_at = 0;
  std::vector<std::pair<uint32_t, int>> wd_actions;

  Rig() {
    p.set_uart_erv(&ua); p.set_uart_wall(&ub);
    p.set_wall_temp_sensor(&s_wall_t); p.set_wall_humidity_sensor(&s_wall_h); p.set_erv_temp_sensor(&s_erv_t);
    p.set_supply_cfm_sensor(&s_sup); p.set_exhaust_cfm_sensor(&s_exh); p.set_filter_days_sensor(&s_fdays);
    p.set_filter_life_sensor(&s_flife);
    sim::on_delay = [this]() { this->devices(); };
    p.setup();
    t_boot = now; next_wd = now + 1000; next_nest = now + 10000;
    erv.next_cycle = now + 20;
  }
  ~Rig() { sim::on_delay = nullptr; }

  // Move bytes: devices <-> wires <-> proxy UARTs, through the relays.
  void devices() {
    const uint32_t t = now;
    to_erv.deliver(t, [&](uint8_t b) { erv.parser.feed(b, [&](const Frame &f) { erv.on_frame(f, t); }); });
    to_scr.deliver(t, [&](uint8_t b) { scr.parser.feed(b, [&](const Frame &f) { scr.on_frame(f, t); }); });
    to_pa.deliver(t, [&](uint8_t b) { ua.rx.push_back(b); });
    to_pb.deliver(t, [&](uint8_t b) { ub.rx.push_back(b); });
    for (auto &f : erv.step(t)) (relays ? to_pa : to_scr).send(f, t);
    for (auto &f : scr.step(t)) {
      if (relays) {
        if (to_scr.busy(t)) collisions_b++;
        to_pb.send(f, t);
      } else {
        to_erv.send(f, t);
      }
    }
  }
  void proxy_tx() {
    if (!ua.tx.empty()) { if (relays) to_erv.send(ua.tx, now); ua.tx.clear(); }
    if (!ub.tx.empty()) {
      if (relays) { if (to_pb.busy(now)) collisions_b++; to_scr.send(ub.tx, now); }
      ub.tx.clear();
    }
  }
  // YAML scripts
  void link_down() { p.quiesce_for_disconnect(150); relays = false; p.set_link_active(false); }
  void link_up() { relays = true; p.set_link_active(true); }
  void nest_apply(bool edge) {
    if (!boot_done) return;
    if (!nest_in_charge) { missed_edge = false; return; }
    if (!p.is_link_active()) { if (edge) missed_edge = true; return; }
    const uint8_t mode = p.mode_known() ? p.get_selected_mode_byte() : 0;
    const uint8_t target = nest.decide(now, call, edge || missed_edge, mode, defrost);
    missed_edge = false;
    if (target != 0) p.write_mode_from_ha(target);
  }
  void set_call(bool on) { call = on; nest_edge_at = now + 2000; }   // 2 s delayed_on/off filter
  void set_bypass(bool on) {
    bypass = on;
    if (on) link_down();
    else if (boot_done) { link_up(); nest_edge_at = now + 10000; }
  }
  void step() {
    now++;
    devices();
    p.loop();
    proxy_tx();
    if (!boot_done && now - t_boot >= 5000) {
      boot_done = true;
      if (!bypass) { link_up(); nest_edge_at = now + 10000; }
    }
    if (nest_edge_at && now >= nest_edge_at) { nest_edge_at = 0; nest_apply(true); }
    if (now >= next_wd) {
      next_wd += 1000;
      const bool wanted = boot_done && !bypass && !ota;
      auto a = wd.tick(now, wanted, p.is_link_active(), p.erv_comm_fault(), p.erv_comm_ok());
      if (a != ErvCommWatchdog::NONE) wd_actions.push_back({now, (int) a});
      if (a == ErvCommWatchdog::DROP) link_down();
      else if (a == ErvCommWatchdog::RETRY) link_up();
      else if (a == ErvCommWatchdog::RECOVERED) nest_apply(true);
    }
    if (now >= next_nest) {
      next_nest += 10000;
      if (!p.is_link_active()) nest.observe(now, NAN, NAN, NAN);
      else {
        float sup = s_sup.state, exh = s_exh.state;
        float t = std::isnan(intake_c) ? s_erv_t.state : intake_c;
        nest.observe(now, t, sup, exh);
      }
      nest_apply(false);
    }
  }
  void run(uint32_t ms) { for (uint32_t i = 0; i < ms; i++) step(); }
  template <typename F> bool run_until(uint32_t max_ms, F &&cond) {
    for (uint32_t i = 0; i < max_ms; i++) { step(); if (cond()) return true; }
    return false;
  }
  void boot() { run(5000); run_until(10000, [&] { return p.erv_comm_ok(); }); }
};
}  // namespace sim
