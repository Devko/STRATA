// The factory sounds (core/sounds.hpp) and Cmd::sound_preset, which loads one into a track.
//
// Content, not behaviour, for the tables -- which knob holds which number is a sound choice, not
// a contract -- so these pin that every preset is valid and drawable, that each list starts
// with the factory kit's own sound, and that a preset writes the pages it says it writes and no
// others. Then the command: it changes what plays, touches one track, refuses a preset meant for
// another machine, and AS WAS puts back exactly what was there.
#include "check.hpp"
#include "apprig.hpp"

#include "factory.hpp"
#include "perform.hpp"
#include "project.hpp"
#include "sounds.hpp"
#include "kick.hpp"
#include "perc.hpp"
#include "snare.hpp"
#include "hat.hpp"
#include "va.hpp"
#include "vapoly.hpp"
#include "chain.hpp"

#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>

using namespace strata;

namespace {

Project g_factory;
SceneSet g_scenes;
MacroSet g_macros;

constexpr int kFx = kFactoryFx;
constexpr int kLfoFirst = kKitSoundParams;

bool drawable(const char *name) {
    // The 5x7 font: upper case, digits and a few symbols (tests/test_ui.cpp, kFontChars).
    for (const char *p = name; *p; p++) {
        const char c = *p;
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return false;
    }
    return true;
}

}  // namespace

TEST(sounds_every_machine_that_makes_sound_from_knobs_has_a_list_and_the_rest_none) {
    for (int m = 0; m < int(MachineId::count); m++) {
        const MachineId id = MachineId(m);
        const bool has = id == MachineId::kick || id == MachineId::snare || id == MachineId::hat ||
                         id == MachineId::perc || id == MachineId::va_mono ||
                         id == MachineId::va_poly || id == MachineId::wave_mono ||
                         id == MachineId::wave_poly || id == MachineId::fm ||
                         id == MachineId::grain;
        CHECK_EQ(sound_preset_count(uint8_t(m)) > 0, has);
        CHECK_EQ(sound_preset_writes(uint8_t(m)) != 0, has);
        // The SOUNDS list scrolls; 18 keeps it to about three screens (the VAs have the most).
        CHECK(sound_preset_count(uint8_t(m)) <= 18);
        if (has) CHECK(sound_preset_count(uint8_t(m)) >= 5);
    }
    CHECK(sound_preset(uint8_t(MachineId::kick), -1) == nullptr);
    CHECK(sound_preset(uint8_t(MachineId::kick), sound_preset_count(uint8_t(MachineId::kick))) ==
          nullptr);
    CHECK(sound_preset(uint8_t(MachineId::sample), 0) == nullptr);
    CHECK(sound_preset(200, 0) == nullptr);
}

TEST(sounds_every_preset_is_named_drawably_uniquely_and_holds_knob_bytes) {
    for (int m = 0; m < int(MachineId::count); m++) {
        const int n = sound_preset_count(uint8_t(m));
        for (int i = 0; i < n; i++) {
            const SoundPreset *s = sound_preset(uint8_t(m), i);
            CHECK(s != nullptr && s->name != nullptr);
            const int length = int(std::strlen(s->name));
            CHECK(length >= 1 && length <= kSoundNameChars);
            CHECK(drawable(s->name));
            for (int j = 0; j < i; j++) CHECK(std::strcmp(sound_preset(uint8_t(m), j)->name, s->name) != 0);
            for (int k = 0; k < 4; k++) {
                CHECK(s->src[k] <= 127 && s->fltr[k] <= 127 && s->amp[k] <= 127 && s->asr[k] <= 127);
            }
            // The other drums have no ASR page; a preset for one says so with zeroes. (KICK's is
            // PNCH, dsp/kick.hpp.)
            if (!machine_has_asr_page(uint8_t(m))) {
                for (int k = 0; k < 4; k++) CHECK_EQ(int(s->asr[k]), 0);
            }
            // A held sound is loud: five held voices are far more than a 200 ms stab, so a VA
            // preset with SUS up keeps LVL down (core/sounds.cpp).
            if ((m == int(MachineId::va_poly) || m == int(MachineId::wave_poly) ||
                 m == int(MachineId::fm)) && s->asr[1] > 0)
                CHECK(s->amp[3] <= 72);
        }
    }
}

TEST(sounds_each_list_starts_with_the_factory_kits_own_sound) {
    factory_project(g_factory, g_scenes, g_macros);
    const Kit &kit = g_factory.kit;
    // Track by track: KICK, CLAP (SNARE), the hats (CLOSED; OPEN is the open steps' locks,
    // tests/test_factory.cpp), PERC, BASS (VA MONO), CHORD (VA POLY). The acid track is ACID,
    // VA MONO's second entry: the list starts with the bass, which every VA MONO track gets.
    CHECK(sound_preset_matches(uint8_t(MachineId::kick), 0, kit.tracks[0].params));
    CHECK(sound_preset_matches(uint8_t(MachineId::snare), 0, kit.tracks[1].params));
    CHECK(sound_preset_matches(uint8_t(MachineId::hat), 0, kit.tracks[2].params));
    CHECK(sound_preset_matches(uint8_t(MachineId::perc), 0, kit.tracks[3].params));
    CHECK(sound_preset_matches(uint8_t(MachineId::va_mono), 1, kit.tracks[4].params));
    CHECK(std::strcmp(sound_preset(uint8_t(MachineId::va_mono), 1)->name, "ACID") == 0);
    CHECK(sound_preset_matches(uint8_t(MachineId::va_mono), 0, kit.tracks[5].params));
    CHECK(sound_preset_matches(uint8_t(MachineId::va_poly), 0, kit.tracks[6].params));
    // And no other preset is mistaken for it.
    CHECK(!sound_preset_matches(uint8_t(MachineId::kick), 1, kit.tracks[0].params));
}

TEST(sounds_poly_pad_is_a05s_pad) {
    // The PAD preset is A05's locked sound, so loading it on the chord track and clearing A05's
    // locks gives the same pad.
    factory_project(g_factory, g_scenes, g_macros);
    const Pattern &a05 = g_factory.patterns[0][kFactoryPadSlot];
    int pad = -1;
    for (int i = 0; i < sound_preset_count(uint8_t(MachineId::va_poly)); i++) {
        if (std::strcmp(sound_preset(uint8_t(MachineId::va_poly), i)->name, "PAD") == 0) pad = i;
    }
    CHECK(pad >= 0);
    uint8_t params[kKitParams];
    std::memcpy(params, g_factory.kit.tracks[6].params, sizeof params);
    sound_preset_apply(uint8_t(MachineId::va_poly), pad, params);
    int checked = 0;
    for (int p = 0; p < kKitParams; p++) {
        uint8_t locked = 0;
        if (!pattern_get_lock(a05, 6, 0, uint8_t(p), locked)) continue;
        if (p == kFactoryFx + 3) continue;           // SNB: the mix, which a preset leaves alone
        CHECK_EQ(int(params[p]), int(locked));
        checked++;
    }
    CHECK(checked >= 6);
}

TEST(sounds_a_preset_writes_its_pages_and_leaves_the_mix_the_lfo_and_the_arp) {
    for (int m = 0; m < int(MachineId::count); m++) {
        for (int i = 0; i < sound_preset_count(uint8_t(m)); i++) {
            uint8_t params[kKitParams];
            std::memset(params, 0xAA, sizeof params);         // not a knob byte: shows any write
            CHECK(sound_preset_apply(uint8_t(m), i, params));
            CHECK(sound_preset_matches(uint8_t(m), i, params));
            const uint64_t mask = sound_preset_writes(uint8_t(m));
            for (int p = 0; p < kKitParams; p++) {
                const bool written = params[p] != 0xAA;
                CHECK_EQ(written, ((mask >> p) & 1u) != 0);
            }
            // The FX page, the LFO and the arp: never.
            for (int p = kFx; p < kFx + 4; p++) CHECK_EQ(int(params[p]), 0xAA);
            for (int p = kLfoFirst; p < kSoundAsrFirst; p++) CHECK_EQ(int(params[p]), 0xAA);
        }
    }
    // HAT's choke group is wiring, not sound.
    CHECK(((sound_preset_writes(uint8_t(MachineId::hat)) >> (kFactoryAmp + 2)) & 1u) == 0);
    // The synths read ASR; KICK reads its slots as PNCH, SNARE as CLAP (all four, BND the
    // last), HAT as CYM (three slots, so the fourth, OPN, is never written) and PERC as NOIS
    // (three too).
    CHECK(((sound_preset_writes(uint8_t(MachineId::kick)) >> kSoundAsrFirst) & 1u) != 0);   // PNCH
    CHECK(((sound_preset_writes(uint8_t(MachineId::snare)) >> kSoundAsrFirst) & 0xFu) == 0xFu);
    // HAT writes AIR, the SCN slots' first, and none of the other three.
    CHECK(((sound_preset_writes(uint8_t(MachineId::hat)) >> kSoundScnFirst) & 0xFu) == 1u);
    static const MachineId kPaged[] = {MachineId::hat, MachineId::perc};
    for (MachineId drum : kPaged) {
        CHECK(((sound_preset_writes(uint8_t(drum)) >> kSoundAsrFirst) & 1u) != 0);
        CHECK(((sound_preset_writes(uint8_t(drum)) >> (kSoundAsrFirst + 3)) & 1u) == 0);
    }
    CHECK(((sound_preset_writes(uint8_t(MachineId::va_mono)) >> kSoundAsrFirst) & 1u) != 0);
    uint8_t params[kKitParams] = {};
    // FM4 writes all four OPS slots, WAV ACC RT4 DC4: a sound from before the waves puts it back
    // on the sine, and the wave presets each pick theirs. Each is the preset's own number, 0
    // where it names none (not SCN's defaults, which a WAVE or KICK preset that leaves the page
    // out writes there): operator 4 at RAT's ratio with the shared index decay.
    const uint8_t fm = uint8_t(MachineId::fm);
    CHECK(((sound_preset_writes(fm) >> kSoundScnFirst) & 0xFu) == 0xFu);
    bool lifts = false;
    bool waves[kKitFmWaves] = {};
    for (int i = 0; i < sound_preset_count(fm); i++) {
        for (int p = 0; p < kKitParams; p++) params[p] = 77;
        params[kSoundScnFirst] = 2;
        CHECK(sound_preset_apply(fm, i, params));
        CHECK(params[kSoundScnFirst] < kKitFmWaves);
        CHECK_EQ(int(params[kSoundScnFirst]), int(sound_preset(fm, i)->scn[0]));
        CHECK_EQ(int(params[kSoundScnFirst + 1]), int(sound_preset(fm, i)->scn[1]));
        CHECK_EQ(int(params[kSoundScnFirst + 2]), int(sound_preset(fm, i)->scn[2]));
        CHECK_EQ(int(params[kSoundScnFirst + 3]), int(sound_preset(fm, i)->scn[3]));
        waves[params[kSoundScnFirst]] = true;
        lifts = lifts || params[kSoundScnFirst + 1] != 0;
    }
    for (bool heard : waves) CHECK(heard);
    CHECK(lifts);
    for (int p = 0; p < kKitParams; p++) params[p] = 0;
    CHECK(!sound_preset_apply(uint8_t(MachineId::sample), 0, params));
    CHECK(!sound_preset_apply(uint8_t(MachineId::kick), 99, params));
    CHECK(!sound_preset_matches(uint8_t(MachineId::kick), 99, params));
}

// --- Cmd::sound_preset ------------------------------------------------------

TEST(sounds_the_command_changes_what_plays_on_that_track_only) {
    using namespace strata::test;
    Engine &e = fresh();
    storage().request_new();
    CHECK(settle());
    TrackParams before[kTracks];
    for (int t = 0; t < kTracks; t++) before[t] = e.params(t);

    // KICK's 808 into track 1.
    post(Cmd::sound_preset, 0, 0, uint8_t(MachineId::kick), 1);
    pump(2);
    CHECK(sound_preset_matches(uint8_t(MachineId::kick), 1, e.params(0).v));
    for (int p = 0; p < kTrackParams; p++) CHECK_EQ(int(e.performed(0, p)), int(e.params(0).v[p]));
    for (int t = 1; t < kTracks; t++) CHECK(std::memcmp(e.params(t).v, before[t].v, kTrackParams) == 0);
    // The mix stayed: pan and sends as they were.
    for (int p = kFx; p < kFx + 4; p++) CHECK_EQ(int(e.params(0).v[p]), int(before[0].v[p]));
}

TEST(sounds_the_command_refuses_a_preset_for_a_machine_the_track_does_not_host) {
    using namespace strata::test;
    Engine &e = fresh();
    storage().request_new();
    CHECK(settle());
    const TrackParams before = e.params(0);
    const uint32_t refused = e.status().refused.load(std::memory_order_relaxed);
    post(Cmd::sound_preset, 0, 0, uint8_t(MachineId::va_mono), 1);     // track 1 is KICK
    post(Cmd::sound_preset, 0, 0, uint8_t(MachineId::kick), 50);       // no such preset
    post(Cmd::sound_preset, 2, 0, uint8_t(MachineId::hat), kSoundPresetBack);   // nothing kept
    pump(2);
    CHECK(std::memcmp(e.params(0).v, before.v, kTrackParams) == 0);
    CHECK_EQ(int(e.status().refused.load(std::memory_order_relaxed) - refused), 3);
}

TEST(sounds_as_was_puts_back_exactly_what_the_track_had_and_nothing_else) {
    using namespace strata::test;
    Engine &e = fresh();
    storage().request_new();
    CHECK(settle());
    // The user's own bass: a tweak on a preset-written knob and one on the mix.
    post(Cmd::set_param, 5, 0, 2, 99);
    pump(2);
    const TrackParams mine = e.params(5);
    post(Cmd::sound_preset, 5, 0, 0, kSoundPresetKeep);
    post(Cmd::sound_preset, 5, 0, uint8_t(MachineId::va_mono), 1);      // ACID
    post(Cmd::sound_preset, 5, 0, uint8_t(MachineId::va_mono), 6);      // DRONE
    pump(2);
    CHECK(sound_preset_matches(uint8_t(MachineId::va_mono), 6, e.params(5).v));
    // A pan move made while trying sounds is the user's and survives AS WAS.
    post(Cmd::set_param, 5, 0, uint8_t(kFx + 1), 30);
    post(Cmd::sound_preset, 5, 0, uint8_t(MachineId::va_mono), kSoundPresetBack);
    pump(2);
    for (int p = 0; p < kTrackParams; p++) {
        const int want = p == kFx + 1 ? 30 : int(mine.v[p]);
        CHECK_EQ(int(e.params(5).v[p]), want);
    }
    // Remembering is per track: track 6's keep is not track 5's.
    post(Cmd::sound_preset, 6, 0, 0, kSoundPresetKeep);
    const uint32_t refused = e.status().refused.load(std::memory_order_relaxed);
    post(Cmd::sound_preset, 5, 0, uint8_t(MachineId::va_mono), kSoundPresetBack);
    pump(2);
    CHECK_EQ(int(e.status().refused.load(std::memory_order_relaxed) - refused), 1);
}

// What AS WAS keeps is a track of the project it was kept in: a load or NEW forgets it, so AS WAS
// afterwards changes nothing rather than putting the old project's sound into the new one.
TEST(sounds_as_was_after_a_load_puts_nothing_back) {
    using namespace strata::test;
    Engine &e = fresh();
    storage().request_new();
    CHECK(settle());
    post(Cmd::sound_preset, 5, 0, 0, kSoundPresetKeep);
    post(Cmd::arp_preset, 5, 0, 0, kSoundPresetKeep);
    pump(2);
    storage().request_new();
    CHECK(settle());
    const TrackParams before = e.params(5);
    const uint32_t refused = e.status().refused.load(std::memory_order_relaxed);
    post(Cmd::sound_preset, 5, 0, uint8_t(e.machine_id(5)), kSoundPresetBack);
    post(Cmd::arp_preset, 5, 0, 0, kSoundPresetBack);
    pump(2);
    CHECK(std::memcmp(e.params(5).v, before.v, kTrackParams) == 0);
    CHECK_EQ(int(e.status().refused.load(std::memory_order_relaxed) - refused), 2);
}

// --- switching machines: the new machine's default sound (Roland, 2026-11-23) -----------------

namespace {

// The KitTrack parameters `machine` reads for its sound: SRC, FLTR and AMP, plus ASR and OSC on
// the machines that read them. Everything machine_defaults_apply must leave no stale byte in.
bool reads_for_sound(uint8_t machine, int p) {
    if (p < 12) return true;
    if (p >= kSoundAsrFirst && p < kSoundAsrFirst + 4) return machine_has_asr_page(machine);
    if (p >= kSoundScnFirst && p < kSoundScnFirst + 4) return machine_has_scn_page(machine);
    return machine_has_osc_page(machine) && p >= kSoundOscFirst && p < kSoundOscFirst + 4;
}

}  // namespace

TEST(sounds_every_machine_but_mid_has_defaults_for_a_switch) {
    uint8_t params[kKitParams] = {};
    for (int m = 0; m < int(MachineId::count); m++) {
        const bool has = machine_defaults_apply(uint8_t(m), params);
        // MID's knobs are CCs for someone else's instrument. GRAIN's defaults are CLOUD, preset 0
        // of its SOUNDS list.
        const bool exempt = m == int(MachineId::midi);
        if (!exempt && !has) std::printf("    machine %d has no defaults\n", m);
        CHECK(exempt || has);
        if (m == int(MachineId::midi)) CHECK(!has);
    }
}

TEST(sounds_a_switch_leaves_no_parameter_of_the_new_machine_stale) {
    // Whatever the old machine left -- all 0s or all 127s here -- every byte the new machine reads
    // for its sound comes out the same, and the mix, LFO and ARP bytes are untouched.
    for (int m = 0; m < int(MachineId::count); m++) {
        uint8_t low[kKitParams], high[kKitParams];
        std::memset(low, 0, sizeof low);
        std::memset(high, 127, sizeof high);
        const bool a = machine_defaults_apply(uint8_t(m), low);
        const bool b = machine_defaults_apply(uint8_t(m), high);
        CHECK_EQ(a, b);
        if (!a) continue;
        for (int p = 0; p < kKitParams; p++) {
            if (reads_for_sound(uint8_t(m), p)) {
                if (low[p] != high[p]) std::printf("    machine %d param %d stale\n", m, p);
                CHECK_EQ(int(low[p]), int(high[p]));
                CHECK(low[p] <= 127);
            } else {
                CHECK_EQ(int(low[p]), 0);
                CHECK_EQ(int(high[p]), 127);
            }
        }
    }
}

TEST(sounds_a_switch_uses_the_first_preset_and_sample_plays_whole) {
    for (int m = 0; m < int(MachineId::count); m++) {
        if (sound_preset_count(uint8_t(m)) == 0) continue;
        uint8_t params[kKitParams] = {};
        CHECK(machine_defaults_apply(uint8_t(m), params));
        CHECK(sound_preset_matches(uint8_t(m), 0, params));
    }
    // SAMPLE agrees with the browser's pick on where in the file it plays.
    uint8_t params[kKitParams];
    std::memset(params, 33, sizeof params);
    CHECK(machine_defaults_apply(uint8_t(MachineId::sample), params));
    for (const ParamReset &r : kSamplePickResets) CHECK_EQ(int(params[r.slot]), int(r.value));
    CHECK_EQ(int(params[0]), 64);       // PIT unity
    CHECK_EQ(int(params[4]), 0);        // DRV off
    CHECK_EQ(int(params[5]), 127);      // CUT open
    CHECK_EQ(int(params[7]), 0);        // MOD off
}

TEST(sounds_switching_a_track_loads_the_new_machines_defaults) {
    using namespace strata::test;
    Engine &e = fresh();
    storage().request_new();
    CHECK(settle());
    // Track 6 is VA MONO: leave odd values everywhere, then switch it to SAMPLE.
    for (int p = 0; p < kTrackParams; p++) {
        if (track_param_real(p)) post(Cmd::set_param, 5, 0, uint8_t(p), 37);
    }
    pump(2);
    post(Cmd::set_machine, 5, 0, uint8_t(MachineId::sample));
    pump(2);
    uint8_t want[kKitParams];
    // 37 where the parameter goes that high: WAV and DST stop at their last number.
    for (int p = 0; p < kKitParams; p++) want[p] = kit_param_max(p) < 37 ? kit_param_max(p) : 37;
    for (int p = kKitOscEnd; p < kKitScnFirst; p++) want[p] = 0;   // the hole takes no value
    CHECK(machine_defaults_apply(uint8_t(MachineId::sample), want));
    for (int p = 0; p < kTrackParams; p++) {
        CHECK_EQ(int(e.params(5).v[p]), int(want[p]));
        CHECK_EQ(int(e.performed(5, p)), int(want[p]));
    }
    CHECK_EQ(int(e.params(5).v[1]), 0);           // STA
    CHECK_EQ(int(e.params(5).v[kFx + 1]), 37);    // PAN stayed

    // And to MID: nothing is written.
    post(Cmd::set_machine, 5, 0, uint8_t(MachineId::midi));
    pump(2);
    for (int p = 0; p < kTrackParams; p++) CHECK_EQ(int(e.params(5).v[p]), int(want[p]));
}

TEST(sounds_a_switch_to_grain_loads_cloud_from_the_start_of_the_sample_at_its_pitch) {
    // The SOUNDS list never moves POS or PIT; a switch to GRN sets them too, so a cloud starts at
    // the sample's first frame and its own pitch rather than wherever the old machine left them.
    uint8_t params[kKitParams];
    for (int p = 0; p < kKitParams; p++) params[p] = 99;
    CHECK(machine_defaults_apply(uint8_t(MachineId::grain), params));
    CHECK_EQ(int(params[0]), 0);
    CHECK_EQ(int(params[8]), 64);
    CHECK(sound_preset_matches(uint8_t(MachineId::grain), 0, params));
    CHECK_EQ(std::strcmp(sound_preset(uint8_t(MachineId::grain), 0)->name, "CLOUD"), 0);
}

// --- levels ---------------------------------------------------------------

namespace {

// One hit of a PERC preset through the machine alone, its energy over the first 400 ms in dB:
// the window a listener judges a hit's loudness by. Note 60, velocity 100, the preset's own
// SRC and AMP bytes; the insert chain is not involved, and PERC's presets leave it flat.
float perc_hit_db(const SoundPreset &s) {
    static float buffer[19200];
    TrackParams p{};
    for (int i = 0; i < 4; i++) {
        p.set(i, s.src[i]);
        p.set(8 + i, s.amp[i]);
        p.set(kAsrFirst + i, s.asr[i]);     // NOIS
    }
    Perc m;
    m.init(48000.0f);
    m.prepare(p);
    Trig t;
    t.note = 60;
    t.velocity = 100;
    m.trigger(t);
    for (float &x : buffer) x = 0.0f;
    for (int b = 0; b < 19200 / 64; b++) {
        m.prepare(p);
        m.render_add(buffer + b * 64, 64);
    }
    double sum = 0.0;
    for (float x : buffer) sum += double(x) * double(x);
    return float(10.0 * std::log10(sum + 1e-20));
}

}  // namespace

TEST(sounds_ringing_and_short_perc_presets_land_within_a_few_db) {
    // Before the rebalance (2026-11-27) the ringing presets (BELL, CHIME, METAL) were about 10 dB
    // louder over a hit than the short ones (CLAVE, KNOCK, BLIP, ZAP): flipping through the list
    // jumped in level more than it changed in sound. LVL now evens them out. Toms and congas are
    // left out: plain energy counts their low end far louder than an ear does.
    const uint8_t perc = uint8_t(MachineId::perc);
    static const char *const kCompared[] = {"BELL", "CHIME", "METAL", "CLAVE", "KNOCK", "BLIP", "ZAP"};
    float lo = 1e9f, hi = -1e9f;
    int found = 0;
    for (int i = 0; i < sound_preset_count(perc); i++) {
        const SoundPreset &s = *sound_preset(perc, i);
        bool compared = false;
        for (const char *name : kCompared) compared = compared || std::strcmp(s.name, name) == 0;
        if (!compared) continue;
        found++;
        const float db = perc_hit_db(s);
        lo = db < lo ? db : lo;
        hi = db > hi ? db : hi;
    }
    CHECK_EQ(found, 7);
    CHECK(hi - lo < 4.5f);
}

// Each kit byte comes from its own page and place, at every page's first byte; a preset matches
// only when every byte it writes is its own, the first too; GRAIN's write mask spares POS and PIT.
TEST(sounds_bytes_come_from_their_own_page_and_matching_checks_them_all) {
    const uint8_t fm = uint8_t(MachineId::fm);
    for (int i = 0; i < sound_preset_count(fm); i++) {
        const SoundPreset *s = sound_preset(fm, i);
        uint8_t params[kKitParams];
        std::memset(params, 0xEE, sizeof params);
        CHECK(sound_preset_apply(fm, i, params));
        for (int p = 0; p < 4; p++) {
            CHECK_EQ(int(params[p]), int(s->src[p]));
            CHECK_EQ(int(params[4 + p]), int(s->fltr[p]));
            CHECK_EQ(int(params[8 + p]), int(s->amp[p]));
            CHECK_EQ(int(params[kSoundAsrFirst + p]), int(s->asr[p]));
            CHECK_EQ(int(params[kSoundOscFirst + p]), int(s->osc[p]));
        }
        CHECK(sound_preset_matches(fm, i, params));
        for (int p = 0; p < kKitParams; p++) {
            if (((sound_preset_writes(fm) >> p) & 1u) == 0) continue;
            params[p] ^= 1;
            CHECK(!sound_preset_matches(fm, i, params));
            params[p] ^= 1;
        }
        CHECK(!sound_preset_matches(fm, i, nullptr));
    }
    const uint32_t grain = sound_preset_writes(uint8_t(MachineId::grain));
    CHECK_EQ(grain & 1u, 0u);            // POS
    CHECK((grain >> 1) & 1u);
    CHECK_EQ((grain >> 8) & 1u, 0u);     // PIT
    // SAMPLE's defaults: no resonance, filter OFF, no attack, forward one-shot.
    uint8_t sample[kKitParams] = {};
    std::memset(sample, 0xEE, sizeof sample);
    CHECK(machine_defaults_apply(uint8_t(MachineId::sample), sample));
    CHECK_EQ(int(sample[6]), 0);
    CHECK_EQ(int(sample[7]), 0);
    CHECK_EQ(int(sample[8]), 0);
    CHECK_EQ(int(sample[10]), 0);
}

TEST(sounds_the_wave_pair_has_scanning_presets_and_the_rest_scan_nothing) {
    // A preset with SCN bytes writes them; one without writes the kit's default (MOD OFF), so a
    // pick on a track that was scanning stops the scan. Each WAVE machine has at least two that
    // scan, and the first preset -- the one a fresh track plays -- is not one of them.
    const MachineId pair[] = {MachineId::wave_mono, MachineId::wave_poly};
    for (const MachineId machine : pair) {
        const uint8_t id = uint8_t(machine);
        int scanning = 0;
        for (int i = 0; i < sound_preset_count(id); i++) {
            uint8_t params[kKitParams] = {};
            for (int p = kSoundScnFirst; p < kKitParams; p++) params[p] = 77;
            CHECK(sound_preset_apply(id, i, params));
            const SoundPreset *preset = sound_preset(id, i);
            const bool scans = preset->scn[0] != 0;
            for (int k = 0; k < kKitScnParams; k++) {
                const int want = scans ? preset->scn[k] : kKitScnDefault[k];
                CHECK_EQ(int(params[kSoundScnFirst + k]), want);
                CHECK(params[kSoundScnFirst + k] <= kit_param_max(kSoundScnFirst + k));
            }
            CHECK(sound_preset_matches(id, i, params));
            if (scans) {
                scanning++;
                CHECK(preset->scn[2] != preset->src[1]);     // END apart from POS: it travels
            }
        }
        CHECK(scanning >= 2);
        CHECK_EQ(int(sound_preset(id, 0)->scn[0]), 0);
    }
    // Only the WAVE pair reads the page.
    for (int m = 0; m < kMachines; m++) {
        const MachineId machine = MachineId(m);
        CHECK_EQ(machine_reads_scn(uint8_t(m)),
                 machine == MachineId::wave_mono || machine == MachineId::wave_poly);
    }
}

namespace {

const SoundPreset &named(MachineId machine, const char *name) {
    const uint8_t m = uint8_t(machine);
    for (int i = 0; i < sound_preset_count(m); i++)
        if (std::strcmp(sound_preset(m, i)->name, name) == 0) return *sound_preset(m, i);
    CHECK(false);
    return *sound_preset(m, 0);
}

// One hit of a drum preset through its machine and the insert chain's drive and filter (the
// chain's tap: before the fader, pan and sends), `frames` frames, a multiple of 64.
template <class M>
void drum_hit(const SoundPreset &s, float *out, int frames, uint8_t note = 60, uint32_t gate = 0) {
    TrackParams p{};
    for (int i = 0; i < 4; i++) {
        p.set(i, s.src[i]);
        p.set(4 + i, s.fltr[i]);
        p.set(8 + i, s.amp[i]);
        p.set(24 + i, s.asr[i]);   // KICK's PNCH page
        p.set(28 + i, s.osc[i]);   // KICK's TAIL page
    }
    p.set(kFx + 1, 64);    // centred
    M m;
    m.init(48000.0f);
    m.prepare(p);
    InsertChain chain;
    chain.init(48000.0f);
    Trig t;
    t.note = note;
    t.velocity = 100;
    t.gate_frames = gate;
    m.trigger(t);
    static float block[64], dry_l[64], dry_r[64];
    ChainOut to;
    to.dry_l = dry_l;
    to.dry_r = dry_r;
    for (int i = 0; i < frames; i++) out[i] = 0.0f;
    for (int b = 0; b < frames / 64; b++) {
        for (float &x : block) x = 0.0f;
        m.prepare(p);
        m.render_add(block, 64);
        chain.prepare(p, ChainMix{});
        to.tap = out + b * 64;
        chain.process(block, 64, to);
    }
}

// The energy of x[from, from + n) above (high = true) or below `hz`, through three one-poles in
// a row (18 dB an octave), so a kick's 50 Hz body does not leak into a band two octaves up.
float band_energy(const float *x, int from, int n, float hz, bool high) {
    const float a = 1.0f - std::exp(-6.2831853f * hz / 48000.0f);
    float lp[3] = {0.0f, 0.0f, 0.0f};
    double sum = 0.0;
    for (int i = 0; i < from + n; i++) {
        float y = x[i];
        for (float &state : lp) {
            state += a * (y - state);
            y = high ? y - state : state;
        }
        if (i >= from) sum += double(y) * double(y);
    }
    return float(sum);
}

// The energy of x[0, n) between `low_hz` and `high_hz`: three one-pole high-passes, then three
// low-passes.
float band_pass_energy(const float *x, int n, float low_hz, float high_hz) {
    const float a = 1.0f - std::exp(-6.2831853f * low_hz / 48000.0f);
    const float b = 1.0f - std::exp(-6.2831853f * high_hz / 48000.0f);
    float hp[3] = {0.0f, 0.0f, 0.0f}, lp[3] = {0.0f, 0.0f, 0.0f};
    double sum = 0.0;
    for (int i = 0; i < n; i++) {
        float y = x[i];
        for (float &state : hp) {
            state += a * (y - state);
            y -= state;
        }
        for (float &state : lp) {
            state += b * (y - state);
            y = state;
        }
        sum += double(y) * double(y);
    }
    return float(sum);
}

}  // namespace

// The factory sounds as they were before the preset review of 2026-11-29 re-voiced them. The
// tests below measured the re-voiced presets against these, so they stay the yardstick.
constexpr SoundPreset kOld909 = {"909", {55, 72, 56, 72}, {28, 127, 20, 0}, {72, 60, 44, 110}, {}, {}};
constexpr SoundPreset kOldClap = {"CLAP", {64, 100, 22, 64}, {0, 127, 20, 0}, {54, 28, 40, 127}, {}, {}};
constexpr SoundPreset kOldClosed = {"CLOSED", {64, 104, 40, 64}, {0, 127, 20, 0}, {24, 64, 64, 84}, {}, {}};
constexpr SoundPreset kOldRoll = {"ROLL", {64, 40, 46, 56}, {0, kToneFlat, 0, 0}, {46, 72, 18, 127}, {},
                                  {0, 0, 90, 24}};

// The techno benchmark (2026-11-28) measured the presets against techno one-shots from sample
// libraries. These pin the two findings presets could fix, as properties of the sound rather
// than as bytes: a later re-voicing can move every number as long as these still hold.
TEST(sounds_techno_kicks_put_more_knock_in_the_attack_than_the_909) {
    // The 909's first 20 ms was 11-25 dB short of the references above 250 Hz. The techno kicks,
    // with the chain's drive and the PNCH page their presets turn up, must beat it there by more
    // than 6 dB (measured: 11-15).
    static float a[9600], b[9600];
    drum_hit<Kick>(kOld909, a, 9600);
    // The first 20 ms above 300 Hz against the same 20 ms under 150 Hz: the knock against the body.
    const float base = band_energy(a, 0, 960, 300.0f, true) / band_energy(a, 0, 960, 150.0f, false);
    static const char *const kTechno[] = {"909", "TECHNO", "WHOUSE", "HEAVY", "MINIM"};
    for (const char *name : kTechno) {
        drum_hit<Kick>(named(MachineId::kick, name), b, 9600);
        const float knock = band_energy(b, 0, 960, 300.0f, true) / band_energy(b, 0, 960, 150.0f, false);
        CHECK(knock > 4.0f * base);   // at least 6 dB more of the attack above 300 Hz
    }
}

TEST(sounds_techno_kick_is_spent_before_the_next_hit) {
    // Library techno kicks hold their body and are cut at the next beat. TECHNO as first voiced
    // (DEC 95, no hold) still had its low end 15-20 dB under the first 50 ms when the next hit
    // came at 132 BPM (455 ms); with TAIL's hold and a faster decay it is 24-34 dB under, and CHK
    // cuts what is left. Mean power under 150 Hz, 300-450 ms against 0-50 ms.
    static float x[21632];
    const SoundPreset &techno = named(MachineId::kick, "TECHNO");
    drum_hit<Kick>(techno, x, 21632);
    const float head = band_energy(x, 0, 2400, 150.0f, false) / 2400.0f;
    const float late = band_energy(x, 14400, 7200, 150.0f, false) / 7200.0f;
    CHECK(late < 0.01f * head);      // more than 20 dB down
    CHECK(techno.osc[0] > 0);        // and CHK cuts the rest at the next hit
    // The hold keeps the body up first: 100-200 ms is within 6 dB of the head.
    const float held = band_energy(x, 4800, 4800, 150.0f, false) / 4800.0f;
    CHECK(held > 0.25f * head);
}

TEST(sounds_techno_claps_reach_down_to_one_kilohertz) {
    // The old voicing at TUN 64 high-passed the noise at about 2 kHz (ten times TUN) and filled
    // 200 Hz with the drum body; the references peak at 1-2 kHz with 250 Hz 20 dB down. So: more
    // of each techno clap sits between 700 Hz and 2 kHz than the old factory CLAP's, and less of it
    // under 400 Hz.
    static float x[9600];
    auto shares = [&](const SoundPreset &s, float *mid, float *low) {
        drum_hit<Snare>(s, x, 9600);
        const float total = band_energy(x, 0, 9600, 1.0f, true);
        *mid = band_pass_energy(x, 9600, 700.0f, 2000.0f) / total;
        *low = band_energy(x, 0, 9600, 400.0f, false) / total;
    };
    float clap_mid, clap_low;
    shares(kOldClap, &clap_mid, &clap_low);
    static const char *const kClaps[] = {"CLAP", "TCLAP", "CLAP4", "DARK"};
    for (const char *name : kClaps) {
        float mid, low;
        shares(named(MachineId::snare, name), &mid, &low);
        CHECK(mid > clap_mid);
        CHECK(low < clap_low);
    }
}

// The preset review of 2026-11-29 played the basses on a rolling C2 line against RY Oblivion's bass
// loops: the triangle sub an octave down stood 13-18 dB over them at 31 Hz, under the kick's
// fundamental, and the top was 20-50 dB short. The re-voiced basses high-pass the sub's rumble with
// TON and put harmonics back with drive and the filter. ROLL as it was is the yardstick: each
// re-voiced bass, ROLL itself too, has less of its energy under 40 Hz, and the two long ones
// (FAT, REESE), which had almost nothing over 1 kHz, have more there.
TEST(sounds_re_voiced_basses_leave_the_kick_its_sub_and_have_a_top) {
    static float x[19200];
    auto shares = [&](const SoundPreset &s, float *sub, float *top) {
        drum_hit<VaMono>(s, x, 19200, 36, 12000);   // C2, held 250 ms
        const float total = band_energy(x, 0, 19200, 1.0f, true);
        *sub = band_energy(x, 0, 19200, 40.0f, false) / total;
        *top = band_energy(x, 0, 19200, 1000.0f, true) / total;
    };
    float roll_sub, roll_top;
    shares(kOldRoll, &roll_sub, &roll_top);
    static const char *const kBasses[] = {"ROLL", "FAT", "REESE", "RUBBER", "GLIDE", "DUBBAS"};
    for (const char *name : kBasses) {
        float sub, top;
        shares(named(MachineId::va_mono, name), &sub, &top);
        CHECK(sub < roll_sub);
        CHECK(named(MachineId::va_mono, name).fltr[1] > kToneFlat);   // TON's high-pass
    }
    static const char *const kLong[] = {"FAT", "REESE"};
    for (const char *name : kLong) {
        float sub, top;
        shares(named(MachineId::va_mono, name), &sub, &top);
        CHECK(top > roll_top);
    }
}

// The same review scored the hats from 500 Hz up against the library's hats, rides, shakers and
// crashes: HAT's six squares sit in a narrow band and left 500 Hz-2 kHz 15-45 dB thin. The
// re-voiced hats, the factory's two too, fill it with noise and a lower band, measured against
// CLOSED as it was; the long ones also ring on CYM's tail rather than on DEC alone.
TEST(sounds_re_voiced_hats_fill_the_band_the_squares_leave) {
    static float x[48000];
    auto mid_share = [&](const SoundPreset &s) {
        drum_hit<Hat>(s, x, 48000);
        return band_pass_energy(x, 48000, 500.0f, 2000.0f) / band_energy(x, 0, 48000, 200.0f, true);
    };
    const float closed = mid_share(kOldClosed);
    static const char *const kHats[] = {"CLOSED", "OPEN", "TIGHT", "TICK", "SHAKE", "SIZZLE", "RIDE", "SHIMMR"};
    for (const char *name : kHats) CHECK(mid_share(named(MachineId::hat, name)) > 2.0f * closed);
    static const char *const kTails[] = {"SIZZLE", "RIDE", "SHIMMR"};
    for (const char *name : kTails) CHECK(named(MachineId::hat, name).asr[0] > 0);   // CYM's TLV
}

// The second review (2026-11-30) found the lists 6-13 dB apart from end to end, so flipping
// through one jumped in level more than it changed in sound. LVL now brings each preset to the
// factory sound on that track (the list's first, or the hats' CLOSED), measured soloed on that
// track's A01 phrase (host/render.cpp, BS.1770 loudness). Here, as one hit through the machine
// and the chain, the snares and hats stay within a few dB of their list's first; the kicks and
// the synths are pinned by the golden renders. Kicks that cannot reach TECHNO on LVL (the older,
// short ones, at LVL's top) and HEAVY (its drive's density is in LVL) are left out.
namespace {

template <class M>
float hit_db(const SoundPreset &s) {
    static float x[19200];
    drum_hit<M>(s, x, 19200);
    double sum = 0.0;
    for (float v : x) sum += double(v) * double(v);
    return float(10.0 * std::log10(sum + 1e-20));
}

template <class M>
void check_list_level(MachineId machine, float within) {
    const uint8_t m = uint8_t(machine);
    const float first = hit_db<M>(*sound_preset(m, 0));
    for (int i = 1; i < sound_preset_count(m); i++) {
        const SoundPreset &s = *sound_preset(m, i);
        // The open hats ring: louder by design, and AIROPN sits with OPEN (below).
        if (std::strcmp(s.name, "OPEN") == 0 || std::strcmp(s.name, "AIROPN") == 0) continue;
        const float d = hit_db<M>(s) - first;
        if (std::getenv("STRATA_LEVELS")) std::printf("%-6s %-7s %+5.1f dB\n", "", s.name, d);
        CHECK(d < within && d > -within);
    }
}

}  // namespace

TEST(sounds_snare_and_hat_presets_sit_near_the_factory_sound) {
    check_list_level<Snare>(MachineId::snare, 3.5f);
    check_list_level<Hat>(MachineId::hat, 3.5f);
    const float open_db = hit_db<Hat>(named(MachineId::hat, "OPEN"));
    const float air_db = hit_db<Hat>(named(MachineId::hat, "AIROPN"));
    CHECK(air_db - open_db < 1.5f && air_db - open_db > -1.5f);
}

// The signature sounds (2026-12-06) were fitted to reference one-shots that hold their squelch
// and brightness over the note, where the older ACID falls back to a dull thud within 100 ms (its
// sweep is 303-short). ACIDLD's held filter (SUS, FSU) keeps the top: more of a held C3's energy
// above 1 kHz in its second 100 ms than ACID's.
TEST(sounds_signature_acid_holds_its_squelch_where_acid_falls_away) {
    static float x[14400];
    auto late_top = [&](const char *name) {
        drum_hit<VaMono>(named(MachineId::va_mono, name), x, 14400, 48, 12000);
        return band_energy(x + 4800, 0, 4800, 1000.0f, true) / band_energy(x + 4800, 0, 4800, 1.0f, true);
    };
    const float acid = late_top("ACID"), held = late_top("ACIDLD");
    if (std::getenv("STRATA_LEVELS")) std::printf("ACID %.3f ACIDLD %.3f\n", double(acid), double(held));
    CHECK(held > 2.0f * acid);
}

// And each was level-matched to its list on a phrase (BS.1770, against the median of the older
// sounds that play the same part). Here the same phrases, through the machine alone (drum_hit's
// chain reads a VA's FDE byte as drive): a rolling 16th line at F2 on VA MONO, offbeat triads on
// VA POLY, loudest 400 ms. The new sounds sit within the older ones' spread, a few dB of their middle.
namespace {

template <class M>
float phrase_db(const SoundPreset &s, bool chords) {
    static float x[96000];
    TrackParams p{};
    for (int i = 0; i < 4; i++) {
        p.set(i, s.src[i]);
        p.set(4 + i, s.fltr[i]);
        p.set(8 + i, s.amp[i]);
        p.set(24 + i, s.asr[i]);
        p.set(28 + i, s.osc[i]);
    }
    M m;
    m.init(48000.0f);
    constexpr int kStep = 5714;   // a 16th at 126 BPM
    static const int kLine[16] = {41, 41, 53, 41, 44, 41, 53, 48, 41, 41, 51, 41, 44, 53, 41, 39};
    for (float &v : x) v = 0.0f;
    for (int b = 0; b < 96000 / 64; b++) {
        m.prepare(p);
        for (int k = 0; k < 16; k++) {
            const int at = chords ? (4 * (k / 2) + 2) * kStep : k * kStep;
            if (chords && (k & 1)) continue;
            if (at < b * 64 || at >= b * 64 + 64) continue;
            static const int kTriad[3] = {0, 3, 7};
            for (int v = 0; v < (chords ? 3 : 1); v++) {
                Trig t;
                t.note = uint8_t(chords ? 53 + kTriad[v] : kLine[k]);
                t.velocity = 100;
                t.frame = uint32_t(at - b * 64);
                t.gate_frames = uint32_t(chords ? kStep * 3 / 2 : kStep * 4 / 5);
                m.trigger(t);
            }
        }
        m.render_add(x + b * 64, 64);
    }
    double best = 0.0;
    for (int at = 0; at + 19200 <= 96000; at += 960) {
        double sum = 0.0;
        for (int i = at; i < at + 19200; i++) sum += double(x[i]) * double(x[i]);
        best = sum > best ? sum : best;
    }
    return float(10.0 * std::log10(best + 1e-20));
}

template <class M>
void check_signature_level(MachineId machine, bool chords, const char *const *older, int n_older,
                           const char *const *signature, int n_signature) {
    float lo = 1e9f, hi = -1e9f, mid = 0.0f;
    for (int i = 0; i < n_older; i++) {
        const float d = phrase_db<M>(named(machine, older[i]), chords);
        lo = d < lo ? d : lo;
        hi = d > hi ? d : hi;
        mid += d / float(n_older);
    }
    for (int i = 0; i < n_signature; i++) {
        const float d = phrase_db<M>(named(machine, signature[i]), chords);
        if (std::getenv("STRATA_LEVELS"))
            std::printf("%-6s %+5.1f dB (older %+5.1f to %+5.1f)\n", signature[i], double(d - mid),
                        double(lo - mid), double(hi - mid));
        CHECK(d > lo - 1.5f && d < hi + 1.5f);
        CHECK(d - mid < 4.0f && d - mid > -4.0f);
    }
}

}  // namespace

TEST(sounds_signature_synths_play_about_as_loud_as_their_lists) {
    static const char *const kMonoOld[] = {"ROLL", "ACID", "ACIDSQ", "FAT", "REESE", "PLUCK", "GLIDE", "RUBBER", "DUBBAS"};
    static const char *const kMonoNew[] = {"ACIDLD", "LADDER", "DRKRSE"};
    check_signature_level<VaMono>(MachineId::va_mono, false, kMonoOld, 9, kMonoNew, 3);
    static const char *const kPolyOld[] = {"STAB", "RAVE", "PLUCK", "DUBCHD", "TSTAB", "KEYS"};
    static const char *const kPolyNew[] = {"SUPRPL", "BIGSTB", "DEEPKY"};
    check_signature_level<VaPoly>(MachineId::va_poly, true, kPolyOld, 6, kPolyNew, 3);
}
