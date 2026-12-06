// Bus B: the proxy impersonating the ERV (address 0x10) to the VTTOUCHW wall screen.
#include "harness.h"
using namespace sim;

int main() {
  section("Serving the screen");
  {
    Rig r;
    r.erv.regs[0x0020] = {SMART}; r.erv.regs[0x0120] = {SMART};
    r.run(5000);                                     // relays close
    const uint32_t up = now;
    const uint32_t reads_at_up = r.scr.reads_answered;
    r.scr.seen.clear();
    r.run_until(3 * S, [&] { return r.scr.reads_answered > reads_at_up; });
    CHECK(r.p.bus_a_initial_sweep_done_, "the screen gets its first answer only after the ERV has been read");
    CHECK(r.scr.seen.count(0x0020) && r.scr.seen[0x0020][0] == SMART,
          "first value the screen sees is the ERV's real mode (SMART), never the built-in Intermittent");
    CHECK(now - up < 1500, "...and it comes within 1.5 s of link up");
    r.run(60 * S);
    CHECK(r.scr.reads_answered > 300, "screen keeps reading every turn for a minute");
    const float acc = r.p.take_token_accept_max_ms();
    CHECK(!std::isnan(acc) && acc >= 0.0f && acc < 250.0f, "token-accept time is measured (slowest accept, ms)");
    CHECK(std::isnan(r.p.take_token_accept_max_ms()), "...and resets when read (unknown until the next accept)");
    CHECK(r.collisions_b == 0, "no collisions on Bus B (the proxy never talks over the screen)");
    CHECK(r.scr.parser.bad_checksums == 0, "no checksum errors at the screen");
    std::vector<uint8_t> v; r.p.cached(0x1200, &v);
    CHECK(r.scr.seen[0x1200] == r.erv.regs[0x1200], "values served match the ERV (0x1200)");
  }

  section("Screen writes go to the ERV");
  {
    Rig r; r.boot(); r.run(2 * S);
    const uint32_t acks0 = r.scr.acks;
    r.scr.writes_to_send.push_back({0x00, 0x20, 0x01, HIGH, 0x08, 0x20, 0x01, 0x00});   // 0020=0A, 0820=00
    bool acked = r.run_until(2 * S, [&] { return r.scr.acks > acks0; });
    CHECK(acked, "screen picks Continuous HIGH -> the proxy acks it at once");
    bool erv = r.run_until(3 * S, [&] { return r.erv.mode() == HIGH; });
    CHECK(erv, "...and the ERV is in HIGH shortly after");
    r.run(2 * S);
    CHECK(r.scr.seen[0x0020][0] == HIGH, "the screen reads HIGH back (no flicker to the old mode)");
  }
  {
    Rig r; r.boot(); r.run(2 * S);
    // room humidity / temperature are written by the screen: 0x0450 and 0x0550 (floats)
    auto f = FakeErv::f32(47.5f), g = FakeErv::f32(21.0f);
    std::vector<uint8_t> w = {0x04, 0x50, 0x04}; w.insert(w.end(), f.begin(), f.end());
    w.push_back(0x05); w.push_back(0x50); w.push_back(0x04); w.insert(w.end(), g.begin(), g.end());
    r.scr.writes_to_send.push_back(w);
    r.run(12 * S);
    CHECK(std::fabs(r.s_wall_h.state - 47.5f) < 0.01f && std::fabs(r.s_wall_t.state - 21.0f) < 0.01f,
          "room humidity and temperature written by the screen reach HA");
  }

  section("Cache misses");
  {
    Rig r; r.boot(); r.run(2 * S);
    r.erv.regs[0x0B21] = {0x5A};   // a register the proxy has never polled
    r.scr.read_keys = {0x0020, 0x0B21};
    const uint32_t n0 = r.scr.reads_answered;
    size_t w0 = log_lines.size();
    r.run_until(2 * S, [&] { return r.scr.reads_answered > n0 + 1; });   // +1: a request may already be in flight
    CHECK(log_count("Cache miss on unknown reg 0x0B21", w0) == 1 && r.scr.seen.count(0x0B21) && r.scr.seen[0x0B21][0] == 0x5A && r.scr.seen[0x0B21][0] == 0x5A,
          "unknown register: the reply is held until the ERV has been asked, then served with the real value");
    r.run(5 * S);
    CHECK(r.scr.seen[0x0B21][0] == 0x5A, "...and keeps being served");
  }

  section("Finding the screen again");
  {
    Rig r; r.boot(); r.run(2 * S);
    const uint32_t pings0 = r.scr.pings_seen;
    r.scr.silent = true;
    size_t w0 = log_lines.size();
    r.run(3 * S);
    r.scr.silent = false;
    CHECK(r.scr.pings_seen > pings0, "screen silent: after 3 missed token offers the proxy pings for it");
    const uint32_t reads0 = r.scr.reads_answered;
    r.run(3 * S);
    CHECK(r.scr.reads_answered > reads0, "...and serves it again once it answers");
    CHECK(r.p.erv_comm_ok(), "Bus A is unaffected meanwhile");
    (void) w0;
  }
  {
    Rig r; r.boot();
    r.scr.accept_ms = 120;   // a slow screen (still inside the 250 ms window)
    const uint32_t n0 = r.scr.reads_answered;
    r.run(20 * S);
    CHECK(r.scr.reads_answered - n0 > 40 && r.collisions_b == 0, "slow token accept (120 ms): served, no collisions");
  }
  return finish("Bus B");
}
