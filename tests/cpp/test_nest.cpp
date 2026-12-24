// NestVentController: "Nest in charge" decisions, pure logic (no buses).
// Each block builds a fresh controller and drives it the way the YAML does: observe() every 10 s
// with intake temperature + both airflows, decide() on call edges and on every 10 s tick.
#include "harness.h"
using namespace sim;
using C = NestVentController;

// Feed `ms` of 10 s ticks. The ERV follows every write instantly unless `follow` is false.
// Returns every non-zero decision (mode written) in order.
static std::vector<uint8_t> ticks(C &c, uint32_t &t, uint32_t ms, bool call, uint8_t &mode, float temp, float cfm,
                                  bool follow = true, bool defrost = false) {
  std::vector<uint8_t> out;
  for (uint32_t end = t + ms; t < end;) {
    t += 10 * S;
    c.observe(t, temp, cfm, cfm);
    uint8_t w = c.decide(t, call, false, mode, defrost);
    if (w) { out.push_back(w); if (follow) mode = w; }
  }
  return out;
}

int main() {
  section("Call edges and bands");
  {
    C c; uint8_t mode = STANDBY; uint32_t t = 0;
    CHECK(c.decide(t, true, true, mode, false) == MED, "call ON, outdoor unknown, from Standby -> MED");
  }
  {
    C c; uint32_t t = 0;
    CHECK(c.decide(t, true, true, HIGH, false) == 0, "call ON, outdoor unknown, already Continuous HIGH -> kept (no write)");
    CHECK(c.decide(t, true, true, INTERMITTENT, false) == MED, "call ON, outdoor unknown, from Intermittent -> MED");
  }
  {
    C c; uint8_t mode = STANDBY; uint32_t t = 0;
    mode = c.decide(t, true, true, mode, false);
    auto w = ticks(c, t, 3 * M, true, mode, 8.0f, 80);
    CHECK(!w.empty() && w.back() == HIGH, "8 C learned after 2 min of airflow -> HIGH");
    CHECK(w.size() == 1, "...one correction only");
  }
  {
    C c; uint8_t mode = STANDBY; uint32_t t = 0;
    mode = c.decide(t, true, true, mode, false);
    auto w = ticks(c, t, 3 * M, true, mode, -15.0f, 80);
    CHECK(!w.empty() && w.back() == LOW, "-15 C -> LOW (below -10 C)");
  }
  {
    C c; uint8_t mode = STANDBY; uint32_t t = 0;
    mode = c.decide(t, true, true, mode, false);
    auto w = ticks(c, t, 3 * M, true, mode, 0.0f, 80);
    CHECK(w.empty() && mode == MED, "0 C -> stays MED (between -10 and 5 C)");
    CHECK(c.decide(t + 10 * S, false, true, mode, false) == STANDBY, "call OFF -> Standby");
  }
  {
    C c; uint8_t mode = STANDBY; uint32_t t = 0;
    CHECK(c.decide(t, false, true, mode, false) == 0, "call OFF while already in Standby -> nothing to write");
  }

  section("Outdoor temperature only trusted after 2 min of airflow");
  {
    C c; uint32_t t = 0; uint8_t mode = MED;
    for (int i = 0; i < 30; i++) { t += 10 * S; c.observe(t, 20.0f, 0, 0); }
    CHECK(std::isnan(c.outdoor_c()), "fans stopped for 5 min: no outdoor reading (intake reads warm air in the unit)");
    for (int i = 0; i < 30; i++) { t += 10 * S; c.observe(t, 3.0f, 80, 10); }
    CHECK(std::isnan(c.outdoor_c()), "only one fan above 20 CFM: still no reading");
    uint32_t t0 = t;
    while (std::isnan(c.outdoor_c()) && t < t0 + 5 * M) { t += 10 * S; c.observe(t, 3.0f, 80, 80); }
    CHECK(!std::isnan(c.outdoor_c()) && t - t0 >= 2 * M && t - t0 <= 2 * M + 10 * S, "both fans moving air: reading taken at 2 min");
    t += 10 * S; c.observe(t, NAN, NAN, NAN);
    CHECK(c.outdoor_c() == 3.0f, "proxy off the buses (NAN): last reading kept");
    (void) mode;
  }

  section("Hysteresis and the 5-minute limit");
  {
    C c; uint8_t mode = STANDBY; uint32_t t = 0;
    mode = c.decide(t, true, true, mode, false);
    ticks(c, t, 3 * M, true, mode, 8.0f, 80);   // HIGH
    auto w = ticks(c, t, 10 * M, true, mode, 4.5f, 85);
    CHECK(w.empty() && mode == HIGH, "4.5 C: inside the 1 C hysteresis -> stays HIGH");
    uint32_t med_at = 0;
    for (int i = 0; i < 12 && !med_at; i++) {
      t += 10 * S; c.observe(t, 3.5f, 85, 85);
      if (c.decide(t, true, false, mode, false) == MED) { med_at = t; mode = MED; }
    }
    CHECK(med_at != 0, "3.5 C: below 4 C -> MED");
    uint32_t back_at = 0;
    for (int i = 0; i < 60 && !back_at; i++) {
      t += 10 * S; c.observe(t, 8.0f, 60, 60);
      if (c.decide(t, true, false, mode, false) == HIGH) { back_at = t; mode = HIGH; }
    }
    CHECK(back_at != 0, "back to 8 C right after: HIGH again eventually");
    CHECK(back_at - med_at >= 5 * M && back_at - med_at <= 5 * M + 10 * S,
          "...exactly when 5 min have passed since the MED change (max one change per 5 min)");
  }
  {
    C c; uint8_t mode = STANDBY; uint32_t t = 0;
    mode = c.decide(t, true, true, mode, false);
    ticks(c, t, 3 * M, true, mode, -5.0f, 60);   // MED
    auto w = ticks(c, t, 10 * M, true, mode, -10.5f, 60);
    CHECK(w.empty() && mode == MED, "-10.5 C: inside hysteresis -> stays MED");
    w = ticks(c, t, 1 * M, true, mode, -11.5f, 60);
    CHECK(w.size() == 1 && w[0] == LOW, "-11.5 C -> LOW");
    w = ticks(c, t, 10 * M, true, mode, -9.5f, 40);
    CHECK(w.empty(), "-9.5 C: inside hysteresis -> stays LOW");
    w = ticks(c, t, 1 * M, true, mode, -8.5f, 40);
    CHECK(w.size() == 1 && w[0] == MED, "-8.5 C -> MED");
  }

  section("Fresh reading after a restart");
  {   // 8 C remembered, 8 h idle, -15 C now: the first correction comes at 2 min, straight to LOW
    C c; uint8_t mode = STANDBY; uint32_t t = 0;
    mode = c.decide(t, true, true, mode, false);
    ticks(c, t, 10 * M, true, mode, 8.0f, 85);
    mode = c.decide(t, false, true, mode, false);
    ticks(c, t, 8 * 60 * M, false, mode, 18.0f, 0);
    uint32_t t0 = t;
    uint8_t first = c.decide(t, true, true, mode, false);
    CHECK(first == HIGH, "new call 8 h later starts from the remembered 8 C -> HIGH");
    mode = first;
    uint32_t when = 0; uint8_t got = 0;
    for (int i = 0; i < 60 && !got; i++) {
      t += 10 * S; c.observe(t, -15.0f, 85, 85);
      uint8_t w = c.decide(t, true, false, mode, false);
      if (w) { got = w; when = t - t0; mode = w; }
    }
    CHECK(got == LOW && when >= 2 * M && when <= 2 * M + 10 * S, "fresh -15 C reading -> LOW at 2 min, not after 5");
  }
  {   // reboot during a call: HIGH kept while unknown; -2 C learned -> MED at once; next change waits 5 min
    C c; uint8_t mode = HIGH; uint32_t t = 0;
    CHECK(c.decide(t, true, true, mode, false) == 0, "reboot during a call: running HIGH kept");
    auto w = ticks(c, t, 2 * M + 10 * S, true, mode, -2.0f, 85);
    CHECK(w.size() == 1 && w[0] == MED, "-2 C learned -> MED right away");
    w = ticks(c, t, 2 * M, true, mode, 8.0f, 70);
    CHECK(w.empty(), "...the next change waits the normal 5 min");
    w = ticks(c, t, 4 * M, true, mode, 8.0f, 70);
    CHECK(w.size() == 1 && w[0] == HIGH, "...then HIGH");
  }
  {   // the guess was right: no change, and no free pass left over
    C c; uint8_t mode = HIGH; uint32_t t = 0;
    c.decide(t, true, true, mode, false);
    auto w = ticks(c, t, 3 * M, true, mode, 8.0f, 85);
    CHECK(w.empty(), "8 C learned while HIGH: nothing to change");
    w = ticks(c, t, 1 * M, true, mode, 3.0f, 85);
    CHECK(w.empty(), "drop to 3 C a minute later: waits the 5-min limit (free pass used up)");
  }

  section("Confirmation, resends, manual changes");
  {   // the write is lost: resent every 10 s, 6 tries, then a warning and no more writes
    C c; uint32_t t = 0; uint8_t erv = STANDBY;
    CHECK(c.decide(t, true, true, erv, false) == MED, "call ON -> MED written");
    size_t warn0 = log_count("sending it again");
    auto w = ticks(c, t, 3 * M, true, erv, 0.0f, 0, /*follow=*/false);
    CHECK(w.size() == 6, "ERV never follows: 6 resends");
    CHECK(log_count("sending it again") - warn0 == 6, "...each logged as a resend");
    CHECK(log_count("did not go to") >= 1, "...then a give-up warning");
    w = ticks(c, t, 10 * M, true, erv, 0.0f, 0, false);
    CHECK(w.empty(), "...and nothing more until the next call change");
    CHECK(c.decide(t, false, true, erv, false) == 0, "call OFF while the ERV is (still) in Standby -> nothing to write");
  }
  {   // ERV follows on the second try
    C c; uint32_t t = 0; uint8_t erv = STANDBY;
    c.decide(t, true, true, erv, false);
    t += 10 * S; uint8_t w = c.decide(t, true, false, erv, false);
    CHECK(w == MED, "first resend 10 s later");
    erv = MED;
    t += 5 * S; c.decide(t, true, false, erv, false);
    CHECK(!c.confirmed(), "ERV in MED but only 5 s after the write: not confirmed yet (proxy may show its own prediction)");
    t += 5 * S; c.decide(t, true, false, erv, false);
    CHECK(c.confirmed(), "seen in MED 8 s or more after the write: confirmed");
  }
  {   // a confirmed change, then the user picks SMART by hand: respected until the next edge
    C c; uint32_t t = 0; uint8_t erv = STANDBY;
    erv = c.decide(t, true, true, erv, false);
    t += 10 * S; c.decide(t, true, false, erv, false);
    t += 10 * S; c.decide(t, true, false, erv, false);
    erv = SMART;
    auto w = ticks(c, t, 30 * M, true, erv, 8.0f, 85, false);
    CHECK(w.empty(), "manual SMART during a call is respected (no writes for 30 min)");
    CHECK(c.decide(t, false, true, erv, false) == STANDBY, "...the next call change (OFF) acts again -> Standby");
  }

  section("Defrost, Turbo, unknown mode");
  {
    C c; uint32_t t = 0; uint8_t erv = MED;
    c.decide(t, true, true, erv, false);
    CHECK(c.decide(t + 10 * S, false, true, erv, true) == 0, "call OFF during a defrost -> waits");
    CHECK(c.pending(), "...the change stays pending");
    uint8_t w = 0; uint32_t tt = t + 10 * S;
    for (int i = 0; i < 30 && !w; i++) { tt += 10 * S; w = c.decide(tt, false, false, erv, i < 6); }
    CHECK(w == STANDBY && tt - t <= 2 * M, "defrost ends -> Standby written");
  }
  {
    C c; uint32_t t = 0; uint8_t erv = MED; uint8_t w = 0;
    c.decide(t, true, true, erv, false);
    c.decide(t + 10 * S, false, true, erv, true);
    uint32_t tt = t + 10 * S;
    for (int i = 0; i < 120 && !w; i++) { tt += 10 * S; w = c.decide(tt, false, false, erv, true); }
    CHECK(w == STANDBY && tt - (t + 10 * S) >= 15 * M && tt - (t + 10 * S) <= 15 * M + 20 * S,
          "defrost that never ends -> the change runs after 15 min anyway");
  }
  {
    C c; uint32_t t = 0;
    CHECK(c.decide(t, true, true, TURBO, false) == 0, "call ON during a user Turbo -> waits");
    CHECK(c.decide(t + 10 * S, true, false, TURBO, false) == 0, "...still waiting while Turbo runs");
    CHECK(c.decide(t + 20 * S, true, false, SMART, false) == MED, "Turbo ended (ERV back to SMART) -> MED");
  }
  {
    C c; uint32_t t = 0;
    CHECK(c.decide(t, true, true, 0, false) == 0, "ERV mode not known yet (0) -> waits");
    CHECK(c.decide(t + 10 * S, true, false, STANDBY, false) == MED, "mode known -> the waiting call is applied");
  }
  section("Summer band (hot or humid days)");
  {
    // Speed chosen on a call edge for a given weather, with a mild intake reading already learned.
    auto pick = [](float temp, float dew) {
      C c; uint8_t mode = STANDBY; uint32_t t = 0;
      ticks(c, t, 3 * M, false, mode, 18.0f, 80);
      c.set_weather(temp, dew);
      return c.decide(t, true, true, mode, false);
    };
    CHECK(pick(22, 12) == HIGH, "22 C, dew point 12 C -> HIGH");
    CHECK(pick(28, 12) == MED, "28 C and dry -> MED");
    CHECK(pick(33, 12) == LOW, "33 C and dry -> LOW");
    CHECK(pick(24, 18) == MED, "24 C but humid (dew point 18 C) -> MED");
    CHECK(pick(26, 22) == LOW, "26 C and muggy (dew point 22 C) -> LOW");
    CHECK(pick(NAN, NAN) == HIGH, "no weather, mild intake reading -> HIGH");
    CHECK(pick(27.9f, 17.9f) == HIGH, "just below both limits -> HIGH");
  }
  {
    C c; uint8_t mode = STANDBY; uint32_t t = 0;
    ticks(c, t, 3 * M, false, mode, 18.0f, 80);
    c.set_weather(25, 15);
    mode = c.decide(t, true, true, mode, false);
    c.set_weather(25, 18.5f);
    CHECK(ticks(c, t, 10 * M, true, mode, 18.0f, 80).empty() && mode == HIGH, "dew point 18.5 C during a call: still HIGH (hysteresis)");
    c.set_weather(25, 19.2f);
    ticks(c, t, 10 * M, true, mode, 18.0f, 80);
    CHECK(mode == MED, "19.2 C -> MED");
    c.set_weather(25, 17.5f);
    CHECK(ticks(c, t, 10 * M, true, mode, 18.0f, 80).empty() && mode == MED, "back to 17.5 C: still MED");
    c.set_weather(25, 16.8f);
    ticks(c, t, 10 * M, true, mode, 18.0f, 80);
    CHECK(mode == HIGH, "16.8 C -> HIGH again");
  }
  {
    C c; uint8_t mode = STANDBY; uint32_t t = 0;
    c.set_weather(-15, -18);
    ticks(c, t, 3 * M, false, mode, -15.0f, 80);
    CHECK(c.decide(t, true, true, mode, false) == LOW, "winter band is unchanged with weather available (-15 C -> LOW)");
  }
  {
    C c; uint8_t mode = STANDBY; uint32_t t = 0;
    ticks(c, t, 3 * M, false, mode, 27.4f, 80);
    CHECK(c.decide(t, true, true, mode, false) == LOW, "without weather: intake 27.4 C means about 32 C outside -> LOW");
  }

  return finish("Nest controller");
}
