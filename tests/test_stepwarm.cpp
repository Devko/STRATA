// app/stepwarm.hpp: the step code read into L2 over the blocks before a bar, and the groups the
// engine asks for. The host build has no step list (its symbols are null), so these hand
// StepWarm groups of their own.
#include "apprig.hpp"
#include "check.hpp"
#include "fakehost.hpp"

#include "stepwarm.hpp"

using namespace strata;
using strata::test::post;
using strata::test::pump;

namespace {

constexpr uint32_t kLine = StepWarm::kLine;
alignas(128) unsigned char g_engine[10 * kLine];
alignas(128) unsigned char g_snare[3 * kLine + 4];   // a part line is read too
alignas(128) unsigned char g_va[7 * kLine];

StepWarm::Range g_ranges[StepWarm::kGroups] = {};

void set_ranges() {
    for (auto &r : g_ranges) r = {nullptr, nullptr};
    g_ranges[StepWarm::kEngine] = {g_engine, g_engine + sizeof g_engine};
    g_ranges[StepWarm::kSnare] = {g_snare, g_snare + sizeof g_snare};
    g_ranges[StepWarm::kVa] = {g_va, g_va + sizeof g_va};
}

constexpr uint32_t bit(int g) { return 1u << g; }

// One window: blocks_left from kWarmBlocks + 2 down to 0. Returns the lines read, and the most
// in one block through `most`.
uint32_t window(StepWarm &w, uint32_t groups, uint32_t *most = nullptr) {
    uint32_t total = 0, top = 0;
    for (int left = StepWarm::kWarmBlocks + 2; left >= 0; left--) {
        const uint32_t n = w.block(left, groups);
        total += n;
        top = n > top ? n : top;
    }
    if (most) *most = top;
    return total;
}

}  // namespace

TEST(stepwarm_reads_the_chosen_groups_over_the_blocks_before_a_bar) {
    set_ranges();
    StepWarm w(g_ranges);
    CHECK_EQ(w.lines(StepWarm::kEngine), 10u);
    CHECK_EQ(w.lines(StepWarm::kSnare), 4u);
    CHECK_EQ(w.lines(StepWarm::kKick), 0u);
    // Outside the window nothing is read.
    CHECK_EQ(w.block(StepWarm::kWarmBlocks, bit(StepWarm::kEngine)), 0u);
    CHECK_EQ(w.block(-1, bit(StepWarm::kEngine)), 0u);
    uint32_t most = 0;
    // Every line of the engine's and VA's groups, none of the snare's, spread over the blocks.
    CHECK_EQ(window(w, bit(StepWarm::kEngine) | bit(StepWarm::kVa), &most), 17u);
    CHECK(most <= 17u / StepWarm::kWarmBlocks + 2u);
    // The next bar's window reads them all again; the snare's group when asked.
    CHECK_EQ(w.block(StepWarm::kWarmBlocks + 5, 0u), 0u);
    CHECK_EQ(window(w, bit(StepWarm::kEngine) | bit(StepWarm::kSnare)), 14u);
    // A group the build does not have reads nothing.
    CHECK_EQ(window(w, bit(StepWarm::kKick) | bit(StepWarm::kFm)), 0u);
    // Stopped part-way: the next window starts again from the first line.
    w.block(3, bit(StepWarm::kEngine));
    w.block(-1, 0u);
    CHECK_EQ(window(w, bit(StepWarm::kEngine)), 10u);
}

TEST(stepwarm_without_a_step_list_reads_nothing) {
    StepWarm w;   // the host's build: no strata_step_* symbols
    for (int g = 0; g < StepWarm::kGroups; g++) CHECK_EQ(w.lines(g), 0u);
    CHECK_EQ(window(w, 0x1ffu), 0u);
}

TEST(engine_step_warm_groups_follow_the_tracks_machines) {
    Engine &e = strata::test::engine();
    const uint32_t before = e.step_warm_groups();
    CHECK(before & bit(StepWarm::kEngine));
    const uint8_t was = e.project().kit.tracks[0].machine;
    post(Cmd::set_machine, 0, 0, uint8_t(MachineId::fm));
    pump();
    CHECK(e.step_warm_groups() & bit(StepWarm::kFm));
    post(Cmd::set_machine, 0, 0, uint8_t(MachineId::wave_poly));
    pump();
    CHECK(e.step_warm_groups() & bit(StepWarm::kVa));
    post(Cmd::set_machine, 0, 0, was);
    pump();
    CHECK_EQ(e.step_warm_groups(), before);
}
