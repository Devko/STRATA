#!/usr/bin/env python3
"""The whole engine through a model of the SmplTrek's data caches: which functions go to DDR.

The emulator has no caches (docs/BUDGET.md), so a buffer layout that thrashes them costs nothing
there and a lot on the unit. This runs host/cacheprobe.cpp (the engine, with Enaga's heap layout)
under Valgrind's cachegrind, with L1D 32 KiB 2-way 64-byte lines and L2 256 KiB 4-way 128-byte
lines as Enaga sets them up, and prints each function's L2 misses a frame: each one a DDR round
trip on the unit. A run at 2 bars is subtracted from one at 6, so init's misses drop out.

    python3 tools/cache_probe.py                 # the default scenarios, top 8 functions each
    python3 tools/cache_probe.py --top 15 --jobs 2
    python3 tools/cache_probe.py --scenario 4,1,1   # SLOT,AMBIENT,STRESS (host/cacheprobe.cpp)
    python3 tools/cache_probe.py --fail-above 2     # CI: exit 1 if any function passes 2 a frame

Needs valgrind (the cloud sessions have it). Not cycle-accurate: cachegrind allocates L1D on a
write where the C674x does not, and it counts no write-backs, so read it as where the misses are
and roughly how many. HALL's lines 64 KiB apart (before #327) show as 8.6 misses a frame in
strata_hall_passes, as tools/cache_model.py finds; a function streaming a ring shows well under 1.

CI runs it with --fail-above 2 (.github/workflows/ci.yml, "Cache probe"): after #327 no function
passes 0.9 a frame in any default scenario (2026-12-02), and HALL's old layout read 8.6, so a
layout that sets a function thrashing again fails the PR, which the emulator cannot see.
"""
import argparse
import collections
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GEOMETRY = ["--I1=32768,1,32", "--D1=32768,2,64", "--LL=262144,4,128"]
# SLOT (factory pattern 1-5), AMBIENT (LONG + HALL), STRESS (poly machines, WID CHO SLP on all).
DEFAULT = [(1, 0, 0), (1, 1, 0), (4, 0, 1), (4, 1, 1)]
SHORT, LONG = 2, 6


def build_dir():
    base = os.environ.get("ENAGA_BUILD")
    return os.path.join(base, "host") if base else os.path.join(ROOT, "build", "host")


def run(binary, scenario, bars, out_dir):
    slot, ambient, stress = scenario
    out = os.path.join(out_dir, f"cg_{slot}_{ambient}_{stress}_{bars}.out")
    result = subprocess.run(
        ["valgrind", "--tool=cachegrind", "--cache-sim=yes", *GEOMETRY,
         f"--cachegrind-out-file={out}", binary, str(slot), str(ambient), str(bars), str(stress)],
        capture_output=True, text=True)
    if result.returncode != 0:
        sys.exit(f"cache_probe: {binary} failed:\n{result.stderr[-2000:]}")
    frames = int(result.stdout.split()[1])
    return load(out), frames


def load(path):
    """Per-function event counts from a cachegrind output file."""
    events, fn = None, None
    totals = collections.defaultdict(collections.Counter)
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            if line.startswith("events:"):
                events = line.split()[1:]
            elif line.startswith("fn="):
                fn = line[3:].strip()
            elif fn and line[:1].isdigit():
                for event, value in zip(events, line.split()[1:]):
                    totals[fn][event] += int(value)
    return totals


def describe(scenario):
    slot, ambient, stress = scenario
    sends = "LONG + HALL" if ambient else "classic sends"
    return f"A{slot:02d}, {sends}{', stress' if stress else ''}"


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--scenario", action="append", default=[],
                        help="SLOT,AMBIENT,STRESS; repeat for more (default: four)")
    parser.add_argument("--top", type=int, default=8, help="functions to list a scenario")
    parser.add_argument("--jobs", type=int, default=2, help="valgrind runs at once")
    parser.add_argument("--fail-above", type=float, metavar="MISSES",
                        help="exit 1 if any function takes more L2 misses a frame than this")
    args = parser.parse_args()
    scenarios = [tuple(int(x) for x in s.split(",")) for s in args.scenario] or DEFAULT

    if subprocess.run(["valgrind", "--version"], capture_output=True).returncode != 0:
        sys.exit("cache_probe: valgrind is not installed")
    subprocess.run(["make", "-C", os.path.join(ROOT, "host"), "cacheprobe", "-j", str(args.jobs)],
                   check=True, stdout=subprocess.DEVNULL)
    binary = os.path.join(build_dir(), "strata-cacheprobe")

    over = []
    with tempfile.TemporaryDirectory() as tmp, ThreadPoolExecutor(args.jobs) as pool:
        jobs = {(s, bars): pool.submit(run, binary, s, bars, tmp)
                for s in scenarios for bars in (SHORT, LONG)}
        for s in scenarios:
            short, short_frames = jobs[(s, SHORT)].result()
            long_, long_frames = jobs[(s, LONG)].result()
            frames = long_frames - short_frames

            def per_frame(fn, event):
                return (long_[fn][event] - short.get(fn, {}).get(event, 0)) / frames

            rows = []
            for fn in long_:
                reads, writes = per_frame(fn, "DLmr"), per_frame(fn, "DLmw")
                rows.append((reads + writes, reads, writes, per_frame(fn, "D1mr"), fn))
            rows.sort(reverse=True)
            print(f"{describe(s)}: L2 misses {sum(r[0] for r in rows):.2f} a frame, "
                  f"L1D read misses {sum(r[3] for r in rows):.2f}")
            for total, reads, writes, l1, fn in rows[:args.top]:
                print(f"  {total:6.3f}  (read {reads:5.3f}  write {writes:5.3f}  L1D {l1:5.2f})  "
                      f"{fn[:72]}")
            print()
            if args.fail_above is not None:
                over += [(describe(s), total, fn) for total, *_, fn in rows if total > args.fail_above]

    if args.fail_above is not None:
        if not over:
            print(f"ok: no function takes more than {args.fail_above:g} L2 misses a frame")
            return 0
        print(f"FAIL: more than {args.fail_above:g} L2 misses a frame, each a DDR round trip on the "
              "unit (a buffer layout thrashing a cache set? docs/BUDGET.md, tools/cache_model.py):")
        for where, total, fn in over:
            print(f"  {total:6.3f}  {fn[:60]}  ({where})")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
