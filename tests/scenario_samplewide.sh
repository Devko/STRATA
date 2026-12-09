#!/usr/bin/env bash
# SAMPLE with its track's WID up, in the emulator: tests/scenario_zones.sh --wide. The three-zone
# kit's stereo zone makes the loop track's buffer two-channel; MIXER's WID 5-8 and a push on D put
# its WID at 48, so the track plays its files as pairs through the stereo insert chain
# (dsp/sample.hpp, a stereo file in stereo). The peak here against scenario_zones.sh's is the wide
# track's cost, which docs/BUDGET.md asks for with cl6x and with ENAGA_TI_CGT=none.
#
# A file of its own so tools/scenarios.sh, which runs each scenario with no arguments, runs it.
set -euo pipefail

CYCLES=1700000000

exec bash "$(dirname "$0")/scenario_zones.sh" --wide --cycles "$CYCLES" "$@"
