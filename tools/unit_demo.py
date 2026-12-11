#!/usr/bin/env python3
"""The factory project played as a demo, under the unit model: what BENCH does not play.

BENCH (tools/unit_predict.py) measures each case from a running start on one screen. A set on
the unit also switches patterns, changes screens, stops and starts, and that is where the peaks
are: code that runs once a step, a pass or a press comes from DDR (docs/BUDGET.md, "The factory
demo"). This plays the factory project as a person would and prices every audio block the same
way tools/unit_predict.py does:

    demo    A01 on GRID, then A02 to A05 queued in turn (PROJECT + STEP), each switch and a bar
            of the pattern after it; A05 on PERFORM, MIXER and EDIT; HOME, STOP, PLAY.
    evolve  A05 with EVOLVE 1 LOOP on all eight tracks, four bars.
    song    a project folder's *.BIN (--project DIR) opened at start as DEFAULT, PLAY once it has
            loaded and built its WAVE tables, then --bars bars (--bar-cycles a bar: 744 M is 120
            BPM), a stretch each; --rows-at BAR keeps the misses by address over the two blocks
            around that bar's start (9 = bar 9's first step), for a profile by function.

    tools/unit_predict.sh --demo [--plan evolve] [--json F] [--summary F] [--label L] [--save F]
    tools/unit_predict.sh --demo --plan song --project DIR [--bars N] [--rows-at BAR] --save F
    tools/unit_predict.sh --demo [--plan song ...] --pcs F.json      a block a stretch traced, for
                                                                     tools/hot_text.py --balance
    python3 -B tools/unit_demo.py --load F.pickle [--penalty l2_line=245]

Per stretch: the predicted unit mean, p99, peak and the blocks over 90 and over 100 (an overrun on
the unit); per press, the peak of the 60 M cycles after it. Every run prints one line a stretch,
`DEMO <stretch> peak 67.2 p99 42.0 mean 27.4 over90 0 over100 0`, and `DEMO WORST <stretch> peak
<x>`. Report only: the penalties are the BENCH fit's.
"""
import argparse
import importlib
import json
import os
import pickle
import statistics
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import unit_predict as up  # noqa: E402

M = 1_000_000
BAR = up.BAR
# Keys (third_party/enaga/include/enaga/abi.h).
FUNC, PROJECT, HOME, PLAY, STOP, MIXER, EDIT, STEP1 = 19, 20, 27, 22, 29, 21, 28, 32
OK, CLR, DOWN, RIGHT = 23, 30, 25, 18


def run(args):
    sys.path.insert(0, str(ROOT / "third_party" / "enaga" / "tools"))
    import enaga_cached
    import menu_rows
    paths = importlib.import_module("paths")
    if not paths.emulator_present():
        return f"no emulator at {os.environ.get('ENAGA_EMULATOR') or '(ENAGA_EMULATOR not set)'}"
    build_app = importlib.import_module("build_app")
    enaga_cached.wrap_build_app(build_app, paths)
    enaga_cached.use_local_decode_cache()
    emulate = importlib.import_module("emulate")
    enaga_cached.wrap_firmware(emulate.firmware_build, paths)
    enaga_cached.wrap_block_inputs(emulate)
    gcc_only = not paths.ti_present()
    stage = Path(os.environ.get("ENAGA_BUILD", Path.home() / "strata-build")) / "stage" / "STRATA"
    if not stage.is_dir():
        sys.exit(f"error: no staged build at {stage}: run tools/build.sh (tools/unit_predict.sh does)")
    card_files = None
    if args.plan == "song":
        import card
        folder = Path(args.project)
        items = [f"/ENAGA/DATA/STRATA/PROJECTS/DEFAULT/{f.name}={f}" for f in sorted(folder.glob("*.BIN"))]
        if not items:
            sys.exit(f"error: no *.BIN in {folder}")
        card_files = card.file_args(items)
    emu = emulate.Emulation(stage, card_mib=8, card_files=card_files)
    if args.pcs:
        sys.path.insert(0, os.environ["ENAGA_EMULATOR"])
        import hot_text
    if not hasattr(emu.cpu, "cache_context"):
        return "this emulator's cache model has no L1P or contexts (tools/fetch_emulator.sh --unit-model)"
    nm = paths.tool("nm")

    def symbols(elf):
        for line in subprocess.run([str(nm), "-S", str(elf)], capture_output=True, text=True).stdout.splitlines():
            f = line.split()
            if len(f) == 4:
                yield f[3], int(f[0], 16), int(f[1], 16)

    firmware = {n: a for n, a, _ in symbols(emu.firmware["elf"])}
    marked = up.cl6x_functions()
    ranges = [(a, a + s) for n, a, s in symbols(emu.app_elf) if n in marked]
    log, events, records, stretches, marks = [], [], [], [], []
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
            n = min(left, up.SLICE)
            result = emu.run(n)
            if result["error"]:
                sys.exit(f"FAIL emulator stopped: {result['error']}")
            if state["model"]:
                records.extend(emu.cpu.cache_blocks())
            collect()
            state["done"] += n
            left -= n

    def tap(key, hold=12 * M, after=28 * M):
        emu.key(key, True)
        go(hold)
        emu.key(key, False)
        go(after)

    def chord(a, b):                                 # a held, b pressed 5 M cycles later
        emu.key(a, True)
        go(5 * M)
        emu.key(b, True)
        go(15 * M)
        emu.key(b, False)
        go(5 * M)
        emu.key(a, False)
        go(25 * M)

    def now():
        return emu.cpu.state()["cycles"]

    traces = []

    def stretch(name, cycles):
        start = now()
        if args.pcs:                                 # one block of the stretch traced, at its middle
            go(cycles // 2)
            traces.append(hot_text.trace_block(emu, emulate)[0])
            go(start + cycles - now())
        else:
            go(cycles)
        stretches.append((name, start, now()))

    def press(name, fn):
        marks.append((name, now()))
        fn()

    while "strata ready" not in log and state["done"] < 1500 * M:
        go(up.SLICE)
    if "strata ready" not in log:
        sys.exit("FAIL the app never said strata ready")
    go(enaga_cached.first_input_cycle(state["done"]) - state["done"])
    emu.cpu.cache_model()
    emu.cpu.cache_context(firmware["audio_isr"], firmware["account"])
    for a, b in ranges:
        emu.cpu.cache_code_class(a, b)
    state["model"] = True
    if args.plan == "song":
        while "loaded" not in log and state["done"] < 3000 * M:    # the project opens at start
            go(up.SLICE)
        go(1000 * M)                                     # and builds its WAVE tables
        press("PLAY", lambda: tap(PLAY, hold=12 * M, after=0))
        bar = int(args.bar_cycles)
        play_at = now() - 12 * M
        want = sorted(float(x) for x in args.rows_at)
        rows_out = []
        def snap():
            return {r["pc"]: r for r in emu.cpu.cache_rows(1)}
        for b in range(args.bars):
            end = play_at + (b + 1) * bar
            for at in want:
                c0 = play_at + int((at - 1) * bar) - up.BUDGET // 2
                if now() <= c0 < end:
                    stretch(f"bar {b + 1}", c0 - now())
                    before = snap()
                    stretch(f"bar {b + 1}", 2 * up.BUDGET)
                    after = snap()
                    diff = {}
                    for pc, r in after.items():
                        q = before.get(pc)
                        d = {k: r[k] - (q[k] if q else 0) for k in ("l2_code_misses", "l1p_misses", "fetches",
                                                                     "l2_load_misses", "l2_store_misses")}
                        if any(d.values()):
                            diff[pc] = d
                    rows_out.append((at, diff))
            if now() < end:
                stretch(f"bar {b + 1}", end - now())
        state["rows"] = rows_out
    elif args.plan == "demo":
        press("PLAY", lambda: tap(PLAY))
        go(100 * M)
        stretch("A01 GRID", 2 * BAR)
        for slot in (2, 3, 4, 5):
            press(f"queue A0{slot}", lambda: chord(PROJECT, STEP1 + slot - 1))
            stretch(f"switch to A0{slot}", 2 * BAR)  # the queue lands at the pattern's end
            stretch(f"A0{slot} GRID", BAR)
        press("PERFORM", lambda: chord(FUNC, MIXER))
        stretch("A05 PERFORM", 2 * BAR)
        press("MIXER", lambda: tap(MIXER))
        stretch("A05 MIXER", BAR)
        press("EDIT", lambda: tap(EDIT))
        stretch("A05 EDIT", BAR)
        press("HOME", lambda: tap(HOME))
        press("STOP", lambda: tap(STOP, after=200 * M))
        press("PLAY again", lambda: tap(PLAY))
        stretch("A05 after PLAY", BAR)
    else:                                            # EVOLVE 1 LOOP on every track of A05
        chord(PROJECT, STEP1 + 4)
        press("PLAY", lambda: tap(PLAY))
        go(2 * BAR)
        row = menu_rows.down("app/ui_trackmenu.hpp", "TrackRow", "evolve")
        for track in range(8):                       # the menu keeps its row (tests/scenario_gen.sh)
            if track:
                tap(CLR)
                tap(DOWN)
            emu.key(OK, True)
            go(700 * emulate.MS)
            emu.key(OK, False)
            go(40 * M)
            if not track:
                for _ in range(row):
                    tap(DOWN)
            tap(RIGHT)
        tap(CLR)
        if sum(line.startswith("EVOLVE T") and line.endswith("1 LOOP") for line in log) != 8:
            sys.exit(f"FAIL EVOLVE was not set on all eight tracks: {log[-12:]}")
        stretch("A05 EVOLVE all", 4 * BAR)
        for cycle, line in list(events):
            if line == "EVOLVE TURN":
                marks.append((f"turn@{cycle // M}M", cycle - 6 * M))
    layout = up.layout_counts(emu)
    if args.pcs:
        Path(args.pcs).write_text(json.dumps(dict(sections=layout["placed"], traces=traces)))
    emu.cpu.cache_model(False)
    # The rows' functions, read now: the next build overwrites app_elf (tools/step_text.py).
    import step_text
    symbols = step_text.nm_symbols(emu.app_elf) if state.get("rows") else []
    return dict(records=records, events=events, stretches=stretches, marks=marks, gcc_only=gcc_only,
                plan=args.plan, rows=state.get("rows", []), app_elf=str(emu.app_elf),
                firmware_elf=str(emu.firmware["elf"]), symbols=symbols, **layout)


def figures(saved, p, loop_ratio):
    def emu_cycles(a):
        c = a["end_cycle"] - a["start_cycle"]
        k = a["class_cycles"] if saved["gcc_only"] else 0
        return c - k + k / loop_ratio

    audio = [r[0] for r in saved["records"]]
    unit = lambda a: (emu_cycles(a) + up.stall(a, p)) / up.BUDGET * 100  # noqa: E731
    raw = lambda a: (a["end_cycle"] - a["start_cycle"]) / up.BUDGET * 100  # noqa: E731
    out = dict(stretches={}, presses={})
    for name, a0, a1 in saved["stretches"]:
        blocks = [a for a in audio if a0 <= a["start_cycle"] < a1]
        if not blocks:
            continue
        u = sorted(unit(a) for a in blocks)
        out["stretches"][name] = dict(blocks=len(blocks), mean=statistics.mean(u), p99=up.pct(u, .99), peak=u[-1],
                                      over90=sum(x > 90 for x in u), over100=sum(x > 100 for x in u),
                                      emu_mean=statistics.mean(raw(a) for a in blocks),
                                      emu_peak=max(raw(a) for a in blocks))
    for name, at in saved["marks"]:
        window = [a for a in audio if at <= a["start_cycle"] < at + 60 * M]
        if window:
            out["presses"][name] = dict(peak=max(unit(a) for a in window), emu_peak=max(raw(a) for a in window))
    return out


def report(saved, f, p, loop_ratio, args):
    build = f"GCC build, cl6x code at 1/{loop_ratio}" if saved["gcc_only"] else "cl6x build"
    what = "a song" if saved["plan"] == "song" else f"the factory demo ({saved['plan']})"
    print(f"{what} under the unit model, {build}; L2 penalty {p['l2_line']:g}")
    for name, r in f["stretches"].items():
        print(f"  {name:18} blocks {r['blocks']:5}  unit mean {r['mean']:5.1f} p99 {r['p99']:5.1f} "
              f"peak {r['peak']:6.1f}  >90 {r['over90']:3} >100 {r['over100']:3} | emulator mean "
              f"{r['emu_mean']:5.1f} peak {r['emu_peak']:5.1f}")
    for name, r in f["presses"].items():
        print(f"  press {name:14} unit peak {r['peak']:6.1f}  emulator peak {r['emu_peak']:5.1f}")
    for name, r in f["stretches"].items():
        print(f"DEMO {name.replace(' ', '-')} peak {r['peak']:.1f} p99 {r['p99']:.1f} mean {r['mean']:.1f} "
              f"over90 {r['over90']} over100 {r['over100']}")
    if f["stretches"]:
        worst = max(f["stretches"], key=lambda n: f["stretches"][n]["peak"])
        print(f"DEMO WORST {worst.replace(' ', '-')} peak {f['stretches'][worst]['peak']:.1f}")
    if args.summary:
        rows = [f"### Unit model, the factory demo{': ' + args.label if args.label else ''}", "",
                f"The factory project played as a set ({saved['plan']}), {build}, priced as BENCH is "
                "(tools/unit_demo.py; docs/BUDGET.md, \"The factory demo\"). Report only.", "",
                "| stretch | unit peak | unit p99 | unit mean | blocks over 90 / 100 | emulator peak |",
                "| --- | ---: | ---: | ---: | ---: | ---: |"]
        for name, r in f["stretches"].items():
            rows.append(f"| {name} | **{r['peak']:.1f}** | {r['p99']:.1f} | {r['mean']:.1f} | "
                        f"{r['over90']} / {r['over100']} | {r['emu_peak']:.1f} |")
        rows += ["", "| press | unit peak (60 M cycles after) |", "| --- | ---: |"]
        rows += [f"| {name} | {r['peak']:.1f} |" for name, r in f["presses"].items()]
        with open(args.summary, "a") as out:
            out.write("\n".join(rows) + "\n\n")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--plan", choices=["demo", "evolve", "song"], default="demo")
    ap.add_argument("--project", metavar="DIR", help="song: a project folder's *.BIN, opened at start")
    ap.add_argument("--bars", type=int, default=4, help="song: bars to play")
    ap.add_argument("--rows-at", action="append", default=[], metavar="BAR",
                    help="song: per-address misses over the blocks around this bar position (9 = bar 9's start)")
    ap.add_argument("--bar-cycles", type=float, default=744e6, help="song: cycles a bar (120 BPM: 744 M)")
    ap.add_argument("--loop-ratio", type=float, default=up.LOOP_RATIO,
                    help="cl6x's speed-up on its loops, for a GCC build (default %(default)s)")
    ap.add_argument("--penalty", action="append", default=[], metavar="NAME=CYCLES",
                    help=f"a penalty other than the fit's ({', '.join(up.PENALTY)})")
    ap.add_argument("--save", metavar="FILE", help="keep every block's counts in this pickle")
    ap.add_argument("--pcs", metavar="FILE", help="trace one block a stretch into this JSON, for tools/hot_text.py "
                    "--balance --trace (the traced blocks' figures are not the unit's)")
    ap.add_argument("--load", metavar="FILE", help="re-price a saved run (no emulator)")
    ap.add_argument("--json", metavar="FILE", help="the figures as JSON ('-' for stdout)")
    ap.add_argument("--summary", metavar="FILE", help="append a Markdown table (CI: $GITHUB_STEP_SUMMARY)")
    ap.add_argument("--label", default="", help="a word for the summary's heading")
    args = ap.parse_args()
    if args.plan == "song" and not args.project and not args.load:
        ap.error("--plan song needs --project DIR")
    p = dict(up.PENALTY)
    for item in args.penalty:
        name, _, value = item.partition("=")
        if name not in p:
            ap.error(f"--penalty: no penalty {name}")
        p[name] = float(value)
    if args.load:
        with open(args.load, "rb") as source:
            saved = pickle.load(source)
    else:
        saved = run(args)
        if isinstance(saved, str):
            print(f"SKIP: {saved}")
            return 0
        if args.save:
            with open(args.save, "wb") as out:
                pickle.dump(saved, out)
    f = figures(saved, p, args.loop_ratio)
    report(saved, f, p, args.loop_ratio, args)
    if args.json:
        text = json.dumps(f, indent=1)
        if args.json == "-":
            print(text)
        else:
            Path(args.json).write_text(text + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
