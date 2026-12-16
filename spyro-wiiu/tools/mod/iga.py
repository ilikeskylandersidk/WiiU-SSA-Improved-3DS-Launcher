"""Reads and rewrites the game's IGA archives (version 8, little-endian).

Rewriting keeps each entry's stored bytes exactly as they are (no
recompression): it leaves entries out and rebuilds the index. A changed entry
is stored uncompressed.
"""
import struct
import zlib

HEADER = 0x34
BLOCK = 0x8000


class Archive:
    def __init__(self, path):
        self.path = path
        self.file = open(path, "rb")
        self.header = self.file.read(HEADER)
        if self.header[:4] != b"IGA\x1a" or struct.unpack_from("<I", self.header, 4)[0] != 8:
            raise ValueError(f"{path}: not a version 8 IGA archive")
        (_, toc, count, self.sector, _, _, names_at, names_size,
         large, medium, small, _) = struct.unpack_from("<12I", self.header, 4)
        index = self.file.read(toc)
        self.hashes = struct.unpack_from(f"<{count}I", index, 0)
        at = count * 4
        entries = [struct.unpack_from("<3I", index, at + i * 12) for i in range(count)]
        at += count * 12
        self.tables = []
        for n, code in ((large, "I"), (medium, "H"), (small, "B")):
            self.tables.append(struct.unpack_from(f"<{n}{code}", index, at))
            at += n * struct.calcsize(code)

        self.file.seek(names_at)
        names = self.file.read(names_size)
        starts = list(struct.unpack_from(f"<{count}I", names, 0))
        ends = sorted(starts + [names_size])
        # One name record per entry, kept byte for byte.
        self.records = [names[s:next(e for e in ends if e > s)] for s in starts]
        self.names = [r[:r.index(0)].decode("latin1") for r in self.records]
        self.entries = entries

    def close(self):
        self.file.close()

    def table_kind(self, size):
        if size <= 0x7F * self.sector:
            return 2
        return 1 if size <= 0x7FFF * self.sector else 0

    def blocks(self, i):
        """The block table slice of a compressed entry, its end marker included."""
        _, size, mode = self.entries[i]
        start = mode & 0x0FFFFFFF
        return self.tables[self.table_kind(size)][start:start + (size + BLOCK - 1) // BLOCK + 1]

    def stored_length(self, i):
        _, size, mode = self.entries[i]
        if mode == 0xFFFFFFFF:
            return size
        table = self.table_kind(size)
        flag = (0x80000000, 0x8000, 0x80)[table]
        return (self.blocks(i)[-1] & (flag - 1)) * self.sector

    def read(self, i):
        """An entry's contents (stored or deflate, which is all the mod uses)."""
        offset, size, mode = self.entries[i]
        if mode == 0xFFFFFFFF:
            self.file.seek(offset)
            return self.file.read(size)
        if mode >> 28 != 1:
            raise ValueError(f"{self.path}: entry {self.names[i]} is not deflate")
        flag = (0x80000000, 0x8000, 0x80)[self.table_kind(size)]
        out = bytearray()
        for block in self.blocks(i)[:-1]:
            self.file.seek(offset + (block & (flag - 1)) * self.sector)
            if block & flag:
                length = struct.unpack("<H", self.file.read(2))[0]
                out += zlib.decompress(self.file.read(length), -15)
            else:
                out += self.file.read(min(BLOCK, size - len(out)))
        return bytes(out)

    def write(self, path, keep, changed=None):
        """Writes a copy holding only the entries numbered in `keep` (in index order).

        `changed` maps an entry number to its new contents.
        """
        changed = changed or {}
        count = len(keep)
        tables = [[], [], []]
        modes = {}
        for i in keep:
            _, size, mode = self.entries[i]
            if mode == 0xFFFFFFFF or i in changed:
                modes[i] = 0xFFFFFFFF
                continue
            kind = self.table_kind(size)
            modes[i] = (mode & 0xF0000000) | len(tables[kind])
            tables[kind].extend(self.blocks(i))

        toc = count * 16 + 4 * len(tables[0]) + 2 * len(tables[1]) + len(tables[2])
        align = lambda n: (n + self.sector - 1) // self.sector * self.sector

        offsets = {}
        at = align(HEADER + toc)
        order = sorted(keep, key=lambda i: self.entries[i][0])
        for i in order:
            offsets[i] = at
            at = align(at + (len(changed[i]) if i in changed else self.stored_length(i)))
        names_at = at

        records = [self.records[i] for i in keep]
        position = count * 4
        starts = []
        for record in records:
            starts.append(position)
            position += len(record)
        names = struct.pack(f"<{count}I", *starts) + b"".join(records)

        divider = 0xFFFFFFFF // count
        hashes = [self.hashes[i] for i in keep]
        slop = max(abs(n - h // divider) for n, h in enumerate(hashes))

        header = bytearray(self.header)
        struct.pack_into("<I", header, 8, toc)
        struct.pack_into("<I", header, 12, count)
        struct.pack_into("<IIII", header, 20, divider, slop, names_at, len(names))
        struct.pack_into("<III", header, 36, len(tables[0]), len(tables[1]), len(tables[2]))

        with open(path, "wb") as out:
            out.write(header)
            out.write(struct.pack(f"<{count}I", *hashes))
            for i in keep:
                size = len(changed[i]) if i in changed else self.entries[i][1]
                out.write(struct.pack("<3I", offsets[i], size, modes[i]))
            for table, code in zip(tables, "IHB"):
                out.write(struct.pack(f"<{len(table)}{code}", *table))
            for i in order:
                out.write(bytes(offsets[i] - out.tell()))
                if i in changed:
                    out.write(changed[i])
                    continue
                self.file.seek(self.entries[i][0])
                left = self.stored_length(i)
                while left:
                    chunk = self.file.read(min(left, 1 << 22))
                    if not chunk:
                        raise ValueError(f"{self.path}: entry {self.names[i]} is cut short")
                    out.write(chunk)
                    left -= len(chunk)
            out.write(bytes(names_at - out.tell()))
            out.write(names)
