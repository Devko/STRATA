#!/usr/bin/env bash
# Collect on the C674x: a kit naming a file in /SAMPLES and a take in /RECORD is recalled, then a
# SAVE AS copies both into the new project's SAMPLES folder before writing it (app/storage.cpp,
# step_collect), a 2 MiB chunk at a time through the loader's buffer, with the beat running.
#
#   PLAY                        -> `run int`: the factory beat runs
#   F1 + EDIT, twice; OK, OK    -> `kit loaded`: slot 1, tests/scenario_collect_kit.bin, recalled
#   PROJECT, screen key x4      -> `scr PROJECT PROJECTS`
#   FUNC + DOWN, UP, OK         -> SAVE AS EEFAULT: `collect 2 0 0` (two copied, none missing,
#                                  none left out), then `saved`
#
# The kit is the default kit with CL1.WAV on track 8 and CL2.WAV on track 7, written through the
# real kit_write by tests/test_storage.cpp (storage_the_collect_scenario_kit_reads_back says how
# to remake it). The copies being whole, the kit pointing at them and a rename or a reopen finding
# them are the host suite's (tests/test_storage.cpp, "Collecting samples"); this proves the copy
# runs on the device's file calls and costs the audio nothing.
#
# Keys (third_party/enaga/include/enaga/abi.h): F5 = 22, F1 = 19, F8 = 28, F3 (PROJECT) = 20,
# SELECT_RIGHT = 9, UP = 17, DOWN = 25, OK = 23. The first press comes late: the panel link is not
# streaming in the first ~200 M cycles. The card is 8 MiB, as scenario_projects.sh's.
set -euo pipefail

cd "$(dirname "$0")/.."
# shellcheck source=tools/env.sh
source tools/env.sh

CYCLES=1800000000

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
LOG="$ENAGA_BUILD/scenario_collect.log"
WAVS="$ENAGA_BUILD/scenario_collect"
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

write("CL1.WAV", 48000, 1, 0.50, 110.0, 6.0)      # a hit in /SAMPLES
write("CL2.WAV", 48000, 2, 2.00, 220.0, 0.5)      # a take in /RECORD
PY

echo "running the emulator for $CYCLES cycles: PLAY, recall a kit, SAVE AS collects ..."
python3 -B tools/enaga_cached.py emulate "$STAGE" --cycles "$CYCLES" --card-mib 8 \
    --file "/ENAGA/DATA/STRATA/KITS/KIT_01.BIN=tests/scenario_collect_kit.bin" \
    --file "/SAMPLES/COLLECT/CL1.WAV=$WAVS/CL1.WAV" \
    --file "/RECORD/CL2.WAV=$WAVS/CL2.WAV" \
    --key 22@300000000 \
    --key 19@380000000 --key 28@385000000 \
    --key 19@460000000 --key 28@465000000 \
    --key 23@560000000 \
    --key 23@620000000 \
    --key 20@800000000 \
    --key 9@840000000 --key 9@870000000 --key 9@900000000 --key 9@930000000 \
    --key 19@1000000000 --key 25@1005000000 \
    --key 17@1060000000 \
    --key 23@1100000000 \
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
check("kit loaded" in log, "OK twice recalled slot 1", f"log={log}")
collects = [line for line in log if line.startswith("collect ")]
check(collects == ["collect 2 0 0"], "SAVE AS copied both files", f"lines={collects}")
check("saved" in log, "and then saved the project", f"log={log}")
if any(line.startswith("save failed") for line in log):
    print("        the save failed; the reason is on the line. NO CARD or FULL means the")
    print("        emulator's FAT image.")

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
print("note: the copy runs in the main loop, a chunk a pass, and must not cost the audio a block:")
print("      the overrun check is the one that matters.")

sys.exit(1 if failures else 0)
PY

echo
if [ "$rc" -ne 0 ]; then
    echo "SCENARIO FAILED; full log: $LOG" >&2
    exit 1
fi
echo "SCENARIO OK  (log: $LOG)"
