# Hardware

This page describes the **production build** (M5Stack modules and a relay board). A single custom PCB
based on the XIAO ESP32-C6 is available as an alternative for permanent installs: see
[Custom PCB (rev 2, ESP32-C6)](HARDWARE_PCB_C6.md).

All proxy electronics are powered from the ERV's own 12 V terminal and mounted beside the unit in 3D-printed
housings. Only the RS-485 data pair is switched; 12 V and GND pass straight through to the wall screen.

## Bill of materials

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

## Pinout

| ESP32-S3 pin | Direction | Connected to | Config |
| --- | --- | --- | --- |
| GPIO1 | RX | Tail485 (Bus A, ERV) | `uart bus_a_erv`, 38,400 8N1, 2,048 B RX buffer |
| GPIO2 | TX | Tail485 (Bus A, ERV) | |
| GPIO6 | RX | Unit RS485 (Bus B, screen) | `uart bus_b_wall`, 38,400 8N1, 2,048 B RX buffer |
| GPIO5 | TX | Unit RS485 (Bus B, screen) | |
| GPIO7 | Out | D-229 IN1-IN4 | HIGH = relays on = proxy in path |
| GPIO38 | In | Omron G7L contact | `INPUT_PULLUP`, inverted, 2 s on/off debounce |
| GPIO39 | Out | Omron G7L contact, other side | Held LOW (`ALWAYS_OFF`) as an isolated local ground |

## Wiring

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

## Nest AQ+ input

The Nest Learning Thermostat (4th gen) drives its AQ+ terminal with 24 VAC to call for ventilation.

- Omron G7L coil: AQ+ terminal and furnace C.
- Omron G7L contact (terminals 4 and 6): GPIO38 and GPIO39 on the Atom.
- GPIO39 is held LOW so the contact has its own ground, instead of splicing into the RS-485 bus ground.
- Nest settings: ventilation on AQ+ (1-wire), **"ventilation requires the fan" OFF**, because the ERV's own
  furnace interlock already runs the blower.

## Power

- Source: ERV 12 V terminal, through the Wago blocks, to the Tail485 (which feeds the Atom 5 V), the D-229
  VCC and the screen.
- Both D-229 grounds go to ERV GND.
- Recommended: an inline fuse of about 500 mA on the proxy's 12 V branch (see [Roadmap](ROADMAP.md)).

## Termination and biasing

The ERV-to-screen run is short. Record whether each transceiver's 120 Ω terminator is enabled on your
build. Leave termination off unless you see framing or checksum errors that a swap of A/B does not fix.

## Placement and radio

The Atom's chip antenna sits next to the ERV's metal cabinet. The production unit sees -58 to -75 dBm
(average -65 dBm). If yours is worse than -70 dBm, relocate the Atom, use an external-antenna ESP32-S3,
or move to wired Ethernet.
