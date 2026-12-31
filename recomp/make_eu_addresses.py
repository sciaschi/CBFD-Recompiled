#!/usr/bin/env python3
"""
Makes host/src/eu_addresses.inc: the game data addresses the host's code uses (the US
version's, as host/src names them), each with the EU version's address, for
conker::game_address() (host/src/overlays.cpp). Developers only: it needs both ROMs,
and its output is committed. Run it again after adding an address to the host.

The EU version's data is the US version's, moved by a few hundred bytes in places. A
function the two versions have unchanged (recomp/make_eu_syms.py) builds the same
addresses with lui and addiu (or a load or store) at the same places, so each such
pair gives a US address and its EU one. An address the host uses that no code builds
(a field inside a structure) takes the shift of the nearest address below it that
code builds, if the nearest above has the same shift.

host/src's addresses are its literals 0x80XXXXXX, except the fixed ones below (the
memory's bounds, libultra's boot addresses).

Usage: make_eu_addresses.py <US ROM> <EU ROM>
"""
import bisect
import collections
import glob
import os
import re
import struct
import sys

import unpack_rom
from eu_config import functions
from make_eu_syms import US_SECTIONS, EU_SECTIONS, masked

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
# Not game data: the memory's start, the boot code's addresses (osCicId, the entry point), the heap's end and
# constants that only look like addresses. Nor is anything past the game's 4MB, which only the host uses
# (more_bots.cpp, windy_effects.cpp).
FIXED = {0x80000000, 0x80000300, 0x80000310, 0x80001000, 0x8039CCCA, 0x803F5000}
SPARE = 0x80400000
# Addresses no code builds that aren't in a structure either, found by watching the US version play; 0 where
# the EU one isn't known yet (conker::game_address() gives 0 for it in the EU version, which nothing matches).
FOUND = {
    0x8007B820: (0, "the bar's sequence player (sound_volumes.cpp), on the heap: not yet seen in the EU version"),
}


def address_pairs(words):
    """{(lui index, use index): address} for lui/addiu (or load/store) pairs."""
    out = {}
    for i, w in enumerate(words):
        if w >> 26 != 0x0F:
            continue
        rt, hi = (w >> 16) & 31, w & 0xFFFF
        for j in range(i + 1, min(i + 12, len(words))):
            x = words[j]
            op = x >> 26
            if (op == 0x09 or op >= 0x20) and ((x >> 21) & 31) == rt:
                lo = x & 0xFFFF
                out[(i, j)] = ((hi << 16) + (lo - 0x10000 if lo & 0x8000 else lo)) & 0xFFFFFFFF
            if op == 0x0F and ((x >> 16) & 31) == rt:
                break
    return out


def main(us_rom, eu_rom):
    us = bytes(unpack_rom.unpack(open(us_rom, "rb").read()))
    eu = bytes(unpack_rom.unpack(open(eu_rom, "rb").read(), unpack_rom.EU))
    us_funcs = functions(os.path.join(HERE, "conker.us.syms.toml"))
    eu_funcs = functions(os.path.join(HERE, "conker.eu.syms.toml"))
    votes = collections.defaultdict(collections.Counter)
    for name, (sec, uv, size) in us_funcs.items():
        if name not in eu_funcs:
            continue
        ev = eu_funcs[name][1]
        uo = US_SECTIONS[sec][0] + uv - US_SECTIONS[sec][1]
        eo = EU_SECTIONS[sec][0] + ev - EU_SECTIONS[sec][1]
        ub, eb = us[uo:uo + size], eu[eo:eo + size]
        if masked(ub) != masked(eb):
            continue
        uw = struct.unpack(f">{size // 4}I", ub)
        ew = struct.unpack(f">{size // 4}I", eb)
        ep = address_pairs(ew)
        for key, addr in address_pairs(uw).items():
            if key in ep and 0x80000000 <= addr < 0x80800000:
                votes[addr][ep[key]] += 1
    known = {a: c.most_common(1)[0][0] for a, c in votes.items()}
    starts = sorted(known)

    used = collections.defaultdict(set)
    for path in sorted(glob.glob(os.path.join(ROOT, "host", "src", "**", "*.cpp"), recursive=True)):
        for line in open(path, encoding="utf-8"):
            code = line.split("//")[0]
            for m in re.finditer(r"0x(80[0-9A-Fa-f]{6})\b", code):
                addr = int(m.group(1), 16)
                if addr not in FIXED and addr < SPARE:
                    used[addr].add(os.path.relpath(path, os.path.join(ROOT, "host", "src")).replace("\\", "/"))
    rows, problems = [], []
    for addr in sorted(used):
        if addr in known:
            rows.append((addr, known[addr], "built by the code"))
            continue
        if addr in FOUND:
            rows.append((addr,) + FOUND[addr])
            continue
        i = bisect.bisect_right(starts, addr)
        below = starts[i - 1] if i else None
        above = starts[i] if i < len(starts) else None
        if below is not None and above is not None and known[below] - below == known[above] - above:
            rows.append((addr, addr + known[below] - below, f"0x{addr - below:X} into 0x{below:08X}"))
        else:
            problems.append(f"0x{addr:08X} ({', '.join(sorted(used[addr]))}): its neighbours move differently")
    with open(os.path.join(ROOT, "host", "src", "eu_addresses.inc"), "w", newline="\n") as f:
        f.write("// The game data addresses host/src uses: the US version's, then the EU version's (recomp/make_eu_addresses.py,\n"
                "// which made this file: don't edit it by hand).\n")
        for us_addr, eu_addr, how in rows:
            f.write(f"{{ 0x{us_addr:08X}, 0x{eu_addr:08X} }}, // {how}; {', '.join(sorted(used[us_addr]))}\n")
    print(f"{len(rows)} addresses written to host/src/eu_addresses.inc")
    if problems:
        sys.exit("make_eu_addresses: not placed:\n  " + "\n  ".join(problems))


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
