"""Removes the GamePad's "Touch!" hint (a tapping hand and the word) from the mod.

    touch.py    remove it from mods\\ssa-translation

A PC has no GamePad to touch. The hand is a picture of its own in the global
file and is made fully see-through; the word becomes spaces in every language
pack, so that no other string moves.
languages.py applies this whenever it installs the mod, and rebuilding with it
starts again from the mod's own files.
"""
import os
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from iga import Archive  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
TARGET = ROOT / "mods" / "ssa-translation"
ARCHIVE = "permanent/global.bld"
PICTURE = "wiiu_tap_icon.png"
PICTURE_BYTES = 256 * 256  # DXT5, one level; all zeros is fully transparent
ENGLISH_WORD = "Touch!"


def sections(data):
    """Where each section of an IGZ file starts."""
    found, at = [], 0x14
    while struct.unpack_from(">I", data, at + 4)[0]:
        found.append(struct.unpack_from(">I", data, at + 4)[0])
        at += 16
    return found


def strings(data):
    """(offset, text) of the strings in a language pack's last section."""
    at = sections(data)[-1]
    raw = data[at:at + (len(data) - at) // 2 * 2]
    found = []
    for text in raw.decode("utf-16-be", "surrogatepass").split("\0"):
        found.append((at, text))
        at += len(text.encode("utf-16-be", "surrogatepass")) + 2
    return found


def clear_picture(data):
    """level.bld with the hand made see-through, or None if it is not in it."""
    # The picture code is the button tool's.
    import buttons

    out = bytearray(data)
    for name, start, size, width, height, _ in buttons.Font(data).pictures():
        if name.endswith(PICTURE):
            if (size, width, height) != (PICTURE_BYTES, 256, 256):
                raise SystemExit("the tap picture is not laid out as expected")
            out[start:start + size] = bytes(size)
            return bytes(out)
    return None


def changes(archive):
    """The entries of the global file to replace, for Archive.write."""
    entries = {name.replace("\\", "/").rsplit("/", 1)[-1].lower(): i
               for i, name in enumerate(archive.names)}
    packs = {name: archive.read(i) for name, i in entries.items() if name.endswith(".pak")}
    english = [text for _, text in strings(packs["english.pak"])]
    if english.count(ENGLISH_WORD) != 1:
        raise SystemExit(f"{ENGLISH_WORD!r} is not in the English text exactly once")
    number = english.index(ENGLISH_WORD)

    changed = {}
    for name, data in packs.items():
        found = strings(data)
        if len(found) != len(english):
            raise SystemExit(f"{name} does not line up with the English text")
        at, text = found[number]
        blank = (" " * len(text)).encode("utf-16-be")
        changed[entries[name]] = data[:at] + blank + data[at + len(blank):]

    level = entries["level.bld"]
    cleared = clear_picture(archive.read(level))
    if cleared is None:
        raise SystemExit("the tap picture is not in the global file")
    changed[level] = cleared
    return changed


def apply(content, say=print):
    """Removes the hint under `content`."""
    path = content / ARCHIVE
    new = path.with_name(path.name + ".new")
    archive = Archive(path)
    try:
        if not any(n.lower().endswith("english.pak") for n in archive.names):
            raise SystemExit(f"{path}: not the mod's global file")
        archive.write(new, list(range(len(archive.names))), changes(archive))
    finally:
        archive.close()
    # Replaced, never written into: the file may be a link to the mod's own.
    os.replace(new, path)
    say("removed the Touch! hint")


if __name__ == "__main__":
    apply(TARGET / "content")
