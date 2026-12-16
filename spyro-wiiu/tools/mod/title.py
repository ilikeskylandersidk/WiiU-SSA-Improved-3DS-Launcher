"""Answers "No" to "Play with GamePad only (single player without a TV)?".

After Skyland Adventures is chosen, the title screen's script asks only if a
check passes, and otherwise goes on as "No" would, to the save slots. The check
is "not asked yet"; turning its "is not" (4) into "is" (1) means it never
passes. Battle Mode does not ask this question and is left alone.
"""
import struct

ARCHIVE = "level/title.bld"
SCRIPT = "level.bld"
SIZE = 25070220
# Where the check starts in the unpacked script.
CHECK = 0x1D8CC
CHECK_TYPE, COMPARATOR, IS_NOT, IS = 0x52, 0x20, 4, 1


def changes(archive):
    """The entries of the mod's Title.bld to replace, for Archive.write."""
    entry = next(i for i, name in enumerate(archive.names)
                 if name.replace("\\", "/").rsplit("/", 1)[-1].lower() == SCRIPT)
    data = bytearray(archive.read(entry))
    if (len(data) != SIZE or struct.unpack_from(">I", data, CHECK)[0] != CHECK_TYPE
            or struct.unpack_from(">I", data, CHECK + COMPARATOR)[0] != IS_NOT):
        raise SystemExit("the mod's Title.bld is not the expected version")
    struct.pack_into(">I", data, CHECK + COMPARATOR, IS)
    return {entry: bytes(data)}
