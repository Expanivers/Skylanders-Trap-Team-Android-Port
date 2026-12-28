#!/usr/bin/env python3
"""Checks texts1.txt and texts2.txt against the sources and writes runtime/src/overlay/texts.inc.

One text per line: English|French|Italian|Spanish|Dutch|Danish|Finnish|Norwegian|Swedish ("\\n": a new line). German and
English are in the sources, as tr("German", "English"); the English text is the key. The app reads the files themselves
(Texts.java). A text without a line here is shown in English."""
import glob
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SWAP = os.path.dirname(HERE)


def c_text(s):  # adjacent C literals -> text
    out = bytearray()
    for body in re.findall(r'"((?:[^"\\]|\\.)*)"', s):
        i = 0
        while i < len(body):
            if body[i] != "\\":
                out += body[i].encode()
                i += 1
            elif body[i + 1] == "x":
                h = re.match(r"[0-9A-Fa-f]{1,2}", body[i + 2:])[0]
                out.append(int(h, 16))
                i += 2 + len(h)
            else:
                out += {"n": b"\n", '"': b'"', "\\": b"\\", "t": b"\t"}[body[i + 1]]
                i += 2
    return out.decode()


def java_text(s):
    return "".join(re.sub(r"\\(.)", lambda m: {"n": "\n"}.get(m[1], m[1]), b) for b in re.findall(r'"((?:[^"\\]|\\.)*)"', s))


def used():
    lit = r'((?:"(?:[^"\\]|\\.)*"\s*)+)'
    jlit = r'("(?:[^"\\]|\\.)*"(?:\s*\+\s*"(?:[^"\\]|\\.)*")*)'
    keys = {}
    for f in glob.glob(SWAP + "/runtime/src/**/*.*", recursive=True):
        if not f.endswith((".cpp", ".h")):
            continue
        t = open(f, encoding="utf-8").read()
        name = os.path.basename(f)
        if "tr(" not in t and name != "swap_options.cpp":
            continue
        found = re.findall(r"\btr\(\s*" + lit + r",\s*" + lit + r"\)", t)
        if "lang::Text" in t:
            found += re.findall(r"\{\s*" + lit + r",\s*" + lit + r"\}", t)
        if name == "progress_cheat.cpp":  # its groups and messages
            found += re.findall(r"\bsay\(\s*" + lit + r",\s*" + lit + r"\)", t)
            found += re.findall(r"\bgroup\(\w+, " + lit + r", " + lit + r"\)", t)
            for a, b in re.findall(r"\{\"\w+\", \w+(?:, \w+)*, " + lit + r", " + lit + r"(?:, \"|\})", t):
                found.append((a, b))
            found += re.findall(r", " + lit + r", " + lit + r"\},", t)
        for _, en in found:
            keys.setdefault(c_text(en), name)
    for f in glob.glob(SWAP + "/android/app/src/main/java/**/*.java", recursive=True):
        t = open(f, encoding="utf-8").read()
        for _, en in re.findall(r"\btr\(\s*" + jlit + r",\s*" + jlit + r"\)", t):
            keys.setdefault(java_text(en), os.path.basename(f))
    return keys


def quote(s):  # UTF-8 as it is; the compilers get the sources as UTF-8
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n") + '"'


rows, bad = {}, 0
for name in ("texts1.txt", "texts2.txt"):
    for n, line in enumerate(open(os.path.join(HERE, name), encoding="utf-8"), 1):
        cells = [c.replace("\\n", "\n") for c in line.rstrip("\n").split("|")]
        spec = [sorted(re.findall(r"%[.\d]*[dfs%]", c)) for c in cells]
        order = [re.findall(r"%[.\d]*[dfs%]", c) for c in cells]
        if len(cells) != 9 or cells[0] in rows or any(not c for c in cells) or any(o != order[0] for o in order):
            print(f"{name}:{n}: wrong: {line[:70]!r} {[i for i, o in enumerate(order) if o != order[0]]}")
            bad += 1
            continue
        rows[cells[0]] = cells[1:]
keys = used()
plain = re.compile(r"^(?:common|[ABXYLR]|Z[LR]|\d+|English|Original|)$")  # the same everywhere
for k, f in keys.items():
    if k not in rows and not plain.match(k):
        print(f"no translation ({f}): {k!r}")
        bad += 1
for k in rows:
    if k not in keys:
        print("not used:", repr(k))
with open(os.path.join(SWAP, "runtime/src/overlay/texts.inc"), "w", encoding="utf-8", newline="\n") as f:
    f.write("// Made by translations/make_texts.py. English, then French, Italian, Spanish, Dutch, Danish, Finnish, Norwegian, Swedish\n")
    for k, v in rows.items():
        f.write("{" + ", ".join(quote(s) for s in [k] + v) + "},\n")
print(len(rows), "texts,", bad, "problems")
sys.exit(bad > 0)
