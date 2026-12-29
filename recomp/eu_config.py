#!/usr/bin/env python3
"""
Writes the N64Recomp configuration for the EU version (recomp/build/conker.eu.toml)
from conker.toml, so the two can't drift apart: the same stubs, hooks and
instruction patches, at the EU code's addresses.

Functions keep their US names in the EU symbols file (recomp/make_eu_syms.py), so
a patch's function is found by name, and its address moved by the function's
shift (and the labels a hook's text jumps to, L_<address>, the same way). That's
only right if the function's code is the same in both versions,
which is checked (with the fields that hold addresses masked, as make_eu_syms.py
compares them). A patch in a function the EU version changed needs an entry in
recomp/eu_patches.toml: its EU address, or that the EU version goes without it.
Names the EU code doesn't have are left out of the lists (stubs and the like).

Usage: eu_config.py <US image> <EU image> <out.toml>   (images from unpack_rom.py, without rewrites)
"""
import os
import json
import re
import sys
import tomllib

from make_eu_syms import FUNC_RE, US_SECTIONS, EU_SECTIONS, masked

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)


def functions(path):
    """{name: (section, vram, size)}, the first of a name."""
    out = {}
    for chunk in open(path, encoding="utf-8").read().split("[[section]]")[1:]:
        sec = re.search(r'name = "([^"]*)"', chunk).group(1)
        for m in FUNC_RE.finditer(chunk):
            name, vram = m.group(1), int(m.group(2), 16)
            out.setdefault(name, (sec, 0x10001000 if name == "recomp_entrypoint" else vram, int(m.group(3), 16)))
    return out


def main(us_image, eu_image, out_path):
    us = open(us_image, "rb").read()
    eu = open(eu_image, "rb").read()
    us_funcs = functions(os.path.join(HERE, "conker.us.syms.toml"))
    eu_funcs = functions(os.path.join(HERE, "conker.eu.syms.toml"))
    overrides = tomllib.load(open(os.path.join(HERE, "eu_patches.toml"), "rb")).get("patch", [])
    by_key = {(o["func"], o["us_vram"]): o for o in overrides}
    used = set()

    def same_code(name):
        if name not in us_funcs or name not in eu_funcs:
            return False
        (sec, uv, size), (_, ev, _) = us_funcs[name], eu_funcs[name]
        uo = US_SECTIONS[sec][0] + uv - US_SECTIONS[sec][1]
        eo = EU_SECTIONS[sec][0] + ev - EU_SECTIONS[sec][1]
        return masked(us[uo:uo + size]) == masked(eu[eo:eo + size])

    text = open(os.path.join(ROOT, "conker.toml"), encoding="utf-8").read()
    text = text.replace('symbols_file_path = "recomp/conker.us.syms.toml"', 'symbols_file_path = "../conker.eu.syms.toml"')
    text = text.replace('rom_file_path = "recomp/build/conker.us.code.bin"', 'rom_file_path = "conker.eu.code.bin"')
    text = text.replace('output_func_path = "RecompiledFuncs"', 'output_func_path = "../../RecompiledFuncsEU"')
    problems = []
    blocks = re.split(r"(?=^\[\[patches\.)", text, flags=re.M)
    for i, block in enumerate(blocks):
        m = re.match(r'\[\[patches\.\w+\]\]\s*\nfunc = "([^"]+)"', block)
        if not m:
            continue
        name = m.group(1)

        def move(am):
            addr = int(am.group(2), 16)
            override = by_key.get((name, addr))
            if override is not None:
                used.add((name, addr))
                if "eu_vram" not in override:
                    raise LookupError("skip")
                return f"{am.group(1)}0x{override['eu_vram']:08X}"
            if not same_code(name):
                problems.append(f"{name} at 0x{addr:08X}: the EU version changed this function; "
                                "give its EU address in recomp/eu_patches.toml")
                return am.group(0)
            kseg0 = 0x70000000 if addr >= 0x80000000 else 0  # recomp_entrypoint's patches use its KSEG0 address
            return f"{am.group(1)}0x{addr - kseg0 + eu_funcs[name][1] - us_funcs[name][1] + kseg0:08X}"
        try:
            blocks[i] = re.sub(r"^((?:before_|after_)?vram = )(0x[0-9A-Fa-f]+)", move, block, flags=re.M)
            # Labels in a hook's text (goto L_<address>): moved the same way.
            if same_code(name):
                shift = eu_funcs[name][1] - us_funcs[name][1]
                blocks[i] = re.sub(r"\bL_([0-9A-F]{8})\b", lambda lm: f"L_{int(lm.group(1), 16) + shift:08X}", blocks[i])
            elif re.search(r"\bL_[0-9A-F]{8}\b", blocks[i]) and not any(fn == name for fn, _ in by_key):
                problems.append(f"{name}: a label in a hook's text, in a function the EU version changed")
            # An override's text, for code that keeps the value in another register.
            for (fn, addr), o in by_key.items():
                if fn == name and "text" in o and re.search(rf"^(?:before_|after_)?vram = 0x{addr:08X}\b", block, re.M | re.I):
                    blocks[i] = re.sub(r'^text = ".*"$', lambda _: "text = " + json.dumps(o["text"]), blocks[i], flags=re.M)
        except LookupError:
            blocks[i] = "# Not in the EU version (recomp/eu_patches.toml):\n" + \
                        "\n".join("# " + line if line else "" for line in block.rstrip("\n").split("\n")) + "\n\n"
    text = "".join(blocks)
    # Names listed (stubs and the like) that the EU code doesn't have.
    for name in re.findall(r'^\s+"([A-Za-z_]\w*)",', text, flags=re.M):
        if name not in eu_funcs:
            text = re.sub(r'^(\s+)"' + name + r'",', r'\1# not in the EU code: "' + name + '"', text, flags=re.M)
    for key in set(by_key) - used:
        problems.append(f"recomp/eu_patches.toml: {key[0]} at 0x{key[1]:08X} isn't a patch in conker.toml")
    if problems:
        sys.exit("eu_config:\n  " + "\n  ".join(problems))
    header = "# Generated by recomp/eu_config.py from conker.toml for the EU version. Don't edit.\n"
    open(out_path, "w", encoding="utf-8", newline="\n").write(header + text)


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    main(*sys.argv[1:])
