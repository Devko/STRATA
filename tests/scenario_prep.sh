#!/usr/bin/env bash
# PREP on the unit (app/ui_prep.hpp), with the factory beat running: a take with silence before
# it goes on track 8 (the factory LOOP, a SAMPLE track with no file) as its one zone, then PREP
# from ZONES trims the silence, NORM sets the GAIN, and the track plays on through it all:
#
#   PLAY, DOWN x7                    -> track 8 selected
#   hold OK, UP to ZONES, OK         -> `ZONES T8`
#   push D, FUNC + OK                -> `ZONE 1/16 ADDED`: TAKE.WAV as zone 1, which plays its
#                                       file as is and so loads as the plain file
#   CLR, CLR                         -> `ZONES T8` again
#   push C                           -> `PREP T8 Z1`
#   push A                           -> `prep trim start`, and the first edit loads the track as
#                                       a zone: `zones 1`
#   push B                           -> `prep trim end`
#   push D                           -> `prep norm <n>`: the take peaks near -13.4 dBFS, so n
#                                       (half dB) is 22-26
#   CLR, CLR                         -> `ZONES`, `TRACK MENU`: CLR is back on every sample
#                                       screen and removes no zone (review 2026-11-30, B1 and
#                                       proposal 5)
#   OK, push C                       -> `ZONES T8`, `PREP T8 Z1` again
#   OK, OK                           -> `ZONES`, `TRACK MENU`
#
# The menu opens on OK held 500 ms, longer than emulate.py's --key holds, so this drives the
# emulator through tools/emu_drive.py; the card file goes in through Emulation's card_files.
# The emulator cannot read the screen, so the checks are the app's logged notices and lines.
#
# Keys (third_party/enaga/include/enaga/abi.h): PUSH_B = 0, PUSH_A = 1, PUSH_C = 2,
# PUSH_D = 3, F1 (FUNC) = 19.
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
LOG="$ENAGA_BUILD/scenario_prep.log"
WAVS="$ENAGA_BUILD/scenario_prep"
mkdir -p "$WAVS"

python3 - "$WAVS" <<'PY'
import math, struct, sys, wave
out = sys.argv[1]
rate = 48000
data = bytearray()
for i in range(int(rate * 1.2)):
    t = i - int(rate * 0.2)                  # 0.2 s of silence, then a decaying 220 Hz
    v = 0 if t < 0 else int(7000 * math.exp(-1.5 * t / rate) * math.sin(2 * math.pi * 220 * t / rate))
    data += struct.pack("<h", v)
with wave.open(f"{out}/TAKE.WAV", "wb") as w:
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(rate)
    w.writeframes(bytes(data))
PY

echo "running the emulator for $CYCLES cycles: PLAY, track 8, a take as zone 1, PREP, trim, NORM ..."
rc=0
python3 -B - "$STAGE" "$CYCLES" "$WAVS" > "$LOG" 2>&1 <<'PY' || rc=$?
import sys
from pathlib import Path
sys.path.insert(0, "tools")
import emu_drive  # noqa: E402
from emu_drive import Drive, M, PLAY, OK, UP, DOWN, CLR, F1, track_menu_up  # noqa: E402

PUSH_B, PUSH_A, PUSH_C, PUSH_D = 0, 1, 2, 3
cycles = int(sys.argv[2])
wavs = Path(sys.argv[3])
card = {"/SAMPLES/TAKE.WAV": wavs / "TAKE.WAV"}

# Drive builds its Emulation with the stage alone: the WAV goes on the card through this.
plain = emu_drive.emulate.Emulation
emu_drive.emulate.Emulation = lambda stage: plain(stage, card_files=card)

d = Drive(sys.argv[1])


def wait_for(line, after=-1, limit=600 * M):
    """On until `line` is logged after index `after`, at most `limit` cycles; its index or -1."""
    end = d.cycle + limit
    while d.index(line, after) < 0 and d.cycle < end:
        d.go(10 * M)
    return d.index(line, after)


def wait_prefix(prefix, limit=600 * M):
    """On until a line starting with `prefix` is logged; that line or None."""
    end = d.cycle + limit
    while d.cycle < end:
        lines = [line for line in d.log if line.startswith(prefix)]
        if lines:
            return lines[-1]
        d.go(10 * M)
    return None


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
d.check(listed >= 0, "push D opened SAMPLES and it listed", f"log={d.log[-12:]}")
d.chord(F1, OK)
d.check(wait_for("ZONE 1/16 ADDED", limit=60 * M) >= 0, "FUNC + OK put the take on as zone 1",
        f"log={d.log[-12:]}")
d.go(400 * M)                        # its load, as the plain file
d.tap(CLR)
d.go(60 * M)
d.tap(CLR)
d.check(wait_for("ZONES T8", opened, limit=60 * M) >= 0, "CLR at the top went back to ZONES",
        f"log={d.log[-12:]}")

d.tap(PUSH_C)
d.check(wait_for("PREP T8 Z1", limit=60 * M) >= 0, "push C opened PREP on zone 1",
        f"log={d.log[-12:]}")
d.tap(PUSH_A)
d.check(wait_for("prep trim start", limit=60 * M) >= 0, "push A trimmed the silence",
        f"log={d.log[-12:]}")
d.check(wait_for("zones 1", limit=800 * M) >= 0, "the first edit loaded the track as a zone",
        f"log={d.log[-12:]}")
d.tap(PUSH_B)
d.check(wait_for("prep trim end", limit=60 * M) >= 0, "push B trimmed the tail",
        f"log={d.log[-12:]}")
d.tap(PUSH_D)
norm = wait_prefix("prep norm ", limit=200 * M)
gain = int(norm.split()[-1]) if norm else -1
d.check(22 <= gain <= 26, "NORM set GAIN to about +12 dB", f"line={norm}")
d.go(1000 * M)                       # the beat plays the trimmed, louder take

# Review 2026-11-30, B1 and proposal 5: CLR is back on every sample screen, so CLR out of PREP
# and one more straight after it walk out to the track menu and remove no zone.
before = len(d.log)
d.tap(CLR)
d.tap(CLR)
d.check(wait_for("TRACK MENU", before - 1, limit=60 * M) >= 0,
        "CLR, CLR went back to ZONES and then the track menu", f"log={d.log[-12:]}")
d.go(100 * M)
d.check(all(line != "zone removed" for line in d.log[before:]), "and removed no zone",
        f"log={d.log[-12:]}")
again = len(d.log)
d.tap(OK)                            # the track menu's cursor is still on ZONES
d.check(wait_for("ZONES T8", again - 1, limit=60 * M) >= 0, "OK opened ZONES again",
        f"log={d.log[-12:]}")
d.tap(PUSH_C)
d.check(wait_for("PREP T8 Z1", again - 1, limit=60 * M) >= 0, "zone 1 is still there for PREP",
        f"log={d.log[-12:]}")

back = len(d.log)
d.tap(OK)
d.check(wait_for("ZONES", back - 1, limit=60 * M) >= 0, "OK went back to ZONES",
        f"log={d.log[-12:]}")
d.tap(OK)
d.check(wait_for("TRACK MENU", limit=60 * M) >= 0, "OK went back to the track menu",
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
