"""Fit a kick spec to reference one-shots by coordinate descent on score.py's total.

    python fit.py SPECFILE NAME --ref GLOB [--ref GLOB ...] [--rounds 4] [--params a,b,...]

Each --ref is one reference set (its median profile); the objective is the mean total score
over the sets. Every parameter moves inside BOUNDS by its STEP, halved each round; the result is
printed as 'key = value' lines to paste into the spec. The fit is a starting point: listen, and
keep the spec's character keys (length, rumble) by hand. Bounds keep it out of the corners the
blind tests rejected (heavy drive, big pitch falls)."""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from designer import load_specs, render  # noqa: E402
from score import metrics, ref_profile, score  # noqa: E402

BOUNDS = {
    "click_hz": (1200, 5000, 400), "body_hz": (150, 500, 30), "click_ms": (2, 15, 2),
    "body_tau_ms": (10, 60, 6), "click_db": (-40, -6, 3), "click_bp_hz": (1500, 7000, 600),
    "click_decay_ms": (0.5, 8, 1), "tick_db": (-60, -10, 6), "tick_hz": (800, 4000, 300),
    "knock_db": (-60, -6, 6), "knock_hz": (100, 600, 40), "knock_ms": (8, 60, 8),
    "drive_db": (0, 12, 2), "drive_bias": (0, 0.4, 0.08), "bell_db": (-9, 0, 1.5),
    "bell_hz": (180, 380, 40), "clip_db": (0, 9, 1.5), "hold_ms": (20, 300, 40),
    "decay_ms": (40, 400, 50), "body_phase": (0, 90, 30), "ott_mix": (0, 1, 0.25),
    "ott_thr_db": (-30, -6, 4), "lowshelf_db": (-6, 6, 2), "attack_ms": (0.05, 2, 0.3),
    # claps, hats, crash (designer.render_perc)
    "bp_hz": (600, 3000, 200), "bp_q": (0.5, 3, 0.3), "hp_hz": (150, 9000, 500),
    "body_hz": (400, 1500, 100), "body_db": (-24, 6, 3), "tail_ms": (20, 200, 20),
    "burst_ms": (1, 10, 1), "room_db": (-30, 0, 3), "room_t60": (0.2, 2, 0.2),
    "metal_hz": (200, 900, 50), "noise_db": (-24, 12, 3), "decay_ms": (5, 1500, 20),
    "bell_hz": (2000, 12000, 1000), "bell_db": (-6, 9, 1.5), "lp_hz": (0, 18000, 2000),
}
DEFAULT_PARAMS = ("click_hz,body_hz,click_ms,body_tau_ms,click_db,click_bp_hz,click_decay_ms,"
                  "knock_db,knock_hz,drive_db,drive_bias,bell_db,clip_db,hold_ms,decay_ms")


def objective(spec, refs, note):
    m = metrics(render(spec, note))
    return sum(score(m, r)["total"] for r in refs) / len(refs)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("spec")
    ap.add_argument("name")
    ap.add_argument("--ref", action="append", required=True)
    ap.add_argument("--rounds", type=int, default=4)
    ap.add_argument("--params", default=DEFAULT_PARAMS)
    ap.add_argument("--note", default=None)
    a = ap.parse_args()
    spec = load_specs([a.spec])[a.name]
    refs = [ref_profile([g])[0] for g in a.ref]
    best = objective(spec, refs, a.note)
    print(f"start {best:.2f}", flush=True)
    keys = a.params.split(",")
    for rnd in range(a.rounds):
        for k in keys:
            lo, hi, step = BOUNDS[k]
            step /= 2 ** rnd
            for direction in (1, -1):
                while True:
                    trial = dict(spec)
                    trial[k] = min(hi, max(lo, spec[k] + direction * step))
                    if trial[k] == spec[k]:
                        break
                    s = objective(trial, refs, a.note)
                    if s < best - 1e-3:
                        best, spec = s, trial
                    else:
                        break
        print(f"round {rnd + 1}: {best:.2f}", flush=True)
    for k in keys:
        print(f"{k} = {spec[k]:g}")


if __name__ == "__main__":
    main()
