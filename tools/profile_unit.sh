#!/usr/bin/env bash
# Where the unit's CPU goes, by function: Enaga's profiler on the SmplTrek itself, with its caches
# (the emulator has none, so its profiles miss what a cache miss costs: docs/BUDGET.md, HALL).
# Wraps `usb_debug.py profile` (third_party/enaga/docs/usb-debug.md, "Profile"):
#
#   tools/profile_unit.sh                  sample what the unit plays now (it must run this build)
#   tools/profile_unit.sh --send           run build/APP.ENA from the unit's RAM, wait for Enter, sample
#   tools/profile_unit.sh --build          tools/build.sh first (implies --send)
#   tools/profile_unit.sh --seconds S      how long to sample (8; at most 8,192 samples, 8.3 s)
#   tools/profile_unit.sh --interval US    microseconds between samples (1013, not a multiple of a block)
#   tools/profile_unit.sh --label NAME     a word for the file names (A01, HALL, ...)
#   tools/profile_unit.sh --top N          rows in the table (30)
#   tools/profile_unit.sh --port NAME      a part of the debug port's name
#   tools/profile_unit.sh --app ELF        name functions from another build's app.elf
#   tools/profile_unit.sh --firmware ELF   name Enaga's functions from another enaga.elf
#   tools/profile_unit.sh --report FILE    the table again from a saved .samples file (no unit)
#
# Writes build/profile/<date>-<label>.samples (the raw addresses, the unit's STATUS before and
# after) and .txt (the table), both reachable from Windows. Names come from the app.elf that
# tools/build.sh leaves ($ENAGA_BUILD/stage/STRATA/build) and from the pinned Enaga's enaga.elf
# (`tools/profile_unit.py firmware`: the scenarios' cached build, or built now in seconds).
# Before sampling it compares a few words of the unit's code with app.elf and stops when the
# unit runs another STRATA: --send runs this one.
#
# Run it from WSL like tools/send_app.sh, with Windows' Python and python-rtmidi (tools/usb_python.sh),
# nothing else holding the unit's second MIDI port, and Enaga's firmware at the pinned version.
set -euo pipefail

cd "$(dirname "$0")/.."
# shellcheck source=tools/env.sh
source tools/env.sh
# shellcheck source=tools/usb_python.sh
source tools/usb_python.sh

SEND=0
BUILD=0
WAIT=""
SECONDS_=8
INTERVAL=1013
LABEL=""
TOP=30
PORT=()
REPORT=""
# Where tools/build.sh's build_app.py links: the staged folder's build/ (an app outside the Enaga
# tree builds there). $ENAGA_BUILD/apps/STRATA holds the emulator's own build, when there is one.
APP_ELF="$ENAGA_BUILD/stage/STRATA/build/app.elf"
FW_ELF=""
while [ $# -gt 0 ]; do
    case "$1" in
        --send)     SEND=1; shift ;;
        --build)    BUILD=1; SEND=1; shift ;;
        --no-wait)  WAIT=0; shift ;;
        --seconds)  SECONDS_="$2"; shift 2 ;;
        --interval) INTERVAL="$2"; shift 2 ;;
        --label)    LABEL="$2"; shift 2 ;;
        --top)      TOP="$2"; shift 2 ;;
        --port)     PORT=(--port "$2"); shift 2 ;;
        --report)   REPORT="$2"; shift 2 ;;
        --app)      APP_ELF="$2"; shift 2 ;;
        --firmware) FW_ELF="$2"; shift 2 ;;
        -h|--help)  sed -n '2,26p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *)          echo "error: unknown argument: $1 (tools/profile_unit.sh --help)" >&2; exit 2 ;;
    esac
done
case "$LABEL" in *[!A-Za-z0-9_-]*) echo "error: --label takes letters, digits, - and _" >&2; exit 2 ;; esac
# After a send STRATA starts on an empty project: wait for Enter while it is set up (--no-wait skips).
[ -n "$WAIT" ] || WAIT=$SEND

TOOLS="$ENAGA_ROOT/tools"

# The pinned Enaga's enaga.elf, unless --firmware named one: without it Enaga's time shows as (Enaga).
if [ -z "$FW_ELF" ]; then
    FW_ELF=$(python3 -B tools/profile_unit.py firmware) ||
        { echo "warning: no enaga.elf: Enaga's functions show as (Enaga)" >&2; FW_ELF=""; }
elif [ ! -f "$FW_ELF" ]; then
    echo "error: no enaga.elf at $FW_ELF" >&2
    exit 1
fi

report() {   # samples file, report file
    local args=("$TOOLS" "$1" --top "$TOP" --out "$2")
    if [ -f "$APP_ELF" ]; then args+=(--app "$APP_ELF")
    else echo "warning: no $APP_ELF: STRATA's functions show as (STRATA)" >&2; fi
    [ -n "$FW_ELF" ] && args+=(--firmware "$FW_ELF")
    python3 -B tools/profile_unit.py report "${args[@]}"
    echo "report: $2"
}

if [ -n "$REPORT" ]; then
    [ -f "$REPORT" ] || { echo "error: no samples file at $REPORT" >&2; exit 1; }
    report "$REPORT" "${REPORT%.samples}.txt"
    exit 0
fi

if [ "$BUILD" -eq 1 ]; then
    tools/build.sh
fi
PACKAGE=build/APP.ENA
if [ "$SEND" -eq 1 ] && [ ! -f "$PACKAGE" ]; then
    echo "error: no package at $PACKAGE: run tools/profile_unit.sh --build" >&2
    exit 1
fi
[ -f "$APP_ELF" ] || { echo "error: no $APP_ELF: build first (tools/profile_unit.sh --build)" >&2; exit 1; }

PINNED=$(strata_pinned_enaga)
[ -n "$PINNED" ] || { echo "error: no VERSION in $ENAGA_ROOT/firmware/build.py" >&2; exit 1; }
strata_usb_python || exit 1

# A few words of code from each ELF, compared with the unit's memory before sampling.
WORDS=$(python3 -B tools/profile_unit.py checks "$APP_ELF" app)
if [ -n "$FW_ELF" ]; then
    WORDS+=$'\n'$(python3 -B tools/profile_unit.py checks "$FW_ELF" firmware --symbol kernel_idle)
fi
CHECKS=()
while IFS= read -r line; do [ -n "$line" ] && CHECKS+=(--check "$line"); done <<<"$WORDS"

mkdir -p build/profile
STEM="build/profile/$(date '+%Y%m%d-%H%M%S')${LABEL:+-$LABEL}"
ARGS=(sample "$(strata_usb_path "$TOOLS")" "$PINNED" "$(strata_usb_path build/profile)/${STEM##*/}.samples"
      --seconds "$SECONDS_" --interval "$INTERVAL" "${CHECKS[@]}" "${PORT[@]}")
if [ "$SEND" -eq 1 ]; then
    ARGS+=(--send "$(strata_usb_path "$PACKAGE")" --package-shown "$(strata_usb_path "$PACKAGE")")
fi
[ "$WAIT" -eq 1 ] && ARGS+=(--wait)
echo "sampling for $SECONDS_ s, every $INTERVAL us ..."
"${USB_PY[@]}" -B "$(strata_usb_path tools/profile_unit.py)" "${ARGS[@]}"
report "$STEM.samples" "$STEM.txt"
