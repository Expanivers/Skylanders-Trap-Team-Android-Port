"""Finds faults in a WWHD_AUDIO_DUMP recording: audio_faults.py FILE.wav  (clicks, holes, repeated pieces, clipping)"""
import sys, numpy as np
R = 48000
raw = np.fromfile(sys.argv[1], dtype="<i2", offset=44)
x = raw[:len(raw) // 2 * 2].reshape(-1, 2).astype(np.float32) / 32768
m = x.mean(1); n = len(m)
print(f"{n/R:.1f} s, peak {np.abs(x).max():.3f}, full scale samples {int((np.abs(x) >= .9999).sum())}")
B = R // 2
rms = np.array([np.sqrt((m[i:i+B]**2).mean()) for i in range(0, n - B, B)])
print("dB per 0.5 s:", " ".join("--" if v < 1e-5 else f"{20*np.log10(v):.0f}" for v in rms))
def merge(t, gap=.05):
    out = []
    for v in t:
        if not out or v - out[-1] > gap: out.append(v)
    return out
# clicks: the third difference far above its surroundings (20 ms)
hits = []
for ch in (0, 1):
    d = np.abs(np.diff(x[:, ch], 3)); W = 960
    k = len(d) // W; e = d[:k*W].reshape(k, W); med = np.median(e, 1) + 2e-4; mx = e.max(1)
    for i in np.nonzero((mx > .04) & (mx > 25 * med))[0]: hits.append((i * W + int(e[i].argmax())) / R)
c = merge(sorted(hits)); print(f"clicks {len(c)}:", [round(v, 2) for v in c[:40]])
# holes: digital silence of 1 to 300 ms with sound on both sides
z = np.concatenate([[0], (np.abs(x).max(1) < 1.5/32768).astype(np.int8), [0]]); s = np.nonzero(np.diff(z) == 1)[0]; f = np.nonzero(np.diff(z) == -1)[0]
h = [(round(a / R, 2), round((b - a) / 48, 1)) for a, b in zip(s, f) if 48 <= b - a <= 14400 and a > 480 and np.abs(m[a-480:a]).max() > .02 and b + 480 < n and np.abs(m[b:b+480]).max() > .02]
print(f"holes {len(h)}:", h[:30])
# repeats: a 15 ms piece that also came 5 to 300 ms before, nearly the same
W, H, L = 720, 480, 14400; rep = []
for i in range(L + W, n - W, H):
    p = m[i:i+W]; ep = float(p @ p)
    if ep < W * 1e-4: continue
    q = m[i-L:i+W-240]
    N = 16384 if len(q) + W <= 16384 else 32768
    cc = np.fft.irfft(np.fft.rfft(q, N) * np.conj(np.fft.rfft(p, N)), N)[:len(q)-W+1]
    cs = np.concatenate([[0], np.cumsum(q.astype(np.float64)**2)]); eq = cs[W:] - cs[:-W]
    r = cc / np.sqrt(np.maximum(eq * ep, 1e-9)); j = int(r.argmax())
    if r[j] > .985 and .7 < np.sqrt(ep / max(eq[j], 1e-9)) < 1.4: rep.append((i / R, round((L - j) / 48, 1), round(float(r[j]), 4)))
print(f"repeated pieces {len(rep)}:", [(round(a, 2), l, q) for a, l, q in rep[:40]])
if rep:
    l, k = np.unique([round(b) for _, b, _ in rep], return_counts=True); o = np.argsort(-k)[:8]; print("usual distances (ms: times):", {int(l[i]): int(k[i]) for i in o})
