#!/usr/bin/env python3
"""Search the game's data strings. usage: strings.py REGEX [MAX]  -> address and string"""
import os
import re
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "wwhd", "tools"))
from rpx import Rpx

r = Rpx(r"C:\TrapPort\game\code\tfbGame_cafe.rpx")
pat, n = re.compile(sys.argv[1], re.I), int(sys.argv[2]) if len(sys.argv) > 2 else 100
for name in (".rodata", ".data", ".sdata", ".sdata2"):
    s = r.by_name[name]
    for m in re.finditer(rb"[\x20-\x7e]{4,}", s.data):
        t = m.group().decode()
        if pat.search(t):
            print("%08X %s" % (s.addr + m.start(), t[:180]))
            n -= 1
            if n <= 0:
                sys.exit()
