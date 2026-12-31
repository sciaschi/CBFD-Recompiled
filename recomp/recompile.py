#!/usr/bin/env python3
"""
Recompiles the game from your ROM into RecompiledFuncs/, on Windows, Linux or
macOS, with only Python's standard library, N64Recomp and RSPRecomp:

  python recomp/recompile.py [--bin DIR]

The ROM must be at conker/baserom.us.z64 (build.cmd / build.sh put it there).

1. recomp/unpack_rom.py unpacks the ROM's code (decompressing .game) into
   recomp/build/, with and without the code rewrites.
2. N64Recomp recompiles it with conker.toml, whose functions come from the
   committed recomp/conker.us.syms.toml.
3. recomp/emit_tlb_pages.py writes RecompiledFuncs/tlb_pages.c.
4. RSPRecomp recompiles the audio microcode (recomp/audio_ucode.toml).
5. RecompiledFuncs/inputs.sha256 records the inputs, which the game's build checks.

With the European ROM at conker/baserom.eu.z64 too, the EU version is recompiled the
same way into RecompiledFuncsEU/, and the game plays both: its functions come from
recomp/conker.eu.syms.toml (recomp/make_eu_syms.py), its configuration from
conker.toml (recomp/eu_config.py), and each function it defines is renamed eu_<name>
so the two versions' code can be linked into one program. recomp/eu_mod_map.py writes
where each of the US version's functions and data is in it, which mods need.

--bin is the folder with N64Recomp and RSPRecomp; by default the usual CMake build
folders of tools/N64Recomp are searched. Developers regenerate the committed
symbols from the decompilation with recomp/run.sh instead.
"""
import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "recomp"))
import emit_tlb_pages  # noqa: E402
import eu_config  # noqa: E402
import eu_mod_map  # noqa: E402
import unpack_rom  # noqa: E402

# Files that shape RecompiledFuncs/; keep in sync with RECOMP_INPUTS in host/CMakeLists.txt.
RECOMP_INPUTS = ["conker.toml", "recomp/conker.us.syms.toml", "recomp/code_rewrites.txt",
                 "recomp/n64recomp.patch", "recomp/unpack_rom.py", "recomp/emit_tlb_pages.py",
                 "recomp/audio_ucode.toml"]
# The same for RecompiledFuncsEU/ (host/CMakeLists.txt's RECOMP_EU_INPUTS).
RECOMP_EU_INPUTS = RECOMP_INPUTS + ["recomp/conker.eu.syms.toml", "recomp/eu_code_rewrites.txt",
                                    "recomp/eu_config.py", "recomp/make_eu_syms.py", "recomp/eu_patches.toml",
                                    "recomp/eu_mod_map.py", "recomp/make_eu_addresses.py"]
BIN_DIRS = ["tools/N64Recomp/build", "tools/N64Recomp/build-win", "tools/N64Recomp/build/Release",
            "tools/N64Recomp/build-win/Release"]


def find_tool(name, bin_dir):
    exe = name + (".exe" if os.name == "nt" else "")
    for d in [bin_dir] if bin_dir else BIN_DIRS:
        path = os.path.join(ROOT, d, exe)
        if os.path.isfile(path):
            return path
    sys.exit(f"recompile: {exe} not found (looked in {', '.join([bin_dir] if bin_dir else BIN_DIRS)}). "
             "Build N64Recomp first (build.cmd / build.sh do).")


def run(cmd, log=None):
    with open(log, "w") if log else open(os.devnull, "w") as out:
        result = subprocess.run(cmd, cwd=ROOT, stdout=out, stderr=subprocess.PIPE, text=True)
    if result.returncode != 0:
        sys.exit(f"recompile: {os.path.basename(cmd[0])} failed:\n" + "\n".join(result.stderr.splitlines()[-5:]))
    return result.stderr


def write_inputs(out, names):
    # Hashes of the inputs, which host/CMakeLists.txt checks so a build can't use stale
    # output (line endings stripped, so a CRLF checkout on Windows matches).
    with open(os.path.join(out, "inputs.sha256"), "w", newline="\n") as f:
        for name in names:
            data = open(os.path.join(ROOT, name), "rb").read().replace(b"\r", b"")
            f.write(f"{hashlib.sha256(data).hexdigest()} {name}\n")


FUNC_DEF = re.compile(r"^RECOMP_FUNC void (\w+)\(", re.M)


def rename_functions(out, prefix):
    """Renames every function the folder's code defines (prefix + name), wherever it's named."""
    sources = [os.path.join(out, n) for n in os.listdir(out) if n.endswith((".c", ".h", ".inl", ".cpp"))]
    names = set()
    for path in sources:
        if os.path.basename(path).startswith("funcs_"):
            names.update(FUNC_DEF.findall(open(path, encoding="utf-8").read()))
    word = re.compile(r"\b[A-Za-z_]\w*\b")
    for path in sources:
        text = open(path, encoding="utf-8").read()
        text = word.sub(lambda m: prefix + m.group(0) if m.group(0) in names else m.group(0), text)
        open(path, "w", encoding="utf-8", newline="\n").write(text)
    return len(names)


def recompile_eu(n64recomp, build):
    rom = open(os.path.join(ROOT, "conker", "baserom.eu.z64"), "rb").read()
    original = unpack_rom.unpack(rom, unpack_rom.EU)
    open(os.path.join(build, "conker.eu.original.bin"), "wb").write(original)
    code = bytearray(original)
    unpack_rom.apply_rewrites(code, os.path.join(ROOT, "recomp", "eu_code_rewrites.txt"))
    open(os.path.join(build, "conker.eu.code.bin"), "wb").write(code)
    eu_config.main(os.path.join(build, "conker.us.original.bin"), os.path.join(build, "conker.eu.original.bin"),
                   os.path.join(build, "conker.eu.toml"))
    out = os.path.join(ROOT, "RecompiledFuncsEU")
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    run([n64recomp, os.path.join("recomp", "build", "conker.eu.toml")], os.path.join(build, "n64recomp.eu.out"))
    # N64Recomp makes a static_ function of a jal target the symbols file doesn't have: the US code has none,
    # so here it's a jump the EU symbols or code rewrites got wrong (or a libultra function to name, EU_ONLY).
    unknown = sorted(set(re.findall(r"\bstatic_\d+_[0-9A-F]{8}\b", open(os.path.join(out, "funcs.h")).read())))
    if unknown:
        sys.exit("The EU code calls addresses that aren't in conker.eu.syms.toml: " + ", ".join(unknown))
    renamed = rename_functions(out, "eu_")
    emit_tlb_pages.main(os.path.join(ROOT, "recomp", "conker.eu.syms.toml"),
                        os.path.join(build, "conker.eu.original.bin"),
                        os.path.join(ROOT, "recomp", "eu_code_rewrites.txt"), os.path.join(out, "tlb_pages.c"),
                        "conker_eu")
    eu_mod_map.main(open(os.path.join(build, "conker.us.original.bin"), "rb").read(), original,
                    os.path.join(out, "mod_map.inl"))
    write_inputs(out, RECOMP_EU_INPUTS)
    print(f"Recompiled the EU version: {len(os.listdir(out))} files in RecompiledFuncsEU/ ({renamed} functions)")


def main():
    parser = argparse.ArgumentParser(description="Recompiles the game from your ROM into RecompiledFuncs/.")
    parser.add_argument("--bin", help="folder with N64Recomp and RSPRecomp")
    args = parser.parse_args()
    n64recomp = find_tool("N64Recomp", args.bin)
    rsprecomp = find_tool("RSPRecomp", args.bin)

    build = os.path.join(ROOT, "recomp", "build")
    os.makedirs(build, exist_ok=True)
    rom = open(os.path.join(ROOT, "conker", "baserom.us.z64"), "rb").read()
    original = unpack_rom.unpack(rom)
    open(os.path.join(build, "conker.us.original.bin"), "wb").write(original)
    code = bytearray(original)
    unpack_rom.apply_rewrites(code, os.path.join(ROOT, "recomp", "code_rewrites.txt"))
    open(os.path.join(build, "conker.us.code.bin"), "wb").write(code)

    out = os.path.join(ROOT, "RecompiledFuncs")
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    run([n64recomp, "conker.toml"], os.path.join(build, "n64recomp.out"))
    emit_tlb_pages.main(os.path.join(ROOT, "recomp", "conker.us.syms.toml"),
                        os.path.join(build, "conker.us.original.bin"),
                        os.path.join(ROOT, "recomp", "code_rewrites.txt"), os.path.join(out, "tlb_pages.c"))
    os.makedirs(os.path.join(out, "rsp"), exist_ok=True)
    run([rsprecomp, "recomp/audio_ucode.toml"])

    write_inputs(out, RECOMP_INPUTS)
    print(f"Recompiled: {len(os.listdir(out))} files in RecompiledFuncs/")

    if os.path.isfile(os.path.join(ROOT, "conker", "baserom.eu.z64")):
        recompile_eu(n64recomp, build)
    else:
        shutil.rmtree(os.path.join(ROOT, "RecompiledFuncsEU"), ignore_errors=True)


if __name__ == "__main__":
    main()
