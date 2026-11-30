#!/usr/bin/env bash
# The MIX page in the emulator: EDIT's last page, every machine's, WID CHO SLP DCK as parameters
# (dsp/track.hpp, kMixFirst). It draws on the C674x with the real font on KICK (track 1, the duck's
# source, so its info line says SOURCE: NO DCK) and on the drums and synths after it, while the
# beat plays inside the load target. The chain reads these four bytes instead of the kit's fields
# since the page came, so the load here should match scenario_factory.sh to within noise.
#
#   PLAY                 -> the default beat
#   EDIT, SELECT_LEFT    -> from SRC one page left: MIX, logged "scr EDIT MIX"
#   DOWN x7              -> tracks 2-8, MIX stays the page on each
#   SELECT_RIGHT         -> round to SRC
#
# What the page writes, and that a lock, a scene and a macro on it are heard, is the host tests'
# (engine_the_mix_page_..., engine_a_macro_on_wid_is_heard, ui_mix_is_every_machines_last_page_...).
#
# Keys (third_party/enaga/include/enaga/abi.h): F5 = 22 PLAY, F8 = 28 EDIT, SELECT_LEFT = 8,
# SELECT_RIGHT = 9, DOWN = 25. The first press comes late (tests/scenario_m1.sh).
set -euo pipefail

cd "$(dirname "$0")/.."
# shellcheck source=tools/env.sh
source tools/env.sh

CYCLES=900000000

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
LOG="$ENAGA_BUILD/scenario_mixpage.log"

keys=(--key 22@300000000 --key 28@360000000 --key 8@400000000)
for i in 0 1 2 3 4 5 6; do keys+=(--key "25@$((440000000 + i * 40000000))"); done
keys+=(--key 9@760000000)

echo "running the emulator for $CYCLES cycles: play, EDIT MIX on every track, round to SRC ..."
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
screens = [line for line in log if line.startswith("scr ")]

check(report.get("app_status") == "APP RUNNING", "app is running",
      f'status={report.get("app_status")!r}')
check(not report.get("crash_reason"), "no crash", f'reason={report.get("crash_reason")!r}')
check("scr EDIT MIX" in screens, "SELECT_LEFT from SRC reached MIX", f"screens={screens}")
check(screens and screens[-1] == "scr EDIT SRC", "SELECT_RIGHT went round to SRC",
      f"screens={screens}")
# Seven DOWN presses change the track and not the page: no other EDIT page between MIX and SRC.
between = screens[screens.index("scr EDIT MIX") + 1:-1] if "scr EDIT MIX" in screens else []
check(not any(s.startswith("scr EDIT") for s in between), "MIX stayed the page on every track",
      f"screens={screens}")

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
