// Tests for BENCH's meter, case list and report (core/bench).
//
// The meter is what the unit's figures come from, so its arithmetic is pinned here: the peak,
// the rounded mean and the p99 on streams whose answers are known, and the report's columns,
// which a script splits on spaces.
#include "check.hpp"

#include <cstring>

#include "bench.hpp"
#include "project.hpp"

using namespace strata;

namespace {

BenchMeter fresh_meter() {
    static BenchMeter meter;   // 4 KiB: kept off the test's stack
    meter.reset();
    return meter;
}

}  // namespace

TEST(bench_meter_reads_nothing_before_any_block) {
    BenchMeter m = fresh_meter();
    CHECK_EQ(m.blocks, 0u);
    CHECK_EQ(m.peak, 0u);
    CHECK_EQ(m.mean(), 0u);
    CHECK_EQ(m.p99(), 0u);
    CHECK_EQ(int(m.guard_max), 0);
}

TEST(bench_meter_takes_the_peak_and_a_rounded_mean) {
    BenchMeter m = fresh_meter();
    m.add(200, 0);
    m.add(301, 0);
    m.add(250, 0);
    CHECK_EQ(m.blocks, 3u);
    CHECK_EQ(m.peak, 301u);
    // (200 + 301 + 250) / 3 = 250.33 -> 250; and 251 / 2 rounds half up.
    CHECK_EQ(m.mean(), 250u);
    BenchMeter n = fresh_meter();
    n.add(250, 0);
    n.add(251, 0);
    CHECK_EQ(n.mean(), 251u);
}

TEST(bench_meter_p99_leaves_one_block_in_a_hundred_above_it) {
    BenchMeter m = fresh_meter();
    // 990 blocks at 30.0%, 10 at 50.0%: exactly 1% above 30.0, so the p99 is 30.0.
    for (int i = 0; i < 990; i++) m.add(300, 0);
    for (int i = 0; i < 10; i++) m.add(500, 0);
    CHECK_EQ(m.p99(), 300u);
    CHECK_EQ(m.peak, 500u);
    // One more high block is more than 1%: the p99 moves up to it.
    m.add(500, 0);
    CHECK_EQ(m.p99(), 500u);
}

TEST(bench_meter_p99_is_the_peak_under_a_hundred_blocks) {
    BenchMeter m = fresh_meter();
    for (int i = 0; i < 98; i++) m.add(100, 0);
    m.add(700, 0);
    CHECK_EQ(m.p99(), 700u);
}

TEST(bench_meter_puts_an_overrun_in_the_last_bin_and_keeps_its_figure) {
    BenchMeter m = fresh_meter();
    m.add(1500, 0);
    CHECK_EQ(m.bins[BenchMeter::kBins - 1], 1u);
    CHECK_EQ(m.peak, 1500u);
    CHECK_EQ(m.mean(), 1500u);
    CHECK_EQ(m.p99(), 1000u);   // the histogram's top: an overrun reads as at least 100%
}

TEST(bench_meter_keeps_the_guards_highest_level) {
    BenchMeter m = fresh_meter();
    m.add(100, 0);
    m.add(100, 3);
    m.add(100, 1);
    CHECK_EQ(int(m.guard_max), 3);
    m.add(100, -1);              // nothing below 0
    CHECK_EQ(int(m.guard_max), 3);
}

TEST(bench_meter_sums_the_overruns_enaga_counted) {
    BenchMeter m = fresh_meter();
    m.add(100, 0);
    m.add(100, 0, 2);
    m.add(300, 0, 1);
    CHECK_EQ(m.overruns, 3u);
    CHECK_EQ(BenchResult::from(m).overruns, 3u);
    m.reset();
    CHECK_EQ(m.overruns, 0u);
}

TEST(bench_meter_reset_forgets_everything) {
    BenchMeter m = fresh_meter();
    m.add(900, 4);
    m.reset();
    CHECK_EQ(m.blocks, 0u);
    CHECK_EQ(m.peak, 0u);
    CHECK_EQ(m.p99(), 0u);
    CHECK_EQ(int(m.guard_max), 0);
    CHECK_EQ(m.bins[900], 0u);
}

TEST(bench_cases_are_factory_patterns_with_short_unique_names) {
    for (int i = 0; i < kBenchCases; i++) {
        const BenchCase &c = kBenchCaseList[i];
        CHECK(std::strlen(c.name) >= 1 && std::strlen(c.name) <= 5);
        CHECK(c.slot < kPatternsPerBank);
        for (int j = 0; j < i; j++) CHECK(std::strcmp(c.name, kBenchCaseList[j].name) != 0);
    }
    // The emulator's scenario reads the first case by name.
    CHECK(std::strcmp(kBenchCaseList[0].name, "A01") == 0);
}

TEST(bench_bars_are_clamped_to_their_range) {
    CHECK_EQ(bench_bars_clamp(0), kBenchBarsMin);
    CHECK_EQ(bench_bars_clamp(-5), kBenchBarsMin);
    CHECK_EQ(bench_bars_clamp(8), 8);
    CHECK_EQ(bench_bars_clamp(99), kBenchBarsMax);
}

TEST(bench_report_has_a_line_per_case_in_columns) {
    BenchResult results[kBenchCases];
    results[0].done = true;
    results[0].peak = 281;
    results[0].mean = 220;
    results[0].p99 = 265;
    results[0].blocks = 11077;
    results[0].guard = 0;
    results[4].done = true;
    results[4].peak = 435;
    results[4].mean = 310;
    results[4].p99 = 402;
    results[4].blocks = 11077;
    results[4].guard = 2;
    results[4].overruns = 3;
    char text[1024];
    const int n = bench_report(text, int(sizeof text), results, "SMPLTREK", "CL6X", 8, 1300, "DRAW");
    CHECK_EQ(n, int(std::strlen(text)));
    CHECK(std::strstr(text, "STRATA BENCH\n") == text);
    CHECK(std::strstr(text, "BUILD CL6X  DEVICE SMPLTREK\n") != nullptr);
    CHECK(std::strstr(text, "TEMPO 130.0  BARS 8 EACH\nL2 HOLD DRAW\n") != nullptr);
    CHECK(std::strstr(text, "CASE  PEAK  MEAN  P99   BLOCKS  GUARD  OVER\n") != nullptr);
    CHECK(std::strstr(text, "A01   28.1  22.0  26.5  11077   0      0\n") != nullptr);
    CHECK(std::strstr(text, "A04   SKIPPED\n") != nullptr);
    CHECK(std::strstr(text, "GEN   43.5  31.0  40.2  11077   2      3\n") != nullptr);
}

TEST(bench_report_stops_at_its_buffer) {
    BenchResult results[kBenchCases];
    char text[40];
    std::memset(text, 'x', sizeof text);
    const int n = bench_report(text, 20, results, "SMPLTREK", "GCC", 8, 1300, "OFF");
    CHECK_EQ(n, 19);
    CHECK_EQ(text[19], '\0');
    CHECK_EQ(text[20], 'x');
}

TEST(bench_log_line_fits_enagas_log_ring) {
    BenchResult r;
    r.done = true;
    r.peak = 1000;
    r.mean = 999;
    r.p99 = 1000;
    r.guard = 4;
    r.overruns = 99999;
    char line[40];
    const int n = bench_log_line(line, int(sizeof line), kBenchCaseList[0], r);
    CHECK(std::strcmp(line, "bench A01 1000 999 1000 g4 o99999") == 0);
    CHECK(n < 40);
}
