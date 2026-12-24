# Installation

Plan about two hours. The ERV keeps working on its own wall screen through every step except the few
minutes the wiring is open.

## 1. Before you start

- Photograph and label the existing ERV ↔ VTTOUCHW wiring (12 V, GND, A/D+, B/D-).
- Confirm your screen is a VTTOUCHW and your ERV has the matching 4-wire terminal.
- Have the parts from [Hardware](HARDWARE.md).

## 2. Bench build and first flash

1. Assemble AtomS3 Lite + Tail485 and connect the Unit RS485 to the Atom's back header (5V, GND, G5, G6).
2. Wire the D-229 inputs IN1-IN4 together to GPIO7.
3. In your ESPHome config folder:

   ```text
   esphome/
   ├── vanee-erv-proxy.yaml        (from esphome/ in this repo)
   ├── secrets.yaml                (from esphome/secrets.example.yaml)
   └── my_components/
       └── broan_erv_proxy/        (from components/ in this repo)
   ```

   Or keep the YAML's `external_components` pointing at this repository (see the README).
4. Fill `secrets.yaml` from `esphome/secrets.example.yaml` (see [Security](#security)).
5. Flash over USB the first time: `esphome run vanee-erv-proxy.yaml`.

### Security

The device YAML uses:

| Feature | Secret in `secrets.yaml` |
| --- | --- |
| Noise encryption on the Home Assistant API | `VanEE_api_key` (32 random bytes, base64: `openssl rand -base64 32`) |
| Fallback access point if the ESP cannot join Wi-Fi (API and OTA at 192.168.4.1, no web server) | `VanEE_fallback_password` |
| Encrypted OTA updates with the same API key (ESPHome 2026.9 and later) | none |

Encrypted OTA needs two installs on a node whose running firmware has no API key yet:

1. Comment out `encryption:` under `ota:` and install. The device now offers encryption.
2. Restore `encryption:` and install again. This install already travels encrypted; if it succeeds, OTA
   encryption is active.

The `Encryption: ...` lines are printed at the `CONFIG` log level, so with the YAML's `INFO` level they do
not appear in the log. A successful second install is the confirmation.

Home Assistant normally takes the new key from ESPHome Builder on its own. If it does not, it asks for it:

A brand-new node flashed over USB can have both enabled in the first install. OTA encryption and an OTA
`password:` cannot be combined, so the YAML uses no OTA password.

Settings → Devices & services → ESPHome → the ERV entry → **Reconfigure**, then paste the same key.

## 3. Install at the ERV

With the ERV powered off:

1. Run 12 V and GND from the ERV terminal through the Wago blocks to the Tail485, the D-229 and the screen.
2. ERV A and B → COM of relays 3 and 4. Screen A and B → COM of relays 1 and 2.
3. NC of relay 1 ↔ NC of relay 3, NC of relay 2 ↔ NC of relay 4 (the direct link).
4. NO of relays 3/4 → Tail485 A/B (Bus A). NO of relays 1/2 → Unit RS485 A/B (Bus B).
5. Power the ERV with the ESP unplugged first: the screen must work normally through the NC contacts.
   If it does not, fix the NC wiring before going further.

## 4. Commissioning

Power the ESP and open the logs (`esphome logs vanee-erv-proxy.yaml`). Expected within ~10 s:

| Log line | Meaning |
| --- | --- |
| `[Link] UP: re-reading the ERV before serving the screen` | Relays switched on at +5 s |
| `[Bus A] Initial register sweep from real ERV complete! Enabling Bus B.` | Bus A works |
| `[Bus B] Cache ready … ms after link up` | Screen is about to be served |
| `>>> [Bus B] VTTOUCHW (0x12) accepted first token offer!` | Screen works through the proxy |
| `BOOT | … 0 static values differed` | Seeds match your unit |
| `PROXY | BusA(ERV) … Err:0 | BusB(Wall) … Err:0 Miss:0` | Healthy, every 15 s |

If either bus shows only `Err` counts, swap A and B on that bus. If the boot report lists differing
registers, your unit differs from the reference unit: keep "Just a sensor in HA" until you have checked them.

## 5. Home Assistant

1. Adopt the device in Settings → Devices & services → ESPHome (enter the encryption key).
2. Leave "Allow the device to perform Home Assistant actions" off; it is not needed.
3. Optional, Google Home: map **ERV Fan** as an Air Purifier in Matter Hub, with **ERV Filter Life** as its
   filter sensor (see [Home Assistant](HOME_ASSISTANT.md#google-home-bridge-pick-one-never-both)).
4. Optional, Nest: wire the Omron G7L, set the Nest's AQ+ ventilation with "requires the fan" off, check
   that **Nest Wants Ventilation** follows the Nest, then select **Nest in charge**. Set `weather_entity` at the
   top of the device YAML to a weather entity with a dew point (Met.no has one) for the summer band.

## 6. Acceptance checks

- Change modes on the screen: HA follows within ~1 s.
- Change modes in HA: the screen follows; no "Error 1" or E50.
- Turn **Proxy Bypass** on and off: the screen keeps working, ERV Status shows "Bypassed (screen only)",
  then "Normal".
- Unplug the ESP: the screen keeps working (NC contacts).
