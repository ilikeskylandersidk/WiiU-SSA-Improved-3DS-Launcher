"""Measure an .rpx's code to size up the recompiler work.

Usage:
    py -P -E tools/rpx_stats.py <file.rpx>

Reports code size, how many named functions the symbol table has, and how
often the Wii U's special "paired-single" maths instructions are used.
"""
import os
import struct
import sys
from collections import Counter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rpx_imports import load, SHT_SYMTAB  # noqa: E402

SHF_EXECINSTR = 0x4
STT_FUNC = 2


def main():
    path = sys.argv[1]
    _, _, _, sections, data, cstr = load(path)

    code = [(s, data(s)) for s in sections
            if s["flags"] & SHF_EXECINSTR and s["type"] == 1]
    total = sum(len(d) for _, d in code)
    print(f"Code sections: {', '.join(s['nm'] for s, _ in code)}")
    print(f"Code size: {total:,} bytes = about {total // 4:,} instructions")

    ps_ops = Counter()
    for _, d in code:
        for k in range(0, len(d) - 3, 4):
            w = struct.unpack_from(">I", d, k)[0]
            op = w >> 26
            if op == 4:
                ps_ops["ps_* maths (opcode 4)"] += 1
            elif op in (56, 57, 60, 61):
                ps_ops[{56: "psq_l", 57: "psq_lu", 60: "psq_st", 61: "psq_stu"}[op]] += 1
    print("\nPaired-single (Wii U-only) instructions:")
    for k, v in sorted(ps_ops.items()):
        print(f"  {k:<24}{v:>8,}")
    if not ps_ops:
        print("  none")

    code_idx = {i for i, s in enumerate(sections) if s in [c[0] for c in code]}
    funcs, named = 0, []
    for s in sections:
        if s["type"] != SHT_SYMTAB:
            continue
        tab, strtab = data(s), data(sections[s["link"]])
        for k in range(0, len(tab), 16):
            st_name, value, size, info, _o, shndx = struct.unpack_from(">IIIBBH", tab, k)
            if shndx in code_idx and (info & 0xF) == STT_FUNC:
                funcs += 1
                if st_name:
                    named.append(cstr(strtab, st_name))
    print(f"\nFunction symbols inside the game's own code: {funcs:,}")
    if named:
        print("A few examples:", ", ".join(named[:8]))


if __name__ == "__main__":
    main()
