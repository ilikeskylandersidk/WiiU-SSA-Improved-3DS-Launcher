"""Turns a Cemu graphics pack's patches.txt into the list the translator reads.

    patches.py patches.txt output.txt

Only the instructions the SSA Translation Mod uses are assembled. Output lines:
    cave ADDRESS SIZE    memory to add for the new code
    word ADDRESS VALUE   an instruction or data word to write
    body ADDRESS SIZE    a function inside the cave
"""
import re
import sys

# Free guest memory between the runtime's system heap and the game's code.
CAVE = 0x01800000
# Parts of the mod's cave that are tables, not code.
DATA = [(0x058, 0x060), (0xD70, 0xE2C)]
# The port's own change. The game reads the saved language here and shows its
# screen of flags when there is none; the mod makes that "always none". Instead
# the runtime is asked (mod.cpp, sub_01800E80), which answers from the
# launcher's Language setting.
ASK = 0xE80
OWN = {0x020036FC: f"bla {CAVE + ASK:#x}", ASK: "blr"}


def number(text, symbols):
    text = text.strip()
    if text in symbols:
        return symbols[text]
    half = re.fullmatch(r"(\w+)@(ha|l)", text)
    if half:
        value = symbols[half[1]]
        return ((value + 0x8000) >> 16) & 0xFFFF if half[2] == "ha" else value & 0xFFFF
    return int(text, 0)


def assemble(text, address, symbols):
    op, _, rest = text.partition(" ")
    args = [a.strip() for a in rest.split(",") if a.strip()]
    reg = lambda a: int(a[1:])
    value = lambda a: number(a, symbols)
    d_form = lambda code, rt, ra, imm: (code << 26) | (rt << 21) | (ra << 16) | (imm & 0xFFFF)

    if op == ".int":
        return value(args[0]) & 0xFFFFFFFF
    if op in ("li", "lis"):
        return d_form(14 if op == "li" else 15, reg(args[0]), 0, value(args[1]))
    if op == "addi":
        return d_form(14, reg(args[0]), reg(args[1]), value(args[2]))
    if op == "cmpwi":
        return d_form(11, 0, reg(args[0]), value(args[1]))
    if op == "cmpw":
        return (31 << 26) | (reg(args[0]) << 16) | (reg(args[1]) << 11)
    if op in ("lwz", "stw", "lfs", "stfs"):
        offset, base = re.fullmatch(r"(.+)\((r\d+)\)", args[1]).groups()
        code = {"lwz": 32, "stw": 36, "lfs": 48, "stfs": 52}[op]
        return d_form(code, int(args[0][1:]), reg(base), value(offset))
    if op == "fadds":
        return ((59 << 26) | (reg(args[0]) << 21) | (reg(args[1]) << 16)
                | (reg(args[2]) << 11) | (21 << 1))
    if op == "mtctr":
        return 0x7C0903A6 | (reg(args[0]) << 21)
    if op == "bctr":
        return 0x4E800420
    if op == "blr":
        return 0x4E800020
    if op == "nop":
        return 0x60000000
    if op in ("beq", "bne", "bge"):
        bo, bi = {"beq": (12, 2), "bne": (4, 2), "bge": (4, 0)}[op]
        return (16 << 26) | (bo << 21) | (bi << 16) | ((value(args[0]) - address) & 0xFFFC)
    if op in ("b", "ba", "bla"):
        absolute = op != "b"
        target = value(args[0]) - (0 if absolute else address)
        if not -0x2000000 <= target < 0x2000000:
            raise ValueError(f"branch out of reach: {text}")
        return (18 << 26) | (target & 0x03FFFFFC) | (2 if absolute else 0) | (op == "bla")
    raise ValueError(f"unknown instruction: {text}")


def convert(source):
    cave_size, symbols, lines = 0, {}, []
    for raw in source.splitlines():
        line = raw.split("#", 1)[0].strip()
        if not line or line.startswith("[") or line.startswith("moduleMatches"):
            continue
        left, _, right = (part.strip() for part in line.partition("="))
        if left == "CodeCaveSize":
            cave_size = int(right, 0)
        elif left.startswith("_"):
            symbols[left] = int(right, 0)
        else:
            lines.append((int(left, 0), right))
    lines = [(at, text) for at, text in lines if at not in OWN] + list(OWN.items())
    cave_size = max(cave_size, ASK + 0x10)

    # Symbols below the cave's size are places in the cave; the rest are game code.
    local = {name for name, value in symbols.items() if value < cave_size}
    for name in local:
        symbols[name] += CAVE

    words = {}
    entries = set()
    for offset, text in lines:
        address = CAVE + offset if offset < cave_size else offset
        word = assemble(text, address, symbols)
        words[address] = word
        # A function starts wherever the game jumps into the cave, wherever the
        # cave calls inside itself, and wherever it jumps to a named place.
        if word >> 26 == 18:
            target = word & 0x03FFFFFC
            target -= 0x04000000 if target & 0x02000000 else 0
            target += 0 if word & 2 else address
            in_cave = CAVE <= target < CAVE + cave_size
            if in_cave and (address < CAVE or address >= CAVE + cave_size
                            or word & 1 or text.split()[-1] in local):
                entries.add(target)

    data = [(CAVE + a, CAVE + b) for a, b in DATA]
    stops = sorted(entries | {a for a, _ in data} | {CAVE + cave_size})
    out = [f"cave {CAVE:08X} {cave_size:X}"]
    out += [f"word {a:08X} {w:08X}" for a, w in sorted(words.items())]
    for start in sorted(entries):
        end = next(s for s in stops if s > start)
        out.append(f"body {start:08X} {end - start:X}")
    return "\n".join(out) + "\n"


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    with open(sys.argv[1], encoding="utf-8") as f:
        result = convert(f.read())
    # Leave an unchanged file alone, so the build does not redo work.
    try:
        with open(sys.argv[2], encoding="utf-8") as f:
            if f.read() == result:
                raise SystemExit(0)
    except FileNotFoundError:
        pass
    with open(sys.argv[2], "w", encoding="utf-8") as f:
        f.write(result)
