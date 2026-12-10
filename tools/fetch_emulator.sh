#!/usr/bin/env bash
# Clone the emulator (seawaffle/smpltrek-re) into third_party/smpltrek-re and check out the
# commit tools/env.sh pins, STRATA_EMULATOR_COMMIT.
#
#   tools/fetch_emulator.sh                the stock emulator, at the pin
#   tools/fetch_emulator.sh --unit-model   and beside it third_party/smpltrek-re-unit: the same
#                                          commit with tools/emulator/unit-model.patch applied
#
# The emulator is a plain clone, not a submodule (Enaga's tools take it by ENAGA_EMULATOR), so
# nothing else holds it still: a bare `git clone` takes whatever upstream main is that day, and
# scenario figures would then move without any STRATA change. Idempotent; an existing clone is
# fetched and moved to the pin, unless it has local changes, which are left alone.
#
# The unit model (tools/unit_predict.py; docs/BUDGET.md, "The unit model") adds an L1P and
# per-audio-block records to the emulator's cache observer. It lives in a second clone so the
# stock one stays clean for the scenarios; that clone is reset to the pin and patched afresh on
# every call. When the patch no longer applies (after a move of the pin), the stock clone is
# still fetched, the unit clone is left at the stock pin (tools/unit_predict.sh then says SKIP),
# and the script exits 3: refresh the patch.
set -euo pipefail

cd "$(dirname "$0")/.."
# shellcheck source=tools/env.sh
source tools/env.sh

UNIT_MODEL=0
case "${1:-}" in
    "") ;;
    --unit-model) UNIT_MODEL=1 ;;
    -h|--help) sed -n '2,18p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "error: unknown argument: $1 (tools/fetch_emulator.sh --help)" >&2; exit 2 ;;
esac

DIR="third_party/smpltrek-re"

if [ ! -d "$DIR/.git" ]; then
    git clone --quiet "$STRATA_EMULATOR_URL" "$DIR"
fi
if [ -n "$(git -C "$DIR" status --porcelain --untracked-files=no)" ]; then
    echo "error: $DIR has local changes; not moving it" >&2
    exit 1
fi
if ! git -C "$DIR" cat-file -e "$STRATA_EMULATOR_COMMIT^{commit}" 2>/dev/null; then
    git -C "$DIR" fetch --quiet origin
fi
git -C "$DIR" checkout --quiet --detach "$STRATA_EMULATOR_COMMIT"
echo "emulator at $(git -C "$DIR" log -1 --format='%h %ad %s' --date=short)"

[ "$UNIT_MODEL" -eq 1 ] || exit 0

UNIT="third_party/smpltrek-re-unit"
PATCH="$STRATA_ROOT/tools/emulator/unit-model.patch"
# A local clone of the stock one: its objects are hard links, and its own work/ (the compiled
# core, which the patch changes) stays apart from the stock emulator's.
if [ ! -d "$UNIT/.git" ]; then
    git clone --quiet --no-checkout "$DIR" "$UNIT"
fi
if ! git -C "$UNIT" cat-file -e "$STRATA_EMULATOR_COMMIT^{commit}" 2>/dev/null; then
    git -C "$UNIT" fetch --quiet origin
fi
git -C "$UNIT" checkout --quiet --force --detach "$STRATA_EMULATOR_COMMIT"   # drops the last patch
if ! git -C "$UNIT" apply --check "$PATCH" 2>/dev/null; then
    echo "unit model: tools/emulator/unit-model.patch does not apply to emulator ${STRATA_EMULATOR_COMMIT:0:7}" >&2
    echo "            refresh it against the new pin (docs/BUDGET.md, \"The unit model\"); $UNIT left stock" >&2
    git -C "$UNIT" apply --check "$PATCH" >&2 || true
    exit 3
fi
git -C "$UNIT" apply "$PATCH"
(ENAGA_EMULATOR="$STRATA_ROOT/$UNIT/emulator"; strata_link_emulator_toolchain)
echo "unit model at $UNIT ($(git -C "$UNIT" diff --shortstat | sed 's/^ *//'))"
