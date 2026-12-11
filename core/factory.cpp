// The factory content. core/factory.hpp says what it is and why it lives here.
//
// Every sound choice below is made from the references in docs/SOUND.md and the knob mappings
// in dsp/*.cpp, without anyone having listened -- docs/archive/UNIT_CHECKLIST_2026-11-22.md,
// "Factory content: audition list", has what to audition.
// Where a value is derived (a frequency, a time) the comment gives the arithmetic so it can be
// checked against the mapping rather than taken on trust.
#include "factory.hpp"

#include "chord.hpp"
#include "scale.hpp"
#include "sounds.hpp"
#include "timing.hpp"

#include <initializer_list>

namespace strata {

namespace {

// --- parameter slots ------------------------------------------------------
//
// Named per page so a value reads as what it is. The machines own SRC and AMP and give the four
// slots their own names (dsp/*.cpp, `param_name`); the chain owns FLTR and FX for every machine.

constexpr int kSrc0 = kFactorySrc + 0, kSrc1 = kFactorySrc + 1, kSrc2 = kFactorySrc + 2,
              kSrc3 = kFactorySrc + 3;
constexpr int kAmp0 = kFactoryAmp + 0, kAmp1 = kFactoryAmp + 1, kAmp2 = kFactoryAmp + 2,
              kAmp3 = kFactoryAmp + 3;
constexpr int kDrv = kFactoryFltr + 0, kCut = kFactoryFltr + 1, kRes = kFactoryFltr + 2,
              kMod = kFactoryFltr + 3;
constexpr int kAtk = kFactoryAsr + 0, kSus = kFactoryAsr + 1, kRel = kFactoryAsr + 2;
constexpr int kLof = kFactoryFx + 0, kPan = kFactoryFx + 1, kSna = kFactoryFx + 2,
              kSnb = kFactoryFx + 3;

// The tracks of the default kit, by role: the drums on 1-4, the music on 5-8. Both hats share
// track 3 (2026-11-30, the review of 2026-11-29: five of eight tracks were drums), the rim moved
// up to 4, and 5 is the acid line, which until then was the bass track's in PEAK.
enum Track : int { kKick = 0, kClap, kHats, kPerc, kAcid, kBass, kChord, kLoop };

// The key: C minor, as it always was. Notes below are written in it.
constexpr uint8_t kRootPc = 0;                    // C, as the pattern's pitch class
constexpr uint8_t kRootNote = 60;                 // and the project's, in an octave
constexpr uint8_t G1 = 31, Ab1 = 32, C2 = 36, Eb2 = 39, G2 = 43, Ab2 = 44, C3 = 48,
                  Eb3 = 51, G3 = 55, Ab3 = 56, Bb3 = 58, C4 = 60, G4 = 67, C5 = 72;

// SAMPLE's placeholder loop (app/engine.cpp, build_placeholder_sample) is eight blips a fourth
// apart from 220 Hz: A3 D4 G4 C5 F5 Bb5 Eb6 Ab6, and note 60 + k plays slice k. Slice 0 (A) is
// the one that is not in C minor, so the factory patterns never ask for it.
constexpr uint8_t kSliceD4 = 61, kSliceG4 = 62, kSliceC5 = 63, kSliceF5 = 64, kSliceBb5 = 65,
                  kSliceEb6 = 66;
constexpr uint8_t Eb4 = 63;   // the acid line's top, which is the same note as kSliceC5's 63

// ACID's sound: VA MONO's SOUNDS entry 1 (core/sounds.cpp; tests/test_factory.cpp pins the name).
constexpr int kAcidPreset = 1;

void set(KitTrack &track, const uint8_t (&src)[4], const uint8_t (&amp)[4]) {
    for (int i = 0; i < 4; i++) {
        track.params[kFactorySrc + i] = src[i];
        track.params[kFactoryAmp + i] = amp[i];
    }
}

// The VAs' OSC page: WAV OS2 SUB DRV (dsp/va.cpp).
void set_osc(KitTrack &track, const uint8_t (&osc)[4]) {
    for (int i = 0; i < 4; i++) track.params[kFactoryOsc + i] = osc[i];
}

// The page in the ASR slots: KICK's PNCH, SNARE's CLAP (dsp/kick.hpp, dsp/snare.hpp).
void set_asr(KitTrack &track, const uint8_t (&asr)[4]) {
    for (int i = 0; i < 4; i++) track.params[kFactoryAsr + i] = asr[i];
}

// --- the kit --------------------------------------------------------------

void factory_kit(Kit &kit) {
    // The machines first. kit_clear's are docs/SPEC.md's blank kit, two hats on 3 and 4; the
    // factory kit has both hats on 3, so the rim moves to 4 and the acid line takes 5.
    static constexpr MachineId kMachines[kTracks] = {
        MachineId::kick,    MachineId::snare,   MachineId::hat,     MachineId::perc,
        MachineId::va_mono, MachineId::va_mono, MachineId::va_poly, MachineId::sample,
    };
    for (int t = 0; t < kTracks; t++) kit.tracks[t].machine = uint8_t(kMachines[t]);

    // The chain's pages first, the same on every track: drive off, the filter OFF but parked
    // fully open with a little resonance (so turning MOD on is not a sudden muffle), lo-fi off,
    // centred, both sends closed. Filter and lo-fi off are also the cheap settings
    // (docs/BUDGET.md), and a closed send costs nothing.
    for (int t = 0; t < kTracks; t++) {
        KitTrack &k = kit.tracks[t];
        k.params[kDrv] = 0;
        k.params[kCut] = 127;
        k.params[kRes] = 20;
        k.params[kMod] = 0;
        k.params[kLof] = 0;
        k.params[kPan] = 64;
        k.params[kSna] = 0;
        k.params[kSnb] = 0;
        k.level = 1.0f;
    }

    // KICK: SOUNDS' TECHNO (core/sounds.cpp), the second review's pick (2026-11-30). Until then
    // the kit had the 909-ish kick (SOUNDS' 909), 11-25 dB short of library techno kicks in the
    // attack; TECHNO is the preset closest to them and one of the two that passed Roland's blind
    // tests as a sample. Its tail lands on G1 (49.1 Hz, TUN 68 with DRP's fall; engine review,
    // 2026-12-09), the fifth of C: the usual place for a kick in a minor key. Its fader is set
    // further down, by render.
    (void)sound_preset_apply(uint8_t(MachineId::kick), 0, kit.tracks[kKick].params);

    // CLAP: the SNARE machine in clap mode (CLP 64 = three bursts), mostly noise (SNP 100), the
    // bursts 2 + 38 * 28/127 = 10 ms apart, which is a 909 clap's spacing. TON 22 puts the noise
    // band at about 2-3 kHz, where a clap's smack is (at 64 it sat at 5-10 kHz and hissed); LVL
    // at the top makes up the 4 dB the narrower band takes. A short body, and a touch of reverb
    // so the backbeat has a room. Re-voiced 2026-11-29 as the techno claps were: all noise (SNP
    // 127, BDY 0) tuned down (TUN 40) so the noise reaches 1 kHz without the drum body's boom
    // (125-250 Hz stood 20 dB over the library's claps), the band at TON 36, and CLAP's HUM 50 so
    // the bursts are not a machine's even 10 ms.
    set(kit.tracks[kClap], {40, 127, 36, 64}, {54, 28, 0, 111});
    set_asr(kit.tracks[kClap], {0, 50, 0, 0});
    kit.tracks[kClap].params[kSnb] = 24;

    // HATS (dsp/hat.cpp, the 808 six squares), closed and open on one track. TON is the
    // band-pass: 150 Hz * 2^(6 * TON/127), so the knob's middle is 1.2 kHz -- a dull, clanky hat.
    // Re-voiced 2026-11-29: the squares' narrow band left the hats 15-30 dB thin from 500 Hz to
    // 2 kHz against the library's hats, so the band sits at TON 86 (about 2.8 kHz) with the noise
    // up (NOI 90). The kit is the CLOSED hat: DEC 22 is a 7 ms * 2^(7 * 0.17) = 16 ms time
    // constant. An open hat is a closed-hat step with the kOpenHat locks below (open_hat).
    set(kit.tracks[kHats], {64, 86, 90, 64}, {22, 64, 64, 77});
    kit.tracks[kHats].params[kPan] = 58;

    // PERC as a rimshot, dsp/perc.cpp's documented settings for one: high, short, inharmonic.
    // Into the delay: a dub rim is half the point of a delay on a techno kit. Tuned a little down
    // with a softer index (TUN 76, IDX 45, DEC 16), since its 2-16 kHz stood 10-20 dB over a
    // 707's rimshots and it had no knock (2026-11-29).
    set(kit.tracks[kPerc], {76, 48, 45, 20}, {16, 30, 10, 106});
    kit.tracks[kPerc].params[kPan] = 44;
    kit.tracks[kPerc].params[kSna] = 40;
    kit.tracks[kPerc].params[kSnb] = 20;

    // ACID (VA MONO, the track the hats freed): SOUNDS' ACID preset, the 303 move -- a raw saw
    // driven into the 24 dB filter at CUT 40 with the resonance up and a wide, held sweep; accent
    // and slide do the rest (core/sounds.cpp says how it was voiced). It plays PEAK's line, which
    // the bass track played until both hats shared a track, so PEAK has a bass under its acid.
    // Off to the right, where the open hat was, and a little into the delay: a dub-acid echo.
    (void)machine_defaults_apply(kit.tracks[kAcid].machine, kit.tracks[kAcid].params);
    kit.tracks[kAcid].params[kPan] = 76;
    kit.tracks[kAcid].params[kSna] = 36;

    // BASS (VA MONO). MOD 40 is the 24 dB low-pass; CUT 46 is 35 Hz * 2^(8.42 * 46/127) = 290 Hz
    // with some resonance (RES 56, about +8 dB of peak), and a short envelope (DEC 46: 94 ms)
    // sweeping about three octaves (ENV 72), so each note has a "wow" at its front. OSC: a saw
    // over the triangle sub (SUB 90) and a little drive (DRV 24) for the weight. Dry and centred: the bass is the one part
    // that must stay mono. LVL at the top; the faders are set below, with the rest of the mix.
    // Re-voiced 2026-11-29 against RY Oblivion's bass loops, which have 14 dB less at 31 Hz (the
    // kick's) and 20-40 dB more from 4 kHz up: TON 72 high-passes the sub's rumble under about 35
    // Hz (SUB 80, a little less), CUT 58, FDE 45 (the sweep's own 130 ms) and DRV 30 for the top.
    set(kit.tracks[kBass], {64, 40, 58, 56}, {46, 72, 18, 127});
    set_osc(kit.tracks[kBass], {0, 0, 80, 30});
    // DRF 30 (the ANLG page): the oscillator's slow wander, as ROLL's (2026-12-09).
    kit.tracks[kBass].params[kKitScnFirst] = 30;

    // CHORD (VA POLY): a dub stab. MOD 70 is the 12 dB low-pass, CUT 70 = 870 Hz, a short
    // decay (DEC 66: 15 ms * 2^(7.32 * 0.52) = 210 ms) with some envelope, and DET 28 to spread
    // the voices a little. Then it lives in the sends: a dotted-eighth ping-pong and the reverb,
    // which is the dub-techno chord.
    // Re-voiced 2026-11-29: the sub under every voice was mud and the top stopped short of 4 kHz
    // against the library's stabs; now no sub, CUT 78 (1 kHz), a little drive, TON 78 (52 Hz).
    set(kit.tracks[kChord], {64, 70, 78, 36}, {66, 56, 28, 93});
    set_osc(kit.tracks[kChord], {0, 0, 0, 30});   // a saw a voice
    // DRF 40: each voice drifts and has its own cutoff, a chord of six boards (STAB's, 2026-12-09).
    kit.tracks[kChord].params[kKitScnFirst] = 40;
    kit.tracks[kChord].params[kSna] = 72;
    kit.tracks[kChord].params[kSnb] = 64;

    // LOOP (SAMPLE). Eight slices of whatever is loaded -- the placeholder until a WAV is.
    // SLC must be 60, not 64: the slice count is 1 + knob * 16 / 128 in zones eight wide, so 64
    // asks for nine. ATK 0, a long DEC and forward one-shot: a slice's own transient is the
    // sound. Off to the right, with some delay so the blips answer the rim on the left.
    set(kit.tracks[kLoop], {64, 0, 127, 60}, {0, 110, 0, 100});

    // The faders, balanced by rendering each track of A01 alone (host/render.cpp, the sound
    // review of 2026-11-27). With every fader at 1.0 (BASS 1.25) the bass sat 9.5 dB and the
    // chord 7 dB under the kick while the hats were nearly as loud as it: a kick, hiss and
    // little between, only 14% of the mix's energy from 250 Hz to 4 kHz. Now the bass sits about
    // 6 dB under the kick and the chord about 3 under. 1.5 is as far as a fader turns (the
    // MIXER's ceiling), so the kick, clap and hats come down rather than the bass going further.
    // The TECHNO kick (2026-11-30) at 0.43: it is 7 dB louder than the 909 it replaced, soloed
    // on A01 (a long, driven body), and LVL feeds its drive, so the fader takes it down. A01's
    // kick now sits 2.4 LU over the 909's (-15.4 LUFS soloed against -17.8).
    kit.tracks[kKick].level = 0.43f;
    kit.tracks[kClap].level = 0.85f;
    kit.tracks[kHats].level = 0.7f;
    // ACID at 0.63 (-4 dB) put PEAK's line where it sat on the bass track (render, 2026-11-30:
    // -22.5 dBFS RMS soloed against -22.2), and A01's locked-shut murmur 3 dB under the bass.
    // SOUNDS' ACID came down 5.1 dB (LVL 94 -> 70) when the lists were matched to the factory
    // sounds (2026-11-30); the fader takes it back up so the line sits where it did.
    kit.tracks[kAcid].level = 1.14f;
    kit.tracks[kPerc].level = 1.2f;
    kit.tracks[kBass].level = 1.5f;
    kit.tracks[kChord].level = 1.25f;
    kit.tracks[kLoop].params[kPan] = 84;
    kit.tracks[kLoop].params[kSna] = 48;
    kit.tracks[kLoop].params[kSnb] = 32;

    // The two synth tracks have one filter (D8): their slots 4-7 are FDE TON SAT ACC (core/project.hpp).
    for (int t = 0; t < kTracks; t++) {
        if (machine_has_voice_filter(kit.tracks[t].machine)) {
            uint8_t *p = kit.tracks[t].params;
            p[kSlotFdec] = 0;
            p[kSlotTone] = kToneFlat;
            p[6] = 0;
            p[7] = 0;
        }
    }
    // ACID's sound, after the loop above has parked the synth slots: the preset writes its own.
    (void)sound_preset_apply(kit.tracks[kAcid].machine, kAcidPreset, kit.tracks[kAcid].params);
    kit.tracks[kBass].params[kSlotFdec] = 45;
    kit.tracks[kBass].params[kSlotTone] = 72;
    kit.tracks[kChord].params[kSlotTone] = 78;

    // WID (2026-11-29): the hats' and the rim's highs out of the middle, as the showcases have
    // them; the mono sum is unchanged (dsp/chain.hpp). Under 48, the first push on MIXER's WID
    // 1-4 still steps the hats to 48. The kick, bass, acid and chord stay where they were.
    kit.tracks[kHats].width = 40;
    kit.tracks[kPerc].width = 32;
    // MIX's parameter bytes are those fields (core/project.hpp, kit_mix_to_params).
    for (int t = 0; t < kTracks; t++) kit_mix_to_params(kit.tracks[t]);
}

// --- the sends and the master ---------------------------------------------

void factory_mixer(ProjectSettings &s) {
    // dsp/buses.hpp's SendField order. The delay: dotted 1/8 (the dub division), a little more
    // feedback than the struct default so a throw rings for a bar, a slightly darker tone,
    // ping-pong, full return, and some of it into the reverb. The reverb: 2 s, a little darker,
    // the 180 Hz input high-pass that keeps the kick out of it, full return.
    const uint8_t sends[kSendFieldsV1] = {kDefaultDelayDivision, 60, 56, 127, 127, 28, 58, 72, 61, 127};
    for (int i = 0; i < kSendFieldsV1; i++) s.sends[i] = sends[i];
    // The ambient modes stay classic, with their knobs where a fresh project has them.
    const ProjectSettings defaults;
    for (int i = kSendFieldsV1; i < kSendFields; i++) s.sends[i] = defaults.sends[i];
    // The master as ProjectSettings{} has it (flat DJ filter, gentle glue, the limiter, unity),
    // with the 2026-11-29 stages turned up as the showcase projects have them. Set by rendering
    // A01-A05 and the chain before and after (tools/showcases): PSH +1.9 dB into the soft clip,
    // which drives it 1.5 dB more (CLP 16) with its ceiling at full scale, the lows in mono under
    // 85 Hz (MNO 60), and the drum bus (the KICK, SNARE, HAT and PERC tracks) driven a little,
    // glued under the kick and its tail lifted a little (OTT): LOUD 40 (core/loud.hpp), A01 at
    // -12.3 LUFS. Each stage costs a fraction of a point (docs/BUDGET.md).
    s.master[kFactoryPush] = 20;
    s.master[kFactoryClip] = 16;
    s.master[kFactoryMonoLow] = 60;
    s.master[kFactoryDrumDrive] = 24;
    s.master[kFactoryDrumGlue] = 40;
    s.master[kFactoryDrumOtt] = 20;
}

// --- patterns -------------------------------------------------------------

Step &trig(Pattern &p, int track, int step, uint8_t note, uint8_t velocity) {
    Step &s = p.tracks[track].steps[step];
    s.flags = kStepTrig;
    s.note = note;
    s.velocity = velocity;
    s.length = 8;    // one step
    return s;
}

// An open hat: a step on the hats track with the open hat's sound locked over the closed one in
// the kit, as the two hat tracks had them before they shared one (2026-11-30). DEC 60 is a
// 7 ms * 2^(7 * 0.47) = 68 ms time constant, NOI 70 a little less noise, LVL 73, and a touch of
// reverb (SNB 16) for the tail.
//
// The closed hat after it cuts it, as track 3 cut track 4: a lock lasts until the track's next
// step that fires, and HAT's decay is one shape for both of its voices (dsp/hat.cpp, prepare), so
// the next closed hit takes the ringing open one down at the closed hat's DEC, a 16 ms time
// constant -- the 909's shared hat envelope. tests/test_factory.cpp measures the cut.
constexpr uint8_t kOpenDec = 60;
Step &open_hat(Pattern &p, int step, uint8_t velocity, uint8_t dec = kOpenDec) {
    Step &s = trig(p, kHats, step, C4, velocity);
    pattern_set_lock(p, kHats, step, uint8_t(kAmp0), dec);
    pattern_set_lock(p, kHats, step, uint8_t(kSrc2), 70);
    pattern_set_lock(p, kHats, step, uint8_t(kAmp3), 73);
    pattern_set_lock(p, kHats, step, uint8_t(kSnb), 16);
    return s;
}

// The parts every pattern starts from: 16 steps everywhere, the key, a seed of its own.
void begin(Pattern &p, uint32_t seed, uint8_t swing) {
    pattern_init(p);
    p.root = kRootPc;
    p.scale = uint8_t(Scale::minor);
    p.seed = seed;
    p.master_length = 16;
    p.swing = swing;
    for (int t = 0; t < kTracks; t++) {
        p.tracks[t].length = 16;
        p.tracks[t].speed = uint8_t(Speed::x1);
    }
}

void four_on_the_floor(Pattern &p, uint8_t velocity) {
    for (int b = 0; b < 4; b++) trig(p, kKick, b * 4, C4, velocity);
    // Techno lives on the downbeat.
    Step &one = p.tracks[kKick].steps[0];
    one.flags |= kStepAccent;
    one.velocity = 127;
}

// Closed hats on every 16th the open hat does not take, with the beat louder than the
// in-betweens; open hats on the offbeat 8ths, each cut by the closed hat after it.
void offbeat_hats(Pattern &p, uint8_t on_beat, uint8_t between, uint8_t open) {
    for (int i = 0; i < 16; i++) {
        if ((i & 3) == 2) {
            open_hat(p, i, open);
        } else {
            trig(p, kHats, i, C4, (i & 3) == 0 ? on_beat : between);
        }
    }
}

// A01 GROOVE: the beat a fresh project plays. Four on the floor, a backbeat clap, 16th hats
// with offbeat opens, a rolling offbeat bass with one slide, a murmur of acid, a syncopated dub
// stab, a rim and a few blips. Slight swing, so the 16ths breathe.
void groove(Pattern &p) {
    begin(p, 0x5713A7Au, 54);
    four_on_the_floor(p, 112);
    // The third kick shorter: a lock, the feature that is STRATA's edge.
    pattern_set_lock(p, kKick, 8, uint8_t(kAmp0), 60);

    trig(p, kClap, 4, C4, 100);
    trig(p, kClap, 12, C4, 104);

    offbeat_hats(p, 72, 50, 96);

    trig(p, kPerc, 3, C4, 90);
    trig(p, kPerc, 11, C4, 84);
    trig(p, kPerc, 15, C4, 70).probability = 50;

    trig(p, kBass, 2, C2, 108).flags |= kStepAccent;
    trig(p, kBass, 3, C2, 70);
    trig(p, kBass, 6, C2, 100);
    trig(p, kBass, 10, C2, 100);
    trig(p, kBass, 11, Eb2, 86).flags |= kStepSlide;
    trig(p, kBass, 14, C2, 108).flags |= kStepAccent;

    // Four notes, so VA POLY's allocator is exercised past a triad every time this plays.
    Step &stab1 = trig(p, kChord, 3, C4, 88);
    stab1.chord = chord_pack(ChordType::min7, 0);
    stab1.length = 6;                                   // half a step: a stab
    Step &stab2 = trig(p, kChord, 10, C4, 78);
    stab2.chord = chord_pack(ChordType::min7, 0);
    stab2.length = 6;

    // A murmur of the acid line PEAK plays, between the bass notes: four notes with the filter
    // kept nearly shut by a lock (CUT 28, about 170 Hz), so it sits under the groove until a
    // turn of CUT, the ACID macro or PEAK opens it.
    const struct { int step; uint8_t note; uint8_t flags; } murmur[] = {
        {5, C3, 0}, {7, Eb3, kStepAccent}, {9, C3, 0}, {15, G3, kStepSlide},
    };
    for (const auto &n : murmur) {
        Step &s = trig(p, kAcid, n.step, n.note, (n.flags & kStepAccent) ? 100 : 80);
        s.flags |= n.flags;
        pattern_set_lock(p, kAcid, n.step, uint8_t(kSrc2), 28);
    }

    trig(p, kLoop, 1, kSliceG4, 80);
    trig(p, kLoop, 9, kSliceC5, 72);
    trig(p, kLoop, 13, kSliceD4, 76).probability = 50;
}

// A02 GROOVE+: the same beat, developing. Trig conditions (a kick pickup every fourth bar, a
// hat roll into every bar, a clap on FILL), a perc line on 12 steps against the 16 -- polymeter,
// so it lands somewhere new each bar for three bars -- with locked pitches, a second chord, and
// blips on a 7-step loop.
void groove_plus(Pattern &p) {
    groove(p);
    p.seed = 0x6A0B1E5u;

    Step &pickup = trig(p, kKick, 14, C4, 84);
    pickup.condition = condition_pack_a_b(4, 4);

    trig(p, kClap, 15, C4, 76).condition = condition_pack(Condition::FILL);

    // A hat roll into the next bar. Every bar, not on a condition: the ratchet sits on a hit
    // offbeat_hats already placed, so a 2:2 condition here would drop that hit on the other bars.
    Step &roll = p.tracks[kHats].steps[15];
    roll.ratchet = ratchet_pack(3, RatchetRamp::up);

    // Perc: 12 steps, pitched by locks into a three-note figure.
    for (int i = 0; i < 16; i++) p.tracks[kPerc].steps[i] = Step{};
    p.tracks[kPerc].length = 12;
    trig(p, kPerc, 3, C4, 90);
    trig(p, kPerc, 7, C4, 76);
    trig(p, kPerc, 10, C4, 84);
    pattern_set_lock(p, kPerc, 7, uint8_t(kSrc0), 99);     // TUN is ~0.5 st a step: a fifth up
    pattern_set_lock(p, kPerc, 10, uint8_t(kSrc0), 109);   // and an octave up

    // The bass grows a note and moves to the fifth at the end of the bar.
    trig(p, kBass, 7, C2, 64);
    Step &fifth = p.tracks[kBass].steps[14];
    fifth.note = G2;
    fifth.flags |= kStepSlide;                          // keeps A01's accent

    // Cm7 then Abmaj7: i to VI, the most-used move in minor-key techno. Ab C Eb G is inside
    // C minor, so the fold leaves it alone.
    Step &second = p.tracks[kChord].steps[10];
    second.note = Ab3;
    second.chord = chord_pack(ChordType::maj7, 0);

    for (int i = 0; i < 16; i++) p.tracks[kLoop].steps[i] = Step{};
    p.tracks[kLoop].length = 7;
    trig(p, kLoop, 1, kSliceG4, 80);
    trig(p, kLoop, 4, kSliceBb5, 64);
    trig(p, kLoop, 5, kSliceC5, 72).probability = 70;
}

// A03 BREAK: kick and bass out, the chord in long dub tails. Locks open the chord's decay and
// both sends on its two hits; the perc ticks on 16ths at 35% probability over 12 steps, the
// blips run 7 steps, so the breakdown never repeats exactly.
void breakdown(Pattern &p) {
    begin(p, 0x0B4EA4Du, 54);

    trig(p, kClap, 12, C4, 92);
    pattern_set_lock(p, kClap, 12, uint8_t(kSnb), 72);

    // Closed hats on the offbeats and an open one on the last, which rings into the next bar.
    for (int b = 0; b < 3; b++) trig(p, kHats, b * 4 + 2, C4, 56);
    open_hat(p, 14, 80);

    p.tracks[kPerc].length = 12;
    for (int i = 0; i < 12; i++) {
        Step &s = trig(p, kPerc, i, C5, i == 0 ? 72 : 44);
        s.probability = i == 0 ? 100 : 35;
    }

    const uint8_t roots[2] = {C4, Ab3};
    const ChordType types[2] = {ChordType::min7, ChordType::maj7};
    for (int i = 0; i < 2; i++) {
        const int step = i * 8;
        // Velocity 40 and the sends a little down (2026-11-30): with the chord at 84 BREAK was
        // the loudest pattern, 1.9 LU over PEAK (host/render.cpp, BS.1770). With them, the clap's
        // reverb and the perc ticks a little down, it is 2.0 LU under: a breakdown, not a peak.
        Step &s = trig(p, kChord, step, roots[i], 40);
        s.chord = chord_pack(types[i], 0);
        s.length = 10;                                       // two steps
        pattern_set_lock(p, kChord, step, uint8_t(kAmp0), 96);    // DEC: about 0.7 s
        pattern_set_lock(p, kChord, step, uint8_t(kSna), 92);
        pattern_set_lock(p, kChord, step, uint8_t(kSnb), 88);
    }

    p.tracks[kLoop].length = 7;
    trig(p, kLoop, 0, kSliceG4, 70);
    trig(p, kLoop, 3, kSliceBb5, 58);
    trig(p, kLoop, 5, kSliceEb6, 52).probability = 60;
}

// A04 PEAK: everything up. Straighter swing, hats on every 16th with ratchets, an offbeat bass
// under an acid line on 16ths with slides and accents, the rave stab (5TH OCT, three voices),
// and FILL rolls on the kick and clap.
void peak(Pattern &p) {
    begin(p, 0x9EA4C0Du, 52);
    four_on_the_floor(p, 118);
    Step &kick_roll = trig(p, kKick, 15, C4, 90);
    kick_roll.ratchet = ratchet_pack(4, RatchetRamp::up);
    kick_roll.condition = condition_pack(Condition::FILL);

    trig(p, kClap, 4, C4, 104);
    trig(p, kClap, 12, C4, 108);
    for (int i = 13; i < 16; i++) {
        Step &s = trig(p, kClap, i, C4, 70);
        s.ratchet = ratchet_pack(2, RatchetRamp::up);
        s.condition = condition_pack(Condition::FILL);
    }

    offbeat_hats(p, 84, 60, 100);
    for (int step : {7, 15}) {
        Step &s = p.tracks[kHats].steps[step];
        s.ratchet = ratchet_pack(2, RatchetRamp::down);
    }

    trig(p, kPerc, 3, C4, 90);
    trig(p, kPerc, 6, G4, 80);
    trig(p, kPerc, 11, C4, 86);
    trig(p, kPerc, 14, C5, 76);

    // The bass on the offbeat 8ths, the oldest techno bass there is, under the acid line.
    for (int b = 0; b < 4; b++) trig(p, kBass, b * 4 + 2, C2, b == 0 ? 112 : 100);

    // The acid line, on its own track. Off the kick's steps except the turnaround; octave jumps,
    // slides into the jumps, accents on the high notes. Every note is in C minor, and an octave
    // above where the bass track played it: ACID is voiced around C3 (core/sounds.cpp).
    struct Note { int step; uint8_t note; uint8_t flags; };
    const Note acid[] = {
        {1, C3, 0},           {2, C4, kStepAccent}, {3, C3, 0},
        {5, Eb3, kStepSlide}, {6, C3, 0},           {7, G3, kStepAccent},
        {9, C3, 0},           {10, C4, kStepSlide}, {11, Bb3, 0},
        {13, C3, 0},          {14, Eb4, kStepAccent}, {15, G3, kStepSlide},
    };
    for (const Note &n : acid) {
        Step &s = trig(p, kAcid, n.step, n.note, (n.flags & kStepAccent) ? 112 : 92);
        s.flags |= n.flags;
    }
    // The resonance opens on the accented high notes, as a 303 player's hand would.
    pattern_set_lock(p, kAcid, 7, uint8_t(kSrc3), 108);
    pattern_set_lock(p, kAcid, 14, uint8_t(kSrc3), 116);

    for (int step : {3, 10}) {
        Step &s = trig(p, kChord, step, C4, 92);
        s.chord = chord_pack(ChordType::fifth_octave, 0);
        s.length = 6;
    }

    trig(p, kLoop, 1, kSliceG4, 76);
    trig(p, kLoop, 5, kSliceC5, 76);
    trig(p, kLoop, 9, kSliceF5, 72);
    trig(p, kLoop, 13, kSliceEb6, 68);
}

// A05 PAD: VA POLY's ASR page, ready to hear. Four bars of held chords, each one a bar long,
// fading in, holding and ringing out into the next, over a quiet beat that leaves them room.
//
// The pad is in the CHORD track's LOCKS, not in the kit. The kit's chord is A01-A04's dub stab,
// SUS 0, and a pad kit would make those stabs fade in over 400 ms and vanish. A lock lasts until
// the track's next step that fires (app/engine.cpp, `fire`), and the chord track fires only on
// its four chords, so each chord's locks hold for its whole bar -- the release included, which
// the next chord's identical locks keep. Turning a locked knob in EDIT is heard until the next
// chord; to play with the pad's ASR for good, clear a lock (hold the step, press the knob).
//
// The values, by the curves in dsp/va.cpp:
//   ATK 85  2.5 ms * 2^(10.97 * 85/127) = 0.40 s: a swell, and the filter opens with it
//   SUS 89  0.70 of the peak
//   REL 91  60 ms * 2^(7.06 * 91/127) = 2.0 s: each chord rings on under the next
//   DEC 96  15 ms * 2^(7.32 * 96/127) = 0.69 s: the fall from the swell's peak to SUS
//   DET 80  the six voices spread about 0.16 semitone: beating, not out of tune
//   CUT 58  35 Hz * 2^(8.42 * 58/127) = 500 Hz: darker than the stab, so five held voices are
//           warm rather than buzzy. The kit's ENV opens it as each chord swells and FSU 0
//           lets it settle back while the chord holds
//   LVL 60  (60/127)^2 = 0.22, from the stab's 0.52: five voices held at SUS are far more
//           energy than a 210 ms stab. Balanced by rendering (host/render.cpp, A05 stems): the
//           pad sits about 2 dB under the kick in RMS, as A01's mix has its parts
//   SNB 104 well into the reverb; the kit's SNA 72 keeps the dotted-eighth echo
//
// The chords are i9, VImaj7, IIImaj7 and v7 in C minor, voiced so that each shares notes with
// the next. VA POLY retriggers a voice already sounding a note rather than taking another
// (dsp/vapoly.hpp, rule 1), so common tones carry on and swell again, and only the new notes
// fade in. Every change, the loop back to the first included, needs at most six notes at once,
// the voices one VA POLY has: nothing is stolen, so no sounding note jumps to another pitch.
//   Cm9      C3 Eb3 G3 Bb3 D4
//   Abmaj7   Ab2 C3 Eb3 G3              (C Eb G carry on)
//   Ebmaj7   Eb3 G3 Bb3 D4              (Eb G carry on)
//   Gm7      G3 Bb3 D4 F4               (G Bb D carry on; back into Cm9, which keeps them too)

// A bar: index 16 of core/timing.hpp's note-length table is 16 steps.
constexpr uint8_t kPadLength = 16;

// tic6x-elf-g++ 13.3 (the device build: -O2 -funroll-loops, from Enaga's build_app.py) hits an
// internal compiler error compiling this function: "in priority, at haifa-sched.cc:1597", in the
// C6x scheduler after the unroller. #pragma GCC unroll 1 on either loop does not avoid it; turning
// the unroller off for this function alone does. pad() runs once, when the factory bank is built,
// never in audio(), so the cost is nothing. Clang has no optimize attribute, hence the guard.
#if defined(__GNUC__) && !defined(__clang__)
#define STRATA_NO_UNROLL __attribute__((optimize("no-unroll-loops")))
#else
#define STRATA_NO_UNROLL
#endif

STRATA_NO_UNROLL void pad(Pattern &p) {
    begin(p, 0x9AD5EEDu, 50);
    p.master_length = 64;

    // A soft four on the floor, closed hats on the offbeat 8ths, a hat opening at the end of each
    // bar into the reverb, and a rim into the delay now and then: a deep-house bed, not a peak.
    four_on_the_floor(p, 96);
    // The last offbeat's hat opens by a different amount each bar: DEC 40 +-20, a random lock
    // range, from a closed hat to the open one (the two hat tracks had a closed hat there and an
    // open one on top at 50%).
    for (int b = 0; b < 3; b++) trig(p, kHats, b * 4 + 2, C4, b & 1 ? 52 : 60);
    open_hat(p, 14, 54, 40);
    pattern_set_range(p, kHats, 14, uint8_t(kAmp0), 20);
    trig(p, kPerc, 11, C4, 70).probability = 60;

    // The bass follows the chord roots, one bar each, on the 64 steps the chords use. Dry and
    // short, as the kit has it: the pad is the long sound here.
    struct Bar { uint8_t chord_root; ChordType type; uint8_t bass; };
    const Bar bars[4] = {
        {C3, ChordType::min9, C2},
        {Ab2, ChordType::maj7, Ab1},
        {Eb3, ChordType::maj7, Eb2},
        {G3, ChordType::min7, G1},
    };
    p.tracks[kBass].length = 64;
    p.tracks[kChord].length = 64;
    for (int b = 0; b < 4; b++) {
        const int at = b * 16;
        trig(p, kBass, at + 2, bars[b].bass, 96);
        trig(p, kBass, at + 10, bars[b].bass, 84);
        trig(p, kBass, at + 13, bars[b].bass, 64).probability = 50;

        Step &s = trig(p, kChord, at, bars[b].chord_root, 76);
        s.chord = chord_pack(bars[b].type, 0);
        s.length = kPadLength;
        const struct { int param; uint8_t value; } locks[] = {
            {kAtk, 85}, {kSus, 89}, {kRel, 91}, {kAmp3, 60},
            {kAmp0, 96}, {kAmp2, 80}, {kSrc2, 58}, {kSnb, 104},
        };
        static_assert(sizeof locks / sizeof locks[0] <= kLocksPerStep, "one step's locks");
        for (const auto &l : locks) pattern_set_lock(p, kChord, at, uint8_t(l.param), l.value);
    }
}

// --- the performance layer ------------------------------------------------

// Bit t set means track t muted, which is `mute_state_apply`'s reading.
constexpr uint8_t mutes(std::initializer_list<int> tracks) {
    uint8_t bits = 0;
    for (int t : tracks) bits = uint8_t(bits | (1u << t));
    return bits;
}

void factory_mute_states(ProjectSettings &s) {
    const uint8_t states[8] = {
        0,                                                    // 1: everything
        mutes({kKick}),                                       // 2: no kick, the breakdown
        mutes({kAcid, kBass, kChord, kLoop}),                 // 3: drums only
        mutes({kHats}),                                       // 4: no hats
        mutes({kBass}),                                       // 5: no bass
        mutes({kClap, kHats, kPerc, kAcid, kChord, kLoop}),   // 6: kick and bass
        mutes({kKick, kClap, kHats, kBass}),                  // 7: the melodic parts alone
        mutes({kPerc, kAcid, kLoop}),                         // 8: the bare groove
    };
    for (int i = 0; i < 8; i++) s.mute_states[i] = states[i];
}

void factory_scenes(SceneSet &scenes) {
    // Scene 1 (slot A) stores nothing, so the morph starts from the kit as it stands. Scene 2
    // (slot B) is DUB: the chord, rim, blips, clap and acid pushed into the sends, the chord's
    // tails longer.
    // Turning VALUE in PERFORM fades the dry groove into a dub version of itself.
    Scene &dub = scenes.scenes[1];
    scene_set(dub, kChord, kSna, 112);
    scene_set(dub, kChord, kSnb, 104);
    scene_set(dub, kChord, kAmp0, 90);
    scene_set(dub, kChord, kSrc2, 56);
    scene_set(dub, kPerc, kSna, 100);
    scene_set(dub, kLoop, kSna, 100);
    scene_set(dub, kLoop, kSnb, 72);
    scene_set(dub, kClap, kSnb, 72);
    scene_set(dub, kAcid, kSna, 96);

    // Scene 3, DARK: the filters close -- bass, acid, chord and hats -- and the kick loses top.
    Scene &dark = scenes.scenes[2];
    scene_set(dark, kBass, kSrc2, 24);
    scene_set(dark, kBass, kAmp1, 50);
    scene_set(dark, kChord, kSrc2, 40);
    scene_set(dark, kHats, kSrc1, 80);
    scene_set(dark, kAcid, kSrc2, 26);
    scene_set(dark, kKick, kAmp1, 40);

    // Scene 4, TENSION: the bass and the acid open and scream, hats and kick tighten, the chord
    // sweeps.
    Scene &tension = scenes.scenes[3];
    scene_set(tension, kBass, kSrc2, 90);
    scene_set(tension, kBass, kSrc3, 116);
    scene_set(tension, kBass, kAmp1, 100);
    scene_set(tension, kAcid, kSrc2, 72);
    scene_set(tension, kAcid, kSrc3, 116);
    scene_set(tension, kHats, kAmp0, 44);
    scene_set(tension, kKick, kAmp0, 50);
    scene_set(tension, kChord, kAmp1, 100);
}

// Three macros, on encoders B-D in PERFORM. A macro sweeps from the parameter's LIVE value to
// its `high` and writes nothing at 0 (core/perform.hpp), so these never hold a knob or a scene:
// every parameter they drive answers its EDIT knob and the morph until the macro moves, and the
// first detent up is a nudge from wherever the sound is. `low` records the kit value for the
// screen.
//
// Macro A is left empty on purpose: pad pressure bends macro 1 whichever track is selected
// (docs/SPEC.md), and a factory macro there would make every firm pad hit move one track's
// sound. Assign A to the selected track and the pads bend it.
void target(Macro &macro, int slot, const Kit &kit, int track, int param, uint8_t high) {
    MacroTarget &t = macro.targets[slot];
    t.enabled = 1;
    t.track = uint8_t(track);
    t.param = uint8_t(param);
    t.low = kit.tracks[track].params[param];
    t.high = high;
}

void factory_macros(MacroSet &macros, const Kit &kit) {
    // B: ACID -- the bass filter opens, the resonance and the envelope rise, and the acid
    // track's filter opens with it. The 303 move, on the bass in a groove with no acid line.
    Macro &acid = macros.macros[1];
    target(acid, 0, kit, kBass, kSrc2, 112);
    target(acid, 1, kit, kBass, kSrc3, 118);
    target(acid, 2, kit, kBass, kAmp1, 104);
    target(acid, 3, kit, kAcid, kSrc2, 96);

    // C: DUB -- the chord and the rim into the delay and the reverb.
    Macro &dub = macros.macros[2];
    target(dub, 0, kit, kChord, kSna, 120);
    target(dub, 1, kit, kChord, kSnb, 120);
    target(dub, 2, kit, kPerc, kSna, 110);

    // D: DRIVE -- the kick longer and driven harder, the hats longer, the acid driven.
    Macro &drive = macros.macros[3];
    target(drive, 0, kit, kKick, kAmp0, 100);
    target(drive, 1, kit, kKick, kDrv, 90);
    target(drive, 2, kit, kHats, kAmp0, 56);
    target(drive, 3, kit, kAcid, kFactoryOsc + 3, 120);   // the OSC page's DRV (slot 4 is FDE)
}

void factory_chain(Project &project) {
    // GROOVE x2, GROOVE+ x2, BREAK, PEAK x2, GROOVE+: about two minutes at 130 BPM. Built, and
    // off -- PROJECT, F1 + UP turns it on.
    const ChainEntry chain[] = {{0, 0, 2}, {0, 1, 2}, {0, 2, 1}, {0, 3, 2}, {0, 1, 1}};
    const int n = int(sizeof chain / sizeof chain[0]);
    for (int i = 0; i < n; i++) project.chain[i] = chain[i];
    project.settings.chain_length = uint8_t(n);
    project.settings.chain_enabled = false;
}

}  // namespace

// tic6x-elf-g++ 13.3.0 crashes on this function at -O2 (internal compiler error in
// haifa-sched.cc:1597, priority(), during c6x_reorg's post-reload scheduling), with every helper
// above inlined into it. The crash moves with small edits: -fno-unroll-loops moved it to
// emit_nop_after, and turning off only the post-reload scheduling pass fixed one tree and not an
// older one. -O1 compiled every tree tried. The function runs once, at first start and on NEW, so
// the slower code costs nothing. Remove once the cross GCC is fixed.
#if defined(__GNUC__) && !defined(__clang__)
__attribute__((optimize("O1")))
#endif
void factory_project(Project &project, SceneSet &scenes, MacroSet &macros) {
    project_init(project);
    perform_init(scenes, macros);

    // project_init has cleared the kit; factory_kit assigns its eight machines.
    factory_kit(project.kit);

    ProjectSettings &s = project.settings;
    s.tempo_centi_bpm = 13000;
    s.root = kRootNote;
    s.scale = uint8_t(Scale::minor);
    factory_mixer(s);
    factory_mute_states(s);

    Pattern *bank = project.patterns[0];
    groove(bank[0]);
    groove_plus(bank[1]);
    breakdown(bank[2]);
    peak(bank[3]);
    pad(bank[kFactoryPadSlot]);
    static_assert(kFactoryPatterns == 5 && kFactoryPadSlot == 4, "the five patterns above");

    factory_chain(project);
    factory_scenes(scenes);
    factory_macros(macros, project.kit);

    project.bank = 0;
    project.slot = 0;
}

void blank_project(Project &project, SceneSet &scenes, MacroSet &macros) {
    project_init(project);
    perform_init(scenes, macros);
    factory_kit(project.kit);
    for (int t = 0; t < kTracks; t++) project.kit.tracks[t].params[kPan] = 64;
    ProjectSettings &s = project.settings;
    s.root = kRootNote;
    s.scale = uint8_t(Scale::minor);
    factory_mixer(s);
    project.bank = 0;
    project.slot = 0;
}

}  // namespace strata
