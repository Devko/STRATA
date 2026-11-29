"""DSP building blocks for the offline kick designer, numpy only (no scipy).

Linear filters are applied in the frequency domain: each RBJ biquad's exact response H(e^jw) is
evaluated on a long FFT grid and multiplied in, which equals running the IIR (causal, same phase)
as long as the padding outlasts the impulse response; filt() pads by a second. Nonlinear stages
run 4x oversampled through band-limited FFT resampling, and the waveshapers are first-order
antiderivative anti-aliased (ADAA, Parker et al. 2016) on top. Envelope followers run at a 1 ms
control rate in a short Python loop and are interpolated back to audio rate."""
import numpy as np

SR = 48000


# --- resampling -------------------------------------------------------------------------------

def resample(x, sr_in, sr_out):
    """Band-limited FFT resample. Pads 50 ms of silence each side so the circular FFT does not
    wrap the tail into the head, then trims."""
    if sr_in == sr_out:
        return np.asarray(x, dtype=np.float64)
    pad = int(0.05 * sr_in)
    xp = np.concatenate([np.zeros(pad), x, np.zeros(pad)])
    n = len(xp)
    m = int(round(n * sr_out / sr_in))
    X = np.fft.rfft(xp)
    Y = np.zeros(m // 2 + 1, dtype=complex)
    k = min(len(X), len(Y))
    Y[:k] = X[:k]
    y = np.fft.irfft(Y, m) * (m / n)
    p2 = int(round(pad * sr_out / sr_in))
    return y[p2:p2 + int(round(len(x) * sr_out / sr_in))]


def upsample(x, k):
    n = len(x)
    X = np.fft.rfft(x)
    Y = np.zeros(n * k // 2 + 1, dtype=complex)
    Y[:len(X)] = X
    return np.fft.irfft(Y, n * k) * k


def downsample(y, k):
    m = len(y)
    n = m // k
    Y = np.fft.rfft(y)
    X = Y[:n // 2 + 1].copy()
    if n % 2 == 0:
        X[-1] = X[-1].real            # Nyquist bin of a real signal
    return np.fft.irfft(X, n) / k


def oversampled(x, fn, k=4, circular=False):
    """Run a memoryless (or vectorised) nonlinearity at k times the rate, band-limited both ways.
    The signal is padded so the circular FFT never wraps; a loop (circular=True) is not padded, so
    its seam stays seamless."""
    if circular:
        return downsample(fn(upsample(x, k)), k)
    pad = 2048
    xp = np.concatenate([np.zeros(pad), x, np.zeros(pad)])
    y = downsample(fn(upsample(xp, k)), k)
    return y[pad:pad + len(x)]


# --- biquads (RBJ cookbook), applied by frequency response -------------------------------------

def biquad(kind, f, q=0.7071, gain_db=0.0, sr=SR):
    w0 = 2 * np.pi * f / sr
    c, s = np.cos(w0), np.sin(w0)
    al = s / (2 * q)
    A = 10 ** (gain_db / 40)
    if kind == "lp":
        b = [(1 - c) / 2, 1 - c, (1 - c) / 2]; a = [1 + al, -2 * c, 1 - al]
    elif kind == "hp":
        b = [(1 + c) / 2, -(1 + c), (1 + c) / 2]; a = [1 + al, -2 * c, 1 - al]
    elif kind == "bell":
        b = [1 + al * A, -2 * c, 1 - al * A]; a = [1 + al / A, -2 * c, 1 - al / A]
    elif kind == "bp":                       # constant 0 dB peak gain
        b = [al, 0, -al]; a = [1 + al, -2 * c, 1 - al]
    elif kind in ("lowshelf", "highshelf"):
        sq = 2 * np.sqrt(A) * al
        if kind == "lowshelf":
            b = [A * ((A + 1) - (A - 1) * c + sq), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - sq)]
            a = [(A + 1) + (A - 1) * c + sq, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - sq]
        else:
            b = [A * ((A + 1) + (A - 1) * c + sq), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sq)]
            a = [(A + 1) - (A - 1) * c + sq, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sq]
    else:
        raise ValueError(kind)
    return np.array(b) / a[0], np.array(a) / a[0]


BUTTER4_Q = (0.5412, 1.3066)


def lp4(f):
    return [biquad("lp", f, q) for q in BUTTER4_Q]


def hp4(f):
    return [biquad("hp", f, q) for q in BUTTER4_Q]


def lp2(f, q=0.7071):
    return [biquad("lp", f, q)]


def hp2(f, q=0.7071):
    return [biquad("hp", f, q)]


def response(sections, n):
    """Product of the sections' responses on an n-point rfft grid."""
    z = np.exp(-1j * np.pi * np.arange(n // 2 + 1) / (n // 2))
    H = np.ones(n // 2 + 1, dtype=complex)
    for b, a in sections:
        H *= (b[0] + b[1] * z + b[2] * z * z) / (a[0] + a[1] * z + a[2] * z * z)
    return H


def _nfft(n):
    return 1 << int(np.ceil(np.log2(n)))


def filt(x, sections, tail=SR, circular=False):
    """Run a cascade of biquads over x. circular=True filters a loop seamlessly (its own tail
    wraps round to its head), for rumble loops."""
    if not sections:
        return np.array(x, dtype=np.float64)
    if circular:
        n = len(x)
        return np.fft.irfft(np.fft.rfft(x) * response(sections, n), n) if n % 2 == 0 else \
            filt(np.concatenate([x, x]), sections, tail, False)[n:]
    n = _nfft(len(x) + tail)
    y = np.fft.irfft(np.fft.rfft(x, n) * response(sections, n), n)
    return y[:len(x)]


def fftconv(x, h, circular=False):
    if circular:
        n = len(x)
        hh = np.zeros(n)
        for i in range(0, len(h), n):       # fold a long IR onto the loop
            seg = h[i:i + n]
            hh[:len(seg)] += seg
        return np.fft.irfft(np.fft.rfft(x) * np.fft.rfft(hh), n)
    n = _nfft(len(x) + len(h))
    return np.fft.irfft(np.fft.rfft(x, n) * np.fft.rfft(h, n), n)[:len(x)]


# --- waveshapers, ADAA --------------------------------------------------------------------------

def _logcosh(u):
    a = np.abs(u)
    return a + np.log1p(np.exp(-2 * a)) - np.log(2.0)


def adaa(u, f, F):
    """First-order ADAA: (F(u[n]) - F(u[n-1])) / (u[n] - u[n-1]), f at the midpoint when the step
    is tiny."""
    up = np.concatenate([[u[0]], u[:-1]])
    d = u - up
    small = np.abs(d) < 1e-6
    safe = np.where(small, 1.0, d)
    return np.where(small, f(0.5 * (u + up)), (F(u) - F(up)) / safe)


def drive_asym(x, drive_db, bias=0.0, k=4, circular=False):
    """Asymmetric tanh saturation: tanh(g*x + bias) - tanh(bias), normalised so a small signal
    keeps unit gain, ADAA and k-times oversampled. The DC this makes is removed by the caller's
    high-pass (render chain has one after drive)."""
    if drive_db <= 0 and bias == 0:
        return x
    g = 10 ** (drive_db / 20)
    sech2 = 1 - np.tanh(bias) ** 2

    def fn(v):
        u = g * v + bias
        y = adaa(u, np.tanh, _logcosh) - np.tanh(bias)
        return y / (g * sech2)
    return oversampled(x, fn, k, circular)


def softclip(x, ceiling=0.98, knee=0.5, k=4, circular=False):
    """Final clipper: linear up to knee*ceiling, then a tanh shoulder to the ceiling. ADAA on the
    tanh part via a smooth cubic-free formulation: y = c*tanh(x/c) applied above the knee only."""
    c = ceiling
    t = knee * c
    r = c - t

    def f(v):
        a = np.abs(v)
        over = np.maximum(a - t, 0)
        return np.sign(v) * np.where(a <= t, a, t + r * np.tanh(over / r))

    def F(v):
        a = np.abs(v)
        over = np.maximum(a - t, 0)
        return np.where(a <= t, 0.5 * a * a, 0.5 * t * t + t * over + r * r * _logcosh(over / r))

    return oversampled(x, lambda v: adaa(v, f, F), k, circular)


# --- envelopes and dynamics --------------------------------------------------------------------

HOP = 48          # 1 ms control rate at 48 kHz


def follower(x, att_ms, rel_ms, rms=True):
    """Peak/RMS envelope at 1 ms hops with one-pole attack/release, back at audio rate."""
    n = len(x)
    m = (n + HOP - 1) // HOP
    xp = np.pad(x, (0, m * HOP - n)).reshape(m, HOP)
    lvl = np.sqrt((xp ** 2).mean(axis=1)) if rms else np.abs(xp).max(axis=1)
    aa = np.exp(-1.0 / max(att_ms, 0.01))
    ar = np.exp(-1.0 / max(rel_ms, 0.01))
    env = np.empty(m)
    e = 0.0
    for i in range(m):
        v = lvl[i]
        c = aa if v > e else ar
        e = c * e + (1 - c) * v
        env[i] = e
    return np.interp(np.arange(n), np.arange(m) * HOP + HOP / 2, env)


def db(v):
    return 20 * np.log10(np.maximum(v, 1e-12))


def compress(x, thr_db, ratio_down=4.0, ratio_up=1.0, max_up_db=12.0, att_ms=1.0, rel_ms=60.0,
             key=None, floor_db=-60.0):
    """Down- and upward compressor. Above thr: ratio_down. Below thr (and above floor, so silence
    is not pumped up): upward with ratio_up, at most max_up_db of gain."""
    env = follower(x if key is None else key, att_ms, rel_ms)
    e = db(env)
    gain = np.zeros_like(e)
    above = e > thr_db
    gain[above] = (thr_db - e[above]) * (1 - 1 / ratio_down)
    below = (~above) & (e > floor_db)
    if ratio_up > 1:
        gain[below] = np.minimum((thr_db - e[below]) * (1 - 1 / ratio_up), max_up_db)
        # fade the upward gain out towards the floor so the noise floor is not lifted
        fade = np.clip((e[below] - floor_db) / 12.0, 0, 1)
        gain[below] *= fade
    return x * 10 ** (gain / 20)


def crossover(x, f):
    """Linkwitz-Riley 4th-order split (two Butterworth 2nd-order sections each side)."""
    lo = filt(x, lp2(f) + lp2(f))
    hi = filt(x, hp2(f) + hp2(f))
    return lo, hi


# --- generated impulse responses ---------------------------------------------------------------

def noise_ir(t60, seconds, seed, predelay_ms=8.0, lp_hz=4000.0, hp_hz=40.0, density_ms=0.0,
             early=0.0):
    """Exponentially decaying noise (a dense, colourless room), band-limited. density_ms > 0 makes
    it sparse (one tap every few ms), which gives a grainier, 'tap' rumble; early adds a few
    discrete reflections in the first 40 ms."""
    rng = np.random.default_rng(seed)
    n = int(seconds * SR)
    t = np.arange(n) / SR
    env = 10 ** (-3 * t / t60)
    v = rng.standard_normal(n)
    if density_ms > 0:
        mask = rng.random(n) < (1.0 / (density_ms * SR / 1000))
        v = v * mask * np.sqrt(density_ms * SR / 1000)
    ir = v * env
    if early > 0:
        for i, ms in enumerate((7.3, 11.9, 17.1, 23.7, 31.3, 38.9)):
            ir[int(ms * SR / 1000)] += early * (0.8 ** i) * (1 if i % 2 == 0 else -1)
    ir = filt(ir, lp4(lp_hz) + hp2(hp_hz))
    pd = int(predelay_ms * SR / 1000)
    ir = np.concatenate([np.zeros(pd), ir])
    return ir / np.sqrt((ir ** 2).sum())
