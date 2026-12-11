# Releasing STRATA

A release is a zip for the SD card, made from the card that passed the unit test, and a GitHub
pre-release that carries it. **The zip holds STRATA only, never Enaga's firmware:** users install
Enaga from Enaga's own release, which the zip's README.txt and the release notes link. We do not
redistribute someone else's firmware, users get it from its authors rather than trusting our copy,
and a problem with the firmware file stays with its source. Nothing is published until the unit test passes and Roland says go.
Publishing is one command, `tools/publish_release.sh`, and it refuses rather than guesses.

## Before: the card is what ships

- [ ] The card was built from `main` as it is now (`tools/build.sh`, no `--name`) and the
      walkthrough at the top of `docs/UNIT_CHECKLIST.md` passed on it.
- [ ] The unit ran Enaga's own release **of the pinned version** for the test (v0.5.0 since
      2026-12-04: `enaga-v0.5.0-smpltrek.zip`,
      <https://github.com/seawaffle/enaga/releases/tag/v0.5.0>), not a local firmware build.
      Leave the `SmplTrek.bin` you installed from on the card: the script then checks it is
      Enaga's file, and leaves it out of the zip either way.
- [ ] The release notes (`docs/release/vX.Y.Z.md`) name the Enaga version, link its release,
      and say the zip does not include it. If the Enaga version changed since the last release,
      they say so, since updating then needs step 1 of docs/INSTALL.md again. (v0.1.0 to v0.3.1
      bundled Enaga 0.2.0's `SmplTrek.bin`; their notes on GitHub describe that.) Start from the last
      release's notes: `docs/release/` keeps only the latest, and every earlier one is on its
      GitHub release page.
- [ ] `docs/INSTALL.md`'s table "Which Enaga goes with which STRATA" lists the release (the
      script refuses otherwise). The rest of the release's names it writes itself (step 4).
- [ ] The notes' install section starts with the card builder,
      [strata.einblick.dev](https://strata.einblick.dev), as the easy way, before the steps by
      hand.
- [ ] If the `APP.ENA` was built with cl6x: read the licence text in
      `~/ti/ti-cgt-c6000_8.5.0.LTS` (a `LICENSE`, `*manifest*` or `license` directory) for a
      condition on distributing the compiler's **output**, and record what it says in
      `docs/BUDGET.md`, "The cl6x licence question, examined". If it attaches one, stop and ask.
      If in doubt, release a GCC-only build (`ENAGA_TI_CGT=none tools/build.sh`) instead.
- [ ] `gh` is logged in (`gh auth status`). On Roland's PC that is Windows' `gh.exe`: WSL has
      no `gh` and no GitHub credentials, and the script uses Windows' `git.exe` and `gh.exe` on
      its own there (below).

## Publish: one command

In WSL, from a clean checkout of `main`. On Roland's PC that is the release thread's own
worktree, never `D:\DEV\STRATA` (other threads share it): from Git Bash,

```sh
git -C /d/DEV/STRATA fetch origin main
git -C /d/DEV/STRATA worktree add --detach /d/DEV/STRATA-wt/rel-vX.Y.Z origin/main
git -C /d/DEV/STRATA-wt/rel-vX.Y.Z submodule update --init
```

then run the script from that folder in WSL (`cd /mnt/d/DEV/STRATA-wt/rel-vX.Y.Z`) with its
own `ENAGA_BUILD`. WSL's git cannot read a worktree made by Windows git, so when the folder's
`.git` names a Windows path the script runs Windows' `git.exe` and `gh.exe` itself, through WSL;
the build stays in WSL. `STRATA_GIT` and `STRATA_GH` override that. Then:

```sh
tools/publish_release.sh v0.1.0 --build gcc --max-a01 30.1 --max-a04 41.7 --dry-run   # read it first
tools/publish_release.sh v0.1.0 --build gcc --max-a01 30.1 --max-a04 41.7             # publish
```

To list the release on [Enaga's Apps page](https://seawaffle.github.io/enaga/apps/), add
`--latest` (below, "Enaga's Apps page").

Without the clean A01 and A04 readings, `--unit-load "One sentence."` puts your own sentence about the
unit's load in their place.

`--build` says which compiler built the card (`gcc`, or `cl6x` together with
`--ti-licence-read`), and the two figures are the MAX readings on A01 and A04 from the
walkthrough. `--draft` creates the GitHub release as a draft to look at before pressing Publish.
`--latest` makes it a full release that GitHub marks
Latest instead of a pre-release, which is what lists it on Enaga's Apps page.
`--card DIR` takes a card folder other than `build/card`, and `--date` overrides today's date.

What it does, refusing at the first thing that is wrong:

1. The tree is clean, HEAD is `origin/main`, and neither the tag nor the release exists.
2. It rebuilds `APP.ENA` from HEAD with the same compiler and compares it byte for byte with the
   card's, so the release is the code it is tagged as. (`--skip-build-check` only if the card was
   deliberately built elsewhere.)
3. It downloads Enaga's SmplTrek zip of the pinned version with `gh`, so the link users follow
   works, and, when the card still has a `SmplTrek.bin`, checks it is the file in that zip, byte
   for byte. (`--skip-enaga-check` only when GitHub is unreachable; open the release page and
   compare SHA-256 by hand then.)
4. It fills the `{{FIELDS}}` in `CHANGELOG.md` and `docs/release/v0.1.0.md` (date, build, MAX
   readings, the zip's SHA-256), runs `tests/test_package_release.py`, and builds the zip with
   `tools/package_release.py`, which also writes `STRATA.ENA` for Enaga's Apps page after checking
   `enaga-app.json` and the app with Enaga's own checker. Then `tools/release_docs.py` pins the release in the card
   builder's `web/public/compat.json` (its zip's SHA-256, date and Enaga; a new Enaga version
   with its zip's and LICENSE's SHA-256, fetched with `gh`), writes it into the README's status
   line (under the `release-status` marker), and moves the zip's name in the README and
   `docs/INSTALL.md` to it; the card builder's tests run on the result where `node` exists.
   `--dry-run` prints the release text and those changes here and stops, leaving the tree as it
   was.
5. It commits the filled notes and those files on `release/v0.1.0`, tags that commit `v0.1.0`,
   pushes both, creates the GitHub pre-release "STRATA 0.1.0" (a full release with `--latest`)
   with the zip, its `.sha256` and `STRATA.ENA`, and opens a PR that brings them into `main`.

## After

- [ ] Merge the release PR. A tag is never moved or released again: a fix after a release is
      the next version.
- [ ] If the release changes the install steps or the Enaga version, update the README's "Try it"
      and `docs/INSTALL.md` by hand: the script moves only the zip's name and the status line.
- [ ] Check that [strata.einblick.dev](https://strata.einblick.dev) offers the release (within
      ten minutes). The card builder reads releases from GitHub, and the Enaga version from a
      comment the script adds to the release body, `<!-- strata-card: {"enaga":"X.Y.Z"} -->`. A
      release made by hand needs that line too ([web/README.md](../../web/README.md)).
- [ ] Once the release PR is merged, Roland deploys the card builder from an up-to-date `main`
      (`cd web && npx wrangler pages deploy --branch main`), so the site's `compat.json` pins
      the release. Without a `GITHUB_TOKEN` on the site, GitHub's API often refuses it (the rate
      limit of Cloudflare's shared IPs), and the site then offers only what `compat.json` pins:
      that is why 0.5.0 was missing on its release day.
- [ ] Optional, and worth it: download the zip from the release page, unzip it onto a freshly
      formatted card, install, and play A01.

## Enaga's Apps page

[Enaga's Apps page](https://seawaffle.github.io/enaga/apps/) lists apps from public GitHub
repositories and lets users **Try it** (the app runs from the unit's memory, nothing written to
the card) or **Install** it, from Chrome or Edge over USB. Nobody at Enaga reviews or builds the
apps: every six hours the page reads each repository with the topic `enaga-app`
(third_party/enaga/website/docs/developers/publishing.md). For STRATA:

- `enaga-app.json` at the top of the repository describes the app: folder and name `STRATA`, kind
  `instrument`, a summary, a description, `docs/screens/grid.png` as the thumbnail and `"files"`,
  the sample pack's packs (below). Its `"enaga"` is the pinned release
  (`tools/enaga_check.sh` fails otherwise) and moves with the pin.
- **The page reads only the release GitHub marks Latest: never a pre-release or a draft.** A
  pre-release, the default, stays off the page; `--latest` lists the release. The page reads
  `enaga-app.json` as it is at that release's tag, so a change to it shows from the next release.
- Each release carries `STRATA.ENA`, the card's `APP.ENA` under the name the page looks for:
  STRATA's own build, cl6x or GCC-only as `--build` says. Enaga's template workflow, which builds a
  GCC-only app on GitHub, is not used. `STRATA.ENA` is the app alone, never firmware.
- `"files"` lists the sample pack as two packs (`tools/sample_pack.py`, from the card builder's
  `web/public/starter/samples.zip`), which **Install** writes to `/ENAGA/DATA/STRATA/PACKS/` and
  ADD SAMPLES copies into `/SAMPLES/STRATA`. `tools/publish_release.sh` builds them in step 4,
  checks them against `enaga-app.json` and the table in the app, and attaches them: the page
  skips a release that lacks one. Their names carry a hash of the samples, because Install never
  overwrites a file already on the card; after the samples change, run
  `python3 tools/sample_pack.py` and commit `core/samplepackdata.cpp` and `enaga-app.json` (CI
  fails until then).
- **Try it** was checked in the emulator on 2026-12-04 (Enaga 0.5.0, GCC build, sent over the
  debug port as the page sends it): STRATA starts from RAM with an empty card and with no card,
  draws GRID and plays the factory beat on PLAY with no overrun. An app run from RAM has no
  folder, so Enaga gives it `/ENAGA/DATA/APP` as its data folder: STRATA autosaves there, and an
  installed STRATA's projects in `/ENAGA/DATA/STRATA` do not show. The description says so.
- **The topic is Roland's to set, once:** on <https://github.com/Devko/STRATA>, the gear beside
  **About**, then add `enaga-app` under **Topics**.
- An app that doesn't pass the page's checks isn't listed; the reason is under `skipped` in
  <https://seawaffle.github.io/enaga/apps/builds/index.json>. Check there after the first listed
  release.

## The pieces, for doing a step by hand

- `tools/package_release.py vX.Y.Z [--card DIR] [--out DIR] [--draft]` builds the zip alone. It
  takes only `ENAGA/APPS/STRATA/APP.ENA` from the card and lists everything else, `SmplTrek.bin`
  included, as left out. It refuses an `APP.ENA` not named STRATA or built for another ABI, a
  changelog with unfilled fields unless `--draft`, and, reading the finished zip back, any zip
  with a `.bin` in it.
- `docs/release/README.txt` is the README inside the zip; `docs/release/vX.Y.Z.md` is the release
  body (everything below its `---` line).

## Rules that do not change

- Never put firmware in a zip: not Enaga's `SmplTrek.bin`, and never an official Sonicware update
  file. The packaging script takes only `APP.ENA` and refuses a zip with a `.bin` in it.
- The Enaga version the README.txt and the notes link is the pinned one. Moving it follows `docs/HANDOFF.md`, "Moving the
  Enaga pin", and the README.txt, the notes and this file move with it.
