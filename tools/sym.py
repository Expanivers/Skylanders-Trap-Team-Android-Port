"""Names for host addresses of a crash log: sym.py CRASHLOG | RVA... (needs build/win/wwhd.map of the same link)"""
import bisect, re, sys
args = sys.argv[1:]
if args and args[0].endswith(".log"):
    text = open(args[0], encoding="utf-8", errors="replace").read()
    args = re.findall(r"wwhd\.exe\+0x([0-9A-Fa-f]+)", text)
base, syms = 0, []
for line in open("C:/TrapPort/build/win/wwhd.map", encoding="utf-8", errors="replace"):
    m = re.search(r"Preferred load address is ([0-9a-fA-F]+)", line)
    if m: base = int(m[1], 16)
    m = re.match(r"\s*[0-9a-fA-F]{4}:[0-9a-fA-F]{8}\s+(\S+)\s+([0-9a-fA-F]{16})\s+(.*)", line)
    if m: syms.append((int(m[2], 16) - base, m[1], m[3].strip()))
syms.sort()
keys = [s[0] for s in syms]
for a in args:
    v = int(a, 16) - 1  # return address -> the call
    s = syms[max(0, bisect.bisect_right(keys, v) - 1)]
    print(f"{v:08X} {s[1][:150]} +{v - s[0]:X}  [{s[2].split()[-1]}]")
