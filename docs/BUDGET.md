# STRATA CPU and memory budget

Measured figures only. Estimates belong in `docs/SPEC.md`; this file records what was actually
observed, and every entry says where it was measured. **Only the unit's numbers count** — the
emulator models no caches or bus latency, so its figures compare versions and nothing else.

One 64-frame block at 372 MHz is **496,000 cycles**. Every share below is a share of that.

## Toolchain status

| | |
| --- | --- |
| tic6x-elf GCC | 13.3.0, built from source by `tools/build_toolchain.sh` into `~/strata-toolchain/tic6x` |
| TI cl6x | **8.5.0.LTS, installed** at `~/ti/ti-cgt-c6000_8.5.0.LTS`; Enaga's `paths.py` finds it automatically |
| Current build | **cl6x** — `tools/build.sh` reports `built with cl6x: the DSP library, chainloops.ti.c, drumloops.ti.c, grainloops.ti.c, masterloops.ti.c, repeatloops.ti.c, valoops.ti.c` |

### cl6x is load-bearing, and it is now measured on our own code

Enaga measured about **2.2×** on its synth example (30% of budget with cl6x, 65% without).
STRATA's own figures now say the same thing, and the decisive pair is the eight-track worst case:

| | cl6x | GCC only |
| --- | --- | --- |
| 8 tracks, cheap settings | **17.00%** | 28.38% |
| 8 tracks, **worst case** (drive, LP24, lo-fi, both sends, all eight tracks) | **23.61%** | **44.26%** |

**M2's exit bar is 40%. With cl6x there is comfortable room; GCC-only fails it.** That settles the
question the first version of this section left open: a GCC-only STRATA does not hit its targets.

### Redistribution: settled (2026-11-22)

This heading used to say whether TI's terms permit distributing what cl6x builds was still open.
It was examined and the premise was wrong: no TI code, headers or run-time library reach
`APP.ENA`. The reasoning and the one TI file still worth reading are in
**"The cl6x licence question, examined"** further down. What stands is availability: cl6x runs
only on the user's machine, so cloud figures are GCC-only. Keep recording load figures both ways
whenever cl6x is available.

## Reference figures from Enaga (measured on a unit, caches on)

Not STRATA's code; these are the per-unit costs STRATA's budget is built from.

| Workload | Cycles/voice | Share of block | Unit cap |
| --- | --- | --- | --- |
| SYNTH (full VA: 2 osc, sub, noise, filter, 3 ADSR, 2 LFO, 8-slot matrix) | 1,868 | 0.377% | 228 voices (85.9%) |
| SAMPLE (reads DDR) | 2,592 | 0.523% | 163 voices (85.3%) |
| GRAIN (reads DDR) | 2,690 | 0.542% | 160 voices (87.0%) |
| Enaga itself | ~13,000/block | ~3% | — |
| Reverb + delay together | — | **16%** | measured on the emulator, not the unit |

`tests/test_platform.cpp` asserts the arithmetic derived from these, so a submodule bump that
changes a platform constant fails the host tests rather than drifting silently.

## STRATA measurements

### Two-lane SVFs (2026-12-11, emulator, GCC-only, Enaga v0.6.0; cl6x from CI to follow)

A cl6x profile of `stack` (2026-11-30) has `strata_svf_inplace` at 5.6% of samples and
`va_back_lp12`/`lp24` at 7.1%. Every SVF loop there is bound by its own state recurrence (ii 20-21:
each sample waits on the last one's state) with most of the C674x's eight units idle, so two
independent filters in one loop should cost about what one does. `strata_svf_pair_inplace`
(dsp/filterloops.ti.c) runs two in one loop, each lane its own state and coefficients; the
stereo insert chain (`InsertChain::process_pair`: 12 dB through it, 24 dB through the existing
`strata_svf_cascade_stereo_inplace`) and the drum bus's rumble high-pass take it. Each lane is the
single call's arithmetic in the same order: bit-exact (test_filterloops), and the goldens do not
move. `strata_va_back_pair` (dsp/vapairloops.ti.c) is the same for two VA voices' fused back
halves, bit-exact against two `strata_va_back` calls (test_vapair). Nothing calls it yet: VA POLY's
slots each walk the block alone through one shared slice buffer, and pairing them means splitting
`VaVoice::run` into a front (oscillators into a slice) and this back half, two slots in step.

| Scenario, GCC-only | main (`057ceac`) | two lanes |
| --- | --- | --- |
| stack, peak / mean / p99 | 84.28 / 70.07 / 75.98% | **84.21 / 70.00 / 75.92%** |
| drumbus | 58.40% | **58.33%** |
| grainwide | 64.67% | 64.67% |
| samplewide | 65.60% | 65.60% |

The drum bus's high-pass runs every block, so it is the 0.07 points everywhere; the chain's pair
runs only on a wide track with the filter on, which none of these scenarios has. The 5.6% of
`strata_svf_inplace` is mostly the mono chains (one track at a time through `Mixer::add_track`)
and the drum voices (one filter each): those have no second lane without restructuring. The cl6x
figures are owed from CI's Scenarios run on this branch.

### The hot list over L2's sets (2026-12-11, unit model, GCC-only, Enaga v0.6.0)

L2 is four ways of 64 KiB: each 128-byte line can sit in one of 512 sets, chosen by its address
modulo 64 KiB. The hot list (184 KB), the step list (138 KB) and Enaga's own audio code together
span more than four ways, so every set holds several lines of code a block runs; where more than
about three a block land on one set (with the data and the main loop's code there too) they push
each other out every block. Under the unit model CENDRE's 32 busiest sets of 512 took 59% of the
audio blocks' L2 code misses. A set's misses grow about as exp(1.1 x its heat), the heat being the
share of blocks that touch each of its lines, summed (0.02 misses a block at a heat of 1, 0.1 at 2,
0.4 at 3, 1.2 at 4, from CENDRE's and the demo's sets).

`tools/hot_text.py --balance` reorders the hot list so each set carries about the same heat: it
reads unit-model runs of the build (`--save` now keeps every address's counts and the link map's
sections), holds what is linked elsewhere where it is, and moves the list's sections by simulated
annealing on the price of a block. Balancing L2 alone took CENDRE's L2 code misses from 98-144 a
block to 61-80 but its L1P misses up by 1,240 a block: VA POLY's per-voice loops landed on shared
L1P lines, and the demo's A05 stretches rose 1.2 points. So the price also simulates L1P (32 KiB,
direct-mapped) on traced blocks of the same build (`--trace`: `tools/hot_text.py --pcs`, BENCH;
`tools/unit_demo.py --pcs`, a block a stretch of a song or the demo). Each name is written with its
place (`NAME @0x1a40`), which `tools/enaga_cached.py` links as `. = MAX(., strata_hot_begin + ...)`:
GCC's own sizes reproduce the plan exactly, and a build whose code comes out smaller (cl6x's loops)
keeps every place, with gaps that nothing fetches. Code bigger in cl6x than in GCC pushes the
sections after it on: CI's cl6x unit model is the check. Nothing else moves and the image grows
by nothing on GCC.

The list checked in was balanced on the factory demo and CENDRE with BENCH's trace (2 runs);
BENCH, DRIFT, DUB and ELECTRO were not in it. Unit model, GCC-only, before and after:

| run | mean (of the stretches' means) | worst peak | L2 code misses a block | L1P misses a block |
| --- | ---: | ---: | ---: | ---: |
| factory demo, 13 stretches | 30.4 -> **28.6** (-1.1 to -2.4) | 80.9 -> **78.3** | | |
| CENDRE, ten bars | 47.3 -> **44.2** (-2.1 to -3.8) | 91.2 -> **88.1** (bar 9) | 98-144 -> 55-73 | 2219-2510 -> 2245-2637 |
| DRIFT, six bars | 41.0 -> **40.2** (-0.6 to -1.1) | 67.4 -> **65.9** | | |
| DUB, six bars | 26.7 -> **24.6** (-1.8 to -2.2) | 54.6 -> **52.5** | | |
| ELECTRO, six bars | 21.5 -> **20.3** (-1.1 to -1.3) | 44.1 -> **42.2** | | |

BENCH, one bar a case (CI's length), peak / p99 / mean, and the L2 code and L1P misses a block:

| case | before | after | L2 code | L1P |
| --- | --- | --- | ---: | ---: |
| A01 | 67.8 / 49.5 / 31.1 | **65.4 / 46.8 / 28.3** | 101 -> 52 | 2338 -> 2242 |
| A04 | 70.1 / 49.8 / 32.8 | **66.6 / 47.9 / 30.0** | 107 -> 60 | 2441 -> 2318 |
| A05 | 59.5 / 45.9 / 33.2 | **56.5 / 43.5 / 31.3** | 75 -> 42 | 2319 -> 2051 |
| AMB | 83.8 / 62.6 / 42.2 | **79.7 / 58.1 / 38.2** | 159 -> 90 | 2524 -> 2424 |
| GEN | 90.0 / 68.3 / 46.3 | **85.4 / 63.1 / 41.8** | 184 -> 106 | 2689 -> 2597 |

Every stretch's mean fell; two peaks in 40 rose, by 0.2 and 0.5 (DUB bar 3, DRIFT bar 6), and
the PLAY press's block stays where it was (CENDRE 128.4 -> 127.6: the whole song's code cold).
The main loop's own L2 code misses fall too (60-68 a pass to 48-51 on CENDRE). The model's L2
figures are good to 10-15% a layout, the size of the differences between good orders: balances on
five runs (adding BENCH, DRIFT and TECHNO) and on three traces came out 0.5-1.5 points of mean
behind this one on the demo, CENDRE and BENCH, and level on DUB and DRIFT (both priced the runs'
mean heat; `--balance` now prices each run's own sets and takes the mean, not yet measured as a
list). Regenerate after a
change that moves much code on or off the audio path: trace the build (`tools/hot_text.py --pcs`),
save runs of it (`tools/unit_predict.sh --save`, `--demo --save`, `--demo --plan song ... --save`,
and `--pcs` for traces), then `--balance`. The step list could be balanced the same way; it is read whole before
each bar, so its order matters less.

### The VA voice's control step in cl6x (2026-12-11, emulator, GCC-only, Enaga v0.6.0)

A cl6x profile of `stack` gave `VaVoice::run`'s own samples 6.5% of the guest. The function has no
per-sample loop: the oscillators and the noise are Enaga's block functions and the filter,
envelope and tail are `strata_va_back`, all built by cl6x. Its own time is the control step, run
once a slice (four a block, six voices on VA POLY): the glide, the filter envelope's step, the
oscillators' increments and DRF's wander, the cutoff through the shared `VaFilterCache`, key
tracking, the voice card spread, ACC's sweep, the resonance limiter and both stages' SVF
coefficients. That is straight-line float arithmetic through Enaga's inline `exp2`, `tan_pi` and
`reciprocal`, which tic6x GCC compiled. It is `strata_va_control` in `dsp/vacontrol.ti.c` now,
moved unchanged: `VaSettings` derives from the C `strata_va_ctl_settings` and `VaFilterCache`
from `strata_va_filter_cache`, so the step reads them in place, and the voice's control state is
one C struct. `test_vacontrol` runs a copy of the old C++ beside it, every output and every field
of state equal bit for bit; the golden renders do not move.

There is no loop for cl6x to pipeline here, so the gain is its scheduling of straight-line code
(the eight units packed, the `exp2` and `tan_pi` polynomials and the Newton steps overlapped),
plus one call a slice where GCC had inlined the step. The cl6x figures come from CI's Scenarios
run on the PR. GCC-only is the same C through the same GCC, and reads the same:

| Scenario, GCC-only | main `057ceac` | after |
| --- | --- | --- |
| stack, peak / mean | 84.28 / 70.07% | 84.29 / 70.07% |
| genload, peak / mean | 67.66 / 45.43% | 68.06 / 45.42% (one block's peak) |
| fm, peak | 62.20% | 62.20% |
| factory, peak | 58.40% | 58.38% |

### The live screens' cost to the audio side, and `paint::line`'s last 64-bit divide (2026-12-11, emulator and the unit model, GCC-only, Enaga v0.6.0)

**`paint::line`.** A GCC build of `main` (057ceac) has three callers of `__c6xabi_divlli`:
`paint::line`, on its path for a line whose minor span is 128 pixels or more (the 32-bit path
takes every shorter one), and two on the step path, `move_ramp_start` (core/perflane.cpp) and
`Engine::chain_entry_started` (its inlined ramp), which `tools/step_text.txt` lists. On the host
suite 318 of 543,755 lines took the long path, nearly all of them `tests/test_paint.cpp`'s own. The
long path now finds the slope (17 bits) by 16 shift-and-subtract steps in 32 bits, and the loop
walks only the major-axis pixels on the screen. The pixels are the same (the test against the
64-bit reference; every PNG of `tools/screenshots.sh` pixel for pixel). `scenario_visuals`, draw()
a frame, before / after: PERFORM 0.60 / **0.57 ms**, MST 0.95 / 0.95, PROJECT 0.76 / 0.76, MACHINE
0.50 / 0.50, KITS 0.12 / 0.12; peak 58.72% both. A profile's `__c6xabi_divlli` in the audio
context is the step path's two, not the draw.

**Splitting the visuals over main-loop passes: not done.** The idea was to take the analysis (the
ring's drain, MST's FFT) out of draw() into the `update()` passes between frames, so no one main
stretch carries the whole of it. The unit model says there is nothing to spread. The factory beat
(A01) played one bar each on GRID, PERFORM and MIXER MST, the unit model's demo driver with those
three stretches (1,385 blocks each):

| screen | unit mean / p99 / peak | main loop a block, mean | stretches that drew | the block after a draw, mean / max | the other blocks, mean / max | main-evicted stall, after a draw / others |
| --- | --- | --- | --- | --- | --- | --- |
| GRID | 31.3 / 51.6 / 67.7 | 4.2 points | 42 | 40.9 / 60.2 | 31.0 / 67.7 | 11.4 / 3.2 |
| PERFORM | 31.4 / 52.0 / 70.2 | 4.9 | 58 | 39.0 / 54.3 | 31.1 / 70.2 | 9.1 / 3.4 |
| MST | 31.5 / 49.3 / 69.7 | 5.4 | 71 | 39.0 / 60.8 | 31.1 / 69.7 | 8.8 / 3.4 |

The live screens cost the audio side 0.1-0.2 points of mean over GRID, and the block after one of
their draws is lighter than after GRID's (39.0 against 40.9): what that block pays for is the
canvas, `convert` and the draw's code, which every screen has. Their draws already fall into two
main stretches more often than GRID's (58 and 71 drawing stretches a bar against 42), since the
audio interrupt cuts a 0.6-0.95 ms draw in two. No peak is a block after a draw. Moving the
analysis into `update()` would make passes that are light now (#366) fetch the FFT's code and
2 KiB of work and the 4 KiB history, which is what pushes the audio path's lines out. The screens
stay as they are.

### Step warming (2026-12-11, unit model, GCC-only, Enaga v0.6.0)

With the EVOLVE bookkeeping spread out (next section), CENDRE's section start at bar 9 still read
106.7 under the unit model, through 887 L2 code misses in its two blocks: 587 in code a bar's
first step runs and nothing else does (the trigger paths, the prepares, `VaSettings::make` alone
64 lines, the switch), 294 in the hot list itself, pushed out of L2 by them. Every bar's first
block pays a smaller share of the same (bars 3, 5 and 7: 85-90).

`tools/step_text.txt` lists that code by machine group (`[engine]`, `[kick]`, `[snare]`, `[hat]`,
`[perc]`, `[sample]`, `[grain]`, `[va]`, `[fm]`), written by `tools/step_text.py` from unit-model
runs with misses kept at bar starts (CENDRE and the ten starter projects, 105 functions, 138 KB).
`tools/enaga_cached.py` links each group together after the hot list, between
`strata_step_<group>_begin` and `_end`, and over the eight blocks before each bar the engine
reads one word of every line of the groups its tracks' machines use (`app/stepwarm.hpp`): code
read as data fills the unified L2, and the bar's first block finds it there. Reads only, no cache
register. Only ahead of a bar: L2 holds the hot list and the whole step list together only just,
and an ordinary step runs a small part of it. `STRATA_STEP_TEXT=off` links without it. Regenerate
the list after a change that moves code onto the step path (`tools/step_text.py`'s docstring).

Unit model, predicted peak (mean) over the run:

| run | without | with |
| --- | ---: | ---: |
| CENDRE, bar 9's first block (a section start) | **106.7** | **91.2** |
| CENDRE, bars 3, 5, 7's first | 85.1-89.7 | 75.2-81.3 |
| CENDRE, ten bars | (48.2) | (47.3) |
| DRIFT, seven bars | 101.4 at PLAY, 66.3 after (40.5) | 102.8 at PLAY, 67.4 after (41.5) |
| factory demo, worst stretch | 83.7 switch to A03 | 80.9 switch to A02 |
| factory demo, stretch means | 22.5-33.1 | 22.4-32.4 |

DRIFT's mean rises 0.9 points evenly over the bar, half of it with the list linked and nothing read
(40.9): the code after the hot list moves. Tried first: the CENDRE list alone (112 KB) before
each 16th rather than each bar, 0.7-1.5 points on every mean; before each bar over two blocks, the
same peaks with an 87.6 warming block, so the reading is spread over eight. A bar is four beats of
Enaga's clock (384 ticks), so a pattern of another length meets its chain entry off the warmed bar.
The first block after PLAY (128 on CENDRE) is the whole song's code cold, not touched by this.

### A pattern switch's EVOLVE bookkeeping (2026-12-11, a unit recording and the unit model, GCC-only, Enaga v0.6.0)

Roland's recording of CENDRE on the unit (v0.9.1, cl6x, 20 minutes), lined up against the host
render of the same song, holds 30 to 60 clicks, each two ticks 1.3 ms apart: a block replayed. More
than half fall on a bar's first step and the clearest on a chain entry's start (bars 9, 17, 145,
289, 337, 353, 457), the first in the quiet opening, so it is not the voice count. The host render
with every block timed puts a bar's first block about 50% over an ordinary one, on 10% more
instructions: the rest is code and data no other block runs.

`tools/unit_demo.py --plan song --project DIR` plays a project folder (opened at start, as
DEFAULT) under the unit model, a stretch a bar, and `--rows-at BAR` keeps the misses by function
over the blocks around that bar's start. CENDRE's first ten bars, unit peak of the block:

| block | before | after |
| --- | ---: | ---: |
| bar 9's first, a chain entry's start (emulator / code stall / data stall) | **132.9** (63.0 / 52.8 / 17.1) | **103.6** (42.8 / 49.0 / 11.9) |
| bars 3, 5, 7's first | 83-88 | 88-89 |
| a bar's mean | 38-50 | the same |

Twenty of the 63 emulator points at bar 9 were EVOLVE: CENDRE evolves its tracks, and a switch
put every evolving track's pattern back to HOME (`evolve_home`: merge, restore) and took HOME from
the pattern arriving (`evolve_set`: 64 steps' extras each) in the switch's own block. The pattern
left is not playing and the one arriving does not turn until its pass ends, so this now runs a
track a block in the blocks after the switch (`Engine::evolve_switch_step`); anything that reads
or changes EVOLVE or a pattern (a command, a pass's turns, a save of the settings) first finishes
what is waiting. The host render of CENDRE is bit-identical. Under the model the emulator's 63
points fall to 43; the block still reads 104 through 840 L2 code misses (the prepares,
`VaSettings::make` alone 67 lines, the trigger paths, the switch), which is the next thing to cut.
After the overrun the old build's CPU guard shed voices (the emulator mean after bar 9 fell from
32.6 to 27.8); the new one plays on whole.

Tried and not kept: GCC `-Os` or `-fno-unroll-loops` on every C++ file (bar 9 129.4 and 133.5:
the code is smaller, the misses barely move); reading the step code into L2 ahead of each 16th
(112 KiB linked together, the 8 or 2 blocks before): 121 and 118 alone, 89 with the EVOLVE change,
but 0.7-1.5 points on every mean, since the hot code, the step code and the block's data do not
fit L2 together (patch in the project files, `unit-load/step-warm-wip.patch`).

### The factory demo (2026-12-10, unit model, GCC-only, Enaga v0.6.0)

BENCH plays each case from a running start on one screen. A set also switches patterns, changes
screens, stops and starts, and that is where the peaks are: through the unit model the first
block after PLAY took 866 L2 code misses against about 35 in a running block, and every step and
pattern switch a few hundred. `tools/unit_demo.py` (`tools/unit_predict.sh --demo`; CI's
unit-model job runs it after BENCH) plays the factory project that way: A01 on GRID, A02 to A05
queued in turn, A05 on PERFORM, MIXER and EDIT, STOP, PLAY. Unit peak / p99 / mean per stretch
(GCC build with cl6x's loops at 1/2.6, L2 penalty 250):

| stretch | v0.9.0 | 87b2e3d, APP | + prepares kept, APP | + L2 HOLD out | RING, parked |
| --- | ---: | ---: | ---: | ---: | ---: |
| A01 GRID | 87.3 / 65.1 / 40.9 | 67.1 / 41.5 / 27.6 | 67.2 / 42.0 / 27.4 | 70.3 / 49.8 / 30.4 | 61.0 / 40.1 / 28.1 |
| switch to A02 | 98.5 / 66.2 / 41.5 | 75.6 / 44.3 / 28.1 | 75.0 / 44.6 / 27.9 | 80.5 / 51.9 / 31.1 | 69.7 / 43.2 / 28.9 |
| A02 GRID | 87.1 / 69.0 / 41.9 | 63.1 / 46.3 / 28.4 | 63.1 / 46.1 / 28.2 | 70.9 / 51.4 / 31.5 | 59.2 / 44.2 / 29.3 |
| switch to A03 | 102.3 / 63.2 / 34.6 | 77.0 / 42.2 / 23.7 | 77.5 / 42.2 / 23.6 | 84.2 / 48.9 / 26.0 | 74.5 / 42.9 / 24.4 |
| A03 GRID | 69.5 / 53.4 / 30.1 | 52.1 / 36.2 / 20.7 | 52.9 / 36.2 / 20.7 | 53.1 / 42.7 / 22.6 | 45.9 / 35.3 / 21.3 |
| switch to A04 | 88.0 / 59.9 / 38.5 | 68.7 / 41.1 / 26.6 | 69.8 / 41.0 / 26.3 | 77.0 / 50.0 / 29.3 | 63.5 / 39.9 / 27.2 |
| A04 GRID | 82.5 / 63.2 / 42.3 | 64.8 / 43.2 / 29.2 | 65.7 / 43.5 / 28.9 | 69.7 / 52.6 / 32.3 | 60.6 / 40.6 / 29.9 |
| switch to A05 | 96.9 / 62.2 / 42.1 | 73.1 / 40.9 / 29.5 | 75.7 / 40.3 / 29.3 | 78.0 / 47.4 / 32.1 | 69.4 / 41.2 / 30.3 |
| A05 GRID | 81.7 / 59.8 / 42.8 | 56.4 / 39.5 / 30.4 | 56.6 / 38.7 / 30.3 | 64.2 / 47.1 / 32.8 | 50.1 / 39.4 / 31.2 |
| A05 PERFORM | 77.5 / 59.3 / 42.4 | 57.6 / 39.8 / 30.2 | 60.0 / 39.5 / 30.0 | 64.4 / 45.7 / 32.6 | 53.1 / 39.2 / 31.0 |
| A05 MIXER | 80.6 / 59.8 / 42.4 | 58.4 / 38.7 / 30.1 | 60.4 / 37.9 / 30.0 | 62.9 / 43.8 / 32.4 | 53.8 / 38.2 / 31.0 |
| A05 EDIT | 75.9 / 60.3 / 42.9 | 58.9 / 39.8 / 30.4 | 58.4 / 39.5 / 30.3 | 63.7 / 46.0 / 32.8 | 53.3 / 39.2 / 31.2 |
| A05 after PLAY | 80.5 / 59.8 / 41.0 | 64.5 / 38.1 / 28.7 | 65.2 / 37.4 / 28.6 | 69.8 / 46.0 / 31.1 | 58.7 / 37.7 / 29.5 |
| PLAY after STOP, its block | 97.2 | 83.2 | 80.2 | 81.5 | 66.4 |

v0.9.0's blocks reach 97 to 102 at the switches and PLAY after STOP, where the unit clicked; none
of the later columns reaches 90. "Prepares kept" (#367) leaves the demo where it was: only
commands that move a hidden input forget every track's prepare. With L2 HOLD out (OFF, the unit's
safe build) the peaks are 3 to 8 points above APP's and the means 2-3.

EVOLVE on all eight tracks every loop (`--plan evolve`) peaks at 52-59 with no spike on a turn,
so EVOLVE stays in the audio context.

What turns L2 over between two steps: of the 48 lines L2 fills a block on A05, about 30 are
rings written every block and read once, much later or never (the classic reverb 10, the classic
delay 5 reads and 5 writes, REPEAT's capture 4) and 8 Enaga's audio buffers; at 48 a block its
2048 lines turn over in about 60 ms, and a step at 130 BPM is 115 ms apart. **RING, parked**:
L2 frozen around those ring calls (`dsp/l2rings.hpp` on the parked branch, patch in the project
files as `unit-load/ring-wip.patch`), with the main loop held as in APP. Through the model it takes
the demo's peaks down 4-8 points a stretch and PLAY after STOP from 80 to 66, and BENCH's peaks
(same build, APP against RING): A01 66.6 -> 56.8, A04 69.0 -> 63.4, A05 59.0 -> 51.2, AMB
83.4 -> 77.8, GEN 88.9 -> 85.7, means +0 to +1.8 (AMB, GEN: frozen L2 also fetches no code, so a
ring's own code, once evicted, runs from DDR until the next of one block in 32 that allocates;
one in 8 gave a point of AMB's and GEN's mean back for 2-4 points of peak). Without the main loop
held, the rings' code was evicted every pass and BENCH rose 1-5 points of mean. It freezes L2
inside the audio interrupt, so it waits on what stopped the unit's audio under L2 HOLD.

### L2 HOLD (2026-12-09, unit model, GCC-only, Enaga v0.6.0)

**Taken out (2026-12-10).** On the unit (cl6x, Enaga 0.6.0, run from RAM) a build of 87b2e3d,
which started in APP, stopped the audio within a second of starting, twice, until a power cycle;
the same build with no L2CFG write played on, and turning it to DRAW stopped the audio about 6 s
later, again until a power cycle (UNIT_CHECKLIST W147). Nothing in the emulator or the unit model
shows it. L2 HOLD is out of the app since #367; the figures below are what the model predicted.
That build's unit BENCH (8 bars, no L2CFG write; peak / mean / p99, no overruns in any case):
A01 74.9 / 30.1 / 48.7, A04 72.7 / 31.5 / 49.7, A05 65.4 / 32.9 / 46.9, AMB 80.2 / 35.9 / 56.2,
GEN 81.4 / 35.6 / 60.1 (v0.9.0: AMB 101.3 / 52.3 with 3 overruns, GEN 108.4 / 48.8 with 9). The
model's OFF prediction for the same build (GCC, 1 bar): A01 75.7 / 30.5, A04 69.8 / 32.3, A05
61.4 / 33.2, AMB 83.6 / 41.4, GEN 90.3 / 45.8: A01-A05 within 3 points, AMB's and GEN's means
5-10 over, the next fit's input. This PR's head (1697a79f, cl6x, 8 bars, no overruns in any
case): A01 68.9 / 27.9 / 44.4, A04 70.8 / 29.3 / 45.8, A05 58.4 / 29.8 / 41.5, AMB 74.8 / 33.5 /
52.6, GEN 80.6 / 32.9 / 56.0; with Windows' USB audio stream to the unit off, the means the same to
0.1 and the peaks within 4 points either way, so that stream does not add to the load. The factory
demo for 5 minutes on the build with no L2CFG write: no overrun (v0.9.0: 45 to 96), the load
average 28-34%, MAX 84.2%. Enaga counts about 3 overruns at each BENCH case change (the save, the
load or the stop), stream or not: a click when a project loads, still to find.


Through the unit model about a quarter of the audio block's memory stall was on lines the main
loop had evicted from L2 since the audio path last used them, and the block after each draw and
convert carried 8 to 12 points more than the others. `app/l2hold.hpp` freezes L2 while the main
context works and thaws it for `audio()`; SETUP's C picks the mode (not saved; BENCH.TXT names
it), so the unit can A/B it without a rebuild (W147).

**Freeze mode.** L2CFG (0x01840000) bits 3-4 are L2CC: 0 normal, 1 freeze (SYS/BIOS's C64x+/C674x
`Cache_setMode`: `L2CFG_L2CC_FREEZE 0x8`, written with L2MODE kept and L2CFG read back
after, interrupts off for its read-modify-write; its `Mode_FREEZE` is "no new cache lines are
allocated"). In freeze mode hits are served as usual and a miss allocates nothing, so nothing is
evicted (SPRUFK5A 2.4.4 says so for L1P in so many words, with the same write-then-read rule;
4.3.5 is L2's, whose text could not be fetched here). A write hit still dirties its line; a write
miss goes to DDR. Taken as given and not yet read in TI's text: that the block coherence
operations (L2WIBAR / L2IBAR, which Enaga runs on the audio buffers, the panel's frame and the
card's DMA buffers) act on the lines L2 holds whatever the mode, as SYS/BIOS's `Cache_wbInv` and
`Cache_inv` assume (they take no account of it). Were they ignored while frozen, the line input,
the screen and the card would show it at once; W147 checks all three in MAIN. L1P and L1D are
not frozen (L1D's freeze needs two data-free cycles before the write, a silicon issue SYS/BIOS
works round; L1P's would make the main loop miss L1P on every line). The C6748 errata (SPRZ301)
list nothing on freeze; their L1D/SDMA advisories need L2 RAM, and Enaga makes all of L2 cache.
STRATA writes only L2MODE (as read at init) and L2CC, with ID and IP 0, then reads L2CFG back.
Enaga runs apps in supervisor mode, which may write it. With L2MODE 0 (no L2 cache) it writes
nothing.

**The emulator.** The pinned emulator (d1941f3) models L2CFG: a write keeps L2MODE, drops L2CC
and reads back without it; nothing stops, and the scenarios run as before (stock emulator, L2
HOLD MAIN with the beat playing: app running, no crash, no overrun). Its cache model emptied L2
on every L2CFG write; the unit-model patch now resizes only on a new L2MODE and honours L2CC
(no allocation while frozen), counts `l2_frozen_reads` (in the L2 misses, priced 250 as any) and
`l2_frozen_writes` (no line filled: priced apart, 0 like write-backs), and counts each stretch's
IDLE cycles so the main loop's busy time can be priced. The guest sees the same register as on
the stock emulator.

**The modes, BENCH one bar a case** (`tools/unit_predict.sh --l2hold MODE`, GCC build with cl6x's
code at 1/2.6). Predicted unit mean / p99 / peak, %:

| case | OFF | DRAW | APP | MAIN |
| --- | --- | --- | --- | --- |
| A01 | 31.3 / 48.8 / 72.1 | 30.7 / 47.7 / 69.7 | **29.2 / 45.4** / 70.2 | 30.4 / 44.2 / 68.1 |
| A04 | 33.0 / 54.6 / 71.0 | 32.4 / 48.9 / 71.4 | **30.8 / 46.2** / 69.4 | 31.9 / 46.3 / 70.0 |
| A05 | 34.5 / 48.8 / 65.9 | 33.7 / 47.2 / 62.9 | **32.5 / 43.2** / 58.6 | 33.7 / 44.1 / 59.4 |
| AMB | 42.9 / 66.2 / 92.5 | 42.3 / 64.0 / 89.1 | **40.0 / 61.4** / 88.5 | 40.2 / 59.1 / 86.4 |
| GEN | 47.3 / 72.3 / 95.3 | 46.7 / 71.7 / 103.0 | **44.0 / 64.9** / 96.6 | 43.7 / 64.3 / 92.6 |

| A01 (the others alike) | OFF | DRAW | APP | MAIN |
| --- | --- | --- | --- | --- |
| stall on lines the main loop evicted | 3.7 | 3.2 | 2.2 | 1.1 (L1P and L1D only) |
| the block after a draw, over the others | +8.0 (A04-GEN +9 to +12) | +4.1 (+2 to +4) | +2.1 (+1 to +3) | +1.4 (+1 to +2) |
| L2 misses with L2 frozen in the audio block | 0 | 0.9 | 1.3 | **95.8** |
| the main loop, % of each block on the unit | 8.9 | 9.1 | 20.2 | 33.3 |

Peaks are single blocks and move a few points from run to run (GEN's DRAW peak is its first
bar's); read means and p99s. The main loop's emulator cycles are the same in every mode (3.9-4.0%
of a block): what changes is its memory time on the unit.

- **DRAW** takes half of the after-draw penalty (the draw's code, the canvas and the frame no
  longer allocate) for 0.5-0.8 points of mean, and costs the main loop almost nothing: a frame's
  stretch takes about 670 frozen misses where it took 270 allocating ones, about 100,000 cycles
  more a frame on the unit, 0.5% of the CPU at 20 frames a second.
- **APP** (DRAW's stretch and every `update()`) is the best of the four on mean and close to
  MAIN on p99: 2.1-3.3 points of mean and 3.4-8.4 of p99 under OFF. STRATA's update code is
  fetched from DDR on every pass, so the main loop's memory time doubles (9% to 20% of each
  block). Freezing only the sweeps (every 4 ms) and leaving the light passes allocating costs
  the main loop 17-18% but gives back 1.1-1.4 points of mean: the light passes' lines, few as they
  are, still crowd the audio path's.
- **MAIN** evicts nothing but pays for it twice. Enaga's interrupt code around `audio()` (its
  entry, the input's conversion before the call, the output's after it) runs with L2 as the main
  context left it, frozen, so it never keeps a line: 96 misses a block, about 4.8 points of every
  block, which is why MAIN's mean is no better than APP's. And the main loop's every line comes
  from DDR: a third of each block. APP leaves the sleep between passes allocating, where nearly
  every audio interrupt lands, so Enaga's lines stay.

**OFF against APP, 8 bars a case** (BENCH's own length), the same build and model:

| 8 bars | unit mean | unit p99 | unit peak | the block after a draw | main loop, % a block |
| --- | --- | --- | --- | --- | --- |
| A01 | 31.8 -> **29.0** | 51.3 -> 44.4 | 78.7 -> 71.5 | +9.6 -> +2.7 | 8.9 -> 19.8 |
| A04 | 33.5 -> **30.7** | 53.9 -> 48.2 | 84.8 -> 74.8 | +11.2 -> +3.3 | 9.1 -> 19.8 |
| A05 | 34.0 -> **31.5** | 48.7 -> 42.6 | 69.3 -> 64.1 | +9.7 -> +2.5 | 8.6 -> 19.4 |
| AMB | 39.2 -> **36.5** | 60.4 -> 56.0 | 96.2 -> 89.4 | +10.4 -> +2.1 | 9.4 -> 20.4 |
| GEN | 37.6 -> **34.7** | 64.8 -> 59.1 | 96.1 -> 92.8 | +11.1 -> +1.9 | 9.5 -> 20.3 |

2.5-2.9 points of mean, 4.4-6.9 of p99; the stall on lines the main loop evicted falls from about
4 points to 2 (what is left is L1P and L1D, which stay unfrozen, and Enaga's polls).

**The main loop under freeze.** A frozen L2 costs the main context its own misses' allocation,
so its time on the unit grows, not its work: per block about 44,000 cycles OFF, 100,000 APP,
165,000 MAIN (out of 496,000), before the frozen writes (about 10,800 a frame from the canvas and
the frame; at an assumed 15 cycles each, one point more of a block in every freezing mode). The
pass still follows every block while the audio path leaves the time; the watchdog's 1 s and the
panel's 650 ms ring are far off. A long `update()` (a project opened, BENCH's case built) is
frozen for at most 64 blocks: with no `update()` for 85 ms `audio()` stops freezing L2 again,
which also thaws it under the Enaga menu (it pauses `update()` and `draw()`, not `audio()`).
Saves and loads run on the main context and the background job; frozen, their code comes from
DDR and their streams no longer pass through L2 (W147 times a save). `stop()` thaws first, and
`init()` thaws what an earlier run left.

**A crash.** A fault or a hang in a frozen stretch drops the app without a word to it, and
Enaga's crash path writes no cache register: L2 stays frozen for Enaga's status page, its menu
and whatever app starts next, until STRATA starts again (init thaws) or the unit is switched off
(a power-on reset clears L2CFG; Enaga's `cache_setup` and `stock_start` change L2MODE only, by
read-modify-write, so nothing else clears it). Nothing breaks: L2 still serves hits and memory
stays coherent; the next app runs with whatever L2 held and its misses from DDR, at a higher
load until then. A hang (APP NOT RESPONDING) is thawed by `audio()` 85 ms in.
The app cannot do more without a hook in Enaga's drop path (one write, `L2CFG &= ~0x18`): an
upstream request, not a bug.

**Default: APP.** The predicted gain is the largest for the main loop's time spent, the frozen
stretches are STRATA's own code, and DRAW is one turn away if the unit says otherwise. The unit
has the last word: W147 BENCHes each mode on a cl6x build. CI's unit-model job runs the default
(`tools/unit_predict.sh` with no `--l2hold`), so its figures from here on are APP's.

### The main loop (2026-12-09, emulator, GCC-only, Enaga v0.6.0)

On the unit, A01's PC profile put `Strata::update` first of all functions (8.2% of all samples,
self time). The emulator splits the window at each audio interrupt's entry and at Enaga's
`account()` (the ISR's last call), so the main loop's cycles and its code are counted apart from
the audio path's (`mlprof.py` in the team's scratch folder: `run_until` on interrupt 8, a
breakpoint on `account`, the PC sampler per segment, the megamodule's sleep cycles as idle).
750 blocks from 900 M cycles, PLAY on the factory beat:

| A01, GCC-only | before (`d46c758`) | sweep every 4 ms |
| --- | --- | --- |
| main-context cycles a block (passes 1.05 a block) | 32,239 | **26,638** |
| a pass with no draw, median | 12,251 | **4,287** (a light pass) |
| a pass with a draw (every 50 ms), median | 315,873 | 314,136 |
| code a non-draw pass executes (32-byte L1P lines) | 835 (26.1 KiB) | **518 (16.2 KiB)** |
| of it STRATA's | 17.3 KiB | **7.4 KiB** |
| `Strata::update`'s own lines a pass | 350 | 137 (a sweep every third pass) |

GEN (GEN ALL, menu closed): 32,326 -> 26,717 cycles a block. The audio side's cycles are the
same to the cycle in both builds (142,508,683 over the GEN window). The audio path itself
executes about 68 KiB of code a block (2,187 lines; 82 KiB over the window), more than L1P's
32 KiB, so the main loop costs it L2 room rather than L1P. The data side is small: through the
emulator's cache model the main loop takes about 2.4 L2 misses a pass, `update` 0.3. So the
unit's 8.2% (about 40,000 cycles a pass, against 6,400 in the emulator) is mostly code fetched
from DDR, about 100 cycles a line: the sweep's lines are what a light pass no longer fetches.

What stays in every pass is Enaga's: the key matrix scan (six rows, `delay_us(20)` each, every
6 ms: about 45,000 cycles, the p90 pass, 2% of the CPU spent spinning, interrupts on),
`files_service` and `stream_need` (about 1,800 cycles a pass with nothing loading), the USB,
MIDI and panel polls. A changed LED is five blocking UART1 bytes at 465 kbaud (about 65 us,
interrupts on). The critical sections the main loop reaches (`timer_ms`, `clock_state`,
`log_line`) are tens of cycles each. The draw is the other cost: about 315,000 cycles every
50 ms, 44-53 KiB of code (`Strata::draw` 33% of its samples, Enaga's `convert` 21%,
`paint::small_glyphs` 18%, `draw_grid` 9%), unchanged here.

### GEN off the audio path (2026-12-09, emulator with a cache model, GCC-only, Enaga v0.6.0)

A GEN or GEN ALL press wrote its part in the audio context (`Cmd::generate`, `Cmd::generate_all`),
and the command that carried it, like every command, made every track's machine and insert chain
prepare again in that block. The block pulled in the generator (`generate_track` alone is 13.6 KB)
and the eight prepares (`Hat`, `Kick`, `Snare`, `Perc::prepare`, `InsertChain::prepare` and
`VaSettings::make`, 9-12 KB each) from DDR at once. The changes, each exact:

- **The part is written in the main context** (`core/genjob.hpp`): the UI copies the live pattern
  and what GEN reads of each track, writes the part on the copy and posts the command marked as
  carrying it. The audio side, in the block the command lands as before, compares the live pattern
  and the tracks' info with the copy (8 KiB a word at a time) and takes the written pattern if
  they match; if anything moved in between it writes the part itself, as before.
- **Pattern edits keep the prepare memo** (`app/engine.cpp`, `leaves_prepares`): a mark, GEN, GEN
  ALL, MUTATE, a Euclid rhythm, a step tap, a recorded hit, a lock written or cleared, undo and
  redo change none of a prepare's inputs beyond its parameters, so the block after them prepares
  only what changed. A knob's turn (`set_param`) forgets only its own track's memo.

The factory beat playing, the press's block (the heaviest of the three after the key) through
the cache model, in percent of a block; in brackets the median block of the 40 M cycles before.
Emulator: GCC-only cycles. Unit: predicted (the model's penalties, cl6x's code at 1/2.6). L2: the
block's L2 code misses, of which the main loop evicted the second figure:

| press | emulator before | after | unit before | after | L2 code before | after |
| --- | --- | --- | --- | --- | --- | --- |
| GEN ALL, 1st | 70.0 (49.8) | **51.5** | 110.6 (35.1) | **64.8** | 833 / 159 | 390 / 211 |
| GEN ALL, 2nd | 66.9 (47.1) | **49.6** | 117.5 (35.4) | **66.2** | 996 / 254 | 436 / 264 |
| GEN ALL, 3rd | 54.9 (34.8) | **39.5** | 102.5 (26.6) | **63.0** | 835 / 262 | 449 / 245 |
| GEN T1 KICK | 38.8 (42.2) | 38.0 | 72.9 (32.4) | **56.9** | 622 / 158 | 363 / 187 |
| GEN T2 SNARE | 47.1 (41.2) | 45.3 | 89.7 (31.9) | **68.7** | 781 / 212 | 456 / 202 |
| GEN T3 HATS | 40.6 (31.0) | 38.1 | 78.5 (27.3) | **55.1** | 706 / 215 | 351 / 166 |
| GEN T4 PERC | 34.1 (36.9) | 33.4 | 64.5 (32.9) | **49.3** | 542 / 156 | 325 / 141 |
| GEN T5 MONO | 52.4 (44.9) | 49.4 | 91.0 (33.1) | **67.9** | 752 / 246 | 427 / 219 |
| GEN T6 MONO | 46.8 (37.3) | 44.0 | 91.2 (32.1) | **61.7** | 846 / 278 | 416 / 221 |
| GEN T7 POLY | 35.1 (45.0) | 30.7 | 63.2 (33.2) | **47.7** | 506 / 146 | 320 / 171 |
| GEN T8 PERC | 53.1 (46.9) | 50.0 | 98.5 (38.8) | **70.4** | 880 / 243 | 464 / 217 |

The main context alone (the first change without the second) took GEN ALL's block to 54.5 /
85.3, 52.4 / 91.6 and 41.8 / 83.5 and left one track's GEN where it was: the generator was what
GEN ALL added in the emulator, about 100,000 cycles, and the prepares most of the cache misses.
GEN ALL's block now costs 2-5 points over its neighbours in the emulator (the undo mark's
8 KiB copy, the compare and the copy of the part), a one-track GEN's nothing measurable. What is
left on the unit is about 200 code lines the press's own main-loop pass evicted (a key press's
sweep, as on any key) and the new part's first notes. The main loop runs the generator once a
press, about 100,000 cycles for GEN ALL. Measured as `tools/unit_predict.py` drives BENCH, with
the factory beat playing and the model on from 250 M cycles before the first press: the FUNC
menu's GEN ALL three times, then GENERATE from the track menu on each track in turn.

The same run from the factory beat for other one-offs, the heaviest block of the four after
the input (EVOLVE: of the 14 before its log line), unit predicted, median in brackets:

| input | unit before | after | L2 code before | after |
| --- | --- | --- | --- | --- |
| EDIT, encoder B one detent (1st) | 67.2 (32.2) | **52.0** | 629 | 395 |
| the same (2nd) | 38.5 (26.4) | 35.9 | 327 | 276 |
| the same (3rd) | 69.1 (34.8) | **54.1** | 578 | 353 |
| STEP 5 on GRID, on / off | 44.8 / 34.5 | 44.8 / 36.4 | 233 / 175 | 230 / 190 |
| EVOLVE T1 every loop, a turn | 56.7 / 52.2 | 53.7 / 50.7 | 329 / 312 | 289 / 273 |

Still in the audio context and not moved: an EVOLVE turn (`evolve_turn`, MUTATE's 6 KB
`mutate_apply` on the pass boundary, about +17 points on its block; it would need the next turn
written ahead and checked at the boundary as GEN's is), MUTATE's own press (the same code after
an undo mark; a pad, which the emulator has none of, so not measured), undo and redo (an 8 KiB
copy and the scheduler rebuilt, the prepares kept). The commands that still make every track
prepare again in their block are those that move a prepare's hidden inputs or many tracks' kit at
once: a sample loaded, staged, streamed or cleared, a machine switched, a kit recalled or stored, a
section's kit, a project loaded, FREEZE, the chain's edits, a scene captured, the duck's source,
RESAMPLE, AUDITION, JAM REC and STEMS. Everything else leaves the memo (`leaves_prepares`), or
forgets one track's (`forgets_its_track`: a knob, a sound or arp preset, a user sound's bytes, and
the kit fields beside the parameters: CHOKE, chorus, WID, SLAP, the LFO's trigger and SLOW, the mod
slots, SLC).

**The presses of a performance keep the memo too** (`leaves_prepares`' second group): notes from
the pads, KEYS and MIDI IN, mutes and their slots, fills, scenes, the morph and the macros, the
performance mixer, throws and repeats, a queued pattern or launch, a fader, ENERGY and TRANSPOSE;
and (its later groups) the rest of the pattern edits, PLAY, STOP and the tempo, the settings no
prepare reads, the looper, the kill EQ, the sends' and master's bytes and the line input.
Each re-prepared all eight tracks in its block, as a knob's detent did (67.2 -> 52.0 above, by the
same code); not measured one by one. Bit-exact: the memo's two-engine test
(`engine_skipping_an_unchanged_prepare_is_bit_exact`) plays them all, the morph between two
scenes included, which moves the sounding bytes the memo compares; adding `set_sample` to the
list makes that test fail, so it sees a missed input.

### Hot code first (2026-12-09, cache model, GCC-only, Enaga v0.6.0)

Enaga's `app.ld` places `.text` file by file, so the ~150 functions an audio block runs lie
spread over the 2.4 MB image, and on the unit they evict each other in L1P (32 KiB,
direct-mapped) and crowd some of L2's sets. `tools/hot_text.txt` names them in the order a block
first runs them (`tools/hot_text.py`, from a single-stepped trace of ten blocks a BENCH case), and
`tools/enaga_cached.py` links them first in `.text`, together and in that order: 152 sections,
186 KB of whole functions, of which about 70 KB runs in a block. Nothing else in the image moves
and the emulator's cycles do not change. `STRATA_HOT_TEXT=off` links as Enaga does.

BENCH, one bar a case, through the cache model (an emulator whose cache observer also models L1P,
penalties fitted on the unit's v0.9.0 BENCH; GCC build with cl6x's code at 1/2.6). Per block,
mean; "predicted unit" in percent:

| case | L1P misses | conflict misses | L2 code misses | predicted peak | p99 | mean |
| --- | --- | --- | --- | --- | --- | --- |
| A01 | 2632 → 2253 | 381 → 2 | 163 → 116 | 82.5 → 81.2 | 58.9 → 55.0 | 36.7 → 33.9 |
| A04 | 2788 → 2357 | 487 → 56 | 170 → 121 | 83.3 → 78.3 | 60.3 → 56.9 | 38.4 → 35.5 |
| A05 | 2970 → 2030 | 864 → 0 | 145 → 82 | 79.0 → 77.1 | 57.5 → 50.2 | 40.1 → 35.2 |
| AMB | 2803 → 2455 | 386 → 39 | 217 → 201 | 99.1 → 99.7 | 76.5 → 74.0 | 49.0 → 48.1 |
| GEN | 3137 → 2641 | 588 → 91 | 251 → 232 | 102.2 → 101.8 | 82.6 → 80.3 | 54.3 → 53.0 |

(Conflict misses: misses over the distinct lines a block fetches. Emulator cycles: the same in
every block.) What is left in L1P is capacity: a block runs more than twice L1P's size. AMB and GEN gain least because their L2 code misses come
from the HALL's and LONG delay's lines evicting code, which no placement of the code avoids.
Run-to-run noise in this model is about half a point of mean (the main loop's timing moves data
misses by a few percent). The unit has the final word: BENCH on a cl6x build, against v0.9.0's.

Two things measured and left out. Moving `Engine::process`'s mode-only paths (JAM REC, STEMS, a
bounce's tap, the not-ready block) out of line shrank it from 16.6 to 13.0 KB and moved the
predicted mean by -0.7 to +0.1 points in one run and 0.0 to +0.5 in another (with and without
`[[unlikely]]` on its branches), within the noise, for about 100 emulator cycles a block more.
GEN ALL's press block (65% in the emulator, GCC, and 139% under the model on BENCH) is "GEN off
the audio path" above.

### The draw (2026-12-09, emulator, GCC-only, Enaga v0.6.0)

Per frame, from `Strata::draw`'s entry to the end of Enaga's `convert` (breakpoints, audio
interrupts inside taken out), 20 frames, the factory beat playing; code in 32-byte lines run a
frame. Every screen is pixel-identical (the 54 `ui_screenshots` dumps match byte for byte):

| screen | draw() before | after | code a frame before | after |
| --- | --- | --- | --- | --- |
| GRID | 269,000 | **82,900** | 28.3 KiB | 24.7 KiB |
| PERFORM | 602,000 | **232,000** | 26.7 KiB | 22.3 KiB |
| MIXER MST | 513,000 | **328,000** | 27.5 KiB | 24.6 KiB |
| EDIT SRC (kick) | 406,000 | **215,000** | 30.3 KiB | 27.1 KiB |
| BENCH (SETUP) | 221,000 | **48,400** | 16.3 KiB | 14.3 KiB |

Enaga's `convert` is 42,300 more on every frame. What went: Enaga's `Canvas::clear` and `rect`
reload the canvas pointer before every byte (about six cycles a pixel: the clear alone was
100,000 of GRID's frame), replaced by `paint::clear` and `paint::fill`; the small font's search
of its character list and per-pixel clipping; `paint::line`'s 64-bit divide (`__c6xabi_divlli`,
36% of PERFORM's frame); and the scope history's copy on screens that show no scope.

Through the cache model (`unit_predict.py`, BENCH, one bar a case) none of this moves the
predicted unit load past the noise of a new code layout (about 1.5 points either way): A01 peak,
p99, mean 82.5 / 58.9 / 36.7 before, 82.8 / 58.7 / 35.6 after; AMB 99.1 / 76.5 / 49.0 and
99.8 / 77.0 / 50.0. The audio block after a draw carries about 12 points more than the others;
with the app drawing nothing at all, Enaga's `convert` alone (the 16 KiB canvas read, the 8 KiB
frame written: 192 L2 lines, every frame) leaves 8 to 9.5 of them. So the app's draw is about 4
points on one block in 37, and what the cache sees of it is its code (about 25 KiB a frame on
GRID, 250 L2 misses), not its cycles.

### The sends' lines in 16 bits (2026-12-09, emulator with a cache model, GCC-only, Enaga v0.6.0)

The send effects stream their delay lines through L2 every block: each line is read at its
length behind a write head, so every line costs about two new 128-byte L2 lines a block for
the read and two for the write, and a miss is a DDR fill (the unit model's 250 cycles, 0.05
points). Per 64-frame block in float: the classic reverb (eight lines, Enaga's, then four
all-passes) about 4 KiB, HALL about 4 KiB plus the shifter's taps, LONG 1-2 KiB, the classic
delay 1 KiB (Enaga's), the chorus nothing (its 4 KiB ring stays in L1D). SLAP cleared its line
in chunks over the blocks after a tail ended, a burst of stores on one block in each.

What was done, each its own commit:

| Change | Sound | Unit-model points |
| --- | --- | --- |
| HALL and LONG lines in 16 bits (a float's top 16 bits for HALL; a half float with a 15-bit mantissa, scaled by 2^-106, for LONG's echoes); no shifter reads at SHM 0 | error 53-66 dB under the wet, no build-up | about -2 on AMB, -1.5 on GEN |
| The classic reverb: STRATA's copy of Enaga's (the same arithmetic) on 16-bit lines | -64 dB under A01's mix | about -1.5 on A01 to A05 |
| SLAP: a rung-out line is masked until written again, not cleared | bit-exact in the goldens | none in BENCH; removes the clear burst (about 10 a track for 8 blocks, "SLAP tails that end together") |
| (not kept) the classic delay in 16 bits | 71 dB under the float | +1 net: the codec cost more than 3 L2 lines a block |

`tools/unit_predict.py --bars 1` (the BENCH cases, GCC build, cl6x-class code scaled 1/2.6),
unit mean / p99 / peak and L2 data misses a block:

| Case | `f7894d1` | 16-bit + reverb + SLAP (`9619c2d`) |
| --- | --- | --- |
| A01 | 36.7 / 58.9 / 82.5, 111 | 35.0 / 56.0 / 79.9, 80 |
| AMB | 49.0 / 76.5 / 99.1, 214 | 45.0 / 69.9 / 103.7, 136 |
| GEN | 54.3 / 82.6 / 102.2, 233 | 50.3 / 74.5 / 95.4, 152 |

HALL at 24 kHz inside (half-band filters, cubic taps) was built and measured too: about -1 point of
compute on HALL patterns, lost in the run-to-run layout noise of about 1.5 points (A01, which runs
no HALL code, moved as much), for a wet with nothing above 12 kHz and a slightly brighter late
tail. Not kept. AMB's peak block is the main loop evicting the audio path's code (about 1,373 M
cycles into the case), not a send. Memory: init 102.61 MiB of 120 (105.17 before): the 16-bit lines
give back 2.56 MiB. A/B renders: the team's scratch folder (`rings/ab`). The unit's BENCH decides.

### The engine's own state a block reads (2026-12-09, host probe and the unit model, GCC-only, Enaga v0.6.0)

Besides the sends' lines and the voices, every block read bookkeeping spread over the Engine: a
flag here and a byte there, each in a cache line of its own, and on the unit each line the last
blocks let go is a DDR fill (250 cycles, 0.05 points). The tick blocks read more, and the blocks
that fire a step more again: those are the peaks. Measured with a host probe (the host engine with
Enaga's heap layout under valgrind's memory trace, split at each block: distinct 128-byte data
lines a block, those of the Engine object apart), 768 blocks from the first bar of A01, GEN and
AMB.

Each change its own commit, each bit-exact (the goldens, and the five BENCH cases' output byte for
byte on the host):

| Change | A01's lines it took |
| --- | --- |
| Arps and rolls: a bit a run that may be on; arp_tick, arp_free and span_tick walk only those | 17 on a tick block |
| KitTrack: what the audio path reads every block or note (machine, LFO TRIG and SLOW, the mod slots, CHOKE, the arp's, SLAP's) together after `params` | 8 a block |
| The samplers: one bar clock for the engine's eight (Sampler::share_clock), moved once a block | 5 a block |
| InsertChain: the seven fields an idle chain is asked about every block, at its front | 22 a block |
| fire: the slice count read only on SAMPLE tracks; span_start writes no SpanRun when none runs | 5 on a block that fires |
| Frozen tracks and streams: a bit a track | 5 a block |
| Duck::render's curve in chainloops.ti.c, branch-free | none: per sample in C++ it was about 2,700 GCC cycles a block the duck moves |
| The classic reverb's twelve rings start on a 128-byte line (Mixer::init_reverb takes a line more) | 9 a block in A01 here; it moved by up to 12 between builds with where the heap put them |
| LONG's and HALL's rings likewise (ambient.cpp, zeroed) | 19 a block in AMB: HALL's lines 4, its all-passes 4, LONG's sides 2, the rest where later allocations moved |

The probe, lines a block (mean / max; the Engine's own in brackets):

| Case | blocks | before (`43268dc2`) | after (`92a0d4ac`) |
| --- | --- | --- | --- |
| A01 | all 768 | 374 / 469 | 327 / 400 |
| | no tick (555) | 364 (202) | 322 (174) |
| | a tick (204) | 401 (239) | 339 (191) |
| | a step fires (9) | 427 (251) | 362 (201) |
| GEN | all 768 | 386 / 472 | 337 / 401 |
| | no tick | 375 (208) | 332 (179) |
| | a tick | 412 (245) | 349 (197) |
| | a step fires | 439 (259) | 372 (208) |
| AMB | all 768 | 399 / 495 | 353 / 427 |
| | no tick | 389 (202) | 348 (174) |
| | a tick | 425 (239) | 365 (191) |
| | a step fires | 454 (251) | 388 (201) |

The unit model (`tools/unit_predict.sh --bars 1`), predicted unit mean / p99 / peak, and L2 data
misses a block, mean and over the busiest 5% of blocks:

| Case | before (`43268dc2`) | after (`92a0d4ac`) | L2 data before | after |
| --- | --- | --- | --- | --- |
| A01 | 32.3 / 52.3 / 71.9 | 30.9 / 49.5 / 68.6 | 73.7, 118.5 | 62.9, 101.5 |
| A04 | 34.2 / 54.7 / 74.0 | 32.7 / 52.4 / 68.4 | 77.3, 125.3 | 65.5, 105.6 |
| A05 | 34.8 / 50.5 / 64.9 | 33.9 / 49.2 / 58.1 | 67.9, 111.1 | 60.8, 103.1 |
| AMB | 42.9 / 67.1 / 88.0 | 40.7 / 62.2 / 83.4 | 124.8, 191.6 | 108.3, 162.1 |
| GEN | 47.5 / 72.7 / 95.1 | 44.8 / 68.2 / 90.1 | 140.0, 209.7 | 120.8, 177.5 |

The emulator's own mean (cl6x's code at 1/2.6) falls 0.2 points a case, the duck's loop; the data
stall 0.4 to 1.1 points; the busiest blocks' L2 data misses 7-16%. The L2 code misses move 10-15%
between builds of the same code (the model's layout noise), which is the rest of the means'
movement and hides part of this one: an intermediate build with the first four changes read 59.9
L2 data misses a block in A01 and a mean of 30.2, and the build before LONG's and HALL's commit
61.4 and 30.5 (their pad comes from the heap and moves everything allocated after them).
The probe showed one source of that noise: the classic reverb's rings took 33.5, 42.9 and 45.5
lines a block in three builds whose arithmetic is identical, by where the heap put them against
the 128-byte lines (the Engine's size moves every later allocation). Their rings start on a line
now, and so do LONG's and HALL's.

Left: the scheduler's per-tick reads (each track's TrackPattern header and the line of steps near
its playhead, about 12 lines a tick block; a micro-timing column kept on every edit would take
them, and every writer of a step would have to keep it); `effective_` from `performed_` every block
(6 lines; fifteen writers of `effective_`); the kit's line a track (a mirror would need every
writer of the kit, the main context's loads among them); HALL's odd lines (STRATA_HALL_STRIDE is
64 bytes past a multiple of 128, so lines 1, 3, 5 and 7 still take two L2 lines a block's write: a
stride of RING + 1088 keeps the eight write heads in eight L2 and eight L1D sets and aligns all
eight, about 4 lines a block in AMB, a change to ambientloops.h's recorded choice).

### The engine review's picks, #355 (2026-12-09, emulator, Enaga v0.6.0)

After the merge onto Enaga 0.6.0 (emulator `d1941f3`), cl6x: `--changed` picked every scenario
(99, `app.hpp` changed) and all pass their own lines. After the two fixes below, the worst is
`genall` at 42.87% (`stack` 41.80%, `bench` 40.14%); `factory` 28.88% against 27.43% on Enaga
0.5.0 before the review, and about 28.0% for `main` on 0.6.0 (a profile run, its keys moved). New
baselines: `samplewide` 29.83% (a stereo kit with WID up), `sfm` 33.72%. The beat's remaining
share, by `tools/profile_guest.py` against `main` (samples, not cycles): the insert chain's biased
drive and the synth tracks' DC blocker with SAT at 0, VA drift on the factory BASS and CHORD, the
classic delay's own copy (about what Enaga's cost, LCT included), CMP's power sum.

Two costs the runs found, both fixed in the PR:

- **LOUD turns** (`scenario_loud` 35.11%, 28.34% before): `loud_position` searched all 128
  positions for the master's four bytes, four integer divisions each, in the audio context
  (`set_loud`). The curve is a compile-time table: 29.12%.
- **VA MONO's saturating filter** (`factory` 29.67%): its cutoff-scaled clip, written as a blend
  `keep s1 + sat c - knee c^3`, together with Enaga 0.6.0's envelope steps, left LP24's
  attack-decay loop unpipelined ("Did not find schedule"; `main` runs it at ii 38), so
  `va_back_lp24_sat` took twice `main`'s samples. Written in `enaga_soft_clip`'s own steps with
  the cubic scaled (`c - knee c^3`), every `valoops.ti.c` row of `tools/ti_loops.py` matches
  `main` again: `factory` 28.88%, 0.8 points off every VA MONO scenario. Check the loop report
  after any change to these macros.

GCC-only, CI's run on the merge with `main` `67c1cf5` (62 scenarios, after both fixes): the default
beat rose about 1.5 points over `main`'s baselines from CI's first full pass (`factory` 59.59%
against 58.05%; `stack` 84.33% against 82.58%, `ambient` 68.01% against 65.81%, `cym` 60.92%
against 58.67% with the hat's AIR page), and `gen` and `wave` fell. Taken as baselines with CI's
cl6x figures of the same run (`tools/load_baseline.py update`). E14: 78 ms to the first table
(below).

### The engine review's fixes, #355 (2026-12-09, emulator, Enaga v0.5.0)

`--changed` picked 70 scenarios. With cl6x all pass their own lines; the worst is `genall` at
43.38% (46.22% before). The default beat rose about 0.35 points everywhere (`factory` 27.79%
against 27.43%), GCC-only about 0.85 (`factory` 58.59% against 57.74%): VA MONO's saturating
filter, whose state takes a multiply-add more a sample on the beat's two VA MONO tracks.
`varispeed` read 36.11% against 31.66%, but `main` itself read 33.45% there, and the same run
with its keys 1 M cycles later 32.16%: where the presses land moves its peak by 4 points, so the
figure taken is the run's own. `liverand` (27.97%, `main` 26.44%) and `prep_slice` (30.69%,
`main` 29.10%) are taken as measured too; `perflane` has its first baseline, 29.93%. GCC-only,
the fails are the known 60% lines (`usersounds` 60.03%, new, by the beat's 0.85).

### BENCH: the unit's own figures (2026-12-06)

SETUP's BENCH (`core/bench.hpp`, `app/ui_bench.hpp`) plays five cases built from the factory
project and writes each one's peak, mean and p99 block load to `BENCH.TXT`, read from
`enaga::audio_load()` on the audio side every block, so nothing between blocks is missed. The same
run in the emulator (`tests/scenario_bench.sh --bars 8`, the unit's default length) gives the
other column, and the quotient is the emulator-to-unit ratio for that music: the cost of the
caches and DDR that the emulator does not model. The spread of the ratio across the cases says
where the cache costs most (AMB's HALL and LONG rings against A01's dry beat).

| case | what | emulator cl6x peak / mean | unit cl6x peak / mean | ratio (mean) |
| --- | --- | --- | --- | --- |
| A01 | the factory beat | | 85.8 / 41.4 | |
| A04 | PEAK | | 87.3 / 42.9 | |
| A05 | PAD, held VA POLY chords | | 76.9 / 41.6 | |
| AMB | A01 into LONG and HALL | | 101.3 / 52.3 (3 overruns) | |
| GEN | A01, GEN ALL on every track | | 108.4 / 48.8 (9 overruns) | |

The unit column is v0.9.0's first BENCH (cl6x, 8 bars, Enaga 0.6.0; W145 sets the next run beside
it). The emulator column is owed: CI's Unit model job run by hand on `v0.9.0` with `unit_bars` 8
gives the cl6x emulator figures in its log (below, "The unit model"). The per-PR scenario plays
one bar a case to stay near `scenario_stack`'s length; its figures are a check that BENCH works,
not the emulator column. A mean of 41-52% on the unit against 18-22% in the emulator, and peaks
over 100% where the emulator reads 35%, are what the unit model below sets out to explain.

### Profiles from the unit (tools/profile_unit.sh)

`tools/profile_unit.sh --label CASE` samples the unit's CPU by function (docs/HANDOFF.md,
"Profiling on the unit"): the unit-side counterpart of `tools/profile_guest.py`. Set against the
emulator's profile of the same music, a function whose share grows on the unit is paying for the
caches. No unit run yet (W140).

### The unit model (2026-12-09, emulator with a cache model, fitted on v0.9.0's BENCH)

The emulator charges nothing for memory. `tools/emulator/unit-model.patch` gives its cache
observer an L1P (32 KiB, direct-mapped, 32-byte lines) beside the L1D and L2 it already modelled,
a record per audio block (from `audio_isr` to its `account()`, the main loop's stretch before it
kept apart), the misses on lines the other context evicted, and a class of code whose cycles are
counted apart (what cl6x builds). `tools/fetch_emulator.sh --unit-model` makes that emulator in
`third_party/smpltrek-re-unit`, and `tools/unit_predict.sh` runs BENCH in it, as
`tests/scenario_bench.sh` does, and prices every block:

    unit block = emulator block + 5 a sequential L1P miss + 12 a branch L1P miss
                 + 10 an L1D read miss + 1.5 an L1D write miss + 250 an L2 miss (code or data)

in cycles. The L1 costs are held at values inside the C674x cache guide's ranges (SPRUG82); the
DDR2 line, 250 cycles, is the one number fitted. On a GCC build the emulator cycles spent in the
code cl6x builds on the unit (`*.ti.c`, Enaga's DSP library: 30-42% of the block in BENCH's cases)
are divided by a loop ratio, 2.6, to stand in for the cl6x build; on a cl6x build they stand.

**The fit**: the unit's v0.9.0 BENCH against the model on `d46c758` (v0.9.0's code), GCC-only, 8
bars, the case windows BENCH measures. The L2 line alone fits best at 235 cycles on these data
(`--fit`); 250 stays, the figure the team's wider search settled on.

| case | unit peak / mean | predicted peak / p99 / mean | stall a block: code / data / main-evicted (points) |
| --- | --- | --- | --- |
| A01 | 85.8 / 41.4 | 87.4 / 62.3 / 41.1 | 13.8 / 8.4 / 6.8 |
| A04 | 87.3 / 42.9 | 88.2 / 63.7 / 42.4 | 14.4 / 8.2 / 6.7 |
| A05 | 76.9 / 41.6 | 90.3 / 58.9 / 42.6 | 12.6 / 7.5 / 5.8 |
| AMB | 101.3 / 52.3 | 107.9 / 74.6 / 48.8 | 14.9 / 12.7 / 7.8 |
| GEN | 108.4 / 48.8 | 115.1 / 78.0 / 48.3 | 16.2 / 10.6 / 7.6 |

The rms error is 1.7 points on the means and 7.4 on the peaks (A05's peak 13 points high). The
stall is about 22 points of a 41% A01: code fetched from L2 and DDR (the audio path runs about
68 KiB of code a block through a 32 KiB L1P, "The main loop" above) more than data. "Main-evicted"
is the part of the stall on lines the main loop pushed out since the audio path last used them:
about 7 points, 30% of the stall.

**What it cannot say yet:**

- **GCC standing in for cl6x.** Every figure above is a GCC build with one ratio for the cl6x
  code. cl6x's code is smaller and laid out differently, so its L1P and L2 misses are not GCC's.
  The fit on CI's cl6x run (below, "The fit on cl6x") agrees: 245 cycles against this fit's 250.
- **Five data points, one free number.** The L2 cost and the loop ratio trade against each
  other: with both free a GCC run fits a ratio of 1.8 as readily as 2.6. So the ratio is to be
  measured (a cl6x and a GCC run of one commit; both runs print the cl6x code's own cycles), not
  fitted.
- **One DDR cost.** No DDR2 page or bank effects, no write buffer, no EDMA or bus contention, no
  difference between a code and a data line. Write-backs are priced at 0.
- **Peaks are single blocks.** A predicted peak moves with where the case's busiest block falls,
  as the scenarios' peaks do; trust means first, p99 next, peaks least. A 1-bar run (CI's) sees an
  eighth of the blocks BENCH's 8 bars do, so its peaks read lower than BENCH's.

**#366, the main loop's sweep every 4 ms** (and three bit-exact audio-path cuts), predicted, GCC-only,
the same penalties; before is `d46c758` (`main`, v0.9.0), after the PR's head:

| 8 bars | unit mean | unit p99 | unit peak | emulator mean | stall | main-evicted (of the stall) |
| --- | --- | --- | --- | --- | --- | --- |
| A01 | 41.1 -> **36.9** | 62.3 -> 58.4 | 87.4 -> 83.7 | 18.8 -> 18.2 | 22.3 -> 18.6 | 6.8 -> 4.8 (30% -> 26%) |
| A04 | 42.4 -> **38.4** | 63.7 -> 59.9 | 88.2 -> 86.7 | 19.8 -> 19.2 | 22.6 -> 19.2 | 6.7 -> 4.7 (30% -> 25%) |
| A05 | 42.6 -> **39.5** | 58.9 -> 55.4 | 90.3 -> 88.9 | 22.5 -> 22.0 | 20.1 -> 17.5 | 5.8 -> 4.1 (29% -> 23%) |
| AMB | 48.8 -> **44.3** | 74.6 -> 68.6 | 107.9 -> 106.7 | 21.2 -> 20.6 | 27.6 -> 23.6 | 7.8 -> 5.4 (28% -> 23%) |
| GEN | 48.3 -> **43.5** | 78.0 -> 72.1 | 115.1 -> 102.9 | 21.4 -> 20.9 | 26.8 -> 22.6 | 7.6 -> 5.4 (28% -> 24%) |

One bar a case (CI's length) moves the means by the same 3-5 points (A01 41.1 -> 36.9; GEN, whose
first measured bar is its heaviest, 59.8 -> 54.3) and the peaks by 4-10.

The emulator's own audio cycles fall 0.5-0.6 points of mean (the three cuts); the predicted unit
mean falls 3-5 points, the rest of it in the stall: a light pass of the main loop fetches 16 KiB of
code where it fetched 26 KiB, so the audio path finds more of its own lines still in L1P and L2.
The main-evicted part falls by 2 points a case, and the stall by 3-4: lines the main loop no
longer brings in are also lines it no longer pushes the audio path's out of L2 with. Peaks move
less and unevenly (one block each). W145's BENCH on the unit is the check.

**In CI** (the Scenarios workflow, job "Unit model (cl6x, report only)"): on every run that runs
scenarios, the cl6x build, the patched emulator and BENCH one bar a case under the model; the
predicted unit peak, p99 and mean per case go to the job summary, and `unit-model.json`,
`unit-model.log` and `unit-model.pickle` (every block's counts) to an artifact. It is
`continue-on-error` and outside the Scenarios check. Expected 10-15 minutes on a runner, not yet
timed there: the toolchains and caches as the scenario shards, the patched emulator core compiled
(30 s here), the build mostly from `main`'s cl6x cache, and the run interpreted, since the cache
model sees every fetch (1 bar: 3.5-4 minutes GCC-only in a 4-core cloud session shared with four
other runs; a cl6x build runs the same guest cycles). When an emulator pin move breaks the patch,
`fetch_emulator.sh --unit-model` exits 3, the summary shows git's reason and the job says SKIP:
refresh the patch against the new pin (apply it by hand, fix the rejects, `git diff >
tools/emulator/unit-model.patch` from `third_party/smpltrek-re-unit`).

**The fit on cl6x** (2026-12-09, CI's manual run with `unit_ref=v0.9.0`, 8 bars a case): v0.9.0's
own `core/`, `dsp/` and `app/` built with cl6x and priced with the penalties above, against the
unit's readings of that build, and the PR's head (`a3539520`, L2 HOLD APP) the same way. Unit
peak / p99 / mean:

| case | unit, v0.9.0 | model, v0.9.0 | model, the PR | stall (code / data), v0.9.0 -> the PR |
| --- | --- | --- | --- | --- |
| A01 | 85.8 / - / 41.4 | 93.1 / 61.7 / 38.7 | **66.8 / 39.6 / 25.0** | 14.3 / 8.0 -> 5.4 / 4.0 |
| A04 | 87.3 / - / 42.9 | 91.3 / 62.8 / 39.9 | **68.7 / 40.7 / 26.3** | 14.7 / 7.9 -> 5.6 / 4.2 |
| A05 | 76.9 / - / 41.6 | 81.3 / 54.5 / 37.7 | **57.3 / 37.3 / 28.7** | 10.9 / 7.0 -> 6.0 / 3.7 |
| AMB | 101.3 / - / 52.3 | 106.8 / 76.1 / 50.1 | **76.9 / 46.9 / 30.4** | 20.3 / 12.5 -> 7.5 / 5.6 |
| GEN | 108.4 / - / 48.8 | 111.9 / 79.1 / 46.2 | **81.5 / 51.0 / 30.1** | 17.4 / 10.2 -> 7.1 / 5.0 |

On cl6x the model reads every mean 2.2-3.9 points under the unit and every peak 3.5-7.3 over it;
the L2 cost that fits best is 245 cycles (rms 3.3 points on means, 3.9 on peaks), so 250 stays.
The GCC fit's loop ratio of 2.6 did not matter in the end: the code cl6x builds is 6.6-9.1 points
of a cl6x block, and the stall is what moves. Through the model the PR takes 9-20 points off the
means (AMB most), 17-29 off the p99s and 23-30 off the peaks; the stall falls by about 60%, the
emulator's own cycles by under a point. Read with the model's own offsets, the unit should show
means near 27-34% and peaks near 50-80%, every case under 100. The main loop's own time on the
unit rises from about 16% to 20% of a block (L2 frozen), which it has room for. To run it again:

    gh workflow run scenarios.yml --ref <branch> -f unit_ref=v0.9.0 -f unit_bars=8

runs no scenarios: the unit-model job BENCHes the branch, then the tag's own `core/`, `dsp/` and
`app/` with the branch's tools (linked as Enaga links, `STRATA_HOT_TEXT=off`), fits the L2 cost to
the unit's v0.9.0 readings (`UNIT_V090`), and prints the branch priced with it (`UNIT FITTED`
lines, the job summary's last table). About 45 minutes at 8 bars, 15 at 1.

**Re-fitting, with each BENCH from the unit:**

1. On the unit, BENCH (SETUP, OK twice, 8 bars) on a cl6x build of commit X; `BENCH.TXT` into the
   thread and its figures into the unit column of the BENCH table above.
2. Run the Scenarios workflow by hand on X with `unit_bars` 8 (`gh workflow run scenarios.yml
   --ref <branch or tag> -f unit_bars=8`; about an hour) and download its `unit-model` artifact.
3. `python3 -B tools/unit_predict.py --load unit-model.pickle --unit BENCH.TXT --fit` prints the
   L2 cost that fits and the rms error on means and peaks; `--load A --unit A.TXT --load B --unit
   B.TXT` fits several runs together, which is the point: each new BENCH is another five cases.
4. Put the cost in `PENALTY` (`tools/unit_predict.py`), and this section's table and errors with
   the date, the commits and the compiler. The loop ratio matters only to GCC-only runs (a cloud
   session): the cl6x code's cycles in a GCC run over those in a cl6x run of the same commit.

**Next, designed and not enforced: unit baselines.** Once two unit runs agree with the cl6x fit
within its error, `tests/unit_baselines.txt` keeps the predicted figures of CI's cl6x job, one row
a case (`case mean p99 peak`), taken from the job's JSON as `tools/load_baseline.py update` takes
scenario peaks, and the job becomes a check: a predicted mean more than 1 point up, or a p99 more
than 2, fails; peaks are reported only. A file of its own rather than a column of
`tests/load_baselines.txt`, whose rows are scenario peaks, one per compiler: the model gives three
figures per case for one compiler, and its runs and its tolerance are not the scenarios'.

### HALL's lines and the cache (2026-12-01, unit report and a cache model)

On the unit, switching send B to HALL with VA POLY pads playing added **about 40 points** to the
load (Roland, 2026-12-01), where the emulator prices the whole HALL at 4-5 points (15% of
`scenario_ambient`'s samples, "Where the worst case goes"). The difference is the cache, which the
emulator does not model. The HALL's eight lines were one array of eight 16,384-frame rings, so
each started exactly 64 KiB after the last. The eight are written at the same frame, and 64 KiB is
one way of the C674x's L2 (256 KiB, 4 ways, 128-byte lines; Enaga sets it all cache), so all
eight write heads fell in **one L2 set** with four ways: every store evicted a line another
write head was about to use, and missed. Each miss is a 128-byte fill from DDR and a dirty
write-back.

`tools/cache_model.py` replays the HALL's accesses in `strata_hall_passes`' order through a model
of L1D (32 KiB, 2 ways, 64-byte lines, read-allocate) and L2 (as above), LRU, at SIZ 1.2:

| Line stride | L2 misses a frame | Write-backs a frame |
| --- | --- | --- |
| 16,384 frames (64 KiB, before) | 8.48 | 8.21 |
| 17,440 frames (`STRATA_HALL_STRIDE`, after) | **0.53** | **0.25** |

About 16 DDR round trips a frame before, 0.8 after: at 48 kHz and a guessed 100-200 cycles each,
before is 21-41% of the 372 MHz core, which fits the unit's report. Each line now starts 1,056
frames (33 L2 lines) further on, so the eight write heads sit in eight L2 sets and eight L1D
sets (`ambientloops_the_hall_lines_write_heads_fall_in_different_cache_sets`). The audio is bit
for bit the same: only addresses changed. Memory: +33 KiB. The emulator's figures do not move,
which is why no scenario can show this; the unit check is W131 in docs/UNIT_CHECKLIST.md.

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

### The whole engine through the cache model (2026-12-02, cachegrind, not the unit)

HALL's 40 points on the unit came from a layout the emulator cannot see, so every buffer the
audio path touches was checked for the same thing. `tools/cache_probe.py` runs the host engine
(`host/cacheprobe.cpp`, with Enaga's heap layout: an 8-byte header a block, allocated in init's
order) under Valgrind's cachegrind with the unit's geometry (L1D 32 KiB, 2 ways, 64-byte lines;
L2 256 KiB, 4 ways, 128-byte lines) and prints each function's L2 misses a frame, init's taken
out by subtracting a 2-bar run from a 6-bar one. Each L2 miss is a DDR round trip on the unit; at
a guessed 100-200 cycles, one miss a frame is 1.3-2.6 points. Cachegrind allocates L1D on a write
where the C674x does not and counts no write-backs, so the figures say where the misses are and
roughly how many, not cycles.

| L2 misses a frame | main (`e473760`) | with #327's HALL stride |
| --- | --- | --- |
| A01, classic sends | 0.90 | 0.97 |
| A01, LONG + HALL | **9.62** (`strata_hall_passes` 8.61) | **1.98** (`strata_hall_passes` 0.76) |
| A04, classic sends, stress | 2.29 | 2.34 |
| A04, LONG + HALL, stress | **11.14** (`strata_hall_passes` 8.75) | **3.43** (`strata_hall_passes` 0.88) |

Stress is FM4, WAVE POLY and VA POLY on tracks 5-7 and WID, CHO and SLP on every track. The
probe finds the HALL problem on its own, at the 8.5 misses a frame `tools/cache_model.py` gives,
and finds no second one: with #327, no function goes past 0.9 misses a frame. CI runs it on every
PR with `--fail-above 2` (the `cache-probe` job): no function may pass 2 L2 misses a frame. Built
with the old stride, the job fails on `strata_hall_passes` at 8.61 and 8.75 (checked 2026-12-02).
What is left is the
rings being streamed, which their size makes inherent: HALL 0.76-0.88 (eight lines read and
written), LONG 0.51-0.63, the eight tracks' SLAP and WID lines 0.86 with SLP on all eight
(`enaga_delay_read` and `_write_block`), the classic reverb 0.27-0.50 (its 100 KiB of lines do not
stay in L2 against everything else a block touches), the classic delay 0.15, and BEAT REPEAT's
ring 0.064, written every block so a repeat has the past to play. No loop interleaves more streams
in one cache set than the set has ways: every effect but HALL works a line at a time
(`enaga_delay_read`, `reverb_chunk`), the voices and grains read one source each, and LONG's left
and right rings sit 18,568 bytes apart modulo a 64 KiB way.

One cost showed only as a burst: when a track's SLAP tail was over, `InsertChain::clear_slap_step`
zeroed the 128 KiB line 4,096 floats a block for eight blocks, stores into lines no cache held. The
unit model put it at about 10 points a track in each of those blocks, where the emulator saw 1; the
line is now let go instead of cleared (below, "SLAP tails that end together").

Not data: the denormals cost nothing on the unit (the C674x takes a denormal operand as zero and
flushes a denormal result, with no stall); Enaga marks all of DDR cacheable and STRATA uses no
uncached or on-chip memory; the largest table read per sample is FM4's 4 KiB sine and WAVE's mip
levels at 2 KiB, so no table walk outruns L1D. Code is the part the probe cannot judge: its I1
figures are for x86 code. L1P is 32 KiB direct-mapped, so two functions 32 KiB apart that call
each other in a loop would evict each other on every call; that depends on the device link, and a
map of the cl6x build (`tic6x-elf-nm --size-sort` on the ELF) is the way to check it.

### The synthesis review's taste calls, #307 (2026-11-30, emulator, Enaga v0.4.0)

VA MONO's saturating filter, HAT's band-limited squares and SNARE's snap, on the branch at
`c3cc0e8` against `main` at `e392d2d` in the same session (`-j 2`, one emulator slot). With cl6x
all 19 scenarios pass and the three changes together cost **0.55 to 0.82 points**; the worst case
is `stack` at **46.93%**.

| Scenario | cl6x, main | cl6x, branch | GCC-only, main | GCC-only, branch |
| --- | --- | --- | --- | --- |
| stack | 46.38% | 46.93% | 82.65% | 89.76% |
| genload | 34.33% | 35.08% | 66.36% | 68.73% |
| factory | 29.21% | 30.03% | 56.88% | 58.84% |
| osc | 29.02% | 29.83% | 56.69% | 58.65% |

`stack` with cl6x: mean 36.04% to 36.84%, p99 41.51% to 42.08%. `genload`: mean 20.92% to
21.48%, p99 29.75% to 30.55%. The other scenarios on the branch, cl6x / GCC-only: energy
37.77 / 72.51, varispeed 36.26 / 68.80, gen 32.51 / 64.68, wave 32.38 / 65.53, fm 31.82 / 62.56,
width 31.57 / 64.43, cym 31.19 / 59.94, grain 31.18 / 64.77, drumbus 31.06 / 59.52, ambient
30.58 / 68.03, wavescan 30.29 / 58.37, visuals 30.03 / 59.30, usersounds 29.92 / 58.40, asr
29.83 / 58.65, m0 7.22 / 11.67.

GCC-only, which is not what ships, pays about 2 points for the same code, and in `stack` that
takes the peak past the CPU guard's second level: the guard sheds load, ENERGY stops at +62 and
VariSpeed at +11.8, and the scenario's two checks on them fail where `main` passes. The other
seven GCC-only failures (ambient, energy, fm, gen, grain, wave, width) fail on `main` too.

After this run the hat loop was changed to fold each phase once a sample instead of twice
(the same samples, bit for bit); that has not been measured on the device.

### The synthesis review pass, #303 (2026-11-30, emulator, Enaga v0.4.0)

`main` at `9abb799`: key tracking on the POLY pair's filter, FM4's two-sample feedback and its
velocity to level, KICK TAPS' phase reset. The scenarios `--changed` picks for those files, plus
`stack` and `varispeed` as the worst cases, at `-j 2` on one emulator slot. cl6x built all 19 loop
files clean. **Worst case with cl6x: 47.74% (`stack`)**, against 46.75% at v0.7.0 and 47.99% on
the full pass of 2026-11-30 (`3db9456`). Every scenario passes with cl6x.

| Scenario | cl6x | GCC-only | v0.7.0, cl6x / GCC-only |
| --- | --- | --- | --- |
| stack | 47.74% | 82.78% | 46.75 / 83.26 |
| energy | 37.56% | 70.08% | 38.99 / 74.95 |
| genload | 35.50% | 66.98% | 34.48 / 67.15 |
| varispeed | 35.15% | 69.34% | 37.74 / 69.46 |
| wave | 32.21% | 63.26% | |
| fm | 31.05% | 60.18% | 29.57 / 59.19 |
| width | 30.97% | 63.01% | |
| grain | 30.36% | 63.34% | 29.07 / 62.79 |
| ambient | 30.00% | 66.63% | 30.10 / 66.03 |
| wavescan | 30.00% | 56.50% | |
| visuals | 29.71% | 57.38% | |
| drumbus | 29.65% | 59.43% | 30.05 / 60.08 |
| factory, asr, osc | 29.01-29.20% | 56.23-56.42% | 27.71 / 56.06 |
| m0 | 7.22% | 11.60% | 7.15 / 11.60 |

`stack` with cl6x: mean 36.02%, p99 41.43%. `genload`: mean 21.71%, p99 30.58%.

What this does and does not show. `fm` is +1.5 points with cl6x and the factory beat +1.3 to
+1.5, but the comparison is against v0.7.0, and the merges between it and #303 are in that
difference too: `main` just before #303 was not run in the same session, so the PR's own cost is
not separated. FM4's feedback path is the one change here inside a loop-carried chain (one add
between a sample's sine and the next), and `fm` is where a cost would show.

GCC-only, which is not what ships: `fm` crosses its target line for the first time (59.19% to
60.18%); `energy`, `ambient` and `grain` were over it at v0.7.0; `drumbus` is back under.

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

### The techno shaping: CLP, MNO, RDR and RLP (2026-11-29, emulator, Enaga v0.4.0)

Four stages, each bypassed outright at 0 (one compare a block). cl6x's own report
(`tools/ti_loops.py`) for their loops, per frame:

| Loop (`dsp/masterloops.ti.c`) | Runs | cl6x cycles a frame | Points a block (64 frames of 496,000 cycles) |
| --- | --- | --- | --- |
| `strata_master_clip` (CLP, both channels, ADAA) | every block with CLP up | 23 | 0.30 |
| `strata_master_mono_low` (MNO, two SVF high-passes on the side) | every block with MNO up | 21 | 0.27 |
| `strata_return_drive` + the 24 dB cascade (RDR RLP) | while the reverb runs, with either up | 4 + 21 x 2 | 0.59 |

So about 1.2 points with cl6x with all four up and the reverb running, the estimate the plan
made (0.3 + 0 + 0.3) low by MNO's and the low-pass's recurrences.

The scenario figures cannot resolve that: `tests/scenario_shaping.sh` (the factory beat, MIXER
RUMBLE and CLIP, all four turned up) read **24.27%** cl6x, and the same build with the four
stages forced off, same keys and turns, read **26.96%**: the single worst block of a run moves by
more than the stages cost. `factory` reads 23.93% cl6x / 45.61% GCC-only on the same tree. The
same effect explains `factory`'s +0.46 after the TAIL rewrite (ef9b116, 24.34% against 23.88% at
88953ce): guest profiles of the two builds give every function, the kick's included, the same
share of the samples. A mean load per run from the emulator would settle such questions; its
report has only the peak.

### A01's sounds re-voiced (2026-11-29, emulator, Enaga v0.4.0)

The preset review moved the factory kit: PNCH on the kick, the CLAP page's HUM, TON's chain filter
on the bass and the chord, FDE and drive on the bass, drive on every chord voice (STAB's sub gone).
No DSP changed. Measured on `main` at f3e8d87 against the branch:

| Scenario, peak load | cl6x, main | cl6x, re-voiced | GCC-only, main | GCC-only, re-voiced |
| --- | --- | --- | --- | --- |
| `factory` | 24.43% | 24.90% | 46.08% | 47.69% |
| `sounds` | 24.43% | 24.44% | 46.39% | 46.75% |

+0.47 points with cl6x on A01, most of it the chord's per-voice drive and the two TON filters.

### The demo projects reworked (2026-11-29, emulator, Enaga v0.4.0)

No DSP changed: the factory project and the starter projects turn on stages that were already
measured (CLP, MNO, the drum bus with OTT, WID on mono tracks). The factory master has PSH 40,
CLP 16, MNO 60, DRV 24, GLU 40, OTT 20, and WID on both hats and the rim. Measured in one session,
`main` at c191053 (a detached worktree) against the branch:

| Scenario, peak load | cl6x, main | cl6x, reworked | GCC-only, main | GCC-only, reworked |
| --- | --- | --- | --- | --- |
| `factory` | 24.90% | 27.71% | 47.69% | 56.06% |
| `m3` | 23.48% | 26.86% | | |

+2.8 points with cl6x on A01, about what the stages' own figures add up to (CLP 0.30, MNO 0.27,
OTT 0.3, the drum bus's DRV and GLU, three WID tracks at 0.32): inside the 15-28% asked of A01,
near its top. GCC-only grows more (+8.4), as the stages' loops are cl6x's best case. If A01
needs the room back, the rim's WID and OTT are the cheapest to drop (about 0.6 points together).

The starter projects, A05 for 8 s (`tools/showcases/runtest.sh`'s route), the files on `main`
against the regenerated ones, cl6x:

| Project | main | reworked |
| --- | --- | --- |
| TECHNO | 28.81% | 32.89% |
| DEEP | 42.82% | 46.77% |
| DRIFT (MNO and one WID only) | 41.92% | 43.42% |
| CHAOS | 37.85% | 40.73% |
| DUB, ELECTRO, BREAKS, SMASH, NIGHT, STEEL | | 30.81, 30.02, 31.69, 34.52, 37.32, 33.88% |

DEEP is the heaviest at 46.8% (the unit reads 1.2-1.8x: the CPU guard may shed POLY voices
there, as before).

### KICK's TAPS (2026-11-29, emulator, Enaga v0.4.0)

One loop a block per kick track while a roll rings, `strata_kick_taps`: 11 cycles a frame with
cl6x (`tools/ti_loops.py`), **about 0.14 points a kick track**, nothing once the ghosts are under
-60 dB or with TAP at 0. No preset uses it, so no scenario's figure moves.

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

### FM4's WAV (2026-11-30)

WAV changes which table operators 2 and 4 read: `strata_fm_add` and `strata_fm_add_free` take a
second table pointer and are otherwise the loops they were, and the choice of table is made at
control rate. No cost is expected. `scenario_fmwave` is `scenario_fm` with WAV on DBL.
Measured at 53eca01 (emulator, Enaga v0.4.0, 87 scenarios): **nothing**. cl6x compiles
`fmloops.ti.c` without a remark.

| Scenario, peak | cl6x | GCC-only |
|---|---|---|
| `fm` (WAV on SIN) | 29.65% | 61.65% |
| `fmwave` (WAV on DBL) | 29.65% | 61.65% |
| `stack` | 42.22% | 83.44% |
| `genall` (the worst case with cl6x) | 43.49% | 76.47% |
| `genload` | 33.54% | 67.07% |

cl6x: 86 of 87 pass; the one failure is `prep_slice`'s log check, which still expects CLR to
remove a slice point (push B since #310; the scenario follows in #315), not a load. GCC-only: 67 of 87; `fm` and `fmwave` are
over their 60% line there, as `fm` was before.

### FM4's ACC (2026-11-30)

One multiply a voice a control slice, on accented notes' index: no loop changes. Measured at
2548577 with cl6x: `fm` 29.71% (29.65% before). `fmwave`, which turns ACC up 60 clicks while the
beat plays, peaks at 30.90% (29.65% before it turned the knob): the 1.25 points are taken to be
the knob's turns, each a new `FmSettings::make`, as on any FM4 knob, and not ACC at rest. Not
separated by a run with ACC set and left.

### PERC's NOIS (2026-11-30)

The noise layer is, a sounding voice, a block of `enaga_noise_add`, one envelope render, one
`strata_svf_inplace` and two multiply-adds, and only while NSE is above 0; PERC has two voices.
`scenario_nois` is the default beat with track 4's NSE and NDC turned up, against `scenario_m7`.
Measured at 53eca01 (emulator, Enaga v0.4.0): **1.0 point with cl6x**, 1.6 GCC-only, as HAT's
CYM tail, the same kind of work.

| Scenario, peak | cl6x | GCC-only |
|---|---|---|
| `m7` (the default beat) | 27.90% | 57.37% |
| `nois` (the same, the rim's NSE and NDC up) | 28.91% | 58.94% |

### SNARE's CLAP and HAT's CYM (2026-11-29, emulator, Enaga v0.4.0)

CLAP costs nothing measurable: HUM draws one random number a burst and VBR moves the noise band's
cutoff once a voice a block. CYM's tail runs per voice while TLV is up: a copy of the metallic
source, a high-pass (21 cycles a frame with cl6x, its recurrence), an envelope and a mix, about
**28 cycles a frame a voice**. The real cost is that a long tail keeps the voice sounding: a closed
hat on 16ths with a 1.3 s tail has both its voices busy all the time, where a short hat idles
between hits. Once a voice's ping is spent its filters are skipped, so a voice under a tail costs
the squares (7) and the tail (28). Worst case, both voices on: **about 1.0-1.4 points** for that
track by the loop figures.

| Scenario, peak | cl6x | GCC-only |
| --- | --- | --- |
| `cym` (default beat, track 3's closed hat with TLV and TDC at about 60) | 27.52% | 48.50% |
| `m7` (the same beat, no tail) | 24.42% | 45.74% |

The peak difference (+3.1 cl6x) is larger than the loop figures and includes the worst block's
noise; `cym` also runs 1.5 times as many blocks as `m7`. The unit's MAX on W90 settles it.

### SLAP, a track's own echo (2026-11-29, emulator, Enaga v0.4.0)

SLAP runs in a track's chain after the lo-fi while its level is up, and on after the track's last
note until its echoes reach -60 dB (`InsertChain::tail`); off, it costs one compare. Per frame with
cl6x (`tools/ti_loops.py`), once the time has settled: the line's block read and write about 3, the
band-pass in the loop 21 (its recurrence), the mix and feedback (`strata_slap_mix`) 4: **about 28
cycles a frame, 0.36 points per track with SLAP on**. While the time glides (a tempo or division
change) `strata_slap_glide` (12) and the interpolated read add about 16. Each track's line is
0.66 s, 128 KiB, so the eight take 1 MiB of the heap's spare at init (`tests/test_memory.cpp`).

| Scenario, peak | cl6x | GCC-only |
| --- | --- | --- |
| `slap` (default beat, the kick's SLAP on at 1/8T) | 24.47% | 46.55% |
| `m7` (the same beat, dry) | 24.07% | 45.74% |

The peaks were taken before the settled-time read replaced the glide on every block; the
difference is inside their noise either way.

### SLAP tails that end together (2026-12-11, unit model, GCC-only)

Until 9ce3559 a SLAP tail that ended cleared the track's 128 KiB line, 16 KiB a block for eight
blocks. `tests/scenario_slap_stop.sh` (SLAP on tracks 1-4 of the default beat, then STOP) was run
in the unit model twice, with `clear_slap_step`'s loop put back for the "before" build and
without it (17b8c8c), from 1.6 G cycles to the end, every block priced as `tools/unit_predict.py`
prices BENCH's. Three tails ended in the run (at 2.11, 2.25 and 2.33 G cycles, a track each; the
fourth's ended outside the measured stretch or left nothing to clear), each an eight-block group:

| A clear block, against the same block without it | before | after |
| --- | --- | --- |
| L2 store misses (128-byte lines from DDR) | +127 | 0 |
| L2 write-backs (not priced in the fit) | +80 | 0 |
| Emulator cycles | +0.95 points | 0 |
| Unit model | **+9.9 points mean, 13.9 max** | 0 |
| Unit model with a write-back at 250 cycles | +13.9 mean, 17.9 max | 0 |

So a track's clear cost about 10 points for 11 ms on the unit, two to three times the guess of
4-6 and ten times what the emulator sees; tracks whose tails end within eight blocks of each other
add theirs up. In this run the tails ended apart and the blocks after STOP stayed light, so the
peak after STOP is the STOP block itself in both builds (61.5 before, 59.9 after; GCC-only, the
cl6x code at 1/2.6), and without the clear no block after a tail ends takes more than the playing
beat's misses. The emulator's own peak, 58.40% GCC-only, is the run's boot and beat.

What is left of the let-go is `strata_slap_fresh`, the mask on the taps that reach back past what
was written since: a compare a frame on one track, an estimated 0.03 points (not measured). The
settled read runs it only until the frames written pass the delay (a 1/16 echo at 120 BPM: 0.13
s), not until the whole line is written through (0.68 s).

### Width on mono tracks (2026-11-29, emulator, Enaga v0.4.0)

WID on a mono track runs one more stage in its chain, after the duck: a copy of the block through
a 12 dB high-pass at 150 Hz, the 12 ms delay line's block read and write, and the pan's add with a
side term (`strata_ramp_width_add`) in place of Enaga's. Per frame with cl6x (`tools/ti_loops.py`):
the high-pass 21 (its recurrence), the add 4 against the plain add's 4, the copy and the line about
3: **about 25 cycles a frame, 0.32 points per wide track**, nothing at WID 0 (one compare). The
side's split is the largest part; a one-pole (13) would halve it at the price of more low end in
the side.

| Scenario, peak | cl6x | GCC-only |
| --- | --- | --- |
| `width --mono` (default beat, tracks 1-4 at WID 48) | 24.85% | 47.42% |
| `m7` (the same beat, all mono) | 24.07% | 45.74% |

Four wide drum tracks are about 1.3 points by the loop figures; the peaks differ by less than
their worst-block noise (2-3 points, "The techno shaping" below). `m7` fails its page checks on
`main` since the RUMBLE, CLIP and DRUMS pages (#272, #273) moved ROUTE out of its walk; its load
figure stands.

### Everything turned up (2026-11-28, emulator, Enaga v0.4.0)

The features of 2026-11-28, measured together for the first time (review M4). `scenario_stack`
builds `genload`'s generated parts on all eight tracks, then turns everything a jam can turn up:
the line input strip on, REL ALL +64, LEN ALL up, ENERGY +64, VariSpeed +12.0 (260 BPM, so
twice the triggers and SAMPLE and GRAIN reading twice as fast), TRANSPOSE +3 and JAM REC running,
with PERFORM on screen, then reads every block for 3 s. Measured at `af72cfa` on Roland's PC, both
compilers, no overruns; `genload` and `m7` from the same run for comparison.

| | cl6x | GCC-only |
| --- | --- | --- |
| `m7` (the factory beat) | 24.28% | 45.54% |
| `genload` (generated parts alone) | 35.40% | 64.41% |
| **`stack` peak** | **45.57%** | **80.07%** |
| `stack` mean / p99 of 2,250 blocks | 36.17% / 41.99% | 69.15% / 75.33% |
| CPU guard | stayed at 0 | rose to 1 |

**Under the 60% target with cl6x, by 14 points**, so no guard or cut is needed for the build that
ships. The stack costs about 10 points over `genload` with cl6x (the sum of the single-feature
deltas, ENERGY +9.7, VariSpeed +8, JAM REC +1.8, overestimated it at about 50%: VariSpeed and
ENERGY overlap, since both cost voice starts and the generated parts already fill most steps).
GCC-only it reads 80%, well over target, and the CPU guard rises to level 1 as designed; that
build is not what ships and the scenario does not fail on its load.

The unit question stays open: on dense parts the unit has read 2.0-2.4x the emulator's top line
(see "GENERATE on every track"). Applied to 36% mean that would be 72-87% on the unit, where the
CPU guard (`core/cpuguard.hpp`, 70% over 85 ms) would act. UNIT_CHECKLIST W82 asks for the unit's
MAX in this state. If it is too high, the first cut is the hats' ENERGY appetite (`kFill` in
core/energy.cpp), as the ENERGY entry below says.

Over the generated parts, quick encoder turns lose some detents in the emulator (about 1 in 6
on C, 1 in 20 on VALUE, more GCC-only): the main loop gets less time between audio blocks, and a
12 ms detent's pin phases are missed. The scenario turns each knob past its end, where it holds.
The unit's encoder at this load is a W82 question too. Image with cl6x: payload 1,833,672 bytes,
bss 1,684,400 (GCC-only payload 1,802,056).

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

### USB OUT 1-8 (2026-12-04, emulator, Enaga v0.5.0, GCC-only)

USB's Out 1-8 (docs/DESIGN_NOTES.md, "USB OUT 1-8"). `scenario_usbstems` plays the factory beat
for two bars with the emulator's USB host attached but not recording, then two bars with it
recording the Multitrack device, the peak reset before each window. Builds that leave out
STRATA's part split the rise:

| two bars of the factory beat | cl6x | GCC-only |
| --- | --- | --- |
| nobody recording | owed | 57.57% |
| Multitrack recorded, STRATA sending nothing (Enaga's ring and USB interrupt alone) | owed | 58.84% (+1.25) |
| Multitrack recorded, stem planes on, nothing sent | owed | 60.37% (+2.84) |
| Multitrack recorded, Out 1-8 sent (`usbstems`, as shipped) | owed | **61.34%** (+3.78) |

So STRATA's own share is about 2.5 points GCC-only: the stem planes (two passes a track) and
Enaga's copy of each track's block, the interleave folded into the bus add. Enaga's block into its
USB ring peaks at 0.64% and its USB interrupt runs about 16,000 times a second (1 us each), some
of which lands inside audio blocks. The "nobody recording" figure moves about 0.4 between builds
of the same source, and the middle two rows come from the first version, which also kept the
returns' plane and interleaved in a pass of its own (61.82% as a whole). The cl6x figures come from Roland's PC; the unit's from W132.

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

### Stereo width, WID (2026-11-27, emulator)

A POLY track with WID up renders in stereo (core/width.hpp): each voice into its own block and out
to both sides at its place, then the insert chain on both sides (`InsertChain::process_pair`).
`scenario_width` plays the default beat and pushes track 7, the VA POLY chords, to unison (96);
`--spread` stops at the spread (48). `scenario_m7` is the same beat all mono.

| | m7 (mono) | spread 48 | unison 96 |
| --- | --- | --- | --- |
| cl6x | 22.91% | 22.91% (+0.00) | 26.10% (**+3.19**) |
| GCC only | 44.83% | 45.70% (+0.87) | 50.73% (+5.90) |

Spread is the panning and the second chain alone: under the peak's resolution with cl6x (the
chord track's TON is flat, so its chain is the duck, the pan and the sends). Unison is the voices
it adds: the factory chords are three notes, so six voices instead of three, about a point each
with cl6x. Its ceiling is the shared budget: unison counts two voices a note against the 12
(`engine_unison_notes_count_two_voices_...`), so the worst case does not grow, a busy track only
loses notes sooner. All 50 scenarios pass with cl6x with it on top of the chorus (2026-11-27);
worst 34.20%, `genload`.

**GRAIN (2026-11-30).** A GRAIN track's WID pans each grain at its onset and renders the cloud
as a pair (`strata_grain_add_mono_pair`: one more multiply-add a sample a grain) into the stereo
chain. `scenario_grainwide` is `scenario_grain` (SHIMMR on track 8) with track 8's WID at 48.
Measured at `d8b6c38` (emulator, Enaga v0.4.0, Roland's PC, all 66 scenarios with both
compilers):

| Scenario | cl6x | GCC-only |
| --- | --- | --- |
| `grain` (WID 0) | 28.62% | 63.49% |
| `grainwide` (WID 48) | 29.36% | 63.49% |
| `genload` | 32.16% | 67.06% |
| `stack` | 42.23% | 84.13% |
| `genall` (the worst with cl6x) | 43.84% | 73.88% |

The wide cloud costs 0.74 points with cl6x, under the review's estimate of 1 to 1.5; GCC-only
the two peak on the same block, so the pair is not what sets that peak. cl6x built
`grainloops.ti.c` without a remark and all 66 scenarios pass. GCC-only 47 of 66 pass: 17 fail
only their load line (the GCC-only column has been over those lines since v0.7.0's pass,
docs/SCENARIO_LOG.md) and `controls` and `triplets` log a save too late.

### The line input (2026-11-28, emulator, Enaga v0.4.0)

The INPUT jacks as a mixer strip (MIXER IN / IN+, `Engine::run_input`): one more insert chain,
stereo (`InsertChain::process_pair`) with TON, PAN, the two sends and the duck, plus one pass
splitting the codec's interleaved block into the two scratch planes. Off, it costs one compare a
block and the output is bit-exact with the strip absent (`linein_off_by_default_...`).
`scenario_linein` turns it on over the default beat; `scenario_m7` is the same beat with it off,
so the strip's cost is the difference. Measured at `c7d3a04` on Roland's PC; `scenario_chorus`
passes beside them at 23.61% cl6x, 47.81% GCC-only with the two pages moved.

| | m7 (input off) | linein (input on) | the strip |
| --- | --- | --- | --- |
| cl6x | 23.59% | 23.74% | **+0.15 points** |
| GCC only | 45.39% | 45.52% | +0.13 points |

The strip's sends are 0 in the scenario, so the delay and reverb it would feed are not in the
figure; they cost what they cost for any track. The unit's reading is W69's.

### The chorus, send C (2026-11-27, emulator)

`enaga::dsp::Chorus` as a third send (dsp/buses.hpp): one mono bus, two swept lines, wet only, run
while a track sends and 16 blocks after. `scenario_chorus` plays the default beat and pushes
tracks 5, 7 and 8 into it at 64 on MIXER's CHO 5-8; `scenario_m7` is the same beat with no track
sending (the chorus idle, so its cost is the difference).

| | m7 (chorus idle) | chorus (3 tracks sending) | the chorus |
| --- | --- | --- | --- |
| cl6x | 22.84% | 23.73% | **+0.89 points** |
| GCC only | 45.12% | 47.60% | +2.48 points |

The cost is the chorus's, not the tracks': one per block whatever number of tracks send (each
send adds one `enaga_mix` pass). Idle, nothing: `mixer_chorus_runs_only_while_fed_...` checks it
does not run and the dry output is unchanged. All 49 scenarios pass with cl6x with it merged on
main (2026-11-27); worst 33.99%, `genload`. Its two lines take about 8 KiB of the heap.

### The sound review's fixes (2026-11-27, emulator, Enaga v0.4.0)

The clap's burst envelope, the VA accent's capped sweep (one compare where the cutoff is
computed), new LVL bytes on 28 presets, the factory faders and FM4 EPIANO's bytes. None adds
work per sample: `factory` is where it was before.

| Scenario, peak load | cl6x | GCC-only |
| --- | --- | --- |
| `factory` (A01 then A04) | 23.17% (23.16% at v0.5.0) | 45.00% (45.03%) |
| `fm` | 24.02% | 49.04% |
| `m1` | 23.17% | 45.00% |

### GENERATE on every track, and the CPU guard that tripped on it (2026-11-27, emulator)

On the unit (main after #208, Enaga 0.4.0), GENERATE run many times on all eight tracks showed
**40-60% on the top line and `GUARD1`-`GUARD4`**. New `scenario_genload` reproduces the case:
the default kit, DENSITY 100, RANGE 3 OCT, LEAP 100, three presses on each track, then every
block's `audio_cycles_last` read for 3 s.

| | cl6x | GCC-only |
| --- | --- | --- |
| the factory beat, mean of every block | 12.7% | |
| after GEN on all eight, **mean** of every block | **20.3%** | 42.3% |
| after GEN on all eight, p99 block | 30.5% | 61.0% |
| `scenario_genload` peak | **33.90%** (the new worst scenario) | 63.88% |

The notes cost what they cost (Roland: not a reason to change GENERATE). What was wrong is the
guard. A dense part lifts the load in **plateaus** that follow the steps: each step's note
starts hold the block cost up for ~40 blocks, then it falls back. The guard averaged over 8
blocks (11 ms), which follows a plateau to its top. Scaling the cl6x trace by **2.4**, the factor
that turns the emulator's 15-25% p10-p90 into the unit's 40-60%, gives a mean of 48% and
plateaus of 73-86% with no block near an overrun; replayed through the old guard it rose to
GUARD4 and stayed there 90% of the time (the cool count restarted on any block over 55%, and the
plateaus never left it a clean second). The guard now averages over 64 blocks (85 ms) and a
block over kLow takes one block off the cool count instead of restarting it. On the same trace
it stays at 0; a sixth heavier (blocks to 93%) it rises on the panic rule and comes back down.
`tests/test_cpuguard.cpp` replays 2 s of the trace both ways. At level 0 nothing renders
differently, so no scenario figure moves: all 48 pass with cl6x, worst **33.90%** (`genload`;
the rest as before, `ratchetspan` 26.34%).

**The unit-over-emulator ratio grows with the load (Roland's readings, 2026-11-27).** Compared
block for block, which is what the top line showed then (one block's figure, sampled per frame;
since the Enaga 0.6.0 follow-up it shows Enaga's 0.34 s average, so compare later top-line
readings with the median or BENCH's mean, not with p90-p99):

| same build, top line on the unit | emulator, every block (cl6x) | ratio |
| --- | --- | --- |
| A01: **15-28%** | median 12.4%, p90 15.9%, p99 21.2% (peak 23.8%) | **~1.2-1.8x** |
| GEN on all tracks: **40-60%** | median 19.6%, p90 25.5%, p99 30.5% (peak 33.9%) | **~2.0-2.4x** |

A01 against the emulator's PEAK (23%) looks like a match, but the top line seldom catches a peak
block. The plain beat sits near BUDGET's old ~1.35x. Dense generated parts cost the unit more
than the emulator shows, most likely per voice in cache and DDR traffic, which the emulator does
not model. The 2.4 used for the guard's replay is therefore the ratio for this content, not a
constant. Roland's own generated parts may also differ from `genload`'s, so it is an estimate.
What it means: emulator figures understate voice-heavy content more than light beats, so
`genload`'s 33.90% is closer to 70-80% than to 45% on the unit. Owed: MAX from SETUP on A01 and
on W56 on the same build, to pin both ratios.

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

### The v0.5.0 release candidate build (2026-11-27, emulator, Enaga v0.4.0)

`main` at 46cc054 (#208), the code v0.5.0 is tagged on; its cl6x `APP.ENA` is 1,607,560 bytes
(sha256 `761bba8d…`). All 47 scenarios pass with cl6x and with `ENAGA_TI_CGT=none`; the host
suite (3,882,193 checks), the same under ASan and UBSan, `tools/test_shuffle.sh` (seeds 1-4),
`tools/audit_commands.sh` and `tools/enaga_check.sh` are clean.

| Scenario, peak load | cl6x | GCC-only |
| --- | --- | --- |
| `factory` (A01 then A04) | 23.16% | 45.03% |
| `gen` | 25.25% | 47.06% |
| `wave` | 25.71% | 49.40% |
| `ambient` (LONG + HALL) | 25.12% | **55.06%** (the worst GCC-only) |
| `ratchetspan` | **26.34%** (the worst) | 47.93% |
| `grain` | 23.85% | 52.81% |
| `audition` | 6.25% | 6.40% |

Worst case 26.34% with cl6x, against the 60% target; GCC-only stays under it too (55.06%). The
unit's MAX figures for the RC (PLAN.md, "Release candidate", step 3) are still to come.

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

### The HALL in passes, and an emulator A/B that lies (2026-11-27, emulator)

**The renders were the same audio, three blocks apart.** Searched for a shift, the cl6x capture
of the passes equals the frame loop's byte for byte when moved by 384 samples: 192 frames, three
64-frame blocks. The capture is the last seconds of the run, and the scenario's keys reach the
app through its main loop. A cheaper audio callback leaves that loop more time, so a scripted
press is acted on a few blocks earlier and the whole performance, capture included, starts that
much sooner. The bisection above was chasing that: chunks of one frame, or a pass kept from
pipelining, were slow enough to keep the old timing. The same artefact very probably explains
the VA voice's fused back half ("The cl6x vectorisation pass": "the size of the signal while each
window's peak and the RMS stay identical") and is worth re-measuring the same way.
`tools/render_diff.py` now says so when it finds it ("shifted: b is 192 frames (3 blocks) later
in the music"). With features that act on time since (GEN, EVOLVE), a later main does not even
stay a clean shift, so an emulator render is no longer an oracle for a change that moves load.

**What settles it instead**, and was done for this change:

- a harness built the passes and the frame loop with cl6x (the package's flags), ran them in the
  emulator core for 300 and 600 blocks of every length with an interrupt every 997 or 1,999
  cycles (11,479 taken), and compared with the same C built for the host: identical;
- a temporary twin in `HallReverb` ran the frame loop on a copy of the state beside the passes
  inside the app, in `scenario_ambient` on the emulator, cl6x build: **1,569 blocks, every sample
  equal**;
- `ambientloops_the_hall_in_passes_is_bit_exact_against_the_frame_loop` on the host, as for the
  LONG delay.

| `scenario_ambient` | frame loop (main after #196) | passes |
| --- | --- | --- |
| cl6x | 30.67% | **28.60%** (-2.07) |
| GCC-only | 58.22% | 60.63% with the passes, so GCC builds keep the frame loop |

tic6x GCC does not software-pipeline, so the passes only add memory traffic there, and 60.63%
fails the scenario's tripwire. `strata_hall_process` therefore runs `strata_hall_passes` when cl6x
builds it (and on the host, where the tests check them) and `strata_hall_frames`, the old loop
kept verbatim, in a GCC build of the package.

A side finding of the harness: cl6x 8.5.0.LTS at `-O3` miscompiles a loop that compares floats
through `memcpy` type-punning (`bits(a[i]) != bits(b[i])` counted half of 1,024 equal pairs as
different, in the emulator and in the reference simulator alike): the unrolled kernel reuses one
iteration's stack-temporary load for the next. Nothing in STRATA's `*.ti.c` does that; keep it so.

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

### Sample audition (2026-11-25, emulator)

Push A in SAMPLES streams a WAV to the output (dsp/audition.hpp). All 41 scenarios pass with
cl6x merged onto `main` after #168 (`scenario_audition` new); worst **31.82%** (`scenario_ambient`, as on
main), `scenario_m3` 25.42%. Nothing runs while no audition plays but one flag test a block. What one costs, measured on
`scenario_audition`'s walk with the beat stopped, with and without the push:

| | cl6x | GCC-only |
| --- | --- | --- |
| SAMPLES open, nothing heard | 4.42% | 4.87% |
| hearing a 44.1 kHz mono file | **6.36%** (+1.94) | **6.63%** (+1.76) |

The peak is the fifo filling at the start: the stream's bytes converted to int16, then the
Catmull-Rom read of 64 frames. A first cut read 512 frames a block, as a track's stream does, and
peaked at +3.4 points; the audition now reads 256 (`Engine::kAuditionReadFrames`), twice what a
96 kHz file uses a block, which halved it. With the 512-frame cut, the beat with four auditions started and stopped over it
peaks where the beat alone does (25.73% cl6x, 47.19% GCC-only against 47.14%): the fill is short,
and its block seldom meets the beat's worst. Stacked worst on worst it is about +2 points, inside
the 60% target. RAM: 0.28 MiB (a 32 KiB header buffer, a 256 KiB stream ring).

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

### The screen: live visuals part 1 (2026-11-25, emulator, cl6x)

draw() runs in Enaga's main loop at most every 50 ms (20 fps, fixed by Enaga), and only once the
previous frame's 8,192-byte EDMA transfer (about 7 ms) has finished
(third_party/enaga/firmware/kernel/main.c). It is not in the audio interrupt, so drawing costs
the audio load nothing directly; a slow draw would only delay key polling (the panel UART ring
holds 80 ms). The limit STRATA sets itself: **5 ms a frame**, a tenth of the frame time.

draw() now times itself over 64 frames (app/ui_screen.hpp, `count_draw_time`): SETUP shows
`DRW n.nnMS`, and `tests/scenario_visuals.sh` checks the one log line against the 5 ms limit.

| Screen | draw() a frame | Where |
| --- | --- | --- |
| GRID with the beat playing, the decibel meter and beat marks (#160) | **0.57 ms** | emulator, cl6x, no caches |
| PERFORM with the beat playing: four gauges over the scope's afterglow, eight track meters (part 3) | **1.34 ms** (1.40 in part 4's run) | emulator, cl6x, no caches |
| MIXER MST with the beat playing: a 256-point FFT, 24 bands, the vectorscope (part 6) | **1.21 ms** | emulator, cl6x, no caches |
| PERFORM rebuilt to the mockup: gauges, 35-row scope, tall columns, the new frame | **1.71 ms** | emulator, cl6x, no caches |
| MIXER MST rebuilt: the big spectrum, vectorscope, CMP and LIM | **1.20 ms** | emulator, cl6x, no caches |
| EDIT SRC on the kick, drawn to the drafts: the hit worked out from the knobs (480 samples, exp2 and sine) | **1.14 ms** | emulator, cl6x, no caches |
| EDIT FLT on VA MONO: two response curves, the sweep, the spectrum's FFT behind | **2.18 ms** | emulator, cl6x, no caches |
| EDIT LFO running: shape, trail, strip | **1.23 ms** | emulator, cl6x, no caches |
| EDIT SRC on GRAIN: overview, bracket, the cloud's afterglow | **0.98 ms** | emulator, cl6x, no caches |
| EDIT SRC on WAVE MONO: the waterfall drawn whole every frame | 6.81 ms, then 5.46 | emulator, cl6x: over the 5 ms limit |
| the same, drawn once a table into a cover map and shaded each frame (`build_waterfall`) | **1.35 ms** | emulator, cl6x, no caches |
| EDIT ENV on VA MONO: the amplitude's envelope and the filter's under it | **1.09 ms** | emulator, cl6x, no caches |
| MIXER desk (eight strips) / REV's tail / EQ's curve over the spectrum | **0.32 / 0.78 / 1.39 ms** | emulator, cl6x, no caches |
| PROJECT's slots: the 128-pattern map (a bank read a frame), sixteen tiles of steps (five read a frame) | **1.28 ms** | emulator, cl6x, no caches |
| MACHINE: the kit's eight pictures and the twelve machines' | **2.50 ms** | emulator, cl6x, no caches |
| KITS with four kits stored: 32 machine pictures, each drawn once into a cache (`build_kit_icons`) and copied | **0.73 ms** | emulator, cl6x, no caches |

`scenario_visuals` runs the emulator twice from part 6 on, once ending on PERFORM and the LFO page
and once on MST, because the draw log comes once a run; four times since the PROJECT and MACHINE
redesign, which added a run ending on each; five since the last list screens were redrawn (a run
ending on KITS, the most pictures any of them draws). In that run, with all 41 scenarios passing
with cl6x (worst 32.24%, ambient, as on #175's branch), PERFORM read 1.60 ms, MST 1.31, PROJECT
1.29, MACHINE 2.42. The other redrawn screens (RESAMPLE, the browsers, CHAIN, KEYS, PATTERN) draw
rects, small text and four gauges at most: less than KITS or PERFORM.

Part 3 is draw-side only: all 36 scenarios pass with cl6x, `ambient` read 31.54% against
31.16% for part 2 in an earlier run of the same session, the usual +-0.5 of where the peak
block falls (nothing in it touches audio()).

All 36 scenarios pass with cl6x (worst **30.93%**, `scenario_ambient`, as on `main`): the frame
changes are draw-side only. The mockups that picked the direction estimated 20-35k pixel writes
a frame for the busiest live screens (16k of them the clear), about 1-1.5 ms; each later part
adds its screen to `scenario_visuals` and its figure here.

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

### MOD slots (Phase 5; 2026-11-25)

Emulator, all 40 scenarios pass with cl6x on `main` after #167 (`scenario_modslots` new: slot 1 learnt as VEL on the
kick's third SRC knob by the gesture, so the kick re-prepares on each of its notes). Worst case
**31.82%** (`scenario_ambient`, 31.69% on `main` before the slots: run to run noise); `scenario_modslots`
26.07%, the same as its neighbours. GCC-only (on the branch before the rebase): `scenario_ambient` **57.25%**, `scenario_modslots`
47.61%, `scenario_m3` 42.54%. No hot loop moved. A slot that is off costs two compares a block
per track; one that is on copies the track's 32 bytes into `modulated_` and moves one byte, at
control rate, and the machine re-prepares only when that byte changes (VEL and RND once a note;
LFO, ENV and PRS like an LFO on the same parameter, which E7 measured at about +0.13 points a
track with cl6x). ENV adds one `TrackLfo::one_shot` a block on its track. Image: two more
KitModSlot pairs per track in the kit (48 bytes) and the UI fragment.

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

### The milestones, M0 to M6 (archived)

The per-milestone measurements (M0 skeleton, M1 drums, M2 hot loops and eight tracks, M3, the M0.5
spike, M4-M6 in the emulator GCC-only, and what the first device build found) are in
[archive/BUDGET_MILESTONES.md](archive/BUDGET_MILESTONES.md). The sections below are the ones still
in use.

### The cl6x licence question, examined — and the premise was wrong

docs/SPEC.md's risk table says "TI cl6x licence for distributing built code" blocks "the headline
claim, not just a release date", docs/archive/REVIEW.md rates it the project's **highest** risk, and this
document has carried it as "still needs a human's reading" since M2. Several sessions, including
one that repeated it a dozen times in an evening, treated it as established. **Nobody had checked
it, and the technical premise it rests on is false.**

What `third_party/enaga/tools/build_app.py` actually does with cl6x, read line by line:

| In the shipped `APP.ENA` | Where it comes from | Licence |
| --- | --- | --- |
| `dsp/*.ti.c` objects | STRATA's own source, compiled by cl6x | ours |
| `libenaga_dsp.a` | Enaga's `runtime/dsp/*.c`, compiled by cl6x | MIT |
| everything else | STRATA and Enaga, compiled by GCC | ours / MIT |
| `libgcc` | GNU | GPL + Runtime Library Exception |
| **TI headers** | **none** — all ten `.ti.c`/`dsp/*.c` files include only our own headers and `<enaga/dsp*.h>` | — |
| **TI run-time support library** | **none** — the link is GNU `ld` with `-nostdlib`, and `build_app.py` then asserts `nm -u` is empty | — |

So the only TI-originated content in the binary is **instruction sequences TI's code generator
chose from our source**. No TI code, no TI headers, no `rts6740_elf.lib`. That is what a compiler
is for, and compiler licences restrict redistributing the TOOLS, not their output.

**The inversion worth noticing:** the one third-party library actually linked into `APP.ENA` is
`libgcc`, and no document here lists it as a risk. Its GPL-with-Runtime-Library-Exception is what
permits shipping a binary that links it -- the exception exists for exactly this -- but it is a
real third-party licence in the artefact, where TI's contributes none.

**This is not a legal opinion and it is still unverified.** What is left is a ten-minute read of
a file that is already on the development machine: TI's installer ships its licence inside
`~/ti/ti-cgt-c6000_8.5.0.LTS` (a `LICENSE`, `*manifest*` or `license` directory). Read the grant
clause and look for (1) an explicit right to reproduce and distribute code the tools produce,
(2) whether that right is conditioned on running on a TI device -- the C6748 satisfies such a
condition -- and (3) any notice requirement attached to OUTPUT rather than to the tools. A cloud
session cannot do this: `ti.com` and `software-dl.ti.com` are outside its allowed network.

Until that read happens the honest status is **"unverified, and the reason it was thought to be a
blocker does not survive looking at the build"** -- not "blocked".

**Read 2026-11-22, on Roland's PC, for the v0.1.0 release.** The install has no `LICENSE` file or
directory. Its licence text is `C6000_Code_Generation_Tools_8.5.x_manifest.html` (manifest
SRAS00011890, 2024-08-11), and the RTS files are itemised in its `.spdx`. What it says:

- **The compiler** (`bin/`, TI and EDG) is under the "TI Text File" licence. Its conditions cover
  redistributing **that software**: binary redistribution only unmodified, no reverse engineering,
  use licensed only with TI devices, and the notice reproduced when the software itself is
  redistributed. It says nothing about code the compiler produces. STRATA redistributes none of
  the compiler.
- **The run-time library** (`lib/`, `include/`) carries the only clause about object code: object
  code compiled from TI's RTS **source** is licensed for use only with TI devices. STRATA links no
  RTS and includes no TI header (the table above). Even if it did, the C6748 is a TI device.
- **Boost** (inside the compiler) excludes "machine-executable object code generated by a source
  language processor" from its notice requirement. The LLVM/NCSA, HP and BSD texts apply to
  components STRATA does not ship.

(1) There is no explicit grant over the output, and no clause claims it. (2) The one TI-device
condition attaches to RTS-derived object code, which STRATA does not contain; the unit is a TI
device anyway. (3) No notice requirement attaches to output. No condition was found that stops
shipping cl6x-built `APP.ENA`. This is a reading, not a legal opinion; any clickwrap accepted at
install time is not in the installed tree and was not re-read.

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

### Factory content (2026-11-22, not measured)

core/factory.hpp replaced the hand-built default beat. Two things it does cost load, and neither
has been measured, because this cloud session has no emulator and no cl6x:

- **The sends are open on the default kit.** Chord, rim, blips, clap and the open hat feed the
  delay and the reverb, where the old default kept every send closed (the "cheap settings" row
  above, 17.00% cl6x). The "worst case" row already has both sends running on every track, so
  the sends add nothing that row did not already pay for; they move the DEFAULT beat from the
  cheap row towards it.
- **A03 BREAK lets chord voices overlap.** Its two chords decay over about 0.7 s and start
  0.92 s apart with four notes each, so VA POLY can hold all six voices -- the `MIN11` row above
  (23.48% cl6x, 39.55% GCC-only, measured with the sends closed). Six is the machine's ceiling,
  so no factory pattern can go past it.

Estimate for the heaviest factory pattern (A03 or A04): the six-voice row plus the sends, about
**27-29% cl6x and 44-48% GCC-only**, inside 60% either way. `tests/scenario_factory.sh` plays A01
and then A04 and records the peak; run it, and `scenario_m3.sh` for the new default beat, with
and without cl6x, and put the figures here.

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

### The master kill EQ (2026-11-22, host only)

A three-band DJ isolator on the master, after the DJ filter (`Mixer::kill_eq`, loop in
`dsp/masterloops.ti.c`, so it goes through cl6x). Two Linkwitz-Riley crossovers per channel
(250 Hz and 2.5 kHz, two Butterworth SVF stages a side) plus an all-pass that keeps LOW in phase
with the rest: **7 SVF steps per channel per sample**, 14 a sample for the stereo bus, with the
three gains and the fade ramped across the block. **It costs nothing while bypassed**: with all
three bands flat and no kill switch on, `kill_eq` returns after three compares, and the output is
the input to the bit (`tests/test_killeq.cpp`). It starts on the first knob move or switch and
stops again about 30 blocks after everything is back to flat (the gains glide, then a four-block
fade). So it is not a fixed tax: it is paid while a performer is using it.

Measured in a cloud session (x86 2.3 GHz, GCC -O2), so these are proxies, not unit figures:

| Measure | Host time per 64-frame block | Share |
| --- | --- | --- |
| The kill EQ's loop, stereo, running | 1,683 ns | |
| The DJ filter (two SVF cascades), for comparison | 475 ns | the EQ is 3.5x the DJ filter |
| A01 GROOVE, whole engine, EQ bypassed (`host/render.cpp`'s loop) | ~23,900 ns | |
| A01 GROOVE with LOW killed, whole engine | ~25,250 ns | +5.5% (+1,300 ns) |
| A04 PEAK with LOW killed, whole engine | ~28,400 ns against ~25,000 | +6-13%, noisy |

Scaled by the default beat's emulator figures (A01 is `scenario_m3.sh`'s beat: 19.17% cl6x,
31.92% GCC-only), the loop's 7% of the host block is an **estimate of about 1.3 points with
cl6x and 2.2 GCC-only**, against the ranked-ideas list's guess of 0.5-1 point. The worst case
then moves from 23.49% to about **24.8% cl6x** (39.60% to about 41.8% GCC-only) with the EQ
running, inside 60% either way. The loop is a chain of dependent SVF steps, which is exactly the
shape cl6x's software pipelining overlaps across samples and GCC does not, so the cl6x figure
could come in well under the proxy; only the emulator says.

If it is too dear on the unit, in order: drop the LOW all-pass (6 SVFs, the sum ripples a
fraction of a dB around 250 Hz), then 12 dB crossovers (3 SVFs, but the MID kill falls to about
-15 dB, which is no longer a kill).

To measure on Roland's PC: **E6** below (`tests/scenario_killeq.sh`, which kills all three bands
on the EQ page and reads the peak, against `scenario_m7.sh` with the EQ bypassed), both compilers.
On the unit: **U6**.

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

### The sends' ambient modes: LONG delay and HALL reverb (2026-11-22, host only)

A second mode on each send (Roland's choice over a third send; `dsp/ambient.hpp`): send A's LONG
delay and send B's HALL reverb, loops in `dsp/ambientloops.ti.c`, so both go through cl6x. The
classic modes stay the default and their path is untouched: every golden render passes unchanged.
Each mode runs only while it has a tail, as the classic ones do, and a mode switched away from
rings out unfed, so for a few seconds after a switch **both** of a send's modes run.

| Measure (x86 2.3 GHz, GCC -O2, per 64-frame block, steady state) | Host time |
| --- | --- |
| Classic delay (Enaga StereoDelay, ping-pong) | ~305 ns |
| Classic reverb (Enaga Reverb) | ~1,600 ns |
| LONG delay (12 s line, wow, four all-passes a side, low cut, tone) | ~1,400 ns |
| HALL reverb (eight swept lines, four all-passes, shimmer) | ~2,500 ns |

Classic sends together ~1.9 us, ambient ~3.9 us: about twice the send cost. Against A01's ~23.9
us host block, and with the tape stop's proxy (0.9% of the host block ~ 0.2 points cl6x, 0.3
GCC-only), that is an **estimate of +1.9 points cl6x / +2.8 GCC-only** with both ambient modes
on, and **+3.6 / +5.3** for the few seconds after switching while the classic tails still ring.
On the worst case above (23.61% cl6x, 44.26% GCC-only, both sends running) that is about 27% and
50% at the very worst, inside the 60% target. The cl6x share is the least certain number here:
the per-sample feedback loops carry a dependency from frame to frame, which software pipelining
cannot hide as well as it does in the voices' loops.

Emulator: **E11**, `tests/scenario_ambient.sh` (push A on DLY+ and REV+ switches both modes on the
default beat, whose chord and clap feed both sends), against `scenario_m3.sh`, with cl6x and
`ENAGA_TI_CGT=none`. Unit: **U9** (UNIT_CHECKLIST 13j). First measured on Roland's PC on
2026-11-23 (main 5120347 plus the re-spaced key presses; before that fix the walk never reached
DLY+ and REV+ and the scenario's figure was the plain beat).

| Scenario | cl6x | GCC-only |
| --- | --- | --- |
| `scenario_m3.sh` (classic) | 25.42% | not measured |
| `scenario_ambient.sh` (LONG + HALL, both tails at first) | **31.79%** | **58.94%** |

**+6.4 points with cl6x, against the +1.9 estimate above**, and GCC-only is 1.06 points under the
60% line: the heaviest scenario now, by a margin. The estimate took the host's ratio of the
modes' cost to the voices'; the emulator says the feedback loops are much worse on the C674x
than on the host. Still inside the target with cl6x, which is what ships; U9 on the unit decides
whether the cuts below are needed.

If the unit's MAX says it does not fit, cut in this order (CLAUDE.md: effects before voices): the
HALL's shimmer (a two-tap read and a ring write a frame), its modulation (a phasor and the
fractional reads), then the LONG delay's diffusion to two all-passes a side.

### Per-track LFO (2026-11-22, host only)

**Cutoff floor (2026-11-25, D9).** An LFO on a cutoff now stops at about 100 Hz
(`lfo_cutoff_floor`, a compare and a clamp per modulating track per block). No measurable change:
`scenario_lfo` 24.53% and `scenario_m3` 23.80% with cl6x, 45.52% and 40.61% GCC-only.

One LFO per track, parameters 16-19 (dsp/lfo.hpp). It runs once per **block**, not per sample,
and moves its destination's byte. The cost is the LFO step itself (a few dozen instructions)
plus one `prepare` of the modulated track in each block where that byte actually changed. There
is no per-sample work, so the `*.ti.c` loops are untouched and nothing here needs cl6x. The
extra code is control-rate C++, which the cl6x build also compiles with GCC, so the absolute
cost should be about the same with both compilers.

Host figures: callgrind, x86, GCC -O2, the factory project, 6,000 blocks, init (~15.1 M Ir)
subtracted. The bench is a throwaway driver of `Engine`, not a test.

| Case | Change in Ir | Share of the block's work |
| --- | --- | --- |
| Every LFO off, against `main` (PEAK, slot 3) | +2.6 M on 735.6 M | +0.35%, about 430 instructions a block for 8 compares and the copy |
| 8 LFOs on a machine parameter (SRC 2), slot 3 | +15.5 M | +2.1% |
| 8 LFOs on DRV, slot 3 | +24.7 M | +3.4% |
| 8 LFOs, synced 1/16, on DRV, slot 3 | +24.7 M | +3.4% |
| 8 LFOs on PAN, slot 3 | +16.4 M | +2.3% |
| 8 LFOs on DRV, slots 0, 1, 2 | | +3.2%, +3.3%, +3.0% |

- **Off is bit-exact.** With every LFO off the render matches `main` bit for bit (energy
  20167.792 on both), and `tests/test_lfo.cpp` holds that with two engines side by side. Zeroed
  bytes are OFF, so no golden render changes.
- **On costs about 515 instructions per LFO per block at worst**: the chain's DRV re-prepare is
  the dearest destination. In load points that is roughly 0.15-0.3 points each, and **1.1 to 1.4
  points for all eight** at the GCC-only emulator's scale. With cl6x the worst case is about 23.5%
  plus about 2.5 points (the cost is control-rate code, so it does not shrink with cl6x and
  grows a little as a share of the block). That is well under 60%.
- A slow, deep LFO moves its byte less often than once a block, so the figures above (a fast free
  rate and a 1/16) are the expensive end.
- E7 and U7 below measure it for real.

### Load time: the downsample low-pass (2026-11-22, host only)

A file above 48 kHz is now low-passed before the load-time resample (`Antialias` in core/pcm:
8th-order Butterworth at 20 kHz, four float biquads per channel). Before, a 96 kHz file's 34 kHz
came back at 14 kHz at full level; now it is more than 30 dB down (tests/test_pcm.cpp). **This is
not an audio-block cost**: it runs in the main loop's convert slices, once per file, and only for
files above 48 kHz. 44.1 kHz files, the common case, are not filtered at all.

| Measure | Figure | Where |
| --- | --- | --- |
| Filter, 30 s stereo 96 kHz (11 MiB of int16) | 52-64 ms, 170-210 MiB/s | host, x86 2.3 GHz, GCC -O2 |
| Linear resample of the same | 11 ms | same |
| Filter on the unit, estimated | 0.6 s (cl6x) to about 2 s (GCC) for that file | 4 serial biquads, about 40 cycles per sample at best |
| Card read of the same file, for comparison | 1.5 s at 7,600 KiB/s | measured earlier |

So the worst case roughly doubles the load time of a long 96 kHz file, and one 48,000-frame convert
slice grows by an estimated 10-26 ms, which is main-loop time (screen and keys), not audio. Not
measured on the unit: docs/UNIT_CHECKLIST.md has the line. If a slice turns out to stall the
screen, the fix is a smaller slice for downsampled files, not dropping the filter.

### Load time: the windowed-sinc resampler (2026-11-25)

The load-time resample (`pcm_resample`, core/pcm) is now a Kaiser-windowed sinc, beta 7, 32 taps,
from a 128-phase table (16.5 KiB, built once) interpolated between phases. Linear interpolation
before it left images an ear can hear. **Not an audio-block cost**: it runs in the main loop's
48,000-frame resample slices, once per file not at 48 kHz. Whole-frame positions return the source
frame exactly, so 48 kHz files (copied) and 96 kHz files (every other frame after `Antialias`) are
unchanged.

Error of a 44.1 kHz tone resampled to 48 kHz against the ideal sine (host, tests/test_pcm.cpp
asserts the sinc column):

| Tone | Linear (before) | Sinc (after) |
| --- | --- | --- |
| 1 kHz | -54.7 dB | -77.6 dB |
| 5 kHz | -26.8 dB | -85.5 dB |
| 10 kHz | -15.0 dB | -81.6 dB |
| 15 kHz | -8.5 dB | -78.8 dB |
| 18 kHz | -5.7 dB | -72.5 dB |
| 20 kHz | -4.2 dB | -26.9 dB (inside the kernel's roll-off at 22.05 kHz) |

| Measure | Figure | Where |
| --- | --- | --- |
| 30 s stereo 44.1 kHz, linear | 2.6 ms | host, x86, GCC -O2 |
| Same, sinc | 70 ms | same |
| cl6x schedule, stereo tap loop | ii 8 for 4 taps unrolled: 2 cycles a tap, about 95 cycles a frame | cl6x 8.5 -O3 -mv6740, from its listing |
| Same on the unit, estimated | about 0.4 s for 30 s stereo, 12 ms a slice (cl6x); GCC-only perhaps 3-4x | 372 MHz |
| Card read of that file, for comparison | 1.4 s at 7,600 KiB/s | measured earlier |

No emulator scenario loads a 44.1 kHz file, so the unit figure is docs/archive/UNIT_CHECKLIST_2026-11-22.md 13b's
44.1 kHz line. The audio-block load is untouched; all scenarios were re-run on this change.

### Optimization review (2026-11-22, host only)

A review of the audio path for cycles, after the first unit boot. Everything here was measured in a
cloud session with **no emulator and no cl6x**, so the figures are host (x86, GCC -O2) proxies:
callgrind instruction counts and wall time over the default beat, 130 BPM, with denormals flushed
as the C674x FPU flushes them. They say what moved and in which direction, not what the unit will
read. The emulator and cl6x runs that turn them into figures are listed at the end.

#### Profile of the default beat (host, callgrind, 6,000 blocks)

| Share of x86 instructions | Where |
| --- | --- |
| 27% | KICK: the body shaper is 8%, but the **click path** (noise, two one-poles, an SVF, three mixes) runs for the whole note, long after its transient envelope has decayed |
| 16% | `enaga_envelope_render` across every machine: branch-free but a loop-carried one-pole, so it cannot pipeline below its recurrence on either compiler |
| 15% | VA POLY's four-note chord; VA MONO 6% |
| 18% | SNARE; HAT 11% |
| 9% | `enaga_svf_process` |
| ~3% | every `prepare()` together -- per block, per sounding track, plus once more per trig |

Two of these are scalar control-rate code that stays GCC-compiled in the cl6x build (only `*.ti.c`
and Enaga's library go to cl6x), so on the unit they are a larger share than x86 suggests: the
prepares, and the VA voice's per-slice pitch maths.

#### Three changes, all bit-exact

| Change | How it is held to bit-exact | Host effect |
| --- | --- | --- |
| **Prepare only on change** (`app/engine.cpp`): a track's machine and insert chain are prepared only when its 16 parameter bytes, its mix or its machine moved, and every applied command clears the memo (a sample, a machine switch, a kit recall or a project load are all commands) | two engines side by side, one preparing every block and one memoised, through locks, knob moves, machine switches, a sample load, a mute, a kit recall and a project load: every output sample compared (`engine_skipping_an_unchanged_prepare_is_bit_exact`). Removing the per-command reset fails it with 2,914 samples different | **-3.3%** of the default beat's instructions; output hash identical over 30,000 blocks |
| **VA oscillator increments cached** (`dsp/va.cpp`): `semitones` and two reciprocals per slice per voice only when the pitch moved (VA POLY never glides), and the ramp's `reciprocal(n)` only when n changed | a copy of the voice made to forget the cache before every slice, compared through a held note and a glide (`va_cached_oscillator_increments_are_bit_identical_to_computed_ones`) | -0.5% of the default beat; more per voice in a six-voice chord |
| **Load-time anti-aliasing loop in `core/pcmloops.ti.c`**, with stereo filtered in one pass so the two channels' cascades overlap | against the old loop, mono and stereo, uneven slices, two rates, state included (`the_antialias_loop_is_bit_exact_against_the_loop_it_replaced`) | 30 s of 96 kHz stereo: 69-70 ms -> 59-61 ms. The real gain is cl6x pipelining the cascade, which x86 cannot show |

**Expected on the unit, unmeasured:** the prepare memo removes the most scalar work of the three.
Enaga measured scalar GCC transcendentals at roughly 70 cycles each on this core ("pitch 3.2%: five
exp2 and two divisions" per voice-step, docs/design.md); the default beat's prepares are on the
order of a hundred of those a block, plus the second prepare on every trig, so **0.5 to 2 points
off the peak** is the plausible range in both builds. Nothing changes in a block where a lock,
scene or knob really did move: those prepare as before.

#### Findings that are not changes

1. **The worst case in this file is the default kit's, not the app's.** Since machine switching
   (M6), any track can host VA POLY, and nothing caps voices across tracks. At 2.16 points a
   voice (cl6x, emulator), eight tracks of six-voice chords would be ~104% of the block before the
   chains and sends, and **four** would reach about 60% with the other four tracks playing. GRAIN at full density is similar
   (+9.2 points a track, GCC-only). **Answered 2026-11-22 (Roland chose a shared budget):**
   `Engine::kPolyVoiceBudget` caps VA POLY voices across all tracks at 12. A new note past the
   cap fades out the quietest started voice on any POLY track (`VaVoice::choke`, 64 frames), and
   is dropped if every counted voice is still waiting for its frame. Twelve voices are ~26 points
   with cl6x on emulator figures; the unit's MAX sets the final value (UNIT_CHECKLIST, "The
   shared VA POLY voice budget"). GRAIN and VA MONO are not in the budget.
2. **The unit may be slower than the emulator, not faster.** The emulator's cl6x default beat is
   19.17% (`scenario_m3.sh`); the unit's on-screen LOAD read up to about 26% at first boot. If
   the MAX readout confirms that ratio (~1.35x), the cache and DDR costs the emulator cannot see
   are real, and every headroom figure above shrinks by it. Do not plan voice counts from the
   "25% faster on hardware" figure until MAX says so.
3. **More voices: yes, with care.** Against 60%, the cl6x worst case of 23.5% leaves ~36 points:
   about 16 more VA voices on emulator figures, or ~9 if the unit is 1.35x. Raising VA POLY from
   six voices to eight costs ~4.3 points (cl6x) and fits either way -- but only once (1) is
   answered, because it raises the ceiling of every POLY track at once.
4. **KICK's click path** (27% of the host profile, the largest machine) keeps running for the
   whole note after `transient_env_` has decayed to nothing audible. Skipping it once the
   transient envelope is idle would be a large saving, but it is **not bit-exact**: the shared
   noise generator would advance differently, so later hits get different (equally random) noise.
   It wants a listening test, so it is not in this change.
5. **`enaga_envelope_render` is recurrence-bound.** Decay and release are geometric
   (`l *= 1 - d` with sustain 0), which a closed form or a two-step unroll could pipeline. That is
   Enaga's code (CLAUDE.md: never modify it) and would not be bit-exact; worth raising upstream
   with this profile.
6. **Cache, by working set** (the unit has 32 KiB L1D and 256 KiB L2, all cache, DDR behind):
   - The reverb's eight lines and four diffusers are ~100 KiB, which fits L2 but not L1D, and
     competes there with ~396 KiB of code (the hot subset is much smaller) and the sample reads.
   - The delay (768 KiB) and the beat-repeat ring (2.93 MiB) are sequential streams: a few new
     lines a block each, so cheap whatever their size.
   - **GRAIN's feared "all misses" is the wrong picture at normal pitch:** each grain reads a
     contiguous run per block (64 frames x 2-4 bytes), so 1-2 new lines per grain, ~16 for eight
     grains. The bad case is **high pitch**: at the 32x step ceiling a stereo grain reads 8 KiB a
     block, every tap a new line, ~500 misses a block for eight grains. SAMPLE at high pitch is
     the same in miniature. Only the unit can price a miss.
   - The undo snapshot (8.2 KiB, once per edit gesture) evicts a quarter of L1D in the block it
     happens in; a one-off, not a trend.
7. **Send tails to -60 dB** (above): the worst case is unchanged, because every figure above
   already runs both sends. What changes is how long they keep running unfed -- up to 272 s at
   feedback 0.95 on a 2 s delay -- which only matters for headroom a quiet passage relied on.
8. Two comments say a float division is hardware on this core (`Engine::process`,
   `Granular::fit_length`). It is not: GCC inlines a reciprocal estimate and two refinements
   (Enaga's docs/design.md), cl6x calls `__c6xabi_divf`. Harmless where they are, at control rate.

#### To measure on Roland's PC (emulator, cl6x and GCC)

| # | What | How | Record |
| --- | --- | --- | --- |
| E1 | All seven scenarios, before and after this change | `tools/scenarios.sh` on `main` before the merge (eb46d43) and after, once with cl6x and once with `ENAGA_TI_CGT=none` | four columns in a new table here; expect a small drop with cl6x, larger GCC-only |
| E2 | VA POLY per voice, after | MIN7 vs MIN11 in `build_default_beat`, `scenario_m3.sh`, both compilers | does 2.16 (cl6x) / 3.82 (GCC) move? |
| E3 | The app's real worst case | temporarily set four tracks to `va_poly` with MIN11 chords in `build_default_beat`; then six; then eight | where it crosses 60% and where it overruns: sizes the voice budget in finding 1 |
| E4 | The prepare memo's share | `scenario_m5.sh` (scenes and macros move parameters, so it prepares more) against `scenario_m3.sh` | the gap between them, before and after |
| E6 | The master kill EQ running | `tests/scenario_killeq.sh` against `tests/scenario_m7.sh` (same beat, EQ bypassed), with cl6x and with `ENAGA_TI_CGT=none` | the difference is the EQ's cost; the proxy above says ~1.3 cl6x / ~2.2 GCC-only |
| E7 | Eight LFOs running | `tests/scenario_lfo.sh` as it is (every LFO off: should match `scenario_factory.sh`), then again after a temporary edit to `factory_kit` in core/factory.cpp setting each track's `params[17] = 40` (RAT, about 3 Hz free), `params[18] = 127` (DEP) and `params[19] = 38` (DST = DRV), with cl6x and with `ENAGA_TI_CGT=none`; revert the edit | the difference is eight LFOs' cost; the host figures say about 1.1-1.4 points GCC, and about the same with cl6x |
| E12 | The ASR page | `tests/scenario_asr.sh`, then the held-chord `factory_kit` edit in "The ASR page" above, `scenario_factory.sh`, both compilers; revert | **done 2026-11-23:** off = A01 (26.15% / 49.32%); held +3.60 cl6x / +4.71 GCC (see "The ASR page") |
| E13 | The OSC page and the VA rework | `tests/scenario_osc.sh` against `scenario_factory.sh` before it, then the worst-case `factory_kit` edit in "The OSC page" below, both compilers; revert | **done 2026-11-28:** `osc` = the beat (23.62% / 45.36%); worst case +2.22 cl6x / +8.92 GCC (see "The owed figures") |
| E14 | WAVE MONO and WAVE POLY | `tests/scenario_wave.sh` (tracks 6 and 7 switched to WMN and WPL on keys) against `scenario_factory.sh` on the same commit, both compilers; and the time from the switch to `wav FM1` (the first table ready) | **done 2026-11-28:** +2.56 cl6x / +4.67 GCC over the beat; the time to the first table 78 ms with cl6x (2026-12-09, Enaga v0.6.0) |
| E18 | WAVE scan | `tests/scenario_wavescan.sh` (track 6 to WMN, WOBBLE, the SCAN page) against `tests/scenario_wave.sh` on the same commit, both compilers | done 2026-11-28: `scenario_wavescan` 25.65% cl6x, 45.52% GCC (`scenario_wave` 26.40% / 50.44%, `scenario_factory` 23.80% / 45.51%); scan within noise, see "WAVE scan" below |
| E15 | FM4 | `tests/scenario_fm.sh` (track 7 switched to FM4 on keys) against `scenario_factory.sh` on the same commit, both compilers; and `tools/ti_loops.py` for `strata_fm_add` and `strata_fm_add_free` | **done 2026-11-27, again 2026-11-28:** +1.06 cl6x / +4.38 GCC over the beat; `ti_loops.py` not run |
| E16 | The GRAIN rework | `tests/scenario_grain.sh` (track 8 switched to GRAIN, SHIMMR loaded on keys) against `scenario_factory.sh` on the same commit, both compilers | **done 2026-11-28:** +0.75 cl6x / +6.68 GCC over the beat |
| E5 | Load time of a 15 s 96 kHz stereo WAV (30 s of the file now loads too: `kSrcFrames` is 30 s of 96 kHz frames since 2026-11-22) | through the emulator's card, cl6x vs GCC | wall time to playable; screen should not stall |

#### To measure on the unit (with the MAX readout from PR #17)

| # | What | Record |
| --- | --- | --- |
| U1 | MAX on the default beat, this build | against the emulator's cl6x `scenario_m3.sh`: the unit/emulator ratio (finding 2) |
| U2 | MAX with the chord at MIN11 (six voices), then with tracks 5 and 6 also switched to VA POLY playing chords | per-voice cost on the unit; where it overruns |
| U3 | GRAIN on a multi-second sample, DEN 127, SPR 127, at PIT 64 and at PIT 127 with a high note | the DDR cost of high-pitch grains (finding 6) |
| U4 | Delay FBK at max, TIM 1/1, one hit, then silence | LOAD stays up while the tail rings and drops when it ends |
| U6 | MAX on A01 GROOVE with the kill EQ running (FUNC + push A, then let it play 60 s with LOW killed), against U1 | the EQ's cost on the unit; should match E6's cl6x difference times the unit/emulator ratio |
| U7 | MAX on A01 GROOVE with LFOs on four tracks (EDIT, selection RIGHT four times to LFO; C = DEP 127, D = DST DRV or CUT, B = RAT a fast free rate), against U1 | the cost of four LFOs on the unit; about half of E7's difference times the unit/emulator ratio |
| U5 | Load a 15 s 96 kHz stereo WAV (`unit-test/STRATA_1.WAV` in the project files; `SWEEP_30S_96K.WAV`, 30 s, now loads as well) | seconds to playable; whether the screen or keys stall during it |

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

### MIDI out (after v0.1, 2026-11-22)

**Not measured yet: no emulator or device toolchain in the session that built it.** Owed:
`tests/scenario_midi.sh` with cl6x and with `ENAGA_TI_CGT=none`, on the PC (UNIT_CHECKLIST, "On the
PC"), and section 8d's LOAD on the unit.

What it adds to `audio()`, all control rate and none of it in a `*.ti.c` loop:

- `MidiOut::begin_block` and `end_block`: two passes over 64 slots of 8 bytes, every block.
- per trig on a track with a channel: one `enaga::midi::send` of 3 bytes per note (a chord is up
  to six), and a scan of the 64 slots for the same pitch.
- per block, for each MID track with a channel: 8 compares of its CC slots, a send when one moved.
- **MID itself renders nothing** and reports `active() == false`, so the mixer skips the track:
  no machine render, no insert chain, no prepare. A part moved from VA POLY to MID frees its
  voices (2.16 points each with cl6x) and its chain.

Estimate: well under 0.1 point with eight MIDI tracks, against the 2-4 points one sustaining
track costs. The timing is the real limit, not the CPU: a note leaves in the block its step falls
in (up to 1.33 ms early, because sends carry no timestamp), and DIN takes 0.96 ms a 3-byte
message, so a six-note chord's last note leaves about 6 ms after its first.

Memory: `MidiOut` 512 bytes and the CC memo 136 bytes in `Engine`; MIDI IN's held-note map 2 KiB
in the app; MID adds 8 bytes (a vtable pointer) per track to the machine pool. All bss.

### The cl6x vectorisation pass (2026-11-22, host only, cl6x figures owed tonight)

**Is there vector code for this chip?** The core is a **C674x** (`build_app.py` builds with
`-mv6740` and GCC with `-march=c674x`). It has **no packed-float instructions**: the two-way
single-precision SIMD people mean by "vector float" on TI DSPs (`DMPYSP`, `DADDSP`, `CMPYSP`) is
the C66x, a later core. What the C674x has is (a) an eight-unit VLIW pipeline that cl6x fills by
**software pipelining** -- overlapping successive iterations of a branch-free loop -- which is
where the 1.7-1.8x in the tables above comes from, and (b) the C64x+ **packed 16-bit integer**
instructions (`DOTP2`, `ADD2`, `MPY2`, ...), which suit int16 sample data and nothing else
STRATA computes. So vectorising here means giving the pipeliner loops it can overlap, and using
packed 16-bit where a loop reads int16.

The numbers that decide what is worth doing are the C674x latencies: a float add, subtract or
multiply takes **4 cycles** to come back, `INTSP` 4, a load 5. A loop whose next iteration needs
this iteration's float result -- every filter, envelope, one-pole and gain ramp -- cannot start
an iteration more often than the length of that chain, however idle the eight units are. Those
are the loops this pass targets.

#### What changed, and what each change is expected to buy

Every change is **bit-exact on the host** (memcmp against the code or Enaga function it replaced,
and the 89 golden renders unchanged). The first four rows are on in the build that merges; the
two flags are off until tonight's measurements.

| Change | Where | Mechanism | Expected on cl6x (reasoned, not measured) |
| --- | --- | --- | --- |
| **In-place filter kernels** (`dsp/filterloops.ti.c`) | insert chain filter, DJ filter, reverb high-pass, KICK, SNARE, HAT | Enaga's `enaga_svf_process` / `_cascade` / `enaga_one_pole_process` / `enaga_biquad_process` take an `in` and an `out` that may alias, so cl6x must issue the next sample's load after this sample's store: a load (5) plus the path from input to output joins the recurrence. STRATA always filters in place, so these run Enaga's own inline steps over **one restrict buffer** | one-pole ~18 -> ~12 cycles/sample; 24 dB cascades ~30 -> ~20; single 12 dB SVF **no change** (its own state recurrence, ~20, is already as long as the alias chain) |
| **DJ filter in stereo** (same file) | master | both channels' cascades in one loop: two independent recurrences overlap | ~2 x 30 -> ~22 cycles/frame while the DJ filter is on |
| **VA back half fused** (`strata_va_back`, `dsp/valoops.ti.c`) | every VA MONO and VA POLY voice | filter, amp envelope and output tail were three passes, each recurrence-bound (cascade ~30, envelope ~15, gain ramp ~5 cycles/sample) plus three loop prologues per 16-frame slice; one loop overlaps them, so a sample costs about the slowest chain | LP24: ~880 -> ~350 cycles a slice, **~2,100 cycles (~0.4 points) per voice per block**, so VA POLY from 2.16 to about **1.7 points a voice**; ~5 points across the 12-voice budget. Less in the 12 dB modes |
| **SAMPLE's interior read** (`dsp/sampleloops.ti.c`) | every SAMPLE voice not streaming | the Hermite read loop was C++, so GCC compiled it in every build: M2's situation exactly. Same expressions, now cl6x | M2's 1.5-2x on the loop: roughly ~25 -> ~6-8 cycles/sample mono, ~0.2-0.3 points per sounding voice |
| `STRATA_TI_PACKED` (**off**) | SAMPLE and GRAIN stereo taps | a stereo int16 frame as one unaligned 32-bit load and `DOTP2` by (1, 1): L + R in one instruction instead of two loads and an add. These loops are load-bound (two .D units, eight taps a stereo Hermite sample) | stereo SAMPLE read ~8 -> ~5 cycles/sample; GRAIN stereo similar. Exact in integers, but only cl6x can run it, hence off |
| `STRATA_TI_HINTS` (**off**) | every new kernel | `MUST_ITERATE(1)` on loops whose function has returned for n <= 0: cl6x can drop the zero-trip guard. No larger minimum or multiple is true in general, because slices are cut at trigs and gates | a few cycles per call; probably under 0.3 points in total. Measured to decide, not assumed |

**Not done, and why:**

- **`_rcpsp` for `enaga_reciprocal`** in the drum shapers (an 8-bit hardware estimate and two
  Newton steps instead of a bit trick and three). Saves two multiplies of about twenty in KICK's
  shaper, changes the sound by an ulp the host cannot reproduce, and so could not be checked by
  the golden renders. Not worth it.
- **Rewriting Enaga's oscillators, envelope or SVF** (CLAUDE.md forbids touching `third_party/`).
  The kernels above call Enaga's own inline steps (`enaga_svf_step`, `enaga_one_pole_step`,
  `enaga_biquad_step`), so a pin bump that changes a filter changes STRATA with it; the envelope
  body is the one copy, and `va_the_fused_back_half_is_bit_exact_against_filter_envelope_and_tail`
  fails if Enaga's envelope ever moves away from it. Two upstream suggestions follow from this
  pass and are worth an Enaga issue once tonight's report backs them: in-place variants of the
  filter block functions with one restrict buffer, and the envelope's decay as a closed form.
- **Pairing VA POLY voices** in one loop (two voices' filters side by side, as the DJ filter's
  channels are). The next lever after the fusion, and a bigger rewrite of `VaVoice::run`; wait
  for `tools/ti_loops.py` to say whether the fused loop is still recurrence-bound.
- **TI's DSPLIB.** Its float kernels are FIRs, FFTs, matrix and vector maths, none of which STRATA
  runs per sample; its filters are biquads in a different form. It would add a TI library to the
  package, which the licence section above was careful to keep out, for nothing STRATA needs.

#### Tonight, on Roland's PC (WSL, cl6x)

| # | What | How | Record |
| --- | --- | --- | --- |
| E8 | Per-loop pipelining report | `python3 -B tools/ti_loops.py --enaga` and again with `-D STRATA_TI_HINTS=1 -D STRATA_TI_PACKED=1` | paste both tables here. Any `NOT PIPELINED` line is the next fix; `bound = recurrence` on a hot loop says pairing would pay |
| E9 | A/B of the whole pass | `bash tools/ti_ab.sh --gcc` (about an hour: six variants x six scenarios x two compilers, plus renders) | the two load tables it prints, and its audio check. **Expected: every variant `identical`.** A difference means cl6x reassociates differently in a fused loop than in separate ones (`--fp_reassoc`), and is a finding to bring back, not a reason to merge a flag |
| E10 | VA POLY per voice after the pass | E2's method (MIN7 vs MIN11 in `groove()`), on `head` | was 2.16 cl6x / 3.82 GCC; expected ~1.7 cl6x |

#### Tonight's results (2026-11-22, Roland's PC, cl6x 8.5.0.LTS, emulator 11ac9a0)

`tools/ti_ab.sh --gcc` on 426a4b5 (main + #65 + #17). `base` did not build (a tic6x GCC ICE in
`core/factory.cpp` on the older tree, fixed by PR #71), so there is no before/after column yet.

| Scenario, cl6x | nofuse | fused (head then) | hints | packed |
| --- | --- | --- | --- | --- |
| m3 | 25.24% | 23.48% (-1.76) | 23.45% | 23.48% |
| m1 / m7 / factory / samples | 25.96% | 24.27% (-1.69) | 24.25% | 24.27% |
| ambient | 31.62% | 29.78% (-1.84) | 29.75% | 29.78% |

GCC only: 49.16 -> 48.47 (m1), 44.12 -> 43.25 (m3). **Audio:** with GCC every variant is
identical. With cl6x, `hints` and `packed` are identical to the fused head, but the fused head
and `nofuse` differ on 365,891 of 401,018 samples, worst 1.44 of full scale.
`tools/render_diff.py` then compared each cl6x render with its GCC render: **the fused head built
by cl6x is bit-identical to GCC's; the unfused path built by cl6x is the one that departs** --
from GCC and from the fused head in the same way. Its first difference is tiny (6.2e-5 of full
scale at 0.366 s), and from 0.25 s on the difference is the size of the signal while each
window's peak and the RMS stay identical: the two renders play the same notes with state or
phase drifted apart, not a voice gone silent. So the fusion stays on, and the open question is
the old three-pass path under cl6x -- which is what the unit has run until #61, and is still how
Enaga's `enaga_svf_cascade`, `enaga_svf_process` and `enaga_envelope_render` are built for every
caller that uses them. Being chased in the vectorisation thread (cl6x `--fp_reassoc` on Enaga's
library first: a rounding difference that flips a level threshold, such as `VaVoice::sounding()`
deciding whether the next note resets the oscillator phases, would look exactly like this).

**Corrected the same evening, and the fusion is OFF again (PR #73).** A clean rerun
(`reassoc_check.sh`: one worktree, every build from scratch, 4 s renders compared with the GCC
build of the unfused path) found the opposite of the paragraph above: **cl6x and GCC render the
unfused path identically** (with and without `--fp_reassoc=off`), and **the fused loop built by
cl6x is the one that departs** -- first by 6.2e-5 of full scale at 0.365 s, then by the size of
the signal with peaks and RMS unchanged. The earlier cl6x-vs-GCC comparison was on the ti_ab
renders and cannot be reproduced; this rerun is the one to trust. The suspect is cl6x
reassociating the fused loop's float arithmetic (it reorders freely by default), giving a
rounding difference that tips a voice threshold (`VaVoice::sounding()` decides whether the next
note resets the oscillator phases). The deciding run is the fused build with `--fp_reassoc=off`.
Until then the unit runs the unfused path, which every build renders the same.

**Decided (same evening): it is not rounding, and the fusion stays off.** The fused loop built
by cl6x with `--fp_reassoc=off` departs from GCC in exactly the same way (366,019 of 401,018
samples, first at 0.3646 s); the GCC device build of the fused loop is identical to the unfused
path. The C674x has no fused multiply-add, so contraction cannot explain it either. What is left
is cl6x compiling `strata_va_back` to something other than its C -- a compiler bug, or undefined
behaviour in the kernel that GCC happens to tolerate -- and neither is acceptable in the audio
path. To bring the ~1.7 points back: build `valoops.ti.c` with cl6x at `-O2` and `-O0` to see
where the result changes, read the pipelined loop in the `-k` assembly, and only then report a
cl6x bug or fix the kernel. Not before v0.1.

`tools/ti_loops.py --enaga` confirmed the in-place reasoning: Enaga's `enaga_svf_cascade` has a
54-cycle version (in and out may alias) beside its 21-cycle one, and an in-place call gets the
54; `strata_svf_cascade_inplace` is 21. `enaga_one_pole_process` 18 vs `strata_one_pole_inplace`
13, `enaga_biquad_process` 27 vs 9. `hints` buys 0.02-0.03 points and `packed` nothing, so both
stay off. Not pipelined: `strata_antialias_stereo` and `strata_kill_eq`'s second loop (no
schedule found), `strata_long_delay_process` and `strata_hall_process:153` (control code in the
loop), and Enaga's `enaga_oscillator_sync_add:177` (control code).

**Turning a flag on** is one line in `dsp/tihints.h`, and needs all three: E9's audio check says
`identical` for that variant, its load column is lower than `head` in the scenarios it touches
(`samples` for PACKED; all of them for HINTS), and `make -C host test` still passes. Then record
the figures here and move the flag's row in the table above to "on".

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

### The ASR page: held notes on the VAs (2026-11-23, host only)

VA MONO and VA POLY read four more bytes (ATK SUS REL FSU, params 24-27) in `VaSettings::make`,
once a block, into the same four `EnvelopeShape::make` calls as before: the control-rate cost is
unchanged, and **the per-sample code is untouched** -- the same oscillators, filter, envelope
render and tail, with an envelope whose sustain level is no longer 0. VA MONO gained VA POLY's
gate countdown (one compare and subtract per control slice while a gate counts). All four bytes
at 0 is bit-identical to before: `golden_dense_retriggers` and every VA golden render pass
untouched, so A01 and the factory content cost exactly what they did.

What changes is **how long a voice lives**. With SUS up a chord holds for its LEN (up to 64 steps)
or for as long as pads are held, and REL up to 8 s extends the tail, so far more notes overlap
than DEC alone ever allowed. The ceiling is still the shared budget of 12 POLY voices
(`Engine::kPolyVoiceBudget`, 2.16 points each with cl6x, 3.82 GCC-only: ~26 / ~46 points at the
cap), and above it the CPU guard (PR #83) lowers the cap. Expect held pads to sit at the cap far
more often than stabs did, so U10 (six held pads over A01) is the reading that matters.

**E12, measured on Roland's PC (2026-11-23, main 5120347, emulator):** `tests/scenario_asr.sh`
walks EDIT to the ASR page on a drum and on VA POLY with every byte 0; the held-chord build sets
track 7's `params[25] = 100` (SUS) and `params[26] = 90` (REL, about 1.9 s) in `factory_kit`
(core/factory.cpp) for one `scenario_factory.sh` run, then reverts.

| Build | cl6x | GCC only |
| --- | --- | --- |
| `scenario_factory.sh` (A01 as shipped) | 26.15% | 49.32% |
| `scenario_asr.sh` (ASR page, all 0) | 26.15% | 49.32% |
| `scenario_factory.sh`, A01's stabs held (SUS 100, REL 90) | 29.75% | 54.03% |
| Held chords cost | **+3.60** | **+4.71** |

"Off" matches A01 exactly with both compilers, as the bit-exact host renders promised. Holding
A01's stabs costs 3.6 points with cl6x: under two extra voices' worth at 2.16 a voice, because
A01's stabs are spaced and few overlap. Six held pads over A01 (U10 on the unit) can still reach
the 12-voice cap; that reading is the one that matters.

### A05 PAD: held chords as factory content (2026-11-23, host only)

A05 (core/factory.cpp, `pad`) holds a VA POLY chord through every bar with REL 2 s, so the chord
track never goes idle: four or five voices hold, and six for the moment after each change. The
voicings share notes, so a change never needs a seventh voice and nothing is stolen
(tests/test_factory.cpp checks the union of each pair). The rest of the pattern is lighter than
A01: four kicks, four closed hats, an occasional open hat and rim, a three-note bass a bar, no
clap or loop.

Estimate, from E12 and the per-voice figure: six held voices are 6 x 2.16 = 13 points cl6x (23
GCC-only) for the chord track, against A01's stabs at a few voices for a fraction of the bar. A01
measures 26.15% / 49.32%, and holding its stabs added 3.60 / 4.71, so A05 should land near **30%
cl6x and 52-55% GCC-only**: under 60% either way, the GCC figure closest to it. Host render
(`make -C host render`): the mix peaks at -1.2 dBFS, RMS -16.7 (A01: -17.0), the chord stem 2 dB
under the kick. `tests/scenario_pad.sh` measures it; it has not run (the cloud cannot build the
toolchain).

| Build | cl6x | GCC only |
| --- | --- | --- |
| `scenario_pad.sh` (A05 PAD) | | |

### Freeze and bounce (2026-11-23, host only)

FREEZE (FUNC menu) records one track's machine output, before its chain, for 1/2/4/8 bars and
then plays that loop from RAM (dsp/frozenloops.ti.c: one int16-to-float multiply-add a frame,
branch-free, with a gain ramp at freeze and unfreeze). The machine is killed and skipped while
the track is frozen; the chain, sends and duck stay live. Estimate: a six-voice VA POLY track is
6 x 2.16 = 13 points cl6x (23 GCC-only); its frozen loop is one sequential 2-byte read a frame,
about 0.5 points either way, so freezing a held pad saves about 12 points cl6x (22 GCC-only).
While the take records the track costs what it did plus one copy of the block.

Bounce (RESAMPLE source TRK 1-8) taps one track after its chain, before the duck: one block copy
only while a bounce records, nothing otherwise.

Memory: frozen loops use their own pool slots (8-15) out of the 64 MiB sample budget, at 2 bytes a
frame mono: 8 bars at 120 BPM is 16 s, 1.5 MiB a track.

`tests/scenario_freeze.sh` freezes track 7 of the default beat (`--pad`: of A05 PAD, the held
chord) and prints the app's `ld <avg> <max>` lines (one a bar, app/app.hpp) after the freeze;
`--baseline` freezes and then unfreezes, and prints the bars with track 7 live again. The app
logs four bars, from the second whole bar after the change, and only after a freeze or unfreeze:
four bars are one pass of A05 (a chord a bar, four or five notes each), so both runs measure the
same chords; and the skipped bar lets an unfrozen chord track come back with its release tails.
#110 logged half-second windows after PLAY and pattern changes too, which pushed early lines out
of Enaga's 16-line log ring and broke six other scenarios' log checks; #114 fixed that but its
baseline windows began right after the unfreeze, before the next chord. The first version printed a "last block" figure that the emulator's
report does not have, so it always read 0.00%.

Measured on Roland's PC at f5d66dd, cl6x, A01 (factory beat), track 7 frozen, with a temporary
windowed log of the same kind (375 polls a window):

| Window | Live | Frozen |
| --- | --- | --- |
| max, three bars compared | 27.0 / 25.3 / 24.4% | 19.0 / 18.4 / 17.2% |
| average | 13.96% | 13.38% |

Freezing A01's chord track saves about **7 points at the peaks and 0.6-0.7 on average**: A01's
stabs sound for a fraction of each bar, so the saving lands where they do. Recording the take
costs about 0.3-0.4 points while it runs.

The held pad is the case freezing is for. `scenario_freeze.sh` on Roland's PC (cl6x, PR #115 head
da99883, 8.2 G cycles a run, all four runs OK, no overruns), four bars from the second whole bar
after the freeze or unfreeze, one pass of A05's four chords, avg/max % a bar:

| Run | avg | max | bars |
| --- | --- | --- | --- |
| A05 live (`--pad --baseline`) | 21.23% | 26.9% | 21.4/26.9 21.5/26.9 20.4/25.4 21.6/26.9 |
| A05, track 7 frozen (`--pad`) | 10.10% | 15.7% | 9.9/15.7 10.1/15.7 10.3/15.7 10.1/15.7 |
| A01 live (`--baseline`) | 14.22% | 26.4% | 14.1/25.5 14.3/25.6 14.3/26.4 14.2/26.2 |
| A01, track 7 frozen | 13.45% | 19.1% | 13.4/18.4 13.4/18.4 13.5/19.1 13.5/19.1 |

Freezing A05's held chord **halves the load: 11.1 points off the average and 11.2 off the max**,
close to the estimate of 12. Freezing A01's stabs saves 0.8 on average and 7.3 at the peaks. The
bars spread by at most 1.1 points, so these compare like with like. Earlier readings with
half-second windows (#110: A05 live 20.27%, #114: 17.29%) covered different bars in the live and
frozen runs and are superseded. The peak since boot is 26-27% in every run, because it includes
the bars before the freeze. GCC-only figures were not taken (cl6x ships).

### The OSC page and the VA sound rework (2026-11-23, host only)

VA MONO and VA POLY got an eighth EDIT page, OSC (WAV OS2 SUB DRV, params 28-31), a new RES
curve that reaches self-oscillation, and a pre-filter drive. What it does to the per-voice code:

- **OSC 2 is no longer always on.** The old voice ran a +19-semitone pulse hard-synced to OSC 1 on
  every note, the costliest stage in the voice (va.cpp's table). Now it runs only when OS2 is in
  its sync half (64-127); OS2 1-63 runs a second plain saw instead (cheaper than sync), and OS2 0
  runs nothing. OSC 1 is a saw or a PolyBLEP pulse, about the same cost.
- **The sub is skipped at SUB 0.** It was always on.
- **The resonance limiter is free per sample.** It reads the resonant stage's two state values at
  the end of each 16-frame slice and raises k for the next one. (A band clip inside the SVF
  recurrence was tried first and cost 2.3x on the host: dropped.)
- **DRV > 0 swaps Enaga's block filter for `strata_va_drive_filter`** (dsp/valoops.ti.c): the same
  SVF steps with one `enaga_soft_clip` per sample before them. DRV 0 keeps Enaga's own loops.

Host bench (x86, GCC -O2, 64-frame blocks, ns per output sample, old voice vs new):

| Patch | Old | New | Change |
| --- | --- | --- | --- |
| VA MONO, factory ROLL (saw, SUB, a little DRV) | 25.2 | 20.1 | -20% |
| VA MONO, worst case (pulse, OS2 sync, SUB, DRV up, LP24) | 25.5 | 25.7 | +1% |
| VA POLY 6 voices, factory STAB (saw + sub) | 116.2 | 77.1 | -34% |
| VA POLY 6 voices, worst case (as above) | 126.9 | 132.7 | +5% |

So the factory beat should get cheaper (its bass and chord dropped the synced pulse), and a voice
with every OSC option turned on costs at most about 5% more than the old fixed voice: on the
2.16-point cl6x figure, about 0.1 point a voice, 1.3 points at the 12-voice cap. The 12-voice
budget and the CPU guard stay as they are. Measured on the emulator 2026-11-28 (the table below);
not on the unit:

**E13, to measure on Roland's PC (emulator):** `tests/scenario_osc.sh` (walks EDIT to the OSC page
on a drum and on VA POLY, A01 as shipped) against `scenario_factory.sh` from the commit before the
OSC page, both compilers. Then the worst case: temporarily set tracks 6 and 7 in `factory_kit`
(core/factory.cpp) to `params[28] = 64` (WAV, pulse), `params[29] = 100` (OS2 sync),
`params[30] = 102` (SUB) and `params[31] = 64` (DRV), one `scenario_factory.sh` run each compiler,
and revert.

| Build | cl6x | GCC only |
| --- | --- | --- |
| `scenario_factory.sh`, before the OSC page | 26.15% | 49.32% |
| `scenario_factory.sh`, same commit as below (2026-11-28, `db96b69`) | 23.62% | 45.36% |
| `scenario_osc.sh` (A01 as shipped, new voice) | 23.62% | 45.36% |
| `scenario_factory.sh`, tracks 6 and 7 at the worst case | 25.84% | 54.28% |

### WAVE MONO and WAVE POLY (2026-11-23, host only)

The wavetable voice is the VA voice with its oscillators swapped for one or two readers of two
neighbouring int16 frames (dsp/waveloops.ti.c: two linear interpolations and a crossfade a sample,
branch-free, ready for cl6x). The filter, the envelopes, the sub and the tail are the VA's.

Host, x86 GCC -O2, a six-note held chord on one POLY machine, nanoseconds per voice per 64-frame
block, best of two runs (noisy; the ratios are what to read):

| Voice | ns / voice / block | vs VA saw |
| --- | --- | --- |
| VA, saw, OS2 off | 857 | 1.00 |
| VA, saw, OS2 detune | 901 | 1.05 |
| VA, saw, OS2 sync | 1,169 | 1.36 |
| WAVE, one reader | 1,121 | 1.31 |
| WAVE, DET (two readers) | 1,291 | 1.51 |
| WAVE, DET and WRP | 1,591 | 1.86 |

So a WAVE voice costs about what a synced VA voice does, and the worst knob setting (DET and WRP
together) about 1.4x that. Scaled from VA POLY's 2.16 points a voice with cl6x (3.82 GCC-only),
expect roughly **2.2-3.0 points a voice with cl6x and 4-5 GCC-only**, unmeasured. WAVE POLY shares
VA POLY's budget of 12 voices and the CPU guard sheds its voices the same way, so the worst case is
twelve voices at the upper figure, about 9 points above twelve VA voices. If the emulator says
more, the lever is WRP's loop (`strata_wave_add_warp`, a float index and a compare per sample).

**Boot:** the 16 tables (a float FFT, 256 frames, 10 mip levels) take 25.8 ms on the host. On
the unit they took more than Enaga's 1 s main-loop watchdog (`WATCHDOG_MAIN_MS`), so a build in
`Engine::init` never reached `strata ready`: APP NOT RESPONDING on every boot since #122 (the
build thread, 2026-11-23: ready used to come at 196 M cycles, the watchdog fired at about 568 M).
Since v0.3 nothing is built at boot. Init reserves 8 slots, one per track
(`WaveLibrary::reserve`), and each `App::update` pass asks which tables the WAVE tracks are
sounding (`Engine::step_waves`: the machine and its TBL after kit, scene, lock and LFO) and
builds the missing ones in small pieces for at most 2 ms of the pass. A slot keeps its table while
any track wants it; when a new one is needed and no slot is free, the least recently wanted slot
whose table no track sounds is emptied, and rewritten only after two audio blocks, so the audio
context never reads a half-written table. A project with no WAVE track builds nothing.
#128 built all sixteen at boot a table's frame pair at a time, up to 10% of the build in one
piece: on the unit a pass then outlasted a key press (the emulator holds one for 20 M cycles,
54 ms; keys are sampled every 6 ms between passes), and 16 of 26 scenarios lost or misread their
first presses. A table is now 99 pieces: a recipe, a quarter of a time-domain pair's samples, its
FFT, or one mip level of two frames. On the host the largest is under 1% of a sixteen-table
build (the PLUCK recipe) and most under 0.1%; one table is about 1.6 ms of host time. The
tables are bit-for-bit the old build's, in any slot and order (tests/test_wavetable.cpp). Until a
table is ready the voice plays its sub alone; `wav <TBL>` is logged when it is. RESAMPLE, freeze
and the looper no longer wait for it: the build has its own 0.18 MiB of scratch.

**Memory:** 8 slots of 164,160 bytes (1,313,280) plus 0.18 MiB of build scratch, in place of
2.5 MiB for all sixteen tables: init asks for **95.98 MiB, 24.02 MiB spare** (tests/test_memory.cpp itemises it). User tables from the card,
if they come, would be loaded into the same slots.
FM and STRING, which follow, allocate under 0.1 MiB.

**Prefetch (2026-12-09, engine review):** 16 slots, one for every table (2.5 MiB, 1.25 more).
`Engine::step_waves` builds the tables the WAVE tracks sound first; once those are in, the rest of
the library follows a piece at a time in the same 2 ms of a pass, and no slot is ever emptied, so
a TBL lock, a scene or an LFO on TBL never lands on a table still building (the sub alone, 0.3 s
or more by the review's estimate). No audio cost. A project with no WAVE track builds nothing.
init asks for **105.17 MiB, 14.83 MiB spare**. E14's third row decided it: under about 50 ms to
the first table, the prefetch would buy too little for its 1.25 MiB. It is 78 ms, so it stays.
After the sounded tables the rest of the library follows at about one table every 30-90 M cycles,
the last (MLT) at 1.577 G cycles in `scenario_wave`, with no overruns.

**E14 (emulator):**

| Build | cl6x | GCC only |
| --- | --- | --- |
| `scenario_factory.sh`, same commit (2026-11-28, `db96b69`) | 23.62% | 45.36% |
| `scenario_wave.sh` (WMN bass, WPL chord) | 26.18% | 50.03% |
| the switch to the first table: `mch 6 WMN` to `wav CLS` (2026-12-09, Enaga v0.6.0) | 29 M cycles (78 ms) | not taken |

### WAVE scan (2026-11-28, host only)

The SCAN page moves each WAVE voice's position at control rate: the reader loop is the same, it
only reads another frame pair. Host, x86 GCC -O2, a six-note held chord on WAVE POLY (HARMONICS,
POS 20 to END 120, SPD 3.3 Hz, CRV 90), nanoseconds per voice per 64-frame block, best of nine:

| MOD | one reader | DET (two readers) |
| --- | --- | --- |
| OFF | 1,278 (1.00) | 1,481 (1.00) |
| FWD (holds at END) | 1,264 (0.99) | 1,498 (1.01) |
| LOOP | 1,306 (1.02) | 1,553 (1.05) |
| SINE | 1,328 (1.04) | 1,568 (1.06) |
| DRFT | 1,308 (1.02) | 1,557 (1.05) |

The first version worked the shape out every control step and cost 12-24% of a voice with CRV
off 64: CRV's power and SINE's cosine, four a block. It is now worked out every fourth step and
ramped between, two a block. So a scanning voice costs up to about 6% more than a still one:
scaled from the WAVE estimate above, about 0.15 points a voice with cl6x, under 2 points for all
12 POLY voices scanning. MOD OFF costs nothing.

**E18, emulator on Roland's PC (2026-11-28, `68ff9dd`), peak load, all passed:**

| Build | cl6x | GCC only |
| --- | --- | --- |
| `scenario_factory.sh`, same commit (bass and chord on VA) | 23.80% | 45.51% |
| `scenario_wave.sh`, same commit (WMN bass, WPL chord) | 26.40% | 50.44% |
| `scenario_wavescan.sh` (WMN WOBBLE scanning, SCAN page drawn) | 25.65% | 45.52% |

`scenario_wavescan` switches only the bass to WAVE, and the chord stays on VA POLY. So its
like-for-like baseline is `scenario_factory`, not `scenario_wave`. Against it, one scanning WMN
voice and the SCAN page cost +1.85 points with cl6x and +0.01 GCC-only, and that includes WAVE
in place of VA on the bass. That fits the host estimate of at most ~0.15 points for the scan
itself. The worst case is still `scenario_wave` at 50.44% GCC-only, under the 60% target.

### FM4 (2026-11-23, host only)

Four sine operators a sample in one branch-free network (dsp/fmloops.ti.c). The first version
used `enaga_sin_turns`, a polynomial with a float floor: on the host that made an FM voice about
3.5x a VA voice, because the four sines of a sample form a chain (each modulates the next) and
the loop waits on their latency. Each sine is now a 1024-point table read with linear
interpolation (error under 5e-6, the polynomial's), the modulation joining the operator's
integer phase: no float floor, and about 4.7x cheaper a sine on the host.

There are two loops. With FBK up, operator 4 reads its own previous sample, so one sine sits in
a loop-carried chain and cl6x cannot overlap samples; with FBK at 0 for the slice,
`strata_fm_add_free` has no such chain and the pipeliner can overlap samples. Half the factory
sounds use FBK.

`ti_loops.py` on Roland's PC (cl6x, 2026-11-23):

| Loop | rec | res | ii | cycles a sample |
| --- | --- | --- | --- | --- |
| `strata_fm_add_free` (FBK 0) | 4 | 14 | 25 | 25 |
| `strata_fm_add` (FBK up) | 34 | | 35 | 35 |

FBK 0 runs at ii 25 against a resource bound of 14: most likely register pressure (four
operators' phases, increments, indices and links live at once), so splitting the loop or
keeping fewer values live is the next lever there. With FBK the recurrence (34) sets the pace,
as expected. A voice is then about 1,600-2,240 cycles a 64-frame block in the loop.

Host, x86 GCC -O2, a six-note held chord, nanoseconds per voice per 64-frame block (noisy; read
the ratios):

| Voice | ns / voice / block | vs VA saw |
| --- | --- | --- |
| VA POLY, saw | 795 | 1.00 |
| FM4 A1 (stack), FBK 0 / FBK 60 | 1,269 / 1,395 | 1.60 / 1.75 |
| FM4 A5 (two pairs), FBK 0 / 60 | 1,278 / 1,395 | 1.61 / 1.75 |
| FM4 A8 (organ), FBK 0 / 60 | 1,269 / 1,335 | 1.60 / 1.68 |
| FM4, the polynomial sine (before) | 2,600-3,400 | 3.3-4.3 |

Scaled from VA POLY's 2.16 points a voice with cl6x (3.82 GCC-only): roughly **3.5-3.8 points a
voice with cl6x and 6-7 GCC-only**, unmeasured, and possibly better with cl6x on the FBK 0 loop.
FM4 counts as one voice in VA POLY's budget of 12 (the design's "half a voice" assumed a cheaper
voice; measured on the host it is not). The worst case is twelve held FM voices: about 17 points
above twelve VA voices on the host ratio. The CPU guard sheds FM voices the same way it sheds VA
POLY's, so the block stays inside the budget; the cost is notes, not dropouts. If E15 says FM4 is
too dear, the levers are the control-rate work every 16 frames (`FmVoice::run`: a `semitones`,
three reciprocals and an `exp2`, cacheable per note) and running the voice at kControl 32.

**Memory:** a 4 KiB sine table (BSS) and 856 bytes a track for the machine: nothing new on the
heap beyond the engine growing by 6.8 KiB.

**E15, to measure on Roland's PC (emulator):**

| Build | cl6x | GCC only |
| --- | --- | --- |
| `scenario_factory.sh`, same commit | 26.27% | 47.62% |
| `scenario_fm.sh` (FM4 on the chord track) | 26.27% | 50.10% |
| `scenario_factory.sh`, 2026-11-28 (`db96b69`) | 23.62% | 45.36% |
| `scenario_fm.sh`, 2026-11-28 | 24.68% | 49.74% |

Taken 2026-11-27 with the chain-wide index cap (`fm_index_cap`); on `main` before it,
`scenario_fm.sh` read 26.69% cl6x and 50.37% GCC-only, so the cap costs nothing measurable (a
16-step bisection only when the note or a knob changes). The cl6x peak equals the factory beat's:
the chord track is not where the peak lands.

### The GRAIN rework (2026-11-23, host only)

Nothing in `dsp/grainloops.ti.c` changed, so the per-grain, per-sample cost is what it was. What
did change is all control rate:

- **SCN** adds a float multiply-add, a truncation and an integer modulo per sub-slice while the
  voice schedules: a few cycles a block.
- **PSP** picks each grain's own step at its onset: in the detune zone one `semitones()` (an
  `exp2` polynomial) and one `reciprocal()` per spawn, in the octave zone one add and compare.
  At the densest setting (DEN 127, 16 ms grains) that is about 500 spawns a second, under 10
  spawns a block.
- **ATK/SUS/REL** only change the shape `Envelope::render` already runs, plus a LEN countdown.
- **Longer grains** (SIZ to 680 ms) do not cost more per sample: the grain count is DEN's, and
  the pool is still 8.

Host check (x86, GCC -O2, the machine alone, 120 s of a full 8-grain cloud of the A05 mix, three
runs each): v0.3.0 251-304 ms, now 254-331 ms with SCN 127 and PSP in either zone, inside the
run-to-run spread. The emulator figure is E16, owed on Roland's PC; GCC-only and cl6x should both
match a dense v0.3.0 cloud.

**E16, cl6x (2026-11-23, main `ce5fc6b`, the v0.3.1 build):** `scenario_grain` (track 8 on GRAIN,
SHIMMR) peaks at **25.15%** against `scenario_factory`'s 24.52% on the same commit: SHIMMR costs
about 0.6 points over the default beat. On 2026-11-28 (`db96b69`) `grain` read 24.37% cl6x and
52.04% GCC-only against the beat's 23.62% and 45.36%. On the same run `scenario_wave`
reads 28.64% (was 27.3% on v0.3.0), because a switch to WAVE now loads its default sounds (table
CLS on the bass, HRM on the chord) instead of reading the VA kit's bytes.

The level rose 6 dB (kHeadroom 0.5 to 1.0), which costs nothing but moves the worst case: a
full-scale constant hammered every block now peaks at about 3.2 into the insert chain (was 1.6),
and the arithmetic ceiling is 8. Real material at LVL 127 peaks well under 1
(`/mnt/project-files/grain-renders`).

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

### cl6x flags on STRATA's loops (2026-12-04, emulator, cl6x)

STRATA's own `*.ti.c` loops can take cl6x flags on top of Enaga's `TIFLAGS` (`-O3`, far data):
`TI_FLAGS` in `tools/enaga_cached.py`, or `STRATA_TI_FLAGS` for one build. Enaga's DSP library
keeps Enaga's flags. `tools/ti_ab.sh` tried three on Roland's PC (at `8a246d4`, Enaga 0.4.0, one
emulator at a time), each against the build without them:

| Scenario | no flags | `--opt_for_speed=5` | `--fp_mode=relaxed` |
| --- | --- | --- | --- |
| `factory` | 27.71% | 27.50% | 27.71% |
| `genload` | 32.31% | 32.10% | 32.31% |
| `genall` | 43.59% | 43.38% | 43.59% |
| `stack` | 42.80% | **42.14%** | 42.80% |
| `energy` | 35.59% | 35.38% | 35.59% |
| `ambient` | 29.33% | 29.12% | 29.33% |
| `fm` | 29.85% | 29.63% | 29.85% |
| `grain` | 28.80% | 28.59% | 28.80% |
| `wave` | 31.91% | 31.69% | 31.91% |

- `--opt_for_speed=5` saves exactly 1,058 cycles a block in eight scenarios and 3,261 in `stack`,
  and the render of the default beat is identical to the sample. On Enaga 0.5.0 (every scenario,
  emulator `4768bf3`), `prep_slice` rose 1.91 points with it (28.38% to 30.29%, the same on a
  rerun) and `tests/load_baselines.txt` failed the run. Both the gain and the rise came from one
  file: with `STRATA_TI_FLAGS_EXCEPT=scopeloops.ti.c` every scenario read its baseline to the
  hundredth. At Enaga's flags cl6x did not inline `scopeloops.ti.c`'s static helper, so the loop
  kept two calls a frame and was not pipelined; the flag inlined it. The helper is written into
  the loop instead, with `restrict` pointers, and `TI_FLAGS` stays empty.
- With the loop fixed (pipelined at ii 4, no calls), 92 of 93 scenarios fell by up to 0.30 points
  and `prep_slice` rose 1.83 again, to 30.21%. That rise is phase, not cost: shifting the
  scenario's keys 1 M cycles after PLAY gives 28.08% with the new loop and 28.38% with the old one.
  Opening PREP on a zone does a one-off piece of work that either fits in one block or straddles
  two, depending on where the block boundary falls; a block 900 cycles shorter moved it into one.
  So PREP's open can read about 30.2% in one block under either loop, well under the worst case.
  The baselines take this run's figures, `prep_slice` at 30.21%.
- `--fp_mode=relaxed` changes nothing, to the cycle: these loops have no reassociation cl6x was
  holding back. Not used.
- `--speculate_loads=auto` does not link: cl6x marks the object with a TI build attribute that
  `tic6x-elf-ld` will not merge ("object has vendor-specific contents"). Not usable with Enaga's
  GNU link.

The app image is 2,300,928 bytes with and without the flags.

### Later milestones

| Milestone | Target | Measured (cl6x) | Measured (GCC) | Date |
| --- | --- | --- | --- | --- |
| M1, 4-track beat at 130 BPM | under 15% | | 33.07% emulator, all 8 tracks, a 4-note chord on one | 2026-11-21 |
| M2, 8 tracks worst case | under 40% | | | |
| M6, everything worst case | under 60% | | | |

The M1 row is above its 15% target in the emulator, which does not settle it: there is no cache
model here and the unit's figures in the table above this one were measured with caches on. It is
the first thing a unit session should re-measure.

## Memory

Budgeted in `docs/SPEC.md` at about 76 MiB of the ~124 MiB app heap. The heap figures below are
what the code asks for in `init()`; the image figures are read off the linked ELF.

**The 85 MiB does fit.** The emulator boots the app to `APP RUNNING` rather than `APP INIT
FAILED`, and `App::init` returns false if any of those allocations fails -- so all three
scenarios passing is also the memory check. It is still worth re-checking on the unit, where the
heap is the real one. M4 and M5 together take 64 MiB for the sample region, 27.5 MiB of loader staging (18 MiB before
2026-11-22, when the 30 s limit became 30 s of a file at up to 96 kHz) and 2.93 MiB
for the beat-repeat ring, which is 94.5 MiB before anything else, against a spec table that did not
count the staging at all.

| Use | Budget | Measured |
| --- | --- | --- |
| Samples, int16 (32 MiB default, 64 MiB ceiling) | 32-64 MiB | **64 MiB** reserved at init, from the heap. The CEILING, not the default: a project may raise its budget long after `init()` is over, and CLAUDE.md allows no allocation after it |
| Sample loader staging (M4) | not budgeted | **13 MiB since 2026-11-23** (raw_ became one 2 MiB chunk: every bigger file was already read in chunks; init 97.05 MiB, 22.95 MiB spare). Before: **27.5 MiB**, from the heap: 16.5 MiB for one whole file (`files::load` wants a buffer for all of it; 30 s of 96 kHz stereo 24-bit plus 64 KiB of chunks) and 11 MiB for a resample's int16 source (30 s of 96 kHz stereo). Sized from `docs/SPEC.md`'s own 30 s in-RAM limit counted in the FILE's length, and a FIXED cost rather than a per-sample one. Was 18 MiB when the limit was counted in 48 kHz frames. `tests/test_memory.cpp`: init is 101.2 MiB of a 120 MiB heap, 18.8 MiB spare against an 8 MiB headroom rule. **Worth checking against the heap on the unit** -- 64 + 27.5 is 91.5 MiB of the ~124 MiB |
| Beat repeat ring (2 bars at 60 BPM, stereo float) | 2.93 MiB | **2.93 MiB** (3,072,000 bytes) reserved at init. Below 60 BPM the ring holds less than two bars, which costs nothing: the longest loop offered is a quarter note, 3 s even at 20 BPM |
| Delay and reverb buffers | 2 MiB | **1.10 MiB** in Enaga's classic StereoDelay and Reverb, plus **4.99 MiB** for the ambient modes (2026-11-22): the LONG delay's 12 s of stereo float and its all-pass rings (4.44 MiB) and the HALL's lines (0.55 MiB). `tests/test_memory.cpp`: init is **109.1 MiB** of the heap, **10.9 MiB spare** against the 8 MiB rule |
| Patterns, kit, scenes, 16 undo levels | 2 MiB | **~148 KiB** so far: 17 whole-pattern undo snapshots (~140 KiB) plus the live pattern and the clipboard. In bss, not the heap |
| Recording ring and stream buffers | 1 MiB | **1.13 MiB**: four 256 KiB `files::Stream` rings from the heap (streaming, 2026-11-22), plus eight 16 KiB frame fifos in the engine (bss). The take is not here: it is `Capture`'s own 5.49 MiB. `tests/test_memory.cpp`: init is now **102.2 MiB** of the heap, 17.8 MiB spare |
| App image, voice pools, UI | 4 MiB | **396 KiB** of text, 52 bytes of data and **1.21 MiB of bss** in the linked ELF (`tic6x-elf-size`). The bss is mostly the live Project at 1.03 MiB plus the undo stack; the 85 MiB above is heap, taken in init() and not in the image |

## Build and check times

Where a PR's wall time goes on Roland's PC (16 threads, WSL, worktree on `D:`), measured
2026-11-28 while other threads were building (load 6-14), so read them as typical, not best:

| Step | Time | Note |
| --- | --- | --- |
| `make -C host build -j8`, fresh | 32-44 s | 29 s from a copy on WSL's own disk: the `/mnt/d` mount costs about 1.5x |
| `make -C host test`, one process | 15.5 s | 4.4 s as 8 shards, the default since this change (`JOBS=1` for one process) |
| `make -C host warn -j8`, fresh | 22-35 s | incremental after that |
| `tools/build.sh`, cl6x, nothing cached | **138 s** | Enaga's build_app compiles every source one after the other |
| `tools/build.sh`, GCC-only, nothing cached | 47 s | the same, without cl6x (35 s in a 4-core cloud session) |
| `tools/build.sh`, whole-app cache hit | 2 s | |
| one scenario, alone | 12-40 s | most of them; `visuals` 120-190 s, `gen`, `genload`, `freeze`, `ambient` 100-175 s |
| one scenario, five runs at once | up to 226 s | `launch` took 49 s alone and 226 s when five threads ran scenarios at -j 4 |
| full pass, `-j 4`, cl6x | about 15 min | 66 scenarios; sum of the scenario times about 3,000 s; twice that for both compilers |
| full pass, `-j 2`, slot queue off | 1,010 s cl6x | 92 scenarios, 2026-12-02 (`docs/SCENARIO_LOG.md`) |
| full pass, `-j 2`, one emulator slot | 2,693 s cl6x, 2,364 s GCC-only | 94 scenarios, 2026-12-04 (`docs/SCENARIO_LOG.md`) |

So the scenarios are the cost, then the uncached cl6x build. What the check loop does about it
(CLAUDE.md, "The check loop"):

- **A PR runs `tools/scenarios.sh --changed`**: the scenarios naming a changed file, the load set
  after a DSP change and four smoke scenarios (`tools/scenario_pick.py`). A one-file core change
  picks 4-6 of 94 (2026-12-06), a DSP file 9-15, a change to the harness all of them. The full pass moved to
  `main` after a batch of merges, before a card and before a release.
- **Load baselines** (`tests/load_baselines.txt`, `tools/load_baseline.py`): every run checks each
  scenario's peak against its last accepted figure for that compiler and fails on a rise of more
  than 1 point, so a change that costs five points in one scenario no longer passes because it
  stays under 60%. The emulator counts guest cycles, so the figures do not drift between runs.
- **Machine-wide emulator slots** (`STRATA_EMU_SLOTS`, seven of every eight cores): scenario runs from
  every worktree queue for the cores instead of all slowing down at once.
- **The device build caches each object** (`~/strata-build/cache/obj`, keyed by the source, every
  header beside it and in Enaga's `include/`, the compiler and its flags without the include
  path), shared by every worktree, and compiles the misses side by side (`STRATA_BUILD_JOBS`,
  default up to 8). A one-file change recompiles one object; a header change recompiles the app
  in parallel. The `.cpp` objects are GCC's in both builds, so a GCC-only build after a cl6x one
  compiles only the `*.ti.c` loops.
- **The Python-driven scenarios** (`gen`, `genload`, `shortcuts`, and `freeze`, `playmode`,
  `triplets` through `tools/emu_drive.py`) get compiled blocks like the rest
  (`enaga_cached.wrap_emulate`); they were the slowest scenarios after `visuals`.

After (PR #261, Roland's PC nearly idle, 2026-11-28; the packages byte-identical to Enaga's own
uncached build with cl6x and GCC-only):

| Step | Time |
| --- | --- |
| `tools/build.sh`, cl6x, no cache at all (Enaga's serial build, idle machine) | 77.7 s |
| `tools/build.sh`, cl6x, empty object cache (parallel) | 18.0 s |
| every object cached, only the link | 2.9 s |
| one source changed | 2.8 s |
| GCC-only after a cl6x build (only the `*.ti.c` loops compile) | 2.8 s |
| `make -C host test` (8 shards, the default) | 3.2 s |
| full pass, cl6x, `tools/scenarios.sh -j 8` | **309 s**, 66 of 66 (`gen` 59 s, `genload` 62 s, `visuals` 121 s) |
| full pass, GCC-only, 4-core cloud session, `-j 4` | 474 s |

**The tests at -O1** (2026-11-30, 4-core cloud session, `host/Makefile` `TEST_OPT`). `tests/test_ui.cpp`
compiles the whole App, since `app/` is header-only, and alone took 24 s of a fresh build's 43 s
wall: the last object to finish however many cores there were, and rebuilt by every change to an
`app/` header. The tests' own objects now build at -O1; `core/`, `dsp/` and `app/`'s `.cpp` stay
at -O2, as on the device. Splitting `test_ui.cpp` into parts was tried first and does not help:
each part still compiles the App's methods its tests call, 16 s a part of six.

| | -O2 (before) | -O1 |
| --- | --- | --- |
| `tests/test_ui.cpp` alone | 24.0 s | 14.5 s |
| `make -C host build -j4`, fresh | 43 s | 26 s |
| the suite, one process | 45.1 s | 44.7 s (the same 4,997,899 checks) |
| `make -C host warn -j4`, fresh | | 4 s (tests/ left out: the build is already -O1) |
