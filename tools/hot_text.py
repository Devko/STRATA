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

    python3 -B tools/hot_text.py --balance RUN.pickle... [--trace PCS.json] [-o tools/hot_text.txt]

then reorders the list for L2 (docs/BUDGET.md, "The hot list over L2's sets"). L2 is 4 ways of 64
KiB, and the hot list, the step list and Enaga's own audio code together run past four ways: where
more than three lines a block land on one set, they evict each other every block. --balance reads
unit-model runs of the build that linked this list (tools/unit_predict.sh and tools/unit_demo.py,
--save: BENCH, the demo, songs), takes from them how often each 32-byte granule runs, and moves the
list's sections so that every L2 set carries about the same heat, with what is linked elsewhere held
where it is. A trace of the same build (--pcs here) adds the L1P misses of its blocks to the price,
so the move does not set code a block runs together on the same L1P lines. Each name gets its
place, "NAME @0x1a40", which the link keeps when a build's sections come out smaller. Needs numpy.
"""
import argparse
import bisect
import ctypes
import importlib
import json
import math
import os
import pickle
import random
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


L2_SETS, L2_LINE, GRANULE = 512, 128, 32              # the C6748's L2: 4 ways of 64 KiB, 128-byte lines
L1P_LINES = 1024                                      # its L1P: 32 KiB direct-mapped, 32-byte lines
# The L2 code misses a block takes in a set grow about as SET_MISSES * exp(SET_COST * the set's
# heat): fitted on CENDRE's and the factory demo's sets under the unit model (0.02 misses a block at
# a heat of 1, 0.11 at 2, 0.4 at 3, 1.2 at 4). Priced as tools/unit_predict.py prices them, with an
# L1P miss at a sequential and a branch miss's mix.
SET_COST, SET_MISSES, L2_CYCLES, L1P_CYCLES = 1.1, 0.012, 250, 7


def run_heat(run, names):
    """(items, fixed, start) of a run saved by tools/unit_predict.py or tools/unit_demo.py (--save):
    the heat of every 32-byte granule of each hot list section, by name; the heat on each L2 set of
    every other line; the hot list's address. A granule's heat is the share of blocks that fetch it
    (its L1P misses over the run's blocks, at most 1), the main loop's and the audio blocks'
    together; a line's is its hottest granule's. The hot list sections are the run of sections at
    the start of .text that `names` (the hot list) holds."""
    blocks = max(1, len(run["records"]))
    heat = {}
    for ctx in (0, 1):
        for pc, counts in run["whole"][ctx].items():
            heat[pc >> 5] = min(1.0, heat.get(pc >> 5, 0.0) + counts[1] / blocks)
    hot = hot_sections(run["placed"], set(names))
    items = {name: [heat.get((a >> 5) + i, 0.0) for i in range(-(-n // GRANULE))] for a, n, name in hot}
    lo, hi = (hot[0][0], hot[-1][0] + hot[-1][1]) if hot else (0, 0)
    lines = {}
    for g, h in heat.items():
        if not lo <= g << 5 < hi:
            lines[g >> 2] = max(lines.get(g >> 2, 0.0), h)
    fixed = [0.0] * L2_SETS
    for line, h in lines.items():
        fixed[line % L2_SETS] += h
    return items, fixed, lo


def hot_sections(placed, names):
    """[(address, size, name)]: the placed sections from the first one named in `names` on, while
    each next one is named too and starts within a granule of the last one's end."""
    hot = []
    for address, size, section, obj in sorted(placed):
        name = entry_name(section, obj)
        if name in names and (not hot or address - hot[-1][0] - hot[-1][1] < GRANULE):
            hot.append((address, size, name))
        elif hot:
            break
    return hot


def trace_events(traced, names, per_trace=5):
    """Traced blocks (tools/hot_text.py --pcs, tools/unit_demo.py --pcs: each a dict of the build's
    sections and its blocks' PCs) as granule events for balance()'s L1P term: (section index in
    `names` or -1, granule within it or the absolute granule, block), consecutive repeats dropped;
    `per_trace` blocks of each, evenly spaced, and the number of blocks."""
    import numpy as np
    index = {n: i for i, n in enumerate(names)}
    out = []
    for t in traced:
        hot = hot_sections(t["sections"], set(names))
        starts = np.asarray([a for a, _, _ in hot])
        ends = np.asarray([a + n for a, n, _ in hot])
        ids = np.asarray([index[n] for _, _, n in hot])
        blocks = t["traces"]
        keep = sorted({round(i * (len(blocks) - 1) / max(1, per_trace - 1)) for i in range(per_trace)}) if blocks else []
        for b in keep:
            g = np.asarray(blocks[b], dtype=np.int64) >> 5
            g = g[np.r_[True, g[1:] != g[:-1]]]
            at = np.maximum(np.searchsorted(starts, g << 5, side="right") - 1, 0)
            inside = ((g << 5) >= starts[at]) & ((g << 5) < ends[at])
            out.append((np.where(inside, ids[at], -1), np.where(inside, g - (starts[at] >> 5), g),
                        np.full(len(g), len(out))))
    return tuple(np.concatenate(x) for x in zip(*out)) + (len(out),)


def set_heat(order, items, start):
    """The heat each L2 set takes from the sections laid out in this order from `start` on, each at
    the next 32-byte boundary, as the link places them."""
    out = [0.0] * L2_SETS
    line, best, g = start // L2_LINE, 0.0, (start % L2_LINE) // GRANULE
    for name in order:
        for h in items[name]:
            best = max(best, h)
            g += 1
            if g == L2_LINE // GRANULE:
                out[line % L2_SETS] += best
                line, best, g = line + 1, 0.0, 0
    if g:
        out[line % L2_SETS] += best
    return out


def layout_cost(order, items, fixed, start, events=None):
    """Cycles a block, as balance() prices a layout: the L2 term on the sets' heat, and the L1P misses
    of the traced blocks (events, from trace_events) when given. items' heats and fixed may hold one
    row a run (the L2 term is then the runs' mean)."""
    return _coster(list(items), items, fixed, start, events)([list(items).index(n) for n in order])


def _coster(names, items, fixed, start, events):
    import numpy as np
    width = L2_LINE // GRANULE
    arrays = [np.atleast_2d(np.asarray(items[n], dtype=float)) for n in names]
    sizes = np.asarray([a.shape[1] for a in arrays])
    fixed = np.atleast_2d(np.asarray(fixed, dtype=float))
    runs = fixed.shape[0]
    lead = (start % L2_LINE) // GRANULE
    if events is not None:
        item, off, block, blocks = events
        mine = item >= 0
        item_c = np.maximum(item, 0)

    def cost(order):
        g = np.concatenate([np.zeros((runs, lead))] + [arrays[i] for i in order], axis=1)
        g = np.concatenate([g, np.zeros((runs, (-g.shape[1]) % width))], axis=1)
        lines = g.reshape(runs, -1, width).max(2)
        heat = np.zeros((runs, L2_SETS))
        np.add.at(heat, (slice(None), (start // L2_LINE + np.arange(lines.shape[1])) % L2_SETS), lines)
        total = L2_CYCLES * SET_MISSES * float(np.exp(SET_COST * (heat + fixed)).sum()) / runs
        if events is not None:
            first = np.zeros(len(names), dtype=np.int64)
            first[order] = (start >> 5) + np.concatenate([[0], np.cumsum(sizes[order])[:-1]])
            granule = np.where(mine, first[item_c] + off, off)
            key = block * L1P_LINES + (granule % L1P_LINES)
            o = np.argsort(key, kind="stable")
            k, t = key[o], granule[o]
            misses = 1 + int(np.count_nonzero((k[1:] != k[:-1]) | (t[1:] != t[:-1])))
            total += L1P_CYCLES * misses / blocks
        return total
    return cost


def balance(items, fixed, start, steps=20000, seed=1, events=None):
    """The sections (items: {name: [granule heat]}, in the list's order, or a row of heats a run)
    reordered so that the L2 sets share the heat evenly with what else runs (fixed: heat by set, or
    a row a run: each run's own sets are priced, and their mean taken), without breaking up in L1P
    what the traced blocks (events) run together: simulated annealing on layout_cost, swapping two
    sections or moving one, from the list's own order. Deterministic."""
    names = list(items)
    cost = _coster(names, items, fixed, start, events)
    rng = random.Random(seed)
    current = list(range(len(names)))
    cc = cost(current)
    best, bc = current, cc
    scale = cc / 1000                                  # the temperature, in tenths of a percent
    for step in range(steps):
        new = current[:]
        if rng.random() < 0.5:
            i, j = rng.randrange(len(new)), rng.randrange(len(new))
            new[i], new[j] = new[j], new[i]
        else:
            new.insert(rng.randrange(len(new)), new.pop(rng.randrange(len(new))))
        nc = cost(new)
        temperature = scale * (2.0 * (1 - step / steps) + 1e-3)
        if nc < cc or rng.random() < math.exp((cc - nc) / temperature):
            current, cc = new, nc
            if cc < bc:
                best, bc = current, cc
    return [names[i] for i in best]


def balanced(runs, names, steps=20000, seed=1, traced=()):
    """(rows, cycles before, after): the hot list's names reordered by balance() on each run's
    heat, and on the L1P misses of traced blocks (traced: --pcs's JSONs) when given, each with its
    place ("NAME @0x1a40", bytes from the list's start, as the runs' build sizes it). Names no run's
    build placed follow, without a place."""
    heats = [run_heat(r, names) for r in runs]
    if len({start for _, _, start in heats}) != 1:
        sys.exit("--balance: the runs' builds start the hot list at different addresses")
    start = heats[0][2]
    items = {}
    for name in names:
        if all(name in h[0] for h in heats):
            items[name] = [h[0][name] for h in heats]
    fixed = [h[1] for h in heats]
    events = trace_events(traced, list(items)) if traced else None
    order = balance(items, fixed, start, steps, seed, events)
    before = layout_cost(list(items), items, fixed, start, events)
    after = layout_cost(order, items, fixed, start, events)
    places, at = [], 0
    for name in order:
        places.append(f"{name} @0x{at:x}")
        at += GRANULE * len(items[name][0])
    return places + [n for n in names if n not in items], before, after


def hot_list(path=None):
    """The names of a hot list file (tools/hot_text.txt), in order."""
    path = path or ROOT / "tools" / "hot_text.txt"
    out = []
    for line in Path(path).read_text().splitlines():
        line = line.split("#", 1)[0].split("@", 1)[0].strip()
        if line:
            out.append(line)
    return out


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

    block = emulate.BLOCK_CYCLES
    traces = []
    for n, case in enumerate(CASES):
        while log.count("run int") <= n:               # the case has started
            go(5 * M)
        go(args.settle * M)
        for b in range(args.blocks):
            if b:
                go(args.spacing * block)
            pcs, cycles = trace_block(emu, emulate)
            traces.append(pcs)
            print(f"{case} block {b}: {cycles} cycles", flush=True)
            collect()
    return sections, traces


def trace_block(emu, emulate):
    """(PCs, cycles) of the next audio block, single-stepped from the interrupt's entry until it is
    back in the main loop: every PC change, in order. The emulator's ENAGA_EMULATOR must be on
    sys.path (its ir module)."""
    from ir import REGISTER, State
    cpu = emu.cpu
    lib, handle, st = cpu.lib, cpu.handle, State()
    block = emulate.BLOCK_CYCLES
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
        if status == 1:                                # a packet not decoded yet
            if cpu.decoder is None:
                from decoder import Decoder
                cpu.decoder = Decoder(cpu)
            cpu.decoder.populate(lib.c6_decode_address(handle))
            continue
        if status == 3:
            sys.exit("emulator fault while tracing")
        lib.c6_get_state(handle, ctypes.byref(st))
        if st.pc == back and st.cycles - start > 1000:
            break                                      # back in the main loop: not the block's
        if st.pc != last:
            pcs.append(st.pc)
            last = st.pc
    if blocks_on:
        cpu.blocks(True, heat=True)
    cpu.fast_forward(bool(ff))
    return pcs, st.cycles - start


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("-o", "--output", type=Path, default=ROOT / "tools" / "hot_text.txt")
    ap.add_argument("--blocks", type=int, default=10, help="audio blocks traced a case")
    ap.add_argument("--spacing", type=int, default=9, help="blocks between two traced blocks")
    ap.add_argument("--settle", type=int, default=120, help="M cycles into a case before tracing")
    ap.add_argument("--pcs", type=Path,
                    help="also keep every traced block's PCs here, with the build's sections (JSON), for --trace")
    ap.add_argument("--balance", nargs="+", type=Path, metavar="RUN.pickle",
                    help="reorder the list in -o instead of tracing: unit-model runs saved with --save")
    ap.add_argument("--trace", type=Path, nargs="+", default=[], metavar="PCS.json",
                    help="--balance: traces of the same build (--pcs here or in tools/unit_demo.py), to keep "
                    "L1P's misses down too")
    ap.add_argument("--steps", type=int, default=20000, help="--balance: annealing steps")
    args = ap.parse_args()
    if args.balance:
        names = hot_list(args.output)
        runs = [pickle.load(open(p, "rb")) for p in args.balance]
        if not all("placed" in r and "whole" in r for r in runs):
            sys.exit("--balance: a run without its counts by address (save it again with this tree's tools)")
        traced = [json.loads(p.read_text()) for p in args.trace]
        rows, before, after = balanced(runs, names, args.steps, traced=traced)
        head = [line for line in args.output.read_text().splitlines() if line.startswith("#")]
        head = [line for line in head if not line.startswith("# Balanced")]
        head.append(f"# Balanced over the L2 sets by --balance ({len(runs)} runs): {before:.0f} -> {after:.0f} "
                    "cycles a block.")
        args.output.write_text("\n".join(head + rows) + "\n")
        print(f"wrote {args.output}: {len(rows)} sections, {before:.0f} -> {after:.0f} cycles a block")
        return 0
    sections, traces = trace(args)
    if args.pcs:
        args.pcs.write_text(json.dumps(dict(sections=sections, traces=traces)))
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
