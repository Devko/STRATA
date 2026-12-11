#!/usr/bin/env python3
"""The unit's BENCH predicted from the emulator: peak, p99 and mean load per case.

The emulator charges no cycle for memory: a load or a fetch costs what the pipeline says, as if
every access hit. The unit pays for L1P misses (code), L1D misses and above all L2 misses, each a
128-byte line from DDR2. tools/emulator/unit-model.patch gives the emulator's cache observer an
L1P and a record per audio block, split by context (the audio interrupt against the main loop),
and tools/fetch_emulator.sh --unit-model builds that emulator beside the stock one. This runs
BENCH as tests/scenario_bench.sh does, keeps every audio block's cycles and misses, and prices
them (docs/BUDGET.md, "The unit model"):

    unit block = emulator block + 5 seq L1P miss + 12 branch L1P miss + 10 L1D read miss
                 + 1.5 L1D write miss + 250 L2 miss               (cycles; L2: code and data)

fitted on the unit's first BENCH (v0.9.0, cl6x, 8 bars) against a GCC run of the same code. On a
GCC build (ENAGA_TI_CGT=none) the cycles spent in what cl6x builds on the unit (*.ti.c and Enaga's
DSP library) are divided by --loop-ratio first, to stand in for the cl6x build.

    tools/unit_predict.sh [--bars N] [--json FILE] [--summary FILE] [--save FILE.pickle]
    python3 -B tools/unit_predict.py --load FILE.pickle [--penalty l2_line=300] [--json FILE]
    python3 -B tools/unit_predict.py --load FILE.pickle --fit [--unit BENCH.TXT]

A run needs the patched emulator in ENAGA_EMULATOR and a staged build (tools/unit_predict.sh does
both). With a stock emulator it prints "SKIP: ..." and exits 0. Every run prints one line a case
for a CI step to read, `UNIT A01 peak 83.3 p99 64.8 mean 39.3`, and `UNIT WORST <case> peak <x>`.
--load re-prices a saved run (--save) with other penalties and needs no emulator; --fit searches
the L2 penalty that best matches the unit's own BENCH.TXT (default: v0.9.0's figures below).
"""
import argparse
import importlib
import json
import os
import pickle
import re
import subprocess
import sys
from pathlib import Path
from statistics import mean

ROOT = Path(__file__).resolve().parent.parent
BUDGET = 496_000                                     # cycles in a 64-frame block at 372 MHz
M = 1_000_000
CASES = ["A01", "A04", "A05", "AMB", "GEN"]          # core/bench.cpp, kBenchCaseList
BAR = 687 * M                                        # a bar at 130 BPM: BENCH's first bar is not measured
SLICE = 10 * M                                       # the run reads the log after every slice
PENALTY = dict(l1p_seq=5.0, l1p_branch=12.0, l1d_load=10.0, l1d_store=1.5, l2_line=250.0, l2_writeback=0.0,
               l2_frozen_write=0.0)
LOOP_RATIO = 2.6
# The unit's first BENCH (v0.9.0, cl6x, 8 bars, Enaga 0.6.0): peak and mean per case, the fit's data.
UNIT_V090 = {"A01": (85.8, 41.4), "A04": (87.3, 42.9), "A05": (76.9, 41.6), "AMB": (101.3, 52.3),
             "GEN": (108.4, 48.8)}
PROJECT, SEL_R, OK, ENC_D = 20, 9, 23, 3           # keys and encoder D (enaga/abi.h), as scenario_bench.sh
DRAW_LINES = 200                                     # a main stretch touching this many L2 data lines drew
                                                     # (a light pass touches about 85; the canvas and the frame 192)


def stall(a, p):
    """The cycles an audio block waits for memory on the unit, from its miss counts."""
    seq = a["l1p_seq_misses"]
    return (p["l1p_seq"] * seq + p["l1p_branch"] * (a["l1p_misses"] - seq)
            + p["l1d_load"] * a["l1d_load_misses"] + p["l1d_store"] * a["l1d_store_misses"]
            + p["l2_line"] * (a["l2_code_misses"] + a["l2_load_misses"] + a["l2_store_misses"])
            + p["l2_writeback"] * a["l2_writebacks"] + p["l2_frozen_write"] * a.get("l2_frozen_writes", 0))


def code_stall(a, p):
    seq = a["l1p_seq_misses"]
    return p["l1p_seq"] * seq + p["l1p_branch"] * (a["l1p_misses"] - seq) + p["l2_line"] * a["l2_code_misses"]


def main_evicted(a, p):
    """The part of the stall on lines the main loop evicted since the audio path last used them."""
    return (p["l1p_branch"] * a["l1p_misses_other"] + p["l1d_load"] * a["l1d_misses_other"]
            + p["l2_line"] * (a["l2_code_misses_other"] + a["l2_data_misses_other"]))


def pct(values, q):
    """values sorted: the q quantile, as BENCH takes its p99 (the block at that rank)."""
    return values[min(len(values) - 1, int(q * len(values)))]


def cl6x_functions():
    """The functions cl6x builds on a unit build: those defined in *.ti.c and in Enaga's DSP library."""
    names = set()
    files = [*ROOT.glob("*/*.ti.c"), *(ROOT / "third_party/enaga/runtime/dsp").glob("*.c")]
    for f in files:
        text = re.sub(r"__attribute__\s*\(\((?:[^()]|\([^()]*\))*\)\)", "", f.read_text())
        for m in re.finditer(r"^[ \t]*(?!static\s+inline)[A-Za-z_][\w \t\*]*?\b([A-Za-z_]\w*)\s*\(([^;{]*)\)\s*\{",
                             text, re.M):
            names.add(m.group(1))
    return names


def windows(saved):
    """(case, first cycle, last cycle) of each case's measured bars. A case starts at its "run int" line;
    the first bar is BENCH's unmeasured one. Its "bench" line is read up to a slice late, and BENCH builds
    the next case's project in the main loop right after it, so the last slice is left out."""
    starts = [c for c, line in saved["events"] if line == "run int"]
    ends = [(c, line.split()[1]) for c, line in saved["events"] if line.startswith("bench ")]
    bar = saved.get("bar_cycles", BAR)
    return [(name, s + bar, e - SLICE) for s, (e, name) in zip(starts, ends)]


def blocks_of(saved, main=False):
    """{case: [audio record, ...]}. A record is the audio interrupt's counts (from its entry to Enaga's
    account()); a saved run may also hold the main loop's stretch before it, or a case index. main: (audio
    record, the main loop's stretch before it) pairs instead."""
    out = {}
    for name, lo, hi in windows(saved):
        out[name] = [(r[-2], r[-1]) if main else r[-2] for r in saved["records"]
                     if lo <= r[-2]["start_cycle"] and r[-2]["end_cycle"] <= hi]
    return out


def main_loop(saved, p, loop_ratio):
    """{case: figures} for the main loop's stretches between the blocks, and the blocks after a draw: the
    main loop's busy cycles a block (its stretch less the IDLE sleep) in the emulator and priced as the
    unit's, the L2 misses it took while L2 was frozen, and the mean unit load of the blocks after a stretch
    that drew (touched DRAW_LINES L2 data lines or more: the canvas, the frame) against the rest."""
    out = {}
    for name, pairs in blocks_of(saved, main=True).items():
        pairs = [(a, m) for a, m in pairs if "idle_cycles" in m]
        if not pairs:
            continue

        def unit(a):
            k = a["class_cycles"] if saved["gcc_only"] else 0
            return (a["end_cycle"] - a["start_cycle"] - k + k / loop_ratio + stall(a, p)) / BUDGET * 100

        busy = [m["end_cycle"] - m["start_cycle"] - m["idle_cycles"] for _, m in pairs]
        priced = [b + stall(m, p) for b, (_, m) in zip(busy, pairs)]
        drew = [unit(a) for a, m in pairs if m["lines_l2_data"] >= DRAW_LINES]
        rest = [unit(a) for a, m in pairs if m["lines_l2_data"] < DRAW_LINES]
        out[name] = dict(busy=mean(busy) / BUDGET * 100, unit=mean(priced) / BUDGET * 100,
                         frozen_reads=mean(m["l2_frozen_reads"] for _, m in pairs),
                         l2_misses=mean(m["l2_code_misses"] + m["l2_load_misses"] + m["l2_store_misses"]
                                        for _, m in pairs),
                         after_draw=mean(drew) if drew else None, others=mean(rest) if rest else None,
                         draws=len(drew))
    return out


def predict(saved, p, loop_ratio):
    """{case: figures} for a saved run priced with penalties p."""
    gcc_only = saved["gcc_only"]
    out = {}
    for name, blocks in blocks_of(saved).items():
        if not blocks:
            continue

        def emu_cycles(a):
            c = a["end_cycle"] - a["start_cycle"]
            k = a["class_cycles"] if gcc_only else 0
            return c - k + k / loop_ratio

        emu = sorted(emu_cycles(a) / BUDGET * 100 for a in blocks)
        cl6x_code = mean(a["class_cycles"] for a in blocks) / BUDGET * 100
        unit = sorted((emu_cycles(a) + stall(a, p)) / BUDGET * 100 for a in blocks)
        share = lambda f: mean(f(a, p) for a in blocks) / BUDGET * 100   # noqa: E731
        total, code = share(stall), share(code_stall)
        out[name] = dict(blocks=len(blocks),
                         emulator=dict(peak=emu[-1], p99=pct(emu, .99), mean=mean(emu), cl6x_code=cl6x_code),
                         unit=dict(peak=unit[-1], p99=pct(unit, .99), mean=mean(unit)),
                         stall=dict(code=code, data=total - code, main_evicted=share(main_evicted)))
    return out


def read_unit(path):
    """{case: (peak, mean)} from the unit's BENCH.TXT (core/bench.cpp, bench_report)."""
    table = {}
    for line in Path(path).read_text(errors="replace").splitlines():
        m = re.match(r"^([A-Z0-9]+)\s+([0-9.]+)\s+([0-9.]+)\s+([0-9.]+)\s+[0-9]+", line)
        if m and m.group(1) != "CASE":
            table[m.group(1)] = (float(m.group(2)), float(m.group(3)))
    return table


def fit(runs, units, p, loop_ratio):
    """The L2 penalty whose predictions come nearest the unit's means, with its peaks at a quarter of the
    weight. The other penalties and the loop ratio stay as given: five cases hold one free number
    well, and the loop ratio trades against the penalty (a GCC run fits a ratio of 1.8 as readily as
    2.6), so it is measured instead, from a cl6x and a GCC run of one commit. units: the unit's
    figures for each run, in order. Returns (penalties, rms error on means, on peaks)."""
    cases = []                                       # per case: (unit peak, unit mean, [(base, class, rest, l2)])
    for saved, unit in zip(runs, units):
        for name, blocks in blocks_of(saved).items():
            if name in unit and blocks:
                rows = []
                for a in blocks:
                    k = a["class_cycles"] if saved["gcc_only"] else 0
                    l2 = a["l2_code_misses"] + a["l2_load_misses"] + a["l2_store_misses"]
                    rows.append((a["end_cycle"] - a["start_cycle"] - k, k, stall(a, dict(p, l2_line=0.0)), l2))
                cases.append((*unit[name], rows))
    if not cases:
        sys.exit("--fit: no case of the saved run(s) is in the unit's figures")
    best = None
    for l2 in range(50, 601, 5):
        err_mean = err_peak = 0.0
        for peak, mean_, rows in cases:
            u = [(b + k / loop_ratio + rest + l2 * n) / BUDGET * 100 for b, k, rest, n in rows]
            err_mean += (mean(u) - mean_) ** 2
            err_peak += (max(u) - peak) ** 2
        score = err_mean + err_peak / 4
        if best is None or score < best[0]:
            best = (score, dict(p, l2_line=float(l2)), (err_mean / len(cases)) ** .5, (err_peak / len(cases)) ** .5)
    return best[1:]


LAYOUT_COUNTS = ("fetches", "l1p_misses", "l2_code_misses", "l2_load_misses", "l2_store_misses")


def layout_counts(emu):
    """What tools/hot_text.py --balance reads from a run, taken at its end while the link map is still
    this build's: every address's LAYOUT_COUNTS over the run, per context (0 the main loop, 1 the audio
    blocks), and the build's placed .text sections."""
    import hot_text
    whole = {ctx: {r["pc"]: tuple(r[k] for k in LAYOUT_COUNTS) for r in emu.cpu.cache_rows(ctx)
                   if any(r[k] for k in LAYOUT_COUNTS)} for ctx in (0, 1)}
    link_map = Path(emu.app_elf).with_name("app.map")
    placed = hot_text.placed_text(link_map.read_text()) if link_map.exists() else []
    return dict(whole=whole, placed=placed)


def run(args):
    """BENCH in the patched emulator, every audio block's counts recorded: {records, events, ...}, or a
    SKIP reason when the emulator has no unit model."""
    sys.path.insert(0, str(ROOT / "tools"))
    sys.path.insert(0, str(ROOT / "third_party" / "enaga" / "tools"))
    import enaga_cached
    paths = importlib.import_module("paths")
    if not paths.emulator_present():
        return f"no emulator at {os.environ.get('ENAGA_EMULATOR') or '(ENAGA_EMULATOR not set)'}"
    build_app = importlib.import_module("build_app")
    enaga_cached.wrap_build_app(build_app, paths)
    enaga_cached.use_local_decode_cache()            # the scenarios' decode cache (CI restores main's)
    emulate = importlib.import_module("emulate")
    enaga_cached.wrap_firmware(emulate.firmware_build, paths)
    enaga_cached.wrap_block_inputs(emulate)          # keys at block boundaries, as every scenario's
    gcc_only = not paths.ti_present()
    stage = Path(os.environ.get("ENAGA_BUILD", Path.home() / "strata-build")) / "stage" / "STRATA"
    if not stage.is_dir():
        sys.exit(f"error: no staged build at {stage}: run tools/build.sh (tools/unit_predict.sh does)")
    emu = emulate.Emulation(stage, card_mib=8)
    if not hasattr(emu.cpu, "cache_context"):
        return "this emulator's cache model has no L1P or contexts (tools/fetch_emulator.sh --unit-model)"
    nm = paths.tool("nm")

    def symbols(elf):
        for line in subprocess.run([str(nm), "-S", str(elf)], capture_output=True, text=True).stdout.splitlines():
            f = line.split()
            if len(f) == 4:
                yield f[3], int(f[0], 16), int(f[1], 16)

    firmware = {n: a for n, a, _ in symbols(emu.firmware["elf"])}
    marked = cl6x_functions()                       # counted on either build; divided on a GCC one only
    ranges = [(a, a + s) for n, a, s in symbols(emu.app_elf) if n in marked]

    log, events, records = [], [], []
    state = dict(seen=0, done=0, model=False)

    def collect():
        count = emu.word("log_count")
        lines = emu.cpu.read(emu.names["log_lines"], emulate.LOG_LINES * 40)
        for i in range(max(state["seen"], count - emulate.LOG_LINES), count):
            at = (i % emulate.LOG_LINES) * 40
            line = lines[at:at + 40].split(b"\0")[0].decode("ascii", "replace")
            log.append(line)
            events.append((emu.cpu.state()["cycles"], line))
        state["seen"] = count

    def go(cycles):
        left = int(cycles)
        while left > 0:
            n = min(left, SLICE)
            result = emu.run(n)
            if result["error"]:
                sys.exit(f"FAIL emulator stopped: {result['error']}")
            if state["model"]:
                records.extend(emu.cpu.cache_blocks())
            collect()
            state["done"] += n
            left -= n

    def tap(key, hold=12 * M):
        emu.key(key, True)
        go(hold)
        emu.key(key, False)
        go(28 * M)

    while "strata ready" not in log and state["done"] < 1500 * M:
        go(SLICE)
    if "strata ready" not in log:
        sys.exit("FAIL the app never said strata ready")
    go(enaga_cached.first_input_cycle(state["done"]) - state["done"])
    tap(PROJECT)
    for _ in range(3):
        tap(SEL_R)
    emu.turn(ENC_D, args.bars - 8)                   # SETUP's "BENCH 8 BARS" to the run's length
    collect()
    go(20 * M)
    tap(OK)
    emu.cpu.cache_model()
    emu.cpu.cache_context(firmware["audio_isr"], firmware["account"])   # a block: audio_isr to its account()
    for a, b in ranges:
        emu.cpu.cache_code_class(a, b)
    state["model"] = True
    tap(OK)
    limit = state["done"] + (len(CASES) * (args.bars + 2) * 700 + 3000) * M
    while state["done"] < limit and "BENCH DONE" not in log and "BENCH STOPPED" not in log:
        go(SLICE)
    if "BENCH DONE" not in log:
        sys.exit(f"FAIL BENCH did not finish: {log[-8:]}")
    return dict(records=records, events=events, bars=args.bars, gcc_only=gcc_only, **layout_counts(emu))


def table(saved, figures, p, loop_ratio, unit):
    build = f"GCC build, cl6x code at 1/{loop_ratio}" if saved["gcc_only"] else "cl6x build"
    print(f"BENCH under the unit model, {saved['bars']} bar(s) a case, {build}")
    print(f"penalties (cycles): {', '.join(f'{k} {v:g}' for k, v in p.items())}")
    print(f"  {'case':5} {'emulator':>17} | {'predicted unit':>17} | {'stall pts (mean)':>20} | {'unit':>11}")
    print(f"  {'':5} {'peak':>5} {'p99':>5} {'mean':>5} | {'peak':>5} {'p99':>5} {'mean':>5} | "
          f"{'code':>5} {'data':>5} {'main':>8} | {'peak':>5} {'mean':>5}")
    for name, f in figures.items():
        e, u, s = f["emulator"], f["unit"], f["stall"]
        ref = unit.get(name, ("-", "-"))
        print(f"  {name:5} {e['peak']:5.1f} {e['p99']:5.1f} {e['mean']:5.1f} | {u['peak']:5.1f} {u['p99']:5.1f} "
              f"{u['mean']:5.1f} | {s['code']:5.1f} {s['data']:5.1f} {s['main_evicted']:8.1f} | {ref[0]:>5} {ref[1]:>5}")
    print("  main: the part of the stall on lines the main loop evicted (code and data, in the columns before)")
    print("  code cl6x builds (*.ti.c, Enaga's DSP library), emulator cycles a block before any division: "
          + ", ".join(f"{n} {f['emulator']['cl6x_code']:.1f}%" for n, f in figures.items()))
    loops = main_loop(saved, p, loop_ratio)
    if loops:
        print(f"the main loop a block (% of a block), and the blocks "
              f"after a stretch that drew against the rest (unit mean):")
        for name, f in loops.items():
            after = "-" if f["after_draw"] is None else f"{f['after_draw']:.1f}"
            others = "-" if f["others"] is None else f"{f['others']:.1f}"
            print(f"  {name:5} busy emulator {f['busy']:5.1f}  unit {f['unit']:5.1f}  L2 misses {f['l2_misses']:6.1f} "
                  f"(frozen {f['frozen_reads']:6.1f})  after a draw {after:>5} ({f['draws']}) others "
                  f"{others:>5}")
    for name, f in figures.items():
        u = f["unit"]
        print(f"UNIT {name} peak {u['peak']:.1f} p99 {u['p99']:.1f} mean {u['mean']:.1f}")
    if figures:
        worst = max(figures, key=lambda n: figures[n]["unit"]["peak"])
        print(f"UNIT WORST {worst} peak {figures[worst]['unit']['peak']:.1f}")


def summary(path, saved, figures, loop_ratio, unit, label, unit_label):
    build = f"GCC-only, cl6x code at 1/{loop_ratio}" if saved["gcc_only"] else "cl6x"
    rows = [f"### Unit model{': ' + label if label else ''}", "",
            f"BENCH predicted for the unit, {saved['bars']} bar(s) a case, {build} "
            "(tools/unit_predict.py; docs/BUDGET.md, \"The unit model\", has the fit and its error). "
            "Report only: the model is fitted on the five cases of one unit run.", "",
            "| case | unit peak | unit p99 | unit mean | emulator peak | emulator mean | stall: code / data / main | "
            f"unit BENCH peak / mean ({unit_label}) |",
            "| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |"]
    for name, f in figures.items():
        e, u, s = f["emulator"], f["unit"], f["stall"]
        ref = unit.get(name)
        rows.append(f"| {name} | **{u['peak']:.1f}** | {u['p99']:.1f} | {u['mean']:.1f} | {e['peak']:.1f} | "
                    f"{e['mean']:.1f} | {s['code']:.1f} / {s['data']:.1f} / {s['main_evicted']:.1f} | "
                    f"{f'{ref[0]} / {ref[1]}' if ref else '-'} |")
    with open(path, "a") as out:
        out.write("\n".join(rows) + "\n\n")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--bars", type=int, default=1, help="measured bars a case (BENCH's own default is 8)")
    ap.add_argument("--loop-ratio", type=float, default=LOOP_RATIO,
                    help=f"GCC build only: cl6x's speed-up on the code it builds (default {LOOP_RATIO})")
    ap.add_argument("--penalty", action="append", default=[], metavar="NAME=CYCLES",
                    help=f"price a count differently ({', '.join(PENALTY)})")
    ap.add_argument("--save", metavar="FILE", help="keep every block's counts in this pickle")
    ap.add_argument("--load", metavar="FILE", action="append", default=[],
                    help="price a saved run instead of running the emulator (more than one with --fit)")
    ap.add_argument("--json", metavar="FILE", help="the figures as JSON ('-' for stdout)")
    ap.add_argument("--summary", metavar="FILE", help="append a Markdown table (CI: $GITHUB_STEP_SUMMARY)")
    ap.add_argument("--label", default="", help="a word for the summary's heading")
    ap.add_argument("--unit", metavar="BENCH.TXT", action="append", default=[],
                    help="the unit's figures to set beside (default v0.9.0's); one, or one for each --load")
    ap.add_argument("--fit", action="store_true", help="search the L2 penalty against --unit")
    args = ap.parse_args()

    p = dict(PENALTY)
    for item in args.penalty:
        name, _, value = item.partition("=")
        if name not in p:
            ap.error(f"--penalty: no count named {name!r} ({', '.join(p)})")
        p[name] = float(value)

    if args.load:
        runs = [pickle.loads(Path(f).read_bytes()) for f in args.load]
        for saved in runs:                           # a run saved before the flag was kept
            saved.setdefault("gcc_only", True)
    else:
        if args.fit:
            ap.error("--fit takes saved runs (--load)")
        saved = run(args)
        if isinstance(saved, str):
            print(f"SKIP: {saved}")
            if args.json:
                text = json.dumps(dict(skip=saved), indent=1)
                print(text) if args.json == "-" else Path(args.json).write_text(text + "\n")
            return 0
        if args.save:
            Path(args.save).write_bytes(pickle.dumps(saved))
        runs = [saved]
    units = [read_unit(f) for f in args.unit] or [UNIT_V090]
    if len(units) == 1:
        units *= len(runs)
    elif len(units) != len(runs):
        ap.error("--unit: one file, or one for each --load in the same order")

    if args.fit:
        p, rms_mean, rms_peak = fit(runs, units, p, args.loop_ratio)
        print(f"best fit: l2_line {p['l2_line']:g}; rms error {rms_mean:.1f} points on means, {rms_peak:.1f} on peaks")

    out = []
    for saved, unit in zip(runs, units):
        figures = predict(saved, p, args.loop_ratio)
        table(saved, figures, p, args.loop_ratio, unit)
        if args.summary:
            summary(args.summary, saved, figures, args.loop_ratio, unit, args.label,
                    ", ".join(Path(f).name for f in args.unit) or "v0.9.0, 8 bars")
        out.append(dict(build="gcc-only" if saved["gcc_only"] else "cl6x", bars=saved["bars"],
                        loop_ratio=args.loop_ratio if saved["gcc_only"] else None, penalties=p, cases=figures,
                        main_loop=main_loop(saved, p, args.loop_ratio)))
    if args.json:
        text = json.dumps(out[0] if len(out) == 1 else out, indent=1)
        print(text) if args.json == "-" else Path(args.json).write_text(text + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
