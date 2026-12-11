#!/usr/bin/env bash
# GEN and EVOLVE in the emulator (core/generate.hpp, core/evolve.hpp; app/ui_trackmenu.hpp): hold
# OK in GRID for the track menu, GENERATE a part on track 1, set EVOLVE to every loop and let it
# turn a few passes, then HOME. emulate.py's --key holds a key for 20 M cycles (54 ms) and the
# menu wants a 500 ms hold, so this drives the emulator from Python, as tools/emulator_screens.py
# does, and collects the log as it goes (the report keeps only its last 16 lines).
#
#   PLAY
#   hold OK (700 ms)        -> "TRACK T1"
#   OK on GENERATE          -> "GEN T1 KICK BOTH" (the kick's own TYPE), the pattern written
#   DOWN to TYPE, RIGHT     -> "TYPE T1 SNARE"; OK on GENERATE -> "GEN T1 SNARE BOTH"
#   TYPE, LEFT              -> "TYPE T1 KICK" again (rows by name, tools/menu_rows.py)
#   DOWN to EVOLVE, RIGHT   -> "EVOLVE T1 1 LOOP"
#   DOWN x2, RIGHT x4, UP x2 -> "MUTATION MIX"
#   7 x (CLR, DOWN, hold OK, RIGHT) -> "EVOLVE T8 1 LOOP": all eight evolving, the worst case
#   four passes             -> "EVOLVE TURN" at least three times
#   DOWN to HOME, OK        -> "HOME: EVOLVE OFF" (T8)
#   CLR                     -> "GRID"
#   PROJECT + STEP 2        -> A02 at the pass's end, seven tracks still evolving: their HOME
#                              bookkeeping runs a track a block after the switch
#                              (Engine::evolve_switch_step), "g<mask> u0" as the undo history goes
#
# Keys (third_party/enaga/include/enaga/abi.h): PLAY 22, OK 23, CLR 30, DOWN 25, RIGHT 18,
# UP 17, LEFT 24, PROJECT 20, STEP 2 33.
set -euo pipefail

cd "$(dirname "$0")/.."
# shellcheck source=tools/env.sh
source tools/env.sh

if [ ! -f "$ENAGA_EMULATOR/cpu.py" ]; then
    echo "SKIP: no emulator at $ENAGA_EMULATOR" >&2
    exit 0
fi

strata_require_toolchain
strata_link_emulator_toolchain
tools/build.sh > /dev/null

STAGE="$ENAGA_BUILD/stage/STRATA"
mkdir -p "$ENAGA_BUILD"
LOG="$ENAGA_BUILD/scenario_gen.log"

echo "running the emulator: GEN and EVOLVE from the GRID track menu ..."
rc=0
python3 -B - "$STAGE" > "$LOG" 2>&1 <<'PY' || rc=$?
import importlib, re, sys
from pathlib import Path

ROOT = Path.cwd()
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "third_party" / "enaga" / "tools"))
import enaga_cached  # noqa: E402
paths = importlib.import_module("paths")
build_app = importlib.import_module("build_app")
enaga_cached.wrap_build_app(build_app, paths)
emulate = importlib.import_module("emulate")
enaga_cached.wrap_emulate(emulate, paths)

M = 1_000_000
MS = emulate.MS
CYCLES_PER_BLOCK = 496_000
PLAY, OK, CLR, DOWN, RIGHT, UP, LEFT, PROJECT, STEP2 = 22, 23, 30, 25, 18, 17, 24, 20, 33

emu = emulate.Emulation(sys.argv[1])
seen = 0
log = []

def collect():
    global seen
    count = emu.word("log_count")
    lines = emu.cpu.read(emu.names["log_lines"], emulate.LOG_LINES * 40)
    first = max(seen, count - emulate.LOG_LINES)
    for i in range(first, count):
        at = (i % emulate.LOG_LINES) * 40
        log.append(lines[at:at + 40].split(b"\0")[0].decode("ascii", "replace"))
    seen = count

done = [0]   # cycles run so far

def go(cycles):
    # In slices, so a pass's worth of log lines never outruns the ring.
    left = int(cycles)
    while left > 0:
        step = min(left, 100 * M)
        result = emu.run(step)
        if result["error"]:
            print(f"  FAIL emulator stopped: {result['error']}")
            sys.exit(1)
        collect()
        done[0] += step
        left -= step

def boot(limit=1500 * M):
    # On until the app has started, then to enaga_cached.first_input_cycle: a key pressed
    # before it listens is lost (tools/emu_drive.py, Drive.boot).
    while "strata ready" not in log and done[0] < limit:
        go(10 * M)
    if "strata ready" not in log:
        print(f"  FAIL the app never said strata ready in {limit // M} M cycles")
        sys.exit(1)
    go(enaga_cached.first_input_cycle(done[0]) - done[0])

def tap(key, hold=12 * M):
    emu.key(key, True); go(hold); emu.key(key, False); go(14 * M)

failures = []

def check(ok, label, detail=""):
    print(f"  {'ok  ' if ok else 'FAIL'} {label}{'  ' + detail if detail else ''}")
    if not ok:
        failures.append(label)

def index(line, after=-1):
    for i in range(after + 1, len(log)):
        if log[i] == line:
            return i
    return -1

PASS = 2000 * MS                     # one pass of the boot pattern: 16 steps at 120 BPM

boot()
tap(PLAY)
go(200 * M)

emu.key(OK, True); go(700 * MS); emu.key(OK, False); go(14 * M)
opened = index("TRACK T1")
check(opened >= 0, "a held OK in GRID opened the track menu", f"log={log[-12:]}")

import menu_rows  # noqa: E402
def row(name):
    return menu_rows.down("app/ui_trackmenu.hpp", "TrackRow", name)

edits_before = len([l for l in log if re.match(r"g[0-9a-fA-F]+ u[1-9]", l)])
tap(OK)
gen = index("GEN T1 KICK BOTH", opened)
check(gen > opened, "OK on GENERATE generated a KICK part on track 1", f"log={log[-12:]}")
go(100 * M)
edits = [l for l in log if re.match(r"g[0-9a-fA-F]+ u[1-9]", l)]
check(len(edits) > edits_before, "the pattern was written, one undo level", f"edits={edits}")

# TYPE: the track's own, one row down. RIGHT is SNARE, GEN writes one, LEFT puts KICK back.
for _ in range(row("type")):
    tap(DOWN)
tap(RIGHT)
snare = index("TYPE T1 SNARE", gen)
check(snare > gen, "RIGHT on TYPE chose SNARE", f"log={log[-12:]}")
go(20 * M)
for _ in range(row("type")):
    tap(UP)
tap(OK)
gen = index("GEN T1 SNARE BOTH", snare)
check(gen > snare, "OK on GENERATE wrote a SNARE part", f"log={log[-12:]}")
for _ in range(row("type")):
    tap(DOWN)
tap(LEFT)
check(index("TYPE T1 KICK", gen) > gen, "LEFT on TYPE put KICK back", f"log={log[-12:]}")
go(20 * M)

for _ in range(row("evolve") - row("type")):
    tap(DOWN)
tap(RIGHT)
evolve = index("EVOLVE T1 1 LOOP", gen)
# MUTATION two rows down: VELOCITY + 4 is MIX, a different kind each turn. Back up to EVOLVE.
tap(DOWN); tap(DOWN)
for _ in range(4):
    tap(RIGHT)
mix = index("MUTATION MIX", evolve)
check(mix > evolve, "RIGHT on MUTATION reached MIX", f"log={log[-12:]}")
tap(UP); tap(UP)
check(evolve > gen, "RIGHT on EVOLVE set every loop", f"log={log[-12:]}")
# The worst case: every track evolving, every pass. The emulator has no pads, so for each track:
# CLR, DOWN in GRID (the next track), hold OK again (the menu keeps its row), RIGHT.
for _ in range(7):
    tap(CLR)
    tap(DOWN)
    emu.key(OK, True); go(700 * MS); emu.key(OK, False); go(14 * M)
    tap(RIGHT)
eighth = index("EVOLVE T8 1 LOOP", evolve)
check(eighth > evolve, "EVOLVE went on for all eight tracks", f"log={log[-12:]}")

go(4 * PASS)
turns = [i for i in range(evolve + 1, len(log)) if log[i] == "EVOLVE TURN"]
check(len(turns) >= 3, "EVOLVE turned once a pass", f"turns={len(turns)}")

for _ in range(row("home") - row("evolve")):
    tap(DOWN)
tap(OK)
home = index("HOME: EVOLVE OFF", eighth)
check(home > eighth, "OK on HOME took T8 back and stopped it", f"log={log[-12:]}")

tap(CLR)
check(index("GRID", home) > home, "CLR closed the menu", f"log={log[-8:]}")
go(200 * M)

# A pattern switch with seven tracks evolving (T8 went HOME): PROJECT held, STEP 2 queues A02 for
# the pass's end. The switch clears the undo history, which the log says as "g<mask> u0".
grid = len(log)
emu.key(PROJECT, True); go(5 * M); emu.key(STEP2, True); go(15 * M)
emu.key(STEP2, False); go(5 * M); emu.key(PROJECT, False); go(25 * M)
go(PASS + 200 * M)
switched = [l for l in log[grid:] if re.match(r"g[0-9a-fA-F]+ u0$", l)]
check(bool(switched), "PROJECT + STEP 2 switched to A02 with seven tracks evolving", f"log={log[-12:]}")

report = emu.report()
check(report.get("app_status") == "APP RUNNING", "app is running",
      f'status={report.get("app_status")!r}')
check(not report.get("crash_reason"), "no crash", f'reason={report.get("crash_reason")!r}')
check("run int" in log, "the transport started")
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
print("log:", log)
sys.exit(1 if failures else 0)
PY

cat "$LOG" | grep -v "^log:" || true
echo
if [ "$rc" -ne 0 ]; then
    echo "SCENARIO FAILED; full log: $LOG" >&2
    exit 1
fi
echo "SCENARIO OK  (log: $LOG)"
