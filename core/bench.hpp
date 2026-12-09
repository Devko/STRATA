// BENCH (SETUP, OK twice): the unit's own load figures, written to the card.
//
// Every figure that decides anything about the CPU is the unit's, and the emulator models no
// caches or DDR latency, so the unit reads higher by a ratio nobody had measured per load
// (docs/BUDGET.md, "GENERATE on every track"). Reading MAX off SETUP one project at a time gave
// one number per sitting. BENCH plays a fixed list of cases built from the factory project, which
// is in every build and needs nothing on the card, measures every audio block of each, and writes
// peak, mean and p99 per case to <data>/BENCH.TXT. tests/scenario_bench.sh runs the same BENCH in
// the emulator, so the two files divide case by case into the emulator-to-unit ratio.
//
// This file is the part with no Enaga in it: the case list, the meter the audio side fills and
// the report. app/ui_bench.hpp drives the run; app/engine.cpp feeds the meter.
#pragma once

#include <cstdint>

namespace strata {

// One case: a factory pattern, and what is turned up over it. Every case starts from a fresh
// factory project (live moves at rest), so the cases do not leak into each other.
struct BenchCase {
    const char *name;     // in the report and on screen: 5 characters at most
    uint8_t slot;         // bank A's pattern, 0-based (A01 = 0)
    bool ambient;         // the sends' LONG delay and HALL reverb thrown on
    bool gen_all;         // GEN ALL on every track before the start
};

constexpr int kBenchCases = 5;
extern const BenchCase kBenchCaseList[kBenchCases];

// Bars measured per case, as SETUP's D sets them. Each case plays one more bar first, which is
// not measured: the start's first blocks and the transport's own work are not the pattern's cost.
constexpr int kBenchBarsMin = 1;
constexpr int kBenchBarsMax = 16;
constexpr int kBenchBarsDefault = 8;
int bench_bars_clamp(int bars);

// Every block's load, per mille of the block's budget (Enaga's audio_load), as a histogram, so
// the p99 costs no sorting and no buffer of samples. Filled by ONE context (the audio side) while
// armed, read by the other only once the audio side has said it stopped (Engine::bench_*).
struct BenchMeter {
    static constexpr int kBins = 1001;    // 0-1000 per mille; anything over lands in the last

    uint32_t bins[kBins];
    uint32_t blocks;
    uint32_t peak;        // per mille
    uint64_t sum;         // per mille, for the mean
    uint8_t guard_max;    // the CPU guard's highest level seen (core/cpuguard.hpp)
    uint32_t overruns;    // blocks Enaga counted as overruns (audio_overruns, 0.6.0): clicks

    void reset();
    // `new_overruns`: the overruns Enaga counted since the previous block.
    void add(uint32_t permille, int guard_level, uint32_t new_overruns = 0);

    // In tenths of a percent, as per mille is: 281 = 28.1%. 0 with no blocks.
    uint32_t mean() const;
    // The smallest load that 99% of the blocks are at or under.
    uint32_t p99() const;
};

// What a case read, copied out of the meter when it is done.
struct BenchResult {
    uint32_t peak = 0;
    uint32_t mean = 0;
    uint32_t p99 = 0;
    uint32_t blocks = 0;
    uint8_t guard = 0;
    uint32_t overruns = 0;
    bool done = false;

    static BenchResult from(const BenchMeter &meter);
};

// BENCH.TXT: a header and one line per case, plain text a person reads and a script splits on
// spaces. `compiler` says which build it was ("CL6X" or "GCC"), `device` the unit, `tempo_tenths`
// the factory project's tempo, `l2hold` SETUP's L2 HOLD mode ("OFF", "DRAW", "APP", "MAIN";
// app/l2hold.hpp), so that an A/B's two files say which is which. Cases not done are listed as
// SKIPPED (a stopped run). Returns the length written, without the terminating NUL; `max` must
// hold at least 512 bytes.
int bench_report(char *out, int max, const BenchResult *results, const char *device,
                 const char *compiler, int bars, uint32_t tempo_tenths, const char *l2hold);

// The report's last column, OVER, is the overruns Enaga counted during the case: each one a
// click. A load figure is a ratio to compare; an overrun is the thing the ratio is meant to keep
// away, so a case with any is a failed case whatever its peak says.
//
// One case as a log line for the emulator scenario and the unit log:
// "bench A01 281 220 265 g0 o0" (peak, mean and p99 per mille, the guard's highest level, the
// overruns). At most 39 characters.
int bench_log_line(char *out, int max, const BenchCase &c, const BenchResult &r);

}  // namespace strata
