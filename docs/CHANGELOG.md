# Changelog

Newest first.

| Version | Change |
| --- | --- |
| 1.9.0 | Custom PCB rev 2.3: separate drives for the bypass and the transceivers (never closed together), surge protection on both buses, 12 V and the Nest input, test header. Matching C6 device YAML and front cover |
| 1.8.1 | Removed the `erv_google_home.yaml` template package; the native ERV Fan entity replaces it |
| 1.8.0 | Native ERV Fan entity (speed zones, presets, power-on behaviour), replacing the `erv_google_home.yaml` template package. Summer band for "Nest in charge": lower speed on hot or humid days |
| 1.7.1 | `0x0120` is no longer predicted on mode writes (it is not a mode mirror); protocol notes for `0x0220`, `0x0620`, `0x0820` |
| 1.7.0 | Refactor: component split into files, fixed-capacity receive buffers, native select and number controls (same entity IDs), CI compile of both configs |
| 1.6.0 | Mode byte reads 0 (unknown) until the ERV reports it; screen token-accept time sensor; register dump prints long values in full |
| 1.5.0 | Security and data hygiene: API encryption, encrypted OTA, fallback access point, coarser telemetry filters, debug and bus-health diagnostic sensors, telemetry unknown while off the buses |
| 1.4.0 | C++ unit tests for the component (Nest controller, watchdog, Bus A, Bus B, relay link; 140 checks) with CI |
| 1.3.0 | 3D-printed housings for the main hardware (M5Stack RS485 bridge, D-229 relay board) |
| 1.2.0 | Two-part PLA+ enclosure for the custom PCB: print-ready STLs, STEP solids, OpenSCAD and build123d sources |
| 1.1.0 | Alternative hardware: custom PCB (XIAO ESP32-C6, MAX3485, PhotoMOS fail-safe, AC opto Nest input) with its device YAML |
| 1.0.0 | First release as a standalone repository: ESPHome component, device YAML, HA package, PC tools and tests, documentation |
| Phase 11 | ERV Proxy Uptime and ERV Proxy WiFi Signal sensors. Built with ESPHome 2026.11.2 |
| Phase 10 | WriteGroup atomic batching with 3 retries; ErvCommWatchdog (5 s, 1/5/15 min backoff); strict seed gating; `reboot_timeout: 0s`; link and communication sensors; queued HA command sequencing; Turbo preservation; dynamic filter life |
| Phase 9 | Publish-on-change, clean post-bypass resync, quiet-bus relay disconnect, latched defrost sensor, `[Watch]` logger, outdoor-temperature Nest speed bands, no boot placeholders |
| Phase 8 | Omron G7L on the Nest AQ+ call (GPIO38/39), Nest Wants Ventilation, "Nest in charge" |
| Phase 7 | D-229 relay board on GPIO7 with NC direct bypass, Proxy Bypass switch, OTA over Wi-Fi verified |
| Phase 6 | `erv_google_home.yaml`, Matter Hub bridge: one Air Purifier tile with speed zones, Auto and filter life |
| Phase 5 | Humidity control and setpoint registers, 3-step filter reset captured from screen pages; mode select limited to 8 native modes; ERV Status sensor |
| Phase 4 | Web server removed; 3-minute boot report; 61 seeds verified (0 differences); non-blocking cache dump |
| Phase 3 | Non-linear Intermittent speed mapping, WriteGuard, Bus B timeouts 250 / 1,200 ms, Turbo fix, slider snap-back |
| Phase 2 | First dual-bus ESPHome build: Bus A as screen, Bus B as ERV, cache, seeds, held cache-miss replies |
| Phase 1 | Protocol decoding with Python sniffer, decoder and emulator tools |

Phases 1-11 were developed in a fork of [nspitko/broan_erv_uart](https://github.com/nspitko/broan_erv_uart);
this repository starts from the validated state.
