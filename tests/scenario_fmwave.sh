#!/usr/bin/env bash
# FM4's OPS page in the emulator (2026-11-30): scenario_fm.sh's beat, track 7 switched to FM4 on
# keys alone, then EDIT's page before MIX, which draws on the C674x as OPS on an FM4 track, and WAV
# turned to DBL, the wave with the most harmonics. The loop reads a second table through a
# second pointer and nothing else changes (dsp/fmloops.ti.c), so the peak should be
# scenario_fm.sh's on the same commit (docs/BUDGET.md, "FM4's WAV").
#
#   PLAY, EDIT, DOWN x6, FUNC+EDIT, DOWN x4, EDIT   -> track 7 on FM4 (scenario_fm.sh)
#   SELECT_LEFT x2                                  -> the pages wrap: MIX, then scr EDIT OPS
#   turn A 3                                        -> WAV SIN SIN2 HALF DBL
#   turn B 60                                       -> ACC up: accents lift the index
#   turn C 10, D 10                                 -> RT4 and DC4 up: operator 4's own ratio and
#                                                      index envelope (control rate only)
#
# Keys (third_party/enaga/include/enaga/abi.h): F5 = 22 PLAY, F8 = 28 EDIT, F1 = 19 FUNC,
# DOWN = 25, SELECT_LEFT = 8. Encoders 0 and 1 are A and B. The first press comes late: the
# panel link is not streaming in the first ~200 M cycles.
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
LOG="$ENAGA_BUILD/scenario_fmwave.log"

echo "running the emulator for $CYCLES cycles: play, track 7 to FM4, EDIT OPS, WAV to DBL ..."
python3 -B tools/enaga_cached.py emulate "$STAGE" --cycles "$CYCLES" \
    --key 22@300000000 \
    --key 28@340000000 \
    --key 25@370000000 --key 25@400000000 --key 25@430000000 --key 25@460000000 \
    --key 25@490000000 --key 25@520000000 \
    --key 19@580000000 --key 28@585000000 \
    --key 25@620000000 --key 25@650000000 --key 25@680000000 --key 25@710000000 \
    --key 28@750000000 \
    --key 8@830000000 --key 8@870000000 --turn 0:3@950000000 --turn 1:60@1100000000 \
    --turn 2:10@1400000000 --turn 3:10@1460000000 \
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
screens = [line for line in log if line.startswith("scr ")]

check(report.get("app_status") == "APP RUNNING", "app is running",
      f'status={report.get("app_status")!r}')
check(not report.get("crash_reason"), "no crash", f'reason={report.get("crash_reason")!r}')
# Enaga's emulator keeps the last 16 log lines, and the DOWN presses log a grid line each, so
# "strata ready" can scroll out. A drawn screen comes only after init(), so it proves the same thing.
check("strata ready" in log or (len(log) == 16 and any(l.startswith("scr ") for l in log)),
      "init() ran to completion")
check("run int" in log, "the transport started", f"log={log}")
check("scr MACHINE" in screens, "F1+F8 opened MACHINE", f"screens={screens}")
# The log keeps its last 16 lines; the switch and the screens after it are the newest.
check("mch 7 FM4" in log, "track 7 reached FM4", f"log={log}")
check(not any(l.startswith("mch 7 ") and l != "mch 7 FM4" for l in log[log.index("mch 7 FM4") + 1:])
      if "mch 7 FM4" in log else False, "and stayed there", f"log={log}")
check(screens and screens[-1] == "scr EDIT OPS", "drew EDIT OPS, the page before MIX", f"screens={screens}")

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
print("note: no cache model here. Compare with scenario_fm.sh on the same commit: the")
print("      difference is WAV on DBL against the sine (docs/BUDGET.md).")

sys.exit(1 if failures else 0)
PY

echo
if [ "$rc" -ne 0 ]; then
    echo "SCENARIO FAILED; full log: $LOG" >&2
    exit 1
fi
echo "SCENARIO OK  (log: $LOG)"
