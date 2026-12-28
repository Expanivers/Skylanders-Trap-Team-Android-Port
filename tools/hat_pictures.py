#!/usr/bin/env python3
"""Makes gen/hats.bin and gen/hats.c: the pictures of the hats of the user's own game for the figure editor.
usage: hat_pictures.py [--out FOLDER] [--sheet FILE.png]   (needs the game content in C:/TrapPort/game)

hats.bin: zlib( for every hat: SIZE x SIZE RGBA ). The ids are those on the figures, see hat_id().
The game has good flat pictures only of some hats that its shop sells (misc/StoreItem_Hat_<number>); it shows all others
as models, so their pictures are drawn here from the models in outfit/Hat_<number>.bld (--models: all of them)."""
import glob, math, os, re, struct, sys, zlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from iga import Archive
from portraits import Igz, fit, picture, sheet

CONTENT = "C:/TrapPort/game/content/"
SIZE, DRAW = 128, 256


def hat_id(number):  # number in the file names -> id on the figure
    # 'Portal - Save - Get/Set Portal Param Total Value' and 'Portal - Minion - Outfit - Do Outfit Load' in global.bld:
    # the file's number + 1 up to 96, above that the number itself. (Number 96 cannot be stored; there is no such file.)
    return number + 1 if number < 96 else number


def u32(d, o):
    return struct.unpack(">I", d[o:o + 4])[0]


def shop(number):  # the shop's picture; the older hats have one of 85 x 85, too small to be used
    base = CONTENT + "misc/StoreItem_Hat_%03d" % number
    for path in (base + ".arc", base + ".bld"):
        if not os.path.exists(path):
            continue
        a = Archive(path)
        for n in a.names():
            if n.endswith(".pak"):
                continue
            for im in Igz(a.read(n)).images():
                if im[:2] == (341, 341):
                    return im
    return None


def half(v):
    e, m = v >> 10 & 31, v & 1023
    return (-1 if v >> 15 else 1) * (m / 1024 * 2.0 ** -14 if e == 0 else (1 + m / 1024) * 2.0 ** (e - 15))


def model(path):  # -> [(positions, texture coordinates, colours, triangles, texture, tint)]
    z = Igz(Archive(path).read("level.bld"))
    d, kinds, parts = z.d, {o: t for t, o in z.objects}, []
    images = {o: im for (t, o), im in zip([x for x in z.objects if x[0] == "igImage2"], z.images())}
    lists = [o for t, o in z.objects if t == "igCachedAttrList"]
    for t, o in z.objects:
        if t != "Drawable":
            continue
        material, geometry = z.at(u32(d, o + 8)), z.at(u32(d, o + 12))
        if kinds.get(geometry) != "igGeometryAttr":
            continue
        vb, ib = z.at(u32(d, geometry + 0x10)), z.at(u32(d, geometry + 0x14))
        vf = min(k for k, v in kinds.items() if v == "igVertexFormat" and k > vb)
        stride, count = u32(d, vf + 8), u32(d, vb + 8)
        where = {}
        e = z.at(u32(d, vf + 16))
        while d[e] != 0x2C:  # type, stream, -, -, use, index, -, -, offset
            where.setdefault((d[e + 4], d[e + 5]), (d[e], struct.unpack(">H", d[e + 8:e + 10])[0]))
            e += 12
        v, i = z.at(z.memory[u32(d, vb + 0x14)][1]), z.at(z.memory[u32(d, ib + 0x14)][1])
        index = struct.unpack(">%dH" % u32(d, ib + 8), d[i:i + 2 * u32(d, ib + 8)])
        pos = [struct.unpack(">3f", d[v + k * stride + where[0, 0][1]:][:12]) for k in range(count)]
        uv = [(0.0, 0.0)] * count
        if (5, 0) in where:
            kind, at = where[5, 0]
            uv = [struct.unpack(">2f", d[v + k * stride + at:][:8]) if kind == 1 else tuple(half(h) for h in struct.unpack(">2H", d[v + k * stride + at:][:4])) for k in range(count)]
        col = [tuple(d[v + k * stride + where[4, 0][1]:][:4]) for k in range(count)] if (4, 0) in where else [(255,) * 4] * count
        texture, tint = None, (1.0, 1.0, 1.0, 1.0)
        first = min((k for k in lists if k > material), default=None)
        if first:
            n, p = u32(d, first + 8), z.at(u32(d, first + 16))
            for a in (z.at(q) for q in struct.unpack(">%dI" % n, d[p:p + 4 * n])):
                if kinds.get(a) == "tfbTextureBindAttr" and struct.unpack(">H", d[a + 8:a + 10])[0] == 0:
                    im = z.at(u32(d, z.at(u32(d, a + 16)) + 0x30))
                    texture = images.get(im)
                if kinds.get(a) == "igColorAttr":
                    tint = struct.unpack(">4f", d[a + 16:a + 32])
        parts.append((pos, uv, col, [index[k:k + 3] for k in range(0, len(index) - 2, 3)], texture, tint))
    return parts


def draw(parts, n):  # a simple picture of the model, seen from the front, a little from the side and from above
    ay, ax = math.radians(28), math.radians(18)
    cy, sy, cx, sx = math.cos(ay), math.sin(ay), math.cos(ax), math.sin(ax)

    def turn(p):
        x, z = p[0] * cy + p[2] * sy, p[2] * cy - p[0] * sy
        return x, p[1] * cx - z * sx, z * cx + p[1] * sx
    turned = [[turn(p) for p in part[0]] for part in parts]
    used = [pts[i] for pts, part in zip(turned, parts) for tri in part[3] for i in tri]
    if not used:
        return None
    lo, hi = [min(p[k] for p in used) for k in (0, 1)], [max(p[k] for p in used) for k in (0, 1)]
    f = (n - 12) / max(hi[0] - lo[0], hi[1] - lo[1], 1e-6)
    ox, oy = n / 2 - (lo[0] + hi[0]) / 2 * f, n / 2 + (lo[1] + hi[1]) / 2 * f
    out, depth = bytearray(n * n * 4), [-1e30] * (n * n)
    for pts, (_, uv, col, tris, texture, tint) in zip(turned, parts):
        tw, th, tex = picture(texture) if texture else (1, 1, b"\xff" * 4)
        normal = {}
        for a, b, c in tris:  # by place, so that seams of the texture do not show
            p, q, r = pts[a], pts[b], pts[c]
            u, v = [q[k] - p[k] for k in range(3)], [r[k] - p[k] for k in range(3)]
            m = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
            for w in (p, q, r):
                s = normal.setdefault(w, [0.0, 0.0, 0.0])
                for k in range(3):
                    s[k] += m[k]
        light = {}
        for w, s in normal.items():
            l = math.sqrt(sum(k * k for k in s)) or 1.0
            light[w] = tuple(k / l for k in s)
        for a, b, c in tris:
            p, q, r = pts[a], pts[b], pts[c]
            X, Y = [ox + w[0] * f for w in (p, q, r)], [oy - w[1] * f for w in (p, q, r)]
            area = (X[1] - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (Y[1] - Y[0])
            if abs(area) < 1e-9:
                continue
            for y in range(max(0, math.ceil(min(Y) - 0.5)), min(n - 1, math.floor(max(Y) - 0.5)) + 1):
                for x in range(max(0, math.ceil(min(X) - 0.5)), min(n - 1, math.floor(max(X) - 0.5)) + 1):
                    px, py = x + 0.5, y + 0.5
                    k1 = ((px - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (py - Y[0])) / area
                    k2 = ((X[1] - X[0]) * (py - Y[0]) - (px - X[0]) * (Y[1] - Y[0])) / area
                    k0 = 1 - k1 - k2
                    if k0 < -1e-6 or k1 < -1e-6 or k2 < -1e-6:
                        continue
                    zz = k0 * p[2] + k1 * q[2] + k2 * r[2]
                    if zz <= depth[y * n + x]:
                        continue
                    tu, tv = (k0 * uv[a][k] + k1 * uv[b][k] + k2 * uv[c][k] for k in (0, 1))
                    t = ((th - 1 - int((tv % 1.0) * th) % th) * tw + int((tu % 1.0) * tw) % tw) * 4
                    if tex[t + 3] < 100:
                        continue
                    depth[y * n + x] = zz
                    nx, ny, nz = (k0 * light[p][k] + k1 * light[q][k] + k2 * light[r][k] for k in range(3))
                    s = abs(nz) * 0.45 + (nx * -0.4 + ny * 0.8 + nz * 0.45) * 0.4 * (1 if nz >= 0 else -1) + 0.45
                    o = (y * n + x) * 4
                    for k in range(3):
                        cc = (k0 * col[a][k] + k1 * col[b][k] + k2 * col[c][k]) / 255
                        out[o + k] = max(0, min(255, round(tex[t + k] * cc * tint[k] * s)))
                    out[o + 3] = 255
    return n, n, out


def one(job):
    kind, what = job
    pic = picture(what) if kind == "shop" else draw(model(what), DRAW)
    return fit(pic, SIZE) if pic and any(pic[2][3::4]) else None


def main():
    from multiprocessing import Pool
    jobs, ids = [], []
    for path in sorted(glob.glob(CONTENT + "outfit/Hat_*.bld")):
        number = int(re.search(r"Hat_(\d+)", path)[1])
        im = None if "--models" in sys.argv else shop(number)
        jobs.append(("shop", im) if im else ("model", path))
        ids.append(hat_id(number))
    with Pool(2) as pool:
        made = pool.map(one, jobs, 4)
    done = sorted((i, d) for i, d in zip(ids, made) if d)
    assert len({i for i, _ in done}) == len(done)
    print("without a picture:", [i for i, d in zip(ids, made) if not d], "from the shop:", sum(j[0] == "shop" for j in jobs))
    gen = sys.argv[sys.argv.index("--out") + 1] if "--out" in sys.argv else "C:/TrapPort/gen"
    blob = zlib.compress(b"".join(d for _, d in done), 9)
    open(gen + "/hats.bin", "wb").write(blob)
    with open(gen + "/hats.c", "w") as f:
        f.write("// made by tools/hat_pictures.py from the user's own game\n"
                "const unsigned char swap_hats[] = {\n#embed \"hats.bin\"\n};\n"
                "const unsigned swap_hats_size = sizeof swap_hats;\n"
                "const unsigned short swap_hat_ids[] = {%s};\n" % ", ".join(str(i) for i, _ in done) +
                "const unsigned swap_hat_count = %d, swap_hat_px = %d;\n" % (len(done), SIZE))
    print("%d pictures, %d KB" % (len(done), len(blob) // 1024))
    if "--sheet" in sys.argv:
        sheet(sys.argv[sys.argv.index("--sheet") + 1], [(str(i), d) for i, d in done], SIZE)


if __name__ == "__main__":
    main()
