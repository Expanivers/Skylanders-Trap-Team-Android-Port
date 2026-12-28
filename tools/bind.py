#!/usr/bin/env python3
"""Script bindings of the game: name -> native function. usage: bind.py REGEX [MAX]
The classes keep an array of name pointers and one of function pointers of the same order; prints the raw words
around a name's pointer when the function array cannot be told."""
import re, struct, sys
sys.path.insert(0, "C:/TrapPort/wwhd/tools")
from rpx import Rpx
r = Rpx(r"C:\TrapPort\game\code\tfbGame_cafe.rpx")
S = [r.by_name[n] for n in (".rodata", ".data", ".sdata", ".sdata2")]
def word(a):
    for s in S:
        if s.addr <= a < s.addr + len(s.data) - 3: return struct.unpack(">I", s.data[a - s.addr:a - s.addr + 4])[0]
    return 0
def text(a):
    for s in S:
        if s.addr <= a < s.addr + len(s.data):
            e = s.data.index(b"\0", a - s.addr); return s.data[a - s.addr:e].decode("latin1")
    return ""
P = {}
for s in S:
    for i in range(0, len(s.data) - 3, 4):
        w = struct.unpack(">I", s.data[i:i + 4])[0]
        if 0x10000000 <= w < 0x10600000: P.setdefault(w, []).append(s.addr + i)
if __name__ == "__main__":
    pat = re.compile(sys.argv[1]); n = int(sys.argv[2]) if len(sys.argv) > 2 else 40
    for s in S:
        for m in re.finditer(rb"[\x20-\x7e]{5,}", s.data):
            for k in range(min(4, len(m.group()))):
                t = m.group()[k:].decode()
                a = s.addr + m.start() + k
                if a in P and pat.search(t) and n:
                    n -= 1
                    for q in P[a][:2]:
                        print("%08X %-46s @%08X: %s" % (a, t[:46], q, " ".join("%08X" % word(q + 4 * i) for i in range(-3, 6))))
