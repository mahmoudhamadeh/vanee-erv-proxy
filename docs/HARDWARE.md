# Hardware

Two builds run the same firmware component:

| Build | Status | Section |
| --- | --- | --- |
| Main: M5Stack modules + relay board | Validated | [Main hardware](#main-hardware-m5stack-build) |
| Alternative: custom PCB with XIAO ESP32-C6 | Experimental, not tested | [Alternative hardware](#alternative-hardware-custom-pcb-xiao-esp32-c6) |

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
| - | Twisted pair, 3D-printed housings (see [Enclosure](#enclosure)) | | |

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

The Atom's chip antenna sits next to the ERV's metal cabinet, which weakens Wi-Fi. Check **ERV Proxy WiFi
Signal** after installing. If it is below about -70 dBm, relocate the Atom, use an external-antenna
ESP32-S3, or move to wired Ethernet.

### Enclosure

Two 3D-printed housings for the main hardware, in
[`hardware/m5stack-build/enclosure/`](../hardware/m5stack-build/enclosure):

| File | Holds | Size (mm) |
| --- | --- | --- |
| `M5Stack_RS485_Bridge_Enclosure.stl` | AtomS3 Lite on the ATOM Tail485, and the Unit RS485 | 160.6 × 88.8 × 26.0 |
| `OONO_D229_Enclosure_Bottom.stl` | D-229 relay board, base | 85.6 × 77.6 × 14.0 |
| `OONO_D229_Enclosure_Top.stl` | D-229 relay board, lid | 85.6 × 77.6 × 18.2 |

Print notes:

- The files are already oriented for printing, flat side on the plate.
- PLA+ works for indoor mounting beside the ERV. Use PETG or ASA if the housings sit against a warm surface.
- All three parts fit a 180 × 180 mm bed (for example a Bambu Lab A1 mini).
- Check the slicer preview for overhangs and add supports only where it shows them.

## Alternative hardware: custom PCB (XIAO ESP32-C6)

A single through-hole board that replaces the stacked M5Stack modules, the D-229 relay board and the
Omron relay of the main build. It is meant for a permanent, tidy installation in a
3D-printed wall base. The firmware component is the same; only the device YAML differs.

**Status: experimental.** Designed, but not yet built or tested on an ERV. Use the main hardware for a
validated installation.

Design files: [`hardware/c6-pcb-rev2/`](../hardware/c6-pcb-rev2) (rev 2.3: KiCad 7 project, Gerbers for PCBWay,
Digi-Key Canada BOM, schematic and assembly PDFs, the Python generator). Device YAML:
[`esphome/vanee-erv-proxy-c6.yaml`](../esphome/vanee-erv-proxy-c6.yaml). Build and assembly details:
[`hardware/c6-pcb-rev2/README.md`](../hardware/c6-pcb-rev2/README.md).

![3D view of the board](../hardware/c6-pcb-rev2/pcb_3d_top.jpg)

### How it differs from the main build

| Function | Main build (M5Stack) | Custom PCB |
| --- | --- | --- |
| MCU | AtomS3 Lite, ESP32-S3 dual core, chip antenna | Seeed XIAO ESP32-C6, single core RISC-V, on-board ceramic antenna (u.FL also on the module) |
| Bus A / Bus B transceivers | Tail485 + Unit RS485, auto-direction | 2 × MAX3483E (3.3 V, ±15 kV ESD, slew-limited), DE/RE driven by UART RTS (ESP-IDF RS-485 half-duplex) |
| Fail-safe bypass | D-229 4-channel electromechanical relay board | PhotoMOS: K1 (two AQY412EH or one AQW414, closed when unpowered) joins screen and ERV; K2/K3 AQW212EH (normally open) connect the transceivers |
| Relay driver | GPIO7 straight to the relay board inputs | Two 2N3904 drives, about 9 mA per LED string from 12 V: Q1 opens the bypass, Q3 connects the transceivers. Pull-downs hold both off at reset |
| Nest AQ+ input | Omron G7L power relay at the furnace, dry contact to GPIO38/39 | 24 VAC straight to the board: H11AA1 AC optocoupler, 3.3 k 1 W flameproof series resistor, 1 k shunt, P6KE56CA surge clamp, at least 5.2 mm from the low-voltage side |
| Power | ERV 12 V → Tail485 converter, no fuse | ERV 12 V → 0.5 A polyfuse → 1N5819 reverse protection → RECOM R-78E 5 V → 1N5819 → XIAO 5 V, with a P6KE18A surge clamp after the fuse |
| Bus bias / termination | Module defaults | 470 Ω bias per bus on the transceiver side; 120 Ω termination per bus by jumper (JP1, JP2), open by default |
| Surge protection | None | SA12CA clamp on each bus wire, P6KE18A on 12 V, P6KE56CA on the Nest input |
| Indicators | None | PWR (green) and BYPASS (yellow) LEDs |
| Wiring | Wago blocks and jumpers | Screw terminals: J1 ERV (12V GND A B), J2 SCREEN (12V GND A B), J3 NEST 24VAC |
| Size | Several modules plus relay board | 65 × 64.2 mm, 2 layers, 63 footprints, all through-hole |

The 12 V and GND to the wall screen pass straight from J1 to J2 and are never switched or fused, so the
screen keeps power whatever the board does.

### Bill of materials

Digi-Key Canada part numbers; the same list as [`BOM_digikey_ca.csv`](../hardware/c6-pcb-rev2/BOM_digikey_ca.csv). All parts are through-hole. K1 takes option A **or** option B, not both.

| Qty | Ref | Part | Manufacturer / MPN | Digi-Key (CA) | Note |
| --- | --- | --- | --- | --- | --- |
| 1 | U1 | Seeed Studio XIAO ESP32-C6 (ceramic antenna), 2 x 1x7 male headers in the box | Seeed Technology 113991254 | 1597-113991254-ND | Or 102010636 (headers pre-soldered), 1597-102010636-ND, CAD 9.83. Solder the XIAO straight to the board on its 2.54 mm male headers |
| 1 | U2 | DC/DC 5 V 1 A, SIP-3, 8-28 V in | RECOM R-78E5.0-1.0 | 945-2201-ND | Pin-compatible 1 A switching drop-in |
| 2 | U3 U4 | RS-485 transceiver 3.3 V, +/-15 kV ESD, 250 kbps slew-limited, PDIP-8 | Analog Devices/Maxim MAX3483ECPA+ | MAX3483ECPA+-ND | MAX3485CPA+ (MAX3485CPA+-ND, CAD 13.38) also fits, without the extra ESD protection |
| 1 | U5 | AC-input optocoupler, 5300 Vrms isolation, DIP-6 | Vishay H11AA1 | 751-1276-5-ND | Straddles >=5.2 mm 24 VAC isolation trench |
| 2 | K1 (option A) | PhotoMOS 1 Form B (normally closed), 60 V 550 mA, 2.5 Ohm max, DIP-4 | Panasonic AQY412EH | AQY412EH-ND | Preferred, low resistance. Two chips side by side in K1. Pin 1 of each chip at a white dot. Check stock before ordering |
| 1 | K1 (option B) | PhotoMOS 2 Form B (normally closed), 400 V 100 mA, DIP-8 | Panasonic AQW414 | 255-1161-5-ND | Use INSTEAD of option A if AQY412EH is out of stock. Never fit AQW612EH in this board |
| 2 | K2 K3 | PhotoMOS 2 Form A (normally open), 60 V 500 mA, 2.5 Ohm max, DIP-8 | Panasonic AQW212EH | AQW212EH-ND | Connect the two transceivers when BUS_EN is high |
| 3 | Q1 Q2 Q3 | NPN 40 V 200 mA, TO-92 (1=E, 2=B, 3=C) | onsemi 2N3904BU | 2N3904FS-ND | Q1 (BYP_OFF) opens the K1 bypass; Q3 (BUS_EN) closes K2/K3; Q2 (BUS_EN) turns the BYPASS LED off |
| 1 | D3 | LED 3 mm green, diffused (PWR) | Kingbright WP710A10GD | 754-1603-ND |  |
| 1 | D4 | LED 3 mm yellow, diffused (BYPASS) | Kingbright WP710A10YD | 754-1602-ND | Any 3 mm amber/yellow/red LED works |
| 1 | F1 | PTC resettable fuse 0.5 A hold, 60 V, radial 5.0 mm | Bourns MF-R050 | MF-R050-ND | Trips on overcurrent or D5 overvoltage/reverse crowbar |
| 2 | D1 D2 | Schottky 40 V 1 A, DO-41 (vertical: body on circle, band UP -> K) | onsemi 1N5819RLG | 1N5819RLGOSCT-ND | Unified BOM (replaced 1N5817 on D2): D1 reverse-blocks 12 V; D2 blocks USB-C 5 V backfeed into U2 |
| 1 | D5 | TVS unidirectional 15.3 Vwm (25.2 Vc), 600 W, DO-15 (vertical: band UP -> K) | Littelfuse P6KE18A | P6KE18ALFCT-ND | 12 V surge clamp. Sacrificial if 24 VAC is wired to J1/J2 by mistake |
| 4 | D6 D7 D8 D9 | TVS bidirectional 12.0 Vwm (19.9 Vc), 500 W, DO-15 (vertical, non-polar) | Littelfuse SA12CA | SA12CALFCT-ND | Surge clamps on ERV_A, ERV_B, SCR_A, SCR_B. Limit big surges; not full protection for U3/U4 |
| 1 | D10 | TVS bidirectional 47.8 Vwm (77.0 Vc), 600 W, DO-15 (vertical, non-polar) | Littelfuse P6KE56CA | F11481CT-ND | Clamps 24 VAC furnace contactor/relay flyback spikes across J3 (5.08 mm pin pitch) |
| 2 | C1 C2 | 22 uF 35 V low-ESR electrolytic, 5 x 11 mm, 2.0 mm pitch | Panasonic EEU-FC1V220 | P11230-ND | Bulk decoupling on +12 V (U2:1) and +5 V (U2:3) |
| 1 | C7 | 47 uF 25 V low-ESR electrolytic, 5 x 11 mm, 2.0 mm pitch | Panasonic EEU-FC1E470 | P10267-ND | Local Wi-Fi TX burst bulk storage on 5V_XIAO after D2 (right beside U1:8/9) |
| 5 | C3 C4 C6 C8 C9 | 100 nF 50 V X7R ceramic, 2.54 mm radial | KEMET C315C104K5R5TA | 399-C315C104K5R5TA-ND | HF bypass on U3 (C3), U4 (C4), +5 V (C6), +12 V (C8), and 5V_XIAO (C9) |
| 1 | C5 | 1 uF 50 V X7R ceramic, 2.54 mm radial | KEMET C320C105K5R5TA | 399-C320C105K5R5TA-ND | Filters 120 Hz zero-crossing pulses on NEST_IN (~0.29 V ripple with R15=22 k) |
| 1 | R18 | 4.7 k 1/4 W 5% axial through-hole | Stackpole CF14JT4K70 | CF14JT4K70CT-ND | Base drive resistor for Q2 (BYPASS LED shunt) |
| 3 | R1 R17 R21 | 1.5 k 1/4 W 5% axial through-hole | Stackpole CF14JT1K50 | CF14JT1K50CT-ND | Strong saturation base drive for Q1/Q3 (forced beta ~8-14) + D4 BYPASS LED |
| 5 | R3 R4 R14 R16 R20 | 1 k 1/4 W 5% axial through-hole | Stackpole CF14JT1K00 | CF14JT1K00CT-ND | Three matched 2-LED PhotoMOS strings (~8.8 mA each) + U5 LED shunt + D3 PWR LED |
| 5 | R2 R5 R6 R19 R22 | 10 k 1/4 W 5% axial through-hole | Stackpole CF14JT10K0 | CF14JT10K0CT-ND | Base pull-downs (Q1/Q2/Q3) and RS-485 DE pull-downs (U3/U4) |
| 1 | R15 | 22 k 1/4 W 5% axial through-hole | Stackpole CF14JT22K0 | CF14JT22K0CT-ND | NEST_IN pull-up (upgraded from 10 k: 2x aged CTR margin on H11AA1, ~0.29 V ripple) |
| 4 | R7 R8 R9 R10 | 470 R 1/4 W 5% axial through-hole | Stackpole CF14JT470R | CF14JT470RCT-ND | RS-485 fail-safe bias (upgraded from 680 R: keeps >200 mV idle bias even when terminated) |
| 2 | R11 R12 | 120 R 1/4 W 5% (RS-485 termination, active only with jumper) | Stackpole CF14JT120R | CF14JT120RCT-ND |  |
| 1 | R13 | 3.3 k 1 W 5% flameproof fusible metal film, axial (6.5 x 2.5 mm) | Vishay BC Components PR01000103301JR500 | BC4724CT-ND | AEC-Q200 flameproof safety resistor (<25% rated load at 28 VAC) |
| 2 | J1 J2 | Screw terminal 4-pos 3.5 mm, horizontal side entry | Phoenix Contact 1984633 | 277-1860-ND |  |
| 1 | J3 | Screw terminal 2-pos 3.5 mm, horizontal side entry | Phoenix Contact 1984617 | 277-5825-ND |  |
| 1 | JP1 JP2 (J4 opt) | Break-away male header 40-pos (cut 2 x 1x2 for JP1/JP2; optional 1x6 for J4 TEST) | Sullins PRPC040SAAN-RC | S1011EC-40-ND | J4 is DNP/unpopulated by default; spare pins from this strip fit J4 if bench header desired |
| 2 | JP1 JP2 | Jumper shunt 2.54 mm (fit only if 120 R termination is needed) | Sullins SPC02SYAN | S9001-ND | Optional |
| 6 | U3 U4 U5 K1 K2 K3 | Optional DIP sockets: 5 x DIP-8 (ED3044-5-ND), 1 x DIP-6 (ED3043-5-ND) | On Shore Technology ED08DT / ED06DT | ED3044-5-ND / ED3043-5-ND | Optional. A DIP-8 socket in K1 also takes two DIP-4 chips |
| 4 | H1-H4 | M3 thread-forming screws for plastic, ~8 mm, into wall-base standoffs |   |  | Standoff holes are 2.65 mm (PCB holes are 3.2 mm clearance) |

### Fail-safe behaviour

```mermaid
flowchart LR
  ERV[J1 ERV A/B] --- K1{{K1<br/>normally closed}} --- SCR[J2 SCREEN A/B]
  ERV --- K3{{K3 AQW212EH<br/>normally open}} --- U3[U3 MAX3483E<br/>Bus A] --- ESP[XIAO ESP32-C6]
  SCR --- K2{{K2 AQW212EH<br/>normally open}} --- U4[U4 MAX3483E<br/>Bus B] --- ESP
  ESP -->|BYP_OFF GPIO0| Q1[Q1] --> K1
  ESP -->|BUS_EN GPIO23| Q3[Q3] --> K2 & K3
```

| State | BYP_OFF | BUS_EN | Screen is connected to | BYPASS LED |
| --- | --- | --- | --- | --- |
| No power, no firmware, booting, OTA, bypass switch on | Low | Low | ERV directly (K1) | On (off without 12 V) |
| Changeover, 15 ms | High | Low | Nothing | On |
| Proxy active | High | High | U4, and the ERV to U3 | Off |

The bypass always opens before the transceivers connect, and the other way round when leaving, so the two
buses are never joined through the transceivers. The BYPASS LED shows the BUS_EN command, not the contact
state.

### Pin map

| Function | XIAO pin | GPIO |
| --- | --- | --- |
| Bus A TX / RX / DE | D10 / D9 / D8 | 18 / 20 / 19 |
| Bus B TX / RX / DE | D4 / D2 / D3 | 22 / 2 / 21 |
| BYP_OFF (opens the K1 bypass) | D0 | 0 |
| BUS_EN (connects the transceivers, BYPASS LED off) | D5 | 23 |
| Nest call (low = call) | D1 | 1 |
| RF switch power / antenna select | internal | 3 (low = on) / 14 (low = ceramic, high = u.FL) |
| Unused (next to the antenna) | D6, D7 | 16, 17 |

None of the used pins is an ESP32-C6 strapping pin (GPIO8, 9, 15).

### Firmware differences

`esphome/vanee-erv-proxy-c6.yaml` is the main-hardware YAML with these changes:

- `esp32: variant: esp32c6`, board `esp32-c6-devkitc-1`, 4 MB flash, ESP-IDF.
- Node name `erv-proxy-c6`. Entity names are unchanged, but Home Assistant sees a new device, so entity
  IDs and history do not carry over automatically.
- UARTs use `flow_control_pin` for DE and an RX pull-up (the MAX3483E receiver is off while transmitting,
  so no TX echoes arrive; `Echo:0` is normal).
- BYP_OFF on GPIO0 and BUS_EN on GPIO23, switched 15 ms apart; Nest input on GPIO1 (no GPIO39 local ground any more).
- GPIO3 and GPIO14 held low from boot to power the RF switch and select the ceramic antenna.

CI compiles this YAML with ESPHome 2026.11.2 on every push. It matches board rev 2.3 only.

### Bring-up

Follow the checks in [`hardware/c6-pcb-rev2/README.md`](../hardware/c6-pcb-rev2/README.md#bring-up-checks):
continuity through K1 unpowered, 5 V at C2 with 12 V only, PWR and BYPASS LEDs, then `[Link] UP`,
`Err:0` and `Miss:0` in the logs, then the fail-safe tests. Before replacing the main build, run it on
a bench against the PC emulator in [`tools/`](TOOLS.md) (`erv_emulator.py bench` playing the ERV for
Bus A, and a spare screen or a second emulator on Bus B) for at least a day.

If one bus shows only checksum errors, swap that bus's A and B wires at the terminal. Avoid the
`inverted: true` workaround on the UART pins: it fixes the data, but the 470 Ω bias network would then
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
| D3 PWR LED centre | (146.87, 57.8) | (47.37, 56.70) | Match |
| D4 BYPASS LED centre | (146.87, 63.2) | (47.37, 51.30) | Match |
| R16 and R17 (standing, next to the LEDs) | Body centres 4.1 mm from the LED centres | LED shrouds 5.2 mm outside diameter | About 0.3 mm clear; keep these two upright |
| J1-J3 wire mouths | Pins at X 109.5-120, 124.8-135.3, 151-154.5; wires exit toward +Y (board bottom edge) | Slot X 7.80-56.80 on -Y | Match; J3's right wire is close to the slot end |
| C1 near the H1 stem | C1 body centre (104.5, 59.6), 5 mm diameter | Stem flare 8.4 mm at the ceiling | About 1 mm clear |
| Tallest parts | 11-12 mm above the board | 14 mm inside height above the board | 2 mm spare |
