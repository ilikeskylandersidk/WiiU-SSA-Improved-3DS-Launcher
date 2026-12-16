"""Draws PlayStation buttons in place of the mod's A, B, X, Y and window buttons.

    buttons.py             swap the pictures in mods\\ssa-translation
    buttons.py --restore   put the backed-up files back

The game draws its button prompts as letters of its text font: every archive
that carries the font is rewritten, and the file it replaces is moved to
mods\\ssa-translation\\buttons_backup. The icons are Laytonator2's (CC BY 4.0,
playstation_buttons\\README.md), or the game's own ones if you took them from
your PS3 disc (PolishRussianVoices\\ps3_buttons, git-ignored). LT, RT, the sticks and the D-pad stay as they are. The level and menu files
with their own font picture show Wii Remote buttons (A, B, Z, C, minus) under the
same letters; those are swapped the same way. The title screen's button and the
round X button icons are pictures of their own, swapped too; the controls
diagrams are not.
"""
import argparse
import hashlib
import os
import shutil
import struct
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from iga import Archive  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
TARGET = ROOT / "mods" / "ssa-translation"
BACKUP = TARGET / "buttons_backup"
DISC_ICONS = ROOT / "PolishRussianVoices" / "ps3_buttons"
DRAWN_ICONS = Path(__file__).resolve().parent / "playstation_buttons"

# Font character -> button picture. The mod's pictures follow Xbox positions, not
# Wii U names, and the port reads the pad by name (runtime/host/input.cpp: Cross
# is the Wii U's A, Circle B, Square X, Triangle Y). So the mod's "B" at ">",
# which stands for the Wii U's A, becomes Cross.
BUTTONS = {
    "ps3_round": "<[〉⌯⍃⌾",          # the mod's A: Wii U B
    "ps3_cross": ">]⌭⌮⍁⍂",          # the mod's B: Wii U A
    "ps3_triangle": "{〈⌽",          # the mod's X: Wii U Y
    "ps3_square": "}⌨⌰⌼⍄",          # the mod's Y: Wii U X
    "ps3_select": "*",
}
ICONS = (DISC_ICONS if all((DISC_ICONS / f"{name}.png").is_file() for name in BUTTONS)
         else DRAWN_ICONS)


# Pictures outside the font, by the end of their name -> PS3 picture.
PICTURES = {
    "sprites/opening/wiiu/abutton.png": "ps3_cross",        # title screen, Wii U A
    "sprites/opening/abutton_classic.png": "ps3_cross",
    "buttonicons/textures/wiiu/wiiu_x.png": "ps3_square",   # round icons, Wii U X
    "buttonicons/textures/wiiu/classic_c.png": "ps3_square",
    "buttonicons/wiiu/textures/wiiu_c.png": "ps3_square",
    "buttonicons/wiiu/textures/classic_c.png": "ps3_square",
    "buttonicons/wiiu/textures/wii_c.png": "ps3_square",    # the mod draws a Y here too
}


class Font:
    """One IGZ file: where its button font and its pictures are."""

    def __init__(self, data):
        self.data = data
        self.sections = []
        at = 0x14
        while self.u(at + 4):
            self.sections.append(self.u(at + 4))
            at += 16
        fixups = {}
        at = self.sections[0]
        while True:
            tag = data[at:at + 4][::-1]
            count, size, start = struct.unpack_from(">III", data, at + 4)
            if size < 16 or not tag.isalnum():
                break
            fixups[tag] = (count, data[at + start:at + size])
            at += size
        types = [name for name in fixups[b"TMET"][1].split(b"\0") if name]
        self.handles = fixups.get(b"TMHN", (0, b""))[1]  # text packs have none

        # Object offsets: variable-length steps, three bits to a nibble.
        count, packed = fixups[b"RVTB"]
        self.objects = {}
        position, nibble = 0, 0
        for _ in range(count):
            value = shift = 0
            while True:
                part = (packed[nibble >> 1] >> (4 * (nibble & 1))) & 15
                nibble += 1
                value |= (part & 7) << shift
                shift += 3
                if not part & 8:
                    break
            position += value * 4 + 4
            address = self.address(position)
            kind = self.u(address)
            if kind < len(types):
                self.objects.setdefault(types[kind], []).append(address)

    def u(self, at):
        return struct.unpack_from(">I", self.data, at)[0]

    def address(self, pointer):
        return self.sections[(pointer >> 27) + 1] + (pointer & 0x7FFFFFF)

    def pictures(self):
        """(name, start, size, width, height, mip levels) of each picture."""
        for image in self.objects.get(b"igImage2", []):
            at = self.address(self.u(image + 8))
            name = self.data[at:self.data.find(b"\0", at)].decode("latin1").lower()
            width, height = struct.unpack_from(">HH", self.data, image + 0x30)
            levels = struct.unpack_from(">H", self.data, image + 0x36)[0]
            size, pointer = struct.unpack_from(">II", self.handles, 8 * self.u(image + 0x48))
            yield name, self.address(pointer), size & 0xFFFFFF, width, height, levels

    def atlases(self):
        """(start, size, width, height, {character: rectangle}) of each picture."""
        found = []
        for font in self.objects.get(b"igBitmapFont", []):
            attribute = self.address(self.u(font + 68))
            image = self.address(self.u(self.address(self.u(attribute + 16)) + 48))
            width, height = struct.unpack_from(">HH", self.data, image + 0x30)
            size, pointer = struct.unpack_from(">II", self.handles, 8 * self.u(image + 0x48))
            size &= 0x7FFFFFF
            glyphs = self.address(self.u(font + 76))
            array = self.address(self.u(glyphs + 0x14))
            rectangles = {}
            for n in range(self.u(glyphs + 8)):
                glyph = self.address(self.u(array + 4 * n))
                character = chr(struct.unpack_from(">H", self.data, glyph + 8)[0])
                u0, v0, u1, v1 = struct.unpack_from(">4f", self.data, glyph + 32)
                if u1 > u0 and v1 > v0:
                    rectangles[character] = (round(u0 * width), round(v0 * height),
                                             round((u1 - u0) * width), round((v1 - v0) * height))
            if "<" in rectangles:
                if size != width * height:
                    raise SystemExit("the font picture is not the expected DXT5 one")
                found.append((self.address(pointer), size, width, height, rectangles))
        return found


def element(x, y, block):
    """A block's place inside its 8x8 tile, for 8 or 16 bytes per block."""
    x0, y0 = x & 1, y & 1
    low = x0 | (y0 << 1) if block == 8 else y0 | (x0 << 1)
    return (low | ((x >> 1 & 1) << 2) | ((x >> 2 & 1) << 3)
            | ((y >> 1 & 1) << 4) | ((y >> 2 & 1) << 5))


def block_offset(x, y, pitch, block=16):
    """Where the Wii U keeps 4x4 block (x, y): 2D tiled."""
    pipe = ((x >> 3) ^ (y >> 3)) & 1
    bank = (((x >> 3) ^ (y >> 5)) & 1) | ((((x >> 4) ^ (y >> 4)) & 1) << 1)
    macro = (x // 32 + (pitch // 32) * (y // 16)) * (16 * 32 * block)
    total = element(x, y, block) * block + (macro >> 3)
    return (total & 255) | (pipe << 8) | (bank << 9) | ((total & ~255) << 3)


def small_offset(x, y, pitch, block=16):
    """The same for the smaller mip levels, which are only 1D tiled."""
    return ((y // 8) * (pitch // 8) + x // 8) * 64 * block + element(x, y, block) * block


def colour(value):
    return ((value >> 11) * 255 // 31, ((value >> 5) & 63) * 255 // 63, (value & 31) * 255 // 31)


def colours(c0, c1):
    x, y = colour(c0), colour(c1)
    return [x, y, tuple((2 * i + j) // 3 for i, j in zip(x, y)),
            tuple((i + 2 * j) // 3 for i, j in zip(x, y))]


def alphas(a0, a1):
    if a0 > a1:
        return [a0, a1] + [((7 - i) * a0 + i * a1) // 7 for i in range(1, 7)]
    return [a0, a1] + [((5 - i) * a0 + i * a1) // 5 for i in range(1, 5)] + [0, 255]


def decode(block):
    """16 RGBA pixels of a DXT5 block."""
    alpha = alphas(block[0], block[1])
    alpha_bits = int.from_bytes(block[2:8], "little")
    c0, c1, bits = struct.unpack_from("<HHI", block, 8)
    palette = colours(c0, c1)
    return [palette[(bits >> 2 * n) & 3] + (alpha[(alpha_bits >> 3 * n) & 7],) for n in range(16)]


def distance(a, b):
    return (a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2 + (a[2] - b[2]) ** 2


def encode(pixels):
    """A DXT5 block for 16 RGBA pixels."""
    a0, a1 = max(p[3] for p in pixels), min(p[3] for p in pixels)
    alpha = alphas(a0, a1)
    alpha_bits = 0
    for n, p in enumerate(pixels):
        alpha_bits |= min(range(8), key=lambda i: abs(alpha[i] - p[3])) << 3 * n
    seen = [p[:3] for p in pixels if p[3]] or [(0, 0, 0)]
    # The end colours are the two furthest apart.
    far = max(((a, b) for a in seen for b in seen), key=lambda pair: distance(*pair))
    ends = [(round(c[0] * 31 / 255) << 11) | (round(c[1] * 63 / 255) << 5)
            | round(c[2] * 31 / 255) for c in far]
    palette = colours(*ends)
    bits = 0
    for n, p in enumerate(pixels):
        bits |= min(range(4), key=lambda i: distance(palette[i], p)) << 2 * n
    return bytes((a0, a1)) + alpha_bits.to_bytes(6, "little") + struct.pack("<HHI", *ends, bits)


def decode1(block):
    """16 RGBA pixels of a DXT1 block."""
    c0, c1, bits = struct.unpack_from("<HHI", block, 0)
    x, y = colour(c0), colour(c1)
    if c0 > c1:
        palette = [c + (255,) for c in colours(c0, c1)]
    else:
        palette = [x + (255,), y + (255,),
                   tuple((i + j) // 2 for i, j in zip(x, y)) + (255,), (0, 0, 0, 0)]
    return [palette[(bits >> 2 * n) & 3] for n in range(16)]


def encode1(pixels):
    """A DXT1 block for 16 RGBA pixels; alpha is on or off only."""
    seen = [p[:3] for p in pixels if p[3] >= 128] or [(0, 0, 0)]
    far = max(((a, b) for a in seen for b in seen), key=lambda pair: distance(*pair))
    c0, c1 = ((round(c[0] * 31 / 255) << 11) | (round(c[1] * 63 / 255) << 5)
              | round(c[2] * 31 / 255) for c in far)
    holes = any(p[3] < 128 for p in pixels)
    if (c0 > c1) == holes:  # the order of the two says which kind of block it is
        c0, c1 = c1, c0
    palette = decode1(struct.pack("<HHI", c0, c1, 0xE4))[:4]
    usable = range(4 if c0 > c1 else 3)
    bits = 0
    for n, p in enumerate(pixels):
        index = 3 if p[3] < 128 else min(usable, key=lambda i: distance(palette[i], p))
        bits |= index << 2 * n
    return struct.pack("<HHI", c0, c1, bits)


class Atlas:
    """A tiled picture, read and written a pixel rectangle at a time."""

    def __init__(self, data, width, start=0, block=16, tiling=block_offset):
        self.data = data  # bytearray
        self.pitch = width // 4
        self.start, self.block, self.tiling = start, block, tiling
        self.decode, self.encode = (decode, encode) if block == 16 else (decode1, encode1)

    def blocks(self, x, y, w, h):
        for by in range(y // 4, (y + h + 3) // 4):
            for bx in range(x // 4, (x + w + 3) // 4):
                yield bx, by, self.start + self.tiling(bx, by, self.pitch, self.block)

    def read(self, x, y, w, h):
        out = [[None] * w for _ in range(h)]
        for bx, by, at in self.blocks(x, y, w, h):
            for n, pixel in enumerate(self.decode(self.data[at:at + self.block])):
                px, py = bx * 4 + n % 4 - x, by * 4 + n // 4 - y
                if 0 <= px < w and 0 <= py < h:
                    out[py][px] = pixel
        return out

    def write(self, x, y, rows):
        """Replaces the rectangle at (x, y); pixels around it are kept."""
        h, w = len(rows), len(rows[0])
        for bx, by, at in self.blocks(x, y, w, h):
            pixels = self.decode(self.data[at:at + self.block])
            changed = False
            for n in range(16):
                px, py = bx * 4 + n % 4 - x, by * 4 + n // 4 - y
                if 0 <= px < w and 0 <= py < h and pixels[n] != rows[py][px]:
                    pixels[n] = rows[py][px]
                    changed = True
            if changed:
                self.data[at:at + self.block] = self.encode(pixels)


def read_png(path):
    """Rows of RGBA pixels of an 8-bit, non-interlaced RGBA PNG."""
    data = path.read_bytes()
    width, height, depth, kind = struct.unpack_from(">IIBB", data, 16)
    packed = b""
    at = 8
    while at < len(data):
        length = struct.unpack_from(">I", data, at)[0]
        if data[at + 4:at + 8] == b"IDAT":
            packed += data[at + 8:at + 8 + length]
        at += length + 12
    if depth != 8 or kind != 6 or data[28]:
        raise SystemExit(f"{path}: not an 8-bit RGBA picture")
    raw = zlib.decompress(packed)
    stride = width * 4
    rows = []
    above = bytearray(stride)
    for y in range(height):
        start = y * (stride + 1)
        method, line = raw[start], bytearray(raw[start + 1:start + 1 + stride])
        for i in range(stride):
            left = line[i - 4] if i >= 4 else 0
            up = above[i]
            corner = above[i - 4] if i >= 4 else 0
            if method == 1:
                guess = left
            elif method == 2:
                guess = up
            elif method == 3:
                guess = (left + up) // 2
            elif method == 4:  # the nearest of the three to left + up - corner
                guess = min((left, up, corner), key=lambda v: abs(left + up - corner - v))
            else:
                guess = 0
            line[i] = (line[i] + guess) & 255
        rows.append([tuple(line[x:x + 4]) for x in range(0, stride, 4)])
        above = line
    return rows


def bounds(rows):
    """The rectangle holding everything that can be seen."""
    xs = [x for row in rows for x, p in enumerate(row) if p[3] > 24]
    ys = [y for y, row in enumerate(rows) if any(p[3] > 24 for p in row)]
    return min(xs), min(ys), max(xs) + 1, max(ys) + 1


def weights(source, target):
    """Catmull-Rom taps to stretch `source` samples to `target`."""
    taps = []
    for n in range(target):
        at = (n + 0.5) * source / target - 0.5
        first = int(at // 1) - 1
        row = []
        for i in range(first, first + 4):
            d = abs(at - i)
            w = (1.5 * d - 2.5) * d * d + 1 if d < 1 else ((-0.5 * d + 2.5) * d - 4) * d + 2
            row.append((min(max(i, 0), source - 1), w))
        taps.append(row)
    return taps


def scale(rows, width, height):
    # Colour is weighted by alpha, so that unseen pixels do not bleed in.
    source = [[(p[0] * p[3] / 255, p[1] * p[3] / 255, p[2] * p[3] / 255, p[3]) for p in row]
              for row in rows]
    across = weights(len(rows[0]), width)
    wide = [[tuple(sum(row[i][k] * w for i, w in taps) for k in range(4)) for taps in across]
            for row in source]
    out = []
    for taps in weights(len(rows), height):
        line = []
        for x in range(width):
            r, g, b, a = (sum(wide[i][x][k] * w for i, w in taps) for k in range(4))
            a = min(max(a, 0.0), 255.0)
            if a < 0.5:
                line.append((0, 0, 0, 0))
                continue
            line.append(tuple(min(max(round(v * 255 / a), 0), 255) for v in (r, g, b))
                        + (round(a),))
        out.append(line)
    return out


def fit(icon, slot):
    """`icon` drawn where the picture in `slot` is: same centre, inside its size."""
    height, width = len(slot), len(slot[0])
    left, top, right, bottom = bounds(slot)
    x0, y0, x1, y1 = bounds(icon)
    cropped = [row[x0:x1] for row in icon[y0:y1]]
    ratio = min((right - left) / (x1 - x0), (bottom - top) / (y1 - y0))
    w, h = round((x1 - x0) * ratio), round((y1 - y0) * ratio)
    out = [[(0, 0, 0, 0)] * width for _ in range(height)]
    ox, oy = (left + right - w) // 2, (top + bottom - h) // 2
    for y, row in enumerate(scale(cropped, w, h)):
        out[oy + y][ox:ox + w] = row
    return out


class Painter:
    def __init__(self, icons=ICONS):
        self.icons = {name: read_png(icons / f"{name}.png") for name in BUTTONS}
        self.done = {}  # picture before -> picture after: the copies are alike

    def paint(self, picture, width, rectangles):
        key = (hashlib.sha256(picture).digest(), tuple(sorted(rectangles.items())))
        if key not in self.done:
            atlas = Atlas(bytearray(picture), width)
            slots = {}
            for name, characters in BUTTONS.items():
                for character in characters:
                    if character in rectangles:
                        if slots.setdefault(rectangles[character], name) != name:
                            raise SystemExit(f"two buttons share the picture of {character!r}")
            for (x, y, w, h), name in slots.items():
                # The title screen's rectangles are wider than its pictures and
                # run into the next ones: stop where the next letter starts.
                w = min([w] + [other[0] - x for other in rectangles.values()
                               if other[1] == y and other[0] > x])
                atlas.write(x, y, fit(self.icons[name], atlas.read(x, y, w, h)))
            self.done[key] = bytes(atlas.data)
        return self.done[key]

    def picture(self, data, width, height, levels, name):
        """A whole button picture, every mip level of it, replaced."""
        key = (hashlib.sha256(data).digest(), name)
        if key in self.done:
            return self.done[key]
        sizes = [(max(width >> n, 1), max(height >> n, 1)) for n in range(levels)]
        for block in (16, 8):
            # A level takes whole tiles: 32 blocks wide for the first, 8 after it.
            lengths, pitches = [], []
            for n, (w, h) in enumerate(sizes):
                across, up = ((32, 16) if n == 0 else (8, 8))
                pitch = ((w + 3) // 4 + across - 1) // across * across
                rows = ((h + 3) // 4 + up - 1) // up * up
                pitches.append(pitch)
                lengths.append(pitch * rows * block)
            if sum(lengths) == len(data):
                break
        else:
            raise SystemExit("a button picture is not laid out as expected")
        out = bytearray(data)
        start, painted = 0, None
        for n, (w, h) in enumerate(sizes):
            atlas = Atlas(out, pitches[n] * 4, start, block,
                          block_offset if n == 0 else small_offset)
            # The game keeps these pictures upside down.
            if painted is None:
                painted = fit(self.icons[name], atlas.read(0, 0, w, h)[::-1])
            else:
                painted = scale(painted, w, h)
            atlas.write(0, 0, painted[::-1])
            start += lengths[n]
        self.done[key] = bytes(out)
        return self.done[key]

    def changes(self, archive):
        """The entries of an archive holding buttons, repainted, for Archive.write."""
        changed = {}
        for i in range(len(archive.names)):
            data = archive.read(i)
            if data[:4] != b"IGZ\x01":
                continue
            lower = data.lower()
            font = b"igBitmapFont\0" in data
            if not font and not any(end.encode() in lower for end in PICTURES):
                continue
            igz = Font(data)
            out = bytearray(data)
            if font:
                for start, size, width, _, rectangles in igz.atlases():
                    out[start:start + size] = self.paint(data[start:start + size], width, rectangles)
            for picture, start, size, width, height, levels in igz.pictures():
                for end, name in PICTURES.items():
                    if picture.endswith(end):
                        out[start:start + size] = self.picture(
                            data[start:start + size], width, height, levels, name)
            if out != data:
                changed[i] = bytes(out)
        return changed


def apply(content, backup=None, say=print):
    """Repaints every button under `content`; replaced files are moved to `backup`."""
    if not all((ICONS / f"{name}.png").is_file() for name in BUTTONS):
        say(f"no PlayStation icons in {ICONS}: the button pictures stay as they were")
        return []
    painter = Painter()
    done = []
    files = sorted(p for p in content.rglob("*") if p.suffix.lower() in (".arc", ".bld"))
    for number, path in enumerate(files, 1):
        if number % 40 == 1:
            say(f"buttons {number}/{len(files)}  {path.name}")
        new = path.with_name(path.name + ".new")
        archive = Archive(path)
        try:
            changed = painter.changes(archive)
            if changed:
                archive.write(new, list(range(len(archive.names))), changed)
        finally:
            archive.close()
        if not changed:
            continue
        relative = path.relative_to(content)
        if backup is not None and not (backup / relative).exists():
            (backup / relative).parent.mkdir(parents=True, exist_ok=True)
            os.replace(path, backup / relative)
        # Replaced, never written into: the file may be a link to the mod's own.
        os.replace(new, path)
        done.append(relative.as_posix())
    say(f"buttons: {len(done)} files now show PlayStation buttons")
    return done


def restore(say=print):
    files = sorted(p for p in BACKUP.rglob("*") if p.is_file())
    for path in files:
        os.replace(path, TARGET / "content" / path.relative_to(BACKUP))
    shutil.rmtree(BACKUP, ignore_errors=True)
    say(f"restored {len(files)} files")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--restore", action="store_true")
    args = parser.parse_args()
    if args.restore:
        restore()
    else:
        for name in apply(TARGET / "content", BACKUP):
            print("  " + name)


if __name__ == "__main__":
    main()
