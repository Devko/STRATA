#!/usr/bin/env bash
# Zones built on the unit (app/ui_zones.hpp, zones PR 3), with the factory beat running: the
# track menu's ZONES on track 8 (the factory LOOP, a SAMPLE track with no file), push D into
# SAMPLES, FUNC + OK on two files, back to ZONES, zone 1 set to BAR 1 (dsp/sample.cpp keeps it on
# the bar lines while the factory trigs play it), zone 2 removed:
#
#   PLAY, DOWN x7                    -> track 8 selected
#   hold OK, UP to ZONES, OK         -> `ZONES T8` (no zones yet)
#   push D                           -> `zones samples`: SAMPLES at /SAMPLES, `browse listed`
#   FUNC + OK, DOWN, FUNC + OK       -> `ZONE 1/16 ADDED`, `ZONE 2/16 ADDED`, then `zones 2`
#   CLR, CLR                         -> the top of SAMPLES, then `ZONES T8` again
#   RIGHT x2                         -> zone 1 MODE BAR 1 (Cmd::zone_set)
#   DOWN, OK held, OK held           -> `zone removed`, then `zones 1` (removal is OK held,
#                                       asked twice: CLR is back, review 2026-11-30 proposal 5)
#   CLR                              -> `TRACK MENU`
#
# The menu opens on OK held 500 ms, longer than emulate.py's --key holds, so this drives the
# emulator through tools/emu_drive.py; the card files go in through Emulation's card_files.
# The emulator cannot read the screen, so the checks are the app's logged notices and the
# loader's `zones <n>` line (app/storage.cpp). Each add reloads the track while the beat plays:
# an overrun here is a slow load or widen, a crash a read past the range.
#
# Keys (third_party/enaga/include/enaga/abi.h): PUSH_D = 3, F1 (FUNC) = 19.
set -euo pipefail

cd "$(dirname "$0")/.."
# shellcheck source=tools/env.sh
source tools/env.sh

CYCLES=4200000000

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
LOG="$ENAGA_BUILD/scenario_zoneedit.log"
WAVS="$ENAGA_BUILD/scenario_zoneedit"
mkdir -p "$WAVS"

python3 - "$WAVS" <<'PY'
import math, struct, sys, wave
out = sys.argv[1]

def write(name, rate, channels, seconds, freq, decay):
    frames = int(rate * seconds)
    data = bytearray()
    for i in range(frames):
        env = math.exp(-decay * i / rate)
        v = int(14000 * env * math.sin(2 * math.pi * freq * i / rate))
        for c in range(channels):
            data += struct.pack("<h", v if c == 0 else -v)
    with wave.open(f"{out}/{name}", "wb") as w:
        w.setnchannels(channels)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(bytes(data))

write("ZA.WAV", 48000, 1, 1.00, 220.0, 0.5)      # a loop: zone 1, set to BAR 1
write("ZB.WAV", 44100, 2, 0.25, 440.0, 18.0)     # a stereo hit, resampled: zone 2, removed
PY

echo "running the emulator for $CYCLES cycles: PLAY, track 8, ZONES, add two, BAR 1, remove one ..."
rc=0
python3 -B - "$STAGE" "$CYCLES" "$WAVS" > "$LOG" 2>&1 <<'PY' || rc=$?
import sys
from pathlib import Path
sys.path.insert(0, "tools")
import emu_drive  # noqa: E402
from emu_drive import Drive, M, MS, PLAY, OK, UP, DOWN, RIGHT, CLR, F1, track_menu_up  # noqa: E402

PUSH_D = 3
cycles = int(sys.argv[2])
wavs = Path(sys.argv[3])
card = {"/SAMPLES/ZA.WAV": wavs / "ZA.WAV", "/SAMPLES/ZB.WAV": wavs / "ZB.WAV"}

# Drive builds its Emulation with the stage alone: the two WAVs go on the card through this.
plain = emu_drive.emulate.Emulation
emu_drive.emulate.Emulation = lambda stage: plain(stage, card_files=card)

d = Drive(sys.argv[1])


def wait_for(line, after=-1, limit=600 * M):
    """On until `line` is logged after index `after`, at most `limit` cycles; its index or -1."""
    end = d.cycle + limit
    while d.index(line, after) < 0 and d.cycle < end:
        d.go(10 * M)
    return d.index(line, after)


def last_zones():
    lines = [line for line in d.log if line.startswith("zones ") and line != "zones samples"]
    return lines[-1] if lines else None


d.boot()
d.tap(PLAY)
for _ in range(7):                   # track 8
    d.tap(DOWN)
    d.go(34 * M)
d.track_menu()
d.check(d.index("TRACK T8") >= 0, "a held OK in GRID opened the track menu on T8",
        f"log={d.log[-12:]}")
for _ in range(track_menu_up("zones")):
    d.tap(UP)
d.tap(OK)
opened = wait_for("ZONES T8", limit=60 * M)
d.check(opened >= 0, "OK on ZONES opened the zones of T8", f"log={d.log[-12:]}")

d.tap(PUSH_D)
listed = wait_for("browse listed", d.index("zones samples"))
d.check(d.index("zones samples") >= 0 and listed >= 0, "push D opened SAMPLES and it listed",
        f"log={d.log[-12:]}")
d.chord(F1, OK)
d.check(wait_for("ZONE 1/16 ADDED", limit=60 * M) >= 0, "FUNC + OK added zone 1",
        f"log={d.log[-12:]}")
d.tap(DOWN)
d.chord(F1, OK)
d.check(wait_for("ZONE 2/16 ADDED", limit=60 * M) >= 0, "FUNC + OK added zone 2",
        f"log={d.log[-12:]}")
end = d.cycle + 800 * M
while last_zones() != "zones 2" and d.cycle < end:
    d.go(10 * M)
d.check(last_zones() == "zones 2", "the track loaded both zones", f"last={last_zones()}")

d.tap(CLR)                           # up to the top of SAMPLES
d.go(60 * M)
d.tap(CLR)                           # and back to ZONES
d.check(wait_for("ZONES T8", opened, limit=60 * M) >= 0, "CLR at the top went back to ZONES",
        f"log={d.log[-12:]}")

d.tap(RIGHT)                         # the cursor kept zone 1:                         # ONE, LOOP,
d.tap(RIGHT)                         # BAR 1
d.go(1400 * M)                       # two bars of the beat playing it

d.tap(DOWN)                          # zone 2
d.tap(OK, hold=700 * MS)             # held past 500 ms: HOLD AGAIN: REMOVE 2
d.tap(OK, hold=700 * MS)
d.check(wait_for("zone removed", limit=60 * M) >= 0, "OK held twice removed zone 2",
        f"log={d.log[-12:]}")
end = d.cycle + 800 * M
while last_zones() != "zones 1" and d.cycle < end:
    d.go(10 * M)
d.check(last_zones() == "zones 1", "the track reloaded with one zone", f"last={last_zones()}")
d.tap(CLR)
d.check(wait_for("TRACK MENU", limit=60 * M) >= 0, "CLR went back to the track menu",
        f"log={d.log[-12:]}")
d.go_to(cycles)

d.common_checks(min_blocks=3000)
sys.exit(d.finish())
PY

cat "$LOG"
echo
if [ "$rc" -ne 0 ]; then
    echo "SCENARIO FAILED; full log: $LOG" >&2
    exit 1
fi
echo "SCENARIO OK  (log: $LOG)"
