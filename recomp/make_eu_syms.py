#!/usr/bin/env python3
"""
Makes the EU version's symbols file (recomp/conker.eu.syms.toml) and code rewrites
(recomp/eu_code_rewrites.txt) from the US ones, by finding each US function in the
EU code. Developers only: it needs both ROMs, and its output is committed.

The EU code is the US code with a few hundred bytes added here and there, so:

  1. Each US function is looked for in the same section of the EU code, with the
     fields that hold addresses masked (jal/j targets, and the immediates of lui,
     addiu, ori and of loads and stores not based on $sp). One match: placed.
  2. A function found in several places, or too short to search for, is placed
     between its placed neighbours (functions keep their order), at the shift
     either neighbour has; a run of them filling a gap of their total size exactly
     is laid out in it.
  3. What's left of each gap is the code the EU version changed. Where the US has
     no functions between the same neighbours, it's data in the code and is left
     out. Where it has as many as the gap has pieces (cut at the jal targets in
     it and the code addresses the code builds with lui/addiu, such as threads'
     entry points, or keeps in tables), of sizes within half, they're the same functions in order.
     Otherwise each piece is named after the
     unplaced US function it most resembles (a size within 25%, half its words the
     same), or eu_func_<address>.
  4. Every jal target inside a function becomes a function too, to the end of
     the function it's in (as recomp/prepare_elf.py does for the US ELF).

Functions keep their US names, so conker.toml's hooks and stubs name the same
code; recomp/eu_config.py moves their addresses (and checks the code they're in
is unchanged). The code rewrites (recomp/code_rewrites.txt) move the same way.

Usage: make_eu_syms.py <US ROM> <EU ROM>
"""
import bisect
import collections
import os
import re
import struct
import sys

import unpack_rom

HERE = os.path.dirname(os.path.abspath(__file__))
# Each code section: the section's start in the unpacked image of each version, and its vram.
US_SECTIONS = {".init": (0x1000, 0x10001000), ".game": (0x2D4B0, 0x15000000), ".debugger": (0x255880, 0x16000000)}
EU_SECTIONS = {".init": (0x1000, 0x10001000), ".game": (0x2D810, 0x15000000), ".debugger": (0x256450, 0x16000000)}
# The EU sections for the symbols file: name, image offset, vram, size (the US file's sections, moved).
EU_SECTION_TABLE = [("", 0, 0, 0), (".header", 0, 0, 0x40), (".boot", 0x40, 0x40, 0xFC0),
                    (".init", 0x1000, 0x10001000, 0x28400), (".init_data", 0x29400, 0x80029400, 0x4410),
                    (".game", 0x2D810, 0x15000000, 0x1FA920), (".game_data", 0x228130, 0x80082EB0, 0x2E320),
                    (".debugger", 0x256450, 0x16000000, 0x4D58),
                    (".symtab", 0, 0, 0), (".strtab", 0, 0, 0), (".shstrtab", 0, 0, 0)]
# The code of each EU section (the rest of its size is data: .init's ends at 0x10029400, .debugger's at 0x16003700).
EU_CODE_SIZE = {".init": 0x28400, ".game": 0x1FA920, ".debugger": 0x3700}
FUNC_RE = re.compile(r'\{ name = "([^"]+)", vram = (0x[0-9A-F]+)(?:, rom = 0x[0-9A-F]+)?, size = (0x[0-9A-F]+) \}')


def mask(word):
    op = word >> 26
    if op in (2, 3):
        return word & 0xFC000000
    if op in (0x08, 0x09, 0x0D, 0x0F) or op >= 0x20:
        if op >= 0x20 and ((word >> 21) & 31) == 29:
            return word
        return word & 0xFFFF0000
    return word


def masked(data):
    return [mask(w) for w in struct.unpack(f">{len(data) // 4}I", data[:len(data) // 4 * 4])]


def us_functions(path):
    """{section: [(name, vram, size)]} from the US symbols file (recomp_entrypoint at .init's address)."""
    out = collections.defaultdict(list)
    for chunk in open(path, encoding="utf-8").read().split("[[section]]")[1:]:
        sec = re.search(r'name = "([^"]*)"', chunk).group(1)
        for m in FUNC_RE.finditer(chunk):
            name, vram, size = m.group(1), int(m.group(2), 16), int(m.group(3), 16)
            out[sec].append((name, 0x10001000 if name == "recomp_entrypoint" else vram, size))
    return out


def layout_section(sec, funcs, us, eu):
    """[[name, eu_vram, size, how, us_vram or None]] for one section, by address."""
    us_off, us_base = US_SECTIONS[sec]
    eu_off, base = EU_SECTIONS[sec]
    blob = eu[eu_off:eu_off + EU_CODE_SIZE[sec]]
    ew = masked(blob)
    index = collections.defaultdict(list)
    for i in range(len(ew) - 1):
        index[(ew[i], ew[i + 1])].append(i)
    n = len(funcs)
    place, how, cands = [None] * n, [None] * n, [[] for _ in range(n)]
    for k, (name, uv, size) in enumerate(funcs):
        o = us_off + uv - us_base
        uw = masked(us[o:o + size])
        if len(uw) < 2:
            continue
        hits = [base + i * 4 for i in index.get((uw[0], uw[1]), []) if ew[i:i + len(uw)] == uw]
        if len(uw) >= 4 and len(hits) == 1:
            place[k], how[k] = hits[0], "exact"
        else:
            cands[k] = hits

    def neighbours(k):
        lo = next(((place[j] + funcs[j][2], place[j] - funcs[j][1]) for j in range(k - 1, -1, -1)
                   if place[j] is not None), (None, None))
        hi = next(((place[j], place[j] - funcs[j][1]) for j in range(k + 1, n) if place[j] is not None), (None, None))
        return lo, hi

    for _ in range(8):
        for k, (name, uv, size) in enumerate(funcs):
            if place[k] is not None:
                continue
            (lo, shift_lo), (hi, shift_hi) = neighbours(k)
            ok = [c for c in cands[k] if c - uv in (shift_lo, shift_hi)] or \
                 [c for c in cands[k] if (lo is None or c >= lo - 0x1000) and (hi is None or c + size <= hi + 0x1000)]
            if len(ok) == 1:
                place[k], how[k] = ok[0], "candidate"
                continue
            if lo is not None and hi is not None and hi >= lo:
                run = []
                for j in range(k, n):
                    if place[j] is not None:
                        break
                    run.append(j)
                if sum(funcs[j][2] for j in run) == hi - lo:
                    at = lo
                    for j in run:
                        place[j], how[j] = at, "same-size gap"
                        at += funcs[j][2]
    entries = sorted(([funcs[k][0], place[k], funcs[k][2], how[k], funcs[k][1]] for k in range(n) if place[k] is not None),
                     key=lambda e: e[1])

    # The gaps between placed functions.
    us_starts = sorted(f[1] for f in funcs)
    free, covered = [], entries[0][1]
    for e in entries:
        if e[1] > covered:
            free.append((covered, e[1]))
        covered = max(covered, e[1] + e[2])
    if covered < base + len(blob):
        free.append((covered, base + len(blob)))
    jal = jal_targets(eu, sec) | code_values(eu) | data_pointers(eu)
    unplaced = [funcs[k] for k in range(n) if place[k] is None]
    pieces = []
    for lo, hi in free:
        before = max((e for e in entries if e[1] + e[2] <= lo), key=lambda e: e[1] + e[2], default=None)
        after = min((e for e in entries if e[1] >= hi), key=lambda e: e[1], default=None)
        if before and after:
            i = bisect.bisect_right(us_starts, before[4])
            if not (i < len(us_starts) and us_starts[i] < after[4]):
                continue  # no US functions here either: data in the code
        # The unplaced US functions between the same neighbours.
        between = [f for f in unplaced if before and after and before[4] < f[1] < after[4]]
        starts = sorted({lo} | {t for t in jal if lo < t < hi})
        parts = []
        for s, e in zip(starts, starts[1:] + [hi]):
            part = blob[s - base:e - base]
            end = len(part)
            while end >= 4 and part[end - 4:end] == b"\0\0\0\0":
                end -= 4
            if end:
                parts.append((s, end, part))
        if between and len(between) == len(parts) and \
                all(0.5 * f[2] <= p[1] <= 1.5 * f[2] for p, f in zip(parts, between)):
            # As many functions changed between the same neighbours in both versions: the same ones, in order.
            for (s, end, part), (name, uv, size) in zip(parts, between):
                unplaced = [f for f in unplaced if f[0] != name]
                pieces.append([name, s, end, "same place", uv])
            continue
        for s, end, part in parts:
            best = None
            for name, uv, size in unplaced:
                if not 0.75 * size <= end <= 1.25 * size:
                    continue
                o = us_off + uv - us_base
                same = sum(us[o + i:o + i + 4] == part[i:i + 4] for i in range(0, min(size, end), 4)) / (max(size, end) // 4)
                if same >= 0.5 and (best is None or same > best[0]):
                    best = (same, name, uv)
            if best:
                unplaced = [f for f in unplaced if f[0] != best[1]]
                pieces.append([best[1], s, end, "similar", best[2]])
            else:
                pieces.append([f"eu_func_{s:08X}", s, end, "changed", None])
    entries += pieces
    entries.sort(key=lambda e: e[1])
    return entries, len(unplaced)


def code_values(eu):
    """Code addresses the EU code builds with lui and addiu (thread entry points, callbacks)."""
    out = set()
    for s, (off, base) in EU_SECTIONS.items():
        words = struct.unpack_from(f">{EU_CODE_SIZE[s] // 4}I", eu, off)
        for i, w in enumerate(words):
            if w >> 26 != 0x0F:
                continue
            rt, hi = (w >> 16) & 31, w & 0xFFFF
            for x in words[i + 1:i + 12]:
                if x >> 26 == 0x09 and ((x >> 21) & 31) == rt:
                    lo = x & 0xFFFF
                    addr = ((hi << 16) + (lo - 0x10000 if lo & 0x8000 else lo)) & 0xFFFFFFFF
                    for s2, (off2, base2) in EU_SECTIONS.items():
                        if base2 <= addr < base2 + EU_CODE_SIZE[s2] and addr % 4 == 0:
                            out.add(addr)
                    break
                if x >> 26 == 0x0F and ((x >> 16) & 31) == rt:
                    break
    return out


def data_pointers(eu):
    """Code addresses in the EU data (tables of handlers) that follow a function's end (jr $ra, its delay
    slot and any padding), so that they're functions and not a switch's labels."""
    def word(sec, addr):
        off, base = EU_SECTIONS[sec]
        return struct.unpack_from(">I", eu, off + addr - base)[0]
    out = set()
    for name, rom, vram, size in EU_SECTION_TABLE:
        if not name.endswith("_data"):
            continue
        for w in struct.unpack_from(f">{size // 4}I", eu, rom):
            for sec, (off, base) in EU_SECTIONS.items():
                if base + 8 <= w < base + EU_CODE_SIZE[sec] and w % 4 == 0:
                    ends = [a for a in range(w - 8, max(base, w - 24) - 1, -4) if word(sec, a) == 0x03E00008]
                    if ends and all(word(sec, a) == 0 for a in range(ends[0] + 8, w, 4)):
                        out.add(w)
    return out


def jal_targets(eu, sec=None):
    out = set()
    for s, (off, base) in EU_SECTIONS.items():
        if sec is not None and s != sec:
            continue
        for i in range(EU_CODE_SIZE[s] // 4):
            w, = struct.unpack_from(">I", eu, off + i * 4)
            if w >> 26 == 3:
                out.add(((base + i * 4) & 0xF0000000) | ((w & 0x3FFFFFF) << 2))
    return out


# libultra functions only the EU version has, which the runtime replaces by name: section -> (vram, name, size).
EU_ONLY = {
    ".init": [(0x10025360, "osDpSetStatus", 0x10)],
}


def main(us_rom, eu_rom):
    us = bytes(unpack_rom.unpack(open(us_rom, "rb").read()))
    eu = bytes(unpack_rom.unpack(open(eu_rom, "rb").read(), unpack_rom.EU))
    funcs = us_functions(os.path.join(HERE, "conker.us.syms.toml"))
    layout = {}
    for sec in EU_SECTIONS:
        layout[sec], missing = layout_section(sec, funcs[sec], us, eu)
        kinds = collections.Counter(e[3] for e in layout[sec])
        print(f"{sec}: {len(layout[sec])} functions ({', '.join(f'{v} {k}' for k, v in kinds.items())}); "
              f"US functions not in it: {missing}")
    # Mid-function jal targets, from any section.
    targets = jal_targets(eu)
    for sec, entries in layout.items():
        starts = {e[1] for e in entries}
        for t in sorted(targets):
            inside = [e for e in entries if e[1] < t < e[1] + e[2]] if t not in starts else []
            if inside:
                c = max(inside, key=lambda e: e[1] + e[2])
                entries.append([f"func_{t:08X}_eu", t, c[1] + c[2] - t, "jal target", None])
        for t, name, size in EU_ONLY.get(sec, []):
            if t not in {e[1] for e in entries}:
                entries.append([name, t, size, "EU only", None])
        entries.sort(key=lambda e: e[1])

    with open(os.path.join(HERE, "conker.eu.syms.toml"), "w", newline="\n") as f:
        f.write("# The code of Conker's Bad Fur Day (EU) for N64Recomp: sections, functions and their sizes.\n"
                "# Generated from the US list by recomp/make_eu_syms.py: don't edit by hand. Functions keep\n"
                "# their US names; eu_func_<address> is code the EU version changed.\n\n")
        for name, rom, vram, size in EU_SECTION_TABLE:
            f.write(f'[[section]]\nname = "{name}"\nrom = 0x{rom:08X}\nvram = 0x{vram:08X}\nsize = 0x{size:X}\n\nfunctions = [')
            entries = layout.get(name, [])
            if entries:
                f.write("\n")
                for fname, vram_, size_, how, uv in entries:
                    if fname == "recomp_entrypoint":
                        f.write(f'    {{ name = "{fname}", vram = 0x80001000, rom = 0x00001000, size = 0x{size_:X} }},\n')
                    else:
                        f.write(f'    {{ name = "{fname}", vram = 0x{vram_:08X}, size = 0x{size_:X} }},\n')
            f.write("]\n\n")

    # The code rewrites, moved: each address by its function's shift, and the code addresses
    # a lui/addiu pair builds (prepare_elf.py's $k1 loop heads) or a jump goes to, to their EU place.
    def to_eu(addr):
        for sec, entries in layout.items():
            for fname, ev, size, how, uv in entries:
                if uv is not None and how in ("exact", "candidate") and uv <= addr < uv + size:
                    return sec, ev + addr - uv
        sys.exit(f"make_eu_syms: the code rewrite at 0x{addr:08X} isn't in a function the EU version has unchanged")
    rewrites = []
    for line in open(os.path.join(HERE, "code_rewrites.txt"), encoding="utf-8"):
        m = re.match(r"([0-9A-F]{8}) ([0-9A-F]{8})\s+# (\.\w+) (0x[0-9A-F]+)", line)
        if m:
            sec, ev = to_eu(int(m.group(4), 16))
            rewrites.append([sec, ev, int(m.group(2), 16)])
    for r in rewrites:
        if r[2] >> 26 in (2, 3):  # j, jal
            moved = to_eu(0x10000000 | (r[2] & 0x3FFFFFF) << 2)[1]
            r[2] = (r[2] & 0xFC000000) | (moved >> 2 & 0x3FFFFFF)
    for a, b in zip(rewrites, rewrites[1:]):
        if a[2] >> 26 == 0x0F and b[2] >> 26 == 0x09:
            lo = b[2] & 0xFFFF
            target = ((a[2] & 0xFFFF) << 16) + (lo - 0x10000 if lo & 0x8000 else lo)
            moved = to_eu(target)[1]
            a[2] = (a[2] & 0xFFFF0000) | ((moved + 0x8000) >> 16)
            b[2] = (b[2] & 0xFFFF0000) | (moved & 0xFFFF)
    with open(os.path.join(HERE, "eu_code_rewrites.txt"), "w", newline="\n") as f:
        f.write("# recomp/code_rewrites.txt moved to the EU version's code (ROM address in the unpacked EU image,\n"
                "# new word), applied by recomp/unpack_rom.py. Generated by recomp/make_eu_syms.py.\n")
        for sec, ev, word in rewrites:
            off, base = EU_SECTIONS[sec]
            f.write(f"{off + ev - base:08X} {word:08X}  # {sec} 0x{ev:08X}\n")
    print(f"wrote conker.eu.syms.toml and eu_code_rewrites.txt ({len(rewrites)} rewrites)")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
