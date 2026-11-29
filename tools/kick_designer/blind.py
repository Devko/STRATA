"""Blind A/B set: our pack kicks and library kicks as numbered four-on-the-floor loops.

    python tools/kick_designer/blind.py [--pack build/kickpack] [--out build/kickpack-blind]
                                        [--lib D:/BackupForce/Sounds] [--round 2]

Round 1 (2026-11-29): 4/6 right, KRMB passed as a sample. Round 2: 4/6, KRMB passed again.
Round 3 gives all three KRMB's full room, against three more unheard library kicks. Round 2 takes the re-voiced KLNG and
KTEC (and KRMB as a control) in other keys, against three library kicks Roland has not heard in
a blind test, so memory of round 1 cannot help.

Every kick, ours and the library's, gets the same treatment: one hit cut to a beat at 132 BPM
(5 ms fade), tiled for four bars, the loops matched in RMS. The order is shuffled from fresh
randomness and written only to OUT/BLIND_KEY.txt, so nobody (the script's author included) knows
it without opening that file. Library audio ends up in OUT, which is under build/ and never
committed; it is for Roland's listening only."""
import argparse
import os
import random
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from score import first_hit  # noqa: E402
from wavio import load48, write  # noqa: E402

SR = 48000
BPM = 132


def loop(x, bars=4):
    beat = int(round(SR * 60 / BPM))
    h = first_hit(x, BPM)[:beat].copy()
    f = int(0.005 * SR)
    h[-f:] *= np.linspace(1, 0, f)
    out = np.zeros(beat * 4 * bars)
    for i in range(4 * bars):
        out[i * beat:i * beat + len(h)] += h
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pack", default=os.path.join(HERE, "..", "..", "build", "kickpack"))
    ap.add_argument("--out", default=os.path.join(HERE, "..", "..", "build", "kickpack-blind"))
    ap.add_argument("--lib", default=os.environ.get("STRATA_SOUND_LIB", "D:/BackupForce/Sounds"))
    ap.add_argument("--round", type=int, default=1)
    a = ap.parse_args()
    kp = os.path.join(a.pack, "SAMPLES", "STRATA", "KICKPACK")
    ry = os.path.join(a.lib, "RY_DIVINITY_TECHNO_PRODUCTION_SUITE")
    items = [
        ("STRATA KLNG_GS1", os.path.join(kp, "KLNG", "KLNG_GS1.WAV")),
        ("STRATA KTEC_A1", os.path.join(kp, "KTEC", "KTEC_A1.WAV")),
        ("STRATA KRMB_G1", os.path.join(kp, "KRMB", "KRMB_G1.WAV")),
        ("RY_UNDRWRLD_TECHNO_KICK_004", os.path.join(ry, "RY_AFTERLIFE_TECHNO_ESSENTIALS",
         "RY_UNDERWORLD_TECHNO_KICK_BUILDER_SAMPLE_PACK", "6. Full Kick Exports", "RY_UNDRWRLD_TECHNO_KICK_004.wav")),
        ("RY_PHANTOM_TECHNO_KICK_010", os.path.join(ry, "RY_PHANTOM_TECHNO_DRUM_ONE_SHOTS", "Kicks_", "RY_PHANTOM_TECHNO_KICK_010.wav")),
        ("Riemann RK_HTK1_Kick_03", os.path.join(a.lib, "Best of Riemann 2021 Techno WAV & MIDI", "Oneshots", "Kicks", "RK_HTK1_Kick_03.wav")),
    ]
    if a.round == 3:
        uw = os.path.join(ry, "RY_AFTERLIFE_TECHNO_ESSENTIALS", "RY_UNDERWORLD_TECHNO_KICK_BUILDER_SAMPLE_PACK",
                          "6. Full Kick Exports")
        items = [
            ("STRATA KLNG_F1", os.path.join(kp, "KLNG", "KLNG_F1.WAV")),
            ("STRATA KTEC_C2", os.path.join(kp, "KTEC", "KTEC_C2.WAV")),
            ("STRATA KRMB_E1", os.path.join(kp, "KRMB", "KRMB_E1.WAV")),
            ("RY_UNDRWRLD_TECHNO_KICK_029", os.path.join(uw, "RY_UNDRWRLD_TECHNO_KICK_029.wav")),
            ("RY_PHANTOM_TECHNO_KICK_015", os.path.join(ry, "RY_PHANTOM_TECHNO_DRUM_ONE_SHOTS", "Kicks_", "RY_PHANTOM_TECHNO_KICK_015.wav")),
            ("Riemann RK_DT7_Kick_04", os.path.join(a.lib, "Best of Riemann 2021 Techno WAV & MIDI", "Oneshots", "Kicks", "RK_DT7_Kick_04.wav")),
        ]
    if a.round == 2:
        uw = os.path.join(ry, "RY_AFTERLIFE_TECHNO_ESSENTIALS", "RY_UNDERWORLD_TECHNO_KICK_BUILDER_SAMPLE_PACK",
                          "6. Full Kick Exports")
        items = [
            ("STRATA KLNG_D2", os.path.join(kp, "KLNG", "KLNG_D2.WAV")),
            ("STRATA KTEC_G1", os.path.join(kp, "KTEC", "KTEC_G1.WAV")),
            ("STRATA KRMB_AS1", os.path.join(kp, "KRMB", "KRMB_AS1.WAV")),
            ("RY_UNDRWRLD_TECHNO_KICK_017", os.path.join(uw, "RY_UNDRWRLD_TECHNO_KICK_017.wav")),
            ("RY_PHANTOM_TECHNO_KICK_006", os.path.join(ry, "RY_PHANTOM_TECHNO_DRUM_ONE_SHOTS", "Kicks_", "RY_PHANTOM_TECHNO_KICK_006.wav")),
            ("Riemann RK_HT3_Kick_05", os.path.join(a.lib, "Best of Riemann 2021 Techno WAV & MIDI", "Oneshots", "Kicks", "RK_HT3_Kick_05.wav")),
        ]
    loops = [(name, loop(load48(p))) for name, p in items]
    target = 10 ** (-14 / 20)
    loops = [(n, x * target / np.sqrt((x ** 2).mean())) for n, x in loops]
    peak = max(np.abs(x).max() for _, x in loops)
    if peak > 0.98:                        # same gain for all, so the match holds
        loops = [(n, x * 0.98 / peak) for n, x in loops]
    random.SystemRandom().shuffle(loops)
    os.makedirs(a.out, exist_ok=True)
    with open(os.path.join(a.out, "BLIND_KEY.txt"), "w", newline="") as f:
        f.write("Blind kick test key (do not open before listening)\n")
        for i, (n, x) in enumerate(loops, 1):
            write(os.path.join(a.out, f"BLIND_{i}.wav"), x)
            f.write(f"{i} {n}\n")
    print(f"{len(loops)} loops in {os.path.normpath(a.out)}; key in BLIND_KEY.txt")


if __name__ == "__main__":
    main()
