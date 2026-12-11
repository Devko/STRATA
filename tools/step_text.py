#!/usr/bin/env python3
"""Writes tools/step_text.txt: the code a bar's first step runs that the hot list does not hold,
grouped by machine.

    python3 -B tools/step_text.py RUN.pickle... [-o tools/step_text.txt]

The runs are tools/unit_demo.py song plans saved with --rows-at at bar starts, on a build without a
step list (STRATA_STEP_TEXT=off), so their misses are the step's own:

    STRATA_STEP_TEXT=off tools/unit_predict.sh --demo --plan song --project DIR --bars 7 \\
        --bar-cycles C --rows-at 2 ... --rows-at 7 --save RUN.pickle

Every function that took an L2 code miss in those blocks and is not in tools/hot_text.txt goes in
the list, under the group of the machine whose code it is (GROUPS: by its name), or under
[engine], the code every project runs. tools/enaga_cached.py links each group together between
strata_step_<group>_begin and strata_step_<group>_end; the engine reads the groups its tracks'
machines need into L2 over the blocks before each bar (app/stepwarm.hpp). A function in no
run is linked where Enaga would link it: measure a project with that machine to add it.

Runs read the symbols of the build they ran (the pickle's "symbols"; an older pickle's app_elf,
which the next build overwrites).
"""
import argparse
import bisect
import pickle
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "third_party" / "enaga" / "tools"))

# Group order is link order. app/stepwarm.hpp's StepWarm::Group and Engine::step_warm_groups()
# name the same groups, by the same index.
GROUPS = [
    ("engine", None),
    ("kick", r"\bKick::|strata_kick_"),
    ("snare", r"\bSnare::|strata_snare_"),
    ("hat", r"\bHat::|strata_hat_"),
    ("perc", r"\bPerc::|strata_perc_"),
    ("sample", r"\bSampler::(?!on_bar|BarClock)|strata_sample_"),
    ("grain", r"\bGranular::|strata_grain_"),
    ("va", r"\bVa(Settings|Voice|Mono|Poly)\b|strata_va_|strata_wave_|\bWaveLibrary::"),
    ("fm", r"\bFm(Poly|Voice|Settings)\b|PolyPool<strata::FmPoly|strata_fm_"),
]


def nm_symbols(elf):
    """[(address, size, mangled, demangled)] of the ELF's functions."""
    import paths
    nm = paths.tool("nm")
    plain = subprocess.run([str(nm), "-S", str(elf)], capture_output=True, text=True, check=True).stdout
    nice = subprocess.run([str(nm), "-S", "-C", str(elf)], capture_output=True, text=True, check=True).stdout
    out = []
    for a, b in zip(plain.splitlines(), nice.splitlines()):
        fa, fb = a.split(None, 3), b.split(None, 3)
        if len(fa) == 4 and fa[2].lower() in "tw":
            out.append((int(fa[0], 16), int(fa[1], 16), fa[3], fb[3]))
    return sorted(out)


def group_of(name):
    for group, pattern in GROUPS[1:]:
        if re.search(pattern, name):
            return group
    return "engine"


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("runs", nargs="+", type=Path)
    ap.add_argument("-o", "--output", type=Path, default=ROOT / "tools" / "step_text.txt")
    ap.add_argument("--min", type=int, default=2, help="fewest misses over all runs to list a function")
    args = ap.parse_args(argv)

    hot = {l.split("@")[0].strip() for l in (ROOT / "tools" / "hot_text.txt").read_text().splitlines()
           if l.strip() and not l.startswith("#")}
    misses, size, nice = {}, {}, {}
    for run in args.runs:
        state = pickle.load(open(run, "rb"))
        syms = state.get("symbols") or nm_symbols(state["app_elf"])
        starts = [s[0] for s in syms]
        for _, diff in state["rows"]:
            for pc, row in diff.items():
                i = bisect.bisect_right(starts, pc) - 1
                if i < 0 or pc >= syms[i][0] + syms[i][1] or not row["l2_code_misses"]:
                    continue
                _, n, name, pretty = syms[i]
                if name in hot:
                    continue
                misses[name] = misses.get(name, 0) + row["l2_code_misses"]
                size[name], nice[name] = n, pretty
    by_group = {g: [] for g, _ in GROUPS}
    for name in sorted(misses, key=lambda n: (-misses[n], n)):
        if misses[name] >= args.min:
            by_group[group_of(nice[name])].append(name)
    total = sum(size[n] for names in by_group.values() for n in names)
    lines = ["# The code a bar's first step runs that tools/hot_text.txt does not hold, by machine group",
             "# (tools/step_text.py): app/stepwarm.hpp reads a project's groups into L2 before each bar.",
             f"# {sum(map(len, by_group.values()))} functions, {total} bytes in a GCC build, "
             f"from {len(args.runs)} runs."]
    for group, names in by_group.items():
        lines.append(f"[{group}]  # {sum(size[n] for n in names)} bytes")
        lines += names
    args.output.write_text("\n".join(lines) + "\n")
    for group, names in by_group.items():
        print(f"{group:8s} {len(names):3d} functions {sum(size[n] for n in names):7d} bytes")


if __name__ == "__main__":
    sys.exit(main())
