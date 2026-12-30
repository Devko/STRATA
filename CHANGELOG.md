# Changelog

All notable changes to STRATA. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and versions follow [Semantic Versioning](https://semver.org/). Before 1.0, any release may change
the project file format or the controls.

## [Unreleased]

## [0.11.0] - 2026-12-30

STRATA 0.11.0 on **Enaga 1.0.0**, Enaga's first stable release (#383): the same STRATA as 0.10.0,
built for the new firmware. Updating needs Enaga 1.0.0 first. Release notes:
[docs/release/v0.11.0.md](docs/release/v0.11.0.md).

### Upgrading from 0.10.0

- **Install Enaga 1.0.0 first.** 0.11.0 does not start on Enaga 0.6.0, whose loader refuses
  an app built for 1.0.0. Enaga 1.0.0 runs 0.9.0 to 0.10.0 too, so going back to 0.10.0 is
  copying its `APP.ENA` back, with no firmware change.
- **The same files and the same sound.** Projects and kits open in 0.11.0, 0.10.0, 0.9.1 and
  0.9.0 alike.

### Known limits

- Tested on one SmplTrek, with the cl6x build. Not yet measured on the unit on Enaga 1.0.0, and STRATA's unit model has not been brought to its emulator yet, so this release has no load prediction for the unit. The Enaga 1.0.0 checks
  (N1-N13) and the walkthrough items since 0.9.1 (W151-W154) have not been ticked on the unit yet.

### Changed

- **Built for Enaga 1.0.0**, Enaga's first stable release. This STRATA needs
  `enaga-v1.0.0-smpltrek.zip` from Enaga's release first; it does not start on 0.6.0. STRATA
  0.10.0 and older 0.9.x builds also run on 1.0.0. Projects, kits and the sound are unchanged.

## [0.10.0] - 2026-12-11

STRATA 0.10.0 on the same **Enaga 0.6.0** (#372 to #379): less load on the unit, and the clicks
at section starts and on a bar's first step gone. Updating from 0.9.x is the app alone. Release
notes: [GitHub's v0.10.0 release](https://github.com/Devko/STRATA/releases/tag/v0.10.0).

### Upgrading from 0.9.1

- **The same firmware and the same files.** Replace `/ENAGA/APPS/STRATA/APP.ENA`; Enaga 0.6.0
  stays. Projects and kits open in 0.10.0, 0.9.1 and 0.9.0 alike, and you can go back and forth.
- **The sound is the same.** Every change in this release does the same work in less time.

### Known limits

- Tested on one SmplTrek, with the cl6x build. Not yet measured on the unit itself: under STRATA's unit model, BENCH's five cases peak at 53-85% with means of 27-41%, and the factory demo has no block over 90%. The walkthrough items for this
  release (W151-W154) have not been ticked on the unit yet.

### Changed

- **Stereo filters cost less.** A wide track's insert filter and the drum bus's high-pass run both
  sides in one pass. What plays is the same.
- **Less load on the unit, about 1 to 4 points.** The code an audio block runs is laid out so that
  it spreads evenly over the unit's cache instead of piling up in a few places, where parts of it
  pushed each other out in every block. What plays is the same.
- **The VA and WAVE voices' control step builds with TI's compiler**, as their sample loops
  already did, for less CPU on the unit. What plays is the same.
- SLAP's restart after a tail is cheaper: the reads that skip the let-go line's old echoes stop once
  the echo time has been written again, not after the whole 0.66 s line. The sound is the same.
- **The live screens draw a long line with no 64-bit divide**, and walk only the part of it on
  the screen. The pixels are the same; PERFORM draws in 0.57 ms where it took 0.60 (emulator).

### Fixed

- **A click at a section start with EVOLVE on.** A pattern switch put every evolving track back to
  HOME and took the new pattern's HOME in one audio block, which ran out of time on the unit where
  a chained song changed sections (CENDRE, bar 9). The tracks now take their turn in the blocks
  after the switch, one a block; what plays is the same.
- **A click on a bar's first step, above all at a section start.** The code a bar's first step runs
  is read into the unit's cache over the blocks before the bar, for the machines the project
  uses, instead of all coming from memory in that one block. What plays is the same.

## [0.9.1] - 2026-12-10

STRATA 0.9.1 on the same **Enaga 0.6.0** (#366 to #369): the clicks 0.9.0 made on the unit are
gone, with a LOADING / SAVING banner and CHAIN following the song. Updating from 0.9.0 is the app
alone. Release notes: [GitHub's v0.9.1 release](https://github.com/Devko/STRATA/releases/tag/v0.9.1).

### Upgrading from 0.9.0

- **The same firmware and the same files.** Replace `/ENAGA/APPS/STRATA/APP.ENA`; Enaga 0.6.0
  stays. Projects and kits open in 0.9.1 and 0.9.0 alike, and you can go back and forth.
- **The sound is the same**, but for the send effects' tails: HALL, LONG and the classic reverb
  keep their lines in 16 bits, more than 50 dB under the effect (Changed).

### Known limits

- Tested on one SmplTrek, with the cl6x build. On the unit, BENCH's five cases peaked at 66-79% with means of 27-32% and no block out of time, and the factory demo played five minutes without a click. The walkthrough items for this
  release (W145-W150) have not been ticked on the unit yet.

### Fixed

- **The clicks on the unit.** 0.9.0 ran out of time in some audio blocks on the SmplTrek (BENCH:
  3 overruns on the ambient case, 9 on GEN ALL; about 10 a minute in the factory demo), each one
  a click. The changes below take the mean load from 41-52% to 27-32% and the peaks from 77-108%
  to 66-79% on BENCH, with no overruns in any case and none in five minutes of the factory demo.

### Added

- **CHAIN follows the song.** While the chain plays, CHAIN's cursor sits on the playing entry and
  the lane scrolls with it (`FOLLOW` on the header). UP, DOWN or any edit holds the cursor where
  you put it; the next PLAY or STOP follows again.
- A banner over the screen while a project loads or saves: `LOADING` (an open, a reload, NEW
  PROJECT, LOAD DEMO, NEXT, the start's project), `SAVING` (SAVE and SAVE AS, its collect
  included) or `AUTOSAVING` (a stop), with how far the job has got. The job starts once the
  banner is on the display, so the click a load or save can cause on the unit comes with it
  showing (docs/DESIGN_NOTES.md, "LOADING and SAVING banners").

### Changed

- The main loop sweeps its services, notices and LEDs on the passes after an input or an engine
  event and otherwise every 4 ms, instead of after every audio block: about a third of the code
  per pass on the beat (docs/BUDGET.md, "The main loop"). The playhead and other changes the
  audio side makes on its own show at most 4 ms later.
- The send effects keep their delay lines in 16 bits: HALL, LONG and the classic reverb stream
  half the bytes through the cache each block, and init takes 2.56 MiB less memory. The error is
  over 50 dB under the effect. SLAP no longer clears its line after a tail; it ignores what is
  left in it until written again (docs/BUDGET.md, "The sends' lines in 16 bits").
- GEN and GEN ALL write their part in the main loop, on a copy of the pattern, and the audio side
  takes it in the block it landed in before; the same part, the same undo level. A step tap, a
  recorded hit, a lock written (motion recording included), MUTATE, a Euclid rhythm, undo, redo
  and GEN no longer make every track's sound prepare again in their block, and a knob's turn prepares only
  its own track again. A GEN ALL press's block drops from about 110% to 65% of a block under the
  unit model, a one-track GEN's from 65-100% to 50-70% (docs/BUDGET.md, "GEN off the audio
  path").
- The presses of a performance no longer make every track's sound prepare again in their block:
  notes from the pads, KEYS and MIDI IN, mutes and mute slots, fills, scenes, the morph, macros,
  the performance mixer, throws, repeats, a queued pattern or launch, a fader, ENERGY and
  TRANSPOSE. The sound is the same, sample for sample.
- Neither do PLAY, STOP, a tempo change, range and pattern edits, the sends' and master's settings
  or the line input; a sound preset, an arp preset or a track's kit setting (CHOKE, chorus, WID,
  SLAP, LFO trigger, mod slots, SLC) prepares only its own track again. The sound is the same,
  sample for sample.

## [0.9.0] - 2026-12-09

STRATA on **Enaga 0.6.0** (#341 to #362): the engine review's fixes and sound picks, eleven
signature sounds and new pages on every synth machine, the PERF lane, BENCH and CLICKS, slow jobs
in the background, the sample pack from Enaga's Apps page and profiling on the unit. **Every
update to 0.9.0 installs Enaga 0.6.0 first**: 0.9.0 does not run on 0.5.0, and 0.8.0 does not run
on 0.6.0.
Release notes: [GitHub's v0.9.0 release](https://github.com/Devko/STRATA/releases/tag/v0.9.0).

### Upgrading from 0.8.0

- **New firmware: Enaga 0.6.0.** Install `enaga-v0.6.0-smpltrek.zip` from Enaga's release first
  (docs/INSTALL.md, step 1), then replace `/ENAGA/APPS/STRATA/APP.ENA`. To go back to 0.8.0,
  install Enaga 0.5.0 again with it.
- **Your projects open, and some of them sound different.** Nothing is converted on the card
  until a project is saved. KNK and the master's push are moved on load so that kicks and
  loudness stay where they were, and the new parameters load at the setting that sounds as
  before. What changes is listed under Changed and Fixed: HALL rings fuller and its level no
  longer depends on SIZ, the classic delay's repeats lose their lows (LCT 120 Hz), the chorus is
  a BBD ensemble, CMP really compresses (about 1 dB on the factory beat), DRV and SAT are cleaner
  when quiet and warmer when hot, and the fixed clicks and DC are gone.
- **Going back to 0.8.0 is lossy.** A project saved by 0.9.0 opens in 0.8.0 with half its KICK
  knock and a quieter master, without its PERF lane moves and without SAT, ACC, DRF, SFM, RT4,
  DC4, INT, AIR and BND; saving it there keeps it that way. Copy `/ENAGA/DATA/STRATA` off the
  card before updating if you may go back.

### Known limits

- Tested on one SmplTrek, with the cl6x build. The unit read 15-28% on A01 with a build from after 0.5.0, on older firmware. The walkthrough items for this
  release (W134-W144) have not been checked on the unit yet; the emulator models neither caches
  nor USB.
- **Enaga 0.6.0 exactly.** Enaga 0.6.0 raised its app ABI: 0.9.0 does not run on 0.5.0 or older,
  and 0.8.0 or older does not run on 0.6.0.
- The PERF lane is written on a computer (the showcase generators); the unit plays it but cannot
  edit it yet.

### Added

- **CLICKS on SETUP.** Beside `OK TWICE: BENCH`, the blocks that ran out of time since PLAY, each
  one heard as a click (Enaga 0.6.0 counts them). It lights when it is not 0; PLAY starts it
  over, as it does MAX.
- **BENCH counts clicks too.** `BENCH.TXT` has an `OVER` column after `GUARD`: the overruns
  during each case. The log line ends `o<count>`.
- **The sample pack from Enaga's Apps page.** Installing STRATA from the Apps page also puts the
  sample pack on the card, in STRATA's own folder, and **ADD SAMPLES** in the PROJECTS file menu
  (hold OK) copies it into `/SAMPLES/STRATA`, where the sample browser finds it. A file already
  there at its full size is left as it is. With ADD STARTERS, an Apps page install has all the
  starter content but the quick start. A card made with the card builder needs neither.
- **The PERF lane: performance moves that play themselves.** A project can hold timed moves inside
  its chain's sections: a performance effect riding up, ENERGY climbing, MORPH and macro rides,
  FILL and beat repeat held for a number of steps, LIVE RND, a mute state. The chain plays them on
  their steps and says each one (`LANE ECHO RISER 127`); your hands win until the next move on the
  same control. Written on a computer for now: the showcase generators put their arrangement
  moves into it, so the projects play on the unit as their renders do. Saved as a new optional
  part of PROJECT.BIN; a project without moves is the same file as before, and an older build
  plays the project without them.
- **Profiling on the unit** (`tools/profile_unit.sh`, on the PC, Enaga 0.6.0). Samples where
  the SmplTrek's CPU spends its time over USB for 8 seconds and writes a table by function, with
  the time asleep, in Enaga and in STRATA, the unit's load peak and the overruns meanwhile.
  `--send` runs the build from RAM first. It checks that the unit runs the build it names.
- **BENCH on SETUP.** OK twice plays five fixed cases from the factory demo (the beat, PEAK, PAD,
  the beat into LONG and HALL, and GEN ALL), measures every audio block of each and writes peak,
  mean and p99 per case to `/ENAGA/DATA/STRATA/BENCH.TXT`, then opens your project again. D sets
  the bars measured per case (8 to start); CLR stops a run. For comparing one card's load with
  the next, and the unit with the emulator.
- **The Ableton importer writes zones** (`tools/midi_import/als2strata.py`, on the PC). A `hits`
  track's one-shots and a `blocks` track's loops become one WAV each in
  `/SAMPLES/<PROJECT>/<TRACK>/` and the track's zone list, in the order the trigs' notes already
  pick: each hit at its own length, mono when its source is, MODE ONE; each block MODE BAR of its
  bar count in CHK group 1, so it follows a tempo change on the unit. Where the set falls silent
  after a block, a trig on a short silent zone ends the loop. `--merged` writes the one WAV of
  equal slices as before, for an A/B against older renders.
- **Signature sounds in SOUNDS** (11 presets). VA MONO: ACIDLD (modern acid lead, held open),
  LADDER (a Minimoog-style rolling bass), DRKRSE (a dark reese), DARKLD (the melodic techno lead).
  VA POLY: SUPRPL (a wide detuned pluck), BIGSTB (the peak-time rave stab), SOFTPD (a soft
  melodic-house pad), DEEPKY (detuned keys). WAVE POLY: GLASPL (a glassy pluck), AIRPAD (an airy
  PWM pad). FM4: AIRKEY (airy chord keys). Each is fitted to Afterlife-style reference one-shots
  and plays about as loud as the rest of its list. Existing sounds and projects are unchanged.
- **SAT and ACC on the synth tracks.** SAT (SRC, knob D, on VA MONO, VA POLY, WAVE MONO and WAVE
  POLY) drives the sound after the voice's filter, for the bite of a stab or a lead. ACC (AMP,
  knob B, on VA MONO and WAVE MONO) is the acid box's accent sweep: accented notes swell the
  filter, and a run of accents climbs higher each time. Both are 0 in every existing project.
- **DRF, analog drift on the VAs.** A new EDIT page, ANLG, on VA MONO and VA POLY: DRF lets
  each oscillator's pitch wander slowly by a few cents, and on VA POLY gives each voice its own
  cutoff, as an old polysynth's voice cards did. A held chord breathes and detuned saws beat
  unevenly. Each note starts its wander from the same place, so a pattern repeats exactly. The
  SOUNDS presets and the factory bass and chord set it; existing projects load it off.
- **SFM, FM from the sub on WAVE POLY** (AMP, knob B): a triangle an octave under each voice
  frequency-modulates the wavetable, for weight and growl an octave down rather than more top.
  New SOUNDS for WAVE POLY: GRLSTB, a dark stab built on it, and DRKPAD, a dark pad drifting
  through the vowel table.
- **RT4 and DC4 on FM4** (OPS, knobs C and D): operator 4's own ratio, among twelve including the
  inharmonic 1.41 and 5, 9 and 11, and its own index decay, up to 32 times faster than the rest.
  The DX electric piano's tine and a tubular bell's clang, which one shared envelope could not
  make. New SOUNDS DXEP and TUBBEL. Existing projects load both at 0, the machine as it was.
- **INT on GRAIN** (OSC, knob C): where PSP's octave shimmer goes. UP is the octave up it always
  was; DOWN, BOTH, and DARK, a fourth under the note and an octave down in turn, make a cloud
  that sinks instead of shining. New GRN sound UNDER. Existing projects load it UP.
- **Stereo files in stereo on SAMPLE.** With the track's WID up, a stereo file plays its own two
  channels, the side scaled by WID (127 is the file as recorded, 0 the mono sum), through a stereo
  insert chain; its middle is the mono track's. A mono file or a streamed one is widened in the
  chain as before. A kit with WID up on a stereo SAMPLE track plays the file's channels where it
  widened the highs.
- **AIR on HAT** (a page of its own after CYM): moves NOI's noise from in front of the band-pass
  to behind it, so a noisy hat hisses over the metal instead of whistling at TON's pitch. New HAT
  sounds AIRY and AIROPN. Existing projects load it at 0, the hat as it was.
- **BND on SNARE's CLAP page** (knob D): opens the clap's noise band, which SNP narrows into a
  honk, towards a wide crack at the same level. Clap mode only. New SNR sound CRACK. Existing
  projects load it at 0.

### Changed

- **Built for Enaga 0.6.0.** Enaga 0.6.0 refuses apps built for 0.5.0, so this STRATA needs
  `enaga-v0.6.0-smpltrek.zip` from Enaga's release first, and STRATA 0.8.0 does not start on
  0.6.0. Projects and kits are unchanged. Drum and synth voices with no sustain now end once they
  have faded below -80 dB instead of idling on, which frees them a little sooner; the sound is
  the same.
- **The top line's load is an average** over about a third of a second (Enaga 0.6.0's), so it
  can be read; a single block's figure changed 750 times a second. SETUP's MAX still holds the
  highest single block.
- **The CPU guard also answers a click.** An overrun raises it a level at once, as one block at
  90% does, even when the load figure did not show it.
- **Project loads, ADD STARTERS, takes and PREP's WRITE run in the background.** They use Enaga
  0.6.0's background job, which works while the main loop would otherwise wait. A project opens
  with the screen and the keys live between its files, where each bank read held them for a
  moment, and PREP's WRITE renders a long window in short pieces. Switching to another app
  during one of them stops it cleanly: a half-written PREP file is removed, and a half-loaded
  project is not autosaved over the card.
- **The techno kicks' tails are in key.** TECHNO (the factory kick), MINIM, WHOUSE and FAT start
  higher (TUN 68, 68, 66, 67), so their pitch falls onto G1, the fifth of C, where it ended
  between E1 and F1. New SOUNDS on MNO, SUBRSE (REESE's saws an octave up over a steady sub at
  the note: the fundamental no longer drops out), and on WMN, REESE. FM4 EPIANO keeps a little
  index after the strike (ISU 15), so the tine still rings at a second. A saved project keeps its
  sounds.
- **WAVE builds every table in the background.** Once a WAVE track's own tables are ready the
  rest of the library follows, a little each pass, and stays: a TBL lock, a scene or an LFO on TBL
  no longer plays the sub alone while a table builds. 1.25 MiB more memory; nothing in a project
  with no WAVE track.
- **KICK's knock reaches twice as far.** KNK at the top now starts the knock about five octaves
  over the body (near 1.5 kHz on a 49 Hz kick), where sample-library techno kicks put their
  pitched click; the techno presets that use it hit harder in the 1-2 kHz range. A project, user
  sound, scene or lock saved before this opens with KNK at half its old value, which is the same
  knock, so existing kicks sound as they did and have room to go further.
- **HALL damping darkens like a real room.** DMP shortens the highs and leaves the body ringing
  for the whole DEC, and darkens the first reflections as much as the tail: at DMP 104 a 4 s hall
  rang 1 s at 1 kHz and now rings 2.6 s, with its highs as dark as before. A dark hall stays full
  instead of turning to a low rumble, at about the same loudness. SIZ no longer changes the
  level: a large hall was up to 7 dB quieter than a small one at the same DEC. Existing halls keep
  their settings and sound fuller; one at SIZ 0 is about 5 dB quieter, one at SIZ 120 about
  1.5 dB louder.
- **The classic delay's repeats lose their lows.** ROUTE's LCT, until now only for the LONG
  delay, cuts the lows in the classic delay's feedback too, so its repeats thin out pass by pass
  as they darken instead of piling up under the kick. TON and LCT shape the first echo as well
  (it used to be unfiltered). LCT's default, 120 Hz, applies to existing projects.
- **The chorus is a BBD ensemble**, after the Juno-60's: the two sides sweep in opposite
  directions at an even speed between 1.7 ms and up to 9 ms, and the top end is soft. The detune
  holds steady instead of wobbling (half the pitch movement at the same DEP) and the width is
  wider. RAT and DEP keep their ranges; DEP 64 at 0.5 Hz is the Juno's chorus I.
- **CMP compresses.** The master's glue compressor listened to the block's peak against -6 dB
  and moved a mix by 0.07 dB. It is now a bus compressor on the mix's average level: the knob
  lowers the threshold (-12 to -22 dB) and raises the ratio (to 4:1) together, over a soft knee,
  10 ms attack, 250 ms release, with makeup. The factory 38 takes about 1 dB on the beat.
- **CLP's ceiling is full scale.** CLP brought its drive back down after the curve, so a harder
  CLP lowered the ceiling (-3 dB at LUD 127) and the limiter had nothing to catch. CLP now adds
  its drive and the peaks round off just under full scale; LUD's curve sets PSH lower for the
  same loudness, with 1.5 to 2.8 dB more punch between the peaks and the average. A project saved
  before opens with its master moved to keep its loudness: on the LUD curve, the same position;
  off it, PSH less CLP's drive.
- **DRV and SAT warm up with the level.** The insert chain's drive was a different gain on each
  half of the wave, which put the same even harmonics (-22 dB) on a whisper as on a full-level
  hit. It is now a clip biased off zero, as a tube stage is: a quiet sound comes through nearly
  clean (-37 dB), a loud or hard-driven one gets warmer (-20 dB). Light settings keep their
  level; a hot signal driven hard comes out a dB or so quieter. The drum bus's DRV is unchanged.

### Fixed

- **VA hard sync left a DC offset.** A synced OSC 2 restarts part way through its cycle, so its
  mean was off zero (a saw synced at 1.49 times OSC 1 sat 0.17 of its level below it), which
  thumped at each note's ends. The voice takes the known offset out.
- **Synth tracks carried DC from their own clips.** VA DRV and VA MONO's saturating filter tilt
  an asymmetric wave off zero (up to -25 dB of its level on a square), and with SAT at 0 nothing
  removed it. A VA or WAVE track's chain runs its 8 Hz DC blocker with SAT at 0 too.
- **SAMPLE clicked where a window is cut inside its file.** A one-shot cut by LEN, a slice or a
  zone's END stopped on whatever value it had reached, a loop jumped from its end to its start,
  and a reversed cut started on a step. A cut end fades over 1.3 ms, a loop's seam crossfades into
  the frames before its start (up to 10 ms), and a reversed cut start fades in over 0.33 ms. A
  forward start, a loop under 11 ms and a whole file play as they did.
- **KICK's choke let a held hit come back.** With HLD up (HEAVY, FAT), a hit cut by CHK returned
  at full level when the choke's fade ended and rang under the next hit until HLD ran out. A
  choke cuts it for good, so HEAVY and FAT stop at the next beat as their descriptions say.
- **KICK rolls landed late under a slow CHK.** A hit taking over a voice that CHK was still
  fading waited for the fade, up to 60 ms at CHK 1, so a fast ratchet played unevenly. Every hit
  lands on its step.
- **A VA POLY chord in unison lost its root.** With WID in the unison half, each note takes two
  voices, and a four-note chord dropped its bottom note (Fm9 played as Ab Eb G). The bottom notes
  are the ones that stay.
- **VA MONO's resonance gave way early at low cutoffs.** The filter's saturation squashed a
  resonance at 300 Hz three times harder than one at 5 kHz, so acid lines in the bass register
  lost their squelch first. It gives way at the same level at every cutoff; ACID and ACIDSQ come
  out about 1 dB louder.
- **An LFO or MOD slot on a WAVE track's POS stepped.** A slow sweep moved through the frames in
  small steps, heard as grit on bright tables (SYN, DGT, FLD). It glides.
- **FM4 clicked on a note struck again while it rang.** A repeated note or a common tone held
  across legato chords snapped its brightness to nothing for an instant. The tone carries on.
- **FM4's level zippered under an LFO.** LVL moved by the track LFO, a scene or a turn stepped
  once a block. It ramps.
- **FM4 with DET sat sharp on algorithms 5 to 8**, up to 12.5 cents at full DET. The detune
  spreads either side of the note.
- **FM4 folded over on algorithms 2 to 7 at high IDX.** From C4 up, the pairs and branched chains
  at IDX 100 and more made inharmonic tones as loud as the note. They stay clean; GLASS on C6 and
  HORN on C5 and C6 are a little darker.
- **GRAIN clicked when retriggered at ATK 0.** Grains still sounding from the last note jumped
  back to full level (STUTTR, CHOPS, GLITCH on every step). They play out where they were.
- **GRAIN left holes in a held cloud under the CPU guard.** With fewer grains allowed, they
  bunched together with gaps between, down to near silence at the guard's last level. The cloud
  thins evenly.
- **The PERF lane lost its place after a STOP and PLAY in a section's later pass.** The chain
  goes on from the pass it was on, but the lane started the section's moves again from its first
  pass, so a FILL on the section's last bar never came and the first pass's moves played twice.
  The same after a song position from an outside sequencer, and after an entry was added or
  removed in front of the playing one. The moves stay on their steps in all three.
- **The PERF lane played on with the chain off after ARR REC.** Starting a take left the lane's
  FILL or REPEAT held, and ARR UNDO, which gives the old chain back switched off, let that chain's
  moves play over the jam. Both now stop the lane with the chain, as CHAIN off does.
- **A restart kept the PERF lane's FILL or REPEAT on.** FUNC + PLAY while a move held FILL or
  beat repeat left it held until the clock came back round to where the hold was due to end,
  which deep into a song is minutes. The hold ends with the restart, and the move plays again on
  its step.
- **PERF lane moves on one step reached the screen only in part.** When an FX move shared its
  step with another move, VALUE kept turning the effect picked before, and a LIVE RND move
  sharing a step left the RND unit on screen unchanged. Every move on a step reaches the screen.
- **A project opened with its chain on skipped its first section's fields.** When the saved
  pattern was the chain's first entry, that entry's MUT, SCN, MRP, NRG, TRN and BPM first applied
  when the chain came round again. They apply on the first PLAY.
- **A zone track played the wrong zone for a note outside the key.** The project's key folded
  the trig's note into the scale (and TRANSPOSE moved it) as on a melodic track, so in A# minor
  E4 played zone 4 instead of zone 5. A zone track's note picks the zone, as a sliced track's
  picks the slice, and is left as written.
- **RESAMPLE's take picture while a take is armed or recording.** Turning the length knob during
  a take, onto FREE in particular, made the screen read a length past the end of the four bar
  choices. The picture keeps the length the take was armed with.

## [0.8.0] - 2026-12-04

STRATA on **Enaga 0.5.0** (#332 to #337): every track to its own USB output while a computer
records, the starter projects inside the app, and the files for Enaga's Apps page. **Every update
to 0.8.0 installs Enaga 0.5.0 first**: 0.8.0 does not run on 0.4.0.
Release notes: [GitHub's v0.8.0 release](https://github.com/Devko/STRATA/releases/tag/v0.8.0).

### Upgrading from 0.7.1

- **New firmware: Enaga 0.5.0.** Install `enaga-v0.5.0-smpltrek.zip` from Enaga's release first
  (docs/INSTALL.md, step 1), then replace `/ENAGA/APPS/STRATA/APP.ENA`. To go back to 0.7.1,
  install Enaga 0.4.0 again with it.
- **Nothing in the files changed.** Projects and kits open and sound as they did, in 0.8.0 and
  back in 0.7.1.

### Known limits

- Tested on one SmplTrek, with the cl6x build. The unit read 15-28% on A01 with a build from after 0.5.0; 0.8.0 itself has not been read on the unit yet. USB OUT 1-8 (W132), ADD
  STARTERS (W133) and 0.7.1's HALL fix (W131) have not been checked on the unit yet; the emulator
  models neither caches nor USB.
- **Enaga 0.5.0 exactly.** 0.8.0 checks the firmware's host table and does not run on 0.4.0 or
  older.

### Added

- **Every track over USB.** While a computer records the unit's Multitrack device (18 channels,
  Enaga 0.5.0 at USB SPEED HIGH), each track also goes to its own output, track 1 to Out 1 and so
  on: what it adds to the mix after its inserts, fader, pan and mute, before the drum bus and the
  master. The delay, reverb and chorus stay on Main with the full mix. The screen says
  `USB OUT 1-8 ON` and `USB OUT 1-8 OFF` as the recording starts and stops; with nothing
  recording, nothing is sent.
- **Ready for Enaga's Apps page.** The repository describes STRATA for the page that lists Enaga
  apps (`enaga-app.json`), and each release carries `STRATA.ENA`, the same app as in the zip,
  which the page installs or runs straight from the browser. The page lists a full release, not
  a pre-release.
- **The starter projects come with the app.** The Apps page installs the app alone, so the card
  builder's ten starter projects never reached a unit set up that way. STRATA carries them
  (about 33 KB in the app): hold OK on the PROJECTS page and pick ADD STARTERS to write them to
  the card. A starter already there is left as it is, edits and all. The sample pack stays on the
  card builder.

### Changed

- **Needs Enaga 0.5.0.** STRATA builds against Enaga 0.5.0, and a build from `main` refuses older
  firmware: install `enaga-v0.5.0-smpltrek.zip` first. 0.5.0 brings a faster USB drive, catches an
  app that hangs with interrupts off, and its compiler fixes a float-to-double conversion that
  could go wrong next to a branch. Recording or playing audio over high-speed USB costs Enaga about
  3 to 7% of the CPU while it runs; USB SPEED FULL avoids it.

## [0.7.1] - 2026-12-02

A bug fix release on 0.7.0 (#325 to #329): the HALL reverb's cost on the unit, the docs
brought up to 0.7.0, and the MIDI importer's check on songs with a duck. It runs on **Enaga 0.4.0**, as 0.7.0 does, so an update is the app alone.
Release notes: [GitHub's v0.7.1 release](https://github.com/Devko/STRATA/releases/tag/v0.7.1).

### Upgrading from 0.7.0

- **Same firmware: Enaga 0.4.0.** Replace `/ENAGA/APPS/STRATA/APP.ENA` and nothing else.
- **Nothing in the files changed.** Projects and kits open and sound as they did, in 0.7.1 and
  back in 0.7.0. HALL renders the same audio, bit for bit; only where its memory sits changed.

### Known limits

- Tested on one SmplTrek, with the cl6x build. The unit read 15-28% on A01 with a build from after 0.5.0; 0.7.1 itself has not been read on the unit yet. The HALL fix is worked out
  from a model of the unit's caches; it has not been measured on the unit yet (walkthrough W131),
  and the emulator models no caches, so its load figures do not show it.

### Fixed

- **HALL reverb's CPU cost on the unit.** Its eight delay lines sat 64 KiB apart, which put all
  eight in one set of the processor's cache, so switching send B to HALL cost about 40 points of
  load on the unit. They are spaced apart now; the sound is identical.
- **Docs brought up to 0.7.0.** README and OVERVIEW list what 0.7.0 added; MANUAL and CHEATSHEET
  name every machine's EDIT pages, the track menu's rows, CATCH, STEMS and CAPTURE in the menus,
  and the insert chain and master as they are. New screenshots: ENERGY, EDIT's MIX page, MIXER's
  CLIP and DRUMS; the track menu, the FUNC menu's SET part, TRANSPOSE, PERFORM with FUNC held and
  LAUNCH redrawn on the current factory kit, all from `tools/screenshots.sh`.
- **The MIDI importer refused songs with a duck** (`tools/midi_import`, on the PC). It set a
  track's duck and width but not the MIX page bytes a kit load fills from them, so its own check
  failed with `CHECK FAILED: params`. It fills them now, as a load does.

## [0.7.0] - 2026-12-01

Everything merged since 0.6.0 (#265 to #322). The techno sound work of 2026-11-29: new kick
pages (PNCH, TAIL, TAPS) and new kicks, SNARE's CLAP and HAT's CYM pages, the master's push,
soft clipper and mono lows, the drum bus (drive, boom, glue, OTT), the reverb duck and its
rumble stage, SLAP (each track's own echo), WID on every track, LFO SLOW, GENERATE's six types,
71 presets re-voiced against a sample library (A01's kit among them), the demo and starter
projects reworked on all of it, an offline kick pack on the card builder, and a MIDI and
Ableton importer for the PC. Then samples and songs: multi-sample zones, PREP (trim, normalize,
slices by hand, WRITE), AUTO REC and a FREE length on RESAMPLE, COLLECT on SAVE AS, a kit per
song section loaded ahead of its boundary, and the next song queued from PROJECTS. For playing
live: ENERGY on FUNC + VALUE on every screen, GEN ALL, TEMPO GUARD, KEYS in the scale, LOUD,
CATCH and STEMS, HAT's OPN and the demo's hats and acid line. The synthesis review: FM4's
modulator waves and ACC, PERC's noise layer, GRAIN in stereo, VA MONO's saturating filter,
FM4's velocity and clean feedback, the POLY filters following the keys, and EDIT's MIX page.
It runs on **Enaga 0.4.0**, as 0.5.0 and 0.6.0 did, so an update is the app alone. Release
notes: [GitHub's v0.7.0 release](https://github.com/Devko/STRATA/releases/tag/v0.7.0).

### Upgrading from 0.6.0

- **Same firmware: Enaga 0.4.0.** Replace `/ENAGA/APPS/STRATA/APP.ENA` and nothing else.
- **Your projects and kits open as they are, and sound as they did.** No file's version
  changed. New project settings went on the end of PROJECT.BIN's sections (the ten new mixer
  settings RDK, PSH, CLP, MNO, RDR, RLP, DRV, BOM, GLU and OTT on the mixer section, GENERATE's
  TYPE on EVOLVE's, a section's song kit on section 10, TEMPO GUARD and KEYS LAYOUT on the MIDI
  section); new kit data in new optional KIT.BIN sections (SLAP 17, LFO SLOW 18, zones 19) or on
  the end of one; the kick's PNCH, TAIL and TAPS, the snare's CLAP, the hat's CYM and OPN,
  PERC's NOIS and FM4's OPS page in page bytes every kit already stored, at values that read as
  off. A project from 0.6.0 opens with all of them off, x1, `PIANO`, `--` or on each machine's
  own type.
- **Bytes 0.6.0 ignored are cleared on opening.** 0.6.0 kept a synth's ASR, OSC and SCAN bytes
  on a track switched to KICK, SNARE, HAT, PERC or FM4, and those bytes are now PNCH, TAIL, TAPS,
  CLAP, CYM, NOIS and OPS; a WID left on a mono track (from a POLY machine swapped out) did
  nothing and now widens the track's highs. A kit saved by 0.6.0 or earlier opens with those
  pages and that WID at 0, as 0.6.0 played it. Scenes and locks are not cleared: a scene
  captured in 0.6.0 on such a track, or a lock on one of those slots, sets the new page when it
  plays. User sounds saved from such a track carry the old bytes too; load one, set the page to
  0 and save it again.
- **What new projects and loaded sounds get:** the re-voiced presets, the new factory kit (A01
  sounds different, with both hats on track 3, the rim on track 4 and an acid line on track 5)
  and the reworked demo apply to new tracks, NEW, LOAD DEMO and sounds loaded from SOUNDS, not
  to saved kits. Switching a track to WAVE MONO loads the new SWEEP.
- **Gestures moved:** ENERGY is FUNC + turn VALUE on every screen and VariSpeed PERFORM's FUNC +
  turn C; the FUNC menu has a DO part and a SET part; PROJECTS' RENAME and DELETE are on a held
  OK; CLR goes back on every sample screen. "Gestures that moved" below has the list. MIXER
  gains RUMBLE, CLIP and DRUMS before MST and EQ, and SLAP after WID 5-8; EDIT gains the new
  pages, and MIX as every machine's last page.
- **Opening 0.7.0's projects in 0.6.0** works and loses the new settings: no reverb duck,
  rumble stage, push, clipper, mono lows or drum bus; no SLAP; every LFO at x1; no PNCH, TAIL,
  TAPS, CLAP, CYM, OPN, NOIS or OPS; WID on a mono track does nothing; a zone track plays its
  first file, MAN slices play as AUTO, song kits and TEMPO GUARD are ignored; GENERATE on each
  machine's own type. A collected project plays its copies by their full path. A project built
  on the new presets or mixer stages (the new demo and starter projects among them) then sounds
  thinner and quieter, and **saving it in 0.6.0 drops those settings for good.**

### Known limits

- Tested on one SmplTrek, with the cl6x build. The unit read 15-28% on A01 with a build from after 0.5.0; 0.7.0 itself has not been read on the unit yet. The features of #265-#283 had
  a first pass on the unit (walkthrough W84-W95); those from #285 on (W96-W130) and what 0.6.0
  added have not been walked yet. Every other load figure comes from the emulator, which models
  no caches.
- **Enaga 0.4.0 exactly.** Enaga's loader checks only the ABI number, which 0.2.0, 0.3.0 and
  0.4.0 share, so 0.7.0 on older firmware loads and may misbehave.
- **Projects saved by 0.5.0 and later play their LFOs wrong on 0.4.0** and earlier (0.5.0's
  format decision C).
- The 12 POLY voices shared by VA POLY, WAVE POLY and FM4 (unison counts two a note) and the
  CPU guard's thresholds are provisional until the unit's readings; ENERGY, TRANSPOSE,
  VariSpeed, the performance mixer, the looper, LOCK and LIVE RND are not saved (a project opens
  at rest); CAPTURE is not undoable; the looper borrows RESAMPLE's buffer; streamed samples play
  forward only; a zone never streams; FREEZE is not saved; MIDI clock, SYNC, song position and
  USB MIDI are lightly tested.

### Added

- **FM4: ACC, accent to the tone.** The OPS page's second knob makes an accented note brighter
  as well as louder: its index rises with ACC, to twice its value at 127. At 0 an accent changes
  the level only. EPIANO, BASS, BLIP and DUBSTB come with ACC up. A project from before it opens
  with ACC at 0 and sounds as it did. No CPU cost.
- **FM4: modulator waves, the OPS page.** FM4's ninth EDIT page has WAV, the wave of the
  modulator pair: `SIN` (FM as it was), `SIN2` (hollow, odd harmonics), `HALF` (warm, even
  harmonics) and `DBL` (glassy). Three of the waves the classic 4-operator synths had beside
  the sine. No CPU cost. Three new sounds: REED, HORN and TINE. A project from before it opens
  on `SIN`.
- **PERC: a noise layer, the NOIS page.** PERC's seventh EDIT page has NSE (noise mix), NDC
  (the noise's own decay) and NCL (its colour, 400 Hz to 12 kHz): shakers, brushes and the
  stick's snap on a tom from the FM machine. NSE 0 is PERC as it was. Three new sounds: SHAKER,
  BRUSH, SNPTOM. Kits saved before this open with the page at 0 (the kit file is one byte
  longer, 1,615 bytes; older builds read it). A scene or a lock made on a PERC track that was
  once a synth, and a user sound saved from one, can carry old bytes into the page: set NSE to 0
  and save again.
- **STEMS.** A FUNC menu row under CATCH. OK records every track and the send returns to the
  card at once, for mixing on a computer: `/RECORD/STEMS_<n>.WAV` holds the eight tracks as 16
  channels of 16 bits (after each track's inserts, fader and pan; before the drum bus and the
  master), `/RECORD/STEMS_<n>_FX.WAV` the delay, reverb and chorus returns in stereo 16-bit.
  From a stopped transport the row starts the music too, and STOP ends the pass (`SAVED STEMS
  3`). `tools/split_stems.py` turns the 16-channel file into eight stereo WAVs. A JAM REC can
  run at the same time.
- **CATCH.** A FUNC menu row under ARR REC. With REC off, the pads, KEYS and MIDI IN are still
  stamped and kept; CATCH writes the last pass and the one before into the pattern, exactly as
  REC would have (QUANTIZE, micro-timing, LEN, chords, REC MODE), every track played at once, as
  one undo level (`CATCH T7 12 NOTES`). At most 96 notes a press. Nothing is saved: the notes
  are kept from PLAY until they are caught.
- **OPN: open hats from the step's length.** HAT's CYM page has a fourth knob, OPN. Above 0, a
  step longer than one step plays open with OPN as its decay, and the next hit on the track cuts
  it, so an open hat needs no locks. A roll's hits and ENERGY's ghosts stay closed. GENERATE's
  HATS on such a track writes the off-beat 8ths open. 0, the default and what an older kit
  loads as, plays every step as before.
- **AUTO REC.** On RESAMPLE with an input as the source, knob D sets a threshold (OFF, then -60
  to -6 dB). OK then waits for the input (`WAITING`) instead of a bar, with the transport stopped
  or running, and the take starts on the first sound over the threshold, keeping the 20 ms before
  it. A sets 1, 2, 4 or 8 bars, or FREE: until OK, 2 s of quiet or 30 s, with the quiet end cut.
  The meter marks the threshold, holds the last second's peak and keeps CLIP lit for 2 s (MIXER IN
  too), and `FLOOR` shows the input's noise before OK.
- **A shorter road to PREP** (the second review, 2026-11-30). Pushing STA's or LEN's knob on a
  SAMPLE track's SRC page opens PREP on its file. A take put on a SAMPLE track with RESAMPLE's
  OK opens PREP on the take, to trim its silence. RESAMPLE has a fifth length, **FREE**: OK
  starts the take at once, with the transport running or stopped, and OK again ends it.
- **A section kit's samples play from its first step.** A sample a song kit names that differs
  from the playing one loads during the section before, beside it, and plays from the boundary
  instead of after a silent gap. A file too long for RAM, a zone track or a file that does not
  fit beside the playing one still loads after the boundary. SAVE says `SAVING  K2 UNCHANGED`
  when the kit playing was edited since its section brought it: the save keeps the edit in the
  project's kit, and the song kit stays as stored.
- **The MIX page.** EDIT's last page, on every machine, holds the mixer's four settings as
  parameters: WID the width, CHO the chorus send, SLP the SLAP level and DCK the duck depth in
  percent. A turn there or on MIXER moves the same setting, and as parameters they can be locked
  on a step, stored in a scene and swept by a macro. Scenes saved before keep none of them.
- **Next song.** On PROJECTS, push A queues the project under the cursor as the next song
  (`NEXT FIRST`, shown on every screen). When the transport stops, at the end of a SONG chain or
  on STOP, it opens while the last song's delay and reverb ring out, and under the internal clock
  it starts from the top by itself once its samples are in. Under MIDI or SYNC clock it opens on
  the outside STOP and plays on the outside START. Push A on the queued one takes it off; unsaved
  edits take a second push (`A AGAIN: LOSE EDITS`).
- **A kit per section.** A chain entry's SECTION view has a third page, KIT, whose knob A picks
  one of eight song kits, K1-K8, or `--`. The song kits live in the project's folder
  (KIT_1.BIN … KIT_8.BIN) and show on the KIT browser's third page, where FUNC+DOWN stores the
  playing kit into one (after the project has been saved once). While the chain plays, the next
  entry's kit is read ahead and recalled on its first beat, before its scene and morph; a kit
  read too late recalls at once and shows `KIT LATE`, one that cannot be read shows
  `KIT K3 NOT READ` and the section plays on. A sample the kit needs that memory does not hold
  loads after the boundary. SAVE AS and rename carry the song kits. Saved as one byte per entry
  on the end of PROJECT.BIN's section 10, which older builds ignore.
- **TEMPO GUARD.** A FUNC menu row under PROG CHG OUT. On, a turn or a tap of VALUE where it
  would set the tempo leaves the tempo and shows it (`TEMPO GUARD 128.0`), so a brushed knob
  cannot move the BPM during a set; turn the row off to change the tempo. The nudge, VariSpeed,
  swing and a section's BPM still play. Off in a new project, saved with the project: one byte
  on the end of PROJECT.BIN's MIDI section, which older builds ignore and which reads as off in
  an older file.
- **LOUD.** MIXER's CLIP page, knob C (LUD): one knob that turns PSH, CLP, MNO and the drum
  bus's GLU together along one curve, from `OFF` (none of them) through `40` (the factory
  master) to `127`, about 6 LU louder than the factory with the peaks under -2 dB. A stage turned
  on its own page shows `OWN` until LUD is turned again. Nothing new in the file: the four
  bytes are the setting.
- **KEYS LAYOUT.** A FUNC menu row under TEMPO GUARD. `SCALE` turns KEYS's pads into the key:
  the lower pads are its degrees from the root, the upper pads the same an octave up, so no pad
  is out of key. On a chord track (VA POLY, WAVE POLY, FM4, MID) a lower pad plays its degree's
  triad and names it (`T7 A3 MIN`). `PIANO` in a new project; saved as one byte on the end of
  PROJECT.BIN's MIDI section, which older builds ignore and which reads as `PIANO` in an older
  file.
- **GEN ALL**, the FUNC menu's last row (FUNC+HOME, UP, OK): a new part on every unmuted track at
  once, each of its own GEN TYPE, with the track menu's DENSITY, RANGE, LEAP and WHAT. One undo
  level takes every track back; the menu stays open, so OK again is the next idea. LOAD DEMO is
  now two UPs from SAVE and CLEAR PATTERN three. GEN ALL writes the tracks as a band: the kicks
  first, then the bass (the MONO track with the most SUB) from C2 on the off-beats and off the
  kick's steps, then every other MONO track an octave or more above it in the bass's gaps.
- **Zones: multi-sample SAMPLE tracks.** A kit can hold up to 16 files on a SAMPLE track, each
  with START, END, LVL, TUN, MODE, CHK, GAIN and FLAGS, saved in a new optional KIT.BIN section
  (19); a kit without zones is the same file as before, and an older build plays a zone track's
  first file. The files load one after another into the track's memory, and the trig note picks
  one: C4 the first, C#4 the second, wrapping past the last. Each plays its START..END window at
  its LVL and GAIN, pitched by TUN; MODE ONE plays once, LOOP repeats until the step's LEN or a
  held pad ends it, BAR 1/2/4/8 repeats repitched to last that many bars at the tempo; zones
  sharing a CHK group cut each other. SLC reads `ZON` on a zone track and does nothing. GRAIN
  plays the first zone. A zone that cannot load (missing, NO ROOM) keeps the ones before it.
- **Zones on the unit.** In SAMPLES, FUNC + OK adds the file under the cursor as the track's next
  zone; OK on a zone track asks `OK AGAIN: REPLACE ALL`. The track menu's new **ZONES** row lists
  a SAMPLE track's zones and edits the one under the cursor: A START, B END (FUNC: a
  millisecond), C LVL (FUNC: GAIN), D TUN, push A MODE, push B CHK, push D another file for it,
  FUNC + UP/DOWN moves it, CLR twice removes it. The SRC file line reads `Z1/3 ...` and
  PROJECT's SMP line marks a zone track with a Z.
- **BAR zones keep to the bar lines.** A BAR zone starts where the song is in its 1, 2, 4 or 8
  bars, so its first frame lands on a bar line whichever step hits it, and a tempo change or a
  stop and start is put right at the next bar line.
- **Collect.** SAVE AS copies every file the kit plays (each track's file and every zone, from
  `/SAMPLES`, `/RECORD` or the SmplTrek's POOL) into the new project's `SAMPLES` folder and plays
  the copies, so the project folder carries its sound to a rename, another card or a PC. The
  originals stay where they were. The screen counts `COLLECT 3/11` and then says `SAVED 11
  SAMPLES`, `2 SAMPLES MISSING` or `CARD FULL: 3 LEFT OUT`. A SAVE of a collected project copies
  the files added since; an autosave copies nothing. Two files with one name become `KICK.WAV`
  and `KICK-2.WAV`. Rename takes the SAMPLES folder along, delete removes it, and a kit stored in
  the kit library keeps full paths. The mark is FLAGS bit 0 of the zone record, so an older build
  plays the copies by their full path while the project keeps its name. Push D on PROJECTS
  collects the open project without a new name (`NOTHING TO COLLECT` when all is there), and the
  sample browser's top level starts with `PROJECT`, the project's own folder. A collected file
  too long for RAM still streams.
- **PREP.** The track menu's PREP row (and push C on ZONES) trims and normalizes a SAMPLE
  track's file, or one zone, on the unit. A and B move START and END onto the nearest zero
  crossing, C zooms to x256, D sets GAIN; push A cuts the silence before a take, push B the tail
  after it, push C plays it, and push D normalizes START..END to -1 dBFS (again: GAIN back to 0).
  The file on the card is not changed: the trim and GAIN are kept in the kit. FUNC held shows
  PREP's own help page.
- **Slices by hand (PREP SLICE).** The right screen key on PREP shows where a SAMPLE track's file
  is sliced, and push D steps EVEN, AUTO and a new MAN, where you place the cuts: LEFT/RIGHT pick
  one, A moves it onto a zero crossing, push A onto the nearest hit, push C hears its slice, OK
  adds one where the track is playing (chop a loop while it plays) and CLR twice removes one. Up
  to 15 points, kept with the kit; SLC on SRC reads `MAN`. A file of another length drops them
  (`SLICES RESET`), and an older build plays the track as AUTO.
- **WRITE on PREP.** The last PREP page writes the prepped sample as a new file: OK twice renders
  START to END with GAIN into `NAME-E1.WAV` (then E2 ...) in the project's SAMPLES folder, or in
  /RECORD before the project is first saved, and the track plays it from its start at 0 dB. The
  original is never written over; slice points move with the trim.
- **An offline kick and drum pack for SAMPLE** ([docs/KICKPACK.md](docs/KICKPACK.md)).
  `tools/kick_designer` renders original kicks on a PC with a chain the unit could not afford
  (two-stage pitch sweep, 4x oversampled ADAA drive and clip, bell cut, convolution rumble with a
  look-ahead duck): KLNG, KTEC and KRMB in 12 keys, four kick tops, one-bar rumble loops at
  128/132/135 BPM in 12 keys, claps, hats and crashes, 83 WAVs. KLNG scores 3.5 against
  RY_UNDRWRLD_TECHNO_KICK_004. The card builder puts it on the card with the starter files
  (`/SAMPLES/STRATA/KICKPACK/`), so the starter sample pack is now 14.3 MB zipped.
- **Very slow LFOs.** Push WAV's knob on the LFO page for SLOW: X4 or X16 stretches the LFO's
  cycle, so a synced 8 bars becomes 32 or 128 bars and a free one can take over four minutes, for
  modulation over a whole arrangement. RAT shows the cycle it really runs. Saved in the kit; X1 in
  older projects.
- **Claps and cymbals get a page each.** SNARE's new **CLAP** page (EDIT's seventh, where the synths
  have ENV): BRS picks 2 to 5 bursts, HUM makes the gaps between them uneven so a clap sounds
  played, and VBR makes hard hits brighter and soft ones darker. HAT's new **CYM** page adds a
  second, high-passed band with its own long decay (TLV, TDC up to 6 s, THP), the ping-plus-tail
  that makes a ride or crash convincing. All at 0 is the old sound.
- **SLAP, a track's own echo.** MIXER's new SLAP page (after WID 5-8) gives the selected track an
  echo of its own, separate from the delay on send A: LVL, TIM (1/32 to 1/4 at the tempo), FBK
  and TON (a band-pass in the echo's loop, 200 Hz to 6 kHz, so each echo is thinner than the
  last). Push A turns it on and off, push B steps the time. It goes through the track's duck, pan,
  WID and sends, a bounce records it, and it rings out after the last note. Saved in the kit; off
  in older projects.
- **WID works on every track.** On a mono machine (the drums, VA and WAVE MONO, SAMPLE, GRAIN,
  STRING), MIXER's WID 1-4 / 5-8 now widens the track's highs: everything above about 150 Hz is
  copied 12 ms late, added to the left and taken from the right, so hats, claps, rides and stabs
  open up while the lows stay in the middle, and a mono sum is the track exactly as it was. POLY
  tracks keep their spread and unison. Off by default; a kit from 0.6.0 opens with WID at 0 on its
  mono tracks, where 0.6.0 ignored it.
- **GENERATE has six types.** The track menu's new **TYPE** row picks what GENERATE writes on
  the track: **KICK** (four on the floor, pickups), **SNARE** (two and four, ghost notes, a
  rising fill at the end of the part), **HATS** (off-beat 8ths, 16ths filled in, ratchets),
  **PERC** (a 3+3+2 figure off the beats), **MONO** (a line in the key with octave jumps, slides
  and accents) or **POLY** (chord stabs of the key through a short progression, voiced close).
  Each track keeps its own type, saved with the project; a track starts on its machine's type
  and returns to it when the machine changes. On a drum type LEAP reads FILL. Projects from
  before open with every track on its machine's type.
- **Techno sounds, measured against sample libraries.** Every factory sound was benchmarked
  against 400+ techno one-shots and loops (octave bands over the whole hit and its first 20 ms).
  KCK adds TECHNO, WHOUSE, HEAVY and MINIM: the full sweep and click, the chain's drive, a long
  body and the new PNCH page, within a few dB of the references in a four-on-the-floor loop and
  5-13 dB under them at 1-4 kHz in the first 20 ms (909: 11-25 dB under). They are 4-6 dB louder
  than the older kicks, as long modern kicks are. SNR adds TCLAP and two hats on the snare's
  noise, CLHAT and OPHAT, which score 5 against techno hats where HAT's CLOSED scores 33 (its
  808 model is a narrow band; theirs are broad). PLY adds TSTAB, a techno stab with no sub under
  its voices (5.5 against STAB's 10). KCK also gets FAT, a long driven rumble kick. 129 factory
  sounds in all.
- **KICK's PNCH page** (EDIT, where the synths have ENV): **KNK** a fast second pitch sweep (the
  mid punch), **KND** its time, **TCK** a 3 kHz tick (the top click), **DRP** a pitch fall below
  TUN of up to an octave. The benchmark found the 909's first 20 ms 11-25 dB under techno kicks
  from 250 Hz to 4 kHz. All four at 0 is the old kick, bit for bit, so saved projects are
  unchanged.
- **KICK's TAIL page**: **CHK**, a choke: above 0 each hit fades the one still ringing out over
  60 ms down to 1 ms, as one-beat kick samples are cut, so a long held body does not stack up.
  **RMB** and **RLN**: a rumble inside the kick (low noise and the kick's note under a swell that
  rises after each hit, into the track's drive), the techno rumble without the shared reverb.
  **HLD**: the body held at full level for up to 400 ms before DEC, a 909's amp hold. All 0 is the
  old kick. HEAVY is matched to the library kick Roland singled out in the blind
  tests (3.5 dB off it, attack and loop) and uses it, as do WHOUSE and FAT.
- **PSH, the master push** (MIXER EQ, D): 0-12 dB of gain into the limiter. Measured against
  mastered techno, a STRATA mix sits about 4 dB less dense (crest near 12 dB against 8) and LVL
  stops at unity; FORGE at +2.5 dB reaches the reference track's loudness (-9.7 against -9.1
  LUFS). One more byte at the end of PROJECT.BIN's mixer section (1000 bytes); older projects
  open at 0, unchanged.
- **RDK, the reverb duck** (MIXER ROUTE, D): the reverb's return rides the kit's sidechain duck,
  0-100%, for the rumble-techno kick into a long dark reverb. One new byte in PROJECT.BIN (999
  bytes before PSH); an older project opens with RDK 0.
- **The techno shaping (MIXER RUMBLE and CLIP).** CLP, a soft clipper after PSH and before the
  limiter (0 to +12 dB of drive, back down by the same, anti-aliased): it rounds the peaks and
  leaves the rest at unity, the last dB of density of a mastered techno track. MNO folds the mix
  to mono below 40-200 Hz. RDR and RLP finish the rumble chain on the reverb's return: summed to
  mono, driven into a soft clip, low-passed at 24 dB (250 Hz down to 60 Hz), then ducked by RDK.
  All four are off in new and older projects. PROJECT.BIN's mixer section gains four bytes at
  its end (1012 bytes).
- **The drum bus (MIXER DRUMS).** Every KICK, SNARE, HAT and PERC track's dry sound summed and
  treated as one instrument: DRV an asymmetric soft clip (up to +12 dB in, half back), BOM a
  resonance at the first kick's note, GLU a glue compressor (up to 4:1 above -18 dB), with a
  27 Hz high-pass in front. All three at 0 is no bus, as before. Three more bytes at the end of
  PROJECT.BIN's mixer section (1015 bytes).
- **OTT on the drum bus** (MIXER DRUMS D): upward compression of the bus's lows under 120 Hz, a
  quiet low end lifted towards -18 dB by up to +12 dB, a loud one left alone. One more byte at
  the end of PROJECT.BIN's mixer section (1016 bytes).
- **KICK's TAPS page** (EDIT, ninth page): the rolling techno rumble, ghost hits at the kick's
  note on a tempo division (1/32 to 1/4) after each hit, each TFB of the last, TDC long, before
  the chain's drive. TAP 0 (every older kit, every preset) is the kick as before. It uses the
  SCAN page's four slots, which KICK did not read.

### Changed

- **The demo kit plays both hats on track 3, and track 5 is an acid line.** An open hat is a
  step with SOUNDS' OPEN locked over CLOSED; the next hit closes it, as track 3 closed track 4.
  The rim moved to track 4, so the drums are tracks 1-4 and the music 5-8. Track 5 is a second
  VA MONO with SOUNDS' ACID: A04 PEAK plays its acid line there with an offbeat bass under it,
  and A01 a quiet murmur of it. Macros B and D and the DUB, DARK and TENSION scenes take the
  acid track in. The demo sounds different; saved projects open and sound as they did.
- **GRAIN: WID spreads the grains.** With a GRAIN track's WID up (MIXER, WID 1-4 and 5-8), each
  grain takes its own place between the speakers, on alternating sides, as far out as the knob
  says: a cloud becomes a wide wash. The cloud plays the same grains at any WID, and WID 0 is the
  mono cloud. On GRAIN this replaces the widening of the highs that WID does on the other mono
  machines.
- **VA MONO: the filter saturates.** Resonance compresses and thickens as it is driven, like a
  ladder filter's, instead of keeping one shape at every level: acid lines squelch. Quiet and
  unresonant sounds are unchanged; resonant ones come out a little lower (ACID by about 1 dB).
  VA POLY and the WAVE machines keep the clean filter.
- **HAT: less fizz on top.** The six metal oscillators are band-limited, so the hats lose the
  fold-back grit above 8 kHz and keep their tone.
- **SNARE: the body snaps.** It starts about a fourth sharp and settles within 20 ms, like a
  struck head, on every snare sound.
- **The demo's kick is TECHNO, and every SOUNDS list plays at one level.** The factory kit's
  kick is SOUNDS' TECHNO (first in the KCK list; a new KICK track gets it), its fader at 0.43 so
  A01's kick sits about 2 LU over the old 909's. In each list the sounds play about as loud as
  the track's factory sound (BS.1770 loudness, soloed on A01): the snare list was 10.6 LU from
  end to end and is 3.9, VA MONO 8.2 and 1.8, VA POLY's stabs within 0.2. The older, short kicks
  stay 3-7 dB under TECHNO at LVL's top. BREAK plays 2 LU under PEAK (it was 1.9 over): the
  chord softer, its sends, the clap's reverb and the perc ticks a little down. ACID's LVL came
  down 5 dB and the demo's acid fader went up to match. Saved projects keep their sounds.
- **GENERATE reads the other tracks.** On the bass (the MONO track with the most SUB) it writes
  from C2, on the off-beats and off the kick's steps; on any other MONO track, while there is a
  bass, an octave or more above the bass and in its gaps. PERC on a sliced SAMPLE track spreads
  its hits over the slices in loop order (LEAP the chance of another slice), and over zones by
  a repeating figure; WHAT NOTES on such a track rewrites the slices only. A SNARE part on a clap
  (CLP 32 or more) has two ghost notes at most.
- **ENERGY up is a peak, ENERGY down keeps the off-beat hat.** Up lifts every hit towards full
  velocity (the quiet ones most), opens a HAT track's off-beat hats from +32 when its OPN is up,
  and never puts three ghosts in a row on a track. Down thins a HAT track's 16ths, then its
  beats, and the off-beat hats last.
- **With TEMPO GUARD on, a plain turn of VALUE is ENERGY** where it would have been the tempo, as
  FUNC + turn is, under any clock (the second review, 2026-11-30). A tap still shows the tempo
  and leaves it.
- **VA POLY and WAVE POLY: the filter follows the keys.** Above middle C the cutoff rises three
  quarters of an octave for each octave played, so the top notes of a chord keep their
  harmonics. Middle C and everything below it sound as before. Projects with high chords on
  these machines get brighter there. VA MONO and WAVE MONO keep the fixed filter.
- **FM4: velocity and accent reach the level.** A softer note is quieter as well as duller:
  velocity 127 is 1.5 dB above velocity 100, velocity 40 is 4.8 dB below it, and an accent adds
  3 dB. Notes at velocity 100, the default, keep their level.
- **FM4: FBK is clean to the top.** Above about 108 operator 4 rang at half the sample rate,
  which put a hard edge on the note. The feedback path averages two samples, as Yamaha's
  operators do. Sounds with FBK under 60 are all but unchanged.
- **ENERGY is FUNC + turn VALUE, on every screen.** The one knob from breakdown to peak no
  longer needs PERFORM: hold FUNC and turn VALUE on GRID, EDIT, the MIXER or anywhere else, an
  effect picked or not. FUNC + tap VALUE (no effect picked) drops it straight back to 0. A turn
  keeps FUNC's layer until the knob rests a quarter second, so letting go of FUNC mid-turn never
  moves the tempo.
- **VariSpeed is PERFORM's FUNC + turn C**, where ENERGY was: held FUNC shows it on the C gauge
  (`VS +1.2`). Rest is still a detent; the FUNC + tap VALUE snap-back now belongs to ENERGY.
- **The demo projects use the new sounds and the new mixer stages.** A01-A05 (and NEW) now open
  with the master's push into the soft clipper (CLP, peaks held at -1.5 dB), the lows in mono
  under 85 Hz (MNO) and the drum bus (DRV, GLU, OTT), and both hats and the rim a little wide
  (WID): about 2 dB louder with less crest, the kick's front rounded rather than spiking. The ten
  starter projects on the card builder were regenerated from their generators
  (`tools/showcases/`, now with TECHNO's) on the re-voiced presets, with each track's level
  matched to how it sat before (the re-voiced hats came out 3-6 dB louder), and with the same
  stages set by ear and by measurement against each project's old render; DRIFT keeps its
  dynamics (MNO and WID only). The starter sample pack is rendered again from the re-voiced
  presets. Projects you saved keep their sounds and settings.
- **A01 sounds different: the factory kit is re-voiced.** On Roland's word, the factory sounds
  follow the preset review. ROLL (the bass) high-passes its sub's rumble under the kick and has a
  brighter, driven top; STAB (the chord) loses the sub under every voice and opens up; the 909
  gets a wider sweep and PNCH's knock and tick; CLAP is all noise, tuned down, with uneven
  bursts; CLOSED and OPEN have noise filling the band under the squares; RIM is softer. Levels
  are matched (the bass about 1 dB quieter). A new track of each machine starts with the new
  sound; saved projects keep theirs. A01's load +0.5 points with cl6x.
- **The rest of the lists swept.** Every preset not yet re-voiced tried the moves its machine
  offers and kept those that measured at least 12% closer to the library: kicks DEEP, PUNCH,
  DIST, HARD and TIGHT take the 909's PNCH; CLAP4, SHORT, TRASH; CONGA, METAL, ZAP, DUBTOM, KNOCK;
  VA POLY DUBCHD and WARM; WAVE MONO GROWL, FORMNT, VOWEL, HARMBS, WOBBLE; WAVE POLY DRIFT; FM4
  PAD and BLIP. 808, SOFT, BOOM, BELL, CHIME and SUB stay as they are on purpose.
- **Hat, snare and perc presets re-voiced, and they can use the CLAP and CYM pages.** A SNARE or
  HAT preset now carries its CLAP or CYM page (older presets set them off). HAT's six squares had
  left most hats 15-45 dB thin from 500 Hz to 2 kHz against the library's: TIGHT, TICK, SHAKE,
  808HH, SIZZLE, RIDE and SHIMMR take noise and a lower band, and SIZZLE, RIDE and SHIMMR ring on
  CYM's tail (SHIMMR rings for about a second now, not four). On SNARE, TIGHT gets its body, DARK
  loses its boom, TCLAP has four uneven bursts and more top, NOISE less fizz; on PERC, TOM is
  shorter and COWBEL clanks. Levels matched.
- **23 synth presets re-voiced against the sample library.** Every factory sound was rendered on a
  phrase and scored against RY Oblivion's loops and one-shots. On VA MONO, FAT, REESE, DUBBAS,
  RUBBER, GLIDE, ACID, ACIDSQ and PLUCK; on VA POLY, PLUCK and BRASS; on WAVE MONO, SWEEP, RESO,
  WARP, FMBASS, ACIDWV, FOLD and SCANLD; on WAVE POLY, STAB and PLUCK; on FM4, DUBSTB, BRASS, ORGAN
  and BASS. The basses keep their sub as weight but high-pass its rumble under the kick (TON
  74-78) and get their top back (drive, CUT, the filter's own decay FDE); the chords and leads
  open up. Levels stay matched within each list. A project only changes if you load one of these presets
  again. Switching a track to WAVE MONO now loads the new SWEEP.
- **TECHNO is cut at the next hit.** It now holds its body for about 130 ms (TAIL's HLD 41),
  decays faster after (DEC 72) and is choked by the next kick (CHK 90). Its low end used to ring
  15-20 dB under the next hit, where techno sample kicks are cut; its score against them goes
  from 9.9 to 8.4 dB.
- **Re-voiced from the benchmark:** RUMBLE is now a rumble layer for a second kick track (no
  click, driven, low-passed at 290 Hz, falling half an octave with DRP; duck it from the main
  kick). CLAP4 and DARK are tuned down
  so their noise reaches 1 kHz instead of starting at 2 kHz over a boxy 200 Hz body. ACID and
  ACIDSQ open further (CUT 40 and 44) and drive harder: written around C3 they squelch in the
  mids where the old voicing boomed at the fundamental. Levels stay balanced with each list.
- **A MIDI importer for project generators** (`tools/midi_import/`, Python, stdlib only).
  `midi2strata.py info|show|emit` reads Standard MIDI Files and writes STRATA steps for a
  generator like those in `tools/showcases/`: a 16th grid with the rest kept as micro-timing,
  lengths from the note-length table, one note a step for mono machines, chords as POLY chord
  bytes (type and inversion), and drum notes mapped to tracks. `grid.py` is the shared core
  another front end (an Ableton set) feeds. CI checks its copies of the length and chord tables
  against `core/`. The MIDI itself, and anything made from third-party MIDI, stays out of git.
- **An Ableton set as a STRATA project** (`tools/midi_import/als2strata.py`, the `.als` front end
  of the same importer). A map fits the arrangement into eight tracks: MIDI parts on STRATA's
  synths, one-shots as a sliced SAMPLE kit, audio loops as 4-bar blocks sliced onto a SAMPLE
  track, the song as patterns and a chain. `build_import.sh` writes the project and its card
  folder and renders the chain through the host Engine with the samples loaded; `ab.py`
  compares that render with the set's own export and writes an A/B file. Tried on a 132-bar,
  30-track techno set: 31 patterns, 30 MiB of samples, 23.4% peak in the emulator (cl6x).

### Gestures that moved

- **CLR is back on every sample screen** (the second review, 2026-11-30). ZONES: CLR goes back
  to the track menu as OK does; a zone is removed by holding OK, then holding it again within
  2 s (`HOLD AGAIN: REMOVE 3`); turning A or B opens PREP on the zone, START and END's one home.
  PREP SLICE: push B twice removes the point, CLR goes back. PREP WRITE: CLR goes back, dropping
  an OK that waits for its second press. A run of CLRs now walks out to GRID and removes nothing.
- **The FUNC menu has a DO part and a SET part** (the second review, 2026-11-30). The rows OK
  runs come first: SAVE, GEN ALL, JAM REC, ARR REC, ARR UNDO, then the file rows; the settings
  follow from CLICK. The screen keys jump between the parts. GEN ALL is FUNC + HOME, DOWN, OK
  (it was UP), JAM REC two DOWNs, ARR REC three.
- **The track menu's screen keys jump group to group**: GEN, EVOLVE, PLAY, SAMPLE, CAPTURE; the
  last line names the group.
- **PROJECTS: RENAME, DELETE and COLLECT are a menu on a held OK.** Pushes B, C and D, where
  they sat next to push A's NEXT, say `HOLD OK: MENU`; a tap of OK still opens.
- **ENERGY and VariSpeed swapped places** (above, under Changed):

| Was | Is |
| --- | --- |
| FUNC + turn C in PERFORM: ENERGY | FUNC + turn VALUE, on every screen |
| FUNC + turn VALUE: VariSpeed | FUNC + turn C in PERFORM |
| FUNC + tap VALUE: VariSpeed back to 0 | ENERGY back to 0 (VariSpeed returns by its detent) |

### Fixed

- **KICK TAPS: TAP turns all the way up.** The knob stopped at 9 of 127, shown as 7%, where the
  ghost hits are barely heard: the slot is the WAVE pair's MOD, which has ten modes, and every
  machine stopped there. TAP reaches 100%, by the knob, a lock and a saved sound. A kit keeps the
  TAP it was saved with.
- **KICK TAPS: no click on the ghost hits.** Each ghost starts its sine at zero; it used to
  start wherever the run's phase had got to, which stepped the output.
- **CLR out of PREP no longer removes a zone.** Leaving PREP with CLR lands on ZONES, where CLR
  twice removes the zone under the cursor; a run of CLRs to get out removed one, with no undo.
  CLRs that follow the one that left PREP, each within 2 s of the last, say `OK GOES BACK` and
  remove nothing.
- **PREP's confirmations last 2 s**, as every other one: `CLR AGAIN: REMOVE` on SLICE and
  `OK AGAIN: WRITE` on WRITE no longer wait for the next key.
- **FUNC help on the track menu and on ZONES** shows their own keys. It showed GRID's, which
  says A-D turn the EDIT page.
- **ENERGY's ghosts after an open hat are closed hats.** A ghost copies the hit before it; it
  passes over a hit with locks while the track has one without, so an open hat's locks are no
  longer copied onto every ghost that follows it.
- Docs: SLICE's OK chops at the playhead while push C plays the slice (the pattern playing the
  track adds halfway); MIXER has twenty-three pages; what SAVE stores while a section's kit
  plays.
- **Docs brought up to 0.6.0.** README and OVERVIEW list the arrangement (song sections, ARR REC,
  Track Launch), tap tempo and nudge, the line input, your own sounds, WAVE's scan, PROG CHG OUT
  and the song position; the factory sound count is 120. MANUAL: FUNC + push D in the kill EQ
  section, and what a project resets when it opens; the kill switches are not saved (the manual
  said they were). CHEATSHEET: FUNC + push D, PERFORM's FUNC gauges, the at-rest rule, and the
  new screens. 0.6.0's notes said tap tempo needs two taps; it needs three.
- **New screenshots** from the emulator: LAUNCH, PERFORM with FUNC held, the TRANSPOSE and
  VariSpeed notices, and the SECTION view's two pages; the FUNC help and FUNC menu frames that had
  gone stale are drawn again. `tools/emulator_screens.py` walks the new screens (part f), every
  MIXER and EDIT page, and all of the help; `STRATA_SCREENS_KEEP` keeps the walk's frames.

## [0.6.0] - 2026-11-28

Everything merged since 0.5.0 (#211 to #262). 0.5.0 was planned as the release candidate for
1.0; on 2026-11-28 the feature freeze was lifted, and 0.6.0 is the features that came after it:
the arrangement (song sections, ARR REC, Track Launch with CAPTURE), the live layer (ENERGY,
TRANSPOSE, VariSpeed, tap tempo, PERFORM's FUNC layer), JAM REC, the line input on the mixer,
your own sounds, WAVE's scan modes, stereo width, a chorus and 16th-note triplets, with the
CPU guard fix and the fixes from the 2026-11-28 review. It runs on **Enaga 0.4.0**, as 0.5.0
did, so an update is the app alone. The features below have not been through the unit
walkthrough (docs/UNIT_CHECKLIST.md) yet.
Release notes: [GitHub's v0.6.0 release](https://github.com/Devko/STRATA/releases/tag/v0.6.0).

### Upgrading from 0.5.0

- **Same firmware: Enaga 0.4.0.** Replace `/ENAGA/APPS/STRATA/APP.ENA` and nothing else.
- **Your projects and kits open as they are.** Every new setting went where 0.5.0 does not
  look: Track Launch, the line input and song sections in new optional PROJECT.BIN sections
  (8, 9 and 10), a section's TRN in a byte 0.5.0 wrote 0, PROG CHG OUT on the end of the MIDI
  section, the chorus's knobs on the end of the mixer section, WAVE's SCAN page, stereo width and
  the chorus sends in new optional kit (and performance file) sections,
  your own sounds in their own files (`ENAGA/DATA/STRATA/SOUNDS/`). Older projects open with all
  of them off or `--`.
- **Opening 0.6.0's projects in 0.5.0** works and loses only the new settings: no launched
  lanes, no line input, the chain without its section fields, WAVE without its scan, every POLY
  track mono, nothing sent to the chorus, and a 3/2 track at 1x.
- **What sounds different in a saved project:** accented notes on VA MONO, VA POLY and the WAVE
  machines open the filter less (no tick on resonant patches such as ACID), and a clap keeps its
  knobs but gets livelier bursts. The new clap band, the rebalanced factory kit and the new
  preset levels apply to new projects and to sounds loaded from SOUNDS, not to saved kits.
- **Gestures that moved:**
  - FUNC + turn VALUE is VariSpeed (it only said `DJ FILTER: SLOT 1/2`).
  - FUNC + SEL< / SEL> is TRANSPOSE; the FUNC help turns its pages on LEFT/RIGHT only.
  - FUNC + push D in PERFORM kills all three bands; LIVE RND's tracks are picked with FUNC +
    lower pad.
  - The FUNC menu holds the project-wide rows only: TRACK SPEED, TRACK PLAY, FREEZE and RELOAD
    SAMPLE are in GRID's track menu (hold OK).
  - MIXER has new pages (WID, CHO, IN), so DLY to EQ are further on; UP/DOWN jump a group.
  - PROJECT opens when its key comes up (hold PROJECT + STEP n queues a pattern instead).
  - With the beat playing, a sample audition in SAMPLES takes two pushes of A.

### Added

- **TRN: a song section sets TRANSPOSE.** The SECTION view's MOVE page has TRN on D (`--`,
  -12..+12, in the FUNC menu row's unit), applied as the entry starts; quick fill takes the
  TRANSPOSE playing, the CHAIN list shows it (`T+2`), and **ARR REC records it**, so a key change
  made in a take replays. Saved in a byte of PROJECT.BIN's song section that older builds wrote 0
  and ignore.
- **COPY on a launched lane.** COPY only reads, so the read-only guard lets it through, and it
  copies the part the lane plays: paste it elsewhere to keep one borrowed part.
- New emulator scenario `stack`: generated parts on all eight tracks with the line input on, REL
  ALL, LEN ALL and ENERGY at the top, VariSpeed +12.0, TRANSPOSE and JAM REC running, the
  features of 2026-11-28 measured together (`docs/BUDGET.md`, "Everything turned up").
- **PERFORM shows its FUNC layer.** While FUNC is held in PERFORM the four gauges read `REL`,
  `LEN`, `NRG` and `RND` with where REL ALL, LEN ALL, ENERGY and LIVE RND are, so the turn you are
  about to make is on the screen. The FUNC help's second PERFORM page is PERFORM LIVE, and its
  first page's last line ends `< LAST`: LEFT goes round to the last page.
- **FUNC + push D kills all three bands**, on every screen (`KILL ALL`); with all three out, it
  brings them back (`ALL BANDS BACK`).
- **CAPTURE in GRID's track menu.** The track menu's last row, one UP from GENERATE, CAPTUREs what
  plays, launched lanes and all, into the first free slot of the playing bank. An edit refused on
  a launched lane says `T3 B07 READ ONLY` and then `HOLD OK: CAPTURE`, taking turns. The first
  lower pad on LAUNCH says `PADS PICK LANES`, since it makes no sound there.
- **TRANSPOSE: FUNC + the screen keys, on every screen.** The melodic tracks a step of the scale
  down (SEL<) or up (SEL>), 12 steps either way, staying in the key (`TRANSPOSE +2 IN KEY`); both
  screen keys together go back to 0. The FUNC menu's new TRANSPOSE row switches to semitones
  (`SEMI`), where the key moves with the notes and the notice names it in sharps
  (`TRANSPOSE +3 C`). The tracks that move are the ones that fold into the scale (VA MONO and
  POLY, WAVE MONO and POLY, FM4, GRAIN, SAMPLE while unsliced); drums, sliced samples and MID stay.
  Steps, chords, the arp, pads, KEYS, MIDI IN notes and MIDI OUT all follow; a held key lets go
  at the pitch it started. Nothing is written or saved; a LOCK holds it. PERFORM and the live
  strip show `TR+3`. New emulator scenario `transpose`.
- **ARR REC: a jam written into the chain.** A FUNC menu row under JAM REC. On, it keeps the
  chain for undo, empties it, and from the next PLAY (or at once, mid-pass) writes every pass of
  the jam into it as song sections: the same pattern with the same mutes, scene, morph side,
  ENERGY and tempo adds a repeat, anything else starts a new entry holding them (MUT CAP, SCN,
  MRP SNAP or SNAP A, NRG, BPM). A change made in a pass shows from the next one; one in the
  first few ticks of a pass counts for that pass. X16 starts a new entry of the same; the take
  ends at 64 entries (`ARR FULL 64 SECTIONS`), on STOP, on OK again, or when the chain is turned
  on (`ARR 23 SECTIONS`). A pass cut short counts when at least half of it was played. A take
  that kept nothing gives the old chain back (`ARR NOTHING KEPT`). ARR UNDO, a row under CHAIN
  END, swaps the chain from before the take back in, and again swaps the take back. While a take
  runs the live strip reads `ARR7` and the REC key blinks as for JAM REC. Under an outside clock
  the sections carry no BPM. Independent of JAM REC. New emulator scenario `arrrec`.
- **ARR REC keeps Track Launch.** A pass in which a lane plays another pattern's part is written
  into the first free slot of the playing pattern's bank, as CAPTURE would write it but without
  switching, and the chain entry names that slot (`LAUNCH IN A05`). More passes of the same mix
  in a row share the slot. With no free slot or too many locks the pass is written as the playing
  pattern alone (`LAUNCH NOT KEPT`). New emulator scenario `arrlaunch`.
- **WAVE scan modes: the SCAN page.** WAVE MONO and WAVE POLY have a ninth EDIT page, SCAN:
  MOD moves the wavetable position from POS towards END with each note (OFF, FWD, REV, LOOP,
  LREV, PING, RET, SINE, RAND, DRFT), SPD sets the speed free or synced like the LFO's RAT, END
  where it heads and CRV the curve. The page draws the path. A slid note carries on its scan; a
  chord scans together. Locks, scenes and macros reach it; LFOs and mod slots do not. SOUNDS gains
  SCANLD and WOBBLE (WAVE MONO) and DRIFT and SWIRL (WAVE POLY). Projects saved before it load
  with MOD OFF and sound as they did; the kit and the performance files gain an optional section.
  New emulator scenario `wavescan`.
- **Tap tempo and nudge.** Tap VALUE in time, three times or more, wherever VALUE turns the tempo
  (`TAP 128.0`); the tempo follows the last four taps. FUNC + push VALUE + turn nudges: 4% faster
  or slower for a quarter of a second a detent, then back to the set tempo, to line STRATA up by
  ear with something that sends no clock.
- **MIDI song position pointer.** Under MIDI clock, a master that moves its song position while
  stopped puts STRATA's chain on the entry and pass that position falls in (with the chain off,
  the pattern runs from the top of the song), so a CONTINUE from the middle of a song plays the
  right section.
- **PROG CHG OUT.** A FUNC menu row: every pattern change sends the pattern's number as a program
  change on your MIDI CH, so a second STRATA or a sequencer follows. Off in a new project; saved
  on the end of PROJECT.BIN's MIDI section (451 bytes), which older builds skip.
- **Song sections on the chain.** Push A on a CHAIN entry opens its SECTION view: besides the
  pattern, repeats and mute state, an entry can put a scene on morph side B (SCN), jump the morph to
  B or A, or ride it there over the whole entry (MRP SNAP, SNAP A, RIDE, BACK), set ENERGY (NRG) and the
  tempo (BPM) as it starts, and store an exact mute mask (MUT CAP). `--` leaves each one as it is,
  and the hands take over until the next entry. Hold OK in the view to fill the fields from what
  plays. A BPM is skipped under an outside clock (`EXT CLOCK: BPM SKIPPED`). Saved in PROJECT.BIN
  section 10: older projects open with every field `--`, and older builds play the chain as before.
  New emulator scenario `sections`.
- **VariSpeed: FUNC + turn VALUE, on every screen.** The whole unit faster or slower like a
  turntable: the tempo and the pitch of every machine move together, an octave either way in
  tenths of a semitone (`VARISPEED +1.2 140.3`, the amount and the tempo it runs at). The drums,
  SAMPLE and GRAIN read faster, the synths and FM4 move by semitones, held notes and ringing hits
  included, and the delay's echoes keep to the moved tempo. The project keeps its own tempo, so a
  save stores the tempo the song was written at; VALUE alone still turns it. Rest is a detent,
  and FUNC + tap VALUE (with no effect picked) snaps back. Internal clock only: refused with
  `EXT CLOCK`, and back to rest when CLOCK SRC changes. The live strip says `VS+` or `VS-`. FUNC
  + VALUE used to say `DJ FILTER: SLOT 1/2`. New emulator scenario `varispeed`.
- **Line input as a mixer channel.** MIXER's new IN and IN+ pages, after CHO, play whatever is
  on the INPUT jacks through STRATA's mix: LVL, PAN, the delay, reverb and chorus sends, a duck
  depth, a tone knob, the jack (LINE, LINE L, MIC, DYN MIC, HI-Z, USB) and its gain on push D.
  Push A turns it on and off with a short fade. It goes through the master, so the kill EQ, the
  performance mixer, the looper, REPEAT and JAM REC take it too. Off in new and older projects;
  saved in PROJECT.BIN's new optional section 9, which older builds ignore. The pages the
  scenarios count to from the end (MST, EQ) stay where they were; CHO is two pages further. New
  emulator scenario `linein`.
- **Your own sounds in SOUNDS.** FUNC+DOWN saves the track's sound under a name of up to eight
  characters; it is listed after the factory sounds as `+NAME` and loads with OK on any track with
  the same machine, in every project. FUNC+DOWN on one of your own replaces it, push B renames and
  push C deletes it (OK twice). Up to 16 per machine, kept in `ENAGA/DATA/STRATA/SOUNDS/<MCH>.BIN`,
  a versioned file per machine beside the projects; project files do not change. A saved sound
  is all of the track's sound: every page, FX, LFO and ARP included, and the TRIG, mod slot and
  arp settings pushed on the LFO and ARP pages. The mixer's settings stay the track's.
- **Copy a sound to another track.** FUNC+UP in SOUNDS copies the track's sound; a `PASTE T1 KCK`
  row then sits under AS WAS on every track, and OK on it gives that track the sound, switching
  its machine first when it hosts another; the paste is all of the sound, as a saved one is. AS
  WAS takes a paste or a saved sound back, machine and kit settings included. New
  emulator scenario `usersounds`.
- **Queue a pattern from any screen.** Hold PROJECT and press STEP n: slot n of the shown bank is
  queued (`A05 QUEUED END`) and the screen you play on stays up. PROJECT now opens when the key
  comes up, and not at all when a STEP was pressed while it was held. The FUNC help's FUNC + KNOB
  OR PAD page lists the chord in place of two lines for gestures retired on 2026-11-25.
- **JAM REC on FUNC+REC twice.** FUNC+REC opens RESAMPLE as before; pressed again there it
  starts JAM REC, and again stops it. RESAMPLE's last line shows the time and `FUNC+REC: STOP
  JAM` (`JAM OFF` when none runs), and the REC key blinks a dim red with the top bar's dot while
  a jam records. The FUNC menu's JAM REC row stays.
- **MIXER: UP/DOWN jump a group of pages.** The levels, the duck, the widths, the delay, the
  reverb, the chorus and the master, each to its first page and round the ends; LEFT/RIGHT still
  go page by page.
- **The track menu in KEYS.** Hold OK in KEYS for GENERATE and EVOLVE, as in GRID; the pads stay
  the piano while it is open. New emulator scenario `shortcuts` for the three.
- **Two reminders on the screen.** A quick tap of FUNC alone says `HOLD FUNC: HELP`, and a tap of
  OK in GRID says `HOLD OK: TRACK MENU`. Both keys did nothing visible on their own, and nothing
  on the panel pointed at the FUNC help or the GEN and EVOLVE menu. Neither covers another notice.
- **JAM REC: the whole jam to the card.** The FUNC menu's second row (FUNC+HOME, DOWN, OK) records
  everything STRATA plays to `/RECORD/JAM_<n>.WAV` until OK again: 48 kHz 24-bit stereo, about
  1 GB an hour, up to 3 h 51 min. The finished master as RESAMPLE hears it, never the click or
  the sample audition. A dot blinks in the top bar while it runs and the row counts the time. A
  full card or the length limit closes the file cleanly and says so; switching off closes it
  too. RESAMPLE, freeze and the looper still work meanwhile. New emulator scenario `jamrec`.
- **ENERGY, one knob from breakdown to peak.** In PERFORM, FUNC + turn C (-64 .. +64, rest at 0
  with a detent). Down, every track drops its weakest hits first, in an order: hats at once, then
  percussion, snare and samples, the lines, the pads (which keep their strongest hits), and the
  kick last. Up, empty off-beats get quiet ghosts with the sound of the hit before them (hats most,
  the kick only near the top, pads never; one note on an arp track, lighting no step or glow) and
  probabilities lift towards 100. Each position plays the same groove every bar; the pattern is
  never written, and a LOCK holds it. New emulator
  scenario `energy`.
- **Starter content in the card builder.** strata.einblick.dev can now put something to play on
  the card with STRATA: ten starter projects to open and jam on (TECHNO, DEEP, DUB, DRIFT,
  ELECTRO, NIGHT, BREAKS, STEEL, SMASH, CHAOS; for 0.5.0 and newer), a sample pack of 105
  one-shots and chords rendered by STRATA's own machines in `/SAMPLES/STRATA`, and a one-page
  quick start, `STRATA-QUICKSTART.txt`, all behind one tick box; nothing in the app changed. The
  projects live in `content/starter/` and a host test opens every one on each build.
- **Nine showcase projects beyond techno** (`tools/showcases/`): DEEP (deep house), DUB (dub
  techno), DRIFT (ambient), ELECTRO, BREAKS, CHAOS, SMASH, NIGHT (breakbeat over synthwave) and
  STEEL (straight breakbeat), each written by a generator with core/'s own serializers, factory
  sounds only, opening with the chain on. `tools/showcases/build.sh` makes the cards (and with
  `--render` the arrangement renders); `--starter` copies them into `content/starter/projects/`
  for the card builder.
- **Track Launch: one track from another pattern.** PROJECT pressed twice opens LAUNCH: pick a
  track (UP/DOWN or its lower pad, silent here) and press a STEP key, and that track plays the
  same track's part of that pattern from the next boundary, from its own step 1, while the others
  carry on. Hold several pads to launch on all of them; CLR sends a track home. A launched track
  is read only; hold OK to CAPTURE what plays into the bank's first empty slot, which then edits
  as ever. A pattern change sends tracks home unless pinned (push B). GRID marks launched tracks
  and names their pattern (`<B07`). Saved in PROJECT.BIN, in a new optional section 8; older
  projects open with every track on its own part. New emulator scenario `launch`; unit check W64.
- **16th-note triplets as a track speed.** TRACK SPEED (FUNC menu) has a new **3/2** between 2
  and 1: a step every 16 ticks, six to the beat, so 24 steps make a bar. Set LEN 24 for a one-bar
  triplet hat. The arp, rolls over LEN and REPEAT already had 1/16T. No file change: a build from
  before this one plays a 3/2 track at 1x. New emulator scenario `triplets`.
- **Stereo width on the POLY machines.** VA POLY, WAVE POLY and FM4 can spread their chords
  across the stereo field or play each note in unison: two voices panned hard left and right,
  detuned 6 to 40 cents apart. One knob per track on two new MIXER pages, WID 1-4 and WID 5-8
  (after DUCK): 0 mono, 1-63 spread, 64-127 unison; a push steps OFF, spread, unison. Unison
  holds three notes a track and counts two voices a note against the shared 12. Saved in the kit,
  in a new optional KIT.BIN section; older kits open mono. MIXER's DLY to EQ pages are two
  further on. Turning WID up from 0 under a ringing filter does not click, and RESAMPLE from a
  wide track records it before the duck, as from a mono one. New emulator scenario `width`.
- **A chorus, the third send.** MIXER has three new pages after ROUTE: CHO 1-4 and CHO 5-8 set
  how much of each track goes to the chorus (push a knob for OFF or half), and CHO sets its sweep
  rate, depth, return and how much of it feeds the reverb. One stereo chorus serves every track
  and costs nothing while no track sends to it. The sends are saved in the kit, in a new optional
  KIT.BIN section; the four knobs at the end of PROJECT.BIN's mixer section. Older projects and
  kits open with no track sending; an older build ignores both. MST and EQ are now three pages
  further on (one SELECT_LEFT from TRK 1-4 still reaches EQ). New emulator scenario `chorus`.

### Fixed

- **WAVE keeps the tables it played last.** With every wavetable slot taken, a new table takes
  the slot of the one wanted least recently, which waits two audio blocks before it is written.
  While it waited, STRATA went on taking out every other table not playing, so turning back to
  a table played a moment ago built it again, its first notes sub only. It takes out one.
- **FUNC + both screen keys** go to TRANSPOSE 0 without a step sounding first: a press waits
  40 ms for the other key before it moves anything.
- **ARR REC never captures into a slot a queue is about to land on**, so an empty pattern you
  queued (or a queued launch's empty source) is still empty when it lands.
- **ARR UNDO after a take that captured launched lanes empties the slots it captured into**
  (not one edited since, nor one playing), so the jam leaves nothing behind in the bank. Such a
  take cannot be brought back with a second ARR UNDO.
- Docs: the FUNC menu table in CONTROLS lists PROG CHG OUT, and the CHEATSHEET's mode table lists
  TRANSPOSE.
- **A project opens at rest.** ENERGY, TRANSPOSE, VariSpeed, REL ALL, LEN ALL and LIVE RND carried
  over into the next project on an OPEN, a reload, NEW or LOAD DEMO, while the LOCKs were cleared:
  a project could open nearly silent (ENERGY -64) or an octave up (VariSpeed +12.0). All six go
  back to rest, and the next turn starts from there.
- **ENERGY's ghosts no longer copy conditional or 0% trigs.** A ghost took the sound of the trig
  before it whatever its condition or probability, so a FILL-only crash, a 1:4 hit or a step at 0%
  played every bar once ENERGY was up. A ghost passes over those to the nearest trig that plays
  every pass.
- **A song no longer rewrites the project's tempo.** A section's BPM plays and shows on the
  screen, but a save during or after the song keeps the tempo the project was set to.
- **ARR REC writes a BPM only where the tempo changed.** A take at one tempo has no BPM in any
  entry, so VALUE moves the whole recorded song instead of lasting until the next entry. A tempo
  change in a take writes the new BPM there and the starting tempo on the take's first entry.
- **The clock no longer jumps back to the old tempo** for a moment after a section's BPM, a turn
  of VALUE or a tap, and a fast turn of VALUE keeps every click.
- **A fast turn with VALUE pushed keeps every detent.** Swing (push + turn) and the nudge
  (FUNC + push + turn) lost detents: every pass wrote the STEP keys twice, once for the step and
  once for the performance slots over them, which slowed the main loop past a quick turn. The
  LAUNCH page wrote them twice too.
- **Tap tempo needs three taps that agree.** Two stray taps of VALUE used to set and save a tempo
  (1.2 s apart gave 50 BPM); nothing is set until two gaps agree within a quarter.
- **VariSpeed held back by a fast tempo says so and comes back.** Near 300 BPM it is held to what
  fits (`VARISPEED HELD +3.0`), and the amount set returns at a slower tempo.
- **A knob in PERFORM keeps its layer while it turns.** Letting go of FUNC with C still turning
  gave the last clicks to macro C, so ENERGY moved the macro too, and turning ENERGY back to 0
  left the macro moved. A turn of A-D stays on the layer it started on (the macro, or REL ALL,
  LEN ALL, ENERGY and LIVE RND with FUNC) until the knob rests for a quarter second.
- **A LOCK no longer writes launched parts over the pattern's own tracks.** With a track
  launched from another pattern, storing a lock and jumping to it (or swapping back) copied the
  borrowed part into the playing pattern, replacing the track's own steps, and the next save kept
  it. A lock holds the pattern and each track's launch apart: a jump and the swap-back put both
  back as they were.
- **A section's BPM keeps VariSpeed.** With VariSpeed off rest, an entry's BPM set the clock to the
  plain tempo until VALUE was touched; it is now the tempo times VariSpeed's ratio, as VALUE's turn.
- **A mute armed for the next bar (FUNC + pad) no longer lands on a project opened before that
  bar.**
- **The first pass after STOP and PLAY ends on its own boundary.** It lasted until the tick the
  previous run would have ended it on, so a chain started on the pattern already playing held its
  first entry longer than its repeats.
- **A JAM REC start the card refuses no longer uses up a number.** The jam's number is taken
  only once its file exists, so the next jam that starts is the next after the last real one.
- **The CPU guard no longer thins chords that were never in danger.** With generated parts on
  every track the unit read 40-60% and showed `GUARD1`-`GUARD4`, shedding POLY voices and grains
  with no block anywhere near an overrun. The guard averaged the load over 11 ms, which follows
  each step's burst of note starts to its top; it now averages over 85 ms, and one busy block no
  longer restarts the second it waits before stepping down. A single block at 90% still raises
  it at once. New emulator scenario `genload`: GENERATE at full density on all eight tracks.

### Changed

- **LIVE RND's tracks are picked with FUNC + lower pad** in PERFORM (`T2 RND OUT 6 TRK`), since
  FUNC + push D is the kill for all bands. LIVE RND comes on with every track in but the kick, so
  the floor holds; once you have picked the tracks, it keeps your pick.
- **CLR on LAUNCH only sends the lane home.** On a lane already on its own part it says
  `T3 PLAYS ITS OWN` and LAUNCH stays; the screen keys leave.
- **Every confirmation reads the same way**: the key to press again and what it does, `OK AGAIN:
  DELETE`, `OK AGAIN: OPEN`, `CLR AGAIN: REMOVE`, `DOWN AGAIN: REPLACE`, `A AGAIN: HEAR`,
  `OK AGAIN: RELOAD`; a delete started with push C asks `OK TWICE: DELETE`.
- **The FUNC help turns its pages on LEFT/RIGHT only.** FUNC + a screen key is TRANSPOSE (above),
  so holding FUNC a moment too long can never turn a transpose into a page of help.
- **A slimmer FUNC menu.** FUNC+HOME holds the project-wide rows only, in the order a jam reaches
  for them: SAVE, JAM REC, CLICK, COUNT-IN, REC MODE, QUANTIZE, AUTO-FILL, FX GLIDE, LOOP LEN,
  CHAIN, CHAIN END, then the file rows from SAVE AS down to LOAD DEMO (UP once from SAVE). The
  selected track's TRACK SPEED, TRACK PLAY, FREEZE and RELOAD SAMPLE are in GRID's track menu
  (hold OK) as SPEED, PLAY, FREEZE and RELOAD SAMPLE, after HOME: UP from GENERATE reaches them.
  FREEZE keeps the menu open, its row reading `WAIT`, `REC`, `ON`, and EDIT on a frozen track
  says `FROZEN: TRACK MENU`. The emulator scenarios `triplets`, `playmode` and `freeze` hold OK
  for the track menu through `tools/emu_drive.py`.
- **Sample audition with the beat playing takes two pushes.** In SAMPLES, push A while the
  transport runs only says `A AGAIN: HEAR`; a second push on the same file within 2 s plays
  it. The SmplTrek has no cue output, so the audition goes out with the beat, and one bump of
  the knob in a set should not put a file into the room. Stopped, one push hears it as before.
- **The clap sounds like a clap.** Its noise moved from 5-10 kHz down to about 2-3 kHz, and each
  of its bursts now rings until the next one strikes instead of dying after a third of the gap,
  so the flutter is as loud as the tail rather than 10-18 dB under it. The factory kit's CLAP and
  the CLAP, SHORT and CLAP4 sounds have the new band; CLAP4's bursts are 14 ms apart, not 40.
  A clap in a saved kit keeps its knobs, so it gets the livelier bursts but not the new band.
- **The factory kit is rebalanced.** The bass sat 9.5 dB and the chord 7 dB under the kick while
  the hats were nearly as loud as it. New faders: KICK 0.8, CLAP 0.85, both hats 0.7, PERC 1.2,
  BASS 1.5, CHORD 1.25. The bass now sits about 6 dB under the kick and the chord about 3, and
  the share of the mix between 250 Hz and 4 kHz goes from 14% to 22%. A new project starts
  with these; a saved project keeps its own faders.
- **Flipping through SOUNDS no longer jumps in level.** Within one machine the presets were up
  to 14 dB apart (VA MONO LEAD 12 dB louder than GROWL, PERC CHIME 10 dB louder than CLAVE).
  28 presets have a new LVL, which brings most machines to within 3-6 dB. VA MONO GROWL, WAVE
  MONO RESO and GRAIN STUTTR, CHOPS and GLITCH stay quieter: their LVL was already at the top.
- **Accented notes on VA MONO, VA POLY and the WAVE machines no longer tick.** An accent opened
  the filter by half as much again plus 10 semitones, which on a wide, resonant patch such as
  ACID swept it to about 18 kHz for a few milliseconds. It now opens at most 18 semitones past
  the plain note (ACID's accent peaks near 6.5 kHz), and its attack is 1.5 ms instead of 0.6.
  Accents on patches with a modest ENV sound as before.
- **FM4 EPIANO has a strike.** It was a mellow, organ-like tone with almost nothing above 1 kHz
  even in its attack; now it is bright as it is struck, barks when hit hard, and mellows as it
  rings (IDX 95, IEN 127, VEL 120, FBK 10). It is also what a track switched to FM4 starts with.

### Known limits

- Tested on one SmplTrek, with the cl6x build. On the unit, a build from main with 0.5.0's features read 15-28% on A01 and 40-60% with generated parts on every track (top line, 2026-11-27, before the CPU guard fix); 0.6.0's own load is not measured on the unit yet. Nothing added since 0.5.0 is
  checked on the unit yet. Every other load figure comes from the emulator, which models no
  caches.
- **Enaga 0.4.0 exactly.** Enaga's loader checks only the ABI number, which 0.2.0, 0.3.0 and
  0.4.0 share, so 0.6.0 on older firmware loads and may misbehave.
- **Projects saved by 0.5.0 and later play their LFOs wrong on 0.4.0** and earlier (0.5.0's
  format decision C).
- The 12 POLY voices shared by VA POLY, WAVE POLY and FM4 (unison counts two a note) and the
  CPU guard's thresholds are provisional until the unit's readings; ENERGY, TRANSPOSE,
  VariSpeed, the performance mixer, the looper, LOCK and LIVE RND are not saved (a project opens
  at rest); CAPTURE is not undoable; the looper borrows RESAMPLE's buffer; streamed samples play
  forward only; FREEZE is not saved; MIDI clock, SYNC, song position and USB MIDI are lightly
  tested.

## [0.5.0] - 2026-11-27

The release candidate for 1.0: everything merged since 0.4.0 (#180 to #208). From here to 1.0
come fixes, measurements and docs, not features. It is the first release for **Enaga 0.4.0**, so
updating from 0.4.0 means new firmware as well as the app, and the first whose files 0.4.0 cannot
fully read: a project saved by 0.5.0 plays its LFOs wrong on 0.4.0 (see Upgrading from 0.4.0).
The features below have not been through the unit walkthrough (docs/UNIT_CHECKLIST.md) yet.
Release notes: [GitHub's v0.5.0 release](https://github.com/Devko/STRATA/releases/tag/v0.5.0).

### Upgrading from 0.4.0

- **Firmware: Enaga 0.4.0.** Install `SmplTrek.bin` from
  [Enaga's v0.4.0 release](https://github.com/seawaffle/enaga/releases/tag/v0.4.0), then replace
  `/ENAGA/APPS/STRATA/APP.ENA` (the card builder fetches the matching Enaga). 0.4.0 follows MIDI
  clock over USB MIDI too, keeps the right tempo after a long pause in the clock, spends less of
  each audio block on itself, writes FAT32's free-space record correctly and reads and writes the
  card faster. Nothing in STRATA's controls changes with it.
- **Your projects and kits open as they are** and sound as before, with three exceptions: FM4 at
  high IDX on high notes is a little less bright (it no longer aliases), a track with DRIVE up
  loses a DC offset it should never have had (the factory kicks peak about 0.6 dB lower), and
  the arp's RND, with RATCHET's RND2 and RND3, draws new notes on every pass instead of repeating
  one fixed pattern. A choked or DRV-locked track no longer thumps or clicks (#197).
- **Older projects are converted once, on load.** The LFO's WAV and DST are now stored as
  numbers (format decision C, #205): projects, kits and patterns from 0.4.0 and earlier,
  their scenes, macros and step locks included, are converted when they open and sound the same.
  New settings went where older builds do not look: choke groups and the arp's VAR, RHYTHM,
  ACCENT and RATCHET in two new optional KIT.BIN sections (11 and 12), REC MODE in PROJECT.BIN's
  unused swing byte, a recorded chord's extra notes in the step's locks, a roll over LEN in the
  ratchet byte, EVOLVE in a new optional PROJECT.BIN section (7).
- **A project saved by 0.5.0 plays its LFOs wrong on 0.4.0** and earlier: they read the new
  numbers as the old bands, so a shape or a destination comes out different (mostly a sine
  going nowhere). Keep a copy of any project you may want to open in 0.4.0 again before you save
  it in 0.5.0. Apart from the LFOs, 0.4.0 opens 0.5.0's projects and loses only the new settings:
  no choke groups, the arps without VAR, RHYTHM, ACCENT and RATCHET, a recorded chord as its
  first note, a roll over LEN as a one-step ratchet, and nothing evolving.
- **No gesture moved.** Everything 0.4.0 did, it still does the same way. Holding OK in GRID,
  which did nothing, now opens the track menu (GEN and EVOLVE); a tap still does nothing.

### Added

- **MIX, and EVOLVE is saved**: MIX, after NOTES in the MUTATE setting, draws a different
  mutation each EVOLVE turn (and each MUTATE press). A project now saves each track's EVOLVE, the
  mode, the mutation and the amount, in PROJECT.BIN's new optional section 7, and opens evolving
  from the pattern as saved; an older project opens with nothing evolving (#200).
- **GEN and EVOLVE**: hold OK in GRID for the track menu. **GENERATE** writes a new part on the
  selected track: a rhythm weighted to the beat with accents and ghosts, and on a melodic track a
  line in the pattern's key over 1-3 octaves (DENSITY, RANGE, LEAP; WHAT keeps the rhythm or the
  notes). **EVOLVE** mutates the track on its own every 1, 2, 4 or 8 loops with PERFORM's MUTATE
  setting: **ORBIT** varies around the part as it was, **DRIFT** lets the changes add up; KEEP and
  HOME stop it. GEN is one undo level (#195); since #200 a project saves its EVOLVE settings.
- **Chords recorded note for note.** On VA POLY, WAVE POLY, FM4 and MID, every note played into
  one step while recording is kept: the step's note plus up to five more, stored as locks 32-36
  in the pattern's pool, so no file change and an older build plays the step's own note. Until
  now only the last key pressed was kept. A new **REC MODE** row in the FUNC menu, after
  QUANTIZE, says what a later pass does: **REPLACE** (the default: the first note of a pass on a
  step takes it over, chord type and all) or **ADD** (notes join the step's chord). The step
  page shows `NOTE C4 +2`; transpose, mutate and NOTE move the whole chord; the last key up of a
  chord sets its LEN. Saved in PROJECT.BIN's old swing byte. Mono and drum tracks are unchanged
  (#183).
- **CLICK and COUNT-IN** in the FUNC menu: a metronome on every beat (higher on a bar's
  first), and a count-in of 1 or 2 bars before a PLAY with REC on, so a take starts on step 1
  after the clicks. Neither is recorded nor saved; under an outside clock there is no count-in
  (#182).
- **Choke groups** for any track: push A-D on MIXER's TRK 1-4 / TRK 5-8 pages puts that track in
  group 1-4 (`C1`-`C4` under its strip), and a note on a track cuts the other tracks of its group
  with a short fade. Saved in the kit; older kits open with no groups (#181).
- **Ratchets over LEN**: on the step page, RTCH goes on past 8 into rolls, `ROLL/64` to `ROLL/4`:
  the step rolls at that rate for its whole LEN (1/32 over 16 steps is 32 hits), with RAMP across
  the roll for build-ups. No file change; an older build plays such a step as a one-step ratchet
  (#185).
- **Note repeat is recordable**: with REC on, a held NOTE RPT pad records one step, a roll over
  LEN at the repeat rate, its LEN from the hold (1/4T records a plain hit) (#187).
- **Arp depth**: push A-D on the ARP page for VAR (converge, diverge, thumb and pinky pedals),
  RHYTHM (eleven rest patterns, Euclidean ones among them; a rest holds the note, so the run turns
  against the bar), ACCENT (seven patterns and CYC, each run's first note) and RATCHET (2-4
  repeats on fixed slots or by chance). Kit settings in KIT.BIN's new optional section 12; an
  older kit plays its arps as before. The ARP picture draws rests, accents and ratchets (#184).
- **ARPS**: OK on the ARP page opens fourteen factory arps (TRANCE, ROLLER, ACID, BLEEP, DUB,
  OFFBT, THUMB, PINKY, CONVRG, RATCHT, FILL, EUCLID, AMBNT, DRIFT), loaded into one track with the
  beat playing, AS WAS first (#184).
- **40 more factory sounds**, techno and ambient, on every machine: 116 in all (docs/MANUAL.md
  has the table) (#184).
- **The card builder**, [strata.einblick.dev](https://strata.einblick.dev): pick a release and it
  builds one SD card zip with STRATA and the Enaga firmware it needs, both fetched in your
  browser from their official releases and checked against their SHA-256. Source in `web/`
  (#180).
- **A one-hour smoke test** (S1-S20) at the top of `docs/UNIT_CHECKLIST.md`: boot, the small
  font on the OLED, load on A01 and A04, LOCK, the MOD slots, one RESAMPLE take and a save that
  survives a power cycle, before the two-hour walkthrough (#186).
- **A clip at the top of the README**: 28 silent seconds of the device build in the emulator
  playing the TECHNO project, recorded by `tools/readme_clip.py` into `docs/media/strata.gif` (#207).

### Changed

- **KICK costs less**: its click layer stops once it has decayed under -110 dB instead of running
  for the whole note. The output moves by at most -129 dB (inaudible; not bit-exact). The
  default beat 24.1% -> 23.2% on the emulator (#208).
- **Hats and WAVE tracks cost less**: the hat's two filters and its VCA run as one loop, and WAVE
  finds its table frames without a run-time recursion; the same sound to the last bit. The
  default beat 24.3% -> 24.1%, a WAVE POLY pattern 27.9% -> 26.6% on the emulator (Enaga 0.4.0) (#206).
- **File format: the LFO's WAV and DST are numbers** (format decision C): a shape or a
  destination is stored as its number rather than as a band of 0-127, so new shapes and
  destinations can come later without changing what any saved project sounds like. Projects,
  kits and patterns from earlier versions are converted on load, scenes, macros and step locks
  included, and sound the same. **A project saved by this version and opened on an earlier one
  plays its LFOs wrong there** (mostly a sine going nowhere). The lock and scene masks behind
  every parameter are 64 bits now, room for a page past the 32 bytes a track has (#205).
- **VA voices cost less**: the filter, envelope and output of every VA MONO and VA POLY voice
  run as one loop the TI compiler can pipeline, the same sound to the last bit. About 1.5 points
  off every pattern that plays them (the default beat 26.6% -> 25.1% on the emulator) (#203).
- **The LONG delay and the HALL reverb cost less**: their per-sample loops now run as passes the
  TI compiler can pipeline, the same sound to the last bit. The worst-case scenario (both sends
  in their ambient modes) drops from 32.3% to 28.6% peak load on the emulator (#196, #202).
- **FM4 no longer aliases at high IDX.** The brightness cap now sees the whole operator chain:
  in a stack the sidebands multiply, so ALG 1 at IDX 90 on middle C and above folded harsh,
  out-of-tune tones back into the audible range, about 10 dB under the note. Now they are 45-56 dB
  down under 5 kHz. Low notes sound as before; high notes at high IDX are somewhat less bright.
  `make -C host probe` and `tools/sound_probe.py` measure every synth for aliasing, tuning,
  resonance, DC and clicks (#189).
- **DRIVE no longer pushes the sound off centre.** The insert drive clips the two halves of the
  wave differently (that is its even-harmonic grit), which also shifted a held note off zero, by
  up to 7% of full scale. A DC blocker (an 8 Hz cut) now follows it: more headroom, no thump when
  a driven track is muted or choked, and nothing off-centre fed into the sends. The factory kicks'
  peaks drop from -3.2 to -3.8 dBFS; what changed is almost all below 20 Hz (#191).
- **The arp's RND is random on every pass** (and RATCHET's RND2 and RND3 with it): each run draws
  a new seed. It used to play one fixed pattern for a given track and step (#190).
- Internal: the engine's command handling is split into twelve handlers, one per family of
  commands, with no change in behaviour; the host tests no longer depend on the order they run in,
  and `tools/test_shuffle.sh` runs them in shuffled orders to keep it so (#186).
- Internal: the emulator scenarios take 638 s instead of 918 s (a build cache, a decode cache,
  the longest first); `make -C host warn` compiles everything at -O1, where CI's sanitizer build
  finds warnings, and CI caches its compiles (#192, #194).
- Internal: in a thread's worktree the scenarios find the main checkout's emulator, and the
  runner refuses to run without one instead of counting skips as passes; the release script
  and the Enaga pin check work there through Windows' git and gh; CI parses every script in
  tools/ and tests/ (#201).

### Fixed

- **A card pulled while a project opens** no longer leaves half of one project and half of the
  other filed under the new name, where the next save wrote the mix over it: the name goes
  back, and the open runs again from its first file when the card returns. Leaving the app
  during a load, or before the boot's load has run, no longer autosaves over the project the
  next start opens (#188).
- **A kit recalled from the library** brings back its SLC AUTO, LFO TRIG, MOD slots, choke
  group and arp settings; only the knobs, machine, fader and duck came back (#184, #188).
- **DOUBLE or undo on the playing pattern** moves the end of its pass too: a chain entry or a
  song ended at the old length (#188).
- **Recording after a chain step or a queued pattern change** puts the note on the step that
  was playing, not one counted from the song's start (#188).
- **A STEP range** ends when you change track or screen. Before, a plain CLR, copy or turn on
  another track (or in EDIT, where `SEL` is not shown) acted on that range there (#188).
- **SAMPLES read again (FUNC+UP)** keeps the cursor on the list when it comes back shorter
  (#188).
- **A step pulled before tick 0** on a one- or two-step track with micro and FEEL no longer
  fires twice there (#188).
- **The UI tests' screenshot walk** opens SAMPLES from EDIT's SRC page again; CI had been red
  since #184 (#193).
- **A choked track** no longer replays its filter's ringing and its drive's DC as a thump on its
  next note: a choke clears the track's insert chain as every other cut does (#197).
- **DRV back on after a DRV lock of 0** (or a turn through 0) starts its DC blocker from rest; it
  carried over the sample from where the drive last ran, a click at the step (#197).
- **REC MODE REPLACE after a pattern change**: the first note recorded onto a chord step of the
  new pattern takes the step over. A note recorded on the same step in the old pattern's same
  pass made it join the chord instead (#197).
- **COUNT-IN**: a downbeat played up to half a step early, before the last click ends, records
  on step 1. It was dropped (#197).
- **COUNT-IN**: a hit in the moment between PLAY and the first audio block no longer records
  onto step 1 in the middle of the count-in (#197).
- **A held NOTE RPT pad joining a chord step** (REC MODE ADD, or a later note of the same pass)
  makes the step roll; the roll was dropped and only the note kept (#197).
- **CLICK over a loud mix** is held to full scale, as the sample audition is (#197).

### Known limits

- Tested on one SmplTrek, with the cl6x build. On the 0.2.0 build (2026-11-22) the load stayed under 30% on the default beat, and MAX peaked at 84.3% in long, heavy play with no clicks or dropouts; builds from main run on the unit (2026-11-27), but 0.5.0's load is not measured on the unit yet. Nothing added since 0.4.0 is
  checked on the unit yet, and the release candidate's unit test (the smoke test and the
  walkthrough) is what decides 1.0. Every other load figure comes from the emulator, which
  models no caches.
- **Enaga 0.4.0 exactly.** Enaga's loader checks only the ABI number, which 0.2.0, 0.3.0 and
  0.4.0 share, so 0.5.0 on older firmware loads and may misbehave.
- **Projects saved by 0.5.0 play their LFOs wrong on 0.4.0** and earlier (see Upgrading from
  0.4.0). From 1.0 on, every build reads every 1.0 file.
- The 12 POLY voices shared by VA POLY, WAVE POLY and FM4 and the CPU guard's thresholds are
  provisional until the unit's readings; the performance mixer, the looper, LOCK and LIVE RND
  are not saved; the looper borrows RESAMPLE's buffer; streamed samples play forward only;
  FREEZE is not saved; MIDI clock, SYNC and USB MIDI are lightly tested.

## [0.4.0] - 2026-11-26

An early beta: everything merged since 0.3.1 (#137 to #177), and the first release for **Enaga
0.3.0** firmware, which updating from 0.3.1 now needs (see Requires). The features below have not
been through the unit walkthrough (docs/UNIT_CHECKLIST.md) yet. Release notes:
[GitHub's v0.4.0 release](https://github.com/Devko/STRATA/releases/tag/v0.4.0). Projects and kits from 0.1.0 to 0.3.1 open in
0.4.0; their VA and WAVE tracks load their insert filter as the nearest TON, and some gestures
moved (see Gestures that moved).

### Requires

- **Enaga 0.3.0 firmware.** STRATA is now built against Enaga v0.3.0, whose host table has one
  more entry than 0.2.0's, so install the 0.3.0 firmware with this build. Enaga's loader checks
  only the ABI number, which did not change, so an older firmware would load it and misbehave.
  With 0.3.0, MIDI OUT on the DIN jack no longer stalls while USB goes to a computer that is not
  reading.
- **Enaga is no longer in the release zip.** The zip holds the STRATA app only. Install Enaga
  0.3.0 from Enaga's own release, <https://github.com/seawaffle/enaga/releases/tag/v0.3.0>
  (the SmplTrek zip, `SmplTrek.bin`, HOME held at power-on, SYSTEM UPDATE); the zip's
  README.txt has the steps. Earlier zips carried a copy of Enaga 0.2.0's firmware.

### Added

- **SAMPLE holds notes.** SAMPLE reads SUS and REL on the ENV page, as the synths do: with SUS
  up a sample holds for the step's LEN or while its pad is held (a looped sample becomes a pad), and
  REL sets its tail from the old 30 ms declick up to 8 s. ATK stays on AMP. At SUS and REL 0 a
  track sounds exactly as before.
- **Hear a sample before you load it.** In the sample browser (SAMPLES), **push A** plays the
  file under the cursor, whole and from its start, straight to the output at about -6 dB; push A
  again stops it. While one plays, UP/DOWN (or turning A) hears the next file the cursor lands
  on, so a folder can be listened through before anything changes in the track. OK still loads,
  and stops the audition; CLR, another folder or leaving SAMPLES stops it too. The file is
  streamed from the card, so a long stem starts as quickly as a hi-hat and takes no sample
  memory; it plays at its own rate (44.1 kHz stays in tune), is never recorded by RESAMPLE, the
  looper or beat repeat, and works with the beat playing or stopped. The line under the title
  says `HEARING 3/12S`, and a line under the file grows as it plays. 0.28 MiB of RAM.
- **Two MOD slots per track.** Each track has two slots, each a source moving one parameter by a
  depth: **LFO** (the track's LFO, which can stay at DEP 0 and move only the slots), **ENV** (the
  LFO's shape and RAT once per note), **VEL**, **PRS** (the pad's pressure) and **RND** (a new
  value per note). Learnt like the macros: on the LFO page push C (slot 1) or D (slot 2), push
  again for the next source, turn the knob you want moved by as much as you want it moved, OK.
  The knob goes back and the slot keeps the difference. The LFO page lists the slots; on EDIT a
  dim line under a bar shows a slot's range. A cutoff stops at the ~100 Hz floor. Stored in the
  kit (KIT.BIN grows to 1,389 bytes); older projects load with both slots off.
- **Random lock ranges and parameter slide.** Hold a STEP and FUNC and turn a knob: that
  parameter gets a random range on the step, and each pass plays a new value within it (`R20` on
  the lock line, a dim line under the bar). Hold a STEP and FUNC and push a knob: the step's lock
  glides to whatever the next step that plays holds, arriving as that step starts (`SLIDE ON`,
  `/` on the lock line). A plain push with the STEP held still clears the parameter, range and
  slide included. Both are stored in the lock itself, so patterns keep their format; an older
  build ignores a range and a sliding lock.
- **LIVE RND (P1, the live half).** In PERFORM, FUNC + turn D shuffles every armed track's steps
  in random blocks of 1, 2, 4, 8 or 16, a new pick every pass (`LIVE RND4 8 TRK`); FUNC + push D
  takes the selected track out or back in, so the kick can hold while the rest jumps. The same
  draw as TRACK PLAY's RND modes, over each track's own mode while on; the pattern is never
  written, so OFF is the programmed beat again at once. Not saved, held by a LOCK, shown as
  `LIVE RND4 FUNC+D` on PERFORM, a dot under each armed track's meter and `RN4` on line 2.
- **The screens rebuilt to the mockups.** The frame: a lit pattern badge and track badge, the
  tempo, load and LOCK in the small font, notices as a lit toast, the live strip only while
  something is off rest, and page tabs along the bottom (TRK, MAX and the device moved to SETUP;
  DROP and GUARD still show at the right). PERFORM: four gauges named by what they move, a big
  OUT scope in an afterglow, tall track columns (scenes and MUT say themselves in toasts). GRID:
  taller rows with each track's number and level, the playhead's column lit, the knobs in the
  small font. EDIT: the knobs two to a line so the graph gets the screen; the drums' FLTR draws
  the filter's response over the output's spectrum, the LFO's dot leaves a trail, WAVE shows a
  LIVE frame under its waterfall, GRAIN a cloud panel. MIXER MST and EQ: a big spectrum, a
  vectorscope, the compressor and limiter as bars.
- **Live screens, part 6: the master's spectrum and a vectorscope.** On MIXER's MST and EQ pages,
  while the beat plays, the output's spectrum in 24 bands with peak dots and a small vectorscope;
  on the fader pages a live meter beside each fader.
- **Live screens, part 5: WAVE's table as a waterfall, GRAIN's grains as sparks.** On WAVE's
  SRC page the table's sixteen frames are stacked like CyDrums' OSC page, the frame POS plays
  brightest. On GRAIN's SRC page each grain also leaves a fading spark over the sample.
- **Live screens, part 4: the LFO page shows its LFO.** While an LFO runs, EDIT's LFO page draws
  one cycle of its shape with a dot riding it at the LFO's phase, and a strip of what it put out
  over the last two seconds. Under every envelope (AMP, ASR, FLTR) a dim fill, lit under the part
  the playing note has travelled.
- **Live screens, part 3: GRID and PERFORM move with the music.** On GRID each trig that
  plays glows round its cell and fades, a trail behind the playhead. On PERFORM the macros are
  round gauges over a dim, glowing scope of the output, and a row of eight track meters runs
  under them while the beat plays. Stopped, both screens hold still.
- **Live screens, part 2: the audio taps (nothing new on screen yet).** Every block the audio
  side now publishes each track's level, each LFO's phase and the finished output (every second
  frame, into a ring the screen drains) for the scopes, meters and moving dots of the next parts.
  About +0.3 points of load (docs/BUDGET.md).
- **Live screens, part 1: the drawing kit and a livelier frame.** The master meter reads in
  decibels (the top 48 dB) and in segments, brightest in the top 6 dB, so a quiet mix moves it;
  the progress line marks the beats and bars still to come and lights its head. SETUP shows what
  a frame costs to draw (`DRW 0.85MS`). Underneath, `app/paint.hpp`: anti-aliased lines, arcs,
  soft dots, an afterglow and a 3 x 5 font, which the next parts use for scopes, spectra and
  moving envelopes.
- **LFO TRIG (S2).** Push RAT's knob (B) on the LFO page for **FREE** (as before), **RETRIG**
  (every note on the track starts the cycle again) or **ONE-SHOT** (every note runs one cycle and
  the LFO stops: a second envelope you can point at any parameter). In ONE-SHOT the shapes are
  envelopes that start and end at the knob: TRI rises and falls, SAW decays from DEP, RMP rises
  and holds, SQR is a gate for half the cycle, SIN one wobble, S+H a new random value per note.
  RAT is the time (free) or the note length (synced). The page's last line ends `RETRIG` or
  `ONE-SHOT`. Stored in the kit; older projects load every LFO as FREE.
- **REL ALL and LEN ALL (P4).** In PERFORM, FUNC + turn A moves every track's release at once
  (DEC on every machine, REL on the ASR page where there is one, and a step's lock on them),
  -64..+64 (`REL ALL -12`); FUNC + turn B scales every sequenced note's length, 25-400%
  (`LEN ALL 71%`). Rest is 0, a detent, and the programmed sound exactly. Live like the macros:
  not saved, held by a LOCK, shown in the live strip as `RL-`/`RL+` and `LN-`/`LN+`.
- **FEEL (P8).** A timing drift over swing and micro-timing, on the PATTERN page after SWG (D
  turns it): DRIFT 1-6, each track on its own smooth random curve, or WAVE 1-6, the whole groove
  along one four-bar curve, laid back then pushed. Up to 6/96 of a beat, following the tempo,
  seeded so it repeats after a reload. Saved per pattern in a new optional section; older
  projects load with FEEL OFF, and older builds open new ones and play them straight.
- **Macro learn by turning (D11).** In PERFORM push a macro's knob: EDIT opens in LEARN
  (`LEARN B 0/4 TURN KNOBS`). Every knob you turn there, on any page and any track, goes on the
  macro, from where it was (the macro's 0) to where you leave it (its 127). OK, CLR, HOME or
  leaving EDIT ends it (`B: 2 PARAMS`) and the knobs snap back. A push takes a parameter off.
- **The STEP keys are steps in PERFORM and KEYS (D12)**, as on GRID: tap, hold + knob, hold + OK.
  KEYS plays on the pads, so you can play and place steps at once.
- **Hold STEP + an upper pad edits that step (D6):** FILL steps its FILL condition, REPEAT its
  ratchet, MUTE an A:B condition, MUTATE its probability (`STEP 5 PROB 50%`). STEP first edits,
  pad first performs.
- **Hold FILL + tap STEP** writes a FILL trig on the selected track (`FILL TRIG`); again takes it
  off.
- **Hold OK on a PROJECT slot: the pattern menu.** COPY, PASTE, CLEAR and DOUBLE for the pattern
  under the cursor; DOUBLE doubles every track up to 64 steps and copies the steps and locks into
  the new half. A tap on OK still queues the slot. Shortcuts on the slots: FUNC + UP copies,
  FUNC + DOWN twice pastes, FUNC + LEFT twice clears.
- **LOAD DEMO in the FUNC menu** (OK twice): the factory demo, the beat a first start plays.
- **FUNC + pad-row key held repeats** the length change: after 0.4 s, 20 steps a second.
- **The screen frame.** Every screen has the same top line, `A01 3.2 130.0 > 24%` (pattern,
  bar.beat, tempo, transport, load), a one-pixel progress line under it, a live strip on line 2
  listing what is off rest (`K:L FX4 S40 M:AB LP`), and a master meter down the right edge with a
  held peak and a limiter light.
- **Locks on screen.** While a STEP is held, GRID's and EDIT's bars show what that step plays,
  with a hollow tick at the kit value, and a line reads `S5 CUT 64>90`. GRID's cells show what
  each trig carries: a dot for locks, cut corners for a condition or a probability, two teeth
  for a ratchet, an outline for a trigless step. PERFORM's macro bars include pad pressure.
- **Bounce to track.** A RESAMPLE take to FILE is offered to a track once it is on the card
  (`PUT ON TRK 3 GRN`): one OK makes it that track's sample (`T3 GRN: TAKE ON`), LEFT/RIGHT pick
  another track, CLR keeps it a file. It offers a SAMPLE or GRAIN track other than the one you
  bounced first, so layering two tracks into a GRAIN or a sliced SAMPLE is B to `TRK n`, OK,
  PLAY, OK.
- **Hold STEP + THROW (D6's last pad).** STEP first edits: with a STEP held, THROW locks that
  step's delay send at full (`STEP 5 DLY FULL`), and again takes the lock off; FUNC + THROW does
  the same with the reverb send. A throw written into the pattern, saved and undone like any lock.
  THROW pressed first still throws the whole track while held.
- **Step stutter: hold REPEAT, then a STEP (P2).** Every track loops that step at the repeat
  rate, on the beat grid, until you let go (`STUTTER 5 1/16`); FUNC + STEP stutters only the
  selected track. It replays the sequencer, not the audio, so filters, LFOs and tails keep
  moving, and the beat comes back exactly in time. A second STEP moves it. Played, not written.
- **The repeat rate on the arrows (P3).** REPEAT + LEFT/RIGHT, or LEFT/RIGHT while a NOTE RPT
  pad rolls, step the rate through 1/4, 1/4T, 1/8, 1/8T, 1/16, 1/16T and 1/32 (`REPEAT 1/8T`,
  `ROLL 1/32`). Beat repeat, the rolls and the stutter all follow it at once; line 2 shows it
  (`R1/16`) while your hand is on it.
- **Waveforms and envelopes in EDIT.** SAMPLE's SRC page draws the sample under the knobs, with
  its START..END window bright, the slices dotted and a moving playhead per voice; GRAIN's draws
  the sample with a bracket at POS and a tick for each grain in the air. AMP, ASR and the synths'
  FLTR draw the envelope their knobs shape, with the knob letters on its handles. The picture of
  a sample is made once while it loads (250 bytes a track), so drawing costs nothing.
- **Play modes per track (P1).** The FUNC menu's new TRACK PLAY row, under TRACK SPEED, sets how
  the selected track walks its steps: FWD, REV, PING, or RND1-RND16 (a random step, or a random
  block of 2-16 steps, in each place). The pattern itself never changes, so FWD gives it back at
  once. Swing stays on the grid; micro-timing, conditions, probability, ratchets and locks go with
  their step. The random order is seeded from the pattern, so it repeats after a STOP or a reload.
  Stored per track in each pattern; older projects load with every track FWD, and older builds
  open new projects and play them forward.
- **LOCK on FUNC + MUTATE (D3, D4, D13, D14).** Hold it half a second to store the playing
  pattern's lock (`LOCK A01 STORED`): the pattern whole, every track's sound and fader, the sends,
  the master, the mutes, and the morph and macro positions. Tap it to jump back at once
  (`BACK TO LOCK A01`); tap again to swap back to where you were (`SWAPPED BACK A01`), sound
  included. One lock per pattern, in memory only. Line 2 ends `L`, or `L+` once anything in the
  lock has changed. The sound is one kit for every pattern, so a jump brings that lock's sound
  back everywhere. A MUTATE waiting for OK/CLR is dropped by a jump.
- **FX GLIDE (FUNC menu).** The performance mixer's button jumps ride instead of cutting: tapping
  VALUE, push VALUE + CLR, a slot change (the old effect rides out first), push VALUE +
  LEFT/RIGHT (a crossfade), leaving a playing loop and a LOCK jump. OFF, 1/16, 1 BEAT (default)
  or 1 BAR at the tempo. FUNC + tap VALUE is a hard cut. Turning VALUE never glides.
- **Hold push VALUE + a STEP: the momentary push.** Held 0.3 s, the picked effect rises to full
  over FX GLIDE while the STEP is held and rides out on release. A quick tap still picks; the
  picked slot's own STEP now lets go on the release.

### Fixed

- **The main loop no longer reads the audio side's working copies.** Building WAVE tables,
  KEYS' sustain hold and the LFO page's number and strip read what each track sounds straight
  from the audio side's arrays, which it rewrites every block. The audio side now publishes those
  few bytes each block (`Engine::publish_heard`), and the main loop reads only those. Nothing
  sounds or looks different.
- **RESAMPLE takes reach the card.** Every take failed with `DENIED` before it was written: STRATA
  made the folder `/RECORD` first, and Enaga only allows writes strictly inside it. The file's
  own open makes the folder now. Found by the new bounce scenario in the emulator; the host tests'
  fake card had allowed it.

### Gestures that moved

One home per job (backlog D1, D2, D5). Old projects open unchanged: no file holds a mixer slot.

| Was | Now |
| --- | --- |
| FUNC + VALUE: master DJ filter | Performance mixer slots 1 (LP SWEEP) and 2 (HP SWEEP); the saved setting stays on MIXER's MST page. FUNC + VALUE says `DJ FILTER: SLOT 1/2` |
| FUNC + press VALUE: DJ filter off | Gone with it |
| FUNC + hold push D: tape stop | Slot 8, TAPE STOP. FUNC + push D says `TAPE STOP: SLOT 8` (with a STEP held it still clears the D lock) |
| FUNC + hold MUTATE: delay freeze | Slot 5, ECHO FREEZE. FUNC + MUTATE is LOCK now (above) |
| Slot 7: STUTTER | **MUTE BUS**: every track fades out while the delay and reverb ring on. The stutter is the REPEAT pad's |
| Slot 13: FLANGER | **MORPH**: the A/B scene morph on any screen, beside an effect left up. PERFORM's VALUE still morphs too |
| PERFORM: STEP 1-16 (and FUNC + STEP 1-4) put a parameter on a macro; push a knob in LEARN to add it | **Learn by turning** (above). A push in LEARN only takes a parameter off. FUNC + STEP 5-7 then put the kill EQ's bands on a macro |
| PERFORM: FUNC + STEP 5-7 put the kill EQ's LOW, MID or HI on the macro | **Learn by turning on MIXER's EQ page**: LEARN stays on in MIXER, and turning LOW, MID or HI is learnt like an EDIT knob; a push on a band the macro holds takes it off. FUNC + STEP 5-7 are trigless steps, like the rest |
| Pad-row keys: the step page stopped at 1 and 4 | They go round, as LEFT/RIGHT on GRID and the bank keys in PROJECT already did |
| KEYS: STEP 1-16 play the scale; the pad-row keys change the octave | The STEP keys are steps and the pad-row keys the step page; the pads are the keyboard, the octave is LEFT/RIGHT or the two octave pads |
| NEW PROJECT: the factory demo | An empty project (the factory sounds and mixer, every pan centred, no steps, scenes or macros). The demo is LOAD DEMO |

### Changed

- **The docs' screenshots are frames of the device build running in the emulator** (cl6x),
  redrawn by `tools/emulator_screens.sh`; the user manual, cheatsheet and walkthrough follow the
  redrawn screens (the ENV page, toasts, the live strip, tabs, MAX on SETUP).
- **The last text-list screens are drawn too.** RESAMPLE has a level meter in segments, draws the
  take column by column while it records and shows its length as a bar of its bars. SAMPLES keeps
  six rows and shows the file being heard as a tape under a playhead (its time and rate), or the
  track's own file with its window. SOUNDS draws the preset under the cursor as twenty bars against
  the track's knobs. CHAIN is the song as blocks on a lane with the playhead, KITS draws each slot's
  eight machines as MACHINE's pictures, KEYS shows the held notes, the chord they make and the four
  knobs as gauges, and PATTERN's track swing is eight bars. MENU, SETUP and PROJECTS no longer repeat
  the screen's name under its toast; HELP's title is a lit band.
- **The pattern and machine screens are pictures.** PROJECT's slots show all 128 patterns as a
  map, a block of 4 x 4 per bank: which hold a pattern, which plays and which is queued (it blinks),
  in every bank at once. Under it the shown bank's sixteen are drawn as their steps, eight track
  rows by sixteen columns, the playing one with its playhead. The key, the queue mode, the sample
  pool and how many of the bank's slots are used sit in two small lines at the top, and the page
  tabs (SLOT CHAIN PAT SETUP PROJS) at the bottom. MACHINE (FUNC+EDIT) draws the kit as eight
  pictures, every machine as a picture of its sound (the kick's falling sine, the hats' noise, the
  saws, the wavetable's frames, FM4's operators), and says what the track's machine is for and what
  it costs in voices and CPU.
- **EDIT and MIXER look like the drafts.** EDIT's four knobs are one line in the small font at the
  top (D at the bottom), and the picture takes the screen on every page of every machine: a drum's
  SRC draws the hit its knobs make and lights it as it plays; FLT draws the filter's curve over the
  live spectrum, and on a synth sweeps it after each note; AMP and ENV the envelope with a dot
  riding it; LFO its shape, its output strip and where its destination is; WAVE the waterfall;
  GRAIN the sample, the grains' window and the cloud; FX the lo-fi, the pan and the sends; ARP the
  run; OSC the oscillators, FM's algorithm and ratios. The bottom line says what moves the page's
  knobs (`LFO>CUT 40`), else its hint. MIXER's track pages are an eight-strip desk (meters with a
  held peak, faders, pan, sends; the four the knobs turn lettered), the duck pages dip with their
  source, DLY draws the echoes, REV the tail, ROUTE the routing, MST the draft's master page with a
  momentary LUFS reading, and EQ the kill EQ's curve. The lists keep their rows in the big font with
  the cursor's row lit; the step page draws the track's lane with the step's note on it, and CHAIN
  the song as a strip. docs/SCREENS.md has every screen's rows.
- **The ASR page is ENV and draws the whole envelope**: the amplitude's with DEC in it, and on the
  VA and WAVE machines the filter's under it with FDE. Same knobs (ATK SUS REL FSU).
- **GRAIN's AMP page has DEC on knob A**, as every other machine has: A DEC, B PIT, C SHP, D LVL.
  Only the knobs moved; kits load as they did.
- **REL ALL and LEN ALL are tested on the DSP** (`scenario_moveall`): the emulator turns encoders
  since Enaga 0.3.0. Each click's amount is logged, as the other notices the scenarios read are.
- **Code quality round (no change in sound or controls).** One set of integer clamps in core/,
  the project file names spelled once, CI checks CLAUDE.md's source rules
  (`tools/check_rules.sh`), the scenarios print their log path on a failed check, and the unit
  checklist's file sizes are the real ones (PROJECT.BIN 402 bytes, KIT.BIN 1,329).
- **The performance mixer goes back to rest faster.** A button that sends an effect or the
  loop's mix to 0 (tap VALUE, push VALUE + CLR, a new slot over the old one, letting go of a
  momentary push, leaving a loop, a LOCK jump) now rides out over at most a 1/16 at the tempo
  instead of the whole FX GLIDE; rides in keep FX GLIDE's length. OFF still cuts.
- **An LFO on TUN glides on VA and WAVE.** The pitch moves smoothly instead of in TUN's 0.375
  semitone steps, and a held note follows it (vibrato on a pad). Other machines step as before.
- **Cutoff movement stops at about 100 Hz everywhere (D9).** A scene morph or a macro that takes
  a cutoff down now stops where the LFO already did; only the knob (and a lock) closes the filter
  all the way. LFO depth on a cutoff is about 3 octaves either side at DEP 127, not 5.
- **FUNC + lower pad mutes every pad you press before the bar**, not only the last one; the same
  pad twice takes it back. Stopped, it mutes at once.
- **A cutoff stops at about 100 Hz (D9)** when an LFO or a lock sweeps it down, instead of
  shutting the sound off. A knob already set lower stays where it is.
- **Push VALUE + STEP 16 leaves the looper** like any other effect (D10): a finished loop falls
  silent but is kept, a count-in or a take is cancelled. Push VALUE + CLR, then STEP 16, for a
  new take.
- **44.1 kHz files load through a windowed-sinc resampler** instead of linear interpolation:
  the error at 10 kHz falls from -15 dB to -82 dB. Converting a 30 s stereo file takes about
  0.4 s on the unit (reading it from the card, 1.4 s); 48 and 96 kHz files load as before.
- **One filter on the synth machines (D8).** On VA MONO, VA POLY, WAVE MONO and WAVE POLY the FLTR
  page is now the synth's own filter, CUT RES ENV and the new **FDE** (filter decay: 0 keeps the
  old 0.55 x DEC, 1-127 its own time). The insert filter there is one knob, **TON** on SRC: 64
  flat, lower a low-pass, higher a high-pass. Older projects load their insert filter on these
  tracks as the nearest TON; its drive and resonance are dropped. Other machines are unchanged.
- **Velocity opens the synths' filter (D15).** Around the default velocity 100 (which sounds as
  before): harder is brighter, softer darker, by a per-machine amount. The GROWL preset lost
  its chain drive with the one filter and is quieter.

### Removed

- The performance mixer's flanger (its DSP and 8 KiB ring), with slot 13.

### Known limits

- Tested on one SmplTrek, with the cl6x build. On the 0.2.0 build (2026-11-22) the load stayed under 30% on the default beat, and MAX peaked at 84.3% in long, heavy play with no clicks or dropouts; a build from main boots on Enaga 0.3.0 (2026-11-25), but 0.4.0's load is not measured on the unit yet. Nothing added since 0.3.1 is
  checked on the unit yet. Every other load figure comes from the emulator, which models no caches.
- **Enaga 0.3.0 exactly.** Enaga's loader checks only the ABI number, which 0.2.0 and 0.3.0 share,
  so 0.4.0 on the 0.2.0 firmware loads and then misbehaves.
- WAVE POLY and FM4 share the **12 POLY voices** with VA POLY and that budget is provisional; the
  performance mixer, the looper, LOCK and LIVE RND are not saved; the looper borrows RESAMPLE's
  buffer; streamed samples play forward only; FREEZE is not saved; MIDI clock, SYNC and USB MIDI
  are lightly tested.

## [0.3.1] - 2026-11-23

An early beta: everything merged since 0.3.0, built for the same Enaga 0.2.0 firmware. The GRAIN
overhaul and the sample and machine fixes below have not been through the unit walkthrough
(docs/UNIT_CHECKLIST.md) yet. Release notes: [GitHub's v0.3.1 release](https://github.com/Devko/STRATA/releases/tag/v0.3.1).
Projects and kits from 0.1.0 to 0.3.0 open in 0.3.1; their GRN tracks play louder (see Changed).

### Added

- **GRAIN's ASR and OSC pages.** ATK, SUS and REL give a cloud a real envelope: with SUS up it
  swells, holds for the step's LEN or while a pad is held, and fades over REL. SCN moves the read
  head through the sample while the note sounds (up to twice real time; a time-stretch at any
  pitch), and PSP sprays each grain's pitch: a detune of up to a semitone, or up to half the
  grains an octave up for a shimmer. All at 0 is the machine as it was.
- **Eight GRN factory sounds:** CLOUD, PAD, FREEZE, SHIMMR, DRIFT, STRTCH, STUTTR, CHOPS. They
  leave POS and PIT alone. Switching a track to GRN loads CLOUD.

### Changed

- **GRAIN is easy to dial in.** About 6 dB louder at the same LVL (a cloud used to sit 11 dB
  under its own sample). PIT plays whole semitones (an octave up was 19 cents off). SIZ reaches
  680 ms (was 390 ms), from 8 ms. Every GRN knob shows its unit: `151MS`, `X4.3` grains in the
  air, `HOLD`, `D15`, `OCT25`. On a GRN track OK in EDIT opens its SOUNDS list and OK in MACHINE
  the sample browser. Older projects open; their GRN tracks play louder, with SIZ a little
  longer at the same knob and PIT on the nearest semitone.
- **Switching a track's machine loads that machine's default sound** (the first entry of its
  SOUNDS list; on SMP, the whole sample from its start). The knobs used to keep their positions,
  so the old machine's values leaked into the new one. FX (lo-fi, pan, sends), LFO and ARP stay;
  MID is untouched.

### Fixed

- A sample picked in the browser on a SMP track plays whole from its first frame. It used to
  keep the track's STA, SLC and DEC, so it started part way in (or on a slice chosen by the
  note) and DEC faded it out early. The pick now sets STA 0, LEN 127, SLC 1 and DEC 127 (hold).

### Known limits

- Tested on one SmplTrek, with the cl6x build. On the 0.2.0 build (2026-11-22) the load stayed under 30% on the default beat, and MAX peaked at 84.3% in long, heavy play with no clicks or dropouts; 0.3.x has not run on the unit yet. The changes above are not yet
  checked on the unit. Every other load figure comes from the emulator, which models no caches.
- The 0.3.0 limits stand: WAVE POLY and FM4 share the **12 POLY voices** with VA POLY and that
  budget is provisional, the performance mixer and the looper are not saved, the looper borrows
  RESAMPLE's buffer, streamed samples play forward only, FREEZE is not saved, MIDI clock, SYNC and
  USB MIDI are lightly tested, and on Enaga 0.2.0 unplug USB when driving gear from MIDI OUT.

## [0.3.0] - 2026-11-23

An early beta: everything merged since 0.2.0, built for the same Enaga 0.2.0 firmware. The
features below have not been through the unit walkthrough (docs/UNIT_CHECKLIST.md) yet. Release
notes: [GitHub's v0.3.0 release](https://github.com/Devko/STRATA/releases/tag/v0.3.0). Projects and kits from 0.1.0 and 0.2.0
open in 0.3.0; their VA tracks sound a little different (see Changed).

### Added

- **The performance mixer on VALUE.** Push VALUE and tap STEP 1-15 to pick one of fifteen master
  effects (LP and HP sweeps, HP riser, echo riser, echo freeze, reverb wash, stutter, tape stop,
  bass kill, pump, crush, noise riser, flanger, gate, build); VALUE is then its amount on every
  screen, 0 dry. Push VALUE + LEFT/RIGHT moves to the next effect, push VALUE + CLR turns
  everything off. One effect at a time; nothing of it is saved.
- **A master looper** on push VALUE + STEP 16: it records 1, 2, 4 or 8 bars of the mix (the FUNC
  menu's new LOOP LEN row) from the next bar line, and VALUE crossfades between the live beat and
  the loop. Effects picked afterwards play over the loop. It borrows RESAMPLE's buffer, so
  RESAMPLE and FREEZE wait while a loop is held.
- **A tap on VALUE resets it:** the picked effect's amount, the looper's mix or PERFORM's morph
  goes back to 0; FUNC + tap turns the DJ filter off. A hold of half a second or more resets
  nothing, and the tempo is never reset.
- **WAVE MONO and WAVE POLY**, two new machines: the VA voice with a wavetable oscillator. 16
  built-in tables of 16 frames (CLS, PWM, SYN, FMT, RSW, HRM, FLD, PHD, FM1, TIN, DGT, VOW, GRL,
  EPN, PLK, MLT), POS and MOT (envelope to position), WRP and DET on their OSC page, the ASR
  page, and 8 + 7 factory sounds. WAVE POLY shares the 12-voice POLY budget. A table is built
  the first time a track plays it (until then the voice plays only its sub), so nothing is added
  to the start-up.
- **FM4**, a four-operator FM machine: the eight classic algorithms, operator 4 feedback, an
  index envelope, a detuned second pair and keytracked brightness, for e-pianos, bells, glass,
  brass, organs and FM basses. Six voices with chords, in the shared 12-voice POLY budget, and 8
  factory sounds (EPIANO, BELL, BASS, BRASS, ORGAN, MALLET, PAD, GLASS).
- **The stock SmplTrek folders in the sample browser:** on a card the stock firmware has used,
  the top level adds `POOL/` (`/SmplTrek/Pool/Audio`) and `SMPLTREK/` (the whole tree, stock
  projects included). Read only.
- **The OSC page on VA MONO and VA POLY**, an eighth EDIT page: WAV (saw, square, pulse width),
  OS2 (off, a detuned second saw for chorus and Reese basses, or a hard-synced pulse +0 to +24
  semitones), SUB (sub level) and DRV (drive into the filter). Locks, scenes and macros work on
  all four; kits and scenes save them.
- **More factory sounds**: MNO adds ACIDSQ, FAT, REESE, SYNC and LEAD (12 in all), PLY adds BRASS
  (7). The SOUNDS list scrolls.

### Changed

- **RES works over the whole knob** and self-oscillates near the top (held at a steady level).
  It used to do little for its first three quarters, and LP24 barely resonated at all; LP24 now
  squelches as hard as LP12, so ACID squelches without hunting for the spot.
- **Accent** no longer adds resonance (it made accented notes boomy); it still opens the filter,
  raises the level and brings the noise and (in sync mode) the synced pulse forward.
- **Every MNO and PLY factory sound was remade** for the new voice, and the factory BASS and CHORD
  tracks use the OSC page (saw and sub, no synced pulse): rounder, and cheaper on the CPU.
- **Older projects change sound a little:** their VA tracks load WAV saw, OS2 off, SUB 102,
  DRV 0, without the old always-on synced pulse, and RES's new curve gives more resonance at the
  same knob value. OS2 at 114 (`S+19`) is close to the old bite.
- **Every file that cannot load whole now streams.** Files over 2 MiB are read in 2 MiB chunks
  (which frees 14.5 MiB of heap), and the ones that cannot be held whole, such as a file at
  another rate longer than 30 s, stream from the card instead of some showing `TOO LONG` or
  `NO ROOM`.

### Fixed

- A frozen track or a playing loop could run out of time for up to seven bars after a stop and
  start, a relocate or a tempo change; they now find their place on the next bar line.
- Recording a new looper take no longer cuts the old loop with a click: it plays on until the
  take starts, then fades out.
- A freeze the engine refused could leave FREEZE stuck waiting; it now says `FREEZE REFUSED`.
- WAVE's WRP no longer aliases on high notes.

### Known limits

- Tested on one SmplTrek, with the cl6x build. On the 0.2.0 build (2026-11-22) the load stayed under 30% on the default beat, and MAX peaked at 84.3% in long, heavy play with no clicks or dropouts; 0.3.0 itself has not run on the unit yet. The features above are not yet
  checked on the unit, and the CPU cost of WAVE, FM4, the mixer and the looper there is not
  measured. Every other load figure comes from the emulator, which models no caches.
- WAVE POLY and FM4 share the **12 POLY voices** with VA POLY, across all tracks; that budget and
  the CPU guard's thresholds are provisional.
- The performance mixer and the looper are not saved. The looper borrows RESAMPLE's buffer, so
  RESAMPLE and FREEZE wait while a loop is held, and it has no overdub yet.
- The other 0.2.0 limits stand: streamed samples play forward only, FREEZE is not saved, MIDI
  clock, SYNC and USB MIDI are lightly tested, and on Enaga 0.2.0 unplug USB when driving gear
  from MIDI OUT.

## [0.2.0] - 2026-11-23

An early beta: everything merged since 0.1.0, built for the same Enaga 0.2.0 firmware. It has run
on one unit, but the walkthrough for the new features (docs/UNIT_CHECKLIST.md) has not been done
yet. Release notes: [GitHub's v0.2.0 release](https://github.com/Devko/STRATA/releases/tag/v0.2.0). Projects and kits from 0.1.0
open in 0.2.0.

### Added

- **Help for the screen you are on.** Holding FUNC alone now shows help for the current screen
  rather than one page for all of them: what A-D do there, named as on the screen and in words
  (`B FMA FM AMOUNT`, `A SRC SOURCE TRACK`), and that screen's gestures (step page, hold-and-press
  LEN, MACRO LEARN, NOTE view, SLC AUTO, rename and delete, KEYS on the pads, the STEP lights).
  Keep holding FUNC and the screen keys (or LEFT/RIGHT) turn its pages; the last three are the
  old page's FUNC + each key and the upper pads, now with FUNC + a knob or pad.
- **CPU guard.** When the audio load stays high, STRATA sheds VA POLY voices (two a level, the
  quietest fading out first) and thins GRAIN clouds instead of risking an overrun. The bottom
  line shows `GUARD1` to `GUARD4` while it is up; it steps back down once the load falls.
- **Rename and delete projects** on the PROJECTS page: push B renames the project under the
  cursor, push C and then OK twice deletes it. Both are safe against a pulled card: a rename
  copies the project with `PROJECT.BIN` last before it deletes the old folder, and a delete
  removes `PROJECT.BIN` first. The open project cannot be deleted.
- **LEN on streamed samples:** a file streamed from the card now stops, or loops back, where LEN
  says. START, slices and reverse stay off for streamed files (docs/FEATURES.md says why).
- **Held notes and pads on VA MONO and VA POLY.** A seventh EDIT page, ASR: attack (to 5 s),
  sustain, release (to 8 s) and filter sustain. With SUS up a note holds while its KEYS pad, STEP
  key, track pad or MIDI note is held, or for its step's LEN, up to 64 steps. At 0 (and in every older
  project) the VAs sound exactly as before.
- **Factory sounds for one track.** OK in EDIT or MACHINE on a drum, VA MONO or VA POLY track
  opens SOUNDS: 6-7 ready-made sounds per machine (KCK 909, 808, DEEP, PUNCH, DIST, SOFT; MNO
  ROLL, ACID, SUB, PLUCK, GROWL, GLIDE, DRONE; and lists for SNR, HAT, PRC and PLY). OK loads one
  into that track only, with the beat running; AS WAS puts the track's own sound back. Pan, sends,
  lo-fi, LFO, ARP and the fader stay as they were.
- **A05 PAD**, a fifth factory pattern: four bars of held VA POLY chords (Cm9, Abmaj7, Ebmaj7,
  Gm7) that swell in and ring into each other, so the ASR page can be heard straight away. The
  pad is in the pattern's locks; the kit and A01-A04 are unchanged. New projects get it; an
  existing project keeps its own bank A.
- **Note length from the STEP keys:** hold a note's STEP and press a later one: its LEN reaches
  that step. The pair is still a range for CLR, copy, paste and A/B.
- **The step page answers A-D with its STEP still held:** C is LEN there, not a lock on CUT.
- **REC records how long a note was held** into its step's LEN, on SAMPLE, GRAIN, the VAs and MID.
- **Editable sidechain duck.** Three new MIXER pages after the faders: DCK 1-4 and DCK 5-8 set
  how far each track ducks (OFF to 100%), DUCK sets the source track, attack, hold and release.
  Saved in the kit; kits and projects from before open with the old fixed duck (track 1, 35%,
  3/40/120 ms). The delay, reverb, master and EQ pages are now three screen-key presses further on.
- **FREEZE a track** (FUNC menu, FREEZE): the track plays a 1-8 bar loop of its own machine from
  RAM, so a held pad or a dense GRAIN costs almost nothing while its insert chain, mix and sends
  stay live. Unfreeze is instant. Not saved: a reload, NEW or kit recall unfreezes.
- **Bounce one track:** in RESAMPLE, B picks `TRK 1`-`TRK 8` as the source, and the take is that
  track alone, mono, before its duck, fader, pan and sends.
- **64 MiB of sample memory for every project**, older ones included (was 32 MiB), so fewer files
  need to stream from the card.
- **KEYS on the pads:** the two pad rows play as a piano keyboard, with velocity, held notes and
  octave pads.
- **CLEAR PATTERN** in the FUNC menu: every track of the pattern in one press (OK twice), one
  undo. Sounds, lengths, speeds and swing stay.
- **NOTE view:** TUN and PIT read as a note name and turn a semitone a click; push the knob for
  the plain 0-127 value.
- **MACRO LEARN:** assign a parameter to a macro by pushing its knob in EDIT. The macro page says
  `FULL` and `n/4`, pressing the same STEP again removes a parameter, and EDIT shows
  `HELD BY MACRO` on a parameter a macro is holding.
- **STEP lights:** a trig's green shows its velocity, and a step with a condition blinks.
- **Track pads hold their note** while pressed when a VA's SUS is up.

### Changed

- **MACHINE: LEFT/RIGHT now move over the machine grid** (a column of three), the way UP/DOWN do.
  They used to change the track, so turning RIGHT for the next machine changed another track's
  machine. The track is on the pads and the screen keys, which now say `TRACK 2` and so on.
- **Morph at rest leaves the sound to the EDIT knobs.** After OK captured a scene, the morph held
  the capture over the kit even at position 0, so an EDIT knob moved the screen but not the
  sound. Now position 0 writes nothing, which also means parking the morph at 0 no longer
  recalls scene A.
- **The VA voice runs its three passes unfused** for now: cl6x rendered the fused loop slightly
  differently from GCC, so it is off until that is understood. It costs about 1.7 points of load.

### Fixed

- OK in RESAMPLE no longer retargets a take that is still being written.
- The FUNC menu no longer shows a MUTATE verdict that OK would not give.
- MACRO LEARN is easy to leave, and leaving it never clears the track.

### Known limits

- Tested on one SmplTrek, with the cl6x build. On the 2026-11-22 build the load stayed under 30% on the default beat, and MAX peaked at 84.3% in long, heavy play with no clicks or dropouts. The features above are not yet
  checked on the unit. Every other load figure comes from the emulator, which models no caches.
- The **CPU guard's** thresholds (70% average, 90% in one block, back below 55%) are provisional;
  nothing in the emulator reaches them.
- **12 VA POLY voices** are still shared by all tracks, and held ASR notes count against them for as
  long as they hold.
- A streamed sample honours LEN, but still plays forward only: no START, slices or reverse
  (docs/FEATURES.md, "Why streamed samples play forward only").
- FREEZE is not saved with the project.
- The other 0.1.0 limits stand: MIDI clock, SYNC and USB MIDI are lightly tested, and on Enaga 0.2.0
  unplug USB when driving gear from MIDI OUT.

## [0.1.0] - 2026-11-22

The first release: STRATA on a SmplTrek running Enaga 0.2.0. Early, and released so that people
with a unit can play it and report back. Release notes: [GitHub's v0.1.0 release](https://github.com/Devko/STRATA/releases/tag/v0.1.0).
How to play it: [docs/MANUAL.md](docs/MANUAL.md); how the controls are laid out:
[docs/CONTROLS.md](docs/CONTROLS.md); every control on one page:
[docs/CHEATSHEET.md](docs/CHEATSHEET.md). The manual and the cheatsheet have a labelled diagram
of the panel and screenshots of every screen.

### Requires

- A Sonicware SmplTrek with bootloader BOOT 1.0.17, running **Enaga 0.2.0** exactly. The app is
  built against Enaga's provisional ABI 0, and Enaga's loader checks only that number, so a
  different Enaga release may load STRATA and then misbehave.

### Added

**Controls**

- **One job per button group, in every mode** ([docs/CONTROLS.md](docs/CONTROLS.md)). The arrow
  pad moves the cursor (OK picks, CLR goes back); the two keys under the screen turn the screen's
  pages; the two keys at the ends of the upper pad row choose which sixteen the STEP keys mean
  (step page, octave or bank); knobs A-D turn the four values on screen and push for their switch.
- **FUNC + a function key does what is printed under it:** sampling, pool (the sample browser),
  system (the FUNC menu), ◀◀ restart, ▶▶ reset, fx (PERFORM) and rec src (MACHINE and kits).
  Plain FUNC chords are otherwise kept for moves made while playing.
- **The FUNC menu** (FUNC + HOME) holds the rare setup actions by name: save (FUNC + HOME, OK),
  save as, open, new and reload project, kits, sample reload, track speed, chain on/off, song or
  loop, auto-fill and record quantize.
- **HOME** always goes to GRID; tapped twice, to KEYS.
- **The lights say where you are:** a mode key is green on its screen and red on its FUNC screen,
  and the performance pads are always lit in their own colours. The upper pads are printed
  TRK 1-7, so each names itself on the screen when pressed, and FUNC held alone shows what every
  function key and pad does.

**Sound**

- **Eight tracks**, each one machine plus a fixed insert chain; any track can host any machine.
- **Nine machines:** KICK, SNARE (with a clap mode), HAT, PERC (2-operator FM), SAMPLE, GRAIN,
  VA MONO (accent, slide and glide), VA POLY (a chord per step, 13 chord types with inversions)
  and **MID**, which plays an outboard synth over MIDI and sends its knobs as CCs.
- **SAMPLE:** one-shot or 1-16 slices played by note, loop and reverse modes, and **SLC AUTO**,
  which cuts a played break at the hits it finds instead of evenly.
- **Inserts per track:** drive, multimode filter (LP, BP, HP, 12 or 24 dB), lo-fi, amp envelope,
  sidechain duck, pan and level.
- **One LFO per track:** six shapes, free (0.06-32 Hz) or synced (8 bars to 1/32, dotted and
  triplet), on any of the track's 16 parameters, and lockable, scene-able and macro-able like them.
- **An arpeggiator per track:** UP, DOWN, UP/DOWN, ORDER and RANDOM, 1/4 to 1/32T, 1-4 octaves and
  a gate length. It runs on sequenced steps (on VA POLY, through the step's chord) and on held
  KEYS keys.
- **Sends:** a tempo-synced ping-pong delay and a reverb, each with a second mode for ambient
  work: the **LONG** delay (up to 12 s, tape wow, diffusion, low cut) and the **HALL** reverb (a
  large, slowly moving tail with an octave-up shimmer).
- **Master:** a one-knob DJ filter, a three-band **kill EQ** (an isolator with kill switches,
  scene-able), a glue compressor and a limiter.

**Sequencer**

- Up to 64 steps per track, per-track length and speed (polymeter), pattern swing and **per-track
  swing**, micro-timing.
- Parameter locks (8 per step), trig conditions, probability, ratchets, note length, accent and
  slide.
- Live and motion recording with record quantize, a Euclidean generator, KEYS mode for playing in
  a scale, copy and paste, and 16 levels of undo.
- Banks A-H of 16 patterns, queued pattern changes, and a **chain** of up to 64 entries with
  repeats. **Song mode:** each chain entry can recall a mute state, and SONG plays the chain once
  and stops at the end.

**Performance**

- Seven performance pads: FILL, REPEAT (beat repeat), MUTE, SCENE A, SCENE B, THROW (delay or
  reverb) and MUTATE (seeded, keep or revert).
- 16 scenes with a morph between two of them, four macros of up to four targets each, eight mute
  states, and auto-fill.
- **Note repeat** on the pads, with pressure as velocity.
- **Tape stop** and **delay freeze**, both held.
- Pad pressure bends macro A.

**Samples, projects and the card**

- A **sample browser** on the unit for SAMPLE and GRAIN tracks: pick a WAV from `/SAMPLES` or
  `/RECORD` while the beat plays.
- WAV files of 8, 16 or 24 bits or 32-bit float, mono or stereo, at any sample rate. At 48 kHz a
  sample can be minutes long (up to 349 s, within the 32 MiB sample memory); at other rates up to
  30 s at 96 kHz. A file too big for memory **streams from the card** (up to four tracks at once).
- **Resampling:** record 1-8 bars of the master, or of an audio input (line, mic, Hi-Z), to a file
  or straight onto a track.
- **Projects:** autosave, background sample loading, and a **project browser** to open another
  project or save this one under a new name. A **kit library** of 16 kits on the card, shared by
  all projects.
- Everything lives on the SD card under `/ENAGA/DATA/STRATA/`. STRATA never writes the unit's flash.

**MIDI and sync**

- **MIDI out per track** on its own channel: steps, chords, ratchets, arp, pads, KEYS and MIDI in,
  each with its note-off; a second STOP sends All Notes Off.
- **MIDI in:** notes play the tracks and are held until their note-off, CC 16-31 set the track's
  parameters, and a program change queues a pattern.
- Follows the unit's clock: internal, MIDI clock or SYNC IN, chosen in the Enaga menu. Under an
  external clock STRATA refuses tempo edits and follows the transport.

**Factory content and display**

- **The factory project**, on first start and for every new project: a techno kit at 130 BPM in
  C minor, patterns A01 GROOVE, A02 GROOVE+, A03 BREAK and A04 PEAK, a chain that walks them
  (shipped off), scenes DUB, DARK and TENSION, three macros (B ACID, C DUB, D DRIVE; A is left
  free for pad pressure) and eight mute states.
- The audio load on the top line, and the highest load since PLAY (**MAX**) on the bottom line.

### Known limits

- Tested on one SmplTrek on 2026-11-22, with the cl6x build. The audio load stayed under 30% on the default beat, and MAX, the highest load since PLAY, peaked at 84.3% during long, heavy play with big effects and a lot going on, with no clicks or dropouts. Every other
  load figure comes from the
  emulator, which models no caches.
- VA POLY is the expensive machine: all tracks together share **12 VA POLY voices**. Past that,
  the quietest sounding voice is cut with a short fade. The number is provisional.
- MIDI clock, SYNC in and out, and USB MIDI are Enaga features that STRATA may be the first app to
  use on a unit. Expect rough edges there.
- MIDI out on Enaga 0.2.0: with USB connected to a computer that is not reading the SmplTrek's
  MIDI port, the MIDI OUT jack stops too. Enaga fixed it after 0.2.0 (`192f03f`); until a firmware
  release has it, unplug USB when driving gear from the jack.
- A streamed sample plays forward from its start on one voice: no start, length, slices or reverse.
- There is no delete or rename for projects on the unit: do it on a computer.
- The Lofi-12 XT and CyDrums are the same board, but STRATA has not run on either.
