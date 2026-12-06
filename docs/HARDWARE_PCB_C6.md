# Alternative hardware: custom PCB (rev 2.0, XIAO ESP32-C6)

A single through-hole board that replaces the stacked M5Stack modules, the D-229 relay board and the
Omron relay of the [production build](HARDWARE.md). It is meant for a permanent, tidy installation in a
3D-printed wall base. The firmware component is the same; only the device YAML differs.

**Status: designed, not yet built or tested on the ERV.** The production system still runs the
M5Stack build. Read the [review findings](#review-findings-5-dec-2026) before ordering boards.

Design files: [`hardware/c6-pcb-rev2/`](../hardware/c6-pcb-rev2) (KiCad 7 project, Gerbers for PCBWay,
Digi-Key Canada BOM, schematic and assembly PDFs, the Python generator). Device YAML:
[`esphome/broan-erv-proxy-c6.yaml`](../esphome/broan-erv-proxy-c6.yaml). Build and assembly details:
[`hardware/c6-pcb-rev2/README.md`](../hardware/c6-pcb-rev2/README.md).

![PCB top and bottom copper](../hardware/c6-pcb-rev2/pcb_preview.png)

## How it differs from the production build

| Function | Production (M5Stack) | Custom PCB rev 2 |
| --- | --- | --- |
| MCU | AtomS3 Lite, ESP32-S3 dual core, chip antenna | Seeed XIAO ESP32-C6, single core RISC-V, on-board ceramic antenna (u.FL also on the module) |
| Bus A / Bus B transceivers | Tail485 + Unit RS485, auto-direction | 2 × MAX3485 (3.3 V), DE/RE driven by UART RTS (ESP-IDF RS-485 half-duplex) |
| Fail-safe bypass | D-229 4-channel electromechanical relay board | PhotoMOS: K1 AQW414 (2 Form B, closed when unpowered) joins screen and ERV; K2/K3 AQW214 (2 Form A) connect the transceivers |
| Relay driver | GPIO7 straight to the relay board inputs | Q1 2N3904 low-side switch, ~8 mA per PhotoMOS LED string from 12 V, 4.7 k pull-down holds it off at reset |
| Nest AQ+ input | Omron G7L power relay at the furnace, dry contact to GPIO38/39 | 24 VAC straight to the board: H11AA1 AC optocoupler, 3.3 k ½ W series, 1 k shunt, 10 k + 1 µF hold through zero crossings |
| Power | ERV 12 V → Tail485 converter, no fuse | ERV 12 V → 0.5 A polyfuse → 1N5819 reverse protection → RECOM R-78E 5 V → 1N5817 → XIAO 5 V |
| Bus bias / termination | Module defaults | 680 Ω bias per bus on the transceiver side; 120 Ω termination per bus by jumper (JP1, JP2), open by default |
| Indicators | None | PWR (green) and BYPASS (yellow) LEDs |
| Wiring | Wago blocks and jumpers | Screw terminals: J1 ERV (12V GND A B), J2 SCREEN (12V GND A B), J3 NEST 24VAC |
| Size | Several modules plus relay board | 65 × 64.2 mm, 2 layers, 48 through-hole parts |

The 12 V and GND to the wall screen pass straight from J1 to J2 and are never switched or fused, so the
screen keeps power whatever the board does.

## Fail-safe behaviour

```mermaid
flowchart LR
  ERV[J1 ERV A/B] --- K1{{K1 AQW414<br/>Form B<br/>closed when LED off}} --- SCR[J2 SCREEN A/B]
  ERV --- K3{{K3 AQW214<br/>Form A}} --- U3[U3 MAX3485<br/>Bus A] --- ESP[XIAO ESP32-C6]
  SCR --- K2{{K2 AQW214<br/>Form A}} --- U4[U4 MAX3485<br/>Bus B] --- ESP
  ESP -->|LINK GPIO0| Q1[Q1] -->|LED strings| K1 & K2 & K3
```

| LINK (GPIO0) | K1 | K2, K3 | Result | BYPASS LED |
| --- | --- | --- | --- | --- |
| Low, no 12 V, no firmware, booting, OTA, bypass switch on | Closed | Open | Screen wired directly to ERV | On |
| High (proxy active) | Open | Closed | Screen ↔ U4 ↔ ESP ↔ U3 ↔ ERV | Off |

The BYPASS LED shows the LINK command, not the contact state, so a failed PhotoMOS would not show on it.

## Pin map

| Function | XIAO pin | GPIO |
| --- | --- | --- |
| Bus A TX / RX / DE | D10 / D9 / D8 | 18 / 20 / 19 |
| Bus B TX / RX / DE | D4 / D2 / D3 | 22 / 2 / 21 |
| LINK (PhotoMOS + BYPASS LED) | D0 | 0 |
| Nest call (low = call) | D1 | 1 |
| RF switch power / antenna select | internal | 3 (low = on) / 14 (low = ceramic, high = u.FL) |
| Unused (next to the antenna) | D5, D6, D7 | 23, 16, 17 |

None of the used pins is an ESP32-C6 strapping pin (GPIO8, 9, 15).

## Firmware differences

`esphome/broan-erv-proxy-c6.yaml` is the production YAML with these changes:

- `esp32: variant: esp32c6`, board `esp32-c6-devkitc-1`, 4 MB flash, ESP-IDF.
- Node name `erv-proxy-c6`. Entity names are unchanged, but Home Assistant sees a new device, so entity
  IDs and history do not carry over automatically. Update the device ID in the `fan.erv` package resolver.
- UARTs use `flow_control_pin` for DE and an RX pull-up (the MAX3485 receiver is off while transmitting,
  so no TX echoes arrive; `Echo:0` is normal).
- LINK on GPIO0; Nest input on GPIO1 (no GPIO39 local ground any more).
- GPIO3 and GPIO14 held low from boot to power the RF switch and select the ceramic antenna.

The board designer validated the YAML with `esphome config` on ESPHome 2026.10.2; a full compile has not
been done yet.

## Bring-up

Follow the checks in [`hardware/c6-pcb-rev2/README.md`](../hardware/c6-pcb-rev2/README.md#bring-up-checks):
continuity through K1 unpowered, 5 V at C2 with 12 V only, PWR and BYPASS LEDs, then `[Link] UP`,
`Err:0` and `Miss:0` in the logs, then the fail-safe tests. Before replacing the production unit, run it on
a bench against the PC emulator in [`tools/`](TOOLS.md) (`erv_emulator.py bench` playing the ERV for
Bus A, and a spare screen or a second emulator on Bus B) for at least a day.

If one bus shows only checksum errors, swap that bus's A and B wires at the terminal. Avoid the
`inverted: true` workaround on the UART pins: it fixes the data, but the 680 Ω bias network would then
hold the idle line in the wrong state for the other devices.

## Enclosure

A two-part PLA+ case made for this board: a **wall base** that the board screws onto, and a **front
cover** with LED windows. Files are in
[`hardware/c6-pcb-rev2/enclosure/`](../hardware/c6-pcb-rev2/enclosure).

| File | Use |
| --- | --- |
| `stl/erv_wall_base_print_ready.stl` | Print: wall base, 71.0 × 69.3 × 8.2 mm |
| `stl/erv_front_cover_print_ready.stl` | Print: front cover, 75.0 × 73.3 × 24.2 mm |
| `step/erv_wall_base.step`, `step/erv_front_cover.step` | Exact solids for editing in any CAD tool |
| `step/erv_full_assembly_with_pcba.step` | Base, cover, board and screws assembled, for fit checks |
| `source/erv_enclosure_parametric.scad` | OpenSCAD source. Set `render_mode` to `cover_print`, `base_print`, `assembly` or `section_led` |
| `source/generate_erv_enclosure.py` | build123d generator for the STEP and STL files (writes them next to the script) |

Assembled size: 75.0 × 73.3 × 24.6 mm.

### Features

- **Wire entry:** a U-slot in the bottom (-Y) wall spans X = 7.80-56.80 mm, in line with J1, J2 and J3.
  A tongue on the wall base closes the slot flush from behind, so the cover lifts off without
  disconnecting the 10 terminal wires.
- **LED windows:** two Ø3.2 mm holes over D3 (PWR) and D4 (BYPASS), each with an internal light shroud so
  one LED does not light the other window.
- **Solid top wall and no USB-C opening.** Updates are over the air; a USB recovery flash needs the
  cover off.
- **Screws:** 4 × M2.3 × 10 mm (M2.2 also fits) pan or sunk-head self-tappers, inserted from the back of
  the base, through the board's corner holes, into pre-drilled stems in the cover. The stems clamp the
  board from the top and the base standoffs support it from below.

### Printing (Bambu Lab A1 mini, PLA+)

| Part | Orientation | Supports |
| --- | --- | --- |
| Wall base | As exported (flat back on the plate) | Off |
| Front cover | As exported (open side down) | Normal, Snug, on build plate only |

Use the same PLA+ profile as the earlier V2 case, which the screw-stem sizes were tuned on. PLA+ softens
around 55-60 °C; if the case sits against a warm duct or in a hot attic, print it in PETG or ASA instead.

### Assembly and wiring

1. Seat D3 and D4 flush on the board. The light shrouds stop about 0.7 mm above a flush-seated 3 mm LED.
2. Place the board on the wall-base standoffs.
3. Feed the cables through the U-slot area and wire J1 (ERV), J2 (SCREEN) and J3 (NEST 24VAC) with the
   cover off: `12V GND A B` on J1 and J2, Nest call and C on J3 in either order.
4. Fit the cover over the board so the tongue closes the slot behind the wires.
5. Drive the four M2.3 × 10 mm screws from the back of the base. Stop as soon as they are snug: they cut
   their own thread in PLA+.
6. Mount the base. The back face is the mounting side (designed for VHB tape).

### Fit check against the board

Checked against the rev 2 KiCad layout (enclosure X = KiCad X - 99.5, enclosure Y = 114.5 - KiCad Y):

| Feature | Board (KiCad) | Enclosure | Result |
| --- | --- | --- | --- |
| Mounting holes | H1-H4 on a 58 mm square at (103.5 / 161.5, 52.5 / 110.5) | Stems at (4 / 62, 4 / 62) | Match |
| D3 PWR LED centre | (147.27, 59.0) (pad 1 + 1.27 mm) | (47.77, 55.50) | Match |
| D4 BYPASS LED centre | (147.27, 64.5) | (47.77, 50.00) | Match |
| J1-J3 wire mouths | Pins at X 110-120.5, 126-136.5, 150-153.5; wires exit toward +Y (board bottom edge) | Slot X 7.80-56.80 on -Y | Match; about 0.5 mm spare past J3's right end |
| C1 near the H1 stem | C1 body centre (104, 60), 5 mm diameter | Stem flare 8.4 mm at the ceiling | About 1 mm clear |
| Tallest parts | 11-12 mm above the board | 14 mm inside height above the board | 2 mm spare |

## Review findings (5 Dec 2026)

Reviewed from the netlist (`generator/design.py`), schematic, layout preview, BOM and YAML. DRC and the
netlist match were not re-run here (no KiCad on the review machine).

The design is sound: the fail-safe is now solid-state and defaults to the direct link without power, the
Omron "power relay on a logic signal" concern is gone, and the board gains the fuse, reverse protection
and indicators the production build lacks.

| # | Severity | Finding | Recommendation |
| --- | --- | --- | --- |
| P1 | High | The board's YAML was branched before the 4 Dec production change and lacked the ERV Proxy Uptime and WiFi Signal sensors | Fixed in this repository: the C6 YAML now carries them. Keep both YAMLs in step from here |
| P2 | High | Wi-Fi: rev 2 drops rev 1's external antenna for the ceramic one. The production unit already sees -58 to -75 dBm next to the ERV cabinet | Check RSSI at the mounting spot first. If it is below about -70 dBm, fit a u.FL antenna to the XIAO and drive GPIO14 high |
| P3 | Medium | ESP32-C6 is single core: Wi-Fi and both bus engines share one 160 MHz core. Bus B must answer within ~450 ms and accept tokens within 250 ms | Bench test for a day and watch `Miss:`, token-accept times and `Write dropped` before going live |
| P4 | Medium | No surge or ESD protection on the RS-485 pairs or the Nest input, which run on cables to the wall screen and the furnace | Rev 3: a TVS per bus (SM712 is made for RS-485, one SOT-23 each) and one across J3 |
| P5 | Low | K1 opens and K2/K3 close on the same LED strings, so there is no break-before-make | Acceptable: the firmware quiets both buses before switching. Note it if the switching is ever made faster |
| P6 | Low | The XIAO is soldered directly, so a failed module means desoldering 14 pins | Low-profile female headers if the lid height allows |
| P7 | Low | The new node name makes a new HA device | Keep `vttouchw-stage1` as the name to reuse the friendly names, or rename the new entity IDs to the old ones in HA |
| P8 | Resolved | The wall-base enclosure was missing from the first package | Added in [Enclosure](#enclosure) |
| P9 | Info | MAX3485CPA+ in DIP costs about CAD 13 each, the largest BOM line | Fine for a one-off; an SMD transceiver would be cheaper on a future rev |
| E1 | Medium | The screws go in from the back of the base, so once the base is stuck to the wall with VHB the cover cannot come off without peeling the whole case off the wall (and VHB is single-use) | Add two screw holes or keyholes in the base, outside the board area, so the base can be screwed to the wall and the case opened in place. Or accept that servicing means removing the case |
| E2 | Low | The solid top wall has no exit for an external antenna (see P2) | PLA+ is transparent to Wi-Fi, so an adhesive FPC antenna on the inside of the top wall, on the XIAO's u.FL with GPIO14 high, needs no hole |
| E3 | Low | The LED shrouds clear a flush-seated LED by only about 0.7 mm | Seat D3 and D4 flush (noted in the assembly steps) |
| E4 | Info | A comment in `generate_erv_enclosure.py` gives the Y offset as `Y_kicad + 114.50`; the coordinates actually used are `114.50 - Y_kicad` | Fix the comment next time the generator is edited |
