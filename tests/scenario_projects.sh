#!/usr/bin/env bash
# Project browser emulator scenario: save the project, SAVE AS a second one, then RENAME the
# first and DELETE it from PROJECTS' file menu (a held OK on a project: RENAME, DELETE, COLLECT;
# app/ui_browsers.hpp, the second review's proposal 8).
#
# Observable through Enaga's log: app/storage.cpp logs `saved`, `renamed` and `deleted` (or
# `rename failed <why>`, `delete failed <why>`), and app/app.hpp `scr PROJECT PROJECTS` when the
# page shows. It proves the rename's copy and the delete's listing run on the C674x against a
# FAT image, and that the RENAME entry and the delete question draw with the real font.
#
# The sequence, and the names it makes. The project starts as DEFAULT:
#   FUNC + HOME, OK             save DEFAULT
#   PROJECT, SELECT_RIGHT x4    the PROJECTS page (DEFAULT, the open one, under the cursor)
#   FUNC + DOWN, UP, OK         SAVE AS: the first letter D -> E, so EEFAULT, now the open one
#   UP                          the cursor onto DEFAULT (the list is sorted: DEFAULT, EEFAULT)
#   hold OK, OK                 the file menu's first row, RENAME
#   DOWN, OK                    DEFAULT -> CEFAULT
#   UP                          the cursor onto CEFAULT, once the list is read again
#   hold OK, DOWN, OK           the file menu's DELETE ("OK TWICE: DELETE")
#   OK, OK                      DELETE CEFAULT
#
# emulate.py's --key holds a key for 54 ms and the file menu wants OK held 500 ms, so this drives
# the emulator from Python (tools/emu_drive.py). Each card job gets 400 M cycles (about a second)
# before the next key, far more than eleven files take.
#
# The card is 8 MiB, not emulate.py's default 4: APP.ENA (1.69 MB with cl6x) plus three copies of
# a project (about 0.8 MB each: the save, SAVE AS and the rename's copy) filled 4 MiB, and the
# rename failed CARD FULL with cl6x only, whose image is the larger (2026-11-28).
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
LOG="$ENAGA_BUILD/scenario_projects.log"

echo "running the emulator: play, save, SAVE AS, rename, delete ..."
rc=0
python3 -B - "$STAGE" > "$LOG" 2>&1 <<'PY' || rc=$?
import sys
from pathlib import Path

sys.path.insert(0, str(Path.cwd() / "tools"))
import emu_drive  # noqa: E402
from emu_drive import M, MS, F1, F3, F4, PLAY, OK, UP, DOWN  # noqa: E402

SELECT_RIGHT, PUSH_B = 9, 0

d = emu_drive.Drive(sys.argv[1], card_mib=8)

def hold_ok():
    # The file menu opens on OK held kSlotMenuHoldMs (500 ms); 700 is well past it.
    d.emu.key(OK, True)
    d.go(700 * MS)
    d.emu.key(OK, False)
    d.go(14 * M)

d.boot()
d.tap(PLAY)
d.go(60 * M)
d.chord(F1, F4)                      # the FUNC menu, on SAVE
d.tap(OK)
d.go(240 * M)
d.tap(F3)                            # PROJECT
for _ in range(4):
    d.tap(SELECT_RIGHT)              # ... to PROJECTS
d.chord(F1, DOWN)                    # SAVE AS
d.tap(UP)                            # D -> E
d.tap(OK)
d.go(400 * M)
d.tap(UP)                            # the cursor onto DEFAULT
# The menu's notices are not logged (notice, not notice_logged): `renamed` and `deleted` below
# are what show each row was reached.
hold_ok()
d.tap(OK)                            # RENAME, the first row
d.tap(DOWN)                          # D -> C
d.tap(OK)
d.go(430 * M)
d.tap(UP)                            # the cursor onto CEFAULT
hold_ok()
d.tap(DOWN)                          # DELETE, the second row
d.tap(OK)                            # "OK TWICE: DELETE"
d.tap(OK)
d.tap(OK)
d.go(400 * M)

log = d.log
d.check("renamed" in log, "the file menu's RENAME, DOWN, OK renamed DEFAULT", f"log={log[-16:]}")
d.check("deleted" in log, "the file menu's DELETE, OK twice deleted it", f"log={log[-16:]}")
if any(line.startswith(("rename failed", "delete failed", "save failed")) for line in log):
    print("        a card job failed; the reason is on the line. NO CARD or FULL means the")
    print("        emulator's FAT image, not the browser.")

d.common_checks(min_blocks=1000)
print("note: no cache model here. The copy and the delete run in the main loop, a file a pass,")
print("      and must not cost the audio a block: the overrun check is the one that matters.")
sys.exit(d.finish())
PY

cat "$LOG" | grep -v "^log:" || true
echo
if [ "$rc" -ne 0 ]; then
    echo "SCENARIO FAILED; full log: $LOG" >&2
    exit 1
fi
echo "SCENARIO OK  (log: $LOG)"
