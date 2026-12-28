#!/usr/bin/env python3
"""Lists and unpacks the containers of Trap Team (.bld and .arc, magic IGA\\x1A, version 11, little endian).
usage: iga.py list FILE | iga.py extract FILE OUTDIR [PATTERN]     (the format: docs/IGA.md)
As a module: load(path, pattern=None) -> {name: bytes}, Archive(path).read(name)"""
import fnmatch, lzma, os, struct, sys, zlib

BLOCK = 0x8000
MODES = {0: "stored", 1: "deflate", 2: "lzma"}


class Archive:
    def __init__(self, path):
        self.f = open(path, "rb")
        h = self.f.read(0x38)
        magic, version, toc, n, self.sector = struct.unpack("<4s4I", h[:20])
        if magic != b"IGA\x1a" or version != 11:
            raise ValueError("%s: not an IGA version 11 file" % path)
        large, medium, small = struct.unpack("<3I", h[0x1C:0x28])
        name_off, name_size, self.flags = struct.unpack("<QII", h[0x28:0x38])
        t = self.f.read(toc)
        p = 4 * n
        self.hashes = struct.unpack("<%dI" % n, t[:p])
        rows = [struct.unpack("<QII", t[p + 16 * i:p + 16 * i + 16]) for i in range(n)]
        p += 16 * n
        self.large = struct.unpack("<%dI" % large, t[p:p + 4 * large])
        p += 4 * large
        self.medium = struct.unpack("<%dH" % medium, t[p:p + 2 * medium])
        p += 2 * medium
        self.small = t[p:p + small]
        self.f.seek(name_off)
        names = self.f.read(name_size)
        self.entries, self.order = {}, []
        for i, (off, size, mode) in enumerate(rows):
            o = struct.unpack("<I", names[4 * i:4 * i + 4])[0]
            name = names[o:names.index(b"\0", o)].decode("latin1").replace("\\", "/")
            if name in self.entries:
                name += "#%d" % i
            self.entries[name] = (off & 0xFFFFFFFFFF, size, mode)
            self.order.append(name)

    def names(self):
        return self.order

    def read(self, name, limit=None):  # limit: only the first bytes, rounded up to blocks
        off, size, mode = self.entries[name]
        if mode == 0xFFFFFFFF:
            self.f.seek(off)
            return self.f.read(size if limit is None else min(size, limit))
        kind, first = mode >> 28, mode & 0x0FFFFFFF
        count = (size + BLOCK - 1) // BLOCK
        # the table is chosen by the plain size in sectors; its top bit says "compressed"
        if size > 0x7FFF * self.sector:
            table, top = self.large, 0x80000000
        elif size > 0x7F * self.sector:
            table, top = self.medium, 0x8000
        else:
            table, top = self.small, 0x80
        out = []
        for k in range(count):
            if limit is not None and k * BLOCK >= limit:
                break
            v, want = table[first + k], min(BLOCK, size - k * BLOCK)
            self.f.seek(off + (v & (top - 1)) * self.sector)
            if not v & top:
                part = self.f.read(want)
            elif kind == 1:
                n = struct.unpack("<H", self.f.read(2))[0]
                part = zlib.decompressobj(-15).decompress(self.f.read(n))
            elif kind == 2:
                n = struct.unpack("<H", self.f.read(2))[0]
                prop, dic = struct.unpack("<BI", self.f.read(5))
                flt = {"id": lzma.FILTER_LZMA1, "lc": prop % 9, "lp": prop // 9 % 5, "pb": prop // 45, "dict_size": max(dic, 4096)}
                part = lzma.LZMADecompressor(lzma.FORMAT_RAW, filters=[flt]).decompress(self.f.read(n), want)
            else:
                raise ValueError("%s: unknown mode %08X" % (name, mode))
            if len(part) != want:
                raise ValueError("%s: block %d has %d bytes instead of %d" % (name, k, len(part), want))
            out.append(part)
        return b"".join(out)

    def close(self):
        self.f.close()


def load(path, pattern=None):
    a = Archive(path)
    out = {n: a.read(n) for n in a.names() if pattern is None or fnmatch.fnmatchcase(n.lower(), pattern.lower())}
    a.close()
    return out


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in ("list", "extract") or (sys.argv[1] == "extract" and len(sys.argv) < 4):
        sys.exit(__doc__)
    a = Archive(sys.argv[2])
    if sys.argv[1] == "list":
        for n in a.names():
            off, size, mode = a.entries[n]
            print("%10d  %-8s %010X  %s" % (size, "stored" if mode == 0xFFFFFFFF else MODES.get(mode >> 28, hex(mode)), off, n))
        return
    out, pattern, count = os.path.abspath(sys.argv[3]), (sys.argv[4] if len(sys.argv) > 4 else "*").lower(), 0
    for n in a.names():
        if not fnmatch.fnmatchcase(n.lower(), pattern):
            continue
        # never outside of OUTDIR, whatever the name says
        parts = [p.replace(":", "_") for p in n.split("/") if p not in ("", ".", "..")]
        path = os.path.join(out, *parts)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(a.read(n))
        count += 1
    print("%d files" % count)


if __name__ == "__main__":
    main()
