#!/usr/bin/env python3
"""Prints the scripts inside a .bld as text (needs tools/an_igz.py).
usage: an_script.py FILE.bld list                     the scripts (.ai files) and their size
       an_script.py FILE.bld all OUTFILE              every script
       an_script.py FILE.bld macro NAME-REGEX [LINES] definitions whose name matches
       an_script.py FILE.bld grep REGEX [CONTEXT]     lines that match, with script name and pc
Each line: pc, operation, operands. `->N`: the last operation of the block; if a condition fails the script goes on behind it."""
import os, re, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import an_igz

REL = ["<=", "==", ">=", "<", ">", "!="]
ARITH = ["+", "-", "*", "/"]
MEMBER = ["include", "exclude", "intersect_with", "be_replaced_by", "add", "exclude_all"]
TEST = ["includes", "excludes", "intersects_with", "includes_all"]
FUNC = ["", "random", "integer", "round", "floor", "ceil", "abs", "sign", "square", "sqrt", "normalize_angle", "sin", "cos", "tan", "asin", "acos", "atan"]


def crc(t):
    h = 0x811C9DC5
    for ch in t.lower().encode("latin1", "replace"):
        h = ((h ^ ch) * 0x1000193) & 0xFFFFFFFF
    return h


HASH = {}
GLOBAL = []  # objects registered as "global.bld": those of bootstrap.bld, then those of global.bld


def learn_exe():  # the names of the engine's own objects
    import an_game
    an_game.load()
    for b, d, _ in an_game.D["secs"]:
        for m in re.finditer(rb"[\x20-\x7e]{2,}", d):
            t = m.group().decode()
            HASH.setdefault(crc(t), t)


def learn(z):
    for o in z.order:
        n = z.name(o)
        if n:
            HASH.setdefault(crc(n), n)


class S:
    def __init__(self, z):
        self.z = z
        self.fl = {}

    def f(self, o, n):  # value of a field
        t = self.z.objs.get(o)
        if t not in self.fl:
            self.fl[t] = {f[1]: f[0] for f in an_igz.fields(t)}
        off = self.fl[t].get(n)
        if off is None:
            return None
        return self.z.ref(o + off) or ("int", self.z.u((o + off) & ~3))

    def e(self, r, d=0):
        if not r:
            return "-"
        k, v = r
        if k == "int":
            return "-" if v == 0 else str(v)
        if k != "obj":
            t = str(v)
            m = re.match(r"id (\w+):(\w+)$", t)
            if m and m[1] == "2694BE8E" and int(m[2], 16) <= len(GLOBAL):  # global.bld registers its objects by number, from 1
                return "g'%s'" % GLOBAL[int(m[2], 16) - 1]
            if m:
                return "%s" % HASH.get(int(m[2], 16), "{%s of %s}" % (t[3:], HASH.get(int(m[1], 16), "?")))
            m = re.match(r"tfbScript(?:Object)?\.(.*)|metaobject\.(.*)", t)
            return re.sub(r"\.metaobject$", "", t) if k == "ext" else '"%s"' % t
        z, t = self.z, self.z.objs.get(v)
        if t is None:
            return "?%X" % v
        if d > 8:
            return "..."
        nm = z.name(v)
        if t in ("ValueStack", "RHSValueStack", "ReferenceStack", "RHSReferenceStack", "SetStack", "RHSSetStack", "ScriptGroupStack", "PositionStack", "VectorStack", "PlacementStack", "BehaviorStack", "AnimationStack", "StructureStack"):
            it = [self.e(z.ref(p), d + 1) for p in z.items(v)]
            s = ".".join(it)
            if not it and t in ("RHSValueStack",):
                raw, ty = z.u(v + 0x24), self.e(self.f(v, "_type"), d + 1)
                x = struct.unpack(">i", struct.pack(">I", raw))[0]
                r2 = z.ref(v + 0x24)
                s = self.e(r2, d + 1) if r2 else ("%g" % struct.unpack(">f", struct.pack(">I", raw))[0] if "Float" in ty else str(x))
            if t == "RHSValueStack" and z.u(v + 0x1C) & 0xFFFF:
                s = "%s(%s)" % ((FUNC + ["?"] * 65536)[z.u(v + 0x1C) & 0xFFFF], s)
            o = self.f(v, "_otherPoint")
            if o and o != ("int", 0):
                s += "<other %s>" % self.e(o, d + 1)
            return s
        if t == "ValueRHSVariant":
            a, op, b = self.e(self.f(v, "_varOp1"), d + 1), self.f(v, "_arithOperator")[1], self.f(v, "_varOp2")
            c = self.f(v, "_conditioner")
            s = a if not b or b == ("int", 0) else "(%s %s %s)" % (a, ARITH[op] if op < len(ARITH) else "op%d" % op, self.e(b, d + 1))
            return s + (" |%s" % self.e(c, d + 1) if c and c != ("int", 0) else "")
        if t.startswith("Op"):
            n = self.f(v, "_varName")
            return "$" + str(n[1]) if n and n[0] == "str" else "<%s %s>" % (t, nm)
        if t == "BoundValue":
            return "bound{%s of %s}" % (self.e(self.f(v, "_argStack"), d + 1), self.e(self.f(v, "_masterObj"), d + 1))
        if t == "StringInfo":
            x = z.text.get(v, "")
            return "'%s'%s" % (nm, "=%r" % x if x else "")
        return "'%s'" % nm if nm else "%s@%X" % (t, v)

    def op(self, o):
        z, t = self.z, self.z.objs[o]
        g = lambda n: self.e(self.f(o, n))
        raw = lambda n: (self.f(o, n) or ("", 0))[1]
        idx = (lambda s: "[%s]" % s if s != "-" else "")
        if t == "OpSetValue":
            return "%s = %s" % (g("_LHS"), g("_RHS"))
        if t == "OpSetReference":
            return "%s := %s%s" % (g("_LHS"), g("_RHS"), idx(g("_indexRHS")))
        if t in ("OpCheckValue", "OpCheckReference"):
            r = raw("_relOperator")
            return "if %s %s %s%s" % (g("_LHS"), REL[r] if r < 6 else "rel%d" % r, g("_RHS"), idx(g("_indexRHS")))
        if t in ("OpIncValue", "OpDecValue"):
            return "%s %s= %s" % (g("_LHS"), "+-"[t == "OpDecValue"], g("_RHS"))
        if t in ("OpDefineMacro", "OpDefineStructure", "OpUserBehavior", "OpDefineMacroSpecialization"):
            return "%s '%s'" % (t[2:], z.name(o))
        if t in ("OpCreateVariable",):
            return "var $%s : %s of %s" % (raw("_varName"), g("_varContainerType"), g("_varContentsType"))
        if t == "OpMacroParameter":
            return "param $%s : %s of %s = %s" % (raw("_varName"), g("_varContainerType"), g("_varContentsType"), g("_RHS"))
        if t == "OpChangeMembership":
            return "set %s %s %s" % (g("_LHS"), MEMBER[raw("_combineOp")], g("_RHS"))
        if t == "OpCheckMembership":
            return "if %s %s %s" % (g("_LHS"), TEST[raw("_membershipOp")], g("_RHS"))
        if t == "OpUseMacro":
            return "USE %s%s" % (g("_NP"), idx(g("_indexRHS")))
        if t.startswith("OpFlow") or t == "OpAbstractFlow":
            return "%s '%s'%s" % (t[2:], z.name(o), " %d" % raw("_flowVal") if raw("_flowVal") else "")
        rest = []
        for off, n, ty in an_igz.fields(t):
            if n in ("_name", "_toolTip", "_branchPC", "_internalFlagsStorage", "_getFunc", "_setFunc", "_resetFunc", "_thisPC", "_scriptInfo", "_creationHandle"):
                continue
            x = g(n)
            if x != "-":
                rest.append("%s=%s" % (n[1:], x))
        return "%s %s" % (t[2:], " ".join(rest))

    def scripts(self):
        for o in self.z.order:
            if self.z.objs[o] == "tfbScriptInfo":
                r = self.f(o, "_opList")
                if r and r[0] == "obj":
                    yield self.z.name(o), r[1]

    def lines(self, lst):
        ends = []
        for pc, p in enumerate(self.z.items(lst)):
            r = self.z.ref(p)
            while ends and pc > ends[-1]:
                ends.pop()
            if not r or r[0] != "obj" or r[1] not in self.z.objs:
                yield pc, 0, None, "?"
                continue
            o = r[1]
            b = struct.unpack_from(">H", self.z.d, o + 0x1A)[0]
            fl = struct.unpack_from(">H", self.z.d, o + 0x18)[0]
            yield pc, len(ends), o, "%s%s" % (self.op(o), " ->%d" % (pc + b) if 0 < b < 0x7FFF else "")
            if 0 < b < 0x7FFF:
                ends.append(pc + b)


def main():
    z = an_igz.load(sys.argv[1])
    learn_exe()
    learn(z)
    for p in ("permanent/bootstrap.bld", "permanent/global.bld"):
        if not sys.argv[1].endswith(p.split("/")[1]):
            q = an_igz.load(p)
            learn(q)
            if True:
                r = [q.ref(x) for x in q.items(q.at(q.u(q.raw[b"TOOR"][1])))]
                GLOBAL.extend(q.name(x[1]) if x and x[0] == "obj" else "?" for x in r)
    s = S(z)
    c, a = sys.argv[2], sys.argv[3:]
    if c == "list":
        for n, l in s.scripts():
            print("%6d %s" % (z.u(l + 8), n))
        return
    if c == "all":
        with open(a[0], "w", encoding="utf-8") as h:
            for n, l in s.scripts():
                h.write("\n######## %s\n" % n)
                for pc, ind, o, t in s.lines(l):
                    h.write("%5d %s%s\n" % (pc, "  " * ind, t))
        return
    pat = re.compile(a[0])
    n = int(a[1]) if len(a) > 1 else 200
    for name, l in s.scripts():
        on = False
        for pc, ind, o, t in s.lines(l):
            if c == "grep":
                if pat.search(t):
                    print("%s %d: %s" % (name.split("/")[-1], pc, t))
                continue
            if re.match(r"(DefineMacro|DefineStructure|UserBehavior|DefineMacroSpecialization) ", t):
                on = bool(pat.search(t))
                if on:
                    print("## %s" % name)
            if on and n:
                n -= 1
                print("%5d %s%s" % (pc, "  " * ind, t))


if __name__ == "__main__":
    main()
