"""STRATA offline kick and drum designer: text spec in, 48 kHz mono float out.

Nothing here runs on the unit. The pack it renders (pack.py) is played by the SAMPLE engine, so
the chain can be as expensive as it likes: everything nonlinear is 4x oversampled and ADAA.

Kick chain (render_kick):
  body    sine, two-stage pitch sweep: CLICK stage click_hz -> body_hz over click_ms (log-linear),
          then BODY stage body_hz -> f0 with time constant body_tau_ms; amp env attack/hold/decay
  click   band-passed noise burst + a short tick sine, its own decay (the top layer)
  knock   a damped sine at knock_hz (the 'punch' around 100-300 Hz)
  -> drive (asymmetric tanh, drive_db/drive_bias) -> DC high-pass -> bell cut (bell_hz/bell_db)
  -> low-band OTT: LR4 split at ott_hz, the low band compressed down above ott_thr_db and lifted
     up to ott_up_db below it (the sub's tail holds on), mixed back by ott_mix
  -> rumble (optional): the driven kick through a generated noise IR -> drive -> LP/HP band
     (rumble_lp/rumble_hp) -> ducked under the hit (duck_hold_ms, duck_rel_ms) -> added
  -> final soft clip (clip_db into a tanh shoulder) -> peak normalise to peak_db -> fade.
Output is mono, so 'mono below 120 Hz' holds for every file by construction.

Spec files (specs/*.txt): sections '[NAME]', 'key = value' lines, '#' comments,
'inherit = OTHER' copies another section first. See specs/kicks.txt for every key.
"""
import math
import os
import re
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dsp  # noqa: E402

SR = dsp.SR

NOTES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]


def note_hz(name):
    """'A1' -> 55.0, 'F#1' -> 46.25 (A4 = 440)."""
    m = re.fullmatch(r"([A-G]#?)(-?\d)", name.strip().upper())
    if not m:
        raise ValueError(f"bad note {name!r}")
    midi = NOTES.index(m.group(1)) + 12 * (int(m.group(2)) + 1)
    return 440.0 * 2 ** ((midi - 69) / 12)


# --- specs ------------------------------------------------------------------------------------

KICK_DEFAULTS = {
    "type": "kick",
    "note": "A1", "length_ms": 444, "fade_ms": 30,
    # body
    "body_db": 0.0, "body_phase": 90.0, "attack_ms": 0.15, "hold_ms": 120.0, "decay_ms": 250.0,
    "click_hz": 3000.0, "body_hz": 380.0, "click_ms": 8.0, "body_tau_ms": 28.0,
    "f_end_ratio": 1.0,          # the settled pitch as a ratio of the note (1 = in tune)
    "fall_cents": 0.0,           # slow extra fall over the whole length (the 808 droop), cents
    # click / top layer
    "click_db": -18.0, "click_bp_hz": 3500.0, "click_q": 0.8, "click_decay_ms": 3.0,
    "tick_hz": 1800.0, "tick_db": -60.0, "tick_ms": 1.5,
    # knock
    "knock_db": -60.0, "knock_hz": 180.0, "knock_ms": 25.0,
    # drive and EQ
    "drive_db": 6.0, "drive_bias": 0.15, "dc_hz": 18.0,
    "bell_hz": 280.0, "bell_db": 0.0, "bell_q": 1.2,
    "lowshelf_db": 0.0, "lowshelf_hz": 70.0, "hp_hz": 0.0, "lp_hz": 0.0,
    # low-band OTT
    "ott_hz": 120.0, "ott_thr_db": -14.0, "ott_down": 3.0, "ott_up": 1.0, "ott_up_db": 9.0,
    "ott_att_ms": 2.0, "ott_rel_ms": 80.0, "ott_mix": 0.0,
    # rumble
    "rumble_db": -99.0, "rumble_t60": 2.2, "rumble_ir_s": 2.5, "rumble_seed": 7, "rumble_predelay_ms": 12.0,
    "rumble_density_ms": 0.0, "rumble_drive_db": 12.0, "rumble_lp": 140.0, "rumble_hp": 35.0,
    "duck_att_ms": 3.0, "duck_hold_ms": 60.0, "duck_rel_ms": 160.0, "duck_depth": 1.0,
    # out
    "clip_db": 3.0, "clip_knee": 0.55, "peak_db": -0.3,
}

TOP_DEFAULTS = dict(KICK_DEFAULTS, type="top", body_db=-99.0, hp_hz=150.0, length_ms=180, fade_ms=20)

SPEC_DEFAULTS = {"kick": KICK_DEFAULTS, "top": TOP_DEFAULTS}


def _value(v):
    v = v.strip()
    try:
        return float(v)
    except ValueError:
        return v


def load_specs(paths):
    raw, order = {}, []
    for path in paths:
        name = None
        with open(path, encoding="utf-8") as f:
            for ln in f:
                ln = ln.split("#", 1)[0].strip()
                if not ln:
                    continue
                if ln.startswith("[") and ln.endswith("]"):
                    name = ln[1:-1].strip()
                    raw[name] = {}
                    order.append(name)
                    continue
                k, v = (s.strip() for s in ln.split("=", 1))
                raw[name][k] = _value(v)
    out = {}

    def resolve(n, depth=0):
        if n in out:
            return out[n]
        r = dict(raw[n])
        base = {}
        if "inherit" in r:
            base = dict(resolve(r.pop("inherit"), depth + 1))
        t = r.get("type", base.get("type", "kick"))
        spec = dict(SPEC_DEFAULTS.get(t, {"type": t}))
        spec.update(base)
        spec.update(r)
        out[n] = spec
        return spec
    for n in order:
        resolve(n)
    return {n: out[n] for n in order}


# --- kick -------------------------------------------------------------------------------------

def _ms(v):
    return int(round(v * SR / 1000))


def pitch_curve(p, f0, n):
    t = np.arange(n) / SR
    cm = p["click_ms"] / 1000
    f_end = f0 * p["f_end_ratio"]
    # stage 1: click_hz -> body_hz, log-linear over click_ms
    a = np.clip(t / max(cm, 1e-6), 0, 1)
    f1 = np.exp(np.log(p["click_hz"]) * (1 - a) + np.log(p["body_hz"]) * a)
    # stage 2: body_hz -> f_end, exponential
    f2 = f_end + (p["body_hz"] - f_end) * np.exp(-np.maximum(t - cm, 0) / (p["body_tau_ms"] / 1000))
    f = np.where(t < cm, f1, f2)
    if p["fall_cents"]:
        f *= 2 ** (-p["fall_cents"] / 1200 * t / (n / SR))
    return f


def amp_env(p, n):
    t = np.arange(n) / SR * 1000
    att, hold, dec = p["attack_ms"], p["hold_ms"], p["decay_ms"]
    e = np.where(t < att, t / max(att, 1e-6), 1.0)
    e = np.where(t > att + hold, np.exp(-(t - att - hold) / max(dec, 1e-6)), e)
    return e


def layer_body(p, f0, n):
    if p["body_db"] <= -90:
        return np.zeros(n)
    f = pitch_curve(p, f0, n)
    ph = 2 * np.pi * np.cumsum(f) / SR + math.radians(p["body_phase"]) - 2 * np.pi * f[0] / SR
    return 10 ** (p["body_db"] / 20) * np.sin(ph) * amp_env(p, n)


def layer_click(p, n, seed):
    out = np.zeros(n)
    t = np.arange(n) / SR * 1000
    if p["click_db"] > -90:
        rng = np.random.default_rng(seed)
        nz = rng.standard_normal(n) * np.exp(-t / max(p["click_decay_ms"], 0.05))
        nz = dsp.filt(nz, [dsp.biquad("bp", p["click_bp_hz"], p["click_q"])] + dsp.hp2(400))
        nz /= np.abs(nz).max() + 1e-12
        out += 10 ** (p["click_db"] / 20) * nz
    if p["tick_db"] > -90:
        tick = np.sin(2 * np.pi * p["tick_hz"] * t / 1000) * np.exp(-t / max(p["tick_ms"], 0.05))
        out += 10 ** (p["tick_db"] / 20) * tick
    if p["knock_db"] > -90:
        kn = np.sin(2 * np.pi * p["knock_hz"] * t / 1000) * np.exp(-t / max(p["knock_ms"], 0.1))
        kn *= np.clip(t / 0.3, 0, 1)
        out += 10 ** (p["knock_db"] / 20) * kn
    return out


def low_ott(x, p):
    if p["ott_mix"] <= 0:
        return x
    lo, hi = dsp.crossover(x, p["ott_hz"])
    c = dsp.compress(lo, p["ott_thr_db"], ratio_down=p["ott_down"], ratio_up=p["ott_up"],
                     max_up_db=p["ott_up_db"], att_ms=p["ott_att_ms"], rel_ms=p["ott_rel_ms"])
    return hi + (1 - p["ott_mix"]) * lo + p["ott_mix"] * c


def duck_curve(n, hits, hold_ms, rel_ms, depth, circular=False, att_ms=3.0):
    """A raised-cosine fall over the att_ms before each hit (offline, so it can look ahead: a loop
    then starts and ends at silence, and nothing clicks), 1 - depth for the hold, then a
    raised-cosine release back to 1."""
    g = np.ones(n)
    a = max(_ms(att_ms), 1)
    h, r = _ms(hold_ms), max(_ms(rel_ms), 1)
    one = np.concatenate([0.5 + 0.5 * np.cos(np.pi * np.arange(a) / a), np.zeros(h),
                          0.5 - 0.5 * np.cos(np.pi * np.arange(r) / r)])
    one = 1 - depth * (1 - one)
    for s in hits:
        idx = s - a + np.arange(len(one))
        if circular:
            idx %= n
        else:
            keep = (idx >= 0) & (idx < n)
            idx, seg = idx[keep], one[keep]
            g[idx] = np.minimum(g[idx], seg)
            continue
        g[idx] = np.minimum(g[idx], one)
    return g


def rumble(src, p, hits, circular=False):
    ir = dsp.noise_ir(p["rumble_t60"], p["rumble_ir_s"], int(p["rumble_seed"]),
                      predelay_ms=p["rumble_predelay_ms"], lp_hz=3000, hp_hz=30,
                      density_ms=p["rumble_density_ms"])
    wet = dsp.fftconv(src, ir, circular=circular)
    wet /= np.abs(wet).max() + 1e-12
    wet = dsp.drive_asym(wet, p["rumble_drive_db"], 0.1, circular=circular)
    band = dsp.lp4(p["rumble_lp"]) + dsp.hp2(p["rumble_hp"]) + dsp.lp2(p["rumble_lp"] * 1.5)
    wet = dsp.filt(wet, band, circular=circular)
    wet *= duck_curve(len(wet), hits, p["duck_hold_ms"], p["duck_rel_ms"], p["duck_depth"], circular,
                      p["duck_att_ms"])
    return wet / (np.abs(wet).max() + 1e-12)


def kick_core(p, f0, n, seed=1):
    """Body + click + knock -> drive -> EQ -> low OTT (no rumble, no clip)."""
    x = layer_body(p, f0, n) + layer_click(p, n, seed)
    if p["drive_db"] > 0 or p["drive_bias"]:
        x = dsp.drive_asym(x, p["drive_db"], p["drive_bias"])
    eq = dsp.hp2(p["dc_hz"])
    if p["bell_db"]:
        eq.append(dsp.biquad("bell", p["bell_hz"], p["bell_q"], p["bell_db"]))
    if p["lowshelf_db"]:
        eq.append(dsp.biquad("lowshelf", p["lowshelf_hz"], 0.7, p["lowshelf_db"]))
    if p["hp_hz"]:
        eq += dsp.hp4(p["hp_hz"])
    if p["lp_hz"]:
        eq += dsp.lp2(p["lp_hz"])
    x = dsp.filt(x, eq)
    return low_ott(x, p)


def finish(x, p):
    pk = np.abs(x).max() + 1e-12
    x = x / pk * 10 ** (p["clip_db"] / 20)
    x = dsp.softclip(x, ceiling=1.0, knee=p["clip_knee"])
    x = x / (np.abs(x).max() + 1e-12) * 10 ** (p["peak_db"] / 20)
    f = _ms(p["fade_ms"])
    if f:
        x[-f:] *= 0.5 + 0.5 * np.cos(np.pi * np.arange(f) / f)
    return x


def render_kick(p, note=None, seed=1):
    f0 = note_hz(note or p["note"])
    n = _ms(p["length_ms"])
    pad = _ms(200)                                  # let filters and the rumble settle past the cut
    x = kick_core(p, f0, n + pad, seed)
    if p["rumble_db"] > -90:
        r = rumble(x, p, [0])
        x = x + 10 ** (p["rumble_db"] / 20) * r * np.abs(x).max()
    return finish(x[:n], p)


def render_rumble_loop(p, note, bpm, bars=1):
    """A seamless rumble-only loop: four kicks a bar through the rumble chain, circularly, so the
    tail of the last beat rings into the first."""
    f0 = note_hz(note)
    beat = SR * 60.0 / bpm
    n = int(round(beat * 4 * bars))
    hits = [int(round(i * beat)) for i in range(4 * bars)]
    one = kick_core(p, f0, min(_ms(p["length_ms"]), int(beat)))
    src = np.zeros(n)
    for s in hits:
        src[s:s + len(one)] += one[:n - s]
    r = rumble(src, p, hits, circular=True)
    r = dsp.softclip(r / (np.abs(r).max() + 1e-12) * 10 ** (p["clip_db"] / 20), 1.0, p["clip_knee"],
                     circular=True)
    r = dsp.filt(r, dsp.lp4(p["rumble_lp"] * 2), circular=True)   # the clip's harmonics out again
    # the filters smear the duck's edges: duck once more so the loop starts and ends silent
    r *= duck_curve(n, hits, p["duck_hold_ms"], p["duck_rel_ms"], p["duck_depth"], True, p["duck_att_ms"])
    return r / (np.abs(r).max() + 1e-12) * 10 ** (p["peak_db"] / 20)


# --- other drums ------------------------------------------------------------------------------

PERC_DEFAULTS = {"length_ms": 400, "fade_ms": 20, "peak_db": -1.0, "seed": 3, "clip_db": 2.0,
                 "clip_knee": 0.6}


def _metal(n, freqs, seed, square=True):
    rng = np.random.default_rng(seed)
    t = np.arange(n) / SR
    out = np.zeros(n)
    for f in freqs:
        ph = rng.random() * 2 * np.pi
        s = np.sin(2 * np.pi * f * t + ph)
        out += np.tanh(4 * s) if square else s
    return out / len(freqs)


def render_perc(p):
    q = dict(PERC_DEFAULTS)
    q.update(p)
    p = q
    n = _ms(p["length_ms"])
    t = np.arange(n) / SR * 1000
    rng = np.random.default_rng(int(p["seed"]))
    kind = p["type"]
    if kind == "clap":
        # several noise bursts, a band-passed body, a short room
        nz = rng.standard_normal(n)
        env = np.zeros(n)
        bursts = [float(v) for v in str(p.get("bursts", "0 9 19 31")).split()]
        for i, b in enumerate(bursts):
            last = i == len(bursts) - 1
            dec = p.get("tail_ms", 60.0) if last else p.get("burst_ms", 4.0)
            e = np.where(t >= b, np.exp(-(t - b) / dec), 0)
            env = np.maximum(env, e * (1.0 if last else 0.85))
        x = nz * env
        x = dsp.filt(x, [dsp.biquad("bp", p.get("bp_hz", 1300.0), p.get("bp_q", 1.1))] + dsp.hp2(p.get("hp_hz", 450.0)))
        body = dsp.filt(nz * env, [dsp.biquad("bp", p.get("body_hz", 850.0), 2.0)])
        x = x + 10 ** (p.get("body_db", -6.0) / 20) * body
        if p.get("room_db", -99) > -90:
            ir = dsp.noise_ir(p.get("room_t60", 0.6), 1.0, int(p["seed"]) + 1, predelay_ms=6, lp_hz=7000, hp_hz=300)
            wet = dsp.fftconv(x, ir)
            x = x / np.abs(x).max() + 10 ** (p["room_db"] / 20) * wet / np.abs(wet).max()
    elif kind in ("hat", "crash"):
        ratios = [1.0, 1.4471, 1.6170, 1.9265, 2.5028, 2.6637]   # 808-style metal ratios
        base = p.get("metal_hz", 400.0)
        m = _metal(n, [base * r for r in ratios], int(p["seed"]))
        nz = rng.standard_normal(n)
        x = m + 10 ** (p.get("noise_db", -6.0) / 20) * nz
        att = p.get("attack_ms", 0.3)
        dec = p.get("decay_ms", 40.0)
        env = np.clip(t / att, 0, 1) * np.exp(-t / dec)
        if p.get("decay2_ms", 0):
            env = np.maximum(env, 10 ** (p.get("decay2_db", -12.0) / 20) * np.exp(-t / p["decay2_ms"]) * np.clip(t / att, 0, 1))
        x = x * env
        x = dsp.filt(x, dsp.hp4(p.get("hp_hz", 6500.0)) + [dsp.biquad("bell", p.get("bell_hz", 9000.0), 0.9, p.get("bell_db", 3.0))])
        if p.get("lp_hz", 0):
            x = dsp.filt(x, dsp.lp2(p["lp_hz"]))
    else:
        raise ValueError(f"unknown type {kind}")
    x = x / (np.abs(x).max() + 1e-12) * 10 ** (p["clip_db"] / 20)
    x = dsp.softclip(x, 1.0, p["clip_knee"])
    x = x / (np.abs(x).max() + 1e-12) * 10 ** (p["peak_db"] / 20)
    f = _ms(p["fade_ms"])
    x[-f:] *= 0.5 + 0.5 * np.cos(np.pi * np.arange(f) / f)
    return x


def render(p, note=None):
    if p["type"] in ("kick", "top"):
        return render_kick(p, note)
    return render_perc(p)


if __name__ == "__main__":
    # designer.py SPECFILE NAME [NOTE] OUT.wav
    from wavio import write
    specs = load_specs([sys.argv[1]])
    args = sys.argv[2:]
    note = args[1] if len(args) == 3 else None
    write(args[-1], render(specs[args[0]], note))
