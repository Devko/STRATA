#include "timing.hpp"

#include "clamp.hpp"

namespace strata {

namespace {

// `stride` bytes from one step's micro to the next's: 1 for a plain column, sizeof(Step) for the
// column read in place from a pattern's steps (steps_firing_at, below).
int micro_of(const int8_t *micro, int stride, int step_index) {
    if (micro == nullptr) return 0;
    return clamp_int(int(micro[step_index * stride]), -kMicroRange, kMicroRange);
}

// The same avalanche as core/scheduler's probability roll ("lowbias32"): neighbouring blocks and
// passes must not give neighbouring picks.
uint32_t mix32(uint32_t h) {
    h ^= h >> 16;
    h *= 0x7FEB352Du;
    h ^= h >> 15;
    h *= 0x846CA68Bu;
    h ^= h >> 16;
    return h;
}

// Where slot `slot` sits in its pass, with the swing of the SLOT and the micro of the step it
// plays (timing.hpp, steps_firing_at).
int slot_tick(int slot, int step, const TrackTiming &timing, const int8_t *micro, int stride) {
    const int step_ticks = timing.step_ticks();
    return slot * step_ticks + swing_offset(slot, timing.swing, step_ticks) +
           micro_of(micro, stride, step);
}

// One DRIFT target, -1024 .. 1023: the top 11 bits of the hash, centred.
int32_t feel_point(uint32_t seed, uint32_t index) {
    return int32_t(mix32(seed ^ (index * 0x9E3779B1u + 0x632BE5ABu)) >> 21) - 1024;
}

}  // namespace

int feel_offset(uint8_t feel, uint32_t seed, int32_t grid) {
    const int depth = feel_depth(feel);
    if (depth == 0 || grid < 0) return 0;
    const uint32_t n = uint32_t(grid);
    if (feel_mode(feel) == FeelMode::wave) {
        // n / 1536 as (n / 512) / 3, the divide by 3 a multiply: exact for every 32-bit value.
        static_assert(kFeelWavePeriod == 3 * 512, "WAVE's period is divided as 512 x 3");
        const uint32_t periods = uint32_t((uint64_t(n >> 9) * 0xAAAAAAABull) >> 33);
        const int32_t r = int32_t(n - periods * uint32_t(kFeelWavePeriod));
        // A triangle through 0 at the period's start and middle: +384 a quarter in, -384 three
        // quarters in.
        const int32_t s = r < 384 ? r : (r < 1152 ? 768 - r : r - 1536);
        // s x depth / 384, rounded: 683 / 2^18 is 1 / 383.8, so the ends reach exactly +-depth.
        return int((s * depth * 683 + (1 << 17)) >> 18);
    }
    const uint32_t index = n >> kFeelDriftSegmentShift;
    const int32_t span = 1 << kFeelDriftSegmentShift;
    const int32_t at = int32_t(n & uint32_t(span - 1));
    const int32_t a = feel_point(seed, index);
    const int32_t b = feel_point(seed, index + 1u);
    // (a (64 - at) + b at) / 64 is -1024 .. 1023; times depth / 1024, rounded.
    return int(((a * (span - at) + b * at) * depth + (1 << 15)) >> 16);
}

uint32_t feel_seed(uint32_t pattern_seed, int track) {
    return mix32(pattern_seed ^ (uint32_t(track) * 0x27D4EB2Fu + 0x165667B1u));
}

uint32_t play_seed(uint32_t pattern_seed, int track) {
    return mix32(pattern_seed ^ (uint32_t(track) * 0x85EBCA77u + 0x7F4A7C15u));
}

uint8_t play_step(int slot, uint32_t loop, const TrackTiming &timing) {
    const int length = clamp_int(int(timing.length), 1, kMaxSteps);
    const int s = clamp_int(slot, 0, length - 1);
    switch (timing.play) {
        case PlayMode::rev:
            return uint8_t(length - 1 - s);
        case PlayMode::ping:
            return uint8_t((loop & 1u) != 0 ? length - 1 - s : s);
        case PlayMode::rnd1:
        case PlayMode::rnd2:
        case PlayMode::rnd4:
        case PlayMode::rnd8:
        case PlayMode::rnd16: {
            // Blocks of 1 << shift slots: a shift and a mask, never a divide.
            const int shift = int(timing.play) - int(PlayMode::rnd1);
            const uint32_t blocks = uint32_t(length) >> shift;
            const uint32_t block = uint32_t(s) >> shift;
            // One whole block is nothing to shuffle, and the slots past the last whole block
            // play in place.
            if (blocks < 2u || block >= blocks) return uint8_t(s);
            uint32_t h = mix32(timing.play_seed ^ (block * 0xC2B2AE3Du + 0x27D4EB2Fu));
            h = mix32(h ^ (loop * 0x9E3779B1u + 0x85EBCA6Bu));
            // Multiply-shift into 0..blocks-1: the high bits, and no modulo.
            const uint32_t pick = uint32_t((uint64_t(h) * blocks) >> 32);
            return uint8_t((pick << shift) | (uint32_t(s) & ((1u << shift) - 1u)));
        }
        case PlayMode::fwd:
        default:
            return uint8_t(s);
    }
}

int effective_tick(int step_index, const TrackTiming &timing, const int8_t *micro) {
    return slot_tick(step_index, step_index, timing, micro, 1);
}

int steps_firing_at(uint32_t tick, const TrackTiming &timing, const int8_t *micro,
                    Firing *out, int max) {
    return steps_firing_at(tick, timing, micro, 1, out, max);
}

int steps_firing_at(uint32_t tick, const TrackTiming &timing, const int8_t *micro, int stride,
                    Firing *out, int max) {
    if (out == nullptr || max <= 0) return 0;

    const int length = clamp_int(int(timing.length), 1, kMaxSteps);
    const int step_ticks = timing.step_ticks();
    const int loop_ticks = length * step_ticks;
    // FEEL widens the window by its depth, and only while it is on.
    const int feel_ticks = feel_depth(timing.feel);
    const int window = max_shift(step_ticks) + feel_ticks;

    int found = 0;

    // The candidate steps are those whose nominal tick lies within +/- window of `tick`. Nominal
    // ticks are step_ticks apart, so the candidates are a short contiguous run of step indices.
    // A step pushed past the end of its loop belongs to the next pass, and one pulled before the
    // start to the previous one, so the run is allowed to cross a loop boundary.
    //
    // ## Why this is 32-bit, and why it divides as little as it does
    //
    // The C674x has NO integer divide instruction: every division is a libgcc call. A 64-bit one
    // (__c6xabi_divlli) is both the most expensive and, on this toolchain, drags libgcc's
    // unwinder in and fails to link. So the arithmetic is int32_t throughout and the three
    // divisions are hoisted out of the candidate loop -- the loop body itself has none.
    //
    // int32_t is ample: ticks come from Enaga's clock at 96 PPQN, so 2^31 ticks is about 119 days
    // of continuous play at 130 BPM. Signed is deliberate, so that `tick - window` underflowing
    // near tick 0 produces a negative number that the loop skips rather than a huge unsigned one.
    const int32_t absolute = int32_t(tick);
    const int32_t first_candidate = (absolute - window) / step_ticks - 1;
    const int32_t last_candidate = (absolute + window) / step_ticks + 1;

    // Walk the candidates, tracking the loop pass and step index by addition instead of dividing
    // per candidate. Start from the first candidate's pass, then step forward.
    int32_t candidate = first_candidate < 0 ? 0 : first_candidate;
    int32_t loop = candidate / length;            // the only division in the setup
    int32_t step_index = candidate - loop * length;
    int32_t loop_start = loop * loop_ticks;
    int32_t grid = candidate * step_ticks;        // the slot's tick before swing, micro and FEEL
    const bool forward = timing.play == PlayMode::fwd;
    int32_t clamped_slot = -1;                    // a first-pass slot pulled onto tick 0

    for (; candidate <= last_candidate; candidate++) {
        // A step pulled before tick 0 -- step 1 with negative micro-timing on the very first pass
        // after PLAY or a pattern start -- has no tick to land on, so it lands on tick 0. It used
        // to be skipped, and the first downbeat of a pattern with a pushed kick was silent.
        //
        // `step_index` is the time slot; the play mode says which step sounds in it. FWD, every
        // track of the default beat, skips the call: it measured 0.7 points on the emulator.
        const uint8_t plays = forward ? uint8_t(step_index)
                                      : play_step(int(step_index), uint32_t(loop), timing);
        const int32_t nominal =
            loop_start + slot_tick(int(step_index), plays, timing, micro, stride) +
            (feel_ticks != 0 ? feel_offset(timing.feel, timing.feel_seed, grid) : 0);
        // Only the first pass's, and only once. On a track a step or two long with micro and
        // FEEL past its own loop (1 step at 2x, micro -11, FEEL) a later pass of the same slot is
        // pulled below 0 or onto 0 as well, and the step fired twice on tick 0, on two passes
        // that roll conditions apart. The first pass's stand-in is the one that plays.
        const bool pulled = nominal < 0;
        const int32_t effective = pulled && loop == 0 ? 0 : nominal;
        const bool again = absolute == 0 && loop != 0 && clamped_slot == step_index;
        if (effective == absolute && !again) {
            if (pulled) clamped_slot = step_index;
            out[found].step = plays;
            out[found].loop = uint32_t(loop);
            out[found].slot = uint8_t(step_index);
            found++;
            if (found >= max) break;
        }

        // Advance without dividing.
        grid += step_ticks;
        step_index++;
        if (step_index >= length) {
            step_index = 0;
            loop++;
            loop_start += loop_ticks;
        }
    }

    return found;
}

}  // namespace strata
