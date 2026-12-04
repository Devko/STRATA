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
3. The run checks each peak against `tests/load_baselines.txt` and fails on a rise of more than
   1 point. A rise nobody can explain is a regression to find in the merges since the last pass;
   once every figure is understood, `tools/scenarios.sh --accept` takes the run's figures; commit
   the file.
4. A failing scenario is named in the row, with the reason if known. A run of a few named
   scenarios is not a full pass: its figures go to `docs/BUDGET.md` with the change they measure.

## Full passes

| Date | Commit | Scenarios | cl6x | GCC-only | Notes |
| --- | --- | --- | --- | --- | --- |
| 2026-12-04 | `f6aac24` (PR #337: Enaga 0.5.0, emulator `4768bf3`, with #332-#336) | cl6x 94 of 94, GCC-only 72 of 94 | worst **43.57%** (`genall`) | worst **83.64%** (`stack`) | on Roland's PC at `-j 2`, one emulator slot (cl6x 2693 s, GCC-only 2364 s), with the patched toolchain (dp2 scan: 0 hazards, as in the old build). Boot as before (`strata ready` at 360 M cycles). Against v0.7.1 with cl6x, seven peaks moved over 1 point from the firmware and emulator alone (STRATA unchanged): drumbus +2.19, loud +2.48, varispeed +2.41, nois +1.13, taps -2.12, gen -1.13, prep_slice -1.11; new: usbstems 30.57%, starters 28.10%. GCC-only, first run since v0.7.0: A01 57.50%; 17 fail their 60% line (ambient, auditionplay, collect, fm, fmwave, gen, genall, grain, grainwide, pad, pictures, prep_slice, ratchetspan, wave, width, zones, stack), energy its 70% line, m1 and m3 their regression check, `controls` and `triplets` a save not logged in time, `stack` VariSpeed at +11.7 under that load |
| 2026-12-02 | `c0ad352` (v0.7.1, main `01d7f12` after #325 with the release docs) | 92 of 92 | worst **43.59%** (`genall`) | not run | the v0.7.1 release build, cl6x on Roland's PC at `-j 2` with the slot queue off (1010 s). Every peak as on `31fea55`: the HALL fix (#327) moves only addresses, which the emulator does not model. Baselines not accepted here (`tests/load_baselines.txt` has no cl6x figures yet) |
| 2026-12-01 | `31fea55` (main `2b13347` after #321, with the scenario fixes) | 92 of 92 | worst **43.59%** (`genall`) | not run | cl6x on Roland's PC at `-j 2` (1026 s). On `2b13347` itself 84 of 92: `arrlaunch`, `click`, `fmwave`, `glide`, `projects`, `recmode`, `taps` and `wavescan` failed on key walks that new FUNC menu rows, EDIT's MIX page and the PROJECTS file menu had moved, none on load |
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

2026-12-01, `31fea55`: `main` at `2b13347` (after #321, the second review and the synthesis
review) with the scenario fixes of that commit, Enaga v0.4.0. cl6x only, on Roland's PC at `-j 2`
(1026 s); GCC-only was not run. On `2b13347` itself eight scenarios failed, every one on its key
walk and none on load: `recmode`, `click`, `glide` and `arrlaunch` counted DOWNs past rows the FUNC
menu gained (GEN ALL, CATCH, STEMS and others), `taps`, `fmwave` and `wavescan` took one
SELECT_LEFT to a page MIX now follows, and `projects` pushed B and C for RENAME and DELETE, which
moved into the held-OK file menu. `prep`, `prep_slice`, `prep_write` and `zoneedit` were rerun
after `tools/emu_drive.py` was corrected in the same branch.

Most scenarios play the factory beat (A01) and read 27.62% to 27.71%: the figure that differs is
the cost of what the scenario adds. `genall` (GEN on every track) is the worst; `stack` fell from
46.75% to 42.80% with the reviews' changes.

| Scenario | cl6x | cl6x on 2026-11-29 |
| --- | --- | --- |
| `ambient` | 29.33% | 30.10% |
| `arp` | 27.62% | 28.32% |
| `arrlaunch` | 33.02% | 32.71% |
| `arrrec` | 27.73% | 27.96% |
| `asr` | 27.62% | 27.71% |
| `audition` | 8.60% | 8.50% |
| `auditionplay` | 29.66% | 30.40% |
| `autorec` | (no load figure) | (new) |
| `bounce` | 28.61% | 29.99% |
| `catch` | 27.62% | (new) |
| `choke` | 27.75% | 28.00% |
| `chorus` | 27.82% | 28.89% |
| `clear` | 27.62% | 27.71% |
| `click` | 26.86% | 27.53% |
| `collect` | 30.23% | (new) |
| `controls` | 27.62% | 27.79% |
| `cym` | 29.03% | 30.99% |
| `drumbus` | 28.89% | 30.05% |
| `duck` | 27.62% | 27.71% |
| `energy` | 35.59% | 38.99% |
| `factory` | 27.71% | 27.71% |
| `feel` | 28.18% | 27.63% |
| `fm` | 29.85% | 29.57% |
| `fmwave` | 31.08% | (new) |
| `freeze` | 28.12% | 29.73% |
| `gen` | 31.86% | 32.04% |
| `genall` | **43.59%** (the worst) | (new) |
| `genload` | 32.31% | 34.48% |
| `glide` | 27.71% | 27.90% |
| `grain` | 28.80% | 29.07% |
| `grainwide` | 29.12% | (new) |
| `jamrec` | 28.21% | 29.80% |
| `keyslayout` | 27.70% | (new) |
| `killeq` | 28.96% | 30.01% |
| `kits` | 27.62% | 27.57% |
| `launch` | 27.71% | 28.05% |
| `lfo` | 27.71% | 27.90% |
| `lfoslow` | 27.71% | 28.32% |
| `linein` | 27.62% | 28.16% |
| `liverand` | 26.55% | 29.37% |
| `locks` | 27.71% | 28.68% |
| `loud` | 28.61% | (new) |
| `m0` | 7.24% | 7.15% |
| `m1` | 27.62% | 27.71% |
| `m3` | 24.57% | 26.86% |
| `m4` | 18.21% | 19.10% |
| `m5` | 27.62% | 27.57% |
| `m6` | 27.71% | 27.90% |
| `m7` | 27.62% | 27.71% |
| `midi` | 27.20% | 26.61% |
| `mixpage` | 27.62% | (new) |
| `modslots` | 27.62% | 27.71% |
| `moveall` | 27.62% | 27.57% |
| `nextsong` | 27.80% | (new) |
| `nois` | 29.42% | (new) |
| `osc` | 27.62% | 27.71% |
| `pad` | 27.77% | 27.90% |
| `pictures` | 27.64% | 28.73% |
| `playmode` | 27.71% | 27.57% |
| `plock` | 27.71% | 28.73% |
| `prep` | 28.50% | (new) |
| `prep_slice` | 29.49% | (new) |
| `prep_write` | 28.50% | (new) |
| `projects` | 27.70% | 29.30% |
| `queuehold` | 27.62% | 27.71% |
| `ratchetspan` | 30.23% | 32.04% |
| `recmode` | 27.62% | 28.32% |
| `samples` | 27.62% | 27.71% |
| `sectionkit` | 28.61% | (new) |
| `sections` | 27.71% | 29.99% |
| `shaping` | 28.75% | 29.75% |
| `shortcuts` | 28.20% | 29.80% |
| `slap` | 27.62% | 28.19% |
| `slots` | 30.12% | 30.31% |
| `sounds` | 27.90% | 27.90% |
| `stack` | 42.80% | 46.75% |
| `stems` | 29.99% | (new) |
| `stepkeys` | 27.71% | 27.90% |
| `taps` | 30.22% | 28.42% |
| `tempo` | 27.95% | 27.71% |
| `tempoguard` | 28.80% | (new) |
| `transpose` | 27.78% | 27.82% |
| `triplets` | 29.64% | 29.66% |
| `tune` | 27.62% | 27.71% |
| `usersounds` | 27.97% | 28.22% |
| `varispeed` | 33.52% | 37.74% |
| `visuals` | 27.71% | 29.30% |
| `wave` | 31.91% | 30.78% |
| `wavescan` | 27.98% | 29.61% |
| `width` | 30.08% | 30.96% |
| `zoneedit` | 28.42% | (new) |
| `zones` | 28.94% | (new) |
