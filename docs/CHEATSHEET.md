# STRATA cheatsheet

Every gesture, screen and abbreviation, written from the key handlers and draw code in
`app/app.hpp`. Keys are named as printed on the SmplTrek. `FUNC+X` means hold
FUNC and press X; "hold STEP" means a STEP key held down while you do the rest.
[MANUAL.md](MANUAL.md) explains the concepts behind these and walks through a first beat.
[CONTROLS.md](CONTROLS.md) is the concept they follow: each group of buttons has one job in
every mode, and FUNC + a function key is the label printed under it.

## Key legend

![The SmplTrek panel with STRATA's button groups: screen, knobs, screen keys, arrow pad, function block, OK and CLR, STEP keys, pad-row keys, performance pads and track pads](screens/panel.svg)

| Panel label (SmplTrek) | Code / SPEC name | Where |
| --- | --- | --- |
| FUNC, REC, PROJECT, HOME | F1, F2, F3, F4 | Function block, upper row, left to right |
| PLAY, STOP, MIXER, EDIT | F5, F6, F7, F8 | Function block, lower row, left to right |
| OK, CLR | OK, CLR | Right of the function block |
| UP, DOWN, LEFT, RIGHT | the arrows | Cursor keys |
| Pad-row keys L / R | OCTAVE_LEFT / RIGHT | At the two ends of the upper pad row (printed as octave): which 16 the STEP keys mean |
| Screen keys L / R | SELECT_LEFT / RIGHT | The two buttons under the screen: the screen's pages |
| A, B, C, D | encoders A-D | Four knobs; each also pushes |
| VALUE | encoder 4 | The VALUE knob; it also pushes |
| STEP 1-16 | STEP keys | The 16 step buttons |
| Pads | lower 1-8, upper 1-7 | Lower row = tracks 1-8, upper row (printed TRK 1-7) = performance |

The Lofi-12 XT and CyDrums print other names on the function block; this sheet uses the SmplTrek's.
The F-key labels are from Enaga's `docs/hardware.md`, taken from the original firmware's test page.
The on-screen hints use the same names (`FUNC+EDIT: KITS`). Each function key's second
printed label (REC "sampling", PROJECT "pool", HOME "system" ...) is what FUNC + that key does.
Hold FUNC alone for a moment for help on the screen that is up: its knobs and gestures first,
then (screen keys while FUNC is held) FUNC + each function key, FUNC + a knob or pad, the upper
pads and the performance mixer.

## Modes: how to get there

| Mode | Keys | What it is for |
| --- | --- | --- |
| GRID | HOME (from anywhere) | All 8 tracks; STEP keys edit the selected track |
| KEYS | HOME twice quickly (double-tap) | The pads are a piano (lower white, upper black keys), the STEP keys steps, on the selected track |
| FUNC menu | FUNC+HOME ("system") | The project-wide rows in two parts. DO: save, GEN ALL (a part on every unmuted track, one undo level), JAM REC, ARR REC, CATCH, STEMS, ARR UNDO, save as, open, kits, new, reload, clear pattern, load demo. SET: click, count-in, REC MODE, quantize, auto-fill, FX glide, TRANSPOSE (scale or semitones), loop length, chain, song, PROG CHG OUT, TEMPO GUARD, KEYS LAYOUT. The screen keys jump between the parts |
| EDIT | EDIT | The selected track's sound: pages SRC, FLTR, AMP, FX, LFO, ARP, and on the VA, WAVE, FM4 and GRAIN machines ENV and OSC, SCAN on the WAVE machines, OPS on FM4, ANLG on the VAs, and MIX on every machine |
| MACHINE | FUNC+EDIT | Pick the machine on each track, and its MIDI OUT channel |
| KIT | FUNC+EDIT twice, or the menu's KITS | Save and recall whole kits: 16 slots on the card, shared by all projects |
| SAMPLES | FUNC+PROJECT ("pool"), or OK in EDIT or MACHINE on a SMP track, OK in MACHINE on a GRN track | Pick the track's WAV from `/SAMPLES` or `/RECORD`; FUNC+OK adds it as the track's next zone (SMP) |
| SOUNDS | OK in EDIT or MACHINE on a drum, VA, WAVE or FM4 track; OK in EDIT on a GRN track | Load a factory sound or one of your own into that track only; AS WAS puts yours back. FUNC+DOWN saves the track's sound as your own, FUNC+UP copies it for the PASTE row |
| MIXER | MIXER | Levels, the sidechain duck, stereo width, delay, reverb, routing, chorus, master, kill EQ |
| PERFORM | FUNC+MIXER | Scenes, morph, macros, mutation |
| Track menu | **Hold OK** in GRID or KEYS (a tap says `HOLD OK: TRACK MENU`) | The selected track's rows: GENERATE a part of the track's TYPE: KICK, SNARE, HATS, PERC, MONO or POLY (DENSITY, RANGE, LEAP or FILL, WHAT); EVOLVE every 1-8 loops (mutation MIX: a different one each turn), ORBIT or DRIFT, KEEP or HOME, saved with the project; SPEED, PLAY, FREEZE, RELOAD SAMPLE, ZONES (the screen keys jump group to group: GEN, EVOLVE, PLAY, SAMPLE, CAPTURE; ZONES: a SAMPLE track's zones: A or B opens PREP for START and END, C LVL, D TUN, push A MODE, push B CHK, push C PREP, push D file, OK held twice remove, CLR back); PREP (trim and NORM a SAMPLE track's file or a zone: A STA, B END onto zero crossings, C ZOOM, D GAIN, push A/B cut silence, push C hear, push D NORM to -1 dBFS; screen key RIGHT: SLICE, push D EVEN/AUTO/MAN, LEFT/RIGHT a point, A move, push A onto a hit, push C hear, OK add at the playhead while push C plays (else halfway), push B twice remove; CLR back on every PREP page; RIGHT again: WRITE, OK twice writes START..END with GAIN to NAME-E1.WAV in the project's SAMPLES or /RECORD and the track plays it); CAPTURE (what plays, launched lanes too, into the first free slot) |
| PROJECT | PROJECT | Banks and patterns, key and scale, the card. On the slots: **hold OK** for the pattern menu (COPY, PASTE, CLEAR, DOUBLE; OK runs, PASTE/CLEAR/DOUBLE twice). Shortcuts: FUNC+UP copies, FUNC+DOWN twice pastes, FUNC+LEFT twice clears. From any screen: hold PROJECT + STEP queues that slot |
| CHAIN | PROJECT, then screen key RIGHT | The pattern chain as a list; while it plays the cursor follows the playing entry until UP, DOWN or an edit |
| PATTERN | PROJECT, screen key RIGHT twice | Master length (LEN), swing (SWG), FEEL and each track's own swing of the playing pattern |
| SETUP | PROJECT, screen key RIGHT three times | Record quantize; shows clock and MIDI settings; OK twice runs BENCH, the unit's load figures to `BENCH.TXT` (D: bars a case) |
| PROJECTS | PROJECT, screen key RIGHT four times, or the menu's OPEN PROJECT | Open another project from the card, queue the next song, save this one under a new name, rename or delete one |
| LAUNCH | PROJECT twice quickly | Each track from another pattern: STEP launches that slot on the selected track (or held pads, silent here), CLR back to its own part, push B pins, **hold OK** CAPTUREs what plays into a free slot. A launched track is READ ONLY, but COPY copies the part it plays |
| RESAMPLE | FUNC+REC ("sampling") | Record the output, or the audio input, to a file or a track: 1-8 bars, or FREE (OK to OK); a take put on a SAMPLE track opens PREP |
| Step page | Hold STEP + OK | One step's own fields (opens over GRID) |
| Enaga menu | FUNC+POWER | CLOCK SRC, CLOCK/SYNC OUT, MIDI CH |

## Screens

Frames of the device build (cl6x) running in the emulator, the factory project playing
(`tools/emulator_screens.sh` redraws them; MUTATE and SCENE are the host build's draw, as the
emulator has no pads; SECTION and EDIT SCAN, which need a chain entry with fields and a WAVE track,
are kept from their own captures). The cheatsheet's "The screen" table below explains what
each line means.

<table>
<tr><td align="center"><img src="screens/grid.png" width="200" alt="GRID"><br><sub>GRID</sub></td><td align="center"><img src="screens/keys.png" width="200" alt="KEYS (HOME twice)"><br><sub>KEYS (HOME twice)</sub></td><td align="center"><img src="screens/step.png" width="200" alt="Step page (hold STEP + OK)"><br><sub>Step page (hold STEP + OK)</sub></td></tr>
<tr><td align="center"><img src="screens/edit.png" width="200" alt="EDIT, SRC"><br><sub>EDIT, SRC</sub></td><td align="center"><img src="screens/edit_fltr.png" width="200" alt="EDIT, FLTR"><br><sub>EDIT, FLTR</sub></td><td align="center"><img src="screens/edit_amp.png" width="200" alt="EDIT, AMP"><br><sub>EDIT, AMP</sub></td></tr>
<tr><td align="center"><img src="screens/edit_fx.png" width="200" alt="EDIT, FX"><br><sub>EDIT, FX</sub></td><td align="center"><img src="screens/edit_lfo.png" width="200" alt="EDIT, LFO"><br><sub>EDIT, LFO</sub></td><td align="center"><img src="screens/edit_arp.png" width="200" alt="EDIT, ARP"><br><sub>EDIT, ARP</sub></td></tr>
<tr><td align="center"><img src="screens/machine.png" width="200" alt="MACHINE (FUNC+EDIT)"><br><sub>MACHINE (FUNC+EDIT)</sub></td><td align="center"><img src="screens/kit.png" width="200" alt="KIT (FUNC+EDIT twice)"><br><sub>KIT (FUNC+EDIT twice)</sub></td><td align="center"><img src="screens/samples.png" width="200" alt="SAMPLES (FUNC+PROJECT)"><br><sub>SAMPLES (FUNC+PROJECT)</sub></td></tr>
<tr><td align="center"><img src="screens/mixer.png" width="200" alt="MIXER, TRK 1-4"><br><sub>MIXER, TRK 1-4</sub></td><td align="center"><img src="screens/mixer_dly.png" width="200" alt="MIXER, DLY"><br><sub>MIXER, DLY</sub></td><td align="center"><img src="screens/mixer_mst.png" width="200" alt="MIXER, MST"><br><sub>MIXER, MST</sub></td></tr>
<tr><td align="center"><img src="screens/mixer_eq.png" width="200" alt="MIXER, EQ"><br><sub>MIXER, EQ</sub></td><td align="center"><img src="screens/perform.png" width="200" alt="PERFORM (FUNC+MIXER)"><br><sub>PERFORM (FUNC+MIXER)</sub></td><td align="center"><img src="screens/resample.png" width="200" alt="RESAMPLE (FUNC+REC)"><br><sub>RESAMPLE (FUNC+REC)</sub></td></tr>
<tr><td align="center"><img src="screens/project.png" width="200" alt="PROJECT"><br><sub>PROJECT</sub></td><td align="center"><img src="screens/chain.png" width="200" alt="CHAIN"><br><sub>CHAIN</sub></td><td align="center"><img src="screens/pattern.png" width="200" alt="PATTERN"><br><sub>PATTERN</sub></td></tr>
<tr><td align="center"><img src="screens/setup.png" width="200" alt="SETUP"><br><sub>SETUP</sub></td><td align="center"><img src="screens/projects.png" width="200" alt="PROJECTS"><br><sub>PROJECTS</sub></td><td align="center"><img src="screens/menu.png" width="200" alt="FUNC menu (FUNC+HOME)"><br><sub>FUNC menu (FUNC+HOME)</sub></td></tr>
<tr><td align="center"><img src="screens/help.png" width="200" alt="FUNC held alone on GRID"><br><sub>FUNC held alone (GRID)</sub></td><td align="center"><img src="screens/mutate.png" width="200" alt="MUTATE pressed"><br><sub>MUTATE pressed</sub></td><td align="center"><img src="screens/scene.png" width="200" alt="SCENE A held"><br><sub>SCENE A held</sub></td></tr>
<tr><td align="center"><img src="screens/help_keys.png" width="200" alt="FUNC held, RIGHT to FUNC + KEY"><br><sub>FUNC held, RIGHT: FUNC + KEY</sub></td><td align="center"><img src="screens/trackmenu.png" width="200" alt="Track menu (hold OK in GRID)"><br><sub>Track menu (hold OK)</sub></td><td align="center"><img src="screens/sounds.png" width="200" alt="SOUNDS (OK in MACHINE)"><br><sub>SOUNDS</sub></td></tr>
<tr><td align="center"><img src="screens/edit_scan.png" width="200" alt="EDIT, SCAN on WAVE MONO"><br><sub>EDIT, SCAN (WAVE)</sub></td><td align="center"><img src="screens/mixer_in.png" width="200" alt="MIXER, IN"><br><sub>MIXER, IN (line input)</sub></td><td align="center"><img src="screens/section.png" width="200" alt="SECTION (push A on CHAIN), MOVE page"><br><sub>SECTION, MOVE</sub></td></tr>
<tr><td align="center"><img src="screens/launch.png" width="200" alt="LAUNCH (PROJECT twice), track 3 playing A02"><br><sub>LAUNCH (PROJECT twice)</sub></td><td align="center"><img src="screens/perform_func.png" width="200" alt="PERFORM with FUNC held: REL LEN VS RND"><br><sub>PERFORM, FUNC held</sub></td><td align="center"><img src="screens/transpose.png" width="200" alt="FUNC + SEL> on GRID: TRANSPOSE +2 IN KEY"><br><sub>TRANSPOSE (FUNC + SEL>)</sub></td></tr>
<tr><td align="center"><img src="screens/energy.png" width="200" alt="FUNC + turn VALUE: ENERGY +12"><br><sub>ENERGY (FUNC + VALUE)</sub></td><td align="center"><img src="screens/edit_mix.png" width="200" alt="EDIT, MIX on the hat track"><br><sub>EDIT, MIX</sub></td><td align="center"><img src="screens/mixer_clip.png" width="200" alt="MIXER, CLIP: CLP MNO LUD"><br><sub>MIXER, CLIP (LOUD)</sub></td></tr>
<tr><td align="center"><img src="screens/mixer_drums.png" width="200" alt="MIXER, DRUMS: the drum bus"><br><sub>MIXER, DRUMS</sub></td><td align="center"><img src="screens/zones.png" width="200" alt="ZONES (track menu) on a SAMPLE track of four zones"><br><sub>ZONES</sub></td><td align="center"><img src="screens/prep.png" width="200" alt="PREP (track menu) on a take"><br><sub>PREP</sub></td></tr>
<tr><td align="center"><img src="screens/prep_slice.png" width="200" alt="PREP, SLICE: MAN points"><br><sub>PREP, SLICE</sub></td><td align="center"><img src="screens/prep_write.png" width="200" alt="PREP, WRITE"><br><sub>PREP, WRITE</sub></td><td align="center"><img src="screens/resample_auto.png" width="200" alt="RESAMPLE, AUTO REC from LINE"><br><sub>RESAMPLE, AUTO REC</sub></td></tr>
</table>

## Keys that work everywhere

| Keys | Action |
| --- | --- |
| PLAY / STOP | Play / stop. STOP again cuts the tails. Refused under an outside clock (EXT CLOCK) |
| FUNC+PLAY | Restart from step 1, playing or not (RESTART) |
| FUNC+STOP | Stop, cut the tails, drop a queued change, back to step 1, a running chain back to its first entry (RESET) |
| REC | Live record on/off (REC on the edit line, REC lit red) |
| FUNC+HOME, OK | Save the project (the FUNC menu opens on SAVE) |
| FUNC+CLR / FUNC+OK | Undo / redo, in every mode and page |
| VALUE turn | Tempo, 20-300 BPM in 0.1 steps (PERFORM: morph). With a performance effect picked: its amount (below) |
| VALUE push + turn | Pattern swing |
| Tap VALUE, three times or more | Tap tempo where VALUE turns the tempo (`TAP 128.0`) once two gaps agree, from the last four taps; a 2 s gap starts again |
| FUNC + SEL< / SEL> | **TRANSPOSE**: the melodic tracks (VAs, WAVEs, FM4, GRAIN, unsliced SAMPLE) a scale step down / up, -12..+12, on every screen (`TRANSPOSE +2 IN KEY`); the FUNC menu's TRANSPOSE row on SEMI makes it semitones, the key moving too (`TRANSPOSE +3 C`). Both screen keys together back to 0. Drums, sliced samples and MID stay. Not saved; in a LOCK |
| FUNC + VALUE turn | **ENERGY**, on every screen (with TEMPO GUARD on, the plain turn too, where VALUE would be the tempo): from a breakdown (-64) to the peak (+64), two counts a click (`ENERGY -20`). Rest is a detent; FUNC + tap VALUE (no effect picked) drops back to 0. A turn keeps FUNC's layer until the knob rests, so FUNC let go mid-turn moves no tempo |
| FUNC + push VALUE + turn | Nudge: 4% faster or slower for 250 ms a detent, then back to the set tempo (`NUDGE FASTER`) |
| Push VALUE + STEP, CLR, LEFT/RIGHT | The performance mixer (below) |
| FUNC + push A / B / C | Master kill EQ: kill LOW / MID / HI, again to bring it back (`KILL LOW`, `LOW BACK`). Performance only: not saved, and a load brings every band back |
| FUNC + push D | All three bands out (`KILL ALL`); with all three out, all back (`ALL BANDS BACK`). PERFORM too |
| FUNC + pad-row L/R | Selected track's length (polymeter), on every screen but the menu; hold to repeat |
| Arrow pad | UP/DOWN move through rows, LEFT/RIGHT sideways, OK picks, CLR goes back |
| Screen keys L/R | The screen's pages (on GRID and KEYS: the EDIT page A-D turn); with FUNC, TRANSPOSE |
| Pad-row keys L/R | Which 16 the STEP keys mean: step page (GRID, KEYS, PERFORM, EDIT and the other editing screens), bank (PROJECT, CHAIN) |
| FUNC + UP / DOWN | Copy / paste while editing; in the card lists, read again / store here |
| FUNC tapped alone | `HOLD FUNC: HELP`: the reminder that the help is there |
| FUNC held alone | Help for this screen: what A-D do here and its gestures. Keep holding FUNC: LEFT/RIGHT turn the pages; the last five are FUNC + each function key, FUNC + a knob or pad, the upper pads, and the VALUE mixer's gestures and slots |

## Pads

The upper pads are printed TRK 1-7, but in STRATA they are the performance pads. Each is lit
dim in its own colour (FILL white, REPEAT cyan, MUTE red, SCENE A green, SCENE B blue, THROW
amber, MUTATE violet), bright while held or while its mode is on, and names itself on the
screen when pressed.

| Pad | Plain | With FUNC / held |
| --- | --- | --- |
| Lower 1-8 | Select the track and play its root note; pressure bends macro A up | FUNC: mute or unmute on the next bar. In NOTE RPT: rolls while held at REPEAT's rate, pressure is the velocity, LEFT/RIGHT change the rate (`ROLL 1/32`) |
| Upper 1 FILL (printed TRK 1) | Fill while held. Held + tap STEP: a FILL trig on the selected track (`FILL TRIG`; again: `FILL TRIG OFF`) | FUNC: NOTE RPT on/off (`NOTE RPT`, `PADS PLAY`; `NRPT` on PERFORM's bar line) |
| Upper 2 REPEAT (TRK 2) | Beat repeat while held; VALUE or LEFT/RIGHT pick the rate 1/4 ... 1/32 (`REPEAT 1/8T`). Held + hold STEP n: step stutter, every track loops its step n at the rate (`STUTTER 5 1/16`) until the STEP or REPEAT comes up | FUNC at the press: pitch drops. FUNC + STEP under REPEAT: stutter the selected track only |
| Upper 3 MUTE (TRK 3) | Toggles MUTE MODE: lower pads mute at once | In MUTE MODE: STEP 1-8 recall a mute state, FUNC+STEP on the next bar, push VALUE+STEP stores |
| Upper 4/5 SCENE A/B (TRK 4/5) | Hold + STEP 1-16 picks that side's scene | In PERFORM: hold + OK captures the selected track only, hold + CLR erases the scene |
| Upper 6 THROW (TRK 6) | Delay throw while held | FUNC: reverb throw |
| Upper 7 MUTATE (TRK 7) | Mutates the selected track (type and amount set in PERFORM): `MUTATE T1 VELOCITY`, then `OK KEEPS CLR REVERTS` with the pad bright until OK keeps it or CLR reverts it. Any other edit also keeps it. `T1 NOTHING TO MUTATE`: nothing changed (empty track, amount 0). VELOCITY, the default, is subtle on drums; ROT or DENSITY show on the grid | FUNC, held 0.5 s: **LOCK** the playing pattern (`LOCK A01 STORED`). FUNC, tapped: jump to its lock at once (`BACK TO LOCK A01`), again to swap back (`SWAPPED BACK A01`). Pattern, each track's launch (kept apart from it), sound, faders, sends, master, mutes, morph and macro positions; not the machines, samples, tempo or mixer. RAM only. The top line shows `L`, or `L+` once changed |

OK and CLR answer a mutation in any mode but PROJECT, KIT, SAMPLES and RESAMPLE, and not while
a STEP, a range or a scene pad is held: there they keep their own jobs.

## The performance mixer (VALUE)

VALUE becomes a crossfader from the dry mix into one effect, on every screen. One effect plays at
a time; nothing of it is saved or undone.

| Gesture | Action |
| --- | --- |
| Push VALUE + STEP 1-15 | Pick that effect (`4 ECHO RISER`); VALUE is now its amount, 0 dry. The same STEP again lets go, on the release (`FX OFF: VALUE TEMPO`) |
| Push VALUE + hold the picked STEP | Held 0.3 s: the effect rises to 127 over FX GLIDE while held and rides out to 0 over a 1/16 on release |
| Push VALUE + STEP 13 | The A/B morph on any screen (`MORPH 64`), the effect that was up left as it is. Again: let go, the morph stays (`MORPH KEPT: VALUE TEMPO`) |
| Push VALUE + STEP 16 | The looper: records LOOP LEN bars (FUNC menu, 1/2/4/8, default 4) of the mix from the next bar line; then VALUE is the loop's mix, 0 live, 127 loop only (`LOOP MIX 64`). Again: leaves the looper (`LOOP OFF`; the loop is kept, silent, and VALUE + CLR throws it away for a new take; during the count-in or the take, `LOOP CANCELLED`). Effects picked after it play over the loop |
| Push VALUE + LEFT / RIGHT | Previous / next effect, keeping the amount (crossfaded over FX GLIDE) |
| Tap VALUE (let go within 0.5 s) | Back to 0, riding out over at most a 1/16: the effect's amount, the loop's mix; or the morph (`MORPH 0`, in PERFORM or with slot 13 picked). Never swing; where VALUE is the tempo, a tap is tap tempo. FUNC + tap: a cut; with no effect picked, ENERGY back to 0 |
| Push VALUE + CLR | Everything off, loop mix 0, riding (`FX OFF`); again: the loop is thrown away (`LOOP CLEARED`) |
| FUNC menu FX GLIDE | How long those button jumps (and a slot change, leaving a playing loop, a LOCK jump) ride: OFF, 1/16, 1 BEAT (default), 1 BAR; back to 0 they take at most a 1/16. Turning VALUE never glides |
| VALUE held | The STEP keys show the slots: dim amber, the effect that is up bright amber, the one VALUE is on bright green; STEP 16 red blinking armed, red recording, green holding a loop |

Slots: 1 LP SWEEP · 2 HP SWEEP · 3 HP RISER · 4 ECHO RISER · 5 ECHO FREEZE · 6 REVERB WASH ·
7 MUTE BUS · 8 TAPE STOP · 9 BASS KILL · 10 PUMP · 11 CRUSH · 12 NOISE RISER · 13 MORPH ·
14 GATE · 15 BUILD · 16 LOOPER. While a loop is held, RESAMPLE and FREEZE say
`LOOP HOLDS BUFFER`. In MUTE MODE, push VALUE + STEP 1-8 stores a mute state instead.

## Step editing (GRID, KEYS, PERFORM, EDIT, MIXER, MACHINE, RESAMPLE)

| Gesture | Action |
| --- | --- |
| Tap STEP | Toggle trig. FUNC + tap: toggle trigless (locks, no note) |
| Pad-row L/R (or LEFT/RIGHT on GRID) | Step page 1-4 (64 steps), round from 4 to 1 |
| Hold STEP + turn A-D | Lock that parameter of the current EDIT page on the step |
| Hold STEP + push A-D | Remove that parameter from the step: its lock, range and slide (LOCK CLEARED) |
| Hold STEP + FUNC + turn A-D | That parameter's random range on the step: each pass a new value within it (`R20` on the lock line); 0 removes it |
| Hold STEP + FUNC + push A-D | Slide that lock to the next step that plays (`SLIDE ON` / `SLIDE OFF`; `/` on the lock line). No lock yet: locks the track's value first |
| Push the TUN / PIT knob (EDIT, GRID, KEYS) | NOTE view on / off: TUN as a note (where it puts C-4), a semitone a click (`TUN AS NOTES`), or as 0-127, a count a click (`TUN AS NUMBERS`). `+` / `-` after a note: the byte is 5 cents or more sharp / flat of it |
| Hold STEP + turn VALUE | Set the step's note |
| Hold STEP + OK | Open the step page on that step (keep holding or let go: A-D are the page's fields) |
| Hold STEP + FILL / REPEAT / MUTE / MUTATE | That step's condition FILL > NOT FILL > none / ratchet 2 > 3 > 4 > off / A:B 1:2 > 2:2 > 1:4 > 4:4 > none / probability 75 > 50 > 25 > 100% (`STEP 5 PROB 50%`). Pad first performs instead |
| Hold STEP + THROW / FUNC + THROW | A lock of that step's delay / reverb send at full, again off (`STEP 5 DLY FULL`): a throw written into the pattern |
| Hold a note's STEP + press a later STEP | LEN up to the end of that step (`LEN 4 STP`), set when you let go; CLR, copy or a knob instead uses the pair as a range |
| Hold STEP + CLR | Clear the step |
| Hold STEP + UP / DOWN | Copy / paste the step |
| Hold two STEPs | Select the range between them (SEL a-b). Held on a note, the later key also sets its LEN (above) |
| Range + CLR / FUNC+UP / FUNC+DOWN | Clear / copy / paste the range |
| Range + A / B | Transpose / nudge micro-timing of the range |
| CLR, nothing held | Clear the whole track (FUNC+CLR brings it back) |
| FUNC+HOME, CLEAR PATTERN, OK twice | Clear every track of the pattern; sounds, lengths and speeds stay (FUNC+CLR brings it back) |
| FUNC+UP / FUNC+DOWN, nothing held | Copy / paste the whole track |
| REC on, playing, turn A-D | Motion record: locks land on the playing step |
| FUNC + A / B / C (GRID) | Euclidean fill: hits, steps, rotation (EUC h/s Rn) |

**Step page.** A-D edit four fields; the screen keys flip the three field pages; LEFT/RIGHT move
to the previous/next step; OK or CLR close it.
Page 1 NOTE VEL LEN MICR, page 2 PROB COND RTCH RAMP, page 3 ACNT SLID CHRD.

## Per mode

| Mode | UP / DOWN | LEFT / RIGHT | Screen keys L/R | Pad-row L/R | A-D | OK / CLR | FUNC + arrow |
| --- | --- | --- | --- | --- | --- | --- | --- |
| GRID | Track | Step page 1-4 | EDIT page (for A-D) | Step page | Current EDIT page params | — / clear | Copy / paste |
| EDIT | Track | Page SRC FLTR AMP FX LFO ARP ENV OSC SCAN MIX | Page | Step page | The page's 4 params | SMP: open SAMPLES; drums, synths and GRN: open SOUNDS / clear | Copy / paste |
| KEYS | Track | Octave (OCT 0-7) | EDIT page (for A-D) | Step page | Current EDIT page params | — | Copy / paste |
| MACHINE | Machine | Machine column (3 over) | Track | Step page | A: machine, B: MIDI OUT channel (OFF, 1-16) | SMP/GRN: open SAMPLES; drums and synths: open SOUNDS / — | Copy / paste |
| KIT | Slot | Page of 8 slots | Page of 8 slots | — | A: slot | Recall (twice) / back to MACHINE | DOWN: save here, UP: read the card again |
| MIXER | Group of pages: TRK DCK WID DLY REV CHO IN RUMBLE MST | Page (23) | Page | Step page | Levels or page fields; on EQ, push A-C kills a band; on DLY+ and REV+, push A flips the mode; on WID and CHO 1-4 / 5-8, push A-D steps that track's width or send (OFF, 48, 96 / OFF, 64) | — / clear | Copy / paste |
| SAMPLES | Entry | Page of 8 | Page of 8 | — | A: entry; push A: hear the file (twice while playing) / stop | Load file or open folder / up a folder (at the top: back) | UP: read the folder again |
| SOUNDS | Entry | First / last entry | Track | — | A: entry; push B / C: rename / delete your own | Load into the track (AS WAS: put yours back; PASTE: the copied sound) / back | Copy the sound / save it as your own |
| RESAMPLE | Bars 1/2/4/8 or FREE | Destination FILE, TRK 1-8 | Destination | Step page | A: bars, B: source, C: input level, D: AUTO REC threshold (inputs) | Arm / cancel; OK stops a FREE take | Copy / paste |
| PROJECT | Slot cursor by row | Slot cursor | Page: PROJECT CHAIN PATTERN SETUP PROJECTS | Bank A-H | A: queue mode, B: key, C: scale | Queue slot / cancel queue | — (FUNC menu) |
| CHAIN | Entry | Entry's pattern -/+ | Page | Bank A-H | A: repeats X1-X16, B: mute recall --/M1-M8; push A: SECTION view | Add entry / remove entry (twice; empty: back) | — (FUNC menu) |
| SECTION | Entry | Entry's pattern -/+ | SECT / MOVE / KIT | Bank A-H | SECT: PAT REP MUT SCN, MOVE: MRP NRG BPM TRN, KIT: A song kit K1-K8; push: field to -- | Back (hold: fill from what plays) / back | — |
| PATTERN | Change field -/+ | Field LEN / SWG / FEEL / track 1-8 swing | Page | Bank A-H | A: LEN 1-64, B: SWG, C: track swing (PAT, 50-75), D: FEEL (OFF, DRIFT 1-6, WAVE 1-6) | — / back | — |
| PERFORM | Mutation type | Macro A-D | Mutate amount (±10) | Step page | Macros A-D (push: MACRO LEARN; FUNC + A: REL ALL, FUNC + B: LEN ALL, FUNC + C: VariSpeed, FUNC + D: LIVE RND; held FUNC names them on the gauges; FUNC + lower pad: track in/out of LIVE RND) | Capture scene / clear macro | — (auto-fill: FUNC menu) |
| FUNC menu | Row | Change a setting row | — | — | A: row, B: change | Run the row / close | — |

**STEP lights:** a trig is green as bright as its velocity (soft, medium, loud, accent), blinks with a condition or probability, is amber with locks; red = trigless, bright red = the playhead.
**KEYS:** the pads are a piano: lower 1-8 C D E F G A B C, upper C# D# (octave down) F# G# A# (octave up), at the pad's velocity, held while down, pressure bends macro A; lit as a keyboard (root bright, scale dim, held white); FUNC + pad keeps its usual job. The STEP keys are the track's steps, as on GRID, and the pad-row keys their step page; LEFT/RIGHT or the two octave pads change the octave. Letting go of a pad also releases that note if the sequencer is playing it on the same track. FUNC menu KEYS LAYOUT SCALE: lower pads the key's degrees, upper pads the same an octave up, a chord track's lower pads its triads.
**PROJECT:** STEP 1-16 queue that slot of the shown bank; the pad-row keys change the shown
bank. On the slots a tap on OK queues the one under the cursor and a hold (0.5 s) opens the
pattern menu: COPY, PASTE, CLEAR, DOUBLE (doubles every track up to 64 steps, copying the steps).
The screen keys walk the pages PROJECT, CHAIN, PATTERN, SETUP, PROJECTS; CLR on any of
them goes back to the slots. In SETUP, A sets the record quantize, D the bars BENCH plays a
case and OK twice runs BENCH (CLR stops it). Chain on/off,
RELOAD PROJECT, NEW PROJECT and LOAD DEMO are in the FUNC menu (FUNC+HOME), the sample reload in
the track menu (hold OK in GRID); the last
three throw away unsaved work, so each needs OK twice within 2 s (OK AGAIN: RELOAD, OK AGAIN:
NEW, OK AGAIN: DEMO). NEW is empty; LOAD DEMO is the factory demo a first start plays.
**FUNC menu (FUNC+HOME):** DO: SAVE, GEN ALL, JAM REC, ARR REC, CATCH (what you played with REC off, the last two passes, into the
pattern), STEMS (every track to the card at once; STOP ends it), ARR UNDO, SAVE AS, OPEN PROJECT,
KITS, NEW PROJECT, RELOAD PROJECT, CLEAR PATTERN, LOAD DEMO. SET: CLICK, COUNT-IN, REC MODE,
QUANTIZE, AUTO-FILL, FX GLIDE, TRANSPOSE (SCALE or SEMI), LOOP LEN, CHAIN, CHAIN END, PROG CHG
OUT, TEMPO GUARD (ON: VALUE's turn is ENERGY and its tap shows the tempo; saved), KEYS LAYOUT (PIANO
or SCALE: the pads as the key's degrees, chords on a chord track's lower pads; saved). It always opens on SAVE:
DOWN once is GEN ALL (GENERATE on every unmuted track, each of its own TYPE, one undo level; OK
again for another), twice JAM REC, three times ARR REC, four CATCH, five STEMS. The right screen key jumps to SET (CLICK),
the left one back to SAVE. UP/DOWN or A
scroll, OK runs the row (NEW, RELOAD, CLEAR PATTERN and LOAD DEMO need OK twice), LEFT/RIGHT or B change a
setting row (OK steps it too), CLR or FUNC+HOME close it. **Track menu (hold OK in GRID):**
GENERATE, TYPE, DENSITY, RANGE, LEAP, WHAT, EVOLVE, MODE, MUTATION, AMOUNT, KEEP, HOME, SPEED, PLAY,
FREEZE, RELOAD SAMPLE, ZONES, PREP, CAPTURE, for the selected track (a lower pad picks another with it
open); it keeps its row, and from GENERATE UP once is CAPTURE, twice PREP, three times ZONES. Its
groups are GEN, EVOLVE, PLAY, SAMPLE and CAPTURE: the screen keys jump to the next or the one before. FREEZE: the track plays a 1-8
bar loop of itself from RAM and stops computing; OK again unfreezes. CLICK: a click on every beat (ON/OFF). COUNT-IN: OFF, 1 BAR, 2 BAR clicked
before a PLAY from stop with REC on (`COUNT-IN 4` .. `1`); internal clock only; neither saved.
JAM REC: OK records the finished master to `/RECORD/JAM_<n>.WAV` (24-bit, about 1 GB an hour,
up to 3 h 51 min) until OK again; a dot blinks before the load and the REC key a dim red meanwhile;
no click or audition. FUNC+REC twice (RESAMPLE, then again) starts and stops it too.
ARR REC: OK on, the chain kept for undo and emptied; each pass of the jam is written into it
(the same again: one more repeat; a change of pattern, mutes, scene, morph side, ENERGY,
TRANSPOSE or tempo: a new entry with MUT CAP, SCN, MRP, NRG, TRN, BPM; X16 then a new entry). STOP, OK again or CHAIN ON
end it (`ARR 23 SECTIONS`; 64 entries: `ARR FULL`); nothing kept gives the old chain back. A
change in a pass shows from the next one; a pass cut before half is dropped. A launched lane is
kept by writing the mix into a free slot of the bank (`LAUNCH IN A05`; none free: `LAUNCH NOT
KEPT`), never a slot a queued change or launch is about to land on. Strip `ARR7`, the REC key
blinks. ARR UNDO swaps the chain from before the take back in, and again the take; after a take
that captured, it also empties the captured slots (not one edited since or playing) and is final.
**PROJECTS:** UP/DOWN or A move, LEFT/RIGHT page by 8. OK twice within 2 s opens the project
under the cursor (OK AGAIN: OPEN; it throws away unsaved work and stops the transport).
FUNC+DOWN (or the menu's SAVE AS) is SAVE AS: A or LEFT/RIGHT move, B, VALUE or UP/DOWN change the character, OK saves
under that name (NAME TAKEN if another project has it), CLR cancels. FUNC+UP reads the card again.
Hold OK for the file menu: RENAME (the same entry, titled RENAME; the open project too), DELETE
(OK TWICE: DELETE, then OK twice within 2 s; CLR or any other key keeps it; the open project
cannot be deleted: PROJECT IS OPEN), COLLECT OPEN PROJECT, ADD STARTERS (the ten starter
projects onto the card; ones already there are left as they are) and ADD SAMPLES (the sample pack
from an Apps page install into /SAMPLES/STRATA). UP/DOWN pick, OK runs, CLR
closes. The menu opens on an empty list too.
Push A queues the project under the cursor as the NEXT song (`NEXT FIRST` on every screen): it
opens when the transport stops (SONG END or STOP) while the tails ring, and starts by itself under
the internal clock (`NEXT PLAYS`); under an outside clock it opens on the outside STOP. Push A on
the queued or open one: `NEXT OFF`. Unsaved edits: `A AGAIN: LOSE EDITS`.
**CHAIN:** a STEP key puts that slot of the shown bank into the entry under the cursor (or starts
the chain); VALUE also sets repeats; OK adds a copy after the cursor (the playing pattern when
empty), up to 64 entries. CLR twice within 2 s removes the entry under the cursor (`CLR AGAIN: REMOVE`, then `ENTRY REMOVED`; not undoable); on an empty chain CLR goes back. B recalls a mute state as the entry starts. The FUNC menu's CHAIN turns the chain on and off, and CHAIN END
switches SONG (play the chain once and stop, `SONG END`) and LOOP. Chain edits are not undoable.
**SECTION (push A on CHAIN):** the entry's fields applied as it starts. MUT --/M1-M8/CAP (an
exact mute mask), SCN --/1-16 (scene on side B), MRP --/SNAP/RIDE/BACK/SNAP A (morph to B at once,
to B over the entry, to A over the entry, to A at once), NRG --/-64..+64 (ENERGY), BPM --/20-300 (skipped under an
outside clock: `EXT CLOCK: BPM SKIPPED`), TRN --/-12..+12 (TRANSPOSE, in the FUNC menu row's unit), KIT --/K1-K8 (a song kit, recalled on the first beat; `KIT LATE` if read too late). Push a knob: `--`. Hold OK: `SECTION FILLED` from what
plays. The hands win until the next entry.
**PATTERN:** VALUE also changes the field under `>`. LEN is the master length that a queued change
(END) and the chain wait for. The eight TRACK SWING fields read `PAT` (follow SWG) or 50-75%: C
sets the one under `>`, or the selected track's when `>` is on LEN or SWG. FEEL (D, or its row)
drifts the timing over the swing: DRIFT 1-6 each track on its own random curve, WAVE 1-6 the
whole groove along one four-bar curve; the number is the most a step moves, in 96ths of a beat.
**REL ALL / LEN ALL:** in PERFORM, FUNC + turn A moves every track's release (DEC, and REL on
the ENV page) by the same count (`REL ALL -12`, -64..+64); FUNC + turn B scales every sequenced
note's length (`LEN ALL 71%`, 25-400%). 0 is rest and a detent; not saved; a LOCK holds both.
**LIVE RND:** in PERFORM, FUNC + turn D shuffles every armed track in random blocks of 1, 2, 4, 8
or 16 steps (`LIVE RND4 7 TRK`), OFF puts the programmed order back at once; FUNC + lower pad takes
that track out or back in (every track but the kick at start). Pattern untouched; not saved; in a LOCK.
**At rest:** every project opens with ENERGY, TRANSPOSE, VariSpeed, REL ALL, LEN ALL and LIVE RND
at rest, no LOCK and no kill switch on (OPEN, RELOAD, NEW, LOAD DEMO).
**ENERGY:** FUNC + turn VALUE on any screen, from a breakdown (-64: drums and lines out, pads keep their
strongest hits; hats go first, kick last) to the peak (+64: quiet ghosts on empty off-beats, hats
most, probabilities towards 100). `ENERGY -20`; 0 is rest and a detent; pattern untouched; in a LOCK; 0 after a load or NEW.
**VariSpeed:** in PERFORM, FUNC + turn C: the tempo and every machine's pitch together, like a
turntable, a tenth of a semitone a click, an octave each way (`VARISPEED +1.2 140.3`); 0 is rest
and a detent. Not saved, not in a LOCK; internal clock only (`EXT CLOCK`).
**TRANSPOSE:** FUNC + SEL< / SEL> on any screen moves the tracks that fold into the scale a step
of the scale, staying in the key (`TRANSPOSE +2 IN KEY`); FUNC menu TRANSPOSE `SEMI` makes it a
semitone with the key moving (`TRANSPOSE +3 C`). Both screen keys together back to 0, no step
heard first. A held key is let go of at the pitch it started; recording stores the key played.
Not saved; in a LOCK and in a section's TRN.
**MACRO LEARN:** in PERFORM push a macro's knob (A-D): EDIT opens with `LEARN B n/4`; **turn** any EDIT knob (any page, the LFO's included, any track), or LOW, MID and HI on MIXER's EQ page (the kill EQ), to where the macro's top should be; OK, CLR, HOME or any screen but EDIT and MIXER ends it (`B: 3 PARAMS`) and the knobs snap back, so the macro at 0 is the old sound and at 127 the one you dialled. A push takes a parameter the macro holds off it; a fifth knob says `FULL`. An EDIT knob on a parameter a turned-up macro holds says `HELD BY MACRO x`.
**PERFORM:** macros are set by MACRO LEARN (above); the STEP keys are steps, as in GRID;
FUNC+STEP a trigless step, as in GRID. OK's whole capture also stores the
kill EQ's three knobs, so the morph can sweep them. A macro
at 0 lets go: its parameters follow their EDIT knobs and the morph, and turning it up sweeps from
wherever they are. The demo project has B ACID (bass and acid filters), C DUB (chord and rim sends) and D DRIVE
(kick, hats and acid), a NEW PROJECT none; A is left for you, and pad pressure bends it. VALUE is the A/B morph (at rest it lets go, like a macro at 0, so EDIT knobs always work); OK captures into scene A's slot (with a scene pad held: that scene, selected
track only); scene pad + CLR erases it. Mutes, mute states and the A/B scene choice are saved with
the project.
**KIT:** a kit is everything KIT.BIN holds: the eight machines, their parameters, the faders,
the sample paths, and each track's SLC AUTO, LFO TRIG, MOD slots, choke group and arp settings. STEP 1-16 move the cursor to that slot (they never load). OK once shows OK AGAIN:
LOAD; OK again within 2 s recalls the kit, and the transport keeps playing. A recall cuts the tails
and is not undoable, which is why it takes two presses. Tracks whose sample path changed reload
their sample in the background; the others keep playing theirs. FUNC+DOWN saves the current kit
into an empty slot at once, and over a stored kit on a second press (DOWN AGAIN: REPLACE). The kits
live in `/ENAGA/DATA/STRATA/KITS/KIT_01.BIN` ... `KIT_16.BIN`. A recalled kit makes the project
UNSAVED until it is saved with FUNC+HOME, OK.
**SAMPLES:** one OK loads the file into the track at once, the beat keeps playing and the cursor
stays, so DOWN, OK tries the next. **Push A hears the file first** without loading it, whole
from its start (`HEARING 3/12S`); with the beat playing push A twice (`A AGAIN: HEAR`), since it goes out with the beat; while it plays, UP/DOWN hears the next; push A again stops. The top level holds `SAMPLES/` and `RECORD/`, and on a card with the stock firmware's folders also
`POOL/` (`/SmplTrek/Pool/Audio`) and `SMPLTREK/` (the whole `/SmplTrek` tree, stock projects included). Only WAVs and
folders are listed (no `._` files), at most 256 a folder. Picking a file makes the project UNSAVED.
**MIDI out:** a track with a MIDI OUT channel (MACHINE, encoder B) sends every note it plays
there: steps, chords, ratchets, arp hits, note repeat, pads, KEYS and MIDI IN. MID is the machine that plays nothing
itself; its SRC and AMP knobs send CC 74 71 73 72 and 70 75 76 77 when they move (locks too), and
its LFO sends its destination's CC as it moves, at most every 20 ms.
Notes end with their step length, a key or note let go, a mute, STOP; the second STOP and
FUNC+STOP also send All Notes Off. On Enaga 0.2.0 (STRATA v0.1.0-v0.3.1): unplug USB (or keep its
MIDI port open on the computer) when driving gear from the DIN jack; Enaga 0.3.0 fixes it.
**MIDI in:** channels 1-8 play tracks 1-8, other channels play the selected track. Notes are
held until their note-off. CC 16-31 set the track's 16 parameters (SRC, FLTR, AMP, FX in order);
CC 120/123 let go of held notes. Program change 1-128 on your MIDI CH queues pattern A01-H16.
Under CLOCK SRC MIDI a song position pointer puts the chain on its entry and pass (chain off:
the pattern from the top of the song). **PROG CHG OUT** (FUNC menu, saved, off in a new project):
every pattern change sends its number 0-127 as a program change on your MIDI CH.

## The screen

| Where | Example | Meaning |
| --- | --- | --- |
| Top line | `A01 3.2 130.0 > 24%  L  T1` | Live bank+slot (lit), bar.beat, tempo (`MIDI` / `SYNC` under an outside clock), `>` playing / `.` stopped, audio load, `L` / `L+` a LOCK, the selected track (lit) |
| Under it | a 1 px line | How far the pattern is through its pass |
| Under it | `ARR7 K:L FX4 S40 M:AB RL- EN+ TR+3 VS+ RN4 LP` | Live strip, small: an ARR REC take and its sections so far, then what is off rest (kills, perf effect, morph %, macros, REL ALL, LEN ALL, ENERGY, TRANSPOSE, VariSpeed, LIVE RND, looper); not drawn at rest |
| Under it | a lit toast: `LOCK A01 STORED`, `SCENE A: STEP PICKS`, `CLOCK REFUSED` | A notice, LEARN, a scene or the MUTATE verdict, for a moment over the screen |
| Right edge | 2 px column | Master meter: level, held peak dot, top pixel = limiter |
| Bottom line | `SRC FLTR AMP ...`, `DROP 2`, `GUARD1` | The screen's pages as tabs, the one showing lit (the screen keys turn them); at the right DROP = edits lost to a full command ring, GUARD = the CPU guard shedding voices |
| SETUP | `TRACKS 3  MAX 27.0%`, `DRW 0.89MS`, `CLICKS 0` | Tracks sounding, the highest audio load since PLAY (held; PLAY starts it again), what a frame costs to draw, blocks since PLAY that ran late and were heard as a click (lit when not 0) |
| GRID | `T1 MUTE PG1 L16 X1` | Track, muted, step page, length, speed |
| GRID edit line | `REC Q50 SEL 1-8 FULL 2 U3/R1` | Recording + quantize (`REC+` under REC MODE ADD), selection, refused edits (lock pool full, a seventh note on a step), undo/redo depth |
| Step page | `TRIG` `TRIGLESS` `OFF`, `LOCKS n` | What the step is and how many locks it holds |
| Hold STEP | `S5 CUT 64>90` / `S5 CUT 64 KIT` | The step's lock against the kit value; bars show the lock, a hollow tick the kit value |
| GRID cells | dot / cut corner / teeth / outline | Locks / top-left condition, top-right probability / ratchet / trigless |
| PROJECT | `Q END CHAIN`, `BANK A 5/16`, the map A-H | Queue mode, chain running; the shown bank and how many of its slots hold a pattern; every bank's slots (grey: used, white: playing, blinking: queued) |
| CHAIN | `CHAIN 3/64 ON SONG`, `>02 A05 X2 M3 PLAY` | Entries used, chain on/off, plays once (SONG) or loops; cursor, entry, pattern, repeats, mute state recalled at its start, playing now |
| SECTION | `SECT 2/5`, `MRP RIDE`, `S4 SNAP E-40 T+2 132BPM` | The entry (a badge while it plays), the page's fields; on CHAIN, the cursor entry's section fields |
| PATTERN | `>LEN 16 STEPS`, `SWG 54%`, `FEEL DRIFT 3`, `3 PAT`, `>5 66%` | Master length; swing; FEEL; a track following SWG or with its own (`>` = field VALUE changes) |
| EDIT | `A TUN G-1+  B FMA 072  C FMD 056`, `D CLK 072` | The knob line at the top (A-C) and the footer (D); a held step's lock lights its value |
| EDIT | `LFO>CUT 40`, `VEL>RES +20`, `ENV>CUT +37` | The footer's second line: what moves the page's knobs (the LFO, a MOD slot, the filter envelope) |
| EDIT LFO | `TRIG FREE`, `SYNC  TRIG ONE-SHOT`, `LFO OFF: SET DEP+DST`, `LFO SLOW X4` | TRIG (push B: FREE, RETRIG, ONE-SHOT), SYNC on a synced rate; DEP or DST is zero; SLOW (push A: X1, X4, X16, RAT then shows `32B` or `64S`) |
| EDIT LFO | `MOD1 LFO: TURN A KNOB`, `MOD1 VEL>CUT +40` | Push C / D: learning MOD slot 1 / 2; push again for the next source, turn a knob for the depth, OK or CLR ends |
| EDIT LFO | `M1 VEL>CUT +40`, `M2 OFF` | The two MOD slots, in place of the picture; after a learn, what it set |
| EDIT | `NO KNOB: M1 STAYS OFF`, `MOD: NOT LFO OR ARP` | A learn ended with no knob turned; an LFO or ARP knob turned while learning |
| EDIT ARP | `X2 OCT`, `ARP OFF: TURN MOD`, `ARP RHY E5/16`, `PUSH: VAR RHY ACC RTC` | How many octaves the run climbs; the arp is off; a push set RHYTHM; none of the four is set |
| EDIT ENV | `HOLDS: PAD OR LEN`, `SUS 0: ONE-SHOT`, `NOT ON THIS MACHINE` | Notes hold (SUS up); notes are one-shots; a machine with no ENV page |
| EDIT OSC | `SAW + SUB DRIVEN`, `NOT ON THIS MACHINE` | What goes into the VA's filter; a machine with no OSC page |
| EDIT SCAN | `EACH NOTE: POS TO END`, `SCAN OFF: TURN MOD`, `END = POS: NO TRAVEL` | The scan runs with each note; MOD is OFF; END on POS leaves nowhere to go |
| EDIT MIX | `ALSO ON MIXER`, `SOURCE: NO DCK` | The same four as MIXER's pages; the duck's source track never ducks |
| PROJECT slots | `05>`, bright box | Queued slot; live slot (bright), has trigs (mid), empty (dark) |
| PROJECT | `SMP OS.X- 12/64M` | Per track sample: O ready, S streamed from the card, . loading, X failed, - none; MiB used/budget |
| Any | `STREAM LATE` | The card fell behind a streamed file; the gap played as silence |
| PROJECT | `UNSAVED`, `NO CARD` | RAM differs from the card; no usable card |
| KIT | `>03 KIT`, `EMPTY`, `UNREADABLE`, `...` | Cursor and slot: holds a kit, nothing, a damaged file, not read yet; the cursor's kit below as two lines of four machines |
| PERFORM | `A1 12P`, `>A`, `3P`, `REL -12 LEN 71%`, `LIVE RND4 FUNC+D` | Scene slot and its parameter count; selected macro; macro targets; REL ALL, LEN ALL and LIVE RND away from rest |
| PERFORM, FUNC held | `REL` `LEN` `VS` `RND` | The four gauges are FUNC's layer: where REL ALL, LEN ALL, VariSpeed and LIVE RND are, the knob you are about to turn |
| PERFORM | `MUT NOTES T1 50`, `FILL AF16 1/16- DLY`, `BAR n` | Mutation, track, amount; fill, auto-fill, repeat (`-` pitched down), throw; bar count (`NRPT`: note repeat on, `FRZ`: delay frozen) |
| MIXER | `100`, `KCK`, `SRC 35` | A fader's level and its track (a muted one dim); on DCK, how far a track ducks (`SRC`: the duck's source) |
| MIXER MST | `GR -0.5`, `LUFS -15.6`, `CMP` `LIM` | The compressor's gain reduction, the loudness, the compressor and limiter as bars |
| MIXER EQ | `0`, `-20`, `+12`, `KILL` | Band flat, cut, boosted; killed by its switch or a knob at the bottom |
| SAMPLES | `/SAMPLES/KICKS`, `>K1.WAV`, `LOOPS/`, `NOW K1.WAV`, `3/40 +2` | Folder (or `READING FOLDER`, `NOT FOUND`, `NO CARD`, the load's progress); cursor; a folder; the track's file; position, count, entries left out |
| RESAMPLE | `TO FILE`, `ARMED`, `REC 40%`, `WRITING`, `LAST name` | Destination and take state |
| RESAMPLE | `D AUTO -36DB`, `WAITING`, `STARTS ON THE INPUT`, `REC 4.2S`, `FLOOR -52`, `AUTO REC: INPUT ONLY`, `TAKE STOPPED` | AUTO REC: the threshold, a take waiting for the input, a FREE take's length, the input's noise floor (bright when at or over the threshold) |
| RESAMPLE | `PUT ON TRK 3 GRN`, `OK PUTS  CLR KEEPS`, `T3 GRN: TAKE ON`, `TAKE STAYS A FILE` | A take to FILE is written: OK puts it on that track (LEFT/RIGHT walk it, SAMPLE or GRAIN only), CLR keeps it a file |
| RESAMPLE | `FROM MASTER`, `FROM LINE NORM`, `IN` / `CLIP` + bar, `MIC NEEDS HEADPHONES`, `INPUT REFUSED` | Take source (MASTER LINE, LINE L, MIC, DYN MIC, HI-Z) and input level (LOW NORM HIGH); the input meter; the mic is silent without headphones; Enaga refused the route |

## Abbreviations

**Machines:** KCK kick · SNR snare · HAT hat · PRC 2-op FM percussion · SMP sampler · GRN granular ·
MNO VA mono · PLY VA poly · WMN wavetable mono · WPL wavetable poly · FM4 four-operator FM.

**EDIT pages:** SRC source · FLTR filter (the insert chain's; on the VA and WAVE machines the voice's own) · AMP amplitude · FX effects (insert chain) · LFO the track's LFO · ARP its arpeggiator · ENV held notes and OSC oscillators (VA, WAVE, FM4 and GRAIN machines) · SCAN the wavetable scan (WAVE machines) · OPS the modulators' wave, accent and operator 4 (FM4) · ANLG the oscillators' drift (VA) · PNCH knock, tick and drop, TAIL choke, rumble and hold, TAPS ghost hits (KICK) · CLAP bursts and the band (SNARE) · CYM the cymbal tail and OPN, AIR the noise over the band (HAT) · NOIS the noise layer (PERC) · MIX the mixer settings WID CHO SLP DCK as parameters (every machine).
**LFO page:** WAV shape SIN TRI RMP (rising) SAW (falling) SQR S+H · RAT rate, `0.06`-`32` Hz free on the lower half, `8B` (bars) to `1/32` synced on the upper (`.` dotted, `T` triplet) · DEP depth, 127 = about 64 either side (about 3 octaves on a cutoff, never under ~100 Hz) · DST the parameter it moves, or OFF. Lockable, scene- and macro-able like any parameter. **Push B = TRIG:** FREE, RETRIG (each note restarts it), ONE-SHOT (each note runs one cycle: TRI attack-decay, SAW decay, RMP rise and hold, SQR gate, S+H per note). On VA and WAVE an LFO on TUN glides. **Push C / D = MOD slot 1 / 2:** push again for the source (LFO, ENV = the LFO's shape once per note, VEL, PRS = pad pressure, RND = random per note, OFF), turn any knob of the track for the depth, OK. A dim line under a bar is a slot's range.
**ENV page (VA and WAVE machines; FM4's is below):** ATK attack `3MS`-`5.0S` · SUS sustain `0%` (one-shot: DEC is the length) to `100%` · REL release `60MS`-`8.0S` · FSU filter sustain (0 = the sweep closes, up = stays open). SUS up: a note holds while the pad or key is held, or for the step's LEN (MONO counts LEN only then). Pad: SUS 70%, ATK 400MS, REL 2.0S, chord step LEN 16 STP. REC records how long a held note was held as its step's LEN.
**OSC page (VA MONO, VA POLY):** WAV `SAW` (0-31), `SQR` (32) to `P08` (127, a thin pulse) · OS2 `OFF` (0), `D0`-`D60` a detuned second saw in cents (1-63: chorus to Reese), `S+0`-`S+24` a pulse synced to OSC 1 (64-127: the sync sweep) · SUB the sub an octave down (0 = off) · DRV drive into the filter, thicker and dirtier, not louder. RES (SRC) self-oscillates near the top.

**ANLG page (VA MONO, VA POLY):** DRF drift, `OFF` (0) in tune: each oscillator wanders slowly, about 3 cents at 50; on VA POLY each voice gets its own cutoff too (12% either side at 50).

**OSC page (WAVE MONO, WAVE POLY):** WRP phase bend, 0 none · DET `OFF` or `D1`-`D60`, a second detuned reader in cents · SUB · WMN: GLD glide; WPL: DRV drive.

**SCAN page (WAVE MONO, WAVE POLY):** moves the position from POS towards END with each note. MOD `OFF` `FWD` (once, holds) `REV` (from END, once) `LOOP` `LREV` (looped backwards) `PING` (there and back) `RET` (there and back once) `SINE` (eased there and back) `RAND` (a random frame a cycle) `DRFT` (glides to a random frame a cycle) · SPD the LFO's RAT: 0-63 free (28 = 1 Hz), 64-127 synced (96 ticks = a beat) · END frame 0-15 as POS · CRV `LIN` at 64, `+n` slow start, `-n` fast start.

**FM4 pages:** ENV = ATK SUS REL ISU (index sustain). OSC = DET `OFF`/`D1`-`D25` the second pair sharp · FIN fine ratio, `0` at 64 · BRT index keytrack · CAR carrier ratio 1 0.5 2 3 4. OPS (the ninth page) = WAV the modulators' wave: `SIN` plain FM · `SIN2` hollow, odd harmonics · `HALF` warm, even harmonics · `DBL` glassy · ACC accented notes brighter, up to twice the index · RT4 operator 4's own ratio, `RAT` (0) or 0.5-14 (1.41 inharmonic; 5, 9, 11 for tines) · DC4 its index decay, `OFF` (0) or up to 32 times faster than IEN's.

**SECTION (CHAIN, push A):** SECT = PAT pattern · REP repeats · MUT mute state (`--`, M1-M8, CAP an exact mask) · SCN scene on side B. MOVE = MRP morph move (SNAP, RIDE, BACK, SNAP A) · NRG ENERGY · BPM tempo · TRN TRANSPOSE. KIT = A song kit K1-K8 (KIT_1..8.BIN in the project folder), recalled on the entry's first beat; `KIT LATE` when it was read too late.

**ARP page:** MOD OFF UP DN U/D ORD RND · RAT `1/4` to `1/32T` · OCT `X1`-`X4` · GAT note length, `50%`-`99%` of the spacing. On, a step plays a run for its length (PLY: through its chord); in KEYS, held keys are arpeggiated. Lockable and scene-able. Push A VAR (CONV DIVG THUMB PINKY), push B RHYTHM (rests; a rest holds the note), push C ACCENT (patterns, CYC), push D RATCHET (2:4 2:8 3:8 4:16 2ALL RND2 RND3): kit settings, not lockable. OK: ARPS, 14 factory arps.

| Machine | SRC (A B C D) | AMP (A B C D) |
| --- | --- | --- |
| KCK | TUN tune, FMA FM amount, FMD FM decay, CLK click | DEC decay, TON tone, DRT dirt, LVL level; PNCH: KNK knock, KND knock time, TCK tick, DRP pitch drop; TAIL: CHK choke (the next hit cuts), RMB rumble, RLN rumble length, HLD hold; TAPS: TAP ghost hits, TDV division, TFB each to the next, TDC ghost length |
| SNR | TUN, SNP snappy, TON noise tone, CLP clap mode | DEC, SPR clap spread, BDY body, LVL; CLAP: BRS bursts (0 CLP's, 2-5), HUM uneven gaps, VBR velocity to brightness, BND opens the clap's band (0 as SNP sets it) |
| HAT | TUN, TON tone, NOI noise, DTN detune | DEC, CHO choke time, CHK choke group, LVL; CYM: TLV tail level (0 off), TDC tail decay 0.2-6 s, THP tail high-pass 1.5-12 kHz, OPN open decay for steps longer than one (0 off); AIR: AIR the noise behind the band-pass (0 ahead of it, needs NOI) |
| PRC | TUN, RAT ratio, IDX FM index, IDD index decay | DEC, SWP pitch sweep, SWT sweep time, LVL; NOIS: NSE noise mix (0 off, 64 noise under the full FM, 127 noise alone), NDC noise decay 3-800 ms (127 HOLD), NCL noise colour 400 Hz-12 kHz |
| SMP | PIT pitch, STA start, LEN length, SLC slices (1 = one-shot; push D: AUTO cuts at the hits) | ATK attack, DEC, PLY play mode (fwd/loop/rev/rev loop), LVL |
| GRN | POS position, SIZ grain size, DEN density, SPR spray | DEC (127 HOLD), PIT pitch, SHP grain shape, LVL; ENV: ATK SUS REL; OSC: SCN scan, PSP pitch spray, INT its interval (UP DOWN BOTH DARK) |
| MNO | TUN, MOD filter mode, TON tone, SAT saturation; FLTR: CUT cutoff, RES resonance, ENV filter env amount, FDE filter decay | DEC, ACC accent sweep, GLD glide, LVL (ENV page: ATK SUS REL FSU) |
| PLY | TUN, MOD, TON, SAT; FLTR: CUT, RES, ENV, FDE | DEC, -, DET detune, LVL (ENV page: ATK SUS REL FSU) |
| WMN | TBL table (CLS PWM SYN FMT RSW HRM FLD PHD FM1 TIN DGT VOW GRL EPN PLK MLT), POS position, TON, SAT; FLTR: CUT (LP24), RES, ENV, FDE | DEC, ACC, MOT envelope to position (`OFF` at 64, `+15`/`-15`), LVL (ENV, OSC and SCAN pages) |
| WPL | TBL, POS, TON, SAT; FLTR: CUT, RES, ENV, FDE | DEC, SFM FM from the sub (0 off: weight, then growl, an octave down), MOT, LVL (ENV, OSC and SCAN pages; chords, shares the 12 POLY voices) |
| FM4 | ALG algorithm `A1`-`A8`, RAT modulator ratio, IDX index, FBK feedback | DEC, IEN index envelope, VEL velocity to index, LVL (ENV, OSC and OPS pages; chords, shares the 12 POLY voices) |

**Insert chain (every track):** FLTR = DRV drive, CUT cutoff, RES resonance, MOD filter mode
(OFF LP12 LP24 BP12 BP24 HP12 HP24). On MNO, PLY, WMN and WPL it is one knob, TON on SRC (64 flat,
lower darker, higher thinner), and FLTR is the synth's own filter. Velocity opens the synths' filter. FX = LOF lo-fi, PAN pan, SNA send A (delay), SNB send B (reverb).

**Step fields:** NOTE · VEL velocity · LEN length (`1/16 STP` ... `64 STP`) · MICR micro-timing (±) ·
PROB probability % · COND condition · RTCH ratchet count 1-8, then ROLL/64 ... ROLL/4: a roll at that rate for the step's LEN · RAMP ratchet ramp (FLAT UP DOWN) ·
ACNT accent · SLID slide · CHRD chord.
**Conditions:** NONE, `a:b` (play on pass a of every b), FILL / NOT FILL, PRE / NOT PRE (this track's last
condition result), NEI / NOT NEI (the track to the left's), 1ST / NOT 1ST (first pass after a pattern change).
**Chords:** 1 NOTE, MIN, MAJ, SUS2, SUS4, DIM, MIN7, DOM7, MAJ7, MIN9, MIN11, 5TH, OCT, 5TH OCT; `/n` = inversion n.

**MIXER pages:** TRK 1-4, TRK 5-8 (levels; push A-D steps the track's choke group OFF, 1-4, shown
as `C1`-`C4` under the strip: a note cuts the other tracks of its group) · DCK 1-4, DCK 5-8: each track's sidechain duck depth,
OFF-100% (SRC: the source, never ducked) · DUCK: SRC source track, ATK attack 1-50 ms, HLD hold
0-500 ms, REL release 10-1000 ms (saved in the kit) · WID 1-4, WID 5-8: each POLY track's stereo width, OFF, 1-63 spread (chord notes fanned, a lone note centred), 64-127 `UNI` unison (two voices a note, hard L and R, 6-40 cents apart; 3 notes a track); on GRAIN 1-127 pans each grain to its own place, sides in turn; on SAMPLE with a stereo file 1-127 opens the file's own channels (127 as recorded); on any other machine 1-127 widens the highs above 150 Hz, lows stay mono, mono sum exact; push A-D: OFF, 48, 96 (saved in the kit) · SLAP: the selected track's own echo, LVL level (OFF-127), TIM 1/32 1/16T 1/16 1/8T 1/16D 1/8 1/8D 1/4, FBK feedback, TON band-pass 200 Hz-6 kHz; push A on/off, push B time (saved in the kit) · DLY: TIM time (1/32 ... 1/1, T triplet, D dotted),
FBK feedback, TON tone, LVL · DLY+: TYP CLAS/LONG (push A flips it), MUL X1-X8 (LONG: time x MUL,
up to 12 s), WOW tape wobble, DIF diffusion · REV: DEC decay, DMP damping, HPF high-pass, LVL ·
REV+: TYP ROOM/HALL (push A), SIZ size, MOD sweep, SHM octave-up shimmer · ROUTE: PNG ping-pong,
D>R delay into reverb, LCT the delay's low cut (its repeats and first echo), RDK the reverb's return under the duck · CHO 1-4, CHO 5-8: each track's chorus send, OFF-127 (push A-D: OFF or 64; saved in the kit) · CHO (a Juno-style ensemble): RAT sweep 0.05-5 Hz, DEP depth, LVL return, C>R chorus into the reverb · IN: the line input, LVL (100 = 0 dB), PAN, DLY, REV sends (push A: on/off) · IN+: CHO send, DCK duck depth, TON tone, SRC jack LINE/LINE L/MIC/DYN MIC/HI-Z/USB (push D: gain LOW/NORM/HIGH; saved in the project) · RUMBLE: RDR the reverb return's drive, RLP its 24 dB low-pass (both OFF = no rumble stage) · CLIP: CLP master soft clipper 0-12 dB, MNO mono below 40-200 Hz, LUD the LOUD macro (PSH CLP MNO GLU together, OFF-127, 40 = factory; OWN after one is turned by hand) · DRUMS: the drum bus for KCK SNR HAT PRC tracks, DRV drive, BOM boom at the kick's note, GLU glue, OTT lift the lows (all 0 = no bus) · MST master: DJ filter, CMP compressor, LIM limiter, LVL · EQ master kill EQ (D: PSH, 0-12 dB into the limiter):
LOW (below 250 Hz), MID, HI (above 2.5 kHz), each flat at centre, KILL at the bottom, +6 dB at the top.

**Lists:** queue modes END (end of pattern), 16, 32 (steps), NOW · repeat 1/4 1/8 1/16 1/32 1/4T
1/8T 1/16T · track speed 2, 3/2 (16th triplets), 1, 3/4, 1/2, 1/4, 1/8 · auto-fill OFF 4 8 16 (bars) · mutations ROT LEFT, ROT RIGHT, DENSITY +, DENSITY -,
VELOCITY, MICRO, CHANCE, NOTES · scales CHROMATIC MINOR MAJOR DORIAN PHRYGIAN LYDIAN MIXOLYDIAN
LOCRIAN, HARM MINOR, MEL MINOR, MINOR PENT, MAJOR PENT, BLUES, WHOLE TONE, DIMINISHED · notes use
sharps (C# not Db).

---

<sub>STRATA is an independent project, not affiliated with or endorsed by Sonicware. SmplTrek is a
trademark of its owner. Provided as is, without warranty; use at your own risk (see LICENSE).</sub>
