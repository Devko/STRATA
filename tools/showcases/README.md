# Showcase projects

Ten projects, each written by a small C++ generator with `core/`'s own types and serializers, so
the files are exactly what Storage saves. Factory machines and factory sounds only; every note and
rhythm was written for these projects (no samples, no borrowed melodies). Each opens with the
chain on: load it and press PLAY for the arrangement. The card builder ships the generated
project files from `content/starter/projects/`.

| Generator | Project | Style | Tempo, key | Shows | Emulator peak (cl6x) |
| --- | --- | --- | --- | --- | --- |
| `techno.cpp` | TECHNO | groove techno | 132, G minor | the 909 driven, a rolling 16th bass, a stab in the sends, the sidechain, a ride | 32.9% |
| `deephouse.cpp` | DEEP | deep house | 122, A minor | swing 57, FM4 Rhodes min9 chords with a PAN LFO, held pads, a melody, the HALL | 46.8% |
| `dub.cpp` | DUB | dub techno | 118, F minor | one chord into long echoes, a cutoff lock per hit, an 8-bar LFO, throws | 30.8% |
| `drift.cpp` | DRIFT | ambient | 80, D dorian | polymeter (11, 13 and 7 steps at different speeds), probability, LONG delay, HALL shimmer, WAVE pad | 43.4% |
| `electro.cpp` | ELECTRO | electro | 128, E phrygian | 808 kit, broken kick, cowbell, slide bass, sync lead, a lo-fi scene; no POLY voices | 30.0% |
| `breaks.cpp` | BREAKS | breakbeat jam | 134, A minor | a synthesized break with ghost snares, A:B and chance, TRACK PLAY RND4, half time | 31.7% |
| `chaos.cpp` | CHAOS | crazy breakbeat | 150, D phrygian | rolls over LEN to 1/64, RND1/RND2/PING/REV, 12- and 10-step loops, S&H reese | 40.7% |
| `smash.cpp` | SMASH | drum chaos, sparse melody | 155, F minor | six drum tracks, ratchets to 8, rolls, beat repeats; reese and a pluck | 34.5% |
| `night.cpp` | NIGHT | breakbeat x synthwave | 132, A minor | SMASH's drums under Am F C G on a string pad, octave bass, gliding lead | 37.3% |
| `steel.cpp` | STEEL | straight breakbeat | 140, E minor | no swing, micro or FEEL; rolls on the grid, a loud reese, a dark pad, a pluck | 33.9% |

Peaks are A05, 8 s after PLAY, per 496,000-cycle audio block, measured 2026-11-29 on the rework
(`runtest.sh`, cl6x). The unit reads about 1.2-1.8x the emulator (docs/BUDGET.md), so DEEP and
DRIFT may reach the CPU guard's 70% there; the guard sheds POLY voices rather than drop out.

Each project: six 64-step patterns in bank A, an arrangement chain of 48-72 bars, two or three
scenes, two or three macros and eight mute states. The comment at the top of each generator says
what each track and pattern does.

## The rework of 2026-11-29

After the preset review (PRs 280-282) every generator loads the re-voiced presets, and the pins
that kept the old values of SHORT, CLAP, EPIANO and RUBBER (#225) are gone. Each track was
rendered alone before and after, and where a re-voiced sound came out louder or quieter its fader
moved back to where it sat (`trim()`): the hats above all (TIGHT, TICK, SHAKE and TECHNO's came
out 3-7 dB louder, full under 2 kHz where they used to be thin). Then the master stages of
2026-11-28/29, set by rendering each arrangement against the project before them and against a
released techno mix: PSH into the soft clip (CLP 16, which holds the peaks at -1.5 dBFS), the
lows in mono under 85 Hz (MNO 60), the drum bus on the drum machines (DRV, GLU, and OTT on the
techno ones), and WID on the hats, rims and ghosts. The projects come out 2-5 dB louder with 3-5
dB less crest and wider highs; DRIFT keeps its dynamics and gets MNO and WID only. RUMBLE is not
used: it low-passes the whole reverb return, and every one of these needs its reverb for more
than the kick.

## Building

    tools/showcases/build.sh                     # all ten: build/showcases/<name>/card/...
    tools/showcases/build.sh --render dub        # and the renders: build/showcases/dub/audio/*.wav
    tools/showcases/build.sh --starter           # and copy the projects into content/starter/projects/
    tools/showcases/runtest.sh dub 4             # emulator load of A05, after tools/build.sh

All in WSL. `--render` writes every pattern for 8 bars, the stems of the heaviest pattern and
`<PROJECT>_ARRANGEMENT.wav`: the chain with performance moves (fills, macro sweeps, morphs, mute
recalls, beat repeats), each of which returns to rest. A render fails if the mix leans more than
3 dB to one side. The same moves go into each project's PERF lane (`showcase_lane.inc`,
core/perflane.hpp), so the unit plays them from the file with no hands, and the arrangement render
plays the lane rather than posting them; `--no-lane` leaves them out of the project.

A built generator (`$ENAGA_BUILD/showcase_<name>`) also takes, after OUTDIR:

- `--arrangement`: only the arrangement render.
- `--from DIR`: render the project saved in DIR (say `content/starter/projects/DUB` from before a
  change) in place of the generated one, through the same renders and moves, for an A/B. Nothing
  but audio is written.
- `STRATA_TWEAK="m8=16 m9=60 w3=40 l1=90"` in the environment: master and send bytes, WID, SLAP,
  faders, duck and kit parameters on top of the project, to try mixer settings without editing
  and rebuilding (`showcase_tweak.inc` has the keys). Write what you keep into the generator.

`showcase_head.inc` holds the shared builders (slots, triggers, chords, chain, macros, `trim()`,
the send and master byte names) and `showcase_tail.inc` the file writing, the read-back check,
the renders and `main()`; `deephouse.cpp` and `techno.cpp` predate them and carry their own. The
renders call `Engine::step_waves()` every block, as App::update does on the unit, or a WAVE voice
would play only its sub.

The mp3s of every arrangement are in the project Library (`*_ARRANGEMENT.mp3`, and the
before-and-after `*_OLD.mp3` / `*_NEW.mp3` of 2026-11-29), not in git.
