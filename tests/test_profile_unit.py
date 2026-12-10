#!/usr/bin/env python3
"""tools/profile_unit.py against a stand-in unit (CI has no SmplTrek, no emulator and no tic6x toolchain): the
memory check against the ELFs, the sampling through Enaga's own usb_debug.Client, the samples file and the report;
tools/profile_unit.sh --report with the app.elf where tools/build.sh leaves it; and `firmware`, the pinned Enaga's
enaga.elf (built and checked when a tic6x toolchain is there, its refusal otherwise).

    python3 -B tests/test_profile_unit.py
"""
import io
import os
import struct
import subprocess
import sys
import tempfile
import types
from pathlib import Path

STRATA = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(STRATA / "tools"))
sys.path.insert(0, str(STRATA / "third_party" / "enaga" / "tools"))
import profile_unit  # noqa: E402
import usb_debug  # noqa: E402

failures = []


def check(ok, label, detail=""):
    print(f"  {'ok  ' if ok else 'FAIL'} {label}{'  ' + detail if detail else ''}")
    if not ok:
        failures.append(label)


# --- a 32-bit little-endian ELF with one code section and its function symbols ----------------------------------

def make_elf(base, functions, build=1):
    """functions: [(name, size in bytes)] laid out from `base`; code words come from the address and `build`, so
    two builds differ everywhere. Returns (bytes, {name: address})."""
    addresses, at = {}, base
    for name, size in functions:
        addresses[name] = at
        at += size
    code = b"".join(struct.pack("<I", (a * 2654435761 + build) & 0xFFFFFFFF) for a in range(base, at, 4))
    strtab = b"\0" + b"".join(name.encode() + b"\0" for name, _ in functions)
    syms = struct.pack("<IIIBBH", 0, 0, 0, 0, 0, 0)
    name_at = 1
    for name, size in functions:
        syms += struct.pack("<IIIBBH", name_at, addresses[name], size, 0x12, 0, 1)    # GLOBAL FUNC in .text
        name_at += len(name) + 1
    shstr = b"\0.text\0.symtab\0.strtab\0.shstrtab\0"
    body = [code, syms, strtab, shstr]
    offsets, at = [], 52
    for part in body:
        offsets.append(at)
        at += len(part)
    shoff = at
    sections = [struct.pack("<10I", *[0] * 10),
                struct.pack("<10I", 1, 1, 6, base, offsets[0], len(code), 0, 0, 32, 0),
                struct.pack("<10I", 7, 2, 0, 0, offsets[1], len(syms), 3, 1, 4, 16),
                struct.pack("<10I", 15, 3, 0, 0, offsets[2], len(strtab), 0, 0, 1, 0),
                struct.pack("<10I", 23, 3, 0, 0, offsets[3], len(shstr), 0, 0, 1, 0)]
    header = b"\x7fELF" + bytes([1, 1, 1]) + bytes(9) + struct.pack("<HHIIIIIHHHHHH", 2, 140, 1, base, 0, shoff,
                                                                      0, 52, 0, 0, 40, len(sections), 4)
    return header + b"".join(body) + b"".join(sections), addresses


APP_BASE = usb_debug.APP_BASE
APP_FUNCS = [("strata_hall_process", 0x400), ("Strata::audio", 0x200), ("VaVoice::run", 0x300),
             ("strata_svf_inplace", 0x100), ("tiny", 8)]
FW_FUNCS = [("kernel_idle", 0x40), ("enaga_envelope_render", 0x200), ("usb_isr", 0x100)]
FW_BASE = 0xC0000000


# --- the stand-in unit: STATUS, PEEK, PROFILE, HELLO over SysEx, with a clock that moves as the client waits ----

class FakeUnit:
    def __init__(self, memory, version="0.6.0", trace=()):
        self.memory = memory                    # {address: word}
        self.version = version
        self.trace = list(trace)                # the PCs the sampler will record, in order
        self.now = 0.0
        self.out = []
        self.requests = []
        self.running = False
        self.recorded = []
        self.started_at = 0.0
        self.interval = 1013
        self.buffer = 0xC0300000
        self.overruns = 3

    def clock(self):
        return self.now

    def _record(self):
        if self.running:
            due = int((self.now - self.started_at) * 1e6 / self.interval)
            while len(self.recorded) < min(due, 8192) and self.trace:
                self.recorded.append(self.trace[len(self.recorded) % len(self.trace)])
            if len(self.recorded) >= 8192:
                self.running = False

    def send(self, sysex):
        command, data = usb_debug.decode(sysex)
        self.requests.append(command)
        reply = lambda d: self.out.append(usb_debug.request(command, d))   # noqa: E731
        if command == usb_debug.HELLO:
            reply(f"ENAGA {self.version} 8".encode())
        elif command == usb_debug.STATUS:
            for line in (f"VERSION {self.version}", "BUILD 0caeebc", "APP STRATA", "APP_STATUS APP RUNNING",
                         f"AUDIO 0 BLOCKS 1000 OVERRUNS {self.overruns}", "AUDIO_LOAD_PEAK 437"):
                reply(line.encode())
            reply(b"")
            self.overruns += 2                  # two clicks between one STATUS and the next
        elif command == usb_debug.PEEK:
            address, words = usb_debug.unnumber(data[:5]), data[5]
            self._record()
            if address >= self.buffer and address < self.buffer + 4 * 8192:
                got = [self.recorded[(address - self.buffer) // 4 + i] for i in range(words)]
            else:
                got = [self.memory.get(address + 4 * i, 0) for i in range(words)]
            reply(usb_debug.number(address, 5) + b"".join(usb_debug.number(w, 5) for w in got))
        elif command == usb_debug.PROFILE:
            op = data[0]
            self._record()
            if op == 1:
                self.running, self.recorded, self.started_at = True, [], self.now
                self.interval = usb_debug.unnumber(data[1:3])
            elif op == 0:
                self.running = False
            reply(bytes([int(self.running)]) + usb_debug.number(len(self.recorded), 5) +
                  usb_debug.number(self.buffer, 5) + usb_debug.number(8192, 3) + usb_debug.number(self.interval, 3))
        else:
            self.out.append(usb_debug.request(usb_debug.ERROR, bytes([command]) + b"UNKNOWN"))

    def receive(self, timeout):
        if self.out:
            out, self.out = self.out, []
            return out
        self.now += max(timeout, 0.001)
        return []


def memory_of(*elves):
    memory = {}
    for data, _ in elves:
        for s in profile_unit._sections(data):
            if s[1] == 1:
                for i in range(0, s[5], 4):
                    memory[s[3] + i], = struct.unpack_from("<I", data, s[4] + i)
    return memory


def args_for(checks, **kw):
    return types.SimpleNamespace(pinned="0.6.0", send=None, package_shown=None, wait=False, seconds=2.0,
                                 interval=1013, check=checks, **kw)


def quiet(*a, **k):
    print(*a, **{**k, "file": io.StringIO()})


def main():
    tmp = Path(tempfile.mkdtemp())
    app, app_at = make_elf(APP_BASE, APP_FUNCS)
    fw, fw_at = make_elf(FW_BASE, FW_FUNCS)
    (tmp / "app.elf").write_bytes(app)
    (tmp / "enaga.elf").write_bytes(fw)

    print("checks: words of code from the ELF")
    app_checks = profile_unit.checks(tmp / "app.elf", "app")
    fw_checks = profile_unit.checks(tmp / "enaga.elf", "firmware", ["kernel_idle"])
    check(len(app_checks) == 4, "four app checks", str(len(app_checks)))
    check(app_checks[0].startswith(f"app:{app_at['strata_hall_process']:08X}:"), "largest function first",
          app_checks[0][:20])
    check(fw_checks[0].startswith(f"firmware:{fw_at['kernel_idle']:08X}:"), "a named symbol before the largest")
    check(not any(f"{app_at['tiny']:08X}" in c for c in app_checks), "a function too small to check is skipped")
    kind, address, words = profile_unit.parse_check(app_checks[1])
    check(len(words) == profile_unit.WORDS and words == profile_unit.words_at(app, address), "the words round-trip")

    # Where the CPU is: half asleep, a quarter in HALL, the rest in other places.
    trace = ([fw_at["kernel_idle"]] * 4 + [app_at["strata_hall_process"] + 16] * 2 + [app_at["VaVoice::run"]] +
             [fw_at["enaga_envelope_render"] + 4])

    print("sample: the build that runs")
    unit = FakeUnit(memory_of((app, 0), (fw, 0)), trace=trace)
    client = usb_debug.Client(unit, clock=unit.clock)
    code, info, samples = profile_unit.sample_on(client, args_for(app_checks + fw_checks), say=quiet)
    check(code == 0, "sampled")
    expected = int(2.0 * 1e6 / 1013)
    check(abs(len(samples) - expected) <= 4, "samples for the seconds asked", f"{len(samples)} vs {expected}")
    check(("firmware_elf", "matches") in info, "the firmware ELF matches")
    check(any(k == "before" and v == "AUDIO_LOAD_PEAK 437" for k, v in info), "STATUS before is kept")
    check(not unit.running, "the sampler is stopped")

    profile_unit.write_samples(tmp / "run.samples", info, samples)
    info2, samples2 = profile_unit.read_samples(tmp / "run.samples")
    check((info2, samples2) == (info, samples), "the samples file round-trips")

    print("report: shares by function (the trace exactly 250 times over)")
    lines = profile_unit.report_lines(usb_debug, info2, trace * 250, tmp / "app.elf", tmp / "enaga.elf")
    text = "\n".join(lines)
    row = {line.split()[-1]: line for line in lines if line[:1] == " " and "%" not in line}
    check("asleep  50.0 %" in text, "half the samples asleep", next((l for l in lines if "asleep" in l), ""))
    check("STRATA  37.5 %   of all samples,  75.0 % of the busy ones" in text, "STRATA's share, of all and of busy")
    check("Enaga   12.5 %" in text, "Enaga awake")
    hall = row.get("strata_hall_process", "")
    check(hall.split()[:2] == ["25.0", "50.0"], "HALL: a quarter of all, half of busy", hall)
    check("load peak 43.7 %" in text, "the unit's load peak in per cent")
    check("overruns while sampling: 2" in text, "the overruns between STATUS before and after")
    check(not any(l.startswith("note:") for l in lines), "no note when both ELFs fit")

    print("sample: another build on the unit")
    other, _ = make_elf(APP_BASE, APP_FUNCS, build=2)
    unit = FakeUnit(memory_of((other, 0), (fw, 0)), trace=trace)
    client = usb_debug.Client(unit, clock=unit.clock)
    said = []
    code, _, samples = profile_unit.sample_on(client, args_for(app_checks + fw_checks),
                                              say=lambda *a, **k: said.append(" ".join(map(str, a))))
    check(code == 1 and not samples, "refused")
    check(usb_debug.PROFILE not in unit.requests, "before any sampling")
    check(any("--send" in s for s in said), "says how to fix it")

    print("sample: another Enaga build")
    old_fw, _ = make_elf(FW_BASE, FW_FUNCS, build=2)
    unit = FakeUnit(memory_of((app, 0), (old_fw, 0)), trace=trace)
    client = usb_debug.Client(unit, clock=unit.clock)
    code, info, samples = profile_unit.sample_on(client, args_for(app_checks + fw_checks), say=quiet)
    check(code == 0 and ("firmware_elf", "differs") in info, "sampled, the firmware marked as differing")
    lines = profile_unit.report_lines(usb_debug, info, samples, tmp / "app.elf", tmp / "enaga.elf")
    check(any(l.startswith("note:") and "not the pin's build" in l for l in lines), "the report says so")
    check(not any("enaga_envelope_render" in l or "(idle)" in l for l in lines), "and names none of its functions")

    print("sample: the unit on another Enaga version")
    unit = FakeUnit(memory_of((app, 0)), version="0.5.0", trace=trace)
    client = usb_debug.Client(unit, clock=unit.clock)
    said = []
    code, _, _ = profile_unit.sample_on(client, args_for(app_checks),
                                        say=lambda *a, **k: said.append(" ".join(map(str, a))))
    check(code == 1 and any("0.5.0" in s and "0.6.0" in s for s in said), "refused, naming both versions")

    print("sample: --wait asks before sampling")
    unit = FakeUnit(memory_of((app, 0)), trace=trace)
    client = usb_debug.Client(unit, clock=unit.clock)
    asked = []
    waiting = args_for(app_checks)
    waiting.wait = True
    code, _, _ = profile_unit.sample_on(client, waiting, say=quiet,
                                        ask=lambda prompt: asked.append(unit.requests[:]))
    check(code == 0 and asked and usb_debug.PROFILE not in asked[0], "asked once, before PROFILE")

    print("samples file: a damaged one is refused")
    bad = tmp / "bad.samples"
    bad.write_text(profile_unit.FORMAT + "\nsamples 3\nC0400000\n")
    try:
        profile_unit.read_samples(bad)
        check(False, "a short file is refused")
    except ValueError:
        check(True, "a short file is refused")

    print("profile_unit.sh --report: the app.elf tools/build.sh leaves, in $ENAGA_BUILD/stage/STRATA/build")
    build = tmp / "strata-build"
    (build / "stage" / "STRATA" / "build").mkdir(parents=True)
    (build / "stage" / "STRATA" / "build" / "app.elf").write_bytes(app)
    (build / "apps" / "STRATA").mkdir(parents=True)          # an emulator's older build, which must not be read
    (build / "apps" / "STRATA" / "app.elf").write_bytes(make_elf(APP_BASE, [("stale_build", 4096)])[0])
    env = dict(os.environ, ENAGA_BUILD=str(build), ENAGA_TOOLCHAIN=str(tmp / "no-toolchain"))
    shell = subprocess.run(["bash", str(STRATA / "tools" / "profile_unit.sh"), "--report", str(tmp / "run.samples")],
                           env=env, capture_output=True, text=True)
    text = (tmp / "run.txt").read_text() if (tmp / "run.txt").exists() else ""
    check(shell.returncode == 0 and "strata_hall_process" in text and "stale_build" not in text,
          "names STRATA's functions from the staged build's app.elf", shell.stderr.strip()[-300:])
    check("no enaga.elf" in shell.stderr and "(Enaga)" in shell.stderr,
          "with no toolchain for enaga.elf it says so and reports anyway")
    shell = subprocess.run(["bash", str(STRATA / "tools" / "profile_unit.sh"), "--report", str(tmp / "run.samples"),
                            "--firmware", str(tmp / "enaga.elf")], env=env, capture_output=True, text=True)
    text = (tmp / "run.txt").read_text() if (tmp / "run.txt").exists() else ""
    check(shell.returncode == 0 and "kernel_idle" not in shell.stderr and "(idle)" in text,
          "--firmware names Enaga's functions from the ELF given", shell.stderr.strip()[-300:])

    print("firmware: the pinned Enaga's enaga.elf")
    toolchain = Path(os.environ.get("ENAGA_TOOLCHAIN", Path.home() / "strata-toolchain" / "tic6x"))
    if (toolchain / "bin" / "tic6x-elf-gcc").exists():
        env = dict(os.environ, ENAGA_TOOLCHAIN=str(toolchain), ENAGA_BUILD=str(build))
        made = subprocess.run([sys.executable, "-B", str(STRATA / "tools" / "profile_unit.py"), "firmware"], env=env,
                              capture_output=True, text=True)
        elf = Path(made.stdout.strip() or tmp / "none")
        names = {name for _, _, name in profile_unit.functions(elf.read_bytes())} if elf.is_file() else set()
        check(made.returncode == 0 and "kernel_loop" in names, "built or taken from the cache",
              f"{made.stdout.strip()} {made.stderr.strip()[-200:]}")
    else:
        print("  (no tic6x toolchain: the build itself is not tried)")
    made = subprocess.run([sys.executable, "-B", str(STRATA / "tools" / "profile_unit.py"), "firmware"],
                          env=dict(os.environ, ENAGA_TOOLCHAIN=str(tmp / "no-toolchain")), capture_output=True, text=True)
    check(made.returncode == 1 and not made.stdout and "no tic6x toolchain" in made.stderr,
          "no toolchain: refused, nothing on stdout", made.stderr.strip())

    print(f"{'FAILED: ' + ', '.join(failures) if failures else 'all passed'}")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
