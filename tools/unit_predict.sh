#!/usr/bin/env bash
# The unit's BENCH, predicted: BENCH in the emulator with the unit model (tools/unit_predict.py;
# docs/BUDGET.md, "The unit model"). Builds this tree first, with cl6x when tools/env.sh finds it.
#
#   tools/fetch_emulator.sh --unit-model           once, where the stock clone is (the main checkout)
#   tools/unit_predict.sh                          1 bar a case (about 4 minutes GCC-only on 4 cores)
#   tools/unit_predict.sh --bars 8 --save F.pickle BENCH's own length, every block kept for --fit
#   tools/unit_predict.sh --json F --summary F     machine-readable figures, a Markdown table
#   tools/unit_predict.sh --demo [--plan evolve]   the factory demo instead (tools/unit_demo.py)
#
# Every option goes to tools/unit_predict.py (--help there). The emulator is
# third_party/smpltrek-re-unit (a worktree borrows the main checkout's, as tools/env.sh does for
# the stock clone), or $STRATA_UNIT_EMULATOR. Prints "SKIP: ..." and exits 0 when there is none.
set -euo pipefail

cd "$(dirname "$0")/.."
# shellcheck source=tools/env.sh
source tools/env.sh

case "${1:-}" in -h|--help) sed -n '2,12p' "$0" | sed 's/^# \{0,1\}//'; exec python3 -B tools/unit_predict.py --help ;; esac

UNIT_EMULATOR="${STRATA_UNIT_EMULATOR:-$STRATA_ROOT/third_party/smpltrek-re-unit/emulator}"
if [ -z "${STRATA_UNIT_EMULATOR:-}" ] && [ ! -f "$UNIT_EMULATOR/cpu.py" ]; then
    beside="$(dirname "$(dirname "$ENAGA_EMULATOR")")/smpltrek-re-unit/emulator"
    [ -f "$beside/cpu.py" ] && UNIT_EMULATOR="$beside"
fi
if [ ! -f "$UNIT_EMULATOR/cpu.py" ]; then
    echo "SKIP: no unit-model emulator at $UNIT_EMULATOR (tools/fetch_emulator.sh --unit-model)"
    exit 0
fi
ENAGA_EMULATOR="$UNIT_EMULATOR"
export ENAGA_EMULATOR

strata_require_toolchain
strata_link_emulator_toolchain
STRATA_NO_COPY_BACK=1 tools/build.sh > /dev/null
echo "unit model: $(strata_cgt_label) build, emulator $UNIT_EMULATOR"
if [ "${1:-}" = --demo ]; then
    shift
    exec python3 -B tools/unit_demo.py "$@"
fi
exec python3 -B tools/unit_predict.py "$@"
