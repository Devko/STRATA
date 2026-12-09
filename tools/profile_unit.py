#!/usr/bin/env python3
"""The two halves of tools/profile_unit.sh: sampling on the unit, and the report by function.

    profile_unit.py checks ELF KIND [--symbol NAME]...   words to compare with the unit's memory (WSL)
    profile_unit.py sample ENAGA_TOOLS PINNED OUT [--check KIND:ADDR:WORDS]... [--send PACKAGE] [--wait]
                    [--seconds S] [--interval US] [--port NAME]                         (the unit's Python)
    profile_unit.py report ENAGA_TOOLS SAMPLES [--app ELF] [--firmware ELF] [--top N]   (WSL)
    profile_unit.py firmware                             the path of the pin's enaga.elf, built if needed (WSL)

`sample` runs under the Python that sees the unit's MIDI ports (Windows' on Roland's PC: tools/usb_python.sh) and
needs nothing but python-rtmidi. It opens the debug port once (Windows MIDI Services went silent after the first
of several connections, docs/HANDOFF.md), checks the unit's Enaga VERSION against the pin, optionally sends a
package and waits for Enter, compares a few words of the unit's memory with the ELFs (`checks`), samples with
Enaga's PROFILE (third_party/enaga/docs/usb-debug.md, "Profile") and writes the interrupted addresses to OUT,
with the unit's STATUS before and after.

`report` names the addresses with the ELFs' symbols, through Enaga's own usb_debug.profile_table, and adds what the
table leaves out: the time asleep, in Enaga and in STRATA, the share of the busy time, and the unit's own load
figures. It reads only the samples file, so a run can be reported again (another --top, another ELF) later.

Why the memory check: the table is only right for the build that ran. app.elf names the last build in
$ENAGA_BUILD, and the unit may still run another (an older send, the card's install); a mismatch is refused. The
firmware ELF is the pin's own build (Enaga's release builds the same bytes from its tag); when the unit's
firmware differs it is left out and Enaga's time shows as "(Enaga)".

`firmware` gives that ELF: the build the scenarios use, from the cache tools/enaga_cached.py keeps by the Enaga
tree and the toolchain, or built into it now (seconds). Enaga's firmware/build.py run as a script builds the
same ELF but then fails, printing its update files' paths relative to the Enaga tree, when $ENAGA_BUILD is
outside it (as STRATA's always is).
"""
import argparse
import struct
import subprocess
import sys
import time
from pathlib import Path

FORMAT = "strata profile samples 1"
WORDS = 8                                      # words compared at each checked address


# ---- ELF: function symbols and the bytes at an address (32-bit little-endian, as tic6x links) -----------------

def _sections(data):
    if data[:4] != b"\x7fELF" or data[4] != 1 or data[5] != 1:
        raise ValueError("not a 32-bit little-endian ELF")
    shoff, = struct.unpack_from("<I", data, 0x20)
    shentsize, shnum = struct.unpack_from("<HH", data, 0x2E)
    return [struct.unpack_from("<IIIIIIIIII", data, shoff + i * shentsize) for i in range(shnum)]


def functions(data):
    """[(address, size, name)] of the sized function symbols, largest first."""
    sections = _sections(data)
    found = []
    for s in sections:
        if s[1] != 2:                          # SHT_SYMTAB
            continue
        strings = sections[s[6]]
        for at in range(s[4], s[4] + s[5], 16):
            name_at, value, size, info = struct.unpack_from("<IIIB", data, at)
            if info & 0xF == 2 and size >= 4 * WORDS:
                end = data.index(b"\0", strings[4] + name_at)
                found.append((value, size, data[strings[4] + name_at:end].decode("ascii", "replace")))
    return sorted(found, key=lambda f: (-f[1], f[0]))


def words_at(data, address, count=WORDS):
    """The `count` 32-bit words the ELF loads at `address` (from a section with contents in the file)."""
    for s in _sections(data):
        kind, addr, offset, size = s[1], s[3], s[4], s[5]
        if kind == 1 and addr <= address and address + 4 * count <= addr + size:     # SHT_PROGBITS
            at = offset + address - addr
            return list(struct.unpack_from(f"<{count}I", data, at))
    raise KeyError(f"{address:#x}: no section of the ELF holds {count} words there")


def checks(elf, kind, symbols=(), count=4):
    """Checks for `sample --check`: the named functions, then the largest ones, up to `count`, as KIND:ADDR:WORDS.
    Code only, which nothing writes at run time."""
    data = Path(elf).read_bytes()
    funcs = functions(data)
    by_name = {name: address for address, _, name in funcs}
    picked = []
    for name in symbols:
        if name in by_name:
            picked.append(by_name[name])
    for address, _, _ in funcs:
        if len(picked) >= count:
            break
        if address not in picked:
            picked.append(address)
    return [f"{kind}:{a:08X}:" + ",".join(f"{w:08X}" for w in words_at(data, a)) for a in picked]


# ---- The samples file ------------------------------------------------------------------------------------------

def write_samples(path, info, samples):
    lines = [FORMAT] + [f"{key} {value}" for key, value in info] + [f"samples {len(samples)}"]
    lines += [" ".join(f"{pc:08X}" for pc in samples[i:i + 8]) for i in range(0, len(samples), 8)]
    Path(path).write_text("\n".join(lines) + "\n")


def read_samples(path):
    """(info as [(key, value)], samples)."""
    lines = Path(path).read_text().splitlines()
    if not lines or lines[0] != FORMAT:
        raise ValueError(f"{path}: not a samples file from tools/profile_unit.sh")
    info, samples, i = [], [], 1
    while i < len(lines) and not lines[i].startswith("samples "):
        key, _, value = lines[i].partition(" ")
        info.append((key, value))
        i += 1
    if i == len(lines):
        raise ValueError(f"{path}: no samples line")
    count = int(lines[i].split()[1])
    for line in lines[i + 1:]:
        samples += [int(word, 16) for word in line.split()]
    if len(samples) != count:
        raise ValueError(f"{path}: {len(samples)} samples, the header says {count}")
    return info, samples


# ---- sample: on the unit ----------------------------------------------------------------------------------------

def parse_check(text):
    kind, address, words = text.split(":")
    return kind, int(address, 16), [int(w, 16) for w in words.split(",")]


def status_dict(lines):
    return dict(line.split(" ", 1) for line in lines if " " in line)


def sample_on(client, args, say=print, ask=input):
    """The whole job on an open client; returns (exit code, info, samples)."""
    info = []
    status = status_dict(client.status())
    have = status.get("VERSION", "unknown")
    if have != args.pinned:
        say(f"profile_unit: the unit runs Enaga {have}, STRATA is built for {args.pinned}: update the unit's "
            f"firmware", file=sys.stderr)
        return 1, info, []
    if args.send:
        say(f"profile_unit: sending {args.package_shown or args.send} to run from the unit's RAM ...", file=sys.stderr)
        say(client.send_app(Path(args.send).read_bytes(), run=True), file=sys.stderr)
    if args.wait:
        ask("profile_unit: set the unit up (load, PLAY), then press Enter here to start sampling ")
        client.hello()                         # the port may have gone quiet while waiting: wake it
    firmware_ok = None
    for text in args.check:
        kind, address, expected = parse_check(text)
        got = client.peek(address, len(expected))
        same = got == expected
        if kind == "app" and not same:
            say(f"profile_unit: the unit's STRATA is not the build in app.elf (code at {address:08X} differs).\n"
                f"  Send this build first (tools/profile_unit.sh --send), or pass the app.elf of what runs "
                f"(--app)", file=sys.stderr)
            return 1, info, []
        if kind == "firmware":
            firmware_ok = same if firmware_ok is None else firmware_ok and same
    if firmware_ok is not None:
        info.append(("firmware_elf", "matches" if firmware_ok else "differs"))
    before = client.status()
    started = time.strftime("%Y-%m-%d %H:%M:%S")
    samples = client.profile_samples(args.seconds, args.interval)
    after = client.status()
    info += [("started", started), ("seconds", f"{args.seconds:g}"), ("interval_us", str(args.interval))]
    info += [("before", line) for line in before] + [("after", line) for line in after]
    return 0, info, samples


def close(client):
    for port in (client.transport.midi_in, client.transport.midi_out):
        try:
            port.close_port()
        except Exception:                      # already gone (unplugged): nothing to close
            pass


def sample(args):
    sys.path.insert(0, str(args.tools))
    import usb_debug                           # noqa: E402 (Enaga's, from the pin)
    try:
        client = usb_debug.open_port(args.port)
    except SystemExit as e:
        print(e.code, file=sys.stderr)
        if "answered" in str(e.code):
            print("profile_unit: the debug port did not answer. Replug the unit's USB cable and close anything "
                  "holding its second MIDI port (Enaga's Connect page, a MIDI monitor), then try again",
                  file=sys.stderr)
        return 1
    try:
        code, info, samples = sample_on(client, args)
        if code == 0:
            write_samples(args.out, info, samples)
            print(f"profile_unit: {len(samples)} samples in {args.out}", file=sys.stderr)
        return code
    except (TimeoutError, ConnectionError, RuntimeError) as e:
        print(f"\nprofile_unit: {e}", file=sys.stderr)
        return 1
    finally:
        close(client)


# ---- report: by function ---------------------------------------------------------------------------------------

def report_lines(usb_debug, info, samples, app=None, firmware=None, top=30):
    get = dict(info)
    elves = [e for e in (app, firmware) if e]
    notes = []
    if firmware and get.get("firmware_elf") == "differs":
        elves.remove(firmware)
        notes.append("the unit's Enaga is not the pin's build: its functions show as (Enaga), its sleep too")
    elif not firmware:
        notes.append("no enaga.elf: Enaga's functions and its sleep show as (Enaga)")
    table = usb_debug.profile_table(samples, elves, top=10 ** 6)
    total = max(1, len(samples))
    idle = sum(n for n, _, name in table if name == "(idle)")
    in_app = sum(1 for pc in samples if pc >= usb_debug.APP_BASE)
    busy = max(1, total - idle)

    def status(which, key):
        for k, v in info:
            if k == which and v.startswith(key + " "):
                return v[len(key) + 1:]
        return None

    out = [f"{len(samples)} samples, every {get.get('interval_us', '?')} us, "
           f"started {get.get('started', '?')}"]
    def overruns(which):
        audio = status(which, "AUDIO") or ""
        words = audio.split()
        return int(words[words.index("OVERRUNS") + 1]) if "OVERRUNS" in words[:-1] else None

    which = "after" if status("after", "VERSION") else "before"
    if status(which, "VERSION"):
        peak = status(which, "AUDIO_LOAD_PEAK")
        peak_text = f"{int(peak) / 10:.1f} %" if peak and peak.isdigit() else "?"
        out.append(f"unit: Enaga {status(which, 'VERSION')} ({status(which, 'BUILD') or '?'}), "
                   f"app {status(which, 'APP') or '?'}, load peak {peak_text} (STATUS, {which} sampling)")
    first, last = overruns("before"), overruns("after")
    if first is not None and last is not None:
        out.append(f"overruns while sampling: {last - first}")
    if idle:
        out.append(f"asleep {100 * idle / total:5.1f} %   (idle, and Enaga's interrupt handlers: usb-debug.md)")
    out.append(f"STRATA {100 * in_app / total:5.1f} %   of all samples, {100 * in_app / busy:5.1f} % of the busy ones")
    out.append(f"Enaga  {100 * (total - in_app - idle) / total:5.1f} %   "
               + ("awake, below the app's base" if idle else "below the app's base, asleep or not"))
    out += [f"note: {n}" for n in notes]
    out.append("")
    out.append("   all   busy   samples  function")
    for count, share, name in table[:top]:
        busy_share = "" if name == "(idle)" else f"{100 * count / busy:5.1f}"
        out.append(f"{share * 100:6.1f} {busy_share:>6} {count:9d}  {name}")
    return out


def firmware_elf(strata=Path(__file__).resolve().parents[1]):
    """The pinned Enaga's enaga.elf, through tools/enaga_cached.py's firmware cache (shared with the scenarios)."""
    import importlib
    import importlib.util
    enaga = strata / "third_party" / "enaga"
    for folder in (enaga / "tools", strata / "tools"):
        if str(folder) not in sys.path:
            sys.path.insert(0, str(folder))
    import enaga_cached                        # noqa: E402
    paths = importlib.import_module("paths")
    if not paths.toolchain_present():
        raise RuntimeError(f"no tic6x toolchain at {paths.TOOLCHAIN} (tools/fetch_enaga_toolchain.sh)")
    spec = importlib.util.spec_from_file_location("enaga_firmware_build", enaga / "firmware" / "build.py")
    firmware_build = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(firmware_build)
    enaga_cached.wrap_firmware(firmware_build, paths)
    return Path(firmware_build.build()["elf"])


def report(args):
    sys.path.insert(0, str(args.tools))
    import usb_debug                           # noqa: E402
    info, samples = read_samples(args.samples)
    lines = report_lines(usb_debug, info, samples, args.app, args.firmware, args.top)
    text = "\n".join(lines) + "\n"
    print(text, end="")
    if args.out:
        Path(args.out).write_text(text)
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    sub = ap.add_subparsers(dest="command", required=True)
    c = sub.add_parser("checks", help="KIND:ADDR:WORDS to compare with the unit's memory")
    c.add_argument("elf", type=Path)
    c.add_argument("kind", choices=("app", "firmware"))
    c.add_argument("--symbol", action="append", default=[], help="a function to check first")
    s = sub.add_parser("sample", help="sample on the unit (the Python that sees its MIDI ports)")
    s.add_argument("tools", type=Path, help="Enaga's tools folder, holding usb_debug.py")
    s.add_argument("pinned", help="the Enaga version STRATA is built for")
    s.add_argument("out", type=Path, help="the samples file to write")
    s.add_argument("--check", action="append", default=[], help="KIND:ADDR:WORDS from `checks`")
    s.add_argument("--send", help="a package to run from RAM first")
    s.add_argument("--package-shown", help="the package's path as the person sees it")
    s.add_argument("--wait", action="store_true", help="wait for Enter before sampling")
    s.add_argument("--seconds", type=float, default=8.0)
    s.add_argument("--interval", type=int, default=1013)
    s.add_argument("--port", help="a part of the debug port's name")
    r = sub.add_parser("report", help="the samples by function")
    r.add_argument("tools", type=Path, help="Enaga's tools folder, holding usb_debug.py")
    r.add_argument("samples", type=Path)
    r.add_argument("--app", type=Path, help="STRATA's app.elf")
    r.add_argument("--firmware", type=Path, help="Enaga's enaga.elf")
    r.add_argument("--top", type=int, default=30)
    r.add_argument("--out", type=Path, help="also write the report here")
    sub.add_parser("firmware", help="the path of the pinned Enaga's enaga.elf, built if the cache lacks it")
    args = ap.parse_args(argv)
    if args.command == "checks":
        print("\n".join(checks(args.elf, args.kind, args.symbol)))
        return 0
    if args.command == "firmware":
        try:
            print(firmware_elf())
        except (RuntimeError, OSError, subprocess.CalledProcessError) as e:
            print(f"error: no enaga.elf: {e}", file=sys.stderr)
            return 1
        return 0
    return sample(args) if args.command == "sample" else report(args)


if __name__ == "__main__":
    sys.exit(main())
