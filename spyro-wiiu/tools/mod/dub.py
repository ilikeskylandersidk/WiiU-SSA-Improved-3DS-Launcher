"""The Russian voices from the PS3 game, put where the Danish ones were.

    dub.py            convert the recordings (once; languages.py does it too)

The cutscenes get the Russian track of the PS3 movies, if the PS3 game is at
hand (set SSAPORT_PS3_MOVIES to its movies folder); otherwise they are in
English.

The game's start menu has a fixed set of buttons, so Russian takes over the
Danish one: its voices and text become the Russian ones (see russian.py for the
text). Lines the PS3 game has no match for stay English.

Reads PolishRussianVoices\\audio (from the user's own PS3 disc) and writes the
converted lines to PolishRussianVoices\\converted. Both are git-ignored.
"""
import glob
import os
import re
import shutil
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from iga import Archive  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
PS3 = ROOT / "PolishRussianVoices" / "audio"
CACHE = ROOT / "PolishRussianVoices" / "converted" / "rus"
COMPLETE = "complete-2"  # renamed when more lines can be matched than before
ENCODER_SOURCE = Path(__file__).with_name("dspenc.cpp")
ENCODER = ROOT / "build" / "dspenc.exe"
MOD = ROOT / "reference" / "ssa_translation_mod" / "content"

PS3_MOVIES = Path(os.environ.get("SSAPORT_PS3_MOVIES", ROOT / "PolishRussianVoices" / "movies"))
BINK_GAIN = 2.158e-5  # calibrated against FFmpeg's decoder
SLOT = "danish"     # the menu button Russian takes over
SLOT_NAME = "Dansk"  # the name the start menu shows under that button
SLOT_TRACK = 4      # its sound track in the mod's cutscenes (see runtime/mod.cpp)
CODE, STREAM_LANGUAGE = "rus", 2
RATE_44100 = 8      # FSB5's number for the PS3 recordings' sample rate
# What a character says when picked or on winning. The PS3 game has no event per
# line for these, only one per set, which plays one of the set at random. Here
# the set's PS3 name for each character (Spyro's is SpyroJr).
SETS = {"bam_bazooker": "Bambazooker", "cynder": "Cynder", "elite_guard": "Pandora",
        "eruptor": "Eruptor", "flame_knight": "FK", "gill_grunt": "GillGrunt",
        "pyro_elf": "FireElf", "shadow_maid": "ShadowMaid", "spyro": "SpyroJr",
        "stealth_elf": "StealthElf", "storm_titan": "StormGiant", "stump_smash": "Ent"}
# The set's order is taken to be the order of the Wii U's numbered lines. Gill
# Grunt's has nine for six lines; these six have the English lines' lengths.
SET_ORDER = {"vo_gill_grunt_selected_line": (7, 8, 0, 1, 2, 3)}


def voice_name(entry):
    """The line's name, if the archive entry is a voice line of this language."""
    match = re.search(r"/(?:%s|english)/([^/]+)\.wav/[^/]*\.enc$" % SLOT, entry.lower())
    return match[1] if match else None


def fnv(text):
    value = 2166136261
    for byte in text.lower().encode():
        value = (value * 16777619 & 0xFFFFFFFF) ^ byte
    return value


def chunks(data):
    at = 0
    while at + 8 <= len(data):
        size = struct.unpack_from(">I", data, at + 4)[0]
        yield data[at:at + 4], data[at + 8:at + 8 + size]
        at += 8 + size


class Recordings:
    """The PS3 game's sound banks: which recording each named line plays."""

    def __init__(self):
        self.package = open(PS3 / "streaming.pck", "rb")
        head = self.package.read(8)
        header = self.package.read(struct.unpack(">I", head[4:])[0])
        _, map_size, bank_size, _ = struct.unpack_from(">4I", header)
        at = 16 + map_size + bank_size
        self.streams = {}
        for i in range(struct.unpack_from(">I", header, at)[0]):
            number, block, _, size, start, language = struct.unpack_from(
                ">6I", header, at + 4 + i * 24)
            if language == STREAM_LANGUAGE:
                self.streams[number] = (start * block, size)

        self.objects, self.media = {}, {}
        banks = [Path(p) for p in glob.glob(str(PS3 / "**" / "*.bnk"), recursive=True)]
        banks = [p for p in banks if p.parent.name not in ("pol", "rus")]
        for path in banks + [PS3 / CODE / "voice.bnk"]:
            sections = dict(chunks(path.read_bytes()))
            hierarchy = sections.get(b"HIRC", b"\0\0\0\0")
            at = 4
            for _ in range(struct.unpack_from(">I", hierarchy)[0]):
                kind, size = struct.unpack_from(">BI", hierarchy, at)
                body = hierarchy[at + 5:at + 5 + size]
                self.objects[struct.unpack_from(">I", body)[0]] = (kind, body[4:])
                at += 5 + size
            index = sections.get(b"DIDX", b"")
            for i in range(len(index) // 12):
                number, start, size = struct.unpack_from(">3I", index, i * 12)
                self.media[number] = sections[b"DATA"][start:start + size]

    def sources(self, number, seen):
        if number in seen or number not in self.objects:
            return []
        seen.add(number)
        kind, body = self.objects[number]
        if kind == 4:  # event: a list of actions
            count = struct.unpack_from(">I", body)[0]
            return [s for action in struct.unpack_from(f">{count}I", body, 4)
                    for s in self.sources(action, seen)]
        if kind == 3:  # action: what to play
            return self.sources(struct.unpack_from(">I", body, 4)[0], seen)
        if kind == 2:  # one sound
            return [struct.unpack_from(">I", body, 8)[0]]
        found = []     # a container: the objects it lists that name it as parent
        mine = number.to_bytes(4, "big")
        for i in range(len(body) - 3):
            child = struct.unpack_from(">I", body, i)[0]
            entry = self.objects.get(child)
            if entry and entry[0] in (2, 5, 6, 9) and mine in entry[1]:
                found += self.sources(child, seen)
        return found

    def playlist(self, event):
        """What an event's random set chooses from, in the set's own order."""
        actions = self.objects[fnv(event)][1]
        action = self.objects[struct.unpack_from(">I", actions, 4)[0]][1]
        body = self.objects[struct.unpack_from(">I", action, 4)[0]][1]
        for count in range(1, 100):  # it ends in: count, then (object, weight) each
            at = len(body) - 5 * count - 2
            if struct.unpack_from(">H", body, at)[0] == count:
                return [struct.unpack_from(">I", body, at + 2 + 5 * i)[0]
                        for i in range(count)]
        raise SystemExit(f"the PS3 sound set {event} is not laid out as expected")

    def set_lines(self, names):
        """{line name: recording} for the lines the PS3 game keeps in sets."""
        found = {}
        for character, theirs in SETS.items():
            for kind in ("selected", "victory"):
                prefix = f"vo_{character}_{kind}_line"
                lines = sorted(n for n in names if n.startswith(prefix + "_"))
                members = self.playlist(f"{theirs}_{kind}_line_VO")
                if prefix in SET_ORDER:
                    members = [members[i] for i in SET_ORDER[prefix]]
                for name, member in zip(lines, members):
                    found[name] = self.recording(self.sources(member, set()))
        return found

    def recording(self, numbers):
        """The first of these sounds that is to be had, or None."""
        for number in numbers:
            if number in self.streams:
                start, size = self.streams[number]
                self.package.seek(start)
                return self.package.read(size)
            if number in self.media:
                return self.media[number]
        return None

    def line(self, name):
        """The recording for a line, or None if the PS3 game has no match."""
        # The PS3 events spell names like "t-bone" with an underscore.
        return self.recording(self.sources(fnv("play_" + name.replace("-", "_")), set()))


def build_encoder(source=ENCODER_SOURCE, program=ENCODER):
    if program.is_file() and program.stat().st_mtime >= source.stat().st_mtime:
        return
    found = sorted(glob.glob(r"C:\Program Files*\Microsoft Visual Studio\2022\*"
                             r"\VC\Tools\Llvm\x64\bin\clang++.exe"))
    if not found:
        raise SystemExit("the C++ compiler (clang) was not found")
    program.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run([found[0], "-O2", "-std=c++17", "-D_CRT_SECURE_NO_WARNINGS",
                    str(source), "-o", str(program)], check=True)


def wanted_names():
    names = set()
    for path in MOD.rglob("*"):
        if path.suffix.lower() == ".arc":
            archive = Archive(path)
            names.update(filter(None, map(voice_name, archive.names)))
            archive.close()
    return sorted(names)


def prepare(say=print):
    """Converts every line that has a PS3 match and is not converted yet."""
    if (CACHE / COMPLETE).is_file():
        return
    if not (PS3 / "streaming.pck").is_file():
        raise SystemExit(f"the PS3 voices are not at {PS3}")
    build_encoder()
    CACHE.mkdir(parents=True, exist_ok=True)
    say("Russian voices: reading the PS3 sound files")
    recordings = Recordings()
    names = wanted_names()
    in_sets = recordings.set_lines(names)

    def convert(name, recording):
        source = CACHE / f"{name}.wem"
        partial = CACHE / f"{name}.part"
        source.write_bytes(recording)
        done = subprocess.run([str(ENCODER), str(source), str(partial)],
                              capture_output=True, text=True,
                              creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        source.unlink()
        if done.returncode:
            raise SystemExit(f"could not convert {name}: {done.stderr.strip()}")
        partial.replace(CACHE / f"{name}.dsp")
        return float(done.stdout)

    jobs, unmatched = [], 0
    with ThreadPoolExecutor(os.cpu_count() or 4) as pool:
        for number, name in enumerate(names):
            if (CACHE / f"{name}.dsp").is_file():
                continue
            recording = in_sets.get(name) or recordings.line(name)
            if recording is None:
                unmatched += 1
                continue
            jobs.append(pool.submit(convert, name, recording))
            if number % 100 == 0:
                say(f"Russian voices: converting {number}/{len(names)}")
        quality = sorted(job.result() for job in jobs)
    (CACHE / COMPLETE).write_text("")
    if quality:
        say(f"Russian voices: converted {len(quality)}, no match for {unmatched}; "
            f"signal to noise median {quality[len(quality) // 2]:.1f} dB, "
            f"worst {quality[0]:.1f} dB")


def bank(original, converted):
    """A one-sound FSB5 file like `original`, holding the converted recording."""
    headers, names = struct.unpack_from("<2I", original, 12)
    samples = struct.unpack_from(">I", converted)[0]
    coefficients, frames = converted[4:36], converted[36:]
    frames += bytes(-len(frames) % 32)
    info = 1 | RATE_44100 << 1 | samples << 34
    chunk = struct.pack("<I", 7 << 25 | 46 << 1)
    sample = struct.pack("<Q", info) + chunk + coefficients + bytes(14)
    assert len(sample) == headers
    head = bytearray(original[:0x3C])
    struct.pack_into("<I", head, 20, len(frames))
    return bytes(head) + sample + original[0x3C + headers:0x3C + headers + names] + frames


def russian_flag(data):
    """The start menu's file with the taken-over button showing the Russian flag."""
    import buttons  # the picture code is the button tool's

    out = bytearray(data)
    for name, start, size, width, height, _ in buttons.Font(data).pictures():
        if name.endswith(f"wiiu/{SLOT}.png"):
            picture = buttons.Atlas(bytearray(data[start:start + size]), 160, 0, 8,
                                    buttons.small_offset)
            # White, blue, red from the top; the game keeps pictures upside down.
            stripes = [(213, 43, 30, 255), (0, 57, 166, 255), (255, 255, 255, 255)]
            picture.write(0, 0, [[stripes[y * 3 // height]] * width for y in range(height)])
            out[start:start + size] = picture.data
            return bytes(out)
    return None


def russian_label(archive, english):
    """Renames the start menu's button."""
    import buttons
    import russian

    i = english["english.pak"]
    data = archive.read(i)
    name = "Россия" if russian.available() else "Russia"  # longer names are cut short
    old, new = ((word + "\0").encode("utf-16-be") for word in (SLOT_NAME, name))
    # The menu's texts follow one another to the end of the file's last section,
    # read in turn, so one may grow if the section's recorded size does too. The
    # name under the button is the last of the two with this spelling.
    at = data.rfind(old)
    sections = buttons.Font(data).sections
    entry = 0x14 + 16 * (len(sections) - 1)  # start, then size
    size, = struct.unpack_from(">I", data, entry + 8)
    if at < sections[-1] or sections[-1] + size != len(data):
        raise SystemExit("the start menu's text is not laid out as expected")
    out = bytearray(data[:at] + new + data[at + len(old):])
    struct.pack_into(">I", out, entry + 8, size + len(new) - len(old))
    return {i: bytes(out)}


def voice_records(data):
    """Where a text pack describes each voice line: {line name: offset}."""
    import buttons

    pack = buttons.Font(data)
    found = {}
    for record in pack.objects.get(b"tfbSoundDataInfo", []):
        at = pack.address(pack.u(record + 8))
        path = data[at:data.index(b"\0", at)].decode("latin1").lower()
        found[path.rsplit("/", 1)[-1].removesuffix(".wav")] = record
    return found


def text_pack(english, taken):
    """The English text pack, pointing at the taken-over language's voices.

    A text pack also says, for every voice line, which sound to load (an ID that
    differs per language) and how long it lasts. So the words come from the
    English pack and the IDs from the pack being replaced; the lengths are those
    of the Russian recordings.
    """
    out = bytearray(english)
    ids = voice_records(taken)
    for line, record in voice_records(english).items():
        if line not in ids:
            raise SystemExit(f"the two text packs do not list the same voices: {line}")
        out[record + 0x1C:record + 0x20] = taken[ids[line] + 0x1C:ids[line] + 0x20]
        converted = CACHE / f"{line}.dsp"
        if converted.is_file():
            with open(converted, "rb") as f:
                samples = struct.unpack(">I", f.read(4))[0]
            # The game's lengths are a fifth of a second longer than the sound.
            struct.pack_into(">f", out, record + 0x20, samples / 44100 + 0.2)
    return bytes(out)


def changes(archive):
    """New contents for the taken-over language's entries, by entry number."""
    def key(name):
        return re.sub(r"/0x[0-9a-f]{8}\..*$", "", name.replace("\\", "/").lower())

    import russian

    english = {key(name): i for i, name in enumerate(archive.names)}
    result = {}
    cyrillic = russian.available()
    level = next((i for name, i in english.items() if name.rsplit("/", 1)[-1] == "level.bld"), None)
    for i, name in enumerate(archive.names):
        low = key(name)
        is_text = low.rsplit("/", 1)[-1] == f"{SLOT}.pak"
        line = voice_name(name) if f"/{SLOT}/" in low else None
        # The warning screens and controls diagram are pictures with text.
        is_picture = re.search(rf"_{SLOT}(_us)?\.png$", low) is not None
        if low.rsplit("/", 1)[-1] == "level.bld":
            data = archive.read(i)
            if f"wiiu/{SLOT}.png".encode() in data:  # the start menu
                result[i] = russian_flag(data)
                result.update(russian_label(archive, english))
            if cyrillic and b"igBitmapFont\0" in data:
                new = russian.add_letters(result.get(i) or data)
                if new != data:
                    result[i] = new
            continue
        if not is_text and not line and not is_picture:
            continue
        converted = CACHE / f"{line}.dsp"
        if line and converted.is_file():
            result[i] = bank(archive.read(i), converted.read_bytes())
            continue
        other = english.get(low.replace(f"/{SLOT}/", "/english/")
                            .replace(f"{SLOT}.pak", "english.pak")
                            .replace(f"_{SLOT}", "_english"))
        if other is None:
            continue
        result[i] = (text_pack(archive.read(other), archive.read(i)) if is_text
                     else archive.read(other))
        if is_text and cyrillic and level is not None:
            result[i] = russian.translate(result[i], archive.read(level), archive.path.stem)
    return result


def ps3_name(movie):
    """The PS3 movie with the same pictures as this one, if it has voices."""
    numbers = {1: 4, 3: 6, 7: 12, 9: 14, 12: 18, 15: 21}
    stem = Path(movie).stem.lower()
    match = re.fullmatch(r"machine_(\d+)", stem)
    if match:
        number = int(match[1])
        return f"sl_sc{numbers[number]:02}" if number in numbers else f"sky_800_moment_{number:02}"
    match = re.fullmatch(r"(sl_sc\d+)(_intro|_outro)?", stem)
    return match[1] if match else None


def ffmpeg():
    found = shutil.which("ffmpeg")
    if not found:
        places = glob.glob(os.path.expandvars(
            r"%LOCALAPPDATA%\Microsoft\WinGet\Packages\Gyan.FFmpeg*\*\bin\ffmpeg.exe"))
        found = places[0] if places else None
    return found


def russian_sound(name):
    """The PS3 movie's Russian voice as 32000 Hz samples, or None if not at hand.

    Kept once read, so the PS3 game is only needed the first time.
    """
    kept = CACHE / "movies" / f"{name}.raw"
    if kept.is_file():
        return kept
    movie = PS3_MOVIES / f"{name}.bik"
    program = ffmpeg()
    if not movie.is_file() or not program:
        return None
    kept.parent.mkdir(parents=True, exist_ok=True)
    partial = kept.with_suffix(".part")
    # Track 16 of the sound tracks is Russian (15 is Polish).
    subprocess.run([program, "-v", "error", "-y", "-i", str(movie), "-map", "0:a:16",
                    "-ac", "1", "-ar", "32000", "-f", "s16le", str(partial)], check=True,
                   creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    partial.replace(kept)
    return kept


def russian_packets(name, counts):
    """Sound packets, one per video frame, holding `counts` blocks each."""
    sound = russian_sound(name)
    if sound is None:
        return None
    program = ROOT / "build" / "binkenc.exe"
    build_encoder(Path(__file__).with_name("binkenc.cpp"), program)
    listing = CACHE / "movies" / f"{name}.counts"
    result = CACHE / "movies" / f"{name}.packets"
    listing.write_text("\n".join(map(str, counts)))
    subprocess.run([str(program), str(sound), str(listing), str(result), str(BINK_GAIN)],
                   check=True, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    data, packets, at = result.read_bytes(), [], 0
    listing.unlink()
    result.unlink()
    while at < len(data):
        size = struct.unpack_from("<I", data, at)[0]
        packets.append(data[at + 4:at + 4 + size])
        at += 4 + size
    return packets


def movie_tracks(source, target, slot=SLOT_TRACK, english=6):
    """Copies a cutscene, replacing the taken-over language's voice track.

    It gets the Russian voice, or the English one where that is not to be had.
    A Bink file is a header, a table of where each frame starts, and the frames;
    a frame is each sound track's packet (size first) followed by the picture.
    Returns "russian", "english", or None if the movie has no such tracks.
    """
    data = Path(source).read_bytes()
    frames, = struct.unpack_from("<I", data, 8)
    count, = struct.unpack_from("<I", data, 0x28)
    if data[:3] not in (b"BIK", b"KB2") or not 0 < count <= 32:
        return None
    for at in (0x2C, 0x30):  # newer files have one extra word here
        ids = struct.unpack_from(f"<{count}I", data, at + count * 8)
        offsets = struct.unpack_from(f"<{frames + 1}I", data, at + count * 12)
        if (offsets[0] & ~1) == at + count * 12 + (frames + 1) * 4:
            break
    else:
        return None
    if slot not in ids or english not in ids:
        return None
    taken, given = ids.index(slot), ids.index(english)

    split = []  # per frame: each track's packet, then the picture
    for number in range(frames):
        start, end = offsets[number] & ~1, offsets[number + 1] & ~1
        packets, cursor = [], start
        for _ in range(count):
            size = 4 + struct.unpack_from("<I", data, cursor)[0]
            packets.append(data[cursor:cursor + size])
            cursor += size
        split.append((packets, data[cursor:end]))

    voice = None
    name = ps3_name(source)
    if name:
        # A packet starts with the size of what it decodes to: 960 stereo samples a block.
        counts = [struct.unpack_from("<I", packets[given], 4)[0] // 3840
                  if len(packets[given]) > 4 else 0 for packets, _ in split]
        made = russian_packets(name, counts)
        if made:
            voice = [struct.pack("<I", len(p)) + p for p in made]

    out = bytearray(data[:offsets[0] & ~1])
    table, largest, longest = [], 0, 0
    for number, (packets, picture) in enumerate(split):
        packets[taken] = voice[number] if voice else packets[given]
        longest = max(longest, len(packets[taken]) - 4)
        frame = b"".join(packets) + picture
        frame += bytes(-len(frame) % 2)  # bit 0 of an offset marks a key frame
        table.append(len(out) | (offsets[number] & 1))
        out += frame
        largest = max(largest, len(frame))
    table.append(len(out) | (offsets[frames] & 1))
    struct.pack_into(f"<{frames + 1}I", out, at + count * 12, *table)
    struct.pack_into("<I", out, 4, len(out) - 8)
    struct.pack_into("<I", out, 0x0C, largest)
    # The most a packet of this track decodes to, as the header records it.
    was, = struct.unpack_from("<I", data, at + given * 4)
    struct.pack_into("<I", out, at + taken * 4, max(was, longest))
    Path(target).write_bytes(out)
    return "russian" if voice else "english"


if __name__ == "__main__":
    prepare()
