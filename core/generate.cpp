// GEN. core/generate.hpp has the design, the weights and the ranges.
#include "generate.hpp"

#include "chord.hpp"
#include "clamp.hpp"
#include "project.hpp"
#include "scale.hpp"
#include "stepnotes.hpp"
#include "timing.hpp"

namespace strata {
namespace {

// The finalizer core/mutate.cpp and core/scheduler.cpp use, repeated for the reason they give:
// a draw from an identity, and no module linking another to decide a velocity.
inline uint32_t mix32(uint32_t h) {
    h ^= h >> 16;
    h *= 0x7FEB352Du;
    h ^= h >> 15;
    h *= 0x846CA68Bu;
    h ^= h >> 16;
    return h;
}

// What a draw is for. Part of its identity, so the hit and the velocity of one step are not the
// same number read twice. Append only: a new value changes no existing draw.
enum Draw : uint32_t {
    d_hit = 1, d_velocity, d_move, d_size, d_gate, d_direction, d_root, d_slide,
    d_fill, d_ratchet, d_accent, d_octave, d_figure, d_progression, d_anchor, d_slice, d_shuffle
};

// A number in 0..n-1 for this identity: multiply-shift from the high bits, no divide.
int roll(uint32_t seed, int track, int step, Draw what, uint32_t variant, int n) {
    uint32_t h = mix32(seed ^ 0x5BD1E995u);
    h = mix32(h ^ (uint32_t(track) * 0x85EBCA77u + 0x165667B1u));
    h = mix32(h ^ (uint32_t(step) * 0xC2B2AE3Du + 0x27D4EB2Fu));
    h = mix32(h ^ (uint32_t(what) * 0x9E3779B1u + 0x85EBCA6Bu));
    h = mix32(h ^ (variant * 0xCC9E2D51u + 0x1B873593u));
    return int((uint64_t(h) * uint64_t(n > 0 ? n : 1)) >> 32);
}

// Where a step sits in a 16-step bar: 0 the one, 1 another beat, 2 an off-beat 8th, 3 a 16th.
int position_class(int index) {
    const int in_bar = index & 15;
    if (in_bar == 0) return 0;
    if ((in_bar & 3) == 0) return 1;
    if ((in_bar & 1) == 0) return 2;
    return 3;
}

constexpr int kWeight[4] = {100, 80, 50, 25};

// PERC's figures, one per part: 3+3+2 (or a part of it) inside each half bar, as bit masks over
// its eight steps, none of them on a beat (bits 0 and 4), where the kick is.
constexpr uint8_t kPercFigures[4] = {
    (1u << 1) | (1u << 3) | (1u << 6),    // . x . x . . x .
    (1u << 2) | (1u << 5) | (1u << 7),    // . . x . . x . x
    (1u << 3) | (1u << 6),                // . . . x . . x .
    (1u << 1) | (1u << 3) | (1u << 7),    // . x . x . . . x
};

// POLY's first stab, so a part at kGenDownbeatDensity or more is never empty: one of these
// off-beat places in the first bar.
constexpr int kPolyAnchors[4] = {2, 3, 6, 10};

// POLY's progressions, in degrees of the key, one chord a bar (a half bar on a one-bar part).
// The first is the root chord held, which is where a part with LEAP 0 stays.
constexpr int kProgressions[5][4] = {
    {0, 0, 0, 0},
    {0, 5, 3, 4},    // i VI iv v in a minor key
    {0, 3, 0, 4},
    {0, 5, 0, 3},
    {0, 2, 5, 4},
};

// Is step `index` one of the hits a part of `type` is built on, certain from
// kGenDownbeatDensity? `figure` is PERC's mask and `anchor` POLY's place, drawn once a part.
bool type_anchor(GenType type, int index, int density, uint8_t figure, int anchor) {
    if (density < kGenDownbeatDensity) return false;
    const int in_bar = index & 15;
    switch (type) {
        case GenType::kick:
            return density >= kGenFloorDensity ? (in_bar & 3) == 0 : (in_bar & 7) == 0;
        case GenType::snare: return in_bar == 4 || in_bar == 12;
        case GenType::hats:  return (in_bar & 3) == 2;
        case GenType::perc:  return ((figure >> (in_bar & 7)) & 1u) != 0;
        case GenType::poly:  return index == anchor;
        default:             return false;
    }
}

// The chance in 100 of a hit that is not an anchor.
int type_chance(GenType type, int index, int density) {
    const int in_bar = index & 15;
    const int cls = position_class(index);
    int w = 0;
    int per = 100;    // the chance is w * density / per
    switch (type) {
        case GenType::kick:
            // A beat the floor has not taken yet, then the pickups into a beat, the last one of
            // the bar most of all (the double kick into the next one).
            w = cls <= 1 ? 70 : in_bar == 15 ? 30 : (in_bar & 3) == 3 ? 20 : cls == 2 ? 8 : 5;
            break;
        case GenType::snare:
            w = in_bar == 4 || in_bar == 12 ? 80 : cls == 3 ? 25 : cls == 2 ? 15 : 5;
            break;
        case GenType::hats:
            w = cls == 2 ? 90 : cls == 3 ? 45 : 35;
            per = 60;
            break;
        case GenType::perc:
            w = cls <= 1 ? 5 : cls == 2 ? 30 : 35;
            break;
        case GenType::poly:
            w = cls <= 1 ? 15 : cls == 2 ? 60 : (in_bar & 3) == 3 ? 40 : 25;
            break;
        default:
            return gen_hit_chance(index, density);
    }
    const int chance = (w * clamp_int(density, 0, 100) + per / 2) / per;
    return chance > 100 ? 100 : chance;
}

// BASS's anchors and chances: the off-beat 8ths, the oldest techno bass there is, certain from
// kGenFloorDensity; then the 16ths between, and the beats least (the kick has them).
bool bass_anchor(int index, int density) {
    return density >= kGenFloorDensity && (index & 3) == 2;
}

int bass_chance(int index, int density) {
    const int cls = position_class(index);
    const int w = cls == 2 ? 80 : cls == 3 ? 35 : 10;
    const int chance = (w * clamp_int(density, 0, 100) + 30) / 60;
    return chance > 100 ? 100 : chance;
}

// Velocity ranges, {low, high}: an anchor, then by position class off the anchors.
struct VelocityRange {
    int low, high;
};

VelocityRange type_velocity(GenType type, int index, bool anchor) {
    const int cls = position_class(index);
    switch (type) {
        case GenType::kick:
            return anchor || cls <= 1 ? VelocityRange{112, 127} : VelocityRange{80, 100};
        case GenType::snare:
            return anchor ? VelocityRange{105, 125}
                   : (index & 15) == 4 || (index & 15) == 12 ? VelocityRange{95, 115}
                                                             : VelocityRange{35, 60};
        case GenType::hats:
            return cls == 2 ? VelocityRange{95, 115}
                   : cls == 3 ? VelocityRange{45, 75} : VelocityRange{70, 90};
        case GenType::perc:
            return anchor ? VelocityRange{90, 115}
                   : cls <= 1 ? VelocityRange{60, 80} : VelocityRange{55, 85};
        case GenType::poly:
            return VelocityRange{90, 118};
        default: {
            constexpr VelocityRange kMelodic[4] = {{105, 120}, {95, 115}, {85, 110}, {80, 100}};
            return kMelodic[cls];
        }
    }
}

// Gates for a MONO hit: mostly one step (index 8), now and then half a step (6) or two (10).
// POLY's are stabs: mostly half a step, sometimes one, now and then held for four steps (12).
// Indices into core/timing.hpp's table.
constexpr uint8_t kGates[5] = {8, 8, 8, 6, 10};
constexpr uint8_t kPolyGates[4] = {6, 6, 8, 12};

// `degree` reflected into 0..top, so a walk that would leave the range turns back.
int reflect(int degree, int top) {
    if (top <= 0) return 0;
    // At most a few degrees past either edge (a move is five at most, or an octave, and top is
    // at least one scale), so two reflections are always enough and no modulo is needed.
    for (int k = 0; k < 2; k++) {
        degree = degree < 0 ? -degree : degree;
        degree = degree > top ? 2 * top - degree : degree;
    }
    return clamp_int(degree, 0, top);
}

// Sets or clears `bit` in a step's flags and reports a change.
bool put_flag(Step &step, uint8_t bit, bool on) {
    const uint8_t flags = on ? uint8_t(step.flags | bit) : uint8_t(step.flags & ~bit);
    if (flags == step.flags) return false;
    step.flags = flags;
    return true;
}

template <typename T>
bool put(T &field, T value) {
    if (field == value) return false;
    field = value;
    return true;
}

// The bottom of a melodic part: the root at or below `from`, with `octaves` above it still
// inside 0..127.
int base_note(int from, uint8_t root, int octaves) {
    int base = from - ((from - int(root) + 120) % 12);
    if (base < 0) base += 12;
    while (base + 12 * octaves > 127) base -= 12;
    return base;
}

// MONO's notes: the walk through the key the header describes.
bool write_mono(Pattern &pattern, int track, int length, const GenSettings &settings,
                uint32_t variant, int from, int floor_note) {
    TrackPattern &t = pattern.tracks[track];
    const uint32_t seed = pattern.seed;
    const int scale = int(pattern.scale);
    const uint8_t root = uint8_t(pattern.root % 12);
    const int per_octave = scale_size(scale);
    const int top = per_octave * int(settings.range);
    int base = base_note(from, root, int(settings.range));
    // An ANSWER sits at least an octave over the bass: up by octaves while there is room.
    while (base < floor_note && base + 12 + 12 * int(settings.range) <= 127) base += 12;
    bool changed = false;

    int degree = 0;
    bool first = true;
    for (int i = 0; i < length; i++) {
        Step &step = t.steps[i];
        if ((step.flags & kStepTrig) == 0) continue;

        if (first) {
            degree = 0;                     // a part starts on its root
            first = false;
        } else if ((i & 15) == 0 && roll(seed, track, i, d_root, variant, 100) < 60) {
            // The one of a bar: the nearest root, which on a two-octave walk may be the
            // middle one.
            const int below = degree - degree % per_octave;
            degree = degree - below > per_octave / 2 && below + per_octave <= top
                         ? below + per_octave
                         : below;
        } else if (roll(seed, track, i, d_move, variant, 100) < int(settings.leap)) {
            const bool up = roll(seed, track, i, d_direction, variant, 2) != 0;
            // A third of the jumps are an octave: the bass line's other register.
            const int by = roll(seed, track, i, d_octave, variant, 3) == 0
                               ? per_octave
                               : 2 + roll(seed, track, i, d_size, variant, 4);    // 2..5
            degree = reflect(degree + (up ? by : -by), top);
        } else {
            degree = reflect(degree + roll(seed, track, i, d_size, variant, 3) - 1, top);
        }

        const uint8_t note = scale_step(uint8_t(base), root, scale, degree);
        if (step.note != note) {
            step_shift_extra_notes(pattern, track, i, int(note) - int(step.note));
            step.note = note;
            changed = true;
        }
        changed |= put(step.length, kGates[roll(seed, track, i, d_gate, variant, 5)]);

        // A slide now and then, at a quarter of LEAP's rate: a part of slides is a smear.
        changed |= put_flag(step, kStepSlide,
                            roll(seed, track, i, d_slide, variant, 400) < int(settings.leap));
        // Accents on the off-beats, now and then on a 16th: where an acid line leans.
        const int cls = position_class(i);
        const int accent = cls == 2 ? 35 : cls == 3 ? 15 : 0;
        changed |= put_flag(step, kStepAccent, roll(seed, track, i, d_accent, variant, 100) < accent);
    }
    return changed;
}

// POLY's chords: a progression of roots, a stack on each, the closest inversion.
bool write_poly(Pattern &pattern, int track, int length, const GenSettings &settings,
                uint32_t variant, int from) {
    TrackPattern &t = pattern.tracks[track];
    const uint32_t seed = pattern.seed;
    const int scale = int(pattern.scale);
    const uint8_t root = uint8_t(pattern.root % 12);
    const int per_octave = scale_size(scale);
    const int base = base_note(from, root, 2);
    const bool chromatic = per_octave >= 12;
    const ChordType type = settings.range >= 2 ? (chromatic ? ChordType::min7 : ChordType::maj7)
                                               : (chromatic ? ChordType::minor : ChordType::major);
    const int inversions = chord_max_inversion(type);
    // One progression a part: the held root chord unless LEAP says otherwise.
    const int which = roll(seed, track, 0, d_progression, variant, 100) < int(settings.leap)
                          ? 1 + roll(seed, track, 1, d_progression, variant, 4)
                          : 0;
    const int shift = length <= 16 ? 3 : 4;    // half bars on a one-bar part, else bars
    bool changed = false;

    int prev_sum = 0;
    int prev_count = 0;
    for (int i = 0; i < length; i++) {
        Step &step = t.steps[i];
        if ((step.flags & kStepTrig) == 0) continue;

        int degree = kProgressions[which][(i >> shift) & 3];
        degree = degree >= per_octave ? degree - per_octave : degree;
        const uint8_t note = scale_step(uint8_t(base), root, scale, degree);

        // The voicing whose notes sit closest to the last chord's, on average: each inversion
        // of the root, and of the root an octave down (an inversion only ever moves notes up,
        // so a progression rising a sixth needs the lower root to stay close). Compared by
        // cross-multiplying, so no divide. The first chord stands in root position.
        int best = 0;
        int best_root = note;
        int best_sum = 0;
        int best_count = 0;
        int64_t best_distance = -1;
        for (int octave = 0; octave < (prev_count > 0 ? 2 : 1); octave++) {
            const int candidate = int(note) - 12 * octave;
            if (candidate < 0) break;
            for (int inv = 0; inv <= (prev_count > 0 ? inversions : 0); inv++) {
                uint8_t notes[kChordMaxNotes];
                const int count = chord_expand(uint8_t(candidate), chord_pack(type, uint8_t(inv)),
                                               root, scale, notes);
                int sum = 0;
                for (int k = 0; k < count; k++) sum += notes[k];
                const int64_t d = prev_count > 0
                                      ? int64_t(sum) * prev_count - int64_t(prev_sum) * count
                                      : 0;
                const int64_t distance = d < 0 ? -d : d;
                if (best_distance < 0 || distance < best_distance) {
                    best = inv;
                    best_root = candidate;
                    best_sum = sum;
                    best_count = count;
                    best_distance = distance;
                }
            }
        }
        prev_sum = best_sum;
        prev_count = best_count;

        changed |= put(step.note, uint8_t(best_root));
        // Notes played into the step would stack on the chord: the chord is the step's now.
        uint8_t extras[kStepExtraNotes];
        if (step_extra_notes(pattern, track, i, extras) > 0) {
            step_clear_extra_notes(pattern, track, i);
            changed = true;
        }
        changed |= put(step.chord, chord_pack(type, uint8_t(best)));
        changed |= put(step.length, kPolyGates[roll(seed, track, i, d_gate, variant, 4)]);
        changed |= put_flag(step, kStepSlide, false);
    }
    return changed;
}

// A PERC part over slices or zones: the note of each hit picks one (the header says how).
bool write_slices(Pattern &pattern, int track, int length, const GenSettings &settings,
                  uint32_t variant, const GenContext &context) {
    TrackPattern &t = pattern.tracks[track];
    const uint32_t seed = pattern.seed;
    const int n = context.slices;
    bool changed = false;
    for (int i = 0; i < length; i++) {
        Step &step = t.steps[i];
        if ((step.flags & kStepTrig) == 0) continue;
        int k;
        if (context.zones) {
            k = roll(seed, track, i & 7, d_slice, variant, n);
        } else {
            k = ((i & 15) * n) >> 4;
            if (roll(seed, track, i, d_shuffle, variant, 100) < int(settings.leap)) {
                k = roll(seed, track, i, d_slice, variant, n);
            }
        }
        const uint8_t note = uint8_t(clamp_int(int(kGenSliceNote) + k, 0, 127));
        if (step.note != note) {
            step_shift_extra_notes(pattern, track, i, int(note) - int(step.note));
            step.note = note;
            changed = true;
        }
    }
    return changed;
}

}  // namespace

const char *gen_what_name(GenWhat what) {
    switch (what) {
        case GenWhat::both:   return "BOTH";
        case GenWhat::rhythm: return "RHYTHM";
        case GenWhat::notes:  return "NOTES";
        default:              return "?";
    }
}

const char *gen_type_name(GenType type) {
    switch (type) {
        case GenType::kick:  return "KICK";
        case GenType::snare: return "SNARE";
        case GenType::hats:  return "HATS";
        case GenType::perc:  return "PERC";
        case GenType::mono:  return "MONO";
        case GenType::poly:  return "POLY";
        default:             return "?";
    }
}

GenType gen_type_for_machine(uint8_t machine, int slices) {
    switch (MachineId(machine)) {
        case MachineId::kick:      return GenType::kick;
        case MachineId::snare:     return GenType::snare;
        case MachineId::hat:       return GenType::hats;
        case MachineId::perc:      return GenType::perc;
        case MachineId::sample:
            return machine_folds_note(machine, slices) ? GenType::mono : GenType::perc;
        case MachineId::va_poly:
        case MachineId::wave_poly:
        case MachineId::fm:        return GenType::poly;
        default:                   return GenType::mono;
    }
}

GenType gen_type_resolve(uint8_t saved, uint8_t machine, int slices) {
    return saved >= 1 && saved <= uint8_t(GenType::count) ? GenType(saved - 1)
                                                          : gen_type_for_machine(machine, slices);
}

GenSettings GenSettings::make(int density, int range, int leap, int what) {
    GenSettings s;
    s.density = uint8_t(clamp_int(density, 0, 100));
    s.range = uint8_t(clamp_int(range, kGenRangeMin, kGenRangeMax));
    s.leap = uint8_t(clamp_int(leap, 0, 100));
    s.what = what >= 0 && what < int(GenWhat::count) ? GenWhat(what) : GenWhat::both;
    return s;
}

int gen_hit_chance(int index, int density) {
    const int d = clamp_int(density, 0, 100);
    const int chance = (kWeight[position_class(index)] * d + 30) / 60;
    return chance > 100 ? 100 : chance;
}

bool generate_track(Pattern &pattern, int track, GenType type, const GenSettings &settings,
                    uint32_t variant, const GenContext &context) {
    if (track < 0 || track >= kTracks) return false;
    if (int(type) >= int(GenType::count)) type = GenType::mono;
    const bool melodic = gen_type_melodic(type);
    const bool sliced = type == GenType::perc && context.slices >= 2;
    if (!melodic && !sliced && settings.what == GenWhat::notes) return false;
    const bool bass = type == GenType::mono && context.role == GenRole::bass;
    const bool clap = type == GenType::snare && context.clap;

    TrackPattern &t = pattern.tracks[track];
    const int length = clamp_int(int(t.length), 1, kStepsPerTrack);
    const uint32_t seed = pattern.seed;

    // The part's own sound, taken before anything is written: a step that gains a hit sounds
    // like the part (core/mutate.cpp's donor), and the first trig's octave is where the melody
    // walks.
    const Step *donor = nullptr;
    for (int i = 0; i < length && donor == nullptr; i++) {
        if ((t.steps[i].flags & kStepTrig) != 0) donor = &t.steps[i];
    }
    const Step donated = donor != nullptr ? *donor : Step{};
    const bool inherit = donor != nullptr;

    // Drawn once a part: PERC's figure and POLY's first stab.
    const uint8_t figure = kPercFigures[roll(seed, track, 0, d_figure, variant, 4)];
    const int anchor = kPolyAnchors[roll(seed, track, 0, d_anchor, variant, 4)];
    // SNARE's fill: the last beat of the part's last bar, or its last two steps on a one-bar
    // part, at FILL's chance (half of it on one bar, where it comes round every bar).
    const int last_bar = (length - 1) & ~15;
    const bool one_bar = length <= 16;
    const bool fill = type == GenType::snare && length >= 16 &&
                      roll(seed, track, last_bar, d_fill, variant, one_bar ? 200 : 100) <
                          int(settings.leap);
    const int fill_from = last_bar + (one_bar ? 14 : 12);

    bool changed = false;

    // The part's anchors and chances, in its role.
    auto anchored_at = [&](int i) {
        if (((context.avoid >> i) & 1u) != 0) return false;
        return bass ? bass_anchor(i, settings.density)
                    : type_anchor(type, i, settings.density, figure, anchor);
    };
    auto chance_at = [&](int i) {
        if (((context.avoid >> i) & 1u) != 0) return 0;
        return bass ? bass_chance(i, settings.density) : type_chance(type, i, settings.density);
    };

    // --- the rhythm ---
    if (settings.what != GenWhat::notes) {
        int ghosts = 0;
        for (int i = 0; i < length; i++) {
            Step &step = t.steps[i];
            const bool filled = fill && i >= fill_from && i < last_bar + 16;
            const bool forced = anchored_at(i) || filled;
            bool want = forced || roll(seed, track, i, d_hit, variant, 100) < chance_at(i);
            if (want && clap && !forced && (i & 15) != 4 && (i & 15) != 12) {
                // A clap's ghost: two a part at most.
                want = ghosts < kGenClapGhosts;
                ghosts += want ? 1 : 0;
            }
            const bool have = (step.flags & kStepTrig) != 0;
            if (want == have) continue;
            if (want) {
                if (inherit && (step.flags & (kStepTrig | kStepTrigless)) == 0) {
                    step.note = donated.note;
                    step.length = donated.length;
                    if (type == GenType::poly) step.chord = donated.chord;
                }
                step.flags = uint8_t(step.flags | kStepTrig);
            } else {
                step.flags = uint8_t(step.flags & ~uint8_t(kStepTrig));
            }
            changed = true;
        }
    }

    // --- velocities, on every hit the part now has (and HATS' ratchets) ---
    for (int i = 0; i < length; i++) {
        Step &step = t.steps[i];
        if ((step.flags & kStepTrig) == 0) continue;
        const bool anchored = anchored_at(i);
        const VelocityRange range = type_velocity(type, i, anchored);
        int v = range.low + roll(seed, track, i, d_velocity, variant, range.high - range.low + 1);
        if (fill && i >= fill_from) {
            // The fill rises to its last hit.
            v = 70 + (i - fill_from) * 16 + roll(seed, track, i, d_velocity, variant, 8);
        }
        changed |= put(step.velocity, uint8_t(clamp_int(v, 1, 127)));

        if (type == GenType::hats && context.open_hats && settings.what != GenWhat::notes) {
            // Open on the off-beat 8ths, two steps; closed elsewhere, one step.
            changed |= put(step.length, uint8_t((i & 3) == 2 ? 10 : 8));
        }

        if (type == GenType::hats && settings.leap > 0) {
            // FILL's ratchets, off the off-beats: at 100 a quarter of those hits roll, a third
            // of them in three.
            uint8_t count = 1;
            if ((i & 3) != 2 && roll(seed, track, i, d_ratchet, variant, 400) < int(settings.leap)) {
                count = roll(seed, track, i, d_size, variant, 3) == 0 ? 3 : 2;
            }
            changed |= put(step.ratchet, ratchet_pack(count, RatchetRamp::none));
        }
    }

    // --- the notes ---
    if (melodic && settings.what != GenWhat::rhythm) {
        if (type == GenType::poly) {
            changed |= write_poly(pattern, track, length, settings, variant,
                                  inherit ? int(donated.note) : int(kGenPolyBase));
        } else {
            const int empty = bass ? int(kGenBassBase) : int(kGenDefaultBase);
            changed |= write_mono(pattern, track, length, settings, variant,
                                  inherit ? int(donated.note) : empty,
                                  context.role == GenRole::answer ? context.floor_note : -1);
        }
    }
    if (sliced && settings.what != GenWhat::rhythm) {
        changed |= write_slices(pattern, track, length, settings, variant, context);
    }

    return changed;
}

int gen_bass_track(const GenTrackInfo (&info)[kTracks]) {
    int best = -1;
    int monos = 0;
    for (int t = 0; t < kTracks; t++) {
        if (info[t].skip || info[t].type != GenType::mono) continue;
        monos++;
        if (best < 0 || info[t].sub > info[best].sub) best = t;
    }
    if (monos >= 2) return best;
    return best >= 0 && info[best].sub >= kGenBassSub ? best : -1;
}

uint64_t gen_hits_over(const Pattern &pattern, int track, int length) {
    if (track < 0 || track >= kTracks) return 0;
    const TrackPattern &t = pattern.tracks[track];
    const int own = clamp_int(int(t.length), 1, kStepsPerTrack);
    length = clamp_int(length, 0, kStepsPerTrack);
    uint64_t mask = 0;
    for (int i = 0, j = 0; i < length; i++) {
        if ((t.steps[j].flags & kStepTrig) != 0) mask |= uint64_t(1) << i;
        j = j + 1 == own ? 0 : j + 1;
    }
    return mask;
}

GenContext gen_context(const Pattern &pattern, const GenTrackInfo (&info)[kTracks], int track) {
    GenContext c;
    if (track < 0 || track >= kTracks) return c;
    const GenTrackInfo &me = info[track];
    const int length = clamp_int(int(pattern.tracks[track].length), 1, kStepsPerTrack);
    if (me.slices >= 2) {
        c.slices = me.slices;
        c.zones = me.zones;
    }
    c.clap = me.type == GenType::snare && me.clp >= kGenClapLevel;
    c.open_hats = me.type == GenType::hats && me.opn > 0;
    if (me.type != GenType::mono) return c;

    const int bass = gen_bass_track(info);
    if (bass < 0) return c;
    if (bass == track) {
        c.role = GenRole::bass;
        for (int t = 0; t < kTracks; t++) {
            if (t != track && !info[t].skip && info[t].type == GenType::kick) {
                c.avoid |= gen_hits_over(pattern, t, length);
            }
        }
        return c;
    }
    c.role = GenRole::answer;
    c.avoid = gen_hits_over(pattern, bass, length);
    int lowest = 128;
    const TrackPattern &b = pattern.tracks[bass];
    const int blen = clamp_int(int(b.length), 1, kStepsPerTrack);
    for (int i = 0; i < blen; i++) {
        if ((b.steps[i].flags & kStepTrig) != 0 && b.steps[i].note < lowest) lowest = b.steps[i].note;
    }
    c.floor_note = (lowest < 128 ? lowest : int(kGenBassBase)) + 12;
    // An answer with every step taken would be silent: keep it to the gaps only while there are
    // some.
    const uint64_t all = length >= 64 ? ~uint64_t(0) : (uint64_t(1) << length) - 1;
    if ((c.avoid & all) == all) c.avoid = 0;
    return c;
}

int generate_all(Pattern &pattern, const GenTrackInfo (&info)[kTracks], const GenSettings &settings,
                 uint32_t variant) {
    const int bass = gen_bass_track(info);
    int changed = 0;
    // The kicks, the bass, the answers, the rest.
    for (int pass = 0; pass < 4; pass++) {
        for (int t = 0; t < kTracks; t++) {
            if (info[t].skip) continue;
            const bool kick = info[t].type == GenType::kick;
            const bool mono = info[t].type == GenType::mono;
            const int mine = kick ? 0 : t == bass ? 1 : mono && bass >= 0 ? 2 : 3;
            if (mine != pass) continue;
            if (generate_track(pattern, t, info[t].type, settings, variant,
                               gen_context(pattern, info, t))) {
                changed++;
            }
        }
    }
    return changed;
}

}  // namespace strata
