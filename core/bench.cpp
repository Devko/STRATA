#include "bench.hpp"

namespace strata {

// The cases, lightest first, so a run stopped early still has the figures that compare with the
// most scenarios. Each mirrors an emulator scenario, which is where its emulator figure is
// already tracked (tests/load_baselines.txt):
//   A01  the factory beat                      scenario_factory / m1
//   A04  PEAK, the densest factory pattern
//   A05  PAD, held VA POLY chords
//   AMB  A01 into the LONG delay and HALL       scenario_ambient
//   GEN  A01 with GEN ALL on every track        scenario_genall
const BenchCase kBenchCaseList[kBenchCases] = {
    {"A01", 0, false, false},
    {"A04", 3, false, false},
    {"A05", 4, false, false},
    {"AMB", 0, true, false},
    {"GEN", 0, false, true},
};

int bench_bars_clamp(int bars) {
    return bars < kBenchBarsMin ? kBenchBarsMin : (bars > kBenchBarsMax ? kBenchBarsMax : bars);
}

void BenchMeter::reset() {
    for (int i = 0; i < kBins; i++) bins[i] = 0;
    blocks = 0;
    peak = 0;
    sum = 0;
    guard_max = 0;
    overruns = 0;
}

void BenchMeter::add(uint32_t permille, int guard_level, uint32_t new_overruns) {
    const uint32_t bin = permille < uint32_t(kBins) ? permille : uint32_t(kBins - 1);
    bins[bin]++;
    blocks++;
    sum += permille;
    if (permille > peak) peak = permille;
    const uint8_t level = guard_level < 0 ? 0 : (guard_level > 255 ? 255 : uint8_t(guard_level));
    if (level > guard_max) guard_max = level;
    overruns += new_overruns;
}

uint32_t BenchMeter::mean() const {
    if (blocks == 0) return 0;
    return uint32_t((sum + blocks / 2) / blocks);
}

uint32_t BenchMeter::p99() const {
    if (blocks == 0) return 0;
    // The number of blocks that may lie above it: 1%, rounded down, so with fewer than 100
    // blocks the p99 is the peak.
    const uint32_t above = blocks / 100;
    uint32_t seen = 0;
    for (int i = kBins - 1; i >= 0; i--) {
        seen += bins[i];
        if (seen > above) return uint32_t(i);
    }
    return 0;
}

BenchResult BenchResult::from(const BenchMeter &meter) {
    BenchResult r;
    r.peak = meter.peak;
    r.mean = meter.mean();
    r.p99 = meter.p99();
    r.blocks = meter.blocks;
    r.guard = meter.guard_max;
    r.overruns = meter.overruns;
    r.done = true;
    return r;
}

namespace {

struct Out {
    char *at;
    char *end;   // the last byte, kept for the NUL

    void text(const char *s) {
        while (*s != '\0' && at < end) *at++ = *s++;
    }
    void number(uint32_t n) {
        char digits[10];
        int count = 0;
        do {
            digits[count++] = char('0' + n % 10u);
            n /= 10u;
        } while (n != 0 && count < 10);
        while (count > 0 && at < end) *at++ = digits[--count];
    }
    // Tenths as "28.1".
    void tenths(uint32_t n) {
        number(n / 10u);
        text(".");
        number(n % 10u);
    }
    // Pad with spaces to `column` characters from `start`.
    void pad(const char *start, int column) {
        while (at - start < column && at < end) *at++ = ' ';
    }
};

}  // namespace

int bench_report(char *out, int max, const BenchResult *results, const char *device,
                 const char *compiler, int bars, uint32_t tempo_tenths, const char *l2hold) {
    if (max <= 0) return 0;
    Out o{out, out + max - 1};
    o.text("STRATA BENCH\n");
    o.text("BUILD ");
    o.text(compiler);
    o.text("  DEVICE ");
    o.text(device);
    o.text("\nTEMPO ");
    o.tenths(tempo_tenths);
    o.text("  BARS ");
    o.number(uint32_t(bench_bars_clamp(bars)));
    o.text(" EACH\n");
    o.text("L2 HOLD ");
    o.text(l2hold);
    o.text("\n");
    o.text("LOAD IN % OF THE AUDIO BLOCK\n");
    o.text("CASE  PEAK  MEAN  P99   BLOCKS  GUARD  OVER\n");
    for (int i = 0; i < kBenchCases; i++) {
        const char *line = o.at;
        o.text(kBenchCaseList[i].name);
        o.pad(line, 6);
        const BenchResult &r = results[i];
        if (!r.done) {
            o.text("SKIPPED\n");
            continue;
        }
        o.tenths(r.peak);
        o.pad(line, 12);
        o.tenths(r.mean);
        o.pad(line, 18);
        o.tenths(r.p99);
        o.pad(line, 24);
        o.number(r.blocks);
        o.pad(line, 32);
        o.number(r.guard);
        o.pad(line, 39);
        o.number(r.overruns);
        o.text("\n");
    }
    *o.at = '\0';
    return int(o.at - out);
}

int bench_log_line(char *out, int max, const BenchCase &c, const BenchResult &r) {
    if (max <= 0) return 0;
    Out o{out, out + max - 1};
    o.text("bench ");
    o.text(c.name);
    o.text(" ");
    o.number(r.peak);
    o.text(" ");
    o.number(r.mean);
    o.text(" ");
    o.number(r.p99);
    o.text(" g");
    o.number(r.guard);
    o.text(" o");
    o.number(r.overruns);
    *o.at = '\0';
    return int(o.at - out);
}

}  // namespace strata
