# STRATA at a glance

What STRATA can do, in one page. How to play each part is in [MANUAL.md](MANUAL.md); which
parts have been checked on the unit is in [FEATURES.md](FEATURES.md).

## Design principles

From [SPEC.md](SPEC.md):

- **Performance first.** Every edit works while the transport runs and lands on the beat.
- **Two keys at most.** The common actions take one key, or FUNC plus one key.
- **Timing is sacred.** Steps are scheduled inside the audio callback against Enaga's clock and
  land on an exact sample. Screen or card activity never moves a note.
- **Controlled accidents.** Randomness is seeded, bounded and undoable.
- **Always restorable.** STRATA never writes the SPI flash. Everything lives on the SD card, so
  one official update restores the unit.

## Sound

Eight tracks. Each holds one machine followed by the same insert chain, and any track can host
any machine. The factory kit:

| Track | Machine | Role |
| :---: | --- | --- |
| 1 | **KICK** | A modern techno kick (sweep, click, drive and a held body cut at the next hit), tuned to the key |
| 2 | **SNARE** | Clap (the snare's clap mode) |
| 3 | **HAT** | Closed and open hats; the next hit closes an open one |
| 4 | **PERC** | Rimshot (2-operator FM) |
| 5 | **VA MONO** | Acid line, with accent and slide |
| 6 | **VA MONO** | Rolling bass, with accent and slide |
| 7 | **VA POLY** | Dub chord stabs, up to six notes a step |
| 8 | **SAMPLE** | A loop cut into slices |

- **Eleven machines:** KICK, SNARE, HAT, PERC, SAMPLE, GRAIN, VA MONO, VA POLY, WAVE MONO,
  WAVE POLY and FM4, plus **MID**, which plays an outboard synth over MIDI. The drums follow
  Mutable Instruments Plaits' models, reimplemented ([SOUND.md](SOUND.md)). Switching a track's
  machine loads that machine's default sound.
- **The drums, for techno:** KICK adds a knock, a top tick and a pitch drop (PNCH), a choke, a
  rumble and a held body (TAIL), and rolling ghost hits on a tempo division (TAPS); SNARE's
  claps get loose, uneven bursts (CLAP); HAT gets a cymbal's long tail and open hats from a
  step's length (CYM); PERC gets a noise layer for shakers and brushes (NOIS).
- **VA MONO and VA POLY:** saw or pulse, a second oscillator detuned or hard-synced, sub, drive,
  a resonant filter that self-oscillates, with its own envelope decay and opened by velocity, and
  an attack-sustain-release page for pads and drones.
- **WAVE MONO and WAVE POLY:** the same voice with 16 built-in wavetables (classic shapes, sync,
  formants, FM, e-piano, vowels, mallets and more), a position the envelope can sweep, and warp.
  The SCAN page moves the position with each note: once, looped, ping-pong, eased, random or
  drifting, free or synced, along a curve.
- **FM4:** four-operator FM in eight algorithms, with feedback and an index envelope, for
  e-pianos, bells, glass, brass, organs and FM basses; chords of up to six notes. The modulators
  can take three of the classic waves beside the sine, and an accent can brighten a note as well
  as lift it (OPS).
- **SAMPLE:** one-shot or slices by note, with SLC AUTO cutting a break at its hits or cuts placed
  by hand; or up to 16 files on one track as zones, the note picking the file, each with its own
  window, level, tuning, choke group and a loop that keeps to the bar.
- **GRAIN:** granular clouds from a sample, with its own envelope, a scan that time-stretches,
  a pitch spray up to an octave shimmer, and grains spread across the stereo field.
- **Factory sounds:** 135 ready-made sounds for the drums, the VAs, WAVE, FM4 and GRAIN, loaded
  into one track at a time while the beat plays. **Your own sounds** are saved by name (up to 16
  per machine) and load into any project; a sound also copies to another track, machine and all.
- **Per track:** drive, multimode filter (LP, BP, HP, 12 or 24 dB; one TON knob on the VA and
  WAVE machines, which have a filter of their own), lo-fi, amp envelope, its own echo (**SLAP**),
  sidechain duck, pan, width, level, an **LFO** (six shapes, free or synced, slowed down to a
  cycle of minutes), two **MOD slots**, a **choke group** and an **arpeggiator** with rhythms,
  accents, ratchets and fourteen factory arps. The **MIX** page puts the width, chorus send, SLAP
  and duck depth on knobs that can be locked, stored in a scene and swept by a macro.
- **Stereo width** on every track: on VA POLY, WAVE POLY and FM4 chord notes spread across the
  field, or each note in unison, two detuned voices panned hard left and right; on the mono
  machines the highs open up while the lows stay in the middle.
- **Sends and master:** a tempo-synced ping-pong delay with a LONG mode (up to 12 s, tape wow), a
  reverb with a HALL mode (shimmer) and a rumble stage under the sidechain duck, a stereo chorus, a DJ
  filter, a three-band kill EQ, a glue compressor, a push, a soft clipper, mono lows and a
  limiter. **LOUD** turns the loudness stages together on one knob.
- **The drum bus:** every KICK, SNARE, HAT and PERC track summed and treated as one instrument:
  drive, a boom tuned to the kick, glue compression and a lift for a quiet low end.
- **Line input:** whatever is on the INPUT jacks (line, mic, Hi-Z or USB audio) plays through the
  mix as a ninth channel, with its level, pan, tone, duck and the three sends.

## Sequencer

- Up to 64 steps per track, with per-track length, speed (16th-note triplets among them), swing
  (polymeter) and play mode
  (forward, reverse, ping-pong, or random steps or blocks, seeded), and micro-timing
- Parameter locks, trig conditions, probability, ratchets and rolls over a step's length,
  accents, slides and chords
- Key and scale per pattern (15 scales); notes on the VA, WAVE, FM4, GRAIN and unsliced SAMPLE
  tracks fold into the scale
- Live and motion recording (chords note for note, note-repeat rolls, a click and a count-in),
  **CATCH** to write in what was played with REC off, a Euclidean generator, and KEYS: both pad
  rows as a pressure-sensitive keyboard, with the pattern's scale lit or laid out as the key's own
  degrees (chords on a chord track), while the STEP keys stay steps
- 8 banks of 16 patterns with queued changes (hold PROJECT + STEP queues one from any screen),
  a pattern menu (copy, paste, clear, double), and a chain that becomes a song: SONG mode stops at
  the end
- **Song sections:** each chain entry can recall a mute state or an exact mute mask, put a scene
  on morph side B, snap or ride the morph, set ENERGY, TRANSPOSE and the tempo, and bring a kit
  of its own (eight song kits a project), read ahead so it lands on the first beat
- **Track Launch:** one track plays its part from another pattern while the others carry on
  (PROJECT twice); CAPTURE writes what plays into a free slot
- **ARR REC** writes a jam into the chain as you play it, a section for each change of pattern,
  mutes, scene, morph, ENERGY, TRANSPOSE or tempo, launched tracks included, to replay and edit
  afterwards; ARR UNDO swaps the chain from before the take back in
- **GENERATE** a kick, snare, hat or percussion part, a line or chord stabs in the key, and
  **EVOLVE** it every few loops, orbiting the part or drifting away from it (hold OK in GRID);
  **GEN ALL** writes every track at once, as a band: the bass off the kick, the lines in its gaps
- 16 levels of undo

## Performance

- Seven performance pads on the upper row: **FILL**, **REPEAT**, **MUTE**, **SCENE A**,
  **SCENE B**, **THROW** and **MUTATE**
- **A performance mixer on VALUE:** push VALUE and tap a STEP key to pick one of fourteen
  effects (filter sweeps, risers, echo freeze, reverb wash, mute bus, tape stop, bass kill, pump,
  crush, noise riser, gate, build), then turn VALUE to bring it in. STEP 13 puts the A/B scene
  morph on VALUE from any screen, and STEP 16 is a **looper** that records 1 to 8 bars of the
  mix and crossfades it against the live beat.
- Scenes with an A/B morph, four macros you set up by turning knobs (B, C and D ready in the
  demo project) and stored mute states
- Beat repeat, note repeat, **step stutter** (hold REPEAT and a STEP), delay and reverb throws,
  kill-EQ switches (FUNC + push D: all three at once), and seeded mutation you keep or revert
- **PERFORM's FUNC layer:** hold FUNC and the four knobs are **REL ALL** (every track's release),
  **LEN ALL** (every note's length), **VariSpeed** and **LIVE RND** (the beat shuffled in blocks),
  the gauges showing where each is
- **ENERGY:** FUNC + turn VALUE, on every screen: one knob from a breakdown to the peak: turned down, every track drops its weakest
  hits, hats first and kick last; turned up, quiet ghosts fill the empty off-beats. The pattern
  itself never changes
- **TRANSPOSE:** FUNC + the screen keys walk the melodic tracks through the key a step at a time
  (or by semitones), while the drums and sliced loops stay put
- **VariSpeed:** FUNC + turn C in PERFORM moves the tempo and every machine's pitch together, like a
  turntable, an octave either way
- **Tap tempo and nudge:** tap VALUE in time to set the tempo; FUNC + push VALUE + turn pushes
  the beat a little faster or slower for a moment, to line up by ear; **TEMPO GUARD** keeps a
  brushed VALUE off the tempo during a set
- Every project opens with the live layer at rest: no ENERGY, TRANSPOSE or VariSpeed carried over
- **LOCK:** store the live set of a pattern, change everything, and jump back in one tap; tap
  again to swap back
- **Freeze** a track to a loop in memory to save CPU, **resample** the master or an input (AUTO
  REC starts the take on the first sound), or **bounce** one track to a file or another track
- **JAM REC:** the finished master to a WAV on the card for as long as the set runs (up to
  3 h 51 min), started and stopped from the FUNC menu or with FUNC+REC twice; **STEMS:** every
  track and the send returns to the card in one pass, for mixing on a computer; **USB OUT 1-8:**
  each track on its own USB output while a computer records the unit's Multitrack device
- **The PERF lane:** timed moves stored with the project (an effect riding up, ENERGY climbing
  into the drop, a fill, a beat repeat, LIVE RND, a mute state), played by the chain on their
  steps so a song builds and drops by itself; hands take over a control until its next move

## Samples, projects and MIDI

- A sample browser on the unit that also reaches the stock firmware's sample pool and project
  folders; WAVs at any rate and depth; long files loaded in the background, and files too big
  for memory streamed from the card
- **PREP** on the unit: trim a sample onto zero crossings, cut the silence, normalize, place
  slices by hand, and write the result as a new file
- Projects with autosave, a project browser (open, save as, rename, delete, and the next song
  queued to follow the one playing), a kit library shared by all projects, and SAVE AS collecting
  every sample a project plays into its own folder
- **Starter content:** ten starter projects from techno to ambient and breakbeat, built into the
  app (ADD STARTERS), a sample pack of 105 files rendered by STRATA's own machines (from the card
  builder, or Enaga's Apps page and ADD SAMPLES), and a pack of kicks, rumble loops and drums
  rendered on a PC ([KICKPACK.md](KICKPACK.md))
- MIDI out per track; MIDI in for notes, CCs and program changes; follows the unit's clock
  (internal, MIDI clock or SYNC IN) and a MIDI song position; PROG CHG OUT sends each pattern
  change as a program change, so a second unit follows
- **Help on every screen:** hold FUNC for what the knobs and keys do where you are
- **Load you can read:** the DSP load on the top line, MAX and CLICKS (blocks heard as a click)
  on SETUP, and **BENCH**, which plays five fixed cases from the factory demo and writes their
  peak, mean and clicks to `BENCH.TXT`, for a figure that compares from one card to the next
- **A screen that shows the music:** bar.beat and a progress line on every screen, a strip of
  what is off rest, a master meter, the sample and its playheads under SAMPLE's and GRAIN's knobs,
  the envelopes their knobs shape, and every lock drawn against the kit value
