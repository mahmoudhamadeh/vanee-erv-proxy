# Changelog

Newest first.

| Date | Version | Change |
| --- | --- | --- |
| 2026-12-06 | 1.2.0 | Two-part PLA+ enclosure for the custom PCB: print-ready STLs, STEP solids, OpenSCAD and build123d sources |
| 2026-12-05 | 1.1.0 | Alternative hardware: custom PCB rev 2.0 (XIAO ESP32-C6, MAX3485, PhotoMOS fail-safe, AC opto Nest input) with its device YAML and design review |
| 2026-12-05 | 1.0.0 | First release as a standalone repository: production component, device YAML and HA package from the live system, PC tools and tests, full documentation |
| 2026-12-04 | Phase 11 | ERV Proxy Uptime and ERV Proxy WiFi Signal sensors. Built with ESPHome 2026.11.2 |
| 2026-11 | Phase 10 | WriteGroup atomic batching with 3 retries; ErvCommWatchdog (5 s, 1/5/15 min backoff); strict seed gating; `reboot_timeout: 0s`; link and communication sensors; queued HA command sequencing; Turbo preservation; dynamic filter life |
| 2026-11 | Phase 9 | Publish-on-change, clean post-bypass resync, quiet-bus relay disconnect, latched defrost sensor, `[Watch]` logger, outdoor-temperature Nest speed bands, no boot placeholders |
| 2026-11 | Phase 8 | Omron G7L on the Nest AQ+ call (GPIO38/39), Nest Wants Ventilation, "Nest in charge" |
| 2026-11 | Phase 7 | D-229 relay board on GPIO7 with NC direct bypass, Proxy Bypass switch, OTA over Wi-Fi verified |
| 2026-11 | Phase 6 | `erv_google_home.yaml`, Matter Hub bridge: one Air Purifier tile with speed zones, Auto and filter life |
| 2026-11-02 | Phase 5 | Humidity control and setpoint registers, 3-step filter reset captured from screen pages; mode select limited to 8 native modes; ERV Status sensor |
| 2026-11 | Phase 4 | Web server removed; 3-minute boot report; 61 seeds verified (0 differences); non-blocking cache dump |
| 2026-11 | Phase 3 | Non-linear Intermittent speed mapping, WriteGuard, Bus B timeouts 250 / 1,200 ms, Turbo fix, slider snap-back |
| 2026-11-01 | Phase 2 | First dual-bus ESPHome build: Bus A as screen, Bus B as ERV, cache, seeds, held cache-miss replies |
| Before 2026-11 | Phase 1 | Protocol decoding with Python sniffer, decoder and emulator tools |

Phases 1-11 were developed in a fork of [nspitko/broan_erv_uart](https://github.com/nspitko/broan_erv_uart);
this repository starts fresh from the production state.
