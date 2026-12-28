#!/usr/bin/env python3
"""Reads the object files (IGZ version 8) inside .bld containers with the class descriptions of the executable.
usage: an_igz.py FILE.bld types                 number of objects of each class
       an_igz.py FILE.bld names REGEX [CLASS]   named objects
       an_igz.py FILE.bld show OFFSET|NAME [DEPTH]   one object and what hangs on it
       an_igz.py FILE.bld users OFFSET|NAME     objects that point to it
FILE may be given relative to game/content. Offsets are positions in the unpacked file."""
import bisect, collections, glob, os, re, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import an_meta, iga

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
M = an_meta.load()
BY = {}
for k, v in M.items():
    BY.setdefault(v["name"], k)
    BY.setdefault(k.split("::")[-1], k)
F = {}


def fields(t):
    if t not in F:
        F[t] = sorted([f[:3] for f in an_meta.fields(M, BY.get(t)) if f[0] and "Static" not in f[2] and "Property" not in f[2]]) if t in BY else []
    return F[t]


def path(p):
    if os.path.exists(p):
        return p
    for b in ("game/update/content", "game/content"):
        for q in (p, "*/" + p):
            r = glob.glob(os.path.join(ROOT, b, q))
            if r:
                return r[0]
    raise SystemExit("no " + p)


class Igz:
    def __init__(self, d):
        self.d = d
        u = lambda o: struct.unpack_from(">I", d, o)[0]
        self.u = u
        assert d[:4] == b"IGZ\1" and u(4) == 8, d[:8]
        secs = []
        o = 0x14
        while u(o + 4) or u(o + 8):
            secs.append((u(o + 4), u(o + 8), self.s(0x224 + u(o))))
            o += 16
        self.secs = secs[1:]
        o = secs[0][0]
        self.types, self.strings, self.exid, self.exnm = [], [], [], []
        raw = {}
        for _ in range(u(0x10)):
            m, n, size, h = d[o:o + 4], u(o + 4), u(o + 8), u(o + 12)
            raw[m] = (n, o + h, size - h)
            if m in (b"TEMT", b"RTST"):
                p, l = o + h, []
                for _ in range(n):
                    e = d.index(b"\0", p)
                    l.append(d[p:e].decode("latin1"))
                    p = e + 1
                    p += (p & 1)
                if m == b"TEMT":
                    self.types = l
                else:
                    self.strings = l
            elif m == b"DIXE":
                self.exid = [(u(o + h + 8 * i), u(o + h + 8 * i + 4)) for i in range(n)]
            elif m == b"MNXE":
                self.exnm = [(u(o + h + 8 * i), u(o + h + 8 * i + 4)) for i in range(n)]
            o += size
        self.objs = {p: self.types[u(p)] for p in self.ints(raw.get(b"BTVR")) if u(p) < len(self.types)}
        self.kind = {}
        for m, k in ((b"SFOR", "ptr"), (b"RTSR", "str"), (b"TTSR", "tstr"), (b"DNHR", "hnd"), (b"XENR", "nex"), (b"TXER", "ext"), (b"DIPR", "pid"), (b"NHMR", "mem")):
            for p in self.ints(raw.get(m)):
                self.kind[p] = k
        self.kind = {p: k for p, k in self.kind.items() if 0 < p < len(d) - 3}
        self.raw = raw
        self.order = sorted(self.objs)

    def s(self, o):
        e = self.d.find(b"\0", o)
        return self.d[o:e].decode("latin1")

    def at(self, v):  # section and offset -> position
        i, o = v >> 27, v & 0x7FFFFFF
        return self.secs[i][0] + o if i < len(self.secs) else 0

    def ints(self, r):
        if not r:
            return []
        n, o, _ = r
        d, out, prev, k = self.d, [], 0, 0
        base = o * 2
        for _ in range(n):
            v = s = 0
            while True:
                b = d[(base + k) >> 1]
                b = b >> 4 if k & 1 else b & 15
                k += 1
                v |= (b & 7) << s
                s += 3
                if not b & 8:
                    break
            prev += v * 4 + 4
            out.append(prev)
        return [self.at(p) for p in out]

    def ref(self, p):
        """what the word at p refers to: ('obj', position) or ('str'/'ext', text) or None"""
        k, v = self.kind.get(p), self.u(p)
        if k == "ptr":
            return "obj", self.at(v)
        if k == "str":
            return "str", self.s(self.at(v))
        if k == "tstr":
            return "str", self.strings[v]
        if k in ("nex", "hnd", "ext"):
            v2 = v & 0x3FFFFFFF
            if k == "ext" or k == "hnd" and not v & 0x80000000:
                return "ext", "id %08X:%08X" % (self.exid[v2][1], self.exid[v2][0]) if v2 < len(self.exid) else "?%X" % v
            if v2 < len(self.exnm):
                a, b = (x & 0x7FFFFFFF for x in self.exnm[v2])
                t = lambda i: self.strings[i] if i < len(self.strings) else str(i)
                return "ext", "%s.%s" % (t(b), t(a))
            return "ext", "?%X" % v
        return None

    def name(self, o):
        if any(f[1] == "_name" for f in fields(self.objs.get(o, ""))):
            r = self.ref(o + 8)
            if r:
                return str(r[1])
        return ""

    def items(self, o):
        """elements of a list object"""
        n, r = self.u(o + 8), self.ref(o + 0x14)
        return [r[1] + 4 * i for i in range(n)] if r and r[0] == "obj" else []

    def label(self, o):
        return "%s@%X%s" % (self.objs.get(o, "?"), o, " '%s'" % self.name(o) if self.name(o) else "")

    def find(self, x):
        if re.fullmatch(r"[0-9A-Fa-f]{4,8}", x) and int(x, 16) in self.objs:
            return [int(x, 16)]
        return [o for o in self.order if self.name(o) == x]

    def show(self, o, depth=1, ind="", seen=None):
        seen = set() if seen is None else seen
        print(ind + self.label(o))
        if o in seen or o not in self.objs:
            return
        seen.add(o)
        t = self.objs[o]
        fl = fields(t)
        if any(f[1] == "_data" for f in fl) and any(f[1] == "_count" for f in fl):
            for p in self.items(o):
                r = self.ref(p)
                if r and r[0] == "obj" and depth > 0:
                    self.show(r[1], depth - 1, ind + "    ", seen)
                else:
                    print(ind + "  - " + (self.label(r[1]) if r and r[0] == "obj" else str(r and r[1] or "%08X" % self.u(p))))
            fl = [f for f in fl if f[1] not in ("_data", "_count", "_capacity")]
        for off, n, ty in fl:
            if n == "_name":
                continue
            p = o + off
            r = self.ref(p)
            if r and r[0] == "obj":
                if depth > 0 and r[1] in self.objs:
                    print(ind + "  " + n + ":")
                    self.show(r[1], depth - 1, ind + "    ", seen)
                else:
                    print(ind + "  %s: %s" % (n, self.label(r[1])))
            elif r:
                print(ind + "  %s: %s" % (n, '"%s"' % r[1][:200] if r[0] == "str" else r[1]))
            else:
                if ty in ("igBool", "igChar", "igUnsignedChar"):
                    v = self.d[p]
                elif ty in ("igShort", "igUnsignedShort") or p % 4:
                    v = struct.unpack_from(">H", self.d, p)[0]
                else:
                    v = self.u(p)
                if v:
                    f = struct.unpack(">f", struct.pack(">I", v))[0]
                    print(ind + "  %s: %s" % (n, "%g" % f if ty == "igFloat" else "%d" % v if v < 100000 else "%08X" % v + (" (%g)" % f if 1e-5 < abs(f) < 1e7 else "")))


def load(p, which="level.bld", language="ENGLISH.pak"):
    a = iga.Archive(path(p))
    n = which if which in a.entries else a.names()[0]
    z = Igz(a.read(n))
    z.text = {}
    if language in a.entries:  # the texts lie one after the other, in the order of the StringInfo objects
        q = Igz(a.read(language))
        t = [s for s in q.secs if s[2] == "Text"]
        if t:
            l = q.d[t[0][0]:t[0][0] + t[0][1]].decode("utf-16-be", "replace").split("\0")
            so = [o for o in z.order if z.objs[o] == "StringInfo" and not z.name(o).startswith("^")]
            z.text = dict(zip(so, l[max(0, len(l) - 1 - len(so)):]))  # some zeros stand before the first text
    return z


if __name__ == "__main__":
    z = load(sys.argv[1])
    c, a = sys.argv[2], sys.argv[3:]
    if c == "types":
        for t, n in collections.Counter(z.objs.values()).most_common():
            print("%6d %s" % (n, t))
    elif c == "names":
        for o in z.order:
            if re.search(a[0], z.name(o), re.I) and (len(a) < 2 or re.search(a[1], z.objs[o])):
                print(z.label(o))
    elif c == "show":
        for o in z.find(a[0])[:20]:
            z.show(o, int(a[1]) if len(a) > 1 else 1)
    elif c == "users":
        t = set(z.find(a[0]))
        for p, k in sorted(z.kind.items()):
            if k == "ptr" and z.at(z.u(p)) in t:
                o = z.order[bisect.bisect_right(z.order, p) - 1]
                print("%s +%X" % (z.label(o), p - o))
