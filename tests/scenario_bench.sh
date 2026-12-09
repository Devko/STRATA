#!/usr/bin/env bash
# BENCH (SETUP, OK twice; core/bench.hpp, app/ui_bench.hpp) in the emulator: the run the unit
# makes, so the two BENCH.TXT files divide case by case into the emulator-to-unit ratio.
#
#   PROJECT, SEL> x3                      -> SETUP
#   turn D -7                             -> "BENCH 1 BAR" (the unit's default is 8; one bar a
#                                            case keeps this scenario near stack's length)
#   OK, OK                                -> "BENCH STARTED": an autosave, then each case from a
#                                            fresh factory project, one bar unmeasured, then the
#                                            measured bars
#   ...                                   -> "bench A01 <peak> <mean> <p99> g<guard> o<overruns>"
#                                            per case,
#                                            then "BENCH DONE" once the project is back
#
# Checks: every case is logged with figures that make sense (mean <= p99 <= peak, under 100%),
# nothing was skipped, the app is still running and no save went to PROJECT/ during the run.
# The full-length run for a ratio: `tests/scenario_bench.sh --bars 8` (about 4 G cycles a case).
#
# Keys (third_party/enaga/include/enaga/abi.h): PROJECT (F3) 20, SEL> 9, OK 23. Encoder D is 3.
set -euo pipefail

cd "$(dirname "$0")/.."
# shellcheck source=tools/env.sh
source tools/env.sh

# For tools/scenarios.sh's longest-first order: boot, the autosave and five cases of two bars.
CYCLES=8500000000
export CYCLES
BARS=1
while [ $# -gt 0 ]; do
    case "$1" in
        --bars) BARS="$2"; shift 2 ;;
        *) echo "error: unknown argument: $1" >&2; exit 2 ;;
    esac
done
export BARS

if [ ! -f "$ENAGA_EMULATOR/cpu.py" ]; then
    echo "SKIP: no emulator at $ENAGA_EMULATOR" >&2
    exit 0
fi

strata_require_toolchain
strata_link_emulator_toolchain
tools/build.sh > /dev/null

STAGE="$ENAGA_BUILD/stage/STRATA"
mkdir -p "$ENAGA_BUILD"
LOG="$ENAGA_BUILD/scenario_bench.log"

echo "running the emulator: BENCH from SETUP, $BARS bar(s) a case ..."
rc=0
python3 -B - "$STAGE" > "$LOG" 2>&1 <<'PY' || rc=$?
import importlib, os, re, sys
from pathlib import Path

ROOT = Path.cwd()
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "third_party" / "enaga" / "tools"))
import enaga_cached  # noqa: E402
paths = importlib.import_module("paths")
build_app = importlib.import_module("build_app")
enaga_cached.wrap_build_app(build_app, paths)
emulate = importlib.import_module("emulate")
enaga_cached.wrap_firmware(emulate.firmware_build, paths)
enaga_cached.wrap_block_inputs(emulate)     # keys at block boundaries, as every scenario's

M = 1_000_000
CYCLES_PER_BLOCK = 496_000
PROJECT, SEL_R, OK = 20, 9, 23
ENC_D = 3
BARS = int(os.environ.get("BARS", "1"))
CASES = ["A01", "A04", "A05", "AMB", "GEN"]   # core/bench.cpp, kBenchCaseList

# 8 MiB: the autosave's ten files beside the app (tests/scenario_projects.sh says why 4 is tight).
emu = emulate.Emulation(sys.argv[1], card_mib=8)
seen = 0
log = []

def collect():
    global seen
    count = emu.word("log_count")
    lines = emu.cpu.read(emu.names["log_lines"], emulate.LOG_LINES * 40)
    first = max(seen, count - emulate.LOG_LINES)
    for i in range(first, count):
        at = (i % emulate.LOG_LINES) * 40
        log.append(lines[at:at + 40].split(b"\0")[0].decode("ascii", "replace"))
    seen = count

done = [0]

def go(cycles):
    left = int(cycles)
    while left > 0:
        step = min(left, 100 * M)
        result = emu.run(step)
        if result["error"]:
            print(f"  FAIL emulator stopped: {result['error']}")
            sys.exit(1)
        collect()
        done[0] += step
        left -= step

def boot(limit=1500 * M):
    while "strata ready" not in log and done[0] < limit:
        go(10 * M)
    if "strata ready" not in log:
        print(f"  FAIL the app never said strata ready in {limit // M} M cycles")
        sys.exit(1)
    go(enaga_cached.first_input_cycle(done[0]) - done[0])

def tap(key, hold=12 * M):
    emu.key(key, True); go(hold); emu.key(key, False); go(28 * M)

failures = []

def check(ok, label, detail=""):
    print(f"  {'ok  ' if ok else 'FAIL'} {label}{'  ' + detail if detail else ''}")
    if not ok:
        failures.append(label)

boot()
tap(PROJECT)
for _ in range(3): tap(SEL_R)
emu.turn(ENC_D, BARS - 8)
collect()
go(20 * M)
tap(OK)
tap(OK)
check("BENCH STARTED" in log, "OK twice on SETUP started BENCH", f"log={log[-8:]}")

# Until the project is back: each case is about (1 + BARS) bars at 130 BPM, 690 M cycles a bar,
# plus a fresh factory project; the autosave and the load back are a few hundred M each.
limit = done[0] + (len(CASES) * (BARS + 2) * 700 + 3000) * M
while done[0] < limit and not any(l in ("BENCH DONE", "BENCH STOPPED") or l.startswith("BENCH:")
                                  for l in log):
    go(50 * M)
check("BENCH DONE" in log, "BENCH ran to its end and gave the project back",
      f"log={log[-10:]}")

figures = {}
for line in log:
    m = re.fullmatch(r"bench ([A-Z0-9]+) ([0-9]+) ([0-9]+) ([0-9]+) g([0-9]+) o([0-9]+)", line)
    if m:
        figures[m.group(1)] = tuple(int(v) for v in m.group(2, 3, 4, 5, 6))
check(list(figures) == CASES, "every case was measured, in order", f"{list(figures)}")
for name, (peak, mean, p99, guard, over) in figures.items():
    check(0 < mean <= p99 <= peak < 1000, f"{name}: mean <= p99 <= peak, under 100%",
          f"peak {peak} mean {mean} p99 {p99}")
    # Enaga's own count (audio_overruns): a block under 100% can still be refilled late.
    check(over == 0, f"{name}: no overruns", f"{over}")
check(not any(l == "saved" for l in log), "no deliberate save during the run")

report = emu.report()
check(report.get("app_status") == "APP RUNNING", "app is running",
      f'status={report.get("app_status")!r}')
check(not report.get("crash_reason"), "no crash", f'reason={report.get("crash_reason")!r}')

peak = report.get("audio_cycles_peak", 0)
percent = 100.0 * peak / CYCLES_PER_BLOCK
if os.environ.get("ENAGA_TI_CGT") != "none":
    check(percent < 60.0, "load is under 60% (cl6x)", f"{percent:.2f}% peak")

print()
print(f"BENCH, {BARS} bar(s) a case (per mille: peak mean p99, guard, overruns):")
for name, (p, m, q, g, o) in figures.items():
    print(f"  {name:4} {p / 10:5.1f} {m / 10:5.1f} {q / 10:5.1f}  g{g} o{o}")
print(f"emulator peak load: {percent:.2f}%  ({peak} of {CYCLES_PER_BLOCK} cycles)")
print("log:", log)
sys.exit(1 if failures else 0)
PY

grep -v "^log:" "$LOG" || true
echo
if [ "$rc" -ne 0 ]; then
    echo "SCENARIO FAILED; full log: $LOG" >&2
    exit 1
fi
echo "SCENARIO OK  (log: $LOG)"
