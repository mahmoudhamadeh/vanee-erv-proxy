# PC tools

The [`tools/`](../tools) folder holds the Python tools used to decode the protocol and to prototype the
proxy on a PC before it moved to the ESP32. They need Python 3.10+ and `pyserial`.

| File | Purpose |
| --- | --- |
| `broan_proto.py` | Frame build and parse, checksum, register value decoding, known-register names, a resynchronizing `Framer`, and `Snapshot` (latest value per register) |
| `broan_sniff.py` | Decode traffic live from a USB-RS485 adapter (receive only), or offline from a serial capture or an ESPHome UART debug log; compare two snapshots |
| `erv_emulator.py` | `bench`: act as the ERV for a wall control on a bench supply. `proxy`: the PC sits between a real ERV and the wall control, exactly like the ESP32 does |
| `dump_to_snapshot.py` | Turn the proxy's **Dump Proxy Register Cache** log into a snapshot, with no extra hardware |
| `seed/V150H75NS-VTTOUCHW.snapshot.json` | 60 register values from the reference unit (VanEE V150H75NS + VTTOUCHW), made with `dump_to_snapshot.py`. The fault log `0x0AF0` is not included because the dump shows only its first 12 bytes |
| `seed/BLP150E75NS-VTSPEEDW.snapshot.json` | 29 register values from the public [whiskthecat/Broan485](https://github.com/whiskthecat/Broan485) captures, to start bench tests |
| `tests/test_proto.py` | Known frames from the reverse-engineering write-up, framer resync, register parsing, float decoding; optionally every frame in the Broan485 captures |
| `tests/test_emulator_sim.py` | End-to-end simulation over virtual serial ports (Linux and macOS only): discovery, token, reads, writes, and ERV → cache → screen flow in proxy mode |

## Setup

Linux / macOS:

```bash
cd tools
python3 -m venv venv && . venv/bin/activate
pip install -r requirements.txt
git clone https://github.com/whiskthecat/Broan485 ../Broan485      # optional (lands in the repo root), for the capture test
pytest -q
```

Windows (PowerShell):

```powershell
cd tools
py -m venv venv; .\venv\Scripts\Activate.ps1
pip install -r requirements.txt
pytest -q
```

On Windows the end-to-end simulation is skipped (it needs `pty`), and ports are named `COM3`, `COM4` and
so on. Set `BROAN485=<path>` to point the capture test at a checkout elsewhere; without it, that test is
skipped.

On Linux, give your user access to the adapter (`sudo usermod -aG dialout $USER`, then log out and in)
and cut FTDI latency to 1 ms:

```bash
echo 1 | sudo tee /sys/bus/usb-serial/devices/ttyUSB0/latency_timer
```

## Sniffing

```bash
python broan_sniff.py live --port /dev/ttyUSB0 --out real -v     # listen on a real bus
python broan_sniff.py file real.frames.csv                        # or a capture .txt / ESPHome log
python broan_sniff.py diff min.snapshot.json max.snapshot.json    # which registers a change moved
```

With `--out NAME` the sniffer writes `NAME.frames.csv` (one row per frame) and `NAME.snapshot.json`
(latest value of every register), and prints frame counts, checksum errors, addresses seen, polled
registers, writes and timing.

A typical way to map a new register: capture once with a setting at one value, change it on the wall
screen, capture again, then `diff` the two snapshots.

## Snapshot from a running proxy

A running proxy already holds every register of its ERV, so it can produce a snapshot without a USB-RS485
adapter:

1. Open the device's logs in the ESPHome dashboard (or `esphome logs`).
2. Press **Dump Proxy Register Cache** in Home Assistant. The log prints a `PROXY REGISTER DUMP` header,
   then one line per register, a few lines per loop, and ends with a line of `=`.
3. Copy everything from the header to the closing line into a text file, for example `dump.txt`.
4. Convert it:

   ```bash
   python dump_to_snapshot.py dump.txt --out v150h75ns-vttouchw
   ```

Current firmware prints every value in full. Older firmware showed at most 12 bytes per value; for
those dumps, the two longer registers (fault log `0x0AF0`, 120 bytes, and
profile string `0x0BF0`, 30 bytes) are completed from the component's built-in starting values when
their first 12 bytes match, and left out otherwise. Registers the proxy never read from the ERV
(`ERV:SEED`) are left out unless `--include-seeds` is given. The script prints what it kept, completed
and left out.

For a full snapshot of the long registers too, use a listen-only capture with `broan_sniff.py live` on
the ERV bus instead.

## Emulating

```bash
# Wall control on a bench supply, PC plays the ERV:
python erv_emulator.py bench --screen-port /dev/ttyUSB0 --snapshot real.snapshot.json --out bench1

# PC in the middle of a real ERV and the wall control:
python erv_emulator.py proxy --screen-port /dev/ttyUSB0 --erv-port /dev/ttyUSB1 \
    --snapshot real.snapshot.json --out proxy1
```

While it runs, type commands on stdin: `show 0020`, `dump`, `set 0020 0a`, `seti 1700 -1`,
`setf 0510 72.5`, `save FILE`, `misses`, `quit`.

Behaviour that was never seen in a capture is marked `GUESS` in the source (for example, how to answer
a read for a register that is not cached). Confirm those first on a bench.

## Safety rules

- Never connect the PC's adapter to the ERV bus in `bench` mode.
- Never run `proxy` while the ESP32 proxy is also connected: there must be exactly one controller on the
  ERV bus.
- `live` sniffing is receive-only and safe on a running system, but a USB-RS485 adapter with
  termination enabled can still load the bus. Turn its terminator off.

## Relation to the firmware

The ESP32 component implements the same architecture as `erv_emulator.py proxy`, with the additions that
made it production-ready: atomic write groups with retries, the write guard, seeds with live
verification, the relay link and watchdog, and the Nest controller. See [Firmware](FIRMWARE.md).

The two tools use the checksum in the form `(0 - (sum - 1)) & 0xFF`, which equals the
`(1 - sum) & 0xFF` used in the firmware and in [Protocol](PROTOCOL.md).
