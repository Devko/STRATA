#!/usr/bin/env python3
"""Split a STEMS recording into one stereo WAV a track.

STEMS (the FUNC menu's row) writes every track into one 16-channel 16-bit WAV, T1 left, T1 right,
T2 left ... T8 right, because the SmplTrek's file layer opens few streams at once
(app/storage.hpp, "stems"). This turns it into eight stereo WAVs beside it:

    python3 tools/split_stems.py STEMS_3.WAV            -> STEMS_3_T1.WAV ... STEMS_3_T8.WAV
    python3 tools/split_stems.py --skip-silent STEMS_3.WAV
    python3 tools/split_stems.py -o OUTDIR STEMS_*.WAV

STEMS_3_FX.WAV, the delay, reverb and chorus returns, is a stereo WAV already: it needs no split.
All nine together, at unity, are the mix before the drum bus and the master.
Standard library only.
"""
import argparse
import array
import os
import sys
import wave

TRACKS = 8
assert array.array("I").itemsize == 4, "a 32-bit word holds one stereo pair"
CHUNK = 48000  # frames read at a time


def split(path, out_dir, skip_silent):
    with wave.open(path, "rb") as src:
        channels, width, rate = src.getnchannels(), src.getsampwidth(), src.getframerate()
        if channels != 2 * TRACKS or width != 2:
            sys.exit("%s: %d channels of %d bits, not a STEMS file (16 channels of 16 bits)"
                     % (path, channels, 8 * width))
        base = os.path.splitext(os.path.basename(path))[0]
        names = [os.path.join(out_dir, "%s_T%d.WAV" % (base, t + 1)) for t in range(TRACKS)]
        outs = []
        for name in names:
            w = wave.open(name, "wb")
            w.setnchannels(2)
            w.setsampwidth(2)
            w.setframerate(rate)
            outs.append(w)
        peak = [0] * TRACKS
        frame = 2 * TRACKS * 2
        while True:
            data = src.readframes(CHUNK)
            if not data:
                break
            # One 32-bit word is one track's stereo pair of 16-bit samples, so every eighth word
            # is a track's: a stride, with no per-sample work and no byte order to mind.
            words = array.array("I")
            words.frombytes(data[:len(data) // frame * frame])
            for t in range(TRACKS):
                pair = words[t::TRACKS]
                outs[t].writeframes(pair.tobytes())
                if skip_silent and peak[t] == 0 and any(pair):
                    peak[t] = 1
        for w in outs:
            w.close()
    written = []
    for t, name in enumerate(names):
        if skip_silent and peak[t] == 0:
            os.remove(name)
        else:
            written.append(name)
    return written


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("files", nargs="+", help="STEMS_<n>.WAV files")
    parser.add_argument("-o", "--out", help="folder for the stereo WAVs (default: beside each file)")
    parser.add_argument("--skip-silent", action="store_true", help="leave out tracks that are all zero")
    args = parser.parse_args()
    for path in args.files:
        if path.upper().endswith("_FX.WAV"):
            print("%s: the returns, stereo already" % path)
            continue
        out_dir = args.out or os.path.dirname(os.path.abspath(path))
        os.makedirs(out_dir, exist_ok=True)
        for name in split(path, out_dir, args.skip_silent):
            print(name)


if __name__ == "__main__":
    main()
