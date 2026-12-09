#!/usr/bin/env python3
"""Writes tools/hot_text.txt: the functions audio blocks run, in the order a block first runs them.

    python3 -B tools/hot_text.py [--blocks 10] [--spacing 9] [-o tools/hot_text.txt]

tools/enaga_cached.py links those functions first in .text, together and in this order
(hot_text_script), so the code one audio block runs sits in consecutive L1P and L2 sets instead of
being spread over the 2.4 MB image file by file. Regenerate the list after a change that adds,
renames or removes functions on the audio path; a name the build no longer has places nothing,
and a new function the list does not name is linked where Enaga would link it.

How: builds the app as tools/build.sh does (GCC or cl6x, whichever is in use; the link map comes
from the build cache), boots it in the emulator, starts BENCH on SETUP for one bar a case (A01,
A04, A05, AMB, GEN: core/bench.cpp) and in each case single-steps --blocks audio interrupts,
--spacing blocks apart, from the interrupt's entry to its return. Every program counter is mapped
to the input section of the link map that holds it; sections are listed in the order they first
run, case after case. Firmware code is not the app's to place and is left out.

Takes about ten minutes. Needs ENAGA_EMULATOR (tools/env.sh).
"""
import argparse
import bisect
import ctypes
import importlib
import json
import os
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
M = 1_000_000
PROJECT, SEL_R, OK, ENC_D = 20, 9, 23, 3                 # as tools/unit_predict.py drives BENCH
CASES = ["A01", "A04", "A05", "AMB", "GEN"]            # core/bench.cpp, kBenchCaseList


def placed_text(map_text):
    """[(address, size, section, object)] of every .text input section the link placed."""
    body = map_text.split("Linker script and memory map", 1)[-1]
    lines = body.splitlines()
    out = []
    for i, line in enumerate(lines):
        m = re.match(r"^ (\.text\S*)\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+(\S+)", line)
        if not m:
            m1 = re.match(r"^ (\.text\S*)\s*$", line)
            m2 = m1 and i + 1 < len(lines) and re.match(r"^\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+(\S+)", lines[i + 1])
            if not m2:
                continue
            m = (m1.group(1), m2.group(1), m2.group(2), m2.group(3))
        else:
            m = m.groups()
        size = int(m[2], 16)
        if size:
            out.append((int(m[1], 16), size, m[0], m[3]))
    return sorted(out)


def entry_name(section, obj):
    """A hot list name for a placed section (enaga_cached.hot_text_patterns reads it back), or
    None for one a list cannot name (an object's plain .text that is not an archive member's)."""
    if section.startswith((".text.", ".text:")):
        return section[len(".text."):]
    m = re.search(r"([^/()]+\.a)\(([^)]+\.o)\)$", obj)
    return f"{m.group(1)}:{m.group(2)}" if m else None


def order_sections(sections, traces):
    """Hot list names in first-run order over the traces (each an iterable of PCs, in order). A
    block starts in the firmware's interrupt entry: app code ahead of that is the main loop's
    packet the interrupt arrived on, and is left out."""
    starts = [s[0] for s in sections]
    low, high = sections[0][0], sections[-1][0] + sections[-1][1]
    order, seen = [], set()
    for pcs in traces:
        entered = False
        for pc in pcs:
            entered = entered or not low <= pc < high
            if not entered:
                continue
            i = bisect.bisect_right(starts, pc) - 1
            if i < 0 or i in seen:
                continue
            address, size, section, obj = sections[i]
            if pc >= address + size:
                continue
            seen.add(i)
            name = entry_name(section, obj)
            if name and name not in order:
                order.append(name)
    return order


def trace(args):
    sys.path.insert(0, str(ROOT / "tools"))
    sys.path.insert(0, str(ROOT / "third_party" / "enaga" / "tools"))
    import enaga_cached
    paths = importlib.import_module("paths")
    build_app = importlib.import_module("build_app")
    enaga_cached.wrap_build_app(build_app, paths)
    emulate = importlib.import_module("emulate")
    enaga_cached.wrap_firmware(emulate.firmware_build, paths)
    enaga_cached.wrap_block_inputs(emulate)
    stage = Path(os.environ.get("ENAGA_BUILD", Path.home() / "strata-build")) / "stage" / "STRATA"
    emu = emulate.Emulation(stage, card_mib=8)
    link_map = Path(emu.app_elf).with_name("app.map")
    if not link_map.exists():
        sys.exit(f"no link map at {link_map}: build once with STRATA_ENAGA_CACHE=off")
    sections = placed_text(link_map.read_text())
    sys.path.insert(0, os.environ["ENAGA_EMULATOR"])
    from ir import REGISTER, State

    log, seen = [], [0]

    def collect():
        count = emu.word("log_count")
        lines = emu.cpu.read(emu.names["log_lines"], emulate.LOG_LINES * 40)
        for i in range(max(seen[0], count - emulate.LOG_LINES), count):
            at = (i % emulate.LOG_LINES) * 40
            log.append(lines[at:at + 40].split(b"\0")[0].decode("ascii", "replace"))
        seen[0] = count

    def go(cycles):
        left = int(cycles)
        while left > 0:
            step = min(left, 10 * M)
            r = emu.run(step)
            if r["error"]:
                sys.exit(f"emulator stopped: {r['error']}")
            collect()
            left -= step

    def tap(key, hold=12 * M):
        emu.key(key, True); go(hold); emu.key(key, False); go(28 * M)

    while "strata ready" not in log:
        go(10 * M)
    go(enaga_cached.first_input_cycle(emu.cpu.state()["cycles"]) - emu.cpu.state()["cycles"])
    tap(PROJECT)
    for _ in range(3):
        tap(SEL_R)
    emu.turn(ENC_D, 1 - 8)                             # one bar a case
    collect(); go(20 * M); tap(OK); tap(OK)
    if "BENCH STARTED" not in log:
        sys.exit(f"BENCH did not start: {log[-6:]}")

    cpu = emu.cpu
    lib, handle, st = cpu.lib, cpu.handle, State()
    block = emulate.BLOCK_CYCLES
    traces = []
    for n, case in enumerate(CASES):
        while log.count("run int") <= n:               # the case has started
            go(5 * M)
        go(args.settle * M)
        for b in range(args.blocks):
            if b:
                go(args.spacing * block)
            s = cpu.run_until(2 * block, interrupt=emulate.AUDIO_INTERRUPT)
            if s["status"] != "stopped":
                sys.exit(f"no audio interrupt: {s}")
            blocks_on = hasattr(cpu, "blocks")
            if blocks_on:
                cpu.blocks(False)
            ff = cpu.fast_forward_state().get("enabled", False)
            cpu.fast_forward(False)
            lib.c6_get_state(handle, ctypes.byref(st))
            back, start, last, pcs = st.registers[REGISTER["irp"]], st.cycles, None, []
            for _ in range(4 * block):
                status = lib.c6_run(handle, 1)
                if status == 1:                        # a packet not decoded yet
                    if cpu.decoder is None:
                        from decoder import Decoder
                        cpu.decoder = Decoder(cpu)
                    cpu.decoder.populate(lib.c6_decode_address(handle))
                    continue
                if status == 3:
                    sys.exit("emulator fault while tracing")
                lib.c6_get_state(handle, ctypes.byref(st))
                if st.pc == back and st.cycles - start > 1000:
                    break                              # back in the main loop: not the block's
                if st.pc != last:
                    pcs.append(st.pc)
                    last = st.pc
            if blocks_on:
                cpu.blocks(True, heat=True)
            cpu.fast_forward(bool(ff))
            traces.append(pcs)
            print(f"{case} block {b}: {st.cycles - start} cycles", flush=True)
            collect()
    return sections, traces


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("-o", "--output", type=Path, default=ROOT / "tools" / "hot_text.txt")
    ap.add_argument("--blocks", type=int, default=10, help="audio blocks traced a case")
    ap.add_argument("--spacing", type=int, default=9, help="blocks between two traced blocks")
    ap.add_argument("--settle", type=int, default=120, help="M cycles into a case before tracing")
    ap.add_argument("--pcs", type=Path, help="also keep every traced block's PCs here (JSON), for study")
    args = ap.parse_args()
    sections, traces = trace(args)
    if args.pcs:
        args.pcs.write_text(json.dumps(traces))
    names = order_sections(sections, traces)
    size = {entry_name(s, o): n for _, n, s, o in sections}
    total = sum(size.get(n, 0) for n in names)
    head = [
        "# Functions an audio block runs, in the order a block first runs them (BENCH: A01, A04, A05,",
        "# AMB, GEN). Written by tools/hot_text.py; tools/enaga_cached.py links them first in .text.",
        "# A function section's name without \".text.\" (cl6x's \".text:NAME\" matches a C name too), or",
        f"# an archive member's .text. {len(names)} sections, {total} bytes in a GCC build.",
    ]
    args.output.write_text("\n".join(head + names) + "\n")
    print(f"wrote {args.output}: {len(names)} sections, {total} bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
