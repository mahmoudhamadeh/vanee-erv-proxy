# Roadmap

Planned improvements, grouped by what they touch.

## Repository and docs (no device impact)

- [x] Component, device YAML and HA package in one repository
- [x] Full documentation set
- [x] Python decoding tools, emulator and tests, with CI
- [x] C++ unit tests for `NestVentController`, `ErvCommWatchdog`, both bus engines and the relay link, run in CI
- [x] CI: compile both device YAMLs with ESPHome on every push
- [x] A seed snapshot from the V150H75NS + VTTOUCHW
- [x] Print long values in full in the register dump, so the fault log `0x0AF0` can be included in snapshots

## Security and data hygiene

- [x] API encryption, encrypted OTA (two-step migration), fallback access point
- [x] Coarser telemetry filters: airflow `delta` 1 CFM, intake temperature 0.2 °C
- [x] `debug:` component: free heap, largest free block, loop time, reset reason
- [x] Diagnostic sensors from the bus counters: checksum errors, write retries and drops, screen cache misses
- [x] Telemetry shown as unknown while the proxy is off the buses
- [x] Token-accept time as a sensor

## Home Assistant

- [ ] Alerts: ERV Communication, link off > 5 min, filter < 10 %, airflow imbalance > 15 CFM
- [ ] Optional minimum ventilation between Nest calls (Intermittent instead of Standby)
- [ ] Decide on automatic bypass when Wi-Fi drops (only relevant in "Just a sensor in HA")

## Firmware refactor

- [x] Split the header into `.h` / `.cpp`; move `NestVentController` and `ErvCommWatchdog` to their own files
- [x] Native C++ select and number entities (no template polling, same entity IDs)
- [ ] Native fan entity on the ESP (would replace the `fan.erv` template package)
- [x] Fixed-capacity receive buffers instead of front-erased vectors
- [x] `get_current_mode_byte()` returns 0 when unknown instead of `0x08`
- [ ] Confirm what `0x0120` holds (it read `00` while `0x0020` was `0B`). If it is not a mode mirror, stop
      predicting it on mode writes (`enqueue_bus_a_write_()` and the ACK and drop paths), and update the
      protocol docs
- [ ] Replace airflow-based defrost detection with the ERV's own flag once `[Watch]` finds it
- [x] Explain the ~155 CFM exhaust samples: fan start-up transient after Standby (see Protocol)
- [ ] Confirm fault code `1` (ERV held Standby for 30 s when asked to restart within ~5 s). If it is a
      restart lockout, hold mode changes out of Standby for 30 s in the firmware instead of retrying into it

## Hardware

- [ ] Better radio path: external-antenna ESP32-S3 or wired Ethernet / PoE
- [ ] Gold-contact signal relay or 24 VAC optocoupler instead of the Omron G7L power relay
- [ ] Inline fuse on the proxy's 12 V branch
- [ ] Document relay-board driver and flyback, and transceiver termination settings
- [ ] Custom PCB: build, bench-test against the PC emulator, then trial on the ERV
- [ ] Custom PCB, next revision: TVS protection on both buses and the Nest input
- [ ] Enclosure: wall-mount screw holes or keyholes in the base so the cover can be opened in place
