#!/usr/bin/env python3
"""Predicts the unit's BENCH (peak, p99, mean per case) from an emulator run with a cache model.

The emulator charges no cycle for memory: a load or a fetch costs what the pipeline says, as if every access hit.
The unit pays for L1P misses (code), L1D misses and above all L2 misses, each a 128-byte line from DDR2. With
an emulator whose cache observer also models L1P and keeps per-block counts split by context (the audio
interrupt against the main loop; the patch is cpu.cache_context and friends), this runs BENCH as
tests/scenario_bench.sh does, records every audio block's cycles and misses, and prices them:

    unit block = emulator block + sum(penalty x misses)

Penalties (cycles) were fitted on the unit's first BENCH (v0.9.0, cl6x, 8 bars) against a GCC run of the same
code; see docs/BUDGET.md. With a GCC build (ENAGA_TI_CGT=none) the cycles of the code cl6x builds on the unit
(*.ti.c, Enaga's DSP library) are divided by --loop-ratio first, to stand for the cl6x build.

  ENAGA_EMULATOR=/path/to/patched/emulator tools/unit_predict.py [--bars N] [--save FILE.pickle]

Prints SKIP and exits 0 when the emulator has no cache_context (the stock observer counts data only).
"""
import argparse, importlib, os, pickle, re, subprocess, sys
from pathlib import Path
from statistics import mean

ROOT = Path(__file__).resolve().parent.parent
BUDGET = 496_000
CASES = ["A01", "A04", "A05", "AMB", "GEN"]          # core/bench.cpp, kBenchCaseList
PENALTY = dict(l1p_seq=5.0, l1p_branch=12.0, l1d_load=10.0, l1d_store=1.5, l2_line=250.0, l2_writeback=0.0)
UNIT_V090 = {"A01": (85.8, 41.4), "A04": (87.3, 42.9), "A05": (76.9, 41.6), "AMB": (101.3, 52.3), "GEN": (108.4, 48.8)}
M = 1_000_000
PROJECT, SEL_R, OK, ENC_D = 20, 9, 23, 3
BAR = 687 * M                                        # 130 BPM


def stall(a):
    seq = a["l1p_seq_misses"]
    return (PENALTY["l1p_seq"] * seq + PENALTY["l1p_branch"] * (a["l1p_misses"] - seq)
            + PENALTY["l1d_load"] * a["l1d_load_misses"] + PENALTY["l1d_store"] * a["l1d_store_misses"]
            + PENALTY["l2_line"] * (a["l2_code_misses"] + a["l2_load_misses"] + a["l2_store_misses"])
            + PENALTY["l2_writeback"] * a["l2_writebacks"])


def cl6x_functions():
    """Functions cl6x builds on a unit build: those defined in *.ti.c and in Enaga's DSP library."""
    names = set()
    files = [*ROOT.glob("*/*.ti.c"), *(ROOT / "third_party/enaga/runtime/dsp").glob("*.c")]
    for f in files:
        text = re.sub(r"__attribute__\s*\(\((?:[^()]|\([^()]*\))*\)\)", "", f.read_text())
        for m in re.finditer(r"^[ \t]*(?!static\s+inline)[A-Za-z_][\w \t\*]*?\b([A-Za-z_]\w*)\s*\(([^;{]*)\)\s*\{", text, re.M):
            names.add(m.group(1))
    return names


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--bars", type=int, default=1)
    ap.add_argument("--loop-ratio", type=float, default=2.6,
                    help="GCC build only: cl6x's speed-up on its own code (default 2.6, see docs/BUDGET.md)")
    ap.add_argument("--save", help="keep every block's counts in this pickle")
    args = ap.parse_args()
    sys.path.insert(0, str(ROOT / "tools"))
    sys.path.insert(0, str(ROOT / "third_party" / "enaga" / "tools"))
    import enaga_cached
    paths = importlib.import_module("paths")
    build_app = importlib.import_module("build_app")
    enaga_cached.wrap_build_app(build_app, paths)
    emulate = importlib.import_module("emulate")
    enaga_cached.wrap_firmware(emulate.firmware_build, paths)
    enaga_cached.wrap_block_inputs(emulate)
    gcc_only = not paths.ti_present()
    stage = Path(os.environ.get("ENAGA_BUILD", Path.home() / "strata-build")) / "stage" / "STRATA"
    emu = emulate.Emulation(stage, card_mib=8)
    if not hasattr(emu.cpu, "cache_context"):
        print("SKIP: this emulator's cache model has no L1P or contexts (cpu.cache_context)")
        return 0
    nm = paths.tool("nm")
    def symbols(elf):
        for line in subprocess.run([nm, "-S", str(elf)], capture_output=True, text=True).stdout.splitlines():
            p = line.split()
            if len(p) == 4:
                yield p[3], int(p[0], 16), int(p[1], 16)
    firmware = {n: a for n, a, _ in symbols(emu.firmware["elf"])}
    marked = cl6x_functions() if gcc_only else set()
    ranges = [(a, a + s) for n, a, s in symbols(emu.app_elf) if n in marked]

    log, seen, done, records, events = [], [0], [0], [], []
    state = dict(model=False)
    def collect():
        count = emu.word("log_count")
        lines = emu.cpu.read(emu.names["log_lines"], emulate.LOG_LINES * 40)
        for i in range(max(seen[0], count - emulate.LOG_LINES), count):
            at = (i % emulate.LOG_LINES) * 40
            line = lines[at:at + 40].split(b"\0")[0].decode("ascii", "replace")
            log.append(line); events.append((emu.cpu.state()["cycles"], line))
        seen[0] = count
    def go(cycles, step=10 * M):
        left = int(cycles)
        while left > 0:
            n = min(left, step)
            result = emu.run(n)
            if result["error"]:
                sys.exit(f"FAIL emulator stopped: {result['error']}")
            if state["model"]:
                records.extend(emu.cpu.cache_blocks())
            collect(); done[0] += n; left -= n
    def tap(key, hold=12 * M):
        emu.key(key, True); go(hold); emu.key(key, False); go(28 * M)

    while "strata ready" not in log and done[0] < 1500 * M:
        go(10 * M)
    go(enaga_cached.first_input_cycle(done[0]) - done[0])
    tap(PROJECT)
    for _ in range(3):
        tap(SEL_R)
    emu.turn(ENC_D, args.bars - 8)
    collect(); go(20 * M); tap(OK)
    emu.cpu.cache_model()
    emu.cpu.cache_context(firmware["audio_isr"], firmware["account"])   # an audio block: audio_isr to its account()
    for a, b in ranges:
        emu.cpu.cache_code_class(a, b)
    state["model"] = True
    tap(OK)
    limit = done[0] + (len(CASES) * (args.bars + 2) * 700 + 3000) * M
    while done[0] < limit and "BENCH DONE" not in log and "BENCH STOPPED" not in log:
        go(10 * M)
    starts = [c for c, l in events if l == "run int"]
    ends = [(c, l.split()[1]) for c, l in events if l.startswith("bench ")]
    if args.save:
        pickle.dump(dict(records=records, events=events, bars=args.bars, gcc_only=gcc_only), open(args.save, "wb"))
    print(f"BENCH under the cache model, {args.bars} bar(s) a case, "
          f"{'GCC build: cl6x code at 1/' + str(args.loop_ratio) if gcc_only else 'cl6x build'}; penalties {PENALTY}")
    print(f"  {'case':5} {'emulator':>17} | {'predicted unit':>23} | {'stall pts (mean)':>28} | {'unit v0.9.0':>11}")
    print(f"  {'':5} {'peak':>5} {'p99':>5} {'mean':>5} | {'peak':>7} {'p99':>7} {'mean':>7} | {'code':>6} {'data':>6} {'main-ev.':>8} {'':>4}| {'peak':>5} {'mean':>5}")
    for start, (end, name) in zip(starts, ends):
        blocks = [(a, m) for a, m in records if start + BAR <= a["start_cycle"] and a["end_cycle"] <= end]
        if not blocks:
            continue
        def emu_cycles(a):
            c = a["end_cycle"] - a["start_cycle"]
            k = a["class_cycles"] if gcc_only else 0
            return c - k + k / args.loop_ratio
        e = sorted(emu_cycles(a) / BUDGET * 100 for a, _ in blocks)
        u = sorted((emu_cycles(a) + stall(a)) / BUDGET * 100 for a, _ in blocks)
        code = mean(PENALTY["l1p_seq"] * a["l1p_seq_misses"] + PENALTY["l1p_branch"] * (a["l1p_misses"] - a["l1p_seq_misses"])
                    + PENALTY["l2_line"] * a["l2_code_misses"] for a, _ in blocks) / BUDGET * 100
        total = mean(stall(a) for a, _ in blocks) / BUDGET * 100
        main = mean(PENALTY["l1p_branch"] * a["l1p_misses_other"] + PENALTY["l1d_load"] * a["l1d_misses_other"]
                    + PENALTY["l2_line"] * (a["l2_code_misses_other"] + a["l2_data_misses_other"]) for a, _ in blocks) / BUDGET * 100
        p99 = lambda v: v[min(len(v) - 1, int(0.99 * len(v)))]
        ref = UNIT_V090.get(name, ("", ""))
        print(f"  {name:5} {e[-1]:5.1f} {p99(e):5.1f} {mean(e):5.1f} | {u[-1]:7.1f} {p99(u):7.1f} {mean(u):7.1f} | "
              f"{code:6.1f} {total - code:6.1f} {main:8.1f}     | {ref[0]:>5} {ref[1]:>5}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
