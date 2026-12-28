#!/usr/bin/env python3
"""The game's own class descriptions (Alchemy metadata), read from the arkRegister functions of the executable.
usage: an_meta.py CLASS...   prints size, parents and fields (offset, type, name). Result kept in gen/an_meta.json."""
import contextlib, io, json, os, re, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import an_game as g, an_dc

PATH = os.path.join(g.ROOT, "gen", "an_meta.json")


def half(a):
    w = g.word(a & ~3)
    return None if w is None else (w >> 16 if not a & 2 else w & 0xFFFF)


def build():
    g.load()
    out = {}
    byname = {n: a for a, (n, t, _) in g.D["syms"].items() if n.startswith("arkRegisterInitialize__")}
    for a, (n, t, _) in sorted(g.D["syms"].items()):
        if a not in g.D["fns"] or not re.match(r"arkRegisterInternal__", n):
            continue
        b = io.StringIO()
        with contextlib.redirect_stdout(b):
            an_dc.decompile(a)
        s = b.getvalue()
        m = re.search(r"igArkRegister\{\w+\}\(&([\w:]+)\{(\w+)\}, .*?\"(.*?)\", (0x\w+|\d+)", s)
        if not m:
            continue
        cls = re.sub(r"::_Meta$", "", m[1])
        par = re.search(r"&([\w:]+)::_Meta\{\w+\}, \"", s)
        v = re.search(r"&([\w:]+)::__vtbl\{(\w+)\}", s)
        init = re.search(r"&\S*arkRegisterInitialize [^{]*\{(\w+)\}", s)
        init = int(init[1], 16) if init else byname.get(n.replace("arkRegisterInternal__", "arkRegisterInitialize__"))
        out[cls] = {"name": m[3], "parent": par[1] if par else "", "size": int(m[4], 0), "meta": m[2], "vtbl": v and v[2], "fields": []}
        if init not in g.D["fns"]:
            continue
        b = io.StringIO()
        with contextlib.redirect_stdout(b):
            an_dc.decompile(init)
        s = b.getvalue()
        cnt = re.search(r"instantiateAndAppendFields\{\w+\}\([^,]*, &instFuncs\{(\w+)\}, \w+, (\w+)\)", s)
        if not cnt:
            continue
        n = int(cnt[2], 0)
        inst = int(cnt[1], 16)
        names = inst + 4 * n  # the tables lie one behind the other: functions, names, (storage), offsets
        t = re.search(r"&offsets\{(\w+)\}", s)
        good = lambda o: all((half(o + 2 * i) or 0) <= out[cls]["size"] for i in range(n))
        offs = next((o for o in ([int(t[1], 16)] if t else []) + [names + 8 * n, names + 4 * n] if good(o)), names + 8 * n)
        for i in range(int(cnt[2], 0)):
            ty = g.sym(g.word(inst + 4 * i) or 0).split("::instantiate")[0].split("::")[-1]
            out[cls]["fields"].append([half(offs + 2 * i), g.text(g.word(names + 4 * i) or 0) or "?", re.sub("MetaField$", "", ty)])
    json.dump(out, open(PATH, "w"), indent=0)
    return out


def load():
    return json.load(open(PATH)) if os.path.exists(PATH) else build()


def fields(M, cls):
    r = []
    while cls and cls in M:
        r = [f + [cls] for f in M[cls]["fields"]] + r
        cls = M[cls]["parent"]
    return r


if __name__ == "__main__":
    M = load()
    for x in sys.argv[1:]:
        for c in M:
            if c.split("::")[-1] == x or c == x:
                m = M[c]
                p, chain = m["parent"], []
                while p:
                    chain.append(p.split("::")[-1])
                    p = M.get(p, {}).get("parent")
                print("%s size %X meta %s vtbl %s < %s" % (c, m["size"], m["meta"], m["vtbl"], " < ".join(chain)))
                for o, n, t, w in fields(M, c):
                    print("   +%-4X %-26s %-34s %s" % (o or 0, t, n, "" if w == c else w.split("::")[-1]))
