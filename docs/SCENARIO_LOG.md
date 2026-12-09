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
| 2026-12-09 | `d2e2677` with PR #362 (Enaga 0.6.0, emulator `d1941f3`) | cl6x 97 of 97, GCC-only 97 of 97 | worst **42.92%** (`genall`) | worst **82.58%** (`stack`) | the first full pass in CI (`.github/workflows/scenarios.yml`, 4 runners a compiler, 9-18 min wall with an empty cache): cl6x TI 8.5.0.LTS, GCC-only Enaga's prebuilt v0.6.0 toolchain. Baselines accepted for both compilers (the GCC-only column is new). cl6x against 2026-12-06 (Enaga 0.5.0): genall -3.30, varispeed +3.84, drumbus -2.22, m3 -2.12, genload -1.52, stack -1.33, gen +1.28, triplets -1.04, the rest under a point. GCC-only, scenarios over the cl6x 60% line pass (not a gate there); `perflane` and `controls` fixed in #362 |
| 2026-12-06 | `d75cfe2` (main after #341, #344-#346) | cl6x 94 of 94, GCC-only 72 of 94 | worst **43.27%** (`genall`) | worst **83.89%** (`stack`) | on Roland's PC at `-j 2` in its own worktree (cl6x 1764 s, GCC-only 1289 s); baselines not re-accepted. cl6x: every peak within 1 point of `tests/load_baselines.txt` (`autorec` reads no load); #341's pipelined scope loop shows as 0.2-0.3 points lower nearly everywhere against 2026-12-04 (`genall` 43.57% to 43.27%). GCC-only fails the same 22 as on 2026-12-04, for the same reasons: 18 over 60% (`pad` 60.11% to `stack` 83.89%), `energy` its 70% line (70.85%), `m1` and `m3` their regression check, `controls` and `triplets` a save not logged in time, `stack` also VariSpeed at +11.7. `load_baselines.txt` holds no GCC-only figures yet |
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

2026-12-06, `d75cfe2`: `main` after #341 (the pipelined scope loop), #344, #345 and #346, Enaga
v0.5.0, emulator `4768bf3`. Both compilers on Roland's PC at `-j 2` (cl6x 1764 s, GCC-only 1289 s).
cl6x passes all 94 and every peak is within a point of its baseline; GCC-only fails the 22 of
2026-12-04, none new (the row above says why each).

Most scenarios play the factory beat (A01) and read 27.50% to 27.81% with cl6x: the figure that
differs is the cost of what the scenario adds. `genall` (GEN on every track) is the worst with
cl6x, `stack` (everything turned up) GCC-only. `fail` marks a GCC-only failure.

| Scenario | cl6x | GCC-only |
| --- | --- | --- |
| `ambient` | 29.43% | 67.06% fail |
| `arp` | 27.50% | 57.43% |
| `arrlaunch` | 32.74% | 57.74% |
| `arrrec` | 27.83% | 57.76% |
| `asr` | 27.50% | 57.43% |
| `audition` | 8.33% | 12.81% |
| `auditionplay` | 29.88% | 60.26% fail |
| `autorec` | — | — |
| `bounce` | 28.12% | 58.78% |
| `catch` | 27.50% | 57.43% |
| `choke` | 27.85% | 57.79% |
| `chorus` | 27.92% | 59.47% |
| `clear` | 27.50% | 57.43% |
| `click` | 26.59% | 57.29% |
| `collect` | 29.95% | 65.27% fail |
| `controls` | 27.50% | 57.43% fail |
| `cym` | 28.57% | 59.02% |
| `drumbus` | 30.79% | 58.87% |
| `duck` | 27.50% | 57.43% |
| `energy` | 34.92% | 70.85% fail |
| `factory` | 27.81% | 57.74% |
| `feel` | 28.28% | 57.81% |
| `fm` | 29.94% | 61.77% fail |
| `fmwave` | 30.83% | 63.43% fail |
| `freeze` | 27.50% | 57.43% |
| `gen` | 30.51% | 65.43% fail |
| `genall` | 43.27% | 76.13% fail |
| `genload` | 32.42% | 67.41% |
| `glide` | 27.81% | 57.74% |
| `grain` | 28.85% | 64.78% fail |
| `grainwide` | 28.85% | 64.98% fail |
| `jamrec` | 28.31% | 59.22% |
| `keyslayout` | 27.50% | 57.43% |
| `killeq` | 29.07% | 59.57% |
| `kits` | 27.35% | 56.57% |
| `launch` | 27.81% | 57.74% |
| `lfo` | 27.81% | 57.74% |
| `lfoslow` | 27.81% | 57.74% |
| `linein` | 27.56% | 57.43% |
| `liverand` | 26.72% | 52.92% |
| `locks` | 27.81% | 57.74% |
| `loud` | 30.80% | 62.64% |
| `m0` | 6.98% | 11.64% |
| `m1` | 27.50% | 57.43% fail |
| `m3` | 24.31% | 51.38% fail |
| `m4` | 17.93% | 37.21% |
| `m5` | 27.35% | 56.57% |
| `m6` | 27.81% | 57.74% |
| `m7` | 27.50% | 57.43% |
| `midi` | 26.93% | 53.31% |
| `mixpage` | 27.50% | 57.43% |
| `modslots` | 27.50% | 57.43% |
| `moveall` | 27.35% | 56.57% |
| `nextsong` | 27.81% | 57.74% |
| `nois` | 30.26% | 59.72% |
| `osc` | 27.50% | 57.43% |
| `pad` | 27.82% | 60.11% fail |
| `pictures` | 27.70% | 64.08% fail |
| `playmode` | 27.81% | 57.74% |
| `plock` | 27.81% | 57.74% |
| `prep` | 27.94% | 59.12% |
| `prep_slice` | 30.21% | 60.99% fail |
| `prep_write` | 27.94% | 59.07% |
| `projects` | 27.50% | 57.43% |
| `queuehold` | 27.50% | 57.43% |
| `ratchetspan` | 29.56% | 60.60% fail |
| `recmode` | 27.50% | 57.43% |
| `samples` | 27.50% | 57.43% |
| `sectionkit` | 27.94% | 57.49% |
| `sections` | 27.81% | 57.74% |
| `shaping` | 28.94% | 58.36% |
| `shortcuts` | 27.74% | 58.19% |
| `slap` | 27.54% | 57.54% |
| `slots` | 30.22% | 59.11% |
| `sounds` | 28.00% | 58.09% |
| `stack` | 42.74% | 83.89% fail |
| `starters` | 27.42% | 57.43% |
| `stems` | 30.07% | 60.37% |
| `stepkeys` | 27.81% | 57.74% |
| `taps` | 27.81% | 57.87% |
| `tempo` | 27.94% | 57.43% |
| `tempoguard` | 28.14% | 57.69% |
| `transpose` | 27.88% | 57.84% |
| `triplets` | 29.74% | 60.13% fail |
| `tune` | 27.50% | 57.43% |
| `usbstems` | 30.28% | 61.36% |
| `usersounds` | 28.06% | 59.19% |
| `varispeed` | 35.64% | 67.58% |
| `visuals` | 27.81% | 57.74% |
| `wave` | 31.35% | 63.75% fail |
| `wavescan` | 28.07% | 57.78% |
| `width` | 30.17% | 63.44% fail |
| `zoneedit` | 27.90% | 59.13% |
| `zones` | 28.65% | 60.64% fail |
