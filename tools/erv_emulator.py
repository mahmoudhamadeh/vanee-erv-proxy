#!/usr/bin/env python3
"""Pretend to be a Broan ERV so a VTTOUCHW (or VTSPEEDW) wall control talks to us.

Two modes:

  bench   The wall control on a USB-RS485 adapter + 12 V bench supply. Register values
          come from snapshot.json files made by broan_sniff.py. No ERV involved.

          python erv_emulator.py bench --screen-port /dev/ttyUSB0 \
              --snapshot vttouchw.snapshot.json --out bench1

  proxy   Two adapters. The PC is the only controller on the real ERV bus (address 0x12,
          like the ESPHome component) and the ERV for the wall control. Reads are answered
          from a cache kept fresh from the ERV; the screen's writes are forwarded.
          This is the architecture the ESP32 would run, prototyped on a PC.

          python erv_emulator.py proxy --screen-port /dev/ttyUSB0 --erv-port /dev/ttyUSB1 \
              --snapshot vttouchw.snapshot.json --out proxy1

While running, type commands on stdin:
  show 0020            print a register          dump            print the whole cache
  set 0020 0a          set raw hex bytes         seti 1700 -1    set a 4-byte int
  setf 0510 72.5       set a 4-byte float        save FILE       write cache as snapshot JSON
  misses               registers the screen asked for that the cache doesn't have
  quit

Everything here follows behaviour seen in real captures (see the build doc). The parts
marked GUESS were never observed and are the first things to confirm on the bench.
"""

from __future__ import annotations

import argparse
import json
import queue
import struct
import sys
import threading
import time
from collections import Counter

from broan_proto import (ERV_ADDR, KNOWN_REGISTERS, Framer, Snapshot, build_frame,
                         decode_value, parse_registers, reg_key)
from broan_sniff import Analyzer

PING = bytes([0x02]) + b"Ping"
PROXY_ADDR = 0x12          # address the ESPHome component uses on the ERV bus


def log(*a) -> None:
    print(f"{time.monotonic():10.3f}", *a, file=sys.stderr, flush=True)


class Cache:
    """Register values shared by both buses."""

    def __init__(self) -> None:
        self.lock = threading.Lock()
        self.regs: dict[str, bytes] = {}
        self.wanted: dict[str, float] = {}   # keys the screen has asked for -> last ask
        self.misses = Counter()

    def load(self, path: str) -> None:
        data = json.load(open(path))
        with self.lock:
            for k, v in data.items():
                self.regs[k.upper()] = bytes.fromhex(v["hex"])
        log(f"loaded {len(data)} registers from {path}")

    def get(self, key: str) -> bytes | None:
        with self.lock:
            self.wanted[key] = time.monotonic()
            v = self.regs.get(key)
            if v is None:
                self.misses[key] += 1
            return v

    def put(self, key: str, data: bytes) -> None:
        with self.lock:
            self.regs[key] = data

    def snapshot_json(self) -> dict:
        s = Snapshot()
        with self.lock:
            for k, v in self.regs.items():
                s.update(k, v, "emulator cache", None)
        return s.to_json()


def erv_order(keys: list[str]) -> list[str]:
    """The real ERV answers grouped by register group (low byte), highest first.

    Seen in 830 of 839 captured READ/WRITE responses; the rest differ only inside group 00.
    """
    return sorted(keys, key=lambda k: (int(k[2:], 16), int(k[:2], 16)), reverse=True)


# --------------------------------------------------------------------------- screen side
class ScreenSide(threading.Thread):
    """Acts as the ERV (0x10) toward the wall control."""

    def __init__(self, ser, cache: Cache, analyzer: Analyzer, args, forward_q: queue.Queue | None):
        super().__init__(daemon=True)
        self.ser, self.cache, self.an, self.args = ser, cache, analyzer, args
        self.forward_q = forward_q
        self.framer = Framer()
        self.inbox: list = []
        self.ctrl: int | None = None
        self.stop = False
        self.t0 = time.monotonic()

    # -- io
    def send(self, target: int, payload: bytes) -> None:
        self.ser.write(build_frame(target, ERV_ADDR, payload))
        self.ser.flush()
        self.record(target, ERV_ADDR, payload)

    def record(self, target, sender, payload):
        from broan_proto import Frame
        self.an.add(Frame(target, sender, payload, time.monotonic() - self.t0))

    def recv(self, timeout: float):
        """Return the next frame addressed to us (or None on timeout)."""
        end = time.monotonic() + timeout
        while True:
            # Frames that arrived in the same read as an earlier one wait here.
            while self.inbox:
                fr = self.inbox.pop(0)
                if fr.target == ERV_ADDR:
                    return fr
            if time.monotonic() >= end:
                return None
            chunk = self.ser.read(64)
            if not chunk:
                continue
            for fr in self.framer.feed(chunk, time.monotonic() - self.t0):
                self.an.add(fr)
                self.inbox.append(fr)

    # -- protocol
    def discover(self) -> None:
        """Ping every address except our own until something answers 03 'Ping'."""
        addrs = [a for a in range(0x01, 0x20) if a != ERV_ADDR]
        log("scanning for a wall control (pinging 0x01..0x1F)")
        while not self.stop and self.ctrl is None:
            for a in addrs:
                self.send(a, PING)
                fr = self.recv(self.args.ping_window)
                if fr and fr.mtype == 0x03 and fr.sender == a:
                    self.ctrl = a
                    log(f"wall control answered at 0x{a:02X}")
                    return

    def answer(self, fr) -> bool:
        """Handle one request while the screen holds the token. Returns False when it hands the token back."""
        t = fr.mtype
        if t == 0x04:                       # screen is done; acknowledge
            self.send(self.ctrl, bytes([0x05]))
            return False
        if t == 0x20:
            _, keys, err = parse_registers(fr.payload)
            if err:
                log("bad READ:", err, fr.payload.hex(" "))
            out = bytearray([0x21])
            order = erv_order(keys) if self.args.order == "erv" else keys
            for k in order:
                v = self.cache.get(k)
                if v is None:
                    log(f"MISS {k} {KNOWN_REGISTERS.get(k, '(unknown)')}")
                    if self.args.unknown == "omit":
                        continue
                    v = b""               # GUESS: zero-length value
                out += bytes.fromhex(k) + bytes([len(v)]) + v
            self.send(self.ctrl, bytes(out))
            return True
        if t == 0x40:
            values, keys, err = parse_registers(fr.payload)
            if err:
                log("bad WRITE:", err, fr.payload.hex(" "))
            for v in values:
                log(f"screen wrote {v.key} = {v.decoded()}  {KNOWN_REGISTERS.get(v.key, '')}")
                if v.data:                      # len-0 writes are triggers; don't erase the value
                    self.cache.put(v.key, v.data)
            if self.forward_q is not None:
                self.forward_q.put(fr.payload)
            ack = bytearray([0x41])
            order = erv_order(keys) if self.args.order == "erv" else keys
            for k in order:
                ack += bytes.fromhex(k)
            self.send(self.ctrl, bytes(ack))
            return True
        log(f"unexpected message from screen: {fr.payload.hex(' ')}")
        return True

    def run(self) -> None:
        self.discover()
        misses = 0
        while not self.stop:
            self.send(self.ctrl, bytes([0x04]))                   # offer the token
            fr = self.recv(self.args.token_window)
            if not fr or fr.mtype != 0x05:
                misses += 1
                if misses == self.args.lost_after:
                    log("wall control stopped answering; still offering the token (the real ERV does not re-ping)")
                time.sleep(self.args.idle)
                continue
            if misses >= self.args.lost_after:
                log("wall control is back")
            misses = 0
            # Screen holds the token: answer until it gives it back (or goes quiet).
            while not self.stop:
                fr = self.recv(self.args.hold_timeout)
                if fr is None:
                    log("screen went quiet while holding the token; taking it back")
                    break
                if not self.answer(fr):
                    break
            time.sleep(self.args.idle)


# --------------------------------------------------------------------------- ERV side
class ErvSide(threading.Thread):
    """Acts as a normal controller (0x12) on the real ERV bus, like the ESPHome component."""

    def __init__(self, ser, cache: Cache, analyzer: Analyzer, args, forward_q: queue.Queue):
        super().__init__(daemon=True)
        self.ser, self.cache, self.an, self.args = ser, cache, analyzer, args
        self.forward_q = forward_q
        self.framer = Framer()
        self.inbox: list = []
        self.queue: list[bytes] = []
        self.last_poll = 0.0
        self.stop = False
        self.t0 = time.monotonic()

    def send(self, payload: bytes) -> None:
        self.ser.write(build_frame(ERV_ADDR, PROXY_ADDR, payload))
        self.ser.flush()
        from broan_proto import Frame
        self.an.add(Frame(ERV_ADDR, PROXY_ADDR, payload, time.monotonic() - self.t0))

    def recv(self, timeout: float):
        end = time.monotonic() + timeout
        while True:
            # Frames that arrived in the same read as an earlier one wait here.
            while self.inbox:
                fr = self.inbox.pop(0)
                if fr.target == PROXY_ADDR:
                    return fr
            if time.monotonic() >= end:
                return None
            chunk = self.ser.read(64)
            if not chunk:
                continue
            for fr in self.framer.feed(chunk, time.monotonic() - self.t0):
                self.an.add(fr)
                self.inbox.append(fr)

    def refill(self) -> None:
        while not self.forward_q.empty():               # screen writes first
            self.queue.append(self.forward_q.get())
        now = time.monotonic()
        if now - self.last_poll >= self.args.poll and not self.queue:
            self.last_poll = now
            with self.cache.lock:
                keys = sorted(self.cache.wanted) or sorted(self.cache.regs)
            for i in range(0, len(keys), 20):           # captures show up to 22 per READ
                self.queue.append(bytes([0x20]) + b"".join(bytes.fromhex(k) for k in keys[i:i + 20]))

    def run(self) -> None:
        log("ERV side: waiting for the ERV to ping 0x12")
        while not self.stop:
            fr = self.recv(1.0)
            if fr is None:
                continue
            if fr.mtype == 0x02:
                self.send(bytes([0x03]) + fr.payload[1:])
                log("ERV side: answered ping")
            elif fr.mtype == 0x04:
                self.send(bytes([0x05]))
                self.refill()
                while self.queue:
                    msg = self.queue.pop(0)
                    self.send(msg)
                    rsp = self.recv(self.args.erv_reply_timeout)
                    if rsp is None:
                        log("ERV side: no reply to", msg.hex(" "))
                        break
                    if rsp.mtype == 0x21:
                        values, _, _ = parse_registers(rsp.payload)
                        for v in values:
                            self.cache.put(v.key, v.data)
                    elif rsp.mtype == 0x41:
                        log("ERV side: write acknowledged", rsp.payload.hex(" "))
                self.send(bytes([0x04]))                 # hand the token back


# --------------------------------------------------------------------------- console
def console(cache: Cache, stop: threading.Event) -> None:
    for line in sys.stdin:
        p = line.split()
        if not p:
            continue
        try:
            cmd = p[0]
            if cmd == "quit":
                break
            if cmd == "dump":
                for k, v in sorted(cache.regs.items()):
                    print(f"{k}  {decode_value(v):<32} {KNOWN_REGISTERS.get(k, '')}")
            elif cmd == "show":
                v = cache.regs.get(p[1].upper())
                print(p[1].upper(), decode_value(v) if v is not None else "(not in cache)")
            elif cmd == "set":
                cache.put(p[1].upper(), bytes.fromhex(p[2]))
            elif cmd == "seti":
                cache.put(p[1].upper(), struct.pack("<i", int(p[2])))
            elif cmd == "setf":
                cache.put(p[1].upper(), struct.pack("<f", float(p[2])))
            elif cmd == "misses":
                for k, n in cache.misses.most_common():
                    print(f"{k}  x{n}  {KNOWN_REGISTERS.get(k, '(unknown)')}")
            elif cmd == "save":
                json.dump(cache.snapshot_json(), open(p[1], "w"), indent=1)
                print("saved", p[1])
            else:
                print("commands: show dump set seti setf misses save quit")
        except (IndexError, ValueError) as e:
            print("error:", e)
    stop.set()


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("mode", choices=["bench", "proxy"])
    ap.add_argument("--screen-port", required=True, help="USB-RS485 adapter wired to the wall control")
    ap.add_argument("--erv-port", help="proxy mode: USB-RS485 adapter wired to the ERV")
    ap.add_argument("--snapshot", action="append", default=[], help="snapshot.json to preload (repeatable)")
    ap.add_argument("--out", help="write OUT.frames.csv, OUT.snapshot.json, OUT.misses.txt on exit")
    ap.add_argument("--unknown", choices=["omit", "empty"], default="omit",
                    help="register not in cache: leave it out of the reply (default) or send it with length 0 (GUESS)")
    ap.add_argument("--order", choices=["erv", "request"], default="erv", help="reply order (default mimics the ERV)")
    ap.add_argument("--ping-window", type=float, default=0.040, help="s to wait for a ping reply (captures: ~48 ms between pings)")
    ap.add_argument("--token-window", type=float, default=0.050, help="s to wait for 05 after offering the token")
    ap.add_argument("--hold-timeout", type=float, default=0.200, help="s of silence before taking the token back")
    ap.add_argument("--idle", type=float, default=0.010, help="s to pause between token offers")
    ap.add_argument("--lost-after", type=int, default=50, help="missed token offers before logging 'lost'")
    ap.add_argument("--poll", type=float, default=2.0, help="proxy: s between cache refreshes from the ERV")
    ap.add_argument("--erv-reply-timeout", type=float, default=0.200)
    args = ap.parse_args()

    import serial  # pip install pyserial

    def open_port(p):
        return serial.Serial(p, 38400, bytesize=8, parity="N", stopbits=1, timeout=0.002)

    cache = Cache()
    for s in args.snapshot:
        cache.load(s)
    an_screen, an_erv = Analyzer(), Analyzer()
    fq: queue.Queue | None = None
    threads = []
    if args.mode == "proxy":
        if not args.erv_port:
            ap.error("proxy mode needs --erv-port")
        fq = queue.Queue()
        threads.append(ErvSide(open_port(args.erv_port), cache, an_erv, args, fq))
    threads.append(ScreenSide(open_port(args.screen_port), cache, an_screen, args, fq))
    for t in threads:
        t.start()

    stop = threading.Event()
    threading.Thread(target=console, args=(cache, stop), daemon=True).start()
    try:
        while not stop.is_set():
            time.sleep(0.2)
    except KeyboardInterrupt:
        pass
    for t in threads:
        t.stop = True

    if args.out:
        an_screen.save(args.out + ".screen")
        if args.mode == "proxy":
            an_erv.save(args.out + ".erv")
        json.dump(cache.snapshot_json(), open(args.out + ".snapshot.json", "w"), indent=1)
        with open(args.out + ".misses.txt", "w") as f:
            for k, n in cache.misses.most_common():
                f.write(f"{k}\t{n}\t{KNOWN_REGISTERS.get(k, '')}\n")
        print(f"wrote {args.out}.*", file=sys.stderr)
    print("\nScreen-side summary:", file=sys.stderr)
    an_screen.report(out=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
