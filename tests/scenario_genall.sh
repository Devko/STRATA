#!/usr/bin/env bash
# GEN ALL (FUNC menu, docs/CONTROLS.md) in the emulator, on the factory beat while it plays:
#
#   PLAY                                  -> the beat runs
#   FUNC + HOME, UP to GEN ALL, OK         -> `GEN ALL 8 TRACKS`, one undo level (`u1`); the menu
#                                            stays open
#   OK                                    -> another idea, `u2`
#   FUNC + CLR twice                      -> back to the factory beat, `u0`
#
# Every track generates at once, so this is also a load check: eight new parts landing in one
# block, then played. The emulator cannot read pattern memory, so this reads the notice GEN ALL
# logs and the app's `g<mask> u<depth>` line (app/ui_lights.hpp); what each track gets is
# tests/test_engine_evolve.cpp's and tests/test_ui.cpp's.
#
# Keys (third_party/enaga/include/enaga/abi.h): F1 = 19, F4 = 27, F5 = 22, OK = 23, CLR = 30,
# UP = 17. A chord is FUNC pressed and the second key 5 M cycles later (tests/scenario_m6.sh).
set -euo pipefail

cd "$(dirname "$0")/.."
# shellcheck source=tools/env.sh
source tools/env.sh

CYCLES=1500000000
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
LOG="$ENAGA_BUILD/scenario_genall.log"

# UP from SAVE, round the bottom, to GEN ALL (tools/menu_rows.py), so a row added there does not
# move it.
keys=(--key 22@300000000 --key 19@400000000 --key 27@405000000)
ups=$(python3 -B tools/menu_rows.py app/ui_perfmix.hpp MenuItem gen_all --up)
for ((i = 0; i < ups; i++)); do
    keys+=(--key "17@$((460000000 + i * 60000000))")
done
keys+=(--key 23@700000000 --key 23@950000000)
keys+=(--key 19@1200000000 --key 30@1205000000 --key 19@1300000000 --key 30@1305000000)

echo "running the emulator for $CYCLES cycles: PLAY, FUNC menu GEN ALL twice, FUNC + CLR twice ..."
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
check("run int" in log or any(l.startswith("g") for l in log), "the transport started",
      f"log={log}")
check(sum(1 for l in log if l == "GEN ALL 8 TRACKS") == 2, "GEN ALL ran twice on all eight tracks",
      f"log={log}")

depths = [int(m.group(1)) for l in log for m in [re.fullmatch(r"g[0-9A-F]{4} u([0-9]+)", l)] if m]
check(1 in depths and 2 in depths, "each press is one undo level", f"depths={depths}")
check(bool(depths) and depths[-1] == 0, "FUNC + CLR twice took both back", f"depths={depths}")

blocks = report.get("audio_blocks", 0)
check(blocks > 1000, "audio ran throughout", f"blocks={blocks}")
check(report.get("audio_overruns", -1) == 0, "no audio overruns",
      f'overruns={report.get("audio_overruns")}')

peak = report.get("audio_cycles_peak", 0)
percent = 100.0 * peak / CYCLES_PER_BLOCK
check(percent > 5.0, "the parts were sounding", f"{percent:.2f}% peak")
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
