"""The Russian text from the PS3 game: its lines, and its letters for the fonts.

Used by dub.py. Two things have to happen for Russian text to show:

Letters. The game's fonts are pictures with a list of characters, and none has
Cyrillic ones. add_letters draws them from the PS3 game's own font, in the fill
and outline of the font that takes them, in a strip added under its picture.

Lines. russian_links.tsv says which PS3 line stands for which of the game's (by
their internal names, no text). translate puts them into a text pack; a line
with no match stays English.

Reads PolishRussianVoices\\text\\rus and \\textures (from the user's own PS3
disc, git-ignored).
"""
import csv
import hashlib
import re
import struct
from pathlib import Path

import buttons

ROOT = Path(__file__).resolve().parents[2]
PS3 = ROOT / "PolishRussianVoices"
LINKS = Path(__file__).with_name("russian_links.tsv")
LETTERS = "Ё" + "".join(map(chr, range(0x410, 0x450))) + "ё"


def available():
    return (PS3 / "textures" / "lt.fnt").is_file() and (PS3 / "text" / "rus").is_dir()


# ---------------------------------------------------------------- the lines

# Button symbols as the game's English text writes them.
BUTTON_CHARS = "<>[]{}_|~^&*⌨〈〉⌫⌭⌮⌯⌰⌼⌽⌾⌿⍀⍁⍂⍃⍄"
# For a PS3 button name where the English line does not say which symbol.
ICONS = {"ENTER": "[", "UNDO": "{", "HATK": "]", "SP": "}", "ENTER_MENU": "<",
         "UNDO_MENU": ">", "SP_MENU": "}", "UD": "_|", "RL": "~^", "RS": ">",
         "DETAILS": "*", "AUTOSAVING": ""}
ICON = re.compile(r"&ICON\(\d,ICON_([A-Z_]+)\)")


def _lxb(path):
    """A PS3 text file: {crc32 of the line's label: text}."""
    data = path.read_bytes()
    found = {}
    for i in range(struct.unpack_from(">I", data, 0x7C)[0]):
        key, offset = struct.unpack_from(">II", data, 0x80 + 8 * i)
        at = 0x84 + 8 * i + offset
        found[key] = data[at:data.index(b"\0", at)].decode("utf-8", "replace")
    return found


_lines = None


def key(name):
    """What russian_links.tsv has for a line's name, which can hold the game's own words."""
    return hashlib.sha1(name.encode("latin1")).hexdigest()[:12]


def lines():
    """{(game file, key of the line's name): Russian text}; "*" as the file means any."""
    global _lines
    if _lines is None:
        files = {p.stem.lower(): _lxb(p) for p in (PS3 / "text" / "rus").glob("*.lxb")}
        _lines = {}
        with open(LINKS, encoding="utf-8") as f:
            for row in csv.DictReader(f, delimiter="\t"):
                text = files.get(row["ps3_file"], {}).get(int(row["ps3_id"], 16))
                if text:
                    _lines[row["wiiu_file"], row["wiiu_name_sha1"]] = text
    return _lines


def adapt(russian, english):
    """The PS3 line written the game's way, or None if it does not fit."""
    text = re.sub(r"&COLOR\([^)]*\)", "", russian).replace("\r", "")
    if "$ICON" in text:  # a hat's name with its bonus: the game shows the name only
        text = text.split("\n")[0]
    if "$" in text:
        return None

    buttons_wanted = [c for c in english if c in BUTTON_CHARS]
    names = ICON.findall(text)
    if names and len(names) == len(buttons_wanted):
        order = iter(buttons_wanted)
        text = ICON.sub(lambda m: next(order), text)
    else:
        text = ICON.sub(lambda m: ICONS.get(m[1], ""), text)
        lead = re.match(r"([%s]+) " % re.escape(BUTTON_CHARS), english)
        if lead and not names:
            text = lead[1] + " " + text
    if english.count("@") == 1 and "@" not in text:  # the PS3 line is the words alone
        lead = re.match(r"\+?@ ", english)
        tail = re.search(r"( -|:) @$", english)
        if lead:
            text = lead[0] + text.lstrip()
        elif tail:
            text = text.rstrip(" :") + tail[1] + " @"
    if english.count("@") != text.count("@"):
        return None  # the game puts a number there

    for old, new in (("®", ""), ("№", "N"), ("«", '"'), ("»", '"'), ("—", "-"),
                     ("–", "-"), ("…", "..."), ("©", "(C)")):
        text = text.replace(old, new)
    text = re.sub(r"[ \t]+", " ", text).strip()
    text = re.sub(r" ?\n ?", "\n", text)
    if not english.rstrip().endswith((":", "：")):
        text = text.rstrip(":").rstrip()

    # Where the English is broken into lines, the Russian is broken as often.
    body = english.strip("\n")
    breaks = body.count("\n")
    if breaks and "\n" not in text and len(text) > max(map(len, body.split("\n"))):
        text = _wrap(text, breaks + 1)
    end = english[len(english.rstrip("\n")):]
    return text + end if text else None


def _wrap(text, count):
    """`text` in `count` lines of much the same length."""
    words, out = text.split(" "), []
    while count > 1 and len(words) > 1:
        target = len(" ".join(words)) / count
        take = 1
        while take < len(words) - 1 and len(" ".join(words[:take + 1])) <= target * 1.1:
            take += 1
        out.append(" ".join(words[:take]))
        words, count = words[take:], count - 1
    return "\n".join(out + [" ".join(words)])


def _line_names(level):
    """The internal names of a file's lines, in the order of its text pack."""
    igz = buttons.Font(level)
    names = []
    for record in sorted(igz.objects.get(b"StringInfo", [])):
        at = igz.address(igz.u(record + 8))
        names.append(level[at:level.index(b"\0", at)].decode("latin1"))
    return names


def translate(pack, level, stem):
    """The text pack with Russian where there is a line for it.

    `level` is the same file's level.bld, which names the lines.
    """
    igz = buttons.Font(pack)
    info = igz.objects.get(b"LanguagePackInfo")
    if not info or not igz.u(info[0] + 0x1C):
        return pack
    start = igz.address(igz.u(info[0] + 0x1C))
    # The texts are UTF-16, one after another, to the end of the last section,
    # so they may grow if the section's recorded size does too.
    entry = 0x14 + 16 * (len(igz.sections) - 1)
    size = struct.unpack_from(">I", pack, entry + 8)[0]
    # (that size is rounded up in some packs)
    if start < igz.sections[-1] or not 0 <= igz.sections[-1] + size - len(pack) < 16:
        raise SystemExit(f"{stem}: the text is not laid out as expected")
    texts = pack[start:].decode("utf-16-be").split("\0")

    table, stem = lines(), stem.lower()
    changed = False
    for i, name in enumerate(_line_names(level)[:len(texts)]):
        name = key(name)
        russian = table.get((stem, name)) or table.get(("*", name))
        text = russian and adapt(russian, texts[i])
        if text:
            texts[i] = text
            changed = True
    if not changed:
        return pack
    new = "\0".join(texts).encode("utf-16-be")
    out = bytearray(pack[:start] + new)
    struct.pack_into(">I", out, entry + 8, size + len(out) - len(pack))
    return bytes(out)


# ---------------------------------------------------------------- the letters

class Source:
    """The PS3 game's main font: the game's own typeface, with Cyrillic."""

    BASELINE, CAPITAL = 42, 31  # of "H", in the rows of a letter's cell

    def __init__(self):
        self.table = (PS3 / "textures" / "lt.fnt").read_bytes()
        data = (PS3 / "textures" / "lt.apk").read_bytes()
        at = data.index(bytes.fromhex("aae4"), 0x80) + 2
        self.width, self.height = struct.unpack_from(">HH", data, at)
        self.pixels = data[len(data) - self.width * self.height * 4:]  # ARGB
        self.cell = self.table[3]

    def coverage(self, letter):
        """(rows of 0..1, left, top): the letter cut down to its ink, a pixel spare."""
        code = ord(letter)
        index = {0x401: 371, 0x451: 451}.get(code, 386 + code - 0x410)
        x, y, width = struct.unpack_from(">HHB", self.table, 12 + 8 * index)
        x -= 2  # every letter is drawn that far left of where the table says
        rows = []
        for row in range(self.cell):
            at = ((y + row) * self.width + x) * 4
            rows.append([self.pixels[at + 4 * i] * self.pixels[at + 4 * i + 2] / 65025
                         for i in range(width)])
        inked = [any(r[i] > 0.4 for r in rows) for i in range(width)]
        xs = [i for i, v in enumerate(inked) if v]
        ys = [j for j, r in enumerate(rows) if any(r[i] > 0.4 for i in xs)]
        left, right = xs[0] - 1, xs[-1] + 2
        top, bottom = ys[0] - 1, ys[-1] + 2
        cut = [[rows[j][i] if 0 <= j < self.cell and 0 <= i < width and inked[i] else 0.0
                for i in range(left, right)] for j in range(top, bottom)]
        return cut, left, top


def _stretch(rows, width, height):
    across = buttons.weights(len(rows[0]), width)
    wide = [[sum(row[i] * w for i, w in taps) for taps in across] for row in rows]
    return [[sum(wide[i][x] * w for i, w in taps) for x in range(width)]
            for taps in buttons.weights(len(rows), height)]


def _spread(rows, radius):
    """Each pixel takes the most found within `radius` of it."""
    height, width = len(rows), len(rows[0])
    reach = [rows]  # reach[n]: the most within n pixels along the row
    for n in range(1, radius + 1):
        previous = reach[-1]
        reach.append([list(map(max, previous[y], [0.0] * n + rows[y][:width - n],
                               rows[y][n:] + [0.0] * n)) for y in range(height)])
    out = [row[:] for row in reach[radius]]
    for dy in range(1, radius + 1):
        side = reach[int(((radius + 0.5) ** 2 - dy * dy) ** 0.5)]
        for y in range(height):
            if y >= dy:
                out[y] = list(map(max, out[y], side[y - dy]))
            if y + dy < height:
                out[y] = list(map(max, out[y], side[y + dy]))
    return out


def _style(atlas, rect):
    """How a font draws, measured on its "H"."""
    x, y, w, h = rect
    pixels = atlas.read(x, y, w, h)

    def most(values):
        return max(set(values), key=values.count) if values else None

    solid = [(i, j, p) for j, row in enumerate(pixels) for i, p in enumerate(row)
             if p[3] >= 200 and sum(p[:3]) > 150]
    fill = most([p[:3] for _, _, p in solid])
    left, right = min(i for i, _, _ in solid), max(i for i, _, _ in solid) + 1
    top, bottom = min(j for _, j, _ in solid), max(j for _, j, _ in solid) + 1
    edge = [p[3] for row in pixels for p in row if 40 < p[3] < 150 and sum(p[:3]) < 60]
    shade = most(edge) if len(edge) > (bottom - top) * 2 else 0
    thick = 0
    if shade:
        column = [row[left + 2] for row in pixels]
        at = next(j for j, p in enumerate(column) if p[3] >= 200) - 1
        while at >= 0 and column[at][3] > 40:
            thick, at = thick + 1, at - 1
    return {"fill": fill, "shade": shade, "thick": thick,
            "left": left, "right": right, "top": top, "bottom": bottom}


_drawn = {}
_blocks = {}  # picture block: its bytes, shared by the fonts that draw alike


def _letters(source, style):
    """[(letter, picture rows, figures for placing it)] in one style."""
    cap = style["bottom"] - style["top"]
    half = 0.5 if cap >= 150 else 1.0  # the PS3 letters are small: half is plenty
    scale = cap * half / source.CAPITAL
    radius = round(style["thick"] * half) if style["shade"] else 0
    key = (style["fill"], style["shade"], radius, cap, half)
    if key in _drawn:
        return _drawn[key], half, scale
    fill, shade = style["fill"], (style["shade"] or 0) / 255
    pad = radius + 2
    found = []
    for letter in LETTERS:
        cut, left, top = source.coverage(letter)
        width, height = round(len(cut[0]) * scale), round(len(cut) * scale)
        sharp = max(1.0, scale * 0.9)
        body = [[min(max((v - 0.5) * sharp + 0.5, 0.0), 1.0) for v in row]
                for row in _stretch(cut, width, height)]
        across, down = (width + 2 * pad + 3) // 4 * 4, (height + 2 * pad + 3) // 4 * 4
        solid = [[0.0] * across for _ in range(down)]
        for j, row in enumerate(body):
            solid[pad + j][pad:pad + width] = row
        around = _spread(solid, radius) if radius else solid
        picture = []
        for inner, outer in zip(solid, around):
            row = []
            for a, b in zip(inner, outer):
                alpha = a + shade * b * (1 - a)
                if alpha < 0.004:
                    row.append((0, 0, 0, 0))
                else:
                    row.append((round(fill[0] * a / alpha), round(fill[1] * a / alpha),
                                round(fill[2] * a / alpha), round(255 * alpha)))
            picture.append(row)
        place = {"ink": width - 2 * scale, "start": pad + scale,
                 "base": pad + (source.BASELINE - top) * scale}
        found.append((letter, picture, place))
    _drawn[key] = found
    return found, half, scale


class _Igz:
    """An IGZ file being made longer."""

    PACKED = (b"RVTB", b"ROFS", b"RSTR", b"RPID", b"REXT", b"RNEX")

    def __init__(self, data):
        self.data = bytearray(data)

    def u(self, at):
        return struct.unpack_from(">I", self.data, at)[0]

    def put(self, at, value):
        struct.pack_into(">I", self.data, at, value)

    def sections(self):
        found, at = [], 0x14
        while self.u(at + 4):
            found.append((self.u(at + 4), self.u(at + 8)))
            at += 16
        return found

    def grow(self, section, at, extra):
        """Puts `extra` at offset `at` of a section; later sections move up."""
        sections = self.sections()
        extra += bytes(-len(extra) % 0x2000)  # so that their alignment holds
        start, size = sections[section]
        self.data[start + at:start + at] = extra
        self.put(0x14 + 16 * section + 8, size + len(extra))
        for n in range(section + 1, len(sections)):
            self.put(0x14 + 16 * n + 4, sections[n][0] + len(extra))
        return len(extra)

    def chunks(self):
        """{tag: (offset, count, size, body offset)} of the fixup section."""
        start, size = self.sections()[0]
        found, at = {}, start
        while at + 16 <= start + size:
            tag = bytes(self.data[at:at + 4][::-1])
            count, length, body = struct.unpack_from(">III", self.data, at + 4)
            if length < 16 or not tag.isalnum():
                break
            found[tag] = (at, count, length, body)
            at += length
        return found

    def positions(self, tag):
        """A packed list of places in the file, as the game's own pointers."""
        at, count, size, body = self.chunks()[tag]
        packed = self.data[at + body:at + size]
        out, position, nibble = [], 0, 0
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
            out.append(position)
        return out

    def set_positions(self, changes):
        """Rewrites packed lists, lengthening the fixup section if need be."""
        start, size = self.sections()[0]
        chunks = self.chunks()
        rebuilt = bytearray()
        for tag, (at, count, length, body) in chunks.items():
            chunk = self.data[at:at + length]
            if tag in changes:
                nibbles, previous = [], 0
                for position in changes[tag]:
                    value = (position - previous) // 4 - 1
                    previous = position
                    while True:
                        nibbles.append((value & 7) | (8 if value > 7 else 0))
                        value >>= 3
                        if not value:
                            break
                nibbles += [0] * (len(nibbles) % 2)
                packed = bytes(a | b << 4 for a, b in zip(nibbles[::2], nibbles[1::2]))
                room = length - body  # kept while the new list still fits
                if len(packed) > room:
                    room = (len(packed) + 3) // 4 * 4
                chunk = chunk[:body] + packed + bytes(room - len(packed))
                struct.pack_into(">II", chunk, 4, len(changes[tag]), body + room)
            rebuilt += chunk
        if len(rebuilt) > size:
            self.grow(0, size, bytes(len(rebuilt) - size))
            size = self.sections()[0][1]
        self.data[start:start + size] = rebuilt + bytes(size - len(rebuilt))


def _fonts(font):
    """The fonts that have letters to add to: (list object, image, glyphs)."""
    found = []
    for bitmap in font.objects.get(b"igBitmapFont", []):
        attribute = font.address(font.u(bitmap + 68))
        image = font.address(font.u(font.address(font.u(attribute + 16)) + 48))
        listed = font.address(font.u(bitmap + 76))
        array = font.address(font.u(listed + 0x14))
        glyphs = {}
        for n in range(font.u(listed + 8)):
            record = font.address(font.u(array + 4 * n))
            glyphs[chr(struct.unpack_from(">H", font.data, record + 8)[0])] = record
        h = glyphs.get("H")
        if h is None or "Ж" in glyphs:
            continue
        u0, v0, u1, v1 = struct.unpack_from(">4f", font.data, h + 32)
        if u1 > u0 and v1 > v0:
            found.append((listed, image, glyphs))
    return found


_done = {}


def add_letters(data):
    """The file with Cyrillic letters in its fonts, or `data` if it has none."""
    key = hashlib.sha256(data).digest()
    if key not in _done:
        _done[key] = _add_letters(data)
    return _done[key]


def _add_letters(data):
    count = len(_fonts(buttons.Font(data)))
    if not count:
        return data
    source = Source()
    igz = _Igz(data)
    for _ in range(count):
        _add_to_one(igz, source)  # each pass finds a font still without them
    return bytes(igz.data)


def _add_to_one(igz, source):
    font = buttons.Font(bytes(igz.data))
    listed, image, glyphs = _fonts(font)[0]
    starts = font.sections

    def pointer(address):
        section = max(i for i in range(1, len(starts)) if starts[i] <= address)
        return (section - 1) << 27 | address - starts[section]

    width, height = struct.unpack_from(">HH", font.data, image + 0x30)
    handle = igz.chunks()[b"TMHN"]
    handle = handle[0] + handle[3] + 8 * font.u(image + 0x48)
    size_field, atlas_pointer = igz.u(handle), igz.u(handle + 4)
    size = size_field & 0x7FFFFFF
    atlas_at = font.address(atlas_pointer)
    if size != width * height:
        raise SystemExit("a font picture is not the expected DXT5 one")

    h = glyphs["H"]
    advance, xoff, yoff, units_w, units_h = struct.unpack_from(">5f", font.data, h + 12)
    u0, v0, u1, v1 = struct.unpack_from(">4f", font.data, h + 32)
    rect = (round(u0 * width), round(v0 * height),
            round((u1 - u0) * width), round((v1 - v0) * height))
    atlas = buttons.Atlas(bytearray(font.data[atlas_at:atlas_at + size]), width)
    style = _style(atlas, rect)
    letters, half, scale = _letters(source, style)
    per_x, per_y = rect[2] / units_w * half, rect[3] / units_h * half  # pixels a unit
    baseline = yoff + style["bottom"] / (per_y / half)
    before = xoff + style["left"] / (per_x / half)
    after = max(advance - xoff - style["right"] / (per_x / half), 0.0)

    # Rows of letters under what the picture holds already.
    places, x, y, row = [], 4, height + 4, 0
    for _, picture, _ in letters:
        across, down = len(picture[0]), len(picture)
        if x + across > width:
            x, y, row = 4, y + row + 4, 0
        places.append((x, y))
        x, row = x + across + 4, max(row, down)
    new_height = (y + row + 4 + 63) // 64 * 64
    if new_height > 8192:
        raise SystemExit("the font picture would grow too tall")

    strip = bytearray(width * (new_height - height))
    pixels = atlas.data + strip
    for (letter, picture, _), (x, y) in zip(letters, places):
        for by in range(len(picture) // 4):
            for bx in range(len(picture[0]) // 4):
                block = tuple(picture[by * 4 + n // 4][bx * 4 + n % 4] for n in range(16))
                if not any(p[3] for p in block):
                    continue
                if block not in _blocks:
                    _blocks[block] = buttons.encode(block)
                at = buttons.block_offset(x // 4 + bx, y // 4 + by, width // 4)
                pixels[at:at + 16] = _blocks[block]

    # The new records and list, at the end of the section the old list is in.
    section = (pointer(listed) >> 27) + 1
    section_start, section_size = igz.sections()[section]
    base = (section_size + 15) // 16 * 16
    records = bytearray()
    codes = {struct.unpack_from(">H", font.data, a + 8)[0]: pointer(a) for a in glyphs.values()}
    new_objects = []
    ratio = height / new_height
    for n, ((letter, picture, place), (x, y)) in enumerate(zip(letters, places)):
        across, down = len(picture[0]), len(picture)
        where = (section - 1) << 27 | base + 48 * n
        new_objects.append(where)
        codes[ord(letter)] = where
        records += font.data[h:h + 8]
        records += struct.pack(">H", ord(letter)) + font.data[h + 10:h + 12]
        records += struct.pack(
            ">9f", before + place["ink"] / per_x + after,
            before - place["start"] / per_x, baseline - place["base"] / per_y,
            across / per_x, down / per_y,
            x / width, y / new_height, (x + across) / width, (y + down) / new_height)
    array_at = base + len(records)
    array = b"".join(struct.pack(">I", codes[c]) for c in sorted(codes))

    # Everything already drawn keeps its place in a now taller picture.
    for bitmap in font.objects[b"igBitmapFont"]:
        attribute = font.address(font.u(bitmap + 68))
        if font.address(font.u(font.address(font.u(attribute + 16)) + 48)) != image:
            continue
        other = font.address(font.u(bitmap + 76))
        entries = font.address(font.u(other + 0x14))
        for n in range(font.u(other + 8)):
            record = font.address(font.u(entries + 4 * n))
            for offset in (36, 44):
                value = struct.unpack_from(">f", igz.data, record + offset)[0]
                struct.pack_into(">f", igz.data, record + offset, value * ratio)

    old_flags = igz.u(listed + 0x10) & ~0x7FFFFFF
    igz.put(listed + 8, len(codes))
    igz.put(listed + 0xC, len(codes))
    igz.put(listed + 0x10, old_flags | len(array))
    igz.put(listed + 0x14, (section - 1) << 27 | array_at)
    struct.pack_into(">H", igz.data, image + 0x32, new_height)
    igz.put(handle, size_field & ~0x7FFFFFF | size + len(strip))

    # The taller picture, in place. What follows it in its section moves up.
    atlas_section = (atlas_pointer >> 27) + 1
    atlas_offset = atlas_pointer & 0x7FFFFFF
    end = atlas_offset + size
    for tag in _Igz.PACKED:
        if tag in igz.chunks() and any(
                (p >> 27) + 1 == atlas_section and p & 0x7FFFFFF >= end
                for p in igz.positions(tag)):
            raise SystemExit("a font file holds objects behind its picture")
    igz.data[atlas_at:atlas_at + size] = pixels[:size]
    table = igz.chunks()[b"TMHN"]
    for n in range((table[2] - table[3]) // 8):
        at = table[0] + table[3] + 8 * n + 4
        value = igz.u(at)
        if (value >> 27) + 1 == atlas_section and value & 0x7FFFFFF >= end:
            igz.put(at, value + len(strip))

    # Where the new pointers and objects are, for the game to fix up on loading.
    slots = [((section - 1) << 27 | array_at + 4 * n) for n in range(len(codes))]
    objects = sorted(set(igz.positions(b"RVTB")) | set(new_objects))
    pointers = sorted(set(igz.positions(b"ROFS")) | set(slots))

    records += array
    padding = bytes(base - section_size)
    if atlas_section == section:
        raise SystemExit("a font's list and picture share a section")
    # Later sections first, so that the earlier offsets still hold.
    grow = [(atlas_section, end, bytes(strip and pixels[size:])),
            (section, section_size, padding + records)]
    for where, at, extra in sorted(grow, reverse=True):
        igz.grow(where, at, extra)
    igz.set_positions({b"RVTB": objects, b"ROFS": pointers})
