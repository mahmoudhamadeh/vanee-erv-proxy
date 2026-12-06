// Bus A: the proxy as the ERV's only controller (address 0x12), against the simulated ERV.
#include "harness.h"
using namespace sim;

static bool frame_has_key(const std::vector<uint8_t> &pl, uint16_t key) {
  size_t i = 1;
  while (i + 3 <= pl.size()) {
    uint16_t k = (uint16_t(pl[i]) << 8) | pl[i + 1];
    if (k == key) return true;
    i += 3 + pl[i + 2];
  }
  return false;
}
static std::vector<uint16_t> frame_keys(const std::vector<uint8_t> &pl) {
  std::vector<uint16_t> ks;
  size_t i = 1;
  while (i + 3 <= pl.size()) { ks.push_back((uint16_t(pl[i]) << 8) | pl[i + 1]); i += 3 + pl[i + 2]; }
  return ks;
}

int main() {
  section("Joining the bus");
  {
    Rig r;
    r.run(5000);
    CHECK(r.p.is_link_active() && r.relays, "5 s after boot the relays close and the link is up");
    CHECK(!r.p.mode_known(), "right after link up the mode is not known (built-in value not trusted)");
    CHECK(r.p.get_current_mode_byte() == 0 && r.p.get_selected_mode_byte() == 0 && !r.p.fan_speed_adjustable(),
          "...and the mode byte reads 0 (unknown), not the built-in Intermittent");
    size_t w_unknown = log_lines.size();
    r.p.write_fan_speed_from_ha(3);
    CHECK(r.p.bus_a_write_queue_.empty() && log_count("ignoring", w_unknown) >= 1,
          "a fan-speed command while the mode is unknown changes nothing");
    bool ok = r.run_until(5000, [&] { return r.p.erv_comm_ok(); });
    CHECK(ok, "first full read of the ERV completes");
    CHECK(r.p.mode_known() && r.p.get_selected_mode_byte() == STANDBY, "mode then comes from the ERV (Standby), not the built-in Intermittent");
    r.run(60 * S);
    CHECK(r.erv.accepts >= r.erv.offers * 9 / 10 - 2, "the proxy takes nearly every token the ERV offers");
    CHECK(r.p.bus_a_chk_err_ == 0 && r.erv.parser.bad_checksums == 0, "no checksum errors either way in 1 min");
    size_t hb = 0;
    for (auto &pl : r.erv.write_payloads) if (pl.size() == 4 && pl[1] == 0x00 && pl[2] == 0x50) hb++;
    CHECK(hb >= 5 && hb <= 8, "heartbeat write (0x0050) about every 10 s");
    bool other_writes = false;
    for (auto &pl : r.erv.write_payloads) if (!(pl.size() == 4 && pl[2] == 0x50)) other_writes = true;
    CHECK(!other_writes, "the proxy writes nothing else on its own");
  }

  section("Writes from Home Assistant");
  {
    Rig r; r.boot(); r.run(2 * S);
    r.p.write_mode_from_ha(MED);
    bool got = r.run_until(3 * S, [&] { return r.erv.mode() == MED; });
    CHECK(got, "HA picks Continuous MED -> the ERV is in MED");
    r.run(2 * S);
    CHECK(r.p.get_selected_mode_byte() == MED && r.p.get_fan_speed_level() == 2, "cache and fan speed follow (MED = level 2)");
    r.erv.write_payloads.clear();
    r.p.write_mode_from_ha(INTERMITTENT);
    r.run(3 * S);
    std::vector<std::vector<uint8_t>> cmd;
    for (auto &pl : r.erv.write_payloads) if (!(pl.size() == 4 && pl[2] == 0x50)) cmd.push_back(pl);
    CHECK(cmd.size() == 1 && frame_keys(cmd[0]) == std::vector<uint16_t>({0x0222, 0x0322, 0x0020, 0x0820}),
          "Intermittent = one frame 0222, 0322, 0020, 0820 (same as the screen sends)");
    r.erv.write_payloads.clear();
    r.p.write_fan_speed_from_ha(3);
    r.run(3 * S);
    cmd.clear();
    for (auto &pl : r.erv.write_payloads) if (!(pl.size() == 4 && pl[2] == 0x50)) cmd.push_back(pl);
    CHECK(cmd.size() == 2 && frame_keys(cmd[0]).size() == 4 && frame_keys(cmd[1]) == std::vector<uint16_t>({0x0820}),
          "Intermittent speed = 5 writes, sent as 4 + 1 in order");
    CHECK(r.erv.regs[0x0E22][0] == 0x01, "...0x0E22 = 01 (HIGH)");
  }
  {
    Rig r; r.boot(); r.run(2 * S);
    r.p.write_mode_from_ha(LOW);
    r.p.write_mode_from_ha(MED);
    r.p.write_mode_from_ha(HIGH);   // a dragged slider: same command three times
    r.run(3 * S);
    int mode_frames = 0;
    for (auto &pl : r.erv.write_payloads) if (frame_has_key(pl, 0x0020)) mode_frames++;
    CHECK(mode_frames <= 2 && r.erv.mode() == HIGH, "three quick speed changes are merged; the last one wins");
  }

  section("Lost frames and acks");
  {
    Rig r; r.boot(); r.run(2 * S);
    r.erv.lose_write_frames = 1;
    uint32_t retries0 = r.p.write_retries_;
    r.p.write_mode_from_ha(HIGH);
    bool got = r.run_until(3 * S, [&] { return r.erv.mode() == HIGH; });
    CHECK(got && r.p.write_retries_ == retries0 + 1, "write frame lost on the wire -> resent once, ERV in HIGH");
  }
  {
    Rig r; r.boot(); r.run(2 * S);
    r.erv.lose_acks = 1;
    r.p.write_mode_from_ha(LOW);
    r.run(3 * S);
    int frames = 0;
    for (auto &pl : r.erv.write_payloads) if (frame_has_key(pl, 0x0020)) frames++;
    CHECK(r.erv.mode() == LOW && frames == 2, "ack lost -> same frame resent (harmless repeat), ERV in LOW");
    CHECK(r.p.bus_a_write_queue_.empty(), "...and the queue is empty afterwards");
  }
  {
    Rig r; r.boot(); r.run(2 * S);
    r.erv.lose_write_frames = 3;
    uint32_t dropped0 = r.p.writes_dropped_;
    size_t w0 = log_lines.size();
    r.p.write_mode_from_ha(HIGH);
    r.run(4 * S);
    CHECK(r.p.writes_dropped_ == dropped0 + 1 && log_count("Write dropped", w0) == 1, "3 lost tries -> command dropped with a warning");
    r.run(3 * S);
    CHECK(r.p.get_selected_mode_byte() == STANDBY, "...the cache goes back to what the ERV reports (Standby)");
  }
  {
    Rig r; r.boot(); r.run(2 * S);
    r.erv.ignore_mode_writes = true;   // acks, but keeps its mode
    size_t w0 = log_lines.size();
    r.p.write_mode_from_ha(HIGH);
    r.run(500);
    CHECK(r.p.get_selected_mode_byte() == HIGH, "just after the write the proxy shows the new mode (write guard)");
    r.run(4 * S);
    CHECK(r.p.get_selected_mode_byte() == STANDBY && log_count("instead of the value written", w0) >= 1,
          "ERV never applies it -> after the guard deadline the ERV's value wins, with a warning");
  }

  section("Bad data and a dead ERV");
  {
    Rig r; r.boot(); r.run(2 * S);
    r.erv.corrupt_replies = 3;
    uint32_t e0 = r.p.bus_a_chk_err_;
    r.run(2 * S);
    CHECK(r.p.bus_a_chk_err_ == e0 + 3, "3 replies with bad checksums are counted and ignored");
    CHECK(r.p.erv_comm_ok() && !r.p.erv_comm_fault(), "...and the link stays healthy");
  }
  {
    Rig r; r.boot(); r.run(2 * S);
    r.erv.silent = true;
    uint32_t t0 = now;
    bool fault = r.run_until(8 * S, [&] { return r.p.erv_comm_fault(); });
    CHECK(fault && now - t0 >= 4800 && now - t0 <= 5 * S + 50, "ERV silent -> fault 5 s after its last frame");
    bool down = r.run_until(2 * S, [&] { return !r.p.is_link_active(); });
    CHECK(down && !r.relays, "...the watchdog drops the relays within 1 s (screen <-> ERV direct)");
    size_t w0 = log_lines.size();
    r.p.write_mode_from_ha(HIGH);
    CHECK(r.p.bus_a_write_queue_.empty() && log_count("ignored", w0) >= 1, "a command while off the bus is refused, not queued for later");
  }
  {
    Rig r; r.boot(); r.run(2 * S);
    r.ota = true;                      // hold the watchdog off, so the link stays up through the silence
    r.erv.silent = true;               // dead before the command reaches it
    size_t w0 = log_lines.size();
    r.p.write_mode_from_ha(HIGH);
    r.run(6 * S);
    r.erv.silent = false;
    r.run(10 * S);
    CHECK(log_count("waited 5 s", w0) == 1 && r.erv.mode() != HIGH,
          "a command that could not be sent for 5 s is dropped, not sent late when the ERV returns");
  }
  return finish("Bus A");
}
