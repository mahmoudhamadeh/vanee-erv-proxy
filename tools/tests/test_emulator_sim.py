"""End-to-end simulation: the emulator on one end of a virtual serial line, a fake wall
control (behaving like the VTSPEEDW in the captures) on the other. Linux/macOS only (pty).

Bench mode: the fake screen must be discovered, get the token, read registers, write one,
and see the new value on its next read.
Proxy mode: adds a fake ERV on a second pty; values must flow ERV -> cache -> screen and a
screen write must reach the ERV."""

import os
import pty
import subprocess
import sys
import time
import tty
import json

import pytest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))

from broan_proto import Framer, build_frame, parse_registers  # noqa: E402

pytestmark = pytest.mark.skipif(sys.platform == "win32", reason="needs pty")

SNAP = {
    "0020": {"hex": "09"},             # fan mode
    "0220": {"hex": "09"},             # base mode
    "1700": {"hex": "ffffffff"},       # no fault
    "0510": {"hex": "00009142"},       # 72.5 CFM
}


class Port:
    def __init__(self):
        self.master, slave = pty.openpty()
        tty.setraw(self.master)
        tty.setraw(slave)
        self.name = os.ttyname(slave)
        self.slave = slave
        os.set_blocking(self.master, False)
        self.framer = Framer()
        self.pending = []

    def write(self, target, sender, payload):
        os.write(self.master, build_frame(target, sender, payload))

    def drain(self):
        self.pending.clear()
        try:
            while os.read(self.master, 4096):
                pass
        except BlockingIOError:
            pass
        self.framer = Framer()

    def read_frame(self, timeout=1.0):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            if self.pending:
                return self.pending.pop(0)
            try:
                data = os.read(self.master, 256)
            except BlockingIOError:
                time.sleep(0.002)
                continue
            self.pending += self.framer.feed(data)
        return None


def run_emulator(args, tmp_path):
    out = str(tmp_path / "run")
    proc = subprocess.Popen([sys.executable, os.path.join(HERE, "..", "erv_emulator.py"), *args,
                             "--out", out, "--lost-after", "1000"],
                            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    return proc, out


def screen_session(screen, addr=0x11):
    """Behave like the VTSPEEDW: answer our ping, then on each token read or write."""
    # 1. wait for the ping to our address, answer it
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        fr = screen.read_frame()
        if fr and fr.mtype == 0x02 and fr.target == addr:
            screen.write(0x10, addr, bytes([0x03]) + fr.payload[1:])
            break
    else:
        raise AssertionError("never pinged")

    def with_token(payload):
        screen.drain()          # ignore token offers that piled up while we were busy
        while True:
            fr = screen.read_frame(2.0)
            assert fr is not None, "no token offered"
            if fr.mtype == 0x04 and fr.target == addr:
                break
        screen.write(0x10, addr, bytes([0x05]))
        screen.write(0x10, addr, payload)
        rsp = screen.read_frame(1.0)
        screen.write(0x10, addr, bytes([0x04]))       # give token back
        ack = screen.read_frame(1.0)
        assert ack is not None and ack.mtype == 0x05
        return rsp

    return with_token


def test_bench(tmp_path):
    snap = tmp_path / "snap.json"
    snap.write_text(json.dumps(SNAP))
    screen = Port()
    proc, out = run_emulator(["bench", "--screen-port", screen.name, "--snapshot", str(snap)], tmp_path)
    try:
        talk = screen_session(screen)
        rsp = talk(bytes.fromhex("20 0020 1700 0510 7777"))
        vals, keys, err = parse_registers(rsp.payload)
        assert rsp.mtype == 0x21 and not err
        assert keys == ["0020", "0510", "1700"]           # ERV order (group 20, 10, 00); 7777 unknown -> omitted
        assert dict((v.key, v.data.hex()) for v in vals)["0510"] == "00009142"
        ack = talk(bytes.fromhex("40 0020 01 0a"))           # set fan mode MAX
        assert ack.mtype == 0x41 and parse_registers(ack.payload)[1] == ["0020"]
        rsp = talk(bytes.fromhex("20 0020"))
        assert parse_registers(rsp.payload)[0][0].data == b"\x0a"
    finally:
        proc.communicate("quit\n", timeout=5)
    misses = open(out + ".misses.txt").read()
    assert "7777" in misses


def test_proxy(tmp_path):
    snap = tmp_path / "snap.json"
    snap.write_text(json.dumps({"0020": {"hex": "09"}}))
    screen, erv = Port(), Port()
    proc, out = run_emulator(["proxy", "--screen-port", screen.name, "--erv-port", erv.name,
                              "--snapshot", str(snap), "--poll", "0.2"], tmp_path)
    erv_regs = {"0020": b"\x09", "0510": bytes.fromhex("00009142")}
    written = []
    try:
        # Fake ERV: ping 0x12, then keep offering it the token and answering.
        for _ in range(50):     # the real ERV keeps pinging until someone answers
            erv.write(0x12, 0x10, bytes([0x02]) + b"Ping")
            fr = erv.read_frame(0.1)
            if fr and fr.mtype == 0x03:
                break
        else:
            raise AssertionError("proxy never answered the ERV ping")
        talk = screen_session(screen)

        def erv_cycle():
            erv.drain()
            erv.write(0x12, 0x10, bytes([0x04]))
            while True:
                fr = erv.read_frame(1.0)
                assert fr is not None
                if fr.mtype == 0x05:
                    continue
                if fr.mtype == 0x04:
                    erv.write(0x12, 0x10, bytes([0x05]))
                    return
                if fr.mtype == 0x20:
                    _, keys, _ = parse_registers(fr.payload)
                    body = b"".join(bytes.fromhex(k) + bytes([len(erv_regs.get(k, b""))]) + erv_regs.get(k, b"")
                                    for k in keys if k in erv_regs)
                    erv.write(0x12, 0x10, bytes([0x21]) + body)
                if fr.mtype == 0x40:
                    vals, keys, _ = parse_registers(fr.payload)
                    written.extend(vals)
                    erv.write(0x12, 0x10, bytes([0x41]) + b"".join(bytes.fromhex(k) for k in keys))

        talk(bytes.fromhex("20 0020 0510"))        # first ask: 0510 not cached yet -> marks it wanted
        time.sleep(0.3)
        erv_cycle()                                # proxy polls the ERV for wanted keys
        rsp = talk(bytes.fromhex("20 0510"))
        assert parse_registers(rsp.payload)[0][0].data.hex() == "00009142"
        talk(bytes.fromhex("40 0020 01 0a"))       # screen sets MAX
        erv_cycle()                                # forwarded to the ERV
        assert any(v.key == "0020" and v.data == b"\x0a" for v in written)
    finally:
        proc.communicate("quit\n", timeout=5)
