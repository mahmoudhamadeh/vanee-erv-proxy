# Roadmap

From the read-only audit of 5 December 2026. Items are grouped by what they touch.

## Repository and docs (no device impact)

- [x] Production component, device YAML and HA package in git
- [x] Full documentation set
- [x] Python decoding tools, emulator and tests, with CI
- [ ] Write new C++ unit tests (g++ with ESPHome stubs, run in CI) for `NestVentController`, `ErvCommWatchdog`
      and the bus engines; the original development harness was not kept
- [ ] CI: run `esphome config` on the device YAML on every push
- [ ] A seed snapshot from the V150H75NS + VTTOUCHW (the included one is from a BLP150E75NS + VTSPEEDW)

## Security and data hygiene (one OTA flash)

- [ ] API encryption key and OTA password (none today)
- [ ] Coarser telemetry filters (`delta` 0.2 °C and 1 CFM plus a 60 s heartbeat), or recorder exclusions
- [ ] `debug:` component for free heap, loop time and reset reason
- [ ] Diagnostic sensors from the existing counters: checksum errors, write retries and drops, cache
      misses, token-accept time
- [ ] Publish telemetry as unknown while the link is down, so frozen values are not mistaken for live ones

## Home Assistant

- [ ] Alerts: ERV Communication, link off > 5 min, filter < 10 %, airflow imbalance > 15 CFM
- [ ] Optional minimum ventilation between Nest calls (Intermittent instead of Standby)
- [ ] Decide on automatic bypass when Wi-Fi drops (only relevant in "Just a sensor in HA")

## Firmware refactor

- [ ] Split the header into `.h` / `.cpp`; move `NestVentController` and `ErvCommWatchdog` to their own files
- [ ] Native C++ select, number and fan entities (replace 1 s template polling, keep entity IDs)
- [ ] Fixed ring buffers instead of front-erased vectors for RX
- [ ] `get_current_mode_byte()` returns 0 when unknown instead of `0x08`
- [ ] Replace airflow-based defrost detection with the ERV's own flag once `[Watch]` finds it
- [ ] Explain the ~155 CFM exhaust samples every 11-12 hours

## Hardware

- [ ] Better radio path: external-antenna ESP32-S3 or wired Ethernet / PoE
- [ ] Gold-contact signal relay or 24 VAC optocoupler instead of the Omron G7L power relay
- [ ] Inline fuse on the proxy's 12 V branch
- [ ] Document relay-board driver and flyback, and transceiver termination settings
- [ ] Custom PCB rev 2: build, bench-test against the PC emulator, then trial on the ERV (see [review findings](HARDWARE_PCB_C6.md#review-findings-5-dec-2026))
- [ ] Custom PCB rev 3: TVS protection on both buses and the Nest input
- [ ] Enclosure: wall-mount screw holes or keyholes in the base so the cover can be opened in place
