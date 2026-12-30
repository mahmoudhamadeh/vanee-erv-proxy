# VanEE ERV proxy PCB, rev 2.3 (XIAO ESP32-C6)

65.0 x 64.2 mm, 2 layers, all through-hole, four 3.2 mm holes on a 58 mm square.
Native KiCad 7 files; KiCad 8, 9 and 10 open them and offer to upgrade.

## How the link works
| State | BYP_OFF (GPIO0) | BUS_EN (GPIO23) | Screen is connected to | BYPASS LED |
| --- | --- | --- | --- | --- |
| No power, no firmware, bypass, OTA | low | low | ERV directly (K1) | on (off if no 12 V) |
| Changeover, 15 ms | high | low | nothing | on |
| Proxy active | high | high | U4, and the ERV to U3 | off |

## Fitting K1
- **Two AQY412EH:** side by side, pin 1 of each at a white dot, both facing the same way as K2/K3.
- **One AQW414:** pin 1 at the square pad.
- Never fit AQW612EH or AQW212EH in K1.
- Before soldering, compare the pin 1 mark and the LED polarity (pin 1 = anode) with the datasheet of the parts you received.

## Checks before the board meets the ERV
1. **No power, nothing connected (the most important check):** J1-A to J2-A and J1-B to J2-B must conduct. Expect a few Ohms with AQY412EH, tens of Ohms with AQW414. J1-A to J1-B must not be a short.
2. J3 to any GND: open circuit.
3. **12 V only, XIAO not fitted:** about 5 V on J4 pin 2. Check 1 still passes.
4. **XIAO fitted, flashed over USB first:** BYPASS LED on for about 5 s, then off. With the proxy active, J1-A to J2-A is open.
5. Turn on "Proxy Bypass (Screen Only)" in Home Assistant: BYPASS LED on, screen still works.

## Firmware
Use [`esphome/vanee-erv-proxy-c6.yaml`](../../esphome/vanee-erv-proxy-c6.yaml) with the component in this repository.
- GPIO0 opens the bypass, 15 ms later GPIO23 connects the transceivers. The order is reversed when leaving.
- The configuration is compiled in CI on every push. It has not run on a built board yet.

## PCBWay settings
2 layers, FR-4, 1.6 mm, 1 oz, lead-free HASL. Minimum track 0.3 mm, clearance 0.25 mm, smallest drill 0.4 mm.
Upload `erv_proxy_rev2.3_gerbers_PCBWay.zip` as it is.

## What was verified
- KiCad 7 rule check: 0 errors, 0 unconnected. 5 cosmetic silkscreen warnings (diode outlines trimmed at pads).
- Schematic netlist = PCB netlist (63 parts, 46 nets).
- `generator/failsafe_check.py`: relay states above confirmed from the PCB netlist.
- All 241 holes in the drill files match the board.
- Not verified: an electrical rule check (KiCad 7 has no command-line version; run Inspect > Electrical Rules Checker once), a physical build, and distributor stock.
