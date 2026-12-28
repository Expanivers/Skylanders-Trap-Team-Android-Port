import struct, sys
sys.path.insert(0, "C:/TrapPort/tools")
from portraits import png
def tga(path):
    d = open(path, "rb").read()
    w, h, bpp, desc = struct.unpack("<HHBB", d[12:18]); n = bpp // 8; o = 18 + d[0]
    out = bytearray(w * h * 4)
    for y in range(h):
        sy = y if desc & 0x20 else h - 1 - y
        row = d[o + sy * w * n:o + (sy + 1) * w * n]
        for x in range(w):
            b, g, r = row[x * n:x * n + 3]; a = row[x * n + 3] if n == 4 else 255
            out[(y * w + x) * 4:(y * w + x) * 4 + 4] = bytes((r, g, b, a))
    return w, h, out
if __name__ == "__main__":
    for f in sys.argv[1:]:
        w, h, p = tga("C:/TrapPort/game/meta/" + f + ".tga"); png("C:/TrapPort/run/" + f + ".png", w, h, bytes(p)); print(f, w, h)
