# STRATA features and their status

Every feature STRATA has, grouped by area, with where it stands (`main`, 2026-12-04). How to play each one is in [MANUAL.md](MANUAL.md); this file only says what exists
and how sure we are of it. Update a row when its status changes.

**Columns**

- **Since:** `v0.1.0` = in the [v0.1.0 release](https://github.com/Devko/STRATA/releases/tag/v0.1.0);
  `#83` ... `#111` = merged after v0.1.0 and released in
  [v0.2.0](https://github.com/Devko/STRATA/releases/tag/v0.2.0); `#116` ... `#129` = released in
  [v0.3.0](https://github.com/Devko/STRATA/releases/tag/v0.3.0); `#133` ... `#134` = released in
  [v0.3.1](https://github.com/Devko/STRATA/releases/tag/v0.3.1); `#139` ... `#178` = released in
  [v0.4.0](https://github.com/Devko/STRATA/releases/tag/v0.4.0); `#179` ... `#209` = released in
  [v0.5.0](https://github.com/Devko/STRATA/releases/tag/v0.5.0), the release candidate for 1.0;
  `#210` ... `#262` = released in [v0.6.0](https://github.com/Devko/STRATA/releases/tag/v0.6.0);
  `#263` ... `#322` and `v0.7.0` = released in [v0.7.0](https://github.com/Devko/STRATA/releases/tag/v0.7.0);
  `#323` ... `#329` and `v0.7.1` = released in [v0.7.1](https://github.com/Devko/STRATA/releases/tag/v0.7.1);
  `#330` ... `#337` and `v0.8.0` = released in [v0.8.0](https://github.com/Devko/STRATA/releases/tag/v0.8.0);
  `#338` ... `#362` and `v0.9.0` = released in [v0.9.0](https://github.com/Devko/STRATA/releases/tag/v0.9.0);
  `#363` ... `#369` and `v0.9.1` = released in [v0.9.1](https://github.com/Devko/STRATA/releases/tag/v0.9.1);
  `#370` ... `#379` and `v0.10.0` = released in [v0.10.0](https://github.com/Devko/STRATA/releases/tag/v0.10.0);
  `#380` ... `#384` and `v0.11.0` = released in [v0.11.0](https://github.com/Devko/STRATA/releases/tag/v0.11.0);
  later numbers, and `Unreleased`, = on `main`, not released yet; `WIP` = being built, not on `main`.
- **Unit:** what the SmplTrek itself has confirmed.
  - **✔** confirmed on the unit (recorded in BUDGET.md or ticked in UNIT_CHECKLIST.md).
  - **◐** used on the unit in the free-play session of 2026-11-22 (controls-remap build, cl6x,
    MAX 84.3%, no clicks or dropouts), but its own checklist box is still open.
  - **○** not checked on the unit yet; the part of UNIT_CHECKLIST.md that covers it is named:
    `W12` = item 12 of the walkthrough at the top, `13d` = a section of the full walkthrough
    under it, otherwise the reference section's title.
- Every feature has host tests; CI runs them on every PR. Emulator scenarios exist for most, but
  several are still owed on Roland's PC (see "Gaps" at the end).

**In one line:** about 80 user-facing features, all host-tested. On the unit: boot, the
default beat, the load readouts, BENCH and a long stress session with no dropouts. Most of
UNIT_CHECKLIST.md's 154 walkthrough items have not been walked yet.

---

## Platform and display

| Feature | Since | Unit | Known limits / notes |
| --- | --- | --- | --- |
| Runs as an Enaga app on the SmplTrek (Enaga 1.0.0 on `main` since 2026-12-19, ABI 1, 1.0 firmware only; 0.6.0 for v0.9.0-v0.10.0, which also run on 1.0.0; 0.5.0 for v0.8.0, which refuses older firmware; 0.4.0 for v0.5.0-v0.7.1; 0.3.0 since #139 and for v0.4.0; 0.2.0 for v0.1.0-v0.3.1; ABI 0 up to 0.5.0; BOOT 1.0.17) | v0.1.0 | ✔ booted 2026-11-22; v0.3.1 runs on the unit (2026-11-24); a #139 build boots on 0.3.0 (2026-11-25) | Loader checks only the ABI number: a build for one Enaga release may load on another and misbehave. CyDrums: runs, per a community report (Reddit, 2026-11); Lofi-12 XT untried |
| Everything on the SD card under `/ENAGA/DATA/STRATA/`; never writes the SPI flash | v0.1.0 | ○ (13) | |
| Audio load on the top line | v0.1.0 | ✔ about 0–26% on the default beat | Flickers every block |
| Held MAX readout (since PLAY), on SETUP since #171 (the bottom line before); CLICKS beside it, Enaga's overruns since PLAY (Enaga 0.6.0); the top line's load is Enaga's 0.34 s average (one block's figure before) | v0.1.0; CLICKS and the average v0.9.0 | ✔ top line under 30% default beat; MAX 84.3% in heavy play | Clean A01 and A04 MAX figures (60 s each) still to record |
| **CPU guard**: sheds POLY voices (2 a level) and thins GRAIN under load, `GUARD1-4` on screen; also rises at once on an overrun Enaga counts (0.6.0) | #83; overruns v0.9.0 | ○ ("The CPU guard", W142) | Thresholds (70% avg over 85 ms / 90% block / 55% fall) are provisional; nothing in the emulator reaches them; a 2 s trace of GEN on all tracks, scaled to the unit, is replayed by the host test (W56) |
| **BENCH** (SETUP, OK twice; D sets the bars a case): five factory cases (A01, A04, A05, AMB = LONG + HALL, GEN = GEN ALL), each block's load into a meter on the audio side; peak, mean, p99, the guard's highest level and the overruns (OVER, Enaga 0.6.0) per case to `BENCH.TXT`; the project back from an autosave it makes first, dirty flags and all. `tests/scenario_bench.sh` runs the same in the emulator | v0.9.0 | ○ (W137, W142) | MIDI in still plays notes during a run. The file is overwritten by each run |
| Shared budget of 12 VA POLY voices across all tracks; quietest voice choked with a 64-frame fade | v0.1.0 | ○ ("The shared VA POLY voice budget") | 12 is provisional until U1/U2 on the unit |
| Every screen fits Enaga's 5x7 font (layout test over every screen) | v0.1.0 | ◐ (overlaps seen at first boot, fixed in PR #7) | |
| **Screen frame**: top line with bar.beat, progress line, live strip of what is off rest, master meter with held peak and limiter light | #144 | ○ (W26) | The meter is 2 px wide; nothing may draw past x 124 |
| **RESAMPLE, SAMPLES, SOUNDS, CHAIN, KITS, KEYS and PATTERN redrawn** (docs/SCREENS.md): RESAMPLE's meter, live take and length bar; the browsers' previews; CHAIN as blocks on a lane; KITS' machine pictures; KEYS' held chord and knob gauges; PATTERN's swing bars; no caption repeats a screen's name | #176 | ○ (W45) | draw() see docs/BUDGET.md "The screen" |
| **PROJECT's slots and MACHINE redrawn to the drafts** (docs/SCREENS.md): a map of all 128 patterns (empty, used, playing, queued) and each of the shown bank's sixteen drawn as its steps; MACHINE's kit as pictures, every machine a picture of its sound, what it is for and what it costs | #175 | ○ (W44) | draw() 1.28 ms PROJECT, 2.50 ms MACHINE (emulator, cl6x) |
| **Stereo width WID** on VA POLY, WAVE POLY and FM4: MIXER WID 1-4 / 5-8, 1-63 spread (chord notes across the field), 64-127 unison (two voices a note, hard L/R, 6-40 cents); push OFF / 48 / 96 | #216 | ○ (W60) | A kit setting, lockable as EDIT's MIX WID since the MIX page; unison halves a track's notes (3) and counts two voices a note against the 12; docs/BUDGET.md "Stereo width" |
| **LFO SLOW**: push WAV on the LFO page for X1, X4, X16: synced 8 bars becomes 32 or 128, a free 16 s cycle 64 or 256 s; RAT shows the real cycle | WIP | ○ (W91) | A kit setting (KIT.BIN section 18), not saved with a user sound; control rate, no CPU |
| **HAT's OPN** (CYM page, D): a step longer than one plays open with OPN's decay, the next hit cuts it; GEN HATS writes open off-beats | this PR | ○ (W114) | 0 is off, so older kits play as before. Rolls and ENERGY ghosts stay closed. No locks; presets keep OPN (host: test_machines, test_generate) |
| **SNARE's CLAP page** (BRS 2-5 bursts, HUM uneven gaps, VBR velocity to brightness) and **HAT's CYM page** (TLV TDC THP: a high-passed tail band with its own 0.2-6 s decay, for rides and crashes) | WIP | ○ (W90) | The seventh EDIT page on those machines, slots 24-26; all 0 is the old sound; docs/BUDGET.md "SNARE's CLAP and HAT's CYM" |
| **SLAP**, a track's own echo: MIXER SLAP on the selected track, LVL TIM (1/32-1/4 at the tempo) FBK TON (band-pass 200 Hz-6 kHz in the loop); push A on/off, B time | WIP | ○ (W89) | A kit setting, not lockable; separate from send A; rings out after the last note; 1/4 held to 0.66 s at slow tempos; docs/BUDGET.md "SLAP" |
| **WID on mono tracks** (drums, MONO synths, SAMPLE, GRAIN, STRING): the highs above 150 Hz delayed 12 ms, added left and taken right; lows stay mono and the mono sum is exact | WIP | ○ (W88) | Same knob and kit byte as POLY's WID, no zones; a 0.6.0 kit opens with a mono track's WID at 0; docs/BUDGET.md "Width on mono tracks" |
| **Kick pack for SAMPLE** (`/SAMPLES/STRATA/KICKPACK/`): KLNG, KTEC, KRMB in 12 keys (E1-D#2), kick tops, rumble loops at 128/132/135 BPM, claps, hats, crashes; rendered offline by `tools/kick_designer`, on the card builder | WIP | ○ | 83 WAVs, 8.5 MB; our own renders, the library only measured (docs/KICKPACK.md); blind test with Roland pending |
| **Chorus, send C**: a stereo chorus on MIXER; CHO 1-4 / 5-8 set each track's send (push: OFF or 64), CHO its RAT DEP LVL and C>R into the reverb | #214 | ○ (W59) | The send is a kit setting, not lockable; costs nothing while no track sends; docs/BUDGET.md "The chorus" |
| **Line input as a mixer channel**: MIXER IN / IN+, the INPUT jacks through STRATA's mix with LVL, PAN, DLY, REV, CHO, DCK and TON; SRC picks the jack (LINE, LINE L, MIC, DYN MIC, HI-Z, USB), push D the gain | #242 | ○ (W69), E (scenario_linein.sh) | Off by default and in older projects; saved in the project, not the kit; through the master, the looper, REPEAT and JAM REC; latency and noise owed from the unit |
| **EDIT and MIXER redrawn to the drafts** (docs/SCREENS.md): EDIT's knob line and a picture on every page of every machine; MIXER's eight-strip desk, duck, DLY, REV, ROUTE, MST with LUFS, EQ curve; lists with a lit cursor, the step page's lane, CHAIN's strip | #174 | ○ (W43) | draw() see docs/BUDGET.md "The screen"; GRID and PERFORM unchanged |
| **Screens rebuilt to the mockups**: frame (badges, toasts, tabs), PERFORM, GRID, EDIT (graph rows 50-117, filter response, LFO trail, WAVE LIVE, GRAIN cloud), MIXER master (spectrum, vectorscope, CMP/LIM bars) | #171 | ○ (W42) | draw() 1.71 ms on PERFORM, 1.20 ms on MST (emulator, cl6x). Knob values in the small font and LUFS on MST came with #174 |
| **Live screens 6**: MIXER MST/EQ spectrum (24 bands, peak dots) and vectorscope; live meters beside the faders | #170 | ○ (W41) | draw() 1.21 ms on MST (emulator, cl6x) |
| **Live screens 5**: WAVE's SRC page draws the table as a waterfall (POS brightest); GRAIN's grains spark with a fading trail | #164 | ○ (W40) | |
| **Live screens 4**: the LFO page's shape with the phase riding it and an output strip; envelope fills lit as a note travels | #163 | ○ (W35) | |
| **Live screens 3**: GRID trigs glow and fade; PERFORM macro gauges over a scope, eight track meters (while running) | #162 | ○ (W34) | draw() 1.34 ms a frame on PERFORM (emulator, cl6x) |
| **Live screens 2**: audio taps for the screens: each track's level, each LFO's phase, the output into a ring for scopes and spectra (`core/scope.hpp`) | #161 | - | About +0.3 points of load, fixed |
| **Live screens 1**: the meter in decibels and segments, beat and bar marks on the progress line, draw time on SETUP; the drawing kit (`app/paint.hpp`: AA lines, arcs, dots, afterglow, 3 x 5 font) | #160 | ○ (W33) | Is the 3 x 5 font readable on the OLED? `paint::kSmallLabels` |
| **Locks on screen**: heard value + kit tick on GRID and EDIT bars, `S5 CUT 64>90`, GRID cell marks (locks, condition, probability, ratchet, trigless) | #146 | ○ (W27) | |
| **Waveforms and envelopes in EDIT**: SAMPLE and GRAIN draw the sample with window, slices and playheads or grains; AMP and ENV draw the envelope (FLTR the filter's curve since #171) | #150 | ○ (W28) | The picture is made at load (250 bytes a track); a streamed file shows its resident head |

## Controls and UI

| Feature | Since | Unit | Known limits / notes |
| --- | --- | --- | --- |
| Controls concept from the panel: one job per button group ([CONTROLS.md](CONTROLS.md)) | v0.1.0 | ◐ (2, 5) | |
| FUNC + function key = its printed second label (sampling, pool, system, ◀◀, ▶▶, fx, rec src) | v0.1.0 | ◐ (2) | |
| FUNC menu (FUNC+HOME): save, save as, open, new, reload, kits, chain, song/loop, auto-fill, quantize, REC MODE; loop length (#116), load demo (#140), FX glide (#149) | v0.1.0 | ◐ (14, W12, W13, W20c) | |
| **Slimmer FUNC menu**: project-wide rows only, live toggles first and file actions last; the selected track's SPEED, PLAY, FREEZE and RELOAD SAMPLE moved to GRID's track menu (hold OK) | v0.6.0 | ○ (W66) | Usability review finding 2 |
| NEW PROJECT is empty (factory sounds and mixer, pans centred, no steps, scenes or macros); LOAD DEMO loads the factory demo | #140 | ○ (W12) | |
| **CLEAR PATTERN** in the FUNC menu: every track in one press, OK twice, one undo | #86 | ○ (W16) | Keeps sounds, lengths, speeds and swing |
| **Help for the screen that is up**: its knobs in words and its gestures, every screen and EDIT/MIXER page, then five shared pages (FUNC + key, FUNC + knob or pad, upper pads, the performance mixer); screen keys turn its pages while FUNC is held; a quick FUNC tap says `HOLD FUNC: HELP`, an OK tap in GRID `HOLD OK: TRACK MENU` | #107, WIP | ○ (W19, W52) | Text only; it says what the build does, so a changed gesture changes `core/help.cpp` too |
| **PERFORM names its FUNC layer**: while FUNC is held the gauges read REL LEN NRG RND with their values; the FUNC help puts PERFORM LIVE second | v0.6.0 | ○ (W77) | |
| **One confirmation wording**: every two-press step reads `<KEY> AGAIN: <WHAT>` (`OK AGAIN: DELETE`), held by tools/check_rules.sh | v0.6.0 | ○ (W77) | |
| HOME = GRID, HOME twice = KEYS | v0.1.0 | ◐ | |
| Lit, self-naming performance pads; mode keys green/red by screen | v0.1.0 | ○ (W8, W20c) | Upper pads are printed TRK 1-7 but are performance pads (Roland's choice) |
| Arrow-key navigation model (UP/DOWN rows, LEFT/RIGHT sideways, OK picks, CLR back) | v0.1.0 | ○ (5, "Arrow keys") | |
| Screens: GRID, step page, EDIT (6 pages, 8 on the VA, FM4 and GRAIN machines, 9 on WAVE), MACHINE, KIT, SOUNDS, KEYS, MIXER (17 pages; UP/DOWN jump a group), PERFORM, PROJECT (5 pages), SAMPLES, RESAMPLE, menu | v0.1.0 | ◐ (4) | |
| Fixes: the FUNC menu never shows a MUTATE verdict OK would not give; OK in RESAMPLE no longer retargets a take being written | #84 | ○ | |

## Engines (machines)

Eight tracks, any machine on any track (MACHINE, FUNC+EDIT). Each track: 16 parameters on four
pages (SRC, FLTR, AMP, FX), plus LFO and ARP pages, and ENV and OSC pages on the VA, WAVE,
FM4 and GRAIN machines.

| Feature | Since | Unit | Known limits / notes |
| --- | --- | --- | --- |
| KICK (909-style, 2 voices, follows the note) | v0.1.0 | ✔ plays in the default beat | One-shot; DEC is the length |
| SNARE with clap mode (2 voices) | v0.1.0 | ✔ default beat | One-shot |
| HAT, 808 recipe (2 voices), track 3 chokes track 4 | v0.1.0 | ✔ default beat | Choke pair is fixed to tracks 3→4; the CHK knob only shows it |
| **Both hats on one track** in the demo kit (an open hat = OPEN's DEC, NOI and LVL locked; the next hit closes it), the rim on track 4, and an **acid line on track 5** (VA MONO, ACID): A04's line with an offbeat bass under it, a murmur in A01 | v0.7.0 | ○ (W96) | The demo sounds different; saved projects do not. One more VA MONO voice in A04 |
| PERC, 2-operator FM (2 voices) | v0.1.0 | ✔ default beat | One-shot |
| SAMPLE: one-shot or 1-16 equal slices by note, 4 voices, 4 play modes (fwd, loop, rev, rev loop) | v0.1.0 | ◐ default beat's loop track (placeholder sample) | Unit sample loads: 13b, 15b-15d |
| SAMPLE **SLC AUTO**: slices at up to 15 detected hits | v0.1.0 | ○ (15c2) | Hit points are found at load, not editable |
| SAMPLE **zones**: up to 16 files on one track, loaded into one range; the note picks the zone (C4 zone 1, wrapping), each with START..END, LVL+GAIN, TUN, MODE (ONE, LOOP, BAR 1/2/4/8 repitched to the tempo) and CHK 1-4; SLC reads `ZON` | v0.7.0 | ○ (W101) | BAR repitches, no time-stretch; GRAIN plays zone 1; a zone never streams; a stereo zone widens the mono ones (double their RAM) |
| SAMPLE **zones on the unit**: FUNC+OK in SAMPLES adds a zone; the track menu's ZONES row lists them and edits START, END, LVL, GAIN, TUN, MODE, CHK, the file, the order, and removes one; BAR zones keep to the bar lines (start where the song is in their bars, put back on a bar line after a tempo change) | v0.7.0 | ○ (W103) | A file edit reloads the whole track; a BAR zone is not heard on UP/DOWN in ZONES; PIT or TUN on a BAR zone lets it run free of the bars |
| A file picked on a SMP track plays whole from its start (STA 0, LEN 127, one slice, DEC 127) | #133 | ○ | Only a pick; a project or kit load keeps its saved values |
| Switching a track's machine loads that machine's default sound (a switch to GRN loads CLOUD) | #133 | ○ | |
| **SAMPLE holds notes**: SUS and REL on the ENV page (SUS up holds a sample, a looped one becomes a pad, for LEN or a held pad; REL 30 ms-8 s) | #173 | ○ (13k2) | ATK stays on AMP, so ENV's A and D read `---` on SAMPLE |
| GRAIN: up to 8 grains in one voice | v0.1.0 | ○ (8, 8b / U3) | Most expensive machine; outside the POLY budget (thinned by the CPU guard); no tempo sync of its own |
| **GRAIN rework**: +6 dB, PIT in whole semitones, SIZ 8-680 ms, ENV page (ATK SUS REL: pads that hold for LEN), OSC page (SCN scan/time-stretch, PSP detune or octave shimmer), values in units, 8 SOUNDS (OK in EDIT), a switch to GRN loads CLOUD | #134 | ○ (W25) | SCN is free-running, not tempo-locked; older projects' GRN tracks play 6 dB louder with slightly different SIZ and PIT snapped to the nearest semitone |
| VA MONO: saw or pulse, OSC 2 (detune or sync), sub, noise, drive, own filter and envelope, accent, slide, glide | v0.1.0 | ✔ default beat bass | At SUS 0 (default) DEC is the note's length and LEN is not heard; see the ENV row |
| VA POLY: up to 6 notes, 13 chord types with inversions, DET | v0.1.0 | ✔ default beat chord | At SUS 0 LEN only shortens a note; see the ENV row. No stereo spread or unison 2 (in SPEC) |
| **Held notes on the VAs: ENV page** (ATK SUS REL FSU, seventh EDIT page; named ASR until #174); with SUS up a note holds while the key is held or for its step's LEN (up to 64 steps) | #90 | ○ (13k) | Held voices count against the 12-voice POLY budget for as long as they hold; MONO counts LEN only once SUS is up |
| **VA sound rework: OSC page** (WAV OS2 SUB DRV, eighth EDIT page): saw or pulse width, a detuned or hard-synced OSC 2, sub level, drive into the filter; RES self-oscillates near the top, LP24 squelches like LP12 | #118 | ○ (13p, W22) | Older projects lose the old fixed synced pulse (load `SAW OFF 102 000`). The monos have no key tracking to the filter |
| **One filter on the synths (D8)**: on the VA and WAVE machines FLTR is the voice's own filter (CUT RES ENV FDE; FDE its own decay, or 0.55 x DEC at 0), the insert filter one TON knob; **velocity opens the filter (D15)**; **cutoff floor (D9)**: a swept cutoff stops at about 100 Hz | #139, #147 | ○ (13q, 13e) | Older projects' insert filter on these tracks loads as the nearest TON, without its drive and resonance |
| **WAVE MONO and WAVE POLY**: the VA voice with a wavetable (16 built-in tables of 16 frames: TBL POS, MOT envelope to position, WRP phase bend, DET second reader), 14 + 14 factory sounds | #122 | ○ (W23) | CPU per voice is a host estimate until the emulator and the unit measure it (BUDGET "WAVE"); a table is built when a track first sounds it (8 slots, 1.25 MiB; the sub plays alone for a moment). No user tables from the card yet, though the slots leave room for them |
| **WAVE scan: the SCAN page** (MOD SPD END CRV, ninth EDIT page on WAVE MONO and WAVE POLY): the position moves from POS towards END with each note: OFF FWD REV LOOP LREV PING RET SINE RAND DRFT, SPD free or synced as the LFO's RAT, CRV the curve; 2 + 2 scanning factory sounds | #246 | ○ (W73) | Control rate (2-6% of a WAVE voice on the host, BUDGET "WAVE scan"); not an LFO or mod-slot target; lockable, scene and macro. Older projects load it OFF. No user wavetables yet |
| **FM4**: four-operator FM, eight algorithms, operator 4 feedback, an index envelope, six voices with chords in the shared 12-voice POLY budget; 8 factory sounds | #126 | ○ (W24) | CPU per voice is a host estimate (about 1.7x a VA POLY voice) until the unit measures it; the emulator shows no peak above the factory beat (BUDGET "FM4", E15). High notes at high IDX are capped for the whole operator chain so they do not alias (#189; W54). |
| **Demo projects reworked** (2026-11-29): A01-A05 and NEW open with PSH, CLP, MNO, the drum bus and WID on the hats; the ten starter projects regenerated on the re-voiced presets with matched levels and the same stages; starter sample pack re-rendered | WIP | ○ (W95) | Saved projects keep their sounds. The starter projects are 2-5 dB louder than before (DRIFT unchanged). CPU: docs/BUDGET.md, "The demo projects reworked" |
| **A01's factory sounds re-voiced** (ROLL, STAB, 909, CLAP, CLOSED, OPEN, RIM) and the rest of every list swept for measurable wins (23 more) | #282 | ○ (W94) | A01 sounds different; saved projects keep their sounds. A01 +0.47 points cl6x (BUDGET) |
| **Drum presets re-voiced** (2026-11-29): 7 HAT, 4 SNARE, 2 PERC against RY Phantom's and Oblivion's one-shots; SNARE and HAT presets carry the CLAP and CYM pages | #281 | ○ (W93) | SIZZLE, RIDE and SHIMMR turn on CYM's tail (about 1-1.4 points each, cl6x, #278) |
| **Synth presets re-voiced** against RY Oblivion's loops and one-shots (2026-11-29): 23 sounds on VA MONO/POLY, WAVE MONO/POLY and FM4; basses high-pass the sub's rumble (TON) and gain drive and top | #280 | ○ (W92) | Scored by octave bands, not by ear: the A/B renders are the judge. A few WAVE MONO basses at LVL 127 are 1-2 dB under their old level |
| **Synthesis review pass** (2026-11-30): the VA POLY and WAVE POLY filter follows the keys above middle C (0.75 octave per octave); FM4 feedback averages two samples (no tone at half the sample rate), FM4 velocity and accent reach the level; KICK TAPS ghosts start at zero phase | #303 | ○ (W111) | Key tracking is a fixed amount, not a knob (the OSC page is full). FM4 notes at velocity 127 are 1.5 dB louder than they were. Worst case 47.74% with cl6x after it (docs/BUDGET.md) |
| **Synthesis review, the taste calls** (2026-11-30): VA MONO's filter saturates (the resonant stage's state through the soft clip, every sample); HAT's six squares are band-limited; SNARE's body starts 35% sharp and settles in 6 ms | #307 | ○ (W117) | Fixed amounts, no knobs. ACID is about 1 dB quieter. 0.55 to 0.82 points with cl6x; GCC-only `stack` trips the CPU guard (docs/BUDGET.md) |
| **FM4's OPS page: modulator waves** (2026-11-30, synthesis review item 11): WAV on EDIT's ninth page gives operators 2 and 4 the sine or one of three variants of it, SIN2 (odd harmonics), HALF (even), DBL (the first three about level); the carriers stay sines; presets REED, HORN, TINE | v0.7.0 | ○ (W122) | The SCN page's first slot, a number 0-3. KIT.BIN's generation byte goes to 2, so a kit from before WAV opens on SIN; scenes, locks and user sounds are not cleared. A note whose wave would fold past half the rate plays the sine. Same loop, a second table pointer: no cost (`scenario_fmwave` 29.65% with cl6x, as `scenario_fm`) |
| **FM4's ACC: accent to the index** (2026-11-30, from the synthesis review): the OPS page's second knob lifts an accented note's index, to twice at 127, so an accent is brighter as well as louder; 0 is level only; EPIANO, BASS, BLIP and DUBSTB set it | v0.7.0 | ○ (W124) | The SCN page's second slot, 0-127. KIT.BIN's generation byte goes to 3: an FM4 track from before it opens at 0 (the slot held SCN's default SPD, 28). The lift comes before the fold-over cap. Control rate only: no cost. FM4 presets write the slot as their own number, 0 where they name none |
| **FM4's RT4 and DC4: operator 4 on its own** (2026-12-09, from the engine review): OPS knobs C and D. RT4 0 is RAT's ratio, 1-127 twelve zones (0.5 1 1.41 2 3 3.5 4 5 7 9 11 14); operator 4 keeps operator 2's deviation (its index x RAT / RT4) on algorithms 1-5. DC4 0 is IEN's decay, 1-127 shortens operator 4's index decay up to 32 times. On A5 the two pairs take their own fold-over caps. Presets DXEP, TUBBEL | v0.9.0 | ○ (W144) | The SCN page's last two slots, 0-127. KIT.BIN's generation byte goes to 5: an FM4 track from before it opens both at 0 (the slots held SCN's END and CRV, 127 and 64). FM4 presets write all four OPS bytes. A second index envelope a voice, stepped once a control slice: under 0.02 points a voice (estimate) |
| **PERC's NOIS page** (2026-11-30, synthesis review item 12): a noise layer beside the FM pair on the ASR page's slots: NSE mix (0 off, 64 noise under the full pair, 127 noise alone), NDC its own decay (3-800 ms, HOLD), NCL a band-pass 400 Hz-12 kHz; presets SHAKER, BRUSH, SNPTOM | v0.7.0 | ○ (W121) | KIT.BIN's LFO SLOW section grew one byte (the drum pages' generation), so a kit from before NOIS opens with it at 0; scenes, locks and user sounds are not cleared. Costs 1.0 point with cl6x (`scenario_nois` 28.91% against `scenario_m7` 27.90%) |
| **GRAIN in stereo** (2026-11-30, synthesis review item 6): with the track's WID up each grain is born at its own place (sides in turn, 35-100% of the knob's reach) and the cloud renders as a pair into the stereo insert chain | v0.7.0 | ○ (W120) | One zone, no unison. A stereo sample is still summed. The same grains at any WID; WID 0 is bit-exact mono. Replaces the highs widening on GRAIN tracks. Costs 0.74 points with cl6x (`scenario_grainwide` 29.36% against `scenario_grain` 28.62%) |
| **DRF, the VAs' ANLG page** (2026-12-09, from the engine review): each oscillator's pitch wanders slowly on its own (a new point every 32 ms, smoothed over 0.26 s; about 3 cents peak to peak at 50, 7 at 127); on VA POLY each voice also takes its own cutoff, up to 12% either side at 50 and 30% at 127; each note restarts its path from the voice and the note, so a pattern repeats exactly; presets and the factory BASS (30) and CHORD (40) set it | v0.9.0 | ○ (W144) | The SCN page's first slot on VA MONO and VA POLY, 0-127. KIT.BIN's generation byte goes to 4: a VA track from before it opens at 0, whatever the slot held (SCN's MOD 0, or a scan mode a WAVE machine left). User sounds are not cleared: a VA sound saved after a WAVE machine on the track can hold a scan mode there (a few counts: half a cent of wander at most). Six multiplies a control step a voice while DRF is up, none at 0 (bit for bit) |
| **SFM, FM from the sub on WAVE POLY** (2026-12-09, from the engine review): AMP knob B (slot 7, free on WAVE POLY) phase-modulates each reader from a triangle an octave under it, up to 0.35 turns on a square law (0.09 at 64), so the odd multiples of half the note come in: weight, then growl, an octave down; presets GRLSTB (SFM 80) and DRKPAD | v0.9.0 | ○ (W144) | No format change: every WAVE POLY kit holds 0 in slot 7 (D8 zeroed it, and no knob or sound wrote it since). Its own loop, strata_wave_add_pm, with WRP's bend folded in; the mip level is picked for 1 + 2 x depth the read speed. The plain and warped loops run at SFM 0. Not on WAVE MONO, whose slot 7 is ACC. `scenario_sfm` measures it |
| **INT, GRAIN's shimmer interval** (2026-12-09, from the engine review): OSC knob C (slot 30, free on GRAIN) picks where PSP's octave share goes: 0-31 UP an octave (PSP as it was), 32-63 DOWN an octave, 64-95 BOTH in turn, 96-127 DARK, a fourth under the note (2^(-5/12)) and an octave down in turn; preset UNDER (PSP 112, INT DARK), FREEZE's spray 6 -> 18 | v0.9.0 | ○ (W144) | KIT.BIN's generation byte goes to 6: a GRAIN track from before it opens UP (the slot held what another machine left, or the legacy sub 102 in a kit from before OSC). Read only in PSP's octave zone; the turn is a per-voice flag, no cost in the grain loop |
| **KICK's KNK at twice the reach, and the pages' generation everywhere** (2026-12-09, from the engine review): KNK at 127 adds 30 x f0 at the hit (was 15), about 1.5 kHz on a 49 Hz kick; the techno presets keep their KNK and so knock higher. `kit_page_upgrade` takes a byte of any file from before a page's generation back to what it played: the kit, scenes, macro ranges, step locks and user sounds | v0.9.0 | ○ (W144) | KIT.BIN's generation byte goes to 7: KICK's KNK in an older kit, scene, macro range or lock is halved (rounded up, 127 -> 64), a KNK random range's width too. User sound banks gain a one-byte section 3 (absent = generation 3), which also stops an old FM4 sound or scene playing RT4 at 14:1. Locks go by the main kit's machines; PERF lane moves keep their values |
| **AIR, HAT's noise over the band** (2026-12-09, from the engine review): a page of its own after CYM (slot 40, the SCN page's first): NOI x (1 - AIR) of the noise still goes through TON's band-pass with the squares, NOI² x AIR of 1.5 x the noise joins behind it, untuned (Plaits' hat adds its noise after the band; STRATA's went through it, so a noisy hat whistled 10-15 dB over its own spectrum at the band); presets AIRY and AIROPN | v0.9.0 | ○ (W144) | KIT.BIN's generation byte goes to 8: a HAT track from before it opens at 0 (bit for bit the old hat). Level within 1 dB of AIR 0 at TON 70-86, 3 dB under at TON 105 (NOI 60-127, host). CYM's tail keeps the old source. Its own back loop, strata_hat_back_air: one multiply-add more a sample while AIR is up |
| **BND, the clap's band opened** (2026-12-09, from the engine review): SNARE's CLAP page knob D (slot 27, free) moves the clap's noise band Q from SNP's (0.5 + 2 x SNP, a honk at the cutoff at the top) towards 0.8, with the noise made up by the root of the Q's ratio (+4.9 dB at SNP 127); preset CRACK (TCLAP with BND 127) | v0.9.0 | ○ (W144) | Clap mode only; snare mode bit for bit. KIT.BIN's generation byte 8: a SNARE track from before it opens at 0. Level within 0.6-0.9 dB of BND 0 (host). No cost: the band's k is picked per voice |
| **Stereo files in stereo on SAMPLE** (2026-12-09, from the engine review): with the track's WID up, a resident two-channel file plays as its pair into the stereo insert chain, out_l = L(1 + s) + R(1 - s) and out_r = L(1 - s) + R(1 + s) over two (s = WID / 127); the chain's highs widener is off under it | v0.9.0 | ○ (W144) | No format change. WID 0, a mono file or a stream: the mono machine, bit for bit; the pair's middle equals it (to 1e-5). One pass reads both channels (strata_sample_read_pair) and one mixes them (strata_sample_mix_pair), cl6x loops; the declick takes both. Host 1.68x a voice. `scenario_samplewide` (the zones kit, WID 48) measures it against `scenario_zones` |
| **WAVE table prefetch** (2026-12-09, from the engine review): once the tables the WAVE tracks sound are built, the rest of the library follows in the background (the same 2 ms of a main-loop pass), one slot a table, none evicted | v0.9.0 | ○ (W144) | +1.25 MiB (init 105.17 MiB, 14.83 spare). No audio cost; nothing built without a WAVE track. Stays only if E14's time to the first table is over about 50 ms (docs/BUDGET.md) |
| MID: plays an outboard synth over MIDI; SRC/AMP knobs send CC 74/71/73/72, 70/75/76/77 | v0.1.0 | ○ (8d) | No sound or CPU of its own; no scale fold |
| Key and scale per pattern (15 scales), fold for the VA, WAVE and FM4 machines, GRAIN and unsliced SAMPLE; sharps everywhere | v0.1.0 | ○ (7) | |
| **NOTE view**: TUN / PIT read as a note (where TUN puts C-4) and turn a semitone a click; push the knob for 0-127 | #88 | ○ (W3) | Chromatic, not by scale (TUN applies after the fold). 128 bytes per range, so many notes are a few cents off (`+`/`-`). Not saved: on at every start |
| Golden renders pin every machine's sound | v0.1.0 | — | Host only |

## Sequencer

| Feature | Since | Unit | Known limits / notes |
| --- | --- | --- | --- |
| Up to 64 steps a track, per-track length and speed (2x ... 1/8): polymeter | v0.1.0 | ○ (M3) | |
| **Speed 3/2: 16th-note triplets** (16 ticks a step, 24 to the bar) in the track menu's SPEED, between 2 and 1 | #213 | ○ (W57) | Older builds play a 3/2 track at 1x. The arp, rolls and REPEAT had 1/16T already |
| **Track Launch**: each track can play the same track's part of another pattern (LAUNCH, PROJECT twice), queued on the boundary; read only until CAPTURE (hold OK on LAUNCH, or the track menu's CAPTURE row), COPY reads the borrowed part; PIN; saved in the project | v0.6.0 | ○ (W64, W77, W82) | Not in the chain. CAPTURE is not undoable. The emulator cannot press pads, so the held-pad launch is host-tested only |
| Steps, trigless steps (FUNC + tap), STEP LED colours | v0.1.0 | ◐ | |
| Step page: NOTE, VEL, LEN, MICR (±11 ticks), PROB, COND, RTCH 1-8, RAMP, ACNT, SLID, CHRD | v0.1.0 | ○ (6) | LEN is the note length on VA POLY, on VA MONO once SUS is up, and for MIDI out; ignored by drums, SAMPLE and GRAIN |
| Trig conditions: a:b, FILL, PRE, NEI, 1ST and their NOTs; seeded | v0.1.0 | ○ (M3) | |
| **Play modes per track**: FWD, REV, PING, RND1-RND16 (the track menu's PLAY, hold OK in GRID); seeded, the pattern untouched | #148 | ○ (W13) | Live on PERFORM too: LIVE RND, below |
| Parameter locks: 8 a step, 1,024 a pattern; push the knob to remove one | v0.1.0 | ○ (6) | `FULL n` when the pool is full (never reached on the unit) |
| **Random lock ranges** (hold STEP + FUNC + turn): each pass a new value within the range, drawn from the pattern's seed | #167 | ○ (W37) | Takes one of the step's 8 lock slots |
| **Parameter slide** (hold STEP + FUNC + push): a lock glides to the next step that plays, in play order | #167 | ○ (W37) | Ignores the target step's condition and probability, swing and micro-timing; not on a step stutter |
| Pattern swing and **per-track swing** (PATTERN page) | v0.1.0 | ○ (13e) | |
| **FEEL**: DRIFT 1-6 (each track its own curve) or WAVE 1-6 (one four-bar curve), over swing and micro (PATTERN page, D) | #152 | ○ (W29) | Up to 6 ticks of 96 PPQN; seeded |
| Euclidean fill (FUNC + A/B/C in GRID) | v0.1.0 | ○ (M3) | |
| Copy/paste a step, a range or a track; range transpose and nudge | v0.1.0 | ○ (M3) | |
| **Pattern menu** (hold OK on a PROJECT slot): COPY, PASTE, CLEAR, DOUBLE; FUNC + UP / DOWN / LEFT on the slots | #140 | ○ (W12) | DOUBLE stops at 64 steps |
| **Ratchets over LEN**: RTCH past 8 is a roll at a rate (1/64 to 1/4) for the step's whole LEN, its RAMP across the roll | #185 | ○ (W49) | Roland's RATE + span flag (2026-11-26): bit 7 of the ratchet byte, no file change; an older build plays such a step as a one-step ratchet. A new trig on the track, STOP, a restart or a pattern change ends a roll. Under the arp, the arp takes the step |
| **Hold STEP + upper pad edits the step (D6)**: FILL condition, REPEAT ratchet, MUTE A:B, MUTATE probability, THROW a delay (FUNC: reverb) send lock; FILL + STEP writes a FILL trig | #140, #142, #153 | ○ (W9) | SCENE A/B still perform with a STEP held |
| 16 levels of undo and redo | v0.1.0 | ○ (6) | Chain edits and kit recalls are not undoable |
| Live recording (pads, KEYS, MIDI) with latency correction and QUANTIZE 0-100%; **held length recorded as LEN** (#90) | v0.1.0 | ○ (M3, 13k) | A held NOTE RPT pad records one step: a roll over LEN at the rate (P3, #187) |
| **Chords recorded note for note** on VA POLY, WAVE POLY, FM4 and MID: up to six notes a step (its note plus five extra-note locks), REC MODE REPLACE / ADD in the FUNC menu | #183 | ○ (W48) | Notes of one step share its velocity, LEN and micro-timing; each extra note takes one of the step's eight lock slots |
| Motion recording of knob moves as locks | v0.1.0 | ○ (M3) | MIDI CCs are not motion-recorded |
| **KEYS on the pads: two rows as a piano**, velocity, held, octave pads; the STEP keys are steps there (D12, #142; until then they played the scale) | #85 | ○ (W8) | |
| Per-track LFO: 6 shapes, free 0.06-32 Hz or synced 8 bars-1/32, any of the 16 params; lockable, scene-able, macro-able | v0.1.0 | ○ (13e) | Steps at about 750 Hz; on VA and WAVE an LFO on TUN glides instead (S3) |
| LFO TRIG: FREE, RETRIG, ONE-SHOT (push RAT); ONE-SHOT shapes are envelopes | S2 | ○ (W30) | A kit setting, not lockable |
| **LFO WAV and DST stored as numbers** (format decision C): room for new shapes and destinations; older projects, kits, scenes, macros and locks converted on load; 64-bit lock and scene masks | #205 | ○ (W55) | A project saved now plays its LFOs wrong on v0.4.0 and earlier |
| Cutoff floor (~100 Hz) for LFO, morph and macros; LFO depth on a cutoff about +-3 octaves | D9 | ○ (W30) | The knob and locks still close a filter fully |
| **Two MOD slots per track**: LFO, ENV (the LFO's shape once per note), VEL, PRS (pad pressure), RND (per note) to any sound, ENV or OSC parameter, signed depth; learnt by push C / D on the LFO page and a turn | #168 | ○ (W38) | A kit setting, not lockable; not on LFO or ARP knobs; on MID the slots reach the CCs |
| Per-track arpeggiator: UP, DN, U/D, ORD, RND, 1/4-1/32T, 1-4 octaves, gate | v0.1.0 | ○ (13h, W54) | On POLY it uses the shared voice budget. RND draws a new run on every pass since #190 |
| **Arp VAR, RHYTHM, ACCENT, RATCHET** (push A-D on the ARP page): CONV DIVG THUMB PINKY; 11 rest patterns (rests hold the note); 7 accent patterns and CYC; ratchets 2-4 on fixed slots or by chance | #184 | ○ (W51) | Kit settings (KIT.BIN section 12), not lockable or scene-able |
| **ARPS**: OK on the ARP page loads one of 14 factory arps (all eight settings) into one track, AS WAS puts it back | #184 | ○ (W51) | Any machine |
| Banks A-H x 16 patterns, queued changes (END, 16, 32, NOW) | v0.1.0 | ◐ (3b) | |
| **Queue from any screen**: hold PROJECT + STEP n queues slot n of the shown bank and the screen stays; PROJECT opens on its release | v0.6.0 | ○ (W67) | The bank is the one PROJECT last showed |
| Chain of up to 64 entries, repeats X1-X16 | v0.1.0 | ○ (3b, 12) | |
| **CHAIN follows the song**: while the chain plays, CHAIN's cursor and lane go with the playing entry (`FOLLOW`); UP, DOWN or an edit holds the cursor, the next PLAY or STOP follows again | v0.9.1 | ○ (W150), E (scenario_chainfollow.sh) | Not while the SECTION view is open |
| **Song mode**: per-entry mute recall, SONG plays once and stops | v0.1.0 | ○ (13i) | |
| **Song sections**: a chain entry's SCN, MRP (SNAP, RIDE, BACK, SNAP A), NRG, BPM, TRN and MUT CAP, applied as it starts; the SECTION view (push A on CHAIN) with quick fill (hold OK); saved in PROJECT.BIN section 10 | v0.6.0 | ○ (W71), E (scenario_sections.sh) | BPM is skipped under an outside clock. Quick fill writes SNAP or SNAP A, whichever side the morph is nearer. TRN (W82) is byte 7, which older builds ignore: they play the entry untransposed |
| **Kit per section**: a section's KIT (third SECTION page, knob A) recalls one of eight song kits K1-K8, KIT_1..8.BIN in the project folder, on the entry's first beat; the next entry's kit is read ahead; the KIT browser's third page stores and loads the song kits | v0.7.0 | ○ (W105), E (scenario_sectionkit.sh) | A kit read too late lands at once and says `KIT LATE`. A sample the kit needs loads during the section before when it fits beside the playing one (see below). Song kits need a saved project; SAVE AS and rename carry them. Quick fill leaves KIT `--` |
| **Section kit samples load ahead** (review 2026-11-30, proposal 9): a song kit's differing sample loads during the section before into the track's staging range and plays from the boundary; SAVE says `SAVING  K2 UNCHANGED` after an edit to the live song kit | this PR | ○ (W125) | Zone tracks, streamed files and files that do not fit beside the playing one load after the boundary (host: test_storage, test_samplepool) |
| **Next song**: push A on PROJECTS queues a project as NEXT; the transport's stop (SONG END or STOP) opens it while the tails ring, and it starts by itself under the internal clock once its samples are in | v0.7.0 | ○ (W106), E (scenario_nextsong.sh) | Under an outside clock it opens on the outside STOP and plays on the outside START. Unsaved edits take a second push. Writes nothing; no set list file yet |
| **ARR REC**: a jam written into the chain a pass at a time (a repeat when nothing changed, a new section entry with MUT CAP, SCN, MRP SNAP/SNAP A, NRG, TRN, BPM when something did; X16 split; 64 entries); ARR UNDO swaps the chain from before back in, one level | v0.6.0 | ○ (W74), E (scenario_arrrec.sh) | A pass is what played at its start (12 ticks of grace); a cut pass counts from half. No BPM under an outside clock. Track Launch: see the next row |
| **ARR REC keeps Track Launch**: a pass with a borrowed lane is CAPTUREd into the first free slot of the bank without switching, and the entry names it (`LAUNCH IN A05`); the same mix in a row shares the slot; no slot or too many locks: the playing pattern alone (`LAUNCH NOT KEPT`) | v0.6.0 | ○ (W76), E (scenario_arrlaunch.sh) | Parts replay from the slot's step 1 (a NOW or grid launch replays shifted). A slot a queued change or launch is about to land on is never taken. ARR UNDO empties the captured slots (not one edited since or playing), and such a take cannot be redone (W82) |
| **PERF lane**: timed moves inside a chain entry, played with the chain: FX (an effect and its amount, ridden), ENERGY, MORPH, MACRO (ridden or jumped), FILL and REPEAT (held), LIVE RND, MUTES; each says `LANE ...`; hands win until the next move on that control; saved in PROJECT.BIN section 11, written by the showcase generators | v0.9.0 | ○ (W138), E (scenario_perflane.sh) | No editing on the unit yet (made on a computer); not recorded by ARR REC. Written only when a project has moves, so other projects are the same files; an older build plays the project without them |
| Restart (FUNC+PLAY) and stop-and-reset (FUNC+STOP, also resets the chain) | v0.1.0 | ○ (11) | |

## Performance

| Feature | Since | Unit | Known limits / notes |
| --- | --- | --- | --- |
| FILL pad, auto-fill (every 4/8/16 bars) | v0.1.0 | ◐ (3b) | |
| REPEAT: beat repeat of the master, 1/4-1/32T, pitch-drop with FUNC | v0.1.0 | ◐ | |
| Mutes on the bar (FUNC + track pad; several pads in one bar since #139), MUTE MODE, 8 stored mute states | v0.1.0 | ○ (3b, W12) | |
| 16 scenes, A/B morph on VALUE, capture whole or one track | v0.1.0 | ◐ (3b) | Morph position is not saved; locks are not morphed (parked) |
| 4 macros of up to 4 targets, sweep from the live value; demo B ACID, C DUB, D DRIVE | v0.1.0 | ○ (3b) | |
| **Macro learn by turning (D11)**: push a macro's knob in PERFORM, turn EDIT knobs, OK | #141 | ○ (W10) | |
| The kill EQ's bands learnt by turning on MIXER's EQ page during MACRO LEARN (FUNC + STEP 5-7 retired) | #156 | ○ (W32) | |
| **LOCK** (FUNC + MUTATE: hold stores, tap jumps, tap again swaps back), one per pattern, RAM only | #149 | ○ (W20c) | Not saved; the kit is shared, so a jump brings that lock's sound to every pattern. Track Launch: the lanes' sources are held apart from the pattern and put back (W78; host-tested, the emulator cannot press pads) |
| **REL ALL / LEN ALL**: every track's release (FUNC + A) and every note's length (FUNC + B) in PERFORM | #152 | ○ (W29) | Live only; LEN ALL leaves gateless notes (drums, arp) alone |
| **LIVE RND**: FUNC + turn D in PERFORM shuffles every armed track in blocks of 1-16 steps, FUNC + lower pad arms that track, the kick out at start; OFF is the grid at once | #166, v0.6.0 | ○ (W36, W77) | Live only, in a LOCK; the pattern is never written |
| **ENERGY**: FUNC + turn VALUE on every screen (PERFORM's FUNC + C until the 2026-11-30 review change) thins every track in tier order down to a breakdown, or adds ghosts and lifts probabilities up to the peak; FUNC + tap VALUE back to 0 | #224, v0.6.0; FUNC + VALUE unreleased | ○ (W62, W79, W81, W97) | Live only, in a LOCK; the pattern is never written. A turn of VALUE or PERFORM's A-D keeps its layer until the knob rests 250 ms, so FUNC let go mid-turn moves no tempo or macro. Ghosts copy only trigs that play every pass; 0 after a project load or NEW |
| **ENERGY as a peak** (review 2026-11-30, proposal 4): up lifts every hit (quiet ones most), opens HAT off-beats from +32 when OPN is up, never three ghosts in a row; down keeps the off-beat hats last | this PR | ○ (W115) | Still recoverable: fixed per step, monotone both ways (host: test_energy) |
| **TECHNO as the demo's kick; SOUNDS lists matched in level** (review 2026-11-30, proposal 7): each preset plays about as loud as its track's factory sound; BREAK 2 LU under PEAK | this PR | ○ (W116) | Older short kicks stay 3-7 dB under TECHNO (LVL at the top); held PAD/STRING/SWELL quieter (host: test_sounds) |
| **TRANSPOSE**: FUNC + SEL< / SEL> on every screen moves the melodic tracks (VAs, WAVEs, FM4, GRAIN, unsliced SAMPLE) a scale step, -12..+12, staying in the key; the FUNC menu's row makes it semitones with the key moving; both screen keys back to 0 (pressed together, no step first) | v0.6.0 | ○ (W75, W82) | Live only, in a LOCK; nothing written. Drums, sliced samples and MID never move. A held key is let go of at its own pitch (scenario_transpose) |
| **VariSpeed**: FUNC + turn C in PERFORM (FUNC + VALUE until the 2026-11-30 review change) moves the tempo and every machine's pitch together, an octave each way in tenths of a semitone; 0 is a detent | v0.6.0; PERFORM's C unreleased | ○ (W70, W97) | Internal clock only. Not saved, not in a LOCK; the project keeps its tempo. MID notes are not moved. No CPU at rest; at +12 SAMPLE and GRAIN read twice as fast (scenario_varispeed) |
| Pad pressure bends macro A | v0.1.0 | ○ ("Pad feel") | |
| THROW to delay or reverb | v0.1.0 | ◐ | |
| MUTATE (rotate, density, velocity, micro, chance, notes), OK keeps, CLR reverts | v0.1.0 | ○ (10) | |
| **GEN and EVOLVE** (hold OK in GRID or KEYS): a new drum or melodic part in the key (DENSITY, RANGE, LEAP, WHAT); a track mutating on its own every 1-8 loops, ORBIT or DRIFT, KEEP or HOME | #195, #200 | ○ (W52, W53) | The mutation and amount are PERFORM's MUTATE setting; MIX draws one each turn. Saved in PROJECT.BIN (section 7); HOME is not |
| **GEN TYPE** (track menu): KICK, SNARE, HATS, PERC, MONO or POLY per track, each writing its own kind of part (four on the floor, backbeats and fills, off-beat hats and ratchets, a 3+3+2 figure, a line in the key, chord stabs through a progression) | this PR | ○ (W52) | Starts on the machine's type and returns to it on a machine switch; saved on the end of PROJECT.BIN's section 7. LEAP reads FILL on a drum type |
| **GEN ALL** (the FUNC menu's second row, FUNC+HOME, DOWN, OK): GENERATE on every unmuted track at once, each of its own TYPE with the track menu's knobs, one undo level; OK again for the next idea | this PR | ○ (W98), E (scenario_genall.sh) | A muted track and a launched (READ ONLY) lane keep what they have. The notice counts the tracks |
| **GEN as a band** (GEN ALL and GENERATE): the bass (the MONO track with the most SUB) from C2 on the off-beats, off the kick's steps; every other MONO track answers in its gaps an octave up; PERC spreads hits over slices or zones; a clap gets two ghosts at most | #301 | ○ (W112), E (scenario_genall.sh) | GEN ALL writes kicks, bass, answers, then the rest; GENERATE reads the other tracks as they stand. Muted tracks count for nothing (host: test_generate, test_engine_evolve) |
| **CLR is back on every sample screen** (review 2026-11-30, proposal 5): ZONES' A/B open PREP (START/END's one home), a zone is removed by OK held twice, a SLICE point by push B twice | this PR | ○ (W118), E (scenario_zoneedit.sh, scenario_prep.sh) | CONTROLS rules 6 and 7 (host: test_ui, test_help) |
| **A shorter road to PREP** (review 2026-11-30, proposal 6): push STA/LEN on SRC opens PREP; a take put on a SAMPLE track opens PREP; RESAMPLE FREE takes (OK to OK, stopped or running) | this PR | ○ (W119) | A FREE take is as long as the take buffer; with AUTO REC it waits for the input (host: test_ui, test_engine_gaps) |
| **ADD STARTERS** (PROJECTS' file menu): the ten starter projects, built into the app (about 33 KB, `core/starterpack.hpp`), written to the card a file a pass; one already there is left as it is | #336 | ○ (W133), E (scenario_starters.sh) | For the Apps page. host: test_starterpack (the packed files match content/starter), test_ui |
| **ADD SAMPLES** (PROJECTS' file menu): the sample pack, which the Apps page installs as two packs in `/ENAGA/DATA/STRATA/PACKS` (`enaga-app.json` "files", Enaga 0.6.0), copied into `/SAMPLES/STRATA` a chunk a pass; a file there at its full size is left as it is | this PR | ○ (W139), E (scenario_samplepack.sh) | `tools/sample_pack.py` builds the packs from the card builder's samples.zip, the table in the app (`core/samplepack.hpp`) and the manifest's "files"; its `--check` runs in CI and `tools/publish_release.sh` attaches the packs. host: test_samplepack, test_ui |
| **Menus by group** (review 2026-11-30, proposal 8): the FUNC menu's DO and SET parts (screen keys jump; GEN ALL one DOWN), the track menu's groups on the screen keys, PROJECTS' RENAME/DELETE/COLLECT on a held OK | this PR | ○ (W123), E (scenario_genall.sh, scenario_clear.sh) | Push A on PROJECTS stays NEXT; pushes B-D point to the menu (host: test_ui, test_help) |
| Note repeat on the pads, pressure as velocity | v0.1.0 | ○ (13f) | Recorded with REC as a roll over LEN (P3, #187; not at 1/4T) |
| Step stutter: hold REPEAT + STEP loops that step on every track (FUNC: one track) | #151 | ○ (W11) | Sequencer, not audio: sounds stay live. Host-tested; the emulator cannot press pads |
| Roll rate on LEFT/RIGHT under REPEAT or a rolling pad, on the live strip | #151 | ○ (W11) | |
| Tape stop (performance mixer slot 8; FUNC + hold push D until #145) | v0.1.0 | ○ (13g) | |
| Delay freeze (performance mixer slot 5, ECHO FREEZE; FUNC + hold MUTATE until #145) | v0.1.0 | ○ (13g) | |
| **Tap VALUE to reset**: the effect's amount, the loop's mix or the morph back to 0, riding over FX GLIDE; FUNC + tap: a cut | #121, #124, #149 | ○ (W20, 13o) | A hold of 0.5 s or more resets nothing; never swing. Where VALUE turns the tempo (no effect picked), a tap is tap tempo (#243, #259) |
| **Performance mixer on VALUE**: push VALUE + STEP picks one of 14 effects (sweeps, risers, echo freeze, wash, mute bus, tape stop, bass kill, pump, crush, noise, gate, build) or the morph (13), VALUE is its amount; hold the STEP to push an effect in | #116, #145, #149 | ○ (W20, W20b, 13o) | One effect at a time. Not saved. CPU host-estimated only (about 2 points worst case with the looper) |
| **FX GLIDE** (FUNC menu): the performance mixer's button jumps ride over OFF, 1/16, 1 BEAT or 1 BAR; back to rest in at most a 1/16 | #149, #157 | ○ (W20c, W31) | Not saved |
| **Master looper** (VALUE + STEP 16): 1-8 bars of the mix from the bar line, VALUE crossfades live/loop, effects go over it; STEP 16 again leaves it and keeps the loop | #116, #120, #139 | ○ (W20, 13o) | Shares RESAMPLE's 30 s buffer: no RESAMPLE or FREEZE while a loop is held. No overdub yet. Not saved |

## FX and mixer

| Feature | Since | Unit | Known limits / notes |
| --- | --- | --- | --- |
| Insert chain per track: drive, filter (LP/BP/HP 12/24), lo-fi, amp, duck, pan, level | v0.1.0 | ◐ (W54) | Off stages cost nothing. A DC blocker follows the drive since #191 |
| **Sidechain duck**, editable: depth per track, source track, attack/hold/release | v0.1.0, editable since #89 | ○ (13l) | MIXER pages DCK 1-4, DCK 5-8, DUCK. Saved in the kit (KIT.BIN section 6; older kits open with the v0.1.0 duck: track 1, 35%, 3/40/120 ms). Not p-lockable, not in scenes or macros: a lock slot would change the pattern and scene file layouts |
| **JAM REC**: the whole jam to `/RECORD/JAM_<n>.WAV`, FUNC+REC twice (RESAMPLE, then again) or the FUNC menu's second row; a REC dot in the top bar and a dim red blink on REC | #226, this PR | ○ (W63, W65) | The finished master (as RESAMPLE's MASTER take), never the click or the audition. 48 kHz 24-bit stereo through an Enaga recording stream, 1 MiB ring; stops cleanly on a full card, at 3 h 51 min, at shutdown; a pulled card leaves the file without its header. Card speed beside four sample streams unmeasured |
| **CLICK and COUNT-IN**: a metronome, and 1 or 2 bars clicked before a PLAY with REC on (CyDrums S6) | #182 | ○ (W47) | FUNC menu rows. STRATA's own click (Enaga has none), 1 kHz / 1.6 kHz on a bar, after RESAMPLE's tap, so never recorded. A count-in starts the clock at once and holds the sequencer, rolls, stutter and arps for its bars. Internal clock only. Not saved |
| **Choke groups** 1-4 for any track: a note cuts the other tracks of its group (CyDrums S4) | #181 | ○ (W46) | Push A-D on MIXER's TRK pages; `C1`-`C4` on the strip. A 64-frame fade on the track's output, then its voices are cut. Two notes of a group on the same frame both sound (a block renders whole). Saved in the kit (KIT.BIN section 11; older kits have no groups) |
| Send A: tempo-synced ping-pong delay | v0.1.0 | ◐ (13c / U4) | |
| Send A **LONG** mode: up to 12 s, wow, diffusion, low cut, true freeze | v0.1.0 | ○ (13j) | ~2x the send's CPU while it rings; load host-estimated only (E11 owed) |
| Send B: reverb | v0.1.0 | ◐ | |
| Send B **HALL** mode with shimmer | v0.1.0 | ○ (13j) | As LONG |
| **HALL's damping a high shelf; SIZ and DMP keep the level** (2026-12-09, from the engine review): each line's damping is a shelf at a corner from 7 kHz down to 1.2 kHz (below it the line loses what DEC says, above it the highs die in DEC x 0.85 down to x 0.07), the input darkened with DMP too (12 kHz down to 870 Hz), and the level made up for SIZ (sqrt(size / 1.2)) and for the shelf (hall_level) | v0.9.0 | ○ (W144) | A dark hall keeps its mids: at DMP 104 a 4 s hall rang 1 s at 1 kHz with the old one-pole low-pass. Within 0.5 dB of the old hall's level at DEC 1.5-10 s (pink burst, K-weighted); SIZ's 7 dB spread taken out. Goldens hall/0, hall/1 |
| **The classic delay's LCT, and a BBD chorus** (2026-12-09, from the engine review): send A's classic delay is STRATA's own copy of Enaga's stereo delay loop with a one-pole high-pass at ROUTE's LCT after the tone low-pass in the feedback, the echo heard the filtered one; send C is a Juno-60 style ensemble (one mono line read twice, a triangle sweep 1.66-9 ms with the sides in antiphase, an 8 kHz one-pole on the wet) | v0.9.0 | ○ (W144) | LCT 20 Hz leaves the lows alone. The chorus has half the pitch wobble at the same DEP, the sides' pitch opposite, and half the memory (1024 floats); the CHO page draws the triangles. Goldens mixer/0-2 |
| **HALL's lines spaced across the cache**: the eight delay lines no longer start 64 KiB apart, so their write heads miss different L2 sets (the unit read about 40 points for HALL before) | v0.7.1 | ○ (W131) | Same audio, bit for bit; 33 KiB more memory. Worked out with `tools/cache_model.py`; the emulator models no caches, so only the unit can show it |
| **The audio code laid out over the cache's sets**: the functions an audio block runs are linked in an order that gives each of L2's 512 sets about the same share of the code a block runs (`tools/hot_text.py --balance`) | v0.10.0 | ○ (W154) | Same audio, bit for bit. Measured with the unit model on a GCC build (means 0.6-4.5 points lower, BENCH, the demo and five songs); laid out on GCC's sizes, which a cl6x build keeps where its code is smaller |
| Delay into reverb (D>R) routing | v0.1.0 | ○ ("The sends, the master and SETUP") | Routing page has one empty slot |
| Master: DJ filter, glue compressor, limiter, output level | v0.1.0 | ◐ | |
| Master **kill EQ**: 3 bands at 250 Hz / 2.5 kHz, kill switches (FUNC + push A/B/C, FUNC + push D all three), scene-able, macro-able | v0.1.0, v0.6.0 | ○ (13d / U6, W77) | |
| MIXER: 8 faders, 12 pages (3 for the duck since #89) | v0.1.0 | ◐ | |
| **EDIT MIX page** (every machine, the last page): WID CHO SLP DCK, MIXER's width, chorus send, SLAP level and duck depth as parameters 44-47: lockable on a step, in scenes and macros | this PR | ○ (W126) | The same kit bytes as MIXER's pages (KIT.BIN unchanged); scenes' MIX in an optional PERFORM.BIN section (older files store none); not a sound's, not an LFO or mod-slot target |

## Samples and resampling

| Feature | Since | Unit | Known limits / notes |
| --- | --- | --- | --- |
| WAV 8/16/24-bit or 32-bit float, mono or stereo, any rate (converted to 48 kHz: 96 kHz low-passed and halved, other rates through a windowed sinc since #143) | v0.1.0 | ○ (13b / U5) | More than two channels refused |
| Background loading, the beat keeps playing | v0.1.0 | ○ (13b) | |
| Long files at 48 kHz up to 349 s, read in 2 MiB chunks (4 MiB until #124) | v0.1.0 | ○ (15c) | 64 MiB sample memory shared by all tracks (32 until 2026-11-23) |
| Other rates: up to 30 s at 96 kHz; longer files stream (#124) | v0.1.0 | ○ (13b) | |
| Streaming of files too big for memory (2 s head + card stream, 4 tracks max) | v0.1.0 | ○ (15d) | Forward only, one voice: no STA, slices or reverse (not feasible, below); GRAIN plays only the head; CPU unmeasured |
| Streamed samples honour LEN (end point, loop back to the head) | #91 | ○ (15d) | A LEN loop inside the 2 s head never touches the card |
| Sample browser (`/SAMPLES`, `/RECORD`), load while playing | v0.1.0 | ○ (15b) | 256 entries a folder; path ≤ 111 characters |
| Sample audition: push A in SAMPLES hears a file, whole, without loading it | #169 | ○ (W39) | Streamed from the card at the file's own rate, -6 dB, after every effect; 8-96 kHz WAVs; one at a time; with the transport running it takes a second push within 2 s (no cue output) |
| Sample browser reaches the stock SmplTrek folders (`POOL` = `/SmplTrek/Pool/Audio`, `SMPLTREK` = `/SmplTrek`), read-only | #117 | ○ (W21) | shown only when the card has `/SmplTrek` |
| Resample the master, 1-8 bars, to a file or straight onto a track | v0.1.0 | ○ ("Resampling") | Takes ≤ 30 s |
| Bounce: resample ONE track alone (B = `TRK 1`-`TRK 8`), mono, before its duck, fader, pan and sends | #109 | ○ (13m) | No emulator scenario: B is an encoder, the emulator presses keys only |
| **Bounce to track**: a take to FILE is offered to a SAMPLE or GRAIN track (`PUT ON TRK 3 GRN`), one OK puts it there | #153 | ○ (13m) | `scenario_bounce` runs a take through Enaga's real file layer. Takes failed `DENIED` on the unit before #153 (Storage made `/RECORD`) |
| **Freeze**: the track menu's FREEZE (hold OK in GRID), a track plays a 1-8 bar loop of its machine from RAM; chain, mix and sends stay live; instant unfreeze | #109 | ○ (13n), E (scenario_freeze.sh) | Not saved: a reload, NEW or kit recall unfreezes. Measured (cl6x): A05 held pad 20.3% to 10.1% average; A01 peaks 7 points lower |
| Sample from the input: LINE, LINE L, MIC, DYN MIC, HI-Z, with level and meter | v0.1.0 | ○ (8c) | Heard through STRATA only with the line input's strip on (MIXER IN); MIC needs headphones in |

## MIDI and sync

| Feature | Since | Unit | Known limits / notes |
| --- | --- | --- | --- |
| Follows the unit's clock: internal, MIDI clock, SYNC IN; refuses tempo/transport under external clock | v0.1.0 | ○ (M7) | STRATA cannot set CLOCK SRC (Enaga has no setter). SYNC polarity not selectable (Enaga) |
| Tap tempo on VALUE, nudge on FUNC + push VALUE + turn | v0.6.0 | ○ (W72, W80) | Internal clock only; nothing set until three taps agree within 25%; the nudge is 4% for 250 ms a detent |
| USB OUT 1-8: each track to its own USB output while a computer records the Multitrack device | #334 | ○ (W132), E (scenario_usbstems.sh) | Needs Enaga 0.5.0 and USB SPEED HIGH. Automatic: on while a computer records all 18 channels, nothing sent otherwise. A track's Out is after its inserts, fader, pan and mute, before the drum bus and the master; the returns stay on Main. Costs a few points of CPU while it runs (docs/BUDGET.md) |
| STEMS (FUNC menu): every track and the send returns to the card in one pass | v0.7.0 | ○ (W130), E (scenario_stems.sh) | One 16-channel 16-bit file for the tracks (Enaga's stream limit; tools/split_stems.py splits it) and a stereo 16-bit one for the returns; 1.7 MB/s to the card, frames the card misses are counted and said. Tracks on the drum bus are recorded before it |
| CATCH (FUNC menu): what was played with REC off over the last two passes, written as a take | v0.7.0 | ○ (W129), E (scenario_catch.sh) | Live only, emptied at PLAY and once caught; 256 notes kept a track, 96 written a press (the command ring); notes from before a pattern change are not caught |
| LOUD (MIXER CLIP, knob C): PSH, CLP, MNO and GLU on one tuned curve | v0.7.0 | ○ (W128), E (scenario_loud.sh) | Stores nothing: read back from the four bytes, `OWN` when one was turned by hand. Curve measured on A01 only (host render) |
| KEYS LAYOUT (FUNC menu): SCALE puts the key's degrees on the pads, triads on a chord track's lower pads | v0.7.0 | ○ (W127), E (scenario_keyslayout.sh) | PIANO by default; saved with the project (one byte on the end of PROJECT.BIN's MIDI section). The emulator has no pads, so the notes are host-tested |
| TEMPO GUARD (FUNC menu): VALUE's plain turn is ENERGY (review 2026-11-30, proposal 10) and its tap shows the tempo; both leave it | v0.7.0 | ○ (W99), E (scenario_tempoguard.sh) | Off by default; saved with the project (one byte on the end of PROJECT.BIN's MIDI section). Nudge, VariSpeed, swing and section BPMs still play |
| **Song tempo kept apart from the project's**: a section's BPM plays without becoming the saved tempo; ARR REC writes BPM only where the tempo changed (and the take's start tempo on its first entry); VariSpeed held back near 300 BPM says so and returns at a slower tempo | v0.6.0 | ○ (W80), E (scenario_sections.sh, scenario_arrrec.sh) | The clock no longer jumps back for a moment after a section BPM, a VALUE turn or a tap |
| MIDI OUT per track (OFF/1-16): steps, chords, ratchets, arp, note repeat, pads, KEYS, MIDI IN | v0.1.0 | ○ (8d) | **On Enaga 0.2.0 (v0.1.0-v0.3.1):** with USB connected to a computer not reading, DIN out stalls; unplug USB. Fixed in Enaga 0.3.0, which `main` needs |
| Every note gets its note-off; second STOP sends All Notes Off | v0.1.0 | ○ (8d) | Slide is not sent as legato |
| MIDI IN notes (ch 1-8 = tracks, others = selected), held to note-off | v0.1.0 | ○ (8d) | No pitch bend or aftertouch |
| MIDI IN CC 16-31 = track parameters, CC 120/123 release | v0.1.0 | ○ (8d) | |
| MIDI IN program change queues a pattern | v0.1.0 | ○ (8d) | |
| MIDI IN song position pointer: chain entry and pass, or the pattern from the top | v0.6.0 | ○ (W72) | MIDI clock only; Enaga takes an SPP only while stopped |
| PROG CHG OUT: each pattern change sends a program change on MIDI CH | v0.6.0 | ○ (W72) | Off by default; saved with the project |
| Sending MIDI clock | — | — | Enaga's CLOCK OUT does it, not STRATA |

## Storage, projects and kits

| Feature | Since | Unit | Known limits / notes |
| --- | --- | --- | --- |
| Save (FUNC+HOME, OK), only changed files, audio keeps playing | v0.1.0 | ○ (13) | |
| Autosave on every stop and on leaving the app; reopen last project or a newer autosave | v0.1.0 | ○ (13) | |
| Reload project, new project (empty since #140; LOAD DEMO for the factory content) | v0.1.0 | ○ (14, W12) | All three stop the transport |
| **LOADING / SAVING banner**: the screen's body is a lit band with `LOADING`, `SAVING` or `AUTOSAVING` and a progress bar while a project loads, saves (collect included) or autosaves; the job starts once the banner has been drawn | v0.9.1 | ○ (W149) | Keys are not locked under it. Without a frame in 150 ms the job starts anyway. Kit, sample, rename, delete, ADD STARTERS and ADD SAMPLES jobs show none |
| Project browser: open, save as with a name | v0.1.0 | ○ (14b) | |
| Project rename (push B) and delete (push C, OK twice), safe against a pulled card | #91 | ○ (14c, W17) | Rename is a copy then a delete (Enaga has no rename). The open project cannot be deleted |
| **Collect**: SAVE AS copies every file the kit plays (tracks and zones) into the project's `SAMPLES` folder and plays the copies, found in the open project's folder after a rename or a move; a SAVE of a collected project copies what was added; rename takes `SAMPLES` along, delete removes it | v0.7.0 | ○ (W102, W104) | Copied, never moved; autosave never copies; a kit-library slot keeps full paths; an older build plays the copies by full path until the folder is renamed. Push D on PROJECTS collects the open project without a new name; the browser's top level starts with PROJECT once there are copies. Copy speed on the unit unmeasured |
| **PREP**: trim and normalize a SAMPLE track's file or one zone on the unit (track menu PREP, or push C on ZONES): START/END onto zero crossings with ZOOM to x256, silence trimmed at either end (push A/B), NORM to -1 dBFS (push D), GAIN by hand | v0.7.0 | ○ (W107) | Non-destructive: START, END and GAIN live in the zone record; a plain track becomes one zone, which plays exactly as before. A streamed file is refused. WRITE is a later PR |
| **PREP SLICE**: slice points by hand on a SAMPLE track's file (PREP's second page): SLC MAN, up to 15 points moved onto zero crossings or hits, added at the playhead while it plays (chop) or halfway, removed with CLR twice; push D EVEN, AUTO, MAN | v0.7.0 | ○ (W108) | KIT.BIN section 20, written only for a MAN track; an older build reads AUTO. A file whose length changed drops the points (`SLICES RESET`). SLC on SRC reads MAN |
| **PREP WRITE**: a prepped file or zone written as a new WAV (PREP's third page, OK twice): START..END with GAIN, named `<NAME>-E<n>.WAV`, into the project's SAMPLES (local) or /RECORD before the first save; the track then plays it | v0.7.0 | ○ (W109) | From RAM, 48 kHz 16-bit, in 512 KiB parts through the loader's chunk buffer. The record changes only once the card holds the whole file; a failure removes the part. SLC MAN points shift with the window. The original is never written |
| **AUTO REC**: RESAMPLE from an input starts on the input's level (knob D: OFF, -60 to -6 dB), with 20 ms of pre-roll and no bar or transport needed; A gains FREE (ends on OK, 2 s under the threshold or 30 s, the silent tail cut). The input meters keep a 1 s peak and CLIP for 2 s; RESAMPLE marks the threshold and shows the noise floor | v0.7.0 | ○ (W113) | Inputs only (MASTER and TRK show `---`). BARS takes stay exactly their bars, pre-roll included. The emulator has no input: `scenario_autorec` covers arm and cancel, the host tests the trigger, pre-roll and ends |
| Kit library: 16 kits on the card, recall while playing, store | v0.1.0 | ○ (15, W54) | Recall is not undoable. Since #184 and #188 a recall brings every kit setting (SLC AUTO, LFO TRIG, MOD slots, choke group, arp) |
| Damaged files refused, never crash | v0.1.0 | ○ (M4) | Card pulled mid-save not tried on the unit |
| Factory (demo) project: 130 BPM C minor kit, A01-A05, chain, 3 scenes, 3 macros, 8 mute states; a first start and LOAD DEMO | v0.1.0 | ✔ A01 plays; ◐ the rest (3b) | Track 8 plays a placeholder until given a sample |
| **Showcase projects** (`tools/showcases/`): nine generators for DEEP (deep house), DUB (dub techno), DRIFT (ambient), ELECTRO, BREAKS, CHAOS, SMASH, NIGHT (breakbeat x synthwave) and STEEL; factory sounds only, chain on; `build.sh --starter` copies them to `content/starter/projects/` | #220, #225 | ○ | Generators link against the host build; not part of the device build. Emulator peaks 24.5-41.2% (cl6x, `runtest.sh`) |
| **The Ableton importer writes zones** (`tools/midi_import/als2strata.py`): a `hits` track's one-shots and a `blocks` track's loops as one WAV each in `/SAMPLES/<PROJECT>/<TRACK>/` and the track's zones (hits ONE at their own length, mono when the source is; blocks BAR of their bars, CHK 1, a silent STOP zone where the set falls silent); `--merged` keeps the one sliced WAV | this PR | ○ (W136) | A blocks track with a silence holds 15 blocks (the STOP zone takes the 16th). A retriggered block restarts with the sampler's 0.5 ms cut. Tests: test_als_import.py; a render matches the merged one (synthetic set: hits -65 dB, blocks under -82 dB apart, the cut aside) |
| **Starter content in the card builder** (web/, `content/starter/`): ten starter projects (0.5.0 and newer), a 105-file sample pack rendered by STRATA (`host/starter.cpp`) in `/SAMPLES/STRATA`, and `STRATA-QUICKSTART.txt`, behind one tick box (#230) | #223 | ○ W61 | `tests/test_starter.cpp` opens every project through Storage; web tests check the pack and the manifest. No emulator scenario: nothing in the app changed |
| **On Enaga's Apps page** (`enaga-app.json`, the `enaga-app` topic): each release carries `STRATA.ENA`, which the page runs (Try it) or installs from Chrome or Edge over USB; it lists the Latest full release | #333, v0.8.0 | ◐ Try it ran on the unit through Enaga's Connect page (2026-12-04) | Try it gives STRATA `/ENAGA/DATA/APP` as its folder, so an installed STRATA's projects do not show there. Install also writes the sample pack's two packs (from Enaga 0.6.0): ADD STARTERS (W133) and ADD SAMPLES (W139) bring the starter projects and the samples |
| Factory pattern A05 PAD: held VA POLY chords from the ENV page, in the pattern's locks | #100 | ○ (13k) | The kit's chord stays A01's SUS 0 stab |
| Factory sounds: SOUNDS (OK in EDIT or MACHINE) loads one of 146 ready-made sounds (KCK 15, SNR 13, HAT 11, PRC 15, MNO 18, PLY 17, WMN 14, WPL 16, FM4 16, GRN 11) into one track, AS WAS puts it back. The techno kicks, TCLAP, CLHAT, OPHAT, TSTAB, RUMBLE, CLAP4, DARK and ACID were voiced against techno sample libraries (techno benchmark) | #102, #118, #122, #126, #134, #184, #246, WIP | ○ (15e, W84) | Leaves FX, LFO, ARP, fader and HAT's choke group; not undoable except by AS WAS |
| **Signature sounds** in SOUNDS: MNO ACIDLD, LADDER, DRKRSE, DARKLD; PLY SUPRPL, BIGSTB, SOFTPD, DEEPKY; WPL GLASPL, AIRPAD; FM4 AIRKEY. After named artists' styles (acid techno, Bodzin, Moderat, Afterlife, Böhmer), each fitted to Afterlife-style reference one-shots and level-matched to its list | WIP | ○ (W134) | Presets only: no DSP or CPU change. The lists scroll to 18 entries |
| **SAT** (post-filter saturation, SRC knob D) on VA MONO, VA POLY, WAVE MONO, WAVE POLY and **ACC** (the acid accent sweep, AMP knob B) on VA MONO and WAVE MONO, in the two FLTR bytes D8 left empty | WIP | ○ (W135) | 0 in every older project. SAT is the insert chain's drive; ACC costs two compares at 0 |
| **KICK's PNCH page** (EDIT, seventh page): KNK knock (a second, fast pitch sweep up to 15 x f0), KND its time 1-16 ms, TCK a band-passed 3 kHz tick, DRP a fall of up to an octave on the amplitude's time constant; all 0 = the old kick bit for bit | WIP | ○ (W84) | Measured against techno sample libraries (the techno benchmark). Costs only while a kick with it up sounds (host: two multiplies a sample per voice, the tick for its first ~10 ms) |
| **KICK's TAPS page** (EDIT, ninth page, the SCAN slots): TAP ghost hits at the kick's note on a tempo division after each hit, TDV 1/32-1/4, TFB 20-75% each, TDC 10-120 ms; before the chain's drive | WIP | ○ (W87) | TAP 0 is the old kick. One short loop a block (11 cycles a frame with cl6x) while a run rings; no delay memory |
| **KICK's TAIL page** (EDIT, eighth page): CHK, a choke: the next hit fades the ringing one out over 60 ms to 1 ms; RMB RLN, a rumble (low noise and the note under a swell, before the chain's drive); HLD, an amp hold up to 400 ms; all 0 = the old kick | WIP | ○ (W84) | CHK costs nothing per sample; the rumble one short loop a block while its swell rings; no delay memory |
| **PSH, the master push** (MIXER EQ D): 0 to +12 dB of gain into the soft limiter, in equal dB steps; 0 is the master as it was | WIP | ○ (W84) | No extra pass: one more factor in the gain ramp the master already runs. One byte at the end of PROJECT.BIN's mixer section (1000 bytes) |
| **CLP and MNO** (MIXER CLIP): CLP a soft clipper after PSH, before the limiter, 0 to +12 dB of drive with the same back down (ADAA, so it does not alias); MNO mono below 40-200 Hz (a 24 dB high-pass on the side) | WIP | ○ (W85) | Off, both bypassed. Two master bytes at the very end of PROJECT.BIN (1012 bytes) |
| **CMP on the mix's RMS, CLP into full scale** (2026-12-09, from the engine review): CMP is a bus compressor on a 20 ms RMS (the knob lowers the threshold -12 to -22 dB and raises the ratio to 4:1 together over a 6 dB knee; 10 ms attack, 250 ms release, makeup for a mix at -15 dB RMS); CLP adds its drive into a full-scale ceiling instead of taking it back after the curve; LOUD's curve gets its own PSH column | v0.9.0 | ○ (W144) | The factory CMP 38 takes 0.9 dB on A01 (1.5 on the kicks); it used to move A01 by 0.07 dB. LOUD's LUFS within 0.2 LU from 16 up, 1.5-2.8 dB more crest. A file from before (no 0x80 flag in the mixer section's switch byte) has its master moved on load to keep its loudness |
| **DRV and SAT a biased soft clip** (2026-12-09, from the engine review): the insert chain's drive is scale (soft_clip(gain x + 0.2) - soft_clip(0.2)), then the DC blocker, in place of a different gain on each half | v0.9.0 | ○ (W144) | H2 grows with the level (-37 dB at -25 dB in at DRV 64, -20 dB at -6 dB in) where it was -22 dB at any level. Same cost. Levels within 0.5 dB at a synth's -25 dB into the chain; a hot signal driven hard 1-1.6 dB quieter. The drum bus keeps the old curve. On a VA or WAVE track with SAT 0 the blocker runs alone (the voice's own clips' DC) |
| **The drum bus** (MIXER DRUMS): KICK, SNARE, HAT and PERC tracks' dry sound summed, then a 27 Hz high-pass, BOM (a Q 8 resonance at the first kick's note), DRV (asymmetric soft clip, +12 dB, half back) and GLU (block compressor, up to 4:1 above -18 dB) | WIP | ○ (W86) | All three at 0: no bus, drums straight to the mix. Sends stay per track. Three master bytes at the end of PROJECT.BIN (1015 bytes) |
| **OTT on the drum bus** (MIXER DRUMS D): upward compression of the bus's low band (12 dB low-pass at 120 Hz), lifted towards -18 dB RMS by up to +12 dB (30 ms detector, 100 ms rise, 5 ms fall), never below -60 dB | WIP | ○ (W87) | 0 is off. One master byte at the end of PROJECT.BIN (1016 bytes). About 0.3 points with cl6x |
| **RDR and RLP, the reverb return's rumble stage** (MIXER RUMBLE): the return summed to mono, driven up to +24 dB into a soft clip, low-passed at 24 dB from 250 Hz down to 60 Hz, then RDK's duck | WIP | ○ (W85) | Off, the return as before with no extra pass. Two send bytes in PROJECT.BIN |
| **RDK, the reverb duck** (MIXER ROUTE D): the reverb's return (ROOM or HALL) under the kit's sidechain duck, 0-100% | WIP | ○ (W84) | One send byte in PROJECT.BIN; older projects open at 0. At 0 or with the duck idle, no extra pass |
| **Your own sounds**: in SOUNDS, FUNC+DOWN saves the track's sound by name (16 per machine, on the card in `SOUNDS/<MCH>.BIN`, shared by every project), OK loads it on any track with that machine, push B renames, push C deletes; FUNC+UP copies a track's sound and the PASTE row puts it on any track, switching the machine if needed, AS WAS takes it back | WIP | ○ (W68) | All of the sound: every page (FX, LFO, ARP too) and the LFO and ARP pages' pushed settings; not the fader, chorus, WID, duck or MIXER's choke; SMP and MID have none; the copy is lost at power-off |

---

## Gaps and next ideas

**Still owed before the status above can say ✔**

1. **The unit walkthrough.** Almost every row is ○. The top of UNIT_CHECKLIST.md orders it; the
   first numbers needed are the clean A01/A04 MAX, STRATA6 (six voices), U1-U9.
2. **Settle the provisional numbers from those readings:** `kPolyVoiceBudget = 12`, the CPU
   guard's thresholds, the duck's factory depth (now editable, so only the default is open).
3. **Emulator runs on Roland's PC:** E1-E11 (BUDGET.md), `scenario_controls.sh`,
   `scenario_midi.sh`, `scenario_ambient.sh`, and the cl6x figures for the post-v0.1 features.
4. **The fused VA loop is off** (cl6x renders it differently, BUDGET.md): ~1.7 points to win back
   once the cause is found.

**Known limits worth building next**

1. **More engines:** WAVE MONO and WAVE POLY (#122) and FM4 (#126) are in.
2. ~~An editable sidechain duck~~: done (depth per track, source, attack/hold/release in the
   kit). Left: making the depth lockable or scene/macro-able.
3. **MIDI:** pitch bend and aftertouch in, CC motion recording, slide as legato out. (The DIN
   fix came with the move to Enaga 0.3.0, #139.)
4. ~~A per-project sample memory above 32 MiB~~ **Done 2026-11-23: every project gets 64 MiB**, so
   fewer files need to stream. Streamed LEN is built; streamed STA, slices and reverse were looked at on 2026-11-23
   and are not feasible on Enaga 0.2.0's card path ("Why streamed samples play forward only",
   below).
5. ~~Resample one track~~ **Built 2026-11-23 as the bounce** (RESAMPLE, B = `TRK n`).
6. **VA POLY stereo spread and unison** (SPEC promise), and the 6-to-8 voice question once U1/U2
   are in.
7. **Undo for chain edits and kit recall.** (Copying a whole pattern to another slot came with
   the pattern menu, #140.)
8. ~~Delete and rename projects on the unit~~: built (push B / push C on PROJECTS), as a copy
   and a delete since Enaga has no rename.

**From the ideas list, not built**

- A chorus as a third send (`enaga::dsp::Chorus`, 1-3 points, ~100 KiB).
- More scenes or per-pattern scenes.
- Scene morphing of locks (parked: no single sensible blend).
- Skipping KICK's click path after its transient (a CPU win, needs a listening test).

**Budgets that limit new work:** heap 97.04 of 120 MiB at init with LOCK's 1.06 MiB (22.96 MiB spare,
against an 8 MiB headroom rule), and an estimated ~63% unit load with everything on at once (BUDGET.md
"Everything at once").

## Why streamed samples play forward only

Looked at on 2026-11-23, against Enaga v0.2.0's file layer (`firmware/kernel/files.c` and its
FatFs configuration). CPU is not the problem: a streamed voice costs the same whichever way it
reads. The card is.

- **An Enaga stream reads forward only**, from the offset it was opened at. Anything else is a
  close and a reopen, or a `files::File` seek.
- **Every reopen or seek walks the file's cluster chain from its start.** Enaga builds FatFs with
  `FF_USE_FASTSEEK 0`, so `f_lseek` to a byte follows the FAT from the first cluster: one
  512-byte FAT sector per 128 clusters. A 300 MB file in 32 KiB clusters is about 75 sector
  reads, in one FatFs call that the main loop cannot slice. STRATA already pays this once per
  restart (a trigger or a loop wrap), which UNIT_CHECKLIST 15d measures.
- **Reverse** reads the file backwards, so it needs that walk for every block, all the time: with
  half-second blocks, two walks a second per streamed track, eight with four tracks. The stream's
  ring also reads ahead past each block, so a 256 KiB ring spends about 2.7 times the bandwidth a
  forward stream does. It would also need the file's last two seconds resident as well as its
  first, and a file only streams when the sample memory cannot take it.
- **START and slices** are lockable per step, so any trigger may ask for any place in the file.
  The 2 s head is what hides a reopen today; a start elsewhere would need two seconds resident at
  every place a trigger can start (sixteen slices of a 48 kHz stereo file: 6 MiB, the memory the
  file was streamed for want of), and a chain walk on every trigger: eight a second for 16th-note
  slices.
- **LEN** is an end point and needs nothing of the card: built.

What would change the answer: Enaga building FatFs with fast seek (a cluster table per open
stream makes a seek constant-time), or a unit reading for 15d showing restarts every bar with
no `STREAM LATE` and a short walk. Then reverse, at least, is worth building: the voice and the
fifo already count frames, so it is a second card-side reader and a resident tail.

