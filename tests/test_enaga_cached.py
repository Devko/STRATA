#!/usr/bin/env python3
"""tools/enaga_cached.py against a stub Enaga tree: a hit returns what the build returned, and any
change to an input (a source, a header, an Enaga file, the compiler, cl6x on or off) misses.

The real build needs the tic6x toolchain, which CI does not have, so the stub's build_app.build
and firmware build count their calls and return what the real ones return. Run by CI's repo checks
and tools/ci_local.sh:

    python3 -B tests/test_enaga_cached.py
"""
import os
import subprocess
import sys
import tempfile
import textwrap
from pathlib import Path

STRATA = Path(__file__).resolve().parents[1]
WRAPPER = STRATA / "tools" / "enaga_cached.py"

PATHS_PY = """
import os
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
TOOLCHAIN = Path(os.environ["ENAGA_TOOLCHAIN"])
BUILD = Path(os.environ["ENAGA_BUILD"])
_ti = os.environ.get("ENAGA_TI_CGT", "none")
TI_CGT = None if _ti == "none" else Path(_ti)
def tool(name): return TOOLCHAIN / "bin" / f"tic6x-elf-{name}"
def ti_present(): return TI_CGT is not None and (TI_CGT / "bin" / "cl6x").exists()
"""

BUILD_APP_PY = """
import argparse, os
from pathlib import Path
import paths
COUNT = Path(os.environ["STUB_COUNT"])
def build(app_dir, out, name=None, app_version=1):
    COUNT.write_text(str(int(COUNT.read_text() or 0) + 1) if COUNT.exists() else "1")
    out = Path(out); out.mkdir(parents=True, exist_ok=True)
    body = b"".join(p.read_bytes() for p in sorted(Path(app_dir).glob("*.cpp")))
    (out / "app.elf").write_bytes(b"ELF" + body)
    (out / "app.map").write_bytes(b"MAP" + body)
    return {"package": b"PKG" + body + str(paths.ti_present()).encode(), "elf": out / "app.elf",
            "payload_size": len(body), "bss_size": 4, "entry": 8, "ti_sources": []}
def main(argv=None):
    ap = argparse.ArgumentParser(); ap.add_argument("app_dir", type=Path)
    ap.add_argument("-o", "--output", type=Path); ap.add_argument("--name")
    ap.add_argument("--app-version", type=int, default=1)
    a = ap.parse_args(argv)
    b = build(a.app_dir, a.app_dir / "build", a.name, a.app_version)
    a.output.write_bytes(b["package"]); return 0
"""

FIRMWARE_PY = """
import os
from pathlib import Path
import paths
OUT = paths.BUILD / "firmware"
COUNT = Path(os.environ["STUB_FW_COUNT"])
def build(out=OUT):
    COUNT.write_text(str(int(COUNT.read_text() or 0) + 1) if COUNT.exists() else "1")
    out.mkdir(parents=True, exist_ok=True)
    (out / "enaga.elf").write_bytes(b"FW")
    return {"elf": out / "enaga.elf", "symbols": {"_start": 1}, "images": {"smpltrek": out / "enaga.elf"}}
"""

BLOCKS_PY = """
INSTALLS = []
def collect(cpu, known=()):
    return {} if 1 in known else {1: "block"}
def build(work, sources): return {"work": str(work)}
def install(cpu, built, sources): INSTALLS.append(cpu.cycles)
"""

EMULATE_PY = """
import importlib.util, json, sys
from pathlib import Path
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import build_app, paths
_spec = importlib.util.spec_from_file_location("enaga_firmware_build", HERE.parent / "firmware" / "build.py")
firmware_build = importlib.util.module_from_spec(_spec); _spec.loader.exec_module(firmware_build)
class Cpu:
    def __init__(self): self.cycles, self.on = 0, False
    def state(self): return {"cycles": self.cycles}
    def blocks(self, on, heat=False): self.on = on
class Emulation:
    def __init__(self): self.cpu, self.calls = Cpu(), 0
    def run(self, cycles, slice_cycles=1_000_000):
        self.cpu.cycles += cycles; self.calls += 1
        return {"host_seconds": 1.0, "error": None, "cycles": self.cpu.cycles}
def main(argv=None):
    if argv[0] == "--blocks":
        import blocks
        e = Emulation(); r = e.run(120_000_000)
        print(json.dumps({"on": e.cpu.on, "calls": e.calls, "seconds": r["host_seconds"],
                          "cycles": e.cpu.cycles, "installs": blocks.INSTALLS}))
        return 0
    fw = firmware_build.build()
    app = build_app.build(Path(argv[0]), paths.BUILD / "apps" / "X", "STRATA")
    print(json.dumps({"fw_elf": Path(fw["elf"]).read_bytes().decode(), "pkg": app["package"].decode(),
                      "elf_exists": Path(app["elf"]).exists()}))
    return 0
"""


def test_ti_flags(check, enaga):
    """wrap_ti_flags adds STRATA_TI_FLAGS to STRATA's *.ti.c and leaves Enaga's sources alone. The
    fake compile_ti has Enaga 0.6.0's shape: extra flags after TIFLAGS, from enaga-app.json's
    "build" and --loops."""
    import types
    os.environ["ENAGA_ROOT"] = str(enaga)
    sys.path.insert(0, str(STRATA / "tools"))
    import enaga_cached
    calls = []
    build_app = types.SimpleNamespace(TIFLAGS=["-O3"], run=lambda args, cwd: calls.append(list(map(str, args))))
    build_app.compile_ti = lambda src, obj, cwd, extra=(): build_app.run(["cl6x", *build_app.TIFLAGS, *extra, src], cwd)
    paths = types.SimpleNamespace(TI_CGT="/ti")
    enaga_cached.wrap_ti_flags(build_app, paths)
    saved = os.environ.get("STRATA_TI_FLAGS")
    try:
        os.environ["STRATA_TI_FLAGS"] = "--opt_for_speed=5 -mh64"
        build_app.compile_ti("/stage/valoops.ti.c", "/o/v.o", "/o")
        build_app.compile_ti(str(enaga / "runtime" / "dsp" / "svf.c"), "/o/s.o", "/o")
        os.environ["STRATA_TI_FLAGS_EXCEPT"] = "sampleloops.ti.c"
        build_app.compile_ti("/stage/sampleloops.ti.c", "/o/s.o", "/o")
        del os.environ["STRATA_TI_FLAGS_EXCEPT"]
        os.environ["STRATA_TI_FLAGS"] = ""
        build_app.compile_ti("/stage/valoops.ti.c", "/o/v.o", "/o")
        os.environ["STRATA_TI_FLAGS"] = "-mh64"
        build_app.compile_ti("/stage/valoops.ti.c", "/o/v.o", "/o", ["--keep_asm"])
    finally:
        os.environ.pop("STRATA_TI_FLAGS") if saved is None else os.environ.update(STRATA_TI_FLAGS=saved)
    check(calls[0][:4] == ["cl6x", "-O3", "--opt_for_speed=5", "-mh64"],
          "STRATA_TI_FLAGS follow Enaga's TIFLAGS on STRATA's loops")
    check("--opt_for_speed=5" not in calls[1], "Enaga's DSP library keeps Enaga's flags")
    check(calls[2] == ["cl6x", "-O3", "/stage/sampleloops.ti.c"], "a file in STRATA_TI_FLAGS_EXCEPT keeps Enaga's flags")
    check(calls[3] == ["cl6x", "-O3", "/stage/valoops.ti.c"], "an empty STRATA_TI_FLAGS adds nothing")
    check(calls[4] == ["cl6x", "-O3", "-mh64", "--keep_asm", "/stage/valoops.ti.c"],
          "Enaga's own extra flags follow STRATA's")


def test_gcc_flags(check, enaga):
    """gcc_flags: STRATA_GCC_FLAGS on STRATA's C++ sources only, never on a *.ti.c or Enaga's own
    sources; STRATA_GCC_FLAGS_EXCEPT and STRATA_GCC_FLAGS_ONLY pick files by name."""
    os.environ["ENAGA_ROOT"] = str(enaga)
    sys.path.insert(0, str(STRATA / "tools"))
    import enaga_cached
    names = ("STRATA_GCC_FLAGS", "STRATA_GCC_FLAGS_EXCEPT", "STRATA_GCC_FLAGS_ONLY")
    saved = {n: os.environ.get(n) for n in names}
    try:
        for n in names:
            os.environ.pop(n, None)
        check(enaga_cached.gcc_flags("/stage/engine.cpp") == [], "no STRATA_GCC_FLAGS: no extra GCC flags")
        os.environ["STRATA_GCC_FLAGS"] = "-Os -fno-unroll-loops"
        check(enaga_cached.gcc_flags("/stage/engine.cpp") == ["-Os", "-fno-unroll-loops"],
              "STRATA_GCC_FLAGS go on STRATA's C++")
        check(enaga_cached.gcc_flags("/stage/valoops.ti.c") == [], "but not on a *.ti.c loop")
        check(enaga_cached.gcc_flags(str(enaga / "runtime" / "runtime.cpp")) == [],
              "nor on Enaga's own sources")
        os.environ["STRATA_GCC_FLAGS_EXCEPT"] = "chord.cpp"
        check(enaga_cached.gcc_flags("/stage/chord.cpp") == [], "STRATA_GCC_FLAGS_EXCEPT leaves a file alone")
        os.environ["STRATA_GCC_FLAGS_ONLY"] = "va.cpp"
        check(enaga_cached.gcc_flags("/stage/engine.cpp") == [] and enaga_cached.gcc_flags("/stage/va.cpp") != [],
              "STRATA_GCC_FLAGS_ONLY limits them to the files it names")
    finally:
        for n, v in saved.items():
            os.environ.pop(n, None) if v is None else os.environ.update({n: v})


APP_LD = """SECTIONS {
    .text : { *(.text .text.* .text:*) } > APP    /* cl6x names function sections .text:NAME */
    .rodata : { *(.rodata .rodata.*) } > APP
}
"""


def test_hot_text(check, enaga, t):
    """wrap_hot_text: the final link takes a copy of app.ld with the hot list's statements ahead
    of the catch-all, in the list's order, for GCC's and cl6x's section names; unknown shapes of
    app.ld, other commands and STRATA_HOT_TEXT=off link as Enaga does."""
    import types
    os.environ["ENAGA_ROOT"] = str(enaga)
    sys.path.insert(0, str(STRATA / "tools"))
    import enaga_cached
    hot = t / "hot.txt"
    hot.write_text("# comment\n_ZN6strata6Engine7processEPKfPfm\nstrata_svf_block  # a C loop\n\n"
                   "libgcc.a:_divsi3.o\nbad name(\n_ZN6strata3Hat3runEPfi.part.0\n")
    saved = os.environ.get("STRATA_HOT_TEXT")
    saved_step = os.environ.get("STRATA_STEP_TEXT")
    os.environ["STRATA_STEP_TEXT"] = "off"            # test_step_text has the step list
    try:
        os.environ["STRATA_HOT_TEXT"] = str(hot)
        names = enaga_cached.hot_text_names()
        check(names == ["_ZN6strata6Engine7processEPKfPfm", "strata_svf_block", "libgcc.a:_divsi3.o",
                        "_ZN6strata3Hat3runEPfi.part.0"],
              "the hot list: comments, blank lines and names a linker script cannot hold are left out")
        pats = enaga_cached.hot_text_patterns(names)
        check(pats == ["*(.text._ZN6strata6Engine7processEPKfPfm)", "*(.text.strata_svf_block)",
                       "*(.text:strata_svf_block)", "*libgcc.a:_divsi3.o(.text)",
                       "*(.text._ZN6strata3Hat3runEPfi.part.0)"],
              "a C name matches GCC's .text.NAME and cl6x's .text:NAME, a mangled one GCC's only")
        script = enaga_cached.hot_text_script(APP_LD, names)
        body = script.split(".text : {")[1].split("}")[0]
        order = [body.index(p) for p in pats] + [body.index(enaga_cached.HOT_TEXT_ANCHOR)]
        check(order == sorted(order) and script.count(enaga_cached.HOT_TEXT_ANCHOR) == 1,
              "the hot statements come first in .text, in order, and the catch-all stays")
        check(script.replace(body, "") == APP_LD.replace(APP_LD.split(".text : {")[1].split("}")[0], ""),
              "nothing outside .text's statements changes")
        check(enaga_cached.hot_text_script(APP_LD.replace(" .text:*", ""), names) is None,
              "an app.ld without the catch-all statement is not touched")
        check(enaga_cached.hot_text_script(APP_LD, []) is None, "an empty list changes nothing")

        calls = []
        ld = t / "app.ld"
        ld.write_text(APP_LD)
        build_app = types.SimpleNamespace(LD=Path("/tc/bin/tic6x-elf-ld"),
                                          run=lambda args, cwd: calls.append(list(map(str, args))))
        enaga_cached.wrap_hot_text(build_app, None)
        enaga_cached.wrap_hot_text(build_app, None)          # wrapping twice wraps once
        out = t / "out"
        out.mkdir()
        build_app.run([build_app.LD, "-EL", "-T", ld, "-o", out / "app.elf", "a.o"], out)
        build_app.run(["/tc/bin/tic6x-elf-objcopy", "-O", "binary", out / "app.elf", out / "app.raw"], out)
        check(calls[0][3] == str(out / "app.hot.ld") and calls[0][:3] + calls[0][4:] ==
              ["/tc/bin/tic6x-elf-ld", "-EL", "-T", "-o", str(out / "app.elf"), "a.o"],
              "the link takes app.hot.ld in app.ld's place, every other argument as it was")
        check((out / "app.hot.ld").read_text() == script, "app.hot.ld is hot_text_script's")
        check(calls[1][0].endswith("objcopy") and len(calls[1]) == 5, "other commands run as they are")
        os.environ["STRATA_HOT_TEXT"] = "off"
        build_app.run([build_app.LD, "-T", ld, "a.o"], out)
        check(calls[2][2] == str(ld), "STRATA_HOT_TEXT=off links with Enaga's app.ld")
        os.environ["STRATA_HOT_TEXT"] = str(t / "missing.txt")
        check(enaga_cached.hot_text_names() == [], "a missing list is no list")
        os.environ.pop("STRATA_HOT_TEXT")
        default = enaga_cached.hot_text_names()
        check(default == (enaga_cached.hot_text_names() if enaga_cached.HOT_TEXT.exists() else []) and
              all(enaga_cached._HOT_NAME.fullmatch(n) for n in default),
              "the checked-in list (tools/hot_text.txt) parses")
    finally:
        os.environ.pop("STRATA_HOT_TEXT", None) if saved is None else os.environ.update(STRATA_HOT_TEXT=saved)
        os.environ.pop("STRATA_STEP_TEXT", None) if saved_step is None else os.environ.update(STRATA_STEP_TEXT=saved_step)


def test_step_text(check, enaga, t):
    """The step list (tools/step_text.txt): groups under "[group]" headers, each linked after the
    hot list between its strata_step_<group>_begin and _end, without a name the hot list holds;
    STRATA_STEP_TEXT=off links without it."""
    os.environ["ENAGA_ROOT"] = str(enaga)
    sys.path.insert(0, str(STRATA / "tools"))
    import enaga_cached
    hot, step = t / "hot2.txt", t / "step.txt"
    hot.write_text("_ZN6strata6Engine7processEPKfPfm\n")
    step.write_text("# comment\nstray_before_a_group\n[engine]  # 100 bytes\n_ZN6strata6Engine4fireEv\n"
                    "_ZN6strata6Engine7processEPKfPfm\n[kick]\n[snare]\nstrata_snare_pair\n")
    saved = {n: os.environ.get(n) for n in ("STRATA_HOT_TEXT", "STRATA_STEP_TEXT")}
    try:
        os.environ["STRATA_HOT_TEXT"] = str(hot)
        os.environ["STRATA_STEP_TEXT"] = str(step)
        groups = enaga_cached.step_text_groups()
        check(groups == [("engine", ["_ZN6strata6Engine4fireEv"]), ("snare", ["strata_snare_pair"])],
              "step groups: names before a header, names in the hot list and empty groups are left out")
        script = enaga_cached.hot_text_script(APP_LD, enaga_cached.hot_text_names(), groups)
        body = script.split(".text : {")[1].split("}")[0]
        order = [body.index(p) for p in ("*(.text._ZN6strata6Engine7processEPKfPfm)", "strata_step_engine_begin = .;",
                                         "*(.text._ZN6strata6Engine4fireEv)", "strata_step_engine_end = .;",
                                         "strata_step_snare_begin = .;", "*(.text:strata_snare_pair)",
                                         "strata_step_snare_end = .;", enaga_cached.HOT_TEXT_ANCHOR)]
        check(order == sorted(order) and "strata_step_kick" not in body,
              "each group follows the hot list between its two symbols, ahead of the catch-all")
        check(enaga_cached.hot_text_script(APP_LD, [], groups) is not None, "a step list alone is placed")
        os.environ["STRATA_STEP_TEXT"] = "off"
        check(enaga_cached.step_text_groups() == [], "STRATA_STEP_TEXT=off: no step list")
        os.environ.pop("STRATA_STEP_TEXT")
        os.environ.pop("STRATA_HOT_TEXT")
        names = {n for _, g in enaga_cached.step_text_groups() for n in g}
        check(names and not names & set(enaga_cached.hot_text_names()) and
              all(enaga_cached._HOT_NAME.fullmatch(n) for n in names),
              "the checked-in list (tools/step_text.txt) parses and repeats nothing of the hot list")
    finally:
        for n, v in saved.items():
            os.environ.pop(n, None) if v is None else os.environ.update({n: v})


MAP = """Discarded input sections

 .text._ZN6strata4Dead3runEv
                0x00000000       0x40 /b/dead.cpp.o

Linker script and memory map

.text           0xc0400000   0x2000
 *(.text .text.* .text:*)
 .text._ZN6strata6Engine7processEPKfPfm
                0xc0400000      0x100 /b/engine.cpp.o
                0xc0400000                strata::Engine::process(float const*, float*, unsigned long)
 .text:strata_svf_block
                0xc0400100       0x80 /b/filterloops.ti.c.o
 .text.enaga_mix
                0xc0400180       0x40 dsp.a(buffer.c.o)
 .text          0xc04001c0        0x0 /b/app.cpp.o
 .text          0xc04001c0       0x40 /tc/libgcc.a(_divsi3.o)
 .text._ZN6strata4Draw4drawEv 0xc0400200 0x100 /b/ui.cpp.o
"""


def test_hot_text_tool(check):
    """tools/hot_text.py: the link map's placed .text sections, and the hot list in the order a
    traced block first runs them, without the main loop's packet the interrupt arrived on."""
    sys.path.insert(0, str(STRATA / "tools"))
    import hot_text
    import enaga_cached
    sections = hot_text.placed_text(MAP)
    check([s[2] for s in sections] == [".text._ZN6strata6Engine7processEPKfPfm", ".text:strata_svf_block",
                                       ".text.enaga_mix", ".text", ".text._ZN6strata4Draw4drawEv"] and
          sections[0][:2] == (0xC0400000, 0x100) and sections[-1][:2] == (0xC0400200, 0x100),
          "the map's placed sections, a long name's address on the next line, empty ones and discarded ones left out")
    names = [hot_text.entry_name(s, o) for _, _, s, o in sections]
    check(names == ["_ZN6strata6Engine7processEPKfPfm", "strata_svf_block", "enaga_mix", "libgcc.a:_divsi3.o",
                    "_ZN6strata4Draw4drawEv"], "GCC's and cl6x's sections and libgcc's members by name")
    check(all(enaga_cached._HOT_NAME.fullmatch(n) for n in names), "every name is one the hot list takes")
    firmware = 0xC0010000
    traces = [[0xC0400210, firmware, 0xC0400104, 0xC0400008, firmware, 0xC04001c4, 0xC0400104],
              [firmware, 0xC0400180, 0xC0600000, 0xC0400010]]
    check(hot_text.order_sections(sections, traces) == ["strata_svf_block", "_ZN6strata6Engine7processEPKfPfm",
                                                        "libgcc.a:_divsi3.o", "enaga_mix"],
          "first-run order over the blocks; the main loop's packet ahead of the interrupt and PCs "
          "outside every section are left out")


def test_hot_places(check, enaga, t):
    """A hot list name with its planned place ("NAME @0x40", tools/hot_text.py --balance): the link
    moves the section on to it when the sections before end short of it, and the build's key holds it."""
    os.environ["ENAGA_ROOT"] = str(enaga)
    sys.path.insert(0, str(STRATA / "tools"))
    import enaga_cached
    hot = t / "hot_places.txt"
    hot.write_text("strata_a @0x0\n_ZN6strata1BEv @0x1a40  # moved\nstrata_c\nstrata_d @0x\n")
    saved = os.environ.get("STRATA_HOT_TEXT")
    try:
        os.environ["STRATA_HOT_TEXT"] = str(hot)
        check(enaga_cached.hot_text_entries() == [("strata_a", 0), ("_ZN6strata1BEv", 0x1A40), ("strata_c", None)],
              "names with and without a place; a malformed place is no name")
        check(enaga_cached.hot_text_names() == ["strata_a", "_ZN6strata1BEv", "strata_c"], "the names alone")
        entries = enaga_cached.hot_text_entries()
        places = {n: a for n, a in entries if a is not None}
        script = enaga_cached.hot_text_script(APP_LD, [n for n, _ in entries], (), places)
        body = script.split(".text : {")[1].split("}")[0]
        rows = [r.strip() for r in body.splitlines() if r.strip() and not r.strip().startswith("/*")]
        check(rows[:8] == ["strata_hot_begin = .;", ". = MAX(., strata_hot_begin + 0x0);",
                           "*(.text.strata_a)", "*(.text:strata_a)",
                           ". = MAX(., strata_hot_begin + 0x1a40);", "*(.text._ZN6strata1BEv)",
                           "*(.text.strata_c)", "*(.text:strata_c)"],
              "the list's start is marked and a placed name's statements follow its move")
        check(enaga_cached.hot_text_script(APP_LD, ["strata_a"]).count("strata_hot_begin") == 0,
              "a list without places links as before")
    finally:
        if saved is None:
            os.environ.pop("STRATA_HOT_TEXT", None)
        else:
            os.environ["STRATA_HOT_TEXT"] = saved


def test_hot_balance(check, t):
    """tools/hot_text.py --balance: a run's heat by section and by L2 set, and a reorder that takes
    two hot sections off the L2 set a third hot line already fills."""
    sys.path.insert(0, str(STRATA / "tools"))
    import hot_text
    lst = t / "hot_balance.txt"
    lst.write_text("# a list\nstrata_a @0x0\nstrata_b\nstrata_c\n")
    check(hot_text.hot_list(lst) == ["strata_a", "strata_b", "strata_c"], "the list's names, places left out")
    base, way = 0xC0400000, 64 * 1024
    placed = [(base, 128, ".text.strata_a", "a.o"), (base + 128, way - 128, ".text.strata_b", "b.o"),
              (base + way, 128, ".text.strata_c", "c.o"), (base + way + 128, 64, ".text.cold", "d.o")]
    # 10 blocks: a and c run in every one (a block's first fetch of each misses L1P), b's first line
    # in every other; a main loop line at the L2 set of a and c (set 0) in every block.
    whole = {1: {base: (40, 10, 0, 0, 0), base + 128: (5, 5, 0, 0, 0), base + way: (40, 10, 0, 0, 0)},
             0: {0xC0000000: (10, 10, 0, 0, 0)}}
    run = dict(records=[None] * 10, whole=whole, placed=placed)
    items, fixed, start = hot_text.run_heat(run, hot_text.hot_list(lst))
    check(start == base and sorted(items) == ["strata_a", "strata_b", "strata_c"] and
          items["strata_a"][0] == 1.0 and items["strata_b"][0] == 0.5 and len(items["strata_b"]) == (way - 128) // 32,
          "each hot section's granules carry the share of blocks that fetch them")
    check(fixed[0] == 1.0 and sum(fixed) == 1.0, "a line outside the list counts on its L2 set")
    heat = hot_text.set_heat(["strata_a", "strata_b", "strata_c"], items, start)
    check(heat[0] == 2.0 and heat[1] == 0.5, "laid out as linked, a and c share set 0, b starts on set 1")
    try:
        import numpy  # noqa: F401  (the balance needs it; CI's repo checks may not have it)
    except ImportError:
        print("  skip the balance itself: no numpy")
        return
    order = hot_text.balance(items, fixed, start, steps=300)
    moved = hot_text.set_heat(order, items, start)
    check(max(m + f for m, f in zip(moved, fixed)) < 3.0 and order == hot_text.balance(items, fixed, start, steps=300),
          "the balance takes a or c off set 0, and gives the same order every time")
    check(hot_text.layout_cost(order, items, fixed, start) < hot_text.layout_cost(list(items), items, fixed, start),
          "at a lower cost than the list's own order")
    other = {n: [0.0] * len(h) for n, h in items.items()}
    both = {n: [items[n], other[n]] for n in items}
    one = [hot_text.layout_cost(order, x, f, start) for x, f in ((items, fixed), (other, [0.0] * 512))]
    check(abs(hot_text.layout_cost(order, both, [fixed, [0.0] * 512], start) - sum(one) / 2) < 1e-6,
          "with a row a run, each run's sets are priced and the mean taken")
    # A traced block that runs a, c, a, c, and code outside the list: a and c 64 KiB apart share
    # an L1P line, so each of the four misses; with b first they are 128 bytes apart, and two do.
    traced = [dict(sections=placed, traces=[[base, base + way, base + 4, base + way, 0xC0000000]])]
    events = hot_text.trace_events(traced, list(items))
    l1p = [hot_text.layout_cost(o, items, fixed, start, events) - hot_text.layout_cost(o, items, fixed, start)
           for o in (["strata_a", "strata_b", "strata_c"], ["strata_b", "strata_a", "strata_c"])]
    check(len(events[0]) == 5 and events[-1] == 1 and list(events[0]) == [0, 2, 0, 2, -1] and
          abs(l1p[0] - 5 * hot_text.L1P_CYCLES) < 1e-6 and abs(l1p[1] - 3 * hot_text.L1P_CYCLES) < 1e-6,
          "the L1P term: a traced block's misses in the layout, by where each section lands")


def main():
    failures = []

    def check(ok, label):
        print(f"  {'ok  ' if ok else 'FAIL'} {label}")
        if not ok:
            failures.append(label)

    with tempfile.TemporaryDirectory() as t:
        t = Path(t)
        enaga = t / "enaga"
        for rel, text in {"tools/paths.py": PATHS_PY, "tools/build_app.py": BUILD_APP_PY,
                          "tools/emulate.py": EMULATE_PY, "tools/sysimage.py": "",
                          "tools/blocks.py": BLOCKS_PY,
                          "firmware/build.py": FIRMWARE_PY, "firmware/kernel/a.c": "int a;",
                          "loader/loader.c": "", "include/enaga/app.hpp": "// v1",
                          "runtime/runtime.cpp": ""}.items():
            (enaga / rel).parent.mkdir(parents=True, exist_ok=True)
            (enaga / rel).write_text(textwrap.dedent(text))
        chain = t / "tc"
        (chain / "bin").mkdir(parents=True)
        for tool in ("gcc", "g++", "as", "ld", "objcopy"):
            (chain / "bin" / f"tic6x-elf-{tool}").write_text("x")
        ti = t / "ti"
        (ti / "bin").mkdir(parents=True)
        (ti / "bin" / "cl6x").write_text("x")
        stage = t / "stage"
        stage.mkdir()
        (stage / "a.cpp").write_text("int x;")
        (stage / "a.hpp").write_text("// h")
        env = {**os.environ, "ENAGA_ROOT": str(enaga), "ENAGA_TOOLCHAIN": str(chain),
               "ENAGA_BUILD": str(t / "build1"), "ENAGA_TI_CGT": "none",
               "STRATA_ENAGA_CACHE": str(t / "cache"), "STRATA_ENAGA_CACHE_QUIET": "1",
               "STUB_COUNT": str(t / "count"), "STUB_FW_COUNT": str(t / "fwcount"),
               "STRATA_HOT_TEXT": "off"}      # the runs below that test a hot list name their own

        def builds():
            return int((t / "count").read_text()) if (t / "count").exists() else 0

        def run(*args, **extra):
            r = subprocess.run([sys.executable, "-B", str(WRAPPER), *args], env={**env, **extra},
                               capture_output=True, text=True)
            if r.returncode != 0:
                print(r.stdout, r.stderr)
            return r

        out = t / "APP.ENA"
        run("build_app", str(stage), "-o", str(out), "--name", "STRATA")
        first = out.read_bytes()
        check(builds() == 1, "the first build compiles")
        out.unlink()
        run("build_app", str(stage), "-o", str(out), "--name", "STRATA")
        check(builds() == 1 and out.read_bytes() == first, "the same inputs hit, with the same bytes")
        link_map = stage / "build" / "app.map"
        check(link_map.read_bytes() == b"MAPint x;", "a hit leaves the link map of the build it stored")

        (stage / "build").mkdir(exist_ok=True)
        (stage / "build" / "junk.txt").write_text("output, not input")
        run("build_app", str(stage), "-o", str(out), "--name", "STRATA")
        check(builds() == 1, "build_app's own output folder is not an input")

        (stage / "a.hpp").write_text("// h2")
        run("build_app", str(stage), "-o", str(out), "--name", "STRATA")
        check(builds() == 2, "a changed header misses")

        (enaga / "include" / "enaga" / "app.hpp").write_text("// v2")
        run("build_app", str(stage), "-o", str(out), "--name", "STRATA")
        check(builds() == 3, "a changed Enaga header misses")

        run("build_app", str(stage), "-o", str(out), "--name", "STRATA", ENAGA_TI_CGT=str(ti))
        check(builds() == 4 and out.read_bytes().endswith(b"True"), "cl6x on misses, and is used")

        (chain / "bin" / "tic6x-elf-g++").write_text("a newer compiler")
        run("build_app", str(stage), "-o", str(out), "--name", "STRATA")
        check(builds() == 5, "a changed compiler misses")

        run("build_app", str(stage), "-o", str(out), "--name", "OTHER")
        check(builds() == 6, "another name misses")

        run("build_app", str(stage), "-o", str(out), "--name", "STRATA", ENAGA_TI_CGT=str(ti))
        check(builds() == 7, "cl6x with the default flags builds once")
        run("build_app", str(stage), "-o", str(out), "--name", "STRATA", ENAGA_TI_CGT=str(ti),
            STRATA_TI_FLAGS="--fp_mode=relaxed")
        check(builds() == 8, "other STRATA_TI_FLAGS miss")
        run("build_app", str(stage), "-o", str(out), "--name", "STRATA", STRATA_TI_FLAGS="--fp_mode=relaxed")
        check(builds() == 8, "STRATA_TI_FLAGS do not split a GCC-only build's key")
        run("build_app", str(stage), "-o", str(out), "--name", "STRATA", STRATA_GCC_FLAGS="-Os")
        check(builds() == 9, "STRATA_GCC_FLAGS are an input: a build with them misses")
        run("build_app", str(stage), "-o", str(out), "--name", "STRATA", STRATA_GCC_FLAGS="-Os",
            STRATA_GCC_FLAGS_EXCEPT="a.cpp")
        check(builds() == 10, "and so are the files they leave out")
        run("build_app", str(stage), "-o", str(out), "--name", "STRATA", STRATA_TI_FLAGS="--fp_mode=relaxed")
        check(builds() == 10, "the build without them still hits")

        hot = t / "hot.txt"
        hot.write_text("_ZN6strata6Engine7processEPKfPfm\n")
        run("build_app", str(stage), "-o", str(out), "--name", "STRATA", STRATA_HOT_TEXT=str(hot),
            STRATA_TI_FLAGS="--fp_mode=relaxed")
        check(builds() == 11, "a hot list is an input: a build with one misses")
        hot.write_text("strata_svf_block\n_ZN6strata6Engine7processEPKfPfm\n")
        run("build_app", str(stage), "-o", str(out), "--name", "STRATA", STRATA_HOT_TEXT=str(hot))
        check(builds() == 12, "and so is its order")
        run("build_app", str(stage), "-o", str(out), "--name", "STRATA", STRATA_HOT_TEXT=str(hot))
        check(builds() == 12, "the same list hits")
        run("build_app", str(stage), "-o", str(out), "--name", "STRATA", STRATA_HOT_TEXT=str(t / "none.txt"),
            STRATA_TI_FLAGS="--fp_mode=relaxed")
        check(builds() == 12, "a missing list is the key of a build without one")

        run("build_app", str(stage), "-o", str(out), "--name", "STRATA", STRATA_ENAGA_CACHE="off")
        check(builds() == 13, "STRATA_ENAGA_CACHE=off always builds")

        # emulate: the app hits the cache tools/build.sh filled, the firmware is built once, and a
        # second $ENAGA_BUILD (a parallel scenario) reuses both.
        r1 = run("emulate", str(stage))
        r2 = run("emulate", str(stage), ENAGA_BUILD=str(t / "build2"))
        fw = int((t / "fwcount").read_text())
        check(builds() == 13, "emulate reuses the app tools/build.sh built")
        check(fw == 1, "the firmware is built once for two build folders")
        check(r1.stdout == r2.stdout and '"fw_elf": "FW"' in r2.stdout and
              '"elf_exists": true' in r2.stdout, "a cached firmware result points at real files")

        # emulate with compiled blocks: run() stops every 50 M cycles to compile and install what
        # got hot, then goes on; the caller sees one run of the cycles it asked for.
        import json
        on = json.loads(run("emulate", "--blocks").stdout)
        check(on["on"] and on["cycles"] == 120_000_000 and on["calls"] == 3 and on["seconds"] == 3.0,
              "compiled blocks: one run() is split into rounds and adds up")
        check(on["installs"] == [50_000_000], "compiled blocks: new hot code is installed once")
        off = json.loads(run("emulate", "--blocks", STRATA_EMU_BLOCKS="off").stdout)
        check(not off["on"] and off["calls"] == 1 and off["installs"] == [],
              "STRATA_EMU_BLOCKS=off leaves the emulator alone")

        test_ti_flags(check, enaga)
        test_gcc_flags(check, enaga)
        test_hot_text(check, enaga, t)
        test_step_text(check, enaga, t)
        test_hot_text_tool(check)
        test_hot_places(check, enaga, Path(t))
        test_hot_balance(check, Path(t))

    print(f"{'all pass' if not failures else str(len(failures)) + ' failed'}")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
