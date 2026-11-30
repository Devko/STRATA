#!/usr/bin/env bash
# STEMS in the emulator (FUNC menu; docs/CONTROLS.md, "The FUNC menu"): from a stopped
# transport, the row starts the stems and the beat together (`STEMS <n>`, `run int`), the beat
# records for about four seconds through two of Enaga's real recording streams (16 channels and
# the returns' stereo), and STOP ends the pass: `SAVED STEMS <n>` once both files are closed. No
# `STEMS: CARD TOO SLOW` on the way, and the load with the stems' extra mixing and the
# 16-channel interleave in audio() is inside the target.
#
# What the files hold, numbering, a JAM REC alongside and the menu row's clock are
# tests/test_storage.cpp's and tests/test_ui.cpp's (storage_stems_*, ui_stems_*): the emulator
# cannot hand the files back.
#
# Keys (third_party/enaga/include/enaga/abi.h): F1 = 19, F4 = 27 (FUNC + HOME: the menu), DOWN = 25,
# OK = 23, F6 = 29 (STOP). The row is found by name (tools/menu_rows.py). The first press comes
# late (tests/scenario_m1.sh). A 32 MiB card: a pass is about 7 MB, more than the default 4.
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
LOG="$ENAGA_BUILD/scenario_stems.log"

downs=$(python3 -B tools/menu_rows.py app/ui_perfmix.hpp MenuItem stems)
step=40000000

keys=()
at=300000000
# FUNC + HOME, DOWN to STEMS, OK: the stems and the transport start.
keys+=(--key "19@$at" --key "27@$((at + 5000000))")
at=$((at + 80000000))
for ((i = 0; i < downs; i++)); do
    keys+=(--key "25@$at")
    at=$((at + step))
done
keys+=(--key "23@$at"); at=$((at + 1500000000))
# About four seconds of the beat, then STOP.
keys+=(--key "29@$at"); at=$((at + 300000000))
CYCLES=$((at + 100000000))

echo "running the emulator for $CYCLES cycles: STEMS for a pass ..."
python3 -B tools/enaga_cached.py emulate "$STAGE" --cycles "$CYCLES" --card-mib 32 "${keys[@]}" \
    > "$LOG" 2>&1 || {
    echo "FAIL: emulate.py exited non-zero" >&2
    tail -30 "$LOG" >&2
    exit 1
}

rc=0
python3 - "$LOG" <<'PY' || rc=$?
import json, os, re, sys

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
def first(prefix):
    for i, line in enumerate(log):
        if line.startswith(prefix):
            return i
    return -1

check(first("STEMS ") >= 0, "the row started the stems", f"log={log}")
check("run int" in log, "the transport started with them", f"log={log}")
check(first("SAVED STEMS ") > first("STEMS "), "STOP ended them and both files closed", f"log={log}")
check(first("STEMS:") < 0, "the card kept up and nothing failed", f"log={log}")
check(first("CARD") < 0, "no card trouble", f"log={log}")

blocks = report.get("audio_blocks", 0)
check(blocks > 1000, "audio ran throughout", f"blocks={blocks}")
check(report.get("audio_overruns", -1) == 0, "no audio overruns",
      f'overruns={report.get("audio_overruns")}')

peak = report.get("audio_cycles_peak", 0)
percent = 100.0 * peak / CYCLES_PER_BLOCK
check(percent > 5.0, "the beat was sounding", f"{percent:.2f}% peak")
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
