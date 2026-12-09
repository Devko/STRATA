#!/usr/bin/env bash
# Zones on the C674x: a kit whose loop track holds three files is recalled with the beat running,
# and the loader puts all three into one range (app/storage.cpp, begin_zones .. complete_zones):
# a mono 48 kHz hit read whole, a stereo 44.1 kHz hit resampled into its place, and a mono loop;
# the stereo zone makes the loader widen the two mono ones in place (step_sample_widen, core/
# pcm.cpp's pcm_widen_backward) before one Cmd::set_sample hands the buffer to dsp/sample.cpp,
# whose set_zones checks the layout against it. The pool's trim (core/samplepool.cpp) gives the
# rest of the range back.
#
#   PLAY                     -> `run int`: the factory beat runs
#   F1 + EDIT, twice         -> `scr KIT`: the kit library
#   OK, OK                   -> `kit loaded`: slot 1, tests/scenario_zones_kit.bin, recalled
#   ...                      -> `zones 3`: all three zones in, no reason after the count
#
# The kit is the default kit with the zones on track 8, written through the real kit_write by
# tests/test_storage.cpp (storage_the_zone_scenario_kit_reads_back says how to remake it). The
# zones are not played by a trig here: no scenario can drive a pad, and the factory pattern's
# notes decide which zone the loop track's trigs pick. The load and the handover are the point:
# a read past the range would be a crash, and a slow widen an audio overrun.
#
# Keys (third_party/enaga/include/enaga/abi.h): F5 = 22, F1 = 19, F8 = 28, OK = 23.
# The first press comes late: the panel link is not streaming in the first ~200 M cycles.
#
# --wide (tests/scenario_samplewide.sh) goes on to MIXER's WID 5-8 and pushes D: track 8's WID
# steps to 48, logged as `T8 WIDTH 48`, and the loop track, whose buffer the stereo zone made
# two-channel, plays its files as pairs through the stereo insert chain (dsp/sample.hpp, a stereo
# file in stereo). Its peak against this scenario's is what a wide SAMPLE track costs
# (docs/BUDGET.md). F7 = 21 MIXER, SELECT_RIGHT = 9 (six presses: TRK 5-8, DCK 1-4, DCK 5-8, DUCK,
# WID 1-4, WID 5-8), PUSH_D = 3.
set -euo pipefail

cd "$(dirname "$0")/.."
# shellcheck source=tools/env.sh
source tools/env.sh

CYCLES=1100000000
WIDE=0

while [ $# -gt 0 ]; do
    case "$1" in
        --cycles) CYCLES="$2"; shift 2 ;;
        --wide) WIDE=1; shift ;;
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
LOG="$ENAGA_BUILD/scenario_zones.log"
WAVS="$ENAGA_BUILD/scenario_zones"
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

write("ZK1.WAV", 48000, 1, 0.30, 110.0, 12.0)     # a kick-like hit, whole
write("ZK2.WAV", 44100, 2, 0.25, 440.0, 18.0)     # stereo, resampled: the mono ones widen
write("ZK3.WAV", 48000, 1, 1.00, 220.0, 0.5)      # a loop
PY

wide=()
if [ "$WIDE" -eq 1 ]; then
    wide=(--key 21@720000000)
    for i in 0 1 2 3 4 5; do wide+=(--key "9@$((760000000 + i * 60000000))"); done
    wide+=(--key 3@1140000000)
fi

echo "running the emulator for $CYCLES cycles: PLAY, KITS, recall a three-zone kit ..."
python3 -B tools/enaga_cached.py emulate "$STAGE" --cycles "$CYCLES" \
    --file "/ENAGA/DATA/STRATA/KITS/KIT_01.BIN=tests/scenario_zones_kit.bin" \
    --file "/SAMPLES/ZONES/ZK1.WAV=$WAVS/ZK1.WAV" \
    --file "/SAMPLES/ZONES/ZK2.WAV=$WAVS/ZK2.WAV" \
    --file "/SAMPLES/ZONES/ZK3.WAV=$WAVS/ZK3.WAV" \
    --key 22@300000000 \
    --key 19@380000000 --key 28@385000000 \
    --key 19@460000000 --key 28@465000000 \
    --key 23@560000000 \
    --key 23@620000000 \
    "${wide[@]}" \
    > "$LOG" 2>&1 || {
    echo "FAIL: emulate.py exited non-zero" >&2
    tail -30 "$LOG" >&2
    exit 1
}

rc=0
WIDE="$WIDE" python3 - "$LOG" <<'PY' || rc=$?
import json, os, re, sys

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
check("strata ready" in log, "init() ran to completion")
check("run int" in log, "the transport started", f"log={log}")
check("scr KIT" in log, "F1 + EDIT twice opened the kit browser", f"log={log}")
kits = [line for line in log if line.startswith("kit ")]
check("kit loaded" in kits, "OK twice recalled slot 1", f"lines={kits}")
zones = [line for line in log if line.startswith("zones ")]
check(zones == ["zones 3"], "the loop track loaded all three zones", f"lines={zones}")
if os.environ.get("WIDE") == "1":
    screens = [line for line in log if line.startswith("scr ")]
    check(bool(screens) and screens[-1] == "scr MIXER WID 5-8", "drew WID 5-8 and stayed there",
          f"screens={screens}")
    widths = [line for line in log if line.startswith("T8 ")]
    check(widths == ["T8 WIDTH 48"], "the push widened track 8's files", f"widths={widths}")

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
