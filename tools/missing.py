#!/usr/bin/env python3
"""List imports the game uses that no runtime source defines. usage: missing.py GEN SRC_DIR..."""
import glob
import os
import re
import sys

gen, dirs = sys.argv[1], sys.argv[2:]
text = ""
for d in dirs:
    for ext in ("c", "cpp", "h"):
        for p in glob.glob(os.path.join(d, "**", "*." + ext), recursive=True):
            text += open(p, encoding="utf-8", errors="replace").read() + "\n"
lib, missing, have = None, {}, {}
for line in open(os.path.join(gen, "used_imports.txt")):
    line = line.strip()
    if line.startswith("["):
        lib = line[1:-1]
        continue
    if not line:
        continue
    ident = "imp_%s_%s" % (re.sub(r"\W", "_", lib.replace(".rpl", "")), re.sub(r"\W", "_", line))
    # defined directly, or through a macro taking the bare name
    hit = re.search(r"\b%s\b" % ident, text) or re.search(r"\b[A-Z_0-9]+\(\s*(?:\w+\s*,\s*)?\"?%s\"?\s*[,)]" % re.escape(line), text)
    (have if hit else missing).setdefault(lib, []).append(line)
for l in sorted(set(have) | set(missing)):
    print("[%s] have %d, missing %d" % (l, len(have.get(l, [])), len(missing.get(l, []))))
    if l in missing:
        print("   " + " ".join(missing[l]))
