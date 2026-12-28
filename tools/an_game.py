#!/usr/bin/env python3
"""Static analysis helper for Skylanders Trap Team (names, translated code, data). First call builds a cache (gen/an_cache.pickle).

  an_game.py name REGEX [MAX]        symbols (address size type name)
  an_game.py fn NAME|ADDR [MAXLINES] a function, compact, with names, strings and constants resolved
  an_game.py calls NAME|ADDR         direct callers, and places in data that hold its address
  an_game.py refs ADDR [END]         code that forms this address (or one in the range)
  an_game.py str REGEX [MAX]         strings in the data sections
  an_game.py mem ADDR [WORDS]        words with symbol names / strings
"""
import bisect, glob, os, pickle, re, struct, sys
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
sys.path.insert(0, os.path.join(ROOT, "wwhd", "tools"))
CACHE = os.path.join(ROOT, "gen", "an_cache.pickle")


def build():
    from rpx import Rpx
    r = Rpx(os.path.join(ROOT, "game", "code", "tfbGame_cafe.rpx"))
    secs = [(s.addr, s.data, s.name) for s in r.sections if s.addr and s.data and s.addr >= 0x10000000 and s.addr < 0xC0000000]
    syms = {}
    for l in open(os.path.join(ROOT, "gen", "symbols.txt")):
        a, size, t, n = l.rstrip("\n").split(None, 3)
        a = int(a, 16)
        if a and t in ("0", "1", "2") and not n.startswith((".", "$")) and (a not in syms or syms[a][1] == 0 or (t == "2" and syms[a][1] != 2)):
            syms[a] = (n, int(t), int(size, 16))
    fns, calls, refs = {}, {}, {}
    for q in sorted(glob.glob(os.path.join(ROOT, "gen", "code_0*.c"))):
        cur = None
        pos = 0
        hi = {}
        for line in open(q, "rb"):
            if line.startswith(b"void f_"):
                cur = int(line[7:15], 16)
                fns[cur] = (os.path.basename(q), pos)
                hi = {}
            pos += len(line)
            s = line.decode("latin1")
            for m in re.finditer(r"\bf_([0-9A-F]{8})\(c\).*/\*", s):  # (without an address: only falling through)
                calls.setdefault(int(m[1], 16), []).append(cur)
            for v, w in consts(s, hi):
                if 0x02000000 <= v < 0x12000000:
                    refs.setdefault(v, []).append(w or cur)
    d = dict(secs=secs, syms=syms, fns=fns, calls=calls, refs=refs)
    pickle.dump(d, open(CACHE, "wb"), 4)
    return d


SDA = {}
RE_LI = re.compile(r"c->r\[(\d+)\] = 0u \+ (0x[0-9A-F]+)u;")
RE_ADD = re.compile(r"c->r\[(\d+)\] \+ (0x[0-9A-F]+)u")
RE_SET = re.compile(r"c->r\[(\d+)\] = ")
RE_AT = re.compile(r"/\* ([0-9A-F]{8}): ")


def consts(s, hi):
    """constants formed by this statement; hi: register -> value, updated"""
    out = []
    at = RE_AT.search(s)
    at = int(at[1], 16) if at else 0
    for m in RE_ADD.finditer(s):
        g = int(m[1])
        if g in hi:
            out.append(((hi[g] + int(m[2], 16)) & 0xFFFFFFFF, at))
    m = RE_LI.search(s)
    if m:
        hi[int(m[1])] = int(m[2], 16)
        return out
    sets = [int(x) for x in RE_SET.findall(s)]
    m = re.search(r"^\s+c->r\[(\d+)\] = c->r\[(\d+)\] \+ (0x[0-9A-F]+)u;", s)
    v = hi.get(int(m[2])) if m else None
    m2 = re.search(r"^\s+c->r\[(\d+)\] = c->r\[(\d+)\];", s)
    if m2:
        v = hi.get(int(m2[2]))
    for g in sets:
        hi.pop(g, None)
    if m and v is not None:
        hi[int(m[1])] = (v + int(m[3], 16)) & 0xFFFFFFFF
    elif m2 and v is not None:
        hi[int(m2[1])] = v
    if "c->lr = 0x" in s:
        for g in [0] + list(range(3, 13)):
            hi.pop(g, None)
    return out


D = None


def load():
    global D, KEYS
    D = pickle.load(open(CACHE, "rb")) if os.path.exists(CACHE) else build()
    KEYS = sorted(D["syms"])
    return D


def word(a):
    for b, d, _ in D["secs"]:
        if b <= a < b + len(d) - 3:
            return struct.unpack_from(">I", d, a - b)[0]
    return None


def text(a):
    for b, d, _ in D["secs"]:
        if b <= a < b + len(d):
            e = d.find(b"\0", a - b)
            s = d[a - b:e]
            if 1 <= len(s) < 400 and all(32 <= x < 127 or x in (9, 10, 13) for x in s):
                return s.decode("latin1")
    return None


def dem(n):
    n = re.sub(r"_static_in_C.*$", "", n)
    m = re.match(r"^(_*[A-Za-z0-9_]*?[A-Za-z0-9])__(Q\d_)?(\d.*)$", n)
    if not m:
        return n
    rest, parts = m[3], []
    k = int(m[2][1]) if m[2] else 1
    for _ in range(k):
        q = re.match(r"(\d+)", rest)
        if not q:
            return n
        l = int(q[1])
        parts.append(rest[len(q[1]):len(q[1]) + l])
        rest = rest[len(q[1]) + l:]
    return "::".join(parts) + "::" + m[1] + " " + rest[:60]


def sym(a, near=False):
    if a in D["syms"]:
        return dem(D["syms"][a][0])
    if near:
        i = bisect.bisect_right(KEYS, a) - 1
        if i >= 0:
            n, t, size = D["syms"][KEYS[i]]
            if a < KEYS[i] + max(size, 4):
                return "%s+%X" % (dem(n), a - KEYS[i])
    return ""


def what(a):
    s = sym(a, True)
    t = text(a) if a >= 0x10000000 else None
    if t and len(t) > 2:
        return '"%s"' % t[:90].replace("\n", "\\n")
    if a >= 0x10000000:
        w = word(a)
        if w is None:
            return s
        f = struct.unpack(">f", struct.pack(">I", w))[0]
        return (s + " =%08X" % w + (" (%g)" % f if 1e-6 < abs(f) < 1e9 and w < 0x10000000 or w >= 0x30000000 and 1e-6 < abs(f) < 1e9 else "")).strip()
    return s


def find(x):
    if re.fullmatch(r"[0-9A-Fa-f]{7,8}", x):
        a = int(x, 16)
        if a in D["fns"]:
            return [a]
        k = sorted(D["fns"])
        return [k[bisect.bisect_right(k, a) - 1]]
    return [a for a, (n, t, _) in D["syms"].items() if a in D["fns"] and (n == x or re.search(x, n))]


def compact(s, hi):
    note = [what(v) and "%08X %s" % (v, what(v)) for v, _ in consts(s, hi) if v >= 0x02000000 and v < 0x12000000]
    at = RE_AT.search(s)
    s = re.sub(r"/\*.*?\*/", "", s).strip()
    if re.match(r"L_[0-9A-F]+: ;", s):
        return s[:10] + ":"
    if "PPC_ENTER" in s or s == "}":
        return ""
    def hx(m):
        v = int(m[1], 16)
        if v < 10: return "%d" % v
        return "-%X" % (0x100000000 - v) if v > 0xFFFF0000 else "%X" % v
    s = re.sub(r"0x([0-9A-F]+)u?", hx, s)
    s = s.replace("+ -", "- ").replace("c->r[", "r[").replace("c->", "")
    s = re.sub(r"r\[(\d+)\]", r"r\1", s)
    s = re.sub(r"\{ uint32_t ea = (.*?); (st\w+)\(ea, (.*?)\); (r1 = ea; )?\}", r"\2(\1, \3)", s)
    s = re.sub(r"\{ uint32_t ea = (.*?); \{ double v = ldf32\(ea\); f\[(\d+)\].*", r"f\2 = ldf32(\1)", s)
    s = re.sub(r"f\[(\d+)\]\.ps0", r"f\1", s)
    s = re.sub(r"\{ uint32_t t = ctr; lr = \w+; pc = t; ppc_dispatch\(c\); \}", "CALL *ctr", s)
    m = re.search(r"f_([0-9A-F]{8})\(c\)", s)
    if m:
        if not at:
            return ""
        s = "CALL %s %s" % (m[1], sym(int(m[1], 16)))
    m = re.search(r"imp_\w+\(c\)", s)
    if m:
        s = "CALL " + m[0]
    s = re.sub(r"\b0u? \+ ", "", s)
    return "  %s %s%s" % (at[1] if at else "", s, "   ; " + ", ".join(x for x in note if x) if any(note) else "")


def dump(a, n=100000):
    f, pos = D["fns"][a]
    print("== %08X %s" % (a, D["syms"].get(a, ("?",))[0]))
    hi = {}
    with open(os.path.join(ROOT, "gen", f), "rb") as h:
        h.seek(pos)
        h.readline()
        for line in h:
            if line.startswith(b"}") or n <= 0:
                break
            t = compact(line.decode("latin1"), hi)
            if t:
                print(t)
                n -= 1


def main():
    load()
    cmd, a = sys.argv[1], sys.argv[2:]
    if cmd == "name":
        n = int(a[1]) if len(a) > 1 else 80
        for k in KEYS:
            if re.search(a[0], D["syms"][k][0]) and n:
                n -= 1
                print("%08X %5X %d %s" % (k, D["syms"][k][2], D["syms"][k][1], dem(D["syms"][k][0])))
    elif cmd == "fn":
        for x in find(a[0])[:6]:
            dump(x, int(a[1]) if len(a) > 1 else 400)
    elif cmd == "calls":
        for x in find(a[0])[:10]:
            print("== %08X %s" % (x, sym(x)))
            for c in sorted(set(D["calls"].get(x, []))):
                print("  call from %08X %s" % (c, sym(c, True)))
            for c in sorted(set(D["refs"].get(x, []))):
                print("  address formed at %08X %s" % (c, sym(c, True)))
            pat = struct.pack(">I", x)
            for b, d, _ in D["secs"]:
                i = d.find(pat)
                while i >= 0:
                    print("  data %08X %s" % (b + i, sym(b + i, True)))
                    i = d.find(pat, i + 1)
    elif cmd == "refs":
        lo = int(a[0], 16)
        hi = int(a[1], 16) if len(a) > 1 else lo
        for v in sorted(D["refs"]):
            if lo <= v <= hi:
                for c in sorted(set(D["refs"][v])):
                    print("  %08X at %08X %s" % (v, c, sym(c, True)))
    elif cmd == "str":
        n = int(a[1]) if len(a) > 1 else 100
        pat = re.compile(a[0], re.I)
        for b, d, _ in D["secs"]:
            for m in re.finditer(rb"[\x20-\x7e\n]{3,}", d):
                t = m.group().decode()
                if n and pat.search(t):
                    n -= 1
                    print("%08X %s" % (b + m.start(), t[:200].replace("\n", "\\n")))
    elif cmd == "mem":
        x = int(a[0], 16)
        for i in range(int(a[1]) if len(a) > 1 else 16):
            w = word(x + 4 * i)
            print("%08X +%-4X %s %s" % (x + 4 * i, 4 * i, "--------" if w is None else "%08X" % w, what(w) if w else ""))


if __name__ == "__main__":
    main()
