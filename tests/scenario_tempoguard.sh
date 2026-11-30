#!/usr/bin/env bash
# TEMPO GUARD in the emulator (FUNC menu; docs/CONTROLS.md, "The FUNC menu"): the beat running,
# the guard switched on, then VALUE turned and tapped, then the guard switched off again.
#
# What it proves is what the host cannot: the menu row draws and switches on the C674x, VALUE's
# turn is ENERGY (review 2026-11-30, proposal 10) and the refusal (app/ui_gestures.hpp, a notice
# built with the tempo in it) runs from VALUE's release without a crash, an overrun or a stall. That the tempo stays put is host-tested (tests/test_ui.cpp,
# ui_the_tempo_guard_holds_the_tempo_against_value), since the emulator cannot read the screen.
#
# Observable through Enaga's log (notice_logged): `TEMPO GUARD ON`, then `ENERGY +2` or more for
# the turn, `TEMPO GUARD 130.0` (the tempo, whatever it is) for each tap, never a `TAP ...` line,
# then `TEMPO GUARD OFF`; `run int` from the transport.
#
# Keys (third_party/enaga/include/enaga/abi.h): F5 = 22 (PLAY), F1 = 19, F4 = 27 (HOME), DOWN = 25,
# RIGHT = 18, OK = 23, CLR = 30, PUSH_VALUE = 4. The row is found by name (tools/menu_rows.py), so
# a row added to the menu does not move it. A press is released 20 M cycles later (54 ms), inside
# VALUE's 0.5 s tap; the taps are 186 M cycles (500 ms) apart, which would set 120 BPM unguarded.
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
LOG="$ENAGA_BUILD/scenario_tempoguard.log"

downs=$(python3 -B tools/menu_rows.py app/ui_perfmix.hpp MenuItem tempo_guard)
step=40000000

keys=(--key 22@300000000)
# FUNC + HOME, DOWN to TEMPO GUARD, RIGHT (on), CLR (closed).
at=380000000
open_row() {
    keys+=(--key "19@$at" --key "27@$((at + 5000000))")
    at=$((at + 80000000))
    for ((i = 0; i < downs; i++)); do
        keys+=(--key "25@$at")
        at=$((at + step))
    done
}
open_row
keys+=(--key "18@$at"); at=$((at + step))
keys+=(--key "30@$at"); at=$((at + step))
# Three detents of VALUE, then four taps that agree.
keys+=(--turn "4:3@$at"); at=$((at + 2 * step))
for ((i = 0; i < 4; i++)); do
    keys+=(--key "4@$at")
    at=$((at + 186000000))
done
# Off again: FUNC + HOME, DOWN to the row, OK, CLR.
open_row
keys+=(--key "23@$at"); at=$((at + step))
keys+=(--key "30@$at"); at=$((at + step))
CYCLES=$((at + 200000000))

echo "running the emulator for $CYCLES cycles: play, TEMPO GUARD on, VALUE turned and tapped, off ..."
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
check("TEMPO GUARD ON" in log, "the FUNC menu row switched the guard on", f"log={log}")
energy = [l for l in log if re.fullmatch(r"ENERGY \+\d+", l)]
check(len(energy) >= 1, "VALUE's turn was ENERGY", f"lines={energy}")
refused = [l for l in log if re.fullmatch(r"TEMPO GUARD \d+\.\d", l)]
check(len(refused) >= 4, "VALUE's four taps were refused", f"lines={refused}")
check(len(set(refused)) == 1, "every refusal names the same tempo", f"lines={refused}")
taps = [l for l in log if l.startswith("TAP ")]
check(not taps, "no tap was counted towards a tempo", f"lines={taps}")
check("TEMPO GUARD OFF" in log, "OK on the row switched it off again", f"log={log}")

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
