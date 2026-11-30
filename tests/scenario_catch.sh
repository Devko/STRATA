#!/usr/bin/env bash
# CATCH in the emulator (FUNC menu; docs/CONTROLS.md, "The FUNC menu"): the row run with the
# transport stopped, then with the beat running and nothing played.
#
# What it proves is what the host cannot: the row draws and runs on the C674x, and CATCH's walk
# over eight tracks' rings with the beat playing costs no overrun or stall. The emulator has no
# pads and no MIDI IN, so it plays nothing to catch: what CATCH writes is host-tested
# (tests/test_ui.cpp, ui_catch_writes_what_was_played_with_rec_off; tests/test_catchring.cpp).
#
# Observable through Enaga's log (notice_logged): `CATCH: PLAY FIRST` before PLAY, then
# `CATCH: NOTHING PLAYED` while it plays; `run int` from the transport.
#
# Keys (third_party/enaga/include/enaga/abi.h): F5 = 22 (PLAY), F1 = 19, F4 = 27 (HOME), DOWN = 25,
# OK = 23, CLR = 30. The row is found by name (tools/menu_rows.py), so a row added to the menu
# does not move it. The first press comes late (tests/scenario_m1.sh).
set -euo pipefail

cd "$(dirname "$0")/.."
# shellcheck source=tools/env.sh
source tools/env.sh

if [ "${1:-}" != "" ]; then
    echo "error: unknown argument: $1" >&2
    exit 2
fi

if [ ! -f "$ENAGA_EMULATOR/cpu.py" ]; then
    echo "SKIP: no emulator at $ENAGA_EMULATOR" >&2
    exit 0
fi

strata_require_toolchain
strata_link_emulator_toolchain
tools/build.sh > /dev/null

STAGE="$ENAGA_BUILD/stage/STRATA"
mkdir -p "$ENAGA_BUILD"
LOG="$ENAGA_BUILD/scenario_catch.log"

downs=$(python3 -B tools/menu_rows.py app/ui_perfmix.hpp MenuItem catch_take)
step=40000000

keys=()
at=300000000
# FUNC + HOME, DOWN to CATCH, OK, CLR: stopped.
open_row() {
    keys+=(--key "19@$at" --key "27@$((at + 5000000))")
    at=$((at + 80000000))
    for ((i = 0; i < downs; i++)); do
        keys+=(--key "25@$at")
        at=$((at + step))
    done
}
open_row
keys+=(--key "23@$at"); at=$((at + step))
keys+=(--key "30@$at"); at=$((at + step))
# PLAY, a bar, then the same while the beat runs.
keys+=(--key "22@$at"); at=$((at + 700000000))
open_row
keys+=(--key "23@$at"); at=$((at + step))
keys+=(--key "30@$at"); at=$((at + step))
CYCLES=$((at + 200000000))

echo "running the emulator for $CYCLES cycles: CATCH stopped, then playing ..."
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
check("run int" in log, "the transport started", f"log={log}")
check("CATCH: PLAY FIRST" in log, "CATCH with the transport stopped asks for PLAY", f"log={log}")
check("CATCH: NOTHING PLAYED" in log, "CATCH while playing found nothing to catch", f"log={log}")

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

sys.exit(1 if failures else 0)
PY

echo
if [ "$rc" -ne 0 ]; then
    echo "SCENARIO FAILED; full log: $LOG" >&2
    exit 1
fi
echo "SCENARIO OK  (log: $LOG)"
