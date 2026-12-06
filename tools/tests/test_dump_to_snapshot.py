"""dump_to_snapshot.py: parse the proxy's register dump log into a snapshot."""

import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))

from dump_to_snapshot import DEFAULT_HEADER, load_header_seeds, parse_dump  # noqa: E402

LOG = [
    "[09:00:00][I][broan_proxy:582]: ================ PROXY REGISTER DUMP (4 regs) ================",
    "[09:00:00][I][broan_proxy:1983]:   Reg 0x0020 | ERV:YES  | Wall R:  12 W: 0 | Len:  1 | [0A]",
    "\x1b[0;32m[09:00:00][I][broan_proxy:1983]:   Reg 0x0510 | ERV:YES  | Wall R:   3 W: 0 | Len:  4 | [00 00 A9 42]\x1b[0m",
    "[09:00:00][I][broan_proxy:1983]:   Reg 0x0AF0 | ERV:YES  | Wall R:   1 W: 0 | Len:120 | "
    "[FF FF FF FF 00 00 00 00 00 00 00 00 ...]",
    "[09:00:00][I][broan_proxy:1983]:   Reg 0x1750 | ERV:SEED | Wall R:   0 W: 0 | Len:  4 | [00 00 AA 42]",
    "[09:00:00][I][broan_proxy:1983]:   Reg 0x1600 | ERV:YES  | Wall R:   0 W: 0 | Len:  0 | []",
    "unrelated line",
]


def test_header_seeds_load():
    seeds = load_header_seeds(DEFAULT_HEADER)
    assert len(seeds) == 61
    assert seeds["0BF0"][:3] == b"STD" and len(seeds["0BF0"]) == 30
    assert len(seeds["0AF0"]) == 120


def test_parse_dump():
    snap, rep = parse_dump(LOG, load_header_seeds(DEFAULT_HEADER))
    assert snap.regs["0020"]["hex"] == "0a"
    assert snap.regs["0510"]["hex"] == "0000a942"
    assert len(bytes.fromhex(snap.regs["0AF0"]["hex"])) == 120       # completed from the header seed
    assert rep["filled_from_header"] == ["0AF0"]
    assert "1750" not in snap.regs and rep["skipped_seed"] == ["1750"]
    assert snap.regs["1600"]["hex"] == ""


def test_truncated_mismatch_is_left_out():
    log = ["Reg 0x0AF0 | ERV:YES  | Wall R:   1 W: 0 | Len:120 | [01 02 03 04 05 06 07 08 09 0A 0B 0C ...]"]
    snap, rep = parse_dump(log, load_header_seeds(DEFAULT_HEADER))
    assert "0AF0" not in snap.regs and rep["skipped_truncated"] == ["0AF0"]


def test_full_length_dump_line():
    full = " ".join(["01"] + ["00"] * 119)
    log = [f"[I][broan_proxy:2016]:   Reg 0x0AF0 | ERV:YES  | Wall R:   1 W: 0 | Len:120 | [{full}]"]
    snap, rep = parse_dump(log, {})
    assert len(bytes.fromhex(snap.regs["0AF0"]["hex"])) == 120 and rep["kept"] == ["0AF0"]
