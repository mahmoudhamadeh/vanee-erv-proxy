# Validation

Scope: the firmware component, the main-hardware device YAML and the HA package, on a VanEE V150H75NS with
a VTTOUCHW screen. The alternative custom-PCB hardware has not been validated.

Each major change was checked twice: in PC simulation against virtual devices, then on the ERV and
screen by reading the full logs.

| Method | Scope | Result |
| --- | --- | --- |
| Hardware logs | 23 ESP logs, ~145,000 screen cycles | `Err: 0` on both buses; 0 missed screen turns; Bus B token accept 21-81 ms (57 ms typical peak) against a 250 ms window; screen served ~0.3 s after relay close |
| Screen page captures | Humidity, filter reset, installer and info pages while logging writes | Register addresses and multi-register sequences for humidity, humidistat and 3-step filter reset confirmed |
| Direct-wired baseline | Screen wired straight to the ERV in SMART and Intermittent | Confirmed which screen behaviours are native, not proxy artifacts |
| Bypass and OTA | Repeated bypass toggles, OTA updates, power loss, simulated ERV faults | Buses quiet 12-22 ms before relay drop; 17 unpolled registers re-read on reconnect; no VTTOUCHW Error 1; status and link sensors correct |
| Nest and Google Home | Live Nest call transitions, Google app and voice | Call ON → Continuous HIGH, OFF → Standby within 1.0-2.3 s; "Auto", "High", "Medium" and slider zones map correctly |
| C++ unit tests ([`tests/cpp/`](../tests/cpp)) | The component compiled on a PC with stub ESPHome headers, against a simulated ERV and wall screen wired through simulated fail-safe relays | 217 checks, all passing in CI: Nest controller (62), watchdog (19), Bus A (29), Bus B (19), relay link and bypass (30), native controls (13), native fan (40), receive buffer (5) |
| ESPHome compile (CI) | Both device configs compiled with ESPHome 2026.11.2 on every push | Passing |
| ESPHome host build + HA | Native host build on a virtual serial port, HA 2026.2 with 1.2 s delayed stand-ins | 18 host checks (no seed leaks, retries, 5 s fault, 1 min retry); 41 package checks (Matter "on + speed" in every mode); `esphome config` clean |
| Seed check | All 61 seeds against the ERV | 0 differences |

The Python tools and their tests are in [`tools/`](../tools) (see [PC tools](TOOLS.md)) and run in CI.
The C++ unit tests and a full ESPHome compile of both device configs run in CI on every push. The ESPHome host-build and HA package checks in the table
were run during development; their source is not in this repository.

## Running the tests

C++ (needs g++ with C++17; on Windows use WSL):

```bash
sh tests/cpp/run_tests.sh                 # prints "<suite>: N passed, M failed" per program and a TOTAL line
SIM_VERBOSE=1 sh tests/cpp/run_tests.sh   # also prints the component's log lines
```

The tests compile the sources in `components/broan_erv_proxy/` directly, so they always test the
component in the repository. Each program is one area:

| Program | Covers |
| --- | --- |
| `test_nest` | `NestVentController`: call edges, temperature bands and hysteresis, settling, anti-flap, retries, manual override, defrost hold, Turbo |
| `test_watchdog` | `ErvCommWatchdog`: drop, 1 / 5 / 15 min retries, recovery, reset when not wanted |
| `test_bus_a` | Heartbeat, read priority, write groups, retries, stale-command expiry, write guard, faults on the ERV side |
| `test_bus_b` | Discovery, token handling, cache answers, cache-miss holds, screen writes |
| `test_link` | Boot delay, relay up and down, bypass, re-sync after bypass, end to end |
| `test_fan` | Native fan: reported state, speed zones, presets, power-on behaviour, off-bus refusal, remembered mode |
| `test_controls` | Native select and number controls: publishing, 400 ms send delay, fan-speed snap-back |
| `test_rx_fifo` | The receive buffer: order, consumption, compaction, capacity |

Python: see [PC tools](TOOLS.md).
