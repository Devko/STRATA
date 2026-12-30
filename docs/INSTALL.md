# Installing STRATA on a SmplTrek

Installing STRATA is an ordinary system update from the SD card, and an official SmplTrek
update undoes it completely. Neither Enaga nor STRATA touches the bootloader or writes the SPI
flash, and that is what keeps going back and forth safe: Enaga's developer wrote on Reddit
(November 2026) that their SmplTrek has been flashed more than most, including many deliberately
broken firmwares made just to test the bootloader, without ever running into a problem, and that
flashing is pretty safe as long as the firmware does not tamper with the bootloader.

> [!NOTE]
> Neither Enaga nor STRATA is made, supported or endorsed by Sonicware. Installing third-party
> firmware may affect your warranty, and you do it at your own risk.

STRATA is an app for [Enaga](https://github.com/seawaffle/enaga), replacement firmware for the
SmplTrek. Installing it takes two downloads from two places:

| What | Where | What is in it |
| --- | --- | --- |
| **Enaga 1.0.0**, the firmware | [Enaga's v1.0.0 release](https://github.com/seawaffle/enaga/releases/tag/v1.0.0): `enaga-v1.0.0-smpltrek.zip` | `SmplTrek.bin` |
| **STRATA**, the app | [STRATA's releases](https://github.com/Devko/STRATA/releases): `STRATA-v0.11.0-smpltrek.zip` | `SD-CARD/ENAGA/APPS/STRATA/APP.ENA`, a README.txt with these steps, the changelog and the licences |

The STRATA zip does not carry Enaga's firmware: you get that from its authors, not from a copy
of ours. (v0.1.0 to v0.3.1 did include Enaga 0.2.0's `SmplTrek.bin`.) Every release
before 1.0 is an early beta. To build `APP.ENA` yourself, see [BUILDING.md](BUILDING.md).

## The easy way: the card builder

[**strata.einblick.dev**](https://strata.einblick.dev) does both downloads for you. Pick a STRATA
release and it offers only the Enaga version that release needs; your browser then fetches the
two zips from their official GitHub releases, checks each against its published SHA-256, and
saves one zip laid out for the card:

```text
SmplTrek.bin                 Enaga's firmware, unchanged (left out with "STRATA only")
ENAGA/APPS/STRATA/APP.ENA    the STRATA app, unchanged
STRATA-README.txt            these steps, for that pair of versions
ENAGA-LICENSE.txt            Enaga's licence
STRATA-LICENSES.txt          STRATA's licence and every third-party notice
```

One tick box, "Include starter and demo files" (ticked by default), adds starter content to the
same zip; for releases before 0.5.0 it adds the sample pack only:

```text
ENAGA/DATA/STRATA/PROJECTS/<NAME>/   ten starter projects: TECHNO, DEEP, DUB, DRIFT, ELECTRO,
                                     NIGHT, BREAKS, STEEL, SMASH and CHAOS
SAMPLES/STRATA/                      a sample pack of 105 drums, basses, leads and chords,
                                     rendered by STRATA's own machines
STRATA-QUICKSTART.txt                one page: the first things to try
```

1. Do the [safety checks](#before-you-install) below first.
2. Copy everything in the zip to the **root** of the SD card. If the card already has an
   `ENAGA` folder, merge it and replace the old `APP.ENA`.
3. Hold **HOME (F4)** while switching on, choose **SYSTEM UPDATE**, and let it finish. This
   installs Enaga.
4. Switch on, and carry on at [step 3](#step-3-switch-on-and-play) below.

For an update on the same Enaga version (see the table below), choose **STRATA only**: the zip
then has no firmware, and step 3 is skipped. Nothing is uploaded and nothing is kept on the site;
its source is [web/](../web/README.md). The steps below do the same by hand.

## From the browser: Enaga's Apps page

With Enaga 1.0.0 already on the unit, [Enaga's Apps page](https://seawaffle.github.io/enaga/apps/)
sends STRATA over USB from Chrome or Edge. **Try it** runs it from the unit's memory without
installing it; **Install** puts it on the card as `/ENAGA/APPS/STRATA/APP.ENA`, with the sample
pack in STRATA's folder. On PROJECTS, hold OK and pick **ADD STARTERS** for the ten starter
projects and **ADD SAMPLES** to put the sample pack in `/SAMPLES/STRATA`. The quick start comes
from the card builder. Under Try it, Enaga gives STRATA
`/ENAGA/DATA/APP` as its folder, so the projects of an installed STRATA do not show there.

## Before you install

A minute of checks, so that getting back is always one step away. They come from the safety
section of [UNIT_CHECKLIST.md](UNIT_CHECKLIST.md).

- [ ] SYSTEM INFO shows **BOOT 1.0.17**. All the recovery evidence is for that bootloader.
- [ ] A second SD card holds an official `SmplTrek.bin` from Sonicware, so you can restore the
      unit.
- [ ] Holding **HOME (F4)** while switching on reaches BOOT MODE.
- [ ] The unit runs on the power adapter **without batteries** during the update, so you can
      always switch it off and on again.

STRATA is made and tested for the SmplTrek. The CyDrums and Lofi-12 XT are the same board: a
community tester reported on Reddit (November 2026) that STRATA runs on a CyDrums too, while the
Lofi-12 XT is untried. On a CyDrums, the firmware is Enaga's `cydrums` zip instead of the
`smpltrek` one, and the key names in these docs are the SmplTrek's.

## Which Enaga goes with which STRATA

Each STRATA release is built against one Enaga release, and the firmware on the unit must match
it **exactly**. Enaga 0.2.0 to 0.5.0 share one ABI number, the only thing their loader checks, so
a mismatch among them starts and then misbehaves. From 0.6.0 the number changed: 0.6.0 refuses a
STRATA built for an older Enaga (`APP ABI MISMATCH`), and the reverse. Enaga 1.0.0 keeps 0.6.0's
number: STRATA built for 0.6.0 runs on 1.0.0, but a STRATA built for 1.0.0 needs 1.0.0 or later.

| STRATA | Enaga firmware |
| --- | --- |
| v0.11.0 (the current release), and a build from `main` | [v1.0.0](https://github.com/seawaffle/enaga/releases/tag/v1.0.0) |
| v0.10.0, v0.9.1, v0.9.0 | [v0.6.0](https://github.com/seawaffle/enaga/releases/tag/v0.6.0) or [v1.0.0](https://github.com/seawaffle/enaga/releases/tag/v1.0.0) |
| v0.8.0 | [v0.5.0](https://github.com/seawaffle/enaga/releases/tag/v0.5.0) |
| v0.7.1, v0.7.0, v0.6.0, v0.5.0 (the release candidate for 1.0) | [v0.4.0](https://github.com/seawaffle/enaga/releases/tag/v0.4.0) |
| v0.4.0 | [v0.3.0](https://github.com/seawaffle/enaga/releases/tag/v0.3.0) |
| v0.1.0 to v0.3.1 | [v0.2.0](https://github.com/seawaffle/enaga/releases/tag/v0.2.0) |

## Step 1: install Enaga 1.0.0

Skip this step only if the unit already runs Enaga 1.0.0: the Enaga menu (**F1 + POWER**) shows
its version at the top.

1. Open [Enaga's v1.0.0 release](https://github.com/seawaffle/enaga/releases/tag/v1.0.0) and
   download **`enaga-v1.0.0-smpltrek.zip`**. Not the `lofi12xt` or `cydrums` zip, and not the
   SDK or the toolchain.
2. Unzip it. It holds one file, `SmplTrek.bin`.
3. Copy `SmplTrek.bin` to the **root** of the SD card, keeping its name exactly.
4. Put the card in the SmplTrek. Hold **HOME (F4)** while switching on to reach BOOT MODE, and
   choose **SYSTEM UPDATE**. Let it finish before you touch anything.

Enaga's own [README, "Installing"](https://github.com/seawaffle/enaga#installing) has the same
steps.

STRATA 0.9.0 to 0.10.0 run on Enaga 1.0.0 too, or on **Enaga 0.6.0**: the same steps with
`enaga-v0.6.0-smpltrek.zip` from
[Enaga's v0.6.0 release](https://github.com/seawaffle/enaga/releases/tag/v0.6.0).
STRATA 0.8.0 needs **Enaga 0.5.0** instead: the same steps with `enaga-v0.5.0-smpltrek.zip`
from [Enaga's v0.5.0 release](https://github.com/seawaffle/enaga/releases/tag/v0.5.0). STRATA 0.5.0 to 0.7.1 need **Enaga 0.4.0**: the same steps with `enaga-v0.4.0-smpltrek.zip`
from [Enaga's v0.4.0 release](https://github.com/seawaffle/enaga/releases/tag/v0.4.0). STRATA 0.4.0 needs **Enaga 0.3.0**: the same steps with `enaga-v0.3.0-smpltrek.zip`
from [Enaga's v0.3.0 release](https://github.com/seawaffle/enaga/releases/tag/v0.3.0).

## Step 2: copy STRATA to the card

1. Download `STRATA-v0.11.0-smpltrek.zip` from
   [STRATA's releases](https://github.com/Devko/STRATA/releases) and unzip it on your computer.
   (Optional: compare its SHA-256 with the `.sha256` file next to it on the release page.)
2. Copy `SD-CARD/ENAGA/APPS/STRATA/APP.ENA` from the zip to the card, at exactly this path:

   ```text
   /ENAGA/APPS/STRATA/APP.ENA
   ```

   Make the folders `ENAGA`, `APPS` and `STRATA` if the card does not have them yet, or copy the
   zip's whole `SD-CARD/ENAGA` folder onto the card's root. When updating, replace the old
   `APP.ENA`.

Once Enaga runs, the Enaga menu's **USB DRIVE** page puts the card on a computer over USB, so the
card can stay in the unit for this step.

## Step 3: switch on and play

1. Switch on. Enaga starts the last app that ran, or the only one installed.
   **F1 (FUNC) + POWER** opens the Enaga menu, which lists the apps and switches between them.
2. A first start opens the factory project: five patterns in bank A (A01 GROOVE, A02 GROOVE+,
   A03 BREAK, A04 PEAK, A05 PAD) at 130 BPM in C minor. Press **PLAY**.
3. In STRATA, hold **FUNC** to see what every key does where you are. **FUNC + HOME**, then
   **OK**, saves the project.
4. With the starter projects on the card: **PROJECT**, then the screen key RIGHT four times
   (PROJECTS), pick one with **A**, and press **OK** twice. Each opens with its arrangement on
   the chain.

The [user manual](MANUAL.md) starts with a first-beat tutorial, and the
[cheatsheet](CHEATSHEET.md) has every control on one page.

## Updating

- **From STRATA 0.9.0 to 0.10.0 (any of them) to 0.11.0:** the Enaga version changes (to 1.0.0),
  so do step 1, then step 2. Nothing in the files changed: projects open in all of them. Enaga
  1.0.0 runs 0.9.0 to 0.10.0 too, so going back is copying the older `APP.ENA` back, with no
  firmware change.
- **From STRATA 0.8.0 or earlier to 0.11.0:** step 1, then step 2. What 0.9.0 changed
  in projects applies, as below.
- **From STRATA 0.9.0 or 0.9.1 to 0.10.0:** the app alone (step 2); Enaga 0.6.0 stays. Nothing
  in the files changed: projects open in all three, and going back is copying the older
  `APP.ENA` back.
- **From STRATA 0.8.0 or earlier to 0.9.0, 0.9.1 or 0.10.0:** the Enaga version changes (to 0.6.0), so do step 1,
  then step 2. Projects open; KICK's knock and the master's loudness are moved on load to stay
  where they were, while HALL, the delay, the chorus, CMP, DRV and SAT sound different by design.
  A project saved by 0.9.0 opens in 0.8.0 with half its knock, a quieter master and without the
  new parameters: the changelog's "Upgrading from 0.8.0" has the details. To go back to 0.8.0,
  install Enaga 0.5.0 again with it: 0.9.0 does not run on 0.5.0.
- **From STRATA 0.5.0 to 0.7.1 (any of them) to 0.8.0:** the Enaga version changes (to 0.5.0), so do step 1,
  then step 2. Nothing in the files changed since 0.7.0. To go back to 0.7.1, install Enaga 0.4.0
  again with it: 0.8.0 does not run on 0.4.0.
- **From STRATA 0.7.0 to 0.7.1:** step 2 only, since both run on Enaga 0.4.0. Nothing in the
  files changed, so projects open and sound the same in either.
- **From STRATA 0.6.0 to 0.7.0:** step 2 only, since both run on Enaga 0.4.0. Your projects open
  and sound as they did; a project saved by 0.7.0 opens in 0.6.0 without the new mixer stages and
  sound pages, and saving it there drops them: the changelog's "Upgrading from 0.6.0" has the
  details.
- **From STRATA 0.5.0 to 0.6.0:** step 2 only, since both run on Enaga 0.4.0. Some gestures
  moved (FUNC + VALUE is VariSpeed, FUNC + the screen keys TRANSPOSE, and four FUNC menu rows
  went to GRID's track menu): the changelog's "Upgrading from 0.5.0" lists them.
- **From STRATA 0.4.0 or earlier to 0.5.0 or later:** the Enaga version changes (to 0.4.0), so do
  step 1, then step 2. The changelog's "Upgrading from 0.4.0" says what sounds different, and
  that **a project saved by 0.5.0 or later plays its LFOs wrong on 0.4.0**: keep a copy of
  `/ENAGA/DATA/STRATA/` before you update if you may go back.
- **Between releases on the same Enaga version** (see the table above): step 2 only.

Your projects stay on the card. Before 1.0 a release may change the project format; the
[changelog](../CHANGELOG.md) says when older projects play differently. Keep a copy of
`/ENAGA/DATA/STRATA/` on your computer before an update, so you can go back to the older build
with your projects as they were.

## Where STRATA keeps its files

Projects, the autosave and the kit library live on the SD card under `/ENAGA/DATA/STRATA/`, and
resampled takes and JAM REC recordings go to `/RECORD`. Samples come from `/SAMPLES` (the starter sample pack is in
`/SAMPLES/STRATA`), and the sample browser also reads
the stock SmplTrek folders. [MANUAL.md](MANUAL.md), "On the card", has the full layout.

## Going back

Install an official SmplTrek system update the same way as step 1 (its `SmplTrek.bin` on the
card's root, HOME held at power-on, SYSTEM UPDATE). Neither Enaga nor STRATA writes the SPI
flash or touches the bootloader, so that restores the unit completely, and you can install
STRATA again later the same way. Projects stay on the card
under `/ENAGA/DATA/`.
