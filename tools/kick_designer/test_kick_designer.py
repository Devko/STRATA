"""Self-test of the kick designer (numpy only; not in CI, which has no numpy):

    python tools/kick_designer/test_kick_designer.py
"""
import os
import sys
import tempfile

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import dsp  # noqa: E402
from designer import load_specs, note_hz, render, render_rumble_loop  # noqa: E402
from score import metrics  # noqa: E402
from wavio import read, write  # noqa: E402

SPECS = [os.path.join(HERE, "specs", "kicks.txt"), os.path.join(HERE, "specs", "drums.txt")]


def test_notes():
    assert abs(note_hz("A1") - 55.0) < 1e-9
    assert abs(note_hz("E1") - 41.2034) < 1e-3
    assert abs(note_hz("D#2") - 77.7817) < 1e-3


def test_filt_matches_direct_form():
    rng = np.random.default_rng(0)
    x = rng.standard_normal(4000)
    b, a = dsp.biquad("bell", 300, 1.2, -4)
    y = np.zeros_like(x)
    x1 = x2 = y1 = y2 = 0.0
    for i, v in enumerate(x):
        y[i] = b[0] * v + b[1] * x1 + b[2] * x2 - a[1] * y1 - a[2] * y2
        x2, x1, y2, y1 = x1, v, y1, y[i]
    assert np.abs(dsp.filt(x, [(b, a)]) - y).max() < 1e-9


def test_inherit():
    sp = load_specs(SPECS)
    assert sp["KRMB"]["body_hz"] == sp["KLNG"]["body_hz"]
    # KRMB takes KLNG's rumble (round 3: the full room on all three) and shortens the body;
    # TOP1 inherits nothing.
    assert sp["KRMB"]["rumble_db"] == sp["KLNG"]["rumble_db"] > -90
    assert sp["KRMB"]["hold_ms"] < sp["KLNG"]["hold_ms"]
    assert sp["TOP1"]["rumble_db"] < -90


def test_kick_deterministic_in_tune_and_normalised():
    sp = load_specs(SPECS)
    for name in ("KLNG", "KTEC"):
        for key in ("E1", "A1", "D#2"):
            x = render(sp[name], key)
            assert np.array_equal(x, render(sp[name], key)), "render is not deterministic"
            assert len(x) == round(sp[name]["length_ms"] * 48)
            assert abs(20 * np.log10(np.abs(x).max()) - sp[name]["peak_db"]) < 0.05
            # The tuning, read with the rumble tail off: the room under the body pulls the
            # zero-crossing reading (as KRMB's always did), not the body's pitch.
            dry = render(dict(sp[name], rumble_db=-99.0), key)
            cents = 1200 * np.log2(metrics(dry)["f0"] / note_hz(key))
            assert abs(cents) < 30, (name, key, cents)


def test_rumble_loop_is_seamless_and_ducked():
    sp = load_specs(SPECS)
    x = render_rumble_loop(sp["RUMB"], "A1", 132)
    assert len(x) == round(48000 * 60 / 132 * 4)
    assert abs(x[0]) < 0.02 and abs(x[-1]) < 0.02    # starts and ends at silence
    assert np.abs(np.diff(x)).max() < 0.05          # no duck click
    six = len(x) // 16
    first = np.sqrt((x[:six] ** 2).mean())
    third = np.sqrt((x[2 * six:3 * six] ** 2).mean())
    assert first < 0.3 * third                      # ducked under the hit


def test_wav_roundtrip():
    x = np.sin(np.arange(4800) * 0.05) * 0.5
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "t.wav")
        write(p, x)
        y, sr = read(p)
    assert sr == 48000 and np.abs(x - y).max() < 1 / 32767


def test_drums_render():
    sp = load_specs(SPECS)
    for name in ("CLAP1", "HATC1", "HATO1", "CRSH1"):
        x = render(sp[name])
        assert np.isfinite(x).all() and np.abs(x).max() <= 1.0


if __name__ == "__main__":
    tests = [v for k, v in sorted(globals().items()) if k.startswith("test_")]
    for t in tests:
        t()
        print("ok", t.__name__)
    print(f"{len(tests)} tests passed")
