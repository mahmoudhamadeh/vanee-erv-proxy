# VanEE ERV proxy, custom PCB (rev 2.0, XIAO ESP32-C6)

Rev 2 of the through-hole proxy board, sized to sit on the four standoffs of `wall_base_print_ready_v2.scad`.

- **Board:** 65.0 × 64.2 mm, 2 layers, rounded corners (2.5 mm).
- **Holes:** 4 × 3.2 mm, on a 58.0 mm square that matches the standoff centres (X/Y = 4 and 62 mm in the SCAD).
- **Parts:** 48, all through-hole.
- **Checks:** fully routed with ground pour on both sides. DRC: 0 violations, 0 unconnected. The schematic and PCB netlists match.

## What changed from rev 1

| Rev 1 | Rev 2 |
| --- | --- |
| XIAO ESP32-C5 on two female sockets, external FPC antenna | XIAO ESP32-C6, soldered straight to the board on its male headers. Uses the C6's on-board ceramic antenna. |
| U4 and C4 under the XIAO | Nothing under the XIAO. U4/C4 moved to the Bus B area on the right. |
| 54 × 57 mm, generic hole positions | 65 × 64.2 mm, holes on the wall-base standoffs |
| No indicators | D3 green **PWR** LED and D4 yellow **BYPASS** LED, with a second transistor (Q2) |

**XIAO position:**
- The antenna end is at the top edge, which is the arrow side of the wall base.
- No copper on either layer under the antenna end or out to the board edge.
- The USB-C socket points into the board, with a clear area in front of it so you can plug in a cable with the board mounted.
- The three XIAO pins next to the antenna (D5, D6, D7) are left unused.

**Pin map:** XIAO pins row spacing (15.24 mm) and pitch (2.54 mm) come from Seeed's own `XIAO-ESP32-C6-DIP` KiCad footprint.

| Bus | TX | RX | DE |
| --- | --- | --- | --- |
| A (ERV) | GPIO18 (D10) | GPIO20 (D9) | GPIO19 (D8) |
| B (screen) | GPIO22 (D4) | GPIO2 (D2) | GPIO21 (D3) |

- LINK: GPIO0 (D0).
- Nest: GPIO1 (D1).
- None of these is a C6 strapping pin.
- GPIO16 (the UART0 TX that prints boot messages) is not used for LINK, so the PhotoMOS can't flicker at reset.

## Driver and protection: what is on the board

- **Transistor driver: yes, Q1 (2N3904).**
  - It is a low-side switch for the two PhotoMOS LED strings: 12 V → 1 k → three PhotoMOS LEDs in series → Q1, about 8 mA each.
  - Base: R1 4.7 k from LINK; R2 4.7 k pull-down keeps it off at reset or with no firmware.
  - The ESP pin only supplies about 0.5 mA.
- **Flyback diodes: none, and none are needed.**
  - A flyback diode protects the transistor from the voltage spike a relay *coil* makes when it switches off.
  - This board has no coils. K1–K3 are PhotoMOS solid-state relays, and their inputs are plain LEDs, which make no spike.
  - The D-229 relay board and the Omron relay that needed flyback diodes are both gone.
  - A diode across an LED string would do nothing.

## JP1 / JP2: 120 Ω bus termination

- **What they are:** two 2-pin headers.
  - A jumper on JP1 puts R11 (120 Ω) across A–B of Bus A (ERV side).
  - A jumper on JP2 puts R12 across Bus B (screen side).
- **Where it applies:** on the transceiver side of the PhotoMOS, so it only matters while the proxy is active. In bypass the screen↔ERV wiring is untouched.
- **Default: leave both open.**
  - The screen and ERV already talk over their own cable without anything added.
  - At 38 400 baud over a few metres of cable, reflections are not a problem.
  - The screen or ERV may already terminate the line, and a second terminator only loads the bus.
- **When to fit one:** if a long run (tens of metres) shows checksum errors on one bus.
- **Bias:** the 680 Ω bias resistors still hold the idle line above the 200 mV threshold with a terminator fitted.

## Indicators

| LED | On when | How |
| --- | --- | --- |
| D3 PWR (green) | The XIAO's 3V3 is up: 12 V in → fuse → 5 V converter → XIAO regulator all working | 680 Ω from 3V3, about 1.6 mA |
| D4 BYPASS (yellow) | LINK is low: no power to the ESP, no firmware, booting, OTA in progress, or "Proxy Bypass" switched on. The screen is then wired straight to the ERV. | 1.5 k from 5 V. Q2 (base from LINK through R18 4.7 k, R19 10 k pull-down) shorts it out while the proxy is active. |

- **Proxy running normally:** PWR on, BYPASS off.
- **What BYPASS shows:** the LINK command, not the contact state. A failed PhotoMOS would not show on it.
- **If 12 V is missing:** both LEDs are off.

## Files

| File | What it is |
| --- | --- |
| `kicad/` | KiCad project (`.kicad_pro`, `.kicad_sch`, `.kicad_pcb`), project symbol and footprint libraries (XIAO C6, AQW214/414), lib tables. Made with KiCad 7.0; KiCad 8/9 will offer to upgrade it. |
| `erv_proxy_rev2_gerbers_PCBWay.zip` | Gerbers + Excellon drills (PTH and NPTH separate). Upload as-is. |
| `BOM_digikey_ca.csv` | Bill of materials with Digi-Key Canada part numbers. |
| `erv_proxy_schematic.pdf` | One-page schematic. |
| `assembly_top.pdf` | Top silkscreen + outlines. Print at 100 % to place parts. |
| `pcb_preview.png` | Top and bottom copper. |
| `fit_check_wall_base.png` | Board outline, holes and parts drawn over the SCAD wall base. |
| `firmware/broan-erv-proxy-c6.yaml` | ESPHome YAML for this board. The `broan_erv_proxy` component is unchanged. |
| `generator/` | The Python scripts that produced the schematic and board from `design.py`. |

## PCBWay order settings

- **Board:** 2 layers, FR-4, 1.6 mm, 1 oz copper, HASL lead-free, any mask colour, white silk; size 65 × 64.2 mm.
- **Design rules:** minimum track 0.30 mm, minimum clearance 0.25 mm, smallest hole 0.4 mm. All are standard 6/6 mil.

## Enclosure fit

- **Clearance:** the board sits about 0.8–1.4 mm inside the wall-base pocket on every side.
- **Underside:** the standoff tops are 4.2 mm above the floor, so trim leads on the underside to 2 mm or less.
- **Standoff holes:** 2.65 mm. Use thread-forming screws for plastic: M3 bites, or M2.5 for a lighter grip.
- **Lid height:** the tallest parts are about 11–12 mm above the board (R-78E, C1/C2, terminals, standing resistors). The XIAO on its headers is about 6 mm. Make sure the lid clears that.

## Assembly order (lowest parts first)

1. **Resistors, standing up:**

   | Value | Parts |
   | --- | --- |
   | 4.7 k | R1, R2, R18 |
   | 1 k | R3, R4, R14 |
   | 10 k | R5, R6, R15, R19 |
   | 680 R | R7–R10, R16 |
   | 1.5 k | R17 |
   | 120 R | R11, R12 |
   | 3.3 k 1/2 W | R13 |

2. **Diodes:** D1 1N5819, D2 1N5817, standing, band (K) up.
3. **DIP chips** (sockets optional):
   - K1 = AQW414 (Form B)
   - K2/K3 = AQW214
   - U3/U4 = MAX3485
   - U5 = H11AA1
   - Pin 1 is the square pad.
4. **Small parts:**
   - C3, C4 100 nF; C5 1 µF.
   - Q1, Q2 2N3904 (flat side as drawn).
   - F1.
   - D3 green and D4 yellow LEDs: the long leg goes in the round pad, the flat side on the square pad (cathode).
5. **Tall parts:** C1/C2 (+ on the square pad), U2 R-78E, JP1/JP2, J1–J3 (wire entry toward the bottom edge).
6. **XIAO, last:**
   1. Flash it over USB first (see below).
   2. Solder its two 7-pin male headers to the module, or buy the pre-soldered version.
   3. Put it on the board with the USB end toward the middle of the board and the antenna end at the top edge, as on the silkscreen.
   4. Solder all 14 pins.

## Wiring

- **J1 ERV and J2 SCREEN:** `12V  GND  A  B`. Use the same colours on both.
- **J3 NEST:** Nest ventilation call (24 VAC) + C, either order.

## Bring-up checks

1. **Unpowered:**
   - J1-A ↔ J2-A and J1-B ↔ J2-B read about 25–35 Ω (through K1).
   - J1-A ↔ U3 pin 6 is open.
2. **12 V only, before the XIAO is fitted:**
   - About 5 V at C2.
   - The screen works normally.
3. **XIAO fitted, no firmware yet** (or before the 5 s link delay): PWR on, BYPASS on.
4. **Running:**
   - About 5 s after boot, `[Link] UP` appears, BYPASS goes off, and J1-A ↔ J2-A goes open.
   - The status line shows `Err:0` and `Miss:0`.
   - `Echo:0` is normal with the MAX3485.
5. **Checksum errors on one bus only:** add `inverted: true` to that UART's `tx_pin` and `rx_pin`. This is the same as swapping A/B.
6. **Fail-safe:** "Proxy Bypass" on, an OTA update, or 12 V off at the XIAO → BYPASS lights and the screen keeps working.

## Firmware (`broan-erv-proxy-c6.yaml`)

- **Board:** `esp32: variant: esp32c6`, `board: esp32-c6-devkitc-1`, 4 MB flash, ESP-IDF.
- **Device name:** `erv-proxy-c6`. Entity names are unchanged.
- **Antenna:** two internal GPIO switches hold GPIO3 low (RF switch powered) and GPIO14 low (ceramic antenna) from boot.
- **Validation:** checked with `esphome config` (ESPHome 2026.10.2). A full compile was not possible in my workspace because Espressif's download servers are blocked there. Compile it in your dashboard.
- **Single core:** the C6 has one main core, like the C5. Watch `Miss:` in the first day of logs.
- **Home Assistant:** use the same `erv_google_home.yaml` package. Replace the device_id in `sensor.erv_entity_resolver` with the new device's.

## Electrical notes

- **12 V tap:** F1 MF-R050 → D1 → R-78E5.0-1.0 → D2 → XIAO 5V. The XIAO's 3V3 feeds both transceivers, the bias networks, the opto pull-up and the PWR LED (under 35 mA total).
- **PhotoMOS LEDs:** about 8 mA per string (recommended range 5–30 mA).
- **Opto input:** 3.3 k 1/2 W series and a 1 k shunt. A 10 k pull-up + 1 µF hold the input through the AC zero crossings.
