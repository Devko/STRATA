# Scenario log

Every full run of `tools/scenarios.sh` on Roland's PC, newest first: the commit, the compiler,
how many passed and the worst peak. `docs/HANDOFF.md` keeps one line pointing here. What a change
costs, and why, stays in `docs/BUDGET.md`; this file only says what each full pass read.

All figures are the emulator's peak load per 64-frame block. The emulator models no caches or DDR
latency, so they compare builds and nothing else; the unit reads higher (`docs/BUDGET.md`, "GENERATE
on every track"). The target is a worst case under 60% with cl6x, the build that ships. GCC-only
figures are a regression guard.

## How to add a run

1. In your own worktree, `tools/scenarios.sh -j 4` with cl6x, then again with `ENAGA_TI_CGT=none`
   and its own `ENAGA_BUILD` (CLAUDE.md, "Running commands").
2. Add a row at the top of "Full passes" (a full run prints it at the end, ready to paste: fill
   in the other compiler's column and the notes), and replace "The latest full pass" with the new
   per-scenario figures.
3. A failing scenario is named in the row, with the reason if known. A run of a few named
   scenarios is not a full pass: its figures go to `docs/BUDGET.md` with the change they measure.

## Full passes

| Date | Commit | Scenarios | cl6x | GCC-only | Notes |
| --- | --- | --- | --- | --- | --- |
| 2026-11-30 | `54ff5ac` (main `3db9456`, #291, with the boot shift) | 76 of 76 | worst **47.99%** (`stack`) | not run | cl6x on Roland's PC at `-j 3` (809 s), other threads sharing the emulator. Without the boot shift, `489fe05` failed 51 of 75: boot had grown past the 300 M cycles where most scenarios press PLAY. The per-scenario table below is still v0.7.0's of 2026-11-29 |
| 2026-11-29 | `03f3a2d` (v0.7.0, main `baf6c32` after #283, with the scenario fixes) | cl6x 73 of 73, GCC-only 61 of 73 | worst **46.75%** (`stack`) | worst **83.26%** (`stack`) | the v0.7.0 release build, both on Roland's PC at `-j 8` (cl6x 330 s, GCC-only 288 s). Before the fixes, 11 failed with cl6x: six pressed PLAY before the slower boot listened, five counted MIXER pages the new ones moved (`03f3a2d` and its two parents). GCC-only fails ambient, controls, drumbus, energy, gen, grain, m1, m3, pictures, ratchetspan, stack, width: ten on their load lines, `controls` (a save not logged in time) and `stack` (VariSpeed reached +11.9, not +12.0) on timing under that load. A01 rose 3.9 points with cl6x and 10.5 GCC-only with #269-#283, most of it the demo's master stages (#283) |
| 2026-11-28 | `ff70ff5` (v0.6.0, after #262) | 67 of 67 | worst **45.41%** (`stack`) | worst **79.93%** (`stack`) | the v0.6.0 release build, both on Roland's PC at `-j 8` (cl6x 425 s, GCC-only 413 s); `genload` 35.40% / 64.46% |
| 2026-11-28 | `dacb1f1` (PR #261, the harness fixes) | cl6x 66 of 66, GCC-only 65 of 66 | worst **35.40%** (`genload`) | worst **64.41%** (`genload`) | cl6x on Roland's PC at `-j 8` in 309 s; GCC-only in a 4-core cloud session with Enaga's prebuilt GCC 13.3, where `m0` idled at 5.08% over its 5% line (now 6% for GCC-only) |
| 2026-11-28 | `db96b69` (after #228, Track Launch) | cl6x 54 of 55, GCC-only 55 of 55 | worst **34.99%** (`genload`) | worst **64.19%** (`genload`) | `projects` failed with cl6x only: the rename's copy found the 4 MiB card full; fixed by an 8 MiB card (`3800908`), which passes with both compilers at the same peaks |
| 2026-11-27 | `main` with chorus and width | 50 of 50 | worst **34.20%** (`genload`) | not run | chorus (send C) and stereo width in |
| 2026-11-27 | `46cc054` (v0.5.0) | 47 of 47 | worst **26.34%** (`ratchetspan`) | worst **55.06%** (`ambient`) | the release candidate build; `docs/BUDGET.md`, "The v0.5.0 release candidate build" |
| 2026-11-27 | Enaga v0.4.0 pin | 47 of 47 | worst 30.05% (`wave`) | not run | |
| 2026-11-27 | VA voice's fused back half | 47 of 47 | every VA scenario 1.4-2.0 points lower | not run | |
| 2026-11-27 | the second review's fixes | 46 of 46 | | not run | |
| 2026-11-27 | the LONG delay in passes | 45 of 45 | worst 30.42% (`wave`) | not run | |
| 2026-11-26 | choke groups | 42 of 42 | worst 32.26% (`ambient`) | not run | |
| 2026-11-25 | live visuals part 1 | 36 of 36 | worst 30.93% (`ambient`) | not run | |
| 2026-11-25 | LFO TRIG, TUN glide | 33 of 33 | worst 31.05% (`ambient`) | not run | |
| 2026-11-25 | play modes per track | 30 of 30 | | not run | |
| 2026-11-25 | one filter on the synths | 28 of 28 | | not run | |

Before 2026-11-25 the scenarios were run a few at a time; those figures are in `docs/BUDGET.md`.

## The latest full pass

2026-11-29, `03f3a2d`: `main` at `baf6c32` (after #283) with the scenario fixes, the v0.7.0
release build, Enaga v0.4.0. Both compilers on Roland's PC at `-j 8` (cl6x 330 s, GCC-only
288 s). Peaks repeat exactly from run to run on the same build.

Most scenarios play the factory beat (A01), now with the demo's push, clipper, mono lows and drum
bus (#283), and read the same 27.71% / 56.06%: the figure that differs is the cost of what the
scenario adds. `stack` is the worst with both compilers. GCC-only, twelve scenarios fail, ten of
them on load lines that A01's new 56% leaves little room under ("(fails)" below); that build does
not ship, and its lines are a regression guard only.

| Scenario | cl6x | GCC-only |
| --- | --- | --- |
| `ambient` | 30.10% | 66.03% (fails) |
| `arp` | 28.32% | 56.06% |
| `arrlaunch` | 32.71% | 56.06% |
| `arrrec` | 27.96% | 57.67% |
| `asr` | 27.71% | 56.06% |
| `audition` | 8.50% | 12.76% |
| `auditionplay` | 30.40% | 56.13% |
| `bounce` | 29.99% | 57.14% |
| `choke` | 28.00% | 56.60% |
| `chorus` | 28.89% | 58.50% |
| `clear` | 27.71% | 56.06% |
| `click` | 27.53% | 56.30% |
| `controls` | 27.79% | 56.06% (fails) |
| `cym` | 30.99% | 59.05% |
| `drumbus` | 30.05% | 60.08% (fails) |
| `duck` | 27.71% | 56.06% |
| `energy` | 38.99% | 74.95% (fails) |
| `factory` | 27.71% | 56.06% |
| `feel` | 27.63% | 56.25% |
| `fm` | 29.57% | 59.19% |
| `freeze` | 29.73% | 57.63% |
| `gen` | 32.04% | 64.90% (fails) |
| `genload` | 34.48% | 67.15% |
| `glide` | 27.90% | 56.06% |
| `grain` | 29.07% | 62.79% (fails) |
| `jamrec` | 29.80% | 58.62% |
| `killeq` | 30.01% | 58.58% |
| `kits` | 27.57% | 56.06% |
| `launch` | 28.05% | 56.06% |
| `lfo` | 27.90% | 56.06% |
| `lfoslow` | 28.32% | 56.06% |
| `linein` | 28.16% | 56.25% |
| `liverand` | 29.37% | 53.98% |
| `locks` | 28.68% | 56.06% |
| `m0` | 7.15% | 11.60% |
| `m1` | 27.71% | 56.06% (fails) |
| `m3` | 26.86% | 51.85% (fails) |
| `m4` | 19.10% | 38.94% |
| `m5` | 27.57% | 56.06% |
| `m6` | 27.90% | 56.06% |
| `m7` | 27.71% | 56.06% |
| `midi` | 26.61% | 52.93% |
| `modslots` | 27.71% | 56.65% |
| `moveall` | 27.57% | 56.06% |
| `osc` | 27.71% | 56.06% |
| `pad` | 27.90% | 56.06% |
| `pictures` | 28.73% | 61.69% (fails) |
| `playmode` | 27.57% | 56.07% |
| `plock` | 28.73% | 56.06% |
| `projects` | 29.30% | 57.14% |
| `queuehold` | 27.71% | 56.06% |
| `ratchetspan` | 32.04% | 61.15% (fails) |
| `recmode` | 28.32% | 56.06% |
| `samples` | 27.71% | 56.06% |
| `sections` | 29.99% | 57.14% |
| `shaping` | 29.75% | 57.60% |
| `shortcuts` | 29.80% | 58.67% |
| `slap` | 28.19% | 56.55% |
| `slots` | 30.31% | 56.06% |
| `sounds` | 27.90% | 55.08% |
| `stack` | **46.75%** (the worst) | **83.26%** (the worst) (fails) |
| `stepkeys` | 27.90% | 56.06% |
| `taps` | 28.42% | 56.82% |
| `tempo` | 27.71% | 56.06% |
| `transpose` | 27.82% | 56.60% |
| `triplets` | 29.66% | 57.26% |
| `tune` | 27.71% | 56.06% |
| `usersounds` | 28.22% | 56.06% |
| `varispeed` | 37.74% | 69.46% |
| `visuals` | 29.30% | 57.14% |
| `wave` | 30.78% | 59.69% |
| `wavescan` | 29.61% | 56.33% |
| `width` | 30.96% | 63.36% (fails) |
