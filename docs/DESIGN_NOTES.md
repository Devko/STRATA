# Design notes, feature by feature

What a feature's code does not say on its own: the protocol between the UI and the audio side,
which bytes on disk it owns, the traps the tests fell into, and what was left out on purpose.
Read the notes for a feature before changing it. They moved here from `docs/HANDOFF.md` on
2026-11-28; the cross-cutting knowledge (where things run, the test rigs, the standard, the
decisions not to re-open) stays there.

When a note goes stale, fix it or delete it. Do not append a history: that is the CHANGELOG's job.

## The UI class and the controls

**The UI class is split over files** (2026-11-25): `app/app.hpp` holds the helpers, `init`, the
private helpers and all the state, and includes sixteen `app/ui_*.hpp` fragments inside the class
body (input, gestures, lights, live, screen, edit, editview, listview, pickview, modslots, mixer,
mixview, browsers, perfmix, perform, project). What each screen draws, row by row, is docs/SCREENS.md. They are not
headers of their own. `tools/audit_commands.sh` reads all of them.

**Controls.** docs/CONTROLS.md is the reference the key handlers follow; change a gesture there
first, then in the code, `core/help.cpp`, the cheatsheet, the manual and the unit checklist.

## LFO

dsp/lfo.hpp has the detail. Other features cite "TRIG's reason" from here.

- **TRIG is not a parameter.** It is `KitTrack::lfo_trig` in KIT.BIN's optional section 9, set
  by `Cmd::set_lfo_trig` (push B on the LFO page). All 32 bytes a track has are spoken for. Since
  format decision C (2026-11-26) the masks over them are 64 bits (`Engine::locked_`, the step's
  lock and range masks, the scene morph's), so a 33rd parameter is a new page's optional sections
  in KIT.BIN and PERFORM.BIN, not a rewrite. Watch the lock entry's param field: ids 32-36 are
  already POLY's extra chord notes (#183), so a new page needs ids past them or a new lock kind.
- **Every note goes through `Engine::note_started`** (the trig light and TRIG's restart). A new
  way to start a note must call it, not `status_.bump_triggered`.
- **WAV and DST are numbers** (format decision C, 2026-11-26): WAV 0-5, DST 0 OFF or 1-16, with
  `kit_param_max` (core/project.hpp) the highest a knob, a lock or a random range may set. A new
  shape is a new enum value and a bigger maximum, nothing else. Every file that stores the bytes
  marks its layout (KIT.BIN 13, PERFORM.BIN 8, a pattern 6) and an unmarked one is converted once
  on read with `kit_lfo_from_band`. An older build reads the numbers as low bands (SIN onto OFF,
  mostly): the release notes must say so.
- **TUN on VA and WAVE is a float** (`Machine::set_pitch_mod`, added where the voice caches its
  oscillator increments); every other machine and every other destination still moves the byte.
  FM4 and GRAIN could take it the same way.
- **The cutoff floor** lives in `apply_performance` for the morph and the macros and in
  `run_lfos` for the LFO, both through `lfo_cutoff_param` / `lfo_cutoff_floor`. A step lock and
  the kit are the knob's and are not floored.

## RESAMPLE writes only inside /RECORD

RESAMPLE had never written a take on Enaga until 2026-11-25: Storage made `/RECORD` first, and
Enaga writes only strictly inside `/RECORD`, so every take failed `DENIED`. Fixed, and
`tests/fakehost.cpp` now refuses writes outside the data folder, `/SAMPLES` and `/RECORD` as the
firmware does (`write_check`; `seed_folder` lays out a PC-made card). No take has been heard on the
unit yet: UNIT_CHECKLIST's resample items are the first real test.

## REL ALL, LEN ALL and FEEL

REL ALL and LEN ALL on FUNC + turn A / B in PERFORM
(`core/moveall.hpp`; live, rest 0 with a detent, in a LOCK, `RL`/`LN` in the live strip) and FEEL
on the PATTERN page (`core/timing.hpp` feel_offset, pattern file section 5, D turns it).
`scenario_moveall` turns REL/LEN ALL in the emulator (`move_all_notice` logs each click);
`scenario_feel` walks FEEL. UNIT_CHECKLIST W29 walks both.

## VariSpeed

**VariSpeed** (CyDrums P7, `core/varispeed.hpp`, docs/CONTROLS.md "VariSpeed") is the whole
unit, not samples only: a turntable moves everything, and a sample-only speed would leave the
drums and synths at the old pitch against a moved tempo. It was FUNC + turn VALUE first (VALUE is
the tempo); since 2026-11-30 it is PERFORM's FUNC + turn C, where ENERGY was, and ENERGY has FUNC +
VALUE on every screen (the 2026-11-29 review, proposal 2: the signature move needed three
conditions, VariSpeed is a rare move). The FUNC + tap VALUE snap-back went with the seat: it puts
ENERGY to rest, and VariSpeed comes back by its detent. VALUE keeps FUNC's layer for a turn until
the knob rests 250 ms (`knob_layer_moves(kValueKnob)`), as PERFORM's A-D do, so ENERGY's last
clicks never land on the tempo. The
app sets Enaga's clock to the project's tempo times the ratio (`set_clock_tempo`, the one path
every tempo change takes) and posts `Cmd::set_varispeed`; the engine adds the semitones to the
LFO's pitch in `run_lfos` and hands the sum to `Machine::set_pitch_mod`, whose default now keeps
a ratio the non-synth machines multiply in (`pitch_mod_ratio_`, exactly 1 at rest, so the golden
renders are unchanged). The delay's beat is divided by the ratio in `apply_mixer_bytes`. MID is
left alone (no pitch bend range to rely on). Not in a LOCK, not saved: the tempo is not either,
and the project keeps its own tempo so a save is never the moved one. Internal clock only;
`vari_follow_source` drops it on a CLOCK SRC change. UNIT_CHECKLIST W70, `scenario_varispeed`.

## TRANSPOSE

**TRANSPOSE** (backlog After 1.0 > Performance, `core/transpose.hpp`, docs/CONTROLS.md
"TRANSPOSE") is FUNC + the screen keys on every screen: the help keeps LEFT/RIGHT for its pages,
and a gesture that sometimes paged the help would not be playable. The engine shifts AFTER the
fold, at each place a note becomes a machine's trig on a track `transpose_moves` (=
`machine_folds_note`) allows: `fire` (the plain note and every chord note), `arp_play` (every arp
hit, a KEYS arp's included, so `fire` hands the arp the folded notes unmoved), `Cmd::trigger_note`
and `roll_fire`, all through `transpose_apply`. `key_shift_[track][note]` keeps how far a held
key moved so `Cmd::release_note` lets go of the pitch that sounded. Scale steps by default
(Roland, 2026-11-28), `scale_step` on the folded note, with an out-of-key note (a KEYS pad)
keeping its distance to its fold; the FUNC menu's TRANSPOSE row (not saved) makes it semitones,
where fold(x, root) + n == fold(x + n, root + n) away from the MIDI range's edges
(tests/test_transpose.cpp checks every note, root, scale and shift), so "the key moves with it"
needs no second fold. The amount is in a LOCK (`LiveState` grew a byte), the row is not. A section field (NRG's sibling) is the
natural next step and not built. UNIT_CHECKLIST W75, `scenario_transpose`.

## LIVE RND

**LIVE RND** (CyDrums P1's live half, `core/liverand.hpp`, docs/CONTROLS.md "LIVE RND"): FUNC +
turn D in PERFORM sets a unit (OFF, 1-16) for the armed tracks, FUNC + lower pad arms or disarms
that one. The set at start is every track but KICK's (D3): the UI computes it each time LIVE RND
comes on from OFF until the set is chosen by hand (`rnd_armed_chosen_`, which a LOCK jump sets too),
so the engine's `rnd_armed` default of 0xFF never reaches the sound. It lives in `PerformState` (`rnd_unit`, `rnd_armed`) and the
scheduler asks `live_play_mode` for each track's mode every tick, so it reuses the track PLAY mode's RND
draw and never writes the pattern; the recorder asks the same function. In a LOCK (`LiveState`
grew two bytes), not saved. Default armed set is all eight: Roland may prefer the kick out by
default. `scenario_liverand` walks it; UNIT_CHECKLIST W36.

## MOD slots

core/modslot.hpp has the rules.

- **Not parameters**, for TRIG's reason: three bytes a slot in `KitTrack::mod`, KIT.BIN's
  optional section 10, set whole by `Cmd::set_mod_slot` (sanitized as a file's slot is). No lock,
  scene, morph or macro moves them.
- **Applied in `run_mod_slots`, after the LFO**, onto `modulated_`; a slot keeps `modulating_`
  on, so `lfo_on()` now reads `lfo_running_` (the LFO's own DEP and DST), not `modulating_`. A
  slot on LFO runs the LFO though its DEP is 0. ENV is a second `TrackLfo` per track
  (`mod_env_`) on the LFO's shape and rate. VEL comes through `note_started(track, velocity)`,
  PRS through `Cmd::set_pressure` (posted only for a track with a slot on PRS), RND from its own
  seeded `Random` per track.
- **Destinations** are the sound parameters, ASR and OSC (`mod_dest_allowed`): not the LFO's
  (its own source) and not the arp's (read when a note is scheduled, from `effective_`).
- **The learn** is `app/ui_modslots.hpp`, MACRO LEARN's gesture for one knob: push C / D on the
  LFO page. The last knob turned that moved is the slot's; every touched knob goes back.
- `scenario_modslots` learns a slot by the gesture. A
  `--key` landing while a `--turn` is still clicking was not seen by the app in one run; leave a
  turn of 20 detents about 300 M cycles before the next key.

## CLICK and COUNT-IN

**CLICK and COUNT-IN** (CyDrums S6, docs/CONTROLS.md "CLICK and COUNT-IN"): dsp/click.hpp is a
recursive-sine click (loop in dsp/clickloops.ti.c) mixed after RESAMPLE's tap, beside the
audition. `Engine::metronome_tick` fires it from the clock's own ticks. A count-in is
`Cmd::count_in`, posted BEFORE `enaga::clock::start()` (and taken back if the start is refused):
the clock starts at once and `count_in_end_` ticks are subtracted from every tick the sequencer,
the rolls, the stutter and the arps see, from `Status::tick` and from the recorder's stamps
(`Status::count_in_ticks`). A STOP (seen as running going false) or a restart ends it. Host tests
in tests/test_click.cpp and test_ui; `scenario_click`; UNIT_CHECKLIST W47.

## Ratchets over LEN

**Ratchets over LEN** (Roland's RATE + span flag, 2026-11-26; core/pattern.hpp kRatchetSpan): bit 7
of `Step::ratchet` makes the low nibble a rate (kRatchetRateTicks) and the ramp bits 4-6 run
across the roll. The scheduler emits the first hit with `StepEvent::span_ticks/span_hits`;
`Engine::span_start` (from `fire`) keeps the run and `span_tick` hits it on the clock's ticks,
each hit through `fire` with ratchet_index 1. Every place that drops deferred ratchet hits also
calls `span_clear`. The step editor's RTCH walks 1-8 and then the eight rates. Recording a note
repeat as a roll (P3) is meant to write exactly this byte. tests/test_ratchetspan.cpp,
`scenario_ratchetspan`, UNIT_CHECKLIST W49.

## Choke groups

**Choke groups** (CyDrums S4, docs/CONTROLS.md "Choke groups"): `KitTrack::choke`, KIT.BIN's
optional section 11. `Engine::note_started` now takes the note's frame and calls `choke_group`,
which marks the other tracks of the group; after each such track renders, `run_choke` fades its
whole output from that frame over 64 frames (`strata_choke_fade` in dsp/chainloops.ti.c, the fade
carrying into the next block) and then `kill_all`. It is a fade on the TRACK, not a voice, so
every machine chokes alike, and a block renders whole: a note on the cut track at or after the
choke's frame in the same block cancels the choke, and two tracks of a group on one frame both
sound. The HAT machine's own track 3 to 4 pair (`rewire_machines`) is untouched (the factory kit no
longer has it: "Both hats on one track"). Host tests in
tests/test_choke.cpp; UNIT_CHECKLIST W46.

## Both hats on one track (the factory kit)

The review of 2026-11-29 (proposal 4): five of eight factory tracks were drums. The factory kit
plays both hats on track 3: an open hat is a step with SOUNDS' OPEN locked over the kit's CLOSED
(`open_hat` in core/factory.cpp: DEC 60, NOI 70, LVL 73, SNB 16). No new mechanism: HAT's
`amp_shape_` is one shape for both voices, set in `prepare`, and a lock lasts until the track's
next step that fires, so the next closed hit re-prepares at DEC 22 and the ringing open voice
falls at the closed hat's 16 ms time constant (the 909's shared VCA envelope). The two-track
wiring cut at CHO's speed (64: about 15 ms), so the cut is the same to the ear;
`boot_the_closed_hat_cuts_the_open_one_on_its_own_track` measures it. A self-choke in the machine
was not added: an old project's own hat track would then cut its overlapping hits, and older
files must sound as before. `rewire_machines` still joins tracks 3 and 4 when both are HAT, for
projects that have two hat tracks.

The freed track became the **acid line**, a second VA MONO with SOUNDS' ACID: PEAK's line had to
be played by the bass track, so PEAK had no bass under it, and the acid line is one of the three
sounds the review names as STRATA's. The rim moved to track 4 so the drums are 1-4 and the music
5-8. A01 plays a murmur of it (CUT locked to 28) so the fresh beat uses all eight tracks; A04
plays the full line with an offbeat bass under it. The macros and scenes that named the open hat
now name the acid track. Cost: one VA MONO voice where A04 had none extra, about 2 points cl6x
by docs/BUDGET.md's per-voice figure; the scenarios measure it.

GEN HATS still writes closed hats only; opening some of its off-beats with a DEC lock is the
proposal's other half, not built.

## Sample audition

**Sample audition** (backlog Phase 5, "sample audition in the browser"): push A in SAMPLES
streams the file under the cursor to the output (dsp/audition.hpp; app/storage.hpp "sample
audition" has the protocol). It is a fifth Enaga stream with its own 256 KiB ring, beside the job
machine, so it never waits for a load and takes none of the four track rings. Played at the file's
own rate with Catmull-Rom, after every effect and the RESAMPLE tap, at a fixed -6 dB. A late card
holds its place rather than skipping. `scenario_audition` is the one scenario that checks the
captured output (the emulator keeps only the run's last 0.68 s, hence its short run). UNIT_CHECKLIST
W36 walks it; the level against a real mix is the open question.

## Arp depth and ARPS

core/arp.hpp has the design.

- **VAR, RHYTHM, ACCENT and RATCHET are not parameters**, for TRIG's reason: four table indices a
  track in `KitTrack::arp`, KIT.BIN's optional section 12 (11 is the choke groups', PR #181), set
  by `Cmd::set_arp_ext` (push A-D on the ARP page) or whole by `Cmd::arp_preset` (ARPS, OK on the
  ARP page; core/arppresets.hpp). The tables' indices are on disk: new entries go on the end.
- **A rest does not advance the note** (`ArpRun::slot` counts the grid, `hit` the notes).
- **Ratchet repeats are frame countdowns** (`Engine::arp_ratchets`, after the deferred step hits
  and before the block's ticks, running or stopped), clamped so no two hits of a track land in
  one block: the one-pending-trig contract `dispatch` relies on.
- A kit-library recall brings the arp settings, and since #188 LFO TRIG, the MOD slots, SLC
  AUTO and the choke group too: every optional KIT.BIN section. A new kit section must be added
  to the recall as well (`Cmd::kit_recall`).

## LOCK and FX GLIDE

The audio side keeps the 128 locks and the swap-back and does
the copies (`Engine::capture_live` / `apply_live`); the UI only times the hold (500 ms), posts
`lock_store` / `lock_tap`, and acts on `Status::lock_event` (notice, a pending MUTATE dropped,
morph and macro shadows re-read, the mixer ridden to rest). The concept's "no lock stored: jump
to the pattern as last saved" is NOT built: it needs a copy of every pattern as loaded; a tap
with no lock says `NO LOCK: HOLD STORES`. Undo is untouched by a jump. The emulator cannot press
pads, so LOCK is host-tested only (tests/test_lockstore.cpp, tests/test_ui.cpp); UNIT_CHECKLIST
20c walks it. FX GLIDE lives in the UI (`perf_ride_to`, `core/perffx.hpp` `perf_ride_at`); the
UI tests run with it OFF (`fresh()`), and its own tests turn it on. FUNC + MUTATE and FUNC + VALUE
only showed a hint then (FUNC + push D too, the kill for all bands since D2) (`notice_logged` in app/app.hpp), so LOCK can take FUNC +
MUTATE outright. The master DJ byte stayed on MIXER's MST page on purpose: an old project saved
with it set must be able to put it back.

## Step stutter and the repeat rate

docs/CONTROLS.md "REPEAT" has the gestures. One rate (`RepeatLength`, UI-owned, posted by `Cmd::set_repeat`) serves beat
repeat, the rolls and the stutter; LEFT/RIGHT walk it by ticks (`repeat_length_step`), VALUE in
the enum's order. The stutter is `Cmd::step_stutter`: the engine silences the masked tracks'
scheduled events and fires `stutter_event` on the roll's grid, while `Scheduler::tick` keeps
running, so the release lands in time. It is all tracks by default, FUNC + STEP the selected one
(the backlog proposed the opposite; Roland may want it flipped). The first STEP turns the audio
beat repeat off for the rest of that REPEAT hold. Not built: a two-STEP loop (two steps held
alternate). A NOTE RPT roll IS recorded now (P3): `record_note(..., roll)` puts a span ratchet byte in `Cmd::record_hit`'s `e` and the pad's release gives LEN through the RecHold path, on any machine. Host-tested only: the emulator cannot press pads.

## Random lock ranges and parameter slide

docs/CONTROLS.md "Random ranges and slides" has the gestures. Both live in the lock's param byte (bit 6 range, bit 7
slide; `core/pattern.hpp`), and every lock function matches by `lock_key`, so a slide never makes a
second lock. A range is its own entry (one of the step's 8 slots), drawn by `lock_spread` from the
seed, track, step, pass and parameter. The scheduler looks ahead for a slid step only
(`StepEvent::glide_*`, in play order); `Engine::start_slides` / `run_slides` glide at control rate
before the LFOs. Hold STEP + FUNC + push no longer clears a lock: it toggles the slide.
`scenario_locks` walks both gestures; UNIT_CHECKLIST W37.

## WAVE scan (the SCAN page)

CyDrums' S1. The page is MOD SPD END CRV at parameter ids **40-43**, not 32-35: ids 32-36 are
taken as lock ids by a step's extra chord notes (core/stepnotes.hpp), and a lock id is a
parameter index, so 32-39 is a hole that no parameter, scene bit, macro target or file byte uses
(`track_param_real`, `kit_param_real`; kTrackParams and kKitParams were 44 then, 48 with MIX).
The EDIT pages follow: `Page::scn` is 10, pages 8 and 9 are skipped like any dead page. The KIT
section (16) and the PERFORM section (9) hold only the four real bytes; an older file loads MOD
OFF. MOD is a number 0-9 (format decision C), clamped on the way in.

The scan is per voice, restarted in `gate_on` unless the note slid, and runs at control rate: the
shape (mode, then CRV as u^c) is worked out every fourth control step and ramped between, which
took its cost from 12-24% of a WAVE voice to 2-6% on the host (the power and the cosine were the
cost, not the reader). SPD is the LFO's RAT; a synced SPD needs the tempo, which reaches the
machine through `Machine::set_tick_frames` (Engine::run_lfos sends it when it or the machine
changes). RAND and DRFT draw from their own LCG, so the noise stream and the golden renders are
unchanged. The SCN bytes are not LFO or mod-slot destinations (those stop at OSC).

## Track Launch

`core/launch.hpp` has the design and Roland's decisions (2026-11-27). The scheduler plays each
lane from its own pattern and its own tick (`Scheduler::configure` and `tick` take lane arrays;
the single-pattern calls wrap them). FEEL comes from the playing pattern, the probability seed
from the lane's. The engine keeps a `LaneQueue` (the pattern queue's timing) and an origin per
lane; `lane_follows_` marks the lanes that count from the pattern's origin. Launches due on a
tick land after a pattern change on the same tick. `Engine::launch_refuses` is the read-only
guard, listing every track-edit command. CAPTURE copies every lane's part and compacts the lock
pool into one free slot, then switches to it keeping each lane's origin, so nothing restarts.
LAUNCH is PROJECT's last page so the page walks in older tests and scenarios stay valid.
`tests/scenario_launch.sh` drives it in the emulator; CAPTURE and held pads are host-tested only.
A LOCK holds the playing pattern and the lane sources apart (`LiveState::lanes`, review H1,
Roland 2026-11-28): a jump or swap-back lands each changed lane as a NOW launch
(`land_launch`), so it keeps counting from where it counted. Storing the composed mix wrote
borrowed parts over the pattern's own tracks and made the swap-back lossy.

## Tap tempo, the nudge, PROG CHG OUT and song position in

The arithmetic is `core/taptempo.hpp` (taps, nudge) and `core/queue.hpp`'s `chain_locate`.
**Tap tempo** hangs off `value_reset`: a VALUE tap that resets nothing, where `value_on_tempo()`
says VALUE turns the tempo, is a tap, stamped at the press (`value_down_ms_`). It sets the tempo
the way a VALUE turn does (`set_tempo`, `post_tempo`, `adopted_tempo_centi_`). **The nudge** is
main context only: FUNC + push VALUE + turn sets the clock to `nudged_bpm` and `update()` puts
`tempo_tenths_` back once `nudge_due`; nothing is posted, so the project's tempo and the
tempo-synced delay never see it. FUNC + turn VALUE without the push is ENERGY. With VariSpeed (PERFORM's FUNC + C) up, the nudge and the end of it go through VariSpeed's ratio (the release through `set_clock_tempo`), and tap tempo sets the clock through `set_clock_tempo` as a turn does.

**PROG CHG OUT** is sent from `Engine::switch_pattern`, so every path that changes the live
pattern sends it, a program change IN included (same channel, same number: a MIDI loop back into
STRATA lands on the pattern already playing, which `switch_pattern` ignores). The user's MIDI CH
is read in the main context and posted as `Cmd::set_midi_channel` when it changes; a refused send
is kept in `program_pending_` and retried each block. The byte sits on the end of PROJECT.BIN's
MIDI section (section 6, 9 bytes), so a v0.5.0 build reads the eight channels and skips it.

**Song position in.** Enaga does the MIDI parsing (`firmware/kernel/clock.c`): under CLOCK SRC
MIDI an SPP while stopped sets the clock to `16ths x 24` and raises `ENAGA_TRANSPORT_LOCATE`; the
CONTINUE that follows resumes there. `on_transport` posts `Cmd::locate` only when the source is
MIDI, because under the internal clock LOCATE is STRATA's own restart (`locate(0)`), which
`Cmd::restart` handles. `Engine::locate` walks the chain from tick 0 (`chain_locate`: entry, pass,
and the start of the run of entries on the same pattern, since `chain_advance` keeps the origin
across a repeated pattern), sets `origin_` and every lane origin to it and `tick_` to the
position, so `resolve_tick` sees no jump. A pending queue lands at once (no chain) or is dropped
(chain). The emulator cannot send MIDI in, so only the host suite and the unit (W72) cover it.

## Your own sounds and copy / paste in SOUNDS

`core/usersounds.hpp` has the design and the file's bytes; `app/storage.hpp` ("your own sounds")
the protocol. The decisions behind it:

- **One file per machine, not per sound**: `SOUNDS/<MCH>.BIN`, sixteen slots, read when SOUNDS
  opens on that machine and written whole after each save, rename or delete (a few hundred bytes,
  one pass, through files::save's .TMP). One read per list, and no scan of sixteen files.
- **Beside the projects, never in them**, like the kit library: every project file is unchanged,
  so every older project opens as it did, and a sound saved once is in every project.
- **Versioned like every STRATA file**: the container's version, and in the record its own length
  and parameter count, so a later build can save more per sound (the WAVE scan page's bytes) and
  this one still reads it, and a record with fewer bytes takes the machine's defaults for the rest.
  A file this build cannot read is never written over (`failed`), so nothing a newer build or a
  damaged card holds is lost by saving.
- **A saved sound is all of the sound** (Roland, 2026-11-28: "save should have all parameter of
  a sound"): loading writes every real parameter (`user_sound_owns` = `kit_param_real`), FX, LFO
  and ARP included, and the kit settings of the LFO and ARP pages (`UserSoundExtras`: TRIG, the
  mod slots, VAR, RHYTHM, ACCENT, RATCHET), which travel in the file's optional section 2 (a file
  without it loads them as a fresh track's) and reach the engine by the commands their pages post.
  A factory sound still writes only `sound_preset_writes`. The mixer's settings (fader, chorus,
  WID, duck, choke group) stay the track's: they are how it sits beside the others.
- **AS WAS after a saved sound or paste puts back everything** (`Engine::sound_back_all_`, set
  when `Cmd::sound_bytes` lands): every parameter and the kit settings as they were when the list
  opened. After factory sounds only, it puts back just their bytes, so a pan move made while
  trying them stays.
- **Loading goes as bytes, not a preset index**: `Cmd::sound_bytes` carries eight a command (b-e
  and `u`), six commands a sound, then the seven kit-setting commands, posted together so they
  land in one block. No shared buffer
  between the contexts is needed.
- **Copy is a clipboard row, not a target picker**: FUNC+UP takes the track's sound into the UI's
  clipboard and OK on the PASTE row loads it, so "paste" is the list's own OK. Pasting onto
  another machine posts `Cmd::set_machine` first; `Cmd::sound_preset`'s AS WAS remembers the
  machine too and switches it back (`Engine::switch_machine`).
- `tests/scenario_usersounds.sh` walks save, load, copy, paste and AS WAS; UNIT_CHECKLIST W68.

## Line input as a mixer strip

The jam review's idea 4. `ProjectSettings::input` holds the strip (`InputField` order, PROJECT.BIN's
optional section 9, which grows on the end: a short section reads what it has). It is a project
setting, not a kit one, for MIDI OUT's reason: it is cabling. `Engine::run_input` runs after the
tracks, through `Mixer::add_input`, a ninth `InsertChain` prepared in TON mode (no drive), so the
strip has a fader (square law, 100 = 0 dB), PAN, the three sends, the kit's duck and TON. The MUTE
BUS scales its fader as it does the tracks'; the send raise and the bounce tap do not reach it.
Turning it on resets the chain so its gain ramps from 0; off, it runs one more block prepared at
level 0. The codec route is set by the UI (`service_input_route`, main context only), whenever the
strip is on and its jack or gain differs from what was last applied; RESAMPLE's own input sources
invalidate that and win while RESAMPLE is up. The IN pages sit before MST so the scenarios that go
round to MST and EQ still count the same; CHO moved two pages further (scenario_chorus, m7).
UNIT_CHECKLIST W69.

## Song sections

Roland approved the arrangement concept on 2026-11-28 (no section names, no kit per section, MOVE's D free; ARR REC and launch capture follow in their own PRs).
Each chain entry has a `SectionExtra` (core/project.hpp), saved in PROJECT.BIN section 10: a
layout byte, then 8 bytes for each of the 64 entries. A CAP entry writes `--` into section 5, so
a build without section 10 leaves the mutes alone rather than recalling a stale state. The reader
reads anything it does not understand as `--`. `chain_insert`, `chain_remove` and
`chain_normalize` move the extras with their entries.

`Engine::chain_entry_started` applies the fields on the audio side as an entry starts: the mute
recall or CAP mask, the scene on side B, the morph (SNAP and SNAP A at once; RIDE and BACK through
`morph_ride_*`, a rate worked out once and stepped in `resolve_tick`, since the C674x has no
integer divide), the energy. A BPM goes to the main context through `Status::tempo_due`,
because only it may call `clock::set_tempo`; under an outside clock the UI skips it and says so
once a run. Every edit is a `ChainEdit` the audio side applies as a delta to the authoritative
record. Quick fill (hold OK) writes SNAP or SNAP A, the morph's nearer side, so a filled section
brings the morph back after one that moved it.
`tests/scenario_sections.sh` drives the view and a section in the emulator.

**Kit per section (2026-11-30).** Roland chose eight song kits stored in the project folder
(KIT_1..8.BIN, KIT.BIN's format) over pointing at the shared 16-kit library, so a project carries
its kits when copied. The KIT byte (0 `--`, 1-8) is a tail of 64 bytes on section 10, so an older
build reading 513 bytes is unaffected. A file read cannot happen on the audio side, so the main
context (`Storage::service_section_kits`) reads the kit of `chain_next_entry` into
`Engine::section_kit_inbox()` and posts `Cmd::section_kit` (entry, slot, hand, late). The engine
holds it and applies it in `chain_entry_started` before SCN and the morph (`take_kit`, the
kit_recall body), so the section's scene morphs from the new kit. An entry that starts without its
kit bumps `Status::section_kit_missed`; main then reads it late and it lands at once (`KIT LATE`).
A held kit is dropped on a chain edit, the chain turned off and a project load. Samples the kit
names that differ from the loaded ones are staged (review 2026-11-30, proposal 9): once the kit is
read ahead, `Storage::start_stage` loads each plain file into the track's staging slot
(core/samplepool.hpp, `staging_slot`, slots 16-23 in the same 64 MiB budget) and posts
`Cmd::stage_sample`; the engine keeps it with the held kit and applies it in
`section_kit_let_go` after `take_kit`, reporting the tracks in `Status::section_kit_staged`. The
main context then swaps the pool records and releases the replaced range, which nothing reads
since the audio side changed pointers before it answered. A staged slice-point inbox keeps the
playing file's points and picture untouched until then. Not staged, and loaded after the boundary
as before: a zone track, a file that would stream, one that does not fit beside the playing one,
and anything when the kit is dropped (its ranges go back at once). A sample job on a staged track
(clear_sample) lets the staged file go on both sides.
`tests/scenario_sectionkit.sh` stores K2, sets entry 2 to it and checks it lands on time.
What SAVE stores (review 2026-11-30, B7; the design doc's "Saving"): a landed kit is RAM's kit and
marks KIT.BIN dirty, so a save writes the kit that played last as KIT.BIN and never touches
KIT_n.BIN. An edit made while a section's kit plays is in RAM's kit only; the next entry naming
that kit reads KIT_n.BIN again and the edit is gone from what plays (a save before then keeps it
in KIT.BIN). SAVE says it when the live song kit was edited since it landed
(`SAVING  K2 UNCHANGED`, `Storage::live_kit_edited`). Roland chose 2026-11-30 to keep song kits
as stored: SAVE never writes KIT_n.BIN; KIT's third page stores one on purpose.

**Song switching (2026-11-30).** NEXT is push A on PROJECTS, the knob that turns the cursor (push D there collects the open project's samples). RAM holds one project, so nothing is double-buffered: NEXT
(`Storage::queue_next`) only remembers a name, and the transport's stop opens it through the
ordinary `request_open` (`begin_next`), with all a load's rules. The UI watches the clock's
running state each frame (`service_next_song`) rather than `on_transport`, because SONG END stops
the clock from this side and the stop must open NEXT whoever made it. `Storage::next_state` says
loading until the load and every sample it queued are in, then ready or failed once; ready under
the internal clock locates to 0 and starts. The sends are not reset by `Cmd::project_loaded`, so
the old song's delay and reverb ring over the load. A set list file is left for later.

## ARR REC

The second step of the arrangement concept (Roland, 2026-11-28). `core/arrrec.hpp` is plain
arithmetic on a `Project`: `arr_pass_begin` / `arr_pass_end` with ticks the caller passes, so the
host tests run synthetic jams. The engine owns the take and its `ArrBackup` (one level, 776 bytes)
on the audio side, where the chain is written; the main context sees `Status::arr_*`.

A pass begins wherever `resolve_tick` sees one begin: a boundary crossed, `switch_pattern` (a
flag, so a LOCK jump or a NOW change counts), or `origin_` moved (a queued change restarts the
pattern without crossing, even to the pattern already playing). A transport that jumped back
ends the pass at the tick before the jump. The pass's state is taken at its start and again on
each of its first `kQueueGraceTicks`, so a late press belongs to the pass it was meant for, the
same forgiveness as the queue. One rule decides every cut pass: written when at least half of it
was recorded, compared as `played * 2 >= loop` (no integer divide on the C674x).

Comparing a pass with the chain's last entry uses the morph's side (past half way is B), as
quick fill does, so a small wiggle of the morph does not split a section. BPM is `--` under an
outside clock, whose drift would otherwise split a section every pass. A take that wrote
nothing restores the backup at once. ARR UNDO swaps rather than restores, so it is its own
redo. The backup is dropped by the next take and by a project load, and kept across a save
(an autosave would otherwise take the undo away at a random moment; the concept said "until a
save"). Starting the chain ends a take, and so does STOP (`was_running_` falling). The passes
come with no command, so the UI marks PROJECT.BIN dirty from `Status::arr_passes`.

Found on the way: a jump back of the transport left `boundary_known_` set when the origin was
already 0 (a plain STOP and PLAY), so the first pass ran to the old run's boundary. Fixed in
`resolve_tick`; `engine_a_pass_after_stop_and_play_ends_on_its_own_boundary`.
`tests/scenario_arrrec.sh` records a jam in the emulator.

**Track Launch** (the concept's choice 4, third step). `ArrState::lanes` holds each borrowed
lane's source, refreshed in the grace ticks like the rest, so a launch landing on the boundary
(it lands after `arr_tick`) belongs to the pass it starts. A pass is written as a pattern: the
one its mix (pattern and lane sources) went into last time when it is the same as the last pass
written, the live one when nothing is borrowed, otherwise a capture. The capture runs when the
pass ends, so `launch_compose_lanes` composes from the pass's recorded sources rather than the
project's, which a pattern change on that tick has already reset, and
`launch_capture_slot_avoiding` skips both what the pass played and what plays now. Only the
last pass written is remembered: the same mix after something else is captured again, since a
part may have been edited in between. A full chain is checked before the capture, so the take's
end fills no slot. No command writes the slot, so `Status::arr_captures` and
`arr_capture_banks` tell the UI which banks to save. ARR UNDO swaps the chain only: captured
slots stay. `tests/scenario_arrlaunch.sh` drives it in the emulator.

## Zones

Multi-sample SAMPLE tracks (Roland, 2026-11-29; design doc "STRATA multi-sample zones: design",
built in four PRs: format and core, load and play, screens, importer). A track holds up to 16
files, its zones, and a trig's note picks one: C4 zone 1, C#4 zone 2, the SLC note map.

**Format (PR 1).** `KitTrack::zones` and `zone_count` (core/project.hpp, `KitZone`), saved in
KIT.BIN's optional section 19 (`kSectionKitZones`): a track-count byte (8), a record-size byte
(126), then per track a zone count and its records: the 112-byte path, START and END as u32
frames of the file as loaded at 48 kHz (END 0 to the end), then LVL and TUN (signed dB and
semitones), MODE (ONE, LOOP, BAR 1/2/4/8 in one byte), CHK 0-4, GAIN (half dB, what a NORM
found) and FLAGS (bit 0: collected into the project). START/END as frames and GAIN/FLAGS are
Roland's amendment for the samples step, so that step needs no second format change.

- **Zone 1 is the track's `sample`.** core/zones.hpp's edits keep the two equal, `kit_write` puts
  zone 1's path in the track section and `kit_read` copies it back, so a build without zones
  (and today's loader, until PR 2) plays zone 1. One file picked for a zone track (SAMPLES' OK,
  a resample into it) clears its zones.
- **Only a kit with zones writes the section**, so a kit without them is the same 1,614 bytes
  as before, byte for byte, and every older file and starter project is unchanged.
- **Room to grow without a version change:** the record-size byte lets a later field go on the
  end of the record (a reader skips what it does not know), and a count past 16 loads the first
  16 rather than refusing the kit. A count that runs past the section, a short record or a
  track count other than 8 is damage and refuses the kit, like every other short section.
- **Kit recall** copies the zones with the paths (Storage, not `Cmd::kit_recall`: the files are
  the main context's) and reloads a track only when its files changed (`zones_same_files`):
  settings alone reload nothing.
- **Memory:** a `KitZone` is 128 bytes in RAM, a `KitTrack` 2,236 and a `Kit` 17,892. The
  engine's project and recall inbox and Storage's scratch kit put about 49 KB more in the bss;
  `tests/test_memory.cpp`'s image allowance (4 MiB) has room, the measured figure in HANDOFF
  moves at the next device build.

**Loading (PR 2).** app/storage.hpp, "zones", has the steps. The files' sizes are known only as
each header is read, so the loader reserves the pool's largest free range for the track, puts
each file after the last (the ordinary read, chunk and resample paths, at an offset), and trims
the range to what they took (`SamplePool::trim`). One `Cmd::set_sample` hands over the whole
buffer, with the layout (each file's first frame and length, and its sound) in
`Engine::zones_for_load`, the slice points' inbox rule.

- **One channel count a track.** A stereo zone among mono ones widens the mono ones in place
  after the last file, from the end down, a second of audio a pass (`Job::sample_widen`,
  `pcm_widen_backward`); zones that would not fit as stereo are dropped as NO ROOM.
- **A failed zone keeps the ones before it** and says why (`zones 2 NOT FOUND` in the log, the
  reason on screen); a failed zone 1 fails the track. The kit keeps the whole list.
- **No streaming:** a zone that will not fit is NO ROOM. A freeze take waits while a zone load
  holds the range (seconds at most).
- The screen's picture is zone 1's; the file line says so (`Z1/3 KICK.WAV ONE`, PR 3).
- **Kit recall** with the same files sends the recalled zones' sounds through `Cmd::kit_recall`'s
  inbox (`Sampler::set_zone_sound`), so a changed START, LVL or MODE is heard without a reload.

**Playing (PR 2),** dsp/sample.hpp, `set_zones`:

- With two or more zones the note picks one (`zone_for_note`: C4 zone 1, wrapping both ways, as
  the design has it; SLC's slice notes clamp instead). So the key never folds the note and
  TRANSPOSE never moves it, as on a sliced track (`Sampler::note_picks`, fixed in PR 4: until
  then a zone track with SLC at one slice folded, and E4 in A# minor played zone 4). STA and LEN shape the zone's START..END
  window as they shape a file; the zone's TUN is the pitch, since the note is taken.
- **One zone is the file as it always played** (slices, AUTO, the note transposing), inside its
  window and with its sound: bit for bit the plain file when the zone is left as added
  (tests/test_zoneplay.cpp).
- **MODE:** ONE plays once (PLY's loop and reverse still apply), LOOP repeats and is ended by the
  step's LEN or a key-up whatever SUS says, BAR repeats with the window stretched over its bars
  at the tempo now (`set_tick_frames`; a tempo change is followed from the next block), ignores
  gates and SUS, and a retrigger of the same zone cuts it, so loops never stack. On the bar
  lines since PR 3 (below).
- **CHK 1-4:** a starting zone cuts the sounding voices of every zone in its group, with the
  voice steal's 0.5 ms fade.
- Per-voice cost: one multiply more (the zone's gain) and, for BAR, a reciprocal a block.

**BAR on the bar line (PR 3).** `Sampler::on_bar` and `advance_clock`, fed by `Engine::on_bar`
(every track's sampler, playing or not) and once a block at the end of `Engine::process`: the
sampler knows the last bar line's bar and its frame against the block. A BAR zone starts at
`bar_phase`: the share of its bars gone by since the last multiple of its bar count, counted from
the transport's bar 0, so the window's first frame is on a bar line. Song-locked rather than
locked to the trig's bar (the design doc's wording) because a pattern is usually one bar with the
loop's trig on step 1: retriggered every bar, a trig-locked four-bar loop would only ever play its
first bar, a song-locked one plays all four (each retrigger lands where the old voice was; the
0.5 ms cut is all that is heard). A hit a little before the line (negative micro-timing) is the
loop's end running into its start on the line. At each bar line a playing BAR voice is put back
exactly on its own first bar (where the window wraps anyway) and on the others only when lost, by
dsp/loopsync.hpp's kLoopLostFrames in time. Not while TUN, PIT, the trig note or the LFO on PIT
move its rate off the bars (`on_bar_rate`): then it runs at that rate from where it started.
Stopped, or before the first bar line, a BAR zone starts at its START as in PR 2. Cost: a few
multiplies a bar per BAR voice, and a subtraction a block per track.

**Screens (PR 3),** `app/ui_zones.hpp`, docs/CONTROLS.md "ZONES":

- **FUNC + OK in SAMPLES adds a zone** (the design's gesture; redo has nothing of SAMPLES' to
  redo). OK on a track of two or more zones asks `OK AGAIN: REPLACE ALL`. Push D on ZONES opens
  SAMPLES for that zone: OK puts the file on it (`zone_set_path`, settings kept, FLAGS' local bit
  cleared) and CLR at the top comes back to ZONES.
- **ZONES is a view over the track menu** (the row after RELOAD SAMPLE), like the menu itself an
  overlay of GRID or KEYS. OK goes back to the rows (CLR is the design's remove, twice).
- **A sound edit** writes the kit's record (main context, `zone_set_field`) and posts
  `Cmd::zone_set` (step: zone, a: `ZoneField`, u: the value), which the sampler applies to its
  copy (`ZonePlay::sound`); no reload. A kit setting: the kit is unsaved after it.
- **A file edit** (add, file, remove, move) goes through Storage (`request_zone_*`) and reloads
  the whole track; load time is not a concern (Roland, 2026-11-29). Removing the last zone leaves
  no file and the swap takes the track to the placeholder.
- START/END step a 128th of the file's length a click (the loader's layout, `zones_for_load`, has
  each file's frames), 10 ms before the length is known; FUNC: 1 ms. END past the end is 0 (to
  the end). GAIN is FUNC + turn C, the samples step's NORM writes it too.
- UP/DOWN plays the zone as a held KEYS note on the track, released when the cursor moves or the
  list closes; a BAR zone is not played (nothing but a cut stops it).
- **Not done:** the SRC waveform still draws zone 1 (the file line says `Z1/3`); a zone track with
  one file and no zones shows that file and how to add zones rather than editing it in place.

**Open questions, answered for now** (each is code only, no format change, so easy to revisit):

1. SLC on a zone track shows `ZON` and does nothing (no slicing inside zones).
2. GENERATE writes notes as it does on any SAMPLE track; no mapping of drum types to zones yet.
3. BAR repitches; no time-stretch.
4. GRAIN keeps playing zone 1.
5. 16 zones a track, the SLC cut table's size; the format already reads a longer list.

**Importer (PR 4),** tools/midi_import/als2strata.py (Roland's go, 2026-12-06). A `hits` or
`blocks` track writes one WAV a distinct sound into `samples/<TRACK>/` (`/SAMPLES/<PROJECT>/
<TRACK>/<TRACK>NN.WAV` on the card) and `kImportZones` in project.inc, which import_project.cpp
turns into the kit's zones; zone order is the old slice order, so the patterns are the same.
`--merged` writes the old one-WAV output.

- **One gain a track.** The zones are normalised together (the loudest peak at -1 dBFS, the
  fader gives the rest back, as the merged file did), not one by one: the set's balance between
  the hits stays in the files and LVL stays 0. Each hit keeps its own length (no padding to the
  longest) and is mono when its channels are equal; a stereo zone widens the mono ones at load.
- **Blocks are BAR loops in CHK 1** (BAR of `block_bars`; ONE for a length with no BAR mode). A
  BAR voice plays until something cuts it, where the merged slice stopped at its end, so a
  silence after a block gets a trig on `<TRACK>STOP.WAV`, 64 frames of silence, ONE, CHK 1 (a
  zone with END at or under START plays nothing and so cuts nothing). It takes a zone: such a
  track holds 15 blocks. A block repeated on the next block's step is retriggered as before;
  the sampler's 0.5 ms cut of the old voice is the only difference from the merged render.
- **DEMO1 and OPERATOR** (Roland's private songs) re-imported: zones and `--merged` render
  within 0.2 dB of each other against the set's export, band by band, and the hits stem is about
  1 dB louder with zones, because the merged slices' silent tails (up to 4 s each) kept the
  sampler's four voices busy and stole audible hits. On the card the samples take 24.7 MiB
  against 31.9 (DEMO1) and 21.6 against 27.5 (OPERATOR).
- **The render** loads a zone track as Storage does (files in one range, mono widened when any
  zone is stereo, the layout in `Engine::zones_for_load`, one `Cmd::set_sample`). A synthetic set
  rendered both ways: hits -65 dB apart (the merged file faded the longest hit's end), blocks
  under -82 dB apart but for the cut and one bar of loop after the chain's end.

## Collect

Samples step, PR 1 (Roland, 2026-11-30; design doc "STRATA sample collect and on-box sample
prep"). SAVE AS copies every file the kit plays into `PROJECTS/<NAME>/SAMPLES/` and the kit then
plays the copies. Roland's answers to the doc's questions 2-4 and 8: SAVE AS always collects, a
SAVE of a collected project copies the files added since, takes are copied never moved, no
CLEAN UP for unused copies yet.

- **The mark is the zone record's FLAGS bit 0** (`kZoneFlagLocal`). A plain track that is
  collected becomes a one-zone track, which plays as the plain file bit for bit, so the bit has a
  record to live in. The full path of the copy is stored as well, so an older build (or one that
  ignores the flag) plays the copy while the project keeps its name. A build that knows the bit
  looks for the file's name in the OPEN project's `SAMPLES` folder (`collect_resolve_path`, in the
  loader's `start_sample_file`), so a renamed or copied project finds its files; the stored path
  is rewritten to the current folder at the next deliberate save.
- **Order.** The copies run as their own job (`Job::collect`) before the save, a 2 MiB chunk of
  `raw_` per read and per write, one in flight. KIT.BIN, written after them, is what switches the
  project to the copies: a card pulled during a SAVE AS leaves a folder with no PROJECT.BIN, during
  a SAVE a project that still plays the originals. A copy counts only once `files::info` reports
  the source's size for it; a part-copy is removed.
- **Names.** The file keeps its name; a name already in the folder (another source, or an earlier
  copy) takes `-2` ... `-99` before the extension. Names are cut in the stem to fit the 112-byte
  path. A retry after a pulled card makes a `-2` copy rather than trusting a half file.
- **What is skipped.** Local files, files already in the folder (marked without a copy: a later
  PROJECT browser root and PREP's WRITE put files there), missing files (said, path kept). A full
  card stops the collect, the save still runs, and the next save copies the rest.
- **Leaving the folder.** SAVE AS first rewrites the old folder's marked files to full, unmarked
  paths and then copies them into the new folder. A kit-library slot stores full, unmarked paths.
- **Rename** copies `SAMPLES/` file by file (listed in rounds of 32) before the ten files, so
  PROJECT.BIN still lands last; **delete** empties and removes `SAMPLES/` after PROJECT.BIN and
  before the rest.
- **Collect without a new name** is PROJECTS' push D (`Storage::request_collect`), a save that
  always collects and says `NOTHING TO COLLECT` when it copied nothing. Push, not a row: the page
  is a list of projects and push D was its free knob.
- **PROJECT in the browser.** The top level starts with `PROJECT` once the open project's
  `SAMPLES` folder exists (`SampleList::open_root`'s `project`); CLR from it goes to the top level,
  not up into the data folder, and a track playing a collected file opens the browser there. A
  file picked there is stored by its full path and marked at the next deliberate save
  (`collect_adopt`, before the save decides whether to collect).
- **A collected file too long for RAM still streams.** A zone never streams, so one zone that
  plays its whole file as is (`zone_plays_as_file`: START 0, END 0, no LVL, TUN, MODE, CHK or
  GAIN of its own) loads as that plain file, local mark and all. The first ZONES or PREP edit that
  gives it a sound of its own loads it as a zone; while the file streams, that edit is refused.
- Still to build in the samples step: AUTO REC.

## Prep

Samples step, PREP PR 1: TRIM and NORM (Roland, 2026-11-30; same design doc; NORM target
-1 dBFS by Roland's answer to question 9). `app/ui_prep.hpp` draws and drives it, `core/prep.hpp`
holds the arithmetic, and it writes only the zone record's START, END and GAIN, which zones PR 2
already plays (`zone_window`, GAIN in the zone's level factor): no new DSP, nothing on the card.

- **Where it opens.** The track menu's PREP row (zone 1, the track's file) and push C on ZONES
  (the zone under the cursor; push C was ZONES' free push). A plain track becomes one zone
  (`zone_make_one`), which loads exactly as before (see Collect, above), so opening PREP changes
  nothing until an edit. RESAMPLE's "OK PREPS" from the design is left for later.
- **Its PCM** is the pool's (`Storage::zone_pcm`): the zone's frames in the track's range, by the
  loaded `ZoneLayout`, or the whole slot for a track loaded as one file. Nothing while the track
  loads, fails or streams; the markers say `PREP: NOT LOADED`, GAIN still turns.
- **The markers** move a column of the current view a click (120 columns), then onto the nearest
  zero crossing of the mono sum within 1 ms, never back past where they were, so a slow turn at
  x256 still moves. FUNC turns without the snap. START stays a frame short of END.
- **Silence** is -50 dBFS (|sample| over 104), on the louder channel: push A puts START on the
  first louder frame, push B END one past the last, both inside START..END.
- **NORM** reads the exact peak of START..END, a second of audio a main-loop pass (the overview's
  8-bit columns are too coarse for a quiet take), and sets the largest GAIN in half-dB steps that
  keeps the peak at or under -1 dBFS. It never cuts. Push D again after a NORM sets GAIN to 0.
- **The waveform** is drawn from the PCM each frame, at most 64 reads a column, so a 30 s take
  costs about 7,700 reads a redraw at any zoom.
- **FUNC's help** has its own screen while PREP is up (`HelpScreen::prep`): GRID's and KEYS' help
  lists were full. SLICE is its second page.

PREP PR 2: SLICE (same design doc, "SLICE page").

- **SLC MAN** is `slice_mode` 2 with `KitTrack::slice_man`: up to 15 ascending frames from the
  file's start and the file's length when they were placed. Both are the audio side's, like
  `slice_mode`: the screen sends every point (`Cmd::slice_man_point`), then the count and length
  (`Cmd::slice_man_count`), then MAN, so the sampler never cuts at a point not yet written. A kit
  recall carries them.
- **The sampler** (`Sampler::set_man_slices`) cuts the STA/LEN window at every point inside it,
  whatever SLC says; none inside is one slice. Control rate, in `recompute_window`, as AUTO.
  `set_sample` keeps the points (they are the kit's, not the file's).
- **KIT.BIN section 20** is written only when a track is MAN: u8 tracks, then per track u8 count,
  u32 length, the points. Section 4 says AUTO for a MAN track, so an older build cuts at the
  found hits, the nearest thing it can play. On read, points out of order, a length of 0 or a
  point at or past the length are damage: that track stays AUTO.
- **SLICES RESET.** At `Cmd::set_sample` (`Engine::check_slice_man`) a MAN track whose file's
  length differs from the stored one drops the points and goes AUTO; `Status::slices_reset`
  makes the screen say `T8 SLICES RESET`. Zone 1's length counts on a one-zone track; two or more
  zones do not slice, so the screen keys skip SLICE on them.
- **What the page lists** (`prep_slice_cuts`): MAN's points, or the cuts EVEN or AUTO make in zone
  1's START..END at the SLC now. It ignores STA and LEN, which the sampler applies on top. A first
  edit in EVEN or AUTO turns those cuts into MAN points, so nothing else moves.
- **Chop.** OK takes the playhead from `WaveView::frame` (the loudest playing voice, published
  every fourth block with the rest of the wave view) while push C's note holds, then the nearest
  zero crossing; otherwise halfway from the point to the next.

PREP PR 3: WRITE (same design doc, "WRITE page"; question 5 left as proposed).

- **The job** (`Job::prep_write`, `Storage::request_prep_write`) renders START..END of the zone's
  PCM in the pool, GAIN applied as the sampler applies it (`exp2(dB / 6.0206)`, rounded and
  clamped by `prep_render`), 512 KiB a pass into `raw_`, written through `copy_out_`: a loader
  job like a copy, so it never meets a load, and it runs before the sample queue so the PCM is the
  one PREP showed.
- **Where.** The open project's SAMPLES folder, marked local, when its `PROJECT.BIN` is on the card
  (`prep_write_to_project`, asked once when the page opens); `/RECORD` otherwise, which a later SAVE
  AS collects. Named by `prep_write_name`: the stem, `-E<n>`, `.WAV`, an earlier `-E<n>` replaced;
  the first n with no file there, up to 99.
- **Safe against a pulled card.** The record changes only after `close` and an `info` that finds
  the whole file. A failure or a full card removes the part; the track stays on its file. The
  original is never opened for writing.
- **After.** The zone plays the new file: START 0, END 0 (its end), GAIN 0, flags local or not,
  LVL, TUN, MODE and CHK kept. Zone 1 of a one-zone track keeps the plays-as-file rule, so a long
  written file may stream. SLC MAN's points shift by START and drop outside the window
  (`prep_slices_after_write`), posted before the reload, so `check_slice_man` finds the new length.

## AUTO REC

Samples step, the last PR (Roland, 2026-11-30: "Yes, as designed" for the defaults: inputs only,
FREE ends on OK, 2 s of silence or 30 s). `dsp/capture` waits and records, `core/autorec` holds the
threshold steps and the meters' memory, `app/ui_listview.hpp` draws RESAMPLE.

- **Knob D** on RESAMPLE: OFF, then -60 to -6 dB in 3 dB steps (`Cmd::resample_arm` `c`, 1-19).
  Only for an input source: MASTER and TRK show `D AUTO ---` and a turn says `AUTO REC: INPUT ONLY`
  (the master is never silent while the beat plays). OFF is the bar-aligned take as it was.
- **The wait** (`Capture::arm_auto`, state 4 in `Status::resample_state`) needs no bar and no
  transport, so it is the same under an external clock. Each block goes into a 20 ms ring
  (960 frames of stereo int16, 3.75 KiB in init) while its peak stays under the threshold; the
  first block whose peak reaches it starts the take with the ring, oldest frame first, then that
  block whole. Peak, not RMS: the block peak is what the meter shows, and a hit's first block is
  what must not be missed.
- **BARS** takes are exactly that many bars of frames at the tempo, pre-roll included, so they
  loop. **FREE** (A's fifth length, there only with AUTO REC on; it falls back to 8 bars when D
  goes OFF or B leaves the inputs) asks for the whole buffer and ends on OK (`Cmd::resample_finish`),
  after 2 s with every block 6 dB or more under the threshold, or at 30 s (`SHORTENED TO 30S`). Its
  tail is cut half a second after the last block over that -6 dB line, in the buffer, before the
  card sees it; PREP trims the rest.
- **Meters.** `MeterHold` keeps the last second's peak (a bright segment), CLIP for 2 s after a
  reading at 990 thousandths, and a noise floor that follows a falling reading at once and a rising
  one a sixteenth a frame (20 a second). RESAMPLE draws the threshold as a tick on the meter and two
  dotted lines across the picture, and `FLOOR -nn` while idle or waiting, bright once the floor is
  at or over the threshold (the take would start at once). MIXER IN keeps the peak and CLIP.
- **Left for later:** "OK PREPS" on the offer after a take, and a threshold on a TRK source.

## Synthesis review pass

From the review of 2026-11-30 (the doc is linked from the PR; probe sources in the project's
files under `synthesis-review/`). Roland took all twelve proposals: these four are built, the
rest are on the backlog with what each needs first.

- **Key tracking, VA POLY and WAVE POLY.** `VaSettings::key_track` is octaves of cutoff per octave
  above `kVaKeyTrackPivot` (middle C), 0.75 on the POLY pair and 0 on the monos. Each voice works
  its factor out when its note changes and multiplies the shared `g` by it, so `VaFilterCache`
  still serves a chord with one `tan_pi`. Upward only: a patch's low notes are the ones it was
  tuned on, and a bidirectional track would have darkened every bass note of every saved chord.
  0.75 rather than 1: at full tracking a high note has the same harmonic balance as a low one and
  reads brighter, because its harmonics sit where the ear is keener. KEYS, harmonics 2-5 against
  the fundamental: -7.8 dB at C4 either way; at C5 and C6 -15.5 and -30.1 fixed, -10.5 and -15.7
  at 0.5, -8.8 and -10.8 at 0.75, -7.8 and -7.9 at 1. A knob would need a fifth OSC slot, and
  `kTrackParams` is the full 32-bit lock mask.
- **FM4 feedback.** `sin(p4 + fb (o4' + o4'') / 2)`. With one sample the loop has gain at half the
  sample rate and above FBK 108 settles into a tone there (9 to 32% of operator 4's power at
  FBK 112-127). The two-sample mean has a zero at that frequency. The chain from one sample's
  sine to the next gains one add (`half * prev4` is ready an iteration early).
- **FM4 velocity.** The level is `1 + 0.893 (v - 100/127)`: exactly 1 at the sequencer's default,
  so saved patterns keep their balance, and the VA voice's slope either side. An accent is the
  VA's 1.4. VEL still sets how much velocity moves the index.
- **KICK TAPS.** The ghost's phase resets where its envelope fires (`strata_kick_taps`).

The three taste calls, built after Roland heard prototypes against today's sound ("the differences
are not that big, so lets go with it", 2026-11-30); each is the milder of the variants rendered:

- **VA MONO filter saturation.** `strata_va_back_sat`: after each sample's step the resonant
  stage's first integrator state goes through `enaga_soft_clip`. Its own four loops, chosen by
  `VaSettings::filter_sat`, which only VA MONO sets, so the POLY machines' linear loop is
  untouched. The control-rate resonance limiter stays: it is what holds self-oscillation at
  `kResLimit`. A clip in the recurrence was dropped on 2026-11-23 on an x86 host figure; one VA
  MONO voice a track makes it affordable here, and the device figure is in docs/BUDGET.md.
- **HAT band-limited squares.** Each square is the per-sample difference of a triangle folded
  out of its 32-bit phase, as an integer: the naive square between edges, the edge averaged over
  its sample across one (a first-order DPW). Six reciprocals a block for the scales.
- **SNARE snap.** `strata_snare_pair` multiplies both increments by `1 + snap`; `snap` starts at
  0.35 and falls with a 6 ms time constant, per sample. Fixed, on every snare sound: SNARE has
  no free slot for a depth.

Measured and left alone: free-running oscillator phases on VA POLY (a stab's level then varies
1.7 dB from hit to hit), oversampling anywhere, and anti-aliasing the insert chain's DRV and the
drum bus clip (their fold-over is at -40 dB or lower).

- **GRAIN in stereo (item 6).** `Machine` carries the stereo interface the POLY machines had
  (`set_width`, `stereo`, `render_add_stereo`), and the engine renders any machine that says
  `stereo()` as a pair into `InsertChain::process_pair`; `machine_plays_width` (core/project.hpp)
  is what keeps the mono chain's widening of the highs off such a track. A grain's place is
  drawn at its onset by `width_grain_pan` (core/width.hpp): sides in turn, so a thin cloud does
  not lean, and 35-100% of the knob's reach, because a grain in the exact middle spends a pan on
  nothing. The places come from a generator of their own, so the positions, pitches and levels
  are the mono cloud's draw for draw (`grain_a_wide_cloud_plays_the_mono_clouds_grains_...`),
  and at WID 0 the mono loops run untouched. The pair loops (dsp/grainloops.ti.c) are the mono
  loops with a second multiply-add; a two-channel source is still summed, since reading both
  channels per grain would double the loads of a loop that is already load-bound. One zone and
  no unison: a cloud is already many voices. On GRAIN this replaces the highs widening of
  2026-11-29, which no release carried. Measured: 0.74 points with cl6x, `scenario_grainwide`
  against `scenario_grain` (docs/BUDGET.md).

- **PERC's NOIS page (item 12).** Two sine operators cannot make a shaker, a clap's body or the
  stick on a tom, so PERC takes the ASR page's first three slots as SNARE and HAT did: NSE NDC
  NCL. White noise, an envelope of its own (NDC; 127 holds, so DEC alone ends it), a
  constant-Q band-pass (NCL), mixed with the pair before the amplitude envelope, so velocity,
  DEC, the steal fade and the voice's end are the machine's as they were. NSE is one knob for
  two jobs: to 64 the noise rises under a full pair, past it the pair fades to nothing, because
  a noise-only sound needs the carrier gone and there is no fourth knob to spare for its level.
  The makeup falls 3 dB an octave of NCL (a constant-Q band passes more noise the higher it
  sits), so the colour knob does not change the level. At NSE 0 none of it runs.
  **The file.** A PERC track never read those bytes, and a machine switch to PERC did not clear
  them, so a kit could hold a synth's envelope there. `kit_write` puts one byte on the end of
  LFO SLOW's section (the drum pages' generation, 1); `kit_read` zeroes a PERC track's four ASR
  bytes when the section stops before it or holds less. KIT.BIN is 1,615 bytes. Scenes, locks
  and user sounds are not cleared, as with CLAP and CYM.

- **FM4's OPS page: modulator waves (item 11).** The 4-operator synths FM4's algorithms come
  from got much of their character from operator waves beside the sine, each a variant of it
  read from the same table. FM4 takes three: SIN2 (sin x |sin|, odd harmonics), HALF (the upper
  half, even harmonics) and DBL (one cycle at double speed in the first half, harmonics 1 to 3
  about level). WAV sets the wave of the modulator pair, operators 2 and 4, with the knob pair
  RAT and FIN; the carrier pair stays sine, so IDX 0 is a pure tone on the algorithms where 2
  and 4 only modulate. One knob for the pair, not one an operator: the machine has two ratio
  knobs for four operators for the same reason. The loop reads a second table through a second
  pointer (`strata_fm_block::wave`) and is otherwise the loop it was; SIN is bit-exact.
  **DC.** HALF has a mean of 1/pi, which the table leaves out: as a modulator it is a fixed
  phase offset, but on A6 to A8 operator 2 or 4 is heard, and a DC step under the envelope
  thumps. **Fold-over.** A table is not band-limited. Two guards: `fm_index_cap` counts a
  modulator with a wave as 3 (SIN2), 4 (HALF) or 8 (DBL) times its frequency wide, and a note
  whose modulators times that would pass half the rate reads the sine (chosen at the note's
  start or when WAV moves, so VariSpeed cannot swap the table under a ringing note). Measured
  on eleven presets with each wave, a held note an octave from C2 to C7
  (synthesis-review/probe/fmwave.py): the strongest fold under 5 kHz stays 42 dB or more under
  the loudest partial, where the sine's own worst is 41.5; without the guards DBL reached
  -36 dB on BELL at C6.
  **The slot.** The SCN page's first slot, a number 0-3 as SCN's MOD is 0-9
  (`kit_param_max(machine, index)`). The other three slots stay free. **The file.** An FM4 track
  that was once a WAVE track can hold a scan mode there, so the generation byte on LFO SLOW's
  section goes to 2 and `kit_read` puts an FM4 track's slot at 0 below that. No byte is added.
- **FM4's ACC: accent to the index.** #303 sent FM4's accent to the level (1.4, the VA's). On
  an FM voice the struck-harder sound is in the index, so OPS takes a second knob: an accented
  note's index is multiplied by 1 + ACC/127, after IEN, VEL and BRT and before `fm_index_cap`,
  which therefore holds an accent as it holds IDX. A knob and not a fixed lift, so that 0 is
  the accent every existing song has. **The slot** is the SCN page's second, which every kit
  fills with SCN's default SPD (28): the generation byte goes to 3 and `kit_read` puts an FM4
  track's slot at 0 below it. For the same reason an FM4 preset writes its OPS numbers as they
  stand (`value_of` takes the machine): on the WAVE pair and KICK a preset that leaves the page
  out writes the SCN defaults. EPIANO (the machine's default sound, so a new FM4 track too),
  BASS, BLIP and DUBSTB set ACC 40 to 64.
  **KICK's TAP.** The same slot is TAP on KICK, and the limit of 9 was by index alone, so TAP
  never passed 7%: the limit takes the machine.
- **The machine pages' generation reaches past KIT.BIN** (2026-12-09, engine review). Up to
  generation 3 only `kit_read` looked at the byte, so a scene captured on an FM4 track (every
  byte, SCN's END and CRV in slots 42-43 included) or an FM4 user sound would have played RT4 at
  14:1 once generation 5 gave those slots a meaning. `kit_page_upgrade(machine, param, value,
  generation)` is now the one rule, and the kit, the scenes and macro ranges
  (`perform_pages_upgrade`), the steps' locks (`bank_pages_upgrade`, by the main kit's machines;
  a song kit's own tracks are upgraded by its own read) and user sound banks (a one-byte section
  3; a bank without it was written at 3) all go through it. Generation 7 is the first rule that
  is not a 0: KICK's KNK reach doubled (15 to 30 x f0) and older bytes are halved, rounded up, so
  127 opens as 64. A random range on KNK halves its width, never to 0. PERF lane moves keep
  their values (none moves KNK).

## The MIX page

Roland, 2026-11-30 (second review, proposal 11): WID, CHO, SLAP's level and the duck depth as a
lockable page on EDIT, rather than staying MIXER-only kit settings. They are parameters 44-47
(`kMixFirst`, after SCN; lock ids 44-63 were free), `Page::mix` = 11, every machine's last page.

- **The kit fields stay the store.** KitTrack's `width`, `chorus`, `slap` and `duck` are what
  KIT.BIN, the factory, the showcases and a kit recall write, so KIT.BIN has no MIX section:
  `kit_mix_to_params` fills bytes 44-47 from the fields after a load, a default kit and in
  `params_from_kit`; a parameter turn writes the field back (`kit_mix_from_param`), and a MIXER
  turn the byte (`Engine::mix_params_from_kit`). One number each, so DCK is in percent, 0-100
  (`kit_param_max`), as the field is.
- **The chain reads the sounding bytes.** `prepare_chain` takes chorus, width, SLAP's level and
  the duck depth from `sounding(track)`, so a lock, a scene and a macro are heard; at rest they
  equal the fields and the golden renders do not move. A POLY track's width is set from the
  sounding byte in `prepare_chain` and again before each note's voices are counted
  (`make_room_for_poly_voice`), so a lock on WID lays that note out at its width.
- **Scenes:** PERFORM.BIN's optional section 10, four values and the high half of the sixth
  stored byte per track (SCN has the low half); an older file stores none.
- **Not a sound's.** `user_sound_owns` is false for 44-47 (a saved sound leaves the mix alone, as
  it left the fields), presets never write them, and they are not LFO or mod-slot targets.
- SLAP's time, feedback and tone stay kit settings on MIXER's SLAP page: four knobs a page, and
  the level is the one worth automating.

## KEYS LAYOUT

The second review's proposal 12 (from 2026-11-29's proposal 5): a pad layout where nothing is out
of key, for playing chords and lines without a keyboard player's hands.

- **A FUNC menu row, not a gesture.** It is a setting a player picks once for a project, as
  TEMPO GUARD is, and a row is named on the screen. One byte on the end of PROJECT.BIN's MIDI
  section; an older file reads as `PIANO`.
- **Lower pads the degrees, upper pads an octave up.** Eight lower pads hold a scale's seven
  degrees and the octave. The upper pad between two lower pads plays the left one an octave up,
  so the hand that plays a chord below finds the melody above it. The two pads that are octave
  down and up on the piano keep that job, so pads 3 and 7 of the upper row are not notes here
  either. CHROMATIC has a semitone per degree.
- **Chords only on lower pads of chord tracks.** A chord track (`records_chords`: the POLY three
  and MID) plays the diatonic triad, `chord_expand` with a major stack folded into the key, as the
  step chords do. A mono track plays single notes, because a triad there would retrigger one
  voice. The notice names the quality from the intervals (MIN, MAJ, DIM) so a player learns
  where the minor chords sit.
- **Release by what was played.** A pad keeps the notes it started (`pad_chord_notes_`), so a
  key or octave change while it is held cannot strand a note.

## LOUD

The second review's proposal 12 (from 2026-11-29's "one LOUD macro"): the master's loudness
stages are spread over three pages (PSH on EQ, CLP and MNO on CLIP, GLU on DRUMS); one knob gives
the result and leaves the detail where it was.

- **On CLIP, knob C.** MST's four knobs are taken. CLIP had two free slots and shows two of the
  four stages LUD moves, so the player sees it work. Named `LUD` (knob names are three letters).
- **Stores nothing.** The four bytes are the setting; LUD reads its position back from them
  (`loud_position`, a search over the 128 positions). A stage turned by hand takes the master
  off the curve: LUD shows `OWN`, and its next turn starts from the first position that pushes
  as hard as PSH. Two neighbouring positions can round to the same four bytes; they read back
  as the first, which is the same sound.
- **The curve** (core/loud.cpp), corners joined by straight lines:

  | LUD | PSH | CLP | MNO | GLU |
  | --- | --- | --- | --- | --- |
  | 0 | 0 | 0 | 0 | 0 |
  | 16 | 16 | 4 | 60 | 12 |
  | 40 | 20 | 16 | 60 | 40 |
  | 80 | 48 | 24 | 64 | 56 |
  | 127 | 77 | 32 | 70 | 72 |

  40 is core/factory.cpp's master, so the demo opens on the curve.
- **CLP's ceiling (2026-12-09).** Until then CLP brought its drive back down after the curve, so
  its ceiling fell with the drive (-3 dB at LUD 127) and PSH was the position itself, climbing to
  +12 dB to make up for it. CLP now keeps full scale as its ceiling and adds its drive, so PSH
  climbs slower for the same loudness at every position, and the limiter catches the last peaks.
  A file written before carries no flag in the mixer section's switch byte; on load its master
  moves to the same position of the new curve, or, off the curve, its PSH gives back CLP's drive
  (`loud_migrate_clip_ceiling`), so it keeps its loudness.
- **Measured** on A01, 16 bars at 128 BPM, host render, integrated loudness (BS.1770 gating) and
  sample peak, with CMP at the factory 38 (2026-12-09):

  | LUD | 0 | 16 | 40 | 60 | 80 | 100 | 127 |
  | --- | --- | --- | --- | --- | --- | --- | --- |
  | LUFS | -14.6 | -13.3 | -12.5 | -11.0 | -9.6 | -8.5 | -6.9 |
  | peak dB | -0.3 | -0.6 | -0.3 | -0.3 | -0.3 | -0.3 | -0.3 |
  | crest dB | 16.0 | 14.3 | 13.9 | 12.5 | 11.1 | 10.0 | 8.5 |
  | crest dB, old CLP | 15.1 | 13.8 | 12.4 | 10.6 | 9.0 | 7.5 | 5.7 |

  The same loudness as the old curve within 0.2 LU from 16 up, with 1.5 to 2.8 dB more between
  the peaks and the average: the kick keeps its front. Measured on one beat; a sparse or a
  sustained mix moves differently, which is what OWN is for.

## CATCH

The second review's proposal 12, option A (Roland, 2026-11-30): keep what was played without
REC, and write it with one press.

- **The same stamp as REC.** record_note (app/ui_lights.hpp) stamps every pad, KEYS and MIDI
  note whether REC is on or not; with REC off the stamp goes into a ring per track
  (core/catchring.hpp) instead of the engine. CATCH replays the ring through the same
  quantize_hit and play_step, so a caught note lands exactly where a take would have put it,
  with the same micro-timing, LEN (from the key's hold), chord joins and REC MODE.
- **The last pass and the one before.** catch_window_start: from the start of the pass before
  the one playing, per track (polymeter: each track's own loop). Just after a wrap the pass
  playing is nearly empty, so the one before is what was meant.
- **Origins.** Every hit keeps the pattern's origin; a pattern change or chain entry moves it,
  so notes played into another pattern are never caught into this one. START empties the ring,
  since ticks restart from 0 there.
- **96 notes a press.** A note posts a record_hit and a record_length, and the command ring
  holds 256 (app/commands.hpp). Over 96 only the pass playing is caught, and past that the
  notes are left out and the notice says `CUT`.
- **A menu row first.** FUNC + REC is RESAMPLE, and FUNC + REC again there is JAM REC; a
  gesture on REC itself (held, or twice) can come once CATCH has been played with. The row sits
  under ARR REC, three DOWNs from SAVE.
- **Memory.** 256 hits a track, 32 bytes each: 64 KiB in the app object, nothing at init().

## STEMS

The second review's proposal 12, option A (Roland, 2026-11-30): one pass, every track and the
send returns to the card, for mixing elsewhere.

- **One 16-channel file, not eight.** Enaga opens at most 8 files and 8 streams, sample
  streaming and JAM REC take some, and a wav::Writer frame is at most 32 bytes: eight stereo
  tracks fit as 16 channels of 16 bits, exactly 32. The returns go in a second, stereo 16-bit
  file. tools/split_stems.py makes the eight stereo WAVs on a computer.
- **Where a stem is taken.** Mixer::add_any (dsp/buses.cpp): with stems on, a track's chain adds
  into a cleared pair, which joins both the track's stem and the bus it was going to, so the mix
  is unchanged. That is after the inserts, fader and pan, before the drum bus: a drum track's
  stem does not have the bus's compression. The returns' stem is the mix after the sends minus
  the mix before them (every step between only adds), so the nine stems sum to what master()
  gets, less the drum bus's change.
- **Cost, and why the packing is not in audio().** With stems on, a track's chain adds into its
  own stem plane and finish_block adds the plane to its bus: two adds a track a block. audio()
  then copies the eighteen planes into a ring (core/stemring.hpp), and the main context packs
  them into 16-bit frames (strata_stem_pack16, dsp/masterloops.ti.c) for Writer::write_bytes.
  Packing in audio() cost about 8 points of load GCC-only and the Writers' copy 4 more (the
  default beat went from 56% to 70.7% in scenario_stems); queued, the same take peaks at 59.9%
  GCC-only. The ring holds 0.68 s for the main loop's slow moments, the Writers' rings 1.4 s
  each for the card's; 1.7 MB/s to the card. Both returns and tracks are 16-bit.
- **A pass.** From a stopped transport the row starts it, and STOP ends the stems
  (service_stems_ui), so one OK and one STOP make a take. Under an outside clock the start is
  refused, the stems wait for it, and its STOP ends them. The protocol is JAM REC's: create both,
  post the start, write in audio(), post the stop, and close once Status::stems_epoch has moved.

## USB OUT 1-8

Enaga 0.5.0's `enaga::usb::send`/`outputs()` (Roland, 2026-12-04): at high speed a computer
records Main and Out 1-8 from the Multitrack device.

- **Automatic, no setting.** `outputs()` is polled once a block in Engine::process; 8 turns the
  mixer's stem planes on (Engine::sync_stems, shared with the card's STEMS), 0 turns them off
  unless the card's STEMS still run. Status::usb_stems carries the change to the screen
  (`USB OUT 1-8 ON/OFF`, logged `usb 8`/`usb 0`). With nobody recording the cost is that one call.
- **Where a track is taken.** The card's STEMS tap (Mixer::add_any): after the inserts, fader, pan
  and mute, before the drum bus and the master. The sends' returns and the master stay on Main;
  the returns' stem plane is the card's alone (Mixer::set_stem_returns), so USB skips its six
  passes.
- **Cost.** finish_block adds each stem to its bus and lays it out interleaved in one pass
  (strata_stem_join, dsp/masterloops.ti.c); send_usb hands each sounding track's block to Enaga,
  which copies it. A track that added nothing this block sends nothing (Mixer::stems_sounding),
  and its Out is silent. Figures in docs/BUDGET.md, "USB OUT 1-8".

## Starter projects in the app

Enaga's Apps page installs `APP.ENA` and nothing else, so the starter projects the card builder
adds (`content/starter/projects`, web/README.md "Starter content") never reach a unit set up from
it. Roland chose (2026-12-04) to build the projects into the app. None of the ten projects uses
a sample. The sample pack, too big to build in, comes as Apps page data files from Enaga 0.6.0
(below).

- **Packed, not raw.** The ten projects are 8.1 MB on the card, almost all of it the banks' empty
  slots. `tools/starter_pack.py` packs each file on its own with a small LZ77
  (`core/lzunpack.hpp`: varint literal runs and matches, overlapping matches for the padding) into
  `core/starterdata.cpp`, 32.6 KB. gzip took the same files to about 55 KB and xz to 12 KB, but
  either decoder is far bigger than this one's forty lines, and a per-file stream lets the app
  unpack straight into `Storage::file_`, the buffer a bank already uses: no new heap.
- **Generated, and held to its source.** `tests/test_starterpack.cpp` unpacks every file and
  compares it with `content/starter`, both ways, so a starter regenerated without
  `tools/starter_pack.py` fails the suite. `tools/starter_pack.py --check` says the same without a
  build.
- **Written on demand, never at boot.** ADD STARTERS (the PROJECTS file menu) queues
  `Job::starters` behind any save, like a rename, and runs it as the background job (below, "The
  background job"). One file between yields: unpack (about a millisecond) and a blocking
  `files::save` of at most 100 KB, well inside the 1 s watchdog, with the UI and the audio running
  between. PROJECT.BIN goes last in each project, so a pulled card
  leaves a folder that opens as NOT FOUND, and the next ADD STARTERS writes it over.
- **Never over the user's work.** A project whose PROJECT.BIN (or the .TMP an interrupted save
  leaves) is on the card is passed over whole: a starter changed and saved keeps its changes, and
  deleting it is how to get the original back. The RAM project is not touched.
- **Under Try it** Enaga's data folder is `/ENAGA/DATA/APP`; the projects go to its `PROJECTS/`
  like any other, through `files::data_folder()`.

## The sample pack from the Apps page

From Enaga 0.6.0 an app's `enaga-app.json` may list data files (`"files"`): release assets the
Apps page writes at Install, those not on the card already. Two limits shape how STRATA uses
it: the files land only in the app's data folder, `/ENAGA/DATA/STRATA`, and there are at most 64
of them, 16 MiB each and 32 MiB in all. The sample pack is 201 WAVs (17.7 MB) that belong in
`/SAMPLES/STRATA`, where the card builder puts them and the sample browser looks.

- **Packs, not WAVs.** `tools/sample_pack.py` cuts the card builder's
  `web/public/starter/samples.zip` into two packs of about 8.8 MB, each the WAVs' bytes one
  after another with no header, and writes the table of what is where into the app
  (`core/samplepackdata.cpp`, about 12 KB) and the packs into `enaga-app.json`. No compression:
  WAVs gain little from the LZ77 the starters use, and a plain copy is one read and one write a
  chunk. An index on the card instead of in the app would need a listing and a read before the
  first copy; built in, the app knows the exact names and sizes to expect.
- **Named by their content.** Install keeps a file already on the card, so a changed pack needs
  a new name. Each name holds eight hex digits of a SHA-256 over the paths and bytes
  (`SAMPLES-7D0568B1-1.PAK`). `sample_pack.py --check` (CI) fails while the zip, the table and the
  manifest disagree; `tools/publish_release.sh` builds the packs, checks them and attaches them.
  A pack of another size is another STRATA's, and ADD SAMPLES refuses it (`WRONG PACK`) rather
  than cut the WAVs at the wrong offsets.
- **Copied on demand.** ADD SAMPLES (the PROJECTS file menu) queues `Job::samples` like ADD
  STARTERS. It checks every pack first (all there at their sizes, or `NO SAMPLE PACK` when none
  is, `PACK MISSING` when some are), then copies each WAV through the chunked copy COLLECT uses
  (`copy_begin` with an offset and a length: a 2 MiB read and a write in flight, the UI and audio
  running between). Each counts once the card reports it whole; a failed copy removes its part.
- **Never over the user's work, but over a cut one.** A WAV already at its full size is passed
  over, up to sixteen a pass (an `info` each). One of another size, the remains of a pulled card,
  is written again. The packs stay in `PACKS/`, so a later Install skips them and ADD SAMPLES can
  restore a deleted WAV; together with the copies they take about 35 MB of the card.
- **Not at boot, and not automatic.** Nothing starts by itself: a card set up by the card builder
  has the samples already, and Try it writes no files at all.

## SAT and ACC on the synth tracks

From the signature-sounds research (2026-12-06): the references' stabs and leads are about three
times brighter than any VA preset after their filter, and acid lines lack the climb a run of
accents has on the original box. Roland picked both fixes. They take the two bytes D8 left empty
on a VA or WAVE track, so no byte moves and no section is added.

- **SAT, slot 6: the insert chain's drive, after the voice's filter.** D8 switched the chain's
  drive off on these tracks because the voice has DRV of its own, but DRV clips before the filter,
  which only thickens what the filter then darkens. SAT is `strata_chain_drive` unchanged, read
  from slot 6 where the track has a voice filter (`InsertChain::prepare`, `tone`). D8 zeroed slot
  6 on every kit it converted and every preset writes 0 there, so a saved project loads with SAT
  off and sounds as it did. Unlike DRV elsewhere it gives its gain back: a synth reaches the
  chain about 25 dB under full scale, so SAT was mostly gain (+20 dB on a stab at the top). The
  fader's gain, the sends' and a bounce's tap are multiplied by `2^(-0.85 x octaves)`
  (`kSatMakeup`), which held six presets within about a dB of SAT 0 from 64 up.
- **ACC, slot 7: the accent sweep, VA MONO and WAVE MONO.** A charge per voice at the control rate
  rises toward the filter envelope on an accented note (0.15 s to 1%) and drains otherwise (1.2 s),
  and lifts the cutoff by `36 x ACC x (0.3 + 0.7 RES)` semitones at a full charge. It multiplies
  `g` after `VaFilterCache`, as key tracking does, so the cache key is unchanged; at ACC 0, or
  once the charge has drained, it costs two compares. A note from silence starts with no charge.
  On ACID's line one accent peaks at 0.30 of a charge and the fourth in a row at 0.47
  (tests/test_va.cpp). The POLY pair keep slot 7 unused: their voices share the cache and a
  chord's accent sweep was never part of the original.
- **Goldens.** The machine goldens render patches with every byte set, slot 7 included; they set
  it to 0, the value every kit holds, so they still check the sound as it was.

## The PERF lane

Roland, 2026-12-07: the YouTube showcases should play the live tools (performance effects,
ENERGY, fills, repeats, LIVE RND) without hands. Section fields (core/project.hpp, SectionExtra)
apply only on an entry's boundary; the lane holds moves inside an entry. `core/perflane.hpp` is
the format and the pure logic, `Engine::perf_lane_*` the playing.

- **Keyed to the chain entry and a step from its start**, not to a song bar: an entry inserted or
  removed carries its moves (chain_insert / chain_remove), and a move can never land in another
  section after an edit. `at` counts sixteenths at 1x over the whole entry, repeats included.
  `perf_lane_add_at_bar` places a song bar for generators.
- **Due ticks, not divisions.** Each move is due once the entry has played `at * 24` ticks:
  `moves_into_` of them were behind it at `moves_base_`, and each tick since adds one. An entry's
  start has `moves_into_` 0. A STOP and PLAY or a restart (the clock back at 0) keeps the chain's
  pass (`ChainPlayer::played`), and a song position puts the chain on a pass and a step, so a
  jump takes `moves_into_` from those (`perf_lane_into`, one division a jump) and passes over the
  moves before it; an entry added or removed in front of the playing one moves the player and
  its moves together, and `perf_lane_chain_edited` finds the cursor again past what has played.
  A ride's rate is worked out once when it starts, as the section morph ride does (this chip has
  no integer divide). Rides and holds start from the move's own tick, so they end on the grid
  when ticks arrive late. A jump back with no STOP (a restart) ends the holds, which are timed
  on the old position (`perf_lane_jumped`); a ride starts again from the new tick by itself.
- **Hands win** the same way as with a section's RIDE: the command a hand posts on a control
  (perf_fx, set_energy, set_morph, set_macro, set_fill, set_repeat, a LOCK jump) stops the lane's
  ride or hold on that control only. FILL from the lane ORs with the pad's, so letting go of one
  never cuts the other.
- **The UI follows** through Status::lane_event (and the move's kind, a and b) and
  Status::lane_riding, like the morph's ride: the knobs it shadows take the engine's values, one
  more pass after a ride ends so the end value is not missed (the morph ride had the same miss,
  fixed with it). An effect move picks its slot, so VALUE turns what the lane brought up.
- **The file**: PROJECT.BIN section 11, only when there are moves, so every other project is
  byte for byte the file it was and its sections 1-10 are what an older build reads. The record
  size is in the header, so a later field goes on the end of a record.
- **ARR REC** writes new sections, so a take starts with an empty lane; the backup keeps the old
  lane with the old chain and ARR UNDO swaps both. Both take the chain off, and every place that
  does (CHAIN off, a project loaded, ARR REC, ARR UNDO) stops the lane with it
  (`perf_lane_off`): a lane with no chain under it never plays. Recording moves into the lane is a later step.
- **Found on the way**: a project opened with its chain on, its live pattern the first entry,
  never started that entry (chain_resume follows at once), so its section fields waited a whole
  round of the chain. `Engine::entry_start_due_` starts it on the first tick played.

## The background job

Enaga 0.6.0 gives an app one background job (`enaga::worker`, docs/ENAGA_API.md): it runs where
the main loop would otherwise sleep, in slices of about 1 ms, and never during `update()`,
`draw()` or an event. STRATA runs four of `Storage`'s jobs on it (app/storage.hpp, "The background
job"): a project load, ADD STARTERS, a take's write and PREP's WRITE. The rest stay a slice per
`service()` pass.

- **Why these four.** They are the long ones a person waits through. The load gains most: it reads
  each file with `files::load` and yields until the callback, so Enaga's main loop keeps the screen
  and the keys live while the card works, where `read_all` held them for each 130 KiB bank. PREP's
  WRITE renders its 512 KiB parts 8,192 frames at a time. The take and the starters were already
  short steps; they move for the same shape of code and to run in the main loop's idle time.
- **Why not the rest.** A save writes with `files::save` (the .TMP-then-replace that a pulled card
  relies on), which is blocking whichever context calls it, and its protocol with the ring is the
  most tested code in the file. Sample loads are a chain of jobs with the epoch handshake between
  them. Neither gains enough to be worth the risk now.
- **The ring protocol is kept per file.** The load's job puts a file into RAM only after
  `job_quiet()` has seen the command ring and the backlog empty, with no yield between: the same
  guarantee the passes gave ("Saving must not read a torn step", app/storage.hpp).
- **Ending one.** `on_card` abandons it by changing `job_`; the job notices at its next yield. A
  read in flight is waited for first, because `file_` is Enaga's until its callback, and
  `service()` starts nothing while `worker::running()`. When the app stops, the yield returns
  false: the job returns at once, closes a file it was writing (removing PREP's half), and leaves
  a load as `Job::load`, so `save_for_shutdown` writes nothing over the card.
- **Host tests.** Enaga's own PC host runs a job to its end inside `start()`, which would hide every
  interleaving. `tests/fakehost.cpp` runs it on a thread handed control by hand: the rig calls
  `worker_slice()` after each pass, every yield gives way, and `worker_wind_up()` is an app
  stopping.

## LOADING and SAVING banners

A project load or save holds the main loop for a moment, and on the unit it can cost the audio a
block or so: a click (BENCH counts about three overruns at each case's save or load). Roland
(2026-12-10): a load or save may block, as long as the screen makes it plain that nothing else is
going on. So while one is asked for or running, the screen's body is a lit band with `LOADING`,
`SAVING` or `AUTOSAVING` in it and a bar of the job's progress; the top line, the tabs and the
meter stay.

- **Which jobs.** `Storage::banner_text()`: a project save (the collect a SAVE AS or a SAVE of a
  collected project runs first counts as part of it), an autosave, a project load and a new
  project (NEW PROJECT, LOAD DEMO, BENCH's cases). Not the kit library, sample loads, rename,
  delete, ADD STARTERS or ADD SAMPLES: they are short or run as the background job with the
  screen live. One asked for while another job runs (a SAVE during the samples an open loads)
  says nothing until that job ends, as before; with no card it waits for one without a banner.
- **Drawn first.** `Storage::hold_start` holds the start of a banner's job; `App::service_banner`
  sets it each sweep until a frame has drawn that banner. Enaga sends a frame to the display by
  DMA as `draw()` returns, so the job that then holds the main loop holds it with the banner
  showing: one frame of waiting, 50 ms at most. `Storage::banner_serial()` moves at each job's
  end, so a second save right after one needs a frame of its own.
- **Not stuck.** The hold lets go after `kBannerWaitMs` (150 ms) without a frame, so code that
  never draws (a host test) still saves; Storage's own tests leave the hold off.
- **Input is not locked.** Keys still work under the banner: locking them would make a banner
  that stayed up for any reason a dead unit.

## L2 HOLD (taken out, 2026-12-10)

L2 HOLD froze the C674x's L2 cache (L2CFG's L2CC) while STRATA's main context ran, so that the
draw and the main loop's passes stopped evicting the audio path; through the unit model it took
2-3 points off the mean (docs/BUDGET.md, "L2 HOLD"). It was in the app from #366 to #367 and is
out of it: on the unit (cl6x, Enaga 0.6.0) a build that started in APP stopped the audio within a
second, until a power cycle, and DRAW alone did the same about 6 s after it was picked; the same
build that never wrote L2CFG played on. Neither the emulator nor the unit model has anything of
what broke. Its code is in git (`app/l2hold.hpp`, `app/l2reg.cpp`, `tests/test_l2hold.cpp` at
87b2e3d) for whoever comes back to it, and what to know first:

- **Find the cause on the unit before freezing anything again.** Unknown which part breaks the
  audio: the freeze itself (Enaga's interrupt code and its cache operations on the audio buffers
  around `audio()` ran frozen in APP and DRAW), the L2CFG write (L2MODE written back unchanged,
  then read back), or what a frozen L2 does to the DDR traffic the EDMA serving McASP needs. The
  first experiment is a build that writes L2CFG once, unchanged, and never freezes. Whatever is
  found goes to Enaga upstream first: Enaga owns the caches.
- **Not a setting.** Any mode reachable from SETUP was a trap that only a power cycle undid, so
  no mode came back as a user setting; a test build has to carry it.
- **Freezing the rings instead.** Freezing L2 around the delays', the reverbs' and REPEAT's ring
  calls in the audio path (RING) took 3-10 points off the peaks through the unit model; it froze
  inside the audio interrupt, so it is parked with the rest (docs/BUDGET.md, "The factory demo").
