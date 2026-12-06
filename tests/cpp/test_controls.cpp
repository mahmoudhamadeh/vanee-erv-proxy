// Native select and number controls: publishing the ERV's values and sending HA's changes.
#include "harness.h"
using namespace sim;
using esphome::broan_erv_proxy::ErvControl;
using esphome::broan_erv_proxy::ErvNumber;
using esphome::broan_erv_proxy::ErvSelect;

struct Controls {
  ErvSelect mode, humidity;
  ErvNumber fan, minutes, setpoint, turbo;
  void attach(BroanErvProxy &p) {
    mode.set_parent(&p, ErvControl::MODE);
    humidity.set_parent(&p, ErvControl::HUMIDITY_CONTROL);
    fan.set_parent(&p, ErvControl::FAN_SPEED);
    minutes.set_parent(&p, ErvControl::INTERMITTENT_MINUTES);
    setpoint.set_parent(&p, ErvControl::HUMIDITY_SETPOINT);
    turbo.set_parent(&p, ErvControl::TURBO_HOURS);
    p.set_mode_select(&mode);
    p.set_humidity_control_select(&humidity);
    p.set_fan_speed_number(&fan);
    p.set_intermittent_minutes_number(&minutes);
    p.set_humidity_setpoint_number(&setpoint);
    p.set_turbo_hours_number(&turbo);
  }
};

int main() {
  section("Publishing");
  {
    Rig r; Controls c; c.attach(r.p);
    r.run(5100);
    CHECK(c.mode.publishes == 0 && c.minutes.publishes == 0, "nothing is published before the ERV has been read");
    r.boot(); r.run(1 * S);
    CHECK(c.mode.state == "Standby (OFF)", "operating mode comes from the ERV");
    CHECK(c.humidity.state == "Off", "humidity control comes from the ERV");
    CHECK(c.minutes.state == 20.0f && c.setpoint.state == 40.0f, "intermittent minutes and humidity setpoint come from the ERV");
    const int n = c.mode.publishes + c.minutes.publishes;
    r.run(10 * S);
    CHECK(c.mode.publishes + c.minutes.publishes == n, "unchanged values are not published again");
  }

  section("Changes from HA");
  {
    Rig r; Controls c; c.attach(r.p); r.boot(); r.run(1 * S);
    const size_t w0 = log_lines.size();
    c.mode.user_select("Continuous (LOW)");
    c.mode.user_select("Continuous (HIGH)");
    r.run(300);
    CHECK(r.erv.mode() == STANDBY, "a mode choice waits 400 ms (only the last of quick choices is sent)");
    r.run(3 * S);
    CHECK(r.erv.mode() == HIGH && c.mode.state == "Continuous (HIGH)", "...then the ERV and the select show HIGH");
    std::vector<uint8_t> v120; r.p.cached(0x0120, &v120);
    CHECK(v120 == std::vector<uint8_t>{0x00} && log_count("kept 0x0120", w0) == 0,
          "0x0120 is not predicted on a mode write (stays 00, no 'ERV kept' warning)");
    c.fan.user_set(1);
    r.run(3 * S);
    CHECK(r.erv.mode() == LOW && c.fan.state == 1.0f, "fan speed 1 in Continuous: the ERV goes to Continuous LOW");
    c.minutes.user_set(30);
    r.run(3 * S);
    CHECK(c.minutes.state == 30.0f, "intermittent minutes change reaches the ERV and comes back");
    c.humidity.user_select("Dehumidify");
    r.run(3 * S);
    CHECK(c.humidity.state == "Dehumidify", "humidity control change reaches the ERV and comes back");
  }

  section("Fan speed where the ERV picks it");
  {
    Rig r; Controls c; c.attach(r.p); r.boot(); r.run(1 * S);
    c.mode.user_select("SMART / Auto");
    r.run(3 * S);
    const float before = c.fan.state;
    c.fan.user_set(3);
    r.run(450);
    CHECK(std::isnan(c.fan.state), "in SMART a speed change is refused: the slider shows unknown first...");
    r.run(1 * S);
    CHECK(c.fan.state == before && r.erv.mode() == SMART, "...then snaps back to the real speed, ERV unchanged");
  }
  return finish("Controls");
}
