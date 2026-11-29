# The STRATA kick pack

An original kick and drum pack for the SAMPLE engine, rendered offline on a PC by
[tools/kick_designer](../tools/kick_designer). Playing a sample costs the unit almost nothing, so the
pack can use a chain no on-device kick could afford: 4x oversampled, anti-aliased saturation and
clipping, a two-stage pitch sweep, a bell cut after the drive, upward compression on the low band and
a rumble built by convolving the kick with a generated room. Every sound is synthesised from a
short text spec; nothing in it comes from a sample library. Library one-shots were only measured,
to fit and score the specs ([tools/kick_designer/REPORT.md](../tools/kick_designer/REPORT.md)).

The pack is on the card builder ([strata.einblick.dev](https://strata.einblick.dev)): ticking
"Include starter and demo files" puts it on the card under `/SAMPLES/STRATA/KICKPACK/`, inside
`web/public/starter/samples.zip` beside the factory sample pack (Roland, 2026-11-29). The WAVs
themselves are not in git; render them (below) to rebuild or change it.

To repack the card builder's samples after a re-render, from the repository root:

```sh
python -I -c "import zipfile; zipfile.ZipFile('web/public/starter/samples.zip').extractall('/tmp/pack')"
rm -rf /tmp/pack/SAMPLES/STRATA/KICKPACK
cp -r build/kickpack/SAMPLES/STRATA/KICKPACK /tmp/pack/SAMPLES/STRATA/
cd web && node tools/starter.mjs --samples /tmp/pack/SAMPLES/STRATA && npm test
```

The same applies after `build/host/strata-starter samples DIR` re-renders the factory pack: copy
`KICKPACK` into that DIR before running `starter.mjs`, or the kick pack drops out.

## On the card

```text
/SAMPLES/STRATA/KICKPACK/KLNG/KLNG_E1.WAV ... KLNG_DS2.WAV   long held kick, 12 keys
                        /KTEC/KTEC_E1.WAV ... KTEC_DS2.WAV   tight kick, 12 keys
                        /KRMB/KRMB_E1.WAV ... KRMB_DS2.WAV   kick with a rumble tail, 12 keys
                        /TOPS/TOP1.WAV ... TOP4.WAV          kick tops: the punch and click, no sub
                        /RUMBLE/RMB_<KEY>_<BPM>.WAV          one-bar rumble loops, 12 keys x 128/132/135 BPM
                        /DRUMS/CLAP1 CLAP2 HATC1 HATC2 HATO1 CRSH1 CRSH2 .WAV
```

83 files, about 8.5 MB, all 48 kHz mono 16-bit, peaks at -0.3 dBFS (kicks) or -1 dBFS (drums).
Copy the `SAMPLES` folder of the render to the card's root, next to `ENAGA`. Paths are at most
47 characters (the browser takes 111) and no folder has more than 36 files (it lists 256).

- **Keys.** A kick's name ends in the note its body settles on, E1 (41 Hz) to D#2 (78 Hz). A
  sharp is written `S` (`FS1` is F#1), to keep `#` out of file names; the screen shows `_` as
  `-`, so `KLNG_FS1.WAV` reads `KLNG-FS1.WAV`. Pick the kick in your track's key,
  or the one a fifth or an octave away. With SLC 1 a SAMPLE track also transposes by the trig
  note, so one file covers neighbouring keys too.
- **Kicks.** Load one on a SMP track and play it four on the floor: a pick sets STA 0, LEN 127,
  SLC 1 and DEC 127, so the whole hit plays. KLNG and KRMB are 444 ms (one beat at 135 BPM), KTEC
  340 ms. They are loud (RMS around -5 dBFS, as modern techno kicks are): bring the fader down
  rather than LVL.
- **KRMB** has its rumble printed into the hit, which is the easy way. For a rumble you can ride
  separately, put a KLNG on one track and the **RUMBLE** loop in the same key and tempo on
  another: the loop is a bar long, already ducked under each of its four beats, and starts and
  ends in silence, so it can retrigger every bar (one trig on step 1, LEN to the bar) without a
  click. Its level against the kick is then the fader.
- **Tops** are the short pitched punch and click of a kick without the sub (about 400 Hz, gone
  in 120 ms), to layer over a KLNG or over the engine's KICK for more attack.

## Rendering it

The designer is Python 3 with numpy (no scipy). It runs with Windows Python (Roland's PC has
numpy 1.26); WSL's Python has no numpy.

```sh
python tools/kick_designer/pack.py                 # the pack -> build/kickpack/SAMPLES/...
python tools/kick_designer/pack.py --score         # and REPORT.md against the library
python tools/kick_designer/blind.py                # blind A/B loops -> build/kickpack-blind/
python tools/kick_designer/test_kick_designer.py   # self-test
```

`build/kickpack/MANIFEST.txt` lists every file with its length, peak, RMS and SHA-256. Renders
are deterministic: the same specs give the same files. The library path defaults to
`D:/BackupForce/Sounds` (`--lib` or `STRATA_SOUND_LIB` to change it); only `--score` and
`blind.py` read it.

## How a sound is made

`tools/kick_designer/designer.py` has the chain and every spec key with its default; the specs
are in `tools/kick_designer/specs/` (`kicks.txt`, `drums.txt`), one `[NAME]` section each, which
may `inherit` another.

1. **Body**: a sine whose pitch falls in two stages, a click stage (3.6 kHz to 290 Hz in 6 ms,
   log-linear) and a body stage (290 Hz to the note, exponential, 34 ms time constant for KLNG).
   Attack, hold and exponential decay.
2. **Top layer**: band-passed noise with its own decay, an optional tick sine, and a knock (a
   damped sine around 185-310 Hz).
3. **Drive**: asymmetric tanh, first-order ADAA and 4x oversampled through band-limited FFT
   resampling; a DC high-pass after it.
4. **Bell cut** at 200-350 Hz after the drive (KLNG: -3 dB at 255 Hz), optional low shelf, HP
   and LP.
5. **Low-band OTT** (available, off in the shipped specs: it did not improve the fit): a
   Linkwitz-Riley split at 120 Hz, the low band compressed above its threshold and lifted up to
   9 dB below it.
6. **Rumble**: the driven kick convolved with a generated, band-limited noise IR (2.2-3 s),
   driven 12-14 dB, band-passed 35-120 Hz, ducked under each hit (a 3 ms fall that starts before
   the hit, a hold, a raised-cosine release) and mixed in. Loops are rendered circularly, so the
   tail of the last beat rings into the first.
7. **Final soft clip** (tanh shoulder above a knee, ADAA, 4x oversampled), peak normalise, fade.

The output is mono, so everything below 120 Hz is mono by construction.

## How it was tuned

`fit.py` moves a spec's parameters by coordinate descent to minimise `score.py`'s total against
a reference set, within bounds that keep it out of what the 2026-11-28 blind tests rejected
(heavy drive, big pitch falls). The fits were then trimmed by hand, keeping each character one
change away from KLNG. `score.py` follows the benchmark thread's method: octave bands of the
attack (0-20 ms under a Tukey window, which keeps the tick a Hann window would hide), of the hit
tiled four on the floor at 132 BPM, and the 30-150 Hz level 100-400 ms after the hit.

KLNG scores 3.5 against RY_UNDRWRLD_TECHNO_KICK_004 (band part 3.3; HEAVY, the engine's 004
match, was 3.5 on the band part) and 3.7 against the median of all 50 Underworld exports. The
full table is in [REPORT.md](../tools/kick_designer/REPORT.md).

The earlier lab on branch `claude/project-thread-xmdjbp` (`tools/kick_lab`, host render of the
engine's KICK plus scipy rumble recipes) was the starting point for the rumble chain and the ADAA
tanh; the designer here is its own code and needs neither the engine nor scipy.

## Blind tests

Three blind tests with Roland (2026-11-29), each three of ours against three library kicks he had
not heard blind before, four bars at 132 BPM, loudness-matched (`tools/kick_designer/blind.py
--round N`):

| Round | What changed | Result | Passed as a sample |
| --- | --- | --- | --- |
| 1 | the first pack | 4/6 right | KRMB |
| 2 | KLNG and KTEC: darker top (7 / 5.5 kHz), a quiet room (-7 / -4 dB), less drive on KTEC | 4/6 | KRMB |
| 3 | the full room (-1 dB) on all three | 4/6 | KRMB |

Roland then pointed out the flaw in that setup: our three share one recipe while the library's
come from three packs, so ours can be picked out as a family. Round 4 (`pairs.py`) asked one
question per kick instead: each of ours against the library kick that measures closest to it, at
the same note and loudness. **KLNG (against RY_UNDRWRLD_TECHNO_KICK_005) and KRMB (against
RY_UNDRWRLD_TECHNO_KICK_015) could not be told apart; KTEC (against _013) was.** Roland kept the
pack as it is.

**KRMB is the kick to start from**: it passed every time. KLNG (its long body) and KTEC (the knock
and drive layer) were caught every time. In each round one library kick was taken for ours, so
the misses are not guessing at random. The scores did not predict this: KRMB scores 4.5 against
RY_UNDRWRLD_TECHNO_KICK_004, KLNG scored 3.5 in round 1 and was still caught.

## Licences

All synthesis code here is STRATA's own. Projects read for ideas only, no code taken: Geonkick
and the FM-1 firmwares (GPL), KickWithReverb and Omega (no licence). ChowKick (BSD-3) would be
reusable with attribution, but nothing from it is used either.
