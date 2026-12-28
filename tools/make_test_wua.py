"""A small .wua with made-up files, to test the setup's import: make_test_wua.py OUT.wua [MB] [other|noupdate]"""
import hashlib, os, struct, sys
out, mb, kind = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 60, sys.argv[3] if len(sys.argv) > 3 else ""
game, update = "0005000010181f00_v0", "0005000e10181f00_v16"
if kind == "other": game, update = "0005000010101c00_v0", "0005000e10101c00_v1"
R = lambda n: os.urandom(n)
files = {f"{game}/code/tfbGame_cafe.rpx": R(1000), f"{game}/meta/meta.xml": b"old", f"{game}/content/big.bin": R(mb << 20), f"{game}/content/sub/empty.txt": b"", f"{game}/content/sub/small.txt": b"hello"}
if kind != "noupdate": files.update({f"{update}/code/tfbGame_cafe.rpx": R(200000), f"{update}/content/update/u.pak": R(70000), f"{update}/meta/meta.xml": b"<menu/>"})
tree = {}
for p in files:
    d = tree
    for q in p.split("/")[:-1]: d = d.setdefault(q, {})
    d[p.split("/")[-1]] = p
names, entries, data = b"", [], b""
off = {}
for p, b in files.items(): off[p] = len(data); data += b
data += bytes(-len(data) % 65536)
def name(n):
    global names
    at = len(names); names += bytes([len(n)]) + n.encode(); return at
queue, entries = [(tree, 0)], [None]
while queue:
    d, i = queue.pop(0)
    first = len(entries); kids = list(d.items()); entries += [None] * len(kids)
    head = 0x7FFFFFFF if i == 0 else entries_name[i]
    entries[i] = struct.pack(">IIII", head, first, len(kids), 0)
    if i == 0: entries_name = {}
    for k, (n, v) in enumerate(kids):
        j = first + k; entries_name[j] = name(n)
        if isinstance(v, dict): queue.append((v, j))
        else: entries[j] = struct.pack(">IIII", entries_name[j] | 0x80000000, off[v] & 0xFFFFFFFF, len(files[v]), 0)
n = len(data) // 65536; rec = b""
for r in range((n + 15) // 16): rec += struct.pack(">Q16H", r * 16 * 65536, *[0xFFFF if r * 16 + k < n else 0 for k in range(16)])
parts, body, pos = [], b"", 0
for s in (data, rec, names, b"".join(entries), b"", b""): parts += [pos, len(s)]; body += s; pos += len(s)
foot = lambda h: struct.pack(">12Q", *parts) + h + struct.pack(">QII", pos + 144, 0x61BF3A01, 0x169F52D6)
open(out, "wb").write(body + foot(hashlib.sha256(body + foot(bytes(32))).digest())); print(out, pos + 144, "bytes")
