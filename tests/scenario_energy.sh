#!/usr/bin/env bash
# ENERGY in the emulator (core/energy.hpp; docs/CONTROLS.md, "ENERGY"): FUNC + turn VALUE, on every
# screen, thins every track down to a breakdown, stops on rest when turned back, and fills the beat with
# ghosts at the top. The emulator holds a key for 20 M cycles, and a turn of n detents takes 12 ms
# a detent, so a FUNC press with a turn 2 M cycles later is FUNC + turn; each detent is its own
# click, so the detent at rest stops exactly the click that lands on it. The notices are logged
# (app/app.hpp, notice_logged). What each position plays is tests/test_energy.cpp's; this proves
# the path runs on the C674x under the load target, with ghosts on every track that takes them
# at +64, and that PERFORM draws with the marks.
#
# The app logs a notice for every detent and the emulator's report keeps only the newest 16 log
# lines, so the walk is two runs, each short enough to keep what it checks:
#
#   run "walk" (1.0 G cycles), on GRID
#     PLAY
#     FUNC + turn VALUE -3   -> "ENERGY -2", "-4", "-6"
#     FUNC + turn VALUE +3   -> "-4", "-2", "ENERGY 0": the click onto rest
#     FUNC + turn VALUE -2   -> "ENERGY -4" again
#     turn VALUE -1, FUNC up -> "ENERGY -6": VALUE was still turning (a turn keeps its layer for
#                               250 ms of rest, about 93 M cycles), so not the tempo
#     turn VALUE -1, rested  -> the tempo (not logged): no "ENERGY -8"
#   run "peak" (1.9 G cycles), in PERFORM, where VALUE alone is the morph
#     PLAY, FUNC + MIXER     -> PERFORM
#     FUNC + turn VALUE +36  -> "ENERGY +64", left on to the end: the load with the ghosts.
#                               +36, not +32: the emulator holds each encoder phase 3 ms and
#                               Enaga's decoder counts a detent only on phase 0, so a main-loop
#                               pass over 3 ms loses one (two of 32 here); ENERGY stops at +64
#   run "load" (about 1.5 G cycles: the walk to LOAD DEMO is counted)
#     PLAY, FUNC + MIXER     -> PERFORM
#     FUNC + turn VALUE -5   -> "ENERGY -10" (or short of it: any ENERGY below rest)
#     FUNC + HOME, DOWN to LOAD DEMO (tools/menu_rows.py), OK, OK -> the demo loads
#     FUNC + turn VALUE +1   -> "ENERGY +2": the load put ENERGY back to rest, so the click
#                               starts from 0 and not from -10
#
# -64 and the order the tracks thin in are tests/test_energy.cpp's.
#
# Keys (third_party/enaga/include/enaga/abi.h): F5 = 22, F1 = 19, F7 = 21, F4 = 27, DOWN = 25,
# OK = 23; VALUE's encoder is 4. The
# first press must come LATE (tests/scenario_m1.sh).
set -euo pipefail

cd "$(dirname "$0")/.."
# shellcheck source=tools/env.sh
source tools/env.sh

# Both runs together, for tools/scenarios.sh's longest-first order.
CYCLES=4100000000
export CYCLES
if [ $# -gt 0 ]; then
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
LOG="$ENAGA_BUILD/scenario_energy.log"
LOG_WALK="$ENAGA_BUILD/scenario_energy_walk.log"
LOG_LOAD="$ENAGA_BUILD/scenario_energy_load.log"
: > "$LOG"

emulate() {   # emulate LOGFILE CYCLES KEYS...
    local out="$1" cycles="$2"
    shift 2
    python3 -B tools/enaga_cached.py emulate "$STAGE" --cycles "$cycles" "$@" > "$out" 2>&1 || {
        echo "FAIL: emulate.py exited non-zero" >&2
        tail -30 "$out" >&2
        exit 1
    }
}

echo "running the emulator: ENERGY down and back to rest ..."
emulate "$LOG_WALK" 1000000000 \
    --key 22@300000000 \
    --key 19@460000000 --turn 4:-3@462000000 \
    --key 19@600000000 --turn 4:3@602000000 \
    --key 19@740000000 --turn 4:-2@742000000 \
    --turn 4:-1@790000000 \
    --turn 4:-1@930000000

echo "running the emulator: ENERGY at +64 ..."
emulate "$LOG" 1900000000 \
    --key 22@300000000 \
    --key 19@380000000 --key 21@385000000 \
    --key 19@460000000 --turn 4:36@462000000

echo "running the emulator: ENERGY across LOAD DEMO ..."
# DOWN from SAVE to LOAD DEMO: counted from the FUNC menu's own order.
load_keys=(--key 22@300000000
           --key 19@380000000 --key 21@385000000
           --key 19@460000000 --turn 4:-5@462000000
           --key 19@560000000 --key 27@565000000)
downs=$(python3 -B tools/menu_rows.py app/ui_perfmix.hpp MenuItem demo)
for ((i = 0; i < downs; i++)); do
    load_keys+=(--key "25@$((640000000 + i * 30000000))")
done
ok_at=$((640000000 + downs * 30000000 + 40000000))
load_keys+=(--key "23@$ok_at" --key "23@$((ok_at + 60000000))")
load_keys+=(--key "19@$((ok_at + 300000000))" --turn "4:1@$((ok_at + 302000000))")
emulate "$LOG_LOAD" "$((ok_at + 500000000))" "${load_keys[@]}"

rc=0
python3 - "$LOG_WALK" "$LOG" "$LOG_LOAD" <<'PY' || rc=$?
import json, os, re, sys

CYCLES_PER_BLOCK = 496_000

failures = []

def check(ok, label, detail=""):
    print(f"  {'ok  ' if ok else 'FAIL'} {label}{'  ' + detail if detail else ''}")
    if not ok:
        failures.append(label)

def load(path):
    text = open(path).read()
    match = re.search(r'^\{.*?^\}', text, re.S | re.M)
    if not match:
        check(False, f"a JSON report in {path}")
        return {}
    return json.loads(match.group(0))

def common(report, label):
    log = report.get("log", [])
    check(report.get("app_status") == "APP RUNNING", f"{label}: app is running",
          f'status={report.get("app_status")!r}')
    check(not report.get("crash_reason"), f"{label}: no crash",
          f'reason={report.get("crash_reason")!r}')
    # ENERGY writes nothing: an edit would log the pattern at u1 or later.
    check(not any(re.match(r"g[0-9a-f]+ u[1-9]", l) for l in log),
          f"{label}: the pattern was never written", f"log={log}")
    blocks = report.get("audio_blocks", 0)
    check(blocks > 1000, f"{label}: audio ran throughout", f"blocks={blocks}")
    check(report.get("audio_overruns", -1) == 0, f"{label}: no audio overruns",
          f'overruns={report.get("audio_overruns")}')
    return log

def index(log, line, after=-1):
    for i in range(after + 1, len(log)):
        if log[i] == line:
            return i
    return -1

walk = load(sys.argv[1])
log = common(walk, "walk")
check("scr PERFORM" not in log, "walk: on GRID, not PERFORM", f"log={log}")
down = index(log, "ENERGY -6")
rest = index(log, "ENERGY 0", down)
again = index(log, "ENERGY -4", rest)
check(down >= 0, "walk: FUNC + turn VALUE took ENERGY down to -6", f"log={log}")
check(rest > down, "walk: turning back landed on rest", f"log={log}")
check(again > rest, "walk: and down again from it", f"log={log}")
check("ENERGY +2" not in log, "walk: never past rest", f"log={log}")
held = index(log, "ENERGY -6", again)
check(held > again, "walk: a click just after FUNC came up stayed on ENERGY", f"log={log}")
check("ENERGY -8" not in log, "walk: a turn after a rest was the tempo again", f"log={log}")

peak_run = load(sys.argv[2])
log = common(peak_run, "peak")
check("scr PERFORM" in log, "peak: FUNC + MIXER reached PERFORM", f"log={log}")
check("ENERGY +64" in log, "peak: FUNC + turn VALUE took ENERGY to +64", f"log={log}")
check("ENERGY +66" not in log, "peak: and it stopped there", f"log={log}")

load_run = load(sys.argv[3])
log = common(load_run, "load")
# Whatever the turn down reached (a dropped detent leaves it at -8), the first ENERGY notice
# after the load is the click up from rest.
energy = [i for i, l in enumerate(log) if l.startswith("ENERGY ")]
downs = [i for i in energy if log[i].startswith("ENERGY -")]
check(bool(downs), "load: ENERGY below rest before the load", f"log={log}")
later = [i for i in energy if downs and i > downs[-1]]
check(bool(later) and log[later[0]] == "ENERGY +2",
      "load: after LOAD DEMO the first click up reads +2, from rest", f"log={log}")

peak = peak_run.get("audio_cycles_peak", 0)
percent = 100.0 * peak / CYCLES_PER_BLOCK
check(percent > 5.0, "the beat was sounding", f"{percent:.2f}% peak")
# The 60% target is set for the cl6x build that ships (CLAUDE.md). GCC-only, ghosts on every
# track read ~61% (2026-11-28), so that build gets its own tripwire, as scenario_genload's does:
# a regression guard, not the budget.
gcc_only = os.environ.get("ENAGA_TI_CGT") == "none"
target = 70.0 if gcc_only else 60.0
check(percent < target, f"load is under {target:.0f}% ({'GCC-only' if gcc_only else 'cl6x'})",
      f"{percent:.2f}% peak")

print()
print(f"emulator peak load: {percent:.2f}%  ({peak} of {CYCLES_PER_BLOCK} cycles, "
      f"{peak_run.get('audio_blocks', 0)} blocks)")

sys.exit(1 if failures else 0)
PY

echo
if [ "$rc" -ne 0 ]; then
    echo "SCENARIO FAILED; logs: $LOG_WALK $LOG $LOG_LOAD" >&2
    exit 1
fi
echo "SCENARIO OK  (logs: $LOG_WALK $LOG $LOG_LOAD)"
