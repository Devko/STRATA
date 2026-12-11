# BUDGET: the milestone measurements (2026-11-21 to 2026-11-22)

Moved here from docs/BUDGET.md on 2026-11-25. These are the measurements each milestone was
built against, M0 to M6 and the first device build: history now, superseded by the figures in
docs/BUDGET.md and the unit rows still to come. Code comments cite them as
`docs/archive/BUDGET_MILESTONES.md, M2` and the like. Kept for the record and its method.

### M0 — skeleton

| Configuration | Peak | Blocks | Overruns | Where | Date |
| --- | --- | --- | --- | --- | --- |
| Skeleton, GCC-only | **1.52%** (7,524 cycles) | 653 | 0 | emulator | 2026-11-21 |
| Skeleton, cl6x | not measured — cl6x not installed | | | emulator | |
| Skeleton, GCC-only | **not yet measured** | | | **unit** | |

The skeleton outputs silence, so its load is Enaga's own overhead plus the draw path. It is the
baseline every later figure is read against.

1.52% sits right alongside Enaga's own tone example, which its design log puts at about 1.6% on
the emulator — so the skeleton adds nothing measurable of its own, which is what a baseline
should show. Reproduce with `tests/scenario_m0.sh`, which asserts the figure stays in that range
so an accidental per-block cost shows up as a test failure rather than as drift.

Package size: 7,200 bytes (payload 7,136, bss 24).

### M1 — scheduler and drums

Emulator, 130 BPM, the default four-track techno kit (KICK, SNARE, HAT closed, HAT open), filter
off, lo-fi off, sends closed. 3,072 blocks, **0 overruns** in every run.

| Configuration | Peak | Cycles |
| --- | --- | --- |
| Idle, transport stopped | **2.14%** | 10,629 |
| Playing, cl6x | **20.14%** | 99,878 |
| Playing, GCC only | **22.32%** | 110,727 |

**The important finding: cl6x is only buying 1.11× here, not the 2.2× Enaga measured.** That is
not a disappointment in cl6x — it is because almost none of STRATA's DSP is going through it.
`build_app.py` sends only `*.ti.c` files and Enaga's own DSP library to cl6x, and every
per-sample loop in the machines and the insert chain is currently plain C++ in a `.cpp`. **The
2.2× is available and unclaimed.** Moving the hot loops into `*.ti.c` is the single biggest
lever left, and `CLAUDE.md` already requires it; it has simply not been done yet.

**Against M1's exit criterion of under 15%, this does not pass — but the criterion is about the
unit, and these are emulator figures.** Three reasons the unit number should be lower:

- the emulator models no caches or bus latency, and Enaga measured pure computation running
  about **25% faster** on real hardware
- this is the **peak** block, which is the one where several drums trigger together; the average
  is well below it
- none of the `*.ti.c` work above has been done

So the honest position is that M1's load criterion is **not closed** and cannot be closed without
hardware. It is a line in `docs/UNIT_CHECKLIST.md`, not a tick here.

Package: 133,888 bytes (payload 133,824, bss 26,096).

### M2 — hot loops in `*.ti.c`

M1's finding, answered. `build_app.py` sends only `*.ti.c` files and Enaga's own DSP library to
cl6x, STRATA had **no** `*.ti.c` file at all, and that is why cl6x was buying 1.11× there instead
of the 2.2× Enaga measures on its own synth example. Five sets of per-sample loops have now moved
into three plain-C files, which cl6x compiles while every other translation unit still goes
through GCC:

| File | What moved into it |
| --- | --- |
| `dsp/drumloops.ti.c` | KICK's body shaper and its click; SNARE's tuned pair; HAT's square bank and its VCA; the declick ramp all three share |
| `dsp/chainloops.ti.c` | the insert chain's drive, lo-fi and duck — the three loops chain.cpp's own cost comment named |
| `dsp/masterloops.ti.c` | the master's peak detector, gain ramp, soft limiter and the interleave |

**The move is a compilation-unit change and nothing else**: the same expressions in the same
order, through the same inline `<enaga/dsp/math.h>` functions. Checked two ways. The host suite
passes unaltered — 175,313 checks for the subset this work touches, 218,456 with the machines
being written in parallel, 0 failures — and a renderer built twice from one harness, once against
`dsp/` as of the M1 commit and once against it now, produces **byte-identical** output over
32,768 frames of a four-track beat with every extracted stage switched on (drive, a filter mode,
lo-fi, the duck, both sends, voice stealing and the limiter).

Same scenario as M1 in every other respect: `tests/scenario_m1.sh`, emulator, 130 BPM, the
default four-track kit, 3,072 blocks, **0 overruns in every run**. cl6x is **8.5.0.LTS**, now
installed at `~/ti/ti-cgt-c6000_8.5.0.LTS`; `tools/build.sh` reports `building with cl6x` and
names the three files. (This paragraph used to say the "Toolchain status" table above still read
"not installed"; it was corrected at the end of M2 and now records the install. The *second*
open question there, whether TI's licence permits redistributing cl6x output in a released
`APP.ENA`, is untouched by this work and still needs a human's reading. Note for anyone checking
the version: the flag is `cl6x --compiler_revision`, which prints `8.5.0`. `--version` is not a
cl6x flag — it exits non-zero and prints nothing, which reads exactly like a missing compiler.)

Read the workload before the figures: every number below is the **four-track** kit, with
`app/engine.cpp` rendering `machines_[0..3]` and M1's default pattern, which is what M1 measured.
Each before/after pair was measured minutes apart with nothing between them but the extraction
itself. The parallel M2 work has since wired PERC and three more machines into the default kit,
so `tests/scenario_m1.sh` on a later tree measures a **different**, heavier workload and will not
reproduce these figures — it needs its own baseline, taken once that kit settles.

| Configuration | Peak | Cycles |
| --- | --- | --- |
| M1, playing, cl6x (no `*.ti.c`) | 20.14% | 99,878 |
| M1, playing, GCC only | 22.32% | 110,727 |
| **M2, playing, cl6x** | **12.02%** | **59,601** |
| **M2, playing, GCC only** | **21.64%** | 107,315 |

**cl6x now buys 1.80×, where M1 measured 1.11×**, and the four-track beat went from 20.14% to
12.02% of the block — a 1.68× speed-up of the whole audio callback, Enaga's own ~3% of fixed
overhead included.

#### What each extraction bought

Measured one at a time, in this order; each row is the whole app with that extraction added to
the ones above it.

| Moved into `*.ti.c` | cl6x peak | Cycles | Saved | GCC-only peak |
| --- | --- | --- | --- | --- |
| — (M1 baseline, reproduced) | 20.14% | 99,878 | — | 22.32% |
| KICK body shaper + click | 17.00% | 84,297 | 15,581 (3.14 points) | 22.08% |
| SNARE tuned pair | 15.30% | 75,907 | 8,390 (1.70 points) | 22.08% |
| HAT square bank + VCA | 13.55% | 67,196 | 8,711 (1.75 points) | 21.95% |
| chain drive + lo-fi + duck | 13.07% | 64,813 | 2,383 (0.48 points) | 21.95% |
| master peak + ramp + limiter + interleave | 12.02% | 59,601 | 5,212 (1.05 points) | 21.64% |

The order of the first three is exactly what the machines' own cost comments predicted. KICK's
shaper is the single most expensive loop in the app — a reciprocal **and** a sine every sample,
because dirtiness blends between them — and it alone is 3.14 points. SNARE's pair is two
reciprocals and no sine. HAT's bank is six integer accumulators, which is why six oscillators
cost less than one of KICK's samples.

The chain row is small **only because this kit asks so little of the chain**: in the default kit
the filter is off, lo-fi is off and the duck depth is zero, so exactly one of the three loops ran
at all, on one track of four (the kick's drive). With eight tracks driving, crushing and ducking
it is eight passes a block, which is M0.5's measurement to make. The master row is the opposite
case — those four loops run on every block whatever is playing, which is why they were worth
moving even at a few flops a sample.

The GCC-only column barely moves, and it should not: with `ENAGA_TI_CGT=none` the same compiler
builds the same arithmetic either side of the move and only the translation unit changes (the
3,412 cycles it does drop are the loops no longer being inlined into the C++ around them).
**Essentially the whole gain is cl6x's**, which is the point of the file split and the reason
`CLAUDE.md` asks for it.

#### What was deliberately left alone

- **`Svf::process`, `Svf::cascade`, `Envelope::render`, `OnePole::process`, `enaga_mix`,
  `enaga_mix_product`, `enaga_scale`, `enaga_multiply`, `enaga_ramp_stereo_add`, the delay and
  the reverb.** Already C block functions in Enaga's library, which `build_app.py` builds with
  cl6x. chain.cpp named the filter as its largest per-track stage; it needed nothing at all. This
  is most of the per-sample work left in the insert chain and all of it in the sends.
- **`Duck::render`.** A sequential state machine (attack, a hold counter, release) run **once per
  block for the whole mixer**, not once per track, whose per-sample work is one add. Its stage
  transitions are a loop-carried dependency cl6x cannot pipeline either, so the move would buy
  almost nothing and would put the envelope's shape at risk for it.
- **The send bus's mono-to-stereo copy** in `finish_block`: one block copy, only while the delay
  is live, with no arithmetic to pipeline.
- **Everything in `prepare()` and the machines' slice loops.** Control rate, or a handful of
  iterations per block.
- **A cheaper shaper.** kick.cpp and snare.cpp both suggest a polynomial fit for 1/(1+|t|) over
  [1, 2] in place of `enaga_reciprocal`. That would change the sound, so it belongs in its own
  change with a listening test — not hidden inside a compilation-unit move.

#### Is there more to get this way?

For this kit, the returns have flattened. **No hand-written per-sample loop is left in the M1
audio path** apart from `Duck::render` and that one block copy; what remains is Enaga's ~3% of
fixed overhead, its cl6x-built block functions (now the bulk of the per-sample cost), the
per-voice control-rate arithmetic and the voice logic. So the next load lever for four drum
tracks is not another `*.ti.c` file but fewer or cheaper stages. The next *useful* `*.ti.c` work
is in code that does not exist yet: the chain's own loops once eight tracks actually drive and
duck (M0.5), and whatever per-sample loops PERC, SAMPLE and VA MONO bring with them — each of
those should be born in a `*.ti.c`, not moved into one later.

Against the milestone: M1's criterion is under 15% **on the unit**. The emulator now says 12.02%
with cl6x, and it models no caches while Enaga measures pure computation running about 25% faster
on real hardware — so this is now the right side of the bar on the emulator, which is still not
the same as passing it. The unit decides (`docs/UNIT_CHECKLIST.md`). And a GCC-only build still
does not get there: 21.64% for four tracks leaves nothing for the other four, which is exactly
the exposure the "Toolchain status" section asks to keep visible.

Package, with only M1's own sources staged — PERC and SAMPLE are in the tree being written in
parallel, so the repo build's figure is not a clean comparison: 144,768 → **143,776** bytes with
cl6x (payload 144,704 → 143,712, bss unchanged at 26,120), and 155,840 → 155,808 GCC-only. The
image got *smaller*: each loop was inlined at every call site before and is one called function
now. Neither figure matches M1's 133,888 because `app/` grew in parallel with this work. Worth
recording for the comparison above: while the figures in this section were being taken, PERC and
SAMPLE existed in `dsp/` but contributed **0 bytes** to the image — `--gc-sections` dropped them
because nothing referenced them yet, and the repo build and this isolated build came out the same
size to the byte — so their arrival between runs cannot have moved any figure here.

### M2 — eight tracks (the exit criterion)

All eight track slots filled and sounding, 130 BPM, 3,072 blocks, **0 overruns in every run**.
Emulator figures, so they compare versions rather than settle the target — but the *ratio*
between the two columns is the point here, and that is a property of the compilers.

| Configuration | cl6x | GCC only |
| --- | --- | --- |
| Cheap settings (filters off, lo-fi off, sends closed) | **17.00%** | 28.38% |
| **Worst case**: drive, LP24, lo-fi and both sends on all eight tracks | **23.61%** | **44.26%** |

**M2's exit is "all 8 tracks under 40% worst-case load", and with cl6x that passes with room to
spare. GCC-only does not pass at all.**

Two things to read carefully before treating this as settled:

- **Track 7 is a stand-in.** CHORD wants VA POLY, which is M6, so that slot currently holds a
  second mono VA. VA POLY has six voices against this one, so the real eight-track worst case
  will be **higher** than 23.61% — by roughly five more computed voices, which the measured
  1,868-cycle figure puts at about 1.9 points, plus whatever its chord logic costs.
- Track 8 plays a **synthesised placeholder loop** (eight slices built in `Engine::init`), not a
  WAV off the card. Real sample playback reads DDR, which Enaga measured at about 40% more than
  computing, so that track will also cost more once M4 can load files.

So: comfortably inside the bar today, with two known increases still to come and 16 points of
headroom to absorb them.

### M3 — sequencer depth (no per-block cost, and that is the finding)

M3 adds undo, live and motion recording, the step page, copy and paste and polymeter. None of it
is DSP, so the expected per-block cost is **zero**, and measuring it is how you find out whether
some of it accidentally landed in the audio callback anyway.

Same scenario, same kit, same tempo as M2's first row: `tests/scenario_m1.sh`, 3,072 blocks.

| | cl6x | GCC only |
| --- | --- | --- |
| M2, default kit | 17.00% (84,320 cycles) | 28.38% |
| **M3, default kit** | **17.01%** (84,381 cycles) | **28.92%** (143,446 cycles) |

0 overruns in every run. With cl6x the difference is **61 cycles**, which is noise: the
sequencer's new work is all control-rate, happening when a command arrives rather than every
block, so a milestone with no DSP in it moves the per-block cost by nothing.

The GCC-only column moved further — 0.54 points, about 2,700 cycles — and that is worth not
glossing over, because nothing new runs per block in either build. The likely reason, **stated as
a hypothesis and not measured**: with `ENAGA_TI_CGT=none` the hot path is the C++ in `dsp/` and
`app/engine.cpp`, and `Engine::apply`'s switch grew by a dozen cases in this milestone, which can
change GCC's inlining and scheduling decisions for the whole translation unit. With cl6x the hot
inner loops live in `*.ti.c` and are compiled apart from all of that, which is exactly why they
were moved there and why that column barely moves. If this matters later, the way to settle it is
the same trick M2 used for the extraction: build one renderer against both trees and compare.

Either way it changes no conclusion. The cheap kit was never near the bar in either build, and
GCC-only's *worst case* already failed at M2 (44.26% against 40%).

**A peak figure is only meaningful next to its run length**, and this milestone made that
concrete in two directions. `tools/render.py`'s 20-second render covers 15,209 blocks and finds
**17.67%** (87,620 cycles) on the same kit — a longer run catches a worse block, so 17.67% is
the honest "worst seen so far" and the two 17.0% figures above are a like-for-like comparison at
3,072 blocks rather than the ceiling.

In the other direction, `tests/scenario_m3.sh` reports **13.68%** for the same kit, which is *not*
a different result —
it runs 700 M cycles against the other's 1,600 M, so its peak window never catches the block
where the open hat, the stab and the sampler overlap. A peak figure is only comparable against
the same run length, which is why the load tracking stays on the longer scenario.

#### What M3 costs instead: memory, and a spike per edit

| | M2 | M3 |
| --- | --- | --- |
| `APP.ENA` | 202,168 bytes | **246,720 bytes** |
| bss (zeroed at load) | ~69 KiB | **208,952 bytes** |

The bss growth is almost entirely `core/undo.hpp`'s 17 whole-pattern snapshots — 16 levels plus
the slot the live state is parked in on the way past — at about 8.2 KiB each. That is a
deliberate trade: `docs/SPEC.md` budgets 2 MiB for "patterns, kit, scenes, 16 undo levels" and
snapshots use a fourteenth of it, in exchange for an undo that cannot be wrong about what it
restores. A delta scheme would have had to describe every kind of edit correctly, lock-pool
relocation included.

Per-edit costs, all of them in audio context and all of them once per edit rather than per block:

| Operation | Cost | When |
| --- | --- | --- |
| `undo_mark` | one ~8.2 KiB struct copy, about 8,000 cycles — 1.6% of one block | once per edit *gesture*, not per encoder click (`Gesture` coalescing) |
| `undo` / `redo` | two of the same | a key press |
| `range_paste` | 2 KiB stack frame, up to 1,024 `Lock` copies | a paste |
| `lock_delta` on a full pool | one pool compaction, then a retry | only when the pool is full |

The gesture coalescing is what keeps the first row honest: a 40-click encoder sweep is **one**
snapshot, not forty, which is also what keeps the history 16 *edits* deep rather than 16 clicks.

#### Audio measured off the render, not just the load counter

`tools/render.py` (new, and what `docs/SPEC.md`'s testing table has always asked for) renders the
output offline to a WAV, draining the emulator's capture ring as it fills rather than reading it
once at the end — Enaga's own `emulate.py` keeps only the last 32,767 frames, 0.68 s.

On the default kit: **peak 0.00 dBFS, RMS −17.8 dBFS**, with 4 samples of 65,534 sitting at
exactly −2^31. Those four are the master's soft limiter **holding its ceiling**, not the output
clipping: the limiter is written so it "cannot be driven past full scale"
(`dsp/masterloops.ti.c`), and a float of exactly −1.0 converts to exactly −2^31. An 18 dB crest
factor on a drum mix that is touching the limiter a handful of times a second is what a techno
master is supposed to look like. Worth re-measuring if the kit's levels ever change, because the
same figure would mean something quite different if the count went from 4 to 400.

### M0.5 — budget spike (the fixed per-block tax)

**Folded into the M2 worst case above, deliberately.** The spike was planned as a throwaway
harness to measure the fixed chain before any engine existed. By the time the schedule reached
it, the real insert chain and buses were already written and tested, so building a second
imitation of them would have measured a copy instead of the thing. The worst-case row above —
drive, a 24 dB filter, lo-fi, the duck and both sends on all eight tracks — is the measurement
the spike was for, taken on the real code.

What it says: the fixed tax is the difference between the two M2 rows, **6.6 points** with cl6x
(17.00% to 23.61%). That is far below the ~30% that would have forced an architecture change,
and well under the 16% that delay and reverb alone measured before the chain learned to stop
running them when nothing feeds them. **No architecture change is needed.**

The original four-configuration table is kept below for the record; the first two rows are
answered by the M2 table above.

The point of the spike: voices are about 11% of the block in total, while delay and reverb
alone measured 16%. The dominant cost is the fixed chain, and these four rows decide whether
the 8-track architecture holds. See `docs/archive/PLAN_MILESTONES.md`, M0.5.

| Configuration | Load | Where | Date |
| --- | --- | --- | --- |
| 8 insert chains + both sends + master, cl6x | | **unit** | |
| 8 insert chains + both sends + master, GCC-only | | **unit** | |
| Sends off (insert chains + master only) | | **unit** | |
| 4 insert chains instead of 8 | | **unit** | |

**Go/no-go:** if the fixed tax exceeds ~30%, change the architecture before writing engines.
Candidates, cheapest first: mono send busses, a shared filter across the drum tracks, lo-fi out
of the fixed chain into an optional stage, or a cheaper reverb.

### M4, M5 and M6 — measured in the emulator, GCC-only (2026-11-21)

A cloud session built the tic6x toolchain from source and ran the emulator, so these are real
numbers rather than estimates. **What is still missing is cl6x**: TI's installer needs an
interactive licence click, so every figure here is the GCC-only build and the ~2.2x this document
records for cl6x has NOT been applied. A GCC-only number near the target is therefore not a
failure, and one comfortably under it is not yet a pass on the unit.

Emulator caveats that apply to every row: no cache model, and **peak depends on run length** --
the same build reads 33.07% over 1,257 blocks and 28.0% over 9,362 -- and this time the LONGER
run reads lower, because the 1,257-block run's window happens to catch the chord. Compare
versions, not targets.

| Scenario | Blocks | Peak (GCC-only) | Overruns |
| --- | --- | --- | --- |
| `scenario_m0.sh` — init, nothing playing | 653 | **2.44%** | 0 |
| `scenario_m1.sh` — the beat, M1's own tripwire | 1,257 | **41.26%** | 0 |
| `scenario_m3.sh` — the default beat, M6 build | 1,257 | **33.56%** | 0 |
| `scenario_m4.sh` — + stop, queue A02, save | 1,661 | **28.86%** | 0 |
| `scenario_m5.sh` — + PERFORM, scene capture, macro assign | 1,258 | **35.86%** | 0 |
| `scenario_m6.sh` — + KEYS, three keys recorded | 1,661 | **38.25%** | 0 |
| `tools/render.sh --seconds 8` — 8.2 s continuous | 6,338 | **41.1%** | 0 |

**m1 and m3 play the same beat and read 41.26% and 33.56%**, which is the run-length effect this
section opens with and not a contradiction: m1's window happens to catch the block where the
chord, the open hat and the sampler overlap. Compare a scenario against itself across builds,
never one against another.

**The sidechain duck costs +0.32 points**, and it was free before only because it did nothing.
`Engine::init` set every track's duck depth with `t == duck_source_ ? 0.0f : 0.0f` -- both arms
zero -- so docs/SPEC.md's M2 duck was dead code while `trigger_duck` still fired on every kick
and `begin_block` still rendered the curve. The cost of turning it on is seven per-sample
multiplies, which is what this figure is, and the rendered mix loses 0.23 dB of RMS: a duck doing
its job. The DEPTH (0.35) is a judgement and not a measurement -- SPEC gives the duck's attack,
hold and release and no depth -- so it wants settling by ear.

**The baseline moved, twice, and both moves are explained below.** The previous build of the same
scenarios read 22.72 / 22.72 / 23.51 / 30.64. `Step::length` becoming audible took 2.4 points
OFF, and registering VA POLY on the CHORD track with a four-note chord put 12.7 ON.

#### GRAIN: written, verified, unmeasured, and unreachable

`dsp/grain` is in the tree and host-tested, and it has **no track**. docs/SPEC.md's default kit
fills all eight with other machines, so GRAIN cannot sound until a track's machine is switchable,
which is not written. `machines_` therefore never points at it, `--gc-sections` drops its code,
and APP.ENA is the same size with it in the tree as without.

That means a plain build proves only that it COMPILES for the C674x. To prove it LINKS -- the
hazard that matters on this toolchain, where a 64-bit divide pulls in libgcc's ARM unwinder and
the whole app stops linking -- every entry point was forced into the link by taking a `Machine *`
to it, which keeps the vtable and so keeps every virtual:

| | APP.ENA | bss |
| --- | --- | --- |
| GRAIN in the tree, unreferenced | 422,600 | 1,265,512 |
| GRAIN forced into the link | **439,568** | 1,267,600 |

So GRAIN is 16,968 bytes of code and 2,088 bytes of state, it has no undefined symbols
(`build_app.py` refuses them), and it allocates nothing at all -- not even in `init()`, because it
reads PCM the track already holds.

#### GRAIN measured: +1.6 points at mid density, +9.2 at maximum overlap

Measured the same way VA POLY was -- GRAIN put in the Sampler's slot on track 8 of the default
kit, fed the placeholder sample, `scenario_m3.sh` re-run. Same build, same beat, GCC-only:

| Track 8 | `scenario_m3.sh` peak | Over a silent track |
| --- | --- | --- |
| silent (`machines_[7] = nullptr`) | 32.33% | — |
| the Sampler, as shipped | 33.39% | +1.06 |
| GRAIN, DEN 0 (lowest overlap) | 33.91% | **+1.58** |
| GRAIN, DEN 64 (the default kit's knob) | 33.91% | **+1.58** |
| GRAIN, DEN 127 (maximum overlap, the full pool) | 41.56% | **+9.23** |

So GRAIN is about 1.5x the Sampler at the density a kit ships with, and **+9.23 points -- about
45,800 cycles -- with all eight grains in the air**. docs/SPEC.md budgets 21,520 cycles (4.3%),
so the worst case is 2.1x over, GCC-only. That is a far better position than VA POLY's 10.1x, and
`dsp/grain.hpp`'s derived estimate (~9,000-11,000 cycles for eight grains) was 4.2x optimistic --
wrong in the same direction as VA POLY's, by less.

DEN 0 and DEN 64 reading the same figure is not a mistake: at both, few enough grains overlap
that the peak block holds the same number of them.

**This figure is a FLOOR, not a worst case, and the reason is the one thing the estimate could
not bound.** The placeholder sample is 400 ms of mono int16 -- 38 KiB, which sits in cache
entirely -- so eight grains reading it are eight streams over one resident buffer. The open
question was always the cache behaviour of eight concurrent reads into a MULTI-SECOND sample with
heavy SPR, where every grain starts at a fresh random offset and a sprayed cloud may be almost
all L1D misses. The emulator has no cache model, so the emulator cannot answer that at any
density, with any sample. Only the unit can.

**The rest of the estimate should still not be trusted.** The derivation in
`dsp/grain.hpp` counts ~19 flops and 5 integer ops per sample per grain and scales off Enaga's
two published figures to land at ~1,000-1,300 cycles per grain, so ~9,000-11,000 for eight
(1.8-2.2% of the block) against SPEC's 21,520. The measurement above puts the real figure at
~5,700 cycles per grain on a cache-resident sample, so the per-grain derivation is out by about
four. For VA POLY the same kind of derivation was out by ten. **Two machines, two derived
estimates, both optimistic** -- which is the argument for measuring the next one before
designing around its cost rather than after.

The part of GRAIN's estimate that could not be bounded at all is the cache behaviour of eight
concurrent read streams. Under heavy SPR each grain starts at a fresh random offset, so a sprayed
cloud may be almost entirely L1D misses -- and the emulator has no cache model, so the emulator
cannot answer it either. Only the unit can.

#### VA POLY costs 4.25 points per voice, and that is the figure to worry about

> Superseded in part: it is **3.82** since the optimisation loop two subsections below, which
> keeps the method and the reasoning here and replaces only the number. Everything about where
> the cycles are, and about SPEC's figure, still holds.

The default kit's CHORD track plays a MIN7 -- four notes -- so this is measurable by changing one
chord type in `build_default_beat` and re-running `scenario_m3.sh`. Four runs, same build, same
beat, GCC-only:

| Chord on the stab | Voices sounding | `scenario_m3.sh` peak | Over one voice |
| --- | --- | --- | --- |
| none (a single note) | 1 | 20.32% | — |
| `5TH` | 2 | 24.48% | +4.16 |
| `MIN7` — **what the default kit now plays** | 4 | **33.07%** | +12.75 |
| `MIN11` | 6 | 41.67% | +21.35 |

Linear at **4.25 points per voice**, which is about **21,100 cycles per voice per block**. Six
voices is therefore ~127,000 cycles, or **25.6% of the block on its own**.

docs/SPEC.md budgets **11,208 cycles for VA POLY entire**. The GCC-only measurement is **11.3x
that**, and even at the 2.2x this document records for cl6x it would be ~5x. One of three things
is true and the unit decides which:

1. **cl6x is worth much more than 2.2x on this code.** Plausible: `dsp/va.cpp` is C++ rather than
   a `.ti.c` loop, it is the branchiest hot code in the project, and 2.2x was measured on the
   drum loops, which are already branch-free. This is the optimistic case and it is untested.
2. **SPEC's figure was for a cheaper voice than the one that was built.** Each VA POLY voice is a
   whole `VaVoice`: saw, synced pulse, sub triangle, an SVF and two envelopes, the same voice VA
   MONO uses. Six of those is six VA MONOs. SPEC's 11,208 is close to **two** of them.
3. **The emulator is wrong about this code in particular.** It has no cache model, and a VA voice
   is almost pure arithmetic on registers -- the case an instruction-counting emulator should
   model BEST, not worst. So this is the least likely of the three.

CLAUDE.md's rule of thumb -- "all 18 voices together are about 11% of the block" -- is now known
to be wrong for the melodic machines, and by a wide margin. It holds for the drums, which are
short one-shots that go idle within a step; it does not hold for a sustaining voice. **A six-voice
chord is not a corner case** -- MIN11 is in the table precisely so all six can be used.

**Where the cycles are: 18% control-rate, 82% per-sample.** Measured, not argued, by sweeping
`VaVoice::kControl` on the MIN7 beat -- 64 frames a block, so 16/32/64 is 4/2/1 control steps:

| `kControl` | control steps per block | `scenario_m3.sh` peak | saved |
| --- | --- | --- | --- |
| 16 (shipped) | 4 | 33.07% | — |
| 32 | 2 | 31.12% | 1.95 |
| 64 | 1 | 30.17% | 2.90 |

Halving the step count saves 1.95 and halving it again saves 0.95, which is a **fixed ~0.98
points per control step** across the five VaVoices sounding (the bass plus four chord voices), so
~0.78 of each voice's 4.25 points. The rest is the per-sample loop.

That settles which lever is worth pulling, and it does NOT depend on cl6x or on the unit:

- **Raising `kControl` is not it.** Going to 64 is a 4x coarser envelope and filter update -- an
  audible cost -- for 2.9 points of 33. Reverted; the shipped value stays 16.
- **The per-sample loop is where the money is**, so the real option is the **buffered maths**
  `dsp/vapoly.cpp`'s header names: one oscillator pass over a whole slice for all six voices
  instead of six passes over one. That is a rewrite of the voice's inner loop, which is why it
  should wait for a figure from the unit rather than from an emulator with no cache model.
- **Dropping six voices to four** is the blunt option and is worth 8.5 points by this table.

One caveat on the split: it is GCC-only. cl6x pipelines a branch-free per-sample loop far better
than it does the branchy control-rate code, so on the unit the per-sample share should be SMALLER
than 82% -- which would make the control-rate term relatively more important, not less. That is
reasoning, not measurement, and it is one more thing the unit decides.

#### The optimisation loop: 4.30 -> 3.82 points per voice, bit-exact

Two changes, each measured on its own, same build and same beat as the table above, GCC-only.
CLAUDE.md asks for figures with AND without cl6x after a DSP change; the without-cl6x column is
the only one this environment can produce, because cl6x is not installed here (`tools/build.sh`
says so: "built with GCC only"). Both changes move work that cl6x compiles BETTER than GCC does
-- a branch-free fused loop, and a control step with two fewer transcendentals -- so the cl6x
column should show at least these savings and probably more. That is reasoning, and it is owed a
run on the machine that has the toolchain.
The method is that table's: change one chord type in `build_default_beat` and re-run
`scenario_m3.sh`, which gives a 5-voice reading and a 7-voice one (the chord plus the bass, both
on a `VaVoice`), and therefore a per-voice figure rather than a total to argue about.

| Build | MIN7, 5 VaVoices | MIN11, 7 VaVoices | per voice |
| --- | --- | --- | --- |
| before | 33.56% | 42.16% | **4.30** |
| + the fused output tail | 32.62% | 40.75% | 4.07 |
| + shared filter coefficients | **31.92%** | **39.55%** | **3.82** |

**11.3% off a voice**, and both changes are BIT-EXACT: every expectation in tests/test_va.cpp
and tests/test_vapoly.cpp held unchanged, and each change has a test that pins the equality
rather than a tolerance.

Across the whole suite, which is the figure to quote because it is what a scenario actually
reads -- every one of the six that has a VA voice in it came down by the same ~1.6 points:

| Scenario | before | after |
| --- | --- | --- |
| `scenario_m0.sh` — init, nothing playing | 2.87% | 2.87% |
| `scenario_m1.sh` — the beat | 41.26% | **39.60%** |
| `scenario_m3.sh` — the default beat | 33.56% | **31.92%** |
| `scenario_m4.sh` — + stop, queue, save | 28.81% | **27.15%** |
| `scenario_m5.sh` — + PERFORM, scenes, macros | 35.92% | **34.54%** |
| `scenario_m6.sh` — + KEYS, three keys recorded | 38.25% | **36.61%** |
| `scenario_m7.sh` — + every MIXER page and SETUP | 41.26% | **39.60%** |

m0 is unchanged to the cycle, which is the control: it plays nothing, so it has no VA voice to
make cheaper, and an unchanged number there says the difference is the voices and not the build.

The AVERAGE saving per voice is smaller than the marginal 0.48, and both numbers are honest. A
scenario's five VaVoices save 1.64 between them, 0.33 each: the bass is a `VaMono` with one
voice, so it passes no cache and gets only the fused tail, and the FIRST chord voice of each
slice is the one that computes the coefficients the others read. The marginal voice -- the sixth
of a chord, the one that decides whether a part fits -- saves the full 0.48.

**1. The fused output tail: 0.19 points per voice.** `dsp/valoops.ti.c`'s `strata_va_tail` does
in one pass what was `enaga_soft_clip_buffer`, then `enaga_multiply`, then a `mix_ramp` written
out in va.cpp -- three passes over the slice with the 16-float slice buffer written and read
back twice between them. dsp/va.cpp's own header had named this extraction since M2 and it is
now the only *.ti.c file the melodic machines have; everything else in the slice is an Enaga
block function and so already goes through cl6x inside Enaga's library.

The arithmetic is unchanged down to the associations -- `gain * (clipped * env[i])`, because
`enaga_multiply` formed that product before the ramp multiplied by the gain and float
multiplication is not associative. `va_the_fused_tail_is_bit_exact_against_the_three_passes_it_replaced`
runs the three Enaga functions and the fused kernel over the same data and compares with `==`.

**2. Shared filter coefficients: 0.24 points per sharing voice.** The voice's filter has no key
tracking, which dsp/va.cpp argues for musically -- "a bass line wants the same squelch at every
note of a pattern". So `g` and `k` depend on the settings, the filter envelope's value and the
accent, and NOT on the note: the voices of a chord, gated on the same frame with the same
shapes, run bit-identical filter envelopes and all six were computing the same `semitones` and
the same `tan_pi`, the two most expensive things in the control step. `VaFilterCache` (eight
entries, a linear scan, keyed on the envelope value by exact float equality) lets the first
voice of a slice compute them and the rest read them back.

0.70 points at four chord voices and 1.20 at six, so 0.23 and 0.24 per voice that shares -- a
consistent **~31% of the 0.78-point control step**, which is about what is left after the
per-voice `semitones(pitch - 69)` and the oscillators' two reciprocals, the parts that cannot be
shared because they depend on the note.

Three things were examined and NOT done, with the reasons, so they are not re-examined from
scratch:

- **Skipping oscillator passes at zero level** cannot help: the VA voice's mix is FIXED in
  dsp/va.cpp (`kLevelOsc1` 0.60, `kLevelOsc2` 0.14, `kLevelSub` 0.40, `kLevelNoise` 0.016), not
  user-settable, so no pass is ever at zero and a guard would be dead weight in the hot path.
- **Writing the noise instead of clearing and then adding it** would save one 1-store-per-sample
  pass of the eight, and would change the order of the oscillator sum -- float addition is not
  associative, so the voice would no longer be bit-exact. A ulp of drift for 1% of a pass is the
  wrong trade.
- **The "buffered maths" the previous section proposed -- one oscillator pass for all six voices
  -- does not work**, and it is worth writing down why rather than leaving it as a standing idea.
  Each voice has its own filter state, its own two envelopes and its own noise stream, so the
  only thing that could be shared is a sum taken BEFORE the filter -- which is a different
  instrument, not an optimisation. The voices are necessarily rendered one at a time.

What is left in the per-sample loop is Enaga's: the PolyBLEP saw, the synced PolyBLEP pulse, the
sub triangle, the noise, one or two SVF stages and the amplitude envelope. None of it is
STRATA's to rewrite (CLAUDE.md: never modify third_party/enaga), and all of it already compiles
through cl6x in Enaga's own library. **So the remaining lever really is cl6x's 2.2x and the
unit, which is where this section's predecessor left it.** Six voices now cost 22.9% of the
block GCC-only rather than 25.8%; against docs/SPEC.md's 11,208 cycles for the whole machine
that is 10.1x rather than 11.3x, and the three explanations in the previous section stand.

**`Trig::gate_frames` costs +0.06 points** and nothing more. The previous build of the same four
scenarios read 22.66 / 22.66 / 23.48 / 30.58, so converting `Step::length` to frames in
`Engine::fire` -- three multiplies and a table read per trig, at control rate -- is a rounding
error, and VA POLY's per-voice countdown costs nothing at all here because VA POLY is not yet
registered on a track. The countdown's real cost arrives with that registration: it adds one
compare per voice per control slice, and a slice cut on the gate's last frame.

The gate is also the first thing in STRATA to make a slice shorter than `VaVoice::kControl` on
purpose. That matters for the budget rather than the sound: the per-slice control work is paid
per slice, so a very short gate pays it more often. It is bounded -- one extra slice per note,
because the countdown stops at the gate -- but `dsp/vapoly.cpp` carries a `!s.pending` guard
whose only job is to keep a WAITING trig's short gate from re-slicing the note it is replacing,
which would not be bounded. Measured: re-slicing a started voice is bit-transparent, so that
guard is a cost guard and nothing else.

**Beat repeat's always-on cost: under 0.1 points now, and it was +0.82 when it was measured.**
Both numbers are right: the tax is a constant per block -- one 64-frame stereo copy and a
128-parameter compare -- and the peak block is now the chord's rather than an idle one, so the
same constant is a smaller share of a larger peak. `scenario_m5.sh` carries the m3 baseline and
fails if the gap ever exceeds five points, which is the check that matters; the original +0.82 is
the honest figure for the tax itself. That is the one DSP figure M5 owed. It covers `dsp/repeat`'s ring copy of every block plus the per-block performance pass,
and it is the shape expected of one 64-frame stereo copy and a 128-parameter compare.
`tests/scenario_m5.sh` carries the baseline and fails loudly if the gap ever exceeds five points.

**M6's 37.61% is 4.5 points above the same build's default beat**, and the whole of it is KEYS:
the scenario plays three keys into the pattern, so more tracks sound than `scenario_m3.sh` has.
GRAIN is still not registered, and it is the costliest voice in docs/SPEC.md's table -- so the
figure above is not the worst case, and the per-voice number in the table is the reason to get
a real measurement before adding it to a track.

Still unmeasured, because the emulator can press KEYS and nothing else (`emulate.py` has one
`--key` option and no pad or encoder support) and seven of M5's eight tools are on the upper
PADS:

| Change | Expected shape | Measured |
| --- | --- | --- |
| `dsp/repeat` HELD | one interpolated stereo read a frame, replacing the output | needs pads: the unit |
| Scene morph moving | 128 interpolations per move, control rate, shift not divide | needs an encoder |
| A macro moving | at most 16 values per move, control rate | needs an encoder |
| A throw | one parameter forced per block while held | needs pads |
| Mutation | one-off per press, main context | needs pads |

### What the first device build found

Three failures that no host compiler and no host test could have produced, all fixed:

1. **`core/pcm.cpp` included `<cstring>`.** The app is built `-ffreestanding -nostdlib` against a
   libstdc++ configured `--disable-hosted-libstdcxx`, which does not ship it. Now
   `__builtin_memcpy`, which needs no header.
2. **A GCC internal compiler error** compiling `core/project.cpp`'s `project_read`: "in priority,
   at haifa-sched.cc:1597". It needs `-O2` *and* `-funroll-loops` together -- `-O2` alone, and
   `-O2` with either scheduler pass off, all compile the file. `-funroll-loops` is one of
   build_app.py's flags and third_party/enaga is not ours to change, so the narrowest fix is a
   `push_options` / `no-unroll-loops` pragma around that one function. **To be reported upstream
   with that file as the failing case.**
3. **`dsp/repeatloops.h` used `unsigned int` where it meant `uint32_t`.** On tic6x `uint32_t` is
   `long unsigned int` -- a different type, same width -- so every call site was a compile error
   on the device and silently fine on x86. `dsp/chainloops.h` and `dsp/drumloops.h` take
   `<stdint.h>` for exactly this reason; now so does this one.

And one that stopped the LINK rather than a compile: a 64-bit divide in `Storage::progress`
pulled libgcc's `__c6xabi_divull` in, and on this toolchain that object also drags in the
ARM-style unwinder, whose `__exidx_start` / `__exidx_end` the app's linker script does not define.
The whole app failed to link for the sake of a percentage on the screen. Now 32-bit arithmetic,
which both products fit in.

**That last one is the same failure `seawaffle/enaga#1` fixes from the other side**, and it means
`docs/HANDOFF.md` was wrong to say "nothing in STRATA depends on it being merged". Nothing does
*now*, because the divide is gone -- but the next 64-bit division anywhere in `core/` or `app/`
will not link until that PR lands. `core/pcm.cpp` already hand-writes `div_u64` rather than
divide 64-bit, which is the pattern to follow.

---

# Retired measurements (moved from docs/BUDGET.md on 2026-12-11)

Superseded figures from Enaga 0.4.0 and earlier that nothing cites any more. Kept for the record and its method.

### PERC's FM loop in cl6x, and the per-block compares (2026-11-30, emulator, Enaga v0.4.0)

A cl6x profile of `stack` (main at `e392d2d`, the guest PC sampler over 600 M cycles after its
moves) put `Perc::run` first, at 7.95% of samples: PERC's FM pair was a C++ loop GCC compiled.
It is `strata_perc_fm` in `dsp/drumloops.ti.c` now, moved unchanged (bit-exact against the old
loop on the host). cl6x pipelines it at ii 20 (recurrence 13, resources 13: register pressure
from the two inlined sines), and it falls to 1.88% of samples. The cl6x emulator render of the
factory beat is the same, bit for bit, over 16 s; it starts two blocks later after PLAY, a
timing shift of the boot, not of the sound. The prepare skips' `__builtin_memcmp` (1.2% of
samples, the runtime's byte loop) became a four-byte compare in the same PR; it was not run
separately.

| Scenario, cl6x | before | after |
| --- | --- | --- |
| stack, peak / mean / p99 | 46.38 / 36.04 / 41.51% | **42.74 / 31.92 / 37.40%** |
| genload, peak / mean / p99 | 34.33 / 20.92 / 29.75% | 32.87 / 20.40 / 27.89% |
| energy | 37.12% | 35.62% |
| fm | 31.05% | 29.26% |
| shaping | 30.22% | 28.79% |
| factory | 29.21% | 27.70% |
| chorus | 29.02% | 27.70% |
| drumbus | 29.66% | 30.78% (one block's peak; the means fell everywhere else) |

All eight pass with cl6x. The top of `stack`'s profile after it: `envelope_steps` 6.95%,
`VaVoice::run` 6.71%, `strata_svf_inplace` 5.92%, `va_back_lp12` 5.30%, `reverb_chunk` 3.89%.
GCC-only figures were not taken: the loop is the same C there, compiled by the same GCC.

### The owed figures, from one full pass (2026-11-28, emulator, Enaga v0.4.0)

`main` at `db96b69` (#228, Track Launch merged), every scenario with cl6x and GCC-only; the
per-scenario table is in `docs/SCENARIO_LOG.md`. On this commit the factory beat (`factory`, `m7`)
reads **23.62% cl6x, 45.36% GCC-only**, and each figure below is against that.

| Scenario | cl6x | GCC-only | Against the beat |
| --- | --- | --- | --- |
| `osc` (E13, A01 as shipped) | 23.62% | 45.36% | +0.00 / +0.00: the VA rework costs the factory beat nothing |
| `factory`, tracks 6 and 7 at E13's worst case | 25.84% | 54.28% | +2.22 / +8.92 |
| `wave` (E14, WMN bass, WPL chord) | 26.18% | 50.03% | +2.56 / +4.67 |
| `fm` (E15, FM4 on the chord track) | 24.68% | 49.74% | +1.06 / +4.38 |
| `grain` (E16, SHIMMR on track 8) | 24.37% | 52.04% | +0.75 / +6.68 |
| `asr` (SAMPLE's SUS and REL; the ASR page) | 23.62% | 45.36% | +0.00 / +0.00, as expected |
| `width` (unison 96 on the chord track) | 26.68% | 51.13% | +3.06 / +5.77 (2026-11-27: +3.19 / +5.90) |
| `launch` (Track Launch: A07's part lands on track 3) | 24.68% | 45.92% | +1.06 / +0.56 |
| `genload` (the worst) | **34.99%** | 64.19% | GCC-only over 60, under its 70% tripwire |
| `energy` | 34.62% | 61.67% | |

Worst case 34.99% with cl6x against the 60% target. E13's worst case (pulse wave, OS2 sync, SUB
and DRV on both VA tracks) is the GCC-only build's sorest point, nine points, where cl6x pipelines
it to two. Track Launch's peak comes after A07's part has landed on track 3, so it
measures that part as much as the queue; the queue itself is control rate. WAVE's time to its first table (E14's third row) is
78 ms (2026-12-09, below).

The image grew: with cl6x payload 1,691,888 bytes and bss 1,670,656 (2026-11-25: 1,224,160 and
1,605,248), `APP.ENA` 1,691,952 (GCC-only 1,660,336). With three copies of a project on the
emulator's default 4 MiB card that no longer fits, which is why `scenario_projects` failed CARD
FULL with cl6x only; it runs on an 8 MiB card since.

### KICK's PNCH page, the reverb duck RDK and the master push PSH (2026-11-28, emulator, Enaga v0.4.0)

PNCH (dsp/kick.hpp) adds work only while a kick with it up sounds: KNK runs a second body loop
with one more envelope (two multiplies and an add a sample), TCK a noise block, a band-pass and
a multiply-add for its first ~10 ms, DRP one exponential a block. Its coefficients are made
only when its bytes move (a first build made them every block and cost the factory beat 0.46
points with cl6x). `scenario_sounds` now also loads TECHNO, which plays with KNK, TCK and DRP
up, so its peak includes them.

| Scenario, peak load | cl6x (main before) | cl6x, PNCH only | cl6x, with TAIL (2026-11-29) | GCC-only, PNCH only |
| --- | --- | --- | --- | --- |
| `sounds` (TECHNO; with TAIL, HEAVY: hold, rumble, choke) | 23.84% | 23.86% | 24.19% | 45.98% |
| `factory` | 23.84% | 23.87% | 24.34% | 45.57% |
| `m3` | | 22.90% | | 40.77% |
| `m7` | | 23.87% | 24.34% | 45.57% |

TAIL (CHK, the rumble swell, HLD) costs nothing measurable while it is at 0 by design, yet the
factory beat's peak moved by 0.46 points with it merged (23.88% before, 24.34% after; the
factory kit does not use TAIL). Not explained yet: moving TAIL's one per-block exponential
inside its change check did not move it. Open item: profile `factory` with
`tools/profile_guest.py` before and after the TAIL commit. HEAVY itself, with everything on,
peaks below the factory beat.

PSH, the master push into the limiter, adds no pass: it is one more factor in the gain ramp
the master already runs. With it up the limiter runs on more blocks, which `factory` already
covers at its peak (the kick hits the limiter there).

RDK (dsp/buses.cpp) is not in any scenario: no scenario turns MIXER ROUTE's D. At 0, or with
the duck idle, it adds one compare a block; turned up, two clears and two multiply-add passes
of 64 samples while the duck runs, an estimated 0.1 point. W84 on the unit checks MAX with it
up.

### The drum bus's OTT (2026-11-29, emulator, Enaga v0.4.0)

OTT adds two loops to the bus while it is up (`tools/ti_loops.py`, cl6x): the low band and its
detector, `strata_low_band`, 21 cycles a frame (one SVF's recurrence), and the lift,
`strata_low_lift`, 4: **25 cycles, about 0.3 points**. `drumbus` with all four up read 28.11%
cl6x, `factory` 24.01% in the same run (the peak's noise again; the loops are the figure).

### The drum bus: DRV, BOM, GLU (2026-11-29, emulator, Enaga v0.4.0)

On while any of its three is up; otherwise the drum tracks add straight into the mix as before
and the bus costs one compare a block. With it on, per frame with cl6x (`tools/ti_loops.py`):
the 27 Hz high-pass on both sides 2 x 21, BOM's resonance 21 plus its sum and two mixes about 6,
DRV's clip 2 x 8, GLU's peak 3 and the ramp 4, the bus into the mix about 4: **about 96 cycles,
1.2 points**. The high-pass is the largest part; a stereo SVF loop (two recurrences side by side,
as the DJ filter's cascade does) would take it to about 21.

| Scenario, peak | cl6x | GCC-only |
| --- | --- | --- |
| `drumbus` (factory beat, DRV BOM GLU up) | 26.24% | 48.90% |
| `shaping` (CLP MNO RDR RLP up) | 26.46% | 50.51% |
| `factory` (none of them) | 24.01% | 45.69% |

As with the shaping stages, the peaks carry the worst block's noise (2-3 points), so the loop
figures are the cost.

### LFO SLOW (2026-11-29)

No audio cost: SLOW multiplies a synced cycle's ticks or divides a free rate once, when the
LFO's settings are made (`LfoSettings::make`), and the LFO then steps once a block as before.
`scenario_lfoslow` checks the pushes and the page on the C674x; its peak is the factory beat's.

### JAM REC (2026-11-28, emulator, Enaga v0.4.0)

JAM REC writes the finished master to an Enaga recording stream every block: Enaga's
`enaga_float_to_pcm` to 24-bit over 128 samples and a 384-byte copy into the ring; the card writes
happen in Enaga's main loop, not in audio(). `scenario_jamrec` plays the default beat and records
about four seconds of it; the same build's `scenario_m1` is the beat alone. Run on `aa5e8e3`
with `jamrec m1 click freeze glide recmode audition`; all pass apart from `recmode`, whose eighth UP
came 20 M cycles after the seventh and was dropped (fixed in the next commit, and it passes with the
presses 35 M apart).

| | cl6x | GCC-only |
| --- | --- | --- |
| default beat (`m1`) | 22.92% | 45.23% |
| default beat with JAM REC running (`jamrec`) | **24.76%** (+1.84) | **46.31%** (+1.08) |

Peaks, so the difference carries about half a point of the run-to-run spread. Not the worst case
(that is `scenario_energy`, below). The card's write speed beside four sample streams is a unit question
(UNIT_CHECKLIST W63). Image with cl6x: payload 1,655,768 bytes, bss 1,670,384.

### STEMS (2026-11-30, emulator, Enaga v0.4.0, GCC-only)

STEMS records every track's stem and the send returns (docs/DESIGN_NOTES.md, "STEMS"). In
audio() it costs two adds a track a block in the mixer and a copy of eighteen planes into a ring;
the 16-bit packing and the Writers' copies are main-loop time. `scenario_stems` starts the
default beat and the stems together from the FUNC menu and records about four seconds; `m1`
is the beat alone, the same build. A first version that packed in audio() peaked at 70.74%
(70.7 with ring writes, 66.8 without them, 58.4 with only the mixer's part), which is why the
packing moved out.

| | cl6x | GCC-only |
| --- | --- | --- |
| default beat (`m1`) | owed | 56.47% |
| default beat with JAM REC running (`jamrec`) | owed | 58.94% (+2.47) |
| default beat with STEMS running (`stems`) | owed | **59.90%** (+3.43) |

The cl6x figures come from Roland's PC. The card's speed for 1.7 MB/s beside sample streams is
a unit question (UNIT_CHECKLIST W130).

### ENERGY at +64 (2026-11-28, emulator, Enaga v0.4.0)

ENERGY adds notes only above rest: ghosts on empty steps (hats most, perc, snare and samples,
the mono lines; the kick above +32; never the pads). `scenario_energy` turns it to +64 against the
default beat and keeps it there; `scenario_liverand` is the same beat, PLAY and PERFORM, without
it. The first run of `scenario_energy` (one long walk) is the figure below; its functional checks
were then split over two runs because the report keeps 16 log lines. The two-run version passes
with cl6x at 33.87% and GCC-only at 60.93% (its peak run is shorter).

| | cl6x | GCC-only |
| --- | --- | --- |
| `scenario_liverand` peak (the beat, no ENERGY) | 24.60% | 43.49% |
| `scenario_energy` peak, ENERGY +64 | **34.27%** (the new worst scenario, from `genload`'s 34.20%) | 61.27% |
| ENERGY +64 costs | +9.7 points | +17.8 points |

Under 60% with cl6x, which ships. GCC-only it is over 60, as `genload` is (63.88%), so the
scenario gives that build a 70% tripwire, a regression guard, not the budget. The cost is voice
starts, not DSP: the hats and percussion fill most of their off-beats at the top. If the unit
reads high, cut the hats' appetite first (`kFill` in core/energy.cpp). Down costs nothing; it
only removes notes.

### The sound review's fixes (2026-11-27, emulator, Enaga v0.4.0)

The clap's burst envelope, the VA accent's capped sweep (one compare where the cutoff is
computed), new LVL bytes on 28 presets, the factory faders and FM4 EPIANO's bytes. None adds
work per sample: `factory` is where it was before.

| Scenario, peak load | cl6x | GCC-only |
| --- | --- | --- |
| `factory` (A01 then A04) | 23.17% (23.16% at v0.5.0) | 45.00% (45.03%) |
| `fm` | 24.02% | 49.04% |
| `m1` | 23.17% | 45.00% |

### The v0.7.0 release build (2026-11-29, emulator, Enaga v0.4.0)

`main` at `baf6c32` (#283), the code v0.7.0 is tagged on; its cl6x `APP.ENA` is 1,951,440 bytes
(sha256 `2031c8c3…`). All 73 scenarios pass with cl6x once their scripts caught up with the boot
time and the new MIXER pages (`03f3a2d`); GCC-only, 61 of 73 pass (`docs/SCENARIO_LOG.md`). The
host suite (4,942,876 checks), `tools/audit_commands.sh`, `tools/check_rules.sh` and
`tools/enaga_check.sh` are clean.

| Scenario, peak load | cl6x | GCC-only | v0.6.0 (cl6x) |
| --- | --- | --- | --- |
| `factory` (A01 then A04) | 27.71% | 56.06% | 23.84% |
| `m0` (stopped, silent) | 7.15% | 11.60% | 4.61% |
| `ambient` (LONG + HALL) | 30.10% | 66.03% | 25.84% |
| `varispeed` | 37.74% | 69.46% | 32.15% |
| `energy` | 38.99% | 74.95% | 34.60% |
| `genload` | 34.48% | 67.15% | 35.40% |
| `stack` (everything turned up) | **46.75%** (the worst) | **83.26%** (the worst) | 45.41% |

Worst case 46.75% with cl6x against the 60% target, 1.34 points over v0.6.0's. A01 costs 3.9
points more than in v0.6.0, most of it the demo's master stages (#283), which also run while
stopped (`m0`, +2.5). The starter project DEEP reads 46.8% ("The demo projects reworked", above).
On the unit's ratios (1.2-1.8x on a light beat, 2.0-2.4x on dense parts) A01 may read 33-50% and
the stack could pass 60%: the unit's MAX on A01, A04, DEEP and DRIFT is what this release owes.

### The v0.6.0 release build (2026-11-28, emulator, Enaga v0.4.0)

`main` at `ff70ff5` (#262), the code v0.6.0 is tagged on; its cl6x `APP.ENA` is 1,836,184 bytes
(sha256 `344fdb60…`). All 67 scenarios pass with cl6x and with `ENAGA_TI_CGT=none`; the host
suite (4,888,367 checks), the same under ASan and UBSan, `tools/audit_commands.sh`,
`tools/check_rules.sh` and `tools/enaga_check.sh` are clean. Every scenario's figure is in
`docs/SCENARIO_LOG.md`, "The latest full pass".

| Scenario, peak load | cl6x | GCC-only |
| --- | --- | --- |
| `factory` (A01 then A04) | 23.84% | 45.54% |
| `ambient` (LONG + HALL) | 25.84% | 55.55% |
| `varispeed` | 32.15% | 56.21% |
| `energy` | 34.60% | 62.07% |
| `genload` | 35.40% | 64.46% |
| `stack` (everything turned up) | **45.41%** (the worst) | **79.93%** (the worst) |
| `audition` | 6.30% | 6.58% |

Worst case 45.41% with cl6x, against the 60% target, and 0.16 points under the stack's first
reading at `af72cfa`. On the unit's ratio for dense parts (2.0-2.4x) the stack could pass 60%,
so its MAX on the unit is the reading the next walkthrough owes.

### Enaga v0.3.0 to v0.4.0 (2026-11-27, emulator)

The same STRATA commit (main `ebc8428`) against both Enaga releases, six scenarios each, peak load:

| Scenario | v0.3.0 cl6x | v0.4.0 cl6x | v0.3.0 GCC-only | v0.4.0 GCC-only |
| --- | --- | --- | --- | --- |
| factory | 26.61% | 25.86% | 48.26% | 47.76% |
| ambient | 30.57% | 29.87% | 58.31% | 57.78% |
| wave | 30.80% | **30.05%** | 54.04% | 53.15% |
| gen | 30.20% | 29.45% | 51.01% | 49.90% |
| ratchetspan | 30.17% | 29.63% | 51.34% | 50.35% |
| m3 | 25.93% | 25.24% | 43.52% | 42.77% |

Every figure falls by 0.5-1.1 points. Most of it is Enaga's own audio interrupt (7,027 to 2,644
cycles a block on Enaga's emulator figures, about 0.9 points of 496,000); the held-sustain fast
path in `enaga_envelope_render` adds a little where envelopes sit on a sustain. STRATA's code did
not change. All 47 scenarios pass with cl6x on v0.4.0 (worst **30.05%**, `wave`; ambient 29.87%).
The unit should show the interrupt's saving too, but only with Enaga 0.4.0 firmware installed.

### The second review's fixes (2026-11-27, emulator)

A choke that ends clears its track's insert chain once (as `silence_track` does), and the chain
compares DRV's on/off with the last block's: control rate, nothing per sample.

| Scenario | cl6x | GCC only, `main` (edbaf9f) | GCC only, with the fixes |
| --- | --- | --- | --- |
| `scenario_ambient` (the worst case) | 32.33% | 57.88% | 58.03% |
| `scenario_choke` | 26.61% | 48.19% | 48.26% |

Then the click's sum clamped to +-1 (two selects a sample, while it rings): `scenario_click`
26.05% cl6x, 48.96% GCC-only.

Within the half point a peak moves between runs. All 46 scenarios pass with cl6x. GCC-only
`ambient` was 56.48% on 2026-11-25; it is now within two points of 60% on `main` alone, before
these fixes: cl6x ships, but the GCC-only margin is worth watching.

### Where the worst case goes, and the LONG delay in passes (2026-11-27, emulator)

`tools/profile_guest.py` runs a scenario's keys on the emulator, turns on its guest PC sampler
once the presses are done, and sums the samples by function (the app's symbols from app.elf,
which is linked at its load address, and Enaga's). Samples are of issued packets, not cycles,
and cover the whole CPU (draw(), the idle loop), so shares say where code runs, not exact load.
On `scenario_ambient` (the worst case, cl6x, 400 M cycles after the presses):

| Share of samples | Function |
| --- | --- |
| 15.0% | `strata_hall_process` (HALL reverb) |
| 12.9% | `strata_long_delay_process` (LONG delay) |
| 6.9% | `enaga_envelope_render` |
| 5.9% | `reverb_chunk` (the classic reverb, ringing out) |
| 4.8% | `strata_svf_inplace` |
| 3.6% / 2.1% / 1.5% | `Strata::update`, `Strata::draw`, `draw_mixer` (main loop, not audio) |

The two ambient kernels were the only hot audio loops cl6x did not pipeline at all
(`tools/ti_loops.py`: "Loop contains control code", the all-passes and lines being small loops
inside the frame loop). The LONG delay now runs a block as passes over chunks of up to 32 frames
(dsp/ambientloops.ti.c): where to read (the glide, the wow), the reads, the feedback's filters
and ceiling, the all-passes' and head's loads, then the stores. Every value is the same operation
in the same order, so it is bit-exact: `ambientloops_the_long_delay_in_passes_is_bit_exact_against_the_frame_loop`
runs the frame loop beside it (blocks of 1 to 64 frames, the delay gliding to its 16-frame floor,
where the chunks are shortest, ping-pong, the feedback to the freeze) and compares every byte, and
the emulator renders the cl6x build sample for sample as before. All five passes pipeline (ii 23,
7, 13, 10, 14: about 67 cycles a frame).

| | before | after |
| --- | --- | --- |
| `scenario_ambient`, cl6x | 32.33% | **30.19%** (-2.14) |
| `scenario_ambient`, GCC-only | 57.20% | 57.55% |
| `scenario_m3`, GCC-only | | 42.85% |

All 45 scenarios pass with cl6x; the worst is now **30.42%** (`scenario_wave`, WAVE MONO and POLY
on tracks 6 and 7), then `ambient` 30.19%.

**The HALL, at first held back.** The same treatment of `strata_hall_process` (seven passes,
all pipelined, about 84 cycles a frame) was bit-exact on the host and in the emulator's GCC
build, but its cl6x build's capture of `scenario_ambient` differed from the frame loop's in
every sample, so #196 left it out. It was not the sound:

### KICK's click path stops when its transient is spent (2026-11-27, emulator, Enaga v0.4.0)

The first change in this file that is not bit-exact, on Roland's go-ahead. KICK's click (a 1 ms
gate, slew, high-pass, a 5 kHz SVF, two one-poles of noise) rides the transient envelope, tau
5 ms, but ran for the whole note ("Optimization review", finding 4). Now, once the transient is
past its attack and under `kTransientFloor` (3e-6, -110 dB per unit of CLK, about 64 ms after
the hit), the click path and the transient envelope are skipped until the next hit, which gates
the transient on from zero as before. The shared noise generator still steps the same number of
times (`strata_rng_skip`, held to `enaga_noise_add` by `drumloops_the_rng_skip_leaves_the_state_noise_would`),
so every later hit draws the noise it always did.

What it changes, measured: 16 s of the default beat rendered through the emulator (cl6x,
`tools/render.sh --bits 32`) before and after differ in 10% of samples by at most **3.4e-7 of
full scale (-129 dB)**, with the same RMS and no time shift; the golden renders pass unchanged.

| | before | after |
| --- | --- | --- |
| the default beat and most scenarios, cl6x | 24.06% | **23.16%** (-0.90) |
| `scenario_ratchetspan` (the worst), cl6x | 27.45% | **26.34%** |
| `scenario_wave` / `scenario_ambient`, cl6x | 26.62% / 26.02% | **25.71% / 25.12%** |
| `scenario_ambient`, GCC-only | 56.08% | **55.06%** |

All 47 scenarios pass with cl6x; worst **26.34%** (`ratchetspan`).

### The hat's back half fused, and WAVE's frame lookup (2026-11-27, emulator)

A fresh `tools/profile_guest.py` on the default beat and `scenario_wave` after #203: the largest
shares left are Enaga's own (`enaga_envelope_render` 6.8%, the classic reverb's `reverb_chunk` up
to 6.7%, which STRATA may not change), then `strata_svf_inplace` (5.5-6.6%) and, with WAVE POLY
playing, `WaveLibrary::frame_at` (3.1%).

- **HAT** ran its band-pass, its VCA and its high-pass as three passes, two of them bound by a
  21-cycle filter recurrence. `strata_hat_back` (dsp/drumloops.ti.c) runs the three in one loop,
  where the two recurrences overlap: 21 cycles a sample instead of about 46 (`tools/ti_loops.py`).
  The envelope renders first, as it never heard the signal. Bit-exact:
  `drumloops_the_hat_back_half_is_bit_exact_against_its_three_passes` on the host, and the same
  comparison built by cl6x and run in the emulator core (40 rounds of seven lengths, 0 differing
  samples, the host's checksum).
- **WAVE**: `frame_at()` added `wave_mip_offset(mip)`, a constexpr recursion that a run-time
  argument compiled to a loop with calls, per slice per reader. It reads a table the compiler
  fills now (`kWaveMipOffsets`, dsp/wavetable.hpp): integers, so nothing can move.

| | before (#203) | after |
| --- | --- | --- |
| the default beat and most scenarios, cl6x | 25.12% | **24.49%** (-0.63) |
| `scenario_wave`, cl6x | 28.81% | **27.16%** (-1.65) |
| `scenario_ambient`, cl6x | 27.15% | **26.48%** |
| `scenario_ambient` / `scenario_m3`, GCC-only | 57.30% / 42.38% | 57.08% / 42.17% |

Again on Enaga v0.4.0 (main moved its pin meanwhile, #204), before and after on the same tree:
`m1` 24.27% -> **24.06%**, `wave` 27.94% -> **26.62%**, `ambient` 26.28% -> **26.02%**, `gen`
27.93% -> **27.27%**, `ratchetspan` 28.10% -> **27.45%**; GCC-only `ambient` 56.08% after. All 47
pass with cl6x on 0.4.0, worst **27.45%** (`ratchetspan`). The hat's share is smaller there than
on 0.3.0 (-0.2 against -0.6 points on the default beat); WAVE's lookup is the same.

On v0.3.0, all 47 scenarios passed with cl6x; the worst was **28.55%** (`scenario_gen`). One scenario rose:
`scenario_sounds` 25.63% -> 26.34%, which walks the SOUNDS list on keys. Nothing it runs got
dearer, so it is where its peak block now falls (the timing artefact of "The HALL in passes").

### The VA voice's fused back half, on at last (2026-11-27, emulator)

`STRATA_VA_FUSED` (dsp/tihints.h) runs the VA voice's filter, amplitude envelope and output tail
in one loop (`strata_va_back`, dsp/valoops.ti.c). It was turned off on 2026-11-22 because its cl6x
render "drifted" from the three passes ("The cl6x vectorisation pass" below): "the size of the
signal while each window's peak and the RMS stay identical". That is the timing artefact of
"The HALL in passes": the same audio a few blocks apart. Checked in the app instead, cl6x build
on the emulator, with a temporary copy of `VaVoice::run` running the three passes on copies of
the filter and envelope states beside the fused loop: **16,233 slices** (`scenario_m3`'s default
beat and `scenario_factory`), every output sample and every byte of both filters' and the
envelope's state equal. The host test `va_the_fused_back_half_is_bit_exact_against_filter_envelope_and_tail`
holds it there.

| | before | fused |
| --- | --- | --- |
| the default beat (`m1`, `factory`, most scenarios), cl6x | 26.60% | **25.12%** (-1.48) |
| `scenario_wave` (the worst), cl6x | 30.79% | **28.81%** (-1.98) |
| `scenario_ambient`, cl6x | 28.60% | **27.15%** |
| `scenario_ambient` / `scenario_m3`, GCC-only | 58.22% / 43.51% | **57.30% / 42.38%** |

All 47 scenarios pass with cl6x; every one that plays a VA voice drops 1.4 to 2.0 points (FM4 and
SOUNDS, with fewer VA voices, about 1). The worst case is now **29.20%** (`scenario_gen`).

### Ratchets over LEN (2026-11-26, emulator)

A roll's hits are notes like any other; the engine walks the running rolls once a tick
(`Engine::span_tick`, eight compares while none runs). `scenario_ratchetspan` sets the default
beat's kick to ROLL/32 over a bar, 32 kick hits a bar instead of 4: **29.77% cl6x, 50.25%
GCC-only**, against 26.57% / 47.14-47.55% for the beat as it is. The cost is the kick's own,
retriggered eight times as often; the cl6x worst case is unchanged (ambient).

### CLICK and COUNT-IN (S6, 2026-11-26, emulator)

The metronome (dsp/click.hpp, clickloops.ti.c) is a recursive sine under a decaying envelope,
about 30 ms a beat, added to the output; nothing runs between clicks but one flag test a block.
`scenario_click` turns CLICK on, counts one bar in with REC on and plays the default beat with
the click: **25.82% cl6x, 47.64% GCC-only** (the beat alone: 25.90% / 43.20% in `scenario_m3`,
47.14-47.55% GCC-only in the default-beat scenarios). All 43 scenarios pass with cl6x; worst
**32.29%** (`scenario_ambient`, as before it).

### Choke groups (S4, 2026-11-26, emulator)

A choke costs one 64-frame gain ramp on the cut track's block (`strata_choke_fade`,
dsp/chainloops.ti.c) and then frees its voices; nothing runs while no choke fades but one compare
a track a block. `scenario_choke` puts the default beat's two hats in one group, so they cut
each other all through the run: **26.57% cl6x** (the same peak as `scenario_m1` and the other
default-beat scenarios), **47.55% GCC-only** (the beat alone read 47.14-47.19% on 2026-11-25).
All 42 scenarios pass with cl6x; worst **32.26%** (`scenario_ambient`; 31.82-32.20% on `main`,
within the half point a peak moves between runs), `scenario_m3` 25.90% cl6x, 43.20% GCC-only.

### The audio taps for the live screens: visuals part 2 (2026-11-25, emulator)

What the live screens will draw from, published by the audio side every block: each track's
level (`Status::track_milli`, the block peak of the machine's output through the master's own
peak loop, `strata_master_peak`, falling like the master meter), each LFO's phase
(`Status::lfo_phase`), and every second frame of the finished output as int16 L/R into an SPSC
ring (`core/scope.hpp`, `strata_scope_decimate` in `core/scopeloops.ti.c`) that the main context
drains. A full ring drops and counts; the audio side never waits.

Against `main` at `390d0a3` in the same session:

| Scenario | cl6x before | cl6x after | GCC-only before | GCC-only after |
| --- | --- | --- | --- | --- |
| `scenario_m0` (skeleton) | 4.04% | 4.42% | 4.53% | 4.87% |
| `scenario_m1` (default beat) | 25.12% | 25.40% | 46.55% | 46.90% |
| `scenario_ambient` (the worst case) | 30.93% | **31.16%** | 56.20% | 56.48% |

So **+0.23 to +0.38 points**, a fixed cost whatever plays (eight peak passes over 64 frames, 32
frames decimated, a few stores), as the mockup estimated (0.3-0.5). All 36 scenarios pass with
cl6x. GCC-only `ambient` is 56.48%, still inside 60% but the closest figure to it; cl6x ships.

### LFO TRIG, TUN glide and the cutoff floor (S2, S3, D9; 2026-11-25)

Emulator, all 33 scenarios pass with cl6x (worst **31.05%** before the merge, `scenario_ambient`). Against `main`
at `ede071c` in the same session, every LFO off:

| Scenario | main cl6x | this cl6x | main GCC-only | this GCC-only |
| --- | --- | --- | --- | --- |
| `scenario_m3` (default beat) | 24.19% | **24.69%** | 41.05% | **41.13%** |
| `scenario_ambient` | 30.55% | **31.05%** | | 55.80% |
| `scenario_lfo` | 24.84% | **25.34%** | | 45.99% |

The cl6x peak moved +0.5 points (about 2,500 cycles) on every scenario, GCC-only +0.1. None of
the new code runs per sample: an LFO that is off costs a flag and two compares a block, the morph
floor eight inline compares when the performance layer moves, and the voice one float add a
control step. Taking out either the morph floor or the note flag alone brought m3 back to 24.2%,
which points at where the peak block falls rather than at one cost. Confirmed on the merge with
`main` at `3c9dd34` (step stutter): all 33 pass, `scenario_m3` **24.28%**, worst **30.64%**
(`scenario_ambient`), so the +0.5 was placement, not cost.
**E17, eight LFOs on TUN** (the E7 edit to `factory_kit` with DST = TUN, odd tracks RETRIG and
even ONE-SHOT, `scenario_lfo`): cl6x 25.34% -> **26.39%** (+1.05), GCC-only 45.99% -> **48.39%**
(+2.4), the same as E7's eight on DRV. On the synth tracks a TUN LFO is cheaper than before (no
re-prepare a block, one increment recompute per voice a block); on the drums it is the byte as
before.

### REL ALL, LEN ALL and FEEL (P4, P8; 2026-11-25)

Emulator, cl6x, all 35 scenarios pass (`scenario_feel` new), on the merge with `main` at
`0ea6add` (bounce to track). Worst case **30.75%** (`scenario_ambient`; 30.55% recorded for main, so
+0.2 points, the run to run noise noted below; main was not re-run in this session).
`scenario_m3` 24.39%. No DSP loop moved. REL ALL is a byte add per release parameter, at control rate and only
when the performance layer is rebuilt or a step with a locked release fires; LEN ALL one Q16
multiply per sequenced trig. FEEL adds, per candidate step a tick and only while it is on, one
offset: two `mix32` rounds and a lerp (DRIFT) or a multiply by 1/3 (WAVE); OFF skips it, and the
scan window widens by the depth. `scenario_feel` (WAVE 2 on the default beat) peaks at 25.12%
against 25.02% for its neighbours: about 0.1 point. GCC-only not re-run (no hot loop moved).
Image about +8.4 KB payload, under 100 bytes of bss.

### Play modes per track (P1; 2026-11-25)

Emulator, cl6x, all 30 scenarios pass (`scenario_playmode` new). Against `main` at `4f67ad6` in
the same session: `scenario_ambient` 30.36% -> **30.56%**, `scenario_m3` 24.00% -> **24.20%**
(+0.2 points, the run to run noise noted below). The first version cost the all-FWD default beat
0.7 points (31.03%, 24.73%): every candidate step called `play_step` and every tick hashed eight
seeds. FWD now skips both. `scenario_playmode` (track 1 walked to RND4 while the beat plays)
peaks at 24.85%, the same as its neighbours, so an RND track costs no measurable load: per tick
it is two `mix32` rounds per candidate step, a handful a track. GCC-only not re-run (no hot loop
moved).

### One filter on the synths, FDE, velocity to cutoff (D8, D15; 2026-11-25)

Emulator, cl6x, all 28 scenarios pass. Against `main` at `1efc0e3` in the same session:
`scenario_m3` 23.82% -> **24.00%**, `scenario_m1` 24.55% -> **24.69%** (+0.2 points, within run
to run noise for this PC). Worst case **30.36%** (`scenario_ambient`, 30.16% at the pin bump).
The voice's hot loop is unchanged: FDE is one control-rate envelope time, velocity one add per
control slice and one more float compare in VA POLY's filter cache, so **VA POLY's per-voice cost
(2.16 points cl6x, 3.82 GCC-only) stands**; it was not re-measured by chord swap. TON costs
nothing at 64 (the default and every migrated OFF filter) and an LP12/HP12 pass when turned,
the same as the insert filter it replaces, minus the drive. GCC-only figures not re-run for this
change (the hot loops did not move).

### First boot on the unit (2026-11-22)

| Configuration | LOAD on screen | Where | Date |
| --- | --- | --- | --- |
| Default beat, Enaga 0.2.0 firmware | **about 0–26%** | **unit** | 2026-11-22 |
| Default beat, MAX build (#17), cl6x | top line never reached 30% | **unit** | 2026-11-22 |
| **Stress: long free play, "big effects, a lot of stuff"** | **MAX 84.3%** | **unit** | 2026-11-22 |

Read by eye, not logged. The first two rows are the top-line LOAD. The stress row is the held MAX
on the bottom line (#17) after a long session of free play on the controls-remap build (main
e1ff619, cl6x, VA fusion off). What was on at the peak is not known, so it cannot be split by
feature. It is well past the 60% target and past "Everything at once"'s ~63% unit estimate below,
but under 100%: a block at 100% would overrun. Roland heard no clicks or noise at any point in
that session. The clean A01 and A04 MAX figures (60 s each, MAX restarted by STOP then PLAY) and
the six-voice STRATA6 figure are still to be recorded here.

### All seven scenarios with cl6x, and VA POLY per voice (2026-11-22)

The column every section below was missing. Run on the development machine (WSL, cl6x
8.5.0.LTS), `main` at `bf8e5a4`, emulator `smpltrek-re` at `4b0d711`, then again on the Enaga
v0.2.0 pin with the emulator at `11ac9a0`: **every figure below came out identical on both, to
the cycle, and the cl6x `APP.ENA` is byte-identical** (476,008 bytes, SHA-256 `353f8956…`). Host
suite 539,926 checks, 0 failures. `tools/build.sh` sends `chainloops`, `drumloops`, `grainloops`,
`masterloops`, `repeatloops` and `valoops` (`*.ti.c`) and the DSP library through cl6x.

| Scenario | cl6x | GCC only | ratio |
| --- | --- | --- | --- |
| `scenario_m0.sh` — init, nothing playing | **2.54%** | 2.87% | 1.13x |
| `scenario_m1.sh` — the beat | **23.49%** | 39.60% | 1.69x |
| `scenario_m3.sh` — the default beat | **19.17%** | 31.92% | 1.67x |
| `scenario_m4.sh` — + stop, queue, save | **16.94%** | 27.16% | 1.60x |
| `scenario_m5.sh` — + PERFORM, scenes, macros | **19.37%** | 34.54% | 1.78x |
| `scenario_m6.sh` — + KEYS, three keys recorded | **21.28%** | 36.61% | 1.72x |
| `scenario_m7.sh` — + every MIXER page and SETUP | **23.49%** | 39.60% | 1.69x |

0 overruns in every run. **Worst case 23.49% with cl6x, against the 60% target.**

**VA POLY per voice**, by the method of the sections below (swap the stab's chord type in
`build_default_beat` (now `groove` in core/factory.cpp), re-run `scenario_m3.sh`; the bass adds one more `VaVoice`):

| Chord on the stab | VaVoices | cl6x | GCC only |
| --- | --- | --- | --- |
| none (a single note) | 2 | 12.81% | 20.63% |
| `5TH` | 3 | 14.87% | 24.30% |
| `MIN7` — the default kit | 5 | **19.17%** | 31.92% |
| `MIN11` — all six voices | 7 | **23.48%** | 39.55% |

**2.16 points per voice with cl6x** (MIN7 → MIN11; 2.06 from none → 5TH), against **3.82**
GCC-only, so cl6x is worth **1.77x on the voice** — less than the 2.2x Enaga measured on its own
synth, more than enough. Six VA POLY voices are therefore ~13.0% of the block on the C674x
model, which is still ~5.7x the 11,208 cycles `docs/SPEC.md` budgets for the whole machine:
explanation 1 of "VA POLY costs 4.25 points per voice" below is now ruled out as the whole
story (cl6x is not worth an order of magnitude here), and explanation 2 — SPEC budgeted a cheaper
voice than the one that was built — is what is left. The whole machine still fits: the worst
scenario is under 24%, so **M6's budget exit stands on the emulator**, and only the unit, with
its caches, can confirm it.

### Send tails held to -60 dB (2026-11-22, not measured)

`Mixer::resolve_sends` used to stop the delay after at most 8 s and the reverb after 12 s unfed.
They now run until the tail is 60 dB down (up to 272 s for feedback 0.95 on a 2 s delay), because
the cut was audible and the frozen buffer replayed later. **The worst case is unchanged**: every
figure above already has both sends running. What changes is how long the sends' fixed cost lasts
after the last hit with high feedback, which matters for battery and for any headroom a quiet
passage was relying on. Not re-measured: this cloud session has no emulator and no cl6x. Run the
load scenario with feedback at 0.95 to confirm.

**Measured 2026-11-22 (WSL, cl6x).** The default kit has every SNA closed, so the stock scenarios
never feed the delay and read the same at any feedback. With SNA opened to full on every track
(a test patch in `build_default_beat`, not committed): `scenario_m3.sh` 19.83% at feedback 0.40
and 19.83% at 0.95; a 32 s `tools/render.sh` peaks at 120,852 cycles (24.4%) at 0.40 and 121,186
(24.4%) at 0.95, 0 overruns in 24,282 blocks, RMS -14.8 and -7.2 dBFS. The longer tail costs
nothing at the peak, as argued above.

### KEYS note release (2026-11-22, not measured)

`Machine::release(note)` was added to VA, VA POLY and SAMPLE for KEYS mode's key-up. It runs once
per key release, in the command handler, and touches no render loop: the only per-voice addition
is a flag test when a voice STARTS. No figure above changes. Not re-measured, because this cloud
session has no emulator and no cl6x; the next load scenario run on Roland's PC covers it.

### The arpeggiator (2026-11-22, not measured)

The arp (core/arp.hpp, the scheduling in app/engine.cpp) adds no per-sample work: a hit is an
ordinary `trigger`, as a step's is. What it adds is control rate: one `ArpSettings::make` (four
multiplies and shifts) per step fired, and per clock tick a check of two runs on each of eight
tracks, plus a re-read of the four bytes for a held KEYS run. With every arp off that is sixteen
flag tests a tick, about 0.5 ticks a block at 120 BPM. Off is bit-exact: zeroed bytes are OFF and
every golden render is unchanged.

A running arp costs what its notes cost. A 1/32 arp on a one-step bass note is two triggers where
there was one, so the voice load is the machine's, at the higher note rate: on VA POLY each hit
takes a voice from the shared budget of 12 (`Engine::kPolyVoiceBudget`), which is the ceiling
whatever the arp does. Not re-measured, because this cloud session has no emulator and no cl6x;
`tests/scenario_lfo.sh` now also walks to the ARP page, and U7/U8-style figures for a running
arp come from 13h on the unit.

### Tape stop and delay freeze (2026-11-22, host only)

Both are held moves and **cost nothing until pressed**: the tape stop records only while it runs
(the read never needs a frame from before the press), and the freeze records forward from the
press rather than keeping a history. Neither touches the default path, so every render that
never presses them is unchanged to the bit (the goldens pass untouched). Loops in
`dsp/stoploops.ti.c`, so both go through cl6x.

| Measure (x86 2.3 GHz, GCC -O2, per 64-frame block) | Host time |
| --- | --- |
| Tape stop, running (write, interpolated read, level, crossfade; stereo) | ~220 ns |
| Delay freeze, looping (stereo read and crossfade) | ~115 ns |
| Delay freeze, recording (stereo copy) | ~27 ns |
| The master peak detector, for scale | ~57 ns |

Against A01's ~23.9 us host block that is about 0.9% for the tape stop and 0.5% for the freeze
(plus a clear and two mixes for routing the delay through its wet planes while frozen), so an
**estimate of about 0.2 points cl6x / 0.3 GCC-only for the tape stop and 0.1 / 0.2 for the
freeze**, and only while held. The freeze also keeps the delay running while held, which the
worst case already counts (both sends running). No emulator scenario: both are held key
combinations, and the emulator's `--key` only taps. Unit check: **U8** (UNIT_CHECKLIST 13g).

Memory: the freeze's loop is 1.46 MiB (4 s of stereo float: two 2 s delay times) and the tape
stop's ring 0.46 MiB (1.25 s), both taken in init. `tests/test_memory.cpp` itemises them: init
is about 104.1 MiB of the 120 MiB heap with the stream rings from main, 15.9 MiB spare.

### The performance mixer and the looper (2026-11-23, host only)

Push VALUE + STEP picks one of fifteen effects and VALUE turns its amount; STEP 16 is a master
looper (`core/perffx.hpp`, `dsp/masterfx.hpp`, `dsp/looper.hpp`). **One effect plays at a time**,
which is what bounds the cost: the worst case is the dearest single slot plus the looper, not
the sum of sixteen. At amount 0 nothing runs and the mixer gets the project's own settings, so
every render that never turns VALUE is unchanged to the bit (the goldens pass untouched). New
loops in `dsp/masterfxloops.ti.c` and `dsp/looperloops.ti.c`, so both go through cl6x.

Slots 1-9 are overrides on stages that already exist and are already costed above: the DJ
filter (LP/HP SWEEP, HP RISER, BUILD), the sends (every track's send raised; the worst case
already runs both sends on all eight tracks), the delay freeze, beat repeat, the tape stop and
the kill EQ (BASS KILL starts it: about 1.3 points cl6x / 2.2 GCC-only, the estimate in "The
master kill EQ"). Slots 10-14 and the looper are new code:

| Measure (x86 2.1 GHz, GCC -O2, per 64-frame block) | Host time | Estimate cl6x / GCC-only |
| --- | --- | --- |
| Idle (no effect up): one check | ~5 ns | 0 |
| PUMP (gain from the beat phase, stereo) | ~170 ns | 0.14 / 0.23 points |
| GATE (same loop) | ~170 ns | 0.14 / 0.23 |
| CRUSH (sample-and-hold, quantize) | ~90 ns | 0.07 / 0.12 |
| NOISE RISER (xorshift, one-pole HP, add) | ~210 ns | 0.17 / 0.28 |
| FLANGER (removed 2026-11-25 with slot 13, now the morph) | ~340 ns | was 0.27 / 0.45 |
| Looper recording (float to int16, stereo) | ~135 ns | 0.11 / 0.18 |
| Looper playing (int16 read, crossfade, stereo) | ~850 ns | 0.7 / 1.1 |

Scaled as the kill EQ's and the tape stop's were, against A01's ~23.9 us host block (19.17% cl6x,
31.92% GCC-only on the emulator). The looper's play figure is high for what it does because the
benchmark's 400 KiB loop streams through the host's caches; on the unit it is a sequential DDR
read of 256 bytes a block, which is the cheap case for this DDR (sequential, as a frozen track's). **Worst case with
the mixer: BASS KILL (~1.3) or BUILD (DJ filter + noise, ~0.6) plus a playing loop (~0.7), about
2 points cl6x / 3.4 GCC-only**, so about 25.5% against the 60% target from the 23.49% cl6x worst
case. The CPU guard needs no change: it sheds POLY voices and grains, and this cost is bounded.

Memory: none new on the heap. The looper records into RESAMPLE's 5.76 MiB capture buffer (the
engine keeps the two apart). The flanger's 8 KiB ring went with the flanger (2026-11-25).

2026-11-25 (backlog D2, slot 7): slot 7 is MUTE BUS, a control-rate scale of the eight faders
that costs nothing per sample (the chains already ramp their gains), and slot 13 the scene
morph, which the morph already paid for. STUTTER's beat repeat stays the REPEAT pad's. So the
mixer only got cheaper, and the worst case above stands.

No emulator scenario: every gesture is push VALUE held with another key, and the emulator's
`--key` only taps (as for the tape stop). To measure on the unit: **U11** in
`docs/archive/UNIT_CHECKLIST_2026-11-22.md` 13o (MAX with BUILD and a playing loop on A01, both compilers if the
GCC card is built).

### Sampling from the input (2026-11-22): unmeasured, expected negligible

`Engine::process` now runs `strata_master_peak` over the input block every block (128 floats,
for the RESAMPLE meter), and a take from the input converts `in` instead of `out` -- the same
conversion a master take already does. No voice, filter or effect is added. Not yet measured:
add `scenario_m3.sh` both ways after this change to the next emulator session (the emulator
cannot select an input route, so the conversion path is only reachable on the unit: section 8c
of the walkthrough asks for MAX while recording from the input).

### Streaming (2026-11-22): unmeasured, estimated under 1 point per streamed track

Costs nothing on a project that streams nothing: `top_up_streams` and `watch_streams` test one
flag per track. A streamed track adds, per block, (a) `pcm_to_s16` over the frames that arrived
(64 at the root pitch, up to 512 while refilling after a restart) and a copy of the carry, and
(b) the stream voice in `dsp/sample.cpp`, which fetches its four taps through a per-sample
branch (head, fifo or silence) instead of `generate()`'s branch-free interior. It is one voice,
against the four a whole-loaded SAMPLE track may run, and it is plain C++ rather than a
`*.ti.c` loop: an estimate of 30-40 cycles a sample puts it at **0.4-0.5 points a streamed track**
with the conversion, GCC or cl6x alike. No scenario streams yet (the emulator has no file large
enough on its card); measure with section 15d of the walkthrough: LOAD with three streamed
tracks against none. If it is worse than 1 point a track, the fetch is the lever: a fast path
for a run of samples wholly inside the head or wholly inside the fifo.

### SLC AUTO (2026-11-22): no audio cost, one pass at load

The hits are found in the main context, as each slice of a load is written into the pool
(`core/onsets.hpp`): one abs and one add per sample, and a few compares per 256-frame hop. That
is less than the int16 conversion beside it, so a load should not be measurably slower. In the
audio context nothing per sample changes: the cuts are worked out in `Sampler::recompute_window`
at control rate (at most 15 compares), and a trigger reads two of them instead of multiplying.
With AUTO off (the default) the Sampler renders bit for bit as before.

### Everything at once (2026-11-22, an estimate, not a measurement)

Every afternoon feature was priced alone. Added together, on the worst case above (`scenario_m1`
/ `m7`: the default beat with drive, LP24, lo-fi and both sends on all eight tracks, 23.49% cl6x
and 39.60% GCC-only, emulator), with each one at its own section's figure:

| On top of the worst case | cl6x (points) | GCC only (points) | Source |
| --- | --- | --- | --- |
| The worst case itself | 23.5 | 39.6 | the table above |
| VA POLY at the shared cap: 12 voices, against the default beat's 4 | +17.3 | +30.6 | 8 x 2.16 / 3.82 |
| The master kill EQ running | +1.3 | +2.2 | "The master kill EQ" |
| Eight LFOs, on the dearest destination (DRV) | +2.5 | +1.4 | "Per-track LFO" |
| Tape stop and delay freeze, both held | +0.3 | +0.5 | "Tape stop and delay freeze" |
| Four streamed tracks | +2.0 | +2.0 | "Streaming" |
| MIDI out on all eight tracks, arp and note repeat | ~0.1 | ~0.1 | control rate; their voices are the cap's |
| **Total, emulator** | **~47** | **~76** | |
| **If the unit is 1.35x the emulator** (BUDGET finding 2) | **~63** | | |

So on the emulator with cl6x everything at once fits under 60% with ~13 points to spare, and the
GCC-only figure is over it, as it has been since M2 (meaningless either way: CLAUDE.md). **On the
unit it may not fit**: if first boot's ~1.35x holds, the all-on figure is about 63%. The lever, in
CLAUDE.md's order, is effects and insert stages first, then `kPolyVoiceBudget` (each voice off
the cap is 2.16 points, or ~2.9 at 1.35x). The arp and note repeat add no cost of their own past
the cap: every POLY hit they make is counted against the 12.

Two things the cap does not bound, and the table does not count:

- **GRAIN at full density is outside the voice budget**: +9.2 points a track GCC-only ("GRAIN
  measured"), roughly +5.4 with cl6x at the usual 1.7x. Two dense GRAIN tracks in place of two
  drum tracks would take the unit figure past 70%.
- **VA MONO is outside it too**, but it is one voice a track, about 2.2 points each at most.

To measure: U-row "everything on" on the unit with the MAX readout -- four POLY tracks holding
MIN11 chords with the arp at 1/32, the kill EQ with a band killed, eight LFOs on DRV, tape stop
held, freeze held, two streamed stems -- and E3 on the PC first.

### The CPU guard (2026-11-23, host only)

The 84.3% MAX above has no ceiling behind it: more chords or a denser cloud would take a block
past 100%. `core/cpuguard.hpp` is the ceiling. Each audio block reads `enaga::audio_load()` (the
previous block's cost) and keeps an ~85 ms average (~11 ms until 2026-11-27, see "GENERATE on
every track"); at 70% average, or one block at 90%, it rises a level (at most one per 100 ms, or
per 11 ms on a 90% block), and after a second's worth of blocks under 55% it falls one. A level takes two voices off the shared POLY budget (12, 10, 8, 6, 4; ~2.2
points each with cl6x) and shrinks every GRAIN pool (8, 6, 4, 3, 2 grains; a full cloud is +9.2
points GCC-only). Level 4 therefore frees about 17 points of POLY and most of each dense GRAIN
track. Shed POLY voices take the existing 64-frame choke, quietest first, one a block; GRAIN skips
spawns instead of stealing, so nothing is cut mid-window.

**It is a safety net, not the budget.** CLAUDE.md's order (effects and insert stages before
voices) still governs what the worst case is designed to; the guard only acts when play goes past
it, and it sheds voices rather than effects because dropping a reverb or a delay mid-tail is
heard at once, while the quietest POLY voice fading over 1.3 ms mostly is not.

**Cost:** a one-pole average and three compares a block, plus a scan of eight tracks' POLY
voices only while the budget is lowered. Under 0.1 points; not measured. At level 0 the engine
renders bit-for-bit as before (the golden renders and the bit-exact tests pass untouched).

**Owed:** the thresholds (700 / 550 / 900 per mille) are provisional. Set them from the unit
(UNIT_CHECKLIST, "The CPU guard"): A01 must never raise it, and the 84% session must stay
under 100% with it. The scenarios never reach the guard's thresholds; nothing on the emulator
exercises it.

### SAMPLE's SUS and REL (2026-11-26, host only)

Nothing in `dsp/sampleloops.ti.c` changed. SUS and REL only change the shape `Envelope::render`
already runs; per voice there is one more compare and, with SUS up, a LEN countdown per slice.
What does change is how long a voice can live: with SUS up a looped sample holds for its LEN
instead of ending at its decay, but SAMPLE's four voices already allowed a held loop (DEC at the
top), so the worst case is the one SAMPLE always had. On the emulator (2026-11-28, `db96b69`)
`scenario_asr` reads the beat's figures exactly, 23.62% cl6x and 45.36% GCC-only.

### EDIT's waveforms and envelopes (2026-11-25, emulator, cl6x)

The audio side's share is `Engine::publish_waves`: every fourth block, for each SAMPLE and GRAIN
track, a memoized prepare (nothing recomputed unless a byte moved), a WaveView of a few float
multiplies (window, up to 16 slice starts, 4 voices or 8 grains) and about 20 byte stores, plus
one virtual call per track for the envelope dot. All 31 scenarios pass with cl6x on the branch,
worst 30.33% (ambient, as on main); the new `scenario_pictures` walks every picture page at
25.49%. The overview is made in the main context while a file loads, one add and two compares a
frame beside the conversion, and `draw()` touches at most 124 columns.

Memory, cl6x image against main at `595ae0d`: payload 1,068,928 -> 1,104,992 bytes (+36,064,
the drawing code), bss 1,562,472 -> 1,565,120 (+2,648: eight 250-byte overviews and the
placeholder's in Storage, `Status::wave` and the envelope bytes). No heap.

### LOCK and FX GLIDE (2026-11-25, emulator)

LOCK adds no DSP. While the playing pattern has a lock, the engine captures the live set and
compares it with the lock once every 16 blocks (`Engine::kLockCheckBlocks`), about 9 KiB of
memcpy and memcmp; a jump or swap is two such copies on the block it lands. FX GLIDE runs in the
main context and posts one `perf_fx` per amount step. All 31 scenarios pass with cl6x on the
branch, loads unchanged against main: default beat 24.68%, worst 30.34% (`scenario_ambient`).
GCC-only not run for this change: nothing it adds is in a hot loop. Memory: the locks are 1.06
MiB from the heap (128 locks, the swap-back and the compare's scratch), init 97.04 MiB of 120.

### DRIVE's DC blocker (2026-11-27, emulator)

The insert drive's asymmetric clip now has a first-order DC blocker (8 Hz) and a clamp behind it
in the same loop (`strata_chain_drive`): about 4 more flops a sample, on a track with DRV up only.

| Build | cl6x | GCC only |
| --- | --- | --- |
| `scenario_factory.sh` before (with #189's FM4 cap, which costs nothing here) | 26.27% | 47.62% |
| `scenario_factory.sh` with the blocker | 26.32% | 47.93% |
| `scenario_m3.sh` with the blocker | 25.60% | 43.19% |

Within the half point a peak moves between runs.

### VariSpeed (2026-11-28, emulator)

FUNC + turn VALUE (`core/varispeed.hpp`) adds **nothing at rest and nothing per sample**: the
engine hands each machine the amount once when it changes (`Machine::set_pitch_mod`), and the
machines fold it into a multiply they already do at control rate (the drums' f0, SAMPLE's and
GRAIN's read step, FM4's and the VAs' note). What it can cost is what it plays: at +12.0 the clock
runs twice as fast, so twice the triggers a second, and SAMPLE and GRAIN read twice the frames
(PIT +24 already allowed four times). A streamed sample read faster drains its fifo faster, as a
high PIT does. `scenario_varispeed` holds the default beat an octave up (260 BPM); measured on
Roland's PC, both compilers, no overruns:

| Build | cl6x | GCC only |
| --- | --- | --- |
| `scenario_varispeed.sh`, default beat at +12.0 | 31.76% | 56.39% |

### Later milestones

| Milestone | Target | Measured (cl6x) | Measured (GCC) | Date |
| --- | --- | --- | --- | --- |
| M1, 4-track beat at 130 BPM | under 15% | | 33.07% emulator, all 8 tracks, a 4-note chord on one | 2026-11-21 |
| M2, 8 tracks worst case | under 40% | | | |
| M6, everything worst case | under 60% | | | |

The M1 row is above its 15% target in the emulator, which does not settle it: there is no cache
model here and the unit's figures in the table above this one were measured with caches on. It is
the first thing a unit session should re-measure.
