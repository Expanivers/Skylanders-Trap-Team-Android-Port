"""Measures a raw recording (48 kHz stereo) made with SDL_AUDIO_DRIVER=disk: audio_check.py FILE [s16|f32]"""
import array, math, sys
raw = open(sys.argv[1], "rb").read()
raw = raw[:len(raw) // 8 * 8]
kind = sys.argv[2] if len(sys.argv) > 2 else None
if not kind:
    probe = array.array("f", raw[len(raw) // 2 // 8 * 8:][:800000])
    ok = sum(1 for v in probe if v == v and (v == 0 or 1e-7 < abs(v) < 4))
    kind = "f32" if ok > .97 * len(probe) else "s16"
a = array.array("f" if kind == "f32" else "h", raw)
k = 1.0 if kind == "f32" else 1 / 32768
L, R = a[0::2], a[1::2]
r, n = 48000, len(L)
peak = max(max(L), -min(L), max(R), -min(R)) * k
clip = sum(1 for v in L if abs(v) * k >= .9999) + sum(1 for v in R if abs(v) * k >= .9999)
print(f"{kind}, {n/r:.1f} s, peak {peak:.3f}, clipped samples {clip}, DC {sum(L)*k/n:+.5f}")
levels, clicks, drops, run = [], [], [], 0
B = 4800
for i in range(0, n - B, B):  # 0.1 s blocks
    b = L[i:i + B]
    rms = math.sqrt(sum(v * v for v in b) / B) * k
    levels.append(rms)
    d = [abs(y - x) for x, y in zip(b, b[1:])]
    m, dm = max(d) * k, math.sqrt(sum(v * v for v in d) / B) * k
    if m > .15 and m > 14 * dm: clicks.append(i / r)
start = None
for i in range(0, n):  # exact silence inside sound, 1-100 ms
    if L[i] == 0 and R[i] == 0:
        if start is None: start = i
    elif start is not None:
        g = i - start
        if 48 <= g <= 4800 and start > 480:
            if max(abs(v) for v in L[start-480:start]) * k > .02 and max(abs(v) for v in L[i:i+480]) * k > .02:
                drops.append((round(start / r, 2), round(g / 48, 1)))
        start = None
print(f"dropouts (s, ms): {len(drops)} {drops[:10]}")
print(f"click-like jumps: {len(clicks)} at {[round(c, 1) for c in clicks[:12]]}")
sec = [math.sqrt(sum(x * x for x in levels[i:i+10]) / 10) for i in range(0, len(levels) - 9, 10)]
print("dB per second:", " ".join("--" if x < 1e-6 else f"{20*math.log10(x):.0f}" for x in sec))
print("same signal left and right:", L == R)
