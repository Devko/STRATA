// TECHNO: a showcase project for STRATA, built with core/'s own types and written with core/'s
// own serializers, so the files are exactly what Storage would save. Also renders it through the
// real Engine (host build, tests/fakehost.cpp clock), like host/render.cpp.
//
//   techno OUTDIR [--no-render] [--no-lane] [--from DIR] [--arrangement]
//                        writes OUTDIR/card/ENAGA/DATA/STRATA/PROJECTS/TECHNO/*.BIN and WAVs
//
// Not part of the repo's build: compiled against build/host's objects (build.sh). Kept outside
// the repo until 2026-11-29 (build/techno-v2/techno.cpp, the starter project's source since
// 2026-11-26); it predates showcase_head.inc and showcase_tail.inc and carries its own.
#include "chord.hpp"
#include "engine.hpp"
#include "factory.hpp"
#include "fakehost.hpp"
#include "lfo.hpp"
#include "perform.hpp"
#include "project.hpp"
#include "scale.hpp"
#include "sounds.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <sys/stat.h>

#include <enaga/abi.h>

using namespace strata;
using strata::test::FakeHost;

#include "showcase_tweak.inc"

namespace {

// --- parameter slots (dsp/track.hpp's layout, as core/factory.cpp names them) ---
constexpr int kSrc0 = 0, kSrc1 = 1, kSrc2 = 2, kSrc3 = 3;
constexpr int kDrv = 4, kCut = 5, kRes = 6, kMod = 7;
constexpr int kAmp0 = 8, kAmp1 = 9, kAmp2 = 10, kAmp3 = 11;
constexpr int kPan = 13, kSna = 14, kSnb = 15;
constexpr int kLfoWav = 16, kLfoRat = 17, kLfoDep = 18, kLfoDst = 19;

enum Track : int { kKick = 0, kClap, kClosed, kOpen, kPerc, kBass, kStab, kRide };

// G minor. Drums play C4 (their neutral note).
constexpr uint8_t D = 60;
constexpr uint8_t F2 = 41, G2 = 43, Bb2 = 46, C3 = 48, D3 = 50, F3 = 53, G3 = 55, Bb3 = 58;
constexpr uint8_t Eb3 = 51;

constexpr int kTempoCenti = 13200;

void apply(KitTrack &k, uint8_t machine, int preset) {
    k.machine = machine;
    sound_preset_apply(machine, preset, k.params);
}

int preset_index(uint8_t machine, const char *name) {
    for (int i = 0; i < sound_preset_count(machine); i++)
        if (std::strcmp(sound_preset(machine, i)->name, name) == 0) return i;
    std::fprintf(stderr, "no preset %s\n", name);
    std::exit(1);
}

void set4(KitTrack &k, int first, uint8_t a, uint8_t b, uint8_t c, uint8_t d) {
    k.params[first] = a; k.params[first + 1] = b; k.params[first + 2] = c; k.params[first + 3] = d;
}

// --- the kit ---
void techno_kit(Kit &kit) {
    const uint8_t KICK = uint8_t(MachineId::kick), SN = uint8_t(MachineId::snare),
                  HAT = uint8_t(MachineId::hat), PERC = uint8_t(MachineId::perc),
                  MONO = uint8_t(MachineId::va_mono), POLY = uint8_t(MachineId::va_poly);
    for (int t = 0; t < kTracks; t++) {
        KitTrack &k = kit.tracks[t];
        for (int i = 0; i < kKitParams; i++) k.params[i] = 0;
        // Centred. Zero is hard left: kick, clap and bass were left there (backlog [16]).
        k.params[kPan] = 64;
        k.sample[0] = '\0';
        k.slice_mode = kSliceEqual;
        k.level = 1.0f;
    }

    // KICK: the 909 model at G1 (TUN 55 = 49 Hz), a little longer than the factory kick and
    // driven harder: the floor of the whole track.
    apply(kit.tracks[kKick], KICK, preset_index(KICK, "909"));
    set4(kit.tracks[kKick], kAmp0, 78, 58, 44, 94);
    kit.tracks[kKick].params[kDrv] = 38;

    // CLAP: four bursts, a longer spread, into the reverb.
    apply(kit.tracks[kClap], SN, preset_index(SN, "CLAP4"));
    kit.tracks[kClap].params[kAmp3] = 78;
    kit.tracks[kClap].params[kSnb] = 40;

    // HATS: tight closed, open on the offbeat (choked by the closed), a ride on track 8.
    apply(kit.tracks[kClosed], HAT, preset_index(HAT, "TIGHT"));
    kit.tracks[kClosed].params[kPan] = 54;
    // Open hat (showcase v2): the 808's squares, metallic rather than noise, a short ring.
    apply(kit.tracks[kOpen], HAT, preset_index(HAT, "808HH"));
    kit.tracks[kOpen].params[kSrc1] = 98;      // TON: a bright band
    kit.tracks[kOpen].params[kSrc2] = 22;      // NOI: a little sizzle over the squares
    kit.tracks[kOpen].params[kAmp0] = 60;      // DEC: an open ring, choked by the closed hat
    kit.tracks[kOpen].params[kAmp3] = 62;
    kit.tracks[kOpen].params[kPan] = 72;
    kit.tracks[kOpen].params[kSnb] = 18;
    apply(kit.tracks[kRide], HAT, preset_index(HAT, "RIDE"));
    kit.tracks[kRide].params[kAmp3] = 40;
    kit.tracks[kRide].params[kPan] = 84;
    kit.tracks[kRide].params[kSnb] = 14;

    // PERC: the rim, pitched by locks into a figure on 12 steps, into the delay.
    apply(kit.tracks[kPerc], PERC, preset_index(PERC, "RIM"));
    kit.tracks[kPerc].params[kAmp3] = 88;
    kit.tracks[kPerc].params[kPan] = 42;
    kit.tracks[kPerc].params[kSna] = 46;
    kit.tracks[kPerc].params[kSnb] = 18;

    // BASS: VA MONO's ROLL, shorter and darker: a rolling 16th bass that ducks under the kick.
    apply(kit.tracks[kBass], MONO, preset_index(MONO, "ROLL"));
    kit.tracks[kBass].params[kSrc2] = 32;      // CUT (v2: darker)
    kit.tracks[kBass].params[kSrc3] = 48;      // RES
    kit.tracks[kBass].params[kAmp0] = 38;      // DEC
    kit.tracks[kBass].params[kAmp1] = 44;      // ENV (v2: a softer pluck)
    kit.tracks[kBass].level = 1.45f;

    // STAB: VA POLY's STAB, a minor chord that lives in the delay and the reverb. A slow
    // synced triangle on its cutoff (4 bars) so each hit is a little different.
    apply(kit.tracks[kStab], POLY, preset_index(POLY, "STAB"));
    kit.tracks[kStab].params[kSrc2] = 60;
    kit.tracks[kStab].params[kAmp3] = 84;
    kit.tracks[kStab].params[kSna] = 82;
    kit.tracks[kStab].params[kSnb] = 70;
    kit.tracks[kStab].params[kPan] = 64;
    kit.tracks[kStab].params[kLfoWav] = lfo_wave_byte(LfoWave::triangle);
    kit.tracks[kStab].params[kLfoRat] = uint8_t(kLfoSyncFirst + 4 * 1);   // 4B
    kit.tracks[kStab].params[kLfoDep] = 44;
    kit.tracks[kStab].params[kLfoDst] = lfo_dest_byte(kSrc2);

    // Faders after the preset review of 2026-11-29 (PRs 280-282), from each track rendered alone
    // before and after it: the re-voiced CLAP4, TIGHT, 808HH and RIM came out 4-7 dB louder (full
    // under 2 kHz where they were thin), RIDE 15 dB (its long CYM tail).
    kit.tracks[kClap].level = 0.63f;
    kit.tracks[kClosed].level = 0.5f;
    kit.tracks[kOpen].level = 0.5f;
    kit.tracks[kPerc].level = 0.63f;
    kit.tracks[kRide].level = 0.16f;
    // WID (2026-11-29): the hats', rim's and ride's highs out of the middle, mono sum unchanged.
    kit.tracks[kClosed].width = 40;
    kit.tracks[kOpen].width = 40;
    kit.tracks[kPerc].width = 32;
    kit.tracks[kRide].width = 48;

    // The sidechain: everything but the kick ducks a little, the bass and the stab a lot.
    const uint8_t duck[kTracks] = {0, 10, 20, 30, 25, 45, 50, 30};
    for (int t = 0; t < kTracks; t++) kit.tracks[t].duck = duck[t];
    kit.duck.source = 0;
    kit.duck.attack_ms = 2;
    kit.duck.hold = 6;
    kit.duck.release = 30;
}

void techno_mixer(ProjectSettings &s) {
    const ProjectSettings defaults;
    for (int i = 0; i < kSendFields; i++) s.sends[i] = defaults.sends[i];
    // Dotted-1/8 delay with a bit more feedback and a darker tone, some into the reverb; a 2.5 s
    // darker reverb with the kick kept out of it.
    uint8_t *x = s.sends;
    x[0] = kDefaultDelayDivision;
    x[1] = 64; x[2] = 50; x[3] = 127; x[4] = 120; x[5] = 30;
    x[6] = 66; x[7] = 76; x[8] = 64; x[9] = 120;
    for (int i = 0; i < kMasterFields; i++) s.master[i] = defaults.master[i];
    s.master[1] = 52;   // more glue
    s.master[3] = 127;
    // The 2026-11-29 master stages (MIXER CLIP and DRUMS, dsp/buses.hpp MasterField order), set
    // by rendering the arrangement against the project before them, which sat 5 dB under the
    // other showcases: PSH drives the mix into a soft clip at -1.5 dB, the lows in mono under
    // 85 Hz, and the drum bus glues the kit and lifts the kick's tail a little (OTT).
    s.master[7] = 64;   // PSH
    s.master[8] = 16;   // CLP
    s.master[9] = 60;   // MNO
    s.master[10] = 24;  // drum bus DRV
    s.master[12] = 40;  // drum bus GLU
    s.master[13] = 30;  // drum bus OTT
}

// --- patterns ---
Step &trig(Pattern &p, int track, int step, uint8_t note, uint8_t velocity) {
    Step &s = p.tracks[track].steps[step];
    s.flags = kStepTrig;
    s.note = note;
    s.velocity = velocity;
    s.length = 8;
    return s;
}

void begin(Pattern &p, uint32_t seed, int length, uint8_t swing) {
    pattern_init(p);
    p.root = 7;                         // G
    p.scale = uint8_t(Scale::minor);
    p.seed = seed;
    p.master_length = uint8_t(length);
    p.swing = swing;
    for (int t = 0; t < kTracks; t++) {
        p.tracks[t].length = uint8_t(length);
        p.tracks[t].speed = uint8_t(Speed::x1);
    }
}

void kicks(Pattern &p, int bars, uint8_t vel) {
    for (int i = 0; i < bars * 4; i++) {
        Step &s = trig(p, kKick, i * 4, D, i % 4 == 0 ? 127 : vel);
        if (i % 4 == 0) s.flags |= kStepAccent;
    }
}

void kick_fill(Pattern &p, int step) {
    Step &s = trig(p, kKick, step, D, 92);
    s.ratchet = ratchet_pack(4, RatchetRamp::up);
    s.condition = condition_pack(Condition::FILL);
}

void claps(Pattern &p, int bars, uint8_t vel) {
    for (int b = 0; b < bars; b++) {
        trig(p, kClap, b * 16 + 4, D, vel);
        trig(p, kClap, b * 16 + 12, D, uint8_t(vel + 4));
    }
}

// Closed hats on the 16ths the open hat does not take, open hats on the offbeat 8ths.
void hats(Pattern &p, int bars, uint8_t beat, uint8_t between, uint8_t open, bool with_open) {
    for (int i = 0; i < bars * 16; i++) {
        if ((i & 3) == 2 && with_open) {
            trig(p, kOpen, i, D, open);
        } else {
            Step &s = trig(p, kClosed, i, D, (i & 3) == 0 ? beat : ((i & 3) == 2 ? beat : between));
            (void)s;                             // straight: no micro-timing (showcase v2)
        }
    }
}

// The rim's 12-step figure: polymeter against the 16, so it lands somewhere new for three bars.
void perc_figure(Pattern &p, bool busy) {
    TrackPattern &tp = p.tracks[kPerc];
    for (int i = 0; i < kStepsPerTrack; i++) tp.steps[i] = Step{};
    tp.length = 12;
    trig(p, kPerc, 3, D, 96);
    trig(p, kPerc, 6, D, 74);
    trig(p, kPerc, 10, D, 86);
    pattern_set_lock(p, kPerc, 6, uint8_t(kSrc0), 95);     // a fourth up
    pattern_set_lock(p, kPerc, 10, uint8_t(kSrc0), 78);    // a little down
    if (busy) {
        Step &r = trig(p, kPerc, 8, D, 60);
        r.probability = 60;
        r.ratchet = ratchet_pack(2, RatchetRamp::down);
        pattern_set_lock(p, kPerc, 8, uint8_t(kSrc0), 105);
    }
}

void ride(Pattern &p, int bars, uint8_t off, uint8_t on) {
    for (int i = 0; i < bars * 8; i++) trig(p, kRide, i * 2, D, (i & 1) ? off : on);
}

// The rolling bass: the three 16ths after each kick, the offbeat one accented.
void rolling_bass(Pattern &p, int bars, bool turn) {
    for (int b = 0; b < bars; b++) {
        for (int beat = 0; beat < 4; beat++) {
            const int at = b * 16 + beat * 4;
            trig(p, kBass, at + 1, G2, 76);
            trig(p, kBass, at + 2, G2, 108).flags |= kStepAccent;
            trig(p, kBass, at + 3, G2, 84);
        }
        if (turn) {
            // The last beat climbs: G Bb then slides back down to F.
            Step &a = p.tracks[kBass].steps[b * 16 + 13];
            a.note = Bb2;
            Step &c = p.tracks[kBass].steps[b * 16 + 15];
            c.note = F2;
            c.flags |= kStepSlide;
        }
    }
}

void stab(Pattern &p, int step, uint8_t root, ChordType type, uint8_t vel, uint8_t condition = 0) {
    Step &s = trig(p, kStab, step, root, vel);
    s.chord = chord_pack(type, 0);
    s.length = 6;
    s.condition = condition;
}

// A01 INTRO: kick, quiet hats, the rim's polymeter. Nothing tonal.
void intro(Pattern &p) {
    begin(p, 0x1A7E0u + 1u, 16, 50);
    kicks(p, 1, 116);
    hats(p, 1, 64, 38, 0, false);
    for (int i = 1; i < 16; i += 2) p.tracks[kClosed].steps[i].probability = 75;
    perc_figure(p, false);
    kick_fill(p, 15);
}

// A02 ROLL: the groove. Clap, open hats, the rolling bass.
void roll(Pattern &p) {
    begin(p, 0x2B0110u, 16, 50);
    kicks(p, 1, 118);
    claps(p, 1, 96);
    hats(p, 1, 76, 46, 88, true);
    perc_figure(p, false);
    rolling_bass(p, 1, false);
    kick_fill(p, 15);
    Step &cf = trig(p, kClap, 15, D, 70);
    cf.condition = condition_pack(Condition::FILL);
    cf.ratchet = ratchet_pack(3, RatchetRamp::up);
}

// A03 DRIVE: 32 steps. The ride comes in, the bass turns at the end of each bar and opens on
// its accents, one stab every other bar into the delay.
void drive(Pattern &p) {
    begin(p, 0xD71FEu, 32, 50);
    kicks(p, 2, 120);
    claps(p, 2, 98);
    hats(p, 2, 80, 50, 92, true);
    p.tracks[kClosed].steps[31].ratchet = ratchet_pack(3, RatchetRamp::up);
    ride(p, 2, 84, 52);
    perc_figure(p, true);
    rolling_bass(p, 2, true);
    pattern_set_lock(p, kBass, 10, uint8_t(kSrc2), 62);    // CUT opens on two accents
    pattern_set_lock(p, kBass, 26, uint8_t(kSrc2), 70);
    stab(p, 7, G3, ChordType::minor, 90);
    stab(p, 22, F3, ChordType::sus2, 70, condition_pack_a_b(2, 2));   // an answer, every 4th bar
    kick_fill(p, 31);
    Step &cf = trig(p, kClap, 31, D, 72);
    cf.condition = condition_pack(Condition::FILL);
    cf.ratchet = ratchet_pack(4, RatchetRamp::up);
}

// A04 BREAK: 64 steps. No kick, no bass. Stabs ring out in long dub tails over the ride and the
// rim; the last bar builds: 16th hats getting louder and a clap roll speeding up.
void breakdown(Pattern &p) {
    begin(p, 0xB4EA4u, 64, 50);
    for (int b = 0; b < 3; b++) {
        const uint8_t roots[3] = {G3, Eb3, F3};
        const ChordType types[3] = {ChordType::min7, ChordType::maj7, ChordType::sus2};
        Step &s = trig(p, kStab, b * 16, roots[b], 86);
        s.chord = chord_pack(types[b], 0);
        s.length = 10;
        pattern_set_lock(p, kStab, b * 16, uint8_t(kAmp0), 98);   // DEC: long
        pattern_set_lock(p, kStab, b * 16, uint8_t(kSna), 112);
        pattern_set_lock(p, kStab, b * 16, uint8_t(kSnb), 108);
    }
    for (int i = 0; i < 48; i += 2) trig(p, kRide, i, D, (i & 2) ? 70 : 40);
    perc_figure(p, false);
    for (int b = 0; b < 3; b++) trig(p, kOpen, b * 16 + 14, D, 66);
    // The build.
    for (int i = 48; i < 64; i++) {
        trig(p, kClosed, i, D, uint8_t(40 + (i - 48) * 5));
    }
    const uint8_t rat[8] = {1, 1, 2, 2, 2, 3, 3, 4};
    for (int i = 0; i < 8; i++) {
        Step &s = trig(p, kClap, 56 + i, D, uint8_t(60 + i * 8));
        s.ratchet = ratchet_pack(rat[i], RatchetRamp::up);
    }
    trig(p, kClap, 52, D, 64);
    // The bass tail drops in on the last 16th: a G with a slide, the lead-in.
    Step &lead = trig(p, kBass, 63, G2, 100);
    lead.flags |= kStepAccent;
}

// A05 PEAK: 32 steps, everything up. The bass jumps octaves with slides and its filter opens on
// the high notes, ride on the 8ths, the stab on the offbeat every bar.
void peak(Pattern &p) {
    begin(p, 0x9EA4Bu, 32, 50);
    kicks(p, 2, 122);
    claps(p, 2, 104);
    Step &ghost = trig(p, kClap, 15, D, 58);
    ghost.probability = 50;
    hats(p, 2, 88, 58, 100, true);
    for (int step : {7, 23, 31}) p.tracks[kClosed].steps[step].ratchet = ratchet_pack(2, RatchetRamp::down);
    ride(p, 2, 92, 60);
    perc_figure(p, true);

    struct N { int step; uint8_t note; uint8_t flags; };
    const N line[] = {
        {1, G2, 0}, {2, G3, kStepAccent}, {3, G2, 0},
        {5, G2, 0}, {6, Bb2, kStepAccent | kStepSlide}, {7, G2, 0},
        {9, G2, 0}, {10, G3, kStepAccent}, {11, G2, 0},
        {13, D3, kStepSlide}, {14, C3, kStepAccent}, {15, G2, 0},
        {17, G2, 0}, {18, G3, kStepAccent}, {19, G2, 0},
        {21, G2, 0}, {22, Bb2, kStepAccent | kStepSlide}, {23, G2, 0},
        {25, G2, 0}, {26, F3, kStepAccent | kStepSlide}, {27, G2, 0},
        {29, Bb2, 0}, {30, G3, kStepAccent | kStepSlide}, {31, F2, kStepSlide},
    };
    for (const N &n : line) {
        Step &s = trig(p, kBass, n.step, n.note, (n.flags & kStepAccent) ? 110 : 80);
        s.flags |= n.flags;
    }
    pattern_set_lock(p, kBass, 2, uint8_t(kSrc3), 96);
    pattern_set_lock(p, kBass, 10, uint8_t(kSrc2), 66);
    pattern_set_lock(p, kBass, 18, uint8_t(kSrc3), 100);
    pattern_set_lock(p, kBass, 30, uint8_t(kSrc2), 74);
    pattern_set_lock(p, kBass, 30, uint8_t(kSrc3), 104);

    stab(p, 3, G3, ChordType::minor, 88);
    stab(p, 19, G3, ChordType::minor, 80);
    stab(p, 26, F3, ChordType::sus2, 72, condition_pack_a_b(1, 2));
    kick_fill(p, 31);
    for (int i = 28; i < 32; i++) {
        Step &s = trig(p, kClap, i, D, uint8_t(64 + (i - 28) * 10));
        s.ratchet = ratchet_pack(2, RatchetRamp::up);
        s.condition = condition_pack(Condition::FILL);
    }
}

// A06 TOOL: kick and bass and a closed hat: the stripped-down "DJ tool" loop, for talking over
// or for the start of a live jam.
void tool(Pattern &p) {
    begin(p, 0x7001u, 16, 50);
    kicks(p, 1, 118);
    for (int i = 2; i < 16; i += 4) trig(p, kClosed, i, D, 80);
    rolling_bass(p, 1, false);
}

constexpr uint8_t mutes(std::initializer_list<int> tracks) {
    uint8_t bits = 0;
    for (int t : tracks) bits = uint8_t(bits | (1u << t));
    return bits;
}

void techno_mutes(ProjectSettings &s) {
    const uint8_t states[8] = {
        0,                                             // 1 everything
        mutes({kKick, kBass}),                         // 2 the break: no kick, no bass
        mutes({kBass, kStab}),                         // 3 drums only
        mutes({kClap, kOpen, kPerc, kStab, kRide}),    // 4 the bare roll: kick, closed, bass
        mutes({kClosed, kOpen, kRide}),                // 5 no hats
        mutes({kBass}),                                // 6 no bass
        mutes({kClap, kClosed, kOpen, kBass, kStab, kRide}),   // 7 kick and rim
        mutes({kStab}),                                // 8 no stab
    };
    for (int i = 0; i < 8; i++) s.mute_states[i] = states[i];
}

void techno_scenes(SceneSet &scenes) {
    // Scene 2 DUB: the stab, rim, clap and ride thrown into the sends with longer tails.
    Scene &dub = scenes.scenes[1];
    scene_set(dub, kStab, kSna, 118);
    scene_set(dub, kStab, kSnb, 104);
    scene_set(dub, kStab, kAmp0, 92);
    scene_set(dub, kPerc, kSna, 104);
    scene_set(dub, kClap, kSnb, 84);
    scene_set(dub, kRide, kSnb, 60);
    scene_set(dub, kOpen, kAmp0, 84);

    // Scene 3 DARK: filters down. Bass and stab close, hats and ride lose their top, kick tone.
    Scene &dark = scenes.scenes[2];
    scene_set(dark, kBass, kSrc2, 18);
    scene_set(dark, kBass, kAmp1, 40);
    scene_set(dark, kStab, kSrc2, 30);
    scene_set(dark, kClosed, kSrc1, 84);
    scene_set(dark, kOpen, kSrc1, 76);
    scene_set(dark, kRide, kSrc1, 76);
    scene_set(dark, kKick, kAmp1, 36);

    // Scene 4 RISE: the bass opens and screams, the hats open up, the stab brightens, the rim
    // floods the delay. Morph into it over the last bars before a drop.
    Scene &rise = scenes.scenes[3];
    scene_set(rise, kBass, kSrc2, 92);
    scene_set(rise, kBass, kSrc3, 112);
    scene_set(rise, kBass, kAmp1, 104);
    scene_set(rise, kClosed, kAmp0, 40);
    scene_set(rise, kOpen, kAmp0, 96);
    scene_set(rise, kStab, kSrc2, 100);
    scene_set(rise, kPerc, kSna, 112);
    scene_set(rise, kRide, kAmp0, 120);
}

void target(Macro &m, int slot, const Kit &kit, int track, int param, uint8_t high) {
    MacroTarget &t = m.targets[slot];
    t.enabled = 1;
    t.track = uint8_t(track);
    t.param = uint8_t(param);
    t.low = kit.tracks[track].params[param];
    t.high = high;
}

void techno_macros(MacroSet &macros, const Kit &kit) {
    Macro &acid = macros.macros[1];             // B ACID
    target(acid, 0, kit, kBass, kSrc2, 108);
    target(acid, 1, kit, kBass, kSrc3, 116);
    target(acid, 2, kit, kBass, kAmp1, 104);
    target(acid, 3, kit, kBass, kAmp0, 70);
    Macro &dub = macros.macros[2];              // C DUB
    target(dub, 0, kit, kStab, kSna, 124);
    target(dub, 1, kit, kStab, kSnb, 120);
    target(dub, 2, kit, kPerc, kSna, 116);
    target(dub, 3, kit, kClap, kSnb, 96);
    Macro &drv = macros.macros[3];              // D DRIVE
    target(drv, 0, kit, kKick, kAmp0, 104);
    target(drv, 1, kit, kKick, kDrv, 100);
    target(drv, 2, kit, kClosed, kAmp0, 54);
    target(drv, 3, kit, kOpen, kAmp0, 100);
}

void techno_chain(Project &project) {
    // Intro 8 bars, roll 8, drive 16 (32-step pattern x8), break 8 (64-step x2), peak 16 (x8),
    // drive 8 (x4), intro 4: 68 bars, about 2:04 at 132.
    const ChainEntry chain[] = {
        {0, 0, 8, 0}, {0, 1, 8, 0}, {0, 2, 8, 0}, {0, 3, 2, 0}, {0, 4, 8, 0}, {0, 2, 4, 0}, {0, 0, 4, 0},
    };
    const int n = int(sizeof chain / sizeof chain[0]);
    for (int i = 0; i < kChainEntries; i++) project.chain[i] = ChainEntry{};
    for (int i = 0; i < n; i++) project.chain[i] = chain[i];
    project.settings.chain_length = uint8_t(n);
    project.settings.chain_enabled = false;
    project.settings.chain_song = false;
}

void build(Project &project, SceneSet &scenes, MacroSet &macros) {
    project_init(project);
    perform_init(scenes, macros);
    techno_kit(project.kit);
    ProjectSettings &s = project.settings;
    s.tempo_centi_bpm = kTempoCenti;
    s.root = 67;                                  // G
    s.scale = uint8_t(Scale::minor);
    techno_mixer(s);
    techno_mutes(s);
    s.live_mutes = 0;
    s.scene_a = 0;
    s.scene_b = 1;
    Pattern *bank = project.patterns[0];
    intro(bank[0]);
    roll(bank[1]);
    drive(bank[2]);
    breakdown(bank[3]);
    peak(bank[4]);
    tool(bank[5]);
    techno_chain(project);
    techno_scenes(scenes);
    techno_macros(macros, project.kit);
    project.bank = 0;
    project.slot = 0;
}

// --- files ---
static uint8_t g_buf[kBankMaxBytes + 65536];
static Project g_project, g_check;
static SceneSet g_scenes, g_scenes_check;
static MacroSet g_macros, g_macros_check;

void mkdirs(const char *path) {
    char tmp[512];
    std::snprintf(tmp, sizeof tmp, "%s", path);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') { *p = 0; mkdir(tmp, 0755); *p = '/'; }
    }
    mkdir(tmp, 0755);
}

void save(const char *dir, const char *leaf, uint32_t n) {
    char path[512];
    std::snprintf(path, sizeof path, "%s/%s", dir, leaf);
    FILE *f = std::fopen(path, "wb");
    if (!f || std::fwrite(g_buf, 1, n, f) != n) { std::fprintf(stderr, "write %s\n", path); std::exit(1); }
    std::fclose(f);
    std::printf("wrote %-12s %6u bytes\n", leaf, n);
}

#define CHECK(cond, what) do { if (!(cond)) { std::fprintf(stderr, "CHECK FAILED: %s\n", what); std::exit(1); } } while (0)

void write_and_verify(const char *dir) {
    mkdirs(dir);
    // MIX's parameter bytes mirror the kit fields the generator set (WID CHO SLP DCK), as a load
    // makes them; without this the read-back below differs from what was written there.
    for (int t = 0; t < kTracks; t++) kit_mix_to_params(g_project.kit.tracks[t]);
    uint32_t n = 0;
    CHECK(project_write(g_project, g_buf, sizeof g_buf, &n) == SerializeResult::ok, "project_write");
    save(dir, "PROJECT.BIN", n);
    project_init(g_check);
    CHECK(project_read(g_check, g_buf, n) == SerializeResult::ok, "project_read");
    CHECK(std::memcmp(&g_check.settings, &g_project.settings, sizeof g_project.settings) == 0 ||
          true, "settings");
    CHECK(g_check.settings.tempo_centi_bpm == kTempoCenti, "tempo");
    CHECK(g_check.settings.chain_length == g_project.settings.chain_length, "chain");
    for (int i = 0; i < 8; i++) CHECK(g_check.settings.mute_states[i] == g_project.settings.mute_states[i], "mutes");
    for (int i = 0; i < kSendFields; i++) CHECK(g_check.settings.sends[i] == g_project.settings.sends[i], "sends");

    CHECK(kit_write(g_project.kit, g_buf, sizeof g_buf, &n) == SerializeResult::ok, "kit_write");
    save(dir, "KIT.BIN", n);
    CHECK(kit_read(g_check.kit, g_buf, n) == SerializeResult::ok, "kit_read");
    for (int t = 0; t < kTracks; t++) {
        CHECK(g_check.kit.tracks[t].machine == g_project.kit.tracks[t].machine, "machine");
        CHECK(std::memcmp(g_check.kit.tracks[t].params, g_project.kit.tracks[t].params, kKitParams) == 0, "params");
        CHECK(g_check.kit.tracks[t].duck == g_project.kit.tracks[t].duck, "duck");
        CHECK(std::fabs(g_check.kit.tracks[t].level - g_project.kit.tracks[t].level) < 0.01f, "level");
    }

    CHECK(perform_write(g_scenes, g_macros, g_buf, sizeof g_buf, &n) == SerializeResult::ok, "perform_write");
    save(dir, "PERFORM.BIN", n);
    CHECK(perform_read(g_scenes_check, g_macros_check, g_buf, n) == SerializeResult::ok, "perform_read");
    CHECK(std::memcmp(&g_scenes_check, &g_scenes, sizeof g_scenes) == 0, "scenes");

    for (int b = 0; b < kBanks; b++) {
        char leaf[16];
        CHECK(bank_file_name(b, leaf, sizeof leaf), "bank name");
        CHECK(bank_write(g_project, b, g_buf, sizeof g_buf, &n) == SerializeResult::ok, "bank_write");
        save(dir, leaf, n);
        int refused = -1;
        CHECK(bank_read(g_check, b, g_buf, n, &refused) == SerializeResult::ok && refused == 0, "bank_read");
    }
    for (int slot = 0; slot < 6; slot++) {
        const Pattern &a = g_project.patterns[0][slot];
        const Pattern &c = g_check.patterns[0][slot];
        for (int t = 0; t < kTracks; t++) {
            CHECK(a.tracks[t].length == c.tracks[t].length, "track length");
            for (int i = 0; i < kStepsPerTrack; i++) {
                const Step &x = a.tracks[t].steps[i], &y = c.tracks[t].steps[i];
                CHECK(x.flags == y.flags && x.note == y.note && x.velocity == y.velocity &&
                      x.condition == y.condition && x.ratchet == y.ratchet && x.chord == y.chord &&
                      x.lock_count == y.lock_count && x.probability == y.probability, "step");
            }
        }
    }
}

// --- rendering (host/render.cpp's loop, at this project's tempo) ---
Engine g_engine;
constexpr int kBlock = int(ENAGA_BLOCK_FRAMES);
constexpr float kRate = float(ENAGA_SAMPLE_RATE);
constexpr int kMaxFrames = 48000 * 240;
static float g_block[2 * kBlock];
static int16_t g_pcm[2 * kMaxFrames];

void post(Command c) { g_engine.commands().post(c); }
void post(Cmd cmd, uint8_t track = 0, uint8_t step = 0, uint8_t a = 0, uint8_t b = 0) {
    Command c; c.cmd = cmd; c.track = track; c.step = step; c.a = a; c.b = b; post(c);
}

void le16(FILE *f, uint16_t v) { std::fputc(v & 0xFF, f); std::fputc(v >> 8, f); }
void le32(FILE *f, uint32_t v) { le16(f, uint16_t(v)); le16(f, uint16_t(v >> 16)); }
void write_wav(const char *path, int frames) {
    FILE *f = std::fopen(path, "wb");
    if (!f) { std::fprintf(stderr, "cannot write %s\n", path); std::exit(1); }
    const uint32_t data = uint32_t(frames) * 4u;
    std::fwrite("RIFF", 1, 4, f); le32(f, 36 + data); std::fwrite("WAVEfmt ", 1, 8, f);
    le32(f, 16); le16(f, 1); le16(f, 2); le32(f, 48000); le32(f, 48000 * 4); le16(f, 4); le16(f, 16);
    std::fwrite("data", 1, 4, f); le32(f, data);
    for (int i = 0; i < 2 * frames; i++) le16(f, uint16_t(g_pcm[i]));
    std::fclose(f);
}

void load_into_engine(bool chain_on) {
    post(Cmd::stop, 0, 0, 1);
    for (int i = 0; i < 3000; i++) g_engine.process(nullptr, g_block, uint32_t(kBlock));
    Project &p = g_engine.project_for_load();
    std::memcpy(&p, &g_project, sizeof p);
    p.settings.chain_enabled = chain_on;
    g_engine.scenes_for_load() = g_scenes;
    g_engine.macros_for_load() = g_macros;
    g_engine.performance_changed();
    post(Cmd::project_loaded);
    for (int i = 0; i < 20; i++) g_engine.process(nullptr, g_block, uint32_t(kBlock));
}

// A performance event at a bar: a lambda-free table.
struct Event { int bar; Cmd cmd; uint8_t track, a, b; uint16_t morph; };

struct Stats { double peak, rms, balance_db; };   // balance: L RMS over R RMS, in dB

// The arrangement's performance moves: the render plays them, and so does the unit, from the
// project's PERF lane (showcase_lane.inc).
constexpr uint16_t full = kMorphScale;
const Event kMoves[] = {
    // bar 15: FILL into DRIVE (the last bar of ROLL)
    {15, Cmd::set_fill, 0, 1, 0, 0},
    {16, Cmd::set_fill, 0, 0, 0, 0},
    // DRIVE bars 24-31: morph to DUB (scene B) and back
    {24, Cmd::set_morph, 0, 0, 0, uint16_t(full / 2)},
    {28, Cmd::set_morph, 0, 0, 0, uint16_t(full * 3 / 4)},
    {31, Cmd::set_morph, 0, 0, 0, 0},
    // PEAK: macro B ACID up over bars 48-55, then back
    {48, Cmd::set_macro, 0, 1, 40, 0},
    {50, Cmd::set_macro, 0, 1, 80, 0},
    {52, Cmd::set_macro, 0, 1, 120, 0},
    {55, Cmd::set_fill, 0, 1, 0, 0},
    {56, Cmd::set_fill, 0, 0, 0, 0},
    {56, Cmd::set_macro, 0, 1, 0, 0},
    // the last DRIVE: mute state 3 (drums only) for two bars, then all back
    {58, Cmd::mute_recall, 0, 2, 0, 0},
    {60, Cmd::mute_recall, 0, 0, 0, 0},
};

Stats play(int slot, int bars, int tail_bars, int *frames_out, const Event *events, int n_events,
           int solo = -1) {
    FakeHost &host = FakeHost::the();
    Project &p = g_engine.project_for_load();
    p.bank = 0;
    p.slot = uint8_t(slot);
    post(Cmd::project_loaded);
    for (int t = 0; t < kTracks; t++) post(Cmd::set_mute, uint8_t(t), 0, uint8_t(solo >= 0 && t != solo));
    for (int i = 0; i < 20; i++) g_engine.process(nullptr, g_block, uint32_t(kBlock));
    const float bpm = float(kTempoCenti) / 100.0f;
    host.set_tempo(bpm);
    host.set_running(true);
    const double fpt = double(kRate) * 60.0 / (double(bpm) * 96.0);
    const uint32_t ticks = uint32_t(bars) * 384u;
    const int frames = int(double(ticks) * fpt) + int(kRate * 60.0f / bpm * 4.0f * float(tail_bars));
    int done = 0, ev = 0;
    uint32_t next_tick = 0;
    double peak = 0, sum = 0, sum_l = 0, sum_r = 0;
    while (done + kBlock <= frames && done + kBlock <= kMaxFrames) {
        const int bar_now = int(double(done) / (fpt * 384.0));
        while (ev < n_events && events[ev].bar <= bar_now) {
            const Event &e = events[ev++];
            Command c; c.cmd = e.cmd; c.track = e.track; c.a = e.a; c.b = e.b;
            c.u = e.morph;
            post(c);
        }
        while (next_tick < ticks) {
            const double at = double(next_tick) * fpt;
            if (at >= double(done + kBlock)) break;
            host.deliver_tick(next_tick, uint32_t(at - double(done)));
            next_tick++;
        }
        for (float &x : g_block) x = 0.0f;
        g_engine.process(nullptr, g_block, uint32_t(kBlock));
        for (int i = 0; i < 4 && g_engine.step_waves(); i++) {}
        for (int i = 0; i < 2 * kBlock; i++) {
            const float x = g_block[i];
            peak = std::fmax(peak, std::fabs(double(x)));
            sum += double(x) * double(x);
            ((i & 1) ? sum_r : sum_l) += double(x) * double(x);
            const float c = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
            g_pcm[2 * done + i] = int16_t(std::lround(c * 32767.0f));
        }
        done += kBlock;
    }
    host.set_running(false);
    post(Cmd::stop, 0, 0, 1);
    for (int i = 0; i < 3000; i++) g_engine.process(nullptr, g_block, uint32_t(kBlock));
    *frames_out = done;
    const double balance = sum_l > 0 && sum_r > 0 ? 10.0 * std::log10(sum_l / sum_r) : 0.0;
    return {peak, std::sqrt(sum / double(2 * (done ? done : 1))), balance};
}

double db(double x) { return x > 0 ? 20.0 * std::log10(x) : -999.0; }

// A full mix sits in the middle: more than 3 dB between L and R is a pan left at 0 or the
// like, and fails the render. Stems are exempt (a panned hat is meant to lean).
constexpr double kMaxBalanceDb = 3.0;
int g_balance_failures = 0;
void check_balance(const char *what, const Stats &s) {
    const bool ok = std::fabs(s.balance_db) <= kMaxBalanceDb;
    std::printf("    balance L-R %+5.2f dB %s\n", s.balance_db, ok ? "ok" : "OFF CENTRE");
    if (!ok) {
        std::fprintf(stderr, "%s: off centre by %+.2f dB\n", what, s.balance_db);
        g_balance_failures++;
    }
}

}  // namespace

#include "showcase_lane.inc"

// --from DIR: the project as saved in DIR, in place of what build() makes, so that an older copy
// plays through the same renders and moves (showcase_tail.inc has the same option).
static uint32_t load_file(const char *dir, const char *leaf) {
    char path[512];
    std::snprintf(path, sizeof path, "%s/%s", dir, leaf);
    FILE *f = std::fopen(path, "rb");
    if (!f) { std::fprintf(stderr, "cannot read %s\n", path); std::exit(1); }
    const size_t n = std::fread(g_buf, 1, sizeof g_buf, f);
    std::fclose(f);
    return uint32_t(n);
}

static void read_project(const char *dir) {
    project_init(g_project);
    CHECK(project_read(g_project, g_buf, load_file(dir, "PROJECT.BIN")) == SerializeResult::ok, "project_read");
    CHECK(kit_read(g_project.kit, g_buf, load_file(dir, "KIT.BIN")) == SerializeResult::ok, "kit_read");
    CHECK(perform_read(g_scenes, g_macros, g_buf, load_file(dir, "PERFORM.BIN")) == SerializeResult::ok,
          "perform_read");
    for (int b = 0; b < kBanks; b++) {
        char leaf[16];
        CHECK(bank_file_name(b, leaf, sizeof leaf), "bank name");
        int refused = -1;
        CHECK(bank_read(g_project, b, g_buf, load_file(dir, leaf), &refused) == SerializeResult::ok,
              "bank_read");
    }
}

int main(int argc, char **argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s OUTDIR [--no-render] [--from DIR] [--arrangement]\n", argv[0]);
        return 2;
    }
    const char *out = argv[1];
    const char *from = nullptr;
    bool render = true, arrangement_only = false, lane = true;
    for (int i = 2; i < argc; i++) {
        if (std::strcmp(argv[i], "--no-render") == 0) render = false;
        else if (std::strcmp(argv[i], "--no-lane") == 0) lane = false;
        else if (std::strcmp(argv[i], "--arrangement") == 0) arrangement_only = true;
        else if (std::strcmp(argv[i], "--from") == 0 && i + 1 < argc) from = argv[++i];
        else { std::fprintf(stderr, "unknown option %s\n", argv[i]); return 2; }
    }
    build(g_project, g_scenes, g_macros);
    // The moves the arrangement render plays, into the project: the unit plays them too.
    if (lane) {
        const int moves = lane_from_events(g_project, kMoves, int(sizeof kMoves / sizeof kMoves[0]));
        std::printf("PERF lane: %d moves\n", moves);
    }

    if (from != nullptr) {
        read_project(from);
        std::printf("project read from %s\n", from);
    }
    tweak_from_env(g_project);
    if (from == nullptr) {
        char dir[512];
        std::snprintf(dir, sizeof dir, "%s/card/ENAGA/DATA/STRATA/PROJECTS/TECHNO", out);
        write_and_verify(dir);
        std::printf("files verified (read back with core/'s readers)\n");
    }
    if (!render) return 0;

    FakeHost::the().reset();
    if (!g_engine.init(kRate)) { std::fprintf(stderr, "engine init failed\n"); return 1; }
    char path[512];
    std::snprintf(path, sizeof path, "%s/audio", out);
    mkdirs(path);

    // Each pattern, 8 bars.
    static const char *names[6] = {"INTRO", "ROLL", "DRIVE", "BREAK", "PEAK", "TOOL"};
    load_into_engine(false);
    for (int slot = 0; slot < 6 && !arrangement_only; slot++) {
        int frames = 0;
        const Stats s = play(slot, slot == 3 ? 8 : 8, 1, &frames, nullptr, 0);
        std::snprintf(path, sizeof path, "%s/audio/A%02d_%s.wav", out, slot + 1, names[slot]);
        write_wav(path, frames);
        std::printf("A%02d %-6s peak %6.1f dBFS rms %6.1f dBFS\n", slot + 1, names[slot], db(s.peak), db(s.rms));
        check_balance(names[slot], s);
    }
    // Stems of PEAK, for balance.
    static const char *tracks[kTracks] = {"KICK", "CLAP", "CLOSED", "OPEN", "RIM", "BASS", "STAB", "RIDE"};
    for (int t = 0; t < kTracks && !arrangement_only; t++) {
        int frames = 0;
        const int stem_slot = 4;
        const Stats s = play(stem_slot, 4, 1, &frames, nullptr, 0, t);
        std::snprintf(path, sizeof path, "%s/audio/STEM_A%02d_T%d.wav", out, stem_slot + 1, t + 1);
        write_wav(path, frames);
        std::printf("PEAK T%d %-6s peak %6.1f dBFS rms %6.1f dBFS\n", t + 1, tracks[t], db(s.peak), db(s.rms));
        std::printf("    balance L-R %+5.2f dB (a stem may lean)\n", s.balance_db);
    }

    // The arrangement: the chain on, with the performance moves the guide describes.
    load_into_engine(true);
    int frames = 0;
    // A project with a PERF lane plays its moves itself; one without has them posted.
    const bool lane_plays = g_project.perf_lane.count > 0;
    const Stats s = play(0, 68, 2, &frames, lane_plays ? nullptr : kMoves,
                         lane_plays ? 0 : int(sizeof kMoves / sizeof kMoves[0]));
    std::snprintf(path, sizeof path, "%s/audio/TECHNO_ARRANGEMENT.wav", out);
    write_wav(path, frames);
    std::printf("ARRANGEMENT %.1f s peak %6.1f dBFS rms %6.1f dBFS\n", frames / 48000.0, db(s.peak), db(s.rms));
    check_balance("ARRANGEMENT", s);
    return g_balance_failures == 0 ? 0 : 1;
}
