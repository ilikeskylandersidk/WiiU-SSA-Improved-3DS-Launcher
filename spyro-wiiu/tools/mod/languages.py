"""Builds the translation mod the game runs with, holding only the chosen languages.

    languages.cmd                      a window with a tick box per language
    languages.py --set french,german   the same without a window (English is implied)
    languages.py --rebuild             again, with the languages chosen last time

Source: the downloaded mod in reference\\ssa_translation_mod, which is only read.
Result: mods\\ssa-translation (git-ignored), which the game lays over its own
files. The game dump in game\\ is never written to.
"""
import argparse
import os
import re
import shutil
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from iga import Archive  # noqa: E402
import buttons  # noqa: E402
import dub  # noqa: E402
import russian as cyrillic  # noqa: E402
import title  # noqa: E402
import touch  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "reference" / "ssa_translation_mod"
TARGET = ROOT / "mods" / "ssa-translation"
EXTRA = ["danish", "dutch", "finnish", "french", "german", "italian", "norwegian",
         "spanish", "swedish"]
# What can be ticked. Russian is not one of the game's languages: it goes in a
# folder of its own that borrows Danish's place while it is chosen (mod.cpp).
CHOICES = EXTRA + ["russian"]


def choose(wanted):
    """The ticked languages in order."""
    return [name for name in CHOICES if name in wanted]


def language_of(name):
    """The language an archive entry belongs to, or None if every language needs it."""
    name = name.replace("\\", "/").lower()
    name = re.sub(r"/0x[0-9a-f]{8}\..*$", "", name)  # the built file's own suffix
    base = name.rsplit("/", 1)[-1]
    for language in ["english"] + EXTRA:
        if (f"/{language}/" in f"/{name}" or base == f"{language}.pak"
                or base == f"controller_ssa_{language}.png"):
            return language
    return None


def game_content():
    found = sorted((ROOT / "game" / "extracted").glob("*/content"))
    if not found:
        raise SystemExit(f"no extracted game under {ROOT / 'game' / 'extracted'}")
    return found[0]


def picture_size(movie):
    with open(movie, "rb") as f:
        header = f.read(0x1C)
    return struct.unpack_from("<II", header, 0x14)


def link_or_copy(source, target):
    # A hard link takes no extra disk space; the game only reads these files.
    try:
        os.link(source, target)
    except OSError:
        shutil.copy2(source, target)


def installed():
    record = TARGET / "languages.txt"
    if not record.is_file():
        return []
    words = record.read_text().split()
    # Before "v2", Russian was recorded along with the Danish button it used.
    if "v2" not in words and "russian" in words and dub.SLOT in words:
        words.remove(dub.SLOT)
    return [word for word in words if word in CHOICES]


def pack(content, base, staging, wanted, russian, say):
    """Writes the mod's files for `wanted` into `staging`.

    With `russian`, only the files that differ while Russian is chosen.
    """
    files = sorted(p for p in content.rglob("*") if p.is_file())
    for number, source in enumerate(files, 1):
        relative = source.relative_to(content)
        target = staging / relative
        if number % 20 == 1:
            say(f"{'Russian ' if russian else ''}{number}/{len(files)}  {relative.as_posix()}")
        if source.suffix.lower() == ".mov":
            # English needs no movie of the mod's: the game's own carry it.
            # Other languages get the mod's cutscenes where the picture is as
            # large as the game's own; smaller ones are never used.
            original = base / relative
            if len(wanted) == 1 or (original.is_file()
                                    and picture_size(source) != picture_size(original)):
                continue
            target.parent.mkdir(parents=True, exist_ok=True)
            if russian:
                dub.movie_tracks(source, target)
            else:
                link_or_copy(source, target)
            continue
        if source.suffix.lower() not in (".arc", ".bld"):
            if not russian:
                target.parent.mkdir(parents=True, exist_ok=True)
                link_or_copy(source, target)
            continue
        archive = Archive(source)
        try:
            keep = [i for i, name in enumerate(archive.names)
                    if language_of(name) in (None, *wanted)]
            changed = dub.changes(archive) if russian else {}
            own = bool(changed)
            if relative.as_posix().lower() == title.ARCHIVE:
                for entry, data in title.changes(archive).items():
                    # Patched first: the added letters move what follows them.
                    if russian and cyrillic.available():
                        data = cyrillic.add_letters(data)
                    changed[entry] = data
                    own = True
            if russian and not own:
                continue
            target.parent.mkdir(parents=True, exist_ok=True)
            if changed:
                archive.write(target, keep, changed)
            elif len(keep) == len(archive.names):
                link_or_copy(source, target)
            elif keep:
                archive.write(target, keep)
        finally:
            archive.close()
    # The mod's own files stay in reference\\, so no backup is needed here.
    buttons.apply(staging, say=say)
    if (staging / touch.ARCHIVE).is_file():
        touch.apply(staging, say=say)


def build(extras, say=print):
    content = SOURCE / "content"
    if not content.is_dir():
        raise SystemExit(f"the mod is not at {SOURCE}: put it back there to change languages")
    russian = "russian" in extras
    languages = [name for name in extras if name != "russian"]
    wanted = {"english", *languages}
    if russian:
        dub.prepare(say)
    base = game_content()

    TARGET.mkdir(parents=True, exist_ok=True)
    finals = [TARGET / "content", TARGET / "russian"]
    stagings = [TARGET / "content.new", TARGET / "russian.new"]
    for staging in stagings:
        shutil.rmtree(staging, ignore_errors=True)
    try:
        pack(content, base, stagings[0], wanted, False, say)
        if russian:
            pack(content, base, stagings[1], {*wanted, dub.SLOT}, True, say)
        for final, staging in zip(finals, stagings):
            old = final.with_name(final.name + ".old")
            shutil.rmtree(old, ignore_errors=True)
            if final.exists():
                final.rename(old)  # fails while the game has a file open
            if staging.exists():
                staging.rename(final)
            shutil.rmtree(old, ignore_errors=True)
        # Backups of an earlier swap belong to the files just replaced.
        shutil.rmtree(buttons.BACKUP, ignore_errors=True)
    except PermissionError as error:
        for staging in stagings:
            shutil.rmtree(staging, ignore_errors=True)
        raise SystemExit(f"a file is in use (close the game and try again): {error}")

    shutil.copy2(SOURCE / "patches.txt", TARGET / "patches.txt")
    (TARGET / "languages.txt").write_text(" ".join(["v2", "english", *extras]) + "\n")
    say("done: English" + "".join(f", {name.title()}" for name in extras))


def window():
    import threading
    import tkinter
    from tkinter import ttk

    top = tkinter.Tk()
    top.title("SSAPort languages")
    top.resizable(False, False)
    frame = ttk.Frame(top, padding=16)
    frame.grid()
    ttk.Label(frame, text="Tick the languages to install, then press Apply.\n"
                          "Close the game first.").grid(sticky="w", pady=(0, 8))
    ttk.Checkbutton(frame, text="English (always installed)", state="disabled",
                    variable=tkinter.BooleanVar(value=True)).grid(sticky="w")
    now = installed()
    boxes = {}
    for name in CHOICES:
        boxes[name] = tkinter.BooleanVar(value=name in now)
        label = "Russian voices and text" if name == "russian" else name.title()
        ttk.Checkbutton(frame, text=label, variable=boxes[name]).grid(sticky="w")

    status = tkinter.StringVar()
    ttk.Label(frame, textvariable=status, width=52).grid(sticky="w", pady=8)
    button = ttk.Button(frame, text="Apply")
    button.grid(sticky="e")
    state = {"text": "", "running": False}

    def work(extras):
        try:
            build(extras, lambda text: state.update(text=text))
        except BaseException as error:  # shown in the window, not lost in a thread
            state["text"] = f"failed: {error}"
        state["running"] = False

    def poll():
        status.set(state["text"][:110])
        if state["running"]:
            top.after(200, poll)
        else:
            button.state(["!disabled"])

    def apply():
        button.state(["disabled"])
        state["running"] = True
        threading.Thread(target=work, args=([n for n in CHOICES if boxes[n].get()],),
                         daemon=True).start()
        poll()

    button.configure(command=apply)
    top.protocol("WM_DELETE_WINDOW",
                 lambda: None if state["running"] else top.destroy())
    top.mainloop()


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--set", metavar="LIST", help="extra languages, comma separated; "
                        "an empty string means English only")
    parser.add_argument("--rebuild", action="store_true")
    args = parser.parse_args()
    if args.rebuild:
        build(installed())
    elif args.set is not None:
        extras = [w for w in args.set.lower().replace(" ", "").split(",") if w and w != "english"]
        unknown = [w for w in extras if w not in CHOICES]
        if unknown:
            raise SystemExit(f"unknown language: {', '.join(unknown)}")
        build(choose(extras))
    else:
        window()


if __name__ == "__main__":
    main()
