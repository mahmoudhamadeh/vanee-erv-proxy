# Home Assistant integration

Home Assistant sees one ESPHome device, **VanEE ERV Proxy** (node `vanee-erv-proxy`). The
optional package wraps its controls into a single `fan.erv` for Google Home.

## ESPHome entities

### Controls

| Entity | Type | Notes |
| --- | --- | --- |
| ERV Operating Mode | select | Standby (OFF), Intermittent (Timer), Continuous (LOW/MED/HIGH), Turbo / Override, SMART / Auto, Away. 400 ms debounce |
| ERV Fan Speed | number 1-3, slider | Works in Intermittent and Continuous. In other modes the change is ignored and the slider snaps back |
| ERV Intermittent Mins Per Hour | number 10-55 | |
| ERV Turbo Override Duration | number 1-4 h | Remembered for the next Turbo (default 2 h) |
| ERV Humidity Control | select | Off, Dehumidify, Humidistat |
| ERV Humidity Setpoint | number 20-60 % | |

### Telemetry

| Entity | Type | Notes |
| --- | --- | --- |
| ERV Status | text | See evaluation order below |
| ERV Running Speed | text | Stopped, Low, Medium, High, Turbo (from `0x0720`) |
| ERV Intake Temperature | °C | -3.1 °C offset |
| ERV Supply Airflow, ERV Exhaust Airflow | ft³/min | |
| Room Temperature, Room Humidity | °C, % | Measured by the wall screen; -2.1 °C offset on temperature |
| ERV Filter Remaining | days | |
| ERV Filter Life | % | Remaining / the ERV's own interval |
| ERV Defrost | binary | Inferred from airflow |
| Nest Wants Ventilation | binary | Nest AQ+ call |
| ERV Fan Speed Adjustable | binary | ON in Intermittent and Continuous; use it to show or hide the slider |

### Proxy health

| Entity | Type | Notes |
| --- | --- | --- |
| ERV Proxy Link | connectivity | ON = proxy in the path and the ERV answering with a fresh cache |
| ERV Communication | problem | ON = the watchdog dropped the relays because the ERV stopped answering |
| ERV Proxy Uptime | s | Drops to 0 on an ESP restart |
| ERV Proxy WiFi Signal | dBm | |

### Diagnostics

On the device's Diagnostic card, updated every 60 s.

| Entity | Meaning |
| --- | --- |
| ERV Proxy Free Heap, ERV Proxy Largest Free Block | ESP memory. A steady fall over days points to a leak |
| ERV Proxy Loop Time | Longest main-loop pass. Long passes delay the bus engines |
| ERV Proxy Reset Reason | Why the ESP last restarted |
| ERV Bus A Checksum Errors, ERV Bus B Checksum Errors | Corrupt frames since boot on each bus |
| ERV Write Retries, ERV Writes Dropped | Write frames resent for lack of an ACK, and commands given up on |
| ERV Screen Cache Misses | Screen reads of registers the cache did not hold yet |
| ERV Screen Token Accept Max | Slowest token accept by the screen in the last minute, in ms. The limit is 250 ms; unknown if the screen took no token |

On a healthy unit the bus counters stay at or near 0.

### Configuration

| Entity | Type | Notes |
| --- | --- | --- |
| Nest Ventilation Behavior | select | "Just a sensor in HA" (default) or "Nest in charge". Restored after reboot |
| Proxy Bypass (Screen Only) | switch | ON = relays off, screen direct to ERV. Restored after reboot |
| Reset ERV Filter Timer | button | Native 3-step reset |
| Dump Proxy Register Cache | button | Prints all registers to the log, 4 per loop |

Nothing is published until the ERV itself has reported the value, so HA keeps its last real state
through an ESP reboot instead of showing built-in defaults.

### ERV Status evaluation order

1. No ERV communication (watchdog lost)
2. Bypassed (screen only) / Updating / Proxy starting (link down)
3. Proxy starting (linked, mode not read yet)
4. Defrosting
5. Off (`0x01`)
6. Starting Up (`0x14`)
7. Dehumidifying (`0x0D`)
8. Humidistat Hold (`0x0E`)
9. Normal (any selectable mode)
10. Unknown (0xXX)

## The `fan.erv` package

File: `home-assistant/packages/erv_google_home.yaml`. Install it in `/config/packages/` and enable
packages in `configuration.yaml`:

```yaml
homeassistant:
  packages: !include_dir_named packages
```

### What it creates

| Entity | Purpose |
| --- | --- |
| `sensor.erv_entity_resolver` | Finds the ESPHome entities by device ID, with a fallback to `integration_entities('esphome')` and regex; mirrors the operating mode so triggers use a fixed entity ID |
| `sensor.erv_last_mode` | Last normal mode (Intermittent, Continuous, SMART), used when turning on from Standby |
| `sensor.erv_last_power_on` | Timestamp of the last exit from Standby; a 6 s window groups Matter's "on" with the speed that follows |
| `sensor.erv_filter_life` | Filter life % for Matter, falling back to days / 90 |
| `fan.erv` | The unified fan |
| `script.erv_fan_command` | Queued (max 10) command runner that waits for the ESP to confirm each step |

Before installing, change the device ID `c7c7559f19f01894241dac422015dc42` in the resolver to your own
ERV device ID (Settings → Devices → the ERV → the ID in the URL), or rely on the fallback.

### Behaviour

- **Speed zones:** `speed_count: 100`, so Matter passes raw slider percentages. 0-1 % Off, 2-33 % Low,
  34-67 % Med (Google's "medium" arrives as 67 %), 68-100 % High. The fan reports 0 / 33 / 66 / 100.
- **Presets:** `auto` (SMART), `intermittent`, `away`, `turbo`.
- A speed change while in Intermittent stays in Intermittent and changes its speed. Any other speed
  change switches to Continuous at that speed.
- Turning on without a speed restores `sensor.erv_last_mode`. Turning on into SMART just ensures SMART.
- Every step waits up to 5 s for the ESP to confirm (15 s with `continue_on_timeout: false` when entering
  Intermittent before setting its speed).
- **Availability:** unavailable while the mode is unknown or ERV Proxy Link is off (bypass, OTA, boot,
  fault), so Google shows the ERV offline instead of accepting commands that go nowhere.

## Google Home bridge (pick one, never both)

| | A. Matter Hub (local, validated) | B. HA Google Assistant integration (cloud) |
| --- | --- | --- |
| Exposed as | One "Air Purifier" named VanEE ERV | Fan with modes |
| Controls | Power, Low/Med/High slider, Auto | On/off, speeds 1-3, all presets |
| Filter life | Yes (Filter Life Sensor = `sensor.erv_filter_life`) | No |
| Intermittent, Away, Turbo | HA and wall screen only | Yes, as modes |
| Settings | Map only `fan.erv`; slider debounce 1,500 ms; "restore last speed on power-on" | Expose only `fan.erv` |

## Suggested automations

Not part of the package yet (see [Roadmap](ROADMAP.md)):

- Notify when **ERV Communication** turns on.
- Notify when **ERV Proxy Link** has been off for more than 5 minutes while Proxy Bypass is off.
- Notify when **ERV Filter Life** drops below 10 %.
- Notify when supply and exhaust airflow differ by more than 15 CFM for 10 minutes.

## Recorder

The device YAML passes airflow only when it moves by 1 CFM and intake temperature when it moves by
0.2 °C, which keeps the recorder small. Finer filters (for example 0.05) record almost every 10 s sample.

Telemetry shows **unknown** while the proxy is off the buses (bypass, update, communication fault), so
history has a gap there instead of a frozen value.
