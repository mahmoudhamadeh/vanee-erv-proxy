# Hardware

Two builds run the same firmware component:

| Build | Status | Section |
| --- | --- | --- |
| Main: M5Stack modules + relay board | In production | [Main hardware](#main-hardware-m5stack-build) |
| Alternative: custom PCB with XIAO ESP32-C6 | Designed, not yet built | [Alternative hardware](#alternative-hardware-custom-pcb-xiao-esp32-c6) |

## Main hardware (M5Stack build)

All proxy electronics are powered from the ERV's own 12 V terminal and mounted beside the unit in 3D-printed
housings. Only the RS-485 data pair is switched; 12 V and GND pass straight through to the wall screen.

### Bill of materials

| Qty | Part | Role | Notes |
| --- | --- | --- | --- |
| 1 | [M5Stack AtomS3 Lite](https://shop.m5stack.com/products/atoms3-lite-esp32-s3-development-kit) (ESP32-S3) | Runs the firmware | Plugs into the Tail485 by USB-C; powered at 5 V from it |
| 1 | [M5Stack ATOM Tail485](https://shop.m5stack.com/products/atom-tail485) | Bus A transceiver (to ERV) and 12 V to 5 V supply | Auto-direction transceiver, no DE pin |
| 1 | [M5Stack Unit RS485](https://shop.m5stack.com/products/rs485-unit) | Bus B transceiver (to VTTOUCHW) | Grove cable to the Atom's back header |
| 1 | D-229 4-channel 12 V relay board | Fail-safe bypass of the A/B pair on both sides | IN1-IN4 jumpered together, driven by GPIO7 |
| 1 | Omron G7L-1A-BUBJ-CB, 24 VAC coil | Isolates the Nest AQ+ 24 VAC call into a dry contact | Mounted at the furnace. See [Roadmap](ROADMAP.md) for a signal-relay upgrade |
| 1 | 220-470 Ω resistor | Series protection on the GPIO39 "local ground" | |
| 2 | Wago 221-415 | 12 V and GND distribution | |
| - | Twisted pair, 3D-printed housings | | |

### Pinout

| ESP32-S3 pin | Direction | Connected to | Config |
| --- | --- | --- | --- |
| GPIO1 | RX | Tail485 (Bus A, ERV) | `uart bus_a_erv`, 38,400 8N1, 2,048 B RX buffer |
| GPIO2 | TX | Tail485 (Bus A, ERV) | |
| GPIO6 | RX | Unit RS485 (Bus B, screen) | `uart bus_b_wall`, 38,400 8N1, 2,048 B RX buffer |
| GPIO5 | TX | Unit RS485 (Bus B, screen) | |
| GPIO7 | Out | D-229 IN1-IN4 | HIGH = relays on = proxy in path |
| GPIO38 | In | Omron G7L contact | `INPUT_PULLUP`, inverted, 2 s on/off debounce |
| GPIO39 | Out | Omron G7L contact, other side | Held LOW (`ALWAYS_OFF`) as an isolated local ground |

### Wiring

```mermaid
flowchart LR
  subgraph ERVT[ERV terminal block]
    E12[+12 V]
    EG[GND]
    EA[A / D+]
    EB[B / D-]
  end
  subgraph SCRT[VTTOUCHW]
    S12[+12 V]
    SG[GND]
    SA[A / D+]
    SB[B / D-]
  end
  subgraph RB[D-229 relay board]
    R12["Relays 1+2 (screen side)<br/>COM = screen A/B"]
    R34["Relays 3+4 (ERV side)<br/>COM = ERV A/B"]
  end
  E12 --- W1((Wago 12 V)) --- S12
  EG --- W2((Wago GND)) --- SG
  W1 --- TAIL[Tail485 12 V in]
  W2 --- TAIL
  W1 --- RBV[D-229 VCC]
  W2 --- RBG[D-229 GND]
  EA --- R34
  EB --- R34
  SA --- R12
  SB --- R12
  R34 -- NO --> TAIL485AB[Tail485 A/B<br/>Bus A]
  R12 -- NO --> U485AB[Unit RS485 A/B<br/>Bus B]
  R34 -- NC --- R12
```

- Each relay's **COM** goes to the device wire, **NC** of the screen-side relay goes to **NC** of the matching
  ERV-side relay (direct link), and **NO** goes to the transceiver for that bus.
- Wire A and wire B are switched identically, one relay each per side (4 relays total).
- 12 V and GND are never switched: the screen stays powered in every state.
- Mind the naming: on most RS-485 modules **A = D-** and **B = D+**, the opposite of the ERV label. If a bus
  shows only checksum errors, swap A and B on that bus.

### Relay states

| GPIO7 | Relay contacts | Result |
| --- | --- | --- |
| LOW, ESP unpowered, booting, flashing | NC closed | Screen wired directly to ERV, exactly as from the factory |
| HIGH | NO closed | Screen ↔ Unit RS485 ↔ ESP ↔ Tail485 ↔ ERV |

The firmware drives GPIO7 HIGH only 5 s after boot and only when the Proxy Bypass switch is off.

### Nest AQ+ input

The Nest Learning Thermostat (4th gen) drives its AQ+ terminal with 24 VAC to call for ventilation.

- Omron G7L coil: AQ+ terminal and furnace C.
- Omron G7L contact (terminals 4 and 6): GPIO38 and GPIO39 on the Atom.
- GPIO39 is held LOW so the contact has its own ground, instead of splicing into the RS-485 bus ground.
- Nest settings: ventilation on AQ+ (1-wire), **"ventilation requires the fan" OFF**, because the ERV's own
  furnace interlock already runs the blower.

### Power

- Source: ERV 12 V terminal, through the Wago blocks, to the Tail485 (which feeds the Atom 5 V), the D-229
  VCC and the screen.
- Both D-229 grounds go to ERV GND.
- Recommended: an inline fuse of about 500 mA on the proxy's 12 V branch (see [Roadmap](ROADMAP.md)).

### Termination and biasing

The ERV-to-screen run is short. Record whether each transceiver's 120 Ω terminator is enabled on your
build. Leave termination off unless you see framing or checksum errors that a swap of A/B does not fix.

### Placement and radio

The Atom's chip antenna sits next to the ERV's metal cabinet. The production unit sees -58 to -75 dBm
(average -65 dBm). If yours is worse than -70 dBm, relocate the Atom, use an external-antenna ESP32-S3,
or move to wired Ethernet.

## Alternative hardware: custom PCB (XIAO ESP32-C6)

A single through-hole board that replaces the stacked M5Stack modules, the D-229 relay board and the
Omron relay of the main build. It is meant for a permanent, tidy installation in a
3D-printed wall base. The firmware component is the same; only the device YAML differs.

**Status: designed, not yet built or tested on the ERV.** The production system still runs the
M5Stack build. Read the [design review](#design-review) before ordering boards.

Design files: [`hardware/c6-pcb-rev2/`](../hardware/c6-pcb-rev2) (KiCad 7 project, Gerbers for PCBWay,
Digi-Key Canada BOM, schematic and assembly PDFs, the Python generator). Device YAML:
[`esphome/broan-erv-proxy-c6.yaml`](../esphome/broan-erv-proxy-c6.yaml). Build and assembly details:
[`hardware/c6-pcb-rev2/README.md`](../hardware/c6-pcb-rev2/README.md).

![PCB top and bottom copper](../hardware/c6-pcb-rev2/pcb_preview.png)

### How it differs from the main build

| Function | Main build (M5Stack) | Custom PCB |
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

### Bill of materials

Digi-Key Canada part numbers; the same list as [`BOM_digikey_ca.csv`](../hardware/c6-pcb-rev2/BOM_digikey_ca.csv). All parts are through-hole.

| Qty | Ref | Part | Manufacturer / MPN | Digi-Key (CA) | Note |
| --- | --- | --- | --- | --- | --- |
| 1 | U1 | Seeed Studio XIAO ESP32-C6 (ceramic antenna), 2 x 1x7 male headers in the box | Seeed Technology 113991254 | 1597-113991254-ND | Or 102010636 (headers already soldered), 1597-102010636-ND, CAD 9.83. Solder the XIAO straight to the board on its male headers |
| 1 | U2 | DC/DC 5 V 1 A, SIP-3, 8-28 V in | RECOM R-78E5.0-1.0 | 945-2201-ND |  |
| 2 | U3 U4 | RS-485 transceiver 3.3 V, PDIP-8 | Analog Devices/Maxim MAX3485CPA+ | MAX3485CPA+-ND |  |
| 1 | U5 | AC-input optocoupler, DIP-6 | Vishay H11AA1 | 751-1276-5-ND |  |
| 1 | K1 | PhotoMOS 2 Form B (normally closed), DIP-8 | Panasonic AQW414 | 255-1161-5-ND |  |
| 2 | K2 K3 | PhotoMOS 2 Form A (normally open), DIP-8 | Panasonic AQW214 | 255-1158-5-ND |  |
| 2 | Q1 Q2 | NPN 40 V 200 mA, TO-92 | onsemi 2N3904BU | 2N3904FS-ND | Q1 drives the PhotoMOS LEDs, Q2 the BYPASS LED |
| 1 | D3 | LED 3 mm green, diffused (PWR) | Kingbright WP710A10GD | 754-1603-ND |  |
| 1 | D4 | LED 3 mm yellow, diffused (BYPASS) | Kingbright WP710A10YD | 754-1602-ND | Any 3 mm amber/yellow/red LED works |
| 1 | F1 | PTC resettable fuse 0.5 A hold, 60 V, radial | Bourns MF-R050 | MF-R050-ND |  |
| 1 | D1 | Schottky 40 V 1 A, DO-41 (stand up, band = K) | onsemi 1N5819RLG | 1N5819RLGOSCT-ND |  |
| 1 | D2 | Schottky 20 V 1 A, DO-41 (stand up, band = K) | onsemi 1N5817RLG |  | Search the MPN on digikey.ca |
| 2 | C1 C2 | 22 uF 35 V electrolytic, 5 x 11 mm, 2.0 mm pitch | Panasonic EEU-FC1V220 | P11230-ND |  |
| 2 | C3 C4 | 100 nF 50 V X7R ceramic, 2.54 mm | KEMET C315C104K5R5TA |  | Search the MPN on digikey.ca |
| 1 | C5 | 1 uF 50 V X7R ceramic, 2.54 mm | KEMET C320C105K5R5TA | 399-C320C105K5R5TA-ND |  |
| 3 | R1 R2 R18 | 4.7 k 1/4 W 5% carbon film | Stackpole CF14JT4K70 | CF14JT4K70CT-ND |  |
| 3 | R3 R4 R14 | 1 k 1/4 W | Stackpole CF14JT1K00 | CF14JT1K00CT-ND |  |
| 4 | R5 R6 R15 R19 | 10 k 1/4 W | Stackpole CF14JT10K0 | CF14JT10K0CT-ND |  |
| 5 | R7 R8 R9 R10 R16 | 680 R 1/4 W | Stackpole CF14JT680R | CF14JT680RCT-ND |  |
| 1 | R17 | 1.5 k 1/4 W | Stackpole CF14JT1K50 | CF14JT1K50CT-ND |  |
| 2 | R11 R12 | 120 R 1/4 W (termination, only used with a jumper) | Stackpole CF14JT120R | CF14JT120RCT-ND |  |
| 1 | R13 | 3.3 k 1/2 W | Stackpole CF12JT3K30 | CF12JT3K30CT-ND |  |
| 2 | J1 J2 | Screw terminal 4-pos 3.5 mm, side entry | Phoenix Contact 1984633 | 277-1860-ND |  |
| 1 | J3 | Screw terminal 2-pos 3.5 mm, side entry | Phoenix Contact 1984617 |  | Search the MPN on digikey.ca |
| 1 | JP1 JP2 | Break-away male header (cut 2 x 2 pins) | Sullins PRPC040SAAN-RC | S1011EC-40-ND |  |
| 2 | JP1 JP2 | Jumper shunt 2.54 mm (only if termination is needed) | Sullins SPC02SYAN | S9001-ND | Optional |
| 6 | U3 U4 U5 K1 K2 K3 | Optional DIP sockets: 5 x 8-pin, 1 x 6-pin | Mill-Max / On Shore  |  | Optional - nothing sits under the XIAO any more, so all six can be socketed |
| 4 | H1-H4 | M3 screws, about 8 mm, into the wall-base standoffs |   |  | The standoff holes are 2.65 mm: use thread-forming screws for plastic (or M2.5) |

### Fail-safe behaviour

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

### Pin map

| Function | XIAO pin | GPIO |
| --- | --- | --- |
| Bus A TX / RX / DE | D10 / D9 / D8 | 18 / 20 / 19 |
| Bus B TX / RX / DE | D4 / D2 / D3 | 22 / 2 / 21 |
| LINK (PhotoMOS + BYPASS LED) | D0 | 0 |
| Nest call (low = call) | D1 | 1 |
| RF switch power / antenna select | internal | 3 (low = on) / 14 (low = ceramic, high = u.FL) |
| Unused (next to the antenna) | D5, D6, D7 | 23, 16, 17 |

None of the used pins is an ESP32-C6 strapping pin (GPIO8, 9, 15).

### Firmware differences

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

### Bring-up

Follow the checks in [`hardware/c6-pcb-rev2/README.md`](../hardware/c6-pcb-rev2/README.md#bring-up-checks):
continuity through K1 unpowered, 5 V at C2 with 12 V only, PWR and BYPASS LEDs, then `[Link] UP`,
`Err:0` and `Miss:0` in the logs, then the fail-safe tests. Before replacing the main build, run it on
a bench against the PC emulator in [`tools/`](TOOLS.md) (`erv_emulator.py bench` playing the ERV for
Bus A, and a spare screen or a second emulator on Bus B) for at least a day.

If one bus shows only checksum errors, swap that bus's A and B wires at the terminal. Avoid the
`inverted: true` workaround on the UART pins: it fixes the data, but the 680 Ω bias network would then
hold the idle line in the wrong state for the other devices.

### Enclosure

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

#### Features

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

#### Printing (Bambu Lab A1 mini, PLA+)

| Part | Orientation | Supports |
| --- | --- | --- |
| Wall base | As exported (flat back on the plate) | Off |
| Front cover | As exported (open side down) | Normal, Snug, on build plate only |

The screw-stem sizes were tuned on a PLA+ test coupon; use the same filament profile. PLA+ softens
around 55-60 °C; if the case sits against a warm duct or in a hot attic, print it in PETG or ASA instead.

#### Assembly and wiring

1. Seat D3 and D4 flush on the board. The light shrouds stop about 0.7 mm above a flush-seated 3 mm LED.
2. Place the board on the wall-base standoffs.
3. Feed the cables through the U-slot area and wire J1 (ERV), J2 (SCREEN) and J3 (NEST 24VAC) with the
   cover off: `12V GND A B` on J1 and J2, Nest call and C on J3 in either order.
4. Fit the cover over the board so the tongue closes the slot behind the wires.
5. Drive the four M2.3 × 10 mm screws from the back of the base. Stop as soon as they are snug: they cut
   their own thread in PLA+.
6. Mount the base. The back face is the mounting side (designed for VHB tape).

#### Fit check against the board

Checked against the KiCad layout (enclosure X = KiCad X - 99.5, enclosure Y = 114.5 - KiCad Y):

| Feature | Board (KiCad) | Enclosure | Result |
| --- | --- | --- | --- |
| Mounting holes | H1-H4 on a 58 mm square at (103.5 / 161.5, 52.5 / 110.5) | Stems at (4 / 62, 4 / 62) | Match |
| D3 PWR LED centre | (147.27, 59.0) (pad 1 + 1.27 mm) | (47.77, 55.50) | Match |
| D4 BYPASS LED centre | (147.27, 64.5) | (47.77, 50.00) | Match |
| J1-J3 wire mouths | Pins at X 110-120.5, 126-136.5, 150-153.5; wires exit toward +Y (board bottom edge) | Slot X 7.80-56.80 on -Y | Match; about 0.5 mm spare past J3's right end |
| C1 near the H1 stem | C1 body centre (104, 60), 5 mm diameter | Stem flare 8.4 mm at the ceiling | About 1 mm clear |
| Tallest parts | 11-12 mm above the board | 14 mm inside height above the board | 2 mm spare |

### Design review

Reviewed from the netlist (`generator/design.py`), schematic, layout preview, BOM and YAML. DRC and the
netlist match were not re-run here (no KiCad on the review machine).

The design is sound: the fail-safe is now solid-state and defaults to the direct link without power, the
Omron "power relay on a logic signal" concern is gone, and the board gains the fuse, reverse protection
and indicators the production build lacks.

| # | Severity | Finding | Recommendation |
| --- | --- | --- | --- |
| P1 | High | The board's YAML lacked the ERV Proxy Uptime and WiFi Signal sensors that the main build has | Fixed in this repository. Keep both YAMLs in step |
| P2 | High | Wi-Fi: the board relies on the XIAO's ceramic antenna. The main build already sees -58 to -75 dBm next to the ERV cabinet | Check RSSI at the mounting spot first. If it is below about -70 dBm, fit a u.FL antenna to the XIAO and drive GPIO14 high |
| P3 | Medium | ESP32-C6 is single core: Wi-Fi and both bus engines share one 160 MHz core. Bus B must answer within ~450 ms and accept tokens within 250 ms | Bench test for a day and watch `Miss:`, token-accept times and `Write dropped` before going live |
| P4 | Medium | No surge or ESD protection on the RS-485 pairs or the Nest input, which run on cables to the wall screen and the furnace | Next revision: a TVS per bus (SM712 is made for RS-485, one SOT-23 each) and one across J3 |
| P5 | Low | K1 opens and K2/K3 close on the same LED strings, so there is no break-before-make | Acceptable: the firmware quiets both buses before switching. Note it if the switching is ever made faster |
| P6 | Low | The XIAO is soldered directly, so a failed module means desoldering 14 pins | Low-profile female headers if the lid height allows |
| P7 | Low | The new node name makes a new HA device | Keep `vttouchw-stage1` as the name to reuse the friendly names, or rename the new entity IDs to the old ones in HA |
| P9 | Info | MAX3485CPA+ in DIP costs about CAD 13 each, the largest BOM line | Fine for a one-off; an SMD transceiver would be cheaper on a future revision |
| E1 | Medium | The screws go in from the back of the base, so once the base is stuck to the wall with VHB the cover cannot come off without peeling the whole case off the wall (and VHB is single-use) | Add two screw holes or keyholes in the base, outside the board area, so the base can be screwed to the wall and the case opened in place. Or accept that servicing means removing the case |
| E2 | Low | The solid top wall has no exit for an external antenna (see P2) | PLA+ is transparent to Wi-Fi, so an adhesive FPC antenna on the inside of the top wall, on the XIAO's u.FL with GPIO14 high, needs no hole |
| E3 | Low | The LED shrouds clear a flush-seated LED by only about 0.7 mm | Seat D3 and D4 flush (noted in the assembly steps) |
| E4 | Info | A comment in `generate_erv_enclosure.py` gives the Y offset as `Y_kicad + 114.50`; the coordinates actually used are `114.50 - Y_kicad` | Fix the comment next time the generator is edited |
