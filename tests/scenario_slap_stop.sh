#!/usr/bin/env bash
# SLAP tails ending together, in the emulator: the default beat with SLAP on tracks 1-4, then STOP,
# and every track's echoes ring out and end within about half a second of each other. When a tail
# ends the track's line is let go in one compare (InsertChain::forget_slap), not cleared: before
# that, each ending zeroed its 128 KiB line 16 KiB a block for eight blocks, stores into lines no
# cache holds, which on the unit stacked into a burst when tails ended together. The emulator has
# no caches, so its peak barely saw it; the unit model does (docs/BUDGET.md, "SLAP tails that end
# together"). Here: the app runs through the tails' end, no overrun, the load inside the target.
#
#   PLAY                              -> the default beat
#   MIXER, SELECT_RIGHT x7            -> SLAP (as tests/scenario_slap.sh)
#   push A                            -> T1 SLAP 48
#   HOME, DOWN, MIXER, push A, x3     -> GRID's next track, back to SLAP: T2 .. T4 SLAP 48
#   STOP, 1.8 s more                  -> the four tails ring out and end
#
# That a tail that ends leaves the line alone, and a restart hears nothing old, is
# tests/test_chain.cpp's (chain_slap_a_tail_that_ends_leaves_the_line_alone_and_restarts_clean).
#
# Keys (third_party/enaga/include/enaga/abi.h): F5 PLAY = 22, F6 STOP = 29, F7 MIXER = 21,
# F4 HOME = 27, DOWN = 25, SELECT_RIGHT = 9, push A = 1 here as in tests/scenario_slap.sh. The first
# press must come LATE (tests/scenario_m1.sh).
set -euo pipefail

cd "$(dirname "$0")/.."
# shellcheck source=tools/env.sh
source tools/env.sh

CYCLES=2500000000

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
LOG="$ENAGA_BUILD/scenario_slap_stop.log"

keys=(--key 22@300000000 --key 21@380000000)
for i in 0 1 2 3 4 5 6; do keys+=(--key "9@$((440000000 + i * 60000000))"); done
keys+=(--key 1@900000000)
for t in 1 2 3; do
    at=$((980000000 + (t - 1) * 240000000))
    keys+=(--key "27@$at" --key "25@$((at + 60000000))" --key "21@$((at + 120000000))")
    keys+=(--key "1@$((at + 180000000))")
done
keys+=(--key 29@1800000000)

echo "running the emulator for $CYCLES cycles: play, SLAP on tracks 1-4, STOP, the tails end ..."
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

screens = [line for line in log if line.startswith("scr ")]
check(screens and screens[-1] == "scr MIXER SLAP", "drew SLAP and stayed there",
      f"screens={screens}")
slaps = [line for line in log if re.match(r"T\d SLAP", line)]
check(slaps == ["T1 SLAP 48", "T2 SLAP 48", "T3 SLAP 48", "T4 SLAP 48"],
      "the pushes turned SLAP on for tracks 1-4", f"slaps={slaps}")

blocks = report.get("audio_blocks", 0)
check(blocks > 2400, "audio ran throughout", f"blocks={blocks}")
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

echo
if [ "$rc" -ne 0 ]; then
    echo "SCENARIO FAILED; full log: $LOG" >&2
    exit 1
fi
echo "SCENARIO OK  (log: $LOG)"
