#!/usr/bin/env python3
"""Makes gen/portraits.bin and gen/portraits.c: the pictures of the collection screens of the user's own game for the
figure menu: figures, items, location packs, traps, villains. usage: portraits.py [--out FOLDER] [--sheet FILE.png]
(needs the game content in C:/TrapPort/game; the containers: tools/iga.py)

portraits.bin: zlib( for every picture: SIZE x SIZE RGBA ), first the plain figures, then the variants.
The game names its pictures <id>_<variant>_<name>.png, so the ids come from the names. Villains get 10000 + villain id,
because the bottom halves of SWAP Force have the ids 1000 to 1015 too."""
import os, re, struct, sys, zlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from iga import Archive

MISC = "C:/TrapPort/game/content/misc/"
GEN = "C:/TrapPort/gen"
SIZE, VILLAIN, PLAIN = 128, 10000, 0xFFFF
TYPO = {(2010, 9128): (2010, 9218)}  # the game's file name has two digits swapped
# (id, variant) as some figures carry it -> the variant whose picture shows the same toy
SAME = {(210, 0x3014): 0x3015, (212, 0x300D): 0x300E, (14, 0x3805): 0x3809, (113, 0x3805): 0x3801, (3004, 0x3805): 0x3801,
        (214, 0x3000): 0x3001, (216, 0x3000): 0x3004, (216, 0x3013): 0x3012, (218, 0x3000): 0x3018, (219, 0x3000): 0x3015}


def find():  # -> [((id, variant), archive, entry)] of all pictures in the order of the output
    found = {}
    for arc, pat in (("UI_Collection_Champions.arc", r"/(\d+)_(\d+)_[^/]*\.png/"), ("ui_collection_traps.arc", r"/(\d+)_(\d+)\.png/"),
                     ("ui_villainvault_stream.arc", r"/(\d+)_villaincaptured\.png/")):
        for n in Archive(MISC + arc).names():
            m = re.search(pat, n)
            if m:
                key = (int(m[1]), int(m[2])) if m.lastindex == 2 else (VILLAIN + int(m[1]), 0)
                found[TYPO.get(key, key)] = (arc, n)
    # the lowest variant of an id is its plain figure
    low = {}
    for i, v in found:
        low[i] = min(v, low.get(i, v))
    for (i, v), w in SAME.items():
        found.setdefault((i, v), found[i, w])
    plain = [((i, PLAIN),) + found[i, v] for i, v in sorted(low.items())]
    return plain + [((i, v),) + f for (i, v), f in sorted(found.items()) if found[i, low[i]] != f]


def __getattr__(name):  # FIG: the ids of the plain figures in the order of portraits.bin
    if name == "FIG":
        return [i for (i, v), _, _ in find() if v == PLAIN]
    raise AttributeError(name)


class Igz:  # an object file of the engine, version 8, big endian
    def __init__(self, d):
        if d[:8] != b"IGZ\x01\0\0\0\x08":
            raise ValueError("not an IGZ version 8 file")
        self.d, self.sections, fix = d, [], {}
        k = 0x14
        while True:
            _, off, size, _ = struct.unpack(">4I", d[k:k + 16])
            if not off:
                break
            self.sections.append((off, size))
            k += 16
        q = self.sections.pop(0)[0]
        for _ in range(struct.unpack(">I", d[16:20])[0]):
            tag, count, size, head = struct.unpack(">4s3I", d[q:q + 16])
            fix[tag[::-1]] = (count, d[q + head:q + size])
            q += size
        words = lambda t: struct.unpack(">%dI" % (2 * fix[t][0]), fix[t][1][:8 * fix[t][0]]) if t in fix else ()
        self.types = [t.decode() for t in fix[b"TMET"][1].split(b"\0") if t]
        self.external = words(b"EXID")[::2]  # hashes of the names of things outside, here the pixel formats
        m = words(b"TMHN")
        self.memory = [(a & 0x7FFFFFF, b) for a, b in zip(m[::2], m[1::2])]  # size, pointer
        self.objects = []
        count, code = fix[b"RVTB"]
        p = v = shift = 0
        for nib in (x for b in code for x in (b & 15, b >> 4)):  # distances: 3 bits per nibble, the 4th: goes on
            v |= (nib & 7) << shift
            shift += 3
            if nib & 8:
                continue
            p += v * 4 + 4
            v = shift = 0
            o = self.at(p)
            self.objects.append((self.types[struct.unpack(">I", d[o:o + 4])[0]], o))
            if len(self.objects) == count:
                break

    def at(self, p):  # pointer (section << 27 | offset) -> position in the file
        return self.sections[p >> 27][0] + (p & 0x7FFFFFF)

    def images(self):  # -> [(width, height, format hash, texels)]
        out = []
        for t, o in self.objects:
            if t == "igImage2":
                w, h = struct.unpack(">2H", self.d[o + 0x30:o + 0x34])
                fmt, mem = (struct.unpack(">I", self.d[o + k:o + k + 4])[0] for k in (0x3C, 0x48))
                size, p = self.memory[mem]
                out.append((w, h, self.external[fmt & 0xFFFF], self.d[self.at(p):self.at(p) + size]))
        return out


def tiled(x, y, pitch, size):  # byte offset of a block of 8 or 16 bytes, 1D_TILED_THIN1
    return (x // 8 + pitch // 8 * (y // 8)) * 64 * size + element(x, y, size) * size


def macro_tiled(x, y, pitch, size):  # the same, 2D_TILED_THIN1
    b = lambda v, i: v >> i & 1
    bank = (b(y, 5) ^ b(x, 3)) | (b(y, 4) ^ b(x, 4)) << 1
    o = element(x, y, size) * size + (x // 32 + pitch // 32 * (y // 16)) * 64 * size
    return bank << 9 | (b(y, 3) ^ b(x, 3)) << 8 | o & 255 | (o & ~255) << 3


def element(x, y, size):  # place of a block among the 64 of its tile
    b = lambda v, i: v >> i & 1
    first = b(y, 0) | b(x, 0) << 1 if size == 16 else b(x, 0) | b(y, 0) << 1
    return first | b(x, 1) << 2 | b(x, 2) << 3 | b(y, 1) << 4 | b(y, 2) << 5


def bc1(block, always4=False):
    c0, c1, idx = struct.unpack("<HHI", block)
    rgb = lambda c: ((c >> 11) * 255 // 31, (c >> 5 & 63) * 255 // 63, (c & 31) * 255 // 31, 255)
    p, q = rgb(c0), rgb(c1)
    if c0 > c1 or always4:
        col = p, q, tuple((2 * i + j) // 3 for i, j in zip(p, q)), tuple((i + 2 * j) // 3 for i, j in zip(p, q))
    else:
        col = p, q, tuple((i + j) // 2 for i, j in zip(p, q)), (0, 0, 0, 0)
    return [col[idx >> 2 * i & 3] for i in range(16)]


def bc3(block):
    a0, a1 = block[0], block[1]
    bits = int.from_bytes(block[2:8], "little")
    al = [a0, a1] + ([((7 - i) * a0 + i * a1) // 7 for i in range(1, 7)] if a0 > a1 else [((5 - i) * a0 + i * a1) // 5 for i in range(1, 5)] + [0, 255])
    return [c[:3] + (al[bits >> 3 * i & 7],) for i, c in enumerate(bc1(block[8:16], True))]


FORMATS = {0x61455AC9: (8, bc1), 0x98CB2A65: (16, bc3)}  # the hashes of "dxt1_tile_cafe" and "dxt5_tile_cafe"


def picture(image):  # -> width, height, RGBA with the top line first
    w, h, fmt, d = image
    if fmt not in FORMATS:
        raise ValueError("pixel format %08X is neither BC1 nor BC3" % fmt)
    size, read = FORMATS[fmt]
    bw, bh = (w + 3) // 4, (h + 3) // 4
    where, pitch = tiled, (bw + 7) & ~7
    if bw >= 32 and bh >= 16:
        wide = (bw + 31) & ~31
        if len(d) >= wide * ((bh + 15) & ~15) * size:
            where, pitch = macro_tiled, wide
    px = bytearray(w * h * 4)
    for by in range(bh):
        for bx in range(bw):
            o = where(bx, by, pitch, size)
            for i, c in enumerate(read(d[o:o + size])):
                x, y = bx * 4 + i % 4, h - 1 - by * 4 - i // 4  # stored with the bottom line first
                if x < w and y >= 0:
                    px[(y * w + x) * 4:(y * w + x) * 4 + 4] = bytes(c)
    return w, h, px


def fit(pic, n):  # box filter weighted by alpha; the longer side becomes n, never larger than it was
    w, h, px = pic
    f = max(w, h, n) / n
    ox, oy = (n - w / f) / 2, (n - h / f) / 2
    out = bytearray(n * n * 4)

    def spans(size, off):
        r = []
        for t in range(n):
            a, b = max(0.0, (t - off) * f), min(float(size), (t + 1 - off) * f)
            r.append([(s, min(s + 1, b) - max(s, a)) for s in range(int(a), min(size, int(b - 1e-6) + 1))] if b - a > 1e-6 else [])
        return r
    xs = spans(w, ox)
    for y, sy in enumerate(spans(h, oy)):
        for x, sx in enumerate(xs):
            r = g = b = asum = 0.0
            for v, wy in sy:
                for u, wx in sx:
                    q = (v * w + u) * 4
                    a = px[q + 3] * wy * wx
                    asum += a
                    r += px[q] * a
                    g += px[q + 1] * a
                    b += px[q + 2] * a
            if asum:
                out[(y * n + x) * 4:(y * n + x) * 4 + 4] = bytes(min(255, round(v)) for v in (r / asum, g / asum, b / asum, asum / (f * f)))
    return bytes(out)


def png(path, w, h, rgba):
    raw = b"".join(b"\0" + rgba[y * w * 4:(y + 1) * w * 4] for y in range(h))
    ch = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" + ch(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) + ch(b"IDAT", zlib.compress(raw)) + ch(b"IEND", b""))


GLYPHS = dict(zip("0123456789ABCDEF ", (0x7B6F, 0x2C97, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7249, 0x7BEF, 0x7BCF, 0x7BED, 0x6BAE, 0x7927, 0x6B6E, 0x79E7, 0x79E4, 0)))


def sheet(path, pics, n, cols=14):  # pics: [(label, RGBA)]
    rows, ch = (len(pics) + cols - 1) // cols, n + 14
    w, out = cols * n, bytearray(b"\x30\x40\x60\xff" * (cols * n * rows * ch))
    for k, (label, d) in enumerate(pics):
        x0, y0 = k % cols * n, k // cols * ch
        for y in range(n):
            for x in range(n):
                s, o = (y * n + x) * 4, ((y0 + y) * w + x0 + x) * 4
                a = d[s + 3]
                for c in range(3):
                    out[o + c] = (d[s + c] * a + out[o + c] * (255 - a)) // 255
        for i, c in enumerate(label):
            for p in range(60):  # 3 x 5 dots, each 2 x 2
                x, y = p % 6, p // 6
                if GLYPHS[c] >> (14 - (y // 2 * 3 + x // 2)) & 1:
                    o = ((y0 + n + 2 + y) * w + x0 + 4 + i * 8 + x) * 4
                    out[o:o + 3] = b"\xff\xff\xff"
    png(path, w, rows * ch, bytes(out))


def one(job):
    return fit(picture(job[0]), job[1])


def decode(images, size):
    from multiprocessing import Pool
    with Pool(2) as pool:
        return pool.map(one, [(i, size) for i in images], 4)


def main():
    arcs, todo, index = {}, [], {}
    jobs = find()
    for _, arc, name in jobs:
        if (arc, name) not in index:
            if arc not in arcs:
                arcs[arc] = Archive(MISC + arc)
            index[arc, name] = len(todo)
            todo.append(Igz(arcs[arc].read(name)).images()[0])
    made = decode(todo, SIZE)
    done = [(key, made[index[arc, name]]) for key, arc, name in jobs]
    gen = sys.argv[sys.argv.index("--out") + 1] if "--out" in sys.argv else GEN
    blob = zlib.compress(b"".join(d for _, d in done), 9)
    open(gen + "/portraits.bin", "wb").write(blob)
    with open(gen + "/portraits.c", "w") as f:
        f.write("// made by tools/portraits.py from the user's own game\n"
                "const unsigned char swap_portraits[] = {\n#embed \"portraits.bin\"\n};\n"
                "const unsigned swap_portraits_size = sizeof swap_portraits;\n"
                "const unsigned short swap_portrait_ids[] = {%s};\n" % ", ".join(str(i[0]) for i, _ in done) +
                "const unsigned short swap_portrait_variants[] = {%s};\n" % ", ".join("0x%04X" % i[1] for i, _ in done) +
                "const unsigned swap_portrait_count = %d, swap_portrait_px = %d;\n" % (len(done), SIZE))
    print("%d pictures, %d KB" % (len(done), len(blob) // 1024))
    if "--sheet" in sys.argv:
        sheet(sys.argv[sys.argv.index("--sheet") + 1], [("%d" % i if v == PLAIN else "%d %04X" % (i, v), d) for (i, v), d in done], SIZE)


if __name__ == "__main__":
    main()
