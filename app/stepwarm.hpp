// Step warming: the code a bar's first step runs, read into L2 in the blocks before the bar.
//
// On the unit an ordinary audio block runs code that stays in the caches, but a bar's first step
// (above all a chain entry's, which also switches the pattern) runs tens of KiB of code nothing
// else runs: the trigger paths, the prepares, VaSettings::make, switch_pattern, the section's
// fields. It comes from DDR, a 128-byte line at a time, about 250 cycles a line, all inside that
// one block: through the unit model a section start in CENDRE fetched 900 lines in its block and
// took over 100% of the budget, an overrun and a click (docs/BUDGET.md, "Step warming").
//
// The build links that code together after the hot list, in groups by machine (tools/step_text.txt,
// tools/enaga_cached.py hot_text_script), each between strata_step_<group>_begin and _end. Over the
// last kWarmBlocks blocks before each bar, `block` reads one word of every line of the groups the
// project's tracks use, an even share a block, so L2 holds them when the bar comes: reading code
// as data fills the unified L2 with the lines the program fetch then finds there. Reads only: no
// cache register is written (docs/BUDGET.md, "L2 HOLD": freezing L2 stopped the unit's audio).
// Only before a bar, not every step: L2 holds the hot list and the step code together only just,
// and an ordinary step runs a small part of it.
//
// Where the build has no step list (the host, or STRATA_STEP_TEXT=off) the symbols are not defined,
// the weak references read as null, and nothing is read.
#pragma once
#include <cstdint>

#define STRATA_STEP_GROUP(g)                                                        \
    extern const unsigned char strata_step_##g##_begin[] __attribute__((weak));     \
    extern const unsigned char strata_step_##g##_end[] __attribute__((weak));
extern "C" {
STRATA_STEP_GROUP(engine)
STRATA_STEP_GROUP(kick)
STRATA_STEP_GROUP(snare)
STRATA_STEP_GROUP(hat)
STRATA_STEP_GROUP(perc)
STRATA_STEP_GROUP(sample)
STRATA_STEP_GROUP(grain)
STRATA_STEP_GROUP(va)
STRATA_STEP_GROUP(fm)
}
#undef STRATA_STEP_GROUP

namespace strata {

class StepWarm {
public:
    // tools/step_text.py's GROUPS, in the same order.
    enum Group : uint8_t { kEngine, kKick, kSnare, kHat, kPerc, kSample, kGrain, kVa, kFm, kGroups };
    static constexpr int kWarmBlocks = 8;     // blocks before a bar the reading is spread over
    static constexpr uint32_t kLine = 128;    // L2's line

    struct Range {
        const unsigned char *begin;
        const unsigned char *end;
    };
    // The linked groups; a test passes its own.
    explicit StepWarm(const Range *ranges = linked()) : ranges_(ranges) {}

    // A group's whole lines (0 where the build has none).
    uint32_t lines(int group) const {
        const Range &r = ranges_[group];
        const uintptr_t b = reinterpret_cast<uintptr_t>(r.begin), e = reinterpret_cast<uintptr_t>(r.end);
        return b != 0 && e > b ? uint32_t((e - b + kLine - 1) / kLine) : 0u;
    }

    // Once a block. `blocks_left`: whole blocks before the next bar, or a negative number when
    // there is none to warm for (stopped). `groups`: a bit per Group the project uses, read when a
    // window starts. Returns the lines read this block.
    uint32_t block(int blocks_left, uint32_t groups) {
        if (blocks_left < 0 || blocks_left >= kWarmBlocks) {
            group_ = 0;                        // the next window starts from the first group
            line_ = 0;
            left_ = -1;
            return 0;
        }
        if (left_ < 0) {                        // a window's first block: what it will read
            groups_ = groups;
            left_ = 0;
            for (int g = 0; g < kGroups; g++)
                if (groups_ & (1u << g)) left_ += int(lines(g));
        }
        if (left_ <= 0) return 0;
        // An even share of what is left over the blocks left, this one included.
        uint32_t count = uint32_t(left_) / uint32_t(blocks_left + 1) + 1u;
        if (count > uint32_t(left_)) count = uint32_t(left_);
        const uint32_t done = count;
        uint32_t sum = 0;
        while (count > 0 && group_ < kGroups) {
            const uint32_t have = (groups_ & (1u << group_)) ? lines(group_) : 0u;
            if (line_ >= have) {
                group_++;
                line_ = 0;
                continue;
            }
            const uint32_t take = have - line_ < count ? have - line_ : count;
            const volatile uint32_t *word =
                reinterpret_cast<const volatile uint32_t *>(ranges_[group_].begin + line_ * kLine);
            for (uint32_t i = 0; i < take; i++) sum += word[i * (kLine / 4)];
            line_ += take;
            count -= take;
        }
        sink_ = sum;
        left_ -= int(done);
        return done;
    }

    static const Range *linked() {
        static const Range r[kGroups] = {
            {strata_step_engine_begin, strata_step_engine_end}, {strata_step_kick_begin, strata_step_kick_end},
            {strata_step_snare_begin, strata_step_snare_end},   {strata_step_hat_begin, strata_step_hat_end},
            {strata_step_perc_begin, strata_step_perc_end},     {strata_step_sample_begin, strata_step_sample_end},
            {strata_step_grain_begin, strata_step_grain_end},   {strata_step_va_begin, strata_step_va_end},
            {strata_step_fm_begin, strata_step_fm_end},
        };
        return r;
    }

private:
    const Range *ranges_;
    int group_ = 0;
    uint32_t line_ = 0;
    int left_ = -1;
    uint32_t groups_ = 0;
    volatile uint32_t sink_ = 0;
};

}  // namespace strata
