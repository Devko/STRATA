#!/usr/bin/env bash
# GRAIN with its track's WID up, in the emulator: tests/scenario_grain.sh --wide. Track 8 goes to
# GRAIN and loads UNDER (SHIMMR, the costliest cloud, turned down by INT), as there; then
# MIXER's WID 5-8 and a push on D put its WID at 48, so every grain takes its own place and the
# track runs the stereo insert chain (dsp/grain.hpp, core/width.hpp). The peak here against scenario_grain.sh's is the wide cloud's
# cost, which docs/BUDGET.md asks for with cl6x and with ENAGA_TI_CGT=none.
#
# A file of its own so tools/scenarios.sh, which runs each scenario with no arguments, runs it.
set -euo pipefail

CYCLES=2000000000

exec bash "$(dirname "$0")/scenario_grain.sh" --wide --cycles "$CYCLES" "$@"
