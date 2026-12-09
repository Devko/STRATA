#!/usr/bin/env bash
# Install TI's C6000 code generation tools (cl6x) into ~/ti, unattended, at the version Roland's
# PC builds with, so CI's scenario jobs (.github/workflows/scenarios.yml) build the app that ships.
#
#   tools/fetch_ti_cgt.sh             download and install, unless ~/ti has this version
#   tools/fetch_ti_cgt.sh --version   print the version only (8.5.0.LTS)
#
# Unattended mode installs without the licence dialog, which accepts TI's licence: Roland agreed
# to that for CI on 2026-12-09. tools/env.sh then finds ~/ti/ti-cgt-c6000_* on its own (Enaga's
# paths.py takes the newest). Moving the version moves every cl6x load figure: do it in its own
# PR, with a cl6x full pass and `tools/scenarios.sh --accept`, and on Roland's PC at the same time.
# dr-download.ti.com is not reachable from Claude's cloud sessions; GitHub's runners reach it.
set -euo pipefail

VERSION="8.5.0.LTS"
URL="https://dr-download.ti.com/software-development/ide-configuration-compiler-or-debugger/MD-vqU2jj6ibH/$VERSION/ti_cgt_c6000_${VERSION}_linux-x64_installer.bin"

if [ "${1:-}" = "--version" ]; then echo "$VERSION"; exit 0; fi

prefix="$HOME/ti"
if [ -x "$prefix/ti-cgt-c6000_$VERSION/bin/cl6x" ]; then
    echo "cl6x $VERSION already at $prefix/ti-cgt-c6000_$VERSION"
    exit 0
fi

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
echo "downloading $URL"
curl -fsSL --retry 4 -o "$tmp/installer.bin" "$URL"
chmod +x "$tmp/installer.bin"
mkdir -p "$prefix"
"$tmp/installer.bin" --mode unattended --prefix "$prefix"
cl6x="$prefix/ti-cgt-c6000_$VERSION/bin/cl6x"
[ -x "$cl6x" ] || { echo "error: no $cl6x after the install" >&2; ls -la "$prefix" >&2; exit 1; }
"$cl6x" --help 2>&1 | head -1 || true
echo "cl6x $VERSION at $prefix/ti-cgt-c6000_$VERSION"
