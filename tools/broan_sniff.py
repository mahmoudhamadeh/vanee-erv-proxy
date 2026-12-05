#!/usr/bin/env python3
"""Decode Broan ERV RS485 traffic: live from a USB-RS485 adapter, or from a saved log.

Examples
  # Live, from a USB-RS485 dongle on the D+/D-/GND terminals (listen only):
  python broan_sniff.py live --port /dev/ttyUSB0 --out session1

  # Offline, from a serial-terminal capture (the whiskthecat/Broan485 .txt format)
  # or an ESPHome log with the uart debug block enabled:
  python broan_sniff.py file PowerupWithControl.txt --out powerup

  # What changed between two snapshots (e.g. fan on MIN vs MAX):
  python broan_sniff.py diff min.snapshot.json max.snapshot.json

Outputs (with --out NAME):
  NAME.frames.csv      one row per frame: time, from, to, type, registers, decoded values
  NAME.snapshot.json   latest value of every register the ERV reported or was told
  and a summary on stdout: frame counts, checksum errors, addresses seen,
  registers the controller polls, register writes, timing.
"""

from __future__ import annotations

import argparse
import csv
import json
import re
import statistics
import sys
import time
from collections import Counter, defaultdict

from broan_proto import (ERV_ADDR, KNOWN_REGISTERS, Frame, Framer, Snapshot,
                         decode_value, parse_registers)

# " +00:02.205 > 0000  01 01 10 01 05 ...  ascii"   (serial terminal capture)
CAPTURE_RE = re.compile(r"^\s*(?:\d\d:\d\d:\d\d\s+)?(?:\+(\d+):(\d+\.\d+))?\s+[<>]\s+[0-9a-fA-F]{4}\s\s((?:[0-9a-fA-F]{2} )+)")
# "[12:34:56.789][D][uart_debug:114]: <<< 01 10 12 01 ..." (ESPHome UARTDebug::log_hex)
# A line that is nothing but hex digits (some capture tools save raw hex)
RAWHEX_RE = re.compile(r"^\s*((?:[0-9a-fA-F]{2}){4,})\s*$")
ESPHOME_RE = re.compile(r"(?:\[(\d+):(\d+):(\d+)(?:\.(\d+))?\])?.*?(?:<<<|>>>)\s*((?:[0-9a-fA-F]{2}[ :]?)+)")


def who(addr: int) -> str:
    return "ERV" if addr == ERV_ADDR else f"0x{addr:02X}"


class Analyzer:
    def __init__(self) -> None:
        self.frames: list[Frame] = []
        self.snapshot = Snapshot()
        self.types = Counter()
        self.bad = 0
        self.addrs = Counter()
        self.polled = Counter()        # registers the controller asks for
        self.writes = defaultdict(list)  # key -> [(t, decoded)]
        self.unknown_in_resp = Counter()
        self.pending_read: dict[int, float] = {}
        self.latency_ms: list[float] = []
        self.rows: list[list] = []

    def add(self, fr: Frame) -> None:
        self.frames.append(fr)
        self.types[fr.name] += 1
        if not fr.ok:
            self.bad += 1
            self.rows.append([fr.t, who(fr.sender), who(fr.target), fr.name, "", f"BAD {fr.error}", fr.payload.hex(" ")])
            return
        if fr.mtype not in (0x02,):  # pings fan out to every address; ignore them for "seen"
            self.addrs[fr.sender] += 1
        values, keys, err = parse_registers(fr.payload) if fr.mtype in (0x20, 0x21, 0x40, 0x41) else ([], [], "")
        src = f"{who(fr.sender)}->{who(fr.target)}"
        if fr.mtype == 0x20 and fr.sender != ERV_ADDR:
            self.polled.update(keys)
            if fr.t is not None:
                self.pending_read[fr.sender] = fr.t
        if fr.mtype == 0x21:
            for v in values:
                self.snapshot.update(v.key, v.data, "read", fr.t)
                if v.key not in KNOWN_REGISTERS:
                    self.unknown_in_resp[v.key] += 1
            started = self.pending_read.pop(fr.target, None)
            if started is not None and fr.t is not None:
                self.latency_ms.append((fr.t - started) * 1000)
        if fr.mtype == 0x40:
            for v in values:
                self.snapshot.update(v.key, v.data, f"write {src}", fr.t)
                self.writes[v.key].append((fr.t, v.decoded()))
        decoded = "; ".join(f"{v.key}={v.decoded()}" for v in values)
        if err:
            decoded = f"PARSE ERROR {err}; " + decoded
        self.rows.append([fr.t, who(fr.sender), who(fr.target), fr.name, " ".join(keys), decoded, fr.payload.hex(" ")])

    # ---- reporting -------------------------------------------------------
    def report(self, out=sys.stdout, dropped: int = 0, bad_checksum: int = 0) -> None:
        p = lambda *a: print(*a, file=out)
        p(f"Frames: {len(self.frames)}  checksum failures: {bad_checksum}  bytes skipped while resyncing: {dropped}")
        p("By type: " + ", ".join(f"{k} {v}" for k, v in self.types.most_common()))
        p("Talking addresses: " + ", ".join(f"{who(a)} ({n})" for a, n in self.addrs.most_common()))
        pongs = sorted({fr.sender for fr in self.frames if fr.ok and fr.mtype == 0x03})
        if pongs:
            p("Controller address(es) that answered the ping: " + ", ".join(f"0x{a:02X}" for a in pongs))
        if self.latency_ms:
            p(f"READ -> READ_RESP latency (ms): median {statistics.median(self.latency_ms):.1f}, "
              f"max {max(self.latency_ms):.1f}  (timestamps from the source; coarse for terminal captures)")
        if self.polled:
            p(f"\nRegisters the controller polls ({len(self.polled)}):")
            for k, n in sorted(self.polled.items()):
                p(f"  {k}  x{n:<5} {KNOWN_REGISTERS.get(k, '** unknown **')}")
        if self.writes:
            p(f"\nRegisters written by a controller ({len(self.writes)}):")
            for k, lst in sorted(self.writes.items()):
                last = lst[-1][1]
                p(f"  {k}  x{len(lst):<5} last={last:<28} {KNOWN_REGISTERS.get(k, '** unknown **')}")
        if self.unknown_in_resp:
            p(f"\nRegisters the ERV returned that the ESPHome component does not map yet: {len(self.unknown_in_resp)}")

    def save(self, stem: str) -> None:
        with open(stem + ".frames.csv", "w", newline="") as f:
            w = csv.writer(f)
            w.writerow(["t_s", "from", "to", "type", "registers", "decoded", "payload_hex"])
            w.writerows(self.rows)
        with open(stem + ".snapshot.json", "w") as f:
            json.dump(self.snapshot.to_json(), f, indent=1)


def iter_file(path: str):
    """Yield (t_seconds, bytes) chunks from a capture or ESPHome log."""
    last_t = None
    with open(path, encoding="utf-8-sig", errors="replace") as f:
        for line in f:
            m = CAPTURE_RE.match(line)
            if m:
                if m.group(1):  # continuation lines carry no timestamp
                    last_t = int(m.group(1)) * 60 + float(m.group(2))
                # 16 bytes per line at most; anything after is the ASCII column
                hexes = m.group(3).split()[:16]
                yield last_t, bytes(int(h, 16) for h in hexes)
                continue
            m = RAWHEX_RE.match(line)
            if m:
                yield None, bytes.fromhex(m.group(1))
                continue
            m = ESPHOME_RE.search(line)
            if m:
                t = None
                if m.group(1):
                    t = int(m.group(1)) * 3600 + int(m.group(2)) * 60 + int(m.group(3)) + (float("0." + m.group(4)) if m.group(4) else 0)
                hexes = re.findall(r"[0-9a-fA-F]{2}", m.group(5))
                yield t, bytes(int(h, 16) for h in hexes)


def run_file(args) -> int:
    fr_ = Framer()
    an = Analyzer()
    for t, chunk in iter_file(args.path):
        for fr in fr_.feed(chunk, t):
            an.add(fr)
    an.report(dropped=fr_.dropped, bad_checksum=fr_.bad_checksum)
    if args.out:
        an.save(args.out)
        print(f"\nWrote {args.out}.frames.csv and {args.out}.snapshot.json")
    return 0 if an.frames else 1


def run_live(args) -> int:
    import serial  # pip install pyserial
    ser = serial.Serial(args.port, 38400, bytesize=8, parity="N", stopbits=1, timeout=0.01)
    fr_ = Framer()
    an = Analyzer()
    t0 = time.monotonic()
    print(f"Listening on {args.port} at 38400 8N1. Ctrl+C to stop.", file=sys.stderr)
    try:
        while args.seconds is None or time.monotonic() - t0 < args.seconds:
            chunk = ser.read(256)
            if not chunk:
                continue
            t = time.monotonic() - t0
            for fr in fr_.feed(chunk, t):
                an.add(fr)
                if args.verbose and fr.mtype not in (0x02, 0x04, 0x05):
                    row = an.rows[-1]
                    print(f"{t:9.3f}  {row[1]:>4} -> {row[2]:<4} {row[3]:<10} {row[5]}")
    except KeyboardInterrupt:
        pass
    an.report(dropped=fr_.dropped, bad_checksum=fr_.bad_checksum)
    if args.out:
        an.save(args.out)
        print(f"\nWrote {args.out}.frames.csv and {args.out}.snapshot.json")
    return 0


def run_diff(args) -> int:
    a = json.load(open(args.a))
    b = json.load(open(args.b))
    keys = sorted(set(a) | set(b))
    changed = 0
    for k in keys:
        va, vb = a.get(k, {}).get("hex"), b.get(k, {}).get("hex")
        if va != vb:
            changed += 1
            da = decode_value(bytes.fromhex(va)) if va is not None else "-"
            db = decode_value(bytes.fromhex(vb)) if vb is not None else "-"
            print(f"{k}  {da:<30} -> {db:<30} {KNOWN_REGISTERS.get(k, '** unknown **')}")
    print(f"\n{changed} register(s) differ")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    f = sub.add_parser("file", help="decode a saved capture or ESPHome log")
    f.add_argument("path")
    f.add_argument("--out", help="write NAME.frames.csv and NAME.snapshot.json")
    l = sub.add_parser("live", help="decode live from a USB-RS485 adapter (receive only)")
    l.add_argument("--port", required=True)
    l.add_argument("--seconds", type=float)
    l.add_argument("--out")
    l.add_argument("-v", "--verbose", action="store_true", help="print each data frame as it arrives")
    d = sub.add_parser("diff", help="compare two snapshot.json files")
    d.add_argument("a")
    d.add_argument("b")
    args = ap.parse_args()
    return {"file": run_file, "live": run_live, "diff": run_diff}[args.cmd](args)


if __name__ == "__main__":
    sys.exit(main())
