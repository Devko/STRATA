#!/usr/bin/env bash
# LOUD in the emulator (MIXER's CLIP page, knob C; core/loud.hpp): the factory beat playing,
# LUD turned all the way up and then back to the factory's 40. What it proves is what the host
# cannot: the knob reaches the engine on the C674x and the master at the top of the curve (PSH,
# CLP and the drum bus's GLU all well up) runs without an overrun and inside the target. That
# the four bytes move together is host-tested (tests/test_ui.cpp,
# ui_loud_turns_the_four_master_bytes_together); the curve's loudness is in docs/DESIGN_NOTES.md.
#
# Observable through Enaga's log: `LOUD n` for each detent the UI saw (the figure the UI showed;
# the engine moves from its own bytes), `scr MIXER CLIP`, `run int`.
#
# CLIP is four SELECT_LEFT presses from TRK 1-4 going round (EQ, MST, DRUMS, CLIP), as in
# tests/scenario_shaping.sh. Keys (third_party/enaga/include/enaga/abi.h): F5 = 22, F7 = 21,
# SELECT_LEFT = 8. Encoder 2 is C. The first press must come LATE (tests/scenario_m1.sh).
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
LOG="$ENAGA_BUILD/scenario_loud.log"
CYCLES=2400000000

echo "running the emulator for $CYCLES cycles: play, MIXER CLIP, LUD to the top and back ..."
python3 -B tools/enaga_cached.py emulate "$STAGE" --cycles "$CYCLES" \
    --key 22@300000000 \
    --key 21@380000000 \
    --key 8@600000000 --key 8@640000000 --key 8@680000000 --key 8@720000000 \
    --turn 2:50@800000000 \
    --turn 2:-44@1700000000 \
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
check("run int" in log or any(l.startswith("LOUD") for l in log), "the transport started", f"log={log}")
check("scr MIXER CLIP" in log or any(l.startswith("LOUD") for l in log), "reached MIXER CLIP", f"log={log}")
# Enaga's log ring keeps the last 16 lines, so only the last of the LOUD lines may be there:
# the turn back down ends on the factory's 40 or near it, and somewhere the knob went up.
louds = [int(l.split()[1]) for l in log if re.fullmatch(r"LOUD \d+", l)]
check(bool(louds), "LUD was turned and said its position", f"log={log}")
if louds:
    check(30 <= louds[-1] <= 60, "back down near the factory's 40", f"lines={louds}")

blocks = report.get("audio_blocks", 0)
check(blocks > 1000, "audio ran throughout", f"blocks={blocks}")
check(report.get("audio_overruns", -1) == 0, "no audio overruns",
      f'overruns={report.get("audio_overruns")}')

peak = report.get("audio_cycles_peak", 0)
percent = 100.0 * peak / CYCLES_PER_BLOCK
check(percent > 5.0, "the beat was sounding", f"{percent:.2f}% peak")
# The 60% target is set for the cl6x build that ships (CLAUDE.md: the target depends on it).
# GCC-only, every loudness stage up reads ~60.5% (2026-11-30), so that build gets its own
# tripwire, as scenario_genload does: a regression guard, not the budget.
import os
gcc_only = os.environ.get("ENAGA_TI_CGT") == "none"
target = 70.0 if gcc_only else 60.0
check(percent < target, f"load is under {target:.0f}% ({'GCC-only' if gcc_only else 'cl6x'})",
      f"{percent:.2f}% peak")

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
