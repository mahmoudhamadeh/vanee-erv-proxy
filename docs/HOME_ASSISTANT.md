# Home Assistant integration

Home Assistant sees one ESPHome device, **VanEE ERV Proxy** (node `vanee-erv-proxy`). The
**ERV Fan** entity combines power, speed and presets for Google Home.

## ESPHome entities

### Controls

| Entity | Type | Notes |
| --- | --- | --- |
| ERV Fan | fan | On/off, Low / Med / High, presets auto, intermittent, away, turbo. See [The fan](#the-fan) |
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

## The fan

**ERV Fan** is one native fan entity on the ESP (`fan:` under `broan_erv_proxy:`), for the HA fan card and
voice assistants. It needs no template package, helper sensors or scripts in Home Assistant.

- **Speed zones:** 100 speed steps, so Matter passes raw slider percentages. 1 % Off, 2-33 % Low, 34-67 %
  Med (Google's "medium" arrives as 67 %), 68-100 % High. The fan reports 33 / 66 / 100.
- **Presets:** `auto` (SMART), `intermittent`, `away`, `turbo`. Continuous modes show no preset.
- A speed change while in Intermittent stays in Intermittent and changes its speed. Any other speed
  change switches to Continuous at that speed.
- Turning on without a speed returns to the last normal mode (Intermittent, Continuous or SMART). The ESP
  keeps it in flash; with nothing remembered it is SMART.
- Commands wait 400 ms, so a dragged slider sends only its last position. A speed or preset that arrives
  within 6 s of a plain "on" belongs to that "on": Matter sends the two separately. Turning on into SMART
  stays in SMART, because the ERV picks the speed there.
- In Standby the fan is off and keeps its last speed.
- **While the proxy is off the buses** (bypass, update, communication fault) the fan keeps its last state and
  refuses commands. ESPHome cannot mark a single entity unavailable, so use **ERV Proxy Link** to see
  this. The whole device is unavailable only while the ESP itself is offline.

### Moving from the `erv_google_home.yaml` package

Earlier versions built `fan.erv` from templates with
[`erv_google_home.yaml`](../home-assistant/packages/erv_google_home.yaml). Both fans can exist side by side,
so test the native one first. Then give it the old entity ID, so everything that uses `fan.erv` keeps
working:

1. Flash the firmware and test **ERV Fan** in Home Assistant.
2. Stop Matter Hub, so it never sees `fan.erv` missing.
3. Remove `erv_google_home.yaml` from `/config/packages/` and restart Home Assistant.
4. In Settings → Devices & services → Entities, delete the leftover `fan.erv` and `sensor.erv_filter_life`
   (they show as no longer provided). Their IDs stay taken until this is done.
5. Change the native fan's entity ID to `fan.erv`, and the ESP's **ERV Filter Life** to
   `sensor.erv_filter_life`.
6. Start Matter Hub.

Matter Hub selects and maps entities by entity ID, so with the same two IDs its settings do not change.

## Google Home bridge (pick one, never both)

| | A. Matter Hub (local, validated) | B. HA Google Assistant integration (cloud) |
| --- | --- | --- |
| Exposed as | One "Air Purifier" named VanEE ERV | Fan with modes |
| Controls | Power, Low/Med/High slider, Auto | On/off, speeds 1-3, all presets |
| Filter life | Yes (Filter Life Sensor = the ESP's ERV Filter Life) | No |
| Intermittent, Away, Turbo | HA and wall screen only | Yes, as modes |
| Settings | Map only the ERV Fan as Air Purifier; slider debounce 1,500 ms; "restore last speed on power-on" | Expose only the ERV Fan |

## Suggested automations

Not included (see [Roadmap](ROADMAP.md)):

- Notify when **ERV Communication** turns on.
- Notify when **ERV Proxy Link** has been off for more than 5 minutes while Proxy Bypass is off.
- Notify when **ERV Filter Life** drops below 10 %.
- Notify when supply and exhaust airflow differ by more than 15 CFM for 10 minutes.

## Recorder

The device YAML passes airflow only when it moves by 1 CFM and intake temperature when it moves by
0.2 °C, which keeps the recorder small. Finer filters (for example 0.05) record almost every 10 s sample.

Telemetry shows **unknown** while the proxy is off the buses (bypass, update, communication fault), so
history has a gap there instead of a frozen value.
