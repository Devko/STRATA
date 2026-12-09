# Sourced by the scripts that talk to the unit's debug port (tools/send_app.sh,
# tools/profile_unit.sh): which Python reaches the PC's MIDI ports, and paths as it sees them.
#
# WSL does not see the PC's MIDI ports, so under WSL the port is opened by Windows' own Python
# (py.exe, else python.exe); STRATA_USB_PYTHON names another interpreter. On plain Linux, python3.
# That Python needs python-rtmidi: `py -m pip install python-rtmidi` once, in a Windows shell.

# Sets USB_PY (an array: the interpreter and its arguments), or prints why not and returns 1.
strata_usb_python() {
    if [ -n "${STRATA_USB_PYTHON:-}" ]; then
        read -r -a USB_PY <<<"$STRATA_USB_PYTHON"
    elif grep -qi microsoft /proc/version 2>/dev/null; then
        if command -v py.exe >/dev/null 2>&1; then USB_PY=(py.exe -3)
        elif command -v python.exe >/dev/null 2>&1; then USB_PY=(python.exe)
        else
            echo "error: no Windows Python (py.exe or python.exe) on WSL's PATH; WSL cannot see MIDI ports" >&2
            echo "       install Python for Windows, or set STRATA_USB_PYTHON" >&2
            return 1
        fi
    else
        USB_PY=(python3)
    fi
    if ! "${USB_PY[@]}" -c 'import rtmidi' >/dev/null 2>&1; then
        case "${USB_PY[0]}" in
            *.exe) echo "error: ${USB_PY[*]} has no python-rtmidi: in a Windows shell, py -m pip install python-rtmidi" >&2 ;;
            *)     echo "error: ${USB_PY[*]} has no python-rtmidi: pip install python-rtmidi" >&2 ;;
        esac
        return 1
    fi
}

# A path as USB_PY sees it: a Windows path for a Windows Python.
strata_usb_path() {
    case "${USB_PY[0]}" in
        *.exe) wslpath -w "$(realpath "$1")" ;;
        *)     realpath "$1" ;;
    esac
}

# The Enaga version the pin builds against: firmware/build.py's VERSION = (0, 6, 0).
strata_pinned_enaga() {
    sed -n 's/^VERSION = (\([0-9]*\), *\([0-9]*\), *\([0-9]*\)).*/\1.\2.\3/p' "$ENAGA_ROOT/firmware/build.py"
}
