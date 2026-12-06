# VanEE / Broan ERV Dual-Bus RS-485 Proxy for ESPHome

Local Home Assistant control of a **VanEE V150H75NS** energy recovery ventilator (and, very likely, other
Broan / NuTone / Venmar / VanEE "AI Series" units that use the **VTTOUCHW** wall touchscreen), **without
removing or disabling the wall screen**.

An ESP32-S3 sits *between* the ERV and its wall screen on two separate RS-485 buses:

- **Bus A** faces the ERV. The ESP plays the wall screen (address `0x12`).
- **Bus B** faces the wall screen. The ESP plays the ERV (address `0x10`).

The ESP keeps a live cache of every ERV register, serves the screen from that cache, forwards the screen's
writes to the ERV, and adds Home Assistant control on top. A **relay board wires the screen straight back to
the ERV** whenever the ESP is unpowered, rebooting, updating, bypassed or sees an ERV fault, so a proxy
failure never leaves the house without ventilation control.

```mermaid
flowchart LR
    GH[Google Home] -->|Matter| MH[Matter Hub add-on]
    MH --> HA[Home Assistant<br/>fan.erv package]
    HA <-->|ESPHome native API<br/>Wi-Fi| ESP
    NEST[Nest thermostat<br/>AQ+ 24 VAC call] --> OM[Omron G7L relay<br/>dry contact] --> ESP
    subgraph ESP[AtomS3 Lite ESP32-S3: broan_erv_proxy]
      direction TB
      C[(Register cache)]
    end
    SCREEN[VTTOUCHW wall screen<br/>0x12] <-->|Bus B<br/>Unit RS485| RL
    RL{{D-229 relay board<br/>NC = direct link<br/>NO = via proxy}} <--> ESP
    RL <-->|Bus A<br/>ATOM Tail485| ERV[VanEE V150H75NS<br/>0x10]
    SCREEN -. relays off: direct wire .- ERV
```

## Status

| Part | Status |
| --- | --- |
| Firmware component, device YAML, HA package | Validated on a VanEE V150H75NS with a VTTOUCHW screen, ESPHome 2026.11 (ESP-IDF), Home Assistant 2026.12 |
| Main hardware (M5Stack modules + relay board) | Validated |
| Alternative hardware (custom ESP32-C6 PCB + enclosure) | Experimental: designed, not built or tested |
| Other ERV models | Untested; see [Compatibility](#compatibility) |

How the validated parts were checked is in [Validation](docs/VALIDATION.md).

## Features

- **Full telemetry:** operating mode, live fan state, supply and exhaust airflow (CFM), intake (outdoor)
  temperature, room temperature and humidity from the wall screen, filter time remaining and filter life %.
- **Full control from HA:** all 8 user modes, fan speed, Intermittent minutes per hour, Turbo duration,
  humidity control (Off / Dehumidify / Humidistat) and setpoint, filter timer reset.
- **Wall screen keeps working**, with no `E50` / "Error 1" faults: it sees the proxy as the ERV.
- **Hardware fail-safe bypass** through normally-closed relay contacts, with a clean quiet-bus disconnect
  and a self-healing communication watchdog (retry after 1 min, 5 min, then every 15 min).
- **Nest AQ+ ventilation control** ("Nest in charge"): the Nest's ventilation call runs the ERV in Continuous
  mode at a speed chosen from the outdoor temperature, with hysteresis, an anti-flap timer, defrost
  protection and Turbo preservation. Works without Wi-Fi.
- **Google Home** as a single "Air Purifier" tile (power, Low/Med/High, Auto, filter life) through Matter Hub,
  or the HA Google Assistant integration as an alternative.
- **Health telemetry:** link / communication sensors, proxy uptime and Wi-Fi signal.

## Repository layout

| Path | What it is |
| --- | --- |
| [`components/broan_erv_proxy/`](components/broan_erv_proxy) | The ESPHome external component (C++ engine + Python schema) |
| [`esphome/broan-erv-proxy.yaml`](esphome/broan-erv-proxy.yaml) | Device configuration for the main hardware (entities, scripts, watchdog, Nest logic) |
| [`esphome/broan-erv-proxy-c6.yaml`](esphome/broan-erv-proxy-c6.yaml) | Device configuration for the custom ESP32-C6 PCB |
| [`esphome/secrets.example.yaml`](esphome/secrets.example.yaml) | Template for the secrets the YAML expects |
| [`home-assistant/packages/erv_google_home.yaml`](home-assistant/packages/erv_google_home.yaml) | HA package: unified `fan.erv` entity for Google Home / Matter |
| [`hardware/m5stack-build/enclosure/`](hardware/m5stack-build/enclosure) | 3D-printed housings for the main hardware |
| [`hardware/c6-pcb-rev2/`](hardware/c6-pcb-rev2) | Custom PCB: KiCad project, Gerbers, BOM, schematic, assembly guide, 3D-printed enclosure |
| [`tests/cpp/`](tests/cpp) | C++ unit tests for the component (140 checks, run in CI) |
| [`tools/`](tools) | Python protocol library, bus sniffer, PC ERV emulator / proxy, and tests |
| [`docs/`](docs) | Full documentation (below) |

## Documentation

| Document | Contents |
| --- | --- |
| [Architecture](docs/ARCHITECTURE.md) | How the proxy works end to end, state machines, cache lifecycle, link up/down |
| [Hardware](docs/HARDWARE.md) | Main build (M5Stack) and alternative build (custom ESP32-C6 PCB and enclosure): BOMs, pinouts, wiring, fail-safe, Nest input, power |
| [Protocol](docs/PROTOCOL.md) | Broan RS-485 frame format, token passing, register map, mode bytes, write sequences |
| [Firmware](docs/FIRMWARE.md) | Component internals: poll priority, WriteGroup, WriteGuard, seeds, watchdog, Nest controller |
| [Home Assistant](docs/HOME_ASSISTANT.md) | Entities, ERV Status logic, `fan.erv` package, Google Home bridge options |
| [Installation](docs/INSTALLATION.md) | Step-by-step build, flash and commissioning |
| [Operations](docs/OPERATIONS.md) | Day-to-day use, logs, bypass, OTA, troubleshooting |
| [PC tools](docs/TOOLS.md) | Sniffer, emulator and tests used to decode the protocol and prototype the proxy |
| [Validation](docs/VALIDATION.md) | How each feature was verified, measured results |
| [Roadmap](docs/ROADMAP.md) | Known gaps and planned improvements |
| [Changelog](docs/CHANGELOG.md) | Development history |

## Quick start

1. Build the hardware in [Hardware](docs/HARDWARE.md). Do not skip the relay fail-safe.
2. Copy `components/broan_erv_proxy` into your ESPHome config folder (for example as
   `my_components/broan_erv_proxy`), or reference this repository:

   ```yaml
   external_components:
     - source: github://mahmoudhamadeh/vanee-erv-proxy@main
       components: [broan_erv_proxy]
   ```

3. Copy `esphome/broan-erv-proxy.yaml`, adjust `external_components`, fill `secrets.yaml`, then flash by USB
   the first time.
4. Adopt the device in Home Assistant, then optionally install the package in
   `home-assistant/packages/` and map `fan.erv` in Matter Hub.

Full steps, including first-boot checks, are in [Installation](docs/INSTALLATION.md).

## Compatibility

| Item | Status |
| --- | --- |
| VanEE V150H75NS + VTTOUCHW | Validated |
| Other Broan / NuTone / Venmar / VanEE AI Series ERVs and HRVs with VTTOUCHW | Expected to work; register set and mode bytes may differ. Start in "Just a sensor in HA" mode and check the boot report |
| ESPHome | 2026.11.x with ESP-IDF (2026.10 also used) |
| Home Assistant | 2026.12 (package tested on 2026.2 and later) |

## Credits

The register-level protocol builds on the reverse engineering by Spitko
([write-up](https://spitko.net/2025/08/08/Reverse-Engineering-an-ERV/),
[nspitko/broan_erv_uart](https://github.com/nspitko/broan_erv_uart)) and its contributors, and on the public
bus captures in [whiskthecat/Broan485](https://github.com/whiskthecat/Broan485). nspitko's component talks
to the ERV directly as the only controller. This is a separate project: a man-in-the-middle proxy that keeps
the original wall screen in service.

## Safety

This modifies the control wiring of HVAC equipment. Work with the ERV powered off, keep the NC relay
bypass in place, and keep the original wiring documented so it can be restored. Use at your own risk.

## License

MIT. See [LICENSE](LICENSE).
