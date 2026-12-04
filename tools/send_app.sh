#!/usr/bin/env bash
# Sends a STRATA build to the unit over USB, through Enaga's debug port, so a unit check needs no
# card swap. A thin wrapper around Enaga's tools/usb_debug.py (third_party/enaga/docs/usb-debug.md):
#
#   tools/send_app.sh                 run build/APP.ENA from the unit's RAM (gone after a switch-off)
#   tools/send_app.sh --install       write it to /ENAGA/APPS/STRATA/APP.ENA on the card, and start it
#   tools/send_app.sh --build         tools/build.sh first, then send what it built
#   tools/send_app.sh --log           after sending, follow Enaga's log until Ctrl-C
#   tools/send_app.sh --package FILE  send another package (its own name picks the install folder)
#   tools/send_app.sh --port NAME     pass a part of the debug port's name to usb_debug.py
#
# Run it from WSL like every other tool. WSL does not see the PC's MIDI ports, so usb_debug.py runs
# under Windows' own Python (py.exe, else python.exe; STRATA_USB_PYTHON picks another), which needs
# python-rtmidi: `py -m pip install python-rtmidi` once, in a Windows shell. On plain Linux it runs
# python3. Close anything holding the unit's second MIDI port ("MIDIIN2 / MIDIOUT2 (Enaga SmplTrek)")
# first: on Windows one program at a time can open it.
#
# usb_debug.py talks only to the firmware it came with, and a STRATA built at one Enaga version
# refuses another's firmware, so the unit's Enaga version is checked against the pin first.
set -euo pipefail

cd "$(dirname "$0")/.."
# shellcheck source=tools/env.sh
source tools/env.sh

MODE=run
BUILD=0
LOG=0
PACKAGE=""
PORT=()
while [ $# -gt 0 ]; do
    case "$1" in
        --install) MODE=install; shift ;;
        --build)   BUILD=1; shift ;;
        --log)     LOG=1; shift ;;
        --package) PACKAGE="$2"; shift 2 ;;
        --port)    PORT=(--port "$2"); shift 2 ;;
        -h|--help) sed -n '2,19p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *)         echo "error: unknown argument: $1 (tools/send_app.sh --help)" >&2; exit 2 ;;
    esac
done

if [ "$BUILD" -eq 1 ]; then
    [ -z "$PACKAGE" ] || { echo "error: --build sends what it builds; leave out --package" >&2; exit 2; }
    tools/build.sh
fi
: "${PACKAGE:=build/APP.ENA}"
if [ ! -f "$PACKAGE" ]; then
    echo "error: no package at $PACKAGE: run tools/send_app.sh --build, or pass --package FILE" >&2
    exit 1
fi

# The app's name, from the package header (bytes 40-63, NUL-padded; Enaga's send_app reads it
# there too). --install writes to the folder of that name, as Enaga's own sender does.
NAME=$(dd if="$PACKAGE" bs=1 skip=40 count=24 status=none | tr -d '\0')
case "$NAME" in
    ''|*[!A-Z0-9_]*) echo "error: $PACKAGE has no app name in its header: is it an APP.ENA?" >&2; exit 1 ;;
esac

# The Enaga version the pin builds against: firmware/build.py's VERSION = (0, 5, 0).
PINNED=$(sed -n 's/^VERSION = (\([0-9]*\), *\([0-9]*\), *\([0-9]*\)).*/\1.\2.\3/p' "$ENAGA_ROOT/firmware/build.py")
[ -n "$PINNED" ] || { echo "error: no VERSION in $ENAGA_ROOT/firmware/build.py" >&2; exit 1; }
TOOL="$ENAGA_ROOT/tools/usb_debug.py"
[ -f "$TOOL" ] || { echo "error: no $TOOL: Enaga before 0.5.0 cannot send apps" >&2; exit 1; }

# Which Python reaches the MIDI ports, and the paths as it sees them.
if [ -n "${STRATA_USB_PYTHON:-}" ]; then
    read -r -a PY <<<"$STRATA_USB_PYTHON"
elif grep -qi microsoft /proc/version 2>/dev/null; then
    if command -v py.exe >/dev/null 2>&1; then PY=(py.exe -3)
    elif command -v python.exe >/dev/null 2>&1; then PY=(python.exe)
    else
        echo "error: no Windows Python (py.exe or python.exe) on WSL's PATH; WSL cannot see MIDI ports" >&2
        echo "       install Python for Windows, or set STRATA_USB_PYTHON" >&2
        exit 1
    fi
else
    PY=(python3)
fi
host_path() {
    case "${PY[0]}" in
        *.exe) wslpath -w "$(realpath "$1")" ;;
        *)     realpath "$1" ;;
    esac
}
TOOL_HOST=$(host_path "$TOOL")
PACKAGE_HOST=$(host_path "$PACKAGE")

usb() { "${PY[@]}" -B "$TOOL_HOST" "${PORT[@]}" "$@"; }

if ! "${PY[@]}" -c 'import rtmidi' >/dev/null 2>&1; then
    case "${PY[0]}" in
        *.exe) echo "error: ${PY[*]} has no python-rtmidi: in a Windows shell, py -m pip install python-rtmidi" >&2 ;;
        *)     echo "error: ${PY[*]} has no python-rtmidi: pip install python-rtmidi" >&2 ;;
    esac
    exit 1
fi

# The unit's firmware against the pin. usb_debug.py exits non-zero when no port answers.
if ! STATUS=$(usb status | tr -d '\r'); then
    echo "error: the unit did not answer: is it on, connected by USB, and running Enaga $PINNED?" >&2
    exit 1
fi
HAVE=$(sed -n 's/^VERSION //p' <<<"$STATUS")
if [ "$HAVE" != "$PINNED" ]; then
    echo "error: the unit runs Enaga ${HAVE:-unknown}, STRATA is built for $PINNED: update the unit's firmware" >&2
    exit 1
fi

SIZE=$(stat -c %s "$PACKAGE")
WHEN=$(date -r "$PACKAGE" '+%Y-%m-%d %H:%M')
if [ "$MODE" = install ]; then
    echo "installing $NAME ($PACKAGE, $SIZE bytes, built $WHEN) to /ENAGA/APPS/$NAME/APP.ENA ..."
    usb install "$PACKAGE_HOST" "$NAME" --run
else
    echo "running $NAME ($PACKAGE, $SIZE bytes, built $WHEN) from the unit's RAM ..."
    usb run "$PACKAGE_HOST"
fi

if [ "$LOG" -eq 1 ]; then
    usb log
fi
