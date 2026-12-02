#!/usr/bin/env python3
"""Each scenario's peak load against its baseline: a rise of more than a point fails the run.

The emulator counts guest cycles, so a scenario reads the same peak on every run of the same
build: a figure that moves is a change in the code, not noise. Every scenario used to fail on load
only at 60%, so a change that cost five points in one scenario passed unless it crossed the line.
tests/load_baselines.txt keeps each scenario's last accepted peak, one column a compiler, and
tools/scenarios.sh compares every run with it:

    tools/scenarios.sh --changed                     fails if a figure rose more than 1 point
    tools/scenarios.sh --accept                      takes the last run's figures as baselines
    tools/scenarios.sh --update-baselines --changed  runs, then takes this run's figures
    STRATA_LOAD_TOLERANCE=0.5 tools/scenarios.sh m3  a tighter line for one run

A deliberate rise (a new stage, a voice that costs more) updates the baselines in the same PR, so
the review sees the cost in the diff. A fall of more than the tolerance is reported but passes;
update the baselines then too, or the next change can spend the gain without anyone seeing it.

    python3 -B tools/load_baseline.py check  LABEL RESULTS    LABEL: cl6x or gcc-only
    python3 -B tools/load_baseline.py update LABEL RESULTS    RESULTS: "name percent" a line

Called by tools/scenarios.sh; tests/test_scenario_tools.py tests it.
"""
import os
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BASELINES = ROOT / "tests" / "load_baselines.txt"
LABELS = ("cl6x", "gcc-only")
TOLERANCE = 1.0
HEADER = """\
# Each emulator scenario's accepted peak load, in percent of a 64-frame block, one column a
# compiler (the emulator counts guest cycles, so a build reads the same figure on every run).
# tools/scenarios.sh fails a scenario whose peak rises more than 1 point over its figure here
# (STRATA_LOAD_TOLERANCE). Written by `tools/scenarios.sh --update-baselines`, not by hand:
# tools/load_baseline.py has the rules. '-' is a figure not taken yet.
"""


def read(path=BASELINES):
    """{scenario: {label: percent}} from the baselines file; a missing file is empty."""
    table = {}
    if not path.exists():
        return table
    for line in path.read_text(encoding="utf-8").splitlines():
        fields = line.split()
        if not fields or fields[0].startswith("#") or fields[0] == "scenario":
            continue
        row = table.setdefault(fields[0], {})
        for label, value in zip(LABELS, fields[1:]):
            if value != "-":
                row[label] = float(value)
    return table


def write(table, path=BASELINES):
    width = max([len("scenario")] + [len(name) for name in table])
    lines = [HEADER.rstrip("\n"), f"{'scenario':<{width}}  {'cl6x':>8}  {'gcc-only':>8}"]
    for name in sorted(table):
        cells = [f"{table[name][label]:.2f}" if label in table[name] else "-" for label in LABELS]
        lines.append(f"{name:<{width}}  {cells[0]:>8}  {cells[1]:>8}")
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def read_results(path):
    """{scenario: percent} from tools/scenarios.sh's results: "name percent" a line."""
    results = {}
    for line in Path(path).read_text(encoding="utf-8").splitlines():
        fields = line.split()
        if len(fields) == 2:
            results[fields[0]] = float(fields[1])
    return results


def tolerance():
    try:
        return float(os.environ.get("STRATA_LOAD_TOLERANCE", TOLERANCE))
    except ValueError:
        sys.exit("load_baseline: STRATA_LOAD_TOLERANCE is not a number")


def check(label, results, table, limit):
    """The report's lines, and the scenarios that rose more than `limit` points."""
    lines, rose = [], []
    within = 0
    for name in sorted(results):
        now, was = results[name], table.get(name, {}).get(label)
        if was is None:
            lines.append(f"  new   {name:<12} {now:6.2f}%  (no {label} baseline yet)")
            continue
        delta = round(now - was, 2)   # figures have two decimals; no float residue at the line
        if delta > limit:
            lines.append(f"  ROSE  {name:<12} {now:6.2f}%  was {was:.2f}%, {delta:+.2f} points")
            rose.append(name)
        elif delta < -limit:
            lines.append(f"  fell  {name:<12} {now:6.2f}%  was {was:.2f}%, {delta:+.2f} points")
        else:
            within += 1
    lines.append(f"  {within} of {len(results)} within {limit:g} point(s) of their baseline")
    return lines, rose


def update(label, results, table, known):
    """The table with this run's figures under `label`, and rows for scenarios gone dropped."""
    changed = []
    for name, now in results.items():
        was = table.setdefault(name, {}).get(label)
        if was is None or abs(was - now) >= 0.005:
            changed.append((name, was, now))
        table[name][label] = now
    for name in [n for n in table if known is not None and n not in known]:
        del table[name]
        changed.append((name, None, None))
    return changed


def scenario_names():
    return {p.name[len("scenario_"):-3] for p in (ROOT / "tests").glob("scenario_*.sh")}


def main(argv):
    if len(argv) != 3 or argv[0] not in ("check", "update") or argv[1] not in LABELS:
        sys.exit("usage: tools/load_baseline.py check|update cl6x|gcc-only RESULTS")
    command, label, results = argv[0], argv[1], read_results(argv[2])
    table = read()
    rel = BASELINES.relative_to(ROOT)
    if command == "check":
        limit = tolerance()
        lines, rose = check(label, results, table, limit)
        print(f"load against {rel} ({label}):")
        print("\n".join(lines))
        if rose:
            print("  a deliberate rise: tools/scenarios.sh --accept takes this run's figures")
        elif any(line.startswith(("  new", "  fell")) for line in lines):
            print("  to keep these figures: tools/scenarios.sh --accept")
        return 1 if rose else 0
    changed = update(label, results, table, scenario_names())
    write(table)
    print(f"{rel} ({label}): {len(changed)} figure(s) changed")
    for name, was, now in changed:
        if now is None:
            print(f"  {name:<12} removed (no tests/scenario_{name}.sh)")
        else:
            print(f"  {name:<12} {'-' if was is None else f'{was:.2f}%'} -> {now:.2f}%")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
