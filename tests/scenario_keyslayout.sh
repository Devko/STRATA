#!/usr/bin/env bash
# KEYS LAYOUT in the emulator (FUNC menu; docs/CONTROLS.md, "The FUNC menu"): the beat running, the
# row switched to SCALE, KEYS opened (HOME twice) and its octave walked, then the row back to PIANO.
#
# What it proves is what the host cannot: the menu row draws and switches on the C674x, and KEYS
# lights its pads from the scale layout (light_piano_pads, app/ui_browsers.hpp) without a crash,
# an overrun or a stall. The emulator has no pads, so the notes and chords a pad plays are
# host-tested (tests/test_ui.cpp, ui_keys_scale_layout_plays_the_key_and_chords_on_a_poly_track).
#
# Observable through Enaga's log (notice_logged): `KEYS SCALE`, then `KEYS PIANO`; `run int` from
# the transport.
#
# Keys (third_party/enaga/include/enaga/abi.h): F5 = 22 (PLAY), F1 = 19, F4 = 27 (HOME), DOWN = 25,
# RIGHT = 18, LEFT = 17, OK = 23, CLR = 30. The row is found by name (tools/menu_rows.py), so a row
# added to the menu does not move it.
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
LOG="$ENAGA_BUILD/scenario_keyslayout.log"

# From SET (the right screen key, 9), which starts on CLICK.
downs=$(( $(python3 -B tools/menu_rows.py app/ui_perfmix.hpp MenuItem keys_layout) -
          $(python3 -B tools/menu_rows.py app/ui_perfmix.hpp MenuItem click) ))
step=40000000

keys=(--key 22@300000000)
# FUNC + HOME, SET, DOWN to KEYS LAYOUT, RIGHT (SCALE), CLR (closed).
at=380000000
open_row() {
    keys+=(--key "19@$at" --key "27@$((at + 5000000))")
    at=$((at + 80000000))
    keys+=(--key "9@$at")
    at=$((at + step))
    for ((i = 0; i < downs; i++)); do
        keys+=(--key "25@$at")
        at=$((at + step))
    done
}
open_row
keys+=(--key "18@$at"); at=$((at + step))
keys+=(--key "30@$at"); at=$((at + step))
# KEYS: HOME twice quickly, then the octave up and back down, a second in the scale layout.
keys+=(--key "27@$at" --key "27@$((at + 30000000))"); at=$((at + 2 * step))
keys+=(--key "18@$at"); at=$((at + step))
keys+=(--key "17@$at"); at=$((at + 372000000))
# Back to PIANO: FUNC + HOME, SET, DOWN to the row, OK, CLR.
open_row
keys+=(--key "23@$at"); at=$((at + step))
keys+=(--key "30@$at"); at=$((at + step))
CYCLES=$((at + 200000000))

echo "running the emulator for $CYCLES cycles: play, KEYS LAYOUT scale, KEYS, piano ..."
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
check("run int" in log, "the transport started", f"log={log}")
check("KEYS SCALE" in log, "the FUNC menu row switched KEYS to the scale", f"log={log}")
check("KEYS PIANO" in log, "OK on the row switched it back to the piano", f"log={log}")
if "KEYS SCALE" in log and "KEYS PIANO" in log:
    check(log.index("KEYS SCALE") < log.index("KEYS PIANO"), "scale first, then piano", f"log={log}")
check("scr KEYS" in log, "HOME twice reached KEYS", f"log={log}")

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

sys.exit(1 if failures else 0)
PY

echo
if [ "$rc" -ne 0 ]; then
    echo "SCENARIO FAILED; full log: $LOG" >&2
    exit 1
fi
echo "SCENARIO OK  (log: $LOG)"
