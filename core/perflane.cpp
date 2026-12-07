#include "perflane.hpp"

#include "perffx.hpp"
#include "perform.hpp"
#include "project.hpp"
#include "queue.hpp"

namespace strata {

namespace {

// dsp/repeat.hpp's RepeatLength count and core/liverand.hpp's top unit, stated here because
// core/ cannot include dsp/; app/engine.cpp static_asserts that they agree.
constexpr uint8_t kPerfLaneRepeatLengths = 7;
constexpr uint8_t kPerfLaneRndUnits = 6;
constexpr uint8_t kPerfLaneEnergyMax = 129;   // kSectionEnergyMax
constexpr uint8_t kPerfLaneMuteStates = 8;

// Ordered by entry, then step.
bool move_before(const PerfMove &a, const PerfMove &b) {
    return a.entry != b.entry ? a.entry < b.entry : a.at < b.at;
}

uint16_t get_u16(const uint8_t *p) { return uint16_t(p[0] | (uint16_t(p[1]) << 8)); }

void put_u16(uint8_t *p, uint16_t v) {
    p[0] = uint8_t(v & 0xFF);
    p[1] = uint8_t(v >> 8);
}

}  // namespace

void perf_lane_clear(PerfLane &lane) {
    lane.count = 0;
    for (int i = 0; i < kPerfLaneMoves; i++) lane.moves[i] = PerfMove{};
}

bool perf_move_valid(const PerfMove &move) {
    if (move.entry >= kChainEntries || move.at > kPerfLaneStepsMax || move.len > kPerfLaneStepsMax) {
        return false;
    }
    switch (MoveKind(move.kind)) {
        case MoveKind::fx:
            return move.a < uint8_t(PerfFx::count) && !perf_fx_is_control(PerfFx(move.a)) &&
                   move.b <= kPerfAmountMax;
        case MoveKind::energy:
            return move.a >= 1 && move.a <= kPerfLaneEnergyMax;
        case MoveKind::morph:
            return move.a <= 127;
        case MoveKind::macro:
            return move.a < kMacros && move.b <= 127;
        case MoveKind::fill:
            return move.len >= 1;
        case MoveKind::repeat:
            return move.a < kPerfLaneRepeatLengths && move.b <= 1 && move.len >= 1;
        case MoveKind::live_rnd:
            return move.a < kPerfLaneRndUnits;
        case MoveKind::mutes:
            return (move.a == 0 && move.b < kPerfLaneMuteStates) || move.a == 1;
        default:
            return false;
    }
}

bool perf_lane_add(PerfLane &lane, const PerfMove &move) {
    if (!perf_move_valid(move) || lane.count >= kPerfLaneMoves) return false;
    int at = int(lane.count);
    while (at > 0 && move_before(move, lane.moves[at - 1])) {
        lane.moves[at] = lane.moves[at - 1];
        at--;
    }
    lane.moves[at] = move;
    lane.count++;
    return true;
}

int perf_lane_first(const PerfLane &lane, int entry) {
    const int count = lane.count < kPerfLaneMoves ? int(lane.count) : kPerfLaneMoves;
    for (int i = 0; i < count; i++) {
        if (int(lane.moves[i].entry) >= entry) return i;
    }
    return count;
}

void perf_lane_entry_inserted(PerfLane &lane, int at) {
    if (at < 0) return;
    int kept = 0;
    for (int i = 0; i < int(lane.count); i++) {
        PerfMove move = lane.moves[i];
        if (int(move.entry) >= at) {
            if (move.entry + 1 >= kChainEntries) continue;   // pushed off the end with its entry
            move.entry++;
        }
        lane.moves[kept++] = move;
    }
    for (int i = kept; i < int(lane.count); i++) lane.moves[i] = PerfMove{};
    lane.count = uint16_t(kept);
}

void perf_lane_entry_removed(PerfLane &lane, int at) {
    if (at < 0) return;
    int kept = 0;
    for (int i = 0; i < int(lane.count); i++) {
        PerfMove move = lane.moves[i];
        if (int(move.entry) == at) continue;
        if (int(move.entry) > at) move.entry--;
        lane.moves[kept++] = move;
    }
    for (int i = kept; i < int(lane.count); i++) lane.moves[i] = PerfMove{};
    lane.count = uint16_t(kept);
}

void perf_lane_trim(PerfLane &lane, int length) {
    int kept = 0;
    for (int i = 0; i < int(lane.count); i++) {
        if (int(lane.moves[i].entry) < length) lane.moves[kept++] = lane.moves[i];
    }
    for (int i = kept; i < int(lane.count); i++) lane.moves[i] = PerfMove{};
    lane.count = uint16_t(kept);
}

bool perf_lane_add_at_bar(Project &project, int bar, int step, PerfMove move) {
    if (bar < 0 || step < 0 || step > 15) return false;
    const int target = bar * 16 + step;
    int start = 0;
    const int length = chain_length(project);
    for (int i = 0; i < length; i++) {
        const ChainEntry &entry = project.chain[i];
        const int pass = master_loop_ticks(project.patterns[entry.bank][entry.slot]) /
                         kTicksPerSixteenth;
        const int steps = pass * int(entry.repeats);
        if (target < start + steps) {
            move.entry = uint8_t(i);
            move.at = uint16_t(target - start);
            return perf_lane_add(project.perf_lane, move);
        }
        start += steps;
    }
    return false;
}

uint32_t perf_lane_bytes(const PerfLane &lane) {
    const uint32_t count = lane.count < kPerfLaneMoves ? lane.count : uint32_t(kPerfLaneMoves);
    return count == 0 ? 0u : kPerfLaneHeadBytes + count * kPerfLaneRecordBytes;
}

uint32_t perf_lane_write(const PerfLane &lane, uint8_t *out) {
    const uint32_t total = perf_lane_bytes(lane);
    if (total == 0) return 0;
    const uint16_t count = uint16_t((total - kPerfLaneHeadBytes) / kPerfLaneRecordBytes);
    out[0] = kPerfLaneLayout;
    out[1] = uint8_t(kPerfLaneRecordBytes);
    put_u16(out + 2, count);
    uint8_t *p = out + kPerfLaneHeadBytes;
    for (int i = 0; i < int(count); i++) {
        const PerfMove &m = lane.moves[i];
        p[0] = m.entry;
        put_u16(p + 1, m.at);
        p[3] = m.kind;
        p[4] = m.a;
        p[5] = m.b;
        put_u16(p + 6, m.len);
        p += kPerfLaneRecordBytes;
    }
    return total;
}

bool perf_lane_read(PerfLane &lane, const uint8_t *in, uint32_t size) {
    perf_lane_clear(lane);
    if (size < kPerfLaneHeadBytes) return false;
    // A newer writer's layout is not guessed at: no moves, as an older build plays it.
    if (in[0] != kPerfLaneLayout) return true;
    const uint32_t record = in[1];
    if (record < kPerfLaneRecordBytes) return false;
    const uint32_t count = get_u16(in + 2);
    if (uint64_t(size) < uint64_t(kPerfLaneHeadBytes) + uint64_t(count) * record) return false;
    const uint8_t *p = in + kPerfLaneHeadBytes;
    for (uint32_t i = 0; i < count; i++, p += record) {
        PerfMove m;
        m.entry = p[0];
        m.at = get_u16(p + 1);
        m.kind = p[3];
        m.a = p[4];
        m.b = p[5];
        m.len = get_u16(p + 6);
        // Damage drops the move; a lane past 256 keeps its first 256 in order.
        perf_lane_add(lane, m);
    }
    return true;
}

void move_ramp_start(MoveRamp &ramp, int from, int to, uint32_t length_ticks, uint32_t tick) {
    ramp.from = int16_t(from);
    ramp.to = int16_t(to);
    ramp.start = tick;
    ramp.length = length_ticks < 1u ? 1u : length_ticks;
    ramp.rate = int32_t((int64_t(to - from) * 65536) / int64_t(ramp.length));
    ramp.on = true;
}

int move_ramp_at(MoveRamp &ramp, uint32_t tick) {
    if (!ramp.on) return ramp.to;
    // A transport that jumped back starts the ramp again from here, as the morph's ride does.
    if (tick < ramp.start) ramp.start = tick;
    const uint32_t elapsed = tick - ramp.start;
    if (elapsed >= ramp.length) {
        ramp.on = false;
        return ramp.to;
    }
    const int32_t moved = int32_t((int64_t(ramp.rate) * int64_t(elapsed)) >> 16);
    return int(ramp.from) + moved;
}

}  // namespace strata
