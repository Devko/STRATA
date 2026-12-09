#!/usr/bin/env bash
# HAT's CYM page in the emulator (2026-11-29): EDIT's ENV page draws on the C674x as CYM on a
# HAT track, and the default beat with the closed hat's tail band turned up (TLV, TDC) stays
# inside the target. SNARE's CLAP page is the same page on another machine and costs nothing
# but a random draw a burst, so the hat's tail, an SVF and an envelope a voice, is the one to
# measure (docs/BUDGET.md, "SNARE's CLAP and HAT's CYM"). Then the page after it, AIR
# (2026-12-09), turned up on the same hat, whose NOI the factory CLOSED has: the noise splits
# around the band-pass in its own back loop, so the run measures both on at once. SNARE's BND
# (the CLAP page's D) costs nothing: it only picks the band's Q.
#
#   PLAY, EDIT (track 1), DOWN x2   -> track 3, the closed hat
#   SELECT_RIGHT x6                 -> SRC FLTR AMP FX LFO ARP ENV: scr EDIT CYM
#   turn A 30, turn B 30            -> TLV and TDC about 60 of 127: a tail of about 1.3 s
#   SELECT_RIGHT, turn A 40         -> scr EDIT AIR, AIR about 80 of 127
#
# Keys (third_party/enaga/include/enaga/abi.h): F5 = 22, F8 = 28 (EDIT), DOWN = 25,
# SELECT_RIGHT = 9. Encoders 0 and 1 are A and B. The first press must come LATE
# (tests/scenario_m1.sh).
set -euo pipefail

cd "$(dirname "$0")/.."
# shellcheck source=tools/env.sh
source tools/env.sh

CYCLES=2300000000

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
LOG="$ENAGA_BUILD/scenario_cym.log"

keys=(--key 22@300000000 --key 28@380000000 --key 25@440000000 --key 25@500000000)
for i in 0 1 2 3 4 5; do keys+=(--key "9@$((560000000 + i * 60000000))"); done
keys+=(--turn 0:30@960000000 --turn 1:30@1200000000)
keys+=(--key 9@1440000000 --turn 0:40@1520000000)

echo "running the emulator for $CYCLES cycles: play, EDIT CYM on track 3, TLV and TDC up, AIR up ..."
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
# Enaga's log ring keeps the last 16 lines, and this scenario logs more than that, so "strata
# ready" can scroll out. A drawn screen comes only after init(), so it proves the same thing.
check("strata ready" in log or (len(log) == 16 and any(l.startswith("scr ") for l in log)),
      "init() ran to completion")
check("run int" in log, "the transport started", f"log={log}")

screens = [line for line in log if line.startswith("scr ")]
check(bool(screens), "the screen was logged at all", f"log={log}")

# The page drew.
check("scr EDIT CYM" in screens, "drew EDIT CYM", f"screens={screens}")
check(bool(screens) and screens[-1] == "scr EDIT AIR", "the next page is AIR", f"screens={screens}")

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
