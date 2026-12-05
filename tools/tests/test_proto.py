"""Protocol tests: known frames from the reverse-engineering write-up, plus every frame in
whiskthecat's Broan485 captures if that repo is checked out next to this one
(set BROAN485=/path/to/Broan485 to point elsewhere)."""

import glob
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))

from broan_proto import Framer, build_frame, checksum, decode_value, parse_registers  # noqa: E402

# Frames quoted on spitko.net (Aug 2025) and present in the captures.
KNOWN = [
    "01 01 10 01 05 02 50 69 6e 67 59 04",   # ERV pings address 0x01
    "01 11 10 01 01 04 d9 04",               # ERV offers the token to 0x11
    "01 10 11 01 01 05 d8 04",               # 0x11 accepts
    "01 10 11 01 04 40 00 50 00 4a 04",      # controller heartbeat write 0050, len 0
]


def test_known_frames_roundtrip():
    for h in KNOWN:
        raw = bytes.fromhex(h)
        target, sender, n = raw[1], raw[2], raw[4]
        payload = raw[5:5 + n]
        assert checksum(target, sender, payload) == raw[-2], h
        assert build_frame(target, sender, payload) == raw, h


def test_framer_resyncs_after_garbage():
    f = Framer()
    good = bytes.fromhex(KNOWN[1])
    frames = f.feed(b"\x00\xff\x01\x99" + good + good[:3])
    assert len(frames) == 1 and frames[0].payload == b"\x04"
    frames = f.feed(good[3:])
    assert len(frames) == 1


def test_parse_registers():
    vals, keys, err = parse_registers(bytes.fromhex("21 0220 01 0a 1700 04 ffffffff"))
    assert not err and keys == ["0220", "1700"]
    assert vals[0].data == b"\x0a" and decode_value(vals[1].data).startswith("int -1")
    _, keys, err = parse_registers(bytes.fromhex("20 0020 0510"))
    assert keys == ["0020", "0510"] and not err
    _, _, err = parse_registers(bytes.fromhex("21 0220 04 01"))
    assert err


def test_float_decoding():
    assert "float 72.5" in decode_value(struct.pack("<f", 72.5))


def test_real_captures_have_no_checksum_errors():
    root = os.environ.get("BROAN485", os.path.join(os.path.dirname(__file__), "..", "..", "Broan485"))
    files = glob.glob(os.path.join(root, "**", "*.txt"), recursive=True)
    if not files:
        import pytest
        pytest.skip("Broan485 captures not found")
    from broan_sniff import iter_file
    total = bad = 0
    for p in files:
        f = Framer()
        for t, chunk in iter_file(p):
            total += len(f.feed(chunk, t))
        bad += f.bad_checksum
    assert total > 1000 and bad == 0
