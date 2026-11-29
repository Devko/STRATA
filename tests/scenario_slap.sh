#!/usr/bin/env bash
# SLAP, a track's own echo, in the emulator: MIXER's SLAP page draws on the C674x with the default
# beat playing, push A turns track 1's (the kick's, the selected track at boot) echo on, push B
# moves it from 1/16 to 1/8T, and the kick's echoes run through its chain for the rest of the run
# while the load stays inside the target. The peak is SLAP's cost on one track: docs/BUDGET.md
# "SLAP" asks for it with cl6x and with ENAGA_TI_CGT=none. scenario_m7.sh is the same beat dry.
#
#   PLAY                          -> the default beat
#   MIXER, SELECT_RIGHT x7        -> SLAP (TRK 5-8, DCK 1-4, DCK 5-8, DUCK, WID 1-4, WID 5-8, SLAP)
#   push A, push B                -> T1 SLAP 48, then T1 SLAP TIME 1/8T, logged
#
# What the echo does is tests/test_chain.cpp's (chain_slap_...); the tail after the machine
# stops is tests/test_engine.cpp's (engine_slap_echoes_ring_on_after_the_machine_stops).
#
# Keys (third_party/enaga/include/enaga/abi.h): F5 = 22, F7 = 21, SELECT_RIGHT = 9, PUSH_A = 1,
# PUSH_B = 0. The first press must come LATE (tests/scenario_m1.sh).
set -euo pipefail

cd "$(dirname "$0")/.."
# shellcheck source=tools/env.sh
source tools/env.sh

CYCLES=1800000000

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
LOG="$ENAGA_BUILD/scenario_slap.log"

keys=(--key 22@300000000 --key 21@380000000)
for i in 0 1 2 3 4 5 6; do keys+=(--key "9@$((440000000 + i * 60000000))"); done
keys+=(--key 1@900000000 --key 0@960000000)

echo "running the emulator for $CYCLES cycles: play, MIXER SLAP, the kick's echo on ..."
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
slaps = [line for line in log if line.startswith("T1 SLAP")]
check(slaps == ["T1 SLAP 48", "T1 SLAP TIME 1/8T"], "the pushes turned the kick's echo on and moved it",
      f"slaps={slaps}")

blocks = report.get("audio_blocks", 0)
check(blocks > 1500, "audio ran throughout", f"blocks={blocks}")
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
