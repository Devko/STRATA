#!/usr/bin/env bash
# ADD SAMPLES in the emulator: the sample pack as the Enaga Apps page installs it (two packs in
# /ENAGA/DATA/STRATA/PACKS, tools/sample_pack.py) copied into /SAMPLES/STRATA from PROJECTS' file
# menu while the factory beat plays, then asked for again.
#
# Observable through Enaga's log: app/storage.cpp logs `samples added <n> there <m>` (or
# `samples failed <why>`, `samples: no pack`). It proves the 201 copies, 17.7 MB read from the
# packs at their offsets and written through FatFs on the C674x, run a chunk a main-loop pass
# without costing the audio a block, and that a second run finds them all whole.
#
#   PLAY                            the beat runs
#   PROJECT, SELECT_RIGHT x4        the PROJECTS page
#   hold OK, UP, OK                 the file menu, round the bottom to ADD SAMPLES (FileRow)
#   (wait)                          `samples added 201 there 0`
#   hold OK, UP, OK                 again: `samples added 0 there 201`
#
# The card is 64 MiB (a power of two, as card.py wants): APP.ENA, the 17.7 MB of packs and the
# 17.7 MB of copies. emulate.py's --key holds a key for 54 ms and the file menu wants OK held
# 500 ms, so this drives the emulator from Python (tools/emu_drive.py), as
# tests/scenario_starters.sh does.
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
PACKS="$ENAGA_BUILD/samplepack"
mkdir -p "$ENAGA_BUILD"
LOG="$ENAGA_BUILD/scenario_samplepack.log"
rm -rf "$PACKS"
python3 -B tools/sample_pack.py --check --out "$PACKS" > /dev/null

echo "running the emulator: play, ADD SAMPLES twice ..."
rc=0
python3 -B - "$STAGE" "$PACKS" > "$LOG" 2>&1 <<'PY' || rc=$?
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path.cwd() / "tools"))
import emu_drive  # noqa: E402
from emu_drive import M, MS, F3, PLAY, OK, UP  # noqa: E402
import menu_rows  # noqa: E402

SELECT_RIGHT = 9
packs = Path(sys.argv[2])

# The packs where Install puts them, under the names enaga-app.json gives them.
card = {}
for app in json.loads(Path("enaga-app.json").read_text())["apps"]:
    for f in app.get("files", []):
        card[f"/ENAGA/DATA/{app['folder']}/{f['path']}"] = packs / f["asset"]

d = emu_drive.Drive(sys.argv[1], card_mib=64, card_files=card)

def hold_ok():
    # The file menu opens on OK held kSlotMenuHoldMs (500 ms); 700 is well past it.
    d.emu.key(OK, True)
    d.go(700 * MS)
    d.emu.key(OK, False)
    d.go(50 * MS)

def add_samples():
    hold_ok()
    for _ in range(menu_rows.up("app/ui_browsers.hpp", "FileRow", "samples")):
        d.tap(UP)                    # round the bottom to ADD SAMPLES
    d.tap(OK)

def wait_for(prefix, limit, after=0):
    waited = 0
    while waited < limit and not any(line.startswith(prefix) for line in d.log[after:]):
        d.go(100 * M)
        waited += 100 * M

d.boot()
d.tap(PLAY)
d.go(60 * M)
d.tap(F3)                            # PROJECT
for _ in range(4):
    d.tap(SELECT_RIGHT)              # ... to PROJECTS
d.go(100 * M)
add_samples()
wait_for("samples", 120000 * M)
said = [line for line in d.log if line.startswith("samples")]
d.check(said[-1:] == ["samples added 201 there 0"] if said else False,
        "ADD SAMPLES copied all 201", f"log={said or d.log[-16:]}")
d.go(200 * M)
mark = len(d.log)
add_samples()
wait_for("samples", 4000 * M, mark)
said = [line for line in d.log[mark:] if line.startswith("samples")]
d.check(said[-1:] == ["samples added 0 there 201"] if said else False,
        "a second ADD SAMPLES finds them all", f"log={said or d.log[-16:]}")

d.common_checks(min_blocks=1000)
print("note: the copies run in the main loop, a 2 MiB chunk at a time in Enaga's file queue,")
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
