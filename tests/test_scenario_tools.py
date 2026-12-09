#!/usr/bin/env python3
"""The scenario harness's own pieces, against fakes (CI has no emulator and no tic6x toolchain):

  tools/enaga_cached.py  wrap_full_log  every log line since boot, not the newest 16
                         wrap_turn      no detent lost when a main-loop pass outlasts a phase
                         wrap_block_inputs  keys and turns reach the app in the same audio block
                                        whatever the main loop's pace
                         wrap_compile   one object per source, cached by its inputs, in parallel
  tools/scenario_pick.py which scenarios a change needs (tools/scenarios.sh --changed)
  tools/menu_rows.py     a menu row's place, read from the enum that orders the menu
  tools/load_baseline.py each scenario's peak load against its baseline (tools/scenarios.sh)
  tools/unit_predict.py  the unit model's pricing, its case windows, BENCH.TXT and --load's output

    python3 -B tests/test_scenario_tools.py
"""
import os
import sys
import tempfile
import types
from pathlib import Path

STRATA = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(STRATA / "tools"))
import enaga_cached  # noqa: E402
import load_baseline  # noqa: E402
import menu_rows  # noqa: E402
import scenario_pick  # noqa: E402
import unit_predict  # noqa: E402

failures = []


def check(ok, label, detail=""):
    print(f"  {'ok  ' if ok else 'FAIL'} {label}{'  ' + detail if detail else ''}")
    if not ok:
        failures.append(label)


# --- a fake emulator: Enaga's log ring and its encoder decoder --------------------------------
MS = 372_000
RING = 32
LOG_COUNT, LOG_LINES, LAST_PHASE = 0x1000, 0x2000, 0x3000


class FakeCpu:
    """Guest memory with Enaga's log ring; a main loop that polls the encoders every `pass_ms`
    (firmware/hal/encoders.c's decoder) and logs `per_run` lines on every run() call."""

    def __init__(self, pass_ms=1, per_run=0):
        self.cycles, self.pass_ms, self.per_run = 0, pass_ms, per_run
        self.count, self.lines = 0, [b""] * RING
        self.pins = {}
        self.last_phase, self.direction, self.encoder_count = [3] * 5, [0] * 5, [0] * 5
        self.next_poll = 0

    def log(self, text):
        self.lines[self.count % RING] = text.encode()
        self.count += 1

    def gpio_input(self, bank, pin, value):
        self.pins[(bank, pin)] = int(bool(value))

    def phase(self, encoder):
        (ba, pa), (bb, pb) = ENCODER_PINS[encoder]
        return self.pins.get((ba, pa), 1) | self.pins.get((bb, pb), 1) << 1

    def poll(self):
        for i in range(5):
            now = self.phase(i)
            if now == self.last_phase[i]:
                continue
            if now == 3:
                self.direction[i] = 0
            elif self.last_phase[i] == 3:
                self.direction[i] = -1 if now == 1 else 1 if now == 2 else 0
            elif now == 0 and self.direction[i]:
                self.encoder_count[i] += self.direction[i]
            self.last_phase[i] = now

    def run(self, cycles):
        end = self.cycles + cycles
        while self.next_poll < end:
            self.poll()
            self.next_poll += self.pass_ms * MS
        self.cycles = end
        for _ in range(self.per_run):
            self.log(f"line {self.count}")
        return {"cycles": self.cycles, "status": "budget"}

    def state(self):
        return {"cycles": self.cycles}

    def read(self, address, size):
        if address == LOG_COUNT:
            return self.count.to_bytes(4, "little")
        if address == LOG_LINES:
            return b"".join(line.ljust(40, b"\0")[:40] for line in self.lines)[:size]
        if LAST_PHASE <= address < LAST_PHASE + 5:
            return bytes(self.last_phase[address - LAST_PHASE:address - LAST_PHASE + size])
        raise ValueError(hex(address))


ENCODER_PINS = [((3, 14), (3, 15)), ((3, 12), (3, 10)), ((5, 2), (5, 0)), ((5, 5), (5, 4)), ((5, 7), (5, 8))]


def fake_emulate(cpu_factory):
    """A module shaped like Enaga's tools/emulate.py, as far as the wrappers use it."""
    m = types.ModuleType("emulate")
    m.MS, m.LOG_LINES, m.ENCODER_PINS = MS, RING, ENCODER_PINS

    def turn(emu, encoder, detents, phase_ms=3):         # emulate.py's own: 3 ms a phase
        (ba, pa), (bb, pb) = ENCODER_PINS[encoder]
        for _ in range(abs(detents)):
            for phase in ((2, 0, 1, 3) if detents > 0 else (1, 0, 2, 3)):
                emu.cpu.gpio_input(ba, pa, phase & 1)
                emu.cpu.gpio_input(bb, pb, phase >> 1 & 1)
                emu.run(phase_ms * MS)

    class Emulation:
        def __init__(self, names=None):
            self.cpu = cpu_factory()
            self.names = names if names is not None else \
                {"log_count": LOG_COUNT, "log_lines": LOG_LINES, "last_phase": LAST_PHASE}

        def word(self, name):
            return int.from_bytes(self.cpu.read(self.names[name], 4), "little")

        def run(self, cycles, slice_cycles=1_000_000):   # emulate.py's: in 1 M-cycle slices
            end = self.cpu.cycles + cycles
            while self.cpu.cycles < end:
                self.cpu.run(min(slice_cycles, end - self.cpu.cycles))
            return {"error": None}

        def log(self):                                   # emulate.py's: the newest 16
            count = self.word("log_count")
            raw = self.cpu.read(self.names["log_lines"], RING * 40)
            return [raw[(i % RING) * 40:(i % RING) * 40 + 40].split(b"\0")[0].decode()
                    for i in range(max(0, count - 16), count)]

        def report(self):
            return {"log": self.log()}

        def turn(self, encoder, detents, phase_ms=3):
            m.turn(self, encoder, detents, phase_ms)

    m.turn, m.Emulation = turn, Emulation
    return m


def test_full_log():
    em = fake_emulate(lambda: FakeCpu(per_run=1))
    enaga_cached.wrap_full_log(em)
    emu = em.Emulation()
    emu.cpu.log("ENAGA 0.4.0")
    emu.run(100 * 1_000_000)                              # 100 slices, a line each
    log = emu.report()["log"]
    check(len(log) == 101 and log[0] == "ENAGA 0.4.0" and log[-1] == "line 100",
          "the report's log holds every line since boot", f"{len(log)} lines, first {log[:1]}")
    check(emu.report()["log_lost"] == 0, "no line lost at a line a slice")
    em2 = fake_emulate(lambda: FakeCpu(per_run=40))
    enaga_cached.wrap_full_log(em2)
    emu2 = em2.Emulation()
    emu2.run(1_000_000)
    check(emu2.report()["log_lost"] == 8 and len(emu2.log()) == 32,
          "more lines than the ring in one slice are counted as lost", str(emu2.report()["log_lost"]))


def test_turn():
    slow = lambda: FakeCpu(pass_ms=5)                      # a main-loop pass of 5 ms > 3 ms a phase
    plain = fake_emulate(slow)
    emu = plain.Emulation()
    emu.turn(2, 32)
    check(emu.cpu.encoder_count[2] < 32, "emulate.py's own turn loses detents to a slow main loop",
          f"{emu.cpu.encoder_count[2]} of 32")
    wrapped = fake_emulate(slow)
    enaga_cached.wrap_turn(wrapped)
    emu = wrapped.Emulation()
    emu.turn(2, 32)
    emu.turn(1, -5)
    check(emu.cpu.encoder_count[2] == 32 and emu.cpu.encoder_count[1] == -5,
          "the wrapped turn loses none", f"{emu.cpu.encoder_count[2]}, {emu.cpu.encoder_count[1]}")
    fast = fake_emulate(lambda: FakeCpu(pass_ms=1))
    enaga_cached.wrap_turn(fast)
    emu = fast.Emulation()
    emu.turn(0, 4)
    check(emu.cpu.cycles == 4 * 4 * 3 * MS, "with a quick main loop a detent still takes 12 ms",
          f"{emu.cpu.cycles / MS:.0f} ms")
    nosym = fake_emulate(slow)
    enaga_cached.wrap_turn(nosym)
    emu = nosym.Emulation(names={"log_count": LOG_COUNT, "log_lines": LOG_LINES})
    emu.turn(2, 8)
    check(emu.cpu.cycles == 8 * 4 * 3 * MS, "without a last_phase symbol it is emulate.py's turn")


# --- a fake emulator with audio blocks: Enaga's key sampler and encoder counts ---------------
BLOCK = 496_000
AUDIO_START = 80_000_000
SYMBOLS = {name: 0x5000 + 0x40 * i for i, name in enumerate(
    ("audio_blocks", "ms_count", "sampled_ms", "open_once", "debounced", "last_keys", "encoder_count",
     "encoder_last"))}


class BlockCpu:
    """Audio interrupts every BLOCK cycles from AUDIO_START (the codec's pace, whatever the build),
    and a main-loop pass `isr` cycles after each one (the build's speed): the pass samples the keys
    once 6 ms have passed since the last sample (firmware/hal/keys.c) and hands the app any new
    encoder count. Records the audio block each change reached the app for."""

    def __init__(self, isr):
        self.cycles, self.isr, self.entered = 0, isr, 0
        self.raw, self.last_keys, self.sampled_ms, self.open_once = 0, 0, 0, 0
        self.encoder_count, self.encoder_last = [0] * 5, [0] * 5
        self.passes, self.got = [], []

    def entry(self, k):
        return AUDIO_START + k * BLOCK

    def key_input(self, key, down):
        self.raw = self.raw | 1 << key if down else self.raw & ~(1 << key)

    def main_pass(self):
        ms = self.cycles // MS
        if ms - self.sampled_ms >= 6:
            self.sampled_ms = ms
            if self.raw != self.last_keys:
                self.got.append(("keys", self.raw, self.entered))
                self.last_keys = self.raw
        for i in range(5):
            if self.encoder_count[i] != self.encoder_last[i]:
                self.got.append(("turn", i, self.encoder_count[i] - self.encoder_last[i], self.entered))
                self.encoder_last[i] = self.encoder_count[i]

    def run(self, cycles):
        end = self.cycles + cycles
        while True:
            entry = self.entry(self.entered)
            nxt = min([entry] + self.passes)
            if nxt > end or (nxt == end and cycles == 0) or (nxt == end and nxt == entry):
                break
            self.cycles = nxt
            if nxt == entry:
                self.entered += 1
                self.passes.append(nxt + self.isr)
            else:
                self.passes.remove(nxt)
                self.main_pass()
        self.cycles = end
        return {"cycles": self.cycles, "status": "budget"}

    def run_until(self, cycles, interrupt=None):
        entry = self.entry(self.entered)
        if entry > self.cycles + cycles:
            return self.run(cycles)
        self.run(entry - self.cycles)
        return {"cycles": self.cycles, "status": "stopped"}

    def state(self):
        return {"cycles": self.cycles}

    def _value(self, name):
        return {"audio_blocks": self.entered, "ms_count": self.cycles // MS, "sampled_ms": self.sampled_ms,
                "open_once": self.open_once, "debounced": self.last_keys, "last_keys": self.last_keys}[name]

    def read(self, address, size):
        base = SYMBOLS["encoder_count"]
        if base <= address < base + 20:
            return (self.encoder_count[(address - base) // 4] & 0xFFFFFFFF).to_bytes(4, "little")[:size]
        name = next(n for n, a in SYMBOLS.items() if a == address)
        return (self._value(name) & ((1 << 8 * size) - 1)).to_bytes(size, "little")

    def write(self, address, data):
        value = int.from_bytes(data, "little")
        base = SYMBOLS["encoder_count"]
        if base <= address < base + 20:
            self.encoder_count[(address - base) // 4] = value - (1 << 32) if value & 0x80000000 else value
            return
        name = next(n for n, a in SYMBOLS.items() if a == address)
        if name == "sampled_ms":
            self.sampled_ms = value - (1 << 32) if value & 0x80000000 else value
        elif name == "open_once":
            self.open_once = value


def block_emulate(isr):
    """A module shaped like Enaga 0.6.0's emulate.py, as far as wrap_block_inputs uses it."""
    m = types.ModuleType("emulate")
    m.MS, m.AUDIO_INTERRUPT, m.BLOCK_CYCLES = MS, 8, BLOCK

    def turn(emu, encoder, detents, phase_ms=3):         # the pins' turn, a detent each 12 ms
        for _ in range(abs(detents)):
            emu.cpu.encoder_count[encoder] += 1 if detents > 0 else -1
            emu.run(4 * phase_ms * MS)

    class Emulation:
        def __init__(self, names=None):
            self.cpu = BlockCpu(isr)
            self.names = dict(SYMBOLS) if names is None else names
            self.inputs = []

        def word(self, name):
            return int.from_bytes(self.cpu.read(self.names[name], 4), "little")

        def run(self, cycles, slice_cycles=1_000_000):
            end = self.cpu.cycles + cycles
            while self.cpu.cycles < end:
                self.cpu.run(min(slice_cycles, end - self.cpu.cycles))
            return {"error": None, "host_seconds": 0.0, "cycles": self.cpu.cycles}

        def key(self, key, down):
            self.cpu.key_input(key, down)
            self.inputs.append(dict(cycles=self.cpu.cycles, key=key, down=down))

        def key_at_block(self, block, key, down):
            self.key(key, down)

        def turn_at_block(self, block, encoder, detents):
            pass

        def turn(self, encoder, detents, phase_ms=3):
            m.turn(self, encoder, detents, phase_ms)

    m.turn, m.Emulation = turn, Emulation
    return m


def script(emu):
    """A scenario's inputs: PLAY tapped, a knob turned, OK held, at cycles as a scenario gives them."""
    emu.run(300_123_457)
    emu.key(22, True)
    emu.run(12_000_000)
    emu.key(22, False)
    emu.run(50_000_000)
    emu.turn(4, -3)
    emu.run(7_654_321)
    emu.key(23, True)
    emu.run(20_000_000)
    emu.key(23, False)
    emu.run(20_000_000)
    return emu.cpu.got, emu.cpu.cycles


def test_block_inputs():
    plain = [script(block_emulate(isr).Emulation()) for isr in (30_000, 400_000)]
    check(plain[0][0] != plain[1][0], "plain cycle-timed keys reach the app in different blocks on a fast "
          "and a slow build", f"{[g[-1] for g in plain[0][0]]} vs {[g[-1] for g in plain[1][0]]}")
    runs = []
    for isr in (30_000, 400_000):
        em = block_emulate(isr)
        enaga_cached.wrap_block_inputs(em)
        runs.append(script(em.Emulation()))
    (fast, fast_end), (slow, slow_end) = runs
    check(fast == slow, "with wrap_block_inputs every input reaches the app in the same block on both",
          f"{fast} vs {slow}")
    check(fast_end == slow_end == plain[0][1], "the run takes exactly the cycles it was given",
          f"{fast_end}, {slow_end}, plain {plain[0][1]}")
    keys = [g for g in fast if g[0] == "keys"]
    check(len(keys) == 4 and keys[0][1] == 1 << 22 and keys[1][1] == 0 and keys[2][1] == 1 << 23,
          "presses and releases arrive in order", str(keys))
    press_block = keys[0][2]
    next_entry = -(-(300_123_457 - AUDIO_START) // BLOCK)
    check(press_block == next_entry + 1,
          "a press reaches the app in the pass after the next audio interrupt", str(press_block))
    turns = [g for g in fast if g[0] == "turn"]
    check([t[2] for t in turns] == [-1, -1, -1] and turns[1][3] - turns[0][3] == 9,
          "a turn is one detent at a time, 12 ms (9 blocks) apart", str(turns))
    nosym = block_emulate(30_000)
    enaga_cached.wrap_block_inputs(nosym)
    emu = nosym.Emulation(names={k: v for k, v in SYMBOLS.items() if k != "sampled_ms"})
    emu.key(22, True)
    check(emu.cpu.raw == 1 << 22, "without the sampler's symbols a key is set at once, as before")
    os.environ["STRATA_BLOCK_INPUTS"] = "off"
    off = block_emulate(30_000)
    enaga_cached.wrap_block_inputs(off)
    check(script(off.Emulation())[0] == plain[0][0], "STRATA_BLOCK_INPUTS=off leaves the inputs cycle-timed")
    del os.environ["STRATA_BLOCK_INPUTS"]
    check(enaga_cached.first_input_cycle(368_000_000) == enaga_cached.first_input_cycle(330_000_000),
          "the first key waits for the same cycle whichever build boots faster")
    check(enaga_cached.first_input_cycle(enaga_cached.READY_FLOOR + 50_000_000)
          == enaga_cached.READY_FLOOR + 50_000_000 + enaga_cached.BOOT_MARGIN,
          "a boot past the floor still gets its margin")


def test_compile():
    with tempfile.TemporaryDirectory() as d:
        d = Path(d)
        os.environ["STRATA_ENAGA_CACHE"] = str(d / "cache")
        app = d / "stage"
        app.mkdir()
        (app / "a.cpp").write_text("a1")
        (app / "b.cpp").write_text("b1")
        (app / "loops.ti.c").write_text("t1")
        (app / "x.hpp").write_text("h1")
        runtime = d / "runtime"
        runtime.mkdir()
        (runtime / "runtime.cpp").write_text("rt")
        compiled = []
        tool = d / "g++"
        tool.write_text("compiler")

        def compile_source(src, out, name=None):
            obj = Path(out) / f"{name or Path(src).name}.o"
            compiled.append(Path(src).name)
            obj.write_bytes(b"OBJ " + Path(src).read_bytes())
            return obj

        ba = types.SimpleNamespace(compile_source=compile_source, RUNTIME=runtime, CFLAGS=["-c"],
                                   CXXFLAGS=["-x"], TIFLAGS=["-O3"], GCC=tool, GXX=tool)
        paths = types.SimpleNamespace(ti_present=lambda: False, TI_CGT=None)
        enaga_cached._header_digests.clear()
        precompile = enaga_cached.wrap_compile(ba, paths)
        out = d / "out"
        precompile(app, out)
        check(sorted(compiled) == ["a.cpp", "b.cpp", "loops.ti.c", "runtime.cpp"],
              "the first build compiles every source and the runtime", str(sorted(compiled)))
        compiled.clear()
        for src in ("a.cpp", "b.cpp", "loops.ti.c"):
            ba.compile_source(app / src, out)
        ba.compile_source(runtime / "runtime.cpp", out, "enaga.runtime.cpp")
        check(compiled == [] and (out / "a.cpp.o").read_bytes() == b"OBJ a1",
              "build()'s own loop after it finds every object cached", str(compiled))
        (app / "b.cpp").write_text("b2")
        compiled.clear()
        precompile(app, d / "out2")
        check(compiled == ["b.cpp"] and (d / "out2" / "b.cpp.o").read_bytes() == b"OBJ b2",
              "a changed source recompiles that source alone", str(compiled))
        (app / "x.hpp").write_text("h2")
        enaga_cached._header_digests.clear()
        compiled.clear()
        precompile(app, d / "out3")
        check(len(compiled) == 3, "a changed header recompiles the app's sources", str(sorted(compiled)))
        os.environ["STRATA_ENAGA_CACHE"] = "off"
        compiled.clear()
        precompile(app, d / "out4")
        check(len(compiled) == 4, "STRATA_ENAGA_CACHE=off compiles everything")
        del os.environ["STRATA_ENAGA_CACHE"]


def test_build_checks():
    """build_app.main (Enaga 0.5.0) calls build() with a fifth argument, checks; the wrapper takes
    it and caches neither a checked build nor its objects."""
    with tempfile.TemporaryDirectory() as tmp:
        d = Path(tmp)
        os.environ["STRATA_ENAGA_CACHE"] = str(d / "cache")
        app = d / "app"
        app.mkdir()
        (app / "a.cpp").write_text("a1")
        runtime = d / "runtime"
        runtime.mkdir()
        (runtime / "runtime.cpp").write_text("rt")
        tool = d / "g++"
        tool.write_text("compiler")
        calls = []

        def compile_source(src, out, name=None, checks=False):
            calls.append((Path(src).name, checks))
            obj = Path(out) / f"{name or Path(src).name}.o"
            obj.write_bytes(b"OBJ")
            return obj

        def build(app_dir, out, name=None, app_version=1, checks=False):
            Path(out).mkdir(parents=True, exist_ok=True)
            for src in sorted(Path(app_dir).glob("*.cpp")):
                ba.compile_source(src, out, checks=checks)
            Path(out, "app.elf").write_bytes(b"ELF checks" if checks else b"ELF")
            return {"package": b"PKG", "elf": Path(out) / "app.elf", "checks": checks}

        ba = types.SimpleNamespace(compile_source=compile_source, build=build, RUNTIME=runtime, CFLAGS=["-c"],
                                   CXXFLAGS=["-x"], TIFLAGS=["-O3"], GCC=tool, GXX=tool)
        paths = types.SimpleNamespace(ti_present=lambda: False, TI_CGT=None, TOOLCHAIN=d,
                                      tool=lambda name: d / name)
        enaga_cached._header_digests.clear()
        enaga_cached.wrap_build_app(ba, paths)
        plain = ba.build(app, d / "out", "STRATA", 1, False)
        checked = ba.build(app, d / "out2", "STRATA", 1, True)
        check(plain["checks"] is False and checked["checks"] is True,
              "five positional arguments reach build(), checks included", str((plain, checked)))
        check(("a.cpp", True) in calls, "a checked build compiles with checks", str(calls))
        calls.clear()
        again = ba.build(app, d / "out3", "STRATA", 1, True)
        check(again.get("checks") is True and (d / "out3" / "app.elf").read_bytes() == b"ELF checks",
              "a checked build is built again, not taken from the cache", str(again))
        del os.environ["STRATA_ENAGA_CACHE"]


def test_build_060():
    """Enaga 0.6.0's build_app: build() takes loops too, compile_source() the app folder as an
    include path, per-file flags and a folder for cl6x's assembly, and objects are named by their
    path (object_name). Plain compiles are cached under those names; a --loops build and a
    compile with flags or kept assembly go straight to Enaga."""
    with tempfile.TemporaryDirectory() as tmp:
        d = Path(tmp)
        os.environ["STRATA_ENAGA_CACHE"] = str(d / "cache")
        app = d / "app"
        app.mkdir()
        (app / "a.cpp").write_text("a1")
        runtime = d / "runtime"
        runtime.mkdir()
        (runtime / "runtime.cpp").write_text("rt")
        tool = d / "g++"
        tool.write_text("compiler")
        calls = []

        def compile_source(src, out, name=None, checks=False, include=(), flags=None, keep_asm=None):
            calls.append((Path(src).name, name, [Path(i).name for i in include], flags, keep_asm))
            obj = Path(out) / f"{name or Path(src).name}.o"
            obj.write_bytes(b"OBJ")
            return obj

        def build(app_dir, out, name=None, app_version=1, checks=False, loops=False):
            Path(out).mkdir(parents=True, exist_ok=True)
            for src in sorted(Path(app_dir).glob("*.cpp")):
                ba.compile_source(src, out, ba.object_name(src.relative_to(app_dir)), include=[app_dir],
                                  flags={}, keep_asm=Path(out) / "asm" if loops else None)
            Path(out, "app.elf").write_bytes(b"ELF")
            return {"package": b"PKG", "elf": Path(out) / "app.elf", "loops": ["x"] if loops else []}

        ba = types.SimpleNamespace(compile_source=compile_source, build=build, RUNTIME=runtime, CFLAGS=["-c"],
                                   CXXFLAGS=["-x"], TIFLAGS=["-O3"], GCC=tool, GXX=tool,
                                   object_name=lambda rel: rel.as_posix().replace("/", "__"))
        paths = types.SimpleNamespace(ti_present=lambda: False, TI_CGT=None, TOOLCHAIN=d,
                                      tool=lambda name: d / name)
        enaga_cached._header_digests.clear()
        enaga_cached.wrap_build_app(ba, paths)
        ba.build(app, d / "out", "STRATA", 1, False, False)
        check(("a.cpp", "a.cpp", ["app"], None, None) in calls,
              "the first build compiles with the app folder as an include path", str(calls))
        calls.clear()
        looped = ba.build(app, d / "out2", "STRATA", 1, False, True)
        check(looped["loops"] == ["x"] and any(c[4] is not None for c in calls),
              "six positional arguments reach build(), and a --loops build keeps its assembly", str(calls))
        calls.clear()
        ba.build(app, d / "out3", "STRATA", 2, False, False)
        check(all(c[0] != "a.cpp" for c in calls), "a plain build after it finds a.cpp cached", str(calls))
        del os.environ["STRATA_ENAGA_CACHE"]


def test_pick():
    every = len(scenario_pick.scenarios())
    check(scenario_pick.pick(["docs/MANUAL.md", "README.md", "web/index.html"]) == {},
          "prose needs no scenario")
    check(scenario_pick.pick(["tools/env.sh"]) is None and scenario_pick.pick(["third_party/enaga"]) is None,
          "the harness or Enaga needs every scenario")
    got = scenario_pick.pick(["core/taptempo.hpp"])
    check(set(got) == {"tempo", *scenario_pick.SMOKE}, "a core file needs the scenarios naming it, and smoke",
          str(sorted(got)))
    got = scenario_pick.pick(["dsp/grain.cpp"])
    check({"grain", *scenario_pick.LOAD, *scenario_pick.SMOKE} <= set(got), "a DSP file adds the load set",
          str(sorted(got)))
    got = scenario_pick.pick(["tests/scenario_osc.sh"])
    check("osc" in got and len(got) < every, "a changed scenario is picked, and not everything")
    got = scenario_pick.pick(["tests/scenario_prep_slice.sh"])
    check("prep_slice" in got, "a changed scenario with _ in its name is picked too", str(sorted(got)))
    got = scenario_pick.pick(["app/app.hpp"])
    check(len(got) < every // 3, "a stem every script says as a plain word ('app is running') picks by path only",
          f"{len(got)} of {every}")
    names = scenario_pick.scenarios()
    parts = [scenario_pick.shard(names, k, 5) for k in range(1, 6)]
    check(sorted(sum(parts, [])) == sorted(names) and all(parts), "five shards hold every scenario once, none empty")
    times = [sum(scenario_pick.seconds(n) for n in p) for p in parts]
    check(max(times) - min(times) <= max(scenario_pick.seconds(n) for n in names),
          "shards differ by less than the longest scenario", str([round(t) for t in times]))
    check(scenario_pick.shards_for(["m0"], 1200) == 1 and scenario_pick.shards_for(names, 1) == 8,
          "one shard for a small set, at most eight")
    check(scenario_pick.header("#!/bin/sh\n# covers grain\n\n# more\nset -e\n# not this\n") == "# covers grain\n# more",
          "a scenario's header is its top comment block")
    check(scenario_pick.stem("dsp/valoops.ti.c") == "va" and scenario_pick.stem("app/ui_trackmenu.hpp") == "trackmenu",
          "stems drop ui_, loops and the suffixes")


def test_menu_rows():
    rows = menu_rows.rows("app/ui_perfmix.hpp", "MenuItem")
    check(rows[0] == "save" and "count" not in rows and "chain" in rows, "the FUNC menu's rows, in order")
    check(menu_rows.up("app/ui_perfmix.hpp", "MenuItem", rows[-1]) == 1, "UP once from the first row is the last")
    check(menu_rows.down("app/ui_trackmenu.hpp", "TrackRow", "generate") == 0, "DOWN 0 is the first row")


def test_load_baseline():
    table = {"m0": {"cl6x": 7.24}, "genall": {"cl6x": 43.59, "gcc-only": 80.10}, "gone": {"cl6x": 1.0}}
    lines, rose = load_baseline.check("cl6x", {"m0": 7.24, "genall": 44.60, "stack": 42.8}, table, 1.0)
    check(rose == ["genall"], "a rise over a point fails, and only that scenario", str(rose))
    check(any("new" in l and "stack" in l for l in lines), "a scenario with no baseline is new, not a failure")
    _, rose = load_baseline.check("cl6x", {"genall": 44.59, "m0": 3.0}, table, 1.0)
    check(rose == [], "a rise of exactly the tolerance passes, and a fall never fails")
    _, rose = load_baseline.check("gcc-only", {"genall": 81.5, "m0": 99.0}, table, 1.0)
    check(rose == ["genall"], "each compiler has its own column", str(rose))

    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "baselines.txt"
        check(load_baseline.read(path) == {}, "no file is no baselines")
        changed = load_baseline.update("cl6x", {"genall": 44.6, "m0": 7.24}, table, {"m0", "genall", "stack"})
        load_baseline.write(table, path)
        back = load_baseline.read(path)
        check(back == {"m0": {"cl6x": 7.24}, "genall": {"cl6x": 44.6, "gcc-only": 80.1}},
              "update keeps the other column, drops removed scenarios, and round-trips", str(back))
        check([c[0] for c in changed] == ["genall", "gone"], "update reports only what moved", str(changed))
        results = Path(tmp) / "results.txt"
        results.write_text("m0 7.24\nstack 42.80\n")
        check(load_baseline.read_results(results) == {"m0": 7.24, "stack": 42.8}, "the runner's results read back")
    check(all(len(row) >= 1 for row in load_baseline.read().values()), "tests/load_baselines.txt parses")


def test_unit_predict():
    up = unit_predict
    counts = ("fetches", "l1p_misses", "l1p_seq_misses", "l2_code_misses", "l1d_load_misses", "l1d_store_misses",
              "l2_load_misses", "l2_store_misses", "l2_writebacks", "l1p_misses_other", "l2_code_misses_other",
              "l2_data_misses_other", "l1d_misses_other", "class_cycles")

    def block(start, cycles, **kw):
        a = dict.fromkeys(counts, 0)
        a.update(kw, start_cycle=start, end_cycle=start + cycles)
        return a

    p = up.PENALTY
    a = block(0, 100_000, l1p_misses=10, l1p_seq_misses=4, l1d_load_misses=3, l1d_store_misses=2, l2_code_misses=1,
              l2_load_misses=2, l2_store_misses=1, l2_writebacks=7)
    want = 4 * p["l1p_seq"] + 6 * p["l1p_branch"] + 3 * p["l1d_load"] + 2 * p["l1d_store"] + 4 * p["l2_line"]
    check(up.stall(a, p) == want, "a block's stall prices each count once", f"{up.stall(a, p)} against {want}")
    check(up.code_stall(a, p) == 4 * p["l1p_seq"] + 6 * p["l1p_branch"] + p["l2_line"], "the code part: L1P and L2 code")

    # Two cases: each starts at "run int", its first bar is not measured, its "bench" line comes a slice late.
    M = up.M
    bar = M
    events = [(0, "run int"), (3 * bar + 10 * M, "bench A01 1 1 1 g0 o0"), (20 * M, "run int"),
              (20 * M + 2 * bar + 10 * M, "bench A04 1 1 1 g0 o0")]
    check(up.windows(dict(events=events, bar_cycles=bar)) == [("A01", bar, 3 * bar), ("A04", 20 * M + bar, 20 * M + 2 * bar)],
          "a case's window: its measured bars, the late slice left out")
    blocks = [block(0, 100), block(bar, 49_600), block(2 * bar, 99_200, class_cycles=49_600, l2_load_misses=200),
              block(3 * bar + 5, 100), block(20 * M + bar, 24_800)]
    saved = dict(events=events, bar_cycles=bar, bars=2, gcc_only=True, records=[(b, {}) for b in blocks])
    got = up.predict(saved, p, 2.0)
    check(list(got) == ["A01", "A04"] and got["A01"]["blocks"] == 2 and got["A04"]["blocks"] == 1,
          "each case takes the blocks inside its window", str({k: v["blocks"] for k, v in got.items()}))
    check(abs(got["A01"]["emulator"]["peak"] - 15.0) < 1e-9, "GCC: the class's cycles divided by the loop ratio",
          f'{got["A01"]["emulator"]["peak"]}')
    check(abs(got["A01"]["unit"]["peak"] - (74_400 + 200 * p["l2_line"]) / up.BUDGET * 100) < 1e-9
          and abs(got["A01"]["emulator"]["mean"] - 12.5) < 1e-9, "the unit's block is the emulator's plus its stall")
    cl6x = up.predict(dict(saved, gcc_only=False), p, 2.0)
    check(abs(cl6x["A01"]["emulator"]["peak"] - 20.0) < 1e-9 and abs(cl6x["A01"]["emulator"]["cl6x_code"] - 5.0) < 1e-9,
          "a cl6x run's cycles stand as they are, its cl6x code counted apart")
    frozen = block(0, 100_000, l2_load_misses=2, l2_frozen_writes=5)
    check(up.stall(frozen, dict(p, l2_frozen_write=10.0)) == 2 * p["l2_line"] + 50,
          "a write miss with L2 frozen is priced apart (it fills no line)")

    # The main loop's stretches: busy is the stretch less its IDLE sleep, priced as the unit's; the
    # blocks after a stretch that drew (DRAW_LINES L2 data lines or more) against the rest.
    def stretch(start, cycles, idle, lines, **kw):
        m = block(start, cycles, **kw)
        m.update(idle_cycles=idle, lines_l2_data=lines, l2_frozen_reads=kw.get("l2_code_misses", 0))
        return m
    pairs = [(blocks[1], stretch(bar - 60_000, 50_000, 40_000, 3)),
             (blocks[2], stretch(2 * bar - 60_000, 50_000, 0, up.DRAW_LINES, l2_code_misses=8))]
    loops = up.main_loop(dict(saved, records=pairs), p, 2.0)["A01"]
    check(abs(loops["busy"] - 30_000 / up.BUDGET * 100) < 1e-9
          and abs(loops["unit"] - (30_000 + 4 * p["l2_line"]) / up.BUDGET * 100) < 1e-9
          and loops["frozen_reads"] == 4 and loops["draws"] == 1,
          "the main loop a block: busy cycles less IDLE, its stall priced, its frozen misses", str(loops))
    check(abs(loops["after_draw"] - got["A01"]["unit"]["peak"]) < 1e-9
          and abs(loops["others"] - 49_600 / up.BUDGET * 100) < 1e-9, "the block after a draw, apart from the rest")

    truth = up.predict(saved, dict(p, l2_line=300.0), 2.0)
    q, rms_mean, rms_peak = up.fit([saved], [{n: (f["unit"]["peak"], f["unit"]["mean"]) for n, f in truth.items()}], p, 2.0)
    check(q["l2_line"] == 300.0 and rms_mean < 1e-9 and rms_peak < 1e-9, "--fit finds the L2 penalty that made the figures",
          f'{q["l2_line"]}')

    with tempfile.TemporaryDirectory() as tmp:
        bench = Path(tmp) / "BENCH.TXT"
        bench.write_text("STRATA BENCH\nBUILD CL6X  DEVICE SMPLTREK\nTEMPO 130.0  BARS 8 EACH\n"
                         "LOAD IN % OF THE AUDIO BLOCK\nCASE  PEAK  MEAN  P99   BLOCKS  GUARD  OVER\n"
                         "A01   85.8  41.4  60.2  5625    0      0\nA04   SKIPPED\n")
        check(up.read_unit(bench) == {"A01": (85.8, 41.4)}, "BENCH.TXT: peak and mean a case, SKIPPED left out")
        run = Path(tmp) / "run.pickle"
        run.write_bytes(__import__("pickle").dumps(saved))
        out = Path(tmp) / "out.json"
        argv, sys.argv = sys.argv, ["unit_predict.py", "--load", str(run), "--json", str(out), "--loop-ratio", "2"]
        try:
            import contextlib, io
            text = io.StringIO()
            with contextlib.redirect_stdout(text):
                rc = up.main()
        finally:
            sys.argv = argv
        figures = __import__("json").loads(out.read_text())
        check(rc == 0 and figures["build"] == "gcc-only" and figures["cases"]["A01"]["unit"] == got["A01"]["unit"],
              "--load --json writes what predict() gives")
        lines = [line for line in text.getvalue().splitlines() if line.startswith("UNIT ")]
        check(lines[0].startswith("UNIT A01 peak ") and lines[-1].startswith("UNIT WORST A01 peak"),
              "one UNIT line a case and the worst, for CI", str(lines))


for test in (test_full_log, test_turn, test_block_inputs, test_compile, test_build_checks, test_build_060, test_pick, test_menu_rows, test_load_baseline,
             test_unit_predict):
    print(test.__name__)
    test()
print("all pass" if not failures else f"FAILED: {failures}")
sys.exit(1 if failures else 0)
