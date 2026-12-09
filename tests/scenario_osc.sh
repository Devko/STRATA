#!/usr/bin/env bash
# OSC emulator scenario: EDIT's eighth page, the VA machines' oscillators and drive (WAV OS2 SUB
# DRV), draws on the C674x with the real font, on a drum track ("NOT ON THIS MACHINE") and on VA
# POLY, and the reworked VA voice (new resonance curve and limiter, factory BASS and CHORD on the
# OSC page) keeps the default beat inside the load target. One more press reaches the VAs' ANLG
# page (DRF, dsp/va.cpp), past the two empty pages; the factory BASS and CHORD drift (DRF 30 and
# 40), so the load figure is the beat with it on.
#
# This scenario presses keys only (docs/HANDOFF.md, section 2, on what --turn could add), so it does
# not turn OS2 to sync or DRV up: the worst-case voice is measured by the temporary factory edit in
# docs/BUDGET.md ("The OSC page", E13). Compare this run's peak with scenario_factory.sh from
# before the change: the factory sounds no longer run the synced pulse, so it should not rise.
#
# Keys (third_party/enaga/include/enaga/abi.h): F5 = 22 PLAY, F8 = 28 EDIT, SELECT_RIGHT = 9,
# DOWN = 25. The first press comes late: the panel link is not streaming in the first ~200 M
# cycles.
set -euo pipefail

cd "$(dirname "$0")/.."
# shellcheck source=tools/env.sh
source tools/env.sh

CYCLES=950000000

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
LOG="$ENAGA_BUILD/scenario_osc.log"

echo "running the emulator for $CYCLES cycles: play, EDIT to OSC and ANLG on track 7 ..."
python3 -B tools/enaga_cached.py emulate "$STAGE" --cycles "$CYCLES" \
    --key 22@300000000 \
    --key 28@360000000 \
    --key 25@400000000 --key 25@430000000 --key 25@460000000 --key 25@490000000 \
    --key 25@520000000 --key 25@550000000 \
    --key 9@600000000 --key 9@640000000 --key 9@680000000 --key 9@720000000 \
    --key 9@760000000 --key 9@800000000 --key 9@840000000 --key 9@880000000 \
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
# Enaga's emulator keeps the last 16 log lines, and the six DOWN presses log a grid line each, so
# "strata ready" can scroll out. A drawn screen comes only after init(), so it proves the same thing.
check("strata ready" in log or (len(log) == 16 and any(l.startswith("scr ") for l in log)),
      "init() ran to completion")
check("run int" in log, "the transport started", f"log={log}")
check("scr EDIT SRC" in screens, "EDIT opened on SRC", f"screens={screens}")
check("scr EDIT ARP" in screens, "five selection presses passed the ARP page", f"screens={screens}")
check("scr EDIT ENV" in screens, "a sixth reached the ASR page", f"screens={screens}")
check("scr EDIT OSC" in screens, "a seventh reached the OSC page", f"screens={screens}")
check(screens and screens[-1] == "scr EDIT ANLG",
      "an eighth reached ANLG on track 7, VA POLY (the DOWN presses first: a drum's OSC is "
      "stepped over)", f"screens={screens}")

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
print("note: no cache model here. Compare with scenario_factory.sh on the commit before the OSC page:")
print("      the factory BASS and CHORD dropped the always-on synced pulse, so this should not be higher.")

sys.exit(1 if failures else 0)
PY

echo
if [ "$rc" -ne 0 ]; then
    echo "SCENARIO FAILED; full log: $LOG" >&2
    exit 1
fi
echo "SCENARIO OK  (log: $LOG)"
