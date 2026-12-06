#!/usr/bin/env python3
"""Turn the proxy's "Dump Proxy Register Cache" log into a snapshot.json.

The ESP32 proxy keeps a copy of every register it has seen. Pressing the "Dump Proxy Register Cache"
button in Home Assistant prints that cache to the ESPHome log, one line per register:

    [I][broan_proxy:1983]:   Reg 0x0020 | ERV:YES  | Wall R:  12 W: 0 | Len:  1 | [09]

This script reads a saved copy of that log and writes the same snapshot.json format as broan_sniff.py,
so the result can seed erv_emulator.py or be compared with `broan_sniff.py diff`.

The log prints at most 12 bytes per value. Longer values (the 120-byte fault log 0x0AF0 and the 30-byte
profile string 0x0BF0) end in "...". For those the script uses the component's built-in starting values
(seed_defaults_() in the component) when the first 12 bytes match, and leaves the register out
otherwise. Registers marked "ERV:SEED" were never read from the ERV and are left out unless
--include-seeds is given.

    python dump_to_snapshot.py esp_log.txt --out v150h75ns-vttouchw
    python dump_to_snapshot.py esp_log.txt --out v150h75ns-vttouchw --header ../components/broan_erv_proxy
"""

from __future__ import annotations

import argparse
import json
import os
import re
import sys

from broan_proto import Snapshot

DUMP_RE = re.compile(
    r"Reg 0x([0-9A-Fa-f]{4}) \| ERV:(YES|SEED)\s*\| Wall R:\s*(\d+) W:\s*(\d+) \| Len:\s*(\d+) \| \[([0-9A-Fa-f ]*?)( \.\.\.)?\]"
)
SEED_RE = re.compile(r"seed_reg_\(0x([0-9A-Fa-f]{4}),\s*\{([^}]*)\}\)", re.S)
ANSI_RE = re.compile(r"\x1b\[[0-9;]*m")

DEFAULT_HEADER = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "components", "broan_erv_proxy")


def load_header_seeds(path: str) -> dict[str, bytes]:
    """Built-in starting values from seed_defaults_() in the component (a source file or its folder)."""
    if not path or not os.path.exists(path):
        return {}
    files = [path] if os.path.isfile(path) else [
        os.path.join(path, f) for f in sorted(os.listdir(path)) if f.endswith((".h", ".cpp"))]
    text = "".join(open(f, encoding="utf-8").read() for f in files)
    seeds = {}
    for key, body in SEED_RE.findall(text):
        vals = [int(v, 16) for v in re.findall(r"0x([0-9A-Fa-f]{2})", body)]
        seeds[key.upper()] = bytes(vals)
    return seeds


def parse_dump(lines, seeds: dict[str, bytes], include_seeds: bool = False):
    """Return (snapshot, report). report lists what was kept, filled or skipped."""
    snap = Snapshot()
    report = {"kept": [], "filled_from_header": [], "skipped_seed": [], "skipped_truncated": [], "bad_length": []}
    for raw in lines:
        line = ANSI_RE.sub("", raw)
        m = DUMP_RE.search(line)
        if not m:
            continue
        key, origin, length = m.group(1).upper(), m.group(2), int(m.group(5))
        shown = bytes.fromhex(m.group(6).replace(" ", "")) if m.group(6).strip() else b""
        truncated = bool(m.group(7))
        if origin == "SEED" and not include_seeds:
            report["skipped_seed"].append(key)
            continue
        if truncated:
            full = seeds.get(key)
            if full is not None and len(full) == length and full[:len(shown)] == shown:
                snap.update(key, full, "proxy register dump (tail from built-in seed)", None)
                report["filled_from_header"].append(key)
            else:
                report["skipped_truncated"].append(key)
            continue
        if len(shown) != length:
            report["bad_length"].append(key)
            continue
        snap.update(key, shown, "proxy register dump", None)
        report["kept"].append(key)
    return snap, report


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("log", help="saved ESPHome log containing a PROXY REGISTER DUMP")
    ap.add_argument("--out", required=True, help="write NAME.snapshot.json")
    ap.add_argument("--header", default=DEFAULT_HEADER, help="component source file or folder with seed_defaults_() (default: the repo's)")
    ap.add_argument("--include-seeds", action="store_true", help="also keep registers never read from the ERV")
    args = ap.parse_args()

    with open(args.log, encoding="utf-8", errors="replace") as f:
        snap, report = parse_dump(f, load_header_seeds(args.header), args.include_seeds)

    if not snap.regs:
        print("No register dump lines found. Press 'Dump Proxy Register Cache' and save the log that follows.",
              file=sys.stderr)
        return 1
    out = args.out + ".snapshot.json"
    with open(out, "w", encoding="utf-8") as f:
        json.dump(snap.to_json(), f, indent=1)
    print(f"Wrote {out}: {len(snap.regs)} registers")
    print(f"  from the dump:            {len(report['kept'])}")
    print(f"  long values completed:    {len(report['filled_from_header'])} {' '.join(report['filled_from_header'])}")
    if report["skipped_truncated"]:
        print(f"  long values left out:     {' '.join(report['skipped_truncated'])} (first 12 bytes differ from the built-in seed)")
    if report["skipped_seed"]:
        print(f"  never read from the ERV:  {len(report['skipped_seed'])} left out (use --include-seeds to keep)")
    if report["bad_length"]:
        print(f"  unreadable lines:         {' '.join(report['bad_length'])}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
