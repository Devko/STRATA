#!/usr/bin/env python3
"""Which emulator scenarios a change needs: the fast per-PR set behind `tools/scenarios.sh --changed`.

    python3 -B tools/scenario_pick.py [--why] FILE...     the scenario names, one a line
    git diff --name-only origin/main... | python3 -B tools/scenario_pick.py --why -

A full pass is 94 scenarios, 6 to 45 minutes a compiler on Roland's PC, from -j 8 down to -j 2
with one emulator slot (docs/SCENARIO_LOG.md); with several threads at once it was most of the
working day (2026-11-28). Most changes touch
one feature, so a PR runs the scenarios that feature can break plus a smoke set, and the full
pass runs after a batch of merges, before a card and before a release (docs/SCENARIO_LOG.md).

The rules, in order (the first that matches a file decides for it):

  1. Prose (*.md anywhere but tests/ and tools/, docs/, web/, content/) needs no scenario.
  2. Anything every scenario stands on -- third_party/, tools/env.sh, tools/build.sh,
     tools/enaga_cached.py, tools/emu_drive.py, tools/scenarios.sh, this file -- needs ALL.
  3. tests/scenario_<name>.sh needs <name>.
  4. A source in core/, dsp/ or app/ needs every scenario that is named after its stem, whose
     script names its path, or whose header comment (what the scenario says it covers) names its
     stem as a word: dsp/grain.cpp -> "grain", app/ui_trackmenu.hpp -> "trackmenu",
     dsp/valoops.ti.c -> "va". A stem that more than WORD_CAP headers name is a plain word there
     ("app", "track", "screen", "factory", "edit"), not a reference to the file, so it picks by
     name and path only. A dsp/ source, a *.ti.c loop or the mixer also needs LOAD (the
     scenarios that read the worst peaks), since any of them can move a load figure.
  5. Any other source in core/, dsp/ or app/, and host/, tests/ or tools/ code, needs only SMOKE.

SMOKE runs whenever any code changed: the app boots and the transport runs (m0), the factory
beat's load (factory), the worst load (genload) and every live screen drawing on the C674x
(visuals). Unknown paths fall to rule 5. The selection only ever adds scenarios to SMOKE.

Rule 4 once matched the stem anywhere in a script, and every script says "app is running" and
most name a track, a screen or the factory beat: app/app.hpp picked all 94, and six of eleven PRs
from 2026-12-06 to 12-09 ran (nearly) the full pass as their --changed set (#349, #352 and #358
96 each). With the header and the cap those PRs pick 26-41; the full pass after a batch of
merges is what catches a scenario that covers a file without saying so.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SMOKE = ["m0", "factory", "genload", "visuals"]
LOAD = ["genload", "energy", "ambient", "fm", "grain", "wave"]
EVERYTHING = ("third_party/", "tools/env.sh", "tools/build.sh", "tools/enaga_cached.py",
              "tools/emu_drive.py", "tools/scenarios.sh", "tools/scenario_pick.py",
              "tools/menu_rows.py")
LOAD_SOURCES = ("dsp/", "app/engine.cpp", "app/engine.hpp")   # the mixer is dsp/buses.hpp
WORD_CAP = 12      # a stem more headers than this name is a plain word in them (rule 4)


def scenarios():
    return sorted(p.name[len("scenario_"):-3] for p in (ROOT / "tests").glob("scenario_*.sh"))


def is_prose(path):
    if path.startswith(("tests/", "tools/", "core/", "dsp/", "app/", "host/", ".github/")):
        return False
    return path.endswith(".md") or path.startswith(("docs/", "web/", "content/"))


def stem(path):
    name = path.rsplit("/", 1)[-1]
    for suffix in (".ti.c", ".cpp", ".hpp", ".c", ".h", ".inc"):
        if name.endswith(suffix):
            name = name[: -len(suffix)]
            break
    if name.startswith("ui_"):
        name = name[3:]
    if name.endswith("loops") and len(name) > len("loops"):
        name = name[: -len("loops")]
    return name


def header(text):
    """The comment block at the top of a scenario script: what it says it covers."""
    lines = []
    for line in text.splitlines()[1:]:          # past the #! line
        if line.startswith("#"):
            lines.append(line)
        elif line.strip():
            break
    return "\n".join(lines)


def pick(files):
    """{scenario: reason}, or None for every scenario; {} when nothing needs one."""
    names = scenarios()
    texts = {n: (ROOT / "tests" / f"scenario_{n}.sh").read_text(errors="replace") for n in names}
    heads = {n: header(t) for n, t in texts.items()}
    chosen = {}
    code = False

    def add(name, why):
        if name in texts:
            chosen.setdefault(name, why)

    for f in files:
        f = f.strip().replace("\\", "/")
        if not f or is_prose(f):
            continue
        code = True
        if f.startswith(EVERYTHING):
            return None
        m = re.fullmatch(r"tests/scenario_([a-z0-9_]+)\.sh", f)
        if m:
            add(m.group(1), "changed")
            continue
        if f.startswith(("core/", "dsp/", "app/")):
            s = stem(f)
            for n in names:
                if n == s or f in texts[n]:
                    add(n, f"names {f}")
            if len(s) >= 3:
                word = re.compile(r"\b" + re.escape(s) + r"\b", re.I)
                hits = [n for n in names if word.search(heads[n])]
                if len(hits) <= WORD_CAP:
                    for n in hits:
                        add(n, f"names {f}")
            if f.startswith(LOAD_SOURCES) or f.endswith(".ti.c"):
                for n in LOAD:
                    add(n, f"load ({f})")
    if not code:
        return {}
    for n in SMOKE:
        add(n, "smoke")
    return chosen


def main(argv):
    why = "--why" in argv
    args = [a for a in argv if a != "--why"]
    files = sys.stdin.read().split() if args == ["-"] else args
    chosen = pick(files)
    if chosen is None:
        for n in scenarios():
            print(f"{n}  (all: a shared harness or build file changed)" if why else n)
        return 0
    for n in sorted(chosen):
        print(f"{n}  ({chosen[n]})" if why else n)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
