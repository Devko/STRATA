#!/usr/bin/env bash
# A section's KIT in the emulator: the project is saved (a song kit lives in its folder), the KIT
# browser's third page stores the kit as K2 ("song kit stored"), CHAIN's OK copies entry 1 as
# entry 2, its SECTION view's KIT page ("KIT PAGE") sets K2, and the FUNC menu's CHAIN row starts
# the chain: entry 2 logs "SECTION 2 K2" and the kit, read ahead from the card, lands on its
# boundary ("kit landed K2", not "kit late K2"). What the kit does to the sound is
# tests/test_storage.cpp's (storage_a_section_kit_*); this proves the pages draw on the C674x,
# that the read ahead reaches the card and the engine, and that a kit landing on the boundary
# stays under the load target without an overrun.
#
#   PLAY                           -> the factory beat
#   FUNC + HOME, OK                -> SAVE (the menu opens on it)
#   FUNC + EDIT, FUNC + EDIT       -> KIT
#   RIGHT, RIGHT, STEP 2           -> K2 on the song kits' page
#   FUNC + DOWN                    -> song kit stored
#   CLR                            -> MACHINE
#   PROJECT, SELECT_RIGHT, OK      -> CHAIN, entry 2 of 6
#   push A, SELECT_RIGHT x2        -> SECT 2/6, KIT PAGE
#   turn A +2, CLR                 -> K2, CHAIN
#   FUNC + HOME, SET, DOWN to CHAIN, OK -> CHAIN ON: SECTION 2 K2, kit landed K2
#
# Keys (third_party/enaga/include/enaga/abi.h): F5 = 22, F1 = 19, F4 = 27, F8 = 28, OK = 23,
# RIGHT = 18, STEP 2 = 33, DOWN = 25, CLR = 30, F3 = 20, SELECT_RIGHT = 9, push A = 1. A chord is
# FUNC and the second key 5 M cycles later, inside FUNC's 20 M-cycle press (scenario_controls).
# The first press must come LATE (tests/scenario_m1.sh).
set -euo pipefail

cd "$(dirname "$0")/.."
# shellcheck source=tools/env.sh
source tools/env.sh

CYCLES=3600000000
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
LOG="$ENAGA_BUILD/scenario_sectionkit.log"

keys=(--key 22@300000000)
# SAVE: the FUNC menu opens on its first row.
keys+=(--key 19@360000000 --key 27@365000000 --key 23@420000000)
# KIT, and K2 stored once the save is down.
keys+=(--key 19@700000000 --key 28@705000000 --key 19@760000000 --key 28@765000000)
keys+=(--key 18@840000000 --key 18@900000000 --key 33@960000000)
keys+=(--key 19@1040000000 --key 25@1045000000 --key 30@1120000000)
# CHAIN, entry 2, its KIT page, K2.
keys+=(--key 20@1180000000 --key 9@1240000000 --key 23@1300000000 --key 1@1360000000)
keys+=(--key 9@1420000000 --key 9@1480000000 --turn 0:2@1540000000 --key 30@1600000000)
keys+=(--key 19@1680000000 --key 27@1685000000)
# SET's screen key jumps to the FUNC menu's settings, then DOWN to CHAIN, counted from the menu's
# own order (app/ui_perfmix.hpp, MenuItem; tools/menu_rows.py), so a row added above it does not
# move the walk off CHAIN. From SET the walk stays short whatever the DO part holds.
keys+=(--key 9@1740000000)
downs=$(( $(python3 -B tools/menu_rows.py app/ui_perfmix.hpp MenuItem chain) -
          $(python3 -B tools/menu_rows.py app/ui_perfmix.hpp MenuItem click) ))
for ((i = 0; i < downs; i++)); do
    keys+=(--key "25@$((1780000000 + i * 40000000))")
done
keys+=(--key "23@$((1780000000 + downs * 40000000 + 20000000))")

echo "running the emulator for $CYCLES cycles: a song kit, a section naming it, the chain ..."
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
# The log ring keeps the last 16 lines.
check("song kit stored" in log, "FUNC+DOWN stored K2 in the project's folder", f"log={log}")
check("KIT PAGE" in log, "the screen keys reached SECTION's KIT page", f"log={log}")
check("SECTION 2 K2" in log, "the chain's entry 2 carried its KIT to the engine", f"log={log}")
check("kit landed K2" in log, "the kit read ahead landed on entry 2's boundary", f"log={log}")
check("kit late K2" not in log, "and not after it", f"log={log}")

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

if [ "$rc" -ne 0 ]; then
    echo "SCENARIO FAILED; full log: $LOG" >&2
    exit 1
fi
echo "SCENARIO OK  (log: $LOG)"
