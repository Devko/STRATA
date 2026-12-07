// The arrangement's performance moves as the project's PERF lane (core/perflane.hpp), so the unit
// plays the moves the renders play, with no hands on the panel. Included after `struct Event`.
//
// Each Event is at a bar of the chain from its first entry and lands on that bar's first step:
//   set_fill 1 ... set_fill 0          FILL held from one bar to the other
//   set_repeat (b 1) ... (b 0)         beat repeat at length `a`, held between them
//   set_morph (u 0-1024)               the morph, a jump (0-127 in the lane)
//   set_macro (a macro, b position)    a macro, a jump
//   mute_recall (a slot)               that stored mute state
// The off halves of FILL and REPEAT are the holds' ends, not moves of their own. A move past the
// chain's end is left out and said: the chain loops, and the lane would play it every time round.

namespace {

int lane_hold_end(const Event *events, int n, int from, Cmd cmd) {
    for (int j = from + 1; j < n; j++) {
        if (events[j].cmd != cmd) continue;
        const bool off = cmd == Cmd::set_fill ? events[j].a == 0 : events[j].b == 0;
        if (off) return events[j].bar;
    }
    return events[from].bar + 1;
}

// Returns how many moves went into the lane.
int lane_from_events(Project &project, const Event *events, int n) {
    perf_lane_clear(project.perf_lane);
    int added = 0;
    for (int i = 0; i < n; i++) {
        const Event &e = events[i];
        PerfMove m;
        switch (e.cmd) {
            case Cmd::set_fill:
                if (e.a == 0) continue;
                m.kind = uint8_t(MoveKind::fill);
                m.len = uint16_t((lane_hold_end(events, n, i, e.cmd) - e.bar) * 16);
                break;
            case Cmd::set_repeat:
                if (e.b == 0) continue;
                m.kind = uint8_t(MoveKind::repeat);
                m.a = e.a;
                m.len = uint16_t((lane_hold_end(events, n, i, e.cmd) - e.bar) * 16);
                break;
            case Cmd::set_morph:
                m.kind = uint8_t(MoveKind::morph);
                m.a = uint8_t((uint32_t(e.morph) * 127u + kMorphScale / 2) / kMorphScale);
                break;
            case Cmd::set_macro:
                m.kind = uint8_t(MoveKind::macro);
                m.a = e.a;
                m.b = e.b;
                break;
            case Cmd::mute_recall:
                m.kind = uint8_t(MoveKind::mutes);
                m.a = 0;
                m.b = e.a;
                break;
            default:
                std::fprintf(stderr, "bar %d: no lane move for command %d\n", e.bar, int(e.cmd));
                std::exit(1);
        }
        if (m.len > kPerfLaneStepsMax) m.len = kPerfLaneStepsMax;
        if (perf_lane_add_at_bar(project, e.bar, 0, m)) {
            added++;
        } else {
            std::printf("lane: bar %d is past the chain, left out\n", e.bar);
        }
    }
    return added;
}

}  // namespace
