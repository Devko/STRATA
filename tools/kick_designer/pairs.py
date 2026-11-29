"""Matched-pair blind test: each of our kicks against the library kick closest to it.

    python tools/kick_designer/pairs.py [--pack build/kickpack] [--out build/kickpack-pairs]
                                        [--lib D:/BackupForce/Sounds]

Why pairs (Roland, 2026-11-29, after three rounds of blind.py): "they are also sounding all very
different, therefore that might bias me". Three of ours share one recipe while three library kicks
come from three packs, so ours could be picked out as a family without any one of them sounding
synthetic. Here each pair is one question with a 50% floor: which of these two similar kicks is
ours?

For each pack kick (KLNG, KTEC, KRMB) the partner is the library kick, from the Underworld full
exports, Phantom and Riemann sets, whose metrics (score.py) are closest to ours, leaving out the
library kicks already heard in blind.py's rounds. Ours is then taken in the key nearest the
partner's settled pitch, so the pair is at the same note. Both get blind.py's treatment: one hit to
a beat at 132 BPM, four bars, RMS-matched. Within a pair the order is drawn from fresh randomness
and written only to OUT/PAIRS_KEY.txt. Library audio lands under build/, never committed."""
import argparse
import glob
import os
import random
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from blind import loop  # noqa: E402
from designer import NOTES  # noqa: E402
from score import metrics, score  # noqa: E402
from wavio import load48, write  # noqa: E402

KEYS = ["E1", "F1", "FS1", "G1", "GS1", "A1", "AS1", "B1", "C2", "CS2", "D2", "DS2"]
HEARD = {"RY_UNDRWRLD_TECHNO_KICK_004", "RY_PHANTOM_TECHNO_KICK_010", "RK_HTK1_Kick_03",
         "RY_UNDRWRLD_TECHNO_KICK_017", "RY_PHANTOM_TECHNO_KICK_006", "RK_HT3_Kick_05",
         "RY_UNDRWRLD_TECHNO_KICK_029", "RY_PHANTOM_TECHNO_KICK_015", "RK_DT7_Kick_04"}


def key_hz(k):
    name, octave = k[:-1].replace("S", "#"), int(k[-1])
    return 440.0 * 2 ** ((NOTES.index(name) + 12 * (octave + 1) - 69) / 12)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pack", default=os.path.join(HERE, "..", "..", "build", "kickpack"))
    ap.add_argument("--out", default=os.path.join(HERE, "..", "..", "build", "kickpack-pairs"))
    ap.add_argument("--lib", default=os.environ.get("STRATA_SOUND_LIB", "D:/BackupForce/Sounds"))
    a = ap.parse_args()
    kp = os.path.join(a.pack, "SAMPLES", "STRATA", "KICKPACK")
    ry = os.path.join(a.lib, "RY_DIVINITY_TECHNO_PRODUCTION_SUITE")
    globs = [
        os.path.join(ry, "RY_AFTERLIFE_TECHNO_ESSENTIALS", "RY_UNDERWORLD_TECHNO_KICK_BUILDER_SAMPLE_PACK",
                     "6. Full Kick Exports", "*.wav"),
        os.path.join(ry, "RY_PHANTOM_TECHNO_DRUM_ONE_SHOTS", "Kicks_", "*.wav"),
        os.path.join(a.lib, "Best of Riemann 2021 Techno WAV & MIDI", "Oneshots", "Kicks", "*.wav"),
    ]
    lib = [p for g in globs for p in sorted(glob.glob(g))
           if os.path.splitext(os.path.basename(p))[0] not in HEARD]
    lib_m = [(p, metrics(p)) for p in lib]

    pairs, used = [], set()
    for kick in ("KLNG", "KTEC", "KRMB"):
        ours_a1 = metrics(os.path.join(kp, kick, f"{kick}_A1.WAV"))
        best = min((score(m, ours_a1)["total"], p, m) for p, m in lib_m if p not in used)
        _, partner, pm = best
        used.add(partner)
        key = min(KEYS, key=lambda k: abs(np.log2(key_hz(k) / max(pm["f0"], 1.0))))
        mine = os.path.join(kp, kick, f"{kick}_{key}.WAV")
        pairs.append((kick, key, mine, partner, best[0]))

    os.makedirs(a.out, exist_ok=True)
    target = 10 ** (-14 / 20)
    rng = random.SystemRandom()
    lines = ["Matched-pair key (do not open before listening)"]
    for i, (kick, key, mine, partner, d) in enumerate(pairs, 1):
        two = [(f"STRATA {kick}_{key}", loop(load48(mine))),
               (os.path.splitext(os.path.basename(partner))[0], loop(load48(partner)))]
        two = [(n, x * target / np.sqrt((x ** 2).mean())) for n, x in two]
        peak = max(np.abs(x).max() for _, x in two)
        if peak > 0.98:
            two = [(n, x * 0.98 / peak) for n, x in two]
        rng.shuffle(two)
        for side, (n, x) in zip("AB", two):
            write(os.path.join(a.out, f"PAIR_{i}{side}.wav"), x)
            lines.append(f"{i}{side} {n}")
        lines.append(f"   (distance {d:.1f})")
    with open(os.path.join(a.out, "PAIRS_KEY.txt"), "w", newline="") as f:
        f.write("\n".join(lines) + "\n")
    print(f"{len(pairs)} pairs in {os.path.normpath(a.out)}; key in PAIRS_KEY.txt")


if __name__ == "__main__":
    main()
