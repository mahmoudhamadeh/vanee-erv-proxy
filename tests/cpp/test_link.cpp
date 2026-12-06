// The whole box: proxy + relays + watchdog + "Nest in charge", mirroring the YAML glue.
#include "harness.h"
using namespace sim;

int main() {
  section("Boot");
  {
    Rig r;
    r.run(4 * S);
    CHECK(!r.relays && r.scr.reads_answered > 20, "first 5 s: relays off, the screen talks to the ERV directly");
    r.run(1 * S + 10);
    CHECK(r.relays, "5 s after boot the relays close");
    r.run(30 * S);
    CHECK(r.s_erv_t.publishes > 0 && std::fabs(r.s_erv_t.state - 2.0f) < 0.01f, "ERV temperature reaches HA (the ERV's value)");
    CHECK(r.s_wall_h.publishes == 0, "room humidity not published until the screen has written one (no built-in value)");
    CHECK(r.wd_actions.empty(), "watchdog quiet with a healthy ERV");
  }

  section("Bypass switch");
  {
    Rig r; r.boot(); r.run(3 * S);
    size_t w0 = log_lines.size();
    r.set_bypass(true);
    CHECK(!r.relays && !r.p.is_link_active(), "bypass ON: relays off, proxy off the buses");
    CHECK(log_count("Buses quiet after", w0) == 1, "...after waiting for a gap between frames");
    CHECK(std::isnan(r.s_erv_t.state) && std::isnan(r.s_sup.state) && std::isnan(r.s_exh.state),
          "bypass ON: ERV telemetry shows unknown instead of frozen values");
    const uint32_t n0 = r.scr.reads_answered;
    r.erv.regs[0x0020] = {LOW}; r.erv.regs[0x0120] = {LOW};      // the screen user changes mode meanwhile
    r.run(5 * S);
    CHECK(r.scr.reads_answered > n0 + 20 && r.scr.seen[0x0020][0] == LOW, "while bypassed the screen reads the ERV directly");
    w0 = log_lines.size();
    r.p.write_mode_from_ha(HIGH);
    CHECK(log_count("ignored", w0) >= 1 && r.p.bus_a_write_queue_.empty(), "HA command while bypassed: refused (logged)");
    r.run(60 * S);
    CHECK(r.wd_actions.empty(), "no watchdog retries while the bypass switch is on");
    r.set_bypass(false);
    CHECK(r.relays && !r.p.mode_known(), "bypass OFF: relays on, old cache not trusted");
    r.run_until(3 * S, [&] { return r.p.erv_comm_ok(); });
    r.run(1 * S);
    CHECK(r.p.get_selected_mode_byte() == LOW && r.scr.seen[0x0020][0] == LOW,
          "after the bypass the proxy re-reads the ERV: the screen's change (LOW) is kept, not overwritten");
    CHECK(r.erv.mode() == LOW, "...and nothing stale was written to the ERV");
    r.run(11 * S);
    CHECK(!std::isnan(r.s_erv_t.state) && !std::isnan(r.s_sup.state), "after the bypass, ERV telemetry comes back");
  }

  section("Dead ERV: fail-safe and recovery");
  {
    Rig r; r.boot(); r.run(3 * S);
    r.erv.silent = true;
    bool dropped = r.run_until(7 * S, [&] { return !r.relays; });
    CHECK(dropped, "ERV silent -> relays dropped within 6 s");
    r.run(30 * S);
    CHECK(!r.relays, "...and they stay off until the retry");
    r.erv.silent = false;
    uint32_t t0 = now;
    bool back = r.run_until(60 * S, [&] { return r.relays; });
    CHECK(back && now - t0 >= 25 * S, "retry about 1 min after the drop");
    bool ok = r.run_until(5 * S, [&] { return r.p.erv_comm_ok(); });
    r.run(2 * S);
    CHECK(ok && !r.wd_actions.empty() && r.wd_actions.back().second == (int) ErvCommWatchdog::RECOVERED, "ERV answering again -> RECOVERED");
  }
  {
    Rig r;
    r.erv.silent = true;                // dead from power-up
    r.run(5 * S + 7 * S);
    CHECK(!r.relays, "ERV dead at boot: relays closed at 5 s, dropped again after the 5 s check");
    CHECK(r.scr.reads_answered == 0 || r.scr.seen.count(0x0020) == 0 || r.scr.seen[0x0020][0] != INTERMITTENT,
          "the screen is never served built-in values");
  }

  section("Nest in charge, end to end");
  {
    Rig r; r.nest_in_charge = true; r.boot(); r.run(12 * S);
    CHECK(r.erv.mode() == STANDBY, "no call: ERV in Standby");
    r.set_call(true);
    bool med = r.run_until(10 * S, [&] { return r.erv.mode() == MED; });
    CHECK(med, "Nest call ON -> ERV Continuous MED within seconds (outdoor not known yet)");
    r.intake_c = 8.0f;
    bool high = r.run_until(4 * M, [&] { return r.erv.mode() == HIGH; });
    CHECK(high, "fans running 2 min, 8 C outdoors -> HIGH");
    r.set_call(false);
    bool stby = r.run_until(10 * S, [&] { return r.erv.mode() == STANDBY; });
    CHECK(stby, "call OFF -> Standby");
  }
  {
    Rig r; r.nest_in_charge = true; r.boot(); r.run(12 * S);
    r.erv.lose_write_frames = 3;       // the whole first command is lost
    r.set_call(true);
    bool med = r.run_until(40 * S, [&] { return r.erv.mode() == MED; });
    CHECK(med && r.p.writes_dropped_ >= 1, "call ON whose write is lost 3 times -> the controller sends it again and the ERV gets there");
  }
  {
    Rig r; r.nest_in_charge = true; r.boot(); r.run(12 * S);
    r.set_bypass(true);
    r.set_call(true);
    r.run(5 * S);
    CHECK(r.erv.mode() == STANDBY, "call ON while bypassed: nothing written (proxy off the bus)");
    r.set_bypass(false);
    bool med = r.run_until(20 * S, [&] { return r.erv.mode() == MED; });
    CHECK(med, "...applied once the proxy is back on the bus");
  }
  {
    Rig r; r.nest_in_charge = true; r.boot(); r.run(12 * S);
    r.p.write_mode_from_ha(TURBO);
    r.run(3 * S);
    r.set_call(true);
    r.run(30 * S);
    CHECK(r.erv.mode() == TURBO, "call ON during a user Turbo: Turbo is not interrupted");
    r.p.write_mode_from_ha(SMART);
    bool med = r.run_until(20 * S, [&] { return r.erv.mode() == MED; });
    CHECK(med, "...the call is applied when Turbo ends");
  }
  return finish("Link, bypass, watchdog and Nest end to end");
}
