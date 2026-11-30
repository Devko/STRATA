#!/usr/bin/env bash
# Next song emulator scenario: with the beat playing, save the project, SAVE AS a second one,
# queue the first as the NEXT song (push A on PROJECTS), STOP, and check that it opens and starts
# by itself under the internal clock -- with the audio running throughout, so the old song's
# tails ring over the load without an overrun.
#
# Observable through Enaga's log: app/ui_browsers.hpp logs `NEXT DEFAULT` when it is queued,
# `NEXT SONG` when the stop opens it and `NEXT PLAYS` when it starts (or `NEXT NOT OPENED`).
#
# The sequence, and the names it makes. The project starts as DEFAULT:
#   F5                          play
#   FUNC + HOME, OK             save DEFAULT
#   PROJECT, screen key x4      the PROJECTS page (DEFAULT, the open one, under the cursor)
#   FUNC + DOWN, UP, OK         SAVE AS: the first letter D -> E, so EEFAULT, now the open one
#   UP                          the cursor onto DEFAULT (the list is sorted: DEFAULT, EEFAULT)
#   push A                      NEXT DEFAULT
#   F6                          STOP: DEFAULT opens, then plays
#
# Keys (third_party/enaga/include/enaga/abi.h): F5 = 22, F6 = 29, F1 = 19, F4 (HOME) = 27,
# F3 (PROJECT) = 20, SELECT_RIGHT = 9, UP = 17, DOWN = 25, OK = 23, PUSH_A = 1. Timing as
# tests/scenario_projects.sh, whose first half this is; the card is 8 MiB for the same reason.
set -euo pipefail

cd "$(dirname "$0")/.."
# shellcheck source=tools/env.sh
source tools/env.sh

CYCLES=3000000000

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
LOG="$ENAGA_BUILD/scenario_nextsong.log"

echo "running the emulator for $CYCLES cycles: play, save, SAVE AS, NEXT, STOP ..."
python3 -B tools/enaga_cached.py emulate "$STAGE" --cycles "$CYCLES" --card-mib 8 \
    --key 22@300000000 \
    --key 19@380000000 --key 27@385000000 \
    --key 23@460000000 \
    --key 20@700000000 \
    --key 9@740000000 --key 9@770000000 --key 9@800000000 --key 9@830000000 \
    --key 19@900000000 --key 25@905000000 \
    --key 17@960000000 \
    --key 23@1000000000 \
    --key 17@1400000000 \
    --key 1@1440000000 \
    --key 29@1600000000 \
    > "$LOG" 2>&1 || {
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
# Enaga's log ring holds sixteen lines and this run writes more (every listing logs one), so the
# early lines may be gone: only the last steps are required.
check("NEXT DEFAULT" in log, "push A queued DEFAULT as the next song", f"log={log}")
check("NEXT SONG" in log, "STOP opened it", f"log={log}")
check("NEXT PLAYS" in log, "it started by itself under the internal clock", f"log={log}")
check("NEXT NOT OPENED" not in log, "no failed open", f"log={log}")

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
print("note: no cache model here. The load runs in the main loop, a file a pass, while the")
print("      sends ring: the overrun check is the one that matters.")

sys.exit(1 if failures else 0)
PY

echo
if [ "$rc" -ne 0 ]; then
    echo "SCENARIO FAILED; full log: $LOG" >&2
    exit 1
fi
echo "SCENARIO OK  (log: $LOG)"
