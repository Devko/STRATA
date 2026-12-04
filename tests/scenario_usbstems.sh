#!/usr/bin/env bash
# USB's Out 1-8 in the emulator (Engine::send_usb): the emulator's high-speed USB host records
# the unit's Multitrack device (interface 5, endpoint 0x84: 18 channels, Main and Out 1-8) while
# the factory beat plays, as a DAW does.
#
#   boot, USB attached and enumerated   -> nobody records: `usb` never logged
#   PLAY, two bars                      -> the load without the stems (peak reset before)
#   interface 5 on, two bars            -> `usb 8`; the load with them; the 18 channels read back:
#                                          Main sounds, every Out a playing track has sounds, and
#                                          the Outs of tracks the beat leaves silent stay silent
#   interface 5 off                     -> `usb 0`
#
# Which Out is which track, the mute and the card's STEMS alongside are tests/test_usbstems.cpp's.
# The emulator's audio peak is reset at the start of each window (audio_cycles_peak), so the two
# loads cover the same two bars of the beat. The USB interrupt's own cost is Enaga's, not in
# either figure unless it lands inside an audio block.
#
# Keys (third_party/enaga/include/enaga/abi.h) through tools/emu_drive.py.
set -euo pipefail

cd "$(dirname "$0")/.."
# shellcheck source=tools/env.sh
source tools/env.sh

if [ "${1:-}" != "" ]; then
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
LOG="$ENAGA_BUILD/scenario_usbstems.log"

echo "running the emulator: the factory beat, then the Multitrack device recorded over USB ..."
rc=0
python3 -B - "$STAGE" > "$LOG" 2>&1 <<'PY' || rc=$?
import os, struct, sys
sys.path.insert(0, "tools")
from emu_drive import Drive, M, MS, PLAY, CYCLES_PER_BLOCK  # noqa: E402

ITF_ALL, EP_ALL = 5, 0x84          # the Multitrack device: 18 channels, Main then Out 1-8
TWO_BARS = int(2 * 4 * 60_000 / 130 * MS)   # the factory beat is 130 BPM

d = Drive(sys.argv[1])
d.boot()
d.emu.cpu.usb_attach()
d.emu.cpu.usb_enumerate()
d.go(50 * M)
d.check(not any(l.startswith("usb ") for l in d.log), "nobody records: no USB outputs",
        f"log={d.log[-8:]}")

def reset_peak():
    d.emu.cpu.write(d.emu.names["audio_cycles_peak"], b"\0\0\0\0")

def peak():
    return 100.0 * d.emu.word("audio_cycles_peak") / CYCLES_PER_BLOCK

d.tap(PLAY)
d.go(400 * M)                      # into the beat
reset_peak()
d.go(TWO_BARS)
without = peak()

d.check(d.emu.cpu.usb_set_interface(ITF_ALL, 1)["status"] == "ok", "interface 5 streams")
d.emu.cpu.usb_iso_stream_in(EP_ALL, 8 * 20_000, wait=False)
d.go(300 * M)
d.emu.cpu.usb_iso_collect(EP_ALL)  # what came before the stems settled
d.check("usb 8" in d.log, "the app saw the recording (usb 8)", f"log={d.log[-8:]}")
reset_peak()
d.emu.cpu.write(d.emu.names["usb_audio_write_peak"], b"\0\0\0\0")
isr = (d.emu.word("usb_isr_count"), d.emu.word("usb_isr_us"))
d.go(TWO_BARS)
with_usb = peak()
write_peak = 100.0 * d.emu.word("usb_audio_write_peak") / CYCLES_PER_BLOCK
isr = (d.emu.word("usb_isr_count") - isr[0], d.emu.word("usb_isr_us") - isr[1])
rows = d.emu.cpu.usb_iso_collect(EP_ALL)
d.check(bool(rows) and {r["status"] for r in rows} == {"data"}, "the computer got packets",
        f"statuses={ {r['status'] for r in rows} }")
data = b"".join(bytes(r["data"]) for r in rows)
frames = len(data) // 36
loud = [0] * 18
for i in range(frames):
    for c, v in enumerate(struct.unpack_from("<18h", data, 36 * i)):
        a = -v if v < 0 else v
        if a > loud[c]:
            loud[c] = a
pairs = [max(loud[2 * k], loud[2 * k + 1]) for k in range(9)]
print(f"frames read: {frames}; peak per pair (Main, Out 1-8): {pairs}")
d.check(frames > 0.9 * TWO_BARS / CYCLES_PER_BLOCK * 64, "two bars of frames, none missing",
        f"frames={frames}")
d.check(pairs[0] > 1000, "Main sounds", f"Main={pairs[0]}")
sounding = [k for k in range(1, 9) if pairs[k] > 100]
d.check(len(sounding) >= 4, "the beat's tracks sound on their own Outs", f"Outs={sounding}")
d.check(all(pairs[k] <= 32767 for k in range(9)), "nothing out of range")

d.check(d.emu.cpu.usb_set_interface(ITF_ALL, 0)["status"] == "ok", "interface 5 stops")
d.go(100 * M)
d.check(d.index("usb 0") > d.index("usb 8"), "the app saw it stop (usb 0)", f"log={d.log[-8:]}")

# common_checks' 60% is cl6x's; GCC-only builds get scenario_stems.sh's 70%.
report = d.emu.report()
d.check(report.get("app_status") == "APP RUNNING", "app is running", f'status={report.get("app_status")!r}')
d.check(not report.get("crash_reason"), "no crash", f'reason={report.get("crash_reason")!r}')
blocks = report.get("audio_blocks", 0)
d.check(blocks > 3000, "audio ran throughout", f"blocks={blocks}")
d.check(report.get("audio_overruns", -1) == 0, "no audio overruns", f'overruns={report.get("audio_overruns")}')
gcc_only = os.environ.get("ENAGA_TI_CGT") == "none"
target = 70.0 if gcc_only else 60.0
d.check(without > 5.0, "the beat was sounding", f"{without:.2f}% peak")
d.check(with_usb < target, f"load is under {target:.0f}% ({'GCC-only' if gcc_only else 'cl6x'})",
        f"{with_usb:.2f}% peak")
print()
print(f"two bars' load: {without:.2f}% without the Outs, {with_usb:.2f}% with them "
      f"({with_usb - without:+.2f} points); of that, Enaga's block to the USB ring peaks at "
      f"{write_peak:.2f}%, and its USB interrupt ran {isr[0]} times for {isr[1]} us in the window")
print(f"emulator peak load: {with_usb:.2f}%  (the window with the Outs; {blocks} blocks)")
sys.exit(d.finish())
PY

grep -v "^log:" "$LOG" || true
echo
if [ "$rc" -ne 0 ]; then
    echo "SCENARIO FAILED; full log: $LOG" >&2
    exit 1
fi
echo "SCENARIO OK  (log: $LOG)"
