# Unit checklist

The unit runs **Enaga 1.0.0** for everything here: builds from `main` need it (a 1.0 build does
not start on 0.6.0; STRATA 0.8.0 needs 0.5.0). Install `SmplTrek.bin` from
[Enaga's v1.0.0 release](https://github.com/seawaffle/enaga/releases/tag/v1.0.0)
(`enaga-v1.0.0-smpltrek.zip`; HOME held at power-on, SYSTEM UPDATE). **The Enaga checks**
(N1-N13, 30 minutes) below were written for the move to 0.4.0 and hold on 1.0.0 too (N1 then shows
1.0.0); N8-N10 were 0.6.0's own, N11-N13 are 1.0.0's. Then start with **the smoke test** (S1-S20, one hour): boot, the screen, load, and the four things
most likely to break only on the hardware. If it passes, the walkthrough is worth its two hours;
if an item fails, report that first.

Then **the walkthrough** (the W items): everything merged since v0.1.0, in an order that plays
from one item into the next. Report back by number, for example `W3 fail: reads 055`. Where an
item points to a numbered section (`13j`, `13o`, `8b` ...), that section is in
[archive/UNIT_CHECKLIST_2026-11-22.md](archive/UNIT_CHECKLIST_2026-11-22.md), with the first
full walkthrough of 2026-11-22, the PC runs E1-E16, the U readings and the per-milestone
reference list.

Keys are named as printed on the SmplTrek (see the legend in `docs/CHEATSHEET.md`), and so are
the on-screen hints. To try a build without moving the card, connect the unit by USB and
run `tools/send_app.sh` (docs/HANDOFF.md, "Sending a build to the unit over USB"). `FUNC+X` = hold FUNC, press X. Lower pads 1-8 select tracks 1-8 (and play
them); the upper pads are FILL REPEAT MUTE SCENE A SCENE B THROW MUTATE.

---

# The Enaga checks (30 min, 2026-11-27; N8-N10 2026-12-09; N11-N13 2026-12-19)

Written for the move to Enaga v0.4.0; `main` is built against v1.0.0 since 2026-12-19, so install
`SmplTrek.bin` from [Enaga's v1.0.0 release](https://github.com/seawaffle/enaga/releases/tag/v1.0.0)
(`enaga-v1.0.0-smpltrek.zip`; HOME held at power-on, SYSTEM UPDATE), then copy a cl6x build from
`main`. Report as `N3: MAX 27.4` or `N5 fail: 65 BPM`.

- [ ] **N1.** F1 + POWER: the Enaga menu's header shows 1.0.0.
- [ ] **N2.** Start STRATA from the app list: GRID comes up with no APP NOT RESPONDING, and
      again after a power cycle (0.4 feeds the watchdog while a large package loads).
- [ ] **N3.** A01 GROOVE, PLAY for two minutes: no clicks; note the top line's MAX. Enaga's own
      share of a block fell by about 4,400 cycles, so MAX should be no higher than on 0.3.0.
- [ ] **N4.** CLOCK SRC = MIDI, clock from a DIN source at 120 BPM: STRATA follows. Stop the
      source, wait 20 s, start it again: the tempo reads 120 again, not a wild value.
- [ ] **N5.** CLOCK SRC = MIDI, clock over USB MIDI from a computer (new in 0.4): STRATA follows it.
      With DIN and USB both sending, it follows one and does not run at double speed.
- [ ] **N6.** Save the project (FUNC + HOME, OK), power-cycle: it loads as saved. Then the Enaga
      menu's USB DRIVE on a computer: the card's free space looks right, and a file copied there
      reads back whole.
- [ ] **N7.** Sample a few seconds from the input and load a long WAV from `/SAMPLES`: both as
      before (SD access changed in 0.4).
- [ ] **N8.** On 0.6.0, the old STRATA 0.8.0 `APP.ENA` is refused with `APP ABI MISMATCH`, not
      started and not blamed as a crash at the next start; a build from `main` starts.
- [ ] **N9.** Open a project saved by 0.8.0 (on 0.5.0): it plays as it did. A01 for two minutes:
      no clicks; note the top line's MAX, and the STATUS page's LOAD line (peak, average,
      overruns).
- [ ] **N10.** DIN MIDI and the clock, both ways: STRATA as clock source to a synth, then
      following an external clock (CLOCK SRC), start and stop from each end. Enaga 0.6.0 is not
      yet checked on a unit for these.
- [ ] **N11.** Before copying the new build: STRATA 0.10.0's `APP.ENA` (built for 0.6.0) starts
      on 1.0.0 and plays A01 for a minute with no clicks. Then a build from `main` starts too.
      Upstream has still not checked DIN MIDI, the clock or SYNC on a unit, so repeat N10 here.
- [ ] **N12.** MIXER DLY+ TYP on CLAS, then LONG, with the delay feeding the reverb: both sound
      as on 0.10.0 (CLAS reaches Enaga's delay state another way on 1.0).
- [ ] **N13.** JAM REC for a minute while sample tracks play, then save the project: the WAV
      plays back whole, with no gaps, and the save does not click more than on 0.10.0 (1.0 moves
      the card by DMA and writes recordings in bigger pieces).

---

# The smoke test (one hour, 2026-11-26)

Build from `main` with cl6x, on Enaga 0.6.0 firmware (as for the walkthrough below). Have a phone
camera and headphones ready, and a WAV in `/SAMPLES` (`unit-test/STRATA_1.WAV` will do). Report by
number, for example `S8: MAX 41.2` or `S4 fail: tabs unreadable`. Each item names the walkthrough
item with the deeper checks.

**Boot (5 min)**

- [ ] **S1.** Adapter in, batteries out. Start STRATA from Enaga's app list: GRID comes up on
      A01 with no noise and no hang. Seconds from OK to GRID: `____ s`
- [ ] **S2.** The top line reads `A01 1.1 130.0` with the load after it, and the page tabs sit at
      the bottom. Idle load: `____ %` (W26, W42)

**The screen and the small font (10 min)**

- [ ] **S3.** PLAY A01. Take a photo at arm's length of each: GRID, PERFORM (FUNC + MIXER), EDIT
      SRC on T1, MIXER's MST page (screen keys right), PROJECT. Send the five photos.
- [ ] **S4.** The small 3 x 5 font (the tabs, EDIT's knob names, the live strip, the tempo on the
      top line): readable at arm's length? `yes / no`, the worst place: `________`. One switch
      (`paint::kSmallLabels`) puts every label back on Enaga's 5 x 7 font. (W43)
- [ ] **S5.** The grey levels: GRID's dim steps, PROJECT's grey slots and PERFORM's dim scope are
      told apart from black and from white. Any flicker or tearing while the beat plays? `____`
- [ ] **S6.** PROJECT, screen keys to SETUP, with PERFORM shown before it while playing:
      `DRW ____ MS` (under 5 is fine). (W33)

**Load (10 min)**

- [ ] **S7.** A01: STOP, PLAY (MAX restarts), 60 s. SETUP: **MAX `____ %`**. No `GUARD` at the
      right of the tabs. (W1)
- [ ] **S8.** A04 PEAK (PROJECT, cursor on A04, OK; it lands on the bar). STOP, PLAY, 60 s:
      **MAX `____ %`**. Over 60 is worth a message on its own.
- [ ] **S9.** Still A04, hold FILL for ten seconds (kick and clap rolls): no crackle, no
      `DROP` on the tabs. MAX `____ %`. Back to A01 (PROJECT, A01, OK).

**LOCK (8 min)**

- [ ] **S10.** A01 playing. Hold FUNC + MUTATE for half a second: `LOCK A01 STORED`, and `L` on
      the top line. (W20c)
- [ ] **S11.** Tap two steps on track 1, turn the bass's CUT (lower pad 6, EDIT), mute the hats
      (FUNC + lower pad 3): within a moment the mark reads `L+`.
- [ ] **S12.** Tap FUNC + MUTATE: `BACK TO LOCK A01`, in time: steps, cutoff and hats all back.
      Tap again: `SWAPPED BACK A01`. A click or stumble at either jump? `____`

**MOD slots (8 min)**

- [ ] **S13.** Lower pad 6 (bass), EDIT, LFO page. Push C until `MOD1 VEL: TURN A KNOB`, screen
      keys to SRC, turn CUT up about 40, OK: `M1 VEL>CUT +40`. Hit pad 6 soft, then hard: the
      hard notes are brighter. (W38)
- [ ] **S14.** Push D until `MOD2 PRS`, turn RES up about 30, OK. Hold pad 6 and lean on it: the
      resonance rises with the pressure and falls when you let go. `____`

**One RESAMPLE take (8 min)**

This is the first take written through Enaga's file layer on the unit: every take before
2026-11-25 failed `DENIED` there (`docs/HANDOFF.md`).

- [ ] **S15.** A01 playing. FUNC + REC (RESAMPLE), DOWN to 2 BAR, destination `TO FILE`, OK:
      `ARMED`, then `REC` from the next bar, the take drawing itself, then the write. The screen
      keeps moving while it writes. Seconds of writing: `____ s` (W45)
- [ ] **S16.** `TAKE ON CARD` and `PUT ON TRK 8 ...`: OK. `T8 ...: TAKE ON`, and track 8 plays
      the take within a second. It sounds like the mix and loops without a click? `____`
      Take name (`LAST STRATA_n`): `________`

**Save and reload (10 min)**

- [ ] **S17.** Tempo to 142.0 (turn VALUE), mute track 3 (FUNC + lower pad 3). FUNC + HOME,
      SAVE AS, name `SMOKE`, OK: `SAVING`, then `NOW SMOKE`. (W17)
- [ ] **S18.** Power off, power on, start STRATA: `SMOKE` opens at 142.0 with track 3 muted,
      track 8 plays the take, and the bass's LFO page lists `M1 VEL>CUT +40` and `M2 PRS>RES +30`.
      Missing: `________`
- [ ] **S19.** No `L` on the top line: LOCK is in RAM only, so a power cycle clears it (expected).
      FUNC + MUTATE tapped says `NO LOCK: HOLD STORES`.
- [ ] **S20.** Tidy up: PROJECT, screen keys to PROJECTS, open `DEFAULT` (OK twice), then cursor
      on `SMOKE`, push C, OK, OK: gone from the list. The take stays in `/RECORD`. `____`

**Done.** Reply with the numbers and the photos: `S1-S20 pass`, or the ones that did not.

---

# The walkthrough (2026-11-25)

Build from `main` with cl6x, or use the release (0.9.0 or later). **The unit needs Enaga 0.6.0
firmware** (`SmplTrek.bin` from Enaga's v0.6.0 release, installed with HOME held at power-on,
SYSTEM UPDATE): a build from `main` is pinned to Enaga 0.6.0 since 2026-12-09. Build: `________`

Everything starts on A01 GROOVE, the demo beat a first start plays. Items W1-W16 save nothing
(W12's NEW PROJECT and LOAD DEMO come back to the demo); W17 saves a copy, so the DEFAULT project
is never overwritten.

**W1. CPU guard, quiet (#83, 2 min).** Start STRATA, PLAY, let A01 run 60 s.
- PROJECT's SETUP page shows `TRACKS .. MAX ..`, and the right end of the tabs **never** shows
  `GUARD1`-`GUARD4`.
- MAX after 60 s: `________ %`

**W2. Velocity on the STEP lights (#93, 1 min).** Stop the beat (STOP), HOME, lower pad 6 (bass).
- STEP 3 and 15 brightest green (accents), STEP 7, 11 and 12 medium, STEP 4 dim (velocity 70).
- Lower pad 5 (rim): STEP 16 **blinks** (50% probability), STEP 4 and 12 steady.
- Back on track 6, hold STEP 4 + OK (step page), turn B (VEL) to `20`, OK: STEP 4 now dimmest of
  all. Four greens easy to tell apart? `____` Put VEL back to `70`.

**W3. TUN as a note (#88, 2 min).** Lower pad 1 (kick), EDIT (page SRC).
- A reads `G-1+` (the factory kick is a little sharp of G1), not `055`.
- One click right: `G#1-`, and the kick is a semitone higher. Twelve clicks from `G-1+`: `G-2`,
  an octave up. Back to `G-1+`.
- Push A: `TUN AS NUMBERS`, A reads `055` and a click is one count. Push A again:
  `TUN AS NOTES`.
- Lower pad 7 (chord), same page: TUN to `C-4`, twelve clicks up: `C-5`, an exact octave.
  Back to `C-4`. Is NOTE view the right default? `____`

**W4. The editable duck (#89, 2 min).** PLAY. MIXER, screen key RIGHT until `MIXER DCK 1-4`.
- DCK 1-4: T1 `SRC`, T2-T4 `35%`, the DUCK page says `DUCKS UNDER T1`. RIGHT: DCK 5-8, all `35%`.
  RIGHT: `MIXER DUCK`: `SRC T1`, `ATK 3`, `HLD 40`, `REL 120`. Nothing overlaps.
- DCK 5-8: T6 (bass) and T7 (chord) to `100%`: they pump hard on every kick, no click. To `OFF`:
  no pumping. Back to `35%`.
- DUCK: D (REL) to about `500`: a slow breathing pump. Back to `120`.

**W5. LONG + HALL: the MAX reading (13j / U9, 2 min).** Still playing.
- MIXER, RIGHT to DLY+: push A: `DLY LONG`. B (MUL) to `X4`, C (WOW) and D (DIF) about half.
- RIGHT to REV+: push A: `REV HALL`. D (SHM) about half.
- STOP, PLAY (MAX restarts), 60 s: **MAX `________ %`** (against W1's). Leave both on for W14.

**W6. ENV: a pad on track 7 (#90, 2 min).** Lower pad 7, EDIT, screen key RIGHT six times: `ENV`.
- The page reads `3MS 0% 60MS 0%` and `SUS 0: ONE-SHOT`; the eight page boxes fit, and the
  envelope is drawn under the rows. The stab sounds as it always did.
- B (SUS) to about `70%`, A (ATK) about `400MS`, C (REL) about `2.0S`: line `HOLDS: PAD OR LEN`.
  Hold STEP 4 + OK, C (LEN) to `16 STP`, OK: the chord swells in, holds the bar and fades into the
  next. No click at either end.

**W7. The track pad holds (#94, 30 s).** Still on ENV, hold lower pad 7 for five seconds.
- The note holds at the SUS level while the pad is down and fades over REL when let go.

**W8. KEYS: the pads are a piano, the STEP keys are steps (#85, D12, 3 min).** HOME twice
quickly: `KEYS`, on track 7.
- The pads light as a keyboard: root bright, scale notes dim, the rest dark, two dim white pads in
  the upper row (octave down / up).
- Lower pads play C to C, upper pads the sharps between them. Soft and hard hits sound different.
- Hold a three-note chord five seconds: it holds, and fades over REL when let go. Let go of one
  note of three: only that one fades.
- The upper pad between E and F: `OCT` down; the last upper pad: `OCT` up. LEFT/RIGHT: `OCT` too.
- Tap STEP 5: a trig, as on GRID, and the screen still shows the piano and `STEP KEYS 1-16`;
  pad-row right: `17-32`. Play a chord on the pads while tapping STEP keys: both work at once.
- FUNC + lower pad 1: the kick mutes on the bar; again: back.
- Plays like a keyboard? `____`

**W9. Hold STEP + an upper pad edits the step (D6, #140, #153, 3 min).** GRID, track 2 (clap).
- Hold STEP 5, press MUTATE: `STEP 5 PROB 75%`, again `50%`; the STEP 5 light blinks; let go:
  the trig did not toggle.
- Hold STEP 5 + REPEAT four times: `RTCH 2`, `3`, `4`, `OFF` (hear the ratchet). + FILL:
  `COND FILL`, the step plays only with FILL held. + MUTE: `COND 1:2`.
- Pad first: hold FILL, tap STEP 15: `FILL TRIG`, and the clap plays on 15 only while FILL is held
  (the step page shows COND FILL). Tap it again with FILL held: `FILL TRIG OFF`.
- **Hold STEP + THROW (#153).** A track with a short hit on STEP 5, delay send 0. Hold STEP 5 +
  THROW: `STEP 5 DLY FULL`, and from the next pass only that hit echoes; again: `STEP 5 DLY OFF`,
  dry. Hold FUNC too: `STEP 5 REV FULL`, that hit alone in the reverb. FUNC + CLR takes it back.
  THROW alone still throws the whole track while held.
- In PERFORM (FUNC+MIXER) tap STEP 5: a trig; hold STEP 5 + turn VALUE: the note, no toggle.
  MUTE pad on: STEP 1-8 still recall mute states. MUTE off.

**W10. Macro learn by turning (D11, #141, 3 min).** PLAY, PERFORM, lower pad 6 (bass).
- Push B: EDIT opens, `LEARN B 0/4 TURN KNOBS`. Turn CUT down and RES up, then OK: `B: 2 PARAMS`,
  and the sound is back as it was.
- In PERFORM turn B up: it goes to the sound you dialled; back to 0: the sound as before.
- With B up, EDIT on the bass, turn CUT: `HELD BY MACRO B`. Turn B back to 0.
- Push B again, push the CUT knob: it comes off (`B T6 CUT OFF ...`). CLR ends LEARN; **CLR again
  at once** does nothing (the track is **not** cleared). HOME also ends it.
- PERFORM's STEP keys assign nothing now: they are steps (W9). Easier than the old way? `____`

**W11. Step stutter and the rate (#151, 3 min).** PLAY A01 on GRID.
- Hold REPEAT, then hold STEP 1: `STUTTER 1 1/16`, the whole kit hammers step 1, the beat repeat
  stops; the live strip shows `ST1 R1/16`. Still holding, RIGHT twice: `STUTTER 1/32`, faster; LEFT back.
- Hold STEP 5 too: the stutter jumps to the backbeat; let STEP 5 go: back to step 1. Let go of
  STEP 1: `STUTTER OFF`, and the beat comes back **in time**, as if it had played on. No trig
  toggled.
- FUNC + STEP 3 under REPEAT: only the selected track stutters, the rest plays. Let go of REPEAT
  with a STEP still down: the stutter stops, the STEP's release toggles nothing.
- Turn a filter knob during a stutter: you hear it move (it is not audio repeat).
- FUNC + FILL (NOTE RPT), hold lower pad 2, RIGHT: `ROLL 1/16T`, the roll speeds up; let go:
  LEFT/RIGHT are GRID's again. FUNC + FILL off. Feels like a stutter, in time? `____`

**W12. Patterns and projects (#139, #140, 4 min).**
- **Pattern menu.** PROJECT, cursor on A01, hold OK: `PATTERN A01` and the list COPY PASTE CLEAR
  DOUBLE. DOWN to DOUBLE, OK, OK: `A01 DOUBLED`, GRID shows 32 steps, the second half a copy of
  the first. A short OK tap still queues the slot. CLR closes the list. FUNC+CLR undoes the double.
- **Copy, paste, clear.** PROJECT, cursor on A01, FUNC+UP: `A01 COPIED`. RIGHT to A06,
  FUNC+DOWN: `AGAIN: PASTE TO A06`, again: `A01 PASTED TO A06`; OK plays A06, the same beat.
  FUNC+LEFT twice on A06: `A06 CLEARED`, A06 is empty.
- **LEN repeat.** GRID, hold FUNC + pad-row LEFT: the length drops one, then after a moment runs
  down steadily (16 to 1 in about a second). Let go of either key: it stops at once. Back to 16.
- **FUNC + pad mutes.** Playing, within one bar: FUNC + lower pads 1, 3 and 5. **All three** mute
  on the bar line. Again for all three: back. Stopped: FUNC + pad 2 mutes at once (`T2 MUTE`),
  PLAY: the snare stays muted. FUNC + pad 2 again.
- **NEW is empty, LOAD DEMO.** FUNC+HOME, NEW PROJECT, OK, OK: GRID shows no steps, every pad
  still plays its sound, centred (headphones: kick, hats and perc all in the middle).
  FUNC+HOME, UP, UP (`LOAD DEMO`), OK, OK: `DEMO PROJECT`, and the demo beat is back.

**W13. Play modes (#148, 3 min).** PLAY A01, lower pad 3 (hats).
- GRID, hold OK (the track menu), UP to `PLAY` (under SPEED): `FWD`. RIGHT: `T3 PLAY REV`, the hats
  run backwards and the STEP light walks right to left. RIGHT: PING (forward one bar, back the
  next). RIGHT to `RND1`: the hats scramble but stay on the grid and in the swing; `RND4` (two
  more): whole beats swap places.
- STOP, PLAY: the same RND bars come back in the same order (seeded). FUNC+CLR: back one mode.
  FILL still plays FILL steps, ratchets still roll.
- LEFT down to `FWD`: the pattern is exactly as written. Sounds musical in a jam? `____`

**W14. CPU guard under load (#83, 2 min).** KEYS (HOME twice), LONG and HALL still on from W5,
beat playing.
- Hold six pads at once for ten seconds, then let go. Oldest notes fade to make room, nothing
  clicks or hangs. MAX: `________ %`
- If `GUARD` appears: the chords get thinner with no crackle, and after you let go it counts down
  one level a second and disappears. If it never appears, that is fine; MAX is the reading.
- With `GUARD` up (if it came), STOP twice: it disappears at once.
- Then tidy up: EDIT ENV on track 7, SUS back to `0%`. MIXER DLY+ and REV+: push A on each:
  `DLY CLASSIC`, `REV ROOM`.

**W15. A capture does not kill the knobs (#101, 1 min).** PLAY, PERFORM, VALUE fully down.
- OK: `SCENE CAPTURED`. EDIT, turn C (CUT) on the bass: the sound moves, not just the screen.
- FUNC+MIXER, turn VALUE up one click: the captured scene takes over again. Back to 0: the knob's
  sound is back. Does editing feel normal? `____`

**W16. CLEAR PATTERN (#86, 1 min).** Beat playing.
- FUNC+HOME, UP three times (CLEAR PATTERN), OK: `OK AGAIN: CLEAR`, nothing changes.
- OK again: `CLEARED FUNC+CLR UNDO`, the menu closes, every track silent, GRID empty.
- FUNC+CLR: the whole beat is back at once.
- One OK, wait 3 s, OK: it only asks again.

**W17. Projects: save as, rename, delete (#91, 5 min).**
- Before saving, two things to find again: MIXER DCK 5-8, T6 to `80%`; the track menu's PLAY on
  track 3 to `REV` (GRID, hold OK).
- FUNC+HOME, SAVE AS, name `TEST` (A and VALUE), OK: `SAVING`, then `NOW TEST`.
- PROJECT, screen key RIGHT four times (PROJECTS). Bottom hint `PUSH B REN  C DELETE`.
- Cursor on `TEST`, push B: `RENAME`, `FROM TEST`. Make it `TEST2`, OK: `RENAMING`, the list
  shows `TEST2` and `NOW TEST2`. No click or LOAD jump while the beat plays.
- Power cycle: STRATA comes back with `TEST2`, MIXER DCK 5-8 shows T6 `80%` (the duck saved), and
  the hats still run backwards (`T3 PLAY REV`: the play mode saved).
- PROJECTS, cursor on `DEFAULT`, OK twice: `OPENING`.
- Cursor on `TEST2`, push C: `OK TWICE: DELETE`. OK, wait 3 s, OK: only `OK AGAIN: DELETE`.
  OK, OK: `DELETING`, gone from the list.
- Push C on `DEFAULT`: `PROJECT IS OPEN`, nothing else.

**W18. Streamed LEN (#91, optional, 2 min).** Only if a 45-55 MB WAV (4-5 min) is in `/SAMPLES`.
- Track 8, EDIT, OK: pick the file. AMP page, C (PLY) to LOOP; one trig on STEP 1.
- SRC page, C (LEN) halfway: it stops halfway through the file and loops back to the start with
  no gap. LEN very short (under 2 s): loops with no `STREAM LATE`.

**W19. Help for the screen you are on (#107, 3 min).** Hold FUNC alone on each screen below
for a second; it shows that screen's help, with `PAGE 1/11` at its foot.
- GRID on the kick: `GRID SRC KCK`, then `A TUN TUNE` ... `D CLK CLICK`, `PUSH A     NOTE VIEW`.
- Still holding FUNC, tap RIGHT: `STEPS:` (`STEP+LATER STEP  LEN` among them),
  `HOLD STEP + PAD:`, `RANGE AND TRACK:`, `STEP LIGHTS:`, `FUNC + KEY:`, `FUNC + KNOB OR PAD:`,
  `UPPER PADS`, `VALUE FX MIXER:`, `VALUE FX STEPS:`, and round to page 1. LEFT goes back. GRID's
  own knob page did **not** change.
- Let go of FUNC: GRID is back. Hold again: page 1 again.
- Tap FUNC quickly on its own: the toast says `HOLD FUNC: HELP`. FUNC + MIXER: PERFORM, no such toast.
- EDIT on track 2 (snare): `EDIT SRC SNR`, `B SNP SNAPPY`. Screen key RIGHT to ENV (without FUNC),
  hold FUNC: `ASR: SYNTHS GRN SMP`. Track 7: `A ATK ATTACK`, `SUS 0  ONE-SHOT`.
- MIXER DUCK: `A SRC SOURCE TRACK`. PERFORM: `PUSH A-D   LEARN`. Push A (LEARN), hold FUNC:
  `MACRO LEARN:`; CLR ends it. KEYS: `LOWER PADS WHITE KEYS`. PROJECTS: `PUSH B     RENAME`.
- Every page legible, nothing cut off or overlapping? Anything missing you looked for? `____`
- No emulator scenario covers this: `emulate.py` releases every key 20 M cycles (about 54 ms)
  after pressing it, so it cannot hold FUNC for 0.6 s. The host tests draw every page.

**W20. The performance mixer and looper on VALUE (5 min).** A01 playing, GRID.
- Push and hold VALUE: the STEP keys turn dim amber (the sixteen slots). Still holding, tap
  STEP 4: `4 ECHO RISER`, STEP 4 bright green. Let go of VALUE: the grid's lights are back and no
  trig was added on STEP 4.
- Turn VALUE up slowly: `ECHO RISER 10` ... `127`, the echoes climb and build. The tempo did
  **not** change. Back to 0: the dry beat, exactly as before.
- Push VALUE + RIGHT a few times with VALUE up: the effect changes (`5 ECHO FREEZE`, `6 REVERB
  WASH`, `7 MUTE BUS` ...) and keeps the amount, crossfading over a beat. Try 10 PUMP,
  12 NOISE RISER, 15 BUILD (7 MUTE BUS is in W20b). Any click when switching? `____`
- Push VALUE + STEP 16: `LOOP 4 BAR: NEXT BAR`, STEP 16 red. Four bars later it is green.
  Turn VALUE up: the loop takes over. Mute the hats and kick (FUNC + lower pads): you only hear it
  once VALUE goes back down. Loop in time and without a click at its end? `____`
- With the loop up, push VALUE + STEP 1 and turn: the low-pass sweeps the loop too.
- With an effect up, press VALUE and let go without turning: `... 0`, the effect rides out over
  a beat (FX GLIDE, W20c), still picked (turn again: it comes back). PERFORM: turn the morph,
  press VALUE: `MORPH 0`. The tempo never resets.
- With an effect up, hold VALUE down for a second and let go: nothing resets, the amount stays.
- Push VALUE + STEP 16 with the loop playing: `LOOP OFF: VALUE TEMPO`, the loop falls silent but
  is kept; STEP 16 again picks it back up.
- Push VALUE + CLR: `FX OFF`. Again: `LOOP CLEARED`. MAX meanwhile: `________ %` (U11 is in 13o).

**W20b. Gestures that moved, MUTE BUS and MORPH (#145, 3 min).** A01 playing, the chord's SnA up.
- FUNC + turn VALUE is ENERGY since W97: the DJ filter does not move. FUNC + push D is
  the kill for all bands since (W77). FUNC + MUTATE is LOCK now (W20c): tapped with no lock it says
  `NO LOCK: HOLD STORES` and freezes or mutates nothing.
- Push VALUE + STEP 7 (`7 MUTE BUS`), turn VALUE up slowly: every track fades out evenly and the
  delay and reverb ring on. At the top only the tails. Back to 0: the beat at its own level,
  no click? `____`
- Store two scenes on A and B (PERFORM). On GRID, push VALUE + STEP 4 and turn ECHO RISER up a
  little, then push VALUE + STEP 13 (`MORPH 0`): the echo stays. Turn VALUE: `MORPH 64`, the
  sound moves towards B. Push VALUE + STEP 13 again (`MORPH KEPT: VALUE TEMPO`), go to PERFORM:
  the morph bar is where you left it, and VALUE carries on from there.

**W20c. LOCK and FX GLIDE (#149, 5 min).** A01 playing.
- Hold FUNC + MUTATE for half a second: `LOCK A01 STORED`, the top line shows `L`, the MUTATE pad
  half bright. Tap a few steps on track 1, turn the bass's CUT, mute the hats (FUNC + pad 3), turn
  a macro: within a moment the mark reads `L+`.
- Tap FUNC + MUTATE: `BACK TO LOCK A01`, at once and in time: the steps, the bass's cutoff, the
  hats and the macro all back, `L`. Any click or stumble at the jump? `____`
- Tap again: `SWAPPED BACK A01`, the changed version back, sound included. Tap a few times:
  a clean A/B? `____`
- MUTATE (no FUNC), then before OK/CLR tap FUNC + MUTATE: the verdict hint goes, CLR afterwards
  does not bring the mutation back.
- A02 (PROJECT, STEP 2): no `L` there; tapping says `NO LOCK: HOLD STORES`. Back on A01, `L` again.
- Push VALUE + STEP 4, turn ECHO RISER to about 100, then tap VALUE: `ECHO RISER 0`, and it rides
  out within a 1/16 instead of cutting. FUNC + tap VALUE on another try: a hard cut. Musical? `____`
- With ECHO up, push VALUE + STEP 10: the echo rides out over a 1/16, then PUMP is picked.
  Push VALUE + RIGHT with PUMP up: a crossfade to CRUSH over a beat.
- Hold VALUE pushed and **hold** STEP 6 (WASH): after a moment the wash swells to full while held,
  and rides out when you let go of the STEP; WASH stays picked. A quick tap of STEP 6 lets it go.
- FUNC menu, FX GLIDE: `1 BEAT`; try `1 BAR` and `1/16` on the VALUE tap. Which default? `____`
- With an effect up, tap FUNC + MUTATE to jump to the lock: the effect rides to 0 over the glide.
  MAX after all of this: `________ %`

**W21. Samples from the SmplTrek's own folders (#117, 2 min).** Needs a card the stock firmware
has used, with at least one WAV in `SmplTrek/Pool/Audio` (copy one there on a PC if it is empty).
- Track 8, EDIT, OK, then CLR until the top: `SAMPLES/ POOL/ SMPLTREK/ RECORD/`, nothing cut off.
- OK on `POOL/`: the caption ends in `POOL/AUDIO`, and the pool's WAVs are listed. OK on one:
  it loads and plays, as from `/SAMPLES`.
- CLR three times: `/SMPLTREK/POOL`, `/SMPLTREK`, then the top with the cursor on `SMPLTREK/`.
- OK on `SMPLTREK/`, then `PROJECT/`, a stock project, `AUDIO/`: its samples are listed and load.
- Save (FUNC+HOME, OK), power cycle: track 8 plays the SmplTrek file again, and OK in EDIT opens
  the browser on it. Boot the stock firmware once afterwards: its projects and pool are unchanged.
- Is `POOL` the folder you keep your samples in? Anything else under `SmplTrek` you expected at
  the top? `____`

**W22. The VA sound rework, one filter, FDE and velocity (#118, #147, 4 min).** Beat playing, A01.
- Lower pad 6 (bass), EDIT, screen key RIGHT seven times: the eighth page box, `OSC`, with WAV
  OS2 SUB DRV reading `SAW OFF 090 024`, and `OS2: DET 1-63 SYN 64+` below. The eight boxes fit.
- FLTR page: CUT RES ENV FDE, the synth's own filter, with its envelope drawn below; FDE `0`
  reads `FDE 0: 0.55 X DEC`. SRC's TON at 64 is flat. 13q has the deeper checks.
- B (RES on FLTR) slowly to the top: the squelch grows over the whole knob, and near the top the
  filter whistles at a steady level with no crackle or runaway.
- OK (SOUNDS): try ACID with the beat running (RES high, CUT low, ENV up: it should squelch at
  once), then FAT, REESE, SYNC and LEAD. Each is usable without touching a knob? Too loud or too
  quiet against the kick? `____`. AS WAS.
- Track 7 (chord), OK: STAB, PAD, STRING, BRASS. AS WAS.
- OSC page on track 6: B (OS2) up from 0: `D0`... a slow chorus, then a wide Reese by 63 (`D60`);
  past 64 `S+0`... a bright, tearing sync sweep. D (DRV) up: thicker and dirtier, not much louder.
- STOP, PLAY (MAX restarts), 30 s with OS2 at `S+12` and DRV half on track 6: **MAX `____ %`**
  (against W1's). Then FUNC+HOME, RELOAD PROJECT (OK twice) puts the beat back.

**W23. WAVE MONO and WAVE POLY: the wavetable machines (#122, 4 min).** Beat playing, A01.
- Startup took about as long as before, and keys answer at once? (No wavetable is built at boot;
  a table is built the first time a track sounds it, so the first note may be sub only.) `____`
- Lower pad 6, FUNC+EDIT (MACHINE): `WMN` and `WPL` in the fourth column; the names fit their
  boxes. DOWN three times from MNO: `WMN`. The bass keeps playing, now a wavetable.
- OK (SOUNDS): SWEEP (the timbre opens on each note), GROWL, VOWEL (glides, "talks"), WARP. Each
  usable without touching a knob, at a sensible level against the kick? `____`
- EDIT, SRC: A reads a table name (`FM1`, `CLS`, ... `MLT`); turn A through all 16, B (POS) sweeps
  each one smoothly, no clicks or zipper. AMP C (MOT) reads `OFF` at 64, `+15` and `-15` at the ends.
- Track 7, MACHINE, DOWN three times: `WPL`. OK: PAD, EPIANO, BELL, CHOIR. AS WAS.
- 30 s with WPL on track 7 playing PAD and WMN on track 6 playing GROWL: **MAX `____ %`**
  (against W1's). Then FUNC+HOME, RELOAD PROJECT puts the beat back.

**W24. FM4: the four-operator FM machine (#126, 3 min).** Beat playing, A01.
- Lower pad 7, FUNC+EDIT (MACHINE): `FM4` in the fourth column, under `WPL`. DOWN four times
  from PLY: `FM4`. The chord keeps playing, now FM.
- OK (SOUNDS): EPIANO (bright strike, mellow ring), BELL (inharmonic, long), BRASS (swells, holds
  for LEN), ORGAN, GLASS. Each usable without a knob, at a sensible level against the kick? `____`
- EDIT, SRC: A reads `A1`-`A8`, B reads `0.5` ... `14`; C (IDX) brightens smoothly, no zipper.
  ENV shows `ISU` in D. OSC: `DET FIN BRT CAR`.
- 30 s with FM4 on track 7 playing PAD: **MAX `____ %`** (against W1's). Then FUNC+HOME,
  RELOAD PROJECT puts the beat back.

**W25. GRAIN: easy to dial in (#134, 5 min).** Beat playing, A01. Put a WAV with something
sustained in it (a pad, a voice, a chord) in `/SAMPLES` first; `unit-test/STRATA_1.WAV` will do.
- Lower pad 8, FUNC+EDIT (MACHINE), DOWN once from `SMP`: `GRN`. OK opens the sample browser
  there: pick the WAV. EDIT: SRC reads `0%  151MS  X4.3  71MS`, AMP `C-4 0% HOLD 118`. A cloud,
  about as loud as the other tracks, not buried under them? `____`
- OK on EDIT opens `SOUNDS` with the cursor on CLOUD. Try each: PAD (swells, holds for LEN, long
  tail), FREEZE (one moment held), SHIMMR (an octave sparkles on top, steady rather than in
  bursts), DRIFT (wanders through the file), STRTCH (the file at half speed, same pitch), STUTTR
  and CHOPS (gapped, plucked). Each usable without a knob? `____` POS stays where you put it.
- PIT in NOTE view, twelve clicks up: `C-5`, an exact octave (no beating against PIT 64).
- ENV and OSC pages: `ATK SUS REL ---` with `SUS 0: DEC DECIDES`; `SCN PSP --- ---` with
  `PSP: DET 1-63 OCT 64+`. SCN up from `OFF`: the cloud moves through the file, faster as it rises.
- SHIMMR on track 8 for 30 s: **MAX `____ %`** (against W1's; E16). Then FUNC+HOME, RELOAD
  PROJECT puts the beat back.

**W26. The screen frame (#144, 3 min).** Beat playing, A01.
- Top line `A01 1.1 130.0 > ..%`: the bar.beat counts `1.1` ... `1.4`, `2.1` ... in time, and the
  thin line under it fills left to right once per pass, empty again on STOP. `____`
- The right edge's column moves with the beat, a bright dot hangs at the top of each hit for
  about a second; turn the master up until it limits: the column's top pixel lights. `____`
- PERFORM: move the morph, a macro, push VALUE + STEP 4 (an effect), throw a kill: the live strip
  shows `S..`, `M:A`, `FX4`, `K:L`; each goes away as it comes back to rest. `____`
- Step through every screen (HOME, EDIT, MIXER, PROJECT, KEYS, FUNC menu, SOUNDS): nothing of
  the screen's own runs into the meter column or the strip. Screen updates smoothly with all 8
  tracks playing? `____`

**W27. Locks on screen (#146, 3 min).** Beat playing, A01, HOME, lower pad 1 (kick).
- Hold STEP 5 and turn A: the line `S5 ... ..>..` counts the lock while the kit value stays;
  slot A's bar follows the lock and a hollow tick stays at the kit value. Push A: `S5 ... .. KIT`,
  tick gone. Same in EDIT (EDIT key). Readable at arm's length? `____`
- GRID: STEP 5's cell has a dot (lock). Hold STEP 6 + FILL: top-left corner cut; + MUTATE:
  top-right cut; + REPEAT: two teeth along the bottom. The four told apart at a glance? `____`
- PERFORM: press a pad hard: macro A's bar rises, a tick stays at the knob. `____`

**W28. Waveforms and envelopes in EDIT (#150, 4 min).** Beat playing, A01. Needs a drum break in
`/SAMPLES`.
- HOME, lower pad 8 (the loop track, SMP), EDIT, SRC page: the placeholder's waveform under the
  knobs with `NO FILE` over it. OK, pick the break: `LOADING`, then its waveform. `____`
- Turn B (STA) and C (LEN): the bright lines move and the part outside them dims. D (SLC) to
  about 4: dotted lines at the slices; push D (SLC AUTO): they jump to the hits. `____`
- The loop playing: a bright column runs through the window in time, one per voice. `____`
- AMP: the envelope's corner moves with A (ATK) and B (DEC), letters A and B on it. Track 7
  (chord) ENV, then FLTR: SUS lifts the plateau, ENV lifts the filter curve. `____`
- MACHINE: track 8 to GRN, back to EDIT SRC: a bracket at POS, ticks flickering inside it as
  grains come and go, brighter when louder. Turn A (POS) and B (SIZ): the bracket follows. `____`
- Screen still smooth at 20 fps with all eight tracks playing and a 30 s file loaded? Keys never
  dropped while a long file loads? `____`

**W29. FEEL, REL ALL and LEN ALL (#152, 4 min).** PLAY A01.
- PROJECT, screen key RIGHT twice (PATTERN): `FEEL OFF` under SWG. Turn D one click:
  `FEEL DRIFT 1`; on to `DRIFT 4`: the parts loosen against each other, still in time. On to
  `WAVE 6`: over four bars the whole beat lays back, then rushes, then settles. Too much, too
  little, the right range? `____` STOP, PLAY: the same drift comes back. FUNC + CLR: one step
  back. Back to `OFF`: dead on the grid again.
- PERFORM: the line under the macros reads `FUNC+A/B REL/LEN ALL`. FUNC + turn A left:
  `REL ALL -2` .. `-40`, every track's tail shortens together, kick, hats and the chord's
  release; the live strip shows `RL-`. Turn it back quickly: it stops on `REL ALL 0` and the kit sounds
  exactly as before. Right: everything rings longer.
- FUNC + turn B: `LEN ALL 50%`, the bass and chord notes halve; `200%`, they hold twice as long;
  the drums do not change. Away from rest the line reads `REL -12 LEN 71%`.
- Hold FUNC + MUTATE (a lock), move both, tap FUNC + MUTATE: both jump back. Useful ranges? `____`

**W30. LFO TRIG, a gliding TUN and the cutoff floor (5 min).** Beat playing, A01.
- HOME, lower pad 6 (bass, MNO), EDIT, LFO page. A = SAW, B = about `8.0` Hz, C (DEP) 127,
  D = CUT. Push B: `LFO TRIG RETRIG`, the last line ends `RETRIG`: every bass note now starts
  bright and closes the same way. Push B again: `ONE-SHOT`: each note a quick squelch, then the
  knob's own sound until the next note. A = TRI: a swell in and out per note. `____`
- B to about `0.5`, still ONE-SHOT, A = RMP: each note rises slowly and stays up. `____`
- Push B back to `FREE`. D = TUN, B about `0.25` Hz, C about 20: a slow pitch drift with no
  audible steps; on track 7 (CHORD, PLY) with D = TUN, B about `5.0`, C about 4, a held pad
  (KEYS) has vibrato. On a drum track TUN still steps (expected). `____`
- D = CUT, C 127, FREE, B about `1.0`: the sweep never shuts the bass off; it bottoms out around
  100 Hz. Then a scene: CUT 0 in scene B, PERFORM, VALUE to B: the bass stays faintly audible.
  Turn CUT itself to 0 in EDIT: the filter closes all the way (the knob may). `____`
- Save, reload: TRIG is still what you left. Open a 0.3.x project: every LFO FREE. `____`
- MAX with four tracks in ONE-SHOT against the default beat alone: `________ %`

**W31. The mixer back to rest in a 1/16 (5 s each).** Beat playing, A01, FX GLIDE `1 BEAT`.
- Push VALUE + STEP 4, turn ECHO RISER to about 100, tap VALUE: the echo is gone within a 1/16,
  smoothly, no click. Before, it took the whole beat. `____`
- Hold VALUE pushed and hold STEP 6 (WASH): it still swells in over the beat; let go of the STEP:
  out within a 1/16. Same with VALUE + CLR. Short enough, and still click-free? `____`

**W32. The kill EQ learnt by turning; the pad-row keys go round (#156, 3 min).** Beat playing, A01.
- PERFORM, push A: `LEARN A 0/4`. MIXER, screen keys to the EQ page: the toast still says
  `LEARN A`. Turn LOW down to `KILL`: the lows go. OK: `A: 1 PARAM`, and the lows are back
  (LOW `0`). PERFORM: turn A up over a bar: the lows fade to nothing; A back to 0, they return. `____`
- Push A again, MIXER EQ page, push A: `A EQ LOW OFF 0/4`, no kill. Push B: `KILL MID` as
  always; again: `MID BACK`. CLR ends LEARN. `____`
- PERFORM, FUNC + STEP 6: a trigless step on page 1's step 6, no macro change. `____`
- GRID, pad-row right four times: pages 2, 3, 4, then 1 again; pad-row left from 1: page 4. `____`

**W33. The livelier frame and the draw time (2 min).** Beat playing, A01.
- The meter at the right edge moves with the beat over most of its height, in segments, the top
  few bright only on the loudest hits (it used to sit low). `____`
- The progress line under the top line shows dim beat marks ahead of a bright head. `____`
- PROJECT, screen keys right to SETUP: `DRW` and a figure in ms at the top right. Write it down:
  `DRW ____ MS` (under 5 is fine). `____`

**W34. GRID glows, PERFORM's gauges and meters (3 min).** Beat playing, A01.
- GRID: each trig that plays gets a bright outline that fades behind the playhead, a trail
  following the beat. Stop: nothing glows. `____`
- PERFORM (FUNC + MIXER): four round gauges for the macros with their values under them, a dim
  scope of the output moving behind them, and under the REL/LEN line eight short meters, one per
  track, jumping with each sound. Turn A: gauge A's arc and needle follow. Stop: the meters give
  way to `AUTOFILL: FUNC MENU`. `____`
- Still smooth? Keys answer at once while PERFORM moves? `____`

**W35. The LFO page draws its LFO; envelopes light up as a note runs (3 min).** Beat playing, A01.
- Lower pad 1 (kick), EDIT, screen keys to LFO. Turn C (DEP) and D (DST) up: the `NOW` line moves
  up and under it a wave with a bright dot running along it; at the right a line drawing what the
  LFO did. Turn A through the shapes: the drawing follows. B up: the dot runs faster. `____`
- DEP back to 0: the picture goes, `LFO OFF: SET DEP+DST`. `____`
- Lower pad 8 (SAMPLE), AMP page: as each note plays, the area under the curve lights up behind
  the riding square. `____`

**W36. LIVE RND in PERFORM (4 min).** Beat playing, A01.
- PERFORM (FUNC + MIXER). FUNC + turn D one click at a time: `LIVE RND1 7 TRK` .. `RND16`, and
  it stops there; the line under the macros reads `LIVE RND16 FUNC+D` and the live strip `RN16`. RND 1:
  every part scatters; RND 4: the beats of each bar trade places, still on the grid. Musical at
  which units, for techno and for ambient? `____`
- The kick went straight from the first click while the rest jumps (it starts out, W77); no dot
  under meter 1. FUNC + lower pad 1: `T1 RND IN 8 TRK`, the kick jumps too. Again:
  `T1 RND OUT 7 TRK`. `____`
- FUNC + turn D all the way back: `LIVE RND OFF`, and the beat is exactly A01 again from the next
  step, no stumble. GRID: no step changed, CLR's undo has nothing new. `____`
- RND4 on, hold FUNC + MUTATE (a lock), turn it OFF, tap FUNC + MUTATE: the shuffle is back; tap
  again: OFF again. `____`
- MAX with RND1 on all eight against the default beat alone: `________ %`

**W37. Random lock ranges and parameter slide (4 min).** Beat playing, A01, GRID.
- Lower pad 2 (snare), EDIT, FLTR page. Hold STEP 5 and FUNC and turn the CUT knob up to about 30: the
  line under the rows reads `S5 CUT 64 R30` (your numbers), and a dim line sits under CUT's bar.
  Let go: the snare's brightness changes from bar to bar. `____`
- Hold STEP 5 (no FUNC) and push the CUT knob: `LOCK CLEARED`, and the snare plays the same every bar. `____`
- Lower pad 6 (bass). Hold STEP 1 and turn CUT well down; hold STEP 9 and turn CUT well up.
  Hold STEP 1 and FUNC and push CUT: `SLIDE ON`, the lock line ends in `/`. Let go: the filter now
  sweeps open from step 1 to step 9, smoothly, no zipper steps, then falls back. `____`
- Hold STEP 1 and FUNC and push CUT again: `SLIDE OFF`, the filter jumps on step 9 again. `____`
- Save, NEW, load the project back: the range and the slide are still there. `____`

**W38. Two MOD slots per track (5 min).** Beat playing, A01.
- HOME, lower pad 6 (bass, MNO), EDIT, LFO page: the last line says `PUSH C D: MOD SLOTS`. Push
  C: a toast `MOD1 LFO: TURN A KNOB`; push C twice more: `MOD1 VEL: TURN A KNOB`. Screen keys to
  SRC, turn CUT up by about 40: the toast `MOD1 VEL>CUT +40`. OK: `M1 VEL>CUT +40`, and CUT is back
  where it was. Play pad 6 soft and hard: hard notes are brighter. `____`
- On SRC, CUT's bar has a dim line under it from the knob up 40, and a bright dot on it that
  jumps with each note. The LFO page lists `M1 VEL>CUT +40` and `M2 OFF`. `____`
- Push D, push it until `MOD2 PRS`, turn RES (beside CUT) up about 30, OK. Hold pad 6 and lean on it: the
  resonance rises with the pressure and drops when you let go. `____`
- Push C, push again (`MOD1 PRS`), OK with no knob turned: slot 1 is now PRS on CUT, +40. Push C
  until `MOD1 OFF: OK CLEARS`, OK: `M1 OFF`. `____`
- Slot 1 to RND on PAN (FX page), about +50: each bass note lands somewhere else in the stereo
  field. Slot 1 to ENV on CUT with the LFO on SAW, RAT about `4.0`, DEP 0: a quick squelch per
  note while the LFO itself moves nothing. `____`
- Save, reload: both slots as you left them. Open a 0.3.x project: every slot off. `____`
- MAX with both slots on, on four tracks, against the default beat alone: `________ %`

**W39. Hear a sample before loading it (4 min).** Put a few WAVs in `/SAMPLES` first: a short
hit, a 44.1 kHz loop and a long stem (a minute or more). Beat stopped, A01.
- Lower pad 8 (SAMPLE), EDIT, OK: SAMPLES. DOWN to the hit, **push A**: `HEARING`, and the hit
  plays at once, whole. A toast says `HEARING 0/0S`, then the folder again. The
  `NOW` line and the track did not change. `____`
- DOWN to the 44.1 kHz loop, push A: it plays in tune and at its tempo, a line growing under its
  name. While it plays press DOWN: the next file plays instead, no click, no gap worth a note.
  Push A: `STOPPED`, a short fade. `____`
- The long stem, push A: how long before it sounds? `________` (it should be as quick as the
  hit). Let it run 20 s: no dropouts, `HEARING 20/..S`. `____`
- PLAY the beat, push A once on a file: `A AGAIN: HEAR` and nothing is heard. Wait 3 s,
  push A once: the same toast again. Push A twice quickly: now it plays. While it plays, DOWN
  hears the next file without asking again. STOP the beat: one push hears a file again. `____`
- With the beat playing and a file heard, the audition sits about 6 dB under full scale, not
  through the master effects or beat repeat. Too loud or too quiet against A01? `________`
- While one plays: OK loads it into track 8 (`LOADING`) and the audition stops; CLR, a folder,
  or HOME stop it too. FUNC + push A is still the kill EQ. `____`
- MAX while hearing the long stem over A01: `________ %` (it should add about 2 points at most).

**W40. WAVE's waterfall, GRAIN's sparks (3 min).** Beat playing, A01.
- Lower pad 7 (the chord), FUNC + EDIT, DOWN to `WPL` (WAVE POLY), EDIT, SRC page: under the
  knobs the table as a stack of waves. Turn B (POS) up: the bright wave moves back through the
  stack (up and right). Turn A through the tables: the stack changes shape. `____`
- Lower pad 8, FUNC + EDIT to GRAIN, EDIT, SRC: the grains drift as sparks with tails over the
  sample while the beat plays. `____`

**W41. MIXER's spectrum, vectorscope and fader meters (3 min).** Beat playing, A01.
- MIXER: beside each fader a thin meter jumping with its track. `____`
- Screen keys right to MST: under the four bars, bars of the spectrum dancing with the beat (the
  kick at the left, the hats at the right) with dots that hang at the top, and a small box at the
  right with a trace (a vertical line for a mono sound, wider for stereo). `____`
- On to EQ, kill LOW (push A): the left of the spectrum drops. Stop: both go blank. `____`
- SETUP's `DRW` with MST up while playing: `____ MS`. `____`

**W42. The screens rebuilt to the mockups (5 min).** Beat playing, A01.
- Top: `A01` and `T1` as white badges, bar.beat, the tempo and load small. A notice (turn a
  macro on PERFORM) pops up as a white bar and fades. Bottom: tabs, the screen's page lit. `____`
- PERFORM: four round gauges named by what they move, a big OUT scope with a glow, eight tall
  track columns. GRID: the playhead's column lit, trigs flashing. EDIT AMP / FLT / LFO / OSC on a
  WAVE track / SRC on GRAIN: big graphs. MIXER, screen keys to MST: a big spectrum, the
  vectorscope, CMP and LIM bars. Readable at arm's length? `____`
- SETUP: `TRACKS .. MAX ..` and `DRW ____ MS` with PERFORM up while playing. `____`

**W43. EDIT and MIXER as the drafts (6 min).** Beat playing, A01.
- EDIT on T1: one line of small knobs at the top, D at the bottom, a big picture: SRC the kick's
  waveform lighting up left to right on each hit; FLT a filter curve over a moving spectrum; AMP an
  envelope with a dot riding it; LFO a box with a dot on the shape (turn DEP and DST up). Readable
  at arm's length? `____`
- T6 (VA): FLT's curve jumps up on each note and falls back; OSC two saws and the sub. `____`
- MIXER: eight strips with meters, A-D over the four the knobs turn; screen keys on through DCK
  (bars dip with the kick), DLY (echoes), REV (a tail), ROUTE, MST (spectrum, scope, CMP/LIM, GR
  and LUFS), EQ (a curve; push A kills LOW). Stop: the meters and spectrum rest, the pictures stay.
  `____`
- KITS, SOUNDS, the FUNC menu: the cursor's row is a white bar. Hold STEP 1 + OK: the step page
  shows the track's lane with step 1 bracketed. SETUP's `DRW ____ MS` with MST up while
  playing. `____`

**W44. PROJECT's slots and MACHINE as pictures (3 min).** Beat playing, A01.
- PROJECT: eight blocks A-H at the top, A's letter lit; A01's cell white, the slots holding a
  pattern grey. Under them A's sixteen tiles show their steps, and a playhead runs across A01's.
  Move the cursor to A02 and press OK: its cell and underline blink until it plays. The pad-row
  keys: the lit letter and the tiles follow the shown bank. `____`
- FUNC+EDIT: the kit's eight pictures along the top, T1's framed; the twelve machines as
  pictures, KCK's lit, and two lines on what KCK is. DOWN walks the machine and the lines follow.
  SETUP's `DRW ____ MS` after a while on MACHINE. `____`

**W45. The last list screens as pictures (4 min).** Beat playing, A01.
- FUNC+REC: RESAMPLE. The segments move with the beat, the dB at their right; the dim history
  rolls. DOWN for 2 BAR, OK: `ARMED` blinks, then `REC` lit and the take draws itself left to
  right, the bar under it filling; after it the take stays grey with `LAST ...`. `____`
- T8, EDIT, OK: SAMPLES, six rows and T8's file under them with its length and rate. Push A on a
  file: `HEAR`, its name and seconds, a tape filling under a head. `____`
- T1, EDIT, OK: SOUNDS. Walk the list: the bars change with each preset, ticks where the kick
  differs now. `____`
- PROJECT, screen keys to CHAIN, FUNC+STOP: the entries as blocks, a playhead crossing the playing
  one; UP/DOWN move the bright frame and the steps under it. PATTERN: turn a track's swing with
  UP/DOWN, its bar grows. `____`
- FUNC+EDIT twice: KITS, each stored kit as eight small pictures, the cursor's row as names. KEYS
  (GRID twice): hold three pads of a chord, `HELD C4 E4 G4` and `C MAJ` lit; turn A, its gauge
  moves. MENU, SETUP, PROJECTS: no second line repeating the name. SETUP's `DRW ____ MS` after a
  while on KITS. `____`

**W46. Choke groups (3 min).** Beat playing, A01, the open hat on T4 sounding long.
- MIXER, TRK 1-4. Push C: `T3 CHOKE GROUP 1`, `C1` under T3's machine. Push D: `T4 CHOKE GROUP 1`.
  Now T3 and T4 cut each other both ways: the open hat stops dead (no click) on every closed hat,
  and a closed hat stops when the open one hits. Steps on the same 16th both sound. `____`
- Put T6 (the bass) in group 1 too (TRK 5-8, push B): every hat now cuts the bass and the bass
  cuts the hats. Listen for clicks at the cut: there should be none. Push B four more times: back
  to `T6 CHOKE OFF`, the bass rings over the hats again. `____`
- Save the project, load another and back: T3 and T4 still say `C1`. `____`

**W47. CLICK and COUNT-IN (3 min).** Beat stopped, A01.
- FUNC + HOME, DOWN three times: CLICK. OK: `CLICK ON`. PLAY: a click on every beat over the beat, the
  first of each bar higher. It sits on the kick, not before or after it. RESAMPLE a bar: the take
  has no click in it. `____`
- STOP. In the menu, DOWN to COUNT-IN, OK: `COUNT-IN 1 BAR`. CLR. REC on, PLAY: four clicks
  (`COUNT-IN 4` .. `1`), then the beat starts on step 1 on the next beat. Hit pads during the
  clicks: nothing is recorded. Hit them after: they land where played. `____`
- CLICK OFF, COUNT-IN `2 BAR`, REC, PLAY: eight clicks even with CLICK off, then the beat. STOP
  during the clicks: silence, and the next PLAY without REC starts at once. `____`

**W48. Chords recorded note for note (4 min).** Blank pattern, T7 (VA POLY), KEYS, PLAY, REC.
- Hold three pads of a chord at once on one step: it plays back as all three. Hold STEP on it:
  `NOTE C4 +2`, and no `LOCKS` on the line. `____`
- Next pass, play one other note on that step: the chord is gone, the new note alone (REPLACE).
  `____`
- FUNC+HOME, REC MODE to `ADD`: the edit line reads `REC+`. Play one note a pass on one step for
  three passes: it builds up to a three-note chord. A MIDI keyboard on channel 7 does the same.
  `____`
- Hold the chord's STEP and turn VALUE: the whole chord moves. `____`

**W49. Ratchets over LEN (3 min).** Beat playing, A01, T1.
- Hold STEP 1 + OK: the step page. Turn C: LEN `16 STP`. Screen key right, turn C past 8: `ROLL/64`,
  `ROLL/48`, `ROLL/32`. The kick rolls in 32nds across the whole bar, every pass. The GRID cell
  shows the ratchet's two teeth, the step page's lane a cut at every hit. `____`
- Turn D (RAMP) to UP: the roll swells from soft to full over the bar. DOWN: it fades. `____`
- Put a plain trig on step 9: the roll stops there and step 9 plays once. Turn RTCH back below
  ROLL/64: an ordinary 8-hit ratchet in one step. `____`

**W50. A note repeat recorded (2 min).** Beat playing, A01, T3 (a hat) with no steps.
- FUNC+FILL (`NOTE RPT`), REC on. Hold T3's pad for about a bar, then let go: from the next pass
  the hat rolls in 16ths for that bar, from the step you pressed on. Hold STEP on it, OK: RTCH
  reads `ROLL/16`, LEN about `16 STP`. `____`
- REPEAT + LEFT to 1/8, record another hold on T4: `ROLL/8`. REC off, NOTE RPT off. `____`

**W51. Arp depth, ARPS and the new sounds (10 min).** Beat playing, A05 PAD.
- T7 (CHORD), EDIT, screen keys to ARP. Hold the step at the bar's start and clear its locks
  (push each knob) or play on: OK opens ARPS, `INTO T7 ARP ONLY`, fourteen rows. OK on TRANCE:
  each bar's chord is walked up two octaves at 1/16, accented on the beat. `____`
- Walk the list with OK on each: ROLLER (two and a rest, the melody turning against the bar),
  ACID (skipped 16ths, a 3-3-2 accent), BLEEP (random, now and then a double), DUB (held 1/8s on
  the tresillo), CONVRG (triplets closing in), FILL (a four-hit roll at the end of each bar),
  AMBNT (slow quarters over four octaves), DRIFT. `NOW` follows the loaded one. AS WAS: the
  chord plays as it did. CLR: back on the ARP page. `____`
- On the ARP page with MOD on, push A, B, C and D: `ARP VAR CONV`, `ARP RHY X-`, `ARP ACC X-`,
  `ARP RTC 2:4`; the picture shows dots for rests, tall notes for accents, a split slot for the
  ratchet, and the info line `VAR CONV  RHY X-  ...`. Each is heard at once. Push each round to
  OFF again. `____`
- Ratchets at the fastest: RAT 1/32T, RATCHET 4:16, tempo 180: every repeat is heard, none
  doubled into one (`____` MAX on SETUP). `____`
- T6 (BASS), ARP OFFBT on one held KEYS pad: offbeat 8ths in time. `____`
- New sounds: T1 SOUNDS RUMBLE, TIGHT, BOOM, HARD; T6 DUBBAS, RUBBER; T7 DUBCHD, WARM, SWELL; and
  on an FM4 track BLIP and DRONE: each sits near the part it replaces, nothing much louder. `____`
- Save, power cycle: the arp's settings and the loaded arp come back. `____`

**W52. GEN and EVOLVE (4 min).** Beat playing, A01, GRID.
- Tap OK: nothing opens, the toast says `HOLD OK: TRACK MENU`. Hold OK half a second: the track menu, `>GENERATE`, footer `T1  OK: RUN`.
  OK: `GEN T1 KICK BOTH`, a new kick part, four on the floor with a pickup or two. OK again:
  another one. Close with CLR and FUNC + CLR: the part before. `____`
- TYPE (one DOWN) reads KICK on T1, and FILL stands where LEAP was. RIGHT: `TYPE T1 SNARE`; up to
  GENERATE, OK: a backbeat on 5 and 13 with ghost notes. On T3 (the hats) GENERATE with FILL 100:
  off-beat hats, some 16ths rolling. On T7 (VA POLY) TYPE reads POLY and LEAP is back; GENERATE
  with LEAP 100: short chord stabs that change each bar and stay in the key, no voice dropping out.
  Save and power cycle: T1 still reads SNARE. Switch T1 to another machine and back: KICK again. `____`
- Screen key down to T6 (the bass), hold OK, OK: a bass line in the key (KEY on PROJECT), starting
  on the root. RANGE 2, LEAP 70, OK: wider and jumpier. WHAT to NOTES, OK: same rhythm, new notes. `____`
- DOWN to EVOLVE, RIGHT twice: `EVOLVE T6 2 LOOPS`. Every second pass the line changes (the
  MUTATION row says how: NOTES or VELOCITY are the clearest). In ORBIT it stays recognisably the
  same line after a minute. Tap a step on T6 while it runs: the trig stays through later turns. `____`
- MODE to DRIFT and wait a minute: it wanders off. HOME: `HOME: EVOLVE OFF`, the line from when
  EVOLVE went on, plus the trig you tapped. Read LOAD: no higher than without EVOLVE. `____`

**W53. MIX, and EVOLVE saved (3 min).** Beat playing, A01, GRID.
- Hold OK, EVOLVE on T1 every loop, MUTATION to `MIX` (after NOTES). Each pass the kick changes a
  different way: shifted, thinner or fuller, softer, looser. MUTATE in PERFORM now also offers MIX. `____`
- Set T6 to 2 LOOPS and MODE DRIFT. FUNC+HOME, SAVE, power cycle: T1 and T6 still evolve, DRIFT,
  MIX; the track menu shows them. HOME on T6: the bass as it was saved. `____`

**W54. Sound fixes and the kit library (#188-#191, 6 min).** Beat playing, A01.
- FM4 (#189): on T7, FUNC+EDIT (MACHINE), A to FM4, OK, SOUNDS BELL. EDIT SRC: ALG `A1`, IDX
  about 90. KEYS (HOME twice), play from C5 upwards: bright, but no whistle or out-of-tune tone
  under the note as it climbs. Low notes as bright as before. `____`
- DRIVE (#191): T1 (kick), EDIT FLTR, DRV fully up. Mute and unmute T1 (FUNC + lower pad 1) a
  few times on a long kick: no thump at the mute. The kick sits no lower in the mix than it
  did. `____`
- Arp RND (#190): T7 back to its own sound (SOUNDS, AS WAS), ARP page, MOD `RND`, RAT `1/16`:
  every pass plays a different run, where it used to repeat one. `____`
- Kit recall (#184, #188): put T3 and T4 in choke group 1 (W46), T6's LFO TRIG to RETRIG (push
  B on the LFO page), a MOD slot on T6 (W38) and T7's arp RHYTHM to `X-` (push B on ARP).
  FUNC+EDIT twice (KIT), FUNC+DOWN stores the kit in an empty slot. FUNC+HOME, NEW PROJECT, OK
  twice. KIT, the stored kit, OK twice: `C1` on T3 and T4, RETRIG, the MOD slot and `RHY X-` all
  back. LOAD DEMO afterwards (FUNC menu). `____`
- Optional, a spare card only (#188): PROJECTS, open a saved project and pull the card while
  `LOADING` shows; put it back. The project opens whole under its own name (or the old one stays
  under its own name), never a mix of the two. `____`

**W55. An older project's LFOs after the format change (4 min).** Needs a project saved by
v0.4.0 with LFOs on (a card from the v0.4 smoke test has one; else set two up on a v0.4.0 card
first: T1 SQR onto CUT, T7 S+H onto TUN, one step on T1 locking WAV to TRI, a scene that stores
T7's DST).
- Open it on this build: both LFOs play exactly as on v0.4.0, the locked step's TRI included, and
  EDIT's LFO page names SQR, S+H, CUT, TUN. `____`
- Turn WAV past S+H: it stops there; one click back is SQR. Same for DST at the last parameter. `____`
- Save, power cycle, open again: unchanged. `____`

**W56. GENERATE everywhere and the CPU guard (3 min).** Beat playing, A01, GRID. The guard used
to reach `GUARD4` here at a 40-60% top line.
- Hold OK for the track menu: DENSITY 100, RANGE 3 OCT, LEAP 100. OK on GENERATE three times; then
  for each of T2-T8 (pad to select, hold OK, OK three times). Let it play a minute. The top line
  reads `____`-`____ %`; `GUARD` does not appear, or if it does, only for a moment while MAX
  passes 90%: MAX `____ %`, highest `GUARD` `____`. No click, no crackle. `____`
- Same with three or four tracks switched to VA POLY or FM4 holding chords: `GUARD` may come
  when MAX nears 90%, and it counts down within a few seconds once you mute those tracks. `____`

**W57. Triplet speed (2 min).** Beat playing, A01, GRID, track 3 (the closed hat) selected.
- Hold OK (the track menu), SPEED, LEFT once: `T3 LEN 16 X3/2`. The hat runs faster than the kick, a
  little off the bar. FUNC + pad-row keys to LEN 24: now it comes round on every bar, in
  triplets against the straight kick. `____`
- LEFT again is 2, RIGHT twice is 1; CLR undoes one step at a time. Save, open: 3/2 is kept. `____`

**W58. The sound review's fixes (4 min).** FUNC+HOME, NEW PROJECT, OK twice; A01 playing.
- The clap on 2 and 4 has a "smack" around 2 kHz with a quick flutter at its front, not a hiss.
  The bass and the chord are clearly in the mix, about as present as the clap; the hats sit
  behind them. `____`
- T6 (bass): OK for SOUNDS, ACID. Accent a few of its notes (ACC in the step editor, or the ARP
  page's push C): the accented notes are louder and brighter, with no tick at their start. `____`
- Still on T6, step through SOUNDS with the beat playing: no preset jumps out much louder or
  quieter than the one before (GROWL stays a little quiet). Same on T5 (PERC): CHIME and BELL no
  longer stand far above CLAVE and KNOCK. `____`
- T7: FUNC+EDIT, A to FM4, OK (it starts on EPIANO). KEYS, play a few notes hard and soft: a
  bright, slightly barking strike that mellows as it rings; soft notes are rounder. `____`

**W59. Chorus (3 min).** Beat playing, A01.
- MIXER, SELECT_LEFT six times: `CHO 5-8`. Push C: `T7 CHORUS 64`, the chord track's bar stands
  half up and the chords sound wider and gently moving. Push C again: OFF, back to the dry
  chords. Turn C up to 127 and down: the chorus follows smoothly, no click. `____`
- SELECT_RIGHT: `CHO`. Turn A (RAT) up: the sweeps on screen bunch up and the warble speeds up;
  B (DEP) to 0: the chorus goes still. D (C>R) up: the chorus reaches the reverb. The top line
  with three tracks sending reads `____ %`. `____`
- Save, power cycle, open: the sends and the CHO knobs are as left. `____`

**W60. Stereo width (4 min).** Beat playing, A01, headphones on.
- MIXER, SELECT_RIGHT six times: `WID 5-8`. Push C (track 7, the chords): `T7 WIDTH 48`. The
  chord's notes now come from the middle, the left and the right. Push C again: `T7 UNISON 96`,
  every note wide and thick, a slow beating between the sides. Push again: OFF, mono. `____`
- Turn C slowly from 0 to 127: the chord widens, then at 64 turns into unison; no click at the
  zone edge, and notes already playing keep their place until the next chord. `____`
- T7's sound: CUT about 50, RES high. Hold a chord (or let a long one ring) with WID at 0 and
  turn C up one click: the chord spreads with no click on either side. Back to 0 and up again:
  no click the second time either. `____`
- T7 wide, DUCK on T7 (kick ducking it). RESAMPLE from T7: the take plays back steady, not
  pumping, and pumps only once it is put back under the kick. `____`
- Push D (track 8, SAMPLE): `T8 WIDTH 48`; a mono track widens its highs since W88. `____`
- With T7 in unison, the top line reads `____ %`; MAX after a minute `____ %`. Save, power
  cycle, open: WID is kept. `____`

**W61. Starter content from the card builder (6 min).** A card built at strata.einblick.dev
with "Include starter and demo files" ticked, copied onto the card.
- PROJECT, SELECT_RIGHT four times: PROJECTS lists TECHNO, DEEP, DUB, DRIFT, ELECTRO, NIGHT,
  BREAKS, STEEL, SMASH and CHAOS. Open DEEP (OK twice): it opens on A01 at 122 BPM, PLAY plays
  it and the chain walks on through its patterns. Open CHAOS and DRIFT the same way: both
  play, no `X` or error toast. Top line on CHAOS `____ %`, MAX after a minute `____ %`. `____`
- Track 8 to SMP (FUNC+EDIT, A), OK: the browser opens in `/SAMPLES` with a `STRATA` folder.
  OK into it: DRUMS, PERC, BASS, LEADS, CHORDS. In BASS push A on `MONO_ACID_C2.WAV`: it plays.
  OK loads it; a step on C4 sounds a C2 acid note, at the same level as the other tracks give
  or take a few dB. `____`
- `STRATA-QUICKSTART.txt` at the card root opens on a PC and every gesture it names does what
  it says on the unit (sections 1-7). `____`

**W62. ENERGY (4 min).** Beat playing, A01.
- PERFORM (FUNC + MIXER). FUNC + turn VALUE down one click at a time: `ENERGY -2` .. `-64`. The hats
  thin first, then the percussion and snare, the bass, the pads; the kick holds until about -40
  and is gone at -64, where only the pads and textures remain. The live strip shows `EN-`, the
  status line `EN-..`. Does the order and the breakdown at the bottom sound right? `____`
- Turn back up: it stops on `ENERGY 0`, and the beat is exactly A01 again, no stumble. Each hit
  comes back where it was. GRID: no step changed, CLR's undo has nothing new. `____`
- FUNC + turn VALUE up to `+64`: ghost hits on the off-beats, hats busiest, the kick only now and
  then; a probability step plays every pass. Musical, or too busy for techno? `____`
- Still at `+64`, GRID: the trig glow follows only the programmed trigs, never an empty step a
  ghost plays on. ARP on the bass track (EDIT, ARP page, MOD UP): its own steps run the arp, its
  ghosts are single notes between them. `____`
- `ENERGY -30`, hold FUNC + MUTATE (a lock), turn it back to 0, tap FUNC + MUTATE: the
  breakdown is back; tap again: rest again. `____`
- MAX at `+64` against the default beat at 0: `________ %`

**W63. JAM REC, the whole jam to the card (6 min).** Beat playing, A01, a card with a few GB
free.
- FUNC+HOME, DOWN: `JAM REC` with `OFF`. OK: the menu closes, `JAM REC JAM n`, and a dot blinks
  in the top bar before the load. The top line reads `____ %` (compare with the beat alone,
  `____ %`). `____`
- Play for three minutes: change patterns, throw a scene, open a sample and audition it (push A
  in SAMPLES), switch CLICK on for a bar. FUNC+HOME, DOWN: the row counts, `3:0x`. No
  `JAM: CARD TOO SLOW` on the way. `____`
- OK: `JAM STOPPING`, then `SAVED JAM n` within a second. On the PC, `/RECORD/JAM_n.WAV` opens
  as 48 kHz 24-bit stereo of about 3 minutes, sounds as heard, and holds no click and no
  audition. `____`
- Start another, let it run 30 s with four streamed samples playing if you have them, then
  power off with it running. On the PC the second file has the next number and plays to the
  end. `____`
**W64. Track Launch (5 min).** Beat playing, A01. First put a part in A07: PROJECT, STEP 7, let
it switch, put a few trigs on track 3 that sound clearly different, then PROJECT, STEP 1 back.
- PROJECT twice quickly: `LAUNCH`, a row per track. Press pad 3 of the lower row: no sound, the
  row of track 3 is marked. STEP 7: `T3 < A07 AT END`, its cell blinks. At the end of A01 track 3
  plays A07's part, starting on the bar, in time; the other tracks carry on. `T3 A07`. `____`
- HOME: GRID shows A07's trigs on track 3, its number underlined, the info line ends `<A07`. Tap
  a STEP of track 3: `T3 A07 READ ONLY`, nothing changes. `____`
- PROJECT twice, push B: `T3 PINNED`. FUNC + STEP 2 for A02: at the boundary track 3 still plays
  A07, the others A02. Push B again, then FUNC + STEP 1: track 3 goes back to its own part. `____`
- Launch A07 on track 3 again, hold two pads (1 and 2) and press STEP 7: tracks 1 and 2 land
  together. Hold OK for half a second: `CAPTURED A0x` (the first empty slot), no gap in the
  sound, and GRID now edits track 3. `____`
- Launch something, save, power cycle, open: the launch is still playing. `____`

**W65. Usability quick wins: MIXER groups, the KEYS track menu, JAM REC on FUNC+REC (5 min).**
Beat playing, A01, a card with some space.
- MIXER, then DOWN: `DCK 1-4`; DOWN again `WID 1-4`, then `DLY`, `REV`, `CHO 1-4`, `IN`, `MST`
  and round to `TRK 1-4`. UP from `TRK 1-4` is `MST`. LEFT/RIGHT still go one page. `____`
- HOME twice for KEYS, hold OK half a second: the track menu (`TRACK T1`, `>GENERATE`). The pads
  still play notes; UP/DOWN move the menu's row, not the track; OK on GENERATE writes a part.
  CLR: `KEYS`, the keyboard back. `____`
- FUNC+REC: RESAMPLE, the last line reads `LEFT RIGHT: WHERE TO` and `JAM OFF`. FUNC+REC again:
  `JAM REC JAM n`, the REC key blinks a dim red with the top bar's dot, and the last line reads
  `FUNC+REC: STOP JAM` with the time counting. FUNC+REC again: `JAM STOPPING`, `SAVED JAM n`,
  REC dark. `____`

**W66. The slimmer FUNC menu and the track menu's new rows (4 min).** Beat playing, A01.
- FUNC+HOME: SAVE, then JAM REC, CLICK, COUNT-IN, REC MODE, QUANTIZE, AUTO-FILL, FX GLIDE,
  LOOP LEN, CHAIN, CHAIN END, PROG CHG OUT, then the file rows down to LOAD DEMO (UP once from SAVE). No
  TRACK SPEED, TRACK PLAY, FREEZE or RELOAD SAMPLE. CLR.
- GRID, lower pad 3, hold OK: the track menu on `T3`. UP from GENERATE: RELOAD SAMPLE, FREEZE,
  PLAY, SPEED. On SPEED, LEFT: `T3 LEN 16 X3/2`, the hats in triplets; RIGHT back to `X1`.
- Lower pad 8 (the SAMPLE loop) with the menu open, RELOAD SAMPLE, OK: `LOADING`, the loop keeps
  playing and comes back from the card. On lower pad 1 (the kick): `NO SAMPLE`.
- Lower pad 7, FREEZE, OK: `FREEZE ARMED`, the row walks `WAIT`, `REC`, `ON` without leaving the
  menu; OK again: `UNFROZEN`. EDIT on a frozen track says `FROZEN: TRACK MENU`. Easier to reach
  than before? `____`

**W67. Queue a pattern from any screen (3 min).** Beat playing, A01, something different in A05.
- GRID. Hold PROJECT: the screen stays on GRID and PROJECT lights green. Press STEP 5:
  `A05 QUEUED END`. Let both go: still GRID, no trig on step 5 changed, and A05 starts at the end
  of A01, on the bar. `____`
- PERFORM (FUNC + MIXER). Hold PROJECT, STEP 1: `A01 QUEUED END`, still PERFORM, A01 comes back
  at the end of the pattern. `____`
- Tap PROJECT: PROJECT opens as the key comes up, no slower than before to the hand. FUNC +
  PROJECT: SAMPLES at once. `____`
**W68. Your own sounds and copy / paste in SOUNDS (5 min).** Beat playing, A01, a card in.
- Track 1 (KCK), EDIT, turn TUN and DEC somewhere new, OK: SOUNDS. FUNC + DOWN: `SAVE SOUND`
  offering `KCK 1`. OK: `SAVED KCK 1`, and `+KCK 1     NOW` at the end of the list, under the
  cursor. The beat never stops or stutters. `____`
- Down to 909, OK: the factory kick. Back to `+KCK 1`, OK: your kick again, as you left it. `____`
- On the FX page turn PAN hard left, on the LFO page push RAT to `RETRIG` and give the LFO some
  depth, then FUNC + DOWN on `+KCK 1`, OK (REPLACE). Pan back to the middle and TRIG to `FREE`,
  OK on `+KCK 1`: the kick is hard left again and its LFO restarts on every hit. AS WAS: middle,
  FREE. `____`
- Push B on `+KCK 1`, UP once, OK: `+LCK 1`. Push C, OK, OK: `DELETED`, the row is gone. Push B
  on a factory sound: `YOUR OWN SOUNDS ONLY`. `____`
- Save one again, then switch the unit off and on: it is still in the list, in this project and
  after NEW. On the PC the card has `ENAGA/DATA/STRATA/SOUNDS/KCK.BIN`. `____`
- Track 6 (MNO), SOUNDS, FUNC + UP: `COPIED T6 MNO`. Screen key right to track 7 (PLY):
  `PASTE T6 MNO` under AS WAS, `SWITCHES MACHINE` under the bars. OK: track 7 plays track 6's
  bass sound on its own notes, with track 6's pan, sends, LFO and arp. AS WAS: PLY and its
  stab are back, with its own pan and sends. `____`

**W69. Line input as a mixer channel (6 min).** Beat playing, A01, a synth or phone on INPUT L
and R (line level), headphones on.
- MIXER, SELECT_LEFT four times: `IN`, the strip dim and `IN OFF`. The input is not heard. Push A:
  `IN ON`, the synth fades in through the headphones, centred, at about the level it has
  straight; the meter on the left moves with it. Push A again: `IN OFF`, it fades out, no click.
  `____`
- On: turn A (LVL) down and up, B (PAN) to the left, C (DLY) and D (REV) up: the synth goes into
  the delay and the reverb. Delay to 0 while it rings: the echoes ring out. `____`
- SELECT_RIGHT: `IN+`. B (DCK) to 100: the synth ducks under the kick. C (TON) down: darker; up
  past the middle: thinner. D (SRC) one click: `IN LINE L`, the synth from the left jack in both
  ears; back to `LINE`. Push D: `IN GAIN HIGH`, then `LOW` (the -20 dB pad: much quieter), then
  `NORM`. `____`
- How much later does the synth come out than it goes in? Play a short note on the synth with
  the strip on and off (the synth's own out in one ear if you can): `____` (expect a few ms). Hiss
  with the synth off, LVL 100, gain NORM: `____` (none / faint / audible). `____`
- With the input on, the DJ filter (FUNC + VALUE), the kill EQ's LOW and REPEAT take the synth
  too; JAM REC for a few bars: the file has the synth in it. `____`
- RESAMPLE (FUNC+REC), B to `MIC`: the input switches to the mic; leave RESAMPLE: back to LINE
  (the synth heard again). `____`
- The top line with the input on reads `____ %`, off `____ %`. Save, power cycle, open: the strip
  comes back on, as left. FUNC+HOME, NEW: the input is off. `____`


**W70. VariSpeed (3 min).** A01 playing at 130, internal clock, PERFORM (FUNC + MIXER).
- Hold FUNC, turn C up slowly: `VARISPEED +0.1 130.8` and on, the beat speeding up AND every
  track rising in pitch together, the kick, the sample loop and the chords alike, like a record
  sped up. No clicks or dropouts as it moves; held chords bend with it. The top bar shows the
  moved tempo, the live strip `VS+`. `____`
- Up to `VARISPEED +12.0 260.0`: an octave up, still in time, the delay echoes on the beat. MAX
  from SETUP there: `________ %`. Turn back down: it stops on `VARISPEED 0 130.0` and only goes
  below on the next click (`VS-`, slower and lower). `____`
- With it at -3.0 or so, FUNC + turn C back up: it stops on `VARISPEED 0 130.0`, the beat as
  programmed. GRID: VALUE alone still turns the tempo. Save with VariSpeed up, reload: the project
  opens at its own tempo. `____`
- SETUP, CLOCK SRC to MIDI with VariSpeed up: `VARISPEED 0 EXT CLOCK`; FUNC + turn C says
  `EXT CLOCK`. Back to INTERNAL: 130 again. `____`

**W71. Song sections on the chain (6 min).** Beat playing, A01; scene 3 captured with the
filters closed, scene 4 open and wet; something different in A02.
- PROJECT, the screen key to CHAIN, OK twice: two entries of A01. UP to entry 1, push A:
  `SECT 1/2`, the SECTION view with `PAT A01`, `REP X1`, `MUT --`, `SCN --`. Turn D to 3. The
  screen key: MOVE, turn A to `SNAP`, B to `0` then `-40`. CLR: the list shows `+` on entry 1 and
  `S3 SNAP E-40` under MUTES. `____`
- DOWN to entry 2, push A, D to 4, the screen key, A to `RIDE`, C: the tempo playing, then +6.
  Turn the entry's REP (B on SECT, or VALUE) to X4. `____`
- FUNC menu CHAIN ON. Entry 1 starts on the closed scene 3 at full morph, thinner (ENERGY -40);
  entry 2 starts at the new tempo and opens up from scene 3 to 4 over its four passes, smoothly,
  with no step at the pass lines. Turn VALUE in PERFORM halfway through: the ride stops where your
  hand is. The next round of entry 1 snaps back. `____`
- Entry 1, push A, C (MUT) all the way up to `CAP` with tracks 1 and 2 muted by hand: the eight
  boxes show them. Unmute by hand; at entry 1's next start they mute again. `____`
- With the beat on the breakdown you want, entry 2's view, hold OK half a second: `SECTION
  FILLED`; every field now reads what plays. `____`
- CLOCK SRC MIDI with a running outside clock: at the entry with a BPM, `EXT CLOCK: BPM SKIPPED`
  once, the outside tempo stays. Back to INTERNAL. `____`
- Save, power cycle, open: the sections are still there and play the same. Open a project saved
  by v0.5.0: its chain plays as it did, every field `--`. `____`

**W72. Tap tempo, the nudge, PROG CHG OUT and the song position (8 min).** Beat playing on
GRID, CLOCK SRC INTERNAL. For the last two, a computer or a second unit on MIDI.
- Tap VALUE four times at about 120: `TAP TEMPO`, then `TAP 120.x`, and the beat follows from the
  second tap. Taps at twice the pace start again rather than landing in between. In PERFORM a
  VALUE tap is still `MORPH 0`. `____`
- Hold FUNC, push VALUE and turn it one click right: `NUDGE FASTER`, the top line reads 4% more for a moment and
  comes back to the set tempo; a few clicks left pull the beat back. Easy to line up with a
  record playing beside it? `____`
- FUNC menu, PROG CHG OUT, OK: `PROG OUT CH n` (your MIDI CH). With a MIDI monitor on MIDI OUT,
  queue A05: one program change 4 on that channel as it lands; a chain moving on sends each
  entry's number. A second STRATA on the same channel follows the pattern changes. Off again:
  nothing is sent. `____`
- CLOCK SRC MIDI, a DAW sending clock with the chain on (three entries). Stop the DAW, move its
  playhead into the second entry's bars, play: STRATA comes in on that entry, on the beat. Back
  to bar 1 and play: entry 1. Chain off: the pattern's steps line up with the DAW's bars. `____`

**W73. WAVE scan modes: the SCAN page (4 min).** Beat playing, A01.
- Lower pad 6, FUNC+EDIT (MACHINE), DOWN three times: `WMN`. EDIT, then SELECT_LEFT from SRC:
  the SCAN tab, `MOD OFF`, `SCAN OFF: TURN MOD`. On a drum track SCAN never comes up. `____`
- OK (SOUNDS): WOBBLE (the growl opens and closes once a beat, on the beat), SCANLD (each note
  brightens over a beat). Back on SCAN: the picture shows the path between the dotted POS and END
  lines. Turn A through all ten modes: each sounds different, RAND jumps, DRFT glides. `____`
- B (SPD) below 64 runs free (28 is 1 Hz), from 64 it follows the tempo: change the tempo and
  WOBBLE stays on the beat. END on POS: `END = POS: NO TRAVEL`, the sound stops moving. `____`
- Track 7, MACHINE: `WPL`, OK: DRIFT and SWIRL, held chords: all notes move together, no clicks
  or zipper on the sweeps. 30 s with WOBBLE on track 6 and DRIFT on track 7: **MAX `____ %`**
  (against W23's). FUNC+HOME, RELOAD PROJECT puts the beat back.

**W74. ARR REC: a jam into the chain (6 min).** A project with a chain of its own, the beat
stopped on A01, scenes 3 and 4 as in W71.
- FUNC+HOME, DOWN, DOWN: `ARR REC OFF`. OK: the menu closes, `ARR: PRESS PLAY`, the strip reads
  `ARR`, the REC key blinks dim red. `____`
- PLAY. Two passes as it is; then mute track 1 in the middle of a pass; one pass later turn
  ENERGY down (FUNC + VALUE); then queue A02 (END) and play two passes of it with the
  morph pushed to B. The strip counts up (`ARR1` .. `ARR4`). `____`
- Mute a track just after a downbeat (a hair late): that pass is written with it muted. `____`
- STOP: `ARR 4 SECTIONS` (or as many as you made). PROJECT, CHAIN: one entry per change, X2 on
  the first, `C` marks (CAP) under each; push A on one: MUT CAP, SCN, MRP SNAP or SNAP A, NRG and
  BPM filled in. `____`
- CHAIN END SONG, CHAIN ON, PLAY from stop: the jam plays back as played, mute and breakdown at
  the pass lines, the morph on B in A02, and the song stops at the end. `____`
- FUNC menu ARR UNDO: `ARR UNDONE`, the chain you had before. OK again: `ARR REDONE`. `____`
- ARR REC on and straight off again: `ARR NOTHING KEPT`, the chain unchanged; ARR UNDO says
  `NO ARR TO UNDO`. `____`
- One pattern left playing for 17 passes: X16 and then X1 of the same. `____`
- CLOCK SRC MIDI with a running outside clock: record two sections; their BPM reads `--`. Back to
  INTERNAL. With JAM REC also running, both blink and both keep recording. `____`
- Save, power cycle, open: the recorded chain is there. `____`
**W75. TRANSPOSE (4 min).** Beat playing, A01.
- FUNC + SEL> three times: `TRANSPOSE +1 IN KEY`, `+2`, `+3`; the bass, chords and leads walk up
  the scale together and stay in the key, while the kick, hats, snare and a sliced loop do not
  move. The live strip shows `TR+3`, PERFORM's status line `TR+3`. Musical? `____`
- FUNC+HOME, DOWN to TRANSPOSE (under FX GLIDE), RIGHT: `SEMI`, `TRANSPOSE SEMITONES`; the parts
  jump to +3 semitones, a new key. FUNC + SEL<: `TRANSPOSE +2 ..` with the key named in sharps.
  Back to `SCALE`. `____`
- FUNC held down, SEL< then SEL> while SEL< is still down: `TRANSPOSE 0`, A01 exactly as
  programmed. From +2, both screen keys pressed together: straight to 0, no step down heard
  first. Hold FUNC alone for a second: the help comes up, and LEFT/RIGHT (not the screen
  keys) turn its pages. `____`
- KEYS on the bass track: hold a pad, FUNC + SEL> twice while it sounds, let go of the pad: the
  note ends cleanly, nothing hangs. The next pad sounds two scale steps up. With REC on, a note
  played at +2 plays back moved with the rest; at 0 it is the pad you pressed. `____`
- ARP on the chord track (EDIT, ARP page, MOD UP): FUNC + SEL< while it runs: the run follows at
  its next note. `____`
- `TRANSPOSE +5`, hold FUNC + MUTATE (a lock), go back to 0, tap FUNC + MUTATE: +5 again; tap
  again: 0. `____`
**W76. ARR REC keeps Track Launch (4 min).** The factory beat stopped on A01, bank A with free
slots, no chain.
- PROJECT twice (LAUNCH), track 3, STEP 7: `T3 < A07 AT END`. FUNC+HOME, DOWN, DOWN, OK:
  `ARR: PRESS PLAY`. PLAY: track 3 plays A07's part from the start. `____`
- At the end of the first pass: `LAUNCH IN A..` (the first free slot); the pattern shown is still
  A01 and track 3 still borrows. Two more passes: no second toast. `____`
- On LAUNCH, CLR on track 3 (`T3 < OWN`), one pass; then STEP 7 again, one pass: the
  second launched section takes another slot (`LAUNCH IN A..`). STOP: `ARR 3 SECTIONS`. `____`
- PROJECT, CHAIN: the captured slot X3, A01 X1, the second slot X1. CHAIN END SONG, CHAIN ON, PLAY
  from stop: it sounds as played, track 3's part on the captured slots, with no lane borrowed. `____`
- Save, power cycle, open: the captured slots are still there and the chain still plays them. `____`
- Fill every empty slot of bank A, then the same take: `LAUNCH NOT KEPT`, once, and the chain
  entry is A01. FUNC+HOME, RELOAD PROJECT. `____`

**W77. PERFORM's FUNC layer, Track Launch polish and the confirmations (6 min).** A01 playing.
- PERFORM, hold FUNC: the gauges read `REL LEN NRG RND` with `0 100 0 OFF` and the hint line is
  gone. Still holding, turn A, C and D: each gauge moves and lights, the value under it follows.
  Let go: the macros are back. Readable at a glance on the OLED? `____`
- Still in PERFORM, FUNC + turn D one click from OFF: `LIVE RND1 7 TRK`, the kick holds. FUNC +
  lower pad 2: `T2 RND OUT 6 TRK`, no mute. FUNC + turn D back to OFF. `____`
- FUNC + push D on PERFORM, then on GRID and EDIT: `KILL ALL`, the beat goes thin to nothing;
  again: `ALL BANDS BACK`. With only LOW killed (FUNC + push A) it takes the other two out. `____`
- Hold FUNC alone for a second in PERFORM: the help's second page (LEFT/RIGHT) is PERFORM LIVE;
  page 1's last line ends `< LAST`. `____`
- PROJECT twice (LAUNCH), press a lower pad: `PADS PICK LANES`, no sound; a second pad says
  nothing. STEP 7 launches A07 on the lane, CLR sends it home (`T1 < OWN`), CLR again:
  `T1 PLAYS ITS OWN`, and LAUNCH stays. STEP 7 again, then HOME (GRID): tap a step on that
  track: `T1 A07 READ ONLY`, then `HOLD OK: CAPTURE`, taking turns for 3 s. `____`
- Hold OK (track menu), UP once: `CAPTURE  TO A`. OK: `CAPTURED A0n` over the menu, and the
  lane edits again. `____`
- FUNC+HOME, RELOAD PROJECT, OK: `OK AGAIN: RELOAD`; wait 3 s. PROJECT, SLOT, FUNC + LEFT:
  `LEFT AGAIN: CLEAR`; wait. Every confirmation on the unit reads `<KEY> AGAIN: <WHAT>`. `____`

**W78. LOCK keeps launched tracks apart (4 min).** A01 playing, its track 3 with a few steps of
its own; A07's track 3 a different part.
- PROJECT twice (LAUNCH), track 3, STEP 7, wait for `T3 A07`. Hold FUNC + MUTATE: `LOCK A01
  STORED`. CLR on track 3 (`T3 < OWN`): A01's own track 3 plays, the top line shows `L+`. `____`
- Tap FUNC + MUTATE: `BACK TO LOCK A01`, track 3 plays A07's part again and LAUNCH shows A07 on
  it. Tap again: `SWAPPED BACK A01`, track 3 plays A01's own part, unchanged. `____`
- STEP 7 on track 3 again, tap FUNC + MUTATE twice, then CLR on track 3: A01's own track 3 is
  still its own part, not A07's. Save, RELOAD PROJECT: the same. `____`

**W79. A knob keeps its layer through FUNC (2 min).** A01 playing, PERFORM.
- Hold FUNC, turn C down steadily and let go of FUNC while still turning, for about half a
  second more: VariSpeed goes on going down (`VARISPEED -3.0 ...`), and after letting go macro C's
  gauge has not moved. Turn C back up with FUNC to `VARISPEED 0 130.0`. `____`
- Rest the knob a moment, then turn C without FUNC: `MACRO C` and a number, macro C moves at once. Turn it
  and press FUNC mid-turn: macro C goes on; rest, then turn: VariSpeed. The same with A (REL ALL) and
  D (LIVE RND), and with VALUE (ENERGY with FUNC, the morph without). `____`

**W80. Tempo: sections, ARR REC, tap tempo and VariSpeed (5 min).** The factory beat stopped on
A01 at 130.0, no chain.
- On GRID, tap VALUE twice about a second apart: `TAP TEMPO` both times and the tempo stays
  130.0. Two more taps at the same pace: `TAP 60.0` or near. Turn VALUE back to 130.0. `____`
- Turn VALUE fast, several clicks in one flick, while the beat plays: the tempo moves by every
  click and the beat never stumbles back to the old tempo. `____`
- ARR REC (FUNC+HOME, DOWN, DOWN, OK), PLAY, two passes; turn VALUE to 140.0, two passes; STOP.
  PROJECT, CHAIN, push A on entry 1: MOVE page BPM 130; entry 2: BPM 140. `____`
- CHAIN END SONG, CHAIN ON, PLAY from stop: entry 2 plays at 140, the loop back to entry 1 at 130.
  STOP, save, power cycle, open: the project opens at the tempo it was saved with, not at the last
  section's. `____`
- Record a take at one tempo only: no entry has a BPM, and VALUE during playback holds for the
  whole song. `____`
- Push VALUE and flick it fast for swing, then FUNC + push VALUE + flick for the nudge: every
  detent counts (swing moves by each click, `NUDGE FASTER` every time). `____`
- PERFORM, FUNC + turn C to +5.0 at 130. Give a chain entry BPM 280: as it plays, `VARISPEED HELD`
  and a smaller amount; at the next entry with a slower BPM, `VARISPEED +5.0 ...` again.
  FUNC + turn C back to 0. `____`

**W81. A project opens at rest; ENERGY ghosts skip conditional trigs (3 min).** A01 playing.
- PERFORM: FUNC + turn VALUE to `ENERGY -64`, FUNC + turn D to `LIVE RND4`, FUNC + turn A a few
  clicks, FUNC + SEL> three times (`TR+3`), FUNC + turn C to `VARISPEED +12.0`. FUNC+HOME,
  LOAD DEMO, OK, OK: the demo plays at its own tempo and pitch, the full beat, and the live strip
  shows no `EN`, `RN`, `RL`, `TR` or `VS`. Holding FUNC in PERFORM reads `0 100 0 OFF`. `____`
- FUNC + turn VALUE one click: `ENERGY +2`, not -62. Back to 0. `____`
- NEW PROJECT, PLAY. GRID, select the SNARE track and clear its trigs, then hold FILL and tap
  STEP 13: its only trig is a FILL trig. FUNC + turn VALUE to `ENERGY +64`: the snare stays
  silent (before, its ghosts played the FILL hit every bar); hold FILL and step 13 plays. `____`

**W82. Everything up at once, and the review's fixes (8 min).** A project filled the way
`scenario_stack` does: GEN (DENSITY 100, RANGE 3 OCT, LEAP 100) on all eight tracks, PLAY.
- The line input on (MIXER IN, push A), PERFORM, FUNC + turn A, B and VALUE to the top (`REL ALL +64`,
  `LEN ALL 400%`, `ENERGY +64`), FUNC + turn C to `VARISPEED +12.0`, FUNC + SEL> three times,
  then FUNC+HOME, DOWN, OK (JAM REC). Let it run a minute. Top-line load: `____`, MAX from SETUP:
  `____`, GUARD shown? `____`. No clicks or dropouts? Every knob click landing? `____`
- Stop JAM REC, everything back to rest. CHAIN, an entry, push A, MOVE page: D reads `TRN --`;
  turn it to `-2`, CHAIN ON, PLAY: the entry plays two steps down, the next (TRN `--`) stays
  there. `____`
- ARR REC a take with FUNC + SEL> moved in the middle: the chain gets a new entry with `T+1` on
  the list, and it replays the key change. `____`
- LAUNCH a lane from A07, ARR REC two passes (`LAUNCH IN A..`), STOP; queue an empty slot and ARR
  REC another launched pass: the queued slot stays empty. FUNC menu ARR UNDO: `ARR UNDONE`, the
  captured slots are empty again; ARR UNDO once more: `NO ARR TO UNDO`. `____`
- A launched lane on GRID: FUNC + UP (copy) says `COPIED`, not `READ ONLY`; paste on another
  track: that track plays the borrowed part. `____`

**W83. WAVE keeps the tables it played last (2 min).** Beat playing, A01.
- Lower pad 6, FUNC+EDIT, DOWN three times: `WMN`. EDIT, SRC: turn A slowly through all 16
  tables, a few notes on each, then back two tables. The table played a moment ago sounds on
  its first note, not sub only for a moment while it is built again. `____`

**W84. The techno sounds, PNCH and RDK (8 min).** Beat playing, A01.
- Track 1, SOUNDS: TECHNO, WHOUSE, HEAVY, MINIM, FAT. Each knocks harder than 909 (a thud with a
  punch at its front, audible on small speakers too) and sits within a couple of dB of 909's
  level. `____`
- Track 1, SOUNDS TECHNO, EDIT to `TAIL`: CHK 90, HLD 41. Each kick is full for a moment and
  gone before the next, no low ring stacking up under the beat; CHK to `OFF` and DEC back to 95:
  a faint boom hangs between the hits. `____`
- Track 5, FUNC+EDIT to KCK, SOUNDS RUMBLE, duck it from track 1 (MIXER DCK): a low growl under
  the kick that breathes with it, no click of its own. `____`
- Track 2, SOUNDS: TCLAP, CLAP4, DARK: the smack is in the middle (1-2 kHz), not a boxy 200 Hz
  thud under a hiss. CLHAT and OPHAT on tracks 3 and 4 (FUNC+EDIT to SNR first): bright, full
  hats, fuller than HAT's CLOSED and OPEN. `____`
- Track 7, SOUNDS TSTAB: a bright stab with no boom under it; STAB beside it is muddier. `____`
- Track 6, SOUNDS ACID, transpose the bass up an octave (or play KEYS around C3): it squelches
  in the mids rather than booming. `____`
- Track 1 back to 909, EDIT, RIGHT to the seventh page: it reads `PNCH`, KNK KND TCK DRP at 0
  and the kick sounds exactly as before. KNK up: a harder knock at the front. TCK up: a click
  on top. DRP up with DEC long: the boom falls lower as it fades. No clicks or crackle. `____`
- MIXER ROUTE, D (RDK) to 100; the kick's SNB up to about 40; REV: HPF low, DMP high, DEC long.
  The reverb tail drops away under each kick and swells back between them; RDK 0: a steady
  wash. MAX stays where it was (within a point). `____`
- Track 1, SOUNDS HEAVY (fader down a little: it is loud): a big, held kick that stops dead at
  the next one, with a low rumble swelling between the hits. EDIT, the eighth page reads `TAIL`;
  CHK to `OFF`: the tails stack into a boom; RMB to 0: the rumble goes; HLD to `OFF`: the
  body thins out after the hit. `____`
- MIXER EQ, D (PSH) from `+0DB` to `+4DB` with the beat playing: louder and denser, the peaks
  held at the ceiling, no crackle; at `+12DB` it squashes but never clips harshly. Back at
  `+0DB` it is as before. `____`

**W85. The techno shaping: CLIP and RUMBLE (6 min).** Beat playing, A01.
- Since W95 the factory project opens with CLP, MNO and PSH up: turn CLP and MNO to `OFF` and
  PSH to `+0DB` first, then walk this as written. `____`
- MIXER, LEFT four times: the page reads `CLIP`, A `CLP OFF`, B `MNO OFF`. CLP to `+6DB`: the
  kick's front softens a little and nothing else changes in level; PSH (EQ, D) to `+4DB` on top:
  louder and denser than PSH alone, no fizz or crackle. CLP back to `OFF`: as before. `____`
- MNO to `120HZ`, headphones on: the chord's low notes sit in the middle, its top stays wide. No
  change in the kick's level. `____`
- LEFT once more: `RUMBLE`, A `RDR OFF`, B `RLP OFF`. Track 1's SNB (EDIT, FX) to about 60, REV's
  DEC long. RDR to `+12DB`, RLP to about `100HZ`: a low, gritty growl rolls under the kick in
  place of the reverb wash; ROUTE's RDK up: it breathes with the kick. Both back to `OFF`: the
  plain reverb again. MAX stays within 2 points of where it was. `____`

**W86. The drum bus (5 min).** Beat playing, A01.
- Since W95 the factory project opens with DRV, GLU and OTT up: turn all four to 0 first, then
  walk this as written. `____`
- MIXER, LEFT three times from TRK 1-4 (past EQ and MST): the page reads `DRUMS`, A DRV, B BOM, C GLU
  at 0. GLU to about 80: the hats and the clap sit back a little under each kick and the beat
  sounds tighter, not quieter. `____`
- DRV to about 60: kick and clap denser and a little louder, with grit on the clap, no crackle.
  BOM to about 60: a low boom on every drum hit, at the kick's pitch; change the kick's TUN and
  the boom follows. `____`
- All three back to 0: the beat exactly as before. MAX stays within 2 points with all three
  up. `____`

**W87. The drum bus's OTT and KICK's TAPS (5 min).** Beat playing, A01, track 1 SOUNDS FAT.
- MIXER, LEFT three times: DRUMS, D reads `OTT` at 0. OTT to about 90: the kick's low tail
  between the hits comes up, fuller and longer, while the hits themselves get no louder. `____`
- Stop the beat: no hum or noise comes up in the silence. OTT back to 0: as before. `____`
- Track 1, EDIT, RIGHT to the ninth page: `TAPS`, TAP `OFF`, TDV `1/16`. TAP to about 70%: after
  each kick a roll of quieter ghost hits at its pitch, on the 16ths, dying away before the next
  kick; DRV up on FLTR: the roll growls. TDV to `1/8T`: the roll swings. TAP `OFF`: as before. `____`

**W88. WID on a mono track (4 min).** Beat playing, A01, headphones on.
- Since W95 the hats open at WID 40 and the rim at 32 (push C still steps the hats to
  48). `____`
- MIXER, RIGHT five times: `WID 1-4`, every strip a number now (no `---`). Push C (track 3, the
  closed hat): `T3 WIDTH 48`, the hat spreads out of the middle into a wide shimmer; push again
  for 96: wider. `____`
- Push A (the kick) to 96: the click and top of the kick widen, its low end stays dead centre.
  Press the master MONO switch if your headphones amp has one, or listen on the unit's speaker:
  the kick and hat sound exactly as with WID off (no hollow or thin sound). `____`
- Push A and C back to OFF: as before. MAX stays within a point of where it was with WID on
  all four drum strips. `____`
**W89. SLAP, a track's own echo (5 min).** Beat playing, A01.
- Lower pad 3 (track 3, the closed hat) to select it. MIXER, RIGHT seven times: `SLAP`, the footer
  reads `TRACK 3`. Push A: `T3 SLAP 48`, the hat gets a ticking 1/16 echo. Turn B to `1/8D`: the
  echo moves to a dotted eighth, gliding there without a click. `____`
- C (FBK) to about 100: a long train of echoes; D (TON) down to about `400`: each echo darker and
  thinner than the last. Stop the beat: the echoes ring out and fade, they are not cut. `____`
- Lower pad 1 (track 1), push A: the kick gets its own 1/16 echo while the hat keeps its 1/8D.
  Both off (push A on each): as before. MAX stays within 2 points with both on. `____`

**W90. SNARE's CLAP and HAT's CYM (6 min).** Beat playing, A01.
- Lower pad 2 (track 2, SNR), SOUNDS: load TCLAP. EDIT, RIGHT to the seventh page: `CLAP`, A
  `BRS CLP`, B `HUM 0%`, C `VBR 0%`. BRS up to 5: a longer flutter at the front of every clap. HUM
  to about 60%: the flutter loosens, each clap a little different. All three back to 0: the clap
  as before. `____`
- VBR to about 80%, then play the clap on lower pad 2 softly and hard: soft hits darker, hard hits
  crack. `____`
- Lower pad 3 (track 3, closed hat), EDIT's seventh page: `CYM`, A `TLV OFF`. TLV to about 60,
  TDC to about 3 s, DEC (AMP) short: every hat now carries a long, high shimmer under it, a ride.
  Track 4's open hat still chokes and cuts the tail too. TLV back to 0: the hat as before. MAX
  stays within a point. `____`

**W91. LFO SLOW (3 min).** Beat playing, A01.
- Track 6 (the bass), EDIT, the LFO page: WAV SIN, RAT to `8B`, DEP 80, DST CUT. Push A: `LFO SLOW
  X4`, RAT now reads `32B`; push again: `X16`, `128B`. The cutoff now moves so slowly you only
  notice it over minutes. Push A again: `X1`, the 8-bar sweep back. `____`
- RAT down to `0.06` with SLOW X4: RAT reads `64S`. Save, power cycle, open: SLOW is kept. `____`

**W92. Re-voiced synth presets (5 min).** Beat playing, A01, track 6 (the bass) selected.
- SOUNDS on track 6, turn to `FAT`, then `REESE`, then `RUBBER`: each plays the line with a
  clear top and its low end under the kick, not booming over it; flipping between them and
  `ROLL` does not jump in level by more than a couple of dB. `____`
- Track 7 (the chord), SOUNDS `BRASS` then `PLUCK`: both brighter than before, neither louder
  than STAB. MACHINE on track 7 to FM4, SOUNDS `DUBSTB`: a struck stab, not a dull sine thud. `____`
- MAX on the CPU page stays where it was with these presets loaded (within 1 point). `____`

**W93. Re-voiced hat, snare and perc presets (5 min).** Beat playing, A01, track 3 (the closed
hat) selected.
- SOUNDS on track 3: `TIGHT`, `TICK`, `SHAKE`: each a full, noisy hat rather than a thin whistle,
  none jumping out in level against `CLOSED`. `RIDE`, `SIZZLE`, `SHIMMR`: a ring that carries on
  in a high, airy tail; SHIMMR fades in about a second, not four. `____`
- Track 2 (the clap), SOUNDS `TCLAP`: four quick claps, not quite evenly spaced; EDIT's CLAP
  page shows `BRS` and `HUM` up. `DARK`: no boom under it. Track 5, SOUNDS `TOM` then `COWBEL`. `____`
- MAX stays within 2 points with SHIMMR on track 3. `____`

**W94. A01's re-voiced sounds (5 min).** Load the demo (FUNC menu, LOAD DEMO), A01 playing.
- The bass sits under the kick without booming over it and has a clear top; the chord is
  brighter, with no low mud; the kick has more knock; the clap is a tighter, airier clap; the
  hats are fuller. No part jumps out in level against the others. `____`
- MAX on the CPU page within 1 point of what A01 read before (the emulator: +0.5). `____`
- A saved project made before this build still sounds as it did. `____`

**W95. The demo projects reworked (10 min).** Load the demo (FUNC menu, LOAD DEMO), A01 playing.
- A01 is louder and denser than before (about 2 dB), the kick's front rounded rather than
  spiking, the hats spread a little wider than the kick and bass; nothing crackles, even on A04
  PEAK. MIXER CLIP reads CLP about `+2DB` and MNO about `85HZ`, DRUMS DRV/GLU/OTT up, WID 1-4 shows
  40 on tracks 3 and 4. `____`
- NEW (FUNC menu): the empty project has the same master and widths. `____`
- MAX on the CPU page within 2 points of what A01 read before (emulator: see docs/BUDGET.md,
  "The demo projects reworked"). `____`
- Card from the card builder with the starter projects: open TECHNO, DEEP, DUB, BREAKS and DRIFT
  and play each a minute. Each sounds like itself, a little louder and wider than before; the
  hats no longer louder than the snare or clap; no crackle. MAX under 60% on DEEP and DRIFT
  (their A05). `____`

**W96. Both hats on one track, and the acid line (5 min).** Load the demo (FUNC menu, LOAD
DEMO), A01 playing.
- Track 3 plays the closed and the open hats; each offbeat open hat is cut by the closed hat
  after it, as crisply as tracks 3 and 4 did (no tail ringing under the next 16th). Mute state 4
  (no hats) silences both. `____`
- Track 4 is the rim, track 5 a quiet, dark acid murmur under the groove. Turn macro B in
  PERFORM: the bass and the murmur both open. `____`
- A04 PEAK: the acid line on track 5 over an offbeat bass on track 6, neither burying the other;
  the acid not louder than the bass was on its own. `____`
- MAX on A04 within 3 points of what A04 read before (one more VA MONO voice). `____`
- A project saved before this build (two hat tracks) still sounds as it did, the closed hat
  still cutting the open one on track 4. `____`

**W97. ENERGY on FUNC + VALUE everywhere, VariSpeed on PERFORM's C (3 min).** A01 playing.
- GRID: hold FUNC, turn VALUE down: `ENERGY -2` and on, the hats thinning first; the tempo in
  the top bar does not move. The same on EDIT, MIXER and KEYS. `____`
- Let go of FUNC while VALUE is still turning: the last clicks still say `ENERGY`, the tempo
  stays. Rest the knob a moment, then turn VALUE alone: the tempo again. `____`
- Push VALUE + STEP 4 (ECHO RISER): VALUE alone is its amount; FUNC + VALUE is still ENERGY.
  Push VALUE + STEP 4 again to let it go. `____`
- FUNC + tap VALUE: straight back to `ENERGY 0`, the beat as programmed. `____`
- PERFORM, hold FUNC: the gauges read `REL LEN VS RND`. FUNC + turn C: `VARISPEED +0.1 ...`,
  the beat faster and higher; back down it stops on `VARISPEED 0 130.0`. Is ENERGY easier to
  reach mid-set this way, and does VariSpeed on C feel right? `____`
**W98. GEN ALL (4 min).** NEW PROJECT (FUNC menu), PLAY: nothing sounds.
- FUNC+HOME, UP: `GEN ALL`, the last row. OK: `GEN ALL 8 TRACKS`, and within the bar every track
  plays a part of its own kind: a kick on the floor, a clap on two and four, off-beat hats, perc
  around them, a bass line and chord stabs in the key. The menu stays open. Sounds like a start
  of a track rather than noise? `____`
- OK again: a different idea on every track. Twice more. FUNC+CLR: the one before, every track at
  once; FUNC+CLR until GRID is empty again. `____`
- CLR, FUNC + lower pad 1 (the kick muted). FUNC+HOME, UP, OK: `GEN ALL 7 TRACKS`, and GRID's
  track 1 keeps what it had. MAX on the CPU page right after each press: `________ %` `____`

**W99. TEMPO GUARD (3 min).** Beat playing, A01, on GRID.
- FUNC menu, DOWN to TEMPO GUARD (under PROG CHG OUT), RIGHT: `TEMPO GUARD ON`, the row reads `ON`.
  CLR. `____`
- Turn VALUE up a few clicks: `ENERGY +6` or so, the part fills, the tempo unchanged; back down
  to `ENERGY 0` (review 2026-11-30, proposal 10). Tap it four times in time: `TEMPO GUARD 130.0`
  (the project's tempo) each time, the top bar's tempo and the beat unchanged. `____`
- Push + turn VALUE still moves the swing; FUNC + push + turn still nudges (`NUDGE FASTER`);
  push VALUE + STEP 4 then a turn still moves that effect. `____`
- SAVE, turn the unit off and on, open the project: the row reads `ON`. Turn it off (OK on the
  row, `TEMPO GUARD OFF`); VALUE turns the tempo again. `____`

**W100. The review's fixes: STOP, RDK at rest, TAPS at a new tempo, a 0.6.0 kit (6 min).** Beat
playing, A01, track 1 SOUNDS FAT.
- Track 1, EDIT `TAIL`: RMB about 90, HLD about 60; `TAPS`: TAP about 70. STOP twice while the
  rumble and taps ring: silence at once. PLAY: the first kick is the plain hit, with no old
  rumble or taps under it. `____`
- With TAP up, turn the tempo from 120 to 90 without touching a knob: the taps slow with it. `____`
- MIXER ROUTE, D (RDK) to 100, every SNB at 0, the reverb silent for a few seconds: the kick's duck
  adds nothing, no buzz under the kicks. `____`
- A project saved by 0.6.0 with a track switched from a synth to KICK, SNARE or HAT: it opens
  and plays as it did in 0.6.0, the drum's PNCH, TAIL, TAPS, CLAP or CYM page at 0, and a WID
  left on a mono track at OFF. `____`

**W101. Zones load and play (5 min).** On the PC, after `tests/scenario_zones.sh` has run once:
copy `tests/scenario_zones_kit.bin` to the card as `/ENAGA/DATA/STRATA/KITS/KIT_16.BIN`, and the
three WAVs in `$ENAGA_BUILD/scenario_zones/` to `/SAMPLES/ZONES/` (ZK1, ZK2, ZK3). Open A01.
- PLAY. FUNC+EDIT twice, RIGHT to slot 16, OK twice: `kit loaded`, the beat goes on, and track 8
  loads in a second or two (a low hit, a stereo blip, a long tone). MAX on the CPU page during the
  load: `________ %` `____`
- KEYS on track 8, play up from C4: C4 the low hit, C#4 the blip (a little quieter), D4 the
  tone, which holds while the pad is held and stops on release. D#4 is the low hit again, B3 the
  tone. Hit and tone played together both sound. `____`
- EDIT SRC on track 8: SLC reads `ZON`, and turning it changes nothing heard. STA and LEN shorten
  each zone's hit, not the whole buffer. `____`
- Recall your own kit again: track 8 back to its own file, no leftover zones. `____`
**W102. Collect: SAVE AS copies the samples into the project (6 min).** Open a project of your
own that plays two or more files, one of them a RESAMPLE take from `/RECORD`. Beat playing.
- PROJECTS (PROJECT, screen key to the fifth page), FUNC+DOWN, a new name, OK: `COLLECT 1/3` and
  on while it copies, the beat never stutters, then `SAVED 3 SAMPLES` (your count). `____`
- On a PC: `/ENAGA/DATA/STRATA/PROJECTS/<name>/SAMPLES/` holds a copy of each file; the originals
  are still in `/SAMPLES` and `/RECORD`. Two different files with one name arrive as `KICK.WAV`
  and `KICK-2.WAV`. `____`
- Put a new file on a track (SAMPLES, OK), SAVE: `SAVED 1 SAMPLE`; SAVE again: no sample
  message. `____`
- On PROJECTS, rename the project (push B), open it again (OK twice): every track plays. Rename
  the original file in `/SAMPLES` on a PC first if you want proof it plays the copy. `____`
- SAVE AS once more, then delete the first name (push C, OK twice): its folder is gone on the
  PC, SAMPLES and all; the new one still plays. `____`
- Time for the first SAVE AS of a project with about 30 MB of loops: `____ s`

**W103. Zones built on the unit, BAR on the bar line (6 min).** Two or three WAVs in a folder
under `/SAMPLES` (the W101 ones in `/SAMPLES/ZONES/` do). Open A01, PLAY.
- GRID, track 8, hold OK: the track menu. UP to ZONES: its value reads `0`. OK: `ZONES T8`, no
  rows, and `NO ZONES. IN SAMPLES FUNC+OK ADDS A FILE` under it. `____`
- Push D: SAMPLES. Into the folder, FUNC+OK on ZK3 (the long tone): `ZONE 1/16 ADDED`; FUNC+OK
  on ZK1: `ZONE 2/16 ADDED`. The beat goes on while track 8 loads. MAX on the CPU page: `________ %` `____`
- CLR until ZONES is back: two rows, `ONE` each. DOWN and UP select and play each zone once.
  A and B move START and END (the hit shortens), C LVL, D TUN, FUNC+C GAIN: each heard on the
  next preview. Push B steps CHK OFF 1 2 3 4. `____`
- Zone 1 (ZK3, or any loop of a bar or more): RIGHT twice to `BAR1`. In KEYS hold its note across
  a bar line, and in GRID put it on a trig every 2 bars: the loop starts where the bar is and
  stays on the beat; it does not drift against the kick over 16 bars. `____`
- FUNC+UP/DOWN moves a zone (`MOVED TO 2 ...`); CLR, CLR on zone 2: `CLR AGAIN: REMOVE 2`,
  then it is gone and the track reloads. OK: back to the track menu. `____`
- EDIT SRC on track 8: the file line reads `Z1/N NAME`. PROJECT's SMP line shows the Z mark.
  SAVE, reload the project: the zones, their modes and their edits come back. `____`
**W104. Collect without a new name, and PROJECT in the browser (3 min).** A project of your own
saved before W102, that plays at least one file.
- PROJECTS, push D: `COLLECTING`, then `SAVED 1 SAMPLE` (your count); the name stays. Push D
  again: `NOTHING TO COLLECT`. `____`
- EDIT on a track playing one of those files, OK: the browser opens in the project's folder.
  CLR: the top level, `PROJECT/` first under the cursor. OK on a file there loads it. `____`

**W105. A kit per song section (6 min).** A saved project with a chain of at least two entries
(the factory project's, saved under a name of your own).
- FUNC+EDIT twice, RIGHT twice: `SONG KITS K1-K8`. Change track 1's machine and a fader, STEP 2,
  FUNC+DOWN: K2 holds that kit. Put the kit back as it was. `____`
- PROJECT, CHAIN, push A on entry 2, SELECT_RIGHT twice: `KIT`, turn A to K2. The machines of K2
  are listed under it. `____`
- Start the chain with the beat playing: entry 2 starts with K2 on its first step (track 1's
  machine changes on the bar, no `KIT LATE`), entry 1 keeps it when it comes round (`--`). `____`
- A one-bar entry before the K2 entry, at 150 BPM: still no `KIT LATE`. MAX on the CPU page at
  the boundary: `________ %` `____`
- A K2 whose SAMPLE track names another file: that track is silent until the file is in (the
  SMP line shows it), everything else plays on. `____`
- SAVE AS a new name, open it: K2 is still there (KIT page lists it). `____`

**W106. Next song (5 min).** Two saved projects with samples, the second with a SONG chain.
- Playing the first: PROJECTS, push A on the second. `NEXT <NAME>` under the progress line on
  every screen, `NEXT` on its row. `____`
- STOP: the reverb and delay ring out while it loads, then it starts from the top by itself
  (`NEXT PLAYS`). Seconds from STOP to the first beat: `____ s` `____`
- Queue the first again and let the second's SONG chain end: the first opens and plays. `____`
- Push A on the queued one: `NEXT OFF`, and STOP opens nothing. `____`
- MIDI clock from outside: queue one (`NEXT WAITS FOR STOP`); the outside STOP opens it, the
  outside START plays it. `____`

**W107. PREP: trim and NORM a take (5 min).** A take with a little silence before it, or any hit
from `/SAMPLES`, on track 8 (SAMPLES, OK). PLAY with a trig on track 8.
- Hold OK, DOWN to PREP: `-` on a non-SAMPLE track, empty here. OK: `PREP T8 Z1`, the waveform,
  `STA 0.000 END` the file's length. FUNC held: PREP's own help page. `____`
- Push A: `TRIMMED TO ...`, the bright part starts at the sound, and the hit comes in on the beat
  with no gap. Push B: `END AT ...`. The beat never stops while the track reloads once. `____`
- Turn A and B slowly at ZOOM X1, then C to `ZOOM X64` and again: the markers move a column a
  click; no click at the cut on the loudest hit. FUNC + A moves without snapping. `____`
- Push D: `NORM +n.nDB` (n for a quiet take, `0` for a loud one); the hit is louder and does not
  clip. Push D again: `GAIN 0DB`. D turns GAIN by hand. Push C: `HEARING`; again `HEAR OFF`. `____`
- OK: `TRACK MENU`. ZONES on a track with zones, push C on zone 2: `PREP T8 Z2`; UP/DOWN walk
  the zones; CLR comes back to ZONES on that zone. SAVE, reload: the trims and GAIN are kept. `____`

**W108. PREP SLICE: slices by hand (5 min).** A drum loop from `/SAMPLES` on track 8 (SAMPLES,
OK), SLC about halfway. PLAY with a trig on track 8.
- Hold OK, DOWN to PREP, OK, then the right screen key: `PREP SLICE`, the loop dim with a dotted
  line at each slice. Push D: `SLICES AUTO n`; again `SLICES MAN n`, the same lines. SRC's SLC
  reads `MAN`; turning it says `SLICES SET IN PREP`. FUNC held: PREP SLICE is help page 2. `____`
- RIGHT walks the points (`POINT 2/8 ...`). Turn A: the bright line moves, no click at the cut.
  Push A: `SNAP TO HIT`, the line on a hit. Push C: that slice plays, held; again stops. `____`
- Push C on the first point and press OK on each hit as it plays: `POINT n ADDED` near what you
  heard. Pads play the new slices in order from C4. CLR, CLR: `POINT n REMOVED`. `____`
- SAVE, reload: MAN and the points are kept. Copy a longer file over the loop's name on a PC,
  reload: `T8 SLICES RESET`, SLC back to AUTO. `____`

**W109. PREP WRITE: the prep as a new file (4 min).** The W107 take, trimmed and with GAIN, on
track 8, in a project saved at least once. PLAY.
- PREP, screen key RIGHT twice: `PREP WRITE`, the file, `LEN` the trimmed length, the GAIN,
  `TO PROJECT SAMPLES`. OK: `OK AGAIN: WRITE`; CLR: `WRITE CANCELLED`. `____`
- OK, OK: `WRITING`, then `WROTE <NAME>-E1.WAV`. The beat never stops; the hit sounds the same
  (no gap before it, the same loudness). TRIM reads `STA 0.000`, GAIN `+0.0`. `____`
- On a PC, the new file is in the project's SAMPLES folder and the original is unchanged. A new,
  never-saved project: WRITE says `TO /RECORD` and writes there. `____`

**Done.** Reply with the numbers: `all pass`, or for example `W3 fail: reads 055`,
`W14: MAX 61.2`.

---
**W110. The second review's fixes (4 min).** A SAMPLE track with three zones (W103), PLAY.
- ZONES, push C on zone 2 (PREP), then CLR three times quickly: `ZONES`, `TRACK MENU`, then
  GRID; all three zones are still listed when ZONES opens again (W118 has the new removal).
  `____`
- PREP WRITE: OK once (`OK AGAIN: WRITE`), wait 3 s; the line is gone, and OK asks again rather
  than writing. `____`
- Hold FUNC on the track menu, then on ZONES: the help names the menu's and the zones' keys, not
  `A-D  THE EDIT PAGE`. `____`
- The demo's A03 BREAK, FUNC + turn VALUE to +64: the ghost hats after the open hat at the end
  of the bar are short closed ones, not more open ones. `____`

**W111. The synthesis review pass (5 min).** By ear, on headphones.
- PLY with the KEYS sound, KEYS screen: play C2, C4, C5, C6. The top notes keep their edge
  instead of turning into sines; C4 and below sound as they did. `____`
- The same on a WPL track. A MNO track is unchanged: its filter does not follow the keys. `____`
- FM4, EPIANO: a step at VEL 40, one at 100, one at 127 and one at 100 with an accent. Four
  clearly different levels, the accent the loudest. `____`
- FM4 on `A8`, FBK to 127 at C2, C4 and C6: a buzz to noise, with no whistle or grit on top
  that stays when IDX is at 0. `____`
- KCK with TAP up, TDV 1/16, a short DEC: the ghosts thud in without a tick, at several TUN
  settings and tempos. `____`

**W112. GEN ALL as a band (4 min).** NEW PROJECT (FUNC menu), PLAY.
- FUNC+HOME, UP, OK, then OK four more times, a few bars each: track 6 (the bass) low, from C2,
  on the off-beats and never on a kick; track 5 (the acid) an octave or more over it, only where
  the bass rests. Do the two lines sound like one part answering the other? `____`
- Track 2 (the clap): two and four and at most two extra claps a press. Track 8 (the loop, SLC
  above 1): its hits on different slices, the loop's own order heard. `____`
- Mute track 1, GEN ALL again: the bass may land on the beats now. Unmute, hold OK on track 6,
  GENERATE: the new bass still keeps off the kick. `____`
**W113. AUTO REC: a take that starts on the input (5 min).** A synth or a phone on LINE IN,
headphones in, the transport STOPPED.
- FUNC+REC (RESAMPLE). On MASTER, turn D: `AUTO REC: INPUT ONLY`, `D AUTO ---`. B to `LINE`, D
  to `-36DB`: a tick on the meter and two dotted lines across the picture; `FLOOR -nn` reads the
  quiet input, dim while under the threshold. Play a note: the meter's last peak stays lit about a
  second; drive it into `CLIP` and the badge stays about 2 s. `____`
- A down past 1 BAR: `FREE`, `UP TO 30S`. OK: `WAITING`, `STARTS ON THE INPUT`. Wait 5 s
  without playing: nothing starts. Play a short phrase, stop: `REC n.nS` from the first note,
  and about 2 s after the last note it stops by itself and writes (`LAST STRATA_n`). `____`
- Load the take on a SAMPLE track and listen: the first attack is whole (not clipped by the
  start), and the file ends about half a second after the phrase. Another FREE take, OK while
  playing: `TAKE STOPPED`, the take ends there. `____`
- A to 1 BAR, OK, play a note: the take is exactly a bar at the tempo (SAMPLE loops it in time).
  OK again while it waits: `WAITING FOR INPUT`; CLR: `CANCELLED`. D to the floor's value or
  under, OK: the take starts at once. MIXER IN with the strip on: peak hold and `CLIP`. `____`

**W114. Open hats from the step's length (4 min).** A HAT track with the kit's CLOSED sound, a
hit on every 16th, PLAY.
- EDIT, the CYM page: D reads `OPN`, at 0. On GRID hold step 3 and press step 4 (`LEN 2 STP`);
  the same on 7, 11 and 15: nothing changes while OPN is 0. `____`
- Turn OPN to about 60: the off-beats ring open and each is cut by the 16th after it, as a 909's
  open hat by its closed one. MAX on the CPU page: `________ %` `____`
- SOUNDS, step through the hat presets: OPN stays where it was. Hold OK, GENERATE with TYPE
  HATS: the off-beats come back open, with no locks on them (the step page shows none). `____`

**W115. ENERGY as a peak (4 min).** Load the demo (FUNC menu, LOAD DEMO), A04 PEAK playing; the
hat track's OPN at about 60 (W111).
- FUNC + turn VALUE up from 0 to +64 slowly: the beat gets harder all the way, not only to +32;
  from about +34 the off-beat hats start to open, all of them by +64. `____`
- A01, FUNC + VALUE to +64: the clap's extra hits never come three in a row. `____`
- FUNC + tap VALUE, then down to -32: the off-beat hats still play when the on-beat ones are
  gone. Does the breakdown keep its pulse? Loudness at +64 against 0, by ear: `____` `____`

**Done.** Reply with the numbers: `all pass`, or for example `W3 fail: reads 055`,
`W14: MAX 61.2`.

---

**W116. The TECHNO kick and level-matched SOUNDS (4 min).** Load the demo (FUNC menu, LOAD
DEMO), A01 playing.
- The kick is TECHNO: SOUNDS on track 1 shows NOW on TECHNO, the first row after AS WAS. Is the
  kick on top of the mix without burying the bass? `____`
- SOUNDS on track 2, then on track 6 and 7: walk each list with OK. The level stays about the
  same from sound to sound (PAD, STRING and SWELL on track 7 are quieter). Biggest jump by ear:
  `____`
- A03 BREAK against A04 PEAK: BREAK is the quieter of the two. `____`

**W117. The synthesis review's taste calls (5 min).** By ear, on headphones.
- MNO with ACID, a 16th line with accents, RES up to about 118 and CUT swept: the resonance
  squelches and thickens when pushed instead of whistling at one level; no runaway, no
  dropouts. `____`
- The same line on FAT and LEAD at their own RES: as before, to the ear. `____`
- HAT, CLOSED and OPEN and RIDE: the tone is the same, with less harsh fizz at the very top. `____`
- SNR, 909SN and 808SN: each hit has a short downward bend at its start, more "struck"; TUN
  still sets the pitch it settles on. `____`

**W118. CLR is back on the sample screens (4 min).** The W110 track, PLAY.
- ZONES, zone 2: turn A one click. PREP opens on zone 2 (`PREP T8 Z2`); turn A there moves
  START on the waveform; CLR comes back to ZONES. `____`
- ZONES, zone 2: hold OK about a second, let go: `HOLD AGAIN: REMOVE 2`, ZONES stays. Hold it
  again: zone 2 goes, the beat plays on. A short tap of OK goes back to the track menu. `____`
- PREP SLICE on a one-file track (MAN, two points): push B, push B removes the point; CLR goes
  back. PREP WRITE: OK once, then CLR: back, nothing written. `____`

**W119. The road to PREP (4 min).** A SAMPLE track with a file, the beat stopped.
- EDIT, SRC page: push B (STA's knob). PREP opens on the file (`PREP T8 Z1`); CLR, CLR is
  GRID. Push C (LEN's) does the same. `____`
- RESAMPLE (FUNC + REC), A to `FREE`, B to MIC or LINE: OK, make a sound, OK. `TAKE STOPPED`,
  then the take is offered; OK on the SAMPLE track opens PREP on it. Push A cuts the silence
  before the sound. Length of the take as the screen said it: `____`

**W120. GRAIN in stereo (4 min).** Track 8 on GRN with a sample, SOUNDS: SHIMMR, a held note or a
looping step. Headphones.
- MIXER, WID 5-8, knob D at 0: the cloud sits in the middle, as it always did. `____`
- Knob D up to about 64, then 127: the grains scatter left and right, wider as the knob rises;
  the cloud's pitch, density and level stay what they were. `____`
- Push D steps OFF, 48, 96 and the notice reads `T8 WIDTH 48`, never UNISON. `____`
- PAN on the track's FX page still leans the whole cloud; no clicks when WID moves under a
  sounding cloud. `____`
- CPU with WID at 127 against WID 0 on the same cloud (the readout): `____` / `____`

**W121. PERC's NOIS page (5 min).** Track 4 (PRC), EDIT, the seventh page: it reads NOIS with
NSE NDC NCL.
- NSE at 0 (`OFF`): the rim as it always was. `____`
- NSE up to 64: noise comes in under the rim; on to 127: the rim's tone fades and the hit is
  noise alone. `____`
- NCL from 0 to 127: the noise moves from a low thud to a hiss, at about one loudness. `____`
- NDC low: a short snap on the front of the hit; NDC 127 reads `HOLD` and the noise lasts as
  long as DEC. `____`
- SOUNDS: SHAKER, BRUSH and SNPTOM load and sit at the level of the other PRC sounds; loading
  RIM afterwards puts NSE back to `OFF`. `____`
- A project saved before this build with a PRC track: opens with NSE `OFF` and sounds as it
  did. `____`

**W122. FM4's OPS page and KICK's TAP (5 min).** Track 7 on FM4 (MACHINE), SOUNDS: EPIANO, a
chord pattern playing. EDIT, the ninth page: it reads OPS with WAV `SIN`.
- WAV to `SIN2`, `HALF`, `DBL`: three different tones, each brighter or more hollow than the
  sine, at about the same loudness; the knob stops at `DBL`. Back to `SIN`: the e-piano as it
  was. `____`
- IDX (SRC) to 0 on any wave: a plain tone, the same on all four. `____`
- SOUNDS: REED, HORN and TINE load and read `SIN2`, `HALF` and `DBL` on OPS; loading BELL
  afterwards puts WAV back to `SIN`. `____`
- A project saved before this build with an FM4 track: opens with WAV `SIN` and sounds as it
  did. `____`
- CPU with WAV on `DBL` against `SIN` on the same chords (the readout): `____` / `____`
- Track 1 (KCK), EDIT, TAPS: TAP turns past 7% up to 100%, and the ghost hits are clearly heard
  from about 40%. `____`

**W123. The menus by group (3 min).** Any project, PLAY.
- FUNC + HOME, DOWN, OK: `GEN ALL 7 TRACKS` (or how many play). FUNC + HOME, right screen key:
  `SET`, the cursor on CLICK; left screen key: `DO`, back on SAVE. `____`
- GRID, hold OK: the track menu, its last line `GEN  SCREEN KEYS: GROUP`. The right screen key
  walks EVOLVE, PLAY, SAMPLE, CAPTURE and round to GEN. `____`
- PROJECTS (FUNC + HOME, OPEN PROJECT): push B says `HOLD OK: MENU` and does nothing else. Hold
  OK on a project you can lose: `PROJECT MENU` with RENAME, DELETE, COLLECT OPEN PROJECT. CLR
  closes it; a tap of OK still asks `OK AGAIN: OPEN`. `____`

**W124. FM4's ACC (3 min).** Track 7 on FM4, SOUNDS: BASS, a line with accents on a few steps.
EDIT, the ninth page, OPS: the second knob reads ACC `64`.
- The accented notes are louder and clearly brighter than the others. ACC to 0: they are only
  louder. ACC to 127: brighter still, never harsh or folding on the high notes. `____`
- Notes without an accent do not change as ACC turns. `____`
- A project saved before this build with an FM4 track and accents: opens with ACC `0` and
  sounds as it did. `____`

**W125. A section kit's sample on the first step (4 min).** The W105 chain, with K2's SAMPLE
track on a different file from the kit's own (a loud one-shot on step 1 is easiest to hear).
- CHAIN on, PLAY. Entry 2's first step plays K2's file, with no gap; entry 1 plays its own file
  up to the boundary. Again on the next pass. `____`
- On entry 2, turn a knob of any track, then FUNC + HOME, OK: `SAVING  K2 UNCHANGED`. Let the
  chain come round to entry 2 again: the stored K2 plays, without the edit. `____`

**W126. The MIX page (4 min).** A01, PLAY. Select track 3 (the hats), EDIT, SELECT LEFT from SRC.
- The last tab is MIX: WID CHO SLP DCK, the info line `ALSO ON MIXER`. Turn B (CHO) to 60; MIXER
  CHO 1-4 shows track 3 at 60, and the hats sound wider. `____`
- Back on EDIT MIX, hold step 5 on GRID and turn A (WID) to 127: only that hit is wider. `____`
- Assign a macro to track 6's DCK with its top at 0 (PERFORM): turning it up, the bass stops
  pumping under the kick; back at 0 it pumps as before. A scene storing DCK 0, morphed to: the
  same. `____`
- Select track 1 (the duck's source), EDIT MIX: `SOURCE: NO DCK`. SAVE, reopen: every value and
  the scene come back. `____`
**W127. KEYS LAYOUT: the pads in the key (4 min).** A01, a VA POLY track and a VA MONO track,
the key A minor (PROJECT page, B to A, C to MINOR), PLAY.
- FUNC menu, DOWN to KEYS LAYOUT (under TEMPO GUARD), RIGHT: `KEYS SCALE`, the row reads `SCALE`.
  HOME twice for KEYS: every pad lights as a scale note, the A pads bright. `____`
- On the VA MONO track, lower pads left to right: A B C D E F G A, each in key; the upper pads
  above them the same an octave up; the two octave pads still walk the octave. `____`
- On the VA POLY track, a lower pad plays a three-note chord and says it (`T7 A3 MIN`, the C pad
  `MAJ`, the B pad `DIM`); the chord stops when the pad comes up. The upper pads play one note. With
  REC on, a pad's chord lands on one step. `____`
- SAVE, NEW PROJECT, reopen it: the row still reads `SCALE`. Back to `PIANO` (OK on the row,
  `KEYS PIANO`): the pads are a keyboard again. `____`

**W128. LOUD on the master (4 min).** On headphones and then on speakers. LOAD DEMO, A01, PLAY.
- MIXER, LEFT to CLIP: C reads `LUD 40` (the factory master). Turn C down to `OFF`: quieter and
  more open, the kick's front sharper. Turn it up one detent at a time to `127` (`LOUD 42`,
  `LOUD 44` …): each step a little louder and denser, with no jump anywhere; at the top the
  kick is softened but not pumping, and nothing crackles. `____`
- While LUD turns, EQ's D (PSH), CLIP's A and B, DRUMS's C move with it. Turn CLP on its own:
  LUD reads `OWN`. Turn LUD one detent: all four are back on the curve. `____`
- SAVE, RELOAD PROJECT: LUD reads what it read before the save. `____`
**W129. CATCH: keep what was played without REC (4 min).** A01 playing, REC off, track 7 (VA
POLY) selected, KEYS (HOME twice).
- Play a two-bar line on the pads, some notes held. Nothing is written (GRID shows no new
  steps). FUNC + HOME, DOWN to CATCH, OK: `CATCH T7 <n> NOTES`, and the line plays back where
  it was played, the held notes as long as they were held. `____`
- OK again: `CATCH: NOTHING PLAYED`. CLR, FUNC + CLR: the line is gone, the pattern as before. `____`
- Play on two tracks (UP/DOWN between them), then CATCH: `CATCH <n> NOTES`, both written. STOP,
  PLAY, CATCH at once: `CATCH: NOTHING PLAYED` (the notes before PLAY are not this run's). `____`

**W130. STEMS: every track to the card (5 min).** Load the demo (FUNC menu, LOAD DEMO), stopped.
- FUNC + HOME, DOWN five times to STEMS, OK: `STEMS <n>`, the menu closes, the demo starts and
  the REC dot blinks. Let it play a minute, then STOP: `SAVED STEMS <n>`, and no `CARD TOO
  SLOW` on the way. `____`
- The load meter while stems record: write the worst `CPU` seen against W14's. `____`
- On a computer, `python3 tools/split_stems.py --skip-silent STEMS_<n>.WAV`: each track sounds
  alone, `STEMS_<n>_FX.WAV` has the delay and reverb, and all nine at unity in a DAW sound like
  the demo before the master. `____`
- PLAY, STEMS, OK on the row again: `STEMS STOPPING` then `SAVED STEMS <n+1>`, the music plays
  on. Start JAM REC and STEMS together, stop both: both files whole. `____`

**W131. HALL's cost on poly pads (3 min).** The line layout fix (docs/BUDGET.md, "HALL's lines
and the cache"). A01, track 7 to a VA POLY pad, a held four-note chord every bar, its REV send
well up. MIXER, REV+, push A: `REV HALL`.
- STOP, PLAY, 30 s: **MAX `________ %`**. Push A back to `REV ROOM`, STOP, PLAY, 30 s:
  **MAX `________ %`**. HALL should cost a few points over ROOM, not tens (before the fix,
  switching to HALL added about 40). `____`
- Repeat W5's LONG + HALL reading and write it beside the old one. `____`

**W132. Every track over USB (5 min, needs a computer with a DAW).** Enaga 0.5.0 firmware, USB
SPEED HIGH (the default). USB cable to the computer, which shows two recording devices: pick
**Multitrack** (18 channels; on Windows an ASIO or WASAPI exclusive driver, as shared mode records
Main alone). A01 playing.
- Arm 9 stereo tracks in the DAW on Main and Out 1-8 and record: the unit says `USB OUT 1-8 ON`.
  Each Out is its track alone, after its inserts, fader and pan (Out 1 the kick, and so on); a
  muted track's Out is silent; the delay, reverb and chorus are on Main only. `____`
- Stop recording in the DAW: `USB OUT 1-8 OFF`. Recording Main alone (the stereo device) says
  nothing and sends nothing. `____`
- The MAX CPU readout over 30 s with the Multitrack device recording, against the same without:
  **`________ %` / `________ %`**. `____`

**W133. ADD STARTERS (3 min).** A card without the starter projects (or move them off first).
PLAY the demo.
- PROJECTS (FUNC + HOME, OPEN PROJECT). An empty list reads `NO PROJECTS YET` and `HOLD OK: ADD
  STARTERS`. Hold OK, UP twice (round the bottom to ADD STARTERS), OK: `ADDING STARTERS`, the top line counts
  `STARTERS 1/10` to `10/10`, then `ADDED 10 STARTERS` and the list shows all ten. The music
  never stutters on the way. Time it: `____ s`. `____`
- OK twice on TECHNO: it opens and plays at 132. Change something, save, then ADD STARTERS again:
  `STARTERS ALL THERE`, and TECHNO keeps the change. Delete DUB, ADD STARTERS: `ADDED 1 9
  THERE`. `____`

**W134. Signature sounds (5 min).** A01 playing, the reverb and delay sends where the factory has
them.
- Track 5, SOUNDS ACIDLD: a squelching acid line that stays open over each step and does not
  click or clip; ACID beside it is shorter and duller. Track 6, LADDER then DRKRSE: a driven rolling
  bass, then a darker beating one, neither booming under the kick. `____`
- Track 7, SUPRPL, BIGSTB, DEEPKY in turn: a wide pluck, a big bright stab, soft keys, all about as
  loud as STAB. A05: track 7 to SOFTPD, a soft pad as loud as PAD. `____`
- A track switched to WAVE POLY, GLASPL then AIRPAD; one to FM4, AIRKEY: nothing harsh above the
  tone on a chord at C5, no level jump. The SOUNDS list scrolls to all 18 VA MONO entries. `____`


**W135. SAT and ACC on the synth tracks (5 min).** A01 playing.
- Track 5 (VA MONO), ACIDLD: accents on steps 1-4 in a row, then plain steps. With ACC at 0 the
  accents sound alike; turn ACC (AMP, knob B) up to 100: each accent in the run opens further than
  the last, the plain steps after it fall back, nothing clicks. RES down takes most of it away.
  `____`
- Track 7 (VA POLY), BIGSTB: SAT (SRC, knob D) from 0 up: the chord gets brighter and dirtier and
  louder, never silent or crackling. At 0 it is exactly the sound before. FUNC help on SAT and ACC
  names them. `____`
- An older project (made before this build) with VA and WAVE tracks: opens and sounds as it did,
  SAT and ACC at 0. `____`

**W136. An imported song's zones (5 min).** On the PC, a song re-imported by
`tools/midi_import/als2strata.py` (DEMO1 or OPERATOR from `D:\DEV\STRATA-songs`): copy its
`card/` folder to the card's root, so `/SAMPLES/<SONG>/<TRACK>/` holds a folder of WAVs a SAMPLE
track. Open the song.
- The tracks load without `NO ROOM`; EDIT SRC on a hits or blocks track reads `Z1/<count>` on
  its file line. `____`
- PLAY: it sounds as the render (`audio/<SONG>_ARRANGEMENT.wav`) does, hits and loops in time. On
  a blocks track, a loop stops where the song falls silent and does not run on. `____`
- Track menu, ZONES on a blocks track: the zones read BAR4 (or the song's block length), CHK 1,
  the last `...STOP.WAV` ONE. Halve the tempo at a loop's start: the loop slows with it and stays on
  the bars. `____`
- KEYS on the hits track (the song is in A# minor): C4 up to the last zone, each key its own hit,
  E4 too (out of the key), none playing its neighbour's. `____`

**W137. BENCH (5 min, hands off).** A cl6x build, a card with room, any project open with an
edit not saved yet (note which).
- PROJECT, screen key RIGHT three times (SETUP): the bottom lines read `OK TWICE: BENCH` and `D:
  BENCH BARS 8`. Turn D: `BENCH 7 BARS`; back to 8. With the transport running, OK twice says
  `BENCH: STOP FIRST`. `____`
- Stopped, OK twice: `BENCH STARTED`, `BENCH 1/5 A01`, then each case plays about 17 s and its
  line (`A01 PK .. AV ..`) appears. Every other key says `BENCH: CLR STOPS`. At the end `BENCH
  DONE` and your project is back with the edit still there. Time it (about 90 s): `____ s`.
  `____`
- Copy `/ENAGA/DATA/STRATA/BENCH.TXT` off the card into the thread. Its first lines read `BUILD
  CL6X  DEVICE SMPLTREK`. A01's peak against the SETUP MAX of A01 played by hand: `____ %` /
  `____ %`. `____`
- Run it again and press CLR during A04: `BENCH STOPPED`, the file has A01 and `SKIPPED` for the
  rest, and the project is back. `____`

**W138. The PERF lane (5 min, hands off after PLAY).** On the PC, build the lane project:
`make -C host build && mkdir -p /tmp/lane && STRATA_PERFLANE_DIR=/tmp/lane build/host/strata-tests
--only storage_the_perflane_scenario_project_reads_back`, and copy the four files into
`/ENAGA/DATA/STRATA/PROJECTS/LANE/` on the card. Also `tools/showcases/build.sh techno` and copy
`build/showcases/techno/card/ENAGA/DATA/STRATA/PROJECTS/TECHNO` as `TECHNO_LANE`.
- Open LANE (PROJECT, PROJECTS). The chain is on (`CHAIN 1/64 ON`). PLAY, hands off: within two
  bars, in this order, `LANE ECHO RISER 127` with the echo rising, `LANE FX OFF` as it falls
  away, `LANE ENERGY +30` with the beat filling out, `LANE FILL`, `LANE REPEAT 1/16` with a
  short stutter, `LANE LIVE RND RND8`, then ENERGY and LIVE RND back to rest. SETUP MAX: `____ %`.
  `____`
- FUNC+STOP, then PLAY: the same moves again from the start. Mid-way, turn VALUE while the echo
  rides up: it stops where your hand is and the lane leaves it until `LANE FX OFF`. `____`
- Plain STOP in the third bar, then PLAY: the chain carries on from that pass, so the moves of
  bar 3 come again (`LANE ENERGY 0`, `LANE LIVE RND OFF` on its first step) and those of bars 1
  and 2 wait for the chain to come round. `____`
- Open TECHNO_LANE, PLAY, hands off to the end (about two minutes): the FILLs into DRIVE and
  PEAK, the morph to DUB and back in DRIVE, macro B's acid sweep in PEAK and the drums-only mute
  in the last DRIVE play by themselves, as in `TECHNO_ARRANGEMENT.wav`. `____`
- Section fields on the first entry: on any project with a chain, set entry 1's NRG to +40 in
  its SECTION view, make entry 1's pattern the playing one, turn CHAIN on, SAVE, reopen it. PLAY:
  ENERGY reads +40 from the first bar, not only when the chain comes round again. `____`

**W139. ADD SAMPLES from the Apps page (5 min).** Enaga 0.6.0 on the unit, a release of STRATA
that lists the sample packs, and a card without `/SAMPLES/STRATA` (move it off first).
- Install STRATA from [Enaga's Apps page](https://seawaffle.github.io/enaga/apps/) (Chrome or Edge,
  USB). On the card afterwards: `/ENAGA/DATA/STRATA/PACKS/` holds two `SAMPLES-....PAK` files of
  about 8.8 MB each. Time the install: `____ s`. `____`
- PLAY the demo. PROJECTS, hold OK, UP (round to the last row), OK: `ADDING SAMPLES`, the top line
  counts `SAMPLES 1/201` up to `201/201`, then `ADDED 201 SAMPLES`. The music never stutters.
  Time it: `____ s`. `____`
- SAMPLES browser (on a SAMPLE track): `SAMPLES`, `STRATA`, then BASS, CHORDS, DRUMS, KICKPACK,
  LEADS, PERC; audition a kick and a chord: they play. `____`
- ADD SAMPLES again: `SAMPLES ALL THERE`. Delete one WAV on a computer, then again: `ADDED 1 200
  THERE`. Move the PACKS folder off, then again: `NO SAMPLE PACK`. `____`

**W140. Profiling on the unit (5 min, needs the PC).** Enaga 0.6.0 firmware, USB to the PC,
nothing else on the unit's second MIDI port. In WSL, in the worktree: `tools/profile_unit.sh
--build --label A01`.
- The build runs from RAM and the script waits. Open the demo (FUNC menu, LOAD DEMO), PLAY A01,
  press Enter. About 8 s later it prints the table and `report: build/profile/...-A01.txt`. The
  `unit:` line shows Enaga 0.6.0 and app STRATA; `asleep` plus STRATA plus Enaga make 100%.
  STRATA's share of all samples against SETUP MAX: `____ %` / `____ %`. `____`
- The same on A05 (the PAD) with send B on HALL (`--label HALL`, without `--build`): HALL's
  functions near the top? Their share: `____ %`. Paste both `.txt` files into the thread. `____`
- Switch off and on (the card's installed STRATA comes back), PLAY, run `tools/profile_unit.sh`
  with no options: it stops with `the unit's STRATA is not the build in app.elf` and samples
  nothing (unless the card holds this very build). `____`

**W141. Slow jobs in the background (5 min).** A cl6x build, Enaga 0.6.0 firmware, a card with
a few projects.
- Open a large project (PROJECT, PROJECTS, OK twice) and press the arrow keys while it loads:
  the screen answers each press, with no stall at each file. The project then plays. `____`
- ADD STARTERS on PROJECTS' file menu, on a card without the starters: `STARTERS n/m` counts up
  smoothly and the screen answers keys meanwhile. `____`
- RESAMPLE a 4-bar take TO FILE, and PREP's WRITE on a long sample: the screen stays live while
  each is written; both files play back whole. `____`
- Start an open of a large project and pick another app in the Enaga menu at once: STRATA stops
  without `APP NOT RESPONDING`; restart it: the project that was open before is the one that
  opens (no autosave of the half-loaded one). `____`

**W142. Enaga's load figures: the average, CLICKS and OVER (5 min).** A cl6x build from `main`
on Enaga 0.6.0.
- A01, PLAY: the top line's `%` holds still enough to read (it is Enaga's average over about
  0.34 s), and sits near the STATUS page's average for the same beat (F1 + POWER while it
  plays). Top line / STATUS: `____ %` / `____ %`. `____`
- SETUP (PROJECT, screen key RIGHT three times): `CLICKS 0` dim beside `OK TWICE: BENCH`, with
  `MAX` above. Two minutes of A01: still `CLICKS 0`. `____`
- Force a click: four POLY tracks holding MIN11 chords, GRAIN at high DEN and SIZ, HALL and LONG
  thrown on, until the sound crackles. CLICKS counts up and lights; the bottom line shows `GUARD`
  at the first click even when the top line reads under 90%. STOP, PLAY: `CLICKS 0` again.
  Clicks seen / highest GUARD: `____` / `____`. `____`
- BENCH (W137): `BENCH.TXT`'s header ends `GUARD  OVER`, and every case's OVER reads 0. `____`

**W143. The engine review's fixes (5 min).** A01 playing.
- Track 1 (KICK), HEAVY from SOUNDS, CHK 100: each hit stops at the next beat, no boom ringing
  under it. CHK 1 with a 1/32 ratchet on one step: the roll is even and ends before the next
  beat. `____`
- Track 7 (VA POLY), WID 100, a MIN7 chord on a step (track menu, CHORD): four notes with the
  root at the bottom, not three high ones. `____`
- Track 6 (VA MONO), ACID with RES 100, CUT 40-60: the squelch is there in the low register, as
  strong as with CUT 100. `____`
- A WAVE POLY track, table SYN, LFO on POS at depth 60, slowest rate: the wave sweeps smoothly,
  no grit. `____`
- An FM4 track, PAD, legato chords that share a note: no click on the shared note. LFO on LVL,
  fast: a tremolo without a buzz. `____`
- A GRAIN track, STUTTR on every step: no click on each retrigger. `____`


**W144. The engine review's sound picks (10 min).** A01 playing, headphones.
- HALL: send the chord to it, DMP 104, DEC 100: the tail stays full and long, dark on top, no
  low rumble alone. SIZ 0 against 120: about the same loudness. `____`
- The classic delay with FBK up: the repeats thin out in the lows as they darken; ROUTE LCT 0
  brings the lows back. `____`
- The chorus (CHO send on the chord, RAT 0.5 Hz, DEP 64): a wide, steady shimmer, no pitch
  wobble. `____`
- MASTER CMP from 0 to 127: the beat pumps a little more and holds together; CLP up: louder and
  rounder, never crackling. An older project sounds as loud as it did. `____`
- An insert DRV on the bass, 40 then 110: quiet notes come through clean, loud ones warm up.
  `____`
- Track 7 (VA POLY), EDIT past OSC to ANLG: DRF reads 40. A held MIN7 chord, DRF 0 then 100: the
  chord starts to breathe and the voices differ a little in brightness; 0 is still and even.
  Track 6 (VA MONO) DRF 100 on a held note: a slow, gentle wander, no vibrato. `____`
- Track 7 to WAVE POLY (MACHINE), SOUNDS GRLSTB on a MIN chord: a dark stab with a growl under
  it. AMP knob B, SFM, from 0 to 127: weight an octave down first, then a chewing growl; it does
  not get brighter. SETUP MAX against SFM 0: `____ %` `____`
- An FM4 track, SOUNDS DXEP: an electric piano with a bright ding on each strike that dies
  before the body. TUBBEL: a bell's clang over a long hum. On EPIANO, OPS RT4 from `RAT` up: the
  tine moves; DC4 up: it gets shorter. An older project with FM4 sounds as it did. `____`
- A GRAIN track with a sample, SOUNDS SHIMMR, then UNDER: the halo above the cloud turns into
  weight under it. OSC knob C, INT, through UP DOWN BOTH DARK: the share moves up, down, both,
  then a fourth and an octave down. An older project with GRAIN shimmers up as it did. `____`
- KICK, SOUNDS TECHNO: the attack clicks higher and harder than before (1-2 kHz), the body as it
  was. PNCH KNK from 64 to 127: the knock climbs. An older project with a TECHNO kick opens
  with KNK 64 and sounds as it did; its scenes and locks on KNK are halved too. `____`
- A HAT track, SOUNDS SIZZLE, then the AIR page (after CYM) turned from OFF up: the whistle at
  TON's pitch goes and a hiss sits over the metal, at about the same level. With NOI at 0, AIR does
  nothing. SOUNDS AIRY and AIROPN: closed and open hats with the hiss. An older project's hats
  sound as they did. `____`
- A SNARE track, SOUNDS TCLAP, then CRACK: the honk at 2-3 kHz turns into a broad crack. On TCLAP,
  CLAP page knob D, BND, from OFF up: the same opening, the level held. In snare mode (CLP under
  43) BND changes nothing. `____`
- A SAMPLE track with a sustained sound (a pad or a bass note), PLY forward loop, STA 20 and LEN
  about 10: the loop's seam no longer clicks. PLY forward, LEN about 40: the cut end fades instead
  of stopping dead. PLY reverse, LEN 40: no click at the start. The factory LOOP's slices play as
  they did. `____`
- A SAMPLE track with a stereo file (a wide pad or a stereo loop), MIXER WID 5-8 from 0 to 127:
  the file opens out to its own left and right, with no level jump and no tinny highs; at 0 it is
  mono. A mono file at WID 100 is widened in the highs as before. A freeze and a bounce of the wide
  track sound as it played. `____`
- A VA MONO track, OSC page OS2 in its sync half (64 and up), short notes: no thump at each
  note's start and end. SOUNDS DARKLD and ACIDSQ sound as they did, with no low rumble under a
  held note. `____`
- A project with a WAVE track, played for ten seconds, then TBL locked to a different table on
  each of four steps (or an LFO on TBL): every step plays its table at once, none only the sub
  for a moment. A project without a WAVE track loads and plays as before. `____`
- A new project's factory beat with the bass: the kick's tail sits on the bass's key (a G under
  C minor) rather than a little flat of F. SOUNDS on the kick: TECHNO, MINIM, WHOUSE and FAT the
  same. MNO SOUNDS REESE then SUBRSE on a held low note: the same loudness, SUBRSE's low end steady
  instead of pulsing in and out. WMN SOUNDS REESE: a held, beating bass. FM4 EPIANO: the tine
  still rings a second after the strike. `____`

**W145. Load: the main loop's sweep and the skipped walks (15 min, needs the PC for the profile).**
A cl6x build of this branch (or `main` once merged) on Enaga 0.6.0 firmware.
- BENCH (SETUP, OK twice, 8 bars) and write `BENCH.TXT`'s peak / mean / OVER beside v0.9.0's:
  A01 `69.7 / 26.8 / 0` (85.8 / 41.4 / 0), A04 `67.6 / 28.2 / 0` (87.3 / 42.9 / 0), A05
  `65.6 / 30.0 / 0` (76.9 / 41.6 / 0), AMB `72.6 / 32.2 / 0` (101.3 / 52.3 / 3), GEN
  `79.4 / 32.2 / 0` (108.4 / 48.8 / 9): main 3a7bcfc, the v0.9.1 build, run from RAM,
  2026-12-10. Enaga's AUDIO OVERRUNS rose 3 during the run, between cases (the loads and saves). The unit model, fitted on cl6x,
  predicts peak / mean 66.8 / 25.0, 68.7 / 26.3, 57.3 / 28.7, 76.9 / 30.4 and 81.5 / 30.1, and it
  read v0.9.0's means about 3 points low and its peaks 4-7 high (`docs/BUDGET.md`, "The fit on
  cl6x"); `BENCH.TXT` into the thread, for its re-fit. `____`
- `tools/profile_unit.sh --send --label A01` with A01 playing: `Strata::update`'s share of all
  samples (8.2% on v0.9.0): `____ %`. `____`
- A01 playing: every key and knob answers at once; the playhead LED steps evenly; a mute queued
  for the bar lights when it lands; GUARD and CLICKS still show on the bottom line and SETUP.
  `____`
- Code size against cycles: build with `STRATA_GCC_FLAGS=-Os tools/build.sh`, send it, BENCH;
  then `STRATA_GCC_FLAGS=-fno-unroll-loops STRATA_GCC_FLAGS_EXCEPT="chord.cpp generate.cpp"`.
  Peak / mean per case, -Os `____`, no unroll `____`. `____`

**W146. The sends' lines in 16 bits (15 min, headphones).** A cl6x build of
this branch on Enaga 0.6.0 firmware.
- BENCH (SETUP, OK twice, 8 bars), peak / mean / OVER beside W145's: A01 `____`, A04 `____`,
  A05 `____`, AMB `____`, GEN `____`. `____`
- A01, then A05 with send B on HALL (MIXER, REV+), DEC long, SHM 0 and then up: the tail rings
  as long as on `main`, with no hiss or grit as it dies away; the shimmer still rises.
  `____`
- A01 with send A on LONG, FBK high, then FRZ: the frozen loop holds without noise building up.
  `____`
- SLAP on a track, let it ring out, then play again: the first echo comes from silence, with
  nothing of the old tail. `____`

**W147. L2 HOLD: withdrawn (2026-12-10).** Found on the unit (cl6x, Enaga 0.6.0, run from RAM):
a build of 87b2e3d, whose L2 HOLD started in APP, stopped the audio within a second of starting
(AUDIO BLOCKS stopped counting, BENCH hung at SAVING), twice; only a power cycle brought it back.
The same build with no L2CFG write played on; started that way, turning SETUP's C to DRAW stopped
the audio about 6 s later, again until a power cycle. L2 HOLD is out of the app: STRATA writes
no cache register, and SETUP's C has no job (`docs/BUDGET.md`, "L2 HOLD"). The same build with
no L2CFG write, 8 bars, peak / mean / p99 / OVER: A01 74.9 / 30.1 / 48.7 / 0, A04 72.7 / 31.5 /
49.7 / 0, A05 65.4 / 32.9 / 46.9 / 0, AMB 80.2 / 35.9 / 56.2 / 0, GEN 81.4 / 35.6 / 60.1 / 0
(v0.9.0: A01 85.8 / 41.4, AMB 101.3 / 52.3 with 3, GEN 108.4 / 48.8 with 9).
- A cl6x build of this branch: SETUP's last line has no `C: L2`; C does nothing on SETUP; A01
  plays for a minute and BENCH (8 bars) finishes, figures as above within a few points. `____`

**W148. GEN off the audio path (10 min, headphones).** A cl6x build of this branch on Enaga 0.6.0
firmware, A05 (the densest factory case) playing.
- FUNC + HOME, GEN ALL, then OK ten times about a second apart: no click on any press, CLICKS on
  SETUP unchanged (note it before and after: `____` / `____`), and every press a new part.
  `____`
- Hold OK on a track, GENERATE ten times on each of three tracks (a drum, the bass, the chords):
  no click, each press a new part, FUNC + CLR takes back one press at a time. `____`
- With EVOLVE on that track (every loop), GENERATE just before the loop ends, a few times: the
  part lands, and the next turn evolves the new part. `____`
- Tap a few steps on GRID, then record a few hits live with REC: no click on a tap or a hit.
  `____`
- EDIT on a track, turn a knob fast both ways for a few seconds, then hold a STEP and turn one
  (a lock), then motion-record a knob for a bar: no click, CLICKS unchanged. `____`
- A05 playing, a performance for a minute: mute and unmute tracks fast, recall a mute slot, select
  two scenes and turn the morph across, play notes on the pads and KEYS, a fill, a throw: no
  click, CLICKS unchanged, and each sounds as on `main`. `____`

**W149. LOADING / SAVING banner (5 min).** A cl6x build of this branch on Enaga 0.6.0 firmware.
- A01 playing on GRID, FUNC + HOME, OK: the screen's body turns into a lit band with `SAVING`
  and a filling bar, then GRID comes back. Any click comes while the band is up. `____`
- STOP: `AUTOSAVING` for a moment, then the screen it was on. `____`
- FUNC + HOME, RELOAD PROJECT, OK twice: `LOADING` until the project is in; LOAD DEMO the same.
  Opening a project from PROJECTS likewise. `____`
- SAVE AS under a new name on a project with samples: `SAVING` stays up through the copies and
  the files. `____`
- Power off and on with STRATA starting: `LOADING` while the last project opens. `____`

**W150. CHAIN follows the song (5 min).** Any project with a chain of four or more entries, CHAIN
on, PROJECT's CHAIN page up.
- PLAY: `FOLLOW` on the header, and as each entry starts the cursor and the lane move to it, the
  details below showing the playing entry. `____`
- UP: the cursor goes up one, `FOLLOW` goes out, and the chain plays on past it without moving
  the cursor. VALUE then changes that entry's repeats, not the playing one's. `____`
- STOP, then PLAY: `FOLLOW` again, the cursor on the playing entry. `____`

**W151. A section start with EVOLVE on (10 min).** A cl6x build of this branch on Enaga 0.6.0
firmware, CENDRE (or any chained project with EVOLVE on several tracks) on the card.
- PLAY from the top and let it run past bar 17 (0:32), SETUP's CLICKS in view at each section
  start (0:16, 0:32): no click is heard and CLICKS stays at 0. `____`
- The track menu on an evolving track during the next section: EVOLVE still reads its period,
  and its pattern keeps turning a pass later. `____`
- A pattern switch by hand (PROJECT + STEP) with EVOLVE on all eight tracks of A05, then straight
  back: each pattern comes back to its HOME. `____`

**W152. Step warming at bar starts (10 min).** A cl6x build of this branch on Enaga 0.6.0 firmware,
CENDRE on the card (needs W151's build or later).
- PLAY from the top and let it run to bar 25 (0:48), SETUP's CLICKS in view: CLICKS stays at 0 at
  each section start (0:16, 0:32) and at every bar. `____`
- The factory project: PLAY A01, queue A02 to A05 in turn (PROJECT + STEP): no click at a switch,
  CLICKS 0. `____`
- BENCH (OK twice on SETUP), 8 bars: each case's peak no higher than W149's figures (A01 68.9, AMB
  74.8, GEN 80.6) by more than a point, overruns 0. `____`

**W153. SLAP tails that end together (5 min, headphones).** A cl6x build of this branch on Enaga
0.6.0 firmware, the default beat.
- MIXER, RIGHT seven times to `SLAP`. For tracks 1 to 4 (lower pads 1-4 to select): push A, `T1
  SLAP 48` and so on. Let it play a bar, then STOP: the four tails ring out and stop with no click
  or dropout as each ends; SETUP's CLICKS unchanged. `____`
- PLAY again at once: each track's first echo comes from silence, with nothing of the old tails.
  `____`

**W154. The hot list over L2's sets (10 min).** A cl6x build of this branch on Enaga 0.6.0 firmware.
- BENCH (OK twice on SETUP), 8 bars: each case's mean lower than W152's reading of the same case,
  or W149's (A01, AMB, GEN) where W152 has none, and no peak higher by more than a point; overruns
  0. `BENCH.TXT` into the thread. `____`
- CENDRE from the top to bar 25 (0:48), SETUP's CLICKS in view: CLICKS stays at 0. `____`
- The factory project: PLAY A01, queue A02 to A05 in turn (PROJECT + STEP): no click at a switch,
  CLICKS 0. `____`