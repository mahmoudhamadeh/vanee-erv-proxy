# ERV emulator test kit

Tools for testing whether an ESP32 can sit between a Broan / Venmar / VanEE ERV and a
VTTOUCHW wall control: the only controller on the ERV's RS485 bus, while impersonating the
ERV to the touchscreen on a second bus. Builds on
[nspitko/broan_erv_uart](https://github.com/nspitko/broan_erv_uart).

| File | What it does |
| --- | --- |
| `broan_proto.py` | Frame build/parse, checksum, register decoding, known-register names |
| `broan_sniff.py` | Decode traffic live (USB-RS485, receive only) or from a capture / ESPHome log; `diff` two snapshots |
| `erv_emulator.py` | `bench`: act as the ERV for a wall control on a bench supply. `proxy`: PC in the middle of a real ERV and the wall control |
| `dump_to_snapshot.py` | Turn the proxy's "Dump Proxy Register Cache" log into a snapshot (see docs/TOOLS.md) |
| `seed/V150H75NS-VTTOUCHW.snapshot.json` | 61 register values from a VanEE V150H75NS + VTTOUCHW, including the fault log, from the proxy's register dump |
| `seed/BLP150E75NS-VTSPEEDW.snapshot.json` | 29 register values from whiskthecat's public captures, to start bench tests |
| `tests/` | Protocol tests against 48,614 real frames; end-to-end simulation of bench and proxy over virtual serial ports |

## Setup

```
python3 -m venv venv && . venv/bin/activate
pip install -r requirements.txt
git clone https://github.com/whiskthecat/Broan485 ../Broan485   # optional, for the capture test (repo root)
pytest -q
```

On Linux, give your user access to the adapter (`sudo usermod -aG dialout $USER`, log out and in)
and cut FTDI latency to 1 ms: `echo 1 | sudo tee /sys/bus/usb-serial/devices/ttyUSB0/latency_timer`.

## Quick use

```
python broan_sniff.py live --port /dev/ttyUSB0 --out real -v          # listen on the real bus
python broan_sniff.py file real.frames.csv                             # (or an ESPHome log / capture .txt)
python broan_sniff.py diff min.snapshot.json max.snapshot.json         # which registers a change moved
python erv_emulator.py bench --screen-port /dev/ttyUSB0 --snapshot real.snapshot.json --out bench1
```

Never connect the PC's adapter to the ERV bus in `bench` mode, and never run `proxy` with the
ESP32 also connected: there must be exactly one controller on the ERV bus.
