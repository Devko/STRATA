#!/usr/bin/env bash
# The techno shaping in the emulator (2026-11-29): MIXER's CLIP page (CLP the master's soft
# clipper, MNO mono lows) and RUMBLE page (RDR the reverb return's drive, RLP its 24 dB
# low-pass) draw on the C674x, and the factory beat with all four turned up stays inside the
# target. The factory kit sends its clap, open hats, perc, chord and loop to the reverb, so the
# return runs and the rumble stage with it; CLP and MNO run on every block.
#
# RUMBLE is five SELECT_LEFT presses from TRK 1-4 going round (EQ, MST, DRUMS, CLIP, RUMBLE)
# and CLIP one SELECT_RIGHT back. Each knob gets 30 detents up (a byte of about 60, if the
# emulator drops none). Nothing logs a mixer turn; the screens show the pages were reached. The peak cannot
# resolve the stages' cost (docs/BUDGET.md, "The techno shaping"): it moves by more than that
# between builds running the same events.
#
# Keys (third_party/enaga/include/enaga/abi.h): F5 = 22, F7 = 21, SELECT_LEFT = 8,
# SELECT_RIGHT = 9. Encoders 0 and 1 are A and B. The first press must come LATE
# (tests/scenario_m1.sh).
set -euo pipefail

cd "$(dirname "$0")/.."
# shellcheck source=tools/env.sh
source tools/env.sh

CYCLES=1900000000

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
LOG="$ENAGA_BUILD/scenario_shaping.log"

echo "running the emulator for $CYCLES cycles: play, MIXER CLIP and RUMBLE, all four up ..."
python3 -B tools/enaga_cached.py emulate "$STAGE" --cycles "$CYCLES" \
    --key 22@300000000 \
    --key 21@380000000 \
    --key 8@600000000 --key 8@640000000 --key 8@680000000 --key 8@720000000 --key 8@760000000 \
    --turn 0:30@800000000 --turn 1:30@940000000 \
    --key 9@1140000000 \
    --turn 0:30@1190000000 --turn 1:30@1340000000 \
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
# Enaga's log ring keeps the last 16 lines, and this scenario logs more than that, so "strata
# ready" can scroll out. A drawn screen comes only after init(), so it proves the same thing.
check("strata ready" in log or (len(log) == 16 and any(l.startswith("scr ") for l in log)),
      "init() ran to completion")
check("run int" in log, "the transport started", f"log={log}")

screens = [line for line in log if line.startswith("scr ")]
check(bool(screens), "the screen was logged at all", f"log={log}")

# Both pages drew.
check("scr MIXER CLIP" in screens, "drew MIXER CLIP", f"screens={screens}")
check("scr MIXER RUMBLE" in screens, "drew MIXER RUMBLE", f"screens={screens}")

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
print("note: no cache model here, and this is the GCC-only build. docs/BUDGET.md records cl6x")
print("      as worth about 2.2x, and the 60% target depends on it. The unit decides.")

sys.exit(1 if failures else 0)
PY

echo
if [ "$rc" -ne 0 ]; then
    echo "SCENARIO FAILED; full log: $LOG" >&2
    exit 1
fi
echo "SCENARIO OK  (log: $LOG)"
