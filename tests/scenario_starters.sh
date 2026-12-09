#!/usr/bin/env bash
# ADD STARTERS in the emulator: the starter projects built into the app (core/starterpack.hpp)
# written to the card from PROJECTS' file menu while the factory beat plays, then one of them
# opened.
#
# Observable through Enaga's log: app/storage.cpp logs `starters added <n> there <m>` (or
# `starters failed <why>`) and `loaded`. It proves the unpack and the 110 saves run on the C674x
# against a FAT image, one file a main-loop pass, without costing the audio a block, and that a
# written starter opens there.
#
#   PLAY                            the beat runs
#   PROJECT, SELECT_RIGHT x4        the PROJECTS page, empty: "HOLD OK: ADD STARTERS"
#   hold OK, UP x2, OK              the file menu, round the bottom to ADD STARTERS (FileRow)
#   (wait)                          `starters added 10 there 0`
#   FUNC + UP                       the list read again; the cursor on the first, BREAKS
#   OK, OK                          open it: `loaded`
#
# The card is 32 MiB (a power of two, as card.py wants): APP.ENA and 8.1 MB of starters.
# emulate.py's --key holds a key for 54 ms and the file menu wants OK held 500 ms, so this drives
# the emulator from Python (tools/emu_drive.py), as tests/scenario_projects.sh does.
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
LOG="$ENAGA_BUILD/scenario_starters.log"

echo "running the emulator: play, ADD STARTERS, open one ..."
rc=0
python3 -B - "$STAGE" > "$LOG" 2>&1 <<'PY' || rc=$?
import sys
from pathlib import Path

sys.path.insert(0, str(Path.cwd() / "tools"))
import emu_drive  # noqa: E402
from emu_drive import M, MS, F1, F3, PLAY, OK, UP  # noqa: E402
import menu_rows  # noqa: E402

SELECT_RIGHT = 9

d = emu_drive.Drive(sys.argv[1], card_mib=32)

def hold_ok():
    # The file menu opens on OK held kSlotMenuHoldMs (500 ms); 700 is well past it.
    d.emu.key(OK, True)
    d.go(700 * MS)
    d.emu.key(OK, False)
    d.go(14 * M)

def wait_for(prefix, limit):
    waited = 0
    while waited < limit and not any(line.startswith(prefix) for line in d.log):
        d.go(100 * M)
        waited += 100 * M

d.boot()
d.tap(PLAY)
d.go(60 * M)
d.tap(F3)                            # PROJECT
for _ in range(4):
    d.tap(SELECT_RIGHT)              # ... to PROJECTS
d.go(100 * M)
hold_ok()
for _ in range(menu_rows.up("app/ui_browsers.hpp", "FileRow", "starters")):
    d.tap(UP)                        # round the bottom to ADD STARTERS
d.tap(OK)
wait_for("starters ", 20000 * M)
added = [line for line in d.log if line.startswith("starters ")]
d.check(added[-1:] == ["starters added 10 there 0"] if added else False,
        "ADD STARTERS wrote all ten", f"log={added or d.log[-16:]}")
d.go(200 * M)
d.chord(F1, UP)                      # read the list again (the add rereads it too)
d.go(300 * M)
d.tap(OK)                            # the first, BREAKS: OK twice opens
d.tap(OK)
wait_for("loaded", 2000 * M)
d.check("loaded" in d.log, "a written starter opens", f"log={d.log[-16:]}")

d.common_checks(min_blocks=1000)
print("note: the saves run in the main loop, a file a pass, and must not cost the audio a")
print("      block: the overrun check is the one that matters.")
sys.exit(d.finish())
PY

cat "$LOG" | grep -v "^log:" || true
echo
if [ "$rc" -ne 0 ]; then
    echo "SCENARIO FAILED; full log: $LOG" >&2
    exit 1
fi
echo "SCENARIO OK  (log: $LOG)"
