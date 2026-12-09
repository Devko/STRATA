#!/usr/bin/env bash
# Unpack Enaga's prebuilt tic6x GCC toolchain for the pinned Enaga release into $ENAGA_TOOLCHAIN,
# instead of building it with tools/build_toolchain.sh (about 30 minutes).
#
#   tools/fetch_enaga_toolchain.sh           download and unpack, unless that release is there
#   tools/fetch_enaga_toolchain.sh --tag     print the release tag only (v0.6.0)
#
# The tag comes from the submodule itself (third_party/enaga/firmware/build.py VERSION), so moving
# the Enaga pin moves the toolchain with it. The archive is Enaga's release asset
# enaga-toolchain-<tag>-linux-x86_64.tar.xz: GCC 13.3 and binutils for tic6x-elf, the compiler
# Enaga's own build uses. CI's scenario job runs on it (.github/workflows/scenarios.yml). Any
# cloud session that reaches github.com can use it too. A toolchain already at $ENAGA_TOOLCHAIN
# that this script did not unpack (no .enaga-tag beside it) is left alone.
set -euo pipefail

cd "$(dirname "$0")/.."
# shellcheck source=tools/env.sh
source tools/env.sh

version=$(sed -nE 's/^VERSION = \(([0-9]+), ([0-9]+), ([0-9]+)\).*/\1.\2.\3/p' \
    "$ENAGA_ROOT/firmware/build.py")
[ -n "$version" ] || { echo "error: no VERSION in $ENAGA_ROOT/firmware/build.py" >&2; exit 2; }
tag="v$version"
if [ "${1:-}" = "--tag" ]; then echo "$tag"; exit 0; fi

marker="$ENAGA_TOOLCHAIN/.enaga-tag"
if [ -x "$ENAGA_TOOLCHAIN/bin/tic6x-elf-gcc" ]; then
    if [ ! -f "$marker" ]; then
        echo "a toolchain this script did not unpack is at $ENAGA_TOOLCHAIN: left alone"
        exit 0
    fi
    if [ "$(cat "$marker")" = "$tag" ]; then
        echo "Enaga $tag toolchain already at $ENAGA_TOOLCHAIN"
        exit 0
    fi
fi

asset="enaga-toolchain-$tag-linux-x86_64.tar.xz"
url="https://github.com/seawaffle/enaga/releases/download/$tag/$asset"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
echo "downloading $url"
curl -fsSL --retry 4 -o "$tmp/$asset" "$url"
tar -xJf "$tmp/$asset" -C "$tmp"
[ -x "$tmp/tic6x/bin/tic6x-elf-gcc" ] || { echo "error: no tic6x/bin/tic6x-elf-gcc in $asset" >&2; exit 1; }
rm -rf "$ENAGA_TOOLCHAIN"
mkdir -p "$(dirname "$ENAGA_TOOLCHAIN")"
mv "$tmp/tic6x" "$ENAGA_TOOLCHAIN"
echo "$tag" > "$marker"
echo "Enaga $tag toolchain at $ENAGA_TOOLCHAIN ($("$ENAGA_TOOLCHAIN/bin/tic6x-elf-gcc" -dumpversion))"
