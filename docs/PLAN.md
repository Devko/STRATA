# STRATA implementation plan

Revised from `docs/SPEC.md` after validating it against Enaga (`docs/archive/REVIEW.md` has the
evidence behind each change). This plan supersedes the spec's "Milestones" and "Instructions for
Claude Code" sections; everything else in the spec stands. `docs/HANDOFF.md` holds the next steps,
`docs/BUDGET.md` every measured figure, `docs/UNIT_CHECKLIST.md` what is left to check on the unit.
The milestones M0 to M7, the M0.5 budget spike and the v0.5.0 release-candidate plan are done and
kept in [archive/PLAN_MILESTONES.md](archive/PLAN_MILESTONES.md).

## What changed from the spec's plan

| | Spec | This plan |
| --- | --- | --- |
| Enaga pin | `269c015` | **release `v0.6.0` (`0caeebc`)** since 2026-12-09, the firmware on the unit; only release tags are pinned (`docs/HANDOFF.md`, "Moving the Enaga pin") |
| Master clock | `core/clock`, 96 PPQN, 32.32 fixed point, drift tests | **Deleted.** Enaga owns it; `core/scheduler` sits on `clock::ticks()` |
| MIDI / SYNC | M7: implement in an Enaga fork, upstream as PRs | **Already in Enaga.** M7 shrinks to verifying it on the unit |
| External sync | deferred to M7 | **M1.** It changes transport and tempo behaviour that M1 builds |
| Budget gate | "measure at M1 and M2 exits" | **New M0.5 spike** before any engine work: effects are the dominant fixed cost |
| Budget lever | cut chord voices | **Cut effects or insert stages first.** True for the drums, which go idle; a sustaining VA POLY voice is not cheap (2.16 points with cl6x, 3.82 GCC-only), so VA POLY has a **shared budget of 12 voices** across all tracks |
| cl6x | a release risk | **A requirement** for the 60% target. Worth 1.6–1.8x on STRATA's scenarios (2.2x on Enaga's synth). Its licence question is settled: no TI code reaches `APP.ENA` |
| Build host | implied Linux | **WSL Ubuntu**, `build/` inside the WSL filesystem, no cmake |
| Host tests | `core/` and `dsp/` | **`app/` too**, through `tests/fakehost.cpp` (see Testing) |
| Milestones | 8 (M0–M7) | 9 (M0, M0.5, M1–M7), with M7 much smaller, then the **v0.1 release** |

---

## Releases

Every milestone (M0, M0.5, M1-M7) is code-complete; their load and feel exit criteria wait for
the unit's readings, which `docs/UNIT_CHECKLIST.md` collects. The Latest release is the one the
card builder and Enaga's Apps page offer. `CHANGELOG.md` has each release's contents.

| | State | What it carried |
| --- | --- | --- |
| v0.1 to v0.3 | released 2026-11-22 to 2026-11-23 | [v0.1.0](https://github.com/Devko/STRATA/releases/tag/v0.1.0) after the first evening on the unit (under 30% on the default beat, 84.3% MAX in heavy play, no dropouts), [v0.2.0](https://github.com/Devko/STRATA/releases/tag/v0.2.0), [v0.3.0](https://github.com/Devko/STRATA/releases/tag/v0.3.0) and [v0.3.1](https://github.com/Devko/STRATA/releases/tag/v0.3.1), on Enaga 0.2.0 |
| v0.4 | released 2026-11-26 | [v0.4.0](https://github.com/Devko/STRATA/releases/tag/v0.4.0), for Enaga 0.3.0, PRs #137-#177: LOCK, macro learn, MOD slots, LFO TRIG, play modes, step stutter, LIVE RND, sample audition, one synth filter, every screen redrawn |
| v0.5 | **released**: the release candidate for 1.0 | [v0.5.0](https://github.com/Devko/STRATA/releases/tag/v0.5.0), for Enaga 0.4.0, PRs #180-#208: GEN and EVOLVE, chords recorded note for note, CLICK and COUNT-IN, choke groups, ratchets over LEN, recorded rolls, arp depth and ARPS, 40 more sounds, format decision C, sound and review fixes, cheaper VA, delay, HALL, hats, WAVE and KICK. Its release-candidate checks are in [archive/PLAN_MILESTONES.md](archive/PLAN_MILESTONES.md) |
| v0.6 | **released** | [v0.6.0](https://github.com/Devko/STRATA/releases/tag/v0.6.0), for Enaga 0.4.0, PRs #211-#262, after the feature freeze was lifted (Roland, 2026-11-28): song sections, ARR REC, Track Launch and CAPTURE, ENERGY, TRANSPOSE, VariSpeed, tap tempo, JAM REC, the line input, user sounds, WAVE scan, stereo width, the chorus, 16th-note triplets, the CPU guard fix and the 2026-11-28 review's fixes. Not yet checked on the unit |
| v0.7 | **released** | [v0.7.0](https://github.com/Devko/STRATA/releases/tag/v0.7.0), for Enaga 0.4.0, PRs #265-#283, the techno sound work: KICK's PNCH, TAIL and TAPS and new kicks, CLAP and CYM, the master push, soft clipper and mono lows, the drum bus with OTT, the reverb duck and rumble stage, SLAP, WID on every track, LFO SLOW, GENERATE's six types, 71 re-voiced presets, reworked demo and starter projects, the offline kick pack and the MIDI/Ableton importer. W84-W95 walked on the unit (Roland, 2026-11-29: "seems to work") |
| v0.7.1 | **released** | [v0.7.1](https://github.com/Devko/STRATA/releases/tag/v0.7.1), for Enaga 0.4.0, PRs #325-#329: HALL's delay lines spaced across the cache (not yet measured on the unit, W131), the docs up to 0.7.0 and the MIDI importer fix |
| v0.8 | **released** | [v0.8.0](https://github.com/Devko/STRATA/releases/tag/v0.8.0), for Enaga 0.5.0, PRs #332-#337: USB OUT 1-8 (every track to its own USB output), ADD STARTERS (the starter projects inside the app), the Enaga Apps page files and `STRATA.ENA`, `tools/send_app.sh`. The first full release, GitHub's Latest, so Enaga's Apps page lists it. Not yet checked on the unit (W131-W133) |
| v0.9 | **released** | [v0.9.0](https://github.com/Devko/STRATA/releases/tag/v0.9.0), for Enaga 0.6.0, PRs #341-#362: the engine review's fixes and sound picks, the effects and master reworked (HALL, delay, chorus, CMP, CLP, DRV), eleven signature sounds and SAT, ACC, DRF, SFM, RT4, DC4, INT, AIR and BND, the PERF lane, BENCH and CLICKS, background loads, ADD SAMPLES with the sample pack on the Apps page, `tools/profile_unit.sh`. Not yet checked on the unit (W134-W144) |
| v0.9.1 | **released** | [v0.9.1](https://github.com/Devko/STRATA/releases/tag/v0.9.1), for Enaga 0.6.0, PRs #366-#369: 0.9.0's clicks on the unit gone (the main loop's sweep every 4 ms, the sends' lines in 16 bits, GEN and the performance off the audio path), the LOADING / SAVING banner, CHAIN follows the song. BENCH on the unit: no overruns, means 27-32% |
| v0.10.0 | **released** | [v0.10.0](https://github.com/Devko/STRATA/releases/tag/v0.10.0), for Enaga 0.6.0, PRs #372-#379: less load on the unit (the audio code laid out over L2's sets, step code warmed before a bar, EVOLVE's switch work spread out, more of VA and the stereo filters in cl6x) and no clicks at section starts. Nothing in the files changed |
| v0.11.0 | **released** | [v0.11.0](https://github.com/Devko/STRATA/releases/tag/v0.11.0), for Enaga 1.0.0, PR #383: 0.10.0 built for Enaga's first stable release, which it needs (it does not start on 0.6.0). Nothing in the files or the sound changed. Not yet checked on the unit (N1-N13) |
| after v0.11.0 | on `main` | `CHANGELOG.md` "Unreleased" lists what has landed since |

## The way to 1.0

1.0 is a release with what the unit finds fixed, once:

- the smoke test and the walkthrough pass on the unit, with no open bug that loses data or stops
  the audio;
- the provisional numbers are settled from the unit's readings: `kPolyVoiceBudget = 12`, the CPU
  guard's thresholds, the performance mixer's worst case;
- the file format is frozen: from 1.0 on, every build reads every 1.0 file.

---

## Testing

The spec's three tiers stand: host tests, then scripted emulator runs, then the unit checklist,
with only the unit's numbers counting for load and timing.

**Host tests cover `app/` as well as `core/` and `dsp/`.** The tiers put `app/` outside host
testing because it needs Enaga, and Enaga needs hardware. That was false: Enaga's C++ API is
header-only over one struct of function pointers that the app runtime defines, so
`tests/fakehost.cpp` defines it and `app/` compiles for the tests exactly as for the device, with
no `#ifdef`. `app/app.cpp` alone stays outside, because `ENAGA_APP(Strata)` defines the package's
entry points.

- The "no drift over a simulated hour" test belongs to Enaga. STRATA's scheduler tests drive a
  synthetic tick stream, which keeps them fast and deterministic.
- Every load figure is recorded twice, with and without cl6x.
- **Mutation testing is the house standard** for `core/`, `dsp/` and `app/`: a surviving mutation
  is a missing test or an equivalence written down in the owning file.
- **AddressSanitizer and UBSan over the whole suite** (`make -C host test SANITIZE=1`), in CI on
  every PR.
- **Bit-exactness** gates a DSP refactor, pinned with `==`.
- **Every screen passes the layout test** in `tests/test_ui.cpp` (Enaga's font, 21 characters a
  line, its charset).
- `tools/audit_commands.sh` after any change to `app/commands.hpp`: no command without both a
  poster and a handler.

`CLAUDE.md` in the repository root is the rule set for Claude Code. It replaces the copy this plan
used to carry, and the spec's first prompts, which were for M0 and are history.
