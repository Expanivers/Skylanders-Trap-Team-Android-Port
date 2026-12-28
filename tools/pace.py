#!/usr/bin/env python3
"""When did the game's pictures really reach the phone's screen? pace.py [seconds] [serial]
Reads SurfaceFlinger's record of the game's layer (127 frames a time) and prints how long each stayed."""
import collections
import re
import subprocess
import sys
import time

ADB = r"C:\Android\Sdk\platform-tools\adb.exe"
secs = float(sys.argv[1]) if len(sys.argv) > 1 else 20
serial = sys.argv[2] if len(sys.argv) > 2 else "PHONE-IP:5555"


def sh(cmd):
    return subprocess.run([ADB, "-s", serial, "shell", cmd], capture_output=True, text=True, errors="replace").stdout


layers = [l.strip() for l in sh("dumpsys SurfaceFlinger --list").splitlines() if "trapteam" in l]
best = None
for l in layers:
    m = re.search(r"((?:[0-9a-f]+ )?SurfaceView.*?trapteam.*?#\d+)", l)
    for name in {l, m[1] if m else l, re.sub(r"^RequestedLayerState\{(.*?) parentId.*", r"\1", l)}:
        rows = sh("dumpsys SurfaceFlinger --latency '%s'" % name).split("\n")
        n = sum(1 for r in rows[1:] if len(r.split()) == 3 and r.split()[1] not in ("0", "9223372036854775807"))
        if n and (not best or n > best[1]):
            best = (name, n)
if not best:
    sys.exit("no layer with frame times: " + " | ".join(layers))
seen, period, end = {}, 0, time.time() + secs
while time.time() < end:
    rows = sh("dumpsys SurfaceFlinger --latency '%s'" % best[0]).split("\n")
    period = int(rows[0].split()[0])
    for r in rows[1:]:
        v = r.split()
        if len(v) == 3 and v[1] not in ("0", "9223372036854775807"):
            seen[int(v[1])] = 1
    time.sleep(1.5)
t = sorted(seen)
d = [(b - a) / 1e6 for a, b in zip(t, t[1:])]
if not d:
    sys.exit("no frames")
p = period / 1e6
steps = collections.Counter(round(x / p) for x in d if x < 1000)
usual = steps.most_common(1)[0][0]
off = [x for x in d if round(x / p) != usual]
print(f"{best[0][:60]}  display period {p:.2f} ms, {len(d)} pictures in {(t[-1]-t[0])/1e9:.1f} s = {len(d)/((t[-1]-t[0])/1e9):.2f} per second")
print("shown for n refreshes:", ", ".join(f"{k}: {v} ({100*v/len(d):.1f} %)" for k, v in sorted(steps.items())))
print(f"uneven: {100*len(off)/len(d):.1f} %; longest {max(d):.1f} ms; over 45 ms: {sum(x > 45 for x in d)}")
