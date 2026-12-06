// ErvCommWatchdog: when to drop the relays and when to try the ERV link again. Pure logic.
// tick(now, wanted, link_active, fault, ok) is called once a second, like the YAML interval.
#include "harness.h"
using namespace sim;
using W = ErvCommWatchdog;

int main() {
  section("Retry spacing");
  CHECK(W::retry_delay_ms(1) == 1 * M, "first fault: retry after 1 min");
  CHECK(W::retry_delay_ms(2) == 5 * M, "second fault: retry after 5 min");
  CHECK(W::retry_delay_ms(3) == 15 * M && W::retry_delay_ms(200) == 15 * M, "third and later: every 15 min");

  section("Healthy link");
  {
    W w; uint32_t t = 0; int actions = 0;
    for (int i = 0; i < 3600; i++) { t += S; if (w.tick(t, true, true, false, true) != W::NONE) actions++; }
    CHECK(actions == 0 && !w.lost(), "1 h with a healthy ERV: no action");
  }

  section("Fault, retries, recovery");
  {
    W w; uint32_t t = 0;
    CHECK(w.tick(t, true, true, true, false) == W::DROP && w.lost(), "fault while linked -> DROP");
    uint32_t first_retry = 0;
    for (int i = 0; i < 120 && !first_retry; i++) { t += S; if (w.tick(t, true, false, false, false) == W::RETRY) first_retry = t; }
    CHECK(first_retry == 60 * S, "relays off: RETRY 60 s later");
    // link back on, ERV still dead: the proxy reports a fault again 5 s later
    t += 5 * S;
    CHECK(w.tick(t, true, true, true, false) == W::DROP, "retry finds the ERV still dead -> DROP again");
    uint32_t second_retry = 0, t0 = t;
    for (int i = 0; i < 400 && !second_retry; i++) { t += S; if (w.tick(t, true, false, false, false) == W::RETRY) second_retry = t - t0; }
    CHECK(second_retry == 5 * M, "...next retry after 5 min");
    t += 5 * S; w.tick(t, true, true, true, false);
    uint32_t third = 0; t0 = t;
    for (int i = 0; i < 1000 && !third; i++) { t += S; if (w.tick(t, true, false, false, false) == W::RETRY) third = t - t0; }
    CHECK(third == 15 * M, "...then 15 min");
    t += 3 * S;
    CHECK(w.tick(t, true, true, false, false) == W::NONE, "linked, no fault, but first read not done yet: wait");
    t += S;
    CHECK(w.tick(t, true, true, false, true) == W::RECOVERED && !w.lost(), "ERV answers and the cache is fresh -> RECOVERED");
    t += S; w.tick(t, true, true, true, false);
    uint32_t r = 0; t0 = t;
    for (int i = 0; i < 120 && !r; i++) { t += S; if (w.tick(t, true, false, false, false) == W::RETRY) r = t - t0; }
    CHECK(r == 1 * M, "after a recovery the back-off starts again at 1 min");
  }

  section("Not wanted: bypass switch, OTA, boot");
  {
    W w; uint32_t t = 0;
    w.tick(t, true, true, true, false);
    int actions = 0;
    for (int i = 0; i < 3600; i++) { t += S; if (w.tick(t, false, false, false, false) != W::NONE) actions++; }
    CHECK(actions == 0 && !w.lost(), "bypass switched on after a fault: no retries, fault forgotten");
    CHECK(w.tick(t + S, true, true, true, false) == W::DROP, "bypass off again, ERV dead -> DROP");
    uint32_t r = 0, t0 = t + S; t = t0;
    for (int i = 0; i < 120 && !r; i++) { t += S; if (w.tick(t, true, false, false, false) == W::RETRY) r = t - t0; }
    CHECK(r == 1 * M, "...counted as a first fault: retry after 1 min");
  }
  {
    W w; uint32_t t = 0; int actions = 0;
    for (int i = 0; i < 600; i++) { t += S; if (w.tick(t, false, true, true, false) != W::NONE) actions++; }
    CHECK(actions == 0, "OTA running (not wanted) with a fault showing: no action");
  }
  {
    W w; uint32_t t = 0;
    w.tick(t, true, true, true, false);
    t += 30 * S;
    CHECK(w.tick(t, true, true, false, false) == W::NONE, "relays put back on by someone else before the retry: no action yet");
    t += S;
    CHECK(w.tick(t, true, true, false, true) == W::RECOVERED, "...and RECOVERED once the ERV answers");
  }
  {
    W w; uint32_t t = 0x100000000ull - 20 * S;   // millis() wraps after 49.7 days
    w.tick(t, true, true, true, false);
    uint32_t r = 0; int n = 0;
    for (; n < 120 && !r; n++) { t += S; if (w.tick(t, true, false, false, false) == W::RETRY) r = n + 1; }
    CHECK(r == 60, "millis() wrapping during the wait: retry still after 60 s");
  }
  return finish("Watchdog");
}
