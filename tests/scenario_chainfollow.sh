#!/usr/bin/env bash
# CHAIN follows the song in the emulator: PLAY, CHAIN (the factory project's five entries), the
# FUNC menu's CHAIN row starts the chain, and with no edit on the page the cursor goes with the
# playing entry as the chain moves on ("CHAIN FOLLOW 2", app/ui_project.hpp). What holds the
# cursor (UP, DOWN, any edit) and gives it back (STOP, PLAY) is host-tested (tests/test_ui.cpp,
# ui_the_chain_page_follows_*); this proves the follow runs on the C674x with the lane drawn
# under it, under the load target and without an overrun.
#
#   PLAY                        -> the factory beat
#   PROJECT, SELECT_RIGHT       -> CHAIN
#   FUNC + HOME, SET, DOWN to CHAIN, OK -> CHAIN ON, then CHAIN FOLLOW 2
#
# Keys (third_party/enaga/include/enaga/abi.h): F5 = 22, F3 = 20, SELECT_RIGHT = 9, OK = 23,
# F1 = 19, F4 = 27, DOWN = 25. A chord is FUNC and the second key 5 M cycles later, inside FUNC's
# 20 M-cycle press (scenario_controls). The first press must come LATE (tests/scenario_m1.sh).
set -euo pipefail
cd "$(dirname "$0")/.."
# shellcheck source=tools/env.sh
source tools/env.sh

CYCLES=3600000000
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
LOG="$ENAGA_BUILD/scenario_chainfollow.log"

keys=(--key 22@300000000 --key 20@380000000 --key 9@440000000)
keys+=(--key 19@520000000 --key 27@525000000)
# SET's screen key jumps to the FUNC menu's settings, then DOWN to CHAIN, counted from the menu's
# own order (app/ui_perfmix.hpp, MenuItem; tools/menu_rows.py), so a row added above it does not
# move the walk off CHAIN. From SET the walk stays short whatever the DO part holds.
keys+=(--key 9@580000000)
downs=$(( $(python3 -B tools/menu_rows.py app/ui_perfmix.hpp MenuItem chain) -
          $(python3 -B tools/menu_rows.py app/ui_perfmix.hpp MenuItem click) ))
for ((i = 0; i < downs; i++)); do
    keys+=(--key "25@$((620000000 + i * 40000000))")
done
keys+=(--key "23@$((620000000 + downs * 40000000 + 20000000))")

echo "running the emulator for $CYCLES cycles: the chain plays with CHAIN up ..."
python3 -B tools/enaga_cached.py emulate "$STAGE" --cycles "$CYCLES" "${keys[@]}" \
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
# The log ring keeps the last 16 lines; this run writes a handful after PLAY.
# The menu's CHAIN ON is a notice the log does not keep; the follow lines are the proof it ran.
follows = [line for line in log if line.startswith("CHAIN FOLLOW ")]
check(any(line != "CHAIN FOLLOW 1" for line in follows),
      "the cursor went with the chain to a later entry", f"log={log}")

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
