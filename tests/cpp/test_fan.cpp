// Native fan: what it shows, and how HA / Matter requests turn into ERV modes.
#include "harness.h"
using namespace sim;
using esphome::broan_erv_proxy::ErvFan;

constexpr uint8_t AWAY = 0x0F;

// The proxy, the fake ERV starting in `mode`, and the fan. `saved` = last normal mode in flash (0 = none).
struct FanRig {
  Rig r;
  ErvFan fan;
  explicit FanRig(uint8_t mode, uint8_t saved = 0, bool boot = true) {
    esphome::sim_flash.clear();
    if (saved != 0) esphome::global_preferences->make_preference<uint8_t>(0x45525631).save(&saved);
    r.erv.regs[0x0020] = {mode}; r.erv.regs[0x0220] = {mode}; r.erv.regs[0x0720] = {FakeErv::fan_state(mode)};
    fan.set_parent(&r.p);
    r.p.set_fan(&fan);
    r.p.load_last_mode_();
    if (boot) { r.boot(); r.run(1 * S); }
  }
  void settle() { r.run(3 * S); }
  uint8_t erv() const { return r.erv.mode(); }
};

int main() {
  section("What the fan shows");
  {
    FanRig f(HIGH, 0, false);
    f.r.run(5050);
    CHECK(f.fan.publishes == 0, "nothing is published before the ERV has been read");
    f.r.boot(); f.r.run(1 * S);
    CHECK(f.fan.state && f.fan.speed == 100 && f.fan.preset.empty(), "Continuous HIGH: on, 100 %, no preset");
    const int n = f.fan.publishes;
    f.r.run(10 * S);
    CHECK(f.fan.publishes == n, "an unchanged state is not published again");
    f.r.p.write_mode_from_ha(MED); f.settle();
    CHECK(f.fan.state && f.fan.speed == 66, "Continuous MED: 66 %");
    f.r.p.write_mode_from_ha(LOW); f.settle();
    CHECK(f.fan.speed == 33, "Continuous LOW: 33 %");
    f.r.p.write_mode_from_ha(SMART); f.settle();
    CHECK(f.fan.preset == "auto", "SMART: preset auto");
    f.r.p.write_mode_from_ha(TURBO); f.settle();
    CHECK(f.fan.preset == "turbo" && f.fan.speed == 100, "Turbo: preset turbo, 100 %");
    f.r.p.write_mode_from_ha(AWAY); f.settle();
    CHECK(f.fan.preset == "away", "Away: preset away");
    f.r.p.write_mode_from_ha(INTERMITTENT); f.settle();
    CHECK(f.fan.preset == "intermittent" && f.fan.speed == 66, "Intermittent: its own speed (MED = 66 %)");
    f.r.p.write_mode_from_ha(STANDBY); f.settle();
    CHECK(!f.fan.state && f.fan.preset.empty() && f.fan.speed == 66, "Standby: off, the last speed is kept");
  }
  {
    FanRig f(STANDBY, HIGH);
    CHECK(!f.fan.state && f.fan.speed == 100, "Standby at boot: the speed comes from the last normal mode");
  }

  section("Speed zones");
  {
    FanRig f(MED);
    f.fan.user_percent(33); f.settle();
    CHECK(f.erv() == LOW, "33 % -> Continuous LOW");
    f.fan.user_percent(34); f.settle();
    CHECK(f.erv() == MED, "34 % -> Continuous MED");
    f.fan.user_percent(67); f.settle();
    CHECK(f.erv() == MED, "67 % (Google's \"medium\") -> Continuous MED");
    f.fan.user_percent(68); f.settle();
    CHECK(f.erv() == HIGH && f.fan.speed == 100, "68 % -> Continuous HIGH, shown as 100 %");
    f.fan.user_percent(1); f.settle();
    CHECK(f.erv() == STANDBY, "1 % -> off");
  }
  {
    FanRig f(LOW);
    f.fan.user_percent(100); f.r.run(100); f.fan.user_percent(50); f.r.run(100); f.fan.user_percent(40);
    f.r.run(300);
    CHECK(f.erv() == LOW, "a dragged slider waits 400 ms");
    f.settle();
    CHECK(f.erv() == MED, "...and only the last position is sent");
  }

  section("Presets and off");
  {
    FanRig f(HIGH);
    f.fan.user_preset("auto"); f.settle();
    CHECK(f.erv() == SMART && f.fan.preset == "auto", "auto -> SMART");
    f.fan.user_percent(66); f.settle();
    CHECK(f.erv() == MED && f.fan.preset.empty(), "a speed while in SMART -> Continuous at that speed");
    f.fan.user_preset("turbo"); f.settle();
    CHECK(f.erv() == TURBO, "turbo -> Turbo");
    f.fan.user_preset("away"); f.settle();
    CHECK(f.erv() == AWAY, "away -> Away");
    f.fan.user_preset("intermittent"); f.settle();
    CHECK(f.erv() == INTERMITTENT, "intermittent -> Intermittent");
    f.fan.user_percent(100); f.settle();
    CHECK(f.erv() == INTERMITTENT && f.r.erv.regs[0x0E22][0] == 0x01, "a speed in Intermittent changes its speed, not the mode");
    f.fan.user_off(); f.settle();
    CHECK(f.erv() == STANDBY && !f.fan.state, "off -> Standby");
  }

  section("Turning on");
  {
    FanRig f(STANDBY, MED);
    f.fan.user_on(); f.settle();
    CHECK(f.erv() == MED, "on -> back to the last normal mode");
    f.fan.user_preset("turbo"); f.settle(); f.fan.user_off(); f.settle(); f.fan.user_on(); f.settle();
    CHECK(f.erv() == MED, "Turbo and Away are not \"normal\": on after them returns to the mode before");
    f.fan.user_on(); f.settle();
    CHECK(f.erv() == MED, "on while already running changes nothing");
  }
  {
    FanRig f(STANDBY);
    f.fan.user_on(); f.settle();
    CHECK(f.erv() == SMART, "on with nothing remembered -> SMART");
  }
  {
    FanRig f(STANDBY, SMART);
    f.fan.user_on(); f.r.run(50); f.fan.user_percent(100); f.settle();
    CHECK(f.erv() == SMART, "on + speed at once, last mode SMART: stays SMART (the ERV picks the speed)");
    f.fan.user_percent(100); f.settle();
    CHECK(f.erv() == HIGH, "...a later speed is a new request: Continuous HIGH");
  }
  {
    FanRig f(STANDBY, SMART);
    f.fan.user_on(); f.r.run(1500); f.fan.user_percent(100); f.settle();
    CHECK(f.erv() == SMART, "on, then the speed 1.5 s later (Matter Hub's slider delay): still one request");
  }
  {
    FanRig f(STANDBY, SMART);
    f.fan.user_on(); f.r.run(8 * S); f.fan.user_percent(100); f.settle();
    CHECK(f.erv() == HIGH, "a speed 8 s after on is a new request");
  }
  {
    FanRig f(STANDBY, INTERMITTENT);
    f.fan.user_percent(33); f.settle();
    CHECK(f.erv() == INTERMITTENT && f.r.erv.regs[0x0E22][0] == 0x00, "speed from off, last mode Intermittent: Intermittent LOW");
  }
  {
    FanRig f(STANDBY, HIGH);
    f.fan.user_percent(33); f.r.run(50); f.fan.user_on(); f.settle();
    CHECK(f.erv() == LOW, "speed followed at once by on: the speed is not lost");
    f.fan.user_percent(100); f.r.run(50); f.fan.user_off(); f.settle();
    CHECK(f.erv() == STANDBY, "off cancels a speed that is still waiting");
  }

  section("Off the bus");
  {
    FanRig f(HIGH);
    f.r.set_bypass(true);
    const int n = f.fan.publishes;
    f.fan.user_off(); f.settle();
    CHECK(f.erv() == HIGH && log_count("Fan command ignored", 0) >= 1, "bypassed: a fan command is refused and logged");
    CHECK(f.fan.publishes == n && f.fan.state, "...and the fan keeps its last state");
    f.r.set_bypass(false); f.r.run(5 * S);
    CHECK(f.erv() == HIGH && f.fan.publishes == n + 1, "after the bypass the real state is published again, nothing stale is sent");
  }

  section("Remembered across a restart");
  {
    {
      FanRig f(HIGH);
      f.fan.user_preset("auto"); f.settle(); f.fan.user_percent(66); f.settle();
    }
    uint8_t saved = 0;
    CHECK(esphome::global_preferences->make_preference<uint8_t>(0x45525631).load(&saved) && saved == MED,
          "the last normal mode is kept in flash");
  }
  return finish("Fan");
}
