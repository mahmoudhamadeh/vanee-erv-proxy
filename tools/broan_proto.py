"""Broan / Venmar / VanEE ERV RS485 protocol helpers.

Frame layout (all bytes), as implemented in nspitko/broan_erv_uart:

    01  <target>  <sender>  01  <len>  <payload: len bytes>  <checksum>  04

    checksum = (0 - (0x01 + target + sender + 0x01 + len + sum(payload) - 1)) & 0xFF

Addresses: the ERV is 0x10. Wall controls answer the ERV's address scan
(it pings 0x01..0x1F); a VTSPEEDW answered at 0x11, the ESPHome component uses 0x12.

Payload byte 0 is the message type:
    02 'Ping'  ERV -> address being scanned       03 'Ping'  reply from a controller
    04         "you may talk now" (token offer)    05         token accepted
    20 hi lo [hi lo ...]                read registers
    21 hi lo len data [hi lo len data]  read response
    40 hi lo len data [...]             write registers
    41 hi lo [hi lo ...]                write ACK
"""

from __future__ import annotations

import struct
from dataclasses import dataclass, field

HEADER = 0x01
ALIGN = 0x01
FOOTER = 0x04
ERV_ADDR = 0x10

MSG_NAMES = {
    0x02: "PING",
    0x03: "PONG",
    0x04: "TOKEN",
    0x05: "TOKEN_ACK",
    0x20: "READ",
    0x21: "READ_RESP",
    0x40: "WRITE",
    0x41: "WRITE_ACK",
}

# Registers already mapped by nspitko/broan_erv_uart (broan.h). Key = "HHLL" (high, low).
KNOWN_REGISTERS = {
    "0020": "Fan mode",
    "0F22": "Humidity control on/off",
    "0222": "INT mode on-time (s)",
    "0C22": "Target humidity (a)",
    "0A22": "Target humidity (b)",
    "1400": "Uptime (s)",
    "2350": "Power draw (W)",
    "01E0": "Temperature in (C)",
    "03E0": "Temperature out (C)",
    "0510": "Intake CFM",
    "0610": "Exhaust CFM",
    "0310": "Intake RPM",
    "0410": "Exhaust RPM",
    "0622": "MED target CFM in",
    "0822": "MED target CFM out",
    "0E50": "MAX target CFM in",
    "0F50": "MAX target CFM out",
    "0A50": "MIN target CFM in",
    "0B50": "MIN target CFM out",
    "0050": "Controller heartbeat (write, len 0)",
    "0450": "Controller humidity (write only)",
    "0550": "Controller temperature (write only)",
    "0130": "Filter reset (write 1)",
    "0830": "Seconds until filter reset",
    "0930": "Filter life stage",
    "1A00": "Warning code (-1 = OK)",
    "1700": "Fault code (-1 = OK)",
    "0220": "Base mode",
    "0720": "Active mode",
    "0200": "Firmware",
    "0260": "Model",
    "0100": "Firmware version",
    "0160": "Hardware revision",
}


def checksum(target: int, sender: int, payload: bytes) -> int:
    total = HEADER + target + sender + ALIGN + len(payload) + sum(payload)
    return (0 - (total - 1)) & 0xFF


def build_frame(target: int, sender: int, payload: bytes) -> bytes:
    return bytes([HEADER, target, sender, ALIGN, len(payload), *payload,
                  checksum(target, sender, payload), FOOTER])


def reg_key(hi: int, lo: int) -> str:
    return f"{hi:02X}{lo:02X}"


@dataclass
class Frame:
    target: int
    sender: int
    payload: bytes
    t: float | None = None          # seconds, if the source had timestamps
    ok: bool = True                 # checksum + footer valid
    error: str = ""

    @property
    def mtype(self) -> int:
        return self.payload[0] if self.payload else -1

    @property
    def name(self) -> str:
        return MSG_NAMES.get(self.mtype, f"0x{self.mtype:02X}")

    def raw(self) -> bytes:
        return build_frame(self.target, self.sender, self.payload)


@dataclass
class RegValue:
    key: str
    data: bytes

    def decoded(self) -> str:
        return decode_value(self.data)


def decode_value(data: bytes) -> str:
    """Best-effort human reading of a register value (little-endian)."""
    n = len(data)
    if n == 0:
        return "(empty)"
    if n == 1:
        return f"byte {data[0]}"
    if n == 4:
        i = struct.unpack("<i", data)[0]
        f = struct.unpack("<f", data)[0]
        parts = [f"int {i}"]
        if f == f and abs(f) < 1e7 and (abs(f) > 1e-3 or f == 0.0):  # plausible float
            parts.append(f"float {f:.4g}")
        return " / ".join(parts)
    if all(32 <= b < 127 or b == 0 for b in data):
        return "str " + repr(data.rstrip(b"\x00").decode("ascii", "replace"))
    return "hex " + data.hex(" ")


def parse_registers(payload: bytes) -> tuple[list[RegValue], list[str], str]:
    """Return (values, keys, error) for a message.

    READ / WRITE_ACK carry keys only; READ_RESP / WRITE carry key + len + data.
    """
    mtype = payload[0]
    body = payload[1:]
    values: list[RegValue] = []
    keys: list[str] = []
    i = 0
    try:
        if mtype in (0x20, 0x41):
            if len(body) % 2:
                return values, keys, "odd register list length"
            for i in range(0, len(body), 2):
                keys.append(reg_key(body[i], body[i + 1]))
        elif mtype in (0x21, 0x40):
            while i < len(body):
                hi, lo, n = body[i], body[i + 1], body[i + 2]
                data = bytes(body[i + 3:i + 3 + n])
                if len(data) != n:
                    return values, keys, f"truncated value at offset {i}"
                values.append(RegValue(reg_key(hi, lo), data))
                keys.append(reg_key(hi, lo))
                i += 3 + n
    except IndexError:
        return values, keys, f"truncated register list at offset {i}"
    return values, keys, ""


class Framer:
    """Turns a byte stream into Frames, resynchronising on bad data."""

    def __init__(self) -> None:
        self.buf = bytearray()
        self.dropped = 0       # bytes skipped while hunting for a frame start
        self.bad_checksum = 0  # candidate frames rejected on checksum

    def feed(self, data: bytes, t: float | None = None) -> list[Frame]:
        self.buf.extend(data)
        out: list[Frame] = []
        while True:
            # Need at least header(5) + checksum + footer.
            if len(self.buf) < 7:
                break
            b = self.buf
            if b[0] != HEADER or b[3] != ALIGN or b[1] > 0x20 or b[2] > 0x20:
                del b[0]
                self.dropped += 1
                continue
            n = b[4]
            total = 5 + n + 2
            if len(b) < total:
                break
            target, sender = b[1], b[2]
            payload = bytes(b[5:5 + n])
            cs, foot = b[5 + n], b[6 + n]
            if foot != FOOTER:
                # Not a real frame boundary; slide by one and keep hunting.
                del b[0]
                self.dropped += 1
                continue
            if cs != checksum(target, sender, payload):
                # Either line noise or a false frame start; resync one byte on.
                self.bad_checksum += 1
                del b[0]
                self.dropped += 1
                continue
            out.append(Frame(target, sender, payload, t))
            del b[:total]
        return out


@dataclass
class Snapshot:
    """Latest raw value of every register seen, plus where it came from."""
    regs: dict = field(default_factory=dict)   # key -> {"hex","source","t"}

    def update(self, key: str, data: bytes, source: str, t: float | None) -> bool:
        prev = self.regs.get(key)
        changed = prev is None or prev["hex"] != data.hex()
        self.regs[key] = {"hex": data.hex(), "source": source, "t": t}
        return changed

    def to_json(self) -> dict:
        return {k: {**v, "name": KNOWN_REGISTERS.get(k, ""),
                    "decoded": decode_value(bytes.fromhex(v["hex"]))}
                for k, v in sorted(self.regs.items())}
