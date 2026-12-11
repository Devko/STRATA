#!/usr/bin/env python3
"""Run one of Enaga's tools with its app and firmware builds cached by content.

    python3 -B tools/enaga_cached.py build_app STAGE -o OUT --name STRATA     (tools/build.sh)
    python3 -B tools/enaga_cached.py emulate STAGE --cycles N --key K@C ...   (tests/scenario_*.sh)

Why: Enaga's build_app.build() compiles every source of the app from scratch on every call, and
emulate.py calls it again (and builds the firmware too) on every run. A full tools/scenarios.sh
therefore compiled STRATA 28 times for 14 scenarios, all from the same sources.

How: this imports Enaga's own modules from $ENAGA_ROOT/tools -- third_party/enaga is never
modified (CLAUDE.md) -- and wraps two functions before calling the tool's main():

  build_app.build(app_dir, out, name, app_version)
      keyed by the bytes of every file in app_dir, Enaga's include/ and runtime/ trees,
      build_app.py itself, the toolchain and cl6x in use (path, size and mtime of the compilers)
      and the arguments. A hit returns the stored package and copies app.elf into `out`.
  firmware_build.build(out)      (emulate.py only)
      keyed by the bytes of firmware/, loader/, the tools it imports and the toolchain.

For emulate it also moves the emulator's decode cache next to this one (use_local_decode_cache).

A different source, header, flag, compiler or ENAGA_TI_CGT is a different key, so a hit is
always the exact bytes a fresh build would have produced from the same inputs. The cache lives in
$STRATA_ENAGA_CACHE (default ~/strata-build/cache), outside every per-scenario $ENAGA_BUILD, so
parallel scenarios (tools/scenarios.sh -j) share it. Entries are written to a temporary folder and
renamed into place, so two processes building the same key at once are safe. Delete the folder
to start over; STRATA_ENAGA_CACHE=off turns the cache off.
"""
import hashlib
import importlib
import json
import os
import pickle
import re
import shutil
import sys
import tempfile
import threading
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
STRATA = HERE.parent
ENAGA = Path(os.environ.get("ENAGA_ROOT", STRATA / "third_party" / "enaga")).resolve()

# cl6x flags for STRATA's own *.ti.c loops, after Enaga's TIFLAGS (build_app.py); Enaga's DSP
# library keeps Enaga's flags alone. STRATA_TI_FLAGS replaces this list for one build (an empty
# value: none), which is how tools/ti_ab.sh tries a flag. docs/BUDGET.md, "cl6x flags", has what
# each flag was measured to do; one goes in here only when the A/B shows it wins and the render
# stays identical. --opt_for_speed=5 was tried (2026-12-04): its whole gain and a 1.91-point
# rise in prep_slice both came from core/scopeloops.ti.c, which is fixed in the source instead.
TI_FLAGS = []
# STRATA sources that keep Enaga's flags alone (file names). STRATA_TI_FLAGS_EXCEPT replaces it.
TI_FLAGS_EXCEPT = []


def ti_flags(src=None):
    """The extra cl6x flags for `src` (a STRATA *.ti.c), or the list in force when src is None."""
    value = os.environ.get("STRATA_TI_FLAGS")
    flags = list(TI_FLAGS) if value is None else value.split()
    if src is not None:
        skip = os.environ.get("STRATA_TI_FLAGS_EXCEPT")
        skip = TI_FLAGS_EXCEPT if skip is None else skip.split()
        if Path(src).name in skip:
            return []
    return flags


def gcc_flags(src):
    """Extra GCC flags for `src`, a STRATA C++ source, after Enaga's CXXFLAGS: STRATA_GCC_FLAGS,
    for an A/B on the unit of code size against cycles (-Os, -fno-unroll-loops); none by default.
    STRATA_GCC_FLAGS_EXCEPT names files that keep Enaga's flags (GCC 13.3 ICEs on chord.cpp and
    generate.cpp with -fno-unroll-loops), STRATA_GCC_FLAGS_ONLY the only files that take them.
    Never a *.ti.c (cl6x's on the real build) or Enaga's own sources. Both caches key on them."""
    if Path(src).name.endswith(".ti.c") or not is_strata_source(src):
        return []
    if Path(src).name in os.environ.get("STRATA_GCC_FLAGS_EXCEPT", "").split():
        return []
    only = os.environ.get("STRATA_GCC_FLAGS_ONLY", "").split()
    if only and Path(src).name not in only:
        return []
    return os.environ.get("STRATA_GCC_FLAGS", "").split()


def ti_flags_except():
    skip = os.environ.get("STRATA_TI_FLAGS_EXCEPT")
    return list(TI_FLAGS_EXCEPT) if skip is None else skip.split()


# Hot code first. Enaga's app.ld places .text file by file, in link order, so the ~140 functions
# one audio block runs lie spread over 2.4 MB: on the unit they evict each other in L1P (32 KiB,
# direct-mapped) and use L2's 128-byte lines poorly. tools/hot_text.txt (written by
# tools/hot_text.py from an emulator trace of audio blocks) names them in the order a block first
# runs them; the final link gets a copy of app.ld with one input-section statement per name ahead
# of the catch-all, so they land together at the start of .text, in that order. Nothing else in
# the image changes: the same output sections, the same package. A name is a function section
# without its ".text." (GCC); a C name also matches cl6x's ".text:NAME"; "lib.a:member.o" is an
# archive member's plain .text (libgcc). A name that matches nothing places nothing. A name may
# carry its planned place, "NAME @0x1a40" (tools/hot_text.py --balance: bytes from the list's start,
# which balances L2's sets): the link starts it there, or right after the section before it when
# that one ends later. A build whose sections come out smaller (cl6x's loops) keeps the plan.
# STRATA_HOT_TEXT=off links as Enaga does; STRATA_HOT_TEXT=FILE uses another list.
HOT_TEXT = HERE / "hot_text.txt"
# The step list (tools/step_text.txt, written by tools/step_text.py) follows the hot list: the code
# a bar's first step runs, in groups headed "[group]", each linked together between
# strata_step_<group>_begin and strata_step_<group>_end, which app/stepwarm.hpp reads into L2 ahead
# of a bar. STRATA_STEP_TEXT=off links without it; STRATA_STEP_TEXT=FILE uses another list.
STEP_TEXT = HERE / "step_text.txt"
_STEP_GROUP = re.compile(r"\[([a-z]+)\]")
HOT_TEXT_ANCHOR = "*(.text .text.* .text:*)"
_HOT_NAME = re.compile(r"[A-Za-z_.$][\w.$]*(\.a:[\w.$-]+\.o)?")
_HOT_PLACE = re.compile(r"(\S+)\s+@(0x[0-9a-fA-F]+)")
_C_NAME = re.compile(r"[A-Za-z_][\w]*")


def hot_text_names():
    """The hot list in force: [] when off, or when the file is missing."""
    return [name for name, _ in hot_text_entries()]


def hot_text_entries():
    """The hot list in force as (name, planned place in bytes or None) pairs."""
    chosen = os.environ.get("STRATA_HOT_TEXT", "on")
    if chosen == "off":
        return []
    path = HOT_TEXT if chosen in ("", "on") else Path(chosen)
    if not path.exists():
        return []
    entries = []
    for line in path.read_text().splitlines():
        line = line.split("#", 1)[0].strip()
        placed = _HOT_PLACE.fullmatch(line)
        name, at = (placed.group(1), int(placed.group(2), 16)) if placed else (line, None)
        if name and _HOT_NAME.fullmatch(name):
            entries.append((name, at))
    return entries


def step_text_groups():
    """The step list in force, [(group, [name...])] in the file's order: [] when off or missing.
    Names ahead of the first group header, or already in the hot list, are left out."""
    chosen = os.environ.get("STRATA_STEP_TEXT", "on")
    if chosen == "off":
        return []
    path = STEP_TEXT if chosen in ("", "on") else Path(chosen)
    if not path.exists():
        return []
    hot, groups = set(hot_text_names()), []
    for line in path.read_text().splitlines():
        line = line.split("#", 1)[0].strip()
        header = _STEP_GROUP.fullmatch(line)
        if header:
            groups.append((header.group(1), []))
        elif line and groups and _HOT_NAME.fullmatch(line) and line not in hot:
            groups[-1][1].append(line)
    return [(g, names) for g, names in groups if names]


def hot_text_patterns(names):
    """Input-section statements for the names, one name's in a row, in the list's order."""
    out = []
    for name in names:
        if ".a:" in name:
            archive, member = name.split(":", 1)
            out.append(f"*{archive}:{member}(.text)")
            continue
        out.append(f"*(.text.{name})")
        if _C_NAME.fullmatch(name) and not name.startswith("_Z"):
            out.append(f"*(.text:{name})")
    return out


def hot_text_script(app_ld, names, step_groups=(), places=None):
    """app.ld's text with the hot statements ahead of its catch-all .text statement, or None when
    the script has no such statement exactly once (another Enaga's app.ld: link as Enaga does).
    places ({name: bytes from the list's start}) moves a name's section on to its planned place
    when the sections before it end short of it. The step groups follow the hot list, each on a
    line of its own between its two symbols."""
    if not (names or step_groups) or app_ld.count(HOT_TEXT_ANCHOR) != 1:
        return None
    text = ""
    if names:
        rows = []
        for name in names:
            if places and places.get(name) is not None:
                rows.append(f". = MAX(., strata_hot_begin + 0x{places[name]:x});")
            rows += hot_text_patterns([name])
        hot = "\n        ".join(rows)
        begin = "strata_hot_begin = .;\n        " if places else ""
        text += f"/* STRATA hot text (tools/hot_text.txt) */\n        {begin}{hot}\n        "
    for group, group_names in step_groups:
        step = "\n        ".join(hot_text_patterns(group_names))
        text += (f"/* STRATA step text [{group}] (tools/step_text.txt) */\n        . = ALIGN(128);\n"
                 f"        strata_step_{group}_begin = .;\n        {step}\n"
                 f"        strata_step_{group}_end = .;\n        ")
    return app_ld.replace(HOT_TEXT_ANCHOR, text + HOT_TEXT_ANCHOR)


def wrap_hot_text(build_app, paths):
    """build_app.run with the final link's -T app.ld swapped for hot_text_script()'s copy, written
    beside the objects (app.hot.ld). Every other command runs as it is."""
    if not all(hasattr(build_app, n) for n in ("run", "LD")) or getattr(build_app.run, "hot_text", False):
        return
    real = build_app.run

    def run(args, cwd):
        args = list(args)
        entries, groups = hot_text_entries(), step_text_groups()
        names = [name for name, _ in entries]
        places = {name: at for name, at in entries if at is not None}
        if (names or groups) and args and str(args[0]) == str(build_app.LD) and "-T" in args[:-1]:
            at = args.index("-T") + 1
            script = hot_text_script(Path(args[at]).read_text(), names, groups, places)
            if script is None:
                _say(f"hot text not placed: {Path(args[at]).name} has no single {HOT_TEXT_ANCHOR}")
            else:
                hot = Path(cwd) / "app.hot.ld"
                hot.write_text(script)
                args[at] = hot
        return real(args, cwd)

    run.hot_text = True
    build_app.run = run


def is_strata_source(src):
    """An app source (the staged flat folder), not one of Enaga's (its runtime/dsp library)."""
    try:
        Path(src).resolve().relative_to(ENAGA)
        return False
    except ValueError:
        return True


_SOURCE_SUFFIXES = {".c", ".cpp", ".h", ".hpp", ".s", ".S", ".ld", ".txt", ".py", ".inc"}


def cache_root():
    chosen = os.environ.get("STRATA_ENAGA_CACHE", "")
    if chosen == "off":
        return None
    return Path(chosen) if chosen else Path.home() / "strata-build" / "cache"


def _hash_tree(h, root, label):
    """Every source-like file under root, in a stable order, by relative name and bytes."""
    root = Path(root)
    if not root.exists():
        h.update(f"{label}:missing\n".encode())
        return
    files = [root] if root.is_file() else sorted(p for p in root.rglob("*") if p.is_file())
    for p in files:
        if p.is_file() and (p.suffix in _SOURCE_SUFFIXES or root.is_file()):
            rel = p.name if root.is_file() else p.relative_to(root).as_posix()
            # __pycache__, and build_app's own output when it writes into the app folder
            # (app_dir/build/ when the app is outside the Enaga tree, as STRATA's stage is).
            if "__pycache__" in rel or rel.startswith("build/"):
                continue
            h.update(f"{label}/{rel}\n".encode())
            h.update(hashlib.sha256(p.read_bytes()).digest())


def _hash_tool(h, path):
    """A compiler by where it is, how big it is and when it was installed."""
    p = Path(path)
    if p.exists():
        st = p.stat()
        h.update(f"tool {p} {st.st_size} {st.st_mtime_ns}\n".encode())
    else:
        h.update(f"tool {p} missing\n".encode())


def _toolchain(h, paths):
    h.update(f"toolchain {paths.TOOLCHAIN}\n".encode())
    for name in ("gcc", "g++", "as", "ld", "objcopy"):
        _hash_tool(h, paths.tool(name))
    ti = paths.ti_present() if hasattr(paths, "ti_present") else False
    h.update(f"ti {paths.TI_CGT} {ti}\n".encode())
    if ti:
        _hash_tool(h, Path(paths.TI_CGT) / "bin" / "cl6x")
        h.update(f"strata ti flags {ti_flags()!r} except {ti_flags_except()!r}\n".encode())


def _store(kind, key, write):
    """write(folder) fills a new entry; it lands at <cache>/<kind>/<key> atomically."""
    root = cache_root()
    final = root / kind / key
    final.parent.mkdir(parents=True, exist_ok=True)
    tmp = Path(tempfile.mkdtemp(prefix=f".{key[:12]}.", dir=final.parent))
    try:
        write(tmp)
        try:
            os.rename(tmp, final)
        except OSError:
            pass          # another process stored the same key first: same inputs, same bytes
    finally:
        if tmp.exists():
            shutil.rmtree(tmp, ignore_errors=True)
    return final


def _say(message):
    if os.environ.get("STRATA_ENAGA_CACHE_QUIET") != "1":
        print(f"enaga_cached: {message}", file=sys.stderr)


_HEADER_SUFFIXES = {".h", ".hpp", ".inc"}
_header_digests = {}


def _headers_digest(folder):
    """Every header under `folder`, by name and bytes; once per folder per process."""
    folder = Path(folder)
    if folder not in _header_digests:
        h = hashlib.sha256()
        files = sorted(q for q in folder.rglob("*") if q.is_file() and q.suffix in _HEADER_SUFFIXES)
        for q in files:
            h.update(f"{q.relative_to(folder).as_posix()}\n".encode())
            h.update(hashlib.sha256(q.read_bytes()).digest())
        _header_digests[folder] = h.hexdigest()
    return _header_digests[folder]


def wrap_compile(build_app, paths):
    """One object at a time, cached by its own inputs, so a change recompiles only what it touches.

    build_app.build() compiles every source of the app, one after the other, on every call, and
    the whole-app cache above misses on any change at all: a one-line edit cost the full serial
    build. compile_source() is wrapped here to look each object up in <cache>/obj first, keyed by
    the source's bytes, every header beside it and in Enaga's include/ (any header change
    recompiles everything: coarse, never stale), the compiler that builds it and its flags with
    the include path taken out (the objects carry no path: no -g, no __FILE__), so worktrees with
    the same sources share objects. build() then compiles the misses side by side before Enaga's
    own loop runs, which finds every object in the cache (see wrap_build_app).
    """
    if not all(hasattr(build_app, n) for n in ("compile_source", "RUNTIME", "CFLAGS", "CXXFLAGS")):
        return None                                 # a build_app of another shape: whole builds only
    real = build_app.compile_source
    include = str(ENAGA / "include")

    def key_of(src, ti):
        h = hashlib.sha256(b"strata object cache v1\n")
        if ti:
            h.update(repr(build_app.TIFLAGS).encode())
            h.update(repr(ti_flags(src) if is_strata_source(src) else []).encode())
            _hash_tool(h, Path(paths.TI_CGT) / "bin" / "cl6x")
            h.update(_headers_digest(Path(paths.TI_CGT) / "include").encode())
        else:
            flags = build_app.CFLAGS if src.suffix == ".c" else build_app.CXXFLAGS
            h.update(repr([f.replace(include, "<enaga>/include") for f in map(str, flags)]).encode())
            _hash_tool(h, build_app.GCC if src.suffix == ".c" else build_app.GXX)
            h.update(repr(gcc_flags(src)).encode())
        h.update(f"{src.suffix} {src.name.endswith('.ti.c')}\n".encode())
        h.update(hashlib.sha256(src.read_bytes()).digest())
        h.update(_headers_digest(src.parent).encode())
        h.update(_headers_digest(ENAGA / "include").encode())
        return h.hexdigest()

    def compile_source(src, out, name=None, checks=False, include=(), flags=None, keep_asm=None):
        # Enaga 0.6.0's build passes the app folder as `include` (STRATA's headers sit beside the
        # sources, which the key covers), per-file `flags` from enaga-app.json's "build" (STRATA
        # names none) and `keep_asm` for --loops. A compile with checks, flags or kept assembly is
        # not cached.
        root = cache_root()
        more = {"include": include} if include else {}      # only Enaga 0.6.0 passes these
        if checks or flags or keep_asm:
            if flags:
                more["flags"] = flags
            if keep_asm:
                more["keep_asm"] = keep_asm
            return real(src, out, name, **({"checks": True} if checks else {}), **more)
        extra = gcc_flags(src)
        if extra:
            more["flags"] = {"gcc": extra}
        if root is None:
            return real(src, out, name, **more)
        src, out = Path(src), Path(out)
        obj = out / f"{name or src.name}.o"
        ti = src.name.endswith(".ti.c") and paths.ti_present()
        key = key_of(src, ti)
        entry = root / "obj" / key[:2] / f"{key}.o"
        if entry.exists():
            out.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(entry, obj)
            return obj
        result = real(src, out, name, **more)
        entry.parent.mkdir(parents=True, exist_ok=True)
        tmp = entry.with_name(f".{key}.{os.getpid()}.{threading.get_ident()}")
        shutil.copyfile(obj, tmp)
        os.replace(tmp, entry)
        return result

    build_app.compile_source = compile_source

    def precompile(app_dir, out):
        """Every object build() is about to ask for, compiled side by side (STRATA_BUILD_JOBS, by
        default every core up to 8). Errors are raised as build() would raise them."""
        app_dir, out = Path(app_dir).resolve(), Path(out).resolve()
        # Enaga 0.6.0 names each object by its path from the app folder and passes that folder as
        # an include path; an older build_app names it by the file and passes none.
        named = getattr(build_app, "object_name", None)
        more = {"include": [app_dir]} if named else {}
        work = [(src, named(src.relative_to(app_dir)) if named else None)
                for src in sorted(app_dir.glob("*.cpp")) + sorted(app_dir.glob("*.c"))]
        work.append((build_app.RUNTIME / "runtime.cpp", "enaga.runtime.cpp"))
        out.mkdir(parents=True, exist_ok=True)
        jobs = int(os.environ.get("STRATA_BUILD_JOBS", "0")) or min(os.cpu_count() or 2, 8)
        with ThreadPoolExecutor(max_workers=jobs) as pool:
            for future in [pool.submit(compile_source, src, out, name, **more)
                           for src, name in work]:
                future.result()

    return precompile


def wrap_ti_flags(build_app, paths):
    """build_app.compile_ti with ti_flags() added for STRATA's sources. Enaga's compile_source and
    its DSP library both call compile_ti through the module, so this one place covers every cl6x
    compile; the library's sources (under Enaga) are left as Enaga builds them."""
    if not all(hasattr(build_app, n) for n in ("compile_ti", "run", "TIFLAGS")):
        return
    real = build_app.compile_ti

    def compile_ti(src, obj, cwd, extra=()):
        # Enaga 0.6.0's compile_ti takes the extra flags itself (after its TIFLAGS), and its
        # object cache keys on the whole command, so STRATA's flags go in front of Enaga's extras.
        mine = ti_flags(src) if is_strata_source(src) else []
        return real(src, obj, cwd, [*mine, *extra])

    build_app.compile_ti = compile_ti


def wrap_build_app(build_app, paths):
    wrap_ti_flags(build_app, paths)
    wrap_hot_text(build_app, paths)
    real = build_app.build
    precompile = wrap_compile(build_app, paths) if os.environ.get("STRATA_OBJ_CACHE", "on") != "off" else None

    def build(app_dir, out, name=None, app_version=1, checks=False, loops=False):
        # checks: build_app --checks; loops: --loops (cl6x's notes on each loop, Enaga 0.6.0).
        # Neither build is cached, and neither's objects are.
        extra = {k: True for k, on in (("checks", checks), ("loops", loops)) if on}   # an older
        # build_app takes neither (0.4.0) or only checks (0.5.0)
        if cache_root() is None or checks or loops:
            return real(app_dir, out, name, app_version, **extra)
        h = hashlib.sha256(b"strata build_app cache v2\n")   # v2: entries keep app.map
        h.update(f"args {name} {app_version}\n".encode())
        if os.environ.get("STRATA_GCC_FLAGS"):
            h.update(f"gcc flags {os.environ['STRATA_GCC_FLAGS']}|{os.environ.get('STRATA_GCC_FLAGS_EXCEPT', '')}|"
                     f"{os.environ.get('STRATA_GCC_FLAGS_ONLY', '')}\n".encode())
        hot = [name if at is None else f"{name} @0x{at:x}" for name, at in hot_text_entries()]
        if hot:                                     # no list: the key of a build without one
            h.update(("hot text\n" + "\n".join(hot) + "\n").encode())
        for group, names in step_text_groups():
            h.update((f"step text {group}\n" + "\n".join(names) + "\n").encode())
        _hash_tree(h, app_dir, "app")
        _hash_tree(h, ENAGA / "include", "include")
        _hash_tree(h, ENAGA / "runtime", "runtime")
        _hash_tree(h, ENAGA / "tools" / "build_app.py", "build_app")
        _hash_tree(h, ENAGA / "tools" / "paths.py", "paths")
        _hash_tree(h, ENAGA / "tools" / "objcache.py", "objcache")
        _toolchain(h, paths)
        key = h.hexdigest()
        entry = cache_root() / "app" / key
        out = Path(out)
        if (entry / "meta.json").exists():
            meta = json.loads((entry / "meta.json").read_text())
            out.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(entry / "app.elf", out / "app.elf")
            # the link map too (tools/hot_text.py reads it), and never a map of another build
            (out / "app.map").unlink(missing_ok=True)
            if (entry / "app.map").exists():
                shutil.copyfile(entry / "app.map", out / "app.map")
            _say(f"app build cached ({key[:12]})")
            return {**meta, "package": (entry / "package.bin").read_bytes(), "elf": out / "app.elf"}
        if precompile is not None:
            precompile(app_dir, out)
        result = real(app_dir, out, name, app_version, **extra)

        def write(folder):
            (folder / "package.bin").write_bytes(result["package"])
            shutil.copyfile(result["elf"], folder / "app.elf")
            link_map = Path(result["elf"]).with_name("app.map")
            if link_map.exists():
                shutil.copyfile(link_map, folder / "app.map")
            meta = {k: v for k, v in result.items() if k not in ("package", "elf")}
            (folder / "meta.json").write_text(json.dumps(meta))

        _store("app", key, write)
        _say(f"app built and cached ({key[:12]})")
        return result

    build_app.build = build


def wrap_firmware(firmware_build, paths):
    real = firmware_build.build

    def build(out=None):
        out = Path(out) if out is not None else firmware_build.OUT
        if cache_root() is None:
            return real(out)
        h = hashlib.sha256(b"strata firmware cache v1\n")
        _hash_tree(h, ENAGA / "firmware", "firmware")
        _hash_tree(h, ENAGA / "loader", "loader")
        _hash_tree(h, ENAGA / "include", "include")
        for tool in ("paths.py", "sysimage.py", "objcache.py"):
            _hash_tree(h, ENAGA / "tools" / tool, tool)
        _toolchain(h, paths)
        key = h.hexdigest()
        entry = cache_root() / "firmware" / key
        if (entry / "result.pickle").exists():
            _say(f"firmware build cached ({key[:12]})")
            return pickle.loads((entry / "result.pickle").read_bytes())
        result = real(out)

        # The result names files in `out`, which belongs to one $ENAGA_BUILD; the cached copy
        # names the same files inside the entry, so it stays valid when that folder is gone.
        def write(folder):
            shutil.copytree(out, folder / "out", dirs_exist_ok=True)

            def rebase(v):
                if isinstance(v, Path) and v.is_relative_to(out):
                    return entry / "out" / v.relative_to(out)
                if isinstance(v, dict):
                    return {k: rebase(x) for k, x in v.items()}
                return v

            (folder / "result.pickle").write_bytes(pickle.dumps(rebase(result)))

        _store("firmware", key, write)
        _say(f"firmware built and cached ({key[:12]})")
        return result

    firmware_build.build = build


def use_local_decode_cache():
    """Keep the emulator's decode cache beside ours, off /mnt/d.

    The emulator decodes each 4 KiB page of guest code once and keeps the result in
    <its repo>/work/emulator/decode-cache, which for STRATA is the clone under /mnt/d. A run reads
    a few hundred of those files, and on the 9p mount that cost about 9 s of a 30 s scenario_m3
    (2026-11-27). The cache is keyed by the page bytes and the decoder's sources, so moving it
    changes nothing but where the files are. SMPLTREK_DECODE_CACHE set by hand still wins.
    """
    root = cache_root()
    if root is not None:
        os.environ.setdefault("SMPLTREK_DECODE_CACHE", str(root / "emulator-decode"))


def wrap_blocks(emulate):
    """Compiled blocks: the emulator turns hot guest code into native code (emulator/blocks.py).

    Every 50 M guest cycles, Emulation.run() stops, compiles the blocks that got hot since the
    last round and installs them, then goes on. The libraries are kept in the cache by their
    source, so a later run mostly loads them, and an app change recompiles only what changed.
    Measured on the full scenario set at -j 4 with cl6x (2026-11-27): 789 s without, 663 s on
    the first run after an app change, 305 s after that, and all 46 load figures identical.

    STRATA_EMU_BLOCKS=off turns it off, to rule it out when an emulator result looks wrong. The
    blocks folder grows by about 100 MB per app version; delete <cache>/emulator to reclaim it.
    """
    if os.environ.get("STRATA_EMU_BLOCKS", "on") == "off":
        return
    if not hasattr(emulate, "Emulation"):          # an emulator without the Emulation class
        return
    root = cache_root() or Path.home() / "strata-build" / "cache"
    real_init = emulate.Emulation.__init__
    real_run = emulate.Emulation.run
    every = int(os.environ.get("STRATA_EMU_BLOCK_ROUND", "50000000"))
    block_work = root / "emulator"

    def init(self, *a, **k):
        real_init(self, *a, **k)
        self._next_round = None                    # None: this emulator has no compiled blocks
        if hasattr(self.cpu, "blocks"):
            self.cpu.blocks(True, heat=True)
            self._known = set()
            self._next_round = every

    def run(self, cycles, slice_cycles=1_000_000):
        if self._next_round is None:
            return real_run(self, cycles, slice_cycles)
        end = self.cpu.state()["cycles"] + cycles
        total = 0.0
        last = None
        while True:
            now = self.cpu.state()["cycles"]
            if now >= end:
                break
            step = min(end, max(self._next_round, now + 1)) - now
            last = real_run(self, step, slice_cycles)
            total += last["host_seconds"]
            if last["error"]:
                break
            if self.cpu.state()["cycles"] >= self._next_round:
                import blocks as emu_blocks
                sources = emu_blocks.collect(self.cpu, known=self._known)
                if sources:
                    emu_blocks.install(self.cpu, emu_blocks.build(block_work, sources), sources)
                    self._known.update(sources)
                self._next_round = self.cpu.state()["cycles"] + every
        if last is None:
            return real_run(self, 0, slice_cycles)
        return {**last, "host_seconds": total}

    emulate.Emulation.__init__ = init
    emulate.Emulation.run = run


def wrap_full_log(emulate):
    """The report's "log" holds every line Enaga logged since boot, not only the newest 16.

    Enaga keeps its last 32 lines in a ring (log_lines, log_count counts every line ever logged;
    firmware/include/kernel.h), and emulate.py's report gives the newest 16. A scenario checking
    for a line therefore failed whenever anything logged after it pushed it out: boot itself
    logging two more lines (ENAGA 0.4.0, CACHE) broke eight scenarios at once (2026-11-28). This
    reads the ring after every slice the emulator runs (1 M cycles from emulate.py's own run(),
    under 3 ms), so a line is lost only if more than 32 are logged inside one slice; those are
    counted in the report's "log_lost". Lines keep their order, and a scenario that checked the
    last 16 still finds them at the end of the list.
    """
    E = getattr(emulate, "Emulation", None)
    if E is None or not all(hasattr(E, n) for n in ("word", "log", "report")):
        return                                      # an emulate.py of another shape
    ring = getattr(emulate, "LOG_LINES", 32)
    real_init, real_report = E.__init__, E.report

    def collect(self):
        count = self.word("log_count")
        if count <= self._log_seen:
            return
        first = max(self._log_seen, count - ring)
        self._log_lost += first - self._log_seen
        raw = self.cpu.read(self.names["log_lines"], ring * 40)
        for i in range(first, count):
            at = (i % ring) * 40
            self._log_all.append(raw[at:at + 40].split(b"\0")[0].decode("ascii", "replace"))
        self._log_seen = count

    def init(self, *a, **k):
        real_init(self, *a, **k)
        self._log_all, self._log_seen, self._log_lost = [], 0, 0
        cpu_run = self.cpu.run

        def run(cycles):
            state = cpu_run(cycles)
            collect(self)
            return state

        self.cpu.run = run

    def log(self):
        collect(self)
        return list(self._log_all)

    def report(self):
        return {**real_report(self), "log_lost": self._log_lost}

    E.__init__, E.log, E.report = init, log, report


def wrap_turn(emulate):
    """Encoder turns that never lose a detent.

    emulate.py holds each of a detent's four pin phases for a fixed 3 ms. Enaga reads the pins
    once per main-loop pass (firmware/hal/encoders.c: the first phase after rest sets the
    direction, arriving at phase 0 counts), so a pass longer than 3 ms -- a busy screen in the
    emulator -- skips a phase and the detent is lost (scenario_energy lost two of 32,
    2026-11-28). Here each phase is held at least `phase_ms`, as before, and then until the
    firmware's decoder has seen it (its last_phase), up to 100 ms a phase. Where the firmware has
    no last_phase symbol it falls back to emulate.py's own turn.
    """
    if not hasattr(emulate, "turn"):
        return
    real_turn = emulate.turn
    pins = emulate.ENCODER_PINS
    ms = emulate.MS

    def turn(emu, encoder, detents, phase_ms=3):
        at = getattr(emu, "names", {}).get("last_phase")
        if at is None:
            return real_turn(emu, encoder, detents, phase_ms)
        (ba, pa), (bb, pb) = pins[encoder]
        sequence = (2, 0, 1, 3) if detents > 0 else (1, 0, 2, 3)
        for _ in range(abs(detents)):
            for phase in sequence:
                emu.cpu.gpio_input(ba, pa, phase & 1)
                emu.cpu.gpio_input(bb, pb, phase >> 1 & 1)
                emu.run(phase_ms * ms)
                waited = phase_ms
                while emu.cpu.read(at + encoder, 1)[0] != phase and waited < 100:
                    emu.run(ms)
                    waited += 1

    emulate.turn = turn


def wrap_emulate(emulate, paths):
    """Everything this file adds to Enaga's emulate module, for a script that drives the emulator
    from Python (tools/emu_drive.py, tests/scenario_gen.sh): the cached firmware, the local decode
    cache, compiled blocks, the full log and lossless turns. Call before making an Emulation."""
    wrap_firmware(emulate.firmware_build, paths)
    use_local_decode_cache()
    wrap_blocks(emulate)
    wrap_full_log(emulate)
    wrap_turn(emulate)
    wrap_block_inputs(emulate)


# What wrap_block_inputs writes: Enaga's key sampler (firmware/hal/keys.c) and encoder counts
# (encoders.c), the same variables emulate.py's key_at_block and turn_at_block write.
_BLOCK_INPUT_NAMES = ("ms_count", "sampled_ms", "open_once", "debounced", "encoder_count")


def wrap_block_inputs(emulate):
    """Key presses and knob turns timed in audio blocks, so both compilers get them in the same block.

    The unit samples its keys every 6 ms in the main loop. A key set at a fixed cycle therefore
    reached the app at the next sample, and where that falls depends on how long the main loop's
    passes take, which differs between a GCC and a cl6x build. The same press then started PLAY,
    or opened a screen, a block or a few apart on the two compilers, so the sequencer's steps sat
    at a different phase against the audio blocks and peak loads moved between compilers by close
    to 2 points with no change in cost (docs/BUDGET.md; Enaga 0.6.0's emulate.py added @bBLOCK
    inputs for this).

    Here Emulation.key(key, down) does not set the key at once. It is held back to the entry of
    the next audio interrupt, set there, and the key sampler's clock moved back (as key_at_block
    does), so the main-loop pass after that interrupt hands it to the app, before the next block
    is computed, on any build. Emulation.run still runs exactly the cycles it is asked for, so the
    scenarios' timelines (--key K@CYCLE, go(cycles)) keep their meaning; each input only moves
    later by under one block (1.33 ms) to the block boundary. Turns go the same way, one detent
    at a block boundary every 12 ms, written to Enaga's encoder count (as turn_at_block does)
    instead of the pins' four phases, whose pace followed the main loop's.

    Inputs given as @bBLOCK (emulate.py's own key_at_block and turn_at_block) pass straight
    through. STRATA_BLOCK_INPUTS=off restores cycle-timed inputs; so does a firmware without the
    sampler's symbols.
    """
    if os.environ.get("STRATA_BLOCK_INPUTS", "on") == "off":
        return
    E = getattr(emulate, "Emulation", None)
    if E is None or getattr(E, "_strata_block_inputs", False):
        return
    if not all(hasattr(E, n) for n in ("run", "key", "key_at_block", "turn_at_block")) or \
            not all(hasattr(emulate, n) for n in ("AUDIO_INTERRUPT", "BLOCK_CYCLES", "MS", "turn")):
        return                                      # an emulate.py without block inputs
    irq, block_cycles, ms = emulate.AUDIO_INTERRUPT, emulate.BLOCK_CYCLES, emulate.MS
    real_run, real_key = E.run, E.key
    real_key_at_block, real_turn_at_block = E.key_at_block, E.turn_at_block
    real_turn = emulate.turn

    def able(emu):
        names = getattr(emu, "names", {})
        return not getattr(emu, "_direct_inputs", False) and all(n in names for n in _BLOCK_INPUT_NAMES)

    def pending(emu):
        if not hasattr(emu, "_pending_inputs"):
            emu._pending_inputs = []
        return emu._pending_inputs

    def write_word(emu, name, value, offset=0):
        emu.cpu.write(emu.names[name] + offset, (value & 0xFFFFFFFF).to_bytes(4, "little"))

    def apply(emu):
        """At an audio interrupt's entry: everything held back, in order, as key_at_block does."""
        items, emu._pending_inputs = emu._pending_inputs, []
        keys = released = False
        for kind, what, value in items:
            if kind == "key":
                real_key(emu, what, value)
                keys = True
                released = released or not value
            else:
                count = int.from_bytes(emu.cpu.read(emu.names["encoder_count"] + 4 * what, 4), "little")
                write_word(emu, "encoder_count", count + value, 4 * what)
                emu.inputs.append(dict(cycles=emu.cpu.state()["cycles"], block=emu.word("audio_blocks"),
                                       encoder=what, detents=value))
        if keys:
            write_word(emu, "sampled_ms", emu.word("ms_count") - 6)
        if released:
            emu.cpu.write(emu.names["open_once"], emu.cpu.read(emu.names["debounced"], 8))

    def run(self, cycles, slice_cycles=1_000_000):
        if cycles <= 0 or not getattr(self, "_pending_inputs", None):
            return real_run(self, cycles, slice_cycles)
        import time
        try:
            from cpu import CoreFault
        except ImportError:                         # no emulator on the path (tests' fakes)
            CoreFault = RuntimeError
        start, end = time.perf_counter(), self.cpu.state()["cycles"] + cycles
        try:
            state = self.cpu.run_until(min(cycles, 2 * block_cycles), interrupt=irq)
        except CoreFault as fault:
            return dict(error=str(fault), host_seconds=time.perf_counter() - start,
                        cycles=self.cpu.state()["cycles"])
        if getattr(self, "keep_audio", False):
            self.drain_audio()
        if state["status"] == "stopped":
            apply(self)
        elif state["status"] != "budget":
            return dict(error=f"stopped: {state['status']} at {state['pc']:#010x}",
                        host_seconds=time.perf_counter() - start, cycles=self.cpu.state()["cycles"])
        left = end - self.cpu.state()["cycles"]
        result = real_run(self, max(left, 0), slice_cycles)
        return {**result, "host_seconds": time.perf_counter() - start}

    def key(self, key, down):
        if not able(self):
            return real_key(self, key, down)
        pending(self).append(("key", key, bool(down)))

    def direct(real):
        def call(self, *a, **k):
            self._direct_inputs = True
            try:
                return real(self, *a, **k)
            finally:
                self._direct_inputs = False
        return call

    def turn(emu, encoder, detents, phase_ms=3):
        if not able(emu):
            return real_turn(emu, encoder, detents, phase_ms)
        for _ in range(abs(detents)):
            pending(emu).append(("turn", encoder, 1 if detents > 0 else -1))
            emu.run(4 * phase_ms * ms)

    E.run, E.key = run, key
    E.key_at_block, E.turn_at_block = direct(real_key_at_block), direct(real_turn_at_block)
    E._strata_block_inputs = True
    emulate.turn = turn


BOOT_MARGIN = 20_000_000     # cycles between "strata ready" and the first key, at the least
# The cycle every scenario takes "strata ready" to come at, unless it comes later. Boot takes a
# different time on each compiler (about 368 M cycles GCC-only at Enaga 0.6.0), and keys moved by
# the measured boot then sat at different cycles on the two; from one fixed cycle they do not.
READY_FLOOR = 400_000_000


def first_input_cycle(ready):
    """The first cycle a scenario may press a key at, for an app that said "strata ready" at `ready`:
    BOOT_MARGIN after READY_FLOOR, or after `ready` when that is later (said on stderr, since the
    keys then follow this build's boot and no longer match the other compiler's run)."""
    if ready > READY_FLOOR:
        _say(f"boot: strata ready at {ready // 1_000_000} M, past the {READY_FLOOR // 1_000_000} M "
             "floor: keys follow this build's boot (raise READY_FLOOR in tools/enaga_cached.py)")
    return max(ready, READY_FLOOR) + BOOT_MARGIN


def _boot_cycles(emulate, args):
    """The cycle "strata ready" is logged at, for this app, compiler and card, cached by them."""
    import argparse
    ap = argparse.ArgumentParser(add_help=False)
    ap.add_argument("app_dir", type=Path)
    ap.add_argument("--card-mib", type=int, default=4)
    ap.add_argument("--file", action="append", default=[])
    known, _ = ap.parse_known_args(args)
    h = hashlib.sha256(b"boot 1\n")
    _hash_tree(h, known.app_dir, "app")
    _hash_tree(h, ENAGA / "firmware", "firmware")
    h.update(f"ti {os.environ.get('ENAGA_TI_CGT', '')}\ncard {known.card_mib}\n".encode())
    for item in known.file:
        card_path, local = item.split("=", 1)
        h.update(f"file {card_path}\n".encode())
        h.update(hashlib.sha256(Path(local).read_bytes()).digest())
    key = h.hexdigest()
    root = cache_root()
    if root is not None and (root / "boot" / key / "cycles").is_file():
        return int((root / "boot" / key / "cycles").read_text())
    import card
    emu = emulate.Emulation(known.app_dir, card_files=card.file_args(known.file),
                            card_mib=known.card_mib, keep_audio=False)
    ready = None
    with emu:
        while ready is None and emu.cpu.state()["cycles"] < 3_000_000_000:
            result = emu.run(10_000_000)
            if result["error"]:
                break
            if "strata ready" in emu.log():
                ready = emu.cpu.state()["cycles"]
    if ready is not None and root is not None:
        _store("boot", key, lambda folder: (folder / "cycles").write_text(str(ready)))
    return ready


def _after_boot(emulate, args):
    """--key, --turn, --power-off and --cycles moved later by however much boot outgrew them.

    Scenarios press their first key at a fixed cycle, PLAY at 300 M mostly, and a key pressed
    before the app listens is lost. Boot grows with the factory project: about 320 M cycles at
    #283 and more at #290, when 51 scenarios lost their PLAY at once (2026-11-30). So the boot is
    measured, once per app, compiler and card (cached), and when the first key would come before
    first_input_cycle (BOOT_MARGIN after READY_FLOOR, or after "strata ready" if that is later),
    every event and the run's end move later by the same amount: the same on both compilers
    while both are ready by READY_FLOOR. Nothing moves otherwise, so a scenario that already waits long enough runs exactly
    as before. STRATA_BOOT_SHIFT=off turns it off.
    """
    if os.environ.get("STRATA_BOOT_SHIFT", "on") == "off":
        return args
    firsts = [int(args[i + 1].split("@")[1], 0) for i in range(len(args) - 1)
              if args[i] in ("--key", "--turn")]
    if not firsts:
        return args
    ready = _boot_cycles(emulate, args)
    if ready is None:
        return args                 # the app never got ready: the scenario reports that itself
    shift = first_input_cycle(ready) - min(firsts)
    if shift <= 0:
        return args
    shift = -(-shift // 10_000_000) * 10_000_000      # in whole 10 M steps
    _say(f"boot_shift: strata ready at {ready // 1_000_000} M, every key {shift // 1_000_000} M later")
    out = list(args)
    if "--cycles" not in out:
        out += ["--cycles", str(400_000_000)]      # emulate.py's default, moved below
    for i in range(len(out) - 1):
        if out[i] in ("--key", "--turn"):
            what, at = out[i + 1].split("@")
            out[i + 1] = f"{what}@{int(at, 0) + shift}"
        elif out[i] in ("--power-off", "--cycles"):
            out[i + 1] = str(int(out[i + 1], 0) + shift)
    return out


def main(argv):
    if len(argv) < 1 or argv[0] not in ("build_app", "emulate"):
        print(__doc__, file=sys.stderr)
        return 2
    tool, args = argv[0], argv[1:]
    sys.path.insert(0, str(ENAGA / "tools"))
    paths = importlib.import_module("paths")
    build_app = importlib.import_module("build_app")
    wrap_build_app(build_app, paths)
    module = build_app
    if tool == "emulate":
        module = importlib.import_module("emulate")
        wrap_emulate(module, paths)
        args = _after_boot(module, args)
    sys.argv = [str(ENAGA / "tools" / f"{tool}.py"), *args]
    return module.main(args)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
