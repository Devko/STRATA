#!/usr/bin/env python3
"""The sending half of tools/send_app.sh: one connection to the unit's debug port for the whole job.

    send_app.py ENAGA_TOOLS PACKAGE PINNED (run | install FOLDER) [--port NAME] [--log] [--package-shown PATH]

Opens the port once (Enaga's usb_debug.open_port), checks the unit's VERSION against PINNED, sends PACKAGE with
usb_debug.Client.send_app, optionally follows the log, and closes both ports before it exits. send_app.sh runs it
with Windows' Python on Roland's PC, so it takes Windows paths and needs nothing but python-rtmidi.

One connection rather than one usb_debug.py process per step: on Windows MIDI Services (Windows 11 24H2 and later)
the debug port answered the first process and then stayed silent for the next (2026-12-04), and every extra open
and close of the ports is one more chance for that. When the port does not answer, this prints the fallback that
worked that day: Enaga's Connect page in Chrome or Edge, which sends the same package over Web MIDI.
"""
import argparse
import sys
from pathlib import Path

CONNECT_PAGE = "https://seawaffle.github.io/enaga/connect/"


def fallback(shown):
    print(f"send_app: the debug port did not answer. Replug the unit's USB cable and try again, or send it from\n"
          f"  Enaga's Connect page in Chrome or Edge: {CONNECT_PAGE}\n"
          f"  Connect, then Send an app: {shown}, then Run (or Install)", file=sys.stderr)


def close(client):
    for port in (client.transport.midi_in, client.transport.midi_out):
        try:
            port.close_port()
        except Exception:                      # already gone (unplugged): nothing to close
            pass


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("tools", type=Path, help="Enaga's tools folder, holding usb_debug.py")
    ap.add_argument("package", type=Path)
    ap.add_argument("pinned", help="the Enaga version STRATA is built for")
    ap.add_argument("mode", choices=("run", "install"))
    ap.add_argument("folder", nargs="?", help="install: the folder under /ENAGA/APPS")
    ap.add_argument("--port", help="a part of the debug port's name")
    ap.add_argument("--log", action="store_true", help="then follow Enaga's log until Ctrl-C")
    ap.add_argument("--package-shown", help="the package's path as the person sees it, for the fallback")
    args = ap.parse_args(argv)
    if args.mode == "install" and not args.folder:
        ap.error("install needs a FOLDER")
    shown = args.package_shown or str(args.package)

    sys.path.insert(0, str(args.tools))
    import usb_debug                           # noqa: E402 (Enaga's, from the pin)

    data = args.package.read_bytes()
    try:
        client = usb_debug.open_port(args.port)    # exits with its own message when nothing answers
    except SystemExit as e:
        print(e.code, file=sys.stderr)
        if "answered" in str(e.code):
            fallback(shown)
        return 1
    try:
        status = dict(line.split(" ", 1) for line in client.status() if " " in line)
        have = status.get("VERSION", "unknown")
        if have != args.pinned:
            print(f"send_app: the unit runs Enaga {have}, STRATA is built for {args.pinned}: "
                  f"update the unit's firmware", file=sys.stderr)
            return 1

        def shown_progress(sent, total):
            print(f"\r{sent * 100 // total:3d} %", end="", file=sys.stderr, flush=True)
        result = client.send_app(data, folder=args.folder if args.mode == "install" else None, run=True,
                                 progress=shown_progress)
        print(file=sys.stderr)
        print(result)
        if args.log:
            usb_debug.follow_log(client)
        return 0
    except (TimeoutError, ConnectionError) as e:
        print(f"\nsend_app: {e}", file=sys.stderr)
        fallback(shown)
        return 1
    except RuntimeError as e:                  # the unit refused: its reason, no fallback would help
        print(f"\n{e}" if str(e).startswith("send_app:") else f"\nsend_app: {e}", file=sys.stderr)
        return 1
    finally:
        close(client)


if __name__ == "__main__":
    sys.exit(main())
