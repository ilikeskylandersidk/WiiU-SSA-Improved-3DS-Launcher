"""Extract a Cemu ZArchive (.wua) file.

Usage:
    py -I tools/wua_extract.py <archive.wua> <output folder> [--all]

By default, leftovers from the original decryption (encrypted *.app / *.h3
files, the CDecrypt tool and its DLLs) are skipped because the game already
contains decrypted copies of everything. Pass --all to extract them too.

Requires: py -m pip install zstandard
"""
import os
import struct
import sys

import zstandard

BLOCK = 0x10000          # ZArchive stores data in 64 KiB blocks
BLOCKS_PER_RECORD = 16   # one offset record describes 16 blocks
MAGIC = 0x169F52D6

LEFTOVER_EXT = (".app", ".h3", ".dll", ".exe", ".zip")


class ZArchive:
    def __init__(self, path):
        self.f = open(path, "rb")
        self.f.seek(0, 2)
        total = self.f.tell()
        self.f.seek(total - 144)
        foot = self.f.read(144)
        secs = [struct.unpack(">QQ", foot[i * 16:i * 16 + 16]) for i in range(6)]
        _version, magic = struct.unpack(">II", foot[136:144])
        if magic != MAGIC:
            raise ValueError("not a ZArchive (.wua) file")
        self.data_off = secs[0][0]
        self.records = self._read(*secs[1])
        self.names = self._read(*secs[2])
        self.tree = self._read(*secs[3])
        self.dctx = zstandard.ZstdDecompressor()
        self._cache_idx, self._cache = -1, b""

    def _read(self, off, size):
        self.f.seek(off)
        return self.f.read(size)

    def _name(self, off):
        if off >= len(self.names):
            return ""
        n = self.names[off]
        if n & 0x80:
            n = (n & 0x7F) | (self.names[off + 1] << 7)
            off += 2
        else:
            off += 1
        return self.names[off:off + n].decode("utf-8")

    def entry(self, i):
        a, b, c, d = struct.unpack(">IIII", self.tree[i * 16:i * 16 + 16])
        name = self._name(a & 0x7FFFFFFF)
        if a & 0x80000000:  # file
            return name, True, b | ((d & 0xFFFF) << 32), c | ((d >> 16) << 32)
        return name, False, b, c  # dir: first child index, child count

    def walk(self, i=0, prefix=""):
        name, is_file, x, y = self.entry(i)
        if is_file:
            yield prefix + name, x, y
            return
        p = prefix + name + "/" if i != 0 else ""
        for k in range(x, x + y):
            yield from self.walk(k, p)

    def _block(self, idx):
        if idx == self._cache_idx:
            return self._cache
        rec = idx // BLOCKS_PER_RECORD
        base = struct.unpack_from(">Q", self.records, rec * 40)[0]
        sizes = struct.unpack_from(">16H", self.records, rec * 40 + 8)
        sub = idx % BLOCKS_PER_RECORD
        off = base + sum(s + 1 for s in sizes[:sub])
        size = sizes[sub] + 1
        raw = self._read(self.data_off + off, size)
        data = raw if size == BLOCK else self.dctx.decompress(raw, max_output_size=BLOCK)
        self._cache_idx, self._cache = idx, data
        return data

    def extract(self, offset, size, out):
        pos, end = offset, offset + size
        while pos < end:
            blk = self._block(pos // BLOCK)
            start = pos % BLOCK
            chunk = blk[start:start + min(BLOCK - start, end - pos)]
            out.write(chunk)
            pos += len(chunk)


def main():
    args = [a for a in sys.argv[1:] if a != "--all"]
    keep_all = "--all" in sys.argv
    if len(args) != 2:
        print(__doc__)
        sys.exit(1)
    arc = ZArchive(args[0])
    out_root = os.path.abspath(args[1])
    files = list(arc.walk())
    done_bytes, skipped = 0, 0
    total = sum(s for _, _, s in files)
    for path, off, size in files:
        top_level = path.count("/") == 1
        if not keep_all and top_level and path.lower().endswith(LEFTOVER_EXT):
            skipped += 1
            continue
        dest = os.path.abspath(os.path.join(out_root, *path.split("/")))
        if not dest.startswith(out_root + os.sep):
            raise ValueError(f"unsafe path in archive: {path}")
        os.makedirs(os.path.dirname(dest), exist_ok=True)
        with open(dest, "wb") as fo:
            arc.extract(off, size, fo)
        done_bytes += size
        if size > 50_000_000:
            print(f"  {path} ({size / 1e6:.0f} MB)", flush=True)
    print(f"Done: extracted {len(files) - skipped} files "
          f"({done_bytes / 1e9:.2f} GB), skipped {skipped} leftover files.")


if __name__ == "__main__":
    main()
