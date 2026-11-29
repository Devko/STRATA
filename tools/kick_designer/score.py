"""Kick scoring against reference one-shots (method from the 2026-11-28 benchmark thread):

  ATK   octave bands of the attack, 0.5 ms before the onset to 20 ms after, under a Tukey window
        with 0.5 ms tapers (a Hann window would hide the tick);
  LOOP  octave bands of the hit tiled four-on-the-floor at 132 BPM (8 beats), the way it sits in
        a track: the length and the tail count here;
  TAIL  30-150 Hz level 100-200, 200-300, 300-400 ms after the onset, dB relative to the first
        50 ms (how long the low end hangs on between hits);
  SWEEP the body's pitch over time, semitones above its own settled pitch at 10/20/40/80/150 ms
        (from zero crossings of the 30-400 Hz band), and the settled f0 in Hz.

Bands are dB relative to the loudest band, floored at -60. score = mean |dB| of ATK + LOOP over 63 Hz-8 kHz
(the number earlier threads used, so figures compare) + half the mean |dB| of TAIL.

    python score.py --profile REFGLOB...                 per-file metrics
    python score.py REFGLOB... -- FILES...               score files against the refs' median
"""
import glob
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wavio import load48  # noqa: E402

SR = 48000
C = [31, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000]
TAILW = [(100, 200), (200, 300), (300, 400)]
SWEEPT = [10, 20, 40, 80, 150]


def octbands(y, nfft=1 << 18):
    s = np.abs(np.fft.rfft(y, nfft)) ** 2
    f = np.fft.rfftfreq(nfft, 1 / SR)
    o = np.array([10 * np.log10(s[(f >= c / 1.414) & (f < c * 1.414)].sum() + 1e-30) for c in C])
    return o - o.max()


def onset(x):
    return int(np.argmax(np.abs(x) > 0.05 * np.abs(x).max()))


def first_hit(x, bpm=132):
    on = max(0, onset(x) - 24)
    return x[on:on + int(SR * 60 / bpm)]


def attack(x):
    n = int(0.0205 * SR)
    seg = x[:n]
    if len(seg) < n:
        seg = np.pad(seg, (0, n - len(seg)))
    t = int(0.0005 * SR)
    w = np.ones(n)
    r = 0.5 * (1 - np.cos(np.pi * np.arange(t) / t))
    w[:t] = r
    w[-t:] = r[::-1]
    return octbands(seg * w)


def loop(x, bpm=132, beats=8):
    beat = int(SR * 60 / bpm)
    x = x[:beat]
    y = np.zeros(beat * beats)
    for k in range(beats):
        y[k * beat:k * beat + len(x)] += x
    return octbands(y * np.hanning(len(y)))


def _band(x, lo, hi):
    pad = 4800
    xp = np.concatenate([np.zeros(pad), x, np.zeros(pad)])
    X = np.fft.rfft(xp)
    f = np.fft.rfftfreq(len(xp), 1 / SR)
    return np.fft.irfft(X * ((f >= lo) & (f < hi)), len(xp))[pad:-pad]


def tail(x):
    beat = int(SR * 60 / 132)
    seg = np.pad(x[:beat], (0, max(0, beat - len(x))))
    lo = _band(seg, 30, 150)
    ref = np.sqrt((lo[:2400] ** 2).mean()) + 1e-12
    return np.array([20 * np.log10(np.sqrt((lo[a * 48:b * 48] ** 2).mean()) / ref + 1e-9) for a, b in TAILW])


def sweep(x):
    """(semitones above settled pitch at SWEEPT ms, settled f0 Hz)."""
    lo = _band(x[:int(0.4 * SR)], 30, 400)
    s = np.signbit(lo)
    up = np.where(s[:-1] & ~s[1:])[0]
    if len(up) < 4:
        return np.zeros(len(SWEEPT)), 0.0
    # sub-sample crossing positions
    frac = lo[up] / (lo[up] - lo[up + 1])
    tc = (up + frac) / SR
    per = np.diff(tc)
    tm = 0.5 * (tc[1:] + tc[:-1]) * 1000
    f = 1 / per
    late = f[(tm > 150) & (tm < 350)]
    f0 = float(np.median(late)) if len(late) else float(f[-1])
    st = np.array([12 * np.log2(np.interp(t, tm, f) / f0) for t in SWEEPT])
    return st, f0


def metrics(path_or_x):
    x = load48(path_or_x) if isinstance(path_or_x, str) else path_or_x
    h = first_hit(x)
    st, f0 = sweep(h)
    return {"atk": attack(h), "loop": loop(h), "tail": tail(h), "sweep": st, "f0": f0,
            "len_ms": len(np.trim_zeros(np.where(np.abs(x) > 10 ** (-60 / 20), x, 0), "b")) / 48}


def ref_profile(globs):
    files = [p for g in globs for p in sorted(glob.glob(g)) if p.lower().endswith(".wav")]
    ms = [metrics(p) for p in files]
    return {k: np.median([m[k] for m in ms], axis=0) for k in ("atk", "loop", "tail", "sweep", "f0")}, len(files)


FLOOR = -60.0     # bands below this are inaudible next to the loudest: compare them as equal


def score(m, ref):
    fl = lambda v: np.maximum(v[1:9], FLOOR)  # noqa: E731
    da = fl(m["atk"]) - fl(ref["atk"])
    dl = fl(m["loop"]) - fl(ref["loop"])
    dt = m["tail"] - ref["tail"]
    band = np.abs(da).mean() + np.abs(dl).mean()
    return {"band": band, "tail": np.abs(dt).mean(), "total": band + 0.5 * np.abs(dt).mean(),
            "da": da, "dl": dl, "dt": dt}


def fmt_row(v, w=6):
    return " ".join(f"{x:{w}.1f}" for x in v)


def main(argv):
    if argv and argv[0] == "--profile":
        for g in argv[1:]:
            for p in sorted(glob.glob(g)):
                m = metrics(p)
                print(f"{os.path.basename(p)[:30]:30s} f0 {m['f0']:5.1f} len {m['len_ms']:4.0f} "
                      f"sweep {fmt_row(m['sweep'], 5)} tail {fmt_row(m['tail'], 5)}")
                print(f"{'':30s} ATK {fmt_row(m['atk'][1:9], 5)}  LOOP {fmt_row(m['loop'][1:9], 5)}")
        return
    i = argv.index("--")
    ref, n = ref_profile(argv[:i])
    print(f"refs: {n} files; median f0 {ref['f0']:.1f} Hz; sweep st {fmt_row(ref['sweep'], 5)}; tail {fmt_row(ref['tail'], 5)}")
    print(f"REF ATK  {fmt_row(ref['atk'][1:9])}")
    print(f"REF LOOP {fmt_row(ref['loop'][1:9])}")
    rows = []
    for g in argv[i + 1:]:
        for p in sorted(glob.glob(g)):
            m = metrics(p)
            rows.append((score(m, ref), os.path.basename(p), m))
    for s, name, m in sorted(rows, key=lambda r: r[0]["total"]):
        print(f"{s['total']:5.1f} (band {s['band']:4.1f} tail {s['tail']:4.1f}) {name[:26]:26s} "
              f"A {' '.join(f'{v:+3.0f}' for v in s['da'])}  L {' '.join(f'{v:+3.0f}' for v in s['dl'])}"
              f"  T {' '.join(f'{v:+3.0f}' for v in s['dt'])}  f0 {m['f0']:.0f}")


if __name__ == "__main__":
    main(sys.argv[1:])
