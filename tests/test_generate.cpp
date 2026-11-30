// GEN: the weights, determinism, the key, the range, and what it leaves alone.
//
// Patterns are file-scope statics: one is about 8 KiB and CLAUDE.md caps a stack frame at 16 KiB.
#include "check.hpp"

#include "chord.hpp"
#include "generate.hpp"
#include "project.hpp"
#include "pattern.hpp"
#include "scale.hpp"
#include "stepnotes.hpp"

#include <cstdio>
#include <cstdlib>
#include <initializer_list>

namespace {

using namespace strata;

Pattern g_a;
Pattern g_b;

int hits(const Pattern &p, int track) {
    int n = 0;
    const TrackPattern &t = p.tracks[track];
    for (int i = 0; i < int(t.length); i++) n += (t.steps[i].flags & kStepTrig) != 0;
    return n;
}

bool same_track(const Pattern &a, const Pattern &b, int track) {
    for (int i = 0; i < kStepsPerTrack; i++) {
        const Step &x = a.tracks[track].steps[i];
        const Step &y = b.tracks[track].steps[i];
        if (x.flags != y.flags || x.note != y.note || x.velocity != y.velocity ||
            x.length != y.length) {
            return false;
        }
    }
    return true;
}

void fresh(Pattern &p, int length, int root, Scale scale) {
    pattern_init(p);
    p.root = uint8_t(root);
    p.scale = uint8_t(scale);
    p.seed = 0x1234567u;
    for (int t = 0; t < kTracks; t++) p.tracks[t].length = uint8_t(length);
}

}  // namespace

TEST(gen_chance_follows_the_bar) {
    // The one beats a beat beats an 8th beats a 16th, at every density that is not 0.
    for (int d = 5; d <= 100; d += 5) {
        CHECK(gen_hit_chance(0, d) >= gen_hit_chance(4, d));
        CHECK(gen_hit_chance(4, d) >= gen_hit_chance(2, d));
        CHECK(gen_hit_chance(2, d) >= gen_hit_chance(1, d));
        CHECK(gen_hit_chance(1, d) > 0);
    }
    CHECK_EQ(gen_hit_chance(0, 0), 0);
    CHECK_EQ(gen_hit_chance(7, 0), 0);
    CHECK_EQ(gen_hit_chance(0, 100), 100);
    // Every bar the same: step 16 is a one again.
    CHECK_EQ(gen_hit_chance(16, 50), gen_hit_chance(0, 50));
    CHECK_EQ(gen_hit_chance(20, 50), gen_hit_chance(4, 50));
}

TEST(gen_settings_clamp_what_an_encoder_sends) {
    const GenSettings s = GenSettings::make(300, 9, -4, 7);
    CHECK_EQ(int(s.density), 100);
    CHECK_EQ(int(s.range), kGenRangeMax);
    CHECK_EQ(int(s.leap), 0);
    CHECK(s.what == GenWhat::both);
    CHECK_EQ(int(GenSettings::make(50, 0, 50, 2).range), kGenRangeMin);
    CHECK(GenSettings::make(50, 1, 50, 2).what == GenWhat::notes);
}

TEST(gen_is_deterministic_and_each_variant_differs) {
    fresh(g_a, 16, 0, Scale::minor);
    fresh(g_b, 16, 0, Scale::minor);
    const GenSettings s = GenSettings::make(60, 2, 40, 0);
    CHECK(generate_track(g_a, 2, GenType::mono, s, 7));
    CHECK(generate_track(g_b, 2, GenType::mono, s, 7));
    CHECK(same_track(g_a, g_b, 2));

    fresh(g_b, 16, 0, Scale::minor);
    generate_track(g_b, 2, GenType::mono, s, 8);
    CHECK(!same_track(g_a, g_b, 2));
}

TEST(gen_density_sets_how_busy_a_part_is) {
    // Averaged over many variants, so one lucky draw cannot pass or fail it.
    for (GenType type : {GenType::kick, GenType::snare, GenType::hats, GenType::perc,
                         GenType::mono, GenType::poly}) {
        int sparse = 0, busy = 0;
        for (uint32_t v = 1; v <= 40; v++) {
            fresh(g_a, 64, 0, Scale::minor);
            generate_track(g_a, 0, type, GenSettings::make(20, 1, 0, 0), v);
            sparse += hits(g_a, 0);
            fresh(g_a, 64, 0, Scale::minor);
            generate_track(g_a, 0, type, GenSettings::make(90, 1, 0, 0), v);
            busy += hits(g_a, 0);
        }
        CHECK(busy > 2 * sparse);
    }
    // HATS, the busiest: 64 steps are four bars, about 2.5 a bar at 20 and 11 at 90.
    int sparse = 0, busy = 0;
    for (uint32_t v = 1; v <= 40; v++) {
        fresh(g_a, 64, 0, Scale::minor);
        generate_track(g_a, 0, GenType::hats, GenSettings::make(20, 1, 0, 0), v);
        sparse += hits(g_a, 0);
        fresh(g_a, 64, 0, Scale::minor);
        generate_track(g_a, 0, GenType::hats, GenSettings::make(90, 1, 0, 0), v);
        busy += hits(g_a, 0);
    }
    CHECK(sparse > 40 * 4 * 1);
    CHECK(sparse < 40 * 4 * 4);
    CHECK(busy > 40 * 4 * 9);
}

TEST(gen_kick_is_four_on_the_floor_from_density_40) {
    for (uint32_t v = 1; v <= 30; v++) {
        fresh(g_a, 64, 0, Scale::minor);
        generate_track(g_a, 0, GenType::kick, GenSettings::make(kGenFloorDensity, 1, 0, 0), v);
        int extras = 0;
        for (int i = 0; i < 64; i++) {
            const Step &s = g_a.tracks[0].steps[i];
            const bool hit = (s.flags & kStepTrig) != 0;
            if (i % 4 == 0) {
                CHECK(hit);
                CHECK(s.velocity >= 112);
            } else {
                extras += hit;
                if (hit) CHECK(s.velocity <= 100);
            }
        }
        CHECK(extras <= 12);                     // pickups, not a second floor
        // Below the floor and from kGenDownbeatDensity: the one and the three.
        fresh(g_a, 16, 0, Scale::minor);
        generate_track(g_a, 0, GenType::kick, GenSettings::make(kGenDownbeatDensity, 1, 0, 0), v);
        CHECK((g_a.tracks[0].steps[0].flags & kStepTrig) != 0);
        CHECK((g_a.tracks[0].steps[8].flags & kStepTrig) != 0);
    }
    fresh(g_a, 16, 0, Scale::minor);
    CHECK(!generate_track(g_a, 0, GenType::kick, GenSettings::make(0, 1, 0, 0), 1));
    CHECK_EQ(hits(g_a, 0), 0);
}

TEST(gen_snare_keeps_its_note_lands_the_backbeat_and_ghosts_the_16ths) {
    for (uint32_t v = 1; v <= 30; v++) {
        fresh(g_a, 16, 0, Scale::minor);
        for (int i = 0; i < 16; i++) g_a.tracks[1].steps[i].note = i == 3 ? 41 : 60;
        g_a.tracks[1].steps[3].flags = kStepTrig;
        generate_track(g_a, 1, GenType::snare, GenSettings::make(100, 1, 0, 0), v);
        const TrackPattern &t = g_a.tracks[1];
        CHECK((t.steps[4].flags & kStepTrig) != 0);
        CHECK((t.steps[12].flags & kStepTrig) != 0);
        for (int i = 0; i < 16; i++) {
            if ((t.steps[i].flags & kStepTrig) == 0) continue;
            // A drum part's notes are not pitches in a key: a new hit takes the part's note,
            // an old one keeps its own.
            CHECK_EQ(int(t.steps[i].note), 41);
            if (i == 4 || i == 12) CHECK(t.steps[i].velocity >= 105);
            if (i % 2 == 1) CHECK(t.steps[i].velocity <= 60);
        }
    }
}

TEST(gen_snare_fills_the_end_of_the_part_at_fill_s_chance) {
    int filled = 0;
    for (uint32_t v = 1; v <= 30; v++) {
        fresh(g_a, 64, 0, Scale::minor);
        generate_track(g_a, 1, GenType::snare, GenSettings::make(50, 1, 100, 0), v);
        const TrackPattern &t = g_a.tracks[1];
        // FILL 100: always, the last beat in 16ths, rising.
        for (int i = 60; i < 64; i++) CHECK((t.steps[i].flags & kStepTrig) != 0);
        for (int i = 61; i < 64; i++) CHECK(t.steps[i].velocity > t.steps[i - 1].velocity);
        fresh(g_a, 64, 0, Scale::minor);
        generate_track(g_a, 1, GenType::snare, GenSettings::make(50, 1, 0, 0), v);
        int last_beat = 0;
        for (int i = 60; i < 64; i++) last_beat += (g_a.tracks[1].steps[i].flags & kStepTrig) != 0;
        filled += last_beat == 4;
    }
    CHECK(filled < 5);                           // FILL 0: hardly ever all four by chance
}

TEST(gen_hats_sit_on_the_off_beats_and_ratchet_only_with_fill) {
    int rolled = 0;
    for (uint32_t v = 1; v <= 30; v++) {
        fresh(g_a, 64, 0, Scale::minor);
        for (int i = 0; i < 64; i++) g_a.tracks[2].steps[i].ratchet = ratchet_pack(4, RatchetRamp::up);
        generate_track(g_a, 2, GenType::hats, GenSettings::make(60, 1, 0, 0), v);
        for (int i = 0; i < 64; i++) {
            const Step &s = g_a.tracks[2].steps[i];
            if (i % 4 == 2) CHECK((s.flags & kStepTrig) != 0);
            // FILL 0 leaves ratchets as they were.
            CHECK_EQ(int(s.ratchet), int(ratchet_pack(4, RatchetRamp::up)));
        }
        generate_track(g_a, 2, GenType::hats, GenSettings::make(60, 1, 100, 0), v);
        for (int i = 0; i < 64; i++) {
            const Step &s = g_a.tracks[2].steps[i];
            if ((s.flags & kStepTrig) == 0) continue;
            const int count = ratchet_count(s.ratchet);
            CHECK(count >= 1 && count <= 3);
            if (i % 4 == 2) CHECK_EQ(count, 1);
            rolled += count > 1;
        }
    }
    CHECK(rolled > 30);
}

TEST(gen_perc_plays_a_figure_off_the_beats) {
    for (uint32_t v = 1; v <= 30; v++) {
        fresh(g_a, 64, 0, Scale::minor);
        generate_track(g_a, 3, GenType::perc, GenSettings::make(kGenDownbeatDensity, 1, 0, 0), v);
        int on_beats = 0;
        int total = 0;
        for (int i = 0; i < 64; i++) {
            const bool hit = (g_a.tracks[3].steps[i].flags & kStepTrig) != 0;
            total += hit;
            on_beats += hit && i % 4 == 0;
        }
        CHECK(total >= 16);                      // two or three a half bar, every half bar
        CHECK(on_beats * 4 <= total);
        // The figure repeats each half bar.
        for (int i = 8; i < 64; i++) {
            if ((g_a.tracks[3].steps[i & 7].flags & kStepTrig) != 0 &&
                g_a.tracks[3].steps[i & 7].velocity >= 90) {
                CHECK((g_a.tracks[3].steps[i].flags & kStepTrig) != 0);
            }
        }
    }
}

TEST(gen_mono_accents_the_off_beats_and_jumps_octaves) {
    int accents = 0;
    int octaves = 0;
    for (uint32_t v = 1; v <= 30; v++) {
        fresh(g_a, 64, 0, Scale::minor);
        generate_track(g_a, 5, GenType::mono, GenSettings::make(80, 2, 100, 0), v);
        int last = -1;
        for (int i = 0; i < 64; i++) {
            const Step &s = g_a.tracks[5].steps[i];
            if ((s.flags & kStepTrig) == 0) continue;
            if ((s.flags & kStepAccent) != 0) {
                accents++;
                CHECK(i % 2 == 1 || i % 4 == 2);
            }
            if (last >= 0 && std::abs(int(s.note) - last) == 12) octaves++;
            last = s.note;
        }
    }
    CHECK(accents > 30);
    CHECK(octaves > 10);
}

// The notes of a POLY step: its chord, expanded as the engine does.
int poly_notes(const Pattern &p, int track, int step, uint8_t *notes) {
    const Step &s = p.tracks[track].steps[step];
    return chord_expand(s.note, s.chord, p.root, int(p.scale), notes);
}

TEST(gen_poly_stabs_chords_of_the_key_that_move_little) {
    int moved = 0;
    for (Scale scale : {Scale::minor, Scale::major, Scale::chromatic, Scale::minor_pentatonic}) {
        for (int range = 1; range <= 3; range++) {
            for (uint32_t v = 1; v <= 12; v++) {
                fresh(g_a, 64, 7, scale);
                // A chord played into a step stacks on nothing GEN writes: it goes.
                g_a.tracks[6].steps[2].flags = kStepTrig;
                step_add_note(g_a, 6, 2, 72);
                generate_track(g_a, 6, GenType::poly, GenSettings::make(70, range, 100, 0), v);
                int last_sum = -1, last_count = 0;
                int roots = 0, first_root = -1;
                for (int i = 0; i < 64; i++) {
                    const Step &s = g_a.tracks[6].steps[i];
                    if ((s.flags & kStepTrig) == 0) continue;
                    uint8_t extras[kStepExtraNotes];
                    CHECK_EQ(step_extra_notes(g_a, 6, i, extras), 0);
                    CHECK(chord_type(s.chord) != ChordType::none);
                    CHECK((s.flags & kStepSlide) == 0);
                    uint8_t notes[kChordMaxNotes];
                    const int count = poly_notes(g_a, 6, i, notes);
                    CHECK(count >= 2 && count <= 4);
                    int sum = 0;
                    for (int k = 0; k < count; k++) {
                        CHECK(scale_contains(notes[k], 7, int(scale)));
                        sum += notes[k];
                    }
                    if (last_sum >= 0) {
                        // Voice leading: the middle of the chord moves at most a fifth.
                        const int now = sum / count, before = last_sum / last_count;
                        CHECK(std::abs(now - before) <= 7);
                    }
                    last_sum = sum;
                    last_count = count;
                    if (first_root < 0) first_root = s.note;
                    roots += s.note != first_root;
                }
                moved += roots > 0;
            }
        }
    }
    CHECK(moved > 20);                           // LEAP 100: most parts have a progression

    // LEAP 0: the root chord held.
    for (uint32_t v = 1; v <= 20; v++) {
        fresh(g_a, 64, 0, Scale::minor);
        generate_track(g_a, 6, GenType::poly, GenSettings::make(70, 1, 0, 0), v);
        for (int i = 0; i < 64; i++) {
            const Step &s = g_a.tracks[6].steps[i];
            if ((s.flags & kStepTrig) != 0) CHECK_EQ(int(s.note) % 12, 0);
        }
    }
}

TEST(gen_types_have_names_and_machines_offer_theirs) {
    CHECK_EQ(gen_type_name(GenType::kick), "KICK");
    CHECK_EQ(gen_type_name(GenType::poly), "POLY");
    CHECK_EQ(gen_type_name(GenType::count), "?");
    CHECK(gen_type_for_machine(uint8_t(MachineId::kick), 1) == GenType::kick);
    CHECK(gen_type_for_machine(uint8_t(MachineId::snare), 1) == GenType::snare);
    CHECK(gen_type_for_machine(uint8_t(MachineId::hat), 1) == GenType::hats);
    CHECK(gen_type_for_machine(uint8_t(MachineId::perc), 1) == GenType::perc);
    CHECK(gen_type_for_machine(uint8_t(MachineId::sample), 1) == GenType::mono);
    CHECK(gen_type_for_machine(uint8_t(MachineId::sample), 8) == GenType::perc);
    CHECK(gen_type_for_machine(uint8_t(MachineId::va_mono), 1) == GenType::mono);
    CHECK(gen_type_for_machine(uint8_t(MachineId::va_poly), 1) == GenType::poly);
    CHECK(gen_type_for_machine(uint8_t(MachineId::wave_poly), 1) == GenType::poly);
    CHECK(gen_type_for_machine(uint8_t(MachineId::fm), 1) == GenType::poly);
    CHECK(gen_type_for_machine(uint8_t(MachineId::grain), 1) == GenType::mono);
    CHECK(gen_type_for_machine(uint8_t(MachineId::midi), 1) == GenType::mono);
    // The saved byte: 1-6 the user's, 0 and damage the machine's.
    CHECK(gen_type_resolve(0, uint8_t(MachineId::hat), 1) == GenType::hats);
    CHECK(gen_type_resolve(1, uint8_t(MachineId::hat), 1) == GenType::kick);
    CHECK(gen_type_resolve(6, uint8_t(MachineId::hat), 1) == GenType::poly);
    CHECK(gen_type_resolve(7, uint8_t(MachineId::hat), 1) == GenType::hats);
    CHECK(gen_type_resolve(0xFF, uint8_t(MachineId::fm), 1) == GenType::poly);
    CHECK(gen_type_melodic(GenType::mono) && gen_type_melodic(GenType::poly));
    CHECK(!gen_type_melodic(GenType::kick) && !gen_type_melodic(GenType::perc));
}

TEST(gen_melodic_notes_stay_in_the_key_and_the_range) {
    for (int range = 1; range <= 3; range++) {
        for (uint32_t v = 1; v <= 20; v++) {
            fresh(g_a, 64, 9, Scale::phrygian);               // A phrygian
            g_a.tracks[4].steps[0].flags = kStepTrig;
            g_a.tracks[4].steps[0].note = 50;                   // D3: the walk starts at A2 (45)
            generate_track(g_a, 4, GenType::mono, GenSettings::make(80, range, 60, 0), v);
            const TrackPattern &t = g_a.tracks[4];
            for (int i = 0; i < 64; i++) {
                if ((t.steps[i].flags & kStepTrig) == 0) continue;
                CHECK(scale_contains(t.steps[i].note, 9, int(Scale::phrygian)));
                CHECK(t.steps[i].note >= 45);
                CHECK(t.steps[i].note <= 45 + 12 * range);
            }
        }
    }
}

TEST(gen_melodic_part_starts_on_the_root) {
    fresh(g_a, 16, 2, Scale::minor);
    generate_track(g_a, 1, GenType::mono, GenSettings::make(70, 2, 50, 0), 5);
    const TrackPattern &t = g_a.tracks[1];
    for (int i = 0; i < 16; i++) {
        if ((t.steps[i].flags & kStepTrig) == 0) continue;
        CHECK_EQ(int(t.steps[i].note), 38);                    // D2: C3's octave, rooted down
        break;
    }
}

TEST(gen_leap_makes_wider_lines) {
    // The mean jump between hits, over many variants.
    auto spread = [](int leap) {
        int total = 0, moves = 0;
        for (uint32_t v = 1; v <= 40; v++) {
            fresh(g_a, 64, 0, Scale::minor);
            generate_track(g_a, 0, GenType::mono, GenSettings::make(70, 3, leap, 0), v);
            int last = -1;
            for (int i = 0; i < 64; i++) {
                const Step &s = g_a.tracks[0].steps[i];
                if ((s.flags & kStepTrig) == 0) continue;
                if (last >= 0) {
                    total += s.note > last ? s.note - last : last - s.note;
                    moves++;
                }
                last = s.note;
            }
        }
        return moves > 0 ? total * 10 / moves : 0;
    };
    CHECK(spread(90) > spread(0) + 10);
}

TEST(gen_notes_keeps_the_rhythm) {
    fresh(g_a, 16, 0, Scale::minor);
    for (int i : {0, 3, 6, 10, 12}) g_a.tracks[5].steps[i].flags = kStepTrig;
    g_b = g_a;
    CHECK(generate_track(g_a, 5, GenType::mono, GenSettings::make(100, 2, 50, int(GenWhat::notes)), 2));
    for (int i = 0; i < 16; i++) {
        CHECK_EQ(int(g_a.tracks[5].steps[i].flags & kStepTrig),
                 int(g_b.tracks[5].steps[i].flags & kStepTrig));
    }
    // And on a drum track NOTES has nothing to do.
    CHECK(!generate_track(g_a, 5, GenType::kick, GenSettings::make(100, 2, 50, int(GenWhat::notes)), 2));
}

TEST(gen_rhythm_keeps_the_notes_of_the_steps_it_keeps) {
    fresh(g_a, 16, 0, Scale::minor);
    for (int i = 0; i < 16; i++) {
        g_a.tracks[1].steps[i].flags = kStepTrig;
        g_a.tracks[1].steps[i].note = uint8_t(40 + i);
    }
    generate_track(g_a, 1, GenType::mono, GenSettings::make(40, 2, 50, int(GenWhat::rhythm)), 4);
    for (int i = 0; i < 16; i++) CHECK_EQ(int(g_a.tracks[1].steps[i].note), 40 + i);
    CHECK(hits(g_a, 1) < 16);
}

TEST(gen_leaves_locks_conditions_and_other_tracks_alone) {
    fresh(g_a, 16, 0, Scale::minor);
    Step &s = g_a.tracks[3].steps[4];
    s.flags = kStepTrig;
    s.micro = 5;
    s.probability = 60;
    s.ratchet = 3;
    CHECK(pattern_set_lock(g_a, 3, 4, 2, 99));
    g_a.tracks[6].steps[2].flags = kStepTrig;
    g_b = g_a;
    generate_track(g_a, 3, GenType::mono, GenSettings::make(100, 2, 50, 0), 9);
    CHECK_EQ(int(g_a.tracks[3].steps[4].micro), 5);
    CHECK_EQ(int(g_a.tracks[3].steps[4].probability), 60);
    CHECK_EQ(int(g_a.tracks[3].steps[4].ratchet), 3);
    uint8_t value = 0;
    CHECK(pattern_get_lock(g_a, 3, 4, 2, value));
    CHECK_EQ(int(value), 99);
    CHECK(same_track(g_a, g_b, 6));
}

TEST(gen_moves_a_chord_with_its_note) {
    fresh(g_a, 16, 0, Scale::chromatic);
    g_a.tracks[2].steps[0].flags = kStepTrig;
    g_a.tracks[2].steps[0].note = 60;
    for (int i = 1; i < 16; i++) g_a.tracks[2].steps[i].flags = kStepTrig;
    CHECK(step_add_note(g_a, 2, 5, 70) == NoteAdd::added);
    const int was = g_a.tracks[2].steps[5].note;
    generate_track(g_a, 2, GenType::mono, GenSettings::make(100, 2, 90, int(GenWhat::notes)), 11);
    uint8_t extras[kStepExtraNotes];
    CHECK_EQ(step_extra_notes(g_a, 2, 5, extras), 1);
    CHECK_EQ(int(extras[0]) - 70, int(g_a.tracks[2].steps[5].note) - was);
}

TEST(gen_refuses_a_track_that_does_not_exist) {
    fresh(g_a, 16, 0, Scale::minor);
    CHECK(!generate_track(g_a, -1, GenType::mono, GenSettings{}, 1));
    CHECK(!generate_track(g_a, kTracks, GenType::mono, GenSettings{}, 1));
}

namespace {

uint32_t track_sum(const Pattern &p, int track) {
    uint32_t h = 2166136261u;
    const TrackPattern &t = p.tracks[track];
    for (int i = 0; i < kStepsPerTrack; i++) {
        const Step &s = t.steps[i];
        for (uint8_t b : {s.flags, s.note, s.velocity, s.length, s.chord, s.ratchet}) {
            h = (h ^ b) * 16777619u;
        }
    }
    return h;
}

struct GenCase {
    GenType type;
    int length, root;
    Scale scale;
    int density, range, leap, what;
    uint32_t variant;
    int seed_step;  // a trig to inherit from before generating, or -1
    int seed_note;
};

constexpr GenCase kGenCases[] = {
    {GenType::kick, 16, 0, Scale::minor, 60, 1, 0, 0, 1, -1, 0},
    {GenType::kick, 32, 0, Scale::minor, 95, 1, 0, 1, 2, 4, 70},
    {GenType::kick, 64, 0, Scale::minor, 20, 1, 0, 0, 3, -1, 0},
    {GenType::mono, 16, 0, Scale::minor, 60, 2, 40, 0, 7, -1, 0},
    {GenType::mono, 64, 5, Scale::major, 80, 1, 90, 0, 9, 4, 70},
    {GenType::mono, 64, 9, Scale::minor, 70, 3, 100, 2, 11, 4, 70},
    {GenType::mono, 32, 2, Scale::chromatic, 100, 2, 10, 0, 13, -1, 0},
    {GenType::mono, 48, 11, Scale::major, 50, 2, 60, 0, 0xFFFFFFFFu, 4, 70},
    {GenType::mono, 64, 3, Scale::minor, 90, 3, 50, 0, 17, 0, 2},        // the lowest root, from step 0
    {GenType::mono, 64, 10, Scale::major, 90, 3, 50, 0, 19, 4, 125},     // the walk held under 127
    {GenType::kick, 1, 0, Scale::minor, 100, 1, 0, 0, 23, -1, 0},       // a one-step part
    {GenType::snare, 64, 0, Scale::minor, 60, 1, 100, 0, 29, 4, 70},    // with its fill
    {GenType::snare, 16, 0, Scale::minor, 80, 1, 100, 0, 31, -1, 0},    // a one-bar fill
    {GenType::hats, 32, 0, Scale::minor, 70, 1, 60, 0, 37, -1, 0},      // with ratchets
    {GenType::perc, 64, 0, Scale::minor, 40, 1, 0, 0, 41, 4, 70},
    {GenType::poly, 64, 2, Scale::minor, 60, 1, 80, 0, 43, -1, 0},
    {GenType::poly, 32, 9, Scale::major, 80, 2, 100, 0, 47, 4, 70},     // sevenths
    {GenType::poly, 16, 0, Scale::chromatic, 50, 3, 50, 2, 53, 4, 70},  // NOTES only
};

void run_case(Pattern &p, const GenCase &c) {
    fresh(p, c.length, c.root, c.scale);
    if (c.seed_step >= 0) {
        Step &s = p.tracks[3].steps[c.seed_step];
        s.flags = kStepTrig;
        s.note = uint8_t(c.seed_note);
        s.length = 9;
        s.velocity = 33;
        // A trigless lock step keeps its own note and gate if it gains a hit.
        for (int i = 1; i < c.length; i += 3) {
            if (i == c.seed_step) continue;
            Step &t = p.tracks[3].steps[i];
            t.flags = kStepTrigless;
            t.note = 40;
            t.length = 3;
        }
    }
    generate_track(p, 3, c.type, GenSettings::make(c.density, c.range, c.leap, c.what), c.variant);
}

}  // namespace

// GEN's draws are pinned, step by step: the same seed, settings and press give the same part in
// every build. A deliberate change to GENERATE updates these sums (STRATA_GOLDEN=print lists them).
TEST(gen_parts_are_the_same_in_every_build) {
    static const uint32_t kSums[] = {0x640568A8u, 0x3865236Fu, 0x1A919B27u, 0x7ED06478u,
                                     0x58143582u, 0xA9C0DE4Eu, 0xE6F29983u, 0x8DCDEC1Eu,
                                     0x819BDE2Eu, 0x53560CBCu, 0xBF74937Fu, 0x26053CB7u,
                                     0xFDD6F07Eu, 0x94DE1E7Cu, 0x6F1F7BEBu, 0xF12854DBu,
                                     0x1E2E9C7Du, 0xA9A05C7Au};
    static_assert(sizeof kSums / sizeof kSums[0] == sizeof kGenCases / sizeof kGenCases[0]);
    int k = 0;
    for (const GenCase &c : kGenCases) {
        run_case(g_a, c);
        const uint32_t sum = track_sum(g_a, 3);
        if (std::getenv("STRATA_GOLDEN") != nullptr) std::printf("    gen case %d: 0x%08Xu\n", k, unsigned(sum));
        CHECK_EQ(sum, kSums[k]);
        k++;
    }
}

// The answer says whether anything changed: the same press again changes nothing, and a press
// that only puts back a trig, a gate or a slide says it did.
TEST(gen_reports_exactly_whether_it_changed_the_part) {
    const GenSettings drums = GenSettings::make(60, 1, 0, 1);    // RHYTHM
    fresh(g_a, 16, 0, Scale::minor);
    CHECK(generate_track(g_a, 1, GenType::kick, drums, 5));
    CHECK(!generate_track(g_a, 1, GenType::kick, drums, 5));
    int hit = 0;
    while ((g_a.tracks[1].steps[hit].flags & kStepTrig) == 0) hit++;
    g_a.tracks[1].steps[hit].flags = 0;
    CHECK(generate_track(g_a, 1, GenType::kick, drums, 5));
    CHECK((g_a.tracks[1].steps[hit].flags & kStepTrig) != 0);

    const GenSettings line = GenSettings::make(70, 2, 100, 0);
    fresh(g_a, 64, 0, Scale::minor);
    CHECK(generate_track(g_a, 2, GenType::mono, line, 3));
    CHECK(!generate_track(g_a, 2, GenType::mono, line, 3));
    hit = 0;
    while ((g_a.tracks[2].steps[hit].flags & kStepTrig) == 0) hit++;
    // Only a velocity, or only a note, put back: still a change.
    g_a.tracks[2].steps[hit].velocity = uint8_t(g_a.tracks[2].steps[hit].velocity ^ 1);
    CHECK(generate_track(g_a, 2, GenType::mono, line, 3));
    CHECK(!generate_track(g_a, 2, GenType::mono, line, 3));
    g_a.tracks[2].steps[hit].note = uint8_t(g_a.tracks[2].steps[hit].note + 1);
    CHECK(generate_track(g_a, 2, GenType::mono, line, 3));
    CHECK(!generate_track(g_a, 2, GenType::mono, line, 3));
    const uint8_t gate = g_a.tracks[2].steps[hit].length;
    g_a.tracks[2].steps[hit].length = uint8_t(gate + 1);
    CHECK(generate_track(g_a, 2, GenType::mono, line, 3));
    CHECK_EQ(int(g_a.tracks[2].steps[hit].length), int(gate));
    int slid = 0;
    while (slid < 64 && (g_a.tracks[2].steps[slid].flags & kStepSlide) == 0) slid++;
    CHECK(slid < 64);
    g_a.tracks[2].steps[slid].flags = uint8_t(g_a.tracks[2].steps[slid].flags & ~kStepSlide);
    CHECK(generate_track(g_a, 2, GenType::mono, line, 3));
    CHECK((g_a.tracks[2].steps[slid].flags & kStepSlide) != 0);
}

TEST(gen_settings_edges) {
    CHECK_EQ(int(GenSettings::make(0, 1, 0, 0).density), 0);
    CHECK(GenSettings::make(50, 1, 0, int(GenWhat::count)).what == GenWhat::both);
    CHECK(GenSettings::make(50, 1, 0, int(GenWhat::count) - 1).what == GenWhat(int(GenWhat::count) - 1));
}

// --- the ensemble (review of 2026-11-30, proposal 2) ------------------------------------------

namespace {

// The factory kit's shape: kick, clap, hats, perc, acid (no SUB), bass (SUB 80), chord, a loop
// of eight slices.
void band(GenTrackInfo (&info)[kTracks]) {
    const GenType types[kTracks] = {GenType::kick, GenType::snare, GenType::hats, GenType::perc,
                                    GenType::mono, GenType::mono, GenType::poly, GenType::perc};
    for (int t = 0; t < kTracks; t++) info[t] = GenTrackInfo{false, types[t], 0, 0, 0, 0, false};
    info[1].clp = 64;
    info[5].sub = 80;
    info[7].slices = 8;
}

int lowest_note(const Pattern &p, int track) {
    int low = 128;
    const TrackPattern &t = p.tracks[track];
    for (int i = 0; i < int(t.length); i++) {
        if ((t.steps[i].flags & kStepTrig) != 0 && t.steps[i].note < low) low = t.steps[i].note;
    }
    return low;
}

}  // namespace

TEST(gen_bass_is_the_mono_track_with_the_most_sub) {
    GenTrackInfo info[kTracks];
    band(info);
    CHECK_EQ(gen_bass_track(info), 5);
    info[5].sub = 0;
    CHECK_EQ(gen_bass_track(info), 4);           // a tie: the lower track
    info[5].skip = true;                         // one MONO left, no SUB: no bass
    CHECK_EQ(gen_bass_track(info), -1);
    info[4].sub = kGenBassSub;
    CHECK_EQ(gen_bass_track(info), 4);
    info[4].type = GenType::poly;
    CHECK_EQ(gen_bass_track(info), -1);
}

TEST(gen_all_writes_a_band) {
    GenTrackInfo info[kTracks];
    band(info);
    const GenSettings s = GenSettings::make(50, 1, 30, 0);
    int answered = 0;
    for (uint32_t v = 0; v < 24; v++) {
        fresh(g_a, v < 12 ? 16 : 64, 0, Scale::minor);
        g_a.seed = 0x9E3779B9u * (v + 1);
        CHECK(generate_all(g_a, info, s, v) >= 7);
        const int length = int(g_a.tracks[5].length);
        const uint64_t kick = gen_hits_over(g_a, 0, length);
        const uint64_t bass = gen_hits_over(g_a, 5, length);
        const uint64_t acid = gen_hits_over(g_a, 4, length);
        CHECK(bass != 0);
        CHECK((bass & kick) == 0);          // the bass keeps off the kick
        CHECK((acid & bass) == 0);          // the answer plays in its gaps
        answered += acid != 0;
        // The bass from C2, the answer at least an octave over it.
        CHECK(lowest_note(g_a, 5) >= 36 && lowest_note(g_a, 5) < 48);
        if (acid != 0) CHECK(lowest_note(g_a, 4) >= lowest_note(g_a, 5) + 12);
        // A clap: two ghosts at most (its FILL, the last beat's roll, is not a ghost).
        int ghosts = 0;
        for (int i = 0; i < int(g_a.tracks[1].length) - 4; i++) {
            const int in_bar = i & 15;
            ghosts += (g_a.tracks[1].steps[i].flags & kStepTrig) != 0 && in_bar != 4 && in_bar != 12;
        }
        CHECK(ghosts <= kGenClapGhosts);
        // The loop: its hits on more than one slice, every note a slice.
        int seen = 0;
        for (int i = 0; i < int(g_a.tracks[7].length); i++) {
            const Step &st = g_a.tracks[7].steps[i];
            if ((st.flags & kStepTrig) == 0) continue;
            CHECK(st.note >= 60 && st.note < 68);
            seen |= 1 << (st.note - 60);
        }
        CHECK(__builtin_popcount(unsigned(seen)) >= 2);
    }
    CHECK(answered >= 20);

    // The same press twice is the same band.
    fresh(g_a, 32, 0, Scale::minor);
    fresh(g_b, 32, 0, Scale::minor);
    generate_all(g_a, info, s, 5);
    generate_all(g_b, info, s, 5);
    for (int t = 0; t < kTracks; t++) CHECK(same_track(g_a, g_b, t));
}

TEST(gen_all_leaves_skipped_tracks_and_ignores_them) {
    GenTrackInfo info[kTracks];
    band(info);
    info[0].skip = true;                             // the kick muted
    fresh(g_a, 16, 0, Scale::minor);
    for (int i = 0; i < 16; i += 4) g_a.tracks[0].steps[i].flags |= kStepTrig;
    fresh(g_b, 16, 0, Scale::minor);
    for (int i = 0; i < 16; i += 4) g_b.tracks[0].steps[i].flags |= kStepTrig;
    generate_all(g_a, info, GenSettings::make(50, 1, 30, 0), 2);
    CHECK(same_track(g_a, g_b, 0));
    // A muted kick does not push the bass off its steps: some variant puts a bass note on one.
    bool on_a_beat = false;
    for (uint32_t v = 0; v < 16 && !on_a_beat; v++) {
        fresh(g_a, 16, 0, Scale::minor);
        for (int i = 0; i < 16; i += 4) g_a.tracks[0].steps[i].flags |= kStepTrig;
        generate_all(g_a, info, GenSettings::make(80, 1, 30, 0), v);
        on_a_beat = (gen_hits_over(g_a, 5, 16) & gen_hits_over(g_a, 0, 16)) != 0;
    }
    CHECK(on_a_beat);
}

TEST(gen_single_track_reads_the_others) {
    GenTrackInfo info[kTracks];
    band(info);
    fresh(g_a, 16, 0, Scale::minor);
    for (int i = 0; i < 16; i += 4) g_a.tracks[0].steps[i].flags |= kStepTrig;   // four on the floor
    for (uint32_t v = 0; v < 8; v++) {
        const GenContext c = gen_context(g_a, info, 5);
        CHECK(c.role == GenRole::bass);
        CHECK(generate_track(g_a, 5, GenType::mono, GenSettings::make(90, 1, 30, 0), v, c));
        CHECK((gen_hits_over(g_a, 5, 16) & 0x1111u) == (uint64_t(0)));
    }
    const GenContext answer = gen_context(g_a, info, 4);
    CHECK(answer.role == GenRole::answer);
    CHECK(answer.avoid == gen_hits_over(g_a, 5, 16));
    CHECK_EQ(answer.floor_note, lowest_note(g_a, 5) + 12);
    // A drum track has no role, a clap has its cap, a loop its slices.
    CHECK(gen_context(g_a, info, 0).role == GenRole::plain);
    CHECK(gen_context(g_a, info, 1).clap);
    CHECK(!gen_context(g_a, info, 3).clap);
    CHECK_EQ(int(gen_context(g_a, info, 7).slices), 8);
}

TEST(gen_zones_repeat_a_figure) {
    GenTrackInfo info[kTracks];
    band(info);
    info[7].zones = true;
    info[7].slices = 3;
    fresh(g_a, 32, 0, Scale::minor);
    const GenContext c = gen_context(g_a, info, 7);
    CHECK(c.zones);
    CHECK(generate_track(g_a, 7, GenType::perc, GenSettings::make(80, 1, 30, 0), 4, c));
    // The same place in the half bar picks the same zone, every note one of the three.
    for (int i = 0; i < 32; i++) {
        const Step &st = g_a.tracks[7].steps[i];
        if ((st.flags & kStepTrig) == 0) continue;
        CHECK(st.note >= 60 && st.note < 63);
        for (int j = i + 8; j < 32; j += 8) {
            const Step &other = g_a.tracks[7].steps[j];
            if ((other.flags & kStepTrig) != 0) CHECK_EQ(int(other.note), int(st.note));
        }
    }
    // NOTES on a sliced PERC part rewrites the slices and keeps the rhythm.
    const uint64_t rhythm = gen_hits_over(g_a, 7, 32);
    generate_track(g_a, 7, GenType::perc, GenSettings::make(80, 1, 30, int(GenWhat::notes)), 9, c);
    CHECK((gen_hits_over(g_a, 7, 32)) == (rhythm));
}

TEST(gen_hits_over_repeats_a_short_track) {
    fresh(g_a, 4, 0, Scale::minor);
    g_a.tracks[0].steps[0].flags |= kStepTrig;
    CHECK((gen_hits_over(g_a, 0, 16)) == (uint64_t(0x1111)));
    CHECK((gen_hits_over(g_a, 0, 0)) == (uint64_t(0)));
    g_a.tracks[1].length = 64;
    g_a.tracks[1].steps[63].flags |= kStepTrig;
    CHECK((gen_hits_over(g_a, 1, 64)) == (uint64_t(1) << 63));
}

// HATS on a HAT with OPN up (proposal 3): the off-beat 8ths two steps long, which HAT plays open,
// the rest one step. OPN 0 leaves the lengths as they were.
TEST(gen_hats_write_open_off_beats_when_opn_is_up) {
    GenTrackInfo info[kTracks];
    band(info);
    fresh(g_a, 32, 0, Scale::minor);
    GenContext c = gen_context(g_a, info, 2);
    CHECK(!c.open_hats);
    for (int i = 0; i < 32; i++) g_a.tracks[2].steps[i].length = 6;
    generate_track(g_a, 2, GenType::hats, GenSettings::make(80, 1, 0, 0), 1, c);
    for (int i = 0; i < 32; i++) CHECK_EQ(int(g_a.tracks[2].steps[i].length), 6);

    info[2].opn = 70;
    c = gen_context(g_a, info, 2);
    CHECK(c.open_hats);
    generate_track(g_a, 2, GenType::hats, GenSettings::make(80, 1, 0, 0), 1, c);
    int open = 0;
    for (int i = 0; i < 32; i++) {
        const Step &st = g_a.tracks[2].steps[i];
        if ((st.flags & kStepTrig) == 0) continue;
        CHECK_EQ(int(st.length), (i & 3) == 2 ? 10 : 8);
        open += (i & 3) == 2;
    }
    CHECK_EQ(open, 8);    // every off-beat is an anchor at DENSITY 80
    // No lock written for it.
    CHECK_EQ(int(g_a.tracks[2].steps[2].lock_count), 0);
}
