"""List the Wii U system libraries (.rpl) that an .rpx/.rpl imports.

Usage:
    py -P -E tools/rpx_imports.py <file.rpx> [--functions]

An .rpx is a big-endian 32-bit PowerPC ELF file. Each imported library gets
its own section named ".fimport_<lib>" (functions) or ".dimport_<lib>" (data).
Sections may be zlib-compressed (flag 0x08000000), with a 4-byte size prefix.
"""
import struct
import sys
import zlib
from collections import defaultdict

SHF_RPL_ZLIB = 0x08000000
SHT_SYMTAB = 2
SHT_RPL_IMPORTS = 0x80000002


def load(path):
    with open(path, "rb") as f:
        elf = f.read()
    if elf[:4] != b"\x7fELF" or elf[4] != 1 or elf[5] != 2:
        raise ValueError("not a 32-bit big-endian ELF (.rpx/.rpl)")
    e_type, e_machine = struct.unpack_from(">HH", elf, 16)
    shoff = struct.unpack_from(">I", elf, 32)[0]
    shentsize, shnum, shstrndx = struct.unpack_from(">HHH", elf, 46)
    sections = []
    for i in range(shnum):
        (name, typ, flags, addr, off, size, link, info, align, entsize) = \
            struct.unpack_from(">10I", elf, shoff + i * shentsize)
        sections.append(dict(name=name, type=typ, flags=flags, addr=addr, off=off,
                             size=size, link=link, entsize=entsize))

    def data(s):
        if s["type"] == 8 or s["off"] == 0:  # NOBITS
            return b""
        raw = elf[s["off"]:s["off"] + s["size"]]
        if s["flags"] & SHF_RPL_ZLIB:
            return zlib.decompress(raw[4:])
        return raw

    shstr = data(sections[shstrndx])

    def cstr(blob, off):
        return blob[off:blob.index(b"\0", off)].decode("ascii", "replace")

    for s in sections:
        s["nm"] = cstr(shstr, s["name"])
    return elf, e_type, e_machine, sections, data, cstr


def main():
    path = sys.argv[1]
    show_funcs = "--functions" in sys.argv
    _, e_type, e_machine, sections, data, cstr = load(path)
    print(f"File: {path}")
    print(f"ELF type {e_type:#x}, machine {e_machine} (20 = PowerPC), {len(sections)} sections")

    # Map import section index -> (kind, library)
    imports = {}
    for i, s in enumerate(sections):
        if s["type"] == SHT_RPL_IMPORTS:
            kind = "func" if s["nm"].startswith(".fimport_") else "data"
            lib = s["nm"].split("import_", 1)[1]
            if lib.endswith(".rpl"):  # some names already carry the extension
                lib = lib[:-4]
            imports[i] = (kind, lib)

    # Collect imported symbol names from the symbol table
    syms = defaultdict(lambda: {"func": [], "data": []})
    for s in sections:
        if s["type"] != SHT_SYMTAB:
            continue
        tab, strtab = data(s), data(sections[s["link"]])
        for k in range(0, len(tab), 16):
            st_name, _value, _size, _info, _other, shndx = struct.unpack_from(">IIIBBH", tab, k)
            if shndx in imports and st_name:
                kind, lib = imports[shndx]
                name = cstr(strtab, st_name)
                if name.startswith((".fimport_", ".dimport_")):
                    continue  # the section's own marker symbol, not an import
                syms[lib][kind].append(name)

    libs = sorted({lib for _, lib in imports.values()})
    print(f"\nImports {len(libs)} system libraries:\n")
    print(f"  {'library':<16}{'functions':>10}{'data':>7}")
    for lib in libs:
        f, d = syms[lib]["func"], syms[lib]["data"]
        print(f"  {lib + '.rpl':<16}{len(f):>10}{len(d):>7}")
    total = sum(len(v["func"]) + len(v["data"]) for v in syms.values())
    print(f"\n  Total imported symbols: {total}")

    if show_funcs:
        for lib in libs:
            print(f"\n[{lib}.rpl]")
            for n in sorted(set(syms[lib]["func"])):
                print(f"  {n}")
            for n in sorted(set(syms[lib]["data"])):
                print(f"  {n}  (data)")


if __name__ == "__main__":
    main()
