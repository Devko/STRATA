# STRATA host tests and offline renderer.
#
# core/ and dsp/ are built with the host compiler under the same rules as the device build
# (C++20, no exceptions, no RTTI, warnings are errors), so code that would not compile for the
# C674x does not compile here either. core/ must never include an Enaga header; dsp/ may
# include <enaga/dsp.h>, which builds on the host too.
#
#   make -C host test -j8 build and run the tests, as shards on every core up to 8
#                         (tools/test_shards.sh); JOBS=1 runs them in one process
#   make -C host list     print the test names
#   make -C host build    build the test binary without running it
#   make -C host warn -j8   compile core/, dsp/ and app/ at -O1 to catch the warnings only CI's -O1
#                         sanitizer build sees (a stamp per file, nothing linked or run)
#   make -C host cacheprobe   the engine for tools/cache_probe.py (cachegrind, the unit's caches)
#   make -C host clean
#
#   make -C host test SANITIZE=1 ENAGA_BUILD=/tmp/asan
#                         the same suite under AddressSanitizer and UBSan at -O1 (docs/HANDOFF.md,
#                         section 5). Use a separate ENAGA_BUILD so the objects do not mix, and
#                         run it with ASAN_OPTIONS=detect_leaks=0: BeatRepeat's ring is never
#                         freed, by design. CI runs exactly this (.github/workflows/ci.yml).
#
# There is intentionally no cmake: it is not installed on the WSL build host, and a Makefile is
# enough for a flat set of sources.

ROOT      := $(abspath $(CURDIR)/..)
ENAGA_INC := $(ROOT)/third_party/enaga/include
OUT       := $(if $(ENAGA_BUILD),$(ENAGA_BUILD)/host,$(ROOT)/build/host)

CXX      ?= g++
CXXFLAGS := -std=c++20 -fno-exceptions -fno-rtti -Wall -Wextra -Werror -O2 -g \
            -I$(ROOT)/core -I$(ROOT)/dsp -I$(ROOT)/app -I$(ROOT)/tests -I$(ENAGA_INC)

CORE_SRC  := $(wildcard $(ROOT)/core/*.cpp)
DSP_SRC   := $(wildcard $(ROOT)/dsp/*.cpp)
TEST_SRC  := $(wildcard $(ROOT)/tests/*.cpp)

# app/ builds here too, against tests/fakehost.cpp.
#
# Enaga's C++ API is header-only: every call in <enaga/app.hpp>, <enaga/clock.hpp> and
# <enaga/files.hpp> is an inline function over `enaga::host()`, which returns one plain C struct
# of function pointers and is "defined by the app runtime". This Makefile does not link Enaga's
# runtime.cpp, so tests/fakehost.cpp defines it instead and nothing clashes -- app/ is compiled
# for the tests exactly as it is compiled for the device, with no #ifdef anywhere in it.
#
# app/app.cpp is NOT here, and now has nothing in it to compile: it is `#include "app.hpp"` plus
# ENAGA_APP(Strata), which defines the package's entry points and belongs to a device build. The
# App class itself moved to app/app.hpp, so the modes and the gestures ARE in this suite --
# tests/test_ui.cpp includes that header and drives the same class the unit runs. There is
# nothing left to add to APP_SRC: a header needs no translation unit of its own.
APP_SRC   := $(ROOT)/app/engine.cpp $(ROOT)/app/storage.cpp $(ROOT)/app/paint.cpp $(ROOT)/app/spectrum.cpp

SRC       := $(CORE_SRC) $(DSP_SRC) $(APP_SRC) $(TEST_SRC)

# dsp/*.ti.c: the hot inner loops CLAUDE.md requires to be plain C (the device build sends them
# to cl6x, this one builds them with GCC as the fallback does). They are what the C++ in dsp/
# calls, so the host tests exercise exactly the same code the unit runs.
DSP_C_SRC := $(wildcard $(ROOT)/dsp/*.c) $(wildcard $(ROOT)/core/*.c)
DSP_C_OBJ := $(patsubst $(ROOT)/%.c,$(OUT)/%.o,$(DSP_C_SRC))

# <enaga/dsp.hpp> is a C++ wrapper over block functions implemented in C under
# third_party/enaga/runtime/dsp. Nothing in dsp/ links on the host without them, so they are
# built here too -- the same recipe Enaga's own tests/test_dsp.py uses (C11, warnings as errors).
ENAGA_DSP_SRC := $(wildcard $(ROOT)/third_party/enaga/runtime/dsp/*.c)
ENAGA_DSP_OBJ := $(patsubst $(ROOT)/%.c,$(OUT)/%.o,$(ENAGA_DSP_SRC))

CC       ?= gcc
CFLAGS   := -std=c11 -Wall -Wextra -Werror -O2 -g -I$(ENAGA_INC)

# -O1 rather than -O2: at -O2 identical string literals are pooled, which once hid five tests
# comparing pointers instead of strings (docs/HANDOFF.md, section 5).
ifeq ($(SANITIZE),1)
SANFLAGS := -O1 -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all
CXXFLAGS += $(SANFLAGS)
CFLAGS   += $(SANFLAGS)
endif

# Mirror each source to an object under OUT, keeping its directory so that identically named
# files in core/ and dsp/ do not collide here. The device build forbids that collision anyway
# (tools/build.sh refuses it), but the host build should not be the thing that discovers it.
OBJ := $(patsubst $(ROOT)/%.cpp,$(OUT)/%.o,$(SRC)) $(DSP_C_OBJ) $(ENAGA_DSP_OBJ)
DEP := $(OBJ:.o=.d)

BIN := $(OUT)/strata-tests

# `make -C host warn`: compile STRATA's own sources at -O1, the level CI's sanitizer job builds
# at, and keep nothing but a stamp. GCC's -Wmaybe-uninitialized finds different things at -O1
# and -O2, so a tree that is clean here at -O2 can still fail CI (PR #183's ui_pickview.hpp,
# 2026-11-26: clean at -O2, an error at -O1 with or without the sanitizers). Plain -O1 catches
# it in a third of the time a sanitizer build takes. Incremental, like the build; Enaga's own C
# is left out, since a warning there is not ours to fix. tests/ is left out too: the build
# compiles it at -O1 already (TEST_OPT below), and test_ui.cpp is where app/'s headers are.
WARN_OUT   := $(OUT)/warn-O1
WARN_STAMP := $(patsubst $(ROOT)/%.cpp,$(WARN_OUT)/%.ok,$(CORE_SRC) $(DSP_SRC) $(APP_SRC)) \
              $(patsubst $(ROOT)/%.c,$(WARN_OUT)/%.ok,$(DSP_C_SRC))

.PHONY: test list build clean render probe warn starter cacheprobe
warn: $(WARN_STAMP)
	@echo "warn: $(words $(WARN_STAMP)) sources compile without warnings at -O1"

$(WARN_OUT)/%.ok: $(ROOT)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -O1 -MMD -MP -MT $@ -MF $(@:.ok=.d) -c $< -o /dev/null
	@touch $@

$(WARN_OUT)/%.ok: $(ROOT)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -O1 -MMD -MP -MT $@ -MF $(@:.ok=.d) -c $< -o /dev/null
	@touch $@

# JOBS=N runs the suite as shards on N processes (tools/test_shards.sh); by default every core up
# to 8 (15.5 s in one process, 4.4 s on 8 on Roland's PC, 2026-11-28). JOBS=1 is one process in
# registration order. TEST_TIMEOUT is the per-test watchdog in seconds for either.
TEST_TIMEOUT ?= 0
JOBS ?= $(shell n=$$(nproc 2>/dev/null || echo 1); [ $$n -gt 8 ] && n=8; echo $$n)
test: $(BIN)
ifeq ($(strip $(JOBS)),1)
	@$(BIN) --timeout $(TEST_TIMEOUT)
else
	@$(ROOT)/tools/test_shards.sh $(BIN) $(JOBS) $(if $(filter-out 0,$(TEST_TIMEOUT)),$(TEST_TIMEOUT),120)
endif

build: $(BIN)

list: $(BIN)
	@$(BIN) --list

$(BIN): $(OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(OBJ) -o $@

# The tests themselves at -O1: core/, dsp/ and app/'s .cpp files, which are what the suite spends
# its time in, stay at -O2 like the device build. tests/test_ui.cpp carries the whole App (app/
# is header-only), and compiled alone it held up every fresh build: 24 s at -O2, 14.5 s at -O1
# (4-core cloud session, 2026-11-30). Measured there: a fresh `make build -j4` 43 s -> 27 s, the
# suite in one process 45.1 s -> 44.7 s, the same 4,997,899 checks. -O1 also keeps identical
# string literals apart, which -O2 pools (the SANITIZE note above), so a test comparing
# pointers instead of strings fails here too. TEST_OPT= gives the tests the library's -O2 again.
TEST_OPT ?= -O1
$(OUT)/tests/%.o: CXXFLAGS += $(TEST_OPT)

$(OUT)/%.o: $(ROOT)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(OUT)/%.o: $(ROOT)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

# The offline renderer (host/render.cpp): every object the tests use except the runner and the
# tests themselves, plus tests/fakehost.o for the clock. Writes WAVs into $(OUT)/render.
RENDER_OBJ := $(filter-out $(OUT)/tests/%,$(OBJ)) $(OUT)/tests/fakehost.o $(OUT)/host/render.o
RENDER_BIN := $(OUT)/strata-render

render: $(RENDER_BIN)
	@mkdir -p $(OUT)/render
	@$(RENDER_BIN) $(OUT)/render $(BARS)

$(RENDER_BIN): $(RENDER_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(RENDER_OBJ) -o $@

# The sound probe (host/probe.cpp): each synth alone in the cases where synthesis goes wrong,
# to $(OUT)/probe as float WAVs; tools/sound_probe.py measures them.
PROBE_OBJ := $(filter-out $(OUT)/tests/%,$(OBJ)) $(OUT)/tests/fakehost.o $(OUT)/host/probe.o
PROBE_BIN := $(OUT)/strata-probe

probe: $(PROBE_BIN)
	@mkdir -p $(OUT)/probe
	@$(PROBE_BIN) $(OUT)/probe

$(PROBE_BIN): $(PROBE_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(PROBE_OBJ) -o $@

# The cache probe (host/cacheprobe.cpp): a factory pattern through the engine with Enaga's heap
# layout, for tools/cache_probe.py to run under cachegrind with the unit's cache geometry.
CACHEPROBE_OBJ := $(filter-out $(OUT)/tests/%,$(OBJ)) $(OUT)/tests/fakehost.o $(OUT)/host/cacheprobe.o
CACHEPROBE_BIN := $(OUT)/strata-cacheprobe

cacheprobe: $(CACHEPROBE_BIN)

$(CACHEPROBE_BIN): $(CACHEPROBE_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(CACHEPROBE_OBJ) -o $@

# The card builder's starter content (host/starter.cpp): re-saves projects through app/storage.cpp
# and renders the sample pack. It drives the app through tests/apprig, so it links that and the
# fake host but no test. web/tools/starter.mjs runs it.
STARTER_OBJ := $(filter-out $(OUT)/tests/%,$(OBJ)) $(OUT)/tests/fakehost.o $(OUT)/tests/apprig.o \
               $(OUT)/host/starter.o
STARTER_BIN := $(OUT)/strata-starter

starter: $(STARTER_BIN)

$(STARTER_BIN): $(STARTER_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(STARTER_OBJ) -o $@

clean:
	rm -rf $(OUT)

-include $(DEP) $(OUT)/host/render.d $(OUT)/host/probe.d $(OUT)/host/starter.d $(OUT)/host/cacheprobe.d $(WARN_STAMP:.ok=.d)
