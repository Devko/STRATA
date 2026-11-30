#!/usr/bin/env bash
# AUTO REC in the emulator (app/ui_listview.hpp, dsp/capture.hpp arm_auto), with the transport
# STOPPED, which an AUTO REC take does not need:
#
#   FUNC + REC                   -> RESAMPLE: 1 bar, FROM MASTER, TO FILE (the defaults)
#   turn B +1                    -> LINE
#   turn D +9                    -> AUTO REC -36DB
#   turn A -1                    -> FREE (the fifth length, there only with AUTO REC on)
#   OK                           -> `auto rec -36DB FREE`: the take waits for the input
#   CLR                          -> `CANCELLED`
#
# The emulator gives no audio input, so the take never starts: it waits until CLR, and nothing
# is written (no `TAKE ON CARD`). The host tests cover the trigger, the pre-roll, FREE's ends and
# the card (tests/test_capture.cpp, test_app.cpp app_auto_rec_..., test_ui.cpp
# ui_resample_auto_rec_...); the unit checklist covers the sound.
#
# Keys (third_party/enaga/include/enaga/abi.h): F1 = 19, F2 = 26 (REC), OK = 23, CLR = 30.
# Encoders: 0 A, 1 B, 3 D.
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
LOG="$ENAGA_BUILD/scenario_autorec.log"

echo "running the emulator for $CYCLES cycles: RESAMPLE, LINE, AUTO REC -36 dB FREE, OK, CLR ..."
python3 -B tools/enaga_cached.py emulate "$STAGE" --cycles "$CYCLES" \
    --key 19@500000000 --key 26@505000000 \
    --turn 1:1@600000000 \
    --turn 3:9@700000000 \
    --turn 0:-1@800000000 \
    --key 23@900000000 \
    --key 30@1500000000 \
    > "$LOG" 2>&1 || {
    echo "FAIL: emulate.py exited non-zero" >&2
    tail -30 "$LOG" >&2
    exit 1
}

rc=0
python3 - "$LOG" <<'PY' || rc=$?
import json, re, sys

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
check("auto rec -36DB FREE" in log, "OK armed AUTO REC at -36 dB, FREE", f"log={log}")
check("CANCELLED" in log, "CLR cancelled the waiting take", f"log={log}")
if "auto rec -36DB FREE" in log and "CANCELLED" in log:
    check(log.index("auto rec -36DB FREE") < log.index("CANCELLED"), "armed before cancelled",
          f"log={log}")
check("TAKE ON CARD" not in log, "no input, so no take was written", f"log={log}")

blocks = report.get("audio_blocks", 0)
check(blocks > 500, "audio ran throughout", f"blocks={blocks}")
check(report.get("audio_overruns", -1) == 0, "no audio overruns",
      f'overruns={report.get("audio_overruns")}')

sys.exit(1 if failures else 0)
PY

echo
if [ "$rc" -ne 0 ]; then
    echo "SCENARIO FAILED; full log: $LOG" >&2
    exit 1
fi
echo "SCENARIO OK  (log: $LOG)"
