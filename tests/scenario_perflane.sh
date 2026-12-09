#!/usr/bin/env bash
# The PERF lane in the emulator: a project on the card whose chain plays a lane of moves, and no
# hands after PLAY. The project is the factory project with its chain on (A01 X4, the only entry
# and the live pattern), written by tests/test_storage.cpp's
# storage_the_perflane_scenario_project_reads_back through the real writers, as DEFAULT, which
# the app opens at start. PLAY, and the lane's moves play in their order on their steps, each
# said on the screen and in the log:
#
#   LANE ECHO RISER 127   step 5, riding up over a beat
#   LANE FX OFF           step 11, riding down
#   LANE ENERGY +30       step 15
#   LANE FILL             step 19, for a beat
#   LANE REPEAT 1/16      step 25, for two steps
#   LANE LIVE RND RND8    step 29
#   LANE ENERGY 0, LANE LIVE RND OFF   step 33, back to rest
#
# What each move does to the sound is tests/test_engine.cpp's (engine_lane_*); this proves the
# section-11 file loads on the C674x, that the moves reach the engine on their ticks and the UI
# hears of them, and that the effect's ride and the beat repeat stay under the load target without
# an overrun.
#
# Keys (third_party/enaga/include/enaga/abi.h): F5 = 22 (PLAY). The press must come LATE
# (tests/scenario_m1.sh): the project load at start runs first, and a press made while it holds
# the main loop is lost (at 400 M it was, once init took 6 M cycles longer), hence 450 M.
set -euo pipefail

cd "$(dirname "$0")/.."
# shellcheck source=tools/env.sh
source tools/env.sh

CYCLES=3200000000
while [ $# -gt 0 ]; do
    case "$1" in
        --cycles) CYCLES="$2"; shift 2 ;;
        *) echo "error: unknown argument: $1" >&2; exit 2 ;;
    esac
done

if [ ! -f "$ENAGA_EMULATOR/cpu.py" ]; then
    echo "SKIP: no emulator at $ENAGA_EMULATOR" >&2
    exit 0
fi

strata_require_toolchain
strata_link_emulator_toolchain
tools/build.sh > /dev/null

STAGE="$ENAGA_BUILD/stage/STRATA"
mkdir -p "$ENAGA_BUILD"
LOG="$ENAGA_BUILD/scenario_perflane.log"

# The project, from the host build's writers, so it is always this build's format.
PROJECT_DIR="$ENAGA_BUILD/perflane_project"
mkdir -p "$PROJECT_DIR"
make -C host build -j"$(nproc)" > "$ENAGA_BUILD/perflane_hostbuild.log" 2>&1 || {
    echo "FAIL: host build" >&2; tail -20 "$ENAGA_BUILD/perflane_hostbuild.log" >&2; exit 1; }
# host/Makefile builds into $ENAGA_BUILD/host when ENAGA_BUILD is set, and tools/env.sh always
# sets it: build/host/ is only there from a build run without it.
STRATA_PERFLANE_DIR="$PROJECT_DIR" "$ENAGA_BUILD/host/strata-tests" \
    --only storage_the_perflane_scenario_project_reads_back > /dev/null
files=()
for f in PROJECT.BIN KIT.BIN PERFORM.BIN BANK_A.BIN; do
    [ -f "$PROJECT_DIR/$f" ] || { echo "FAIL: no $f written" >&2; exit 1; }
    files+=(--file "/ENAGA/DATA/STRATA/PROJECTS/DEFAULT/$f=$PROJECT_DIR/$f")
done

echo "running the emulator for $CYCLES cycles: a project whose chain plays its PERF lane ..."
python3 -B tools/enaga_cached.py emulate "$STAGE" --cycles "$CYCLES" --card-mib 8 "${files[@]}" \
    --key 22@450000000 > "$LOG" 2>&1 || {
    echo "FAIL: emulate.py exited non-zero" >&2
    tail -30 "$LOG" >&2
    exit 1
}

rc=0
python3 - "$LOG" <<'PY' || rc=$?
import json, re, sys

CYCLES_PER_BLOCK = 496_000

text = open(sys.argv[1]).read()
match = re.search(r'^\{.*?^\}', text, re.S | re.M)
if not match:
    print("  FAIL  no JSON report in the emulator output")
    sys.exit(1)
report = json.loads(match.group(0))

failures = []

def check(ok, label, detail=""):
    print(f"  {'ok  ' if ok else 'FAIL'} {label}{'  ' + detail if detail else ''}")
    if not ok:
        failures.append(label)

log = report.get("log", [])

check(report.get("app_status") == "APP RUNNING", "app is running",
      f'status={report.get("app_status")!r}')
check(not report.get("crash_reason"), "no crash", f'reason={report.get("crash_reason")!r}')
# The log ring keeps the last 16 lines; the lane writes eight after PLAY.
moves = ["LANE ECHO RISER 127", "LANE FX OFF", "LANE ENERGY +30", "LANE FILL",
         "LANE REPEAT 1/16", "LANE LIVE RND RND8"]
for move in moves:
    check(move in log, f"the lane played {move!r}", f"log={log}")
if all(m in log for m in moves):
    at = [log.index(m) for m in moves]
    check(at == sorted(at), "in their order", f"log={log}")

blocks = report.get("audio_blocks", 0)
check(blocks > 1000, "audio ran throughout", f"blocks={blocks}")
check(report.get("audio_overruns", -1) == 0, "no audio overruns",
      f'overruns={report.get("audio_overruns")}')

peak = report.get("audio_cycles_peak", 0)
percent = 100.0 * peak / CYCLES_PER_BLOCK
check(percent > 5.0, "the beat was sounding", f"{percent:.2f}% peak")
check(percent < 60.0, "load is inside the target", f"{percent:.2f}% peak")

print()
print(f"emulator peak load: {percent:.2f}%  ({peak} of {CYCLES_PER_BLOCK} cycles, {blocks} blocks)")
print("note: no cache model here. docs/BUDGET.md records cl6x as worth about 1.7x and the 60%")
print("      target depends on it. The unit decides.")

sys.exit(1 if failures else 0)
PY

if [ "$rc" -ne 0 ]; then
    echo "SCENARIO FAILED; full log: $LOG" >&2
    exit 1
fi
echo "SCENARIO OK  (log: $LOG)"
