#!/usr/bin/env python3
"""Compares the voices in a WWHD_AUDIO_DUMP recording with the game's own files (FSB5, IMA ADPCM, unpacked with iga.py).
usage: voice_check.py RECORDING.wav VOICE.enc...    For each voice that is heard: where, how loud, whether its pieces come
at the right time (jumps, repeats) and how much of what is heard in its band is not the voice."""
import struct, sys
import numpy as np
R = 48000
STEP = [7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767]
IDX = [-1,-1,-1,-1,2,4,6,8] * 2
RATE = {1: 8000, 2: 11000, 3: 11025, 4: 16000, 5: 22050, 6: 24000, 7: 32000, 8: 44100, 9: 48000}
def decode(path):
    d = open(path, "rb").read()
    head, names, size, mode = struct.unpack("<4I", d[12:28])
    q = struct.unpack("<Q", d[60:68])[0]
    rate, ch, n = RATE[q >> 1 & 15], (q >> 5 & 1) + 1, q >> 34
    assert d[:4] == b"FSB5" and mode == 7 and ch == 1, (mode, ch)
    p, out = 60 + head + names, []
    while p + 36 <= len(d) and len(out) < n:
        v, i = struct.unpack("<hB", d[p:p + 3]); i = min(i, 88)
        for b in d[p + 4:p + 36]:
            for c in (b & 15, b >> 4):
                s = STEP[i]; e = s >> 3
                if c & 1: e += s >> 2
                if c & 2: e += s >> 1
                if c & 4: e += s
                v = max(-32768, min(32767, v - e if c & 8 else v + e)); i = max(0, min(88, i + IDX[c])); out.append(v)
        p += 36
    return np.array(out[:n], float), rate
def to48(x, rate):
    n = int(len(x) * R / rate); X = np.fft.rfft(x); Y = np.zeros(n // 2 + 1, complex); k = min(len(X), len(Y)); Y[:k] = X[:k]
    return np.fft.irfft(Y, n) * n / len(x)
if __name__ == "__main__":
    raw = np.fromfile(sys.argv[1], dtype="<i2", offset=44); m = raw[:len(raw) // 2 * 2].reshape(-1, 2).astype(float).mean(1)
    N = 1 << int(np.ceil(np.log2(len(m) + R * 30))); M = np.fft.rfft(m, N)
    for path in sys.argv[2:]:
        v = to48(*decode(path)); v = v[:R * 25]
        c = np.fft.irfft(M * np.conj(np.fft.rfft(v, N)), N)[:len(m)]; at = int(np.abs(c).argmax())
        seg = m[at:at + len(v)]; w = v[:len(seg)]
        r = c[at] / np.sqrt((w @ w) * (seg @ seg) + 1)
        if abs(r) < .3: continue
        W, lag, gain, bad = 2400, [], [], []
        for i in range(0, len(w) - W, W):
            a = w[i:i + W]; ea = a @ a
            if ea < W * 300 ** 2: continue
            lo = max(0, at + i - 7200); b = m[lo:at + i + W + 7200]
            k = np.correlate(b, a, "valid"); j = int(np.abs(k).argmax()); q = b[j:j + W]
            lag.append((lo + j) - (at + i)); gain.append(k[j] / ea); bad.append(np.abs(k[j]) / np.sqrt(ea * (q @ q)))
        lag, gain, bad = map(np.array, (lag, gain, bad)); jumps = int((np.abs(np.diff(lag)) > 30).sum())
        print(f"{path.split('/')[-1]:20} at {at/R:6.2f} s, {len(w)/R:4.1f} s long, likeness {r:.3f}; pieces {len(lag)}: likeness median {np.median(bad):.3f}, worst {bad.min():.2f}; gain {np.median(gain):.2f} ({gain.min():.2f} to {gain.max():.2f}); offsets {lag.min()}..{lag.max()}, jumps {jumps}")
