# Validation

Each major change was checked twice: in PC simulation against virtual devices, then on the live VanEE
V150H75NS and VTTOUCHW by reading the full logs.

| Method | Scope | Result |
| --- | --- | --- |
| Live unit logs | 23 ESP logs, ~145,000 screen cycles | `Err: 0` on both buses; 0 missed screen turns; Bus B token accept 21-81 ms (57 ms typical peak) against a 250 ms window; screen served ~0.3 s after relay close |
| Screen page captures | Humidity, filter reset, installer and info pages while logging writes | Register addresses and multi-register sequences for humidity, humidistat and 3-step filter reset confirmed |
| Direct-wired baseline | Screen wired straight to the ERV in SMART and Intermittent | Confirmed which screen behaviours are native, not proxy artifacts |
| Bypass and OTA | Repeated bypass toggles, OTA updates, power loss, simulated ERV faults | Buses quiet 12-22 ms before relay drop; 17 unpolled registers re-read on reconnect; no VTTOUCHW Error 1; status and link sensors correct |
| Nest and Google Home | Live Nest call transitions, Google app and voice | Call ON → Continuous HIGH, OFF → Standby within 1.0-2.3 s; "Auto", "High", "Medium" and slider zones map correctly |
| PC C++ simulation | `broan_erv_proxy.h` compiled on a PC against a simulated ERV and screen | 114+ checks: writes (16), timing (zero collisions), link/bypass (14), lost frames/ACKs/dead ERV (26), Nest controller and watchdog (58) |
| ESPHome host build + HA | Native host build on a virtual serial port, HA 2026.2 with 1.2 s delayed stand-ins | 18 host checks (no seed leaks, retries, 5 s fault, 1 min retry); 41 package checks (Matter "on + speed" in every mode); `esphome config` clean |
| Seed check | All 61 seeds against the live ERV | 0 differences |

## Production history (25 Nov - 5 Dec 2026, from the HA recorder)

| Measure | Value |
| --- | --- |
| "No ERV communication" | Never |
| ERV Proxy Link off | 2 times, both during boot |
| Nest ventilation calls | 292; mean 37 min on, 14 min off |
| Supply vs exhaust airflow when running | 83.7 / 83.7 CFM mean, within 1 CFM per hour |
| Intake temperature range | 1.0 to 15.5 °C (no defrost conditions yet) |
| Wi-Fi signal | -58 to -75 dBm, mean -65 dBm |
| API outages affecting only the ERV node | 4, from 2 s to 313 s, no ESP reboot where uptime was available |

The Python tools and their tests are in [`tools/`](../tools) (see [PC tools](TOOLS.md)) and run in CI.
The PC C++ simulation and the ESPHome host-build checks in the table above were run during development,
but their source was not kept and is not in this repository. New C++ unit tests are on the
[Roadmap](ROADMAP.md).
