#!/usr/bin/env python3
"""Rough decompiler for the translated code: registers are replaced by the expressions they hold.
usage: an_dc.py [-s] NAME|ADDR...     (-s: summary, only calls, branches and stores to objects; needs tools/an_game.py)
Good for reading, not exact: a load is shown where its value is used, stores in between are not looked at."""
import os, re, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import an_game as g

SKIP_CALLS = ("igAtomicIncrement32", "igAtomicDecrement32", "igHandle::releaseInternal", "internalRelease", "igObject_Release", "igHandle::internalizeRedirect")
REG = re.compile(r"\b([rf])(\d+)\b(?!\()")


def body(a):
    f, pos = g.D["fns"][a]
    out, hi = [], {}
    with open(os.path.join(g.ROOT, "gen", f), "rb") as h:
        h.seek(pos)
        h.readline()
        for line in h:
            if line.startswith(b"}"):
                break
            s = line.decode("latin1")
            at = g.RE_AT.search(s)
            s = re.sub(r"/\*.*?\*/", "", s).strip()
            if "PPC_ENTER" in s or not s:
                continue
            if not at and not s.startswith("L_"):
                continue
            s = s.replace("c->r[", "r[").replace("c->f[", "f[").replace("c->", "")
            s = re.sub(r"r\[(\d+)\](?!\.)", r"r\1", s)
            s = re.sub(r"\bf\[(\d+)\]\.ps0", r"f\1", s)
            s = re.sub(r"\bf\[(\d+)\]\.ps1 = [^;]*;", "", s)
            s = re.sub(r"0x([0-9A-F]+)u?", lambda m: "0x%X" % int(m[1], 16), s)
            s = re.sub(r"\(uint32_t\)|\(int32_t\)|\(uint64_t\)|\(uint8_t\)|\bto_single\b|\bround25\b", "", s)
            out.append((int(at[1], 16) if at else 0, s))
    return out


def val(e):
    m = re.fullmatch(r"0x([0-9A-F]+)", e)
    return int(m[1], 16) if m else (int(e) if re.fullmatch(r"\d+", e) else None)


def add(x, y):
    a, b = val(x), val(y)
    if a is not None and b is not None:
        return "0x%X" % ((a + b) & 0xFFFFFFFF)
    if a is not None:
        x, y, a, b = y, x, b, a
    if b == 0:
        return x
    m = re.fullmatch(r"(.*) \+ 0x([0-9A-F]+)", x) if b is not None else None
    if m and m[1].count("(") == m[1].count(")"):
        return add(m[1], "0x%X" % ((int(m[2], 16) + b) & 0xFFFFFFFF))
    return "%s + %s" % (x, y)


def paren(e):
    d = 0
    for i, ch in enumerate(e):
        d += ch == "("
        d -= ch == ")"
        if ch == " " and d == 0:
            return "(" + e + ")"
    return e


def show(e):
    def f(m):
        v = int(m[1], 16)
        if v > 0xFFFF0000:
            return "-0x%X" % (0x100000000 - v)
        if 0x02000000 <= v < 0x11000000:
            t = g.text(v) if v >= 0x10000000 else None
            n = g.sym(v, True)
            if t and len(t) > 1:
                return '"%s"' % t[:120].replace("\n", "\\n")
            if v < 0x10160000 and v >= 0x10000000 and (not n or "UNNAMED" in n) and g.word(v) is not None:
                import struct
                return "{%s:%g}" % (m[1], struct.unpack(">f", struct.pack(">I", g.word(v)))[0])
            if n:
                return "&%s{%s}" % (n.strip(), m[1])
        return "%d" % v if v < 10 else "0x%X" % v
    e = re.sub(r"0x([0-9A-F]+)", f, e)
    e = e.replace("+ -", "- ")
    e = re.sub(r"ldf32\(\{(\w+):([^}]*)\}\)", r"\2", e)
    e = re.sub(r"ld(\w*)\(&([^{}()]*)\{([0-9A-F]+)\}\)", r"[\2 @\3]", e)
    return e


def parse(s):
    """-> list of ops: (kind, ...)"""
    ops = []
    if s.startswith("L_"):
        return [("label", s[2:10])]
    m = re.search(r"goto L_([0-9A-F]{8})", s)
    cond = re.match(r"if \((.*?)\) \{", s)
    if m:
        return [("br", cond[1] if cond else None, m[1])]
    if "ppc_dispatch(c)" in s:
        return [("icall", cond[1] if cond else None, "lr =" not in s)]
    m = re.search(r"\b(f_[0-9A-F]{8}|imp_\w+)\(c\)", s)
    if m:
        return [("call", m[1], "lr =" not in s)]
    if "return;" in s:
        return [("ret", cond[1] if cond else None)]
    ea = re.search(r"uint32_t ea = (.*?);", s)
    if ea:
        e = ea[1]
        if s.count("ld32(ea +") > 1 or s.count("st32(ea +") > 1:
            return [("multi", re.findall(r"r(\d+) = ld32", s))]
        for m in re.finditer(r"([rf]\d+) = (ld\w+|lwarx\w*)\(ea\)", s):
            ops.append(("set", m[1], "%s(%s)" % (m[2], e)))
        if not ops:
            m = re.search(r"double v = (ld\w+)\(ea\);.*?\b(f\d+) = v", s)
            if m:
                ops.append(("set", m[2], "%s(%s)" % (m[1], e)))
        m = re.search(r"\b(st\w+)\(ea, (.*?)\);", s)
        if m:
            ops.append(("st", m[1], e, m[2]))
        m = re.search(r"\b(r\d+) = ea;", s)
        if m:
            ops.append(("set", m[1], e))
        if ops:
            return ops
    m = re.search(r"uint64_t t = (.*?); (r\d+) = t;", s)
    if m:
        ops.append(("set", m[2], m[1]))
    else:
        m = re.search(r"double v = (.*?);.*?\b(f\d+) = v", s)
        if m:
            ops.append(("set", m[2], m[1]))
        else:
            m = re.match(r"(st\w+)\((.*?), ([^,]*)\);", s)
            if m:
                return [("st", m[1], m[2], m[3])]
            m = re.match(r"([rf]\d+|ctr|lr) = (.*?);", s)
            if m:
                ops.append(("set", m[1], m[2]))
    m = re.search(r"cr0_rc\(c, (.*?)\);", s)
    if m:
        ops.append(("cmp", 0, m[1], "0", ""))
    m = re.search(r"cr_set_(\w)\(c, (\d), (.*), ([^,]*)\);", s)
    if m:
        ops.append(("cmp", int(m[2]), m[3], m[4], m[1]))
    return ops or [("raw", s)]


VOL = set("r%d" % i for i in [0] + list(range(3, 13))) | set("f%d" % i for i in range(14)) | {"ctr"}


def uses_defs(op):
    k = op[0]
    r = lambda e: set(m[0] for m in REG.finditer(e)) | ({"ctr"} if re.search(r"\bctr\b", e) else set())
    if k == "set":
        return r(op[2]), {op[1]}
    if k == "st":
        return r(op[2]) | r(op[3]), set()
    if k == "cmp":
        return r(op[2]) | r(op[3]), {"cr%d" % op[1]}
    if k == "br" or k == "ret":
        u = {"cr%d" % (int(re.search(r"\d+", op[1])[0]) // 4)} if op[1] and re.search(r"cr\d+|cr\[\d+", op[1]) else (r(op[1]) if op[1] else set())
        if k == "ret":
            u |= {"r3"}
        return u, set()
    if k in ("call", "icall"):
        return {"r%d" % i for i in range(3, 11)} | ({"ctr"} if k == "icall" else set()), VOL
    if k == "multi":
        return set(), {"r" + x for x in op[1]}
    if k == "raw":
        return r(op[1]), set(m[0] for m in re.finditer(r"\b[rf]\d+(?= = )", op[1]))
    return set(), set()


def decompile(a, summary=False):
    print("== %08X %s   [%s]" % (a, g.sym(a), hex(g.D["syms"].get(a, ("", 0, 0))[2])))
    code = [(at, op) for at, s in body(a) for op in parse(s)]
    # blocks
    starts = {0} | {i for i, (_, o) in enumerate(code) if o[0] == "label"} | {i + 1 for i, (_, o) in enumerate(code) if o[0] in ("br", "ret")}
    starts = sorted(s for s in starts if s < len(code))
    ends = starts[1:] + [len(code)]
    lab = {o[1]: starts.index(i) for i, (_, o) in enumerate(code) if o[0] == "label"}
    n = len(starts)
    succ, use, dfn = [], [], []
    for b in range(n):
        o = code[ends[b] - 1][1]
        s = []
        if o[0] == "br":
            if o[2] in lab:
                s.append(lab[o[2]])
            if o[1] is not None and b + 1 < n:
                s.append(b + 1)
        elif o[0] == "ret" and o[1] is None:
            pass
        elif b + 1 < n:
            s.append(b + 1)
        succ.append(s)
        u, d = set(), set()
        for _, op in code[starts[b]:ends[b]]:
            uu, dd = uses_defs(op)
            if op[0] in ("call", "icall"):
                uu = {x for x in uu if x in d or x in ("r3", "ctr")}
            u |= uu - d
            d |= dd
        use.append(u)
        dfn.append(d)
    live = [set() for _ in range(n)]
    ch = True
    while ch:
        ch = False
        for b in range(n - 1, -1, -1):
            o = set()
            for s in succ[b]:
                o |= live[s]
            x = use[b] | (o - dfn[b])
            if x != live[b]:
                live[b] = x
                ch = True
    count = {}
    restores = set()
    for i, (_, op) in enumerate(code):
        for d in uses_defs(op)[1]:
            if op[0] == "multi" or op[0] == "set" and re.match(r"ld\w+\(r(1|11) \+ 0x\w+\)$", op[2]) and d not in VOL and any(o[0] == "ret" for _, o in code[i:i + 16]):
                restores.add((i, d))
                continue
            count[d] = count.get(d, 0) + 1
    once = {d for d, c in count.items() if c == 1 and d not in VOL and d[0] in "rf"}
    fixed = {"r1": "sp", "r3": "a0", "r4": "a1", "r5": "a2", "r6": "a3", "r7": "a4", "r8": "a5", "r9": "a6", "r10": "a7", "f1": "fa1", "f2": "fa2", "f3": "fa3", "f4": "fa4", "r13": "SDA", "r2": "SDA2"}
    keep = {"r1": "sp"}
    lines, t = [], 0
    for b in range(n):
        env = dict(fixed) if b == 0 else dict(keep)
        cmpr = {}
        lo = set()
        for s in succ[b]:
            lo |= live[s]
        written, dirty = set(), set()

        def sub(e):
            return REG.sub(lambda m: paren(env.get(m[0], m[0])), e)

        def expr(e):
            m = re.fullmatch(r"(r\d+|\d+|0x[0-9A-F]+) \+ (r\d+|\d+|0x[0-9A-F]+)", e)
            if m:
                return add(env.get(m[1], m[1]).replace("0u", "0"), env.get(m[2], m[2]))
            m = re.fullmatch(r"0u? \+ (0x[0-9A-F]+)", e)
            if m:
                return m[1]
            m = re.fullmatch(r"(ld\w+)\((.*)\)", e)
            if m and m[2].count("(") == m[2].count(")"):
                return "%s(%s)" % (m[1], expr(m[2]))
            return sub(e).replace("0u", "0")

        def flush(at):
            for d in sorted(dirty):
                if d in lo and d[0] in "rf" and env.get(d) != d:
                    lines.append((at, "    %s = %s" % (d, show(env[d]))))
                    env[d] = d
            dirty.clear()

        for i in range(starts[b], ends[b]):
            at, op = code[i]
            k = op[0]
            if k == "label":
                lines.append((at, "L_%s:" % op[1]))
            elif k == "set":
                d, e = op[1], op[2]
                if (i, d) in restores or d == "lr":
                    continue
                if e == "lr":
                    env[d] = "lr"
                    continue
                if d == "r1":
                    continue
                if d == "ctr":
                    env["ctr"] = expr(e)
                    continue
                x = expr(e)
                if len(x) > 160:
                    t += 1
                    lines.append((at, "    t%d = %s" % (t, show(x))))
                    x = "t%d" % t
                if d in once:
                    keep[d] = x if not re.search(r"\b[rf]\d+\b(?!\()", x) else d
                    if keep[d] == d or len(x) > 50 or "ld" in x or "v" in x and not re.fullmatch(r"v\d+", x):
                        lines.append((at, "    %s = %s" % (d, show(x))))
                        keep[d] = d
                    env[d] = keep[d]
                elif d in VOL:
                    env[d] = x
                    dirty.add(d)
                    written.add(d)
                else:
                    lines.append((at, "    %s = %s" % (d, show(x))))
                    env[d] = d
            elif k == "st":
                ad, v = expr(op[2]), expr(op[3])
                if v in ("lr",) or (re.fullmatch(r"r(1[4-9]|2\d|3[01])|f(1[4-9]|2\d|3[01])", v) and ad.startswith("sp") and i < 60) or ad.startswith("sp + 0xFFFFFF") and v == "sp":
                    continue
                lines.append((at, "    %s[%s] = %s" % ({"st32": "", "stf32": "f", "st8": "b", "st16": "h"}.get(op[1], op[1]), show(ad), show(v))))
            elif k == "cmp":
                cmpr[op[1]] = (expr(op[2]), expr(op[3]))
            elif k in ("br", "ret"):
                flush(at)
                c = ""
                if op[1]:
                    m = re.search(r"(!?)\(?cr\[?(\d+)", op[1])
                    if m:
                        q = int(m[2])
                        x, y = cmpr.get(q // 4, ("cr%d" % (q // 4), ""))
                        o = [["<", ">=" ], [">", "<="], ["==", "!="], ["?", "!?"]][q % 4][1 if m[1] else 0]
                        c = "if (%s %s %s) " % (show(x), o, show(y))
                    else:
                        c = "if (%s) " % show(sub(op[1]))
                if k == "ret":
                    lines.append((at, "    %sreturn %s" % (c, show(env.get("r3", "r3")) if "r3" in written or b == 0 else "r3")))
                else:
                    lines.append((at, "    %sgoto L_%s" % (c, op[2])))
            elif k in ("call", "icall"):
                args = []
                for r in range(3, 11):
                    x = "r%d" % r
                    if x in env and x not in (keep if b else {}) and (x in written or r == 3 or b == 0 and x in fixed and r <= 4):
                        args.append(show(env[x]))
                    else:
                        break
                fa = [show(env[x]) for x in ("f1", "f2", "f3") if x in written]
                if fa:
                    args.append("| " + ", ".join(fa))
                if k == "call":
                    nm = g.sym(int(op[1][2:], 16)) or op[1] if op[1].startswith("f_") else op[1]
                    nm = "%s{%s}" % (nm.split(" ")[0], op[1][2:]) if op[1].startswith("f_") else nm
                else:
                    f = env.get("ctr", "ctr")
                    m = re.fullmatch(r"ld32\(ld32\((.*)\) \+ (0x\w+)\)", f)
                    nm = "(%s)->vt[%s]" % (show(m[1]), m[2][2:]) if m else "(*%s)" % show(f)
                t += 1
                lines.append((at, "    v%d = %s(%s)" % (t, nm, ", ".join(args))))
                for x in list(env):
                    if x in VOL:
                        del env[x]
                env["r3"] = "v%d" % t
                env["r4"] = "v%d.lo" % t
                env["f1"] = "fv%d" % t
                written.clear()
                written |= {"r3"}
                dirty.clear()
                dirty |= {"r3", "f1"}
                if op[2]:
                    lines.append((at, "    return v%d" % t))
            elif k == "raw":
                if "fence" in op[1] or "cr6 = cr6" in op[1] or op[1] in (";",) or "cr[" in op[1] and "=" in op[1]:
                    continue
                for d in uses_defs(op)[1]:
                    env[d] = d
                lines.append((at, "    " + show(sub(op[1]))))
        flush(code[ends[b] - 1][0])
    out = clean(lines)
    for at, s in out:
        if summary and not re.search(r"\w\(|goto|return|^L_", s):
            continue
        print("%08X %s" % (at, s) if at else s)


def clean(lines):
    """drops the inlined release of string and handle references"""
    lines = list(lines)
    i = 0
    while i < len(lines):
        t = lines[i][1]
        kind = "internalRelease{" in t and 1 or "igHandle::releaseInternal{" in t and 2 or 0
        if kind:
            j = i + 1
            while j < len(lines) and j < i + 4 and not lines[j][1].startswith("L_"):
                j += 1
            labels = set()
            e = j
            while e < len(lines) and e < j + 6:
                if lines[e][1].startswith("L_"):
                    labels.add(lines[e][1][:10])
                elif not re.match(r"\s+\[sp.*\] = 0$", lines[e][1]):
                    break
                e += 1
            b, first = i - 1, None
            while b >= 0 and b > i - 24:
                x = lines[b][1]
                m = re.search(r"goto (L_\w+)", x)
                if m and re.search(r"== 0\) goto", x) and m[1] in labels and ("& 1" not in x):
                    first = b
                    if kind == 1 or "Decrement" not in x:
                        break
                b -= 1
            if first is not None and all(re.match(r"L_|\s+(if|[rf]\d+ =|v\d+ = Core::ig(Atomic|String)|v\d+ = Core::igHandle)", lines[q][1]) for q in range(first, i)):
                lines[first:j] = []
                i = first
                continue
        i += 1
    used = {m[1] for _, t in lines for m in [re.search(r"goto (L_\w+)", t)] if m}
    return [(0 if t.startswith("L_") else at, t) for at, t in lines if not (t.startswith("L_") and t[:10] not in used)]


if __name__ == "__main__":
    g.load()
    a = sys.argv[1:]
    s = "-s" in a
    for x in a:
        if x != "-s":
            for f in g.find(x)[:8]:
                decompile(f, s)
