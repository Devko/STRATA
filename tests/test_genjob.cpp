// GEN off the audio path (core/genjob.hpp): the part written on a copy in the main context is
// the part the audio side would have written, it is taken only when nothing it read has moved,
// and the slot always comes back.
//
// Patterns and jobs are file-scope statics: a GenJob is about 16 KiB and CLAUDE.md caps a stack
// frame at 16 KiB.
#include "apprig.hpp"
#include "check.hpp"
#include "fakehost.hpp"

#include "generate.hpp"
#include "genjob.hpp"
#include "pattern.hpp"
#include "undo.hpp"

#include <cstddef>
#include <initializer_list>

using namespace strata;
using strata::test::fresh;
using strata::test::post;
using strata::test::pump;
using strata::test::put_trig;

namespace {

GenJob g_job;
Pattern g_direct;
Pattern g_live;
Pattern g_saved;

// A pattern with something on every track to generate around: a few trigs with notes, a chord
// note in the lock pool, and an odd length or two.
void seeded(Pattern &p) {
    pattern_init(p);
    p.seed = 0x2468ACEu;
    p.root = 9;
    p.scale = 1;
    for (int t = 0; t < kTracks; t++) {
        p.tracks[t].length = uint8_t(t == 3 ? 12 : 16);
        for (int s = t % 3; s < 16; s += 5) {
            p.tracks[t].steps[s].flags = kStepTrig;
            p.tracks[t].steps[s].note = uint8_t(40 + 3 * t + s);
        }
    }
}

// A band: a kick, a snare that is a clap, hats with OPN up, PERC on slices, two MONO lines (one
// with SUB, so the ensemble has a bass and an answer) and a POLY.
void band(GenTrackInfo (&info)[kTracks]) {
    const GenType types[kTracks] = {GenType::kick, GenType::snare, GenType::hats, GenType::perc,
                                    GenType::mono, GenType::mono, GenType::poly, GenType::mono};
    for (int t = 0; t < kTracks; t++) info[t] = GenTrackInfo{};
    for (int t = 0; t < kTracks; t++) info[t].type = types[t];
    info[1].clp = 90;
    info[2].opn = 40;
    info[3].slices = 8;
    info[4].sub = 100;
    info[7].skip = true;
}

void job_for(bool all, int track, const GenSettings &settings, uint32_t variant) {
    seeded(g_job.before);
    band(g_job.info);
    g_job.all = all;
    g_job.track = uint8_t(track);
    g_job.settings = settings;
    g_job.variant = variant;
    if (!all) g_job.info[track].skip = false;
    gen_job_run(g_job);
}

bool fits(const GenJob &job, const Pattern &live) {
    return gen_job_fits(job, job.all, int(job.track), job.settings, job.variant, live, job.info);
}

}  // namespace

// --- core ---------------------------------------------------------------------------------------

TEST(genjob_run_writes_what_generate_all_writes_on_the_live_pattern) {
    for (uint32_t variant = 1; variant <= 6; variant++) {
        const GenSettings settings = GenSettings::make(int(20 * variant - 10), 1 + int(variant % 3),
                                                       int(15 * variant), int(variant % 3));
        job_for(true, 0, settings, variant);
        seeded(g_direct);
        const int changed = generate_all(g_direct, g_job.info, settings, variant);
        CHECK_EQ(g_job.changed, changed);
        CHECK(pattern_same(g_job.after, g_direct));
        seeded(g_live);
        CHECK(pattern_same(g_job.before, g_live));                    // the copy is untouched
    }
}

TEST(genjob_run_writes_what_generate_track_writes_in_its_ensemble) {
    // Every track, the skipped one included (GEN writes its own track even when it is muted),
    // with the track's TYPE and its role read off the others.
    for (int track = 0; track < kTracks; track++) {
        for (uint32_t variant = 3; variant <= 5; variant++) {
            const GenSettings settings = GenSettings::make(70, 2, 40, 0);
            job_for(false, track, settings, variant);
            seeded(g_direct);
            GenTrackInfo info[kTracks];
            band(info);
            info[track].skip = false;
            const bool changed = generate_track(g_direct, track, info[track].type, settings,
                                                variant, gen_context(g_direct, info, track));
            CHECK_EQ(g_job.changed, changed ? 1 : 0);
            CHECK(pattern_same(g_job.after, g_direct));
        }
    }
}

TEST(genjob_run_reports_a_part_that_changed_nothing) {
    // NOTES on a KICK has nothing to write: no change, and `after` is the copy as it was.
    seeded(g_job.before);
    band(g_job.info);
    g_job.all = false;
    g_job.track = 0;
    g_job.settings = GenSettings::make(50, 1, 25, int(GenWhat::notes));
    g_job.variant = 9;
    gen_job_run(g_job);
    CHECK_EQ(g_job.changed, 0);
    CHECK(pattern_same(g_job.after, g_job.before));
}

TEST(genjob_pattern_same_sees_every_byte) {
    // A changed byte anywhere in the pattern, the last word and the padding before the seed
    // included, is a different pattern: a compare that stopped a word short would hand the audio
    // side a part written from a pattern it does not have.
    seeded(g_live);
    g_saved = g_live;
    CHECK(pattern_same(g_live, g_saved));
    auto *bytes = reinterpret_cast<unsigned char *>(&g_saved);
    for (size_t i = 0; i < sizeof(Pattern); i++) {
        bytes[i] = uint8_t(bytes[i] ^ 0x10u);
        CHECK(!pattern_same(g_live, g_saved));
        CHECK(!pattern_same(g_saved, g_live));
        bytes[i] = uint8_t(bytes[i] ^ 0x10u);
    }
    CHECK(pattern_same(g_live, g_saved));
    // And a field, through the struct: the seed, the last lock, a step's note.
    g_saved.seed++;
    CHECK(!pattern_same(g_live, g_saved));
    g_saved = g_live;
    g_saved.locks[kLockPool - 1].value++;
    CHECK(!pattern_same(g_live, g_saved));
    g_saved = g_live;
    g_saved.tracks[kTracks - 1].steps[kStepsPerTrack - 1].note++;
    CHECK(!pattern_same(g_live, g_saved));
}

TEST(genjob_fits_only_the_command_and_the_state_it_was_written_for) {
    const GenSettings settings = GenSettings::make(60, 2, 30, 0);
    job_for(false, 5, settings, 11);
    seeded(g_live);
    CHECK(fits(g_job, g_live));

    // The command: another kind, track, variant or knob.
    CHECK(!gen_job_fits(g_job, true, 5, settings, 11, g_live, g_job.info));
    CHECK(!gen_job_fits(g_job, false, 4, settings, 11, g_live, g_job.info));
    CHECK(!gen_job_fits(g_job, false, 5, settings, 12, g_live, g_job.info));
    CHECK(!gen_job_fits(g_job, false, 5, GenSettings::make(61, 2, 30, 0), 11, g_live, g_job.info));
    CHECK(!gen_job_fits(g_job, false, 5, GenSettings::make(60, 3, 30, 0), 11, g_live, g_job.info));
    CHECK(!gen_job_fits(g_job, false, 5, GenSettings::make(60, 2, 31, 0), 11, g_live, g_job.info));
    CHECK(!gen_job_fits(g_job, false, 5, GenSettings::make(60, 2, 30, 1), 11, g_live, g_job.info));

    // What it read of any track: each field of GenTrackInfo.
    for (int t = 0; t < kTracks; t++) {
        GenTrackInfo info[kTracks];
        for (int k = 0; k < 7; k++) {
            for (int i = 0; i < kTracks; i++) info[i] = g_job.info[i];
            GenTrackInfo &x = info[t];
            switch (k) {
                case 0: x.skip = !x.skip; break;
                case 1: x.type = x.type == GenType::kick ? GenType::snare : GenType::kick; break;
                case 2: x.sub++; break;
                case 3: x.clp++; break;
                case 4: x.opn++; break;
                case 5: x.slices++; break;
                default: x.zones = !x.zones; break;
            }
            CHECK(!gen_job_fits(g_job, false, 5, settings, 11, g_live, info));
        }
    }

    // The pattern: one trig more.
    g_live.tracks[2].steps[7].flags ^= kStepTrig;
    CHECK(!fits(g_job, g_live));

    // GEN ALL ignores the track it was posted with.
    job_for(true, 0, settings, 11);
    seeded(g_live);
    CHECK(gen_job_fits(g_job, true, 3, settings, 11, g_live, g_job.info));
}

// --- the engine's hand-over (app/engine.cpp, Engine::gen_offer) ----------------------------------

namespace {

Engine &eng() { return strata::test::engine(); }

Command gen_command(Cmd cmd, int track, uint32_t variant) {
    Command command;
    command.cmd = cmd;
    command.track = uint8_t(track);
    command.a = 70;
    command.b = 2;
    command.c = 40;
    command.d = uint8_t(GenWhat::both);
    command.u = variant;
    return command;
}

// A few trigs to write around, so a part that matches by chance is unlikely.
void some_beat() {
    for (int t = 0; t < kTracks; t++) {
        for (int s = t; s < 16; s += 6) put_trig(t, s);
    }
    pump();
}

// The live pattern after `command`, written by the audio side alone (no offer).
void written_in_audio(const Command &command) {
    fresh();
    some_beat();
    eng().commands().post(command);
    pump();
    g_direct = eng().pattern();
}

}  // namespace

TEST(engine_gen_offered_writes_the_same_part_as_the_audio_side) {
    for (const Cmd cmd : {Cmd::generate, Cmd::generate_all}) {
        for (int track = 0; track < kTracks; track++) {
            if (cmd == Cmd::generate_all && track > 0) break;
            const Command plain = gen_command(cmd, track, 20 + uint32_t(track));
            written_in_audio(plain);

            fresh();
            some_beat();
            const uint32_t taken = eng().gen_parts_taken();
            Command offered = plain;
            CHECK(eng().gen_offer(offered));
            CHECK_EQ(int(offered.e), int(kGenOffered));
            CHECK(eng().commands().post(offered));
            pump();
            CHECK_EQ(eng().gen_parts_taken(), taken + 1);
            CHECK(pattern_same(eng().pattern(), g_direct));
        }
    }
}

TEST(engine_gen_offered_keeps_one_undo_level_and_the_refusal) {
    fresh();
    some_beat();
    g_saved = eng().pattern();
    const uint8_t depth = eng().status().undo_depth.load(std::memory_order_relaxed);
    post(Cmd::undo_mark, 0, 0, uint8_t(GestureKind::paste), 1);
    Command command = gen_command(Cmd::generate_all, 0, 5);
    CHECK(eng().gen_offer(command));
    eng().commands().post(command);
    pump();
    CHECK_EQ(int(eng().status().undo_depth.load(std::memory_order_relaxed)), int(depth) + 1);
    CHECK(!pattern_same(eng().pattern(), g_saved));
    post(Cmd::undo);
    pump();
    CHECK(pattern_same(eng().pattern(), g_saved));

    // NOTES on the kick changes nothing: refused and NOTHING TO MUTATE, as written in audio.
    const uint32_t refused = eng().status().refused.load(std::memory_order_relaxed);
    const uint8_t unchanged = eng().status().mutate_unchanged.load(std::memory_order_relaxed);
    const uint32_t taken = eng().gen_parts_taken();
    command = gen_command(Cmd::generate, 0, 6);
    command.d = uint8_t(GenWhat::notes);
    CHECK(eng().gen_offer(command));
    eng().commands().post(command);
    pump();
    CHECK_EQ(eng().gen_parts_taken(), taken + 1);
    CHECK_EQ(eng().status().refused.load(std::memory_order_relaxed), refused + 1);
    CHECK_EQ(int(eng().status().mutate_unchanged.load(std::memory_order_relaxed)),
             int(uint8_t(unchanged + 1)));
    CHECK(pattern_same(eng().pattern(), g_saved));
}

namespace {
void a_trig_more() { put_trig(3, 9); }
}  // namespace

TEST(engine_gen_offered_from_a_pattern_that_moved_is_written_in_audio) {
    // An edit posted between the copy and the command (here: after the offer, before the
    // command, the order a quick hand gives): the copy is stale, so the audio side writes the
    // part on the pattern as it stands, exactly as it would have with no offer.
    for (const Cmd cmd : {Cmd::generate, Cmd::generate_all}) {
        const Command plain = gen_command(cmd, 3, 31);
        fresh();
        some_beat();
        a_trig_more();
        eng().commands().post(plain);
        pump();
        g_direct = eng().pattern();

        fresh();
        some_beat();
        const uint32_t taken = eng().gen_parts_taken();
        Command offered = plain;
        CHECK(eng().gen_offer(offered));
        a_trig_more();                                  // posted and applied before the command
        eng().commands().post(offered);
        pump();
        CHECK_EQ(eng().gen_parts_taken(), taken);       // not taken
        CHECK(pattern_same(eng().pattern(), g_direct));

        // And the slot came back: the next offer is taken.
        Command next = gen_command(cmd, 3, 32);
        CHECK(eng().gen_offer(next));
        eng().commands().post(next);
        pump();
        CHECK_EQ(eng().gen_parts_taken(), taken + 1);
    }
}

TEST(engine_gen_offered_with_a_track_that_changed_is_written_in_audio) {
    // A mute posted ahead of GEN ALL but applied after the copy was made: the copy's info says
    // track 2 plays, the audio side's says it is muted, so the part is written there and track
    // 2 is left alone, as with no offer.
    fresh();
    some_beat();
    post(Cmd::set_mute, 1, 0, 1, 0);
    eng().commands().post(gen_command(Cmd::generate_all, 0, 41));
    pump();
    g_direct = eng().pattern();

    fresh();
    some_beat();
    const uint32_t taken = eng().gen_parts_taken();
    post(Cmd::set_mute, 1, 0, 1, 0);                    // in the ring, not yet applied
    Command offered = gen_command(Cmd::generate_all, 0, 41);
    CHECK(eng().gen_offer(offered));
    eng().commands().post(offered);
    pump();
    CHECK_EQ(eng().gen_parts_taken(), taken);
    CHECK(pattern_same(eng().pattern(), g_direct));
    post(Cmd::set_mute, 1, 0, 0, 0);
    pump();
}

TEST(engine_gen_offer_waits_for_the_slot_and_hands_it_back_on_any_path) {
    fresh();
    some_beat();
    const uint32_t taken = eng().gen_parts_taken();

    // A second offer before the first command is taken: refused, and the command unmarked, so
    // the audio side writes that one itself. Both land, in order.
    Command first = gen_command(Cmd::generate, 0, 51);
    Command second = gen_command(Cmd::generate, 4, 52);
    second.e = 7;                                       // whatever was there is cleared
    CHECK(eng().gen_offer(first));
    CHECK(!eng().gen_offer(second));
    CHECK_EQ(int(second.e), 0);
    eng().commands().post(first);
    eng().commands().post(second);
    pump();
    CHECK_EQ(eng().gen_parts_taken(), taken + 1);
    g_saved = eng().pattern();
    written_in_audio(gen_command(Cmd::generate, 0, 51));
    eng().commands().post(gen_command(Cmd::generate, 4, 52));
    pump();
    CHECK(pattern_same(eng().pattern(), g_saved));

    // A post that failed: withdrawn, the slot is the main context's again.
    fresh();
    some_beat();
    Command lost = gen_command(Cmd::generate_all, 0, 53);
    CHECK(eng().gen_offer(lost));
    eng().gen_withdraw();
    Command again = gen_command(Cmd::generate_all, 0, 54);
    CHECK(eng().gen_offer(again));
    eng().commands().post(again);
    pump();
    CHECK_EQ(eng().gen_parts_taken(), taken + 2);

    // A marked command the engine refuses before GEN runs (a track out of range): the slot
    // still comes back.
    Command refused = gen_command(Cmd::generate, 2, 55);
    CHECK(eng().gen_offer(refused));
    refused.track = kTracks;
    eng().commands().post(refused);
    pump();
    Command after = gen_command(Cmd::generate, 2, 56);
    CHECK(eng().gen_offer(after));
    eng().commands().post(after);
    pump();
    CHECK_EQ(eng().gen_parts_taken(), taken + 3);

    // A marked command with nothing in the slot (never offered): written in audio.
    Command stray = gen_command(Cmd::generate, 1, 57);
    stray.e = kGenOffered;
    eng().commands().post(stray);
    pump();
    CHECK_EQ(eng().gen_parts_taken(), taken + 3);

    // Only GEN's commands are offered.
    Command other;
    other.cmd = Cmd::mutate;
    CHECK(!eng().gen_offer(other));
}
