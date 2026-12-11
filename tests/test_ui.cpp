// The UI: modes, gestures, the encoder routing and the unsaved-changes mark.
//
// `app/app.hpp` holds the App class -- every mode, every gesture, every encoder binding -- and
// until it was a header none of it was in this suite: `ENAGA_APP(Strata)` defines the package's
// entry points, so `host/Makefile` cannot compile the translation unit that holds them, and the
// class lived there too. The emulator could press one key and nothing else (`emulate.py` exposes
// `--key`: no pads, no encoders), so a review of `app/` is what found the bugs below rather than
// a test. This file drives the same class the unit runs, through the same entry points Enaga
// calls, with no `#ifdef` anywhere in it.
//
// ## Why this file does not use the rig's Engine
//
// `tests/apprig.hpp` owns one Engine and one Storage because `Engine::init` takes about 85 MiB.
// `Strata` owns BOTH BY VALUE as private members and takes them in its own `init()`, so a test of
// the App cannot borrow the rig's pair: `pump()` there drives the rig's engine, and the App would
// sit beside it doing nothing. So there is one App for this whole file, `init()` runs once, and
// `pump()` below drives ITS two contexts -- `audio()` then `update()`, which is the order Enaga
// calls them in. That is 85 MiB more in the test binary, once, which is the price of testing the
// object the unit actually runs. `peak_of` and the fake host are shared as before.
//
// ## How the state is read
//
// Through `strata::test::UiProbe`, the one friend `app/app.hpp` declares. The UI state a gesture
// leaves behind -- the held step, the selection, the mode -- has no accessor because nothing in
// the app needs one, and a friend is cheaper than sixteen test-only accessors. Everything else is
// read the way the app itself reads it: pattern memory through `Engine`, the card through
// `Storage` and `FakeHost`, the clock through `FakeHost`.
//
// What is NOT checkable here: anything about how it FEELS -- whether a gesture is findable,
// whether a hold is long enough, whether the LED language reads at a glance. `FakeHost::t_text`
// draws nothing and `t_led` only counts, so the screen is checked by its pixels (the grid test at
// the end) and the LEDs are not checked at all. docs/UNIT_CHECKLIST.md carries those.
#include "app.hpp"

#include "apprig.hpp"
#include "check.hpp"
#include "starterpack.hpp"
#include "zones.hpp"
#include "fakehost.hpp"
#include "stepnotes.hpp"

#include <enaga/abi.h>
#include <enaga/clock.hpp>
#include <enaga/files.hpp>
#include <enaga/wav.hpp>

#include <cstdlib>
#include <chrono>
#include <cstring>

using strata::test::FakeHost;
using strata::test::peak_of;

// --- the probe -------------------------------------------------------------
//
// Read-only, static, and the only thing in the build that touches these members.

namespace strata::test {

struct UiProbe {
    static Engine &engine(Strata &app) { return app.engine_; }
    // The live strip's words: drawn in the small font, which the fake host does not record.
    static bool live_strip(Strata &app, char *line) { return app.live_strip(line); }
    static Storage &storage(Strata &app) { return app.storage_; }
    // The output's history as the scopes read it, and whether this frame copied it.
    static const ScopeHistory &scope_history(Strata &app) { return app.scope_history_; }
    static bool scope_drained(const Strata &app) { return app.scope_drained_; }

    static int mode(const Strata &app) { return int(app.mode_); }
    // Straight to an EDIT page, for a page the keys step over on this machine (a drum's ENV).
    static void set_param_page(Strata &app, int page) { app.param_page_ = page; }
    // REL ALL and LEN ALL back to rest, the UI's knob positions and the engine's both: a test that
    // turns FUNC + A or B in PERFORM (the input audit does) would leave them for the next.
    static void moves_to_rest(Strata &app) {
        app.rel_all_ = 0;
        app.len_all_ = 0;
        app.post(Cmd::set_move_all, 0, 0, 0, 0);
        app.post(Cmd::set_move_all, 0, 0, 1, 0);
        app.rnd_unit_ = kLiveRndOff;                 // LIVE RND off, every track armed
        app.rnd_armed_ = kLiveRndAllTracks;
        app.rnd_armed_chosen_ = false;
        app.post(Cmd::set_live_rnd, 0, 0, kLiveRndOff, kLiveRndAllTracks);
        app.energy_ = 0;                             // ENERGY to rest
        app.post(Cmd::set_energy, 0, 0, 0);
        app.transpose_ = 0;                          // TRANSPOSE to rest, in scale steps
        app.transpose_semis_ = false;
        app.post(Cmd::set_transpose, 0, 0, 0, 0);
        app.vari_ = 0;                               // VariSpeed to rest
        app.vari_set_ = 0;
        app.post(Cmd::set_varispeed, 0, 0, 0);
    }
    static int vari(const Strata &app) { return app.vari_; }
    // VariSpeed's turn as PERFORM's FUNC + C makes it, from any screen: the tests of what it does
    // to the clock run on GRID, where VALUE is the tempo.
    static void vari_turn(Strata &app, int delta) { app.vari_turn_by(delta); }
    static int rel_all_knob(const Strata &app) { return app.rel_all_; }
    static int len_all_knob(const Strata &app) { return app.len_all_; }
    static int rnd_unit(const Strata &app) { return app.rnd_unit_; }
    static int transpose_keys(const Strata &app) { return app.transpose_; }
    static int selected(const Strata &app) { return app.selected_; }
    static int page(const Strata &app) { return app.page_; }
    static int param_page(const Strata &app) { return app.param_page_; }
    static int mixer_bank(const Strata &app) { return app.mixer_bank_; }
    static void mixer_knob(Strata &app, int slot, char *name, char *value, bool &empty) {
        app.mixer_knob_parts(slot, name, value, empty);
    }
    static void mixer_knob_parts(Strata &app, int slot, char *name, char *value, bool &empty) {
        app.mixer_knob_parts(slot, name, value, empty);
    }
    static int shown_bank(const Strata &app) { return app.shown_bank_; }

    static int held_step(const Strata &app) { return app.held_step_; }
    static int held_key(const Strata &app) { return app.held_key_; }
    static bool held_used(const Strata &app) { return app.held_used_; }
    static int range_first(const Strata &app) { return app.range_first_; }
    static int range_last(const Strata &app) { return app.range_last_; }
    static bool step_page(const Strata &app) { return app.step_page_; }
    static int page_step(const Strata &app) { return app.page_step_; }

    static bool rec(const Strata &app) { return app.rec_; }
    static bool mute_mode(const Strata &app) { return app.mute_mode_; }
    static bool note_repeat_mode(const Strata &app) { return app.note_repeat_mode_; }
    static int scene_holding(const Strata &app) { return app.scene_holding_; }
    static int keys_octave(const Strata &app) { return app.keys_octave_; }
    static int pad_held_note(const Strata &app, int pad) { return app.pad_held_note_[pad]; }
    static int pad_note(const Strata &app, int pad) { return app.pad_note(pad); }
    static bool fill_held(const Strata &app) { return app.fill_held_; }
    static int stutter_raw(const Strata &app) { return app.stutter_raw_; }
    static RepeatLength repeat_length(const Strata &app) { return app.repeat_length_; }
    static int macro_learn(const Strata &app) { return app.macro_learn_; }

    static const char *notice(const Strata &app) { return app.notice_; }
    // BENCH (app/ui_bench.hpp).
    static bool bench_running(const Strata &app) { return app.bench_running(); }
    static int bench_bars(const Strata &app) { return app.bench_bars_; }
    static int bench_case(const Strata &app) { return app.bench_case_; }
    static bool tune_notes(const Strata &app) { return app.tune_notes_; }
    static void notes_view_on(Strata &app) { app.tune_notes_ = true; }   // as a fresh start
    static bool notice_showing(const Strata &app) { return app.notice_showing(); }

    static int pressure_pad(const Strata &app) { return app.pressure_pad_; }
    static int take_bars_index(const Strata &app) { return app.take_bars_index_; }
    static int take_armed_bars(const Strata &app) { return app.take_armed_bars_; }
    static int take_threshold(const Strata &app) { return app.take_threshold_; }
    static int take_source(const Strata &app) { return app.take_source_; }
    static int resample_track(const Strata &app) { return app.resample_track_; }
    static int take_offer(const Strata &app) { return app.take_offer_; }
    static void set_take_source(Strata &app, int index) { app.take_source_ = index; }
    static uint8_t macro_knob(const Strata &app, int macro) {
        return app.macro_position_[macro];
    }

    static uint32_t tempo_tenths(const Strata &app) { return app.tempo_tenths_; }
    static bool clock_refused(const Strata &app) { return app.clock_refused_; }
    static bool stop_armed(const Strata &app) { return app.stop_armed_; }
    static bool project_setup(const Strata &app) { return app.project_setup(); }
    static int project_page(const Strata &app) { return int(app.project_page_); }
    static int kit_cursor(const Strata &app) { return app.kit_cursor_; }
    static int sample_cursor(const Strata &app) { return app.sample_cursor_; }
    static int chain_cursor(const Strata &app) { return app.chain_cursor_; }
    static bool section_view(const Strata &app) { return app.section_view(); }
    static int8_t energy(const Strata &app) { return app.energy_; }
    static int pattern_field(const Strata &app) { return app.pattern_field_; }
    static int slot_cursor(const Strata &app) { return app.slot_cursor_; }
    static int macro_selected(const Strata &app) { return app.macro_selected_; }
    static int quantize(const Strata &app) { return app.quantize(); }
    static int menu_cursor(const Strata &app) { return app.menu_cursor_; }
    static bool track_menu(const Strata &app) { return app.track_menu_; }
    static int track_menu_cursor(const Strata &app) { return app.track_menu_cursor_; }
    static bool zones_view(const Strata &app) { return app.zones_view_; }
    static bool file_menu(const Strata &app) { return app.file_menu_; }
    static bool prep_view(const Strata &app) { return app.prep_view_; }
    // ZONES' and PREP's one write of a zone field, on the zone under ZONES' cursor.
    static void zone_write(Strata &app, ZoneField field, uint32_t value) { app.zone_write(field, value); }
    static int help_screen(const Strata &app) { return int(app.help_place().screen); }
    static int prep_zone(const Strata &app) { return app.prep_zone_; }
    static int prep_zoom(const Strata &app) { return app.prep_zoom_; }
    static int prep_page(const Strata &app) { return app.prep_page_; }
    static int prep_point(const Strata &app) { return app.prep_point_; }
    static int zone_cursor(const Strata &app) { return app.zone_cursor_; }
    static PerfFx perf_picked(const Strata &app) { return app.perf_picked_; }
    static uint8_t perf_amount(const Strata &app) { return app.perf_amount_; }
    static uint8_t loop_mix(const Strata &app) { return app.loop_mix_; }
    static bool func_help(const Strata &app) { return app.func_help_showing(); }
    static bool verdict_free(const Strata &app) { return app.verdict_keys_free(); }
    static bool mutation_pending(const Strata &app) { return app.mutation_pending_; }
    static PerfGlide glide(const Strata &app) { return app.perf_glide_; }
    static void set_glide(Strata &app, PerfGlide glide) {
        app.perf_glide_ = glide;
        app.perf_riding_ = false;
        app.loop_riding_ = false;
        app.perf_hold_step_ = -1;
        app.perf_hold_on_ = false;
        app.perf_release_lets_go_ = false;
        app.lock_press_ = false;
    }
    // Every cursor, page, setting and armed second press of the UI back to what a fresh start
    // has (app/app.hpp's initialisers), for `fresh()`. A test that left PROJECT on its PATTERN
    // page, the pattern field on a swing, the slot cursor on A06 or the take on track 1 handed it
    // to whichever test ran next: invisible in the suite's own order, a few dozen failures in a
    // shuffled one. The modes and held keys are put back by `fresh()`'s own key presses, and the
    // engine's side of the macros, morph, repeat and take by its posts.
    static void view_to_defaults(Strata &app) {
        app.shown_bank_ = 0;
        app.bench_bars_ = kBenchBarsDefault;   // SETUP's D
        app.sel_left_down_ = false;         // a screen key a test left down (TRANSPOSE's reset)
        app.sel_right_down_ = false;
        app.count_in_armed_ = 0;            // a count-in armed by the last test's PLAY
        app.queue_mode_ = QueueMode::end_of_pattern;
        app.echo_ = Echo::none;
        app.notice_ = nullptr;
        app.mutate_track_ = 0;
        app.freeze_bars_index_ = 0;
        app.loop_bars_index_ = 2;
        app.perf_picked_ = PerfFx::none;
        app.perf_fx_ = PerfFx::none;
        app.perf_amount_ = 0;
        app.loop_mix_ = 0;
        app.perf_step_keys_ = 0;
        app.value_alone_ = false;
        for (int k = 0; k <= Strata::kValueKnob; k++) {   // no layer held from the last test's turn
            app.knob_turned_[k] = false;
            app.knob_moves_[k] = false;
        }
        app.tap_ = TapTempo{};            // a tap count the last test left half done
        app.nudge_ = Nudge{};
        app.len_repeat_key_ = -1;
        app.rolling_pads_ = 0;
        app.mutation_pending_ = false;
        app.step_edit_pads_ = 0;
        for (int i = 0; i < kPianoPads; i++) app.pad_held_note_[i] = -1;
        app.macro_learn_ = -1;
        app.learn_ended_ = false;
        app.scene_holding_ = -1;
        app.macro_selected_ = 0;
        app.take_bars_index_ = 0;
        app.resample_track_ = -1;
        app.take_offer_ = -1;
        app.take_from_track_ = -1;
        app.take_source_ = 0;
        app.take_level_ = ENAGA_INPUT_NORMAL;
        app.take_threshold_ = 0;          // AUTO REC OFF (the RESAMPLE audit turns D)
        app.take_auto_ = false;
        app.take_free_ = false;
        app.input_applied_ = false;
        app.pressure_pad_ = -1;
        app.pressure_sent_ = 0;
        for (int m = 0; m < kMacros; m++) app.macro_position_[m] = 0;
        app.morph_ = 0;
        app.repeat_held_ = false;
        app.repeat_length_ = RepeatLength::sixteenth;
        app.repeat_audio_ = false;
        app.repeat_pitch_ = false;
        app.stutter_keys_ = 0;
        app.stutter_raw_ = -1;
        app.stutter_step_ = 0;
        app.stutter_tracks_ = 0xFF;
        app.auto_fill_ = AutoFill::off;
        app.mutation_ = Mutation::velocity;
        app.mutate_amount_ = 50;
        app.mutate_variant_ = 1;
        app.keys_octave_ = 0;
        app.euclid_hits_ = 4;
        app.euclid_steps_ = 16;
        app.euclid_rotation_ = 0;
        app.param_page_ = int(Page::src);
        app.mixer_bank_ = 0;
        app.project_page_ = Strata::ProjectPage::slots;
        app.chain_cursor_ = 0;
        app.section_open_ = false;
        app.section_page_ = 0;
        app.section_ok_held_ = false;
        app.pattern_field_ = 0;
        app.project_cursor_ = 0;
        app.project_seek_ = false;
        app.projects_reread_ = false;
        app.open_armed_ = -1;
        app.projects_op_reread_ = false;
        app.delete_armed_ = -1;
        app.delete_oks_ = 0;
        app.slot_cursor_ = 0;
        app.slot_menu_ = false;
        app.slot_menu_cursor_ = 0;
        app.slot_ok_held_ = false;
        app.track_menu_ = false;
        app.track_menu_cursor_ = 0;
        app.track_ok_held_ = false;
        app.clip_bank_ = 0;
        app.clip_slot_ = -1;
        app.slot_armed_ = Strata::SlotAction::none;
        app.menu_return_ = Mode::grid;
        app.menu_cursor_ = 0;
        app.track_menu_ = false;
        app.track_menu_cursor_ = 0;
        app.track_ok_held_ = false;
        app.help_page_ = 0;
        app.zones_view_ = false;
        app.prep_view_ = false;
        app.prep_hear_note_ = -1;
        app.prep_norm_scan_ = false;
        app.zone_cursor_ = 0;
        app.zone_remove_armed_ = -1;
        app.zone_preview_note_ = -1;
        app.zones_return_ = false;
        app.zone_target_ = -1;
        app.zone_target_track_ = -1;
        app.replace_armed_ = -1;
        app.chain_remove_armed_ = -1;
        app.card_armed_ = Strata::CardAction::none;
        app.kit_cursor_ = 0;
        app.sample_cursor_ = 0;
        app.sample_seek_ = false;
        app.samples_return_ = Mode::edit;
        app.audition_row_ = -1;
        app.sound_cursor_ = 0;
        app.sound_track_ = -1;
        app.sound_clip_ = Strata::SoundClip{};
        app.sound_entry_slot_ = -1;
        app.sound_delete_armed_ = -1;
        app.sounds_return_ = Mode::edit;
        app.kit_armed_ = Strata::KitAction::none;
        app.stop_armed_ = false;
        app.field_page_ = 0;
        for (int t = 0; t < kTracks; t++) app.muted_[t] = false;
        // MUTE MODE off. fresh() taps MUTE to turn it off, but in KEYS that pad is a piano key,
        // so a test that ended in KEYS with FUNC + MUTE (the audit does) left it on, and the
        // next test's STEP keys recalled mute states.
        app.mute_mode_ = false;
        app.click_on_ = false;         // the metronome (fresh() posts the engine's off)
        app.cpu_max_ = 0;              // MAX holds since the last PLAY, which may be tests ago
    }
    static bool perf_riding(const Strata &app) { return app.perf_riding_; }
    static uint16_t morph_knob(const Strata &app) { return app.morph_; }
    static const char *lock_mark(const Strata &app) { return app.lock_mark(); }
    static uint8_t pad_r(const Strata &app, int pad) { return app.leds_.pad_r[pad]; }
    static uint8_t step_green(const Strata &app, int i) { return app.leds_.step_green[i]; }
    static uint8_t step_red(const Strata &app, int i) { return app.leds_.step_red[i]; }
    static uint8_t pad_g(const Strata &app, int pad) { return app.leds_.pad_g[pad]; }
    static uint8_t pad_b(const Strata &app, int pad) { return app.leds_.pad_b[pad]; }
    static uint8_t key_red(const Strata &app, int code) { return app.leds_.key_red[code]; }
    static uint8_t key_green(const Strata &app, int code) { return app.leds_.key_green[code]; }
    static uint32_t cpu_max(const Strata &app) { return app.cpu_max_; }
    static uint32_t sweeps(const Strata &app) { return app.sweeps_; }
    static uint32_t sweep_ms() { return Strata::kSweepMs; }
    static int project_cursor(const Strata &app) { return app.project_cursor_; }
    static bool name_entry_open(const Strata &app) { return app.name_entry_.active(); }
    static const char *name_entry_text(Strata &app) { return app.name_entry_.text(); }
};

// The screen keys to an EDIT page; a page this machine does not have (the keys step over it, so
// they never land there) is set straight, as a track changed under it would leave it.
inline void goto_edit_page(Strata &app, Page page) {
    for (int i = 0; i < 8 && UiProbe::param_page(app) != int(page); i++) {
        app.on_key(ENAGA_KEY_SELECT_RIGHT, true);
        app.on_key(ENAGA_KEY_SELECT_RIGHT, false);
    }
    if (UiProbe::param_page(app) != int(page)) UiProbe::set_param_page(app, int(page));
}

}  // namespace strata::test

using strata::test::UiProbe;
using strata::test::goto_edit_page;

namespace {

constexpr int kBlk = int(ENAGA_BLOCK_FRAMES);
constexpr int kStereo = 2 * kBlk;

// Parameter 11 is LVL on every machine (dsp/track.hpp), which is what `fresh()` turns up so that
// a track can be heard at all.
constexpr int kLvl = 11;

float g_out[kStereo];
uint32_t g_ms = 0;
uint8_t g_pixels[enaga::Canvas::width * enaga::Canvas::height];

// The one App. A function-local static so that `init()` -- 85 MiB and a card read -- happens on
// the first test that asks for it and not before `FakeHost::reset()` has wiped the card.
Strata &the_app() {
    static Strata app;
    return app;
}

Engine &app_engine() { return UiProbe::engine(the_app()); }
Storage &app_storage() { return UiProbe::storage(the_app()); }

// One audio block and then one pass of the main context, which is the order `App::audio` and
// `App::update` really run in. Returns the loudest sample of the blocks it rendered.
//
// Both sides have to be driven by hand for the reason tests/apprig.hpp gives: `service()` waits
// while the command ring is non-empty -- that is how a save is deferred past every pending edit
// -- and only `Engine::process` drains it, so a test that calls one without the other waits for
// ever. A millisecond per block is about real time (a block is 1.33 ms), which matters because
// `notice_showing()` is a deadline in milliseconds.
float pump(int blocks = 1) {
    Strata &app = the_app();
    float peak = 0.0f;
    for (int b = 0; b < blocks; b++) {
        for (int i = 0; i < kStereo; i++) g_out[i] = 0.0f;
        app.audio(nullptr, g_out, uint32_t(kBlk));
        const float block_peak = peak_of(g_out, kStereo);
        if (block_peak > peak) peak = block_peak;
        app.update(g_ms);
        g_ms += 1;
        FakeHost::the().complete_loads();
        FakeHost::the().worker_slice();
        // A frame every 50 ms, as Enaga draws them: a project load or save waits for its banner
        // to be on the screen (app/ui_lights.hpp, service_banner).
        if (g_ms % 50u == 0) {
            enaga::Canvas canvas(g_pixels);
            app.draw(canvas);
        }
    }
    return peak;
}

// Wait for a card job to start and then finish, exactly as tests/apprig.hpp's does and for the
// same reason: a request only sets a flag, and the job does not begin until `service()` finds the
// ring drained.
bool pump_until_idle(int limit = 4000) {
    bool started = false;
    // A background job that starts and ends inside one pump (a load whose first file is not
    // there) counts as started: the screen never saw it busy, but it ran.
    const int starts = FakeHost::the().worker_starts();
    for (int i = 0; i < limit; i++) {
        pump();
        // A banner up is a job asked for and waiting for its frame (service_banner): not done.
        const bool waiting = app_storage().banner_text() != nullptr;
        if (app_storage().busy_text() != nullptr || FakeHost::the().worker_starts() != starts) {
            started = true;
        }
        if (app_storage().busy_text() != nullptr || waiting) {
        } else if (started && FakeHost::the().pending_loads() == 0 &&
                   !FakeHost::the().worker_active()) {
            return true;
        }
    }
    return false;
}

// A command straight into the app's own ring, for the two things the UI cannot do: hand the
// engine a whole project, and cut the tails the test before left ringing.
void post_cmd(Cmd cmd, uint8_t a = 0, uint8_t b = 0, uint8_t c = 0) {
    Command command;
    command.cmd = cmd;
    command.a = a;
    command.b = b;
    command.c = c;
    app_engine().commands().post(command);
}

// One addressed to a track, which `post_cmd`'s bytes do not carry.
void post_cmd_track(Cmd cmd, int track, uint8_t a = 0, uint8_t b = 0, uint8_t c = 0) {
    Command command;
    command.cmd = cmd;
    command.track = uint8_t(track);
    command.a = a;
    command.b = b;
    command.c = c;
    app_engine().commands().post(command);
}

// The morph position, which is a `u` field rather than the a/b/c bytes above.
void post_cmd_morph(uint32_t at) {
    Command command;
    command.cmd = Cmd::set_morph;
    command.u = at;
    app_engine().commands().post(command);
}

void key(int code) {                       // a tap: press and release
    the_app().on_key(code, true);
    the_app().on_key(code, false);
}

void shift_key(int code) {                 // F1 + that key, F1 released after
    the_app().on_key(ENAGA_KEY_F1, true);
    the_app().on_key(code, true);
    the_app().on_key(code, false);
    the_app().on_key(ENAGA_KEY_F1, false);
}

// HOME double-tapped is KEYS (docs/CONTROLS.md). From GRID one more press would leave KEYS
// again, so this presses until it is there.
void open_keys() {
    for (int i = 0; i < 3 && UiProbe::mode(the_app()) != int(Mode::keys); i++) key(ENAGA_KEY_F4);
}

// The FUNC menu's rows, in order (app/ui_perfmix.hpp, MenuItem).
enum MenuRow : int { kMenuSave, kMenuGenAll, kMenuJam, kMenuArr, kMenuCatch, kMenuStems,
                     kMenuArrUndo, kMenuSaveAs,
                     kMenuOpen, kMenuKits, kMenuNew, kMenuReload, kMenuClear, kMenuDemo,
                     kMenuClick, kMenuCountIn, kMenuRecMode, kMenuQuantize, kMenuAutofill,
                     kMenuGlide, kMenuTranspose, kMenuLoopLen, kMenuChain, kMenuSong,
                     kMenuProgOut, kMenuTempoGuard, kMenuKeysLayout,
                     kMenuRowCount };

// GRID's track menu's rows, in order (app/ui_trackmenu.hpp, TrackRow).
enum TrackMenuRow : int { kTrackGenerate, kTrackType, kTrackDensity, kTrackRange, kTrackLeap, kTrackWhat,
                          kTrackEvolve, kTrackMode, kTrackMutation, kTrackAmount, kTrackKeep,
                          kTrackHome, kTrackSpeed, kTrackPlay, kTrackFreeze, kTrackSample,
                          kTrackZones, kTrackPrep, kTrackCapture, kTrackRowCount };

// FUNC + HOME, then DOWN to `row`: the cursor starts on SAVE each time the menu opens.
void menu_to(int row) {
    if (UiProbe::mode(the_app()) == int(Mode::menu)) key(ENAGA_KEY_CLR);
    shift_key(ENAGA_KEY_F4);
    for (int i = 0; i < row; i++) key(ENAGA_KEY_DOWN);
}

// GRID's track menu on `row`: HOME to GRID if it is elsewhere, hold OK, then DOWN to the row
// (the menu keeps its row between openings, so this walks by the cursor, not a count).
void track_menu_to(int row) {
    Strata &app = the_app();
    if (UiProbe::track_menu(app)) key(ENAGA_KEY_CLR);
    if (UiProbe::mode(app) != int(Mode::grid) || UiProbe::step_page(app)) {
        g_ms += 1000;                          // not a double tap (KEYS)
        pump();
        key(ENAGA_KEY_F4);
    }
    app.on_key(ENAGA_KEY_OK, true);
    pump(600);
    app.on_key(ENAGA_KEY_OK, false);
    pump(2);
    CHECK(UiProbe::track_menu(app));
    for (int i = 0; i < kTrackRowCount && UiProbe::track_menu_cursor(app) != row; i++) {
        key(ENAGA_KEY_DOWN);
    }
    CHECK_EQ(UiProbe::track_menu_cursor(app), row);
}

// Open the menu on `row` and press OK once.
void menu_run(int row) {
    menu_to(row);
    key(ENAGA_KEY_OK);
}

// A setting row: OK steps it once, then CLR closes the menu, back to the screen it opened over.
void menu_toggle(int row) {
    menu_run(row);
    key(ENAGA_KEY_CLR);
}

void step_down(int raw) { the_app().on_key(ENAGA_KEY_STEP1 + raw, true); }
void step_up(int raw) { the_app().on_key(ENAGA_KEY_STEP1 + raw, false); }

const Step &step_of(int track, int step) {
    return app_engine().pattern().tracks[track].steps[step];
}

bool trig_at(int track, int step) { return (step_of(track, step).flags & kStepTrig) != 0; }

void post_cmd_track_param(int track, int param, uint8_t value) {
    Command command;
    command.cmd = Cmd::set_param;
    command.track = uint8_t(track);
    command.a = uint8_t(param);
    command.b = value;
    app_engine().commands().post(command);
}

int locks_on_track(int track) {
    int total = 0;
    for (int s = 0; s < kStepsPerTrack; s++) total += int(step_of(track, s).lock_count);
    return total;
}

uint8_t undo_depth() {
    return app_engine().status().undo_depth.load(std::memory_order_relaxed);
}

// The parameter index encoder A writes on the page that is showing. Read rather than assumed, so
// that a test does not depend on which parameter page a test before it left open.
int encoder_param(int encoder) {
    return page_first(Page(UiProbe::param_page(the_app()))) + encoder;
}

// What a knob click leaves behind: `base` plus `delta`, unless the parameter is the machine's
// TUN or PIT, where a click is a SEMITONE and the engine steps to the nearest note (core/
// tuning.hpp, Cmd::lock_delta and Cmd::param_delta). A test that hard-codes "base + delta" on
// encoder A passes only while a test before it happens to leave a page open whose first
// parameter is not the tuning one -- which is how two tests here passed in the suite's order
// and failed alone, and in a 64-shard run on Roland's PC (2026-11-23).
int knob_result(int track, int param, int base, int delta) {
    const uint8_t machine = app_engine().machine_id(track);
    if (tune_param(machine) == param) return int(tune_step(machine, uint8_t(base), delta));
    const int value = base + delta;
    return value < 0 ? 0 : (value > 127 ? 127 : value);
}

// Back to a known state, by the keys and pads that do it rather than by writing the fields: F4 is
// the production path that closes the step page and drops a hold, and a fresh single STEP press is
// the one that drops a selection. Then a blank project, as tests/apprig.hpp's `fresh()` does it --
// `Engine::init` loads the default beat once, and a test that inherited it would also inherit
// whatever the test before it did to it.
Strata &fresh() {
    FakeHost &host = FakeHost::the();
    host.reset();

    Strata &app = the_app();
    static bool ready = false;
    if (!ready) {
        ready = app.init();
        CHECK(ready);
    }

    // A card SWAP, not just "a card is there": `reset()` wiped the card without telling Storage,
    // which is what pulling an SD card does on the unit, and the transition is what clears its
    // "the project is complete on the card" flag.
    app.on_card(false);
    app.on_card(true);

    // Every modifier up, every held pad released.
    app.on_key(ENAGA_KEY_F1, false);
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);
    app.on_pad_release(1);                 // FILL
    app.on_pad_release(5);                 // MUTE: a test may end with it down (it toggles on press)
    app.on_pad_release(3);                 // REPEAT
    app.on_pad_release(7);                 // scene A
    app.on_pad_release(9);                 // scene B
    app.on_pad_release(11);                // THROW
    app.on_pad_release(13);                // MUTATE (a held freeze)
    app.on_key(ENAGA_KEY_PUSH_D, false);   // a held tape stop
    if (UiProbe::mute_mode(app)) {         // the MUTE pad is a toggle, so it takes another press
        app.on_pad_press(5, 100);
        app.on_pad_release(5);
    }
    if (UiProbe::note_repeat_mode(app)) {  // FUNC + FILL is a toggle too
        app.on_key(ENAGA_KEY_F1, true);
        app.on_pad_press(1, 100);
        app.on_pad_release(1);
        app.on_key(ENAGA_KEY_F1, false);
    }
    if (UiProbe::rec(app)) key(ENAGA_KEY_F2);
    UiProbe::notes_view_on(app);           // NOTE view is UI state, not saved: on at every start
    // FX GLIDE off, so a mixer change lands at once as it did before the glide: a test of the
    // glide turns it on itself (UiProbe::set_glide). And no ride or held STEP left running.
    UiProbe::set_glide(app, PerfGlide::off);
    UiProbe::moves_to_rest(app);
    // The performance mixer off and any loop thrown away: push VALUE + CLR, twice.
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    key(ENAGA_KEY_CLR);
    pump();
    key(ENAGA_KEY_CLR);
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);

    // HOME after the last test's HOME must not be a double tap (which is KEYS), and nor must the
    // test's own first HOME after this one: a second apart, as the app's clock sees it.
    g_ms += 1000;
    pump();
    key(ENAGA_KEY_F4);                     // GRID: closes the step page and drops any hold
    g_ms += 1000;
    pump();
    // Step page 1 of 4. The pad-row keys go round the four, so walk until it is there.
    for (int i = 0; i < 4 && UiProbe::page(app) != 0; i++) key(ENAGA_KEY_OCTAVE_LEFT);
    step_down(0);                          // a fresh single press drops any selection...
    step_up(0);                            // ...and its release toggles a trig, wiped below
    app.on_pad_press(0, 100);              // track 1 selected
    app.on_pad_release(0);
    // Then every cursor, page and setting of the UI, which the presses above do not reach
    // (UiProbe::view_to_defaults says why).
    UiProbe::view_to_defaults(app);

    // Drain what those presses posted BEFORE the project is replaced. The other order looks the
    // same and is not: the commands are applied to `project_.live()`, which is the memory
    // `project_for_load` hands out, so a toggle still in the ring lands on the blank pattern
    // AFTER it was blanked and the next test starts with a trig it did not put down.
    pump(2);

    // A blank project with a kit that can make a sound. `project_init` zeroes the kit, so LVL is 0
    // on every track and the whole instrument is silent -- correct for a blank project and useless
    // as a starting point.
    Project &incoming = app_engine().project_for_load();
    project_init(incoming);
    for (int t = 0; t < kTracks; t++) {
        for (int i = 0; i < kKitSoundParams; i++) incoming.kit.tracks[t].params[i] = 64;
        incoming.kit.tracks[t].params[kLvl] = 127;
    }
    // The scenes and macros load beside the project, not in it, so `project_init` leaves them as
    // the last test left them (tests/apprig.cpp's `fresh()` says what that broke). Back to the
    // factory set `Engine::init` starts with, which is what these tests were written against: a
    // turn of macro B names what it drives.
    app_engine().scenes_for_load() = strata::test::factory_scenes();
    app_engine().macros_for_load() = strata::test::factory_macros();
    post_cmd(Cmd::project_loaded);
    // The engine's performance layer and transport, as tests/apprig.cpp's `fresh()` resets them:
    // none of it is in the project, and view_to_defaults() above put the UI's copies to rest.
    // The pattern's origin (Engine::origin_) outlives a stop, as a CONTINUE needs, and goes back
    // to 0 only on a tick before it; a restart puts it back, along with the rest below.
    post_cmd(Cmd::restart);
    post_cmd(Cmd::resample_cancel);
    post_cmd(Cmd::resample_release);
    for (int m = 0; m < kMacros; m++) post_cmd(Cmd::set_macro, uint8_t(m), 0);      // at rest
    post_cmd_morph(0);
    post_cmd(Cmd::set_auto_fill);
    post_cmd(Cmd::set_repeat, uint8_t(RepeatLength::sixteenth));   // let go
    post_cmd(Cmd::step_stutter);
    post_cmd(Cmd::set_click, 0);                                // metronome off (engine state)
    for (int t = 0; t < kTracks; t++) {
        post_cmd_track(Cmd::set_throw, t);
        post_cmd_track(Cmd::set_mute, t);
        post_cmd_track(Cmd::note_repeat, t);
    }
    // The app's own second STOP press: cut the tails. The flag is `a` (app/commands.hpp), which
    // is post_cmd's first byte. This posted `c = 1` -- the mistake tests/apprig.cpp's `fresh()`
    // describes and fixed for itself -- and so asked for an ordinary STOP, a release.
    post_cmd(Cmd::stop, 1);
    pump(4);
    // And the track meters down. A meter falls a little each block from its last peak
    // (Engine::process, kMeterFall), so a note the test before played on a pad still lit that
    // track's strip in MIXER a dozen blocks into the next test, which only a shuffled order
    // showed. Nothing is sounding now, so this costs no blocks at all unless a meter is up.
    for (int i = 0; i < 4000; i++) {
        bool any = false;
        for (int t = 0; t < kTracks; t++) {
            any = any || app_engine().status().track_milli[t].load(std::memory_order_relaxed) != 0;
        }
        if (!any) break;
        pump();
    }

    // A card error the test before left ("CARD FULL" from a page of SAVE AS) is kept by Storage
    // until the next save or load begins, as it should be on the unit; here it failed the next
    // test's `last_error() == nullptr`. A save clears it, as tests/apprig.cpp's `fresh()` does,
    // and the card is wiped again so the test starts from an empty one.
    if (app_storage().last_error() != nullptr) {
        app_storage().request_save();
        pump_until_idle(2000);
        host.reset();
        app.on_card(false);
        app.on_card(true);
        pump(4);
        g_ms += 2000;                      // and its "CARD IN" faded, as the start's one is
        pump();
    }

    // A load or a save asked for above (a stop's autosave) waits for its banner's frame
    // (service_banner): draw it and let the job finish, as it did before a banner held it.
    if (app_storage().banner_text() != nullptr) {
        enaga::Canvas canvas(g_pixels);
        app.draw(canvas);
        pump_until_idle(4000);
    }

    CHECK_EQ(UiProbe::held_step(app), -1);        // the reset above really did clear them
    CHECK_EQ(UiProbe::range_first(app), -1);
    CHECK_EQ(int(undo_depth()), 0);               // project_loaded cleared the history
    for (int s = 0; s < kStepsPerTrack; s++) CHECK(!trig_at(0, s));   // and a blank pattern
    return app;
}

// A save, so that `dirty()` means "since this point". Returns with the project clean.
void save_and_clean() {
    app_storage().request_save();
    CHECK(pump_until_idle());
    CHECK(app_storage().last_error() == nullptr);
    CHECK(!app_storage().dirty());
}

}  // namespace

// --- the tap, and the hold that is not a tap ------------------------------------------------

TEST(ui_a_tap_toggles_a_trig_and_a_second_tap_clears_it) {
    Strata &app = fresh();

    step_down(4);
    CHECK_EQ(UiProbe::held_step(app), 4);          // held, and nothing posted yet
    CHECK(!UiProbe::held_used(app));
    pump();
    CHECK(!trig_at(0, 4));                         // the press alone does not toggle

    step_up(4);
    pump();
    CHECK(trig_at(0, 4));
    CHECK_EQ(UiProbe::held_step(app), -1);
    CHECK_EQ(UiProbe::held_key(app), -1);
    CHECK_EQ(int(undo_depth()), 1);                // one gesture, one undo level

    key(ENAGA_KEY_STEP1 + 4);
    pump();
    CHECK(!trig_at(0, 4));
    CHECK_EQ(int(undo_depth()), 2);

    // And only that step: a tap is not a range edit.
    for (int s = 0; s < kStepsPerTrack; s++) CHECK(!trig_at(0, s));
}

TEST(ui_a_step_held_with_an_encoder_locks_that_step_and_does_not_toggle_its_trig) {
    // docs/SPEC.md, "Step editing", and the half of it to watch (docs/UNIT_CHECKLIST.md): if a
    // held step toggles its trig on release, every lock edit also flips a trig.
    Strata &app = fresh();
    const int kStep = 2;

    step_down(kStep);
    const int param = encoder_param(1);   // B: A is TUN, which turns in notes (NOTE view)
    const uint8_t kit_before = app_engine().params(0).v[param];

    app.on_encoder(1, +3);
    CHECK(UiProbe::held_used(app));                // the hold was spent as a modifier
    pump();

    uint8_t locked = 0;
    CHECK(pattern_get_lock(app_engine().pattern(), 0, kStep, uint8_t(param), locked));
    CHECK_EQ(int(locked), int(kit_before) + 3);    // from what you are hearing, not from zero
    CHECK_EQ(int(app_engine().params(0).v[param]), int(kit_before));   // the KIT did not move

    step_up(kStep);
    pump();
    CHECK(!trig_at(0, kStep));                     // the release was swallowed, as it must be
    CHECK_EQ(UiProbe::held_step(app), -1);

    // On THAT step and no other.
    CHECK_EQ(int(step_of(0, kStep).lock_count), 1);
    CHECK_EQ(locks_on_track(0), 1);
}

TEST(ui_a_step_held_with_a_knob_pushed_clears_that_lock_and_only_that_one) {
    // Hold STEP + push A-D takes that parameter's lock off the step: the undo of hold STEP +
    // turn, on the same knob. Before it, Cmd::clear_lock had a handler and no gesture
    // (tools/audit_commands.sh), so a lock could only be removed by erasing the whole step.
    Strata &app = fresh();
    const int kStep = 5;
    const int param_a = encoder_param(0);
    const int param_b = encoder_param(1);

    step_down(kStep);
    app.on_encoder(0, +4);
    app.on_encoder(1, +6);
    pump();
    step_up(kStep);
    pump();
    CHECK_EQ(int(step_of(0, kStep).lock_count), 2);
    const int depth = int(undo_depth());

    // B, which the ABI numbers 0 -- the mapping is by name, and this is what would catch it.
    step_down(kStep);
    key(ENAGA_KEY_PUSH_B);
    CHECK(UiProbe::held_used(app));
    pump();
    step_up(kStep);
    pump();

    uint8_t value = 0;
    CHECK(!pattern_get_lock(app_engine().pattern(), 0, kStep, uint8_t(param_b), value));
    CHECK(pattern_get_lock(app_engine().pattern(), 0, kStep, uint8_t(param_a), value));
    CHECK_EQ(int(step_of(0, kStep).lock_count), 1);
    CHECK(!trig_at(0, kStep));                     // the release was swallowed, not a toggle
    CHECK_EQ(int(undo_depth()), depth + 1);        // its own undo level

    // F1 + CLR brings it back.
    shift_key(ENAGA_KEY_CLR);
    pump();
    CHECK(pattern_get_lock(app_engine().pattern(), 0, kStep, uint8_t(param_b), value));
    CHECK_EQ(int(step_of(0, kStep).lock_count), 2);

    // A push with no step held clears nothing.
    key(ENAGA_KEY_PUSH_A);
    pump();
    CHECK_EQ(int(step_of(0, kStep).lock_count), 2);
}

TEST(ui_an_encoder_with_no_step_held_writes_the_kit_and_not_a_lock) {
    // The other half of the routing: in GRID with nothing held, A-D are the four parameters of
    // the current page on the selected track (case 5 in `on_encoder`).
    Strata &app = fresh();
    CHECK_EQ(UiProbe::held_step(app), -1);

    const int param = encoder_param(1);
    const uint8_t before = app_engine().params(0).v[param];
    app.on_encoder(1, +5);
    pump();

    CHECK_EQ(int(app_engine().params(0).v[param]), int(before) + 5);
    CHECK_EQ(locks_on_track(0), 0);
    CHECK_EQ(int(undo_depth()), 0);                // a kit edit is not a pattern edit
}

TEST(ui_every_click_in_a_block_counts_on_the_knobs_the_swing_and_the_length) {
    // These four computed "engine value + delta" on the UI side and posted the result. The
    // engine applies commands once a block, so three clicks before the next block all read the
    // same value and the knob moved one click. They now post deltas the audio side applies.
    Strata &app = fresh();

    const int param = encoder_param(1);
    const int before = int(app_engine().params(0).v[param]);
    app.on_encoder(1, +1);
    app.on_encoder(1, +1);
    app.on_encoder(1, +1);
    pump();
    CHECK_EQ(int(app_engine().params(0).v[param]), before + 3);

    const int length = int(app_engine().pattern().tracks[0].length);
    app.on_key(ENAGA_KEY_F1, true);
    for (int i = 0; i < 3; i++) {
        app.on_key(ENAGA_KEY_OCTAVE_LEFT, true);
        app.on_key(ENAGA_KEY_OCTAVE_LEFT, false);
    }
    app.on_key(ENAGA_KEY_F1, false);
    pump();
    CHECK_EQ(int(app_engine().pattern().tracks[0].length), length - 3);

    const int swing = int(app_engine().pattern().swing);
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    app.on_encoder(4, +1);
    app.on_encoder(4, +1);
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);
    pump();
    CHECK_EQ(int(app_engine().pattern().swing), swing + 2);
}

TEST(ui_the_parameter_page_decides_which_parameter_an_encoder_writes) {
    // Found by mutation testing: dropping `page_first(Page(param_page_))` from the lock index
    // survived every test above, because none of them ever left the SRC page -- where the page
    // base is zero and the bug is invisible. docs/SPEC.md gives EDIT's selection keys "SRC, FLTR,
    // AMP, FX", and each page is four parameters along (dsp/track.hpp), for the kit and for a
    // lock alike.
    Strata &app = fresh();

    key(ENAGA_KEY_F8);                             // EDIT
    CHECK_EQ(UiProbe::mode(app), int(Mode::edit));
    // To a known page from wherever the test before this one left it: the selection keys cycle.
    goto_edit_page(app, Page::src);
    key(ENAGA_KEY_PUSH_A);                         // TUN in numbers: one count a click
    CHECK(!UiProbe::tune_notes(app));

    app.on_encoder(0, +1);                         // SRC: encoder A is parameter 0
    pump();
    CHECK_EQ(int(app_engine().params(0).v[0]), 65);
    CHECK_EQ(int(app_engine().params(0).v[page_first(Page::fltr)]), 64);

    key(ENAGA_KEY_SELECT_RIGHT);                   // FLTR: four parameters along
    CHECK_EQ(UiProbe::param_page(app), int(Page::fltr));
    app.on_encoder(0, +2);
    pump();
    CHECK_EQ(int(app_engine().params(0).v[page_first(Page::fltr)]), 66);
    CHECK_EQ(int(app_engine().params(0).v[0]), 65);               // and not the SRC page again

    // The pages wrap, so the four of them are reachable in either direction.
    key(ENAGA_KEY_SELECT_LEFT);
    CHECK_EQ(UiProbe::param_page(app), int(Page::src));
    // KICK has ten of the pages (its ENV slot is PNCH, its OSC slot TAIL, its SCAN slot TAPS,
    // and MIX): the keys step over the hole.
    for (int i = 0; i < 10; i++) key(ENAGA_KEY_SELECT_LEFT);
    CHECK_EQ(UiProbe::param_page(app), int(Page::src));

    // And a lock follows the same page. The step page is not open and the mode is GRID, but
    // `param_page_` is what the lock index is built from either way.
    key(ENAGA_KEY_SELECT_RIGHT);
    key(ENAGA_KEY_SELECT_RIGHT);
    CHECK_EQ(UiProbe::param_page(app), int(Page::amp));
    key(ENAGA_KEY_F4);
    step_down(3);
    app.on_encoder(1, +4);                         // AMP, encoder B
    step_up(3);
    pump();

    uint8_t value = 0;
    const int expected = page_first(Page::amp) + 1;
    CHECK(pattern_get_lock(app_engine().pattern(), 0, 3, uint8_t(expected), value));
    CHECK_EQ(int(value), 68);
    CHECK_EQ(int(step_of(0, 3).lock_count), 1);     // one lock, on the AMP page's second knob
    CHECK(!pattern_get_lock(app_engine().pattern(), 0, 3, 1, value));
}

TEST(ui_a_lower_pad_selects_its_track_and_everything_else_follows) {
    // Also found by mutation testing: `selected_ = track` could be deleted and nothing noticed,
    // because every test above plays pad 1 while track 1 is already selected. docs/SPEC.md:
    // "Tap: select track and play it with velocity", and the selected track is what the STEP
    // keys, the encoders and the screen are all about.
    Strata &app = fresh();
    CHECK_EQ(UiProbe::selected(app), 0);

    app.on_pad_press(4, 100);                      // the lower row is the even ids: pad 4 = track 3
    app.on_pad_release(4);
    CHECK_EQ(UiProbe::selected(app), 2);
    const float peak = pump(4);
    CHECK(peak > 0.0f);                            // and it played, which is the other half

    // The STEP keys now edit track 3.
    key(ENAGA_KEY_STEP1 + 5);
    pump();
    CHECK(trig_at(2, 5));
    CHECK(!trig_at(0, 5));

    // So does an encoder.
    // knob_result: on EDIT's first page encoder A is the machine's TUN, a semitone a click. The
    // plain 64 + 6 held only while a test before this one had left another page open.
    const int param = encoder_param(0);
    app.on_encoder(0, +6);
    pump();
    CHECK_EQ(int(app_engine().params(2).v[param]), knob_result(2, param, 64, 6));
    CHECK_EQ(int(app_engine().params(0).v[param]), 64);

    // An upper pad is not a track at all: the performance row is fixed in every mode.
    app.on_pad_press(5, 100);                      // MUTE mode on
    CHECK(UiProbe::mute_mode(app));
    CHECK_EQ(UiProbe::selected(app), 2);
    app.on_pad_release(5);

    // And in MUTE mode the lower pads mute instead of playing, without changing the selection.
    app.on_pad_press(4, 100);
    app.on_pad_release(4);
    pump(2);
    CHECK(app_engine().muted(2));
    CHECK_EQ(UiProbe::selected(app), 2);
}

TEST(ui_project_slots_copy_paste_and_clear_a_pattern) {
    Strata &app = fresh();
    Project &project = app_engine().project_for_load();
    // A trig on A01 (the playing pattern), placed as a tap would.
    step_down(0);
    step_up(0);
    pump(2);
    CHECK(project.patterns[0][0].tracks[0].steps[0].flags & kStepTrig);
    CHECK(!(project.patterns[0][2].tracks[0].steps[0].flags & kStepTrig));

    key(ENAGA_KEY_F3);
    key(ENAGA_KEY_CLR);                              // the slots page
    CHECK_EQ(UiProbe::mode(app), int(Mode::project));
    for (int i = 0; i < 16; i++) key(ENAGA_KEY_LEFT);  // the cursor on A01
    shift_key(ENAGA_KEY_DOWN);                       // nothing copied yet
    CHECK_EQ(UiProbe::notice(app), "COPY A PATTERN FIRST");
    shift_key(ENAGA_KEY_UP);
    CHECK_EQ(UiProbe::notice(app), "A01 COPIED");
    key(ENAGA_KEY_RIGHT);
    key(ENAGA_KEY_RIGHT);                            // A03
    shift_key(ENAGA_KEY_DOWN);
    CHECK_EQ(UiProbe::notice(app), "DOWN AGAIN: PASTE");
    pump(2);
    CHECK(!(project.patterns[0][2].tracks[0].steps[0].flags & kStepTrig));   // armed only
    shift_key(ENAGA_KEY_DOWN);
    CHECK_EQ(UiProbe::notice(app), "A01 PASTED TO A03");
    pump(2);
    CHECK(project.patterns[0][2].tracks[0].steps[0].flags & kStepTrig);
    CHECK(project.patterns[0][0].tracks[0].steps[0].flags & kStepTrig);      // the source stays

    // FUNC + LEFT twice clears it; once only arms.
    shift_key(ENAGA_KEY_LEFT);
    CHECK_EQ(UiProbe::notice(app), "LEFT AGAIN: CLEAR");
    pump(2);
    CHECK(project.patterns[0][2].tracks[0].steps[0].flags & kStepTrig);
    shift_key(ENAGA_KEY_LEFT);
    CHECK_EQ(UiProbe::notice(app), "A03 CLEARED");
    pump(2);
    CHECK(!(project.patterns[0][2].tracks[0].steps[0].flags & kStepTrig));

    // Clearing the playing pattern empties what plays.
    for (int i = 0; i < 16; i++) key(ENAGA_KEY_LEFT);
    shift_key(ENAGA_KEY_LEFT);
    shift_key(ENAGA_KEY_LEFT);
    pump(2);
    CHECK(!trig_at(0, 0));
    key(ENAGA_KEY_F4);
    pump(2);
}

// Hold PROJECT + STEP n queues slot n of the shown bank from any screen, and the screen stays
// (usability review, 2026-11-28). PROJECT opens on its release, only when no STEP came between.
TEST(ui_hold_project_and_step_queues_a_pattern_from_any_screen) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    key(ENAGA_KEY_F4);                               // GRID
    key(ENAGA_KEY_F5);
    for (uint32_t t = 0; t <= 24 * 2; t += 24) {
        host.deliver_tick(t, 0);
        pump();
    }
    const bool trig4 = trig_at(0, 4);

    // The press alone opens nothing: PROJECT waits for its release.
    app.on_key(ENAGA_KEY_F3, true);
    CHECK_EQ(UiProbe::mode(app), int(Mode::grid));
    step_down(4);
    CHECK_EQ(UiProbe::notice(app), "A05 QUEUED END");
    app.on_key(ENAGA_KEY_F3, false);                 // PROJECT up before the STEP
    step_up(4);                                      // its release is the chord's, not GRID's
    pump(2);
    CHECK_EQ(UiProbe::mode(app), int(Mode::grid));
    CHECK(app_engine().queue().pending);
    CHECK_EQ(int(app_engine().queue().bank), 0);
    CHECK_EQ(int(app_engine().queue().slot), 4);
    CHECK_EQ(trig_at(0, 4), trig4);                  // no trig toggled under the chord
    CHECK_EQ(UiProbe::held_step(app), -1);

    // The same from PERFORM, whose STEP keys are steps too; the last STEP wins.
    shift_key(ENAGA_KEY_F7);
    CHECK_EQ(UiProbe::mode(app), int(Mode::perform));
    app.on_key(ENAGA_KEY_F3, true);
    step_down(1);
    step_up(1);
    step_down(2);
    step_up(2);
    app.on_key(ENAGA_KEY_F3, false);
    pump(2);
    CHECK_EQ(UiProbe::mode(app), int(Mode::perform));
    CHECK_EQ(int(app_engine().queue().slot), 2);
    CHECK_EQ(UiProbe::notice(app), "A03 QUEUED END");

    // A plain tap still opens PROJECT, on the release; a second tap within 0.4 s is LAUNCH,
    // where the chord still queues a whole pattern rather than launching a lane.
    key(ENAGA_KEY_F3);
    CHECK_EQ(UiProbe::mode(app), int(Mode::project));
    CHECK_EQ(UiProbe::project_page(app), 0);            // the slots;
    key(ENAGA_KEY_F3);
    CHECK_EQ(UiProbe::project_page(app), 5);            // LAUNCH;
    app.on_key(ENAGA_KEY_F3, true);
    step_down(3);
    step_up(3);
    app.on_key(ENAGA_KEY_F3, false);
    pump(2);
    CHECK_EQ(int(app_engine().queue().slot), 3);
    CHECK_EQ(UiProbe::notice(app), "A04 QUEUED END");
    CHECK_EQ(UiProbe::project_page(app), 5);            // LAUNCH;
    key(ENAGA_KEY_CLR);                              // LAUNCH: CLR only resets (U2)
    CHECK_EQ(UiProbe::project_page(app), 5);

    // FUNC + PROJECT is still SAMPLES, at once, and no STEP queues under it.
    key(ENAGA_KEY_F4);
    app.on_key(ENAGA_KEY_F1, true);
    app.on_key(ENAGA_KEY_F3, true);
    CHECK_EQ(UiProbe::mode(app), int(Mode::samples));
    app.on_key(ENAGA_KEY_F3, false);
    app.on_key(ENAGA_KEY_F1, false);
    CHECK_EQ(UiProbe::mode(app), int(Mode::samples));

    // A STEP held as a modifier first: PROJECT opens at once and ends the hold.
    key(ENAGA_KEY_F4);
    step_down(6);
    CHECK_EQ(UiProbe::held_step(app), 6);
    app.on_key(ENAGA_KEY_F3, true);
    CHECK_EQ(UiProbe::mode(app), int(Mode::project));
    CHECK_EQ(UiProbe::held_step(app), -1);
    app.on_key(ENAGA_KEY_F3, false);
    step_up(6);
    CHECK_EQ(UiProbe::mode(app), int(Mode::project));

    key(ENAGA_KEY_F6);
    key(ENAGA_KEY_F6);
    key(ENAGA_KEY_F4);
    pump(2);
}

TEST(ui_func_len_held_repeats_until_a_key_comes_up) {
    Strata &app = fresh();
    pump(2);
    const int length = int(app_engine().pattern().tracks[0].length);
    app.on_key(ENAGA_KEY_F1, true);
    app.on_key(ENAGA_KEY_OCTAVE_LEFT, true);
    pump(300);                                       // inside the 400 ms delay: one step
    CHECK_EQ(int(app_engine().pattern().tracks[0].length), length - 1);
    pump(300);                                       // past it: a step every 50 ms
    app.on_key(ENAGA_KEY_OCTAVE_LEFT, false);
    pump(2);                                         // the last step lands
    const int held = int(app_engine().pattern().tracks[0].length);
    CHECK(held <= length - 4 && held >= length - 7);
    pump(200);                                       // up: no more
    CHECK_EQ(int(app_engine().pattern().tracks[0].length), held);
    // FUNC coming up first stops it too.
    app.on_key(ENAGA_KEY_OCTAVE_RIGHT, true);
    pump(2);
    app.on_key(ENAGA_KEY_F1, false);
    pump(600);
    app.on_key(ENAGA_KEY_OCTAVE_RIGHT, false);
    pump(2);
    CHECK_EQ(int(app_engine().pattern().tracks[0].length), held + 1);
}

TEST(ui_hold_fill_and_tap_a_step_writes_a_fill_trig) {
    Strata &app = fresh();
    const int t = UiProbe::selected(app);
    const int step = 13;
    app.on_pad_press(1, 100);                        // hold FILL: empty or not, the step
                                                     // becomes a FILL trig
    step_down(step);
    step_up(step);
    pump(2);
    {
        const Step &s = app_engine().pattern().tracks[t].steps[step];
        CHECK((s.flags & kStepTrig) != 0);
        CHECK(condition_kind(s.condition) == Condition::FILL);
        CHECK(std::strcmp(UiProbe::notice(app), "FILL TRIG") == 0);
    }
    // Again, still holding: it comes off.
    step_down(step);
    step_up(step);
    pump(2);
    {
        const Step &s = app_engine().pattern().tracks[t].steps[step];
        CHECK((s.flags & kStepTrig) == 0);
        CHECK(condition_kind(s.condition) == Condition::NONE);
    }
    app.on_pad_release(1);
    pump(2);
    // Without FILL a tap is an ordinary trig, no condition.
    step_down(step);
    step_up(step);
    pump(2);
    {
        const Step &s = app_engine().pattern().tracks[t].steps[step];
        CHECK((s.flags & kStepTrig) != 0);
        CHECK(condition_kind(s.condition) == Condition::NONE);
    }
}

TEST(ui_func_fill_turns_note_repeat_on_and_a_held_pad_rolls) {
    Strata &app = fresh();
    // FUNC + FILL toggles the mode and does not start a fill.
    app.on_key(ENAGA_KEY_F1, true);
    app.on_pad_press(1, 100);
    app.on_pad_release(1);
    app.on_key(ENAGA_KEY_F1, false);
    pump(2);
    CHECK(UiProbe::note_repeat_mode(app));
    CHECK(std::strcmp(UiProbe::notice(app), "NOTE RPT") == 0);
    CHECK(!app_engine().fill());

    // A held lower pad rolls its track, selects it, and its pressure is the roll's velocity, not
    // macro 1.
    const uint8_t macro = app_engine().macro_position(0);
    app.on_pad_press(4, 100);
    pump(2);
    CHECK(app_engine().rolling(2));
    CHECK_EQ(UiProbe::selected(app), 2);
    app.on_pad_pressure(4, 127);
    pump(2);
    CHECK_EQ(int(app_engine().macro_position(0)), int(macro));
    app.on_pad_release(4);
    pump(2);
    CHECK(!app_engine().rolling(2));

    // Turning the mode off under a held pad does not leave the roll running.
    app.on_pad_press(6, 100);
    pump(2);
    CHECK(app_engine().rolling(3));
    app.on_key(ENAGA_KEY_F1, true);
    app.on_pad_press(1, 100);
    app.on_pad_release(1);
    app.on_key(ENAGA_KEY_F1, false);
    CHECK(!UiProbe::note_repeat_mode(app));
    CHECK(std::strcmp(UiProbe::notice(app), "PADS PLAY") == 0);
    app.on_pad_release(6);
    pump(2);
    CHECK(!app_engine().rolling(3));

    // And with the mode off a pad plays one note again.
    app.on_pad_press(6, 100);
    pump(2);
    CHECK(!app_engine().rolling(3));
    app.on_pad_release(6);
}

TEST(ui_the_retired_chords_say_where_their_moves_went_and_do_nothing_else) {
    // Backlog D1 and D5 (2026-11-25): FUNC + VALUE (the DJ filter), FUNC + push D (the tape
    // stop) and FUNC + MUTATE (the delay freeze) retired for the mixer's slots 1-2, 8 and 5.
    // FUNC + push D is the kill for all bands since (D2, 2026-11-28).
    // FUNC + VALUE is ENERGY since 2026-11-30 (VariSpeed before it): it moves no DJ filter, not
    // the project's tempo and not VariSpeed. The other two name their slot, and fall through to
    // no page's push or mutation.
    Strata &app = fresh();
    pump(2);
    const uint8_t undo_before = undo_depth();
    const uint32_t tempo = UiProbe::tempo_tenths(app);

    app.on_key(ENAGA_KEY_F1, true);
    app.on_encoder(4, 10);
    pump(2);
    CHECK_EQ(int(app_engine().project().settings.master[int(MasterField::dj)]), 64);
    CHECK_EQ(UiProbe::tempo_tenths(app), tempo);
    CHECK_EQ(UiProbe::vari(app), 0);
    CHECK_EQ(int(app_engine().energy()), 20);
    UiProbe::moves_to_rest(app);

    // FUNC + push D is the kill EQ's fourth switch since 2026-11-28 (D2): every band out, and
    // again every band back. No tape stop.
    app.on_key(ENAGA_KEY_PUSH_D, true);
    pump(2);
    CHECK(!app_engine().tape_stop().held());
    CHECK_EQ(UiProbe::notice(app), "KILL ALL");
    CHECK_EQ(int(app_engine().project().settings.eq_kills), 7);
    app.on_key(ENAGA_KEY_PUSH_D, false);
    app.on_key(ENAGA_KEY_PUSH_D, true);
    app.on_key(ENAGA_KEY_PUSH_D, false);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "ALL BANDS BACK");
    CHECK_EQ(int(app_engine().project().settings.eq_kills), 0);

    // FUNC + MUTATE is LOCK now (core/lockstore.hpp): a tap with no lock stored says so and
    // freezes nothing.
    app.on_pad_press(13, 100);
    pump(2);
    CHECK(!app_engine().delay_freeze().held());
    app.on_pad_release(13);
    app.on_key(ENAGA_KEY_F1, false);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "NO LOCK: HOLD STORES");
    CHECK(!app_engine().delay_freeze().held());
    CHECK_EQ(int(undo_depth()), int(undo_before));

    // A plain push D is not a tape stop either.
    app.on_key(ENAGA_KEY_PUSH_D, true);
    app.on_key(ENAGA_KEY_PUSH_D, false);
    pump(2);
    CHECK(!app_engine().tape_stop().held());
}

namespace {
bool screen_has(Strata &app, const char *wanted);   // defined with the frame's tests
void check_layout(Strata &app, const char *where);   // defined with the layout tests
}  // namespace

TEST(ui_func_push_d_with_a_step_held_slides_its_lock_not_a_tape_stop) {
    // Roland, 2026-11-22: every push with a STEP held is the step's. FUNC + push D was a tape
    // stop there once, then cleared the lock; since parameter slide, FUNC + push A-D toggles the
    // lock's slide (docs/CONTROLS.md, "Random ranges and slides"), and a plain push clears.
    Strata &app = fresh();
    key(ENAGA_KEY_F8);                               // EDIT: its lock line outranks a notice
    pump(2);
    step_down(5);
    app.on_encoder(3, +6);                           // lock D on step 6
    pump(2);
    uint8_t value = 0;
    const int param = page_first(Page(UiProbe::param_page(app))) + 3;
    CHECK(pattern_get_lock(app_engine().pattern(), 0, 5, uint8_t(param), value));
    app.on_key(ENAGA_KEY_F1, true);
    app.on_key(ENAGA_KEY_PUSH_D, true);
    pump(2);
    CHECK(!app_engine().tape_stop().held());
    CHECK_EQ(UiProbe::notice(app), "SLIDE ON");
    CHECK(pattern_get_slide(app_engine().pattern(), 0, 5, uint8_t(param)));
    app.on_key(ENAGA_KEY_PUSH_D, false);
    app.on_key(ENAGA_KEY_F1, false);
    CHECK(screen_has(app, "/"));                     // the lock line marks the slide
    app.on_key(ENAGA_KEY_PUSH_D, true);              // a plain push takes it all off
    app.on_key(ENAGA_KEY_PUSH_D, false);
    step_up(5);
    pump(2);
    CHECK(!pattern_get_lock(app_engine().pattern(), 0, 5, uint8_t(param), value));
    CHECK(!pattern_get_slide(app_engine().pattern(), 0, 5, uint8_t(param)));
    CHECK(!app_engine().tape_stop().held());
}

TEST(ui_func_push_with_a_step_held_and_no_lock_locks_the_kit_value_and_slides_it) {
    // A slide needs a value to glide from: on an unlocked parameter the push locks the kit value.
    Strata &app = fresh();
    const int param = page_first(Page(UiProbe::param_page(app)));
    const uint8_t kit = app_engine().params(0).v[param];
    step_down(2);
    app.on_key(ENAGA_KEY_F1, true);
    app.on_key(ENAGA_KEY_PUSH_A, true);
    app.on_key(ENAGA_KEY_PUSH_A, false);
    pump(2);
    uint8_t value = 0;
    CHECK(pattern_get_lock(app_engine().pattern(), 0, 2, uint8_t(param), value));
    CHECK_EQ(int(value), int(kit));
    CHECK(pattern_get_slide(app_engine().pattern(), 0, 2, uint8_t(param)));
    app.on_key(ENAGA_KEY_PUSH_A, true);              // again: the slide goes, the lock stays
    app.on_key(ENAGA_KEY_PUSH_A, false);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "SLIDE OFF");
    CHECK(!pattern_get_slide(app_engine().pattern(), 0, 2, uint8_t(param)));
    CHECK(pattern_get_lock(app_engine().pattern(), 0, 2, uint8_t(param), value));
    app.on_key(ENAGA_KEY_F1, false);
    step_up(2);
    pump(2);
    CHECK((step_of(0, 2).flags & kStepTrig) == 0);   // used as a modifier: no trig toggled
}

TEST(ui_func_turn_with_a_step_held_sets_the_random_range_not_the_lock) {
    // Hold STEP + FUNC + turn: the parameter's random range on the step. The lock line says
    // "R<width>", the bar gets a dim line under it over the range, and the value lock is not
    // touched. Turned back to 0 the range is gone.
    Strata &app = fresh();
    enaga::Canvas canvas(g_pixels);
    const uint8_t *px = g_pixels;
    key(ENAGA_KEY_STEP1);
    pump(2);
    const int index = page_first(Page(UiProbe::param_page(app)));
    step_down(0);
    app.on_key(ENAGA_KEY_F1, true);
    app.on_encoder(0, +10);
    pump(2);
    const uint8_t width = pattern_get_range(app_engine().pattern(), 0, 0, uint8_t(index));
    CHECK(width > 0);
    uint8_t value = 0;
    CHECK(!pattern_get_lock(app_engine().pattern(), 0, 0, uint8_t(index), value));
    char wanted[8] = {' ', 'R', 0};
    char *w = wanted + 2;
    append_number(w, width);
    *w = 0;
    CHECK(screen_has(app, wanted));
    app.draw(canvas);
    int lit = 0;                                     // GRID's slot A: its value lit for the range
    for (int y = 105; y <= 111; y++) {
        for (int x = 0; x < 42; x++) lit += px[y * enaga::Canvas::width + x] == 15 ? 1 : 0;
    }
    CHECK(lit >= 45);
    app.on_encoder(0, -120);
    pump(2);
    CHECK_EQ(int(pattern_get_range(app_engine().pattern(), 0, 0, uint8_t(index))), 0);
    app.on_key(ENAGA_KEY_F1, false);
    step_up(0);
    pump(2);
}

TEST(ui_the_step_page_maps_sixteen_keys_onto_sixty_four_steps) {
    // A third mutation-testing gap: dropping `page_ * 16` from `on_step_key` survived everything
    // above, because every test before this one works on page 1 where the offset is zero -- and
    // the offset is the whole of how a 64-step track is reached from sixteen keys.
    Strata &app = fresh();
    CHECK_EQ(UiProbe::page(app), 0);

    key(ENAGA_KEY_OCTAVE_RIGHT);
    key(ENAGA_KEY_OCTAVE_RIGHT);
    CHECK_EQ(UiProbe::page(app), 2);               // "step page 1-4 in GRID" (docs/SPEC.md)

    key(ENAGA_KEY_STEP1);                          // STEP 1 of page 3 is absolute step 33
    pump();
    CHECK(trig_at(0, 32));
    CHECK(!trig_at(0, 0));
    CHECK(!trig_at(0, 16));

    // A hold on this page locks the step the page names, not the key's number.
    const int param = encoder_param(0);
    pump(2);
    const int live = int(app_engine().params(0).v[param]);
    step_down(1);
    app.on_encoder(0, +5);
    step_up(1);
    pump();
    uint8_t value = 0;
    CHECK(pattern_get_lock(app_engine().pattern(), 0, 33, uint8_t(param), value));
    CHECK_EQ(int(value), knob_result(0, param, live, +5));
    CHECK_EQ(int(step_of(0, 1).lock_count), 0);
    CHECK(!trig_at(0, 33));                        // the hold was spent on the lock

    // The pad-row keys go ROUND the four pages, as LEFT/RIGHT do (below): from page 3, two
    // presses come round to page 1, and one back from page 1 is page 4.
    key(ENAGA_KEY_OCTAVE_RIGHT);
    CHECK_EQ(UiProbe::page(app), 3);
    key(ENAGA_KEY_OCTAVE_RIGHT);
    CHECK_EQ(UiProbe::page(app), 0);
    key(ENAGA_KEY_OCTAVE_LEFT);
    CHECK_EQ(UiProbe::page(app), 3);
    key(ENAGA_KEY_OCTAVE_RIGHT);
    CHECK_EQ(UiProbe::page(app), 0);

    // LEFT and RIGHT move the step page in GRID as well, and wrap the same way. The screen keys
    // do not: on GRID they turn the EDIT page that A-D work on (docs/CONTROLS.md).
    key(ENAGA_KEY_LEFT);
    CHECK_EQ(UiProbe::page(app), 3);
    key(ENAGA_KEY_RIGHT);
    CHECK_EQ(UiProbe::page(app), 0);
    const int param_page = UiProbe::param_page(app);
    key(ENAGA_KEY_SELECT_RIGHT);
    CHECK_EQ(UiProbe::page(app), 0);
    CHECK_EQ(UiProbe::param_page(app), (param_page + 1) % kEditPages);
    key(ENAGA_KEY_SELECT_LEFT);
    CHECK_EQ(UiProbe::param_page(app), param_page);
}

TEST(ui_the_value_encoder_is_the_tempo_and_a_refused_transport_is_recorded) {
    // CLAUDE.md: "STRATA does not own the tempo. CLOCK SRC is the user's setting; start/stop/
    // set_tempo return false under external sync. Always handle the refusal." tests/test_app.cpp
    // pins that at the clock; this pins what the UI does with it -- it asks, it records the
    // refusal for the screen, and it does not pretend the transport moved.
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();

    const int tenths = int(UiProbe::tempo_tenths(app));
    app.on_encoder(4, +10);                        // VALUE, nothing pushed: one BPM
    CHECK_EQ(int(UiProbe::tempo_tenths(app)), tenths + 10);
    CHECK_NEAR(host.tempo(), float(tenths + 10) * 0.1f, 0.01);
    CHECK(!UiProbe::clock_refused(app));

    // The ends of the range, walked in real clicks. NOT with one big negative delta: the clamp
    // is written on the uint32_t, so a delta large enough to take the sum below zero wraps and
    // clamps to the MAXIMUM instead of the minimum. An encoder event carries a click or two, so
    // nothing on the panel can produce one -- but it is a latent sign bug rather than a safe
    // idiom, and a test that fed it -5000 would be pinning a value no hand can reach.
    //
    // Pumped as it goes, because a tempo click now also POSTS `Cmd::set_tempo` -- the project is
    // where the tempo is saved, and the engine re-derives the tempo-synced delay from it. 4,200
    // clicks with no audio block in between would overflow the command ring and the drops would
    // land on whatever the next test posted. On the unit a block runs every 1.33 ms, so a hand
    // cannot get more than one or two clicks ahead of the drain.
    for (int i = 0; i < 1200; i++) {
        app.on_encoder(4, -1);
        if ((i & 63) == 63) pump();
    }
    pump();
    CHECK_EQ(int(UiProbe::tempo_tenths(app)), 200);
    CHECK_NEAR(host.tempo(), 20.0f, 0.01);
    for (int i = 0; i < 3000; i++) {
        app.on_encoder(4, +1);
        if ((i & 63) == 63) pump();
    }
    pump();
    CHECK_EQ(int(UiProbe::tempo_tenths(app)), 3000);
    CHECK_NEAR(host.tempo(), 300.0f, 0.01);

    // VALUE pushed and turned is the pattern's swing instead, as the spec's key table says, and
    // the tempo does not move with it.
    const int swing_before = int(app_engine().pattern().swing);
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    app.on_encoder(4, +2);
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);
    pump(2);
    CHECK_EQ(int(app_engine().pattern().swing), swing_before + 2);
    CHECK_NEAR(host.tempo(), 300.0f, 0.01);

    // And the refusal itself.
    host.set_source(ENAGA_CLOCK_MIDI);
    const int starts = host.control_calls(ENAGA_CLOCK_START);
    key(ENAGA_KEY_F5);
    CHECK_EQ(host.control_calls(ENAGA_CLOCK_START), starts + 1);   // it asked...
    CHECK(!host.running());                                        // ...and was told no
    CHECK(UiProbe::clock_refused(app));

    host.set_source(ENAGA_CLOCK_INTERNAL);
    key(ENAGA_KEY_F5);
    CHECK(host.running());
    CHECK(!UiProbe::clock_refused(app));
    key(ENAGA_KEY_F6);
    CHECK(!host.running());
}

TEST(ui_varispeed_moves_the_clock_and_every_pitch_together) {
    // core/varispeed.hpp: VariSpeed (PERFORM's FUNC + turn C, the gesture's own test below) moves
    // the clock and every machine's pitch by one ratio, the project keeps its tempo, the detent
    // stops on rest, and an outside clock refuses it and takes it back to rest. On GRID, where
    // VALUE alone is the tempo.
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    pump(2);
    const uint32_t tempo = UiProbe::tempo_tenths(app);
    const uint16_t saved = app_engine().project().settings.tempo_centi_bpm;
    CHECK_EQ(int(tempo), 1300);

    // An octave up in twelve clicks of ten: twice the tempo on the clock, the project's alone.
    for (int i = 0; i < 12; i++) UiProbe::vari_turn(app, 10);
    pump(2);
    CHECK_EQ(UiProbe::vari(app), 120);
    CHECK_EQ(int(app_engine().varispeed()), 120);
    CHECK_NEAR(host.tempo(), 260.0f, 0.01);
    CHECK_EQ(UiProbe::tempo_tenths(app), tempo);
    CHECK_EQ(app_engine().project().settings.tempo_centi_bpm, saved);
    CHECK_EQ(UiProbe::notice(app), "VARISPEED +12.0 260.0");
    CHECK(!UiProbe::clock_refused(app));
    char strip[64];
    CHECK(UiProbe::live_strip(app, strip));
    CHECK(std::strstr(strip, "VS+") != nullptr);
    // Held at the octave.
    UiProbe::vari_turn(app, 5);
    CHECK_EQ(UiProbe::vari(app), 120);

    // Back down through 0 stops on it (the eleventh click, from +1.0), and on past it the next.
    for (int i = 0; i < 11; i++) UiProbe::vari_turn(app, -11);
    pump(2);
    CHECK_EQ(UiProbe::vari(app), 0);
    CHECK_NEAR(host.tempo(), 130.0f, 0.01);
    CHECK_EQ(UiProbe::notice(app), "VARISPEED 0 130.0");
    UiProbe::vari_turn(app, -5);
    pump(2);
    CHECK_EQ(UiProbe::vari(app), -5);
    CHECK_NEAR(host.tempo(), 130.0f * vari_ratio(-5), 0.01);
    CHECK_EQ(UiProbe::notice(app), "VARISPEED -0.5 126.3");
    CHECK(UiProbe::live_strip(app, strip));
    CHECK(std::strstr(strip, "VS-") != nullptr);

    // VALUE alone turns the project's tempo, and the clock follows it times the ratio.
    app.on_encoder(4, 100);                          // ten BPM
    pump(2);
    CHECK_EQ(int(UiProbe::tempo_tenths(app)), 1400);
    CHECK_EQ(int(app_engine().project().settings.tempo_centi_bpm), 14000);
    CHECK_NEAR(host.tempo(), 140.0f * vari_ratio(-5), 0.01);

    // Turned back, the detent catches it: the project's tempo on the clock.
    UiProbe::vari_turn(app, 20);
    pump(2);
    CHECK_EQ(UiProbe::vari(app), 0);
    CHECK_EQ(int(app_engine().varispeed()), 0);
    CHECK_NEAR(host.tempo(), 140.0f, 0.01);
    CHECK_EQ(UiProbe::notice(app), "VARISPEED 0 140.0");

    // Near the top of the clock's range the turn stops where the tempo still fits.
    for (int i = 0; i < 1400; i++) {
        app.on_encoder(4, +1);
        if ((i & 63) == 63) pump();
    }
    pump();
    CHECK_EQ(int(UiProbe::tempo_tenths(app)), 2800);
    for (int i = 0; i < 20; i++) UiProbe::vari_turn(app, 1);
    pump(2);
    CHECK(UiProbe::vari(app) > 0 && UiProbe::vari(app) < 20);
    CHECK(host.tempo() <= 300.0f);
    CHECK(280.0f * vari_ratio(int8_t(UiProbe::vari(app) + 1)) > 300.0f);
    const int set = UiProbe::vari(app);
    // And a faster project tempo brings it back towards 0 rather than past 300, and says so
    // (the review's L4: it used to be silent).
    app.on_encoder(4, 200);                          // 300 BPM
    pump(2);
    CHECK_EQ(UiProbe::vari(app), 0);
    CHECK_EQ(int(app_engine().varispeed()), 0);
    CHECK_NEAR(host.tempo(), 300.0f, 0.01);
    CHECK_EQ(UiProbe::notice(app), "VARISPEED HELD 0");

    // Under an outside clock it is refused, and it drops back when the source changes.
    for (int i = 0; i < 1700; i++) {
        app.on_encoder(4, -1);
        if ((i & 63) == 63) pump();
    }
    pump();
    CHECK_EQ(int(UiProbe::tempo_tenths(app)), 1300);
    // Back at a tempo where it fits, the amount that was set comes back.
    CHECK_EQ(UiProbe::vari(app), set);
    CHECK_EQ(int(app_engine().varispeed()), set);
    CHECK_NEAR(host.tempo(), 130.0f * vari_ratio(int8_t(set)), 0.01);
    UiProbe::vari_turn(app, 30);
    pump(2);
    CHECK_EQ(UiProbe::vari(app), set + 30);
    host.set_source(ENAGA_CLOCK_MIDI);
    pump(2);
    CHECK_EQ(UiProbe::vari(app), 0);
    CHECK_EQ(int(app_engine().varispeed()), 0);
    CHECK_EQ(UiProbe::notice(app), "VARISPEED 0 EXT CLOCK");
    UiProbe::vari_turn(app, 10);
    pump(2);
    CHECK_EQ(UiProbe::vari(app), 0);
    CHECK_EQ(UiProbe::notice(app), "EXT CLOCK");
    CHECK(UiProbe::clock_refused(app));
    // Back on INTERNAL the clock takes the project's tempo again.
    host.set_source(ENAGA_CLOCK_INTERNAL);
    pump(2);
    CHECK_NEAR(host.tempo(), 130.0f, 0.01);
    CHECK(!UiProbe::clock_refused(app));
}

TEST(ui_stop_under_a_running_outside_clock_resets_nothing_until_the_clock_stops) {
    // F6 under MIDI or SYNC is refused by the clock, which keeps running. It used to post
    // `Cmd::stop` anyway, so every voice was cut and the playheads went back to step 1 while the
    // outside transport carried on. And an outside STOP, delivered through on_transport, posted
    // nothing, so nothing was released or reset when the master really stopped.
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    host.set_source(ENAGA_CLOCK_MIDI);
    host.set_running(true);
    for (uint32_t t = 0; t <= 24 * 5; t += 24) {
        host.deliver_tick(t, 0);
        pump();
    }
    CHECK_EQ(int(app_engine().status().playhead[0].load(std::memory_order_relaxed)), 5);

    key(ENAGA_KEY_F6);
    pump(2);
    CHECK(UiProbe::clock_refused(app));
    CHECK(host.running());
    CHECK_EQ(UiProbe::notice(app), "EXT CLOCK");
    CHECK_EQ(int(app_engine().status().playhead[0].load(std::memory_order_relaxed)), 5);

    // The master stops: STRATA follows it.
    host.set_running(false);
    app.on_transport(ENAGA_TRANSPORT_STOP, 24 * 5);
    pump(2);
    CHECK_EQ(int(app_engine().status().playhead[0].load(std::memory_order_relaxed)), 0);

    host.set_source(ENAGA_CLOCK_INTERNAL);
}

TEST(ui_f1_f5_restarts_every_track_from_step_1_while_playing) {
    // docs/SPEC.md's key table: F1 + F5 is "Restart from step 1". Running, the clock is located
    // to 0 and keeps going, and the playheads follow it back rather than carrying on from where
    // the pass count had got to.
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    key(ENAGA_KEY_F5);
    CHECK(host.running());
    for (uint32_t t = 0; t <= 24 * 5; t += 24) {
        host.deliver_tick(t, 0);
        pump();
    }
    CHECK_EQ(int(app_engine().status().playhead[0].load(std::memory_order_relaxed)), 5);

    const int locates = host.control_calls(ENAGA_CLOCK_LOCATE);
    shift_key(ENAGA_KEY_F5);
    pump(2);
    CHECK_EQ(host.control_calls(ENAGA_CLOCK_LOCATE), locates + 1);
    CHECK(host.running());
    CHECK_EQ(int(host.position()), 0);
    CHECK_EQ(UiProbe::notice(app), "RESTART");
    for (uint32_t t = 0; t <= 24 * 2; t += 24) {
        host.deliver_tick(t, 0);
        pump();
    }
    CHECK_EQ(int(app_engine().status().playhead[0].load(std::memory_order_relaxed)), 2);

    // Under an outside clock it is refused and nothing moves.
    host.set_source(ENAGA_CLOCK_MIDI);
    shift_key(ENAGA_KEY_F5);
    pump(2);
    CHECK(UiProbe::clock_refused(app));
    CHECK_EQ(UiProbe::notice(app), "EXT CLOCK");
    CHECK_EQ(int(app_engine().status().playhead[0].load(std::memory_order_relaxed)), 2);
    host.set_source(ENAGA_CLOCK_INTERNAL);
    key(ENAGA_KEY_F6);
}

TEST(ui_f1_f6_stops_cuts_and_resets_in_one_press) {
    // F1 + F6: "Stop and reset all tracks". One press does what STOP and its second press do,
    // drops a queued pattern change, and puts the clock back at 0.
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    key(ENAGA_KEY_F5);
    for (uint32_t t = 0; t <= 24 * 3; t += 24) {
        host.deliver_tick(t, 0);
        pump();
    }
    post_cmd(Cmd::queue_pattern, 0, 1, 0);
    pump(2);
    CHECK(app_engine().queue().pending);

    shift_key(ENAGA_KEY_F6);
    pump(2);
    CHECK(!host.running());
    CHECK_EQ(int(host.position()), 0);
    CHECK(!app_engine().queue().pending);
    CHECK_EQ(int(app_engine().status().playhead[0].load(std::memory_order_relaxed)), 0);
    CHECK_EQ(UiProbe::notice(app), "RESET");
    CHECK(!UiProbe::stop_armed(app));          // the cut is done: the next F6 is a plain stop

    // Refused under a running outside clock, like plain F6.
    host.set_source(ENAGA_CLOCK_MIDI);
    host.set_running(true);
    shift_key(ENAGA_KEY_F6);
    pump(2);
    CHECK(host.running());
    CHECK_EQ(UiProbe::notice(app), "EXT CLOCK");
    host.set_running(false);
    host.set_source(ENAGA_CLOCK_INTERNAL);
}

TEST(ui_f1_f6_puts_a_running_chain_back_on_its_first_entry) {
    // Roland, 2026-11-22: FUNC + STOP resets a running chain too, so the set starts again from
    // the top. A chain that is off stays off and the pattern stays where it is.
    Strata &app = fresh();
    (void)app;
    FakeHost &host = FakeHost::the();
    Project &incoming = app_engine().project_for_load();
    project_init(incoming);
    incoming.settings.chain_length = 2;
    incoming.chain[0] = ChainEntry{0, 0, 1};
    incoming.chain[1] = ChainEntry{0, 1, 1};
    post_cmd(Cmd::project_loaded);
    pump(2);

    key(ENAGA_KEY_F5);
    host.deliver_tick(0, 0);
    pump();
    post_cmd(Cmd::set_chain, 1);
    pump(2);
    host.deliver_tick(1536, 0);                    // the pass ends: entry 2, A02
    pump(2);
    CHECK_EQ(int(app_engine().chain().entry), 1);
    CHECK_EQ(int(app_engine().project().slot), 1);

    shift_key(ENAGA_KEY_F6);
    pump(2);
    CHECK(app_engine().chain().active);
    CHECK_EQ(int(app_engine().chain().entry), 0);
    CHECK_EQ(int(app_engine().project().slot), 0);

    // Chain off: F1 + F6 leaves the pattern alone.
    post_cmd(Cmd::set_chain, 0);
    post_cmd(Cmd::queue_pattern, 0, 1, 0);        // stopped, so A02 at once
    pump(2);
    shift_key(ENAGA_KEY_F6);
    pump(2);
    CHECK(!app_engine().chain().active);
    CHECK_EQ(int(app_engine().project().slot), 1);
}

TEST(ui_the_chain_page_follows_the_playing_entry_until_an_edit) {
    // Roland, 2026-12-10: while the chain plays, CHAIN's list scrolls with it, the cursor on the
    // playing entry; UP or DOWN (any edit) holds the cursor, and the next PLAY or STOP follows.
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    // The clock a quarter at a time up to `to`, a few blocks each, so each sweep sees it.
    uint32_t at = 0;
    auto play_to = [&](uint32_t to) {
        while (at < to) {
            at += 96;
            host.deliver_tick(at, 0);
            pump(6);
        }
    };
    Project &incoming = app_engine().project_for_load();
    project_init(incoming);
    incoming.settings.chain_length = 3;
    incoming.chain[0] = ChainEntry{0, 0, 1};
    incoming.chain[1] = ChainEntry{0, 1, 1};
    incoming.chain[2] = ChainEntry{0, 2, 1};
    post_cmd(Cmd::project_loaded);
    pump(2);
    key(ENAGA_KEY_F3);
    key(ENAGA_KEY_SELECT_RIGHT);
    CHECK_EQ(UiProbe::project_page(app), 1);
    CHECK(!screen_has(app, "FOLLOW"));             // stopped: nothing to follow

    key(ENAGA_KEY_F5);
    app.on_transport(ENAGA_TRANSPORT_START, 0);
    host.deliver_tick(0, 0);
    pump();
    post_cmd(Cmd::set_chain, 1);
    pump(6);
    CHECK_EQ(UiProbe::chain_cursor(app), 0);
    CHECK(screen_has(app, "FOLLOW"));
    check_layout(app, "CHAIN, following the playing entry");
    play_to(1536);                                 // the pass ends: entry 2
    CHECK_EQ(int(app_engine().chain().entry), 1);
    CHECK_EQ(UiProbe::chain_cursor(app), 1);       // the cursor went with it

    // UP holds the cursor where the user puts it, and the chain goes on without it.
    key(ENAGA_KEY_UP);
    pump(2);
    CHECK_EQ(UiProbe::chain_cursor(app), 0);
    CHECK(!screen_has(app, "FOLLOW"));
    play_to(3072);                                 // entry 3
    CHECK_EQ(int(app_engine().chain().entry), 2);
    CHECK_EQ(UiProbe::chain_cursor(app), 0);

    // An edit holds it too: VALUE on the held entry stays on it.
    app.on_transport(ENAGA_TRANSPORT_START, 0);    // PLAY follows again
    pump(6);
    CHECK_EQ(UiProbe::chain_cursor(app), 2);
    app.on_encoder(4, +1);
    pump(2);
    CHECK_EQ(int(app_engine().project().chain[2].repeats), 2);
    play_to(6144);                                 // entry 3's two passes, round to entry 1
    CHECK_EQ(int(app_engine().chain().entry), 0);
    CHECK_EQ(UiProbe::chain_cursor(app), 2);

    // STOP follows again: nothing moves while stopped, and the next PLAY shows where it is.
    host.set_running(false);
    app.on_transport(ENAGA_TRANSPORT_STOP, 0);
    pump(6);
    CHECK(!screen_has(app, "FOLLOW"));
    CHECK_EQ(UiProbe::chain_cursor(app), 2);
    host.set_running(true);
    app.on_transport(ENAGA_TRANSPORT_START, 0);
    pump(6);
    CHECK_EQ(UiProbe::chain_cursor(app), int(app_engine().chain().entry));

    post_cmd(Cmd::set_chain, 0);
    shift_key(ENAGA_KEY_F6);
    pump(2);
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

// --- the two ways a hold used to be stranded ------------------------------------------------
//
// docs/UNIT_CHECKLIST.md: "Hold a STEP key, change page or mode, let go, then turn an encoder. No
// parameter lock should appear. The hold was resolved against the CURRENT page on release and
// against the press's page on the way in, and KEYS, PERFORM and MUTE swallow the STEP keys
// entirely -- so a hold could be stranded forever, and the next encoder move wrote a lock onto a
// phantom step."

TEST(ui_hold_step_and_turn_value_sets_that_steps_note) {
    // docs/SPEC.md, "Step editing": hold STEP + VALUE: note. It used to turn the tempo.
    Strata &app = fresh();
    const Step &step = app_engine().pattern().tracks[0].steps[3];
    const int note = int(step.note);
    const uint8_t flags = step.flags;
    const uint32_t tempo = UiProbe::tempo_tenths(app);

    step_down(3);
    app.on_encoder(4, +2);
    pump(2);
    step_up(3);
    pump(2);
    CHECK_EQ(int(step.note), note + 2);
    CHECK_EQ(int(step.flags), int(flags));            // used as a modifier: no toggle
    CHECK_EQ(UiProbe::tempo_tenths(app), tempo);

    // One undo puts it back.
    shift_key(ENAGA_KEY_CLR);
    pump(2);
    CHECK_EQ(int(step.note), note);
}

TEST(ui_a_mutation_is_kept_with_ok_and_reverted_with_clr_in_any_mode) {
    // docs/SPEC.md: MUTATE, "OK keeps, CLR reverts". And F1 + CLR undoes one in PERFORM, where
    // plain CLR clears a macro -- before this a mutation could not be undone without leaving.
    Strata &app = fresh();
    for (int i = 0; i < 16; i += 4) {                // trigs for the velocity mutation to move
        if ((app_engine().pattern().tracks[0].steps[i].flags & kStepTrig) == 0) {
            step_down(i);
            step_up(i);
        }
    }
    pump(2);
    static TrackPattern before;
    std::memcpy(&before, &app_engine().pattern().tracks[0], sizeof before);
    const auto same = [] {
        return std::memcmp(&before, &app_engine().pattern().tracks[0], sizeof before) == 0;
    };
    const auto mutate = [&app] {
        app.on_pad_press(13, 100);
        app.on_pad_release(13);
        pump(2);
    };

    mutate();
    CHECK(!same());
    key(ENAGA_KEY_CLR);
    pump(2);
    CHECK(same());
    CHECK_EQ(UiProbe::notice(app), "REVERTED");

    mutate();
    CHECK(!same());
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK(!same());
    CHECK_EQ(UiProbe::notice(app), "KEPT");
    CHECK(!UiProbe::step_page(app));                 // OK was the verdict, not "open the step"
    shift_key(ENAGA_KEY_CLR);                        // and an undo after keeping still works
    pump(2);
    CHECK(same());

    // In PERFORM: F1 + CLR is undo, not "clear the macro".
    shift_key(ENAGA_KEY_F7);
    pump(2);
    mutate();
    key(ENAGA_KEY_OK);                               // kept
    CHECK(!same());
    shift_key(ENAGA_KEY_CLR);
    pump(2);
    CHECK(same());
    CHECK_EQ(UiProbe::notice(app), "UNDO");

    // A scene pad held + CLR erases that scene; F1 + OK is redo.
    post_cmd(Cmd::kit_store);
    post_cmd(Cmd::scene_capture, 0, 0, 0);
    pump(2);
    CHECK(scene_count(app_engine().scenes().scenes[0]) > 0);
    app.on_pad_press(7, 100);
    key(ENAGA_KEY_CLR);
    app.on_pad_release(7);
    pump(2);
    CHECK_EQ(scene_count(app_engine().scenes().scenes[0]), 0);
    CHECK_EQ(UiProbe::notice(app), "SCENE ERASED");
    shift_key(ENAGA_KEY_OK);
    pump(2);
    CHECK(!same());                                  // the mutation is back
    CHECK_EQ(UiProbe::notice(app), "REDO");
    key(ENAGA_KEY_F4);
    pump(2);
}

TEST(ui_a_pending_mutation_leaves_a_held_step_its_own_ok_and_clr) {
    // MUTATE, then hold a STEP + CLR to clear that step. The verdict used to take the CLR first:
    // the mutation was reverted instead, and because nothing marked the hold as used, its
    // release then TOGGLED the step's trig -- two edits nobody asked for. A held step, a range,
    // a scene pad and RESAMPLE all give OK and CLR a meaning of their own, and keep it.
    Strata &app = fresh();
    key(ENAGA_KEY_F4);
    for (int i = 0; i < 16; i += 4) {
        if ((app_engine().pattern().tracks[0].steps[i].flags & kStepTrig) == 0) {
            step_down(i);
            step_up(i);
        }
    }
    pump(2);
    const auto mutate = [&app] {
        app.on_pad_press(13, 100);
        app.on_pad_release(13);
        pump(2);
    };

    mutate();
    static TrackPattern mutated;
    std::memcpy(&mutated, &app_engine().pattern().tracks[0], sizeof mutated);
    CHECK((mutated.steps[4].flags & kStepTrig) != 0);
    step_down(4);
    key(ENAGA_KEY_CLR);                              // hold STEP 5 + CLR: clear that step
    step_up(4);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "STEP CLEARED");
    CHECK((app_engine().pattern().tracks[0].steps[4].flags & kStepTrig) == 0);
    // Nothing else moved: the mutation is still there on the other steps.
    CHECK_EQ(app_engine().pattern().tracks[0].steps[8].velocity, mutated.steps[8].velocity);
    CHECK_EQ(app_engine().pattern().tracks[0].steps[12].velocity, mutated.steps[12].velocity);

    // Hold STEP + OK opens the step page rather than keeping the mutation.
    mutate();
    step_down(8);
    key(ENAGA_KEY_OK);
    step_up(8);
    pump(2);
    CHECK(UiProbe::step_page(app));
    CHECK_EQ(UiProbe::page_step(app), 8);
    key(ENAGA_KEY_OK);                               // close it
    pump(2);

    // RESAMPLE: OK arms the take, CLR cancels it -- not a verdict on a mutation.
    mutate();
    shift_key(ENAGA_KEY_F2);                         // RESAMPLE: a mode change settles it
    pump(2);
    mutate();
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK(std::strcmp(UiProbe::notice(app), "KEPT") != 0);
    key(ENAGA_KEY_CLR);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "CANCELLED");
    key(ENAGA_KEY_F4);
    pump(2);
}

TEST(ui_leaving_the_app_ends_a_held_midi_note) {
    // App::stop, the switch to another app or a power-off: a KEYS pad still down with MIDI OUT
    // on sent a note nobody could stop once STRATA was gone.
    Strata &app = fresh();
    post_cmd(Cmd::set_midi_out, 7);                 // track 1 to channel 7
    pump(2);
    open_keys();                                     // KEYS
    FakeHost::the().clear_midi();
    app.on_pad_press(0, 100);                        // the piano's C
    pump(2);
    CHECK_EQ(FakeHost::the().midi_messages(0x90, 7), 1);
    app.stop();
    CHECK_EQ(FakeHost::the().midi_messages(0x80, 7), 1);
    app.on_pad_release(0);
    post_cmd(Cmd::set_midi_out, 0);
    key(ENAGA_KEY_F4);
    pump(2);
}

TEST(ui_an_undo_settles_a_pending_mutation) {
    // MUTATE, then F1 + CLR takes it back. The mutation used to stay "pending", so the next plain
    // CLR undid a SECOND level -- the edit before the mutation -- and said REVERTED.
    Strata &app = fresh();
    key(ENAGA_KEY_F4);
    for (int i = 0; i < 16; i += 4) {
        if ((app_engine().pattern().tracks[0].steps[i].flags & kStepTrig) == 0) {
            step_down(i);
            step_up(i);
        }
    }
    step_down(1);                                    // the edit before the mutation: a trig
    step_up(1);
    pump(2);
    const bool had_trig = (app_engine().pattern().tracks[0].steps[1].flags & kStepTrig) != 0;

    app.on_pad_press(13, 100);                       // MUTATE
    app.on_pad_release(13);
    pump(2);
    shift_key(ENAGA_KEY_CLR);                        // undo: the mutation is gone
    pump(2);
    key(ENAGA_KEY_CLR);                              // plain CLR: erases the track, as in GRID
    pump(2);
    CHECK(std::strcmp(UiProbe::notice(app), "REVERTED") != 0);
    shift_key(ENAGA_KEY_CLR);                        // and that erase undoes back to the trig
    pump(2);
    CHECK_EQ((app_engine().pattern().tracks[0].steps[1].flags & kStepTrig) != 0, had_trig);
}

TEST(ui_a_hold_that_crosses_a_page_change_resolves_to_the_step_it_started_on) {
    Strata &app = fresh();
    CHECK_EQ(UiProbe::page(app), 0);

    step_down(3);                                  // page 1, so absolute step 3
    CHECK_EQ(UiProbe::held_step(app), 3);
    CHECK_EQ(UiProbe::held_key(app), 3);

    key(ENAGA_KEY_OCTAVE_RIGHT);                   // the page moves under the finger
    CHECK_EQ(UiProbe::page(app), 1);
    CHECK_EQ(UiProbe::held_step(app), 3);          // the press's step, not the current page's

    step_up(3);
    pump();

    // The key you let go of is the key you pressed: step 3 toggled, step 19 untouched.
    CHECK(trig_at(0, 3));
    CHECK(!trig_at(0, 19));
    CHECK_EQ(UiProbe::held_step(app), -1);
    CHECK_EQ(UiProbe::held_key(app), -1);
    CHECK(!UiProbe::held_used(app));

    // And the hold is not stranded: the next encoder move is a kit edit, not a lock on a step
    // nobody is touching.
    const int param = encoder_param(0);
    pump(2);
    const uint8_t before = app_engine().params(0).v[param];
    app.on_encoder(0, +7);
    pump();
    CHECK_EQ(int(app_engine().params(0).v[param]), knob_result(0, param, int(before), +7));
    CHECK_EQ(locks_on_track(0), 0);
    CHECK_EQ(int(undo_depth()), 1);                // the toggle only; no lock was recorded
}

TEST(ui_a_hold_that_crosses_a_mode_change_is_dropped_rather_than_stranded) {
    // The menu and the list screens take the STEP keys ahead of `on_step_key`, so a key held
    // across the change never delivers its release. The mode change therefore has to drop the hold itself, and the
    // step must NOT toggle: nothing resolved it, so nothing happened to it.
    struct Case {
        const char *name;
        int mode_key;
        bool shift;
        Mode expected;
    };
    const Case cases[] = {
        {"MENU", ENAGA_KEY_F4, true, Mode::menu},
        {"PERFORM", ENAGA_KEY_F7, true, Mode::perform},
        {"PROJECT", ENAGA_KEY_F3, false, Mode::project},
        {"EDIT", ENAGA_KEY_F8, false, Mode::edit},
        {"MIXER", ENAGA_KEY_F7, false, Mode::mixer},
    };

    for (const Case &c : cases) {
        Strata &app = fresh();
        const int kStep = 5;

        step_down(kStep);
        CHECK_EQ(UiProbe::held_step(app), kStep);

        if (c.shift) shift_key(c.mode_key); else key(c.mode_key);
        CHECK_EQ(UiProbe::mode(app), int(c.expected));
        CHECK_EQ(UiProbe::held_step(app), -1);     // dropped by the mode change
        CHECK_EQ(UiProbe::held_key(app), -1);

        step_up(kStep);                            // swallowed, or matched against nothing
        pump();
        CHECK(!trig_at(0, kStep));                 // either way, no trig toggled

        key(ENAGA_KEY_F4);                         // back to GRID
        const int param = encoder_param(2);
        const uint8_t before = app_engine().params(0).v[param];
        app.on_encoder(2, +2);
        pump();
        CHECK_EQ(int(app_engine().params(0).v[param]), int(before) + 2);
        CHECK_EQ(locks_on_track(0), 0);            // no phantom lock
        CHECK_EQ(int(undo_depth()), 0);            // and no pattern edit at all
    }
}

TEST(ui_a_performance_pad_pressed_during_a_hold_drops_the_hold) {
    // The third of three ways a STEP hold could outlive its key, and the one a mode change does
    // not cover: MUTE mode and the scene pads swallow the STEP keys too, and neither is a MODE --
    // they are performance-row pads, and the row deliberately works in every mode, so
    // `on_perform_pad` does not and should not call `leave_mode()`. It calls `drop_hold()`.
    //
    // Both branches in `on_key` return on the RELEASE as well as the press, so without this the
    // release never reached `on_step_key`: "hold STEP 1, tap the MUTE pad, let go" left
    // `held_step_` set with no key down, and the next encoder turn wrote a parameter lock onto a
    // step nobody was touching. The other two routes were a page change and a mode change.
    {
        // MUTE pressed AFTER the STEP edits that step (D6), so MUTE mode is reached pad first.
        Strata &app = fresh();
        app.on_pad_press(5, 100);                  // MUTE mode on
        CHECK(UiProbe::mute_mode(app));
        step_down(0);                              // swallowed by the MUTE branch
        app.on_pad_release(5);
        step_up(0);

        CHECK_EQ(UiProbe::held_step(app), -1);
        app.on_encoder(0, +4);
        pump();
        CHECK_EQ(locks_on_track(0), 0);            // no phantom lock
        CHECK_EQ(int(step_of(0, 0).lock_count), 0);
        app.on_pad_press(5, 100);                  // MUTE mode off again
        app.on_pad_release(5);
    }
    {
        Strata &app = fresh();
        step_down(2);
        app.on_pad_press(7, 100);                  // scene A held: STEP keys become the scenes
        CHECK_EQ(UiProbe::scene_holding(app), 0);
        CHECK_EQ(UiProbe::held_step(app), -1);
        step_up(2);
        app.on_pad_release(7);

        CHECK_EQ(UiProbe::held_step(app), -1);
        app.on_encoder(0, +4);
        pump();
        CHECK_EQ(locks_on_track(0), 0);
    }

    // And the pad still does its job: dropping the hold must not have swallowed the gesture it
    // was pressed for.
    {
        Strata &app = fresh();
        app.on_pad_press(5, 100);
        CHECK(UiProbe::mute_mode(app));
        app.on_pad_release(5);
        app.on_pad_press(5, 100);
        CHECK(!UiProbe::mute_mode(app));
    }
}

// --- two steps are a range ------------------------------------------------------------------

TEST(ui_hold_a_note_and_press_a_later_step_and_its_len_reaches_that_step) {
    Strata &app = fresh();
    key(ENAGA_KEY_STEP1 + 0);                      // a note on step 1
    pump(2);
    CHECK(trig_at(0, 0));
    const uint8_t before = step_of(0, 0).length;

    // Step 1 held, step 4 pressed: four steps, set when the first key comes up.
    step_down(0);
    step_down(3);
    CHECK_EQ(UiProbe::notice(app), "LEN 4 STP");
    pump(2);
    CHECK_EQ(int(step_of(0, 0).length), int(before));   // nothing yet, while held
    step_up(3);
    step_up(0);
    pump(2);
    CHECK_EQ(int(step_of(0, 0).length), int(length_index_within_steps(4)));
    CHECK(trig_at(0, 0));                          // and the release toggled nothing
    CHECK(!trig_at(0, 3));

    // Five steps: the table has 4 and 6, and the note never runs past the step pressed.
    step_down(0);
    step_down(4);
    step_up(4);
    step_up(0);
    pump(2);
    CHECK_EQ(int(length_sixteenths(step_of(0, 0).length)), 4 * 16);

    // The selection is still a selection: a copy afterwards puts the old LEN back first, so
    // the copy is the only change.
    const uint8_t was = step_of(0, 0).length;
    step_down(0);
    step_down(1);                                  // two steps
    step_up(1);
    step_up(0);
    pump(2);
    CHECK_EQ(int(step_of(0, 0).length), int(length_index_within_steps(2)));
    app.on_key(ENAGA_KEY_F1, true);
    key(ENAGA_KEY_UP);                             // FUNC+UP: copy
    app.on_key(ENAGA_KEY_F1, false);
    pump(2);
    CHECK_EQ(int(step_of(0, 0).length), int(was));

    // Used while still held -- a knob, CLR -- it is not a length at all.
    step_down(0);
    step_down(7);
    app.on_encoder(0, +1);                         // A: transpose the range
    step_up(7);
    step_up(0);
    pump(2);
    CHECK_EQ(int(step_of(0, 0).length), int(was));

    // Held on an EMPTY step, or pressed earlier: only a range.
    step_down(5);
    step_down(9);
    CHECK_EQ(UiProbe::notice(app), "RANGE");
    step_up(9);
    step_up(5);
    step_down(8);
    step_down(0);
    CHECK_EQ(UiProbe::notice(app), "RANGE");
    step_up(0);
    step_up(8);
    pump(2);
    CHECK_EQ(int(step_of(0, 0).length), int(was));
    key(ENAGA_KEY_CLR);                            // the range 1-9, and step 1 with it
    pump(2);
}

TEST(ui_the_step_page_wins_over_the_step_key_still_held_open_it) {
    // Hold STEP + OK opens the step page; a hand still on the STEP key turning C must change
    // LEN, the page's third field, and not lock C (CUT on a VA) on the step.
    Strata &app = fresh();
    key(ENAGA_KEY_STEP1 + 2);
    pump(2);
    const uint8_t before = step_of(0, 2).length;
    step_down(2);
    key(ENAGA_KEY_OK);
    CHECK(UiProbe::step_page(app));
    app.on_encoder(2, +2);
    pump(2);
    CHECK_EQ(int(step_of(0, 2).length), int(before) + 2);
    CHECK_EQ(int(step_of(0, 2).lock_count), 0);
    step_up(2);
    pump(2);
    CHECK(trig_at(0, 2));                          // the release is not a tap
    key(ENAGA_KEY_OK);                             // close the page
    key(ENAGA_KEY_CLR);
    pump(2);
}

TEST(ui_two_held_steps_make_a_range_that_survives_until_a_fresh_single_press) {
    Strata &app = fresh();

    // Eight trigs, so what an erase took is visible.
    for (int s = 0; s < 8; s++) key(ENAGA_KEY_STEP1 + s);
    pump(2);
    for (int s = 0; s < 8; s++) CHECK(trig_at(0, s));

    step_down(2);
    step_down(6);                                  // the second key makes the pair a selection
    CHECK_EQ(UiProbe::range_first(app), 2);
    CHECK_EQ(UiProbe::range_last(app), 6);
    // Held on a note and pressed later: the selection also offers that note's LEN (the test
    // after this one); CLR below erases the step with it.
    CHECK_EQ(UiProbe::notice(app), "LEN 4 STP");
    CHECK(UiProbe::held_used(app));                // so the first key's release is not a tap

    step_up(6);
    step_up(2);
    pump();
    CHECK_EQ(UiProbe::range_first(app), 2);        // the range outlives both keys
    CHECK_EQ(UiProbe::range_last(app), 6);
    CHECK_EQ(UiProbe::held_step(app), -1);
    for (int s = 0; s < 8; s++) CHECK(trig_at(0, s));   // and neither key toggled anything

    // A range is what CLR erases, and only that range.
    key(ENAGA_KEY_CLR);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "RANGE CLEARED");
    CHECK(trig_at(0, 0));
    CHECK(trig_at(0, 1));
    for (int s = 2; s <= 6; s++) CHECK(!trig_at(0, s));
    CHECK(trig_at(0, 7));

    // Backwards makes the same range: the pair is sorted, not ordered.
    step_down(5);
    step_down(1);
    CHECK_EQ(UiProbe::range_first(app), 1);
    CHECK_EQ(UiProbe::range_last(app), 5);
    step_up(1);
    step_up(5);

    // A fresh single press drops it. Without that, a range made minutes ago is still what the
    // next CLR erases, which is the sort of thing that loses someone's pattern.
    step_down(9);
    CHECK_EQ(UiProbe::range_first(app), -1);
    CHECK_EQ(UiProbe::range_last(app), -1);
    step_up(9);
    pump();

    // So CLR now takes the whole track, which is the gesture the selection was standing in front
    // of.
    key(ENAGA_KEY_CLR);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "CLEARED FUNC+CLR UNDO");
    for (int s = 0; s < kStepsPerTrack; s++) CHECK(!trig_at(0, s));
}

TEST(ui_a_range_belongs_to_the_track_and_screen_it_was_made_on) {
    // A range made on track 1 and left standing was what CLR erased on track 2 as well, and in
    // EDIT, where SEL is not drawn.
    Strata &app = fresh();
    key(ENAGA_KEY_F4);
    for (int s = 0; s < 8; s++) key(ENAGA_KEY_STEP1 + s);
    pump(2);
    step_down(2);
    step_down(6);
    step_up(6);
    step_up(2);
    CHECK_EQ(UiProbe::range_first(app), 2);

    key(ENAGA_KEY_DOWN);                           // track 2
    CHECK_EQ(UiProbe::selected(app), 1);
    CHECK_EQ(UiProbe::range_first(app), -1);
    key(ENAGA_KEY_UP);
    CHECK_EQ(UiProbe::range_first(app), -1);       // and it does not come back with track 1
    key(ENAGA_KEY_CLR);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "CLEARED FUNC+CLR UNDO");

    for (int s = 0; s < 8; s++) key(ENAGA_KEY_STEP1 + s);
    pump(2);
    step_down(2);
    step_down(6);
    step_up(6);
    step_up(2);
    CHECK_EQ(UiProbe::range_first(app), 2);
    key(ENAGA_KEY_F8);                             // EDIT
    CHECK_EQ(UiProbe::range_first(app), -1);
    key(ENAGA_KEY_F4);
    key(ENAGA_KEY_CLR);
    pump(2);
    for (int s = 0; s < kStepsPerTrack; s++) CHECK(!trig_at(0, s));
}

// --- the mode keys --------------------------------------------------------------------------

TEST(ui_every_mode_key_closes_the_step_page) {
    // "Every one of these ends a STEP hold as well" is the test above; this one is the other half
    // of `leave_mode`, and it matters because the step page is a screen you can forget you are in:
    // while it is open, A-D edit one step's fields instead of the track's sound.
    struct Case {
        int mode_key;
        bool shift;
        Mode expected;
    };
    const Case cases[] = {
        {ENAGA_KEY_F3, false, Mode::project}, {ENAGA_KEY_F4, false, Mode::grid},
        {ENAGA_KEY_F7, false, Mode::mixer},   {ENAGA_KEY_F8, false, Mode::edit},
        {ENAGA_KEY_F4, true, Mode::menu},     {ENAGA_KEY_F7, true, Mode::perform},
    };

    for (const Case &c : cases) {
        Strata &app = fresh();

        // Hold STEP + OK opens the step page on that step (docs/SPEC.md, "Step editing").
        step_down(7);
        key(ENAGA_KEY_OK);
        CHECK(UiProbe::step_page(app));
        CHECK_EQ(UiProbe::page_step(app), 7);
        CHECK_EQ(UiProbe::mode(app), int(Mode::grid));   // it is a GRID screen, whatever was on
        step_up(7);
        pump();
        CHECK(!trig_at(0, 7));                           // OK spent the hold, so no tap

        if (c.shift) shift_key(c.mode_key); else key(c.mode_key);
        CHECK_EQ(UiProbe::mode(app), int(c.expected));
        CHECK(!UiProbe::step_page(app));
    }
}

TEST(ui_hold_step_and_an_upper_pad_edits_the_step) {
    // D6, "STEP first edits, pad first performs": with STEP 5 held, FILL, REPEAT, MUTE and MUTATE
    // step the condition, ratchet, A:B and probability round their cycles (core/stepedit.hpp),
    // say so on the bottom line, and perform nothing. The STEP coming up toggles nothing.
    Strata &app = fresh();
    const bool had = trig_at(0, 4);
    step_down(4);
    app.on_pad_press(13, 100);                             // MUTATE: probability
    pump(2);
    CHECK_EQ(int(step_of(0, 4).probability), 75);
    CHECK_EQ(UiProbe::notice(app), "STEP 5 PROB 75%");
    CHECK(!UiProbe::mutation_pending(app));                // no mutation ran
    app.on_pad_release(13);
    app.on_pad_press(13, 100);
    app.on_pad_release(13);
    pump(2);
    CHECK_EQ(int(step_of(0, 4).probability), 50);
    CHECK_EQ(UiProbe::notice(app), "STEP 5 PROB 50%");

    app.on_pad_press(1, 100);                              // FILL: the fill condition
    pump(2);
    CHECK_EQ(int(condition_kind(step_of(0, 4).condition)), int(Condition::FILL));
    CHECK(!UiProbe::fill_held(app));                       // the fill is not played
    CHECK_EQ(UiProbe::notice(app), "STEP 5 COND FILL");
    app.on_pad_release(1);

    app.on_pad_press(5, 100);                              // MUTE: A:B, not MUTE mode
    pump(2);
    CHECK_EQ(int(step_of(0, 4).condition), int(condition_pack_a_b(1, 2)));
    CHECK(!UiProbe::mute_mode(app));
    app.on_pad_release(5);

    app.on_pad_press(3, 100);                              // REPEAT: the ratchet
    pump(2);
    CHECK_EQ(int(ratchet_count(step_of(0, 4).ratchet)), 2);
    CHECK_EQ(UiProbe::notice(app), "STEP 5 RTCH 2");
    app.on_pad_release(3);
    for (int i = 0; i < 3; i++) {                          // 3, 4, then off
        app.on_pad_press(3, 100);
        app.on_pad_release(3);
        pump(2);                                           // a hand is slower than a block
    }
    pump(2);
    CHECK_EQ(int(ratchet_count(step_of(0, 4).ratchet)), 1);
    CHECK_EQ(UiProbe::notice(app), "STEP 5 RTCH OFF");

    step_up(4);
    pump(2);
    CHECK_EQ(trig_at(0, 4), had);                          // the hold was used: no toggle
    CHECK_EQ(UiProbe::held_step(app), -1);

    // Pad first performs: FILL held, then STEP 9, is the fill trig (backlog 5), as before.
    app.on_pad_press(1, 100);
    CHECK(UiProbe::fill_held(app));
    step_down(8);
    step_up(8);
    app.on_pad_release(1);
    pump(2);
    CHECK(trig_at(0, 8));
    CHECK_EQ(int(condition_kind(step_of(0, 8).condition)), int(Condition::FILL));

    // A pad with no cycle performs (and drops the hold, as it always did); FUNC + a pad keeps
    // its chord.
    step_down(4);
    app.on_pad_press(7, 100);                              // SCENE A
    CHECK_EQ(UiProbe::scene_holding(app), 0);
    CHECK_EQ(UiProbe::held_step(app), -1);
    app.on_pad_release(7);
    step_up(4);
    step_down(4);
    app.on_key(ENAGA_KEY_F1, true);
    app.on_pad_press(1, 100);                              // FUNC + FILL: NOTE RPT
    CHECK_EQ(UiProbe::notice(app), "NOTE RPT");
    app.on_pad_release(1);
    app.on_pad_press(1, 100);
    app.on_pad_release(1);
    app.on_key(ENAGA_KEY_F1, false);
    step_up(4);
    pump(2);
}

TEST(ui_f1_picks_keys_over_grid_and_perform_over_mixer) {
    // The two gestures that share a key with a plain mode. Getting the shift test backwards here
    // would make KEYS and PERFORM unreachable, which no other test would notice.
    Strata &app = fresh();

    key(ENAGA_KEY_F4);
    CHECK_EQ(UiProbe::mode(app), int(Mode::grid));
    open_keys();
    CHECK_EQ(UiProbe::mode(app), int(Mode::keys));

    key(ENAGA_KEY_F7);
    CHECK_EQ(UiProbe::mode(app), int(Mode::mixer));
    shift_key(ENAGA_KEY_F7);
    CHECK_EQ(UiProbe::mode(app), int(Mode::perform));

    key(ENAGA_KEY_F8);
    CHECK_EQ(UiProbe::mode(app), int(Mode::edit));
    key(ENAGA_KEY_F3);
    CHECK_EQ(UiProbe::mode(app), int(Mode::project));
}

// --- KEYS mode ------------------------------------------------------------------------------

TEST(ui_the_step_keys_are_steps_in_keys_and_perform) {
    // D12: KEYS plays on the pads, so its STEP keys went back to being steps, and PERFORM's are
    // steps too since learn by turning retired their macro assignment. A tap toggles the trig,
    // a hold + OK opens the step page, and the pad-row keys pick which sixteen, as on GRID.
    // KEYS keeps its octave on LEFT/RIGHT and on the two octave pads.
    struct Case {
        const char *name;
        bool keys;
    };
    const Case cases[] = {{"KEYS", true}, {"PERFORM", false}};
    for (const Case &c : cases) {
        Strata &app = fresh();
        if (c.keys) open_keys(); else shift_key(ENAGA_KEY_F7);
        const int mode = UiProbe::mode(app);
        const bool had = trig_at(0, 5);
        step_down(5);
        step_up(5);
        pump(2);
        CHECK_EQ(trig_at(0, 5), !had);                     // a tap is a trig
        CHECK_EQ(UiProbe::mode(app), mode);                // and the screen stays

        key(ENAGA_KEY_OCTAVE_RIGHT);                       // the step page, not the octave
        CHECK_EQ(UiProbe::page(app), 1);
        const bool had_page_2 = trig_at(0, 16 + 2);
        step_down(2);
        step_up(2);
        pump(2);
        CHECK_EQ(trig_at(0, 18), !had_page_2);
        key(ENAGA_KEY_OCTAVE_LEFT);
        CHECK_EQ(UiProbe::page(app), 0);

        // Hold + VALUE is the step's note, so the release does not toggle.
        const bool before = trig_at(0, 5);
        step_down(5);
        app.on_encoder(4, +1);
        step_up(5);
        pump(2);
        CHECK_EQ(trig_at(0, 5), before);
        CHECK_EQ(UiProbe::mode(app), mode);

        if (c.keys) {
            const int octave = UiProbe::keys_octave(app);
            key(ENAGA_KEY_RIGHT);                          // the octave stays on the arrows
            CHECK_EQ(UiProbe::keys_octave(app), octave + 1);
            key(ENAGA_KEY_LEFT);
        }
        key(ENAGA_KEY_F4);
    }
}

TEST(ui_a_keys_pad_held_while_recording_gives_the_step_its_length) {
    // KEYS on VA POLY, REC on: a pad held for four steps records a step whose LEN is four steps,
    // so with SUS up the chord plays back as long as it was played. On a drum the hold is not
    // measured: LEN stays the one step a recorded hit always had.
    Strata &app = fresh();
    key(ENAGA_KEY_F8);
    for (int i = 0; i < 6; i++) key(ENAGA_KEY_DOWN);    // track 7, VA POLY
    CHECK_EQ(UiProbe::selected(app), 6);
    open_keys();
    CHECK_EQ(UiProbe::mode(app), int(Mode::keys));

    FakeHost &host = FakeHost::the();
    host.set_running(true);
    host.set_position(96);
    key(ENAGA_KEY_F2);                                  // REC on
    CHECK(UiProbe::rec(app));

    app.on_pad_press(4, 100);
    pump(2);
    host.set_position(96 + 4 * 24);                     // four steps later
    app.on_pad_release(4);
    pump(2);

    int where = -1;
    for (int s = 0; s < kStepsPerTrack; s++) {
        if (trig_at(6, s)) where = s;
    }
    CHECK(where >= 0);
    CHECK_EQ(int(step_of(6, where).length), 12);        // 4 steps (core/timing.hpp's table)

    // A quick tap on the same step's note again replaces its length with the tap's.
    host.set_position(96);
    app.on_pad_press(4, 100);
    pump(2);
    host.set_position(96 + 6);                          // a quarter of a step
    app.on_pad_release(4);
    pump(2);
    CHECK_EQ(int(step_of(6, where).length), 4);

    key(ENAGA_KEY_F2);
    host.set_running(false);
}

TEST(ui_a_note_repeat_held_while_recording_writes_one_roll_over_len) {
    // CyDrums P3: NOTE RPT on, REC on, a lower pad held for a bar records ONE step: the roll at
    // the repeat rate (1/16 by default) for the LEN the hold gives -- on a drum too, since the
    // LEN is the roll's length here, not a note's.
    Strata &app = fresh();
    app.on_key(ENAGA_KEY_F1, true);                    // FUNC + FILL: NOTE RPT
    app.on_pad_press(1, 100);
    app.on_pad_release(1);
    app.on_key(ENAGA_KEY_F1, false);
    CHECK(UiProbe::note_repeat_mode(app));

    FakeHost &host = FakeHost::the();
    host.set_running(true);
    host.set_position(96);                             // step 5
    key(ENAGA_KEY_F2);                                 // REC on
    CHECK(UiProbe::rec(app));

    app.on_pad_press(4, 100);                          // track 3
    pump(2);
    CHECK(app_engine().rolling(2));
    host.set_position(96 + 16 * 24);                   // a bar later
    app.on_pad_release(4);
    pump(2);
    CHECK(!app_engine().rolling(2));

    int where = -1;
    for (int s = 0; s < kStepsPerTrack; s++) {
        if (trig_at(2, s)) where = s;
    }
    CHECK(where >= 0);
    const Step &step = step_of(2, where);
    CHECK(ratchet_spans(step.ratchet));
    CHECK_EQ(int(ratchet_rate(step.ratchet)), int(ratchet_rate_for_ticks(24)));   // 1/16
    CHECK_EQ(int(step.length), 16);                    // 16 steps (core/timing.hpp's table)

    key(ENAGA_KEY_F2);
    host.set_running(false);
    app.on_key(ENAGA_KEY_F1, true);                    // NOTE RPT back off
    app.on_pad_press(1, 100);
    app.on_pad_release(1);
    app.on_key(ENAGA_KEY_F1, false);
    CHECK(!UiProbe::note_repeat_mode(app));
}

TEST(ui_a_held_keys_pad_on_a_drum_track_keeps_the_one_step_length) {
    Strata &app = fresh();
    open_keys();
    CHECK_EQ(UiProbe::selected(app), 0);                // track 1, KICK
    FakeHost &host = FakeHost::the();
    host.set_running(true);
    host.set_position(96);
    key(ENAGA_KEY_F2);
    app.on_pad_press(4, 100);
    pump(2);
    host.set_position(96 + 8 * 24);
    app.on_pad_release(4);
    pump(2);
    int recorded = 0;
    for (int s = 0; s < kStepsPerTrack; s++) {
        if (trig_at(0, s) && step_of(0, s).note == UiProbe::pad_note(app, 4)) {
            recorded++;
            CHECK_EQ(int(step_of(0, s).length), 8);
        }
    }
    CHECK(recorded > 0);
    key(ENAGA_KEY_F2);
    host.set_running(false);
}

TEST(ui_with_sus_up_a_track_pad_holds_its_note_until_it_comes_up) {
    // EDIT, ASR, SUS turned up, then the track's own pad: the note holds for as long as the
    // finger stays, as a KEYS pad does, and is let go with it. At SUS 0 the same pad is a hit
    // whose DEC runs on after the finger lifts, as it always was.
    Strata &app = fresh();
    strata::test::post(Cmd::scene_erase, 0, 0, uint8_t(app_engine().scene_slot(0)));
    strata::test::post(Cmd::scene_erase, 0, 0, uint8_t(app_engine().scene_slot(1)));
    pump();
    key(ENAGA_KEY_F8);
    goto_edit_page(app, Page::asr);
    for (int i = 0; i < 6; i++) key(ENAGA_KEY_DOWN);    // track 7, VA POLY
    CHECK_EQ(UiProbe::selected(app), 6);
    const int pad = 12;                                 // track 7's pad
    const int second = 48000 / strata::test::kRigBlock;

    // SUS 0: a hit. Lifting the pad straight away does not end it -- DEC does.
    post_cmd_track_param(6, 8, 100);                    // DEC long
    pump();
    app.on_pad_press(pad, 100);
    pump(2);
    app.on_pad_release(pad);
    pump(second / 10);
    CHECK(pump(1) > 0.01f);                             // still ringing 0.1 s after the lift

    pump(second * 4);
    app.on_encoder(1, +127);                            // B: SUS up
    pump();
    CHECK(app_engine().sounding(6).v[kAsrFirst + 1] > 100);
    app.on_pad_press(pad, 100);
    pump(second);
    CHECK_EQ(static_cast<const VaPoly *>(app_engine().machine(6))->sounding_voices(), 1);
    const float early = pump(second / 4);
    pump(second * 2);
    const float late = pump(second / 4);                // three seconds held
    CHECK(late > 0.1f);
    CHECK(late > early * 0.8f);
    app.on_pad_release(pad);
    pump(second / 2);
    // Let go with the finger. The voice, not the output: the sends' tails ring on.
    CHECK_EQ(static_cast<const VaPoly *>(app_engine().machine(6))->sounding_voices(), 0);

    // Back to the old envelope for the tests after this one.
    post_cmd_track_param(6, uint8_t(kAsrFirst + 1), 0);
    post_cmd_track_param(6, 8, 64);
    pump();
}

// --- the LOADING / SAVING banner ------------------------------------------------------------

namespace {

void check_layout(Strata &app, const char *where);   // defined with the layout tests

// Draw a frame and say whether the banner shows `word`: the word on the banner's row, alone, and
// the screen's own body not drawn under it.
bool banner_on_screen(Strata &app, const char *word) {
    FakeHost &host = FakeHost::the();
    enaga::Canvas canvas(g_pixels);
    host.clear_text();
    app.draw(canvas);
    bool found = false;
    for (int i = 0; i < host.text_count(); i++) {
        const FakeHost::TextDraw &d = host.text_draw(i);
        if (d.y == Strata::kBannerY + 8 && std::strcmp(d.text, word) == 0) found = true;
    }
    return found && g_pixels[(Strata::kBannerY + 1) * 128 + 2] == 15;   // the lit band
}

// Pumps with no frame drawn, which Enaga would never do for this long: service_banner's wait.
void pump_without_frames(int blocks) {
    Strata &app = the_app();
    for (int b = 0; b < blocks; b++) {
        for (int i = 0; i < kStereo; i++) g_out[i] = 0.0f;
        app.audio(nullptr, g_out, uint32_t(kBlk));
        app.update(g_ms);
        g_ms += 1;
        FakeHost::the().complete_loads();
        FakeHost::the().worker_slice();
    }
}

}  // namespace

TEST(ui_a_save_shows_its_banner_before_it_starts_and_until_it_ends) {
    // Roland, 2026-12-10: a load or a save may hold the main loop (and click once on the unit), so
    // the screen says so over its whole body, and the job starts only once that frame is drawn.
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    pump_until_idle();
    CHECK(!banner_on_screen(app, "SAVING"));

    const int saves = host.saves();
    app_storage().request_save();                  // what the FUNC menu's SAVE asks for
    pump_without_frames(20);                       // the ring drains; the save waits for a frame
    CHECK(app_storage().busy_text() == nullptr);
    CHECK_EQ(host.saves(), saves);
    CHECK(banner_on_screen(app, "SAVING"));        // the frame with the banner ...
    pump_without_frames(int(UiProbe::sweep_ms()) + 1);   // ... and the next sweep starts it
    CHECK_EQ(app_storage().busy_text(), "SAVING");
    CHECK(banner_on_screen(app, "SAVING"));        // up while it runs
    CHECK(pump_until_idle());
    CHECK(host.saves() > saves);
    CHECK(!banner_on_screen(app, "SAVING"));       // and gone with it
    check_layout(app, "GRID after a save");

    // No frame at all (a host that never draws): the save goes after kBannerWaitMs regardless.
    const int before = host.saves();
    app_storage().request_save();
    pump_without_frames(int(Strata::kBannerWaitMs) - 10);
    CHECK_EQ(host.saves(), before);
    pump_without_frames(400);
    CHECK(app_storage().busy_text() == nullptr);
    CHECK(host.saves() > before);
}

TEST(ui_a_stop_autosaves_under_its_banner_and_a_reload_loads_under_one) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    pump_until_idle();

    // A stop autosaves: AUTOSAVING.
    host.set_running(true);
    app.on_transport(ENAGA_TRANSPORT_START, 0);
    pump(4);
    host.set_running(false);
    app.on_transport(ENAGA_TRANSPORT_STOP, 0);
    pump_without_frames(10);
    CHECK(app_storage().busy_text() == nullptr);
    CHECK(banner_on_screen(app, "AUTOSAVING"));
    check_layout(app, "the AUTOSAVING banner");
    pump_without_frames(int(UiProbe::sweep_ms()) + 1);
    CHECK_EQ(app_storage().busy_text(), "AUTOSAVING");
    CHECK(pump_until_idle());
    CHECK(!banner_on_screen(app, "AUTOSAVING"));

    // RELOAD: LOADING, and the load (a background job) starts only after the frame.
    const int starts = host.worker_starts();
    app_storage().request_reload();                // what RELOAD PROJECT asks for
    pump_without_frames(10);
    CHECK_EQ(host.worker_starts(), starts);
    CHECK(banner_on_screen(app, "LOADING"));
    check_layout(app, "the LOADING banner");
    pump_without_frames(int(UiProbe::sweep_ms()) + 2);
    CHECK(host.worker_starts() > starts);
    pump_without_frames(400);
    CHECK(app_storage().banner_text() == nullptr);
    CHECK(!banner_on_screen(app, "LOADING"));

    // NEW PROJECT is a load too.
    app_storage().request_new(true);
    pump_without_frames(10);
    CHECK(banner_on_screen(app, "LOADING"));
    CHECK(pump_until_idle());
    CHECK(!banner_on_screen(app, "LOADING"));
}

// --- PLAY while the card is busy ------------------------------------------------------------

TEST(ui_play_is_refused_while_a_project_is_loading) {
    // docs/UNIT_CHECKLIST.md: "Press PLAY while a project is loading. It should refuse and say
    // LOADING, not start the transport over pattern memory that the load is halfway through
    // rewriting." The load is a background job that reads a file at a time and waits for each
    // read, so it is in flight for many passes -- the window this test sits in, and which the
    // emulator cannot produce on purpose.
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();

    menu_run(kMenuSave);                           // FUNC + HOME, OK: save, so there is
                                                   // something to read back
    CHECK_EQ(UiProbe::notice(app), "SAVING");
    CHECK(pump_until_idle());
    CHECK(app_storage().last_error() == nullptr);

    menu_run(kMenuReload);                         // RELOAD PROJECT, OK twice
    CHECK_EQ(UiProbe::notice(app), "OK AGAIN: RELOAD");
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "RELOADING");
    pump();                                        // the load waits for its banner ...
    CHECK(!app_storage().loading_project());
    CHECK(screen_has(app, "LOADING"));             // ... which this frame draws
    pump();                                        // one pass of service(): the load starts
    CHECK(app_storage().loading_project());

    const int starts_before = host.control_calls(ENAGA_CLOCK_START);
    key(ENAGA_KEY_F5);                             // PLAY
    CHECK_EQ(UiProbe::notice(app), "LOADING");
    CHECK(UiProbe::notice_showing(app));
    CHECK_EQ(host.control_calls(ENAGA_CLOCK_START), starts_before);   // it did not even ask
    CHECK(!host.running());
    CHECK(app_storage().loading_project());        // and the load was not disturbed

    // Once the load is done the same key works, so this is about the load and not about PLAY.
    CHECK(pump_until_idle());
    CHECK(app_storage().last_error() == nullptr);
    CHECK(!app_storage().loading_project());
    key(ENAGA_KEY_F5);
    CHECK_EQ(host.control_calls(ENAGA_CLOCK_START), starts_before + 1);
    CHECK(host.running());

    key(ENAGA_KEY_F6);                             // and stop again, for the test after this one
    CHECK(!host.running());
}

// --- the unsaved-changes mark ---------------------------------------------------------------

TEST(ui_the_five_wide_value_gestures_that_change_a_file_mark_the_project_dirty) {
    // docs/UNIT_CHECKLIST.md: six gestures built their command by hand and so skipped
    // `note_command` completely -- "a mutate, a live-recorded hit, a queued pattern, a macro
    // assignment, a morph move and a mixer level each changed a file while the screen went on
    // claiming the project was saved". Every post now goes through `post_command`, which is the
    // one place the dirty flags are fed.
    //
    // FIVE of the six, not six: `Cmd::set_morph` is deliberately in none of app/storage.cpp's
    // `mutates_*` lists, because "the morph POSITION and a macro's position do not [save] -- they
    // are where the performer's hands are, not part of the project". The test below this one pins
    // that, and the checklist line is wrong about the sixth rather than the code being wrong.
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();

    // 1. MUTATE, the upper pad. One undo level, then the mutation (it writes the pattern).
    save_and_clean();
    app.on_pad_press(13, 100);
    app.on_pad_release(13);
    CHECK(app_storage().dirty());

    // 2. A live-recorded hit: a pad played with REC on and the transport running.
    save_and_clean();
    key(ENAGA_KEY_F4);
    key(ENAGA_KEY_F2);
    CHECK(UiProbe::rec(app));
    host.set_running(true);
    host.set_position(96);
    app.on_pad_press(0, 100);
    app.on_pad_release(0);
    CHECK(app_storage().dirty());
    key(ENAGA_KEY_F2);
    host.set_running(false);

    // 3. A queued pattern change: PROJECT mode, a STEP key.
    save_and_clean();
    key(ENAGA_KEY_F3);
    step_down(1);
    step_up(1);
    CHECK(app_storage().dirty());

    // 4. A macro assignment: PERFORM mode, a STEP key picks the parameter.
    save_and_clean();
    shift_key(ENAGA_KEY_F7);
    CHECK_EQ(UiProbe::mode(app), int(Mode::perform));
    step_down(0);
    step_up(0);
    CHECK(app_storage().dirty());

    // 5. A mixer level, which is a float and so cannot travel through `post`'s byte arguments.
    save_and_clean();
    key(ENAGA_KEY_F7);
    CHECK_EQ(UiProbe::mode(app), int(Mode::mixer));
    const float level_before = app_engine().level(UiProbe::mixer_bank(app) * 4);
    app.on_encoder(0, +3);
    pump(2);
    CHECK(app_storage().dirty());
    CHECK(app_engine().level(UiProbe::mixer_bank(app) * 4) > level_before);
}

TEST(ui_a_morph_move_is_heard_but_does_not_make_the_project_dirty) {
    // The sixth gesture, and the one that is not a file change: the morph is where the performer's
    // hands are. It still has to go through `post_command` -- that is what the one-function rule is
    // for -- and `note_command` is what decides it changes no file. So the assertion is that the
    // morph MOVED and the project stayed clean, which is the pair that says the post happened and
    // was classified rather than skipped.
    Strata &app = fresh();

    shift_key(ENAGA_KEY_F7);                       // PERFORM
    CHECK_EQ(UiProbe::mode(app), int(Mode::perform));
    save_and_clean();

    CHECK_EQ(int(app_engine().morph()), 0);
    app.on_encoder(4, +8);                         // VALUE is the morph in this mode
    pump(2);
    CHECK(app_engine().morph() > 0);
    CHECK(!app_storage().dirty());

    // And a macro position, for the same reason: a knob under a hand is not an edit.
    app.on_encoder(0, +10);
    pump(2);
    CHECK(!app_storage().dirty());
    CHECK(app_engine().macro_position(0) > 0);
}

// --- the screen -----------------------------------------------------------------------------

TEST(ui_the_grid_draws_a_trig_where_the_trig_is) {
    // `FakeHost::t_text` draws nothing, so text cannot be read back -- but `Canvas::rect` writes
    // real pixels, and the grid is rects. This pins the mapping docs/SPEC.md gives: "an 8 x 16
    // mini-grid of all tracks (8 px per step), the selected track highlighted", a filled cell for
    // a trig and a dot for an empty step. Cells are 5 x 6, seven pixels apart from x 9, after
    // a gutter with the track's number and level.
    Strata &app = fresh();
    enaga::Canvas canvas(g_pixels);

    const int top = 18;                            // track 1's row
    const uint8_t *px = g_pixels;
    const auto at = [px](int x, int y) { return int(px[y * enaga::Canvas::width + x]); };

    app.draw(canvas);
    CHECK_EQ(at(11, top + 3), 5);                  // an empty step: a dot, a beat's first brighter
    CHECK_EQ(at(11, top + 1), 0);                  // and nothing above it
    CHECK_EQ(at(0, top), 12);                      // the selected track's marker, at x = 0

    key(ENAGA_KEY_STEP1);                          // a trig on step 1 of track 1
    pump(2);
    CHECK(trig_at(0, 0));
    app.draw(canvas);

    CHECK_EQ(at(9, top + 1), 11);                  // the cell is filled now, 5 x 6 from (9, 21):
    CHECK_EQ(at(13, top + 6), 11);                 // five wide, so step 16 ends at x 118 and
    CHECK_EQ(at(14, top + 1), 0);                  // the frame's meter keeps x 126-127
    CHECK_EQ(at(18, top + 3), 3);                  // step 2 is still a dot
    CHECK_EQ(at(18, top + 1), 0);

    // Track 2's row is eight pixels lower and has no trig, so the mapping is per track as well.
    CHECK_EQ(at(11, top + 9 + 3), 5);
    CHECK_EQ(at(11, top + 9 + 1), 0);
}

// --- pad pressure ---------------------------------------------------------------------------
//
// docs/SPEC.md: "Pad pressure modulates the selected track's macro 1 while a pad is held", using
// Enaga's `on_pad_pressure` event, which is already 0-127 through its own cube curve. The spec's
// `[rev]` note is explicit that the app-side smoothing this document originally planned over raw
// readings is no longer needed, so there is none -- adding any would be undoing Enaga's shaping
// with a second guess at it.
//
// None of this can be FELT here. Whether a cube curve under a finger reads as expressive is a
// question for the unit, and docs/UNIT_CHECKLIST.md carries it. What these pin is the part that
// can be wrong without anyone noticing on hardware: which pad owns the macro, that letting go
// puts the knob's value back rather than leaving it where the finger lifted, and that a pad held
// steady does not flood the command ring.

// Wind macro 1's knob to the bottom, then up to `value`, and come back to GRID.
//
// `fresh()` resets the fake host and the project; it does NOT reset the App, which is one shared
// static whose UI state -- the selected mode, the knob positions, the page -- survives from test
// to test. That is deliberate (there is no App::reset and inventing one for tests would be a
// behaviour-free function in production code), and it means a test about pressure cannot assume
// macro 1's knob is at zero: the test before it may have left it at 127, and pressure only ever
// pushes the macro UP from the knob.
void set_macro_knob(Strata &app, int value) {
    const int mode_before = UiProbe::mode(app);
    app.on_key(ENAGA_KEY_F1, true);
    app.on_key(ENAGA_KEY_F7, true);
    app.on_key(ENAGA_KEY_F7, false);
    app.on_key(ENAGA_KEY_F1, false);
    // Pumped as it winds, not once at the end. Each click posts a command and the audio side
    // takes a bounded number per block (Commands::kMaxPerBlock), so 135 clicks into one block
    // overruns the ring and the last value never arrives -- which is a real property of the two
    // contexts and not a quirk of the test: a fast knob sweep is paced by the audio side.
    for (int i = 0; i < 80; i++) {
        app.on_encoder(0, -1);                             // the encoder moves by 2 a click
        if (i % 8 == 7) pump();
    }
    for (int i = 0; i < value / 2; i++) {
        app.on_encoder(0, +1);
        if (i % 8 == 7) pump();
    }
    pump(2);
    if (mode_before != int(Mode::perform)) {
        app.on_key(ENAGA_KEY_F4, true);
        app.on_key(ENAGA_KEY_F4, false);
    }
}

TEST(ui_pad_pressure_bends_macro_one_and_lets_it_go) {
    Strata &app = fresh();
    set_macro_knob(app, 0);

    // A macro has to be ASSIGNED to do anything audible, but what is tested here is the value
    // the UI sends, which is observable whether or not a target exists.
    app.on_pad_press(0, 100);
    pump();
    const int track = UiProbe::selected(app);
    CHECK_EQ(track, 0);
    CHECK_EQ(UiProbe::pressure_pad(app), -1);          // a press alone is not a bend

    app.on_pad_pressure(0, 90);
    pump();
    CHECK_EQ(UiProbe::pressure_pad(app), 0);
    CHECK_EQ(int(app_engine().macro_position(0)), 90);

    app.on_pad_pressure(0, 120);
    pump();
    CHECK_EQ(int(app_engine().macro_position(0)), 120);

    // Let go: back to where the ENCODER left it, not to zero and not to where the finger lifted.
    app.on_pad_release(0);
    pump();
    CHECK_EQ(UiProbe::pressure_pad(app), -1);
    CHECK_EQ(int(app_engine().macro_position(0)), int(UiProbe::macro_knob(app, 0)));
}

TEST(ui_pad_pressure_only_pushes_the_macro_up_from_the_knob) {
    // A pad that bent the macro DOWN would mean resting a finger on a pad changed the sound away
    // from what the knob said. A performer leaning on a pad expects more of something.
    Strata &app = fresh();

    // Put the knob at 110 through PERFORM's encoder A, which is what owns macro 1.
    set_macro_knob(app, 110);
    const uint8_t knob = UiProbe::macro_knob(app, 0);
    CHECK(knob > 100);
    CHECK_EQ(int(app_engine().macro_position(0)), int(knob));

    // The pads play in GRID, so lean on one gently.
    app.on_pad_press(0, 100);
    app.on_pad_pressure(0, 10);
    pump();
    CHECK_EQ(int(app_engine().macro_position(0)), int(knob));    // not pulled down to 10

    app.on_pad_pressure(0, 127);
    pump();
    CHECK_EQ(int(app_engine().macro_position(0)), 127);          // and pushed up when it exceeds the knob
    app.on_pad_release(0);
}

TEST(ui_only_one_pad_owns_the_macro_and_only_the_selected_track) {
    Strata &app = fresh();
    set_macro_knob(app, 0);

    app.on_pad_press(0, 100);
    app.on_pad_pressure(0, 80);
    pump();
    CHECK_EQ(UiProbe::pressure_pad(app), 0);
    CHECK_EQ(int(app_engine().macro_position(0)), 80);

    // A second pad held does not take the macro from the first: two streams of 262 events a
    // second fighting over one value is not a feature.
    app.on_pad_pressure(1, 127);
    pump();
    CHECK_EQ(UiProbe::pressure_pad(app), 0);
    CHECK_EQ(int(app_engine().macro_position(0)), 80);

    // Releasing the second changes nothing; releasing the owner hands it back.
    app.on_pad_release(1);
    pump();
    CHECK_EQ(UiProbe::pressure_pad(app), 0);
    app.on_pad_release(0);
    pump();
    CHECK_EQ(UiProbe::pressure_pad(app), -1);

    // And a pad on a track that is not selected does nothing: "the SELECTED track's macro 1".
    app.on_pad_press(0, 100);                            // selects track 0
    pump();
    app.on_pad_pressure(4, 127);                         // a different track's pad
    pump();
    CHECK_EQ(UiProbe::pressure_pad(app), -1);
    app.on_pad_release(0);
}

TEST(ui_a_pad_held_steady_does_not_flood_the_command_ring) {
    // The event arrives about 262 times a second per pad (docs/SPEC.md). A pad held still sends
    // the same number over and over, and the audio side drains a bounded number of commands per
    // block -- so repeating it would push every other edit back behind a stream of identical
    // macro writes.
    Strata &app = fresh();
    set_macro_knob(app, 0);
    app.on_pad_press(0, 100);
    app.on_pad_pressure(0, 70);
    pump();
    CHECK_EQ(int(app_engine().macro_position(0)), 70);

    // Fifty identical events, then one that differs.
    for (int i = 0; i < 50; i++) app.on_pad_pressure(0, 70);
    CHECK(app_engine().commands().empty());              // nothing was posted
    app.on_pad_pressure(0, 71);
    CHECK(!app_engine().commands().empty());             // a change is
    pump();
    CHECK_EQ(int(app_engine().macro_position(0)), 71);
    app.on_pad_release(0);
}

TEST(ui_the_performance_row_is_not_pressure_sensitive) {
    // The seven upper pads are tools, not keys: fill, repeat, throw, the scene selectors. A
    // pressure event on one must not bend a macro, or leaning on FILL would change the sound.
    Strata &app = fresh();
    app.on_pad_press(5, 100);                            // MUTE, a performance pad
    app.on_pad_pressure(5, 127);
    pump();
    CHECK_EQ(UiProbe::pressure_pad(app), -1);
    app.on_pad_release(5);
}

TEST(ui_pad_pressure_clamps_a_value_outside_the_events_range) {
    // <enaga/app.hpp> documents the event as 0-127 and Enaga shapes it with its own cube curve,
    // so a value outside that should not arrive. The clamp is defensive, and `Cmd::set_macro`
    // carries the value in a uint8_t -- so without it a pressure of 200 would reach the macro as
    // 200 and 300 would arrive as 44, which is the wrong end of the knob.
    Strata &app = fresh();
    set_macro_knob(app, 0);
    app.on_pad_press(0, 100);

    app.on_pad_pressure(0, 200);
    pump();
    CHECK_EQ(int(app_engine().macro_position(0)), 127);

    app.on_pad_pressure(0, 300);
    pump();
    CHECK_EQ(int(app_engine().macro_position(0)), 127);   // not 44

    app.on_pad_pressure(0, -5);
    pump();
    CHECK_EQ(int(app_engine().macro_position(0)), 0);     // the knob's position, not a wrap
    app.on_pad_release(0);
}

// --- the resample gesture -------------------------------------------------------------------
//
// docs/SPEC.md's key table gives F1 + F2 to "Resample setup". Everything behind it was built and
// tested in tests/test_app.cpp; these are about it being REACHABLE, which is the step this
// project has forgotten before -- a feature with no gesture is a feature nobody has.

TEST(ui_f1_f2_opens_resample_setup_and_ok_arms_a_take) {
    Strata &app = fresh();
    CHECK_EQ(UiProbe::mode(app), int(Mode::grid));

    // F2 on its own is still REC, which is the other half of the key.
    const bool rec_before = UiProbe::rec(app);
    key(ENAGA_KEY_F2);
    CHECK(UiProbe::rec(app) != rec_before);
    CHECK_EQ(UiProbe::mode(app), int(Mode::grid));
    key(ENAGA_KEY_F2);                                   // back off

    app.on_key(ENAGA_KEY_F1, true);
    app.on_key(ENAGA_KEY_F2, true);
    app.on_key(ENAGA_KEY_F2, false);
    app.on_key(ENAGA_KEY_F1, false);
    CHECK_EQ(UiProbe::mode(app), int(Mode::resample));
    CHECK_EQ(UiProbe::rec(app) != rec_before, false);    // and it did not toggle REC as well

    // The two settings: encoder A walks the four lengths SPEC allows and FREE, the selection
    // keys the destination.
    CHECK_EQ(UiProbe::take_bars_index(app), 0);          // 1 bar
    app.on_encoder(0, +1);
    CHECK_EQ(UiProbe::take_bars_index(app), 1);          // 2 bars
    app.on_encoder(0, +2);
    CHECK_EQ(UiProbe::take_bars_index(app), 3);          // 8 bars
    app.on_encoder(0, +1);
    CHECK_EQ(UiProbe::take_bars_index(app), 4);          // FREE
    pump();
    CHECK(screen_has(app, "FREE"));
    app.on_encoder(0, +1);
    CHECK_EQ(UiProbe::take_bars_index(app), 0);          // and round again: five choices

    CHECK_EQ(UiProbe::resample_track(app), -1);          // the file only, by default
    app.on_key(ENAGA_KEY_SELECT_RIGHT, true);
    app.on_key(ENAGA_KEY_SELECT_RIGHT, false);
    CHECK_EQ(UiProbe::resample_track(app), 0);
    app.on_key(ENAGA_KEY_SELECT_LEFT, true);
    app.on_key(ENAGA_KEY_SELECT_LEFT, false);
    CHECK_EQ(UiProbe::resample_track(app), -1);

    // OK arms it, and the engine agrees.
    key(ENAGA_KEY_OK);
    pump();
    CHECK_EQ(int(app_engine().status().resample_state.load(std::memory_order_relaxed)), 1);
    CHECK_EQ(UiProbe::notice(app), "ARMED: PRESS PLAY");  // the clock is not running

    // CLR cancels it, and does NOT erase a step on the way past.
    key(ENAGA_KEY_CLR);
    pump();
    CHECK_EQ(int(app_engine().status().resample_state.load(std::memory_order_relaxed)), 0);
    CHECK_EQ(UiProbe::notice(app), "CANCELLED");
}

// The length knob stays live while a take is armed, and may stand on FREE by then. The screen
// draws the take that was armed, not the knob: reading the knob indexed the four bar lengths with
// FREE's index, one past their end (found by a random-input run under UBSan, 2026-12-06).
TEST(ui_resample_turning_the_length_while_a_take_is_armed_keeps_the_armed_bars) {
    Strata &app = fresh();
    shift_key(ENAGA_KEY_F2);
    CHECK_EQ(UiProbe::mode(app), int(Mode::resample));
    app.on_encoder(0, +1);                               // 2 bars
    CHECK_EQ(UiProbe::take_bars_index(app), 1);
    key(ENAGA_KEY_OK);
    pump();
    CHECK_EQ(int(app_engine().status().resample_state.load(std::memory_order_relaxed)), 1);
    CHECK_EQ(UiProbe::take_armed_bars(app), 2);

    app.on_encoder(0, +3);                               // the knob on FREE while it is armed
    CHECK_EQ(UiProbe::take_bars_index(app), kTakeBarChoices);
    pump();                                              // draws the screen
    CHECK_EQ(UiProbe::take_armed_bars(app), 2);
    CHECK(screen_has(app, "ARMED"));

    key(ENAGA_KEY_CLR);
    pump();
    CHECK_EQ(int(app_engine().status().resample_state.load(std::memory_order_relaxed)), 0);
    app.on_encoder(0, +1);                               // back to 1 bar for the tests after
    CHECK_EQ(UiProbe::take_bars_index(app), 0);
}

// AUTO REC (core/autorec.hpp): D is the threshold of an input source, FREE with it waits for
// the input, and OK arms a take that waits for the input with the transport stopped.
TEST(ui_resample_auto_rec_threshold_free_and_waiting) {
    Strata &app = fresh();
    shift_key(ENAGA_KEY_F2);
    CHECK_EQ(UiProbe::mode(app), int(Mode::resample));

    // From the master D sets nothing, and says why.
    app.on_encoder(3, +1);
    CHECK_EQ(UiProbe::take_threshold(app), 0);
    CHECK_EQ(UiProbe::notice(app), "AUTO REC: INPUT ONLY");
    app.on_encoder(0, -1);
    CHECK_EQ(UiProbe::take_bars_index(app), kTakeBarChoices);   // FREE, the fifth, on any source

    app.on_encoder(1, +1);                               // LINE
    CHECK_EQ(UiProbe::take_source(app), 1);
    for (int i = 0; i < kAutoRecDefault; i++) app.on_encoder(3, +1);
    CHECK_EQ(UiProbe::take_threshold(app), kAutoRecDefault);
    CHECK_EQ(UiProbe::notice(app), "AUTO REC -36DB");
    CHECK_EQ(UiProbe::take_bars_index(app), kTakeBarChoices);   // still FREE
    CHECK(screen_has(app, "FREE"));
    CHECK(screen_has(app, "D AUTO -36DB"));
    CHECK(screen_has(app, "FLOOR"));

    key(ENAGA_KEY_OK);
    pump();
    CHECK_EQ(int(app_engine().status().resample_state.load(std::memory_order_relaxed)), 4);
    CHECK_EQ(UiProbe::notice(app), "WAITING FOR INPUT");
    CHECK(screen_has(app, "WAITING"));
    // D keeps the take's threshold while it waits.
    app.on_encoder(3, +1);
    CHECK_EQ(UiProbe::take_threshold(app), kAutoRecDefault);
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "WAITING FOR INPUT");
    key(ENAGA_KEY_CLR);
    pump();
    CHECK_EQ(int(app_engine().status().resample_state.load(std::memory_order_relaxed)), 0);

    // Back to the master: FREE stays (a FREE take of the master), and D shows ---.
    app.on_encoder(1, -1);
    CHECK_EQ(UiProbe::take_bars_index(app), kTakeBarChoices);
    CHECK(screen_has(app, "D AUTO ---"));
    // Off again on the input: OFF.
    app.on_encoder(1, +1);
    for (int i = 0; i < kAutoRecSteps; i++) app.on_encoder(3, -1);
    CHECK(screen_has(app, "D AUTO OFF"));
    app.on_encoder(1, -1);
    app.on_encoder(0, -1);                               // 8 bars again for the tests after
}

TEST(ui_the_resample_gesture_records_and_writes_through_the_panel_alone) {
    // The whole feature from the keys, with nothing posted by hand: this is what a person can
    // actually do with the box.
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();

    // Something to record, and a transport.
    key(ENAGA_KEY_STEP1);
    pump(2);
    host.set_running(true);

    app.on_key(ENAGA_KEY_F1, true);
    app.on_key(ENAGA_KEY_F2, true);
    app.on_key(ENAGA_KEY_F2, false);
    app.on_key(ENAGA_KEY_F1, false);
    key(ENAGA_KEY_OK);                                   // one bar, to the file
    pump();
    CHECK_EQ(int(app_engine().status().resample_state.load(std::memory_order_relaxed)), 1);

    host.deliver_tick(384, 0);                           // a bar line starts it
    // By the name Storage gives it: the take counter lives in the settings and goes on from the
    // last take any test wrote, so STRATA_1 held only in the suite's own order. `fresh()` emptied
    // the card, so a name whose file is on it is this take's.
    bool written = false;
    char path[64] = {};
    for (int i = 0; i < 4000 && !written; i++) {
        if (i % 8 == 0) host.deliver_tick(uint32_t(384 + i), 0);
        pump();
        std::strcpy(path, "/RECORD/");
        std::strcat(path, app_storage().last_take_name());
        written = app_storage().last_take_name()[0] != 0 && host.has_file(path);
    }
    CHECK(written);
    CHECK(app_storage().last_error() == nullptr);
    CHECK(std::strncmp(app_storage().last_take_name(), "STRATA_", 7) == 0);   // the screen says it
}

TEST(ui_ok_in_resample_while_a_take_is_written_keeps_the_take_where_it_was_going) {
    // The take goes to the card a chunk per pass, so the write lasts seconds. OK pressed in that
    // time used to post a refused arm AND a write request, which retargeted the take in flight:
    // asked for TO FILE, it landed on the track now on screen, over that track's sample, and the
    // screen said ARMED.
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    key(ENAGA_KEY_STEP1);
    pump(2);
    host.set_running(true);
    shift_key(ENAGA_KEY_F2);                             // RESAMPLE
    CHECK_EQ(UiProbe::resample_track(app), -1);          // to the file only
    key(ENAGA_KEY_OK);
    pump();
    host.deliver_tick(384, 0);
    for (int i = 0; i < 2000; i++) {
        if (i % 8 == 0) host.deliver_tick(uint32_t(384 + i), 0);
        pump();
        if (app_storage().take_busy() && app_storage().busy_text() != nullptr) break;
    }
    CHECK(app_storage().take_busy());
    pump(2);                                             // a few chunks in
    CHECK(app_storage().take_busy());

    // Now point the screen at track 1 and press OK again.
    app.on_key(ENAGA_KEY_SELECT_RIGHT, true);
    app.on_key(ENAGA_KEY_SELECT_RIGHT, false);
    CHECK_EQ(UiProbe::resample_track(app), 0);
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "TAKE STILL WRITING");
    CHECK(!app_storage().request_resample_write(0));     // and the card side refuses as well

    for (int i = 0; i < 4000 && app_storage().take_busy(); i++) pump();
    pump_until_idle();
    CHECK(!app_storage().take_busy());
    CHECK_EQ(app_engine().project().kit.tracks[0].sample[0], '\0');   // track 1 untouched
    CHECK(app_storage().last_error() == nullptr);
    CHECK_EQ(int(app_engine().status().resample_state.load(std::memory_order_relaxed)), 0);
    host.set_running(false);
    key(ENAGA_KEY_F4);
    pump(2);
}

TEST(ui_the_func_menu_never_offers_a_mutate_verdict_its_ok_would_not_give) {
    // In the FUNC menu OK runs the row under the cursor -- SAVE when it opens -- so a MUTATE made
    // there must not show "OK KEEPS CLR REVERTS".
    Strata &app = fresh();
    key(ENAGA_KEY_STEP1);
    pump(2);
    shift_key(ENAGA_KEY_F4);
    CHECK_EQ(UiProbe::mode(app), int(Mode::menu));
    app.on_pad_press(13, 100);
    app.on_pad_release(13);
    pump(2);
    CHECK(UiProbe::mutation_pending(app));
    CHECK(!UiProbe::verdict_free(app));
    shift_key(ENAGA_KEY_F4);                             // close it
    pump(2);
}

// --- machine switching ----------------------------------------------------------------------
//
// docs/SPEC.md's key table gives F1 + F8 to "Kit and machine select", and docs/archive/PLAN_MILESTONES.md (M6) deferred
// the whole thing because "a track switching to VA POLY would want six voices it does not
// currently own". That turned out to be a memory question with a measured answer: every machine
// of every track is 72.6 KiB, so every track has one of each and switching is a pointer swap.
//
// The thing this finally makes true is that GRAIN is reachable at all. It has been in the tree,
// host-tested and mutation-tested, with no way to hear it -- the default kit fills all eight
// tracks and nothing could free a slot.

TEST(ui_f1_f8_switches_a_tracks_machine_and_grain_is_reachable_at_last) {
    Strata &app = fresh();

    // F8 alone is still EDIT, which is the other half of the key.
    key(ENAGA_KEY_F8);
    CHECK_EQ(UiProbe::mode(app), int(Mode::edit));

    app.on_key(ENAGA_KEY_F1, true);
    app.on_key(ENAGA_KEY_F8, true);
    app.on_key(ENAGA_KEY_F8, false);
    app.on_key(ENAGA_KEY_F1, false);
    CHECK_EQ(UiProbe::mode(app), int(Mode::machine));

    // The default kit, by id: KICK SNARE HAT HAT PERC MNO PLY SMP.
    const MachineId expected[kTracks] = {
        MachineId::kick,  MachineId::snare,   MachineId::hat,     MachineId::hat,
        MachineId::perc,  MachineId::va_mono, MachineId::va_poly, MachineId::sample,
    };
    for (int t = 0; t < kTracks; t++) {
        CHECK_EQ(int(app_engine().machine_id(t)), int(expected[t]));
    }

    // Walk track 1 to GRAIN. The encoder posts on every click, so each one is a real change.
    const int steps = int(MachineId::grain) - int(MachineId::kick);
    for (int i = 0; i < steps; i++) {
        app.on_encoder(0, +1);
        pump();
    }
    CHECK_EQ(int(app_engine().machine_id(0)), int(MachineId::grain));
    CHECK_EQ(machine_name(app_engine().machine_id(0)), "GRN");

    // And it is the machine the engine renders: a trig on that track makes a GRAIN sound.
    key(ENAGA_KEY_F4);                               // back to GRID so a STEP key edits
    key(ENAGA_KEY_STEP1);
    pump(2);
    FakeHost::the().set_running(true);
    FakeHost::the().deliver_tick(0, 0);
    CHECK(pump(40) > 0.0f);

    // The kit holds it, so it survives a save: KitTrack::machine has been on disk since M4 and
    // this is the first thing to honour it.
    CHECK_EQ(int(app_engine().project().kit.tracks[0].machine), int(MachineId::grain));
    CHECK(app_storage().dirty());
}

TEST(ui_switching_a_machine_silences_the_one_it_leaves) {
    // The machine being left will never be rendered again, so it cannot release its own tail --
    // a voice left sounding in an object nothing calls is a note that never ends and never shows
    // up in the voice count either.
    Strata &app = fresh();
    key(ENAGA_KEY_STEP1);
    pump(2);
    FakeHost::the().set_running(true);
    FakeHost::the().deliver_tick(0, 0);
    CHECK(pump(2) > 0.01f);                          // the kick is ringing

    app.on_key(ENAGA_KEY_F1, true);
    app.on_key(ENAGA_KEY_F8, true);
    app.on_key(ENAGA_KEY_F8, false);
    app.on_key(ENAGA_KEY_F1, false);
    app.on_encoder(0, +1);                           // KICK -> SNARE, mid-note
    pump();

    // Nothing of the kick is left. The master reverb still rings, so what is checked is that the
    // machine itself is idle rather than that the output is silent.
    CHECK(app_engine().machine(0) != nullptr);
    CHECK(!app_engine().machine(0)->active());
    CHECK_EQ(int(app_engine().machine_id(0)), int(MachineId::snare));
}

TEST(ui_a_machine_id_this_build_does_not_have_is_refused) {
    // The ids are on disk, so a kit from a later build can name a machine this one lacks.
    // core/project.hpp's rule is that it plays NOTHING rather than being reinterpreted as an
    // index -- a silent track is recoverable and a wrong pointer is not.
    Strata &app = fresh();
    const uint32_t refused = app_engine().status().refused.load(std::memory_order_relaxed);
    post_cmd(Cmd::set_machine, uint8_t(MachineId::count));
    pump();
    CHECK(app_engine().status().refused.load(std::memory_order_relaxed) > refused);
    CHECK_EQ(int(app_engine().machine_id(0)), int(MachineId::kick));   // unchanged
    (void)app;
}

// MIXER mode, on a named page. Walked rather than set, because `mixer_bank_` is UI state that
// `fresh()` does not reset -- it is where the user left the mode, which is the right behaviour
// and means a test pressing the selection key a fixed number of times lands wherever the test
// before it had got to. That cost half an hour: the routing page's test was editing the master.
void mixer_page(Strata &app, int page) {
    app.on_key(ENAGA_KEY_F7, true);
    app.on_key(ENAGA_KEY_F7, false);
    for (int guard = 0; guard < 2 * kMixerPageCount && UiProbe::mixer_bank(app) != page; guard++) {
        app.on_key(ENAGA_KEY_SELECT_RIGHT, true);
        app.on_key(ENAGA_KEY_SELECT_RIGHT, false);
    }
    CHECK_EQ(UiProbe::mixer_bank(app), page);
}

// PROJECT mode's SETUP page, on the octave keys.
void setup_page(Strata &app, bool on) {
    // PROJECT, unless it is up already: a second press straight after is a double tap, LAUNCH.
    if (UiProbe::mode(app) != int(Mode::project)) {
        app.on_key(ENAGA_KEY_F3, true);
        app.on_key(ENAGA_KEY_F3, false);
    }
    for (int i = 0; i < 3; i++) {                   // past CHAIN and PATTERN, or back to the slots
        app.on_key(on ? ENAGA_KEY_SELECT_RIGHT : ENAGA_KEY_SELECT_LEFT, true);
        app.on_key(on ? ENAGA_KEY_SELECT_RIGHT : ENAGA_KEY_SELECT_LEFT, false);
    }
    CHECK_EQ(UiProbe::project_setup(app), on);
}

// --- the sends, the master and the SETUP page -------------------------------------------------
//
// FIXED. `Cmd::set_sends` and `Cmd::set_master` had no handler AND no caller: nothing in `app/`
// posted either, so every delay and reverb setting and docs/SPEC.md's "Master DJ filter" was
// frozen at a compile-time default for the life of the app. These pin the gestures that reach
// them.

TEST(ui_the_mixer_pages_walk_the_faders_the_sends_and_the_master) {
    Strata &app = fresh();

    mixer_page(app, 0);
    CHECK_EQ(UiProbe::mode(app), int(Mode::mixer));

    // The selection keys page through: two pages of faders, two of duck depths and the duck's
    // own page, the widths' two, SLAP, then DLY, DLY+, REV, REV+, ROUTE, the chorus's three, the
    // line input's two, RUMBLE, CLIP, DRUMS, MST and EQ.
    CHECK_EQ(kMixerPageCount, 23);
    for (int i = 1; i < kMixerPageCount; i++) {
        app.on_key(ENAGA_KEY_SELECT_RIGHT, true);
        app.on_key(ENAGA_KEY_SELECT_RIGHT, false);
        CHECK_EQ(UiProbe::mixer_bank(app), i);
    }
    // And it wraps rather than sticking.
    app.on_key(ENAGA_KEY_SELECT_RIGHT, true);
    app.on_key(ENAGA_KEY_SELECT_RIGHT, false);
    CHECK_EQ(UiProbe::mixer_bank(app), 0);
    app.on_key(ENAGA_KEY_SELECT_LEFT, true);
    app.on_key(ENAGA_KEY_SELECT_LEFT, false);
    CHECK_EQ(UiProbe::mixer_bank(app), kMixerPageCount - 1);
}

// The master kill EQ (dsp/buses.hpp): its MIXER page, its knobs and its kill switches.

void press_key(Strata &app, int code) {
    app.on_key(code, true);
    app.on_key(code, false);
}

// LUD, the CLIP page's knob C (core/loud.hpp): one turn moves PSH, CLP, MNO and GLU together,
// a hand-turned CLP takes the master off the curve (OWN), and LUD again puts all four back.
TEST(ui_loud_turns_the_four_master_bytes_together) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    const int clip_page = kMixerShapePage + 1;
    mixer_page(app, clip_page);
    CHECK_EQ(int(kMixerPages[clip_page].field[2]), int(kMixerLoudField));
    const uint8_t *master = engine.project().settings.master;
    const int before = loud_start(master);

    app.on_encoder(2, +3);
    pump();
    const int after = before + 3 * kLoudClick;
    CHECK_EQ(loud_position(master), after);
    const LoudBytes want = loud_curve(after);
    CHECK_EQ(int(master[int(MasterField::push)]), int(want.push));
    CHECK_EQ(int(master[int(MasterField::clip)]), int(want.clip));
    CHECK_EQ(int(master[int(MasterField::mono_low)]), int(want.mono));
    CHECK_EQ(int(master[int(MasterField::drum_glue)]), int(want.glue));
    char said[24];
    std::snprintf(said, sizeof said, "LOUD %d", after);
    CHECK_EQ(UiProbe::notice(app), static_cast<const char *>(said));

    // CLP by hand: off the curve, which LUD's value says.
    app.on_encoder(0, +2);
    pump();
    CHECK_EQ(loud_position(master), -1);
    char name[8], value[8];
    bool empty = false;
    UiProbe::mixer_knob(app, 2, name, value, empty);
    CHECK(std::strcmp(name, "LUD") == 0);
    CHECK(std::strcmp(value, "OWN") == 0);

    // LUD from there starts at the master's PSH and lands back on the curve.
    app.on_encoder(2, -1);
    pump();
    CHECK_EQ(loud_position(master), after - kLoudClick);

    // All the way down is OFF: the four at 0.
    app.on_encoder(2, -100);
    pump();
    CHECK_EQ(loud_position(master), 0);
    CHECK_EQ(UiProbe::notice(app), "LOUD OFF");
    UiProbe::mixer_knob(app, 2, name, value, empty);
    CHECK(std::strcmp(value, "OFF") == 0);
}

// SLAP: the selected track's echo, its four knobs and two pushes, said and logged.
TEST(ui_the_slap_page_sets_the_selected_tracks_echo) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    FakeHost &host = FakeHost::the();
    app.on_pad_press(4, 100);                      // pad 4 = track 3
    app.on_pad_release(4);
    pump(2);
    CHECK_EQ(UiProbe::selected(app), 2);
    mixer_page(app, kMixerSlapPage);
    CHECK(std::strcmp(kMixerPages[kMixerSlapPage].name, "SLAP") == 0);
    const KitTrack &kt = engine.project().kit.tracks[2];
    CHECK_EQ(int(kt.slap), 0);

    app.on_encoder(0, +20);                        // two counts a click
    pump(2);
    CHECK_EQ(int(kt.slap), 40);
    CHECK(std::strcmp(UiProbe::notice(app), "T3 SLAP 40") == 0);
    CHECK(app_storage().dirty());
    app.on_encoder(1, +3);                         // one division a click: 1/16 to 1/8
    pump(2);
    CHECK_EQ(int(kt.slap_time), 5);
    CHECK(std::strcmp(UiProbe::notice(app), "T3 SLAP TIME 1/8") == 0);
    app.on_encoder(2, +10);
    app.on_encoder(3, -32);
    pump(2);
    CHECK_EQ(int(kt.slap_feedback), int(kSlapDefaultFeedback) + 20);
    CHECK_EQ(int(kt.slap_tone), 0);
    CHECK(std::strcmp(UiProbe::notice(app), "T3 SLAP TONE 200") == 0);

    // Push A throws it off and back on at kSlapToggle; push B steps the time, round.
    press_key(app, ENAGA_KEY_PUSH_A);
    pump(2);
    CHECK_EQ(int(kt.slap), 0);
    CHECK(host.logged("T3 SLAP OFF"));
    press_key(app, ENAGA_KEY_PUSH_A);
    pump(2);
    CHECK_EQ(int(kt.slap), int(kSlapToggle));
    for (int i = 0; i < 3; i++) {
        press_key(app, ENAGA_KEY_PUSH_B);
        pump(2);
    }
    CHECK_EQ(int(kt.slap_time), 0);                // 1/8 -> 1/8D -> 1/4 -> 1/32
    CHECK(host.logged("T3 SLAP TIME 1/32"));

    // Another track's echo is its own.
    CHECK_EQ(int(engine.project().kit.tracks[0].slap), 0);
}

// WID 1-4 / 5-8: each POLY track's width, turned one count a click or pushed through OFF, a
// spread and unison, said and logged; a track that cannot use it says so.
TEST(ui_the_width_pages_set_each_tracks_width) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    FakeHost &host = FakeHost::the();
    for (int t = 0; t < kTracks; t++) {
        Command command;
        command.cmd = Cmd::set_width;
        command.track = uint8_t(t);
        command.b = uint8_t(int8_t(-127));
        engine.commands().post(command);
    }
    pump(2);

    // WID 5-8: C is track 7, the factory chord track (VA POLY).
    mixer_page(app, kMixerWidthPage + 1);
    CHECK(std::strcmp(kMixerPages[kMixerWidthPage + 1].name, "WID 5-8") == 0);
    CHECK(machine_is_poly(engine.machine_id(6)));
    app.on_encoder(2, +40);
    pump(2);
    CHECK_EQ(int(engine.project().kit.tracks[6].width), 40);
    CHECK(std::strcmp(UiProbe::notice(app), "T7 WIDTH 40") == 0);
    CHECK(app_storage().dirty());
    app.on_encoder(2, +30);
    pump(2);
    CHECK(std::strcmp(UiProbe::notice(app), "T7 UNISON 70") == 0);
    app.on_encoder(2, -127);
    pump(2);
    CHECK_EQ(int(engine.project().kit.tracks[6].width), 0);

    // A push steps it, and logs it for tests/scenario_width.sh.
    press_key(app, ENAGA_KEY_PUSH_C);
    pump(2);
    CHECK(host.logged("T7 WIDTH 48"));
    press_key(app, ENAGA_KEY_PUSH_C);
    pump(2);
    CHECK(host.logged("T7 UNISON 96"));
    CHECK_EQ(int(engine.project().kit.tracks[6].width), int(kWidthUnisonStep));
    press_key(app, ENAGA_KEY_PUSH_C);
    pump(2);
    CHECK(host.logged("T7 WIDTH OFF"));

    // Track 8 is the SAMPLE, a mono machine: WID widens its highs, so no unison zone.
    press_key(app, ENAGA_KEY_PUSH_D);
    pump(2);
    CHECK(host.logged("T8 WIDTH 48"));
    press_key(app, ENAGA_KEY_PUSH_D);
    pump(2);
    CHECK(host.logged("T8 WIDTH 96"));
    press_key(app, ENAGA_KEY_PUSH_D);
    pump(2);
    CHECK(host.logged("T8 WIDTH OFF"));
}

// The chorus, send C: CHO 1-4 / 5-8 turn and push each track's send (a kit byte), CHO turns the
// chorus itself, and the mixer runs it only while a track sends to it.
TEST(ui_the_chorus_pages_set_each_tracks_send_and_the_chorus) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    FakeHost &host = FakeHost::the();
    for (int t = 0; t < kTracks; t++) {
        Command command;
        command.cmd = Cmd::set_chorus;
        command.track = uint8_t(t);
        command.b = uint8_t(int8_t(-120));
        engine.commands().post(command);
    }
    pump(2);
    for (int t = 0; t < kTracks; t++) CHECK_EQ(int(engine.project().kit.tracks[t].chorus), 0);
    CHECK(!engine.mixer().chorus_running());

    // CHO 5-8: C is track 7, two counts a click.
    mixer_page(app, kMixerChorusSendPage + 1);
    CHECK(std::strcmp(kMixerPages[kMixerChorusSendPage + 1].name, "CHO 5-8") == 0);
    app.on_encoder(2, +5);
    pump(2);
    CHECK_EQ(int(engine.project().kit.tracks[6].chorus), 10);
    CHECK(std::strcmp(UiProbe::notice(app), "T7 CHORUS 10") == 0);
    CHECK(app_storage().dirty());
    app.on_encoder(2, -100);
    pump(2);
    CHECK_EQ(int(engine.project().kit.tracks[6].chorus), 0);

    // A push throws it OFF to half and back, and logs it for tests/scenario_chorus.sh.
    press_key(app, ENAGA_KEY_PUSH_A);
    pump(2);
    CHECK_EQ(int(engine.project().kit.tracks[4].chorus), int(kChorusSendToggle));
    CHECK(host.logged("T5 CHORUS 64"));
    press_key(app, ENAGA_KEY_PUSH_A);
    pump(2);
    CHECK_EQ(int(engine.project().kit.tracks[4].chorus), 0);
    CHECK(host.logged("T5 CHORUS OFF"));

    // CHO: the chorus's own four knobs are send bytes, at the end of the list.
    mixer_page(app, kMixerChorusPage);
    const int depth = int(engine.project().settings.sends[int(SendField::chorus_depth)]);
    app.on_encoder(1, -3);
    pump(2);
    CHECK_EQ(int(engine.project().settings.sends[int(SendField::chorus_depth)]), depth - 6);
    char name[8], value[12];
    bool empty = true;
    UiProbe::mixer_knob_parts(app, 0, name, value, empty);
    CHECK(std::strcmp(name, "RAT") == 0);
    CHECK(std::strcmp(value, "0.61") == 0);
    app.on_encoder(1, +3);
    pump(2);
}

// The line input's IN and IN+ pages: each knob moves its byte of the strip, push A turns the
// input on and off and push D on IN+ steps the gain, all logged for tests/scenario_linein.sh;
// with the strip on, its jack and gain are routed on the codec, and only when they change.
namespace {
void check_layout(Strata &app, const char *where);
}  // namespace

TEST(ui_the_line_input_pages_set_the_strip_and_route_the_input) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    FakeHost &host = FakeHost::the();
    const auto byte = [&engine](InputField f) { return int(engine.project().settings.input[int(f)]); };
    CHECK_EQ(byte(InputField::on), 0);

    mixer_page(app, kMixerInputPage);
    CHECK(std::strcmp(kMixerPages[kMixerInputPage].name, "IN") == 0);
    check_layout(app, "MIXER IN, off");
    // Off, nothing is routed.
    pump(2);
    const int calls_off = host.input_calls();
    // A: the fader, two counts a click.
    app.on_encoder(0, -5);
    pump(2);
    CHECK_EQ(byte(InputField::level), int(kInputLevelUnity) - 10);
    CHECK(std::strcmp(UiProbe::notice(app), "IN LEVEL") == 0);
    CHECK(app_storage().dirty());
    app.on_encoder(0, +5);
    // B: the pan, shown L/C/R.
    app.on_encoder(1, -4);
    pump(2);
    CHECK_EQ(byte(InputField::pan), 56);
    char name[8], value[12];
    bool empty = true;
    UiProbe::mixer_knob_parts(app, 1, name, value, empty);
    CHECK(std::strcmp(name, "PAN") == 0);
    CHECK(std::strcmp(value, "L8") == 0);
    app.on_encoder(1, +4);
    // C and D: the delay and reverb sends.
    app.on_encoder(2, +10);
    app.on_encoder(3, +20);
    pump(2);
    CHECK_EQ(byte(InputField::delay), 20);
    CHECK_EQ(byte(InputField::reverb), 40);
    app.on_encoder(2, -10);
    app.on_encoder(3, -20);
    pump(2);
    CHECK_EQ(host.input_calls(), calls_off);

    // Push A: on, logged, and the jack routed once.
    press_key(app, ENAGA_KEY_PUSH_A);
    pump(3);
    CHECK_EQ(byte(InputField::on), 1);
    CHECK(host.logged("IN ON"));
    CHECK_EQ(host.input_source(), int(ENAGA_INPUT_LINE_STEREO));
    CHECK_EQ(host.input_level(), int(ENAGA_INPUT_NORMAL));
    const int calls_on = host.input_calls();
    pump(5);
    CHECK_EQ(host.input_calls(), calls_on);          // already routed: no second 10 ms gap
    check_layout(app, "MIXER IN, on");

    // IN+: C the tone, D the jack (one a click), push D the gain.
    mixer_page(app, kMixerInputPage + 1);
    check_layout(app, "MIXER IN+");
    app.on_encoder(2, -3);
    pump(2);
    CHECK_EQ(byte(InputField::tone), 58);
    UiProbe::mixer_knob_parts(app, 2, name, value, empty);
    CHECK(std::strcmp(value, "LP6") == 0);
    app.on_encoder(2, +3);
    app.on_encoder(3, +1);
    pump(3);
    CHECK_EQ(byte(InputField::source), 1);
    CHECK(host.logged("IN LINE L"));
    CHECK_EQ(host.input_source(), int(ENAGA_INPUT_LINE_MONO));
    press_key(app, ENAGA_KEY_PUSH_D);
    pump(3);
    CHECK_EQ(byte(InputField::gain), 2);
    CHECK(host.logged("IN GAIN HIGH"));
    CHECK_EQ(host.input_level(), int(ENAGA_INPUT_HIGH));
    // B: the duck, a percent a click, stopping at 100.
    app.on_encoder(1, +120);
    pump(2);
    CHECK_EQ(byte(InputField::duck), int(kDuckDepthMax));
    app.on_encoder(1, -120);
    pump(2);

    // Back as it was: off, LINE, NORMAL.
    app.on_encoder(3, -10);
    press_key(app, ENAGA_KEY_PUSH_D);
    press_key(app, ENAGA_KEY_PUSH_D);
    press_key(app, ENAGA_KEY_PUSH_A);
    pump(3);
    CHECK_EQ(byte(InputField::on), 0);
    CHECK_EQ(byte(InputField::source), 0);
    CHECK_EQ(byte(InputField::gain), int(kInputGainNormal));
    CHECK(host.logged("IN OFF"));
}

TEST(ui_the_eq_page_knobs_move_the_bands_and_a_push_kills_one) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    // fresh() does not reset the project's mixer bytes, so start from what is there.
    for (int b = 0; b < kKillBands; b++) post_cmd(Cmd::eq_kill, uint8_t(b), 0);
    pump(2);
    mixer_page(app, kMixerEqPage);

    // B is MID: two counts a click, like every master knob.
    const int before = int(engine.project().settings.master[int(MasterField::eq_mid)]);
    app.on_encoder(1, -5);
    pump(2);
    CHECK_EQ(int(engine.project().settings.master[int(MasterField::eq_mid)]), before - 10);
    CHECK(app_storage().dirty());
    app.on_encoder(1, +5);
    pump(2);

    // A plain push of A on this page throws LOW's kill switch, and a second push lets it go.
    press_key(app, ENAGA_KEY_PUSH_A);
    pump(2);
    CHECK_EQ(int(engine.project().settings.eq_kills), 0x1);
    CHECK_EQ(int(engine.master().kills), 0x1);
    CHECK(std::strcmp(UiProbe::notice(app), "KILL LOW") == 0);
    press_key(app, ENAGA_KEY_PUSH_A);
    pump(2);
    CHECK_EQ(int(engine.project().settings.eq_kills), 0);
    CHECK(std::strcmp(UiProbe::notice(app), "LOW BACK") == 0);

    // D has no field on this page, and its push does nothing to the switches.
    press_key(app, ENAGA_KEY_PUSH_D);
    pump(2);
    CHECK_EQ(int(engine.project().settings.eq_kills), 0);
}

// FUNC + push A/B/C is the kill switch from any mode, next to FUNC + VALUE's DJ filter; a plain
// push away from the EQ page is not, so nothing else that pushes a knob can kill the bass.
TEST(ui_func_and_a_knob_push_kill_a_band_from_any_mode) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    for (int b = 0; b < kKillBands; b++) post_cmd(Cmd::eq_kill, uint8_t(b), 0);
    pump(2);

    press_key(app, ENAGA_KEY_F4);                      // GRID
    press_key(app, ENAGA_KEY_PUSH_C);
    pump(2);
    CHECK_EQ(int(engine.project().settings.eq_kills), 0);

    shift_key(ENAGA_KEY_PUSH_C);
    pump(2);
    CHECK_EQ(int(engine.project().settings.eq_kills), 0x4);
    CHECK(std::strcmp(UiProbe::notice(app), "KILL HI") == 0);

    // In PERFORM too, where A-D are the macros: the kill is a push, the macros are turns.
    shift_key(ENAGA_KEY_F7);
    CHECK_EQ(UiProbe::mode(app), int(Mode::perform));
    shift_key(ENAGA_KEY_PUSH_B);
    pump(2);
    CHECK_EQ(int(engine.project().settings.eq_kills), 0x6);
    shift_key(ENAGA_KEY_PUSH_C);
    shift_key(ENAGA_KEY_PUSH_B);
    pump(2);
    CHECK_EQ(int(engine.project().settings.eq_kills), 0);
}

// The engine refuses a band or an operation it does not have, and counts it.
TEST(ui_an_eq_kill_for_a_band_that_does_not_exist_is_refused) {
    fresh();
    Engine &engine = app_engine();
    post_cmd(Cmd::eq_kill, uint8_t(kKillBands), 1);
    post_cmd(Cmd::eq_kill, 0, 3);
    pump(2);
    CHECK_EQ(int(engine.project().settings.eq_kills), 0);
    post_cmd(Cmd::eq_kill, 1, 1);                    // set, then set again: still set
    post_cmd(Cmd::eq_kill, 1, 1);
    pump(2);
    CHECK_EQ(int(engine.project().settings.eq_kills), 0x2);
    post_cmd(Cmd::eq_kill, 1, 0);
    pump(2);
    CHECK_EQ(int(engine.project().settings.eq_kills), 0);
}

// In PERFORM, FUNC + STEP 5-7 put a kill EQ band on the macro until the EQ could be learnt by
// turning. They are steps now, like the other thirteen: FUNC + STEP is a trigless step there.
TEST(ui_func_and_step_5_to_7_in_perform_assign_nothing) {
    Strata &app = fresh();
    for (int m = 0; m < kMacros; m++) post_cmd(Cmd::macro_clear, uint8_t(m));
    pump(2);
    shift_key(ENAGA_KEY_F7);
    CHECK_EQ(UiProbe::mode(app), int(Mode::perform));
    for (int s = 4; s < 7; s++) shift_key(ENAGA_KEY_STEP1 + s);
    pump(2);
    for (int m = 0; m < kMacros; m++) CHECK_EQ(macro_count(app_engine().macros().macros[m]), 0);
    CHECK(UiProbe::mode(app) == int(Mode::perform));
    key(ENAGA_KEY_F4);
}

// LEARN goes on onto MIXER's EQ page, where LOW, MID and HI are learnt by turning like an EDIT
// knob, and a push takes a band the macro holds off it -- any other push is still the kill.
TEST(ui_macro_learn_takes_the_kill_eq_by_turning_on_the_mixer_eq_page) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    for (int m = 0; m < kMacros; m++) post_cmd(Cmd::macro_clear, uint8_t(m));
    pump(2);
    const uint8_t *master = engine.project().settings.master;
    const int start = int(master[kMasterEqFirst]);           // LOW
    shift_key(ENAGA_KEY_F7);                                  // PERFORM
    key(ENAGA_KEY_PUSH_B);                                    // learn B: EDIT
    mixer_page(app, kMixerEqPage);                            // MIXER keeps LEARN on
    CHECK_EQ(UiProbe::macro_learn(app), 1);
    app.on_encoder(0, start > 63 ? -20 : +20);                // LOW, forty counts
    pump(2);
    const int turned = int(master[kMasterEqFirst]);
    CHECK(turned != start);
    app.on_encoder(3, +5);                                    // the EQ page's empty slot
    pump(2);
    key(ENAGA_KEY_CLR);                                       // done
    pump(2);
    CHECK_EQ(UiProbe::macro_learn(app), -1);
    CHECK_EQ(UiProbe::notice(app), "B: 1 PARAM");
    const Macro &b = engine.macros().macros[1];
    CHECK_EQ(macro_count(b), 1);
    bool found = false;
    for (int i = 0; i < kMacroTargets; i++) {
        const MacroTarget &t = b.targets[i];
        if (t.enabled == 0) continue;
        found = true;
        CHECK_EQ(int(t.track), int(kMacroMasterTrack));
        CHECK_EQ(int(t.param), 0);
        CHECK_EQ(int(t.low), start);
        CHECK_EQ(int(t.high), turned);
    }
    CHECK(found);
    CHECK_EQ(int(master[kMasterEqFirst]), start);             // the band is back: B at 0 is flat

    // Learn again: a push on LOW, which B holds, takes it off and throws no kill; a push on
    // MID, which it does not hold, is the kill switch as ever.
    const uint8_t kills = engine.project().settings.eq_kills;
    shift_key(ENAGA_KEY_F7);
    key(ENAGA_KEY_PUSH_B);
    mixer_page(app, kMixerEqPage);
    key(ENAGA_KEY_PUSH_A);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "B EQ LOW OFF 0/4");
    CHECK_EQ(macro_count(engine.macros().macros[1]), 0);
    CHECK_EQ(int(engine.project().settings.eq_kills), int(kills));
    key(ENAGA_KEY_PUSH_B);
    pump(2);
    CHECK_EQ(int(engine.project().settings.eq_kills), int(kills ^ 2u));
    key(ENAGA_KEY_PUSH_B);                                    // MID back
    pump(2);
    CHECK_EQ(int(engine.project().settings.eq_kills), int(kills));
    CHECK_EQ(UiProbe::macro_learn(app), 1);                   // the pushes did not end LEARN
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(UiProbe::macro_learn(app), -1);
    CHECK_EQ(UiProbe::notice(app), "KNOBS EDIT AGAIN");

    // And any screen but EDIT and MIXER still ends it.
    shift_key(ENAGA_KEY_F7);
    key(ENAGA_KEY_PUSH_B);
    key(ENAGA_KEY_F7);                                        // MIXER: still on
    CHECK_EQ(UiProbe::macro_learn(app), 1);
    key(ENAGA_KEY_F8);                                        // EDIT: still on
    CHECK_EQ(UiProbe::macro_learn(app), 1);
    key(ENAGA_KEY_F3);                                        // PROJECT: over
    CHECK_EQ(UiProbe::macro_learn(app), -1);
    key(ENAGA_KEY_F4);
}

TEST(ui_a_knob_on_the_delay_page_changes_the_delay) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    mixer_page(app, kMixerDelayPage);  // DLY

    // B is the feedback. Two counts per click, so ten clicks is twenty counts.
    const int before = int(engine.project().settings.sends[int(SendField::delay_feedback)]);
    app.on_encoder(1, +10);
    pump(2);
    CHECK_EQ(int(engine.project().settings.sends[int(SendField::delay_feedback)]), before + 20);
    CHECK_NEAR(engine.sends().delay_feedback, float(before + 20) / 127.0f * 0.95f, 1e-6);

    // And the edit dirtied the PROJECT, which is the file that now holds it.
    CHECK(app_storage().dirty());

    // A is the delay's TIME, and one click is one DIVISION rather than one count: the file
    // stores a division because docs/SPEC.md makes send A tempo-synced.
    const int division = delay_division_index(engine.project().settings.sends[0]);
    app.on_encoder(0, +1);
    pump(2);
    CHECK_EQ(delay_division_index(engine.project().settings.sends[0]), division + 1);

    // The top and the bottom of the division list HOLD rather than wrapping: a delay that
    // jumped from a bar to a 32nd because the knob went one click too far would not be a
    // musical control.
    app.on_encoder(0, +30);
    pump(2);
    CHECK_EQ(delay_division_index(engine.project().settings.sends[0]), kDelayDivisions - 1);
    app.on_encoder(0, -30);
    pump(2);
    CHECK_EQ(delay_division_index(engine.project().settings.sends[0]), 0);
}

TEST(ui_the_routing_pages_d_is_the_reverbs_duck) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    mixer_page(app, kMixerHallPage + 1);  // ROUTE

    // A is the ping-pong switch: either direction throws it, because a switch is not a knob.
    CHECK(engine.sends().delay_ping_pong);
    app.on_encoder(0, -1);
    pump(2);
    CHECK(!engine.sends().delay_ping_pong);
    app.on_encoder(0, +1);
    pump(2);
    CHECK(engine.sends().delay_ping_pong);

    // D was empty until RDK, the reverb's return under the duck, took it. Turning it writes that
    // byte alone and does not fall through to the track faders below.
    const uint32_t refused_before = engine.status().refused.load(std::memory_order_relaxed);
    const float level_before = engine.level(0);
    uint8_t sends_before[kSendFields];
    for (int i = 0; i < kSendFields; i++) sends_before[i] = engine.project().settings.sends[i];
    CHECK_EQ(int(sends_before[int(SendField::reverb_duck)]), 0);
    app.on_encoder(3, +5);
    pump(2);
    CHECK_NEAR(engine.level(0), level_before, 1e-6);
    CHECK_EQ(int(engine.status().refused.load(std::memory_order_relaxed) - refused_before), 0);
    for (int i = 0; i < kSendFields; i++) {
        if (i == int(SendField::reverb_duck)) {
            CHECK(engine.project().settings.sends[i] > 0);
        } else {
            CHECK_EQ(int(engine.project().settings.sends[i]), int(sends_before[i]));
        }
    }
    CHECK(engine.sends().reverb_duck > 0.0f);
}

namespace {

// Does the live strip (in the small font under the progress line) hold this text?
bool strip_has(Strata &app, const char *wanted) {
    char line[48];
    if (!UiProbe::live_strip(app, line)) return false;
    return std::strstr(line, wanted) != nullptr;
}

// Does the drawn screen hold this text, as a whole string or inside one?
bool screen_has(Strata &app, const char *wanted) {
    FakeHost &host = FakeHost::the();
    enaga::Canvas canvas(g_pixels);
    host.clear_text();
    app.draw(canvas);
    for (int i = 0; i < host.text_count(); i++) {
        if (std::strstr(host.text_draw(i).text, wanted) != nullptr) return true;
    }
    return false;
}

}  // namespace

// The frame (docs/CONTROLS.md, "The screen frame"): bar.beat on the top line, the progress line
// under it, the live strip saying what is off rest, and the meter's columns left to the meter.
TEST(ui_the_frame_shows_where_the_pattern_is_and_what_is_off_rest) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    for (int b = 0; b < kKillBands; b++) post_cmd(Cmd::eq_kill, uint8_t(b), 0);
    pump(2);
    CHECK(!strip_has(app, "K:"));                 // at rest the strip says nothing

    // Bar 2, beat 2: one bar and one beat of ticks into the pass.
    host.set_running(true);
    for (uint32_t t = 0; t <= kTicksPerBar + uint32_t(kPpqn) + 4u; t++) {
        host.deliver_tick(t, 0);
        pump(1);
    }
    CHECK(screen_has(app, "2.2"));
    // The progress line, row 8: lit from the left while running, the track dim past it.
    CHECK_EQ(int(g_pixels[8 * enaga::Canvas::width + 0]), 11);
    CHECK_EQ(int(g_pixels[8 * enaga::Canvas::width + 127]), 2);
    // Its head is the brightest pixel, and the beats still to come are marked on the track: a
    // one-bar pass has beats at x 32, 64 and 96, and the head is just past the first.
    if (app_engine().status().pattern_loop.load(std::memory_order_relaxed) == kTicksPerBar) {
        int head = -1;
        for (int x = 0; x < 128; x++) {
            if (g_pixels[8 * enaga::Canvas::width + x] == 15) head = x;
        }
        CHECK(head >= 32 && head < 40);
        CHECK_EQ(int(g_pixels[8 * enaga::Canvas::width + 64]), 4);
        CHECK_EQ(int(g_pixels[8 * enaga::Canvas::width + 96]), 4);
        CHECK_EQ(int(g_pixels[8 * enaga::Canvas::width + 80]), 2);
    }

    // A kill is off rest, so the strip names it; let go, it is gone again.
    post_cmd(Cmd::eq_kill, 0, 1);
    pump(2);
    CHECK(strip_has(app, "K:L"));
    post_cmd(Cmd::eq_kill, 0, 0);
    pump(2);
    CHECK(!strip_has(app, "K:"));
    host.set_running(false);
    pump(2);
}

// The frame's meter reads in decibels, in segments: full scale fills the column, -24 dB half
// of it (the column shows 48 dB), and the brightest segments are only the top 6 dB.
TEST(ui_the_frame_meter_reads_in_decibels) {
    Strata &app = fresh();
    pump(2);
    auto &meter = const_cast<std::atomic<uint16_t> &>(app_engine().status().meter_milli);
    const auto column = [](int y) { return int(g_pixels[y * enaga::Canvas::width + 126]); };
    enaga::Canvas canvas(g_pixels);

    meter.store(1000, std::memory_order_relaxed);
    app.draw(canvas);
    CHECK_EQ(column(117), 7);                      // the bottom segment, dim
    CHECK_EQ(column(116), 0);                      // the gap between segments
    CHECK_EQ(column(13), 15);                      // the top 6 dB, bright
    CHECK_EQ(column(45), 11);                      // -12 dB or so: the middle grey
    CHECK_EQ(column(51), 7);                       // past -18 dB: dim

    // -24 dB (63 thousandths): half the column, and nothing lit far above it but the hold.
    meter.store(63, std::memory_order_relaxed);
    app.draw(canvas);
    int top = 118;
    for (int y = 10; y <= 117; y++) {
        if (column(y) == 7 || column(y) == 11) { top = y; break; }
    }
    CHECK(top >= 60 && top <= 68);
    CHECK_EQ(column(30), 0);
    meter.store(0, std::memory_order_relaxed);
    pump(2);
}

// SETUP shows what a frame costs to draw, averaged over 64 frames (count_draw_time).
TEST(ui_setup_shows_the_draw_time) {
    Strata &app = fresh();
    pump(2);
    setup_page(app, true);
    enaga::Canvas canvas(g_pixels);
    for (int i = 0; i < 70; i++) app.draw(canvas);
    CHECK(screen_has(app, "DRW "));
    setup_page(app, false);
}

// GRID (app/ui_live.hpp): a trig that plays lights an outline round its cell, in the gap
// round it, which fades over a few frames; stopped, nothing glows.
TEST(ui_the_grid_glows_round_a_trig_that_just_played) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    enaga::Canvas canvas(g_pixels);
    const auto at = [](int x, int y) { return int(g_pixels[y * enaga::Canvas::width + x]); };
    const int top = 18;                                    // track 1's row
    for (int k = 0; k < 16; k++) step_up(k);
    if (!trig_at(0, 0)) key(ENAGA_KEY_STEP1);
    pump(2);
    CHECK(trig_at(0, 0));
    app.draw(canvas);
    CHECK_EQ(at(11, top), 0);                              // nothing yet

    host.set_running(true);
    host.deliver_tick(0, 0);                               // step 1 plays
    pump(1);
    app.draw(canvas);
    CHECK(at(11, top) >= 12);                               // above the cell
    CHECK(at(11, top + 7) >= 12);                           // below it
    CHECK(at(14, top + 3) >= 12);                           // right of it
    CHECK_EQ(at(11, top + 1), 15);                          // the cell: lit under the playhead
    CHECK_EQ(at(18, top), 0);                              // step 2 did not play
    int last = at(11, top);
    for (int i = 0; i < 4; i++) {                          // fading
        app.draw(canvas);
        CHECK(at(11, top) < last);
        last = at(11, top);
    }
    for (int i = 0; i < 20; i++) app.draw(canvas);
    CHECK_EQ(at(11, top), 2);                              // the playhead column, faded

    host.set_running(false);
    pump(2);
}

namespace {
void toggle_trig_0_0() {
    Command command;
    command.cmd = Cmd::toggle_trig;
    command.track = 0;
    command.step = 0;
    app_engine().commands().post(command);
}
}  // namespace

// PERFORM (app/ui_live.hpp): the macros are gauges, and while the beat plays every track's
// level runs along the row the AUTO-FILL hint takes when stopped.
TEST(ui_perform_shows_track_levels_while_playing_and_the_hint_when_stopped) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    enaga::Canvas canvas(g_pixels);
    const auto at = [](int x, int y) { return int(g_pixels[y * enaga::Canvas::width + x]); };
    shift_key(ENAGA_KEY_F7);
    CHECK_EQ(UiProbe::mode(app), int(Mode::perform));
    pump(1600);                                            // past the screen's own notice
    CHECK(screen_has(app, "AUTOFILL: FUNC MENU"));

    // A trig on track 1, and the clock running over it.
    toggle_trig_0_0();
    pump(2);
    host.set_running(true);
    host.deliver_tick(0, 0);
    pump(4);
    CHECK(!screen_has(app, "AUTOFILL: FUNC MENU"));
    int lit = 0;
    for (int y = 90; y < 104; y++) lit += at(5, y) > 2;     // track 1's level column
    CHECK(lit >= 3);
    int other = 0;
    for (int y = 90; y < 104; y++) other += at(20, y) > 2; // track 2 is silent
    CHECK_EQ(other, 0);

    host.set_running(false);
    pump(2);
    CHECK(screen_has(app, "AUTOFILL: FUNC MENU"));
    toggle_trig_0_0();
    pump(2);
    key(ENAGA_KEY_F4);
}

// MIXER (app/ui_mixview.hpp): while the beat plays, the MST page draws the output's spectrum
// across the top and the vectorscope under it, and the desk a live meter in each strip; stopped,
// the spectrum and the meters sit at rest.
TEST(ui_mixer_master_page_shows_the_spectrum_while_playing) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    enaga::Canvas canvas(g_pixels);
    const auto lit_in = [](int x0, int x1, int y0, int y1) {
        int n = 0;
        for (int y = y0; y <= y1; y++) {
            for (int x = x0; x <= x1; x++) n += g_pixels[y * enaga::Canvas::width + x] > 2;
        }
        return n;
    };
    mixer_page(app, kMixerEqPage - 1);                     // MST
    app.draw(canvas);
    CHECK_EQ(lit_in(0, 119, 26, 57), 0);                   // stopped: no bands
    const auto trace = [] {                                // the vectorscope's bright points
        int n = 0;
        for (int y = 72; y <= 110; y++) {
            for (int x = 2; x <= 40; x++) n += g_pixels[y * enaga::Canvas::width + x] >= 10;
        }
        return n;
    };
    CHECK_EQ(trace(), 0);

    toggle_trig_0_0();
    pump(2);
    host.set_running(true);
    host.deliver_tick(0, 0);
    pump(6);
    for (int i = 0; i < 3; i++) app.draw(canvas);
    CHECK(lit_in(0, 119, 26, 57) >= 10);                   // the kick's bands
    CHECK(trace() >= 3);                                   // the vectorscope's trace

    mixer_page(app, 0);                                    // the faders
    app.draw(canvas);
    CHECK(lit_in(3, 3, 36, 97) >= 4);                      // track 1's live meter
    CHECK_EQ(lit_in(18, 18, 36, 97), 0);                   // track 2 is silent

    host.set_running(false);
    pump(2);
    app.draw(canvas);
    CHECK_EQ(lit_in(3, 3, 36, 97), 0);
    toggle_trig_0_0();
    pump(2);
    key(ENAGA_KEY_F4);
}

// The output's history is copied only on a frame whose screen reads it (app/ui_live.hpp,
// scope_history()): GRID shows no scope, so its frames throw the ring's frames away uncopied and
// only count them; MST's spectrum copies them, and finds the newest output there.
TEST(ui_the_scope_history_is_copied_only_on_a_screen_that_shows_it) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    enaga::Canvas canvas(g_pixels);
    const ScopeHistory &history = UiProbe::scope_history(app);
    toggle_trig_0_0();
    pump(2);
    host.set_running(true);
    host.deliver_tick(0, 0);
    pump(6);
    app.draw(canvas);                                      // GRID, playing
    CHECK(!UiProbe::scope_drained(app));
    CHECK_EQ(app_engine().scope().skip(0), 0u);            // the ring was emptied all the same
    const uint32_t arrived = history.arrived();
    CHECK(arrived > 0u);
    int16_t held[8];
    for (uint32_t i = 0; i < 8; i++) held[i] = history.left(i);
    pump(6);
    app.draw(canvas);
    CHECK_EQ(history.arrived(), arrived + 6u * 32u);       // counted: six blocks, 32 frames each
    // ... and not copied: what was newest is 192 frames back now, untouched.
    for (uint32_t i = 0; i < 8; i++) CHECK_EQ(history.left(i + 6u * 32u), held[i]);

    mixer_page(app, kMixerEqPage - 1);                     // MST: the spectrum reads it
    pump(6);
    app.draw(canvas);
    CHECK(UiProbe::scope_drained(app));
    CHECK_EQ(history.arrived(), arrived + 12u * 32u);
    CHECK_EQ(app_engine().scope().skip(0), 0u);
    int moving = 0;
    for (uint32_t i = 0; i < 6u * 32u; i++) moving += history.left(i) != 0 ? 1 : 0;
    CHECK(moving > 0);                                     // the kick, fresh in the history

    host.set_running(false);
    pump(2);
    toggle_trig_0_0();
    pump(2);
    key(ENAGA_KEY_F4);
}

// Hold REPEAT, then a STEP: step stutter (CyDrums' P2). REPEAT first, so the STEP performs: it
// toggles nothing, writes nothing to undo, and its release is the stutter's even after REPEAT.
TEST(ui_hold_repeat_and_a_step_stutters_until_it_comes_up) {
    Strata &app = fresh();
    pump(2);
    const bool trig4 = trig_at(0, 4), trig8 = trig_at(0, 8);
    const uint8_t undo_before = undo_depth();

    app.on_pad_press(3, 100);              // REPEAT: the audio repeat, as before
    pump(2);
    CHECK(app_engine().repeat_length() == RepeatLength::sixteenth);
    step_down(4);
    pump(2);
    CHECK_EQ(app_engine().stutter_step(), 4);
    CHECK(std::strcmp(UiProbe::notice(app), "STUTTER 5 1/16") == 0);
    CHECK(strip_has(app, "ST5"));
    CHECK(strip_has(app, "R1/16"));

    // A second STEP moves it; letting that go goes back to the one still held.
    step_down(8);
    pump(2);
    CHECK_EQ(app_engine().stutter_step(), 8);
    step_up(8);
    pump(2);
    CHECK_EQ(app_engine().stutter_step(), 4);
    step_up(4);
    pump(2);
    CHECK_EQ(app_engine().stutter_step(), -1);
    CHECK(std::strcmp(UiProbe::notice(app), "STUTTER OFF") == 0);

    // FUNC + STEP stutters the selected track alone.
    app.on_key(ENAGA_KEY_F1, true);
    step_down(2);
    app.on_key(ENAGA_KEY_F1, false);
    pump(2);
    CHECK_EQ(app_engine().stutter_step(), 2);
    CHECK(std::strcmp(UiProbe::notice(app), "T1 STUTTER 3 1/16") == 0);

    // REPEAT up ends the stutter with the STEP still down, and that STEP's release is swallowed.
    app.on_pad_release(3);
    pump(2);
    CHECK_EQ(app_engine().stutter_step(), -1);
    CHECK_EQ(UiProbe::stutter_raw(app), -1);
    step_up(2);
    pump(2);

    CHECK(trig_at(0, 4) == trig4);
    CHECK(trig_at(0, 8) == trig8);
    CHECK_EQ(int(undo_depth()), int(undo_before));
    CHECK_EQ(UiProbe::held_step(app), -1);

    // And with REPEAT up, a STEP is a step again.
    const bool trig2 = trig_at(0, 2);
    step_down(2);
    step_up(2);
    pump(2);
    CHECK(trig_at(0, 2) != trig2);
}

// STEP first edits, pad first performs: a STEP held before REPEAT edits the step's ratchet
// (D6), and no stutter starts.
TEST(ui_step_first_then_repeat_still_edits_the_ratchet) {
    Strata &app = fresh();
    pump(2);
    step_down(5);
    app.on_pad_press(3, 100);
    app.on_pad_release(3);
    pump(2);
    CHECK_EQ(app_engine().stutter_step(), -1);
    CHECK(std::strncmp(UiProbe::notice(app), "STEP 6 ", 7) == 0);
    step_up(5);
    pump(2);
}

// REPEAT + LEFT/RIGHT walk the rate by its length (CyDrums' P3), heard by the engine at once and
// shown on screen; under a rolling pad too. The arrows do not reach the page underneath.
TEST(ui_repeat_and_the_arrows_walk_the_roll_rate) {
    Strata &app = fresh();
    pump(2);
    const int page = UiProbe::page(app);
    app.on_pad_press(3, 100);
    key(ENAGA_KEY_RIGHT);
    pump(2);
    CHECK(app_engine().repeat_length() == RepeatLength::sixteenth_triplet);
    CHECK(std::strcmp(UiProbe::notice(app), "REPEAT 1/16T") == 0);
    CHECK(strip_has(app, "R1/16T"));
    key(ENAGA_KEY_RIGHT);
    key(ENAGA_KEY_RIGHT);                  // stops at 1/32
    pump(2);
    CHECK(app_engine().repeat_length() == RepeatLength::thirty_second);
    for (int i = 0; i < 9; i++) key(ENAGA_KEY_LEFT);
    pump(2);
    CHECK(app_engine().repeat_length() == RepeatLength::quarter);
    CHECK_EQ(UiProbe::page(app), page);

    // Stuttering, the rate says so; and the stutter keeps the audio repeat off.
    step_down(0);
    key(ENAGA_KEY_RIGHT);
    pump(2);
    CHECK(std::strcmp(UiProbe::notice(app), "STUTTER 1/4T") == 0);
    CHECK(!app_engine().repeat().active());
    step_up(0);
    app.on_pad_release(3);
    pump(2);

    // A rolling pad takes the arrows too, and the roll follows.
    app.on_key(ENAGA_KEY_F1, true);
    app.on_pad_press(1, 100);
    app.on_pad_release(1);
    app.on_key(ENAGA_KEY_F1, false);
    app.on_pad_press(4, 100);
    key(ENAGA_KEY_RIGHT);
    pump(2);
    CHECK(app_engine().rolling(2));
    CHECK(app_engine().repeat_length() == RepeatLength::eighth);
    CHECK(std::strcmp(UiProbe::notice(app), "ROLL 1/8") == 0);
    app.on_pad_release(4);
    pump(2);

    // Back to 1/16 for the tests after: the rate is the UI's, and fresh() keeps it.
    app.on_pad_press(3, 100);
    key(ENAGA_KEY_RIGHT);
    key(ENAGA_KEY_RIGHT);
    app.on_pad_release(3);
    pump(2);
    CHECK(UiProbe::repeat_length(app) == RepeatLength::sixteenth);
    CHECK(app_engine().repeat_length() == RepeatLength::sixteenth);
}

// The ambient modes' pages (dsp/ambient.hpp): DLY+ beside DLY, REV+ beside REV. Their TYP knob is
// a switch, MUL steps by one multiplier, and the delay's TIME line counts the multiplier in LONG.
TEST(ui_the_ambient_pages_switch_the_modes_and_reach_every_knob) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    mixer_page(app, kMixerLongPage);  // DLY+
    CHECK(!engine.sends().delay_long);
    app.on_encoder(0, +1);
    pump(2);
    CHECK(engine.sends().delay_long);
    CHECK(screen_has(app, "LONG"));

    // MUL: one click a multiplier, holding at both ends.
    CHECK_EQ(int(engine.sends().delay_multiplier), 2);
    app.on_encoder(1, +1);
    pump(2);
    CHECK_EQ(int(engine.sends().delay_multiplier), 3);
    app.on_encoder(1, +20);
    pump(2);
    CHECK_EQ(int(engine.sends().delay_multiplier), 8);
    CHECK(screen_has(app, "X8"));
    app.on_encoder(1, -20);
    pump(2);
    CHECK_EQ(int(engine.sends().delay_multiplier), 1);

    // Dotted 1/8 at the fresh project's 130 BPM is 0.346 s; X4 makes it 1.385 s, on the
    // screen too.
    app.on_encoder(1, +3);
    pump(2);
    CHECK_NEAR(effective_delay_seconds(engine.sends()), 4.0f * 0.75f * 60.0f / 130.0f, 1e-4);
    CHECK(screen_has(app, "1385MS"));

    const float wow = engine.sends().delay_wow;
    app.on_encoder(2, +4);
    pump(2);
    CHECK(engine.sends().delay_wow > wow);
    const float diffusion = engine.sends().delay_diffusion;
    app.on_encoder(3, -4);
    pump(2);
    CHECK(engine.sends().delay_diffusion < diffusion);

    mixer_page(app, kMixerHallPage);  // REV+
    CHECK(!engine.sends().reverb_hall);
    app.on_encoder(0, +1);
    pump(2);
    CHECK(engine.sends().reverb_hall);
    CHECK(screen_has(app, "HALL"));
    const float size = engine.sends().reverb_size;
    app.on_encoder(1, -4);
    pump(2);
    CHECK(engine.sends().reverb_size < size);
    app.on_encoder(3, +10);
    pump(2);
    CHECK(engine.sends().reverb_shimmer > 0.0f);
    app.on_encoder(0, -1);
    pump(2);
    CHECK(!engine.sends().reverb_hall);
    CHECK(screen_has(app, "ROOM"));

    mixer_page(app, kMixerHallPage + 1);  // ROUTE: the LONG delay's low cut on C
    const float low_cut = engine.sends().delay_low_cut_hz;
    app.on_encoder(2, +6);
    pump(2);
    CHECK(engine.sends().delay_low_cut_hz > low_cut);

    // Push A on either page throws its switch too, both ways.
    mixer_page(app, kMixerLongPage);
    CHECK(engine.sends().delay_long);
    app.on_key(ENAGA_KEY_PUSH_A, true);
    app.on_key(ENAGA_KEY_PUSH_A, false);
    pump(2);
    CHECK(!engine.sends().delay_long);
    app.on_key(ENAGA_KEY_PUSH_A, true);
    app.on_key(ENAGA_KEY_PUSH_A, false);
    pump(2);
    CHECK(engine.sends().delay_long);
    mixer_page(app, kMixerHallPage);
    app.on_key(ENAGA_KEY_PUSH_A, true);
    app.on_key(ENAGA_KEY_PUSH_A, false);
    pump(2);
    CHECK(engine.sends().reverb_hall);
    app.on_key(ENAGA_KEY_PUSH_A, true);
    app.on_key(ENAGA_KEY_PUSH_A, false);
    pump(2);
    CHECK(!engine.sends().reverb_hall);

    // Back to classic for whoever comes next.
    mixer_page(app, kMixerLongPage);
    app.on_encoder(0, -1);
    pump(2);
    CHECK(!engine.sends().delay_long);
}

TEST(ui_the_tempo_is_posted_to_the_project_and_refused_under_an_external_clock) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    FakeHost &host = FakeHost::the();

    // A tempo click reaches PROJECT.BIN's field, which nothing wrote before: a project saved at
    // 142 reopened at 130 for ever.
    app.on_encoder(4, +120);
    pump(2);
    CHECK_EQ(int(UiProbe::tempo_tenths(app)), 1420);
    CHECK_EQ(int(engine.project().settings.tempo_centi_bpm), 14200);
    CHECK(app_storage().dirty());

    // And the tempo-synced delay followed it, without the division moving.
    const float at_142 = engine.sends().delay_seconds;
    const int division = delay_division_index(engine.project().settings.sends[0]);
    app.on_encoder(4, -420);
    pump(2);
    CHECK_EQ(int(engine.project().settings.tempo_centi_bpm), 10000);
    CHECK(engine.sends().delay_seconds > at_142 * 1.3f);
    CHECK_EQ(delay_division_index(engine.project().settings.sends[0]), division);

    // Under an outside clock the knob is REFUSED rather than moved and then ignored
    // (docs/SPEC.md: VALUE "shows EXT and refuses edits when CLOCK SRC is not INTERNAL").
    // Before this the app's idea of the tempo drifted from the unit's with every click.
    host.set_source(ENAGA_CLOCK_MIDI);
    const int tenths = int(UiProbe::tempo_tenths(app));
    const int tempo_calls = host.control_calls(ENAGA_CLOCK_TEMPO);
    app.on_encoder(4, +50);
    pump(2);
    CHECK_EQ(int(UiProbe::tempo_tenths(app)), tenths);
    CHECK_EQ(int(engine.project().settings.tempo_centi_bpm), 10000);
    CHECK_EQ(host.control_calls(ENAGA_CLOCK_TEMPO), tempo_calls);
    CHECK(UiProbe::clock_refused(app));
    host.set_source(ENAGA_CLOCK_INTERNAL);
}

TEST(ui_a_loaded_project_brings_its_tempo_with_it) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    FakeHost &host = FakeHost::the();

    // A load writes the project through `project_for_load` and posts `Cmd::project_loaded`,
    // which is what the card side does. The tempo field is the one being tested.
    Project &incoming = engine.project_for_load();
    incoming.settings.tempo_centi_bpm = 14537;
    post_cmd(Cmd::project_loaded);
    pump(2);

    // Adopted on the next update pass: the clock set, and the UI's own number with it.
    CHECK_EQ(int(UiProbe::tempo_tenths(app)), 1453);
    CHECK_NEAR(host.tempo(), 145.37f, 0.01);

    // And it is adopted ONCE: further passes must not keep setting the clock, or the knob could
    // never move off a loaded project's tempo.
    const int tempo_calls = host.control_calls(ENAGA_CLOCK_TEMPO);
    pump(4);
    CHECK_EQ(host.control_calls(ENAGA_CLOCK_TEMPO), tempo_calls);

    app.on_encoder(4, +10);                            // ten clicks, so one BPM
    pump(4);
    CHECK_EQ(int(UiProbe::tempo_tenths(app)), 1463);   // and the echo did not drag it back
    CHECK_EQ(int(engine.project().settings.tempo_centi_bpm), 14630);
}

TEST(ui_the_setup_page_holds_the_quantize_amount) {
    Strata &app = fresh();
    Engine &engine = app_engine();

    app.on_key(ENAGA_KEY_F3, true);                    // PROJECT
    app.on_key(ENAGA_KEY_F3, false);
    CHECK(!UiProbe::project_setup(app));

    // The octave keys, which do nothing else in this mode (a recorded deviation: every key in
    // docs/SPEC.md's table is taken, plain and with F1).
    setup_page(app, true);

    // A is the record quantize amount, which lived in `app/` alone and so was lost on every
    // restart although PROJECT.BIN has a field for it. Five per click.
    CHECK_EQ(UiProbe::quantize(app), 100);
    // In ONE event, which is the point of the command carrying a delta: six clicks computed on
    // this side would all have read the same stale 100 and only the last would have landed.
    app.on_encoder(0, -6);
    pump(2);
    CHECK_EQ(UiProbe::quantize(app), 70);
    CHECK_EQ(int(engine.project().settings.quantize), 70);
    CHECK(app_storage().dirty());

    // It clamps at both ends rather than wrapping.
    app.on_encoder(0, -40);
    pump(2);
    CHECK_EQ(UiProbe::quantize(app), 0);
    app.on_encoder(0, +40);
    pump(2);
    CHECK_EQ(UiProbe::quantize(app), 100);

    // B, C and D are not settings here: the other three on the page are the USER'S, in the
    // Enaga menu, and <enaga/clock.hpp> and <enaga/midi.hpp> expose no way to write them. In
    // particular they must not fall through to PROJECT mode's key and scale encoders.
    const int root_before = int(engine.pattern().root);
    const int scale_before = int(engine.pattern().scale);
    app.on_encoder(1, +5);
    app.on_encoder(2, +5);
    app.on_encoder(3, +5);
    pump(2);
    CHECK_EQ(UiProbe::quantize(app), 100);
    CHECK_EQ(int(engine.pattern().root), root_before);
    CHECK_EQ(int(engine.pattern().scale), scale_before);

    setup_page(app, false);
}

// Every mode draws. The SETUP page is new and reads the clock and the MIDI channel, so it goes
// through the same check the other screens do: a draw that touched a null machine or ran off a
// buffer would show up here and nowhere else until a unit was in hand.
TEST(ui_the_setup_page_and_the_mixer_pages_draw) {
    Strata &app = fresh();
    enaga::Canvas canvas(g_pixels);

    setup_page(app, true);
    app.draw(canvas);

    FakeHost &host = FakeHost::the();
    const int sources[] = {ENAGA_CLOCK_MIDI, ENAGA_CLOCK_SYNC, ENAGA_CLOCK_INTERNAL};
    for (int i = 0; i < 3; i++) {
        host.set_source(sources[i]);
        app.draw(canvas);
    }
    setup_page(app, false);

    // And every MIXER page, for the same reason.
    for (int page = 0; page < 6; page++) {
        mixer_page(app, page);
        app.draw(canvas);
    }
    CHECK(true);        // it did not fault, which is the claim
}

// The bottom line's MAX. The top line shows the LAST block's cost, which on the unit changes 750
// times a second and cannot be read (the first boot found that out). MAX holds the highest block
// since the transport last started, so it has to do two things: keep a peak against the quieter
// blocks after it, and forget it on PLAY so the figure belongs to what is playing now.
TEST(ui_the_held_cpu_max_keeps_the_highest_block_and_restarts_on_play) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    host.set_running(false);
    pump(2);

    host.set_audio_load(150);
    pump();
    host.set_audio_load(90);
    pump(3);
    CHECK_EQ(UiProbe::cpu_max(app), 150u);          // held against the later, cheaper blocks

    host.set_running(true);                         // PLAY: a fresh maximum, starting here
    host.set_audio_load(40);
    pump();
    CHECK_EQ(UiProbe::cpu_max(app), 40u);

    host.set_audio_load(260);
    pump();
    host.set_audio_load(30);
    pump(5);
    CHECK_EQ(UiProbe::cpu_max(app), 260u);          // still running: held

    host.set_running(false);                        // a stop alone does not clear it ...
    pump();
    CHECK_EQ(UiProbe::cpu_max(app), 260u);
    host.set_running(true);                         // ... the next start does
    host.set_audio_load(10);
    pump();
    CHECK_EQ(UiProbe::cpu_max(app), 10u);

    enaga::Canvas canvas(g_pixels);
    app.draw(canvas);                               // the bottom line with a figure in it

    host.set_running(false);
    host.set_audio_load(0);
    pump();
}

// update()'s sweep (every service, notice, log line and LED) runs on the two passes after an
// input, on the pass after an engine event, while a card job runs, and otherwise every kSweepMs;
// the passes between only poll the load. A pass follows every audio block, and on the unit the
// sweep's code, met fresh each pass, was the main loop's largest cost (docs/BUDGET.md).
TEST(ui_the_sweep_runs_after_an_input_an_event_or_a_few_ms_and_light_passes_poll_the_load) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    Status &status = const_cast<Status &>(app_engine().status());
    host.set_running(false);
    pump(8);                                         // settled: no input, nothing busy
    // A sweep now, so the passes below are timed from it: the last pump's may have been up to
    // kSweepMs ago, and whether the next pass is light then depends on the order the tests ran.
    g_ms += UiProbe::sweep_ms();
    app.update(g_ms);
    uint32_t sweeps = UiProbe::sweeps(app);
    app.update(g_ms);                                // the same millisecond: a light pass
    CHECK_EQ(UiProbe::sweeps(app), sweeps);
    // A light pass still sees every block's load.
    host.set_audio_load(170);
    app.update(g_ms);
    CHECK_EQ(UiProbe::sweeps(app), sweeps);
    CHECK_EQ(UiProbe::cpu_max(app), 170u);
    host.set_audio_load(0);
    // kSweepMs on, the sweep comes by itself.
    g_ms += UiProbe::sweep_ms();
    app.update(g_ms);
    CHECK_EQ(UiProbe::sweeps(app), sweeps + 1);
    sweeps = UiProbe::sweeps(app);
    // An input: the next two passes sweep (the second sees what the audio side made of it).
    app.on_encoder(3, 0);
    app.update(g_ms);
    app.update(g_ms);
    app.update(g_ms);
    CHECK_EQ(UiProbe::sweeps(app), sweeps + 2);
    sweeps = UiProbe::sweeps(app);
    // An event the engine reports: the pass after it sweeps, and says it.
    status.bump_evolve_turns();
    app.update(g_ms);
    CHECK_EQ(UiProbe::sweeps(app), sweeps + 1);
    CHECK(host.logged("EVOLVE TURN"));
    app.update(g_ms);
    CHECK_EQ(UiProbe::sweeps(app), sweeps + 1);
    // The clock starting: swept on the next pass, which logs it.
    sweeps = UiProbe::sweeps(app);
    host.set_running(true);
    app.update(g_ms);
    CHECK_EQ(UiProbe::sweeps(app), sweeps + 1);
    host.set_running(false);
    pump(4);
}

// The top line's load is Enaga's average over about 0.34 s (enaga::audio_load_average, 0.6.0),
// not the last block's figure, which changed 750 times a second and could not be read.
TEST(ui_the_top_line_shows_enagas_average_load) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    host.set_audio_load(450);
    host.set_audio_load_average(234);
    pump();
    CHECK(screen_has(app, "23%"));
    CHECK(!screen_has(app, "45%"));
    host.set_audio_load(0);
    host.set_audio_load_average(0);
    pump();
}

// SETUP's CLICKS: the blocks Enaga counted as overruns (enaga::audio_overruns, 0.6.0) since the
// transport last started, as MAX is held since then. Lit when there are any.
TEST(ui_setup_counts_the_clicks_since_play) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    host.set_running(false);
    pump(2);
    host.add_audio_overruns(5);                     // before this PLAY: not this run's
    host.set_running(true);
    pump(2);
    setup_page(app, true);
    CHECK(screen_has(app, "CLICKS 0"));
    host.add_audio_overruns(2);
    pump();
    CHECK(screen_has(app, "CLICKS 2"));
    host.set_running(false);                        // a stop keeps the count ...
    pump();
    CHECK(screen_has(app, "CLICKS 2"));
    host.set_running(true);                         // ... the next start clears it
    pump();
    CHECK(screen_has(app, "CLICKS 0"));
    host.add_audio_overruns(5000);
    CHECK(screen_has(app, "CLICKS 999"));           // held at three digits: it fits the line
    setup_page(app, false);
    host.set_running(false);
    post_cmd(Cmd::stop, 1);                         // the overruns raised the guard: start over
    pump();
}

// An overrun Enaga counted raises the CPU guard at once, whatever the load figure read: the
// user heard a click (core/cpuguard.hpp).
TEST(ui_an_overrun_raises_the_cpu_guard_at_once) {
    fresh();
    FakeHost &host = FakeHost::the();
    host.set_audio_load(200);
    pump(20);
    CHECK_EQ(app_engine().cpu_guard_level(), 0);
    host.add_audio_overruns(1);
    pump();
    CHECK_EQ(app_engine().cpu_guard_level(), 1);
    pump(20);
    CHECK_EQ(app_engine().cpu_guard_level(), 1);    // one overrun, one level
    post_cmd(Cmd::stop, 1);
    pump();
    host.set_audio_load(0);
    CHECK_EQ(app_engine().cpu_guard_level(), 0);
}

// The `ld <avg> <max>` log lines: one per BAR, averaged and maxed, in ONE burst of four after a
// track freezes or comes back, while the transport runs, skipping the part bar the change lands
// in and one whole bar after it. Not after PLAY or a pattern change: Enaga's log ring keeps
// sixteen lines, and most scenarios check lines from early in the run (a burst after PLAY broke
// six of them). tests/scenario_freeze.sh reads these.
TEST(ui_the_load_log_gives_four_bars_after_a_freeze_or_unfreeze) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    Status &status = const_cast<Status &>(UiProbe::engine(app).status());
    const auto at_bar = [&](uint32_t bar) { host.set_position(bar * kTicksPerBar + 5); };
    host.set_running(true);
    host.set_audio_load(300);
    at_bar(0);
    pump(50);
    at_bar(1);
    pump(50);
    CHECK(!host.logged("ld 30.0 30.0"));            // PLAY alone logs nothing

    status.frozen.store(64u, std::memory_order_relaxed);   // track 7 freezes in bar 1
    pump(10);
    host.set_audio_load(650);                       // bar 2 is skipped whatever it costs
    at_bar(2);
    pump(50);
    at_bar(3);
    host.set_audio_load(200);
    pump(99);
    host.set_audio_load(500);
    pump();
    host.set_audio_load(100);
    at_bar(4);
    pump();
    CHECK(host.logged("ld 20.3 50.0"));             // bar 3: (99 x 200 + 500) / 100 = 203 per mille
    CHECK(!host.logged("ld 65.0 65.0"));
    pump(49);
    for (uint32_t bar = 5; bar <= 7; bar++) {
        at_bar(bar);
        pump(50);
    }
    CHECK(host.logged("ld 10.0 10.0"));             // bars 4-6
    const int lines = host.log_lines();
    at_bar(8);
    pump(50);
    at_bar(9);
    pump(50);
    CHECK_EQ(host.log_lines(), lines);              // four bars, then quiet

    status.frozen.store(0u, std::memory_order_relaxed);    // and back: a new burst
    host.set_audio_load(150);
    for (uint32_t bar = 10; bar <= 13; bar++) {     // 9 part and 10 skipped, 11 logged at 12
        at_bar(bar);
        pump(50);
    }
    CHECK(host.logged("ld 15.0 15.0"));
    host.set_running(false);                        // a stop ends the burst
    host.set_audio_load(70);
    at_bar(14);
    pump(50);
    at_bar(15);
    pump(50);
    CHECK(!host.logged("ld 7.0 7.0"));
    host.set_audio_load(0);
    host.set_position(0);
    pump(2);
}

// The CPU guard (core/cpuguard.hpp) says so on the bottom line, in the device's place, so a chord
// that got thinner under load has a reason on screen. A dropped edit still wins the slot.
TEST(ui_the_bottom_line_shows_the_cpu_guard_while_it_is_up) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    CHECK(!screen_has(app, "GUARD"));
    host.set_audio_load(950);
    for (int i = 0; i < 40 && app_engine().cpu_guard_level() == 0; i++) pump();
    host.set_audio_load(600);
    CHECK_EQ(app_engine().cpu_guard_level(), 1);
    CHECK(screen_has(app, "GUARD1"));

    post_cmd(Cmd::stop, 1);                         // a hard stop starts the guard over
    pump();
    host.set_audio_load(0);
    CHECK(!screen_has(app, "GUARD"));
}

// --- the screen's layout ----------------------------------------------------------------------
//
// STRATA's first boot on a SmplTrek showed text drawn over other text and over the bars. Nothing
// here could have caught it: `FakeHost::t_text` drew nothing, so no test knew where a string
// landed. It records every call now, and these checks hold every screen to the font's real
// metrics, taken from Enaga rather than guessed:
//
//   - a glyph is 5 x 7 and the advance is 6 (third_party/enaga/firmware/hal/gfx.c, gfx_text;
//     <enaga/ui.hpp> char_width), so a string of n characters covers 6n - 1 by 7 pixels;
//   - the screen is 128 x 128, so 21 characters is a full line;
//   - the font has A-Z, 0-9, space and ! # + - . / : = ? % > (gfx.c font_chars). Anything
//     else draws as '?', which is how "A*" and "CLOCK SRC, CLOCK OUT," would look on the unit.
//
// A string may not cross another string, run off the screen, or PARTLY cover a rect. Sitting
// wholly on a rect is allowed, because that is a label on a box (KEYS' notes, PROJECT's slots).

namespace {

constexpr char kFontChars[] = " !#+-./0123456789:=?ABCDEFGHIJKLMNOPQRSTUVWXYZ%>";
constexpr int kAdvance = 6;
constexpr int kGlyphW = 5;
constexpr int kGlyphH = 7;
// The narrowest blank allowed between two strings on one line. Letters inside a string are 1 px
// apart; EDIT's "A" beside "TUN" is 5. 3 px read as one word on PERFORM ("3 PRM3 PRM4 PRM").
constexpr int kMinGap = 4;

bool in_font(char c) {
    for (const char *p = kFontChars; *p; p++) {
        if (*p == c) return true;
    }
    return false;
}

struct Box {
    int x0, y0, x1, y1;    // inclusive
};

// The small font (app/paint.hpp): 3 x 5, four pixels a character.
constexpr char kSmallChars[] = " !#'()*+,-./0123456789:=<>?[]_%ABCDEFGHIJKLMNOPQRSTUVWXYZ";
constexpr int kSmallAdvance = 4;
constexpr int kSmallGlyphW = 3;
constexpr int kSmallGlyphH = 5;
// Two small labels on one line: two blank pixels at the least (a letter's own gap is one). GRID's
// knob slots set a name and its value two apart, told apart by their greys.
constexpr int kSmallMinGap = 2;

bool in_small_font(char c) {
    for (const char *p = kSmallChars; *p; p++) {
        if (*p == c) return true;
    }
    return false;
}

Box box_of(const FakeHost::TextDraw &d) {
    if (d.small) {
        return Box{d.x, d.y, d.x + kSmallAdvance * d.length - (kSmallAdvance - kSmallGlyphW) - 1,
                   d.y + kSmallGlyphH - 1};
    }
    return Box{d.x, d.y, d.x + kAdvance * d.length - (kAdvance - kGlyphW) - 1, d.y + kGlyphH - 1};
}

bool overlap(const Box &a, const Box &b) {
    return a.x0 <= b.x1 && b.x0 <= a.x1 && a.y0 <= b.y1 && b.y0 <= a.y1;
}

// Draw the screen and report every layout fault on it. `where` names the state in the report.
int layout_faults(Strata &app, const char *where) {
    FakeHost &host = FakeHost::the();
    enaga::Canvas canvas(g_pixels);
    host.clear_text();
    app.draw(canvas);                  // rects into g_pixels; text only into the record

    int faults = 0;
    const auto report = [&](const FakeHost::TextDraw &d, const char *what) {
        if (faults == 0) std::printf("    layout faults on %s:\n", where);
        std::printf("      \"%s\" at (%d, %d): %s\n", d.text, d.x, d.y, what);
        faults++;
    };

    if (host.text_dropped() != 0) {
        std::printf("    %s: more than %d strings, the record is incomplete\n", where,
                    FakeHost::kTextDraws);
        faults++;
    }

    for (int i = 0; i < host.text_count(); i++) {
        const FakeHost::TextDraw &d = host.text_draw(i);
        if (d.length == 0) continue;
        const Box b = box_of(d);

        for (int c = 0; c < d.length && c < int(sizeof d.text) - 1; c++) {
            if (!(d.small ? in_small_font(d.text[c]) : in_font(d.text[c]))) {
                report(d, "a character the font does not have (draws as ?)");
                break;
            }
        }
        // Small labels stop short of the frame's meter (x 126-127); Enaga's text may use the
        // whole line, as it always has.
        const int right = d.small ? 125 : enaga::Canvas::width - 1;
        if (b.x0 < 0 || b.y0 < 0 || b.x1 > right || b.y1 >= enaga::Canvas::height) {
            report(d, "runs off the screen");
        }

        for (int j = 0; j < i; j++) {
            const FakeHost::TextDraw &other = host.text_draw(j);
            if (other.length == 0) continue;
            const Box o = box_of(other);
            if (overlap(b, o)) {
                char what[96];
                std::snprintf(what, sizeof what, "crosses \"%s\" at (%d, %d)", other.text, other.x,
                              other.y);
                report(d, what);
            } else if (b.y0 <= o.y1 && o.y0 <= b.y1) {
                // Two strings on the same line must not RUN TOGETHER. Inside a string the
                // glyphs are 1 px apart; two strings a couple of pixels apart read as one word
                // ("3 PRM3 PRM4 PRM" on PERFORM). So the blank between them must be at least
                // kMinGap pixels, which is clearly wider than the gap between letters.
                const int gap = b.x0 > o.x1 ? b.x0 - o.x1 - 1 : o.x0 - b.x1 - 1;
                if (gap < (d.small && other.small ? kSmallMinGap : kMinGap)) {
                    char what[96];
                    std::snprintf(what, sizeof what, "runs into \"%s\" at (%d, %d), %d px apart",
                                  other.text, other.x, other.y, gap);
                    report(d, what);
                }
            }
        }

        // A small label sits on a picture by design (a letter on a curve, a scale under a
        // spectrum); only Enaga's text is held to whole boxes.
        if (d.small) continue;
        int lit = 0, area = 0;
        for (int y = b.y0 < 0 ? 0 : b.y0; y <= b.y1 && y < enaga::Canvas::height; y++) {
            for (int x = b.x0 < 0 ? 0 : b.x0; x <= b.x1 && x < enaga::Canvas::width; x++) {
                area++;
                if (g_pixels[y * enaga::Canvas::width + x] != 0) lit++;
            }
        }
        if (lit != 0 && lit != area) report(d, "partly covers a bar or box");
    }
    return faults;
}

void post_track(Cmd cmd, int track, uint8_t a) {
    Command command;
    command.cmd = cmd;
    command.track = uint8_t(track);
    command.a = a;
    app_engine().commands().post(command);
}

// The longest thing each screen can show, where the length depends on state: a three-character
// speed and a two-digit length on every track, the longest scale name, every machine.
void worst_case_content(Strata &app) {
    for (int t = 0; t < kTracks; t++) {
        post_track(Cmd::set_track_speed, t, uint8_t(Speed::x3_4));
        post_track(Cmd::set_track_length, t, 64);
        pump(1);
    }
    post_cmd(Cmd::set_root, 1);                 // C#: a two-character note name
    post_cmd(Cmd::set_scale, uint8_t(Scale::mixolydian));
    pump(2);
    (void)app;
}

void check_layout(Strata &app, const char *where) {
    CHECK_EQ(layout_faults(app, where), 0);
}

}  // namespace

TEST(ui_layout_grid_and_its_step_page) {
    Strata &app = fresh();
    worst_case_content(app);
    key(ENAGA_KEY_F4);
    the_app().on_key(ENAGA_KEY_F1, true);       // F1 + pad: track 1 muted
    app.on_pad_press(0, 100);
    app.on_pad_release(0);
    the_app().on_key(ENAGA_KEY_F1, false);
    pump(2);
    for (int page = 0; page < 4; page++) {
        check_layout(app, "GRID");
        key(ENAGA_KEY_SELECT_RIGHT);
    }

    // Recording, with a selection and undo to show: the edit-state line at its longest.
    key(ENAGA_KEY_F2);
    pump(200);                                  // past the REC ON notice
    step_down(0);
    step_down(15);
    step_up(15);
    step_up(0);
    pump(2);
    check_layout(app, "GRID, recording with a selection");
    key(ENAGA_KEY_F2);

    // The step page, every field page.
    step_down(2);
    key(ENAGA_KEY_OK);
    step_up(2);
    CHECK(UiProbe::step_page(app));
    for (int p = 0; p < kFieldPages; p++) {
        check_layout(app, "STEP PAGE");
        key(ENAGA_KEY_SELECT_RIGHT);
    }
    key(ENAGA_KEY_F4);
}

TEST(ui_layout_edit_on_every_machine) {
    Strata &app = fresh();
    for (int machine = 0; machine < int(MachineId::count); machine++) {
        post_track(Cmd::set_machine, 0, uint8_t(machine));
        pump(4);
        key(ENAGA_KEY_F8);
        for (int page = 0; page < kEditPages; page++) {
            check_layout(app, machine_name(uint8_t(machine)));
            key(ENAGA_KEY_SELECT_RIGHT);
        }
    }
    post_track(Cmd::set_machine, 0, 0);
    pump(4);
    key(ENAGA_KEY_F4);
}

// The WAVE pair's pages: TBL by its table's name, MOT signed, the OSC page's own four names
// (GLD on WAVE MONO, DRV on WAVE POLY) and DET as OFF or cents. Every value fits.
TEST(ui_fm_pages_name_their_knobs_and_values) {
    Strata &app = fresh();
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::fm));
    pump(4);
    key(ENAGA_KEY_F8);
    goto_edit_page(app, Page::src);
    post_cmd_track_param(0, 0, 72);     // A5
    post_cmd_track_param(0, 1, 72);     // 3.5
    pump();
    CHECK(screen_has(app, "ALG"));
    CHECK(screen_has(app, "RAT"));
    CHECK(screen_has(app, "A5"));
    CHECK(screen_has(app, "3.5"));
    post_cmd_track_param(0, 1, 120);    // 14
    pump();
    CHECK(screen_has(app, "14"));
    for (int b = 0; b < 128; b++) {
        for (int i = 0; i < 4; i++) post_cmd_track_param(0, i, uint8_t(b));
        pump();
        check_layout(app, "EDIT SRC, FM4, every value");
    }

    goto_edit_page(app, Page::asr);
    CHECK(screen_has(app, "ISU"));
    CHECK(!screen_has(app, "FSU"));

    goto_edit_page(app, Page::osc);
    CHECK(screen_has(app, "FIN"));
    CHECK(screen_has(app, "BRT"));
    CHECK(screen_has(app, "CAR"));
    CHECK(!screen_has(app, "OS2"));
    CHECK(screen_has(app, "FIN"));                   // the knob; what it does is FUNC help's
    post_cmd_track_param(0, kOscFirst + 0, 127);
    post_cmd_track_param(0, kOscFirst + 1, 70);
    post_cmd_track_param(0, kOscFirst + 3, 38);
    pump();
    CHECK(screen_has(app, "D25"));
    CHECK(screen_has(app, "+6"));
    CHECK(screen_has(app, "0.5"));
    for (int b = 0; b < 128; b++) {
        for (int i = 0; i < kOscParams; i++) post_cmd_track_param(0, kOscFirst + i, uint8_t(b));
        pump();
        check_layout(app, "EDIT OSC, FM4, every value");
    }
}

TEST(ui_wave_pages_name_their_knobs_and_values) {
    Strata &app = fresh();
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::wave_mono));
    pump(4);
    key(ENAGA_KEY_F8);
    goto_edit_page(app, Page::src);
    post_cmd_track_param(0, 0, 4);      // CLASSIC
    post_cmd_track_param(0, 1, 0);
    pump();
    CHECK(screen_has(app, "TBL"));
    CHECK(screen_has(app, "POS"));
    CHECK(screen_has(app, "CLS"));
    post_cmd_track_param(0, 0, 124);    // MALLET
    pump();
    CHECK(screen_has(app, "MLT"));
    for (int b = 0; b < 128; b++) {
        post_cmd_track_param(0, 0, uint8_t(b));
        pump();
        check_layout(app, "EDIT SRC, WAVE MONO, every TBL");
    }

    goto_edit_page(app, Page::amp);
    post_cmd_track_param(0, 10, 64);
    pump();
    CHECK(screen_has(app, "MOT"));
    CHECK(screen_has(app, "OFF"));
    post_cmd_track_param(0, 10, 127);
    pump();
    CHECK(screen_has(app, "+15"));
    post_cmd_track_param(0, 10, 0);
    pump();
    CHECK(screen_has(app, "-15"));

    goto_edit_page(app, Page::osc);
    CHECK(screen_has(app, "WRP"));
    CHECK(screen_has(app, "DET"));
    CHECK(screen_has(app, "GLD"));
    CHECK(!screen_has(app, "OS2"));
    post_cmd_track_param(0, kOscFirst + 1, 127);
    pump();
    CHECK(screen_has(app, "D60"));
    for (int b = 0; b < 128; b++) {
        for (int i = 0; i < kOscParams; i++) post_cmd_track_param(0, kOscFirst + i, uint8_t(b));
        pump();
        check_layout(app, "EDIT OSC, WAVE MONO, every value");
    }

    post_track(Cmd::set_machine, 0, uint8_t(MachineId::wave_poly));
    pump(4);
    CHECK(screen_has(app, "DRV"));
    CHECK(!screen_has(app, "GLD"));

    post_track(Cmd::set_machine, 0, 0);
    pump(4);
    goto_edit_page(app, Page::src);
    key(ENAGA_KEY_F4);
}

// Every way the EQ page can read -- a switched band, a knob at the bottom, at the top, flat --
// fits the screen.
TEST(ui_layout_the_eq_page_at_its_extremes) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    mixer_page(app, kMixerEqPage);
    post_cmd(Cmd::eq_kill, 0, 1);
    for (int i = 0; i < 40; i++) app.on_encoder(1, -5);
    for (int i = 0; i < 40; i++) app.on_encoder(2, +5);
    pump(4);
    CHECK_EQ(int(engine.project().settings.master[int(MasterField::eq_mid)]), 0);
    CHECK_EQ(int(engine.project().settings.master[int(MasterField::eq_high)]), 127);
    check_layout(app, "MIXER EQ, killed and at the ends");
    // And back to flat, so later tests start bypassed.
    post_cmd(Cmd::eq_kill, 0, 0);
    for (int i = 0; i < 32; i++) app.on_encoder(1, +1);     // 0 -> 64, two counts a click
    pump(4);
    post_cmd(Cmd::set_master, uint8_t(MasterField::eq_high), uint8_t(int8_t(-63)));
    pump(4);
    CHECK_EQ(int(engine.project().settings.master[int(MasterField::eq_mid)]), 64);
    CHECK_EQ(int(engine.project().settings.master[int(MasterField::eq_high)]), 64);
    check_layout(app, "MIXER EQ, flat");
}

TEST(ui_layout_mixer_perform_keys_machine_resample) {
    Strata &app = fresh();
    worst_case_content(app);
    for (int page = 0; page < kMixerPageCount; page++) {
        mixer_page(app, page);
        check_layout(app, "MIXER");
    }

    shift_key(ENAGA_KEY_F7);
    CHECK_EQ(UiProbe::mode(app), int(Mode::perform));
    check_layout(app, "PERFORM");
    // Two-digit scenes, a macro selected on the right, the mutation at its widest.
    post_cmd(Cmd::scene_select, 0, kScenes - 1);
    post_cmd(Cmd::scene_select, 1, kScenes - 1);
    pump(2);
    for (int i = 0; i < 12; i++) key(ENAGA_KEY_SELECT_RIGHT);   // the amount, up to 100
    key(ENAGA_KEY_OCTAVE_LEFT);                                 // macro D
    check_layout(app, "PERFORM, scene 16");
    key(ENAGA_KEY_OCTAVE_RIGHT);

    // The live line at its widest: fill, auto-fill 16, a pitched 1/16T repeat, a delay throw and
    // a freeze, with note repeat on the bar line.
    app.on_key(ENAGA_KEY_F1, true);
    app.on_pad_press(1, 100);                   // FUNC + FILL: NOTE RPT
    app.on_pad_release(1);
    app.on_pad_press(3, 100);                   // REPEAT, pitched down
    app.on_encoder(4, +10);                     // to the last length, 1/16T
    app.on_key(ENAGA_KEY_F1, false);
    post_cmd(Cmd::perf_fx, uint8_t(PerfFx::echo_freeze), 127);   // the mixer's freeze
    app.on_pad_press(1, 100);                   // FILL
    app.on_pad_press(11, 100);                  // THROW, delay
    post_cmd(Cmd::set_auto_fill, uint8_t(AutoFill::every_16));
    pump(2);
    CHECK(app_engine().delay_freeze().held());
    check_layout(app, "PERFORM, everything live");
    app.on_pad_release(11);
    app.on_pad_release(1);
    post_cmd(Cmd::perf_fx, 0, 0);
    app.on_pad_release(3);
    app.on_key(ENAGA_KEY_F1, true);
    app.on_pad_press(1, 100);                   // NOTE RPT off again
    app.on_pad_release(1);
    app.on_key(ENAGA_KEY_F1, false);
    post_cmd(Cmd::set_auto_fill, uint8_t(AutoFill::off));
    pump(2);

    open_keys();
    CHECK_EQ(UiProbe::mode(app), int(Mode::keys));
    for (int scale = 0; scale < kScaleCount; scale++) {
        post_cmd(Cmd::set_scale, uint8_t(scale));
        pump(2);
        check_layout(app, scale_name(scale));
    }

    shift_key(ENAGA_KEY_F8);
    CHECK_EQ(UiProbe::mode(app), int(Mode::machine));
    check_layout(app, "MACHINE");

    // And the kit browser behind it, on both pages, with every slot state on screen: a kit, an
    // empty slot, an unreadable one and one not yet read.
    shift_key(ENAGA_KEY_F8);
    CHECK_EQ(UiProbe::mode(app), int(Mode::kit));
    check_layout(app, "KIT, reading");
    pump_until_idle();
    app_storage().request_kit_save(0);
    for (int i = 0; i < 4000 && app_storage().kit_slot(0).state != Storage::SlotState::used; i++) {
        pump();
    }
    CHECK_EQ(int(app_storage().kit_slot(0).state), int(Storage::SlotState::used));
    const char junk[] = "JUNK";
    FakeHost::the().write_file("/ENAGA/DATA/STRATA/KITS/KIT_02.BIN", junk, sizeof junk);
    app_storage().request_kit_scan();
    pump_until_idle();
    pump(400);                                  // past the notice
    CHECK_EQ(int(app_storage().kit_slot(1).state), int(Storage::SlotState::bad));
    check_layout(app, "KIT");
    key(ENAGA_KEY_DOWN);
    check_layout(app, "KIT, an unreadable slot");
    key(ENAGA_KEY_RIGHT);
    check_layout(app, "KIT, slots 9-16");
    key(ENAGA_KEY_OK);
    key(ENAGA_KEY_LEFT);
    key(ENAGA_KEY_OK);
    pump(4);
    check_layout(app, "KIT, after a refused load");
    FakeHost::the().set_card(false);
    app_storage().on_card(false);
    check_layout(app, "KIT, no card");
    FakeHost::the().set_card(true);
    app_storage().on_card(true);
    key(ENAGA_KEY_CLR);
    CHECK_EQ(UiProbe::mode(app), int(Mode::machine));

    shift_key(ENAGA_KEY_F2);
    CHECK_EQ(UiProbe::mode(app), int(Mode::resample));
    check_layout(app, "RESAMPLE");
    key(ENAGA_KEY_F4);
}

TEST(ui_layout_project_and_setup) {
    Strata &app = fresh();
    worst_case_content(app);
    key(ENAGA_KEY_F3);
    check_layout(app, "PROJECT");
    for (int scale = 0; scale < kScaleCount; scale++) {
        post_cmd(Cmd::set_scale, uint8_t(scale));
        pump(2);
        check_layout(app, scale_name(scale));
    }
    setup_page(app, true);
    FakeHost &host = FakeHost::the();
    const uint32_t sources[] = {ENAGA_CLOCK_MIDI, ENAGA_CLOCK_SYNC, ENAGA_CLOCK_INTERNAL};
    for (uint32_t source : sources) {
        host.set_source(source);
        check_layout(app, "SETUP");
    }
    setup_page(app, false);
    key(ENAGA_KEY_F4);
}

TEST(ui_layout_chain_and_pattern_pages) {
    Strata &app = fresh();
    worst_case_content(app);
    key(ENAGA_KEY_F3);
    key(ENAGA_KEY_SELECT_RIGHT);
    CHECK_EQ(UiProbe::project_page(app), 1);
    check_layout(app, "CHAIN, empty");
    // A full chain of the widest entries, with the cursor at the top, the middle and the end.
    for (int i = 0; i < kChainEntries; i++) {
        app_engine().project_for_load().chain[i] = ChainEntry{7, 15, 16, 8};
    }
    app_engine().project_for_load().settings.chain_length = uint8_t(kChainEntries);
    app_engine().project_for_load().settings.chain_song = true;
    post_cmd(Cmd::set_chain, 1);
    pump(2);
    check_layout(app, "CHAIN, full");
    for (int i = 0; i < 40; i++) key(ENAGA_KEY_DOWN);
    check_layout(app, "CHAIN, cursor in the middle");
    for (int i = 0; i < 40; i++) key(ENAGA_KEY_DOWN);
    check_layout(app, "CHAIN, cursor at the end");
    post_cmd(Cmd::set_chain, 0);
    for (int i = 0; i < kChainEntries; i++) app_engine().project_for_load().chain[i] = ChainEntry{};
    app_engine().project_for_load().settings.chain_length = 0;
    app_engine().project_for_load().settings.chain_song = false;
    pump(2);

    key(ENAGA_KEY_SELECT_RIGHT);
    CHECK_EQ(UiProbe::project_page(app), 2);
    check_layout(app, "PATTERN");
    key(ENAGA_KEY_CLR);
    CHECK_EQ(UiProbe::project_page(app), 0);
    key(ENAGA_KEY_F4);
}

// --- CHAIN's SECTION view (app/ui_section.hpp, docs/CONTROLS.md "SECTION") ------------------

namespace {

// CHAIN with `entries` copies of the playing pattern, the cursor on the first, the view open.
void open_section_view(Strata &app, int entries) {
    key(ENAGA_KEY_F3);
    for (int i = 0; i < 6; i++) key(ENAGA_KEY_SELECT_LEFT);
    key(ENAGA_KEY_SELECT_RIGHT);
    CHECK_EQ(UiProbe::project_page(app), 1);
    for (int i = 0; i < entries; i++) {
        key(ENAGA_KEY_OK);
        pump(2);
    }
    for (int i = 0; i < entries; i++) key(ENAGA_KEY_UP);
    key(ENAGA_KEY_PUSH_A);
    pump(2);
}

void close_section_view() {
    key(ENAGA_KEY_CLR);                               // the view
    pump(2);
    for (int i = 0; i < kChainEntries && chain_length(app_engine().project()) > 0; i++) {
        Command remove;
        remove.cmd = Cmd::chain_edit;
        remove.a = uint8_t(ChainEdit::remove);
        app_engine().commands().post(remove);
        pump(1);
    }
    key(ENAGA_KEY_F4);
}

}  // namespace

TEST(ui_section_view_edits_an_entrys_section_fields) {
    Strata &app = fresh();
    const Project &project = app_engine().project();
    open_section_view(app, 2);
    CHECK(UiProbe::section_view(app));
    CHECK_EQ(UiProbe::notice(app), "SECT 1/2");
    check_layout(app, "SECTION, SECT, every field --");

    // SECT: C walks MUT --, M1-M8, CAP; D walks SCN.
    app.on_encoder(2, +2);
    pump(2);
    CHECK_EQ(int(project.chain[0].mutes), 2);
    Command mute;                                     // track 5 muted: what CAP will store
    mute.cmd = Cmd::set_mute;
    mute.track = 4;
    mute.a = 1;
    CHECK(app_engine().commands().post(mute));
    pump(2);
    app.on_encoder(2, +20);
    pump(2);
    CHECK_EQ(int(project.chain_extra[0].cap), 1);
    CHECK_EQ(int(project.chain[0].mutes), 0);
    CHECK_EQ(int(project.chain_extra[0].mask), int(project.settings.live_mutes));
    CHECK((project.chain_extra[0].mask >> 4 & 1u) != 0);
    app.on_encoder(3, +4);
    pump(2);
    CHECK_EQ(int(project.chain_extra[0].scene), 4);
    check_layout(app, "SECTION, SECT, CAP and a scene");
    // A and B are the entry's pattern and repeats, as on the list.
    app.on_encoder(0, +3);
    app.on_encoder(1, +2);
    pump(2);
    CHECK_EQ(int(project.chain[0].slot), 3);
    CHECK_EQ(int(project.chain[0].repeats), 3);

    // MOVE on the screen keys: A MRP, B NRG, C BPM, D TRN.
    key(ENAGA_KEY_SELECT_RIGHT);
    CHECK_EQ(UiProbe::notice(app), "MOVE PAGE");
    app.on_encoder(0, +2);
    app.on_encoder(1, +1);                            // `--` to ENERGY 0 on any turn
    app.on_encoder(1, -12);
    app.on_encoder(2, -1);                            // `--` to the tempo playing
    app.on_encoder(2, +5);
    app.on_encoder(3, +1);                            // `--` to TRANSPOSE 0 on any turn
    app.on_encoder(3, -12);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "TRN");
    const SectionExtra &e = project.chain_extra[0];
    CHECK_EQ(int(e.morph), int(kSectionMorphRide));
    CHECK_EQ(section_energy(e.energy), -12);
    CHECK_EQ(int(e.bpm), int(project.settings.tempo_centi_bpm) + 500);
    CHECK_EQ(section_transpose(e.transpose), -12);
    CHECK(screen_has(app, "TRN"));
    check_layout(app, "SECTION, MOVE, every field set");
    // Pushes put a field back to `--`.
    key(ENAGA_KEY_PUSH_B);
    pump(2);
    CHECK_EQ(int(e.energy), 0);
    CHECK_EQ(UiProbe::notice(app), "NRG --");
    key(ENAGA_KEY_SELECT_LEFT);
    key(ENAGA_KEY_PUSH_A);
    CHECK_EQ(UiProbe::notice(app), "PAT HAS NO --");
    key(ENAGA_KEY_PUSH_C);
    pump(2);
    CHECK_EQ(int(e.cap), 0);
    CHECK_EQ(int(project.chain[0].mutes), 0);

    // DOWN is the next entry, still in the view; the list marks the first and lists its fields.
    key(ENAGA_KEY_DOWN);
    CHECK_EQ(UiProbe::chain_cursor(app), 1);
    CHECK_EQ(UiProbe::notice(app), "SECT 2/2");
    key(ENAGA_KEY_UP);
    key(ENAGA_KEY_OK);                                // a tap goes back to the list
    pump(2);
    CHECK(!UiProbe::section_view(app));
    CHECK_EQ(UiProbe::project_page(app), 1);
    check_layout(app, "CHAIN, an entry with section fields");
    // OK on the list copies the entry with its fields.
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(chain_length(project), 3);
    CHECK_EQ(int(project.chain_extra[1].scene), 4);
    CHECK_EQ(int(project.chain_extra[1].morph), int(kSectionMorphRide));
    key(ENAGA_KEY_UP);
    key(ENAGA_KEY_PUSH_A);
    close_section_view();
}

TEST(ui_section_view_kit_page_picks_a_song_kit) {
    Strata &app = fresh();
    const Project &project = app_engine().project();
    open_section_view(app, 2);
    // Two pages on: KIT, whose A walks --, K1-K8 and whose push puts it back.
    key(ENAGA_KEY_SELECT_RIGHT);
    key(ENAGA_KEY_SELECT_RIGHT);
    CHECK_EQ(UiProbe::notice(app), "KIT PAGE");
    app.on_encoder(0, +3);
    pump(2);
    CHECK_EQ(int(project.chain_extra[0].kit), 3);
    CHECK_EQ(UiProbe::notice(app), "KIT");
    CHECK(screen_has(app, "K3"));
    check_layout(app, "SECTION, KIT, K3");
    // B-D have no field here: nothing changes.
    app.on_encoder(1, +3);
    pump(2);
    CHECK_EQ(int(project.chain_extra[0].kit), 3);
    key(ENAGA_KEY_PUSH_A);
    pump(2);
    CHECK_EQ(int(project.chain_extra[0].kit), 0);
    CHECK_EQ(UiProbe::notice(app), "KIT --");
    // And round: SEL RIGHT from KIT is SECT again, SEL LEFT from SECT is KIT.
    key(ENAGA_KEY_SELECT_RIGHT);
    CHECK_EQ(UiProbe::notice(app), "SECT PAGE");
    key(ENAGA_KEY_SELECT_LEFT);
    CHECK_EQ(UiProbe::notice(app), "KIT PAGE");
    key(ENAGA_KEY_SELECT_RIGHT);
    close_section_view();
}

TEST(ui_section_view_hold_ok_fills_from_what_plays) {
    Strata &app = fresh();
    const Project &project = app_engine().project();
    open_section_view(app, 1);
    Command mute;
    mute.cmd = Cmd::set_mute;
    mute.track = 2;
    mute.a = 1;
    CHECK(app_engine().commands().post(mute));
    post_cmd(Cmd::set_energy, uint8_t(int8_t(24)));
    pump(2);
    app.on_key(ENAGA_KEY_OK, true);
    pump(700);
    CHECK_EQ(UiProbe::notice(app), "SECTION FILLED");
    app.on_key(ENAGA_KEY_OK, false);                  // a hold's release does not go back
    pump(2);
    CHECK(UiProbe::section_view(app));
    const SectionExtra &e = project.chain_extra[0];
    CHECK_EQ(int(e.cap), 1);
    CHECK_EQ(int(e.mask), 0x04);
    CHECK_EQ(int(e.scene), int(project.settings.scene_b) + 1);
    CHECK_EQ(int(e.morph), int(kSectionMorphSnapA));  // the morph at rest
    CHECK_EQ(section_energy(e.energy), 24);
    CHECK_EQ(int(e.bpm), int(project.settings.tempo_centi_bpm));
    post_cmd(Cmd::set_energy, 0);
    mute.a = 0;
    CHECK(app_engine().commands().post(mute));
    pump(2);
    close_section_view();
}

TEST(ui_a_sections_tempo_is_set_here_or_skipped_under_an_outside_clock) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    Status &status = const_cast<Status &>(app_engine().status());
    // Internal clock: the clock and the screen take the section's tempo; the project's saved
    // tempo does not (the review's M1: a song rewrote it, and a save kept the last section's).
    status.bump_tempo_due(14250);
    pump(3);
    CHECK_NEAR(host.tempo(), 142.5f, 0.01);
    CHECK_EQ(int(UiProbe::tempo_tenths(app)), 1425);
    CHECK_EQ(int(app_engine().project().settings.tempo_centi_bpm), 13000);
    CHECK(!UiProbe::clock_refused(app));
    // Outside clock: skipped, said once for a run of the transport, and the tempo stays.
    host.set_source(ENAGA_CLOCK_MIDI);
    status.bump_tempo_due(9000);
    pump(3);
    CHECK_EQ(UiProbe::notice(app), "EXT CLOCK: BPM SKIPPED");
    CHECK(UiProbe::clock_refused(app));
    CHECK_EQ(int(UiProbe::tempo_tenths(app)), 1425);
    g_ms += 4000;                                     // the notice fades
    pump(2);
    status.bump_tempo_due(9500);
    pump(3);
    CHECK(!UiProbe::notice_showing(app));             // once is enough
    // A new run of the transport says it again.
    host.set_running(true);
    pump(3);
    g_ms += 4000;
    pump(2);
    CHECK(!UiProbe::notice_showing(app));
    status.bump_tempo_due(9500);
    pump(3);
    CHECK(UiProbe::notice_showing(app));
    CHECK_EQ(UiProbe::notice(app), "EXT CLOCK: BPM SKIPPED");
    host.set_running(false);
    pump(3);
    host.set_source(ENAGA_CLOCK_INTERNAL);
    status.bump_tempo_due(13000);
    pump(3);
    CHECK_NEAR(host.tempo(), 130.0f, 0.01);
    // With VariSpeed off rest the clock is the section's tempo times its ratio, as for VALUE's
    // turn: the song keeps its VariSpeed across a section's BPM (it played the plain BPM until
    // VALUE was touched).
    UiProbe::vari_turn(app, -5);
    pump(2);
    CHECK_EQ(UiProbe::vari(app), -5);
    status.bump_tempo_due(12000);
    pump(3);
    CHECK_NEAR(host.tempo(), 120.0f * vari_ratio(-5), 0.01);
    CHECK_EQ(int(app_engine().project().settings.tempo_centi_bpm), 13000);
    // And VariSpeed builds on the section's tempo, not on the project's.
    UiProbe::vari_turn(app, 5);
    pump(2);
    CHECK_EQ(UiProbe::vari(app), 0);
    CHECK_NEAR(host.tempo(), 120.0f, 0.01);
    // A turn of VALUE goes on from what plays, and is the project's tempo again.
    app.on_encoder(4, 10);
    pump(2);
    CHECK_NEAR(host.tempo(), 121.0f, 0.01);
    CHECK_EQ(int(app_engine().project().settings.tempo_centi_bpm), 12100);
}

// The review's M2: the main context runs about twice an audio block, and it compared the
// engine's copy of the tempo (a block behind every post) with its own, read the lag as a load
// and put the clock back for a moment. A second click in that window built on the old tempo.
TEST(ui_the_clock_does_not_jump_back_before_the_engine_has_the_tempo) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    Status &status = const_cast<Status &>(app_engine().status());
    pump(2);
    CHECK_NEAR(host.tempo(), 130.0f, 0.01);
    // Two clicks, each followed by a main-context pass with no audio block in between.
    app.on_encoder(4, 1);
    app.update(g_ms);
    CHECK_NEAR(host.tempo(), 130.1f, 0.01);
    app.on_encoder(4, 1);
    app.update(g_ms);
    CHECK_NEAR(host.tempo(), 130.2f, 0.01);
    pump(2);
    CHECK_NEAR(host.tempo(), 130.2f, 0.01);
    CHECK_EQ(int(app_engine().project().settings.tempo_centi_bpm), 13020);
    // A section's BPM: passes before and after the next block all keep it.
    status.bump_tempo_due(14000);
    app.update(g_ms);
    app.update(g_ms);
    CHECK_NEAR(host.tempo(), 140.0f, 0.01);
    pump(2);
    CHECK_NEAR(host.tempo(), 140.0f, 0.01);
    // And a load still brings the project's own tempo.
    Project &incoming = app_engine().project_for_load();
    incoming.settings.tempo_centi_bpm = 11000;
    post_cmd(Cmd::project_loaded);
    pump(2);
    CHECK_NEAR(host.tempo(), 110.0f, 0.01);
    CHECK_EQ(int(UiProbe::tempo_tenths(app)), 1100);
}

// The section's morph and ENERGY reach the knobs the UI shadows, so a turn takes over from where
// the section put them rather than jumping back to where the hand last left them.
TEST(ui_the_knobs_follow_a_section_that_moved_the_morph_and_energy) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    Project &incoming = engine.project_for_load();
    incoming.settings.chain_length = 1;
    incoming.chain[0] = ChainEntry{0, 0, 1, 0};
    for (int i = 1; i < kChainEntries; i++) incoming.chain[i] = ChainEntry{};
    for (int i = 0; i < kChainEntries; i++) incoming.chain_extra[i] = SectionExtra{};
    incoming.chain_extra[0].morph = kSectionMorphSnap;
    incoming.chain_extra[0].energy = section_energy_byte(-20);
    post_cmd(Cmd::project_loaded);
    pump(2);
    post_cmd(Cmd::set_chain, 1);
    pump(3);
    CHECK_EQ(int(UiProbe::morph_knob(app)), int(kMorphScale));
    CHECK_EQ(int(UiProbe::energy(app)), -20);
    post_cmd(Cmd::set_chain, 0);
    post_cmd(Cmd::set_energy, 0);
    post_cmd(Cmd::set_morph);
    incoming.chain[0] = ChainEntry{};
    incoming.chain_extra[0] = SectionExtra{};
    incoming.settings.chain_length = 0;
    pump(3);
}

TEST(ui_the_chain_page_sets_mute_recalls_and_song_mode) {
    Strata &app = fresh();
    const Project &project = app_engine().project();
    key(ENAGA_KEY_F3);
    key(ENAGA_KEY_SELECT_RIGHT);
    CHECK_EQ(UiProbe::project_page(app), 1);
    key(ENAGA_KEY_OK);                                // one entry: the playing pattern
    pump(2);
    CHECK_EQ(chain_length(project), 1);

    // B walks the entry's mute recall, --, M1 ... M8.
    app.on_encoder(1, +3);
    pump(2);
    CHECK_EQ(int(project.chain[0].mutes), 3);
    // OK copies the entry with its recall; a STEP key keeps it.
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(int(project.chain[1].mutes), 3);
    key(ENAGA_KEY_STEP1 + 4);
    pump(2);
    CHECK_EQ(int(project.chain[1].slot), 4);
    CHECK_EQ(int(project.chain[1].mutes), 3);
    check_layout(app, "CHAIN, with mute recalls");

    // The FUNC menu's CHAIN END row switches SONG and LOOP, and CLR comes back to CHAIN.
    CHECK(!project.settings.chain_song);
    menu_run(kMenuSong);
    pump(2);
    CHECK(project.settings.chain_song);
    CHECK_EQ(UiProbe::notice(app), "SONG: PLAY ONCE");
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK(!project.settings.chain_song);
    key(ENAGA_KEY_CLR);
    CHECK_EQ(UiProbe::mode(app), int(Mode::project));
    CHECK_EQ(UiProbe::project_page(app), 1);

    // The end of a song stops the transport, from this side.
    menu_toggle(kMenuSong);
    pump(2);
    key(ENAGA_KEY_F5);
    CHECK(enaga::clock::running());
    const_cast<Status &>(app_engine().status()).bump_song_end();
    pump(2);
    CHECK(!enaga::clock::running());
    CHECK_EQ(UiProbe::notice(app), "SONG END");

    // CLR removes an entry only on a second press (Roland, 2026-11-22): not undoable.
    menu_toggle(kMenuSong);
    key(ENAGA_KEY_CLR);
    pump(2);
    CHECK_EQ(chain_length(project), 2);
    CHECK_EQ(UiProbe::notice(app), "CLR AGAIN: REMOVE");
    // Too late: past two seconds the first press is forgotten and this one only arms again.
    pump(2100);
    key(ENAGA_KEY_CLR);
    pump(2);
    CHECK_EQ(chain_length(project), 2);
    key(ENAGA_KEY_CLR);
    pump(2);
    CHECK_EQ(chain_length(project), 1);
    CHECK_EQ(UiProbe::notice(app), "ENTRY REMOVED");
    // Back as it was, for the tests after this one.
    for (int i = 0; i < 2; i++) {
        key(ENAGA_KEY_CLR);
        pump(2);
    }
    CHECK_EQ(chain_length(project), 0);
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

TEST(ui_the_chain_page_builds_a_chain_that_plays) {
    // docs/archive/REVIEW.md: no gesture wrote a chain entry, so CHAIN ON always refused.
    Strata &app = fresh();
    const Project &project = app_engine().project();
    key(ENAGA_KEY_F3);
    key(ENAGA_KEY_SELECT_RIGHT);
    CHECK_EQ(UiProbe::project_page(app), 1);
    CHECK_EQ(chain_length(project), 0);

    // OK on an empty chain adds the playing pattern; a STEP key then sets the entry's slot.
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(chain_length(project), 1);
    key(ENAGA_KEY_STEP1 + 2);                         // A03
    pump(2);
    CHECK_EQ(int(project.chain[0].slot), 2);

    // VALUE sets the repeats, in one event of several clicks, clamped to 1-16.
    app.on_encoder(4, +3);
    pump(2);
    CHECK_EQ(int(project.chain[0].repeats), 4);
    app.on_encoder(4, -10);
    pump(2);
    CHECK_EQ(int(project.chain[0].repeats), 1);

    // OK copies the entry after the cursor and moves onto it; RIGHT steps its pattern.
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(chain_length(project), 2);
    CHECK_EQ(UiProbe::chain_cursor(app), 1);
    key(ENAGA_KEY_RIGHT);
    key(ENAGA_KEY_RIGHT);
    pump(2);
    CHECK_EQ(int(project.chain[1].slot), 4);          // A05
    CHECK_EQ(int(project.chain[0].slot), 2);

    // UP goes back to the first; CLR twice removes it, and the second moves up.
    key(ENAGA_KEY_UP);
    CHECK_EQ(UiProbe::chain_cursor(app), 0);
    key(ENAGA_KEY_CLR);                               // the first press only arms it
    pump(2);
    CHECK_EQ(chain_length(project), 2);
    key(ENAGA_KEY_CLR);
    pump(2);
    CHECK_EQ(chain_length(project), 1);
    CHECK_EQ(int(project.chain[0].slot), 4);
    key(ENAGA_KEY_OK);                                // and back to two: A05, A05
    pump(2);

    // The FUNC menu's CHAIN row turns it on, which now works, and it is saved as a project edit.
    menu_toggle(kMenuChain);
    pump(2);
    CHECK(app_engine().chain().active);
    CHECK_EQ(int(app_engine().status().live_slot.load(std::memory_order_relaxed)), 4);
    CHECK(app_storage().dirty());

    // Removing every entry turns it off rather than leaving it following nothing.
    for (int i = 0; i < 2; i++) {
        key(ENAGA_KEY_CLR);
        key(ENAGA_KEY_CLR);
        pump(2);
    }
    CHECK_EQ(chain_length(project), 0);
    CHECK(!app_engine().chain().active);
    key(ENAGA_KEY_CLR);
    CHECK_EQ(UiProbe::project_page(app), 0);
    key(ENAGA_KEY_F4);
}

TEST(ui_the_pattern_page_sets_the_master_length_and_the_swing) {
    Strata &app = fresh();
    const Pattern &pattern = app_engine().pattern();
    const int length = int(pattern.master_length);
    const int swing = int(pattern.swing);
    key(ENAGA_KEY_F3);
    key(ENAGA_KEY_SELECT_RIGHT);
    key(ENAGA_KEY_SELECT_RIGHT);
    CHECK_EQ(UiProbe::project_page(app), 2);
    CHECK_EQ(UiProbe::pattern_field(app), 0);

    app.on_encoder(4, -4);                            // VALUE: LEN
    pump(2);
    CHECK_EQ(int(pattern.master_length), length - 4);
    key(ENAGA_KEY_UP);                                // UP: one more
    pump(2);
    CHECK_EQ(int(pattern.master_length), length - 3);

    key(ENAGA_KEY_RIGHT);                             // onto SWG
    CHECK_EQ(UiProbe::pattern_field(app), 1);
    app.on_encoder(4, +3);
    pump(2);
    CHECK_EQ(int(pattern.swing), swing + 3);
    app.on_encoder(0, +100);                          // A: LEN again, clamped at 64
    pump(2);
    CHECK_EQ(int(pattern.master_length), 64);
    CHECK_EQ(UiProbe::pattern_field(app), 0);

    // A pattern edit, so undoable.
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
    shift_key(ENAGA_KEY_CLR);
    pump(2);
    CHECK(int(pattern.master_length) < 64);
}

TEST(ui_the_pattern_page_sets_each_tracks_own_swing) {
    Strata &app = fresh();
    const Pattern &pattern = app_engine().pattern();
    key(ENAGA_KEY_F3);
    key(ENAGA_KEY_SELECT_RIGHT);
    key(ENAGA_KEY_SELECT_RIGHT);
    CHECK_EQ(UiProbe::project_page(app), 2);
    for (int t = 0; t < kTracks; t++) CHECK_EQ(int(pattern.tracks[t].swing), int(kSwingInherit));

    // RIGHT walks LEN, SWG, FEEL, then the tracks; it stops at track 8.
    key(ENAGA_KEY_RIGHT);
    key(ENAGA_KEY_RIGHT);
    key(ENAGA_KEY_RIGHT);
    key(ENAGA_KEY_RIGHT);                             // track 2
    CHECK_EQ(UiProbe::pattern_field(app), 4);
    key(ENAGA_KEY_UP);                                // PAT -> 50
    pump(2);
    CHECK_EQ(int(pattern.tracks[1].swing), kSwingMin);
    app.on_encoder(4, +10);                           // VALUE: 60
    pump(2);
    CHECK_EQ(int(pattern.tracks[1].swing), kSwingMin + 10);
    CHECK_EQ(int(pattern.tracks[0].swing), int(kSwingInherit));
    check_layout(app, "PATTERN, a track swing set");
    for (int i = 0; i < 20; i++) key(ENAGA_KEY_RIGHT);
    CHECK_EQ(UiProbe::pattern_field(app), 10);
    check_layout(app, "PATTERN, cursor on track 8");

    // Encoder C edits the track under the cursor.
    app.on_encoder(2, +5);
    pump(2);
    CHECK_EQ(int(pattern.tracks[7].swing), kSwingMin + 4);

    // From LEN, C jumps to the selected track's swing (track 1 after fresh()).
    for (int i = 0; i < 20; i++) key(ENAGA_KEY_LEFT);
    CHECK_EQ(UiProbe::pattern_field(app), 0);
    app.on_encoder(2, +1);
    pump(2);
    CHECK_EQ(UiProbe::pattern_field(app), 3);
    CHECK_EQ(int(pattern.tracks[0].swing), kSwingMin);
    // And down again to PAT.
    app.on_encoder(2, -3);
    pump(2);
    CHECK_EQ(int(pattern.tracks[0].swing), int(kSwingInherit));

    // A pattern edit, so undoable, one level per sweep: the last (track 1, up then back to PAT)
    // is one level, and the one before it is track 8's.
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
    shift_key(ENAGA_KEY_CLR);
    pump(2);
    CHECK_EQ(int(pattern.tracks[0].swing), int(kSwingInherit));
    CHECK_EQ(int(pattern.tracks[7].swing), kSwingMin + 4);
    shift_key(ENAGA_KEY_CLR);
    pump(2);
    CHECK_EQ(int(pattern.tracks[7].swing), int(kSwingInherit));
    CHECK_EQ(int(pattern.tracks[1].swing), kSwingMin + 10);
}

TEST(ui_undo_and_redo_work_in_project_and_the_card_actions_are_in_the_menu) {
    // F1 + CLR and F1 + OK were NEW PROJECT and RELOAD here, so undo and redo were the one pair
    // of keys that changed meaning in one mode. Now they are undo and redo everywhere, and the
    // card's two whole-project actions are FUNC menu rows, each needing OK twice
    // (docs/CONTROLS.md).
    Strata &app = fresh();
    const Pattern &pattern = app_engine().pattern();
    const int length = int(pattern.master_length);
    key(ENAGA_KEY_F3);
    key(ENAGA_KEY_SELECT_RIGHT);
    key(ENAGA_KEY_SELECT_RIGHT);                      // PATTERN
    app.on_encoder(0, -2);
    pump(2);
    CHECK_EQ(int(pattern.master_length), length - 2);

    shift_key(ENAGA_KEY_CLR);
    pump(2);
    CHECK_EQ(int(pattern.master_length), length);
    CHECK_EQ(UiProbe::notice(app), "UNDO");
    CHECK(!app_storage().loading_project());
    shift_key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(int(pattern.master_length), length - 2);
    CHECK_EQ(UiProbe::notice(app), "REDO");

    // FUNC + arrows do nothing on the slots now.
    key(ENAGA_KEY_CLR);                               // back to the slots
    shift_key(ENAGA_KEY_RIGHT);
    shift_key(ENAGA_KEY_LEFT);
    pump(2);
    CHECK(!app_storage().loading_project());
    CHECK_EQ(int(pattern.master_length), length - 2);

    // One OK on NEW PROJECT only arms; a stray press does not throw the project away.
    menu_run(kMenuNew);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "OK AGAIN: NEW");
    CHECK_EQ(int(pattern.master_length), length - 2);
    // Moving to another row disarms it: NEW, RELOAD, NEW is three first presses.
    key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "OK AGAIN: RELOAD");
    key(ENAGA_KEY_UP);
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "OK AGAIN: NEW");
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "NEW PROJECT");
    CHECK_EQ(UiProbe::mode(app), int(Mode::project));  // the menu closed, back on PROJECT
    CHECK(pump_until_idle());
    pump(4);
    // An empty project (core/factory.hpp, blank_project), not the edited one and not the demo.
    CHECK_EQ(int(pattern.master_length), int(kStepsPerTrack));
    for (int t = 0; t < kTracks; t++) {
        for (int st = 0; st < kStepsPerTrack; st++) CHECK(!trig_at(t, st));
    }
    CHECK_EQ(int(app_engine().project_for_load().kit.tracks[2].params[13]), 64);   // PAN (FX page, second byte)

    // LOAD DEMO, the second-last row (UP, UP from SAVE), brings the factory project back, two OKs too.
    menu_run(kMenuDemo);
    CHECK_EQ(UiProbe::notice(app), "OK AGAIN: DEMO");
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "DEMO PROJECT");
    CHECK(pump_until_idle());
    pump(4);
    CHECK_EQ(int(pattern.master_length), int(strata::test::factory().patterns[0][0].master_length));
    key(ENAGA_KEY_F4);
}

TEST(ui_clear_pattern_in_the_menu_empties_every_track_in_one_undo_level) {
    // Roland, 2026-11-23: clearing a pattern took CLR once per track. FUNC menu, CLEAR PATTERN,
    // OK twice empties every track's trigs and locks; the kit and each track's layout stay, and
    // FUNC + CLR brings it all back in one go.
    Strata &app = fresh();
    const Pattern &pattern = app_engine().pattern();

    // Trigs on tracks 1 and 3 and a lock on track 1.
    key(ENAGA_KEY_STEP1 + 0);
    key(ENAGA_KEY_STEP1 + 4);
    step_down(2);
    const int param = encoder_param(0);
    const uint8_t kit_before = app_engine().params(0).v[param];
    app.on_encoder(0, +3);
    step_up(2);
    app.on_pad_press(4, 100);                         // track 3
    app.on_pad_release(4);
    key(ENAGA_KEY_STEP1 + 8);
    pump(2);
    CHECK_EQ(UiProbe::selected(app), 2);
    CHECK(trig_at(0, 0));
    CHECK(trig_at(0, 4));
    CHECK_EQ(locks_on_track(0), 1);
    CHECK(trig_at(2, 8));
    CHECK(pattern.locks_used > 0);
    const int length_3 = int(pattern.tracks[2].length);
    const int depth = int(undo_depth());

    // One OK only arms, and says so.
    menu_run(kMenuClear);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "OK AGAIN: CLEAR");
    CHECK_EQ(UiProbe::mode(app), int(Mode::menu));
    CHECK(trig_at(0, 0));

    // The second clears every track and closes the menu.
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "CLEARED FUNC+CLR UNDO");
    CHECK(UiProbe::mode(app) != int(Mode::menu));
    for (int t = 0; t < kTracks; t++) {
        for (int s = 0; s < kStepsPerTrack; s++) {
            CHECK_EQ(int(step_of(t, s).flags & (kStepTrig | kStepTrigless)), 0);
            CHECK_EQ(int(step_of(t, s).lock_count), 0);
        }
    }
    CHECK_EQ(int(pattern.locks_used), 0);
    CHECK_EQ(int(pattern.tracks[2].length), length_3);           // the layout stays
    CHECK_EQ(int(app_engine().params(0).v[param]), int(kit_before));   // and the sound
    CHECK_EQ(int(undo_depth()), depth + 1);                      // one level

    // FUNC + CLR: everything back at once.
    shift_key(ENAGA_KEY_CLR);
    pump(2);
    CHECK(trig_at(0, 0));
    CHECK(trig_at(0, 4));
    CHECK_EQ(locks_on_track(0), 1);
    CHECK(trig_at(2, 8));

    // A first OK that is not followed within the arm time does nothing.
    menu_run(kMenuClear);
    for (int i = 0; i < 2100; i++) pump();
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "OK AGAIN: CLEAR");
    CHECK(trig_at(0, 0));
    key(ENAGA_KEY_CLR);                               // close the menu
}

TEST(ui_gen_all_writes_every_unmuted_track_in_one_undo_level) {
    // Fable review, 2026-11-29, proposal 3: an idea from nothing took six rounds of select,
    // hold OK, OK. FUNC menu, GEN ALL, OK writes a part on every unmuted track of its own TYPE;
    // FUNC + CLR takes all of it back, and the menu stays open for the next one.
    Strata &app = fresh();
    const Pattern &pattern = app_engine().pattern();
    post_cmd_track(Cmd::set_mute, 5, 1);                // track 6 out
    pump(2);
    const int depth = int(undo_depth());
    const uint32_t taken = app_engine().gen_parts_taken();

    menu_run(kMenuGenAll);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "GEN ALL 7 TRACKS");
    CHECK_EQ(UiProbe::mode(app), int(Mode::menu));
    CHECK_EQ(int(undo_depth()), depth + 1);
    // Written in the main context and taken whole by the audio side (core/genjob.hpp).
    CHECK_EQ(app_engine().gen_parts_taken(), taken + 1);
    auto trigs = [&](int t) {
        int count = 0;
        for (int s = 0; s < kStepsPerTrack; s++) count += (step_of(t, s).flags & kStepTrig) != 0;
        return count;
    };
    int written = 0;
    for (int t = 0; t < kTracks; t++) written += trigs(t) > 0;
    CHECK(written >= 6);                                // DENSITY 50: a sparse type may miss
    CHECK_EQ(trigs(5), 0);

    // OK again: another idea, another undo level.
    Pattern first = pattern;
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(int(undo_depth()), depth + 2);
    CHECK_EQ(app_engine().gen_parts_taken(), taken + 2);
    bool differs = false;
    for (int t = 0; t < kTracks; t++) {
        for (int s = 0; s < kStepsPerTrack; s++) {
            differs |= first.tracks[t].steps[s].flags != pattern.tracks[t].steps[s].flags;
        }
    }
    CHECK(differs);

    // FUNC + CLR twice: back to the empty pattern.
    shift_key(ENAGA_KEY_CLR);
    shift_key(ENAGA_KEY_CLR);
    pump(2);
    for (int t = 0; t < kTracks; t++) CHECK_EQ(trigs(t), 0);

    // Every track muted: nothing is written and no undo level is spent.
    for (int t = 0; t < kTracks; t++) post_cmd_track(Cmd::set_mute, t, 1);
    pump(2);
    const int before = int(undo_depth());
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "GEN ALL: ALL MUTED");
    CHECK_EQ(int(undo_depth()), before);
    key(ENAGA_KEY_CLR);
}

// --- the arrow keys ---------------------------------------------------------------------------
//
// One model in every mode, Enaga's own (its menu and SETTINGS page): UP and DOWN move through the
// rows on screen, LEFT and RIGHT move sideways, OK picks and CLR goes back. Before this, LEFT and
// RIGHT did nothing anywhere and UP and DOWN were copy and paste.

TEST(ui_arrows_in_grid_walk_tracks_and_pages_and_f1_copies_and_pastes) {
    Strata &app = fresh();
    key(ENAGA_KEY_F4);
    const int page = UiProbe::page(app);

    key(ENAGA_KEY_DOWN);                           // the rows are the tracks
    CHECK_EQ(UiProbe::selected(app), 1);
    key(ENAGA_KEY_UP);
    key(ENAGA_KEY_UP);                             // and they wrap, as the selection keys do
    CHECK_EQ(UiProbe::selected(app), kTracks - 1);
    key(ENAGA_KEY_DOWN);
    CHECK_EQ(UiProbe::selected(app), 0);

    key(ENAGA_KEY_RIGHT);                          // sideways is the step page
    CHECK_EQ(UiProbe::page(app), (page + 1) % 4);
    key(ENAGA_KEY_LEFT);
    CHECK_EQ(UiProbe::page(app), page);

    // F1 + UP copies the track, F1 + DOWN pastes it onto the track the arrows moved to.
    for (int i = 0; i < 4 && UiProbe::page(app) != 0; i++) key(ENAGA_KEY_LEFT);
    key(ENAGA_KEY_STEP1);
    pump(2);
    CHECK(trig_at(0, 0));
    shift_key(ENAGA_KEY_UP);
    pump(2);
    key(ENAGA_KEY_DOWN);
    CHECK_EQ(UiProbe::selected(app), 1);
    CHECK(!trig_at(1, 0));
    shift_key(ENAGA_KEY_DOWN);
    pump(2);
    CHECK(trig_at(1, 0));

    // With a STEP held, plain UP and DOWN still copy and paste that step: a key pressed with a
    // step held is a chord on the step, not navigation.
    step_down(0);
    key(ENAGA_KEY_UP);
    step_up(0);
    CHECK_EQ(UiProbe::selected(app), 1);           // it did not move the track
    CHECK(trig_at(1, 0));                          // and the release did not toggle the trig
    step_down(5);
    key(ENAGA_KEY_DOWN);
    step_up(5);
    pump(2);
    CHECK(trig_at(1, 5));
}

TEST(ui_arrows_on_the_step_page_walk_the_step_and_clr_goes_back) {
    Strata &app = fresh();
    key(ENAGA_KEY_F4);
    key(ENAGA_KEY_STEP1);                          // a trig on track 1, step 1
    pump(2);
    step_down(0);
    key(ENAGA_KEY_OK);
    step_up(0);
    CHECK(UiProbe::step_page(app));
    CHECK_EQ(UiProbe::page_step(app), 0);

    key(ENAGA_KEY_RIGHT);
    CHECK_EQ(UiProbe::page_step(app), 1);
    key(ENAGA_KEY_LEFT);
    key(ENAGA_KEY_LEFT);                           // wraps to the track's last step
    CHECK_EQ(UiProbe::page_step(app),
             int(app_engine().pattern().tracks[0].length) - 1);

    // CLR is back. It used to erase the whole track from here.
    key(ENAGA_KEY_CLR);
    pump(2);
    CHECK(!UiProbe::step_page(app));
    CHECK(trig_at(0, 0));
}

TEST(ui_the_lfo_is_edits_fifth_page) {
    Strata &app = fresh();
    key(ENAGA_KEY_F8);                                // EDIT, track 1
    goto_edit_page(app, Page::lfo);
    check_layout(app, "EDIT LFO, off");

    // One click is one shape on A and one destination on D.
    app.on_encoder(0, +1);
    pump();
    CHECK_EQ(int(lfo_wave(app_engine().params(0).v[kLfoWave])), int(LfoWave::triangle));
    app.on_encoder(3, +3);
    pump();
    CHECK_EQ(lfo_dest(app_engine().params(0).v[kLfoDest]), 2);
    CHECK(!app_engine().lfo_on(0));                   // no depth yet
    app.on_encoder(2, +50);
    pump(2);
    CHECK_EQ(int(app_engine().params(0).v[kLfoDepth]), 50);
    CHECK(app_engine().lfo_on(0));
    check_layout(app, "EDIT LFO, running");

    // The widest words the page can show: a free rate, every synced length, every destination.
    for (int r = 0; r < 128; r += 3) {
        post_cmd_track_param(0, kLfoRate, uint8_t(r));
        pump();
        check_layout(app, "EDIT LFO, rate");
    }
    for (int d = 0; d <= kParams; d++) {
        post_cmd_track_param(0, kLfoDest, lfo_dest_byte(d - 1));
        pump();
        check_layout(app, "EDIT LFO, destination");
    }

    // Hold a STEP and turn C: a lock on the LFO's depth, removed by pushing C.
    key(ENAGA_KEY_F4);                                // GRID; the page stays LFO
    step_down(5);
    app.on_encoder(2, -10);
    pump();
    uint8_t value = 0;
    CHECK(pattern_get_lock(app_engine().pattern(), 0, 5, uint8_t(kLfoDepth), value));
    CHECK_EQ(int(value), 40);
    app.on_key(ENAGA_KEY_PUSH_C, true);
    app.on_key(ENAGA_KEY_PUSH_C, false);
    step_up(5);
    pump();
    CHECK(!pattern_get_lock(app_engine().pattern(), 0, 5, uint8_t(kLfoDepth), value));

    // LEARN by turning on the LFO page: the depth goes on macro A, and the knob goes back.
    post_cmd(Cmd::macro_clear, 0);
    pump();
    const int depth = int(app_engine().params(0).v[kLfoDepth]);
    shift_key(ENAGA_KEY_F7);
    CHECK_EQ(UiProbe::mode(app), int(Mode::perform));
    key(ENAGA_KEY_PUSH_A);                           // learn A: EDIT, on the LFO page still
    CHECK_EQ(UiProbe::param_page(app), int(Page::lfo));
    app.on_encoder(2, +20);
    pump();
    key(ENAGA_KEY_OK);                               // done
    pump(2);
    const MacroTarget &target = app_engine().macros().macros[0].targets[0];
    CHECK_EQ(int(target.enabled), 1);
    CHECK_EQ(int(target.param), kLfoDepth);
    CHECK_EQ(int(target.low), depth);
    CHECK_EQ(int(target.high), depth + 20);
    CHECK_EQ(int(app_engine().params(0).v[kLfoDepth]), depth);
    CHECK_EQ(UiProbe::notice(app), "A: 1 PARAM");
    post_cmd(Cmd::macro_clear, 0);
    pump();

    // Back to SRC for the tests after this one, and the LFO off.
    post_cmd_track_param(0, kLfoDepth, 0);
    post_cmd_track_param(0, kLfoDest, 0);
    pump();
    key(ENAGA_KEY_F8);
    goto_edit_page(app, Page::src);
    key(ENAGA_KEY_F4);
}

TEST(ui_the_arp_is_edits_sixth_page_and_keys_play_it) {
    Strata &app = fresh();
    key(ENAGA_KEY_F8);                                // EDIT, track 1
    goto_edit_page(app, Page::arp);
    check_layout(app, "EDIT ARP, off");

    // One click is one zone on A, B and C: MOD UP, RAT one faster, OCT 2.
    app.on_encoder(0, +1);
    app.on_encoder(1, +1);
    app.on_encoder(2, +1);
    pump();
    const TrackParams &p = app_engine().params(0);
    CHECK_EQ(arp_mode_index(p.v[kArpFirst + 0]), int(ArpMode::up));
    CHECK_EQ(arp_rate_index(p.v[kArpFirst + 1]), 1);
    CHECK_EQ(arp_octaves(p.v[kArpFirst + 2]), 2);
    check_layout(app, "EDIT ARP, on");

    // The widest words the page can show: every mode, rate, octave count and gate.
    for (int b = 0; b < 128; b += 3) {
        for (int i = 0; i < kArpParams; i++) post_cmd_track_param(0, uint8_t(kArpFirst + i), uint8_t(b));
        pump();
        check_layout(app, "EDIT ARP, every value");
    }

    // KEYS: a pad held on a track whose arp is on starts it; the pad coming up stops it.
    post_cmd_track_param(0, uint8_t(kArpFirst + 0), 22);      // UP
    pump();
    open_keys();
    CHECK_EQ(UiProbe::mode(app), int(Mode::keys));
    app.on_pad_press(0, 100);
    pump(2);
    CHECK(app_engine().arp_running(0));
    app.on_pad_release(0);
    pump(2);
    CHECK(!app_engine().arp_running(0));

    // Off again, and back to SRC for the tests after this one.
    for (int i = 0; i < kArpParams; i++) post_cmd_track_param(0, uint8_t(kArpFirst + i), 0);
    pump();
    key(ENAGA_KEY_F8);
    goto_edit_page(app, Page::src);
    key(ENAGA_KEY_F4);
}

TEST(ui_asr_is_edits_seventh_page_and_speaks_for_the_vas_only) {
    Strata &app = fresh();
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::midi));    // the one machine with no ASR page
    pump(4);
    key(ENAGA_KEY_F8);                                // EDIT, track 1
    goto_edit_page(app, Page::asr);
    CHECK_EQ(int(Page::asr), int(Page::osc) - 1);
    check_layout(app, "EDIT ASR, a drum");
    CHECK(screen_has(app, "NOT ON THIS MACHINE"));
    CHECK(!screen_has(app, "ATK"));

    // Track 7, VA POLY in the default kit: the four names, the old envelope's values at 0.
    for (int i = 0; i < 6; i++) key(ENAGA_KEY_DOWN);
    CHECK_EQ(UiProbe::selected(app), 6);
    CHECK_EQ(int(app_engine().machine_id(6)), int(MachineId::va_poly));
    check_layout(app, "EDIT ASR, VA POLY");
    CHECK(screen_has(app, "ATK"));
    CHECK(screen_has(app, "FSU"));
    CHECK(screen_has(app, "3MS"));                    // 2.5 ms, as the VAs always had
    CHECK(screen_has(app, "60MS"));
    CHECK(screen_has(app, "SUS 0: ONE-SHOT"));

    // B is SUS: up, the note holds.
    app.on_encoder(1, +100);
    pump();
    CHECK(app_engine().params(6).v[kAsrFirst + 1] > 0);
    CHECK(screen_has(app, "HOLDS: PAD OR LEN"));

    // The widest values the page shows: every time and percentage fits.
    for (int b = 0; b < 128; b += 3) {
        for (int i = 0; i < kAsrParams; i++) post_cmd_track_param(6, uint8_t(kAsrFirst + i), uint8_t(b));
        pump();
        check_layout(app, "EDIT ASR, every value");
    }
    post_cmd_track_param(6, uint8_t(kAsrFirst + 0), 127);
    post_cmd_track_param(6, uint8_t(kAsrFirst + 2), 127);
    pump();
    CHECK(screen_has(app, "5.0S"));
    CHECK(screen_has(app, "8.0S"));

    // Back to the old envelope and SRC for the tests after this one.
    for (int i = 0; i < kAsrParams; i++) post_cmd_track_param(6, uint8_t(kAsrFirst + i), 0);
    pump();
    for (int i = 0; i < 6; i++) key(ENAGA_KEY_UP);
    goto_edit_page(app, Page::src);
    key(ENAGA_KEY_F4);
}

TEST(ui_asr_on_sample_shows_sus_and_rel_only) {
    // SAMPLE reads SUS and REL (2026-11-26); its attack is ATK on AMP, so A and D are not its own.
    Strata &app = fresh();
    key(ENAGA_KEY_F8);
    for (int i = 0; i < 7; i++) key(ENAGA_KEY_DOWN);  // track 8: SAMPLE in the default kit
    CHECK_EQ(int(app_engine().machine_id(7)), int(MachineId::sample));
    goto_edit_page(app, Page::asr);
    check_layout(app, "EDIT ASR, SAMPLE");
    CHECK(!screen_has(app, "NOT ON THIS MACHINE"));
    CHECK(screen_has(app, "SUS"));
    CHECK(screen_has(app, "REL"));
    CHECK(!screen_has(app, "ATK"));
    CHECK(!screen_has(app, "FSU"));
    CHECK(screen_has(app, "30MS"));                   // REL 0: the old declick
    CHECK(screen_has(app, "SUS 0: DEC DECIDES"));
    app.on_encoder(1, +100);
    pump();
    CHECK(app_engine().params(7).v[kAsrFirst + 1] > 0);
    CHECK(screen_has(app, "HOLDS: PAD OR LEN"));
    post_cmd_track_param(7, uint8_t(kAsrFirst + 2), 127);
    pump();
    CHECK(screen_has(app, "8.0S"));
    check_layout(app, "EDIT ASR, SAMPLE held");

    for (int i = 0; i < kAsrParams; i++) post_cmd_track_param(7, uint8_t(kAsrFirst + i), 0);
    pump();
    for (int i = 0; i < 7; i++) key(ENAGA_KEY_UP);
    goto_edit_page(app, Page::src);
    key(ENAGA_KEY_F4);
}

// The SCAN page: the ninth on a WAVE track (past the hole for the note locks), and stepped over
// on every other machine. MOD by its mode's name, SPD as the LFO's RAT, END as a frame, CRV as
// LIN or signed. Every value fits.
TEST(ui_scan_is_the_wave_pairs_ninth_page_and_names_its_modes) {
    Strata &app = fresh();
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::snare));   // a drum without TAPS
    pump(4);
    key(ENAGA_KEY_F8);                                // EDIT, track 1: a drum
    for (int i = 0; i < 2 * kEditPages; i++) {
        app.on_key(ENAGA_KEY_SELECT_RIGHT, true);
        app.on_key(ENAGA_KEY_SELECT_RIGHT, false);
        CHECK(UiProbe::param_page(app) != int(Page::scn));
        CHECK(UiProbe::param_page(app) < int(Page::osc) + 1 ||
              UiProbe::param_page(app) == int(Page::mix));
    }
    CHECK(!screen_has(app, "SCAN"));                  // no tab for a page it does not have

    post_track(Cmd::set_machine, 0, uint8_t(MachineId::wave_mono));
    pump(4);
    goto_edit_page(app, Page::src);
    bool reached = false;
    for (int i = 0; i < kEditPages && !reached; i++) {
        app.on_key(ENAGA_KEY_SELECT_RIGHT, true);
        app.on_key(ENAGA_KEY_SELECT_RIGHT, false);
        CHECK(UiProbe::param_page(app) != 8 && UiProbe::param_page(app) != 9);   // the hole
        reached = UiProbe::param_page(app) == int(Page::scn);
    }
    CHECK(reached);
    pump();
    check_layout(app, "EDIT SCAN, WAVE MONO");
    CHECK(screen_has(app, "SCAN"));
    CHECK(screen_has(app, "MOD"));
    CHECK(screen_has(app, "SPD"));
    CHECK(screen_has(app, "END"));
    CHECK(screen_has(app, "CRV"));
    CHECK(screen_has(app, "SCAN OFF: TURN MOD"));     // the kit's default: no scan

    post_cmd_track_param(0, uint8_t(kScnFirst + 0), 5);
    post_cmd_track_param(0, uint8_t(kScnFirst + 3), 64);
    pump();
    CHECK(screen_has(app, "PING"));
    CHECK(screen_has(app, "LIN"));
    CHECK(screen_has(app, "EACH NOTE: POS TO END"));
    post_cmd_track_param(0, uint8_t(kScnFirst + 0), 9);
    post_cmd_track_param(0, uint8_t(kScnFirst + 3), 127);
    pump();
    CHECK(screen_has(app, "DRFT"));
    CHECK(screen_has(app, "+63"));
    post_cmd_track_param(0, 1, 40);                   // POS
    post_cmd_track_param(0, uint8_t(kScnFirst + 2), 40);
    pump();
    CHECK(screen_has(app, "END = POS: NO TRAVEL"));
    for (int b = 0; b < 128; b++) {
        for (int i = 0; i < kScnParams; i++) post_cmd_track_param(0, uint8_t(kScnFirst + i), uint8_t(b));
        pump();
        check_layout(app, "EDIT SCAN, WAVE MONO, every value");
    }

    post_track(Cmd::set_machine, 0, uint8_t(MachineId::wave_poly));
    pump(4);
    check_layout(app, "EDIT SCAN, WAVE POLY");
    CHECK(screen_has(app, "MOD"));
}

// The MIX page: every machine's last, the mixer's WID CHO SLP DCK as parameters. Reached by the
// keys on a drum as on a synth, every value fits, and a turn there is the MIXER's setting.
TEST(ui_mix_is_every_machines_last_page_and_turns_the_mixer_settings) {
    Strata &app = fresh();
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::snare));
    pump(4);
    key(ENAGA_KEY_F8);                                // EDIT, track 1
    goto_edit_page(app, Page::src);
    bool reached = false;
    for (int i = 0; i < kEditPages && !reached; i++) {
        key(ENAGA_KEY_SELECT_LEFT);                   // one step left of SRC: the last page
        reached = UiProbe::param_page(app) == int(Page::mix);
    }
    CHECK(reached);
    pump();
    check_layout(app, "EDIT MIX, SNARE");
    CHECK(screen_has(app, "MIX"));
    CHECK(screen_has(app, "WID"));
    CHECK(screen_has(app, "CHO"));
    CHECK(screen_has(app, "SLP"));
    CHECK(screen_has(app, "ALSO ON MIXER"));
    CHECK(screen_has(app, "SOURCE: NO DCK"));         // track 1 is the duck's source

    app.on_encoder(1, +40);                           // B: CHO
    pump();
    CHECK_EQ(int(app_engine().project().kit.tracks[0].chorus), 40);
    CHECK_EQ(int(app_engine().params(0).v[kMixChorus]), 40);
    for (int b = 0; b < 128; b++) {
        for (int i = 0; i < kMixParams; i++) post_cmd_track_param(0, uint8_t(kMixFirst + i), uint8_t(b));
        pump();
        check_layout(app, "EDIT MIX, every value");
    }
    for (int i = 0; i < kMixParams; i++) post_cmd_track_param(0, uint8_t(kMixFirst + i), 0);
    post_cmd_track_param(0, uint8_t(kMixDuck), kDuckDepthDefault);
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::va_poly));
    pump(4);
    post_cmd_track_param(0, uint8_t(kMixWidth), 96);
    pump();
    CHECK(screen_has(app, "U96"));                    // unison on a POLY track
    check_layout(app, "EDIT MIX, VA POLY");
    post_cmd_track_param(0, uint8_t(kMixWidth), 0);
    pump();
}

TEST(ui_osc_is_edits_eighth_page_and_names_its_waves_and_modes) {
    Strata &app = fresh();
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::snare));   // a drum with no OSC page
    pump(4);
    key(ENAGA_KEY_F8);                                // EDIT, track 1
    goto_edit_page(app, Page::osc);
    CHECK_EQ(int(Page::osc), int(Page::scn) - 3);     // the hole's two pages between
    CHECK_EQ(int(Page::scn), kEditPages - 2);         // then MIX, the last
    check_layout(app, "EDIT OSC, a drum");
    CHECK(screen_has(app, "NOT ON THIS MACHINE"));
    CHECK(!screen_has(app, "A WAV"));                 // no knob of the VA's

    // Track 6, VA MONO in the default kit: the four names and what each value means.
    for (int i = 0; i < 5; i++) key(ENAGA_KEY_DOWN);
    CHECK_EQ(int(app_engine().machine_id(5)), int(MachineId::va_mono));
    const TrackParams original = app_engine().params(5);
    check_layout(app, "EDIT OSC, VA MONO");
    CHECK(screen_has(app, "WAV"));
    CHECK(screen_has(app, "OS2"));
    CHECK(screen_has(app, "SUB"));
    CHECK(screen_has(app, "DRV"));
    post_cmd_track_param(5, uint8_t(kOscFirst + 0), 0);
    post_cmd_track_param(5, uint8_t(kOscFirst + 1), 0);
    pump();
    CHECK(screen_has(app, "SAW"));
    CHECK(screen_has(app, "OFF"));
    post_cmd_track_param(5, uint8_t(kOscFirst + 0), 32);    // the square
    post_cmd_track_param(5, uint8_t(kOscFirst + 1), 30);    // a detune: D14
    pump();
    CHECK(screen_has(app, "SQR"));
    CHECK(screen_has(app, "D14"));
    post_cmd_track_param(5, uint8_t(kOscFirst + 0), 127);   // the thinnest pulse
    post_cmd_track_param(5, uint8_t(kOscFirst + 1), 127);   // sync two octaves up
    pump();
    CHECK(screen_has(app, "P8"));
    CHECK(screen_has(app, "S+24"));

    // Every value of every knob fits.
    for (int b = 0; b < 128; b++) {
        for (int i = 0; i < kOscParams; i++) post_cmd_track_param(5, uint8_t(kOscFirst + i), uint8_t(b));
        pump();
        check_layout(app, "EDIT OSC, every value");
    }

    // The factory bass's page again, and SRC for the tests after this one.
    for (int i = 0; i < kOscParams; i++) {
        post_cmd_track_param(5, uint8_t(kOscFirst + i), original.v[kOscFirst + i]);
    }
    pump();
    for (int i = 0; i < 5; i++) key(ENAGA_KEY_UP);
    goto_edit_page(app, Page::src);
    key(ENAGA_KEY_F4);
}

TEST(ui_arrows_in_edit_keys_perform_machine_and_resample) {
    Strata &app = fresh();

    key(ENAGA_KEY_F8);                             // EDIT: sideways is the parameter page
    const int param_page = UiProbe::param_page(app);
    key(ENAGA_KEY_RIGHT);
    CHECK_EQ(UiProbe::param_page(app), (param_page + 1) % kEditPages);
    key(ENAGA_KEY_LEFT);
    CHECK_EQ(UiProbe::param_page(app), param_page);
    key(ENAGA_KEY_DOWN);                           // and the rows are the tracks
    CHECK_EQ(UiProbe::selected(app), 1);
    key(ENAGA_KEY_UP);

    open_keys();                                   // KEYS: sideways is the octave
    const int octave = UiProbe::keys_octave(app);
    key(ENAGA_KEY_RIGHT);
    CHECK_EQ(UiProbe::keys_octave(app), octave + 1);
    key(ENAGA_KEY_LEFT);
    CHECK_EQ(UiProbe::keys_octave(app), octave);

    shift_key(ENAGA_KEY_F7);                       // PERFORM: sideways is the macro
    const int macro = UiProbe::macro_selected(app);
    key(ENAGA_KEY_RIGHT);
    CHECK_EQ(UiProbe::macro_selected(app), (macro + 1) % kMacros);
    key(ENAGA_KEY_LEFT);
    CHECK_EQ(UiProbe::macro_selected(app), macro);

    shift_key(ENAGA_KEY_F8);                       // MACHINE: the rows are the machines
    const int machine = int(app_engine().machine_id(0));
    key(ENAGA_KEY_DOWN);
    pump(4);
    CHECK_EQ(int(app_engine().machine_id(0)), (machine + 1) % int(MachineId::count));
    key(ENAGA_KEY_UP);
    pump(4);
    CHECK_EQ(int(app_engine().machine_id(0)), machine);
    // Sideways is the next column of the machine grid, three down, and never the track:
    // Roland turned RIGHT for the next machine and changed track 7 (2026-11-23).
    key(ENAGA_KEY_RIGHT);
    pump(4);
    CHECK_EQ(int(app_engine().machine_id(0)), (machine + 3) % int(MachineId::count));
    CHECK_EQ(UiProbe::selected(app), 0);
    key(ENAGA_KEY_LEFT);
    pump(4);
    CHECK_EQ(int(app_engine().machine_id(0)), machine);
    // The track is the screen keys', and says so.
    key(ENAGA_KEY_SELECT_RIGHT);
    CHECK_EQ(UiProbe::selected(app), 1);
    CHECK_EQ(UiProbe::notice(app), "TRACK 2");
    key(ENAGA_KEY_SELECT_LEFT);
    CHECK_EQ(UiProbe::selected(app), 0);

    shift_key(ENAGA_KEY_F2);                       // RESAMPLE: rows are the length, sideways
    const int bars = UiProbe::take_bars_index(app);   // where the take goes
    const int where = UiProbe::resample_track(app);
    key(ENAGA_KEY_DOWN);
    CHECK(UiProbe::take_bars_index(app) != bars);
    key(ENAGA_KEY_UP);
    CHECK_EQ(UiProbe::take_bars_index(app), bars);
    key(ENAGA_KEY_RIGHT);
    CHECK(UiProbe::resample_track(app) != where);
    key(ENAGA_KEY_LEFT);
    CHECK_EQ(UiProbe::resample_track(app), where);
    key(ENAGA_KEY_F4);
}

TEST(ui_arrows_in_project_move_a_slot_cursor_and_ok_queues_it) {
    Strata &app = fresh();
    key(ENAGA_KEY_F3);
    for (int i = 0; i < 20; i++) key(ENAGA_KEY_LEFT);   // to slot 1; it stops, never wraps
    CHECK_EQ(UiProbe::slot_cursor(app), 0);
    key(ENAGA_KEY_UP);
    CHECK_EQ(UiProbe::slot_cursor(app), 0);

    key(ENAGA_KEY_RIGHT);
    key(ENAGA_KEY_DOWN);                           // a row is four slots
    CHECK_EQ(UiProbe::slot_cursor(app), 5);

    // OK queues the slot under the cursor. Stopped, the change lands at once.
    key(ENAGA_KEY_OK);
    pump(4);
    CHECK_EQ(int(app_engine().status().live_slot.load(std::memory_order_relaxed)), 5);
    CHECK(app_storage().busy_text() == nullptr);   // and OK did not start a save

    // A STEP key queues too, and the cursor follows it.
    key(ENAGA_KEY_STEP1);
    pump(4);
    CHECK_EQ(UiProbe::slot_cursor(app), 0);
    CHECK_EQ(int(app_engine().status().live_slot.load(std::memory_order_relaxed)), 0);

    // On the SETUP page CLR goes back, and the arrows leave the cursor alone.
    setup_page(app, true);
    key(ENAGA_KEY_RIGHT);
    CHECK_EQ(UiProbe::slot_cursor(app), 0);
    key(ENAGA_KEY_CLR);
    CHECK(!UiProbe::project_setup(app));
    key(ENAGA_KEY_F4);
}

TEST(ui_func_home_opens_the_menu_and_ok_saves) {
    // docs/CONTROLS.md: FUNC + HOME (printed "system") is the FUNC menu, and its cursor starts on
    // SAVE, so FUNC + HOME, OK is a save -- two presses, as the old FUNC + PROJECT twice was.
    Strata &app = fresh();
    key(ENAGA_KEY_F7);                              // from MIXER, to see it come back there
    shift_key(ENAGA_KEY_F4);
    CHECK_EQ(UiProbe::mode(app), int(Mode::menu));
    CHECK_EQ(UiProbe::menu_cursor(app), int(kMenuSave));
    pump(4);
    CHECK(app_storage().busy_text() == nullptr);   // opening it is not a save

    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "SAVING");
    CHECK_EQ(UiProbe::mode(app), int(Mode::mixer)); // back where it opened
    CHECK(pump_until_idle());
    CHECK(app_storage().last_error() == nullptr);
    CHECK(!app_storage().dirty());

    // FUNC + PROJECT is the sample browser now ("pool"), and saves nothing.
    shift_key(ENAGA_KEY_F3);
    CHECK_EQ(UiProbe::mode(app), int(Mode::samples));
    pump_until_idle();                              // let its listing finish before the next test
    key(ENAGA_KEY_F4);
}

// --- the kit browser (FUNC+EDIT twice) -------------------------------------------------------

TEST(ui_f1_edit_twice_opens_the_kit_browser_and_clr_goes_back) {
    Strata &app = fresh();
    shift_key(ENAGA_KEY_F8);
    CHECK_EQ(UiProbe::mode(app), int(Mode::machine));
    shift_key(ENAGA_KEY_F8);
    CHECK_EQ(UiProbe::mode(app), int(Mode::kit));
    CHECK_EQ(UiProbe::notice(app), "KITS");
    // Opening it reads the card, so the slots say what is in them.
    CHECK(pump_until_idle());
    CHECK_EQ(int(app_storage().kit_slot(0).state), int(Storage::SlotState::empty));

    shift_key(ENAGA_KEY_F8);                       // and again: back to the machines
    CHECK_EQ(UiProbe::mode(app), int(Mode::machine));
    shift_key(ENAGA_KEY_F8);
    CHECK_EQ(UiProbe::mode(app), int(Mode::kit));
    key(ENAGA_KEY_CLR);                            // CLR goes back, as on every Enaga list
    CHECK_EQ(UiProbe::mode(app), int(Mode::machine));

    // From anywhere else, F1 + EDIT is still the machine select first.
    key(ENAGA_KEY_F4);
    shift_key(ENAGA_KEY_F8);
    CHECK_EQ(UiProbe::mode(app), int(Mode::machine));
    key(ENAGA_KEY_F4);
}

TEST(ui_the_kit_cursor_follows_the_arrows_the_step_keys_and_encoder_a) {
    Strata &app = fresh();
    shift_key(ENAGA_KEY_F8);
    shift_key(ENAGA_KEY_F8);
    key(ENAGA_KEY_STEP1);                          // the cursor is remembered between visits
    CHECK_EQ(UiProbe::kit_cursor(app), 0);
    key(ENAGA_KEY_UP);                             // stops at the top rather than wrapping
    CHECK_EQ(UiProbe::kit_cursor(app), 0);
    key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_DOWN);
    CHECK_EQ(UiProbe::kit_cursor(app), 2);
    key(ENAGA_KEY_RIGHT);                          // the page of eight
    CHECK_EQ(UiProbe::kit_cursor(app), 10);
    key(ENAGA_KEY_RIGHT);                          // the third page: the song kits
    CHECK_EQ(UiProbe::kit_cursor(app), 18);
    CHECK(screen_has(app, "SONG KITS"));
    key(ENAGA_KEY_RIGHT);
    CHECK_EQ(UiProbe::kit_cursor(app), 23);        // K8, the last
    key(ENAGA_KEY_LEFT);
    CHECK_EQ(UiProbe::kit_cursor(app), 15);
    key(ENAGA_KEY_SELECT_RIGHT);                   // the selection keys flip the page too
    CHECK_EQ(UiProbe::kit_cursor(app), 23);
    app.on_encoder(0, -3);
    CHECK_EQ(UiProbe::kit_cursor(app), 20);
    key(ENAGA_KEY_STEP1 + 4);                      // on the song page, STEP 5 is K5
    CHECK_EQ(UiProbe::kit_cursor(app), Storage::kSongKitFirst + 4);
    key(ENAGA_KEY_STEP1 + 12);                     // and 9-16 the library's
    CHECK_EQ(UiProbe::kit_cursor(app), 12);
    key(ENAGA_KEY_STEP1 + 4);                      // a STEP key is that slot, and loads nothing
    CHECK_EQ(UiProbe::kit_cursor(app), 4);
    CHECK_EQ(int(UiProbe::mode(app)), int(Mode::kit));

    // B to D have nothing to set here and must not reach the sound behind the screen.
    const uint8_t before = app_engine().params(UiProbe::selected(app)).v[1];
    app.on_encoder(1, +5);
    pump(2);
    CHECK_EQ(int(app_engine().params(UiProbe::selected(app)).v[1]), int(before));
    key(ENAGA_KEY_F4);
}

TEST(ui_a_song_kit_is_stored_into_the_projects_folder_once_it_has_one) {
    Strata &app = fresh();
    app_storage().request_new(true);                // a project never saved: no folder yet
    CHECK(pump_until_idle());
    shift_key(ENAGA_KEY_F8);
    shift_key(ENAGA_KEY_F8);
    CHECK(pump_until_idle());
    key(ENAGA_KEY_RIGHT);
    key(ENAGA_KEY_RIGHT);
    key(ENAGA_KEY_STEP1 + 1);                       // K2
    CHECK_EQ(UiProbe::kit_cursor(app), Storage::kSongKitFirst + 1);
    for (int i = 0; i < 400 && app_storage().kit_slot(Storage::kSongKitFirst + 1).state ==
                                   Storage::SlotState::unknown; i++) {
        pump();
    }
    check_layout(app, "KIT, the song kits of a project never saved");
    shift_key(ENAGA_KEY_DOWN);
    CHECK_EQ(UiProbe::notice(app), "SAVE PROJECT FIRST");
    app_storage().request_save();
    CHECK(pump_until_idle());
    for (int i = 0; i < 400 && !app_storage().song_kits_ready(); i++) pump();
    shift_key(ENAGA_KEY_DOWN);
    CHECK_EQ(UiProbe::notice(app), "SAVING KIT");
    for (int i = 0; i < 4000 && app_storage().kit_slot(Storage::kSongKitFirst + 1).state !=
                                    Storage::SlotState::used; i++) {
        pump();
    }
    CHECK_EQ(int(app_storage().kit_slot(Storage::kSongKitFirst + 1).state),
             int(Storage::SlotState::used));
    char path[96];
    std::snprintf(path, sizeof path, "/ENAGA/DATA/STRATA/PROJECTS/%s/KIT_2.BIN",
                  app_storage().project_name());
    CHECK(FakeHost::the().has_file(path));
    check_layout(app, "KIT, a stored song kit");
    key(ENAGA_KEY_F4);
}

TEST(ui_a_kit_is_saved_with_f1_down_and_recalled_with_ok_twice) {
    Strata &app = fresh();
    shift_key(ENAGA_KEY_F8);
    shift_key(ENAGA_KEY_F8);
    CHECK(pump_until_idle());
    key(ENAGA_KEY_STEP1 + 1);                      // slot 2

    // A sound to keep: track 1's first knob.
    post_cmd(Cmd::set_param, 0, 90);               // a = param 0 on track 0, b = value
    pump(2);
    CHECK_EQ(int(app_engine().params(0).v[0]), 90);

    // Into an empty slot at once.
    shift_key(ENAGA_KEY_DOWN);
    CHECK_EQ(UiProbe::notice(app), "SAVING KIT");
    // The save waits for an idle loader -- fresh() re-offers the samples -- and an empty ring.
    for (int i = 0; i < 4000 && app_storage().kit_slot(1).state != Storage::SlotState::used; i++) {
        pump();
    }
    CHECK_EQ(int(app_storage().kit_slot(1).state), int(Storage::SlotState::used));
    CHECK(FakeHost::the().has_file("/ENAGA/DATA/STRATA/KITS/KIT_02.BIN"));

    // Over a kit, only on the second press.
    shift_key(ENAGA_KEY_DOWN);
    CHECK_EQ(UiProbe::notice(app), "DOWN AGAIN: REPLACE");

    post_cmd(Cmd::set_param, 0, 11);
    pump(2);
    CHECK_EQ(int(app_engine().params(0).v[0]), 11);

    // OK once arms; OK again within the window recalls.
    pump(2100);                                    // the overwrite arm lapses
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "OK AGAIN: LOAD");
    pump(6);
    CHECK_EQ(int(app_engine().params(0).v[0]), 11);            // once is not a recall
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "LOADING KIT");
    for (int i = 0; i < 4000 && app_engine().params(0).v[0] != 90; i++) pump();
    CHECK_EQ(int(app_engine().params(0).v[0]), 90);

    // An arm is for one slot: moving the cursor drops it.
    key(ENAGA_KEY_OK);
    key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_UP);
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "OK AGAIN: LOAD");

    // An empty slot says so and loads nothing.
    key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "EMPTY SLOT");

    // F1 + OK and F1 + CLR stay redo and undo.
    shift_key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "REDO");
    shift_key(ENAGA_KEY_CLR);
    CHECK_EQ(UiProbe::notice(app), "UNDO");
    CHECK_EQ(int(UiProbe::mode(app)), int(Mode::kit));
    key(ENAGA_KEY_F4);
}

// --- the sample browser ------------------------------------------------------

namespace {

// A short 48 kHz mono WAV on the fake card: a header and `frames` of a loud square.
void card_wav(const char *path, uint32_t frames = 480) {
    static uint8_t bytes[44 + 2 * 4800];
    if (frames > 4800) frames = 4800;
    enaga::wav::Format format;
    format.channels = 1;
    format.rate = 48000;
    format.bits = 16;
    enaga::wav::header(bytes, format, frames * 2u);
    for (uint32_t f = 0; f < frames; f++) {
        const int16_t v = (f / 16u) % 2u == 0u ? 9000 : -9000;
        bytes[44 + 2 * f] = uint8_t(uint16_t(v) & 0xFFu);
        bytes[45 + 2 * f] = uint8_t(uint16_t(v) >> 8);
    }
    FakeHost::the().write_file(path, bytes, 44u + frames * 2u);
}

// A card with something in each place the browser shows.
void seed_sample_card() {
    enaga::files::make_folder("/SAMPLES");
    enaga::files::make_folder("/SAMPLES/KICKS");
    enaga::files::make_folder("/RECORD");
    card_wav("/SAMPLES/b loop.wav");
    card_wav("/SAMPLES/A_HIT.WAV");
    card_wav("/SAMPLES/KICKS/K1.WAV", 960);
    card_wav("/RECORD/STRATA_1.WAV");
    const char text[] = "not audio";
    FakeHost::the().write_file("/SAMPLES/README.TXT", text, sizeof text);
    FakeHost::the().write_file("/SAMPLES/._A_HIT.WAV", text, sizeof text);
}

// Track 1 as a SAMPLE track, on its EDIT page.
void sample_track_in_edit() {
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::sample));
    pump(4);
    key(ENAGA_KEY_F4);
    key(ENAGA_KEY_F8);
}

}  // namespace

TEST(ui_samples_ok_on_a_sample_track_opens_the_browser_in_samples) {
    Strata &app = fresh();
    seed_sample_card();
    sample_track_in_edit();
    CHECK_EQ(UiProbe::mode(app), int(Mode::edit));
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::mode(app), int(Mode::samples));
    pump(4);
    const SampleList &list = app_storage().browse_list();
    CHECK(std::strcmp(list.folder(), "/SAMPLES") == 0);
    // KICKS first (a folder), then the two WAVs by name; the text file and the macOS fork are
    // not offered.
    CHECK_EQ(list.count(), 3);
    CHECK(std::strcmp(list.name(0), "KICKS") == 0);
    CHECK(std::strcmp(list.name(1), "A_HIT.WAV") == 0);
    CHECK(std::strcmp(list.name(2), "b loop.wav") == 0);
    key(ENAGA_KEY_F4);
}

TEST(ui_samples_ok_does_nothing_on_a_track_that_plays_no_file) {
    Strata &app = fresh();
    // MID: no file and no factory sounds (a drum or a VA would open SOUNDS instead).
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::midi));
    pump(4);
    key(ENAGA_KEY_F8);
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::mode(app), int(Mode::edit));
    // And MACHINE's OK opens it once the machine is a sampler: the natural order of the two.
    shift_key(ENAGA_KEY_F8);
    CHECK_EQ(UiProbe::mode(app), int(Mode::machine));
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::mode(app), int(Mode::machine));
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::grain));
    pump(4);
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::mode(app), int(Mode::samples));
    key(ENAGA_KEY_CLR);                            // SAMPLES -> the root
    pump(2);
    key(ENAGA_KEY_CLR);                            // the root -> back where it came from
    CHECK_EQ(UiProbe::mode(app), int(Mode::machine));
    post_track(Cmd::set_machine, 0, 0);
    pump(4);
    key(ENAGA_KEY_F4);
}

TEST(ui_samples_a_reread_that_shortens_the_list_keeps_the_cursor_on_it) {
    // FUNC+UP reads the folder again and keeps the cursor where it was; a list that came back
    // shorter left it past the end: "N/count" with N over count, an empty page, and OK saying
    // PATH TOO LONG.
    Strata &app = fresh();
    seed_sample_card();
    sample_track_in_edit();
    key(ENAGA_KEY_OK);
    pump(4);
    for (int i = 0; i < 10; i++) key(ENAGA_KEY_DOWN);
    const int last = UiProbe::sample_cursor(app);
    CHECK(last >= 2);
    CHECK(FakeHost::the().remove_file("/SAMPLES/A_HIT.WAV"));
    CHECK(FakeHost::the().remove_file("/SAMPLES/b loop.wav"));
    shift_key(ENAGA_KEY_UP);
    pump(6);
    const int count = app_storage().browse_list().count();
    CHECK(count >= 1);
    CHECK(count < last + 1);
    check_layout(app, "SAMPLES, a shorter list read again");    // the frame settles the cursor
    CHECK_EQ(UiProbe::sample_cursor(app), count - 1);
    key(ENAGA_KEY_CLR);
    pump(2);
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

TEST(ui_samples_ok_loads_the_file_into_the_track_while_playing) {
    Strata &app = fresh();
    seed_sample_card();
    sample_track_in_edit();
    key(ENAGA_KEY_F5);                             // playing: the load happens under it
    key(ENAGA_KEY_OK);
    pump(4);
    key(ENAGA_KEY_DOWN);                           // A_HIT.WAV
    CHECK_EQ(UiProbe::sample_cursor(app), 1);
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "LOADING");
    CHECK_EQ(UiProbe::mode(app), int(Mode::samples));      // stays, for the next try
    CHECK(std::strcmp(app_engine().project().kit.tracks[0].sample, "/SAMPLES/A_HIT.WAV") == 0);
    CHECK(app_storage().dirty());
    for (int i = 0; i < 4000 && app_storage().samples().slot(0).state != SampleState::ready; i++) {
        pump();
    }
    CHECK_EQ(int(app_storage().samples().slot(0).state), int(SampleState::ready));
    CHECK_EQ(int(app_storage().samples().slot(0).frames), 480);

    // Into a folder and a second file: the newer pick replaces the first.
    key(ENAGA_KEY_UP);                             // KICKS
    key(ENAGA_KEY_OK);
    pump(4);
    CHECK(std::strcmp(app_storage().browse_list().folder(), "/SAMPLES/KICKS") == 0);
    key(ENAGA_KEY_OK);
    for (int i = 0; i < 4000 && app_storage().samples().slot(0).frames != 960; i++) pump();
    CHECK(std::strcmp(app_engine().project().kit.tracks[0].sample, "/SAMPLES/KICKS/K1.WAV") == 0);
    CHECK_EQ(int(app_storage().samples().slot(0).frames), 960);
    key(ENAGA_KEY_F6);
    key(ENAGA_KEY_F6);
    key(ENAGA_KEY_F4);
}

// Push A in SAMPLES hears the file under the cursor without loading it (dsp/audition.hpp).
TEST(ui_samples_push_a_hears_the_file_without_loading_it) {
    Strata &app = fresh();
    seed_sample_card();
    card_wav("/SAMPLES/A_HIT.WAV", 4800);          // 100 ms each, long enough to catch playing
    card_wav("/SAMPLES/b loop.wav", 4800);
    sample_track_in_edit();
    key(ENAGA_KEY_OK);
    pump(4);
    key(ENAGA_KEY_DOWN);                           // A_HIT.WAV
    key(ENAGA_KEY_PUSH_A);
    CHECK_EQ(UiProbe::notice(app), "HEARING");
    CHECK(app_storage().auditioning());
    CHECK(std::strcmp(app_storage().audition_path(), "/SAMPLES/A_HIT.WAV") == 0);
    for (int i = 0; i < 100 && !app_engine().audition_attached(); i++) pump();
    CHECK(app_engine().audition_attached());
    CHECK(pump(4) > 0.1f);                         // heard
    // ...and only heard: the track has no file, the kit is as it was.
    CHECK_EQ(app_engine().project().kit.tracks[0].sample[0], '\0');
    CHECK_EQ(UiProbe::mode(app), int(Mode::samples));

    // While one is heard, the cursor hears the next.
    key(ENAGA_KEY_DOWN);                           // b loop.wav
    CHECK(std::strcmp(app_storage().audition_path(), "/SAMPLES/b loop.wav") == 0);
    for (int i = 0; i < 100 && !(app_storage().audition_sounding() &&
                                 std::strcmp(app_storage().audition_path(), "/SAMPLES/b loop.wav") == 0);
         i++) {
        pump();
    }
    CHECK(app_storage().audition_sounding());

    // Push A again stops it.
    key(ENAGA_KEY_PUSH_A);
    CHECK_EQ(UiProbe::notice(app), "STOPPED");
    for (int i = 0; i < 20 && app_storage().auditioning(); i++) pump();
    CHECK(!app_storage().auditioning());
    CHECK_EQ(FakeHost::the().streams_open(), 0);

    // A folder has nothing to hear, and the cursor landing on one stops what plays.
    key(ENAGA_KEY_UP);
    key(ENAGA_KEY_UP);                             // KICKS
    key(ENAGA_KEY_PUSH_A);
    CHECK_EQ(UiProbe::notice(app), "A HEARS FILES");
    CHECK(!app_storage().auditioning());
    key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_PUSH_A);                         // A_HIT.WAV again
    CHECK(app_storage().auditioning());
    key(ENAGA_KEY_UP);                             // onto KICKS: stops
    for (int i = 0; i < 20 && app_storage().auditioning(); i++) pump();
    CHECK(!app_storage().auditioning());

    // OK loads, and the audition makes way for it.
    key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_PUSH_A);
    for (int i = 0; i < 100 && !app_storage().audition_sounding(); i++) pump();
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "LOADING");
    for (int i = 0; i < 20 && app_storage().auditioning(); i++) pump();
    CHECK(!app_storage().auditioning());
    CHECK(std::strcmp(app_engine().project().kit.tracks[0].sample, "/SAMPLES/A_HIT.WAV") == 0);

    // Leaving SAMPLES stops it too.
    key(ENAGA_KEY_PUSH_A);
    CHECK(app_storage().auditioning());
    key(ENAGA_KEY_F4);
    CHECK(UiProbe::mode(app) != int(Mode::samples));
    for (int i = 0; i < 20 && app_storage().auditioning(); i++) pump();
    CHECK(!app_storage().auditioning());
    pump_until_idle();
}

// With the transport running, the audition would go out to the room with the beat (there is
// no cue output), so push A takes a second push within kSaveArmMs.
TEST(ui_samples_push_a_while_playing_takes_a_second_push) {
    Strata &app = fresh();
    seed_sample_card();
    card_wav("/SAMPLES/A_HIT.WAV", 4800);
    card_wav("/SAMPLES/b loop.wav", 4800);
    sample_track_in_edit();
    key(ENAGA_KEY_F5);                             // PLAY
    CHECK(enaga::clock::running());
    key(ENAGA_KEY_OK);
    pump(4);
    key(ENAGA_KEY_DOWN);                           // A_HIT.WAV

    // One push: nothing heard, a toast says how.
    key(ENAGA_KEY_PUSH_A);
    CHECK_EQ(UiProbe::notice(app), "A AGAIN: HEAR");
    CHECK(!app_storage().auditioning());
    pump(8);
    CHECK(!app_storage().auditioning());
    CHECK_EQ(FakeHost::the().streams_open(), 0);

    // Too late: the second push only arms again.
    g_ms += 2500;
    pump();                                        // the app reads the time in update()
    key(ENAGA_KEY_PUSH_A);
    CHECK_EQ(UiProbe::notice(app), "A AGAIN: HEAR");
    CHECK(!app_storage().auditioning());

    // Moving away and back lets the first push go.
    key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_UP);
    key(ENAGA_KEY_PUSH_A);
    CHECK_EQ(UiProbe::notice(app), "A AGAIN: HEAR");
    CHECK(!app_storage().auditioning());

    // In time, on the same file: heard.
    key(ENAGA_KEY_PUSH_A);
    CHECK_EQ(UiProbe::notice(app), "HEARING");
    CHECK(app_storage().auditioning());
    CHECK(std::strcmp(app_storage().audition_path(), "/SAMPLES/A_HIT.WAV") == 0);

    // Once heard, the cursor still hears the next without asking again, and one push stops it.
    key(ENAGA_KEY_DOWN);
    CHECK(app_storage().auditioning());
    CHECK(std::strcmp(app_storage().audition_path(), "/SAMPLES/b loop.wav") == 0);
    key(ENAGA_KEY_PUSH_A);
    CHECK_EQ(UiProbe::notice(app), "STOPPED");
    for (int i = 0; i < 20 && app_storage().auditioning(); i++) pump();
    CHECK(!app_storage().auditioning());

    // Stopped transport: one push, as before.
    key(ENAGA_KEY_F6);                             // STOP
    key(ENAGA_KEY_F6);
    CHECK(!enaga::clock::running());
    key(ENAGA_KEY_PUSH_A);
    CHECK_EQ(UiProbe::notice(app), "HEARING");
    CHECK(app_storage().auditioning());
    key(ENAGA_KEY_F4);
    pump_until_idle();
}

// A file that cannot be heard says why, and the screen shows what is heard.
TEST(ui_samples_push_a_says_why_a_file_cannot_be_heard) {
    Strata &app = fresh();
    seed_sample_card();
    const char junk[] = "RIFF....WAVEnot really";
    FakeHost::the().write_file("/SAMPLES/A_HIT.WAV", junk, sizeof junk);
    sample_track_in_edit();
    key(ENAGA_KEY_OK);
    pump(4);
    key(ENAGA_KEY_DOWN);                           // A_HIT.WAV
    key(ENAGA_KEY_PUSH_A);
    for (int i = 0; i < 20 && app_storage().auditioning(); i++) pump();
    CHECK(!app_storage().auditioning());
    CHECK_EQ(UiProbe::notice(app), "NOT A WAV");
    key(ENAGA_KEY_F4);
}

namespace {

void set_param_now(int track, uint8_t slot, uint8_t value) {
    Command command;
    command.cmd = Cmd::set_param;
    command.track = uint8_t(track);
    command.a = slot;
    command.b = value;
    app_engine().commands().post(command);
}

}  // namespace

TEST(ui_samples_a_picked_file_plays_whole_from_its_start) {
    // Roland, 2026-11-23: a new sample "starts at a random position" and "DEC cuts it". The
    // knobs it inherited were the reason: STA half way in, SLC picking a slice by note, DEC
    // fading it out. A pick sets STA, LEN, SLC and DEC so the file plays whole from frame 0, and
    // leaves PIT, ATK, PLY and LVL as they were.
    fresh();
    seed_sample_card();
    sample_track_in_edit();
    set_param_now(0, 0, 70);       // PIT
    set_param_now(0, 1, 64);       // STA: half way in
    set_param_now(0, 2, 30);       // LEN
    set_param_now(0, 3, 60);       // SLC: eight slices
    set_param_now(0, 8, 5);        // ATK
    set_param_now(0, 9, 40);       // DEC: short
    set_param_now(0, 10, 40);      // PLY: forward loop
    set_param_now(0, 11, 90);      // LVL
    pump(4);
    key(ENAGA_KEY_OK);
    pump(4);
    key(ENAGA_KEY_DOWN);           // A_HIT.WAV
    key(ENAGA_KEY_OK);
    pump(4);

    const TrackParams &p = app_engine().params(0);
    CHECK_EQ(int(p.get(1)), 0);
    CHECK_EQ(int(p.get(2)), 127);
    CHECK_EQ(int(p.get(3)), 0);
    CHECK_EQ(int(p.get(9)), 127);
    CHECK_EQ(int(p.get(0)), 70);
    CHECK_EQ(int(p.get(8)), 5);
    CHECK_EQ(int(p.get(10)), 40);
    CHECK_EQ(int(p.get(11)), 90);
    CHECK(app_storage().dirty());

    // And the swap still lands with them. The Sampler reads the knobs at its next prepare,
    // which every trig does (Engine::fire), so the window is not checked here.
    for (int i = 0; i < 4000 && app_storage().samples().slot(0).state != SampleState::ready; i++) {
        pump();
    }
    CHECK_EQ(int(app_storage().samples().slot(0).state), int(SampleState::ready));
    key(ENAGA_KEY_F6);
    key(ENAGA_KEY_F6);
    key(ENAGA_KEY_F4);
}

TEST(ui_samples_the_pick_resets_name_samples_own_knobs) {
    // core/project.hpp holds slot numbers because core/ cannot see dsp/; this pins them to the
    // names the Sampler gives those slots, so a moved knob fails here and not on the unit.
    Sampler sampler;
    const char *const want[kSamplePickResetCount] = {"STA", "LEN", "SLC", "DEC"};
    for (int i = 0; i < kSamplePickResetCount; i++) {
        CHECK(std::strcmp(sampler.param_name(kSamplePickResets[i].slot), want[i]) == 0);
    }
}

TEST(ui_samples_a_pick_on_grain_leaves_its_knobs_alone) {
    // GRAIN's SRC and AMP slots are POS SIZ DEN SPR and PIT SHP DEC LVL: the SAMPLE reset would
    // move its grain size and density, so it is for SAMPLE only.
    fresh();
    seed_sample_card();
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::grain));
    pump(4);
    key(ENAGA_KEY_F4);
    key(ENAGA_KEY_F8);
    set_param_now(0, 1, 64);
    set_param_now(0, 2, 30);
    set_param_now(0, 3, 60);
    set_param_now(0, 9, 40);
    pump(4);
    shift_key(ENAGA_KEY_F8);                       // MACHINE: on GRAIN, OK in EDIT is SOUNDS
    key(ENAGA_KEY_OK);
    pump(4);
    key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_OK);
    pump(4);
    CHECK(std::strcmp(app_engine().project().kit.tracks[0].sample, "/SAMPLES/A_HIT.WAV") == 0);
    const TrackParams &p = app_engine().params(0);
    CHECK_EQ(int(p.get(1)), 64);
    CHECK_EQ(int(p.get(2)), 30);
    CHECK_EQ(int(p.get(3)), 60);
    CHECK_EQ(int(p.get(9)), 40);
    key(ENAGA_KEY_F6);
    key(ENAGA_KEY_F6);
    key(ENAGA_KEY_F4);
}

TEST(ui_samples_clr_climbs_to_the_root_and_reaches_record) {
    Strata &app = fresh();
    seed_sample_card();
    sample_track_in_edit();
    key(ENAGA_KEY_OK);
    pump(4);
    key(ENAGA_KEY_OK);                             // into KICKS
    pump(4);
    CHECK(std::strcmp(app_storage().browse_list().folder(), "/SAMPLES/KICKS") == 0);
    key(ENAGA_KEY_CLR);                            // back up: the cursor lands on KICKS
    pump(4);
    CHECK(std::strcmp(app_storage().browse_list().folder(), "/SAMPLES") == 0);
    {
        enaga::Canvas canvas(g_pixels);
        app.draw(canvas);
    }
    CHECK_EQ(UiProbe::sample_cursor(app), 0);
    key(ENAGA_KEY_CLR);                            // the root: SAMPLES, RECORD
    pump(2);
    const SampleList &list = app_storage().browse_list();
    CHECK(list.at_root());
    CHECK_EQ(list.count(), 2);
    key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_OK);                             // RECORD
    pump(4);
    CHECK(std::strcmp(list.folder(), "/RECORD") == 0);
    CHECK_EQ(list.count(), 1);
    CHECK(std::strcmp(list.name(0), "STRATA_1.WAV") == 0);
    key(ENAGA_KEY_CLR);
    pump(2);
    key(ENAGA_KEY_CLR);
    CHECK_EQ(UiProbe::mode(app), int(Mode::edit));
    key(ENAGA_KEY_F4);
}

TEST(ui_samples_reopens_on_the_file_the_track_plays) {
    Strata &app = fresh();
    seed_sample_card();
    sample_track_in_edit();
    key(ENAGA_KEY_OK);
    pump(4);
    key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_DOWN);                           // b loop.wav
    key(ENAGA_KEY_OK);
    pump(20);
    key(ENAGA_KEY_CLR);
    pump(2);
    key(ENAGA_KEY_CLR);
    CHECK_EQ(UiProbe::mode(app), int(Mode::edit));
    key(ENAGA_KEY_OK);                             // again: straight to /SAMPLES, on that file
    pump(4);
    enaga::Canvas canvas(g_pixels);
    app.draw(canvas);
    CHECK_EQ(UiProbe::sample_cursor(app), 2);
    key(ENAGA_KEY_F4);
}

TEST(ui_samples_reach_the_smpltrek_pool_and_projects) {
    // A card laid out by the stock SmplTrek firmware, with no /SAMPLES: its manual puts samples
    // in SmplTrek/Pool/Audio and each project's in SmplTrek/Project/<name>/Audio.
    Strata &app = fresh();
    // Seeded as a PC would lay it out: outside the app's write areas, so past the fake's write
    // rule (seed_folder), and it lists only the folders made, as FatFs has them.
    const char *const folders[] = {"/SmplTrek", "/SmplTrek/Pool", "/SmplTrek/Pool/Audio",
                                   "/SmplTrek/Preset", "/SmplTrek/Project",
                                   "/SmplTrek/Project/SONG1", "/SmplTrek/Project/SONG1/Audio",
                                   "/RECORD"};
    for (const char *f : folders) FakeHost::the().seed_folder(f);
    card_wav("/SmplTrek/Pool/Audio/Kick 01.wav");
    card_wav("/SmplTrek/Pool/Audio/Snare.wav", 960);
    card_wav("/SmplTrek/Project/SONG1/Audio/Vox.wav");
    card_wav("/RECORD/STRATA_1.WAV");
    sample_track_in_edit();
    key(ENAGA_KEY_OK);                             // no /SAMPLES: straight into the pool
    pump(4);
    const SampleList &list = app_storage().browse_list();
    CHECK(std::strcmp(list.folder(), "/SmplTrek/Pool/Audio") == 0);
    CHECK_EQ(list.count(), 2);
    key(ENAGA_KEY_OK);                             // Kick 01.wav
    for (int i = 0; i < 4000 && app_storage().samples().slot(0).state != SampleState::ready; i++) {
        pump();
    }
    CHECK(std::strcmp(app_engine().project().kit.tracks[0].sample,
                      "/SmplTrek/Pool/Audio/Kick 01.wav") == 0);
    CHECK_EQ(int(app_storage().samples().slot(0).state), int(SampleState::ready));

    // CLR climbs the card's own tree to the root, which now offers the SmplTrek's folders.
    key(ENAGA_KEY_CLR);
    pump(4);
    CHECK(std::strcmp(list.folder(), "/SmplTrek/Pool") == 0);
    key(ENAGA_KEY_CLR);
    pump(4);
    CHECK(std::strcmp(list.folder(), "/SmplTrek") == 0);
    key(ENAGA_KEY_CLR);
    pump(4);
    CHECK(list.at_root());
    CHECK_EQ(list.count(), 4);
    {
        enaga::Canvas canvas(g_pixels);
        app.draw(canvas);
    }
    CHECK_EQ(UiProbe::sample_cursor(app), 2);      // back on SMPLTREK
    key(ENAGA_KEY_OK);                             // SMPLTREK -> Project -> SONG1 -> Audio
    pump(4);
    CHECK(std::strcmp(list.folder(), "/SmplTrek") == 0);
    CHECK_EQ(list.find("Project"), 2);             // Pool, Preset, Project
    key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_OK);
    pump(4);
    key(ENAGA_KEY_OK);
    pump(4);
    key(ENAGA_KEY_OK);
    pump(4);
    CHECK(std::strcmp(list.folder(), "/SmplTrek/Project/SONG1/Audio") == 0);
    key(ENAGA_KEY_OK);                             // Vox.wav
    pump(20);
    CHECK(std::strcmp(app_engine().project().kit.tracks[0].sample,
                      "/SmplTrek/Project/SONG1/Audio/Vox.wav") == 0);

    // Leave and come back: the browser opens where the track's file is, on it.
    for (int i = 0; i < 6 && UiProbe::mode(app) == int(Mode::samples); i++) {
        key(ENAGA_KEY_CLR);
        pump(4);
    }
    CHECK_EQ(UiProbe::mode(app), int(Mode::edit));
    key(ENAGA_KEY_OK);
    pump(4);
    CHECK(std::strcmp(list.folder(), "/SmplTrek/Project/SONG1/Audio") == 0);
    {
        enaga::Canvas canvas(g_pixels);
        app.draw(canvas);
    }
    CHECK_EQ(UiProbe::sample_cursor(app), 0);
    check_layout(app, "SAMPLES, a SmplTrek project folder");
    key(ENAGA_KEY_F4);
}

TEST(ui_samples_root_hides_the_smpltrek_folders_on_a_card_without_them) {
    fresh();
    seed_sample_card();
    sample_track_in_edit();
    key(ENAGA_KEY_OK);
    pump(4);
    CHECK(std::strcmp(app_storage().browse_list().folder(), "/SAMPLES") == 0);
    key(ENAGA_KEY_CLR);
    pump(4);
    CHECK(app_storage().browse_list().at_root());
    CHECK_EQ(app_storage().browse_list().count(), 2);
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

TEST(ui_samples_says_why_a_folder_is_empty_or_missing) {
    Strata &app = fresh();
    sample_track_in_edit();
    key(ENAGA_KEY_OK);                             // no /SAMPLES on this card
    pump(4);
    CHECK(app_storage().browse_error() != nullptr);
    CHECK_EQ(app_storage().browse_list().count(), 0);
    key(ENAGA_KEY_OK);                             // nothing to pick: nothing happens
    CHECK_EQ(app_engine().project().kit.tracks[0].sample[0], '\0');
    key(ENAGA_KEY_CLR);                            // up to the root still works
    pump(2);
    CHECK(app_storage().browse_list().at_root());
    CHECK(app_storage().browse_error() == nullptr);
    (void)app;
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

TEST(ui_layout_samples) {
    Strata &app = fresh();
    seed_sample_card();
    // A name longer than the line, and enough files for a second page.
    card_wav("/SAMPLES/A VERY LONG SAMPLE NAME THAT RUNS OFF.WAV");
    char path[48];
    for (int i = 0; i < 12; i++) {
        std::snprintf(path, sizeof path, "/SAMPLES/hat_%02d.wav", i);
        card_wav(path);
    }
    sample_track_in_edit();
    check_layout(app, "EDIT on a SAMPLE track");
    key(ENAGA_KEY_OK);
    check_layout(app, "SAMPLES, reading");
    pump(400);                                     // past the notice
    check_layout(app, "SAMPLES");
    key(ENAGA_KEY_RIGHT);
    check_layout(app, "SAMPLES, page 2");
    for (int i = 0; i < 40; i++) key(ENAGA_KEY_DOWN);
    check_layout(app, "SAMPLES, last entry");
    key(ENAGA_KEY_OK);
    pump(2);
    check_layout(app, "SAMPLES, loading");
    pump_until_idle();
    pump(400);
    check_layout(app, "SAMPLES, loaded");
    key(ENAGA_KEY_PUSH_A);
    for (int i = 0; i < 100 && !app_storage().audition_sounding(); i++) pump();
    check_layout(app, "SAMPLES, hearing");
    key(ENAGA_KEY_PUSH_A);
    pump(4);
    key(ENAGA_KEY_CLR);
    pump(2);
    check_layout(app, "SAMPLES, root");
    FakeHost::the().set_card(false);
    app_storage().on_card(false);
    key(ENAGA_KEY_OK);
    pump(2);
    check_layout(app, "SAMPLES, no card");
    FakeHost::the().set_card(true);
    app_storage().on_card(true);
    key(ENAGA_KEY_CLR);
    pump(2);
    key(ENAGA_KEY_CLR);
    shift_key(ENAGA_KEY_F8);
    check_layout(app, "MACHINE on a SAMPLE track");
    key(ENAGA_KEY_F4);
}

TEST(storage_a_second_folder_asked_for_mid_listing_waits_its_turn) {
    // Only one files::list is in flight: the entries of the first would otherwise land in the
    // second's table.
    fresh();
    seed_sample_card();
    Storage &storage = app_storage();
    CHECK(storage.request_browse("/SAMPLES"));
    CHECK(storage.browsing());
    CHECK(storage.request_browse("/RECORD"));
    CHECK(storage.browsing());
    for (int i = 0; i < 8 && storage.browsing(); i++) FakeHost::the().complete_loads();
    CHECK(!storage.browsing());
    const SampleList &list = storage.browse_list();
    CHECK(std::strcmp(list.folder(), "/RECORD") == 0);
    CHECK_EQ(list.count(), 1);
    CHECK(std::strcmp(list.name(0), "STRATA_1.WAV") == 0);
    // Too long a folder is refused with nothing changed; "" is the root, with no card needed.
    char huge[SampleList::kFolderBytes + 8];
    std::memset(huge, 'X', sizeof huge);
    huge[0] = '/';
    huge[sizeof huge - 1] = '\0';
    CHECK(!storage.request_browse(huge));
    CHECK(std::strcmp(list.folder(), "/RECORD") == 0);
    FakeHost::the().set_card(false);
    storage.on_card(false);
    CHECK(storage.request_browse(""));
    CHECK(list.at_root());
    CHECK(storage.request_browse("/SAMPLES"));
    CHECK(std::strcmp(storage.browse_error(), "NO CARD") == 0);
    FakeHost::the().set_card(true);
    storage.on_card(true);
    // A path the kit cannot hold is refused before it touches the kit.
    char long_path[kSamplePathBytes + 4];
    std::memset(long_path, 'P', sizeof long_path);
    long_path[0] = '/';
    long_path[sizeof long_path - 1] = '\0';
    CHECK(!storage.request_sample_file(0, long_path));
    CHECK(!storage.request_sample_file(-1, "/SAMPLES/A_HIT.WAV"));
    CHECK(!storage.request_sample_file(kTracks, "/SAMPLES/A_HIT.WAV"));
    CHECK(!storage.request_sample_file(0, ""));
    CHECK_EQ(app_engine().project().kit.tracks[0].sample[0], '\0');
}

// --- RESAMPLE from the audio input ---------------------------------------------------------

TEST(ui_resample_b_picks_the_source_and_routes_the_input) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    shift_key(ENAGA_KEY_F2);
    CHECK_EQ(UiProbe::mode(app), int(Mode::resample));
    for (int i = 0; i < kTakeSourceChoices; i++) app.on_encoder(1, -1);   // UI state outlives fresh(): MASTER

    app.on_encoder(1, +1);                         // B: LINE
    CHECK_EQ(host.input_source(), int(ENAGA_INPUT_LINE_STEREO));
    CHECK_EQ(UiProbe::notice(app), "LINE");
    for (int i = 0; i < 3; i++) app.on_encoder(2, -1);
    CHECK_EQ(host.input_level(), int(ENAGA_INPUT_LOW));
    app.on_encoder(2, +1);
    CHECK_EQ(host.input_level(), int(ENAGA_INPUT_NORMAL));
    app.on_encoder(2, +1);                         // C: HIGH
    CHECK_EQ(host.input_level(), int(ENAGA_INPUT_HIGH));
    app.on_encoder(2, +5);                         // and no further
    CHECK_EQ(host.input_level(), int(ENAGA_INPUT_HIGH));
    for (int i = 0; i < 4; i++) app.on_encoder(1, +1);
    CHECK_EQ(host.input_source(), int(ENAGA_INPUT_HIZ));    // the last input; the tracks follow

    // OK arms a take FROM THE INPUT: the engine is told source 1.
    const int calls = host.input_calls();
    key(ENAGA_KEY_OK);
    CHECK_EQ(host.input_calls(), calls);           // already routed: no second 10 ms gap
    pump(2);
    CHECK_EQ(int(app_engine().status().resample_state.load(std::memory_order_relaxed)), 1);
    key(ENAGA_KEY_CLR);                            // cancel
    pump(2);

    // Back to the master: C has nothing to set, and the route is left alone.
    for (int i = 0; i < kTakeSourceChoices; i++) app.on_encoder(1, -1);
    const int before = host.input_calls();
    app.on_encoder(2, -1);
    CHECK_EQ(host.input_calls(), before);
    // D does nothing here, and never reaches a sound parameter.
    const uint8_t d_param = app_engine().params(0).v[3];
    app.on_encoder(3, +5);
    pump(2);
    CHECK_EQ(int(app_engine().params(0).v[3]), int(d_param));
    key(ENAGA_KEY_F4);
}

TEST(ui_resample_a_refused_route_is_shown_and_tried_again_at_the_arm) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    shift_key(ENAGA_KEY_F2);
    for (int i = 0; i < kTakeSourceChoices; i++) app.on_encoder(1, -1);   // MASTER
    host.set_input_result(-2);                     // the codec did not answer
    app.on_encoder(1, +1);
    CHECK_EQ(UiProbe::notice(app), "INPUT REFUSED");
    host.set_input_result(0);
    const int calls = host.input_calls();
    key(ENAGA_KEY_OK);                             // not applied yet: the arm tries again
    CHECK_EQ(host.input_calls(), calls + 1);
    CHECK_EQ(host.input_source(), int(ENAGA_INPUT_LINE_STEREO));
    key(ENAGA_KEY_CLR);
    pump(2);
    key(ENAGA_KEY_F4);
}

TEST(ui_layout_resample_sources) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    shift_key(ENAGA_KEY_F2);
    for (int i = 0; i < kTakeSourceChoices; i++) app.on_encoder(1, -1);   // MASTER
    pump(400);
    check_layout(app, "RESAMPLE, master");
    app.on_encoder(2, +1);
    app.on_encoder(2, +1);                         // HIGH: the longest level name
    for (int s = 1; s < kTakeSourceChoices; s++) {
        app.on_encoder(1, +1);
        pump(400);
        check_layout(app, kTakeSources[s].name);
    }
    // The mic without headphones says so; with them it does not.
    for (int i = 0; i < kTakeSourceChoices; i++) app.on_encoder(1, -1);
    app.on_encoder(1, +1);
    app.on_encoder(1, +1);
    app.on_encoder(1, +1);                         // MIC
    pump(400);
    check_layout(app, "RESAMPLE, mic without headphones");
    host.set_headphones(true);
    check_layout(app, "RESAMPLE, mic");
    host.set_headphones(false);
    host.set_input_result(-1);
    app.on_encoder(1, +1);
    pump(400);
    check_layout(app, "RESAMPLE, refused");
    host.set_input_result(0);
    // A full meter, clipping, and an armed take.
    static float in[2 * ENAGA_BLOCK_FRAMES];
    for (float &x : in) x = 1.0f;
    static float out[2 * ENAGA_BLOCK_FRAMES];
    app.audio(in, out, ENAGA_BLOCK_FRAMES);
    app.on_encoder(1, +1);
    key(ENAGA_KEY_OK);
    pump(400);
    app.audio(in, out, ENAGA_BLOCK_FRAMES);
    check_layout(app, "RESAMPLE, clipping and armed");
    key(ENAGA_KEY_CLR);
    pump(2);
    key(ENAGA_KEY_F4);
}

TEST(ui_a_late_stream_is_said_once_and_not_every_pass) {
    // Status::stream_late moves when the card could not keep up with a streamed file. Written by
    // the audio side; set by hand here, which is what a const_cast on the engine's own Status is.
    Strata &app = fresh();
    Status &status = const_cast<Status &>(UiProbe::engine(app).status());
    for (int i = 0; i < 2100; i++) app.update(uint32_t(i));     // past the quiet start
    status.stream_late.store(5, std::memory_order_relaxed);
    app.update(3000);
    CHECK_EQ(UiProbe::notice(app), "STREAM LATE");
    status.stream_late.store(9, std::memory_order_relaxed);
    app.update(4700);              // the notice has gone (1.5 s), and it is not said again yet
    CHECK(!UiProbe::notice_showing(app));
    status.stream_late.store(12, std::memory_order_relaxed);
    app.update(5200);
    CHECK_EQ(UiProbe::notice(app), "STREAM LATE");
    CHECK(UiProbe::notice_showing(app));
    status.stream_late.store(0, std::memory_order_relaxed);
}

// --- the PROJECTS page (PROJECT, the octave keys past SETUP) ------------------------------------

namespace {

// Two projects on the card, FIRST and SECOND, with SECOND the one open. Saved through Storage,
// which is what the page lists: the folders under PROJECTS/.
void two_projects() {
    CHECK(app_storage().request_save_as("FIRST"));
    CHECK(pump_until_idle());
    CHECK(app_storage().request_save_as("SECOND"));
    CHECK(pump_until_idle());
    CHECK(app_storage().last_error() == nullptr);
    CHECK(std::strcmp(app_storage().project_name(), "SECOND") == 0);
}

// PROJECT, then the octave keys to PROJS, then the card read.
void to_projects_page(Strata &app) {
    key(ENAGA_KEY_F3);
    for (int i = 0; i < 6; i++) key(ENAGA_KEY_SELECT_LEFT);
    for (int i = 0; i < 4; i++) key(ENAGA_KEY_SELECT_RIGHT);
    CHECK_EQ(UiProbe::project_page(app), 4);
    for (int i = 0; i < 200 && app_storage().browsing(); i++) pump();
    pump();
}

// The name entry's text, made into `wanted` by its own controls: VALUE steps each character until
// it is the one wanted, encoder A moves on. Spaces past the end clear what the old name left.
void type_name(Strata &app, const char *wanted) {
    const int length = int(std::strlen(wanted));
    for (int i = 0; i < enaga::ui::TextEntry::max_chars; i++) {
        const char target = i < length ? wanted[i] : ' ';
        for (int tries = 0; tries < 64; tries++) {
            const char *text = UiProbe::name_entry_text(app);
            const char at = i < int(std::strlen(text)) ? text[i] : ' ';
            if (at == target) break;
            app.on_encoder(4, +1);
        }
        app.on_encoder(0, +1);
    }
    CHECK(std::strcmp(UiProbe::name_entry_text(app), wanted) == 0);
}

}  // namespace

TEST(ui_projects_lists_the_card_and_starts_on_the_open_one) {
    Strata &app = fresh();
    two_projects();
    to_projects_page(app);
    const SampleList &list = app_storage().browse_list();
    CHECK(list.find("FIRST") >= 0);
    CHECK(list.find("SECOND") >= 0);
    CHECK_EQ(UiProbe::project_cursor(app), list.find("SECOND"));
    // The arrows and encoder A move it, and stop at the ends.
    for (int i = 0; i < 40; i++) key(ENAGA_KEY_UP);
    CHECK_EQ(UiProbe::project_cursor(app), 0);
    app.on_encoder(0, +100);
    CHECK_EQ(UiProbe::project_cursor(app), list.count() - 1);
    key(ENAGA_KEY_CLR);
    CHECK_EQ(UiProbe::project_page(app), 0);
    key(ENAGA_KEY_F4);
}

TEST(ui_projects_ok_twice_opens_another_project) {
    Strata &app = fresh();
    two_projects();
    // Something only FIRST has: a trig saved into it, then SECOND saved without it.
    CHECK(app_storage().request_save_as("FIRST"));
    CHECK(pump_until_idle());
    step_down(4);
    step_up(4);
    pump(2);
    CHECK(trig_at(0, 4));
    CHECK(app_storage().request_save_as("SECOND"));
    CHECK(pump_until_idle());
    to_projects_page(app);

    // OK on the open one says so and does nothing.
    key(ENAGA_KEY_OK);
    CHECK(std::strcmp(UiProbe::notice(app), "ALREADY OPEN") == 0);

    const int first = app_storage().browse_list().find("FIRST");
    CHECK(first >= 0);
    app.on_encoder(0, first - UiProbe::project_cursor(app));
    CHECK_EQ(UiProbe::project_cursor(app), first);
    key(ENAGA_KEY_OK);
    CHECK(std::strcmp(UiProbe::notice(app), "OK AGAIN: OPEN") == 0);
    pump(4);
    CHECK(std::strcmp(app_storage().project_name(), "SECOND") == 0);   // once is not enough
    key(ENAGA_KEY_OK);
    CHECK(std::strcmp(UiProbe::notice(app), "OPENING") == 0);
    CHECK_EQ(UiProbe::project_page(app), 0);
    CHECK(pump_until_idle());
    CHECK(app_storage().last_error() == nullptr);
    CHECK(std::strcmp(app_storage().project_name(), "FIRST") == 0);
    CHECK(!trig_at(0, 4));
    key(ENAGA_KEY_F4);
}

TEST(ui_projects_a_press_on_another_entry_disarms_the_open) {
    Strata &app = fresh();
    two_projects();
    to_projects_page(app);
    const int first = app_storage().browse_list().find("FIRST");
    app.on_encoder(0, first - UiProbe::project_cursor(app));
    key(ENAGA_KEY_OK);
    key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_UP);
    key(ENAGA_KEY_OK);                               // armed again, not opened
    CHECK(std::strcmp(UiProbe::notice(app), "OK AGAIN: OPEN") == 0);
    pump(4);
    CHECK(std::strcmp(app_storage().project_name(), "SECOND") == 0);
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

namespace {

// SECOND with a trig at step 5 of track 1, FIRST without; SECOND open, the cursor on FIRST.
void next_song_setup(Strata &app) {
    two_projects();
    CHECK(app_storage().request_save_as("FIRST"));
    CHECK(pump_until_idle());
    step_down(4);
    step_up(4);
    pump(2);
    CHECK(trig_at(0, 4));
    CHECK(app_storage().request_save_as("SECOND"));
    CHECK(pump_until_idle());
    to_projects_page(app);
    const int first = app_storage().browse_list().find("FIRST");
    CHECK(first >= 0);
    app.on_encoder(0, first - UiProbe::project_cursor(app));
    CHECK_EQ(UiProbe::project_cursor(app), first);
}

// Pump until the queued song has opened and its samples are in: the card quiet for 50 passes
// in a row (a load leaves gaps between its sample jobs).
bool pump_until_opened(const char *name, int limit = 4000) {
    int quiet = 0;
    for (int i = 0; i < limit; i++) {
        pump();
        const bool idle = std::strcmp(app_storage().project_name(), name) == 0 &&
                          app_storage().busy_text() == nullptr &&
                          FakeHost::the().pending_loads() == 0 &&
                          app_storage().next_name() == nullptr;
        quiet = idle ? quiet + 1 : 0;
        if (quiet >= 50) return true;
    }
    return false;
}

}  // namespace

TEST(ui_next_song_opens_on_stop_and_plays_by_itself) {
    Strata &app = fresh();
    next_song_setup(app);
    FakeHost &host = FakeHost::the();
    key(ENAGA_KEY_F5);
    CHECK(host.running());

    // Push A queues it: said, marked on the list and on every screen's strip, nothing read yet.
    key(ENAGA_KEY_PUSH_A);
    CHECK_EQ(UiProbe::notice(app), "NEXT FIRST");
    CHECK(app_storage().next_name() != nullptr);
    CHECK(std::strcmp(app_storage().next_name(), "FIRST") == 0);
    check_layout(app, "PROJECTS, a NEXT queued");
    pump(20);
    CHECK(std::strcmp(app_storage().project_name(), "SECOND") == 0);
    CHECK(host.running());
    CHECK(trig_at(0, 4));

    // The stop opens it, and under the internal clock it starts by itself, from the top.
    const int starts = host.control_calls(ENAGA_CLOCK_START);
    key(ENAGA_KEY_F6);
    CHECK(!host.running());
    CHECK(pump_until_opened("FIRST"));
    CHECK(app_storage().last_error() == nullptr);
    CHECK(!trig_at(0, 4));
    CHECK(host.running());
    CHECK_EQ(host.control_calls(ENAGA_CLOCK_START), starts + 1);
    CHECK_EQ(UiProbe::notice(app), "NEXT PLAYS");
    key(ENAGA_KEY_F6);
    key(ENAGA_KEY_F6);
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

TEST(ui_next_song_at_the_end_of_a_song_chain) {
    // SONG END stops the transport from this side; that stop opens NEXT as STOP's does.
    Strata &app = fresh();
    next_song_setup(app);
    FakeHost &host = FakeHost::the();
    key(ENAGA_KEY_F5);
    key(ENAGA_KEY_PUSH_A);
    const_cast<Status &>(app_engine().status()).bump_song_end();
    pump(2);
    CHECK(!host.running());
    CHECK(pump_until_opened("FIRST"));
    CHECK(!trig_at(0, 4));
    CHECK(host.running());
    key(ENAGA_KEY_F6);
    key(ENAGA_KEY_F6);
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

TEST(ui_next_song_asks_twice_over_unsaved_edits_and_push_a_again_takes_it_off) {
    Strata &app = fresh();
    next_song_setup(app);
    key(ENAGA_KEY_F5);
    // An edit not saved: the first push only asks.
    post_cmd(Cmd::set_pattern_swing, 60);
    pump(2);
    app_storage().note_command(Cmd::set_pattern_swing, 0);
    CHECK(app_storage().dirty());
    key(ENAGA_KEY_PUSH_A);
    CHECK_EQ(UiProbe::notice(app), "A AGAIN: LOSE EDITS");
    CHECK(app_storage().next_name() == nullptr);
    // Another key lets the question go.
    key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_UP);
    key(ENAGA_KEY_PUSH_A);
    CHECK_EQ(UiProbe::notice(app), "A AGAIN: LOSE EDITS");
    key(ENAGA_KEY_PUSH_A);
    CHECK_EQ(UiProbe::notice(app), "NEXT FIRST");
    CHECK(app_storage().next_name() != nullptr);
    // On the queued one again: off, and the stop then opens nothing.
    key(ENAGA_KEY_PUSH_A);
    CHECK_EQ(UiProbe::notice(app), "NEXT OFF");
    CHECK(app_storage().next_name() == nullptr);
    key(ENAGA_KEY_F6);
    pump(40);
    CHECK(std::strcmp(app_storage().project_name(), "SECOND") == 0);
    // On the open one there is nothing to queue.
    const int second = app_storage().browse_list().find("SECOND");
    app.on_encoder(0, second - UiProbe::project_cursor(app));
    key(ENAGA_KEY_PUSH_A);
    CHECK_EQ(UiProbe::notice(app), "ALREADY OPEN");
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

TEST(ui_next_song_while_stopped_opens_at_once_and_waits_for_play) {
    Strata &app = fresh();
    next_song_setup(app);
    FakeHost &host = FakeHost::the();
    CHECK(!host.running());
    key(ENAGA_KEY_PUSH_A);
    CHECK_EQ(UiProbe::notice(app), "OPENING");
    CHECK(pump_until_opened("FIRST"));
    CHECK(!trig_at(0, 4));
    CHECK(!host.running());
    key(ENAGA_KEY_F4);
}

TEST(ui_next_song_under_an_outside_clock_loads_on_its_stop_and_does_not_start_it) {
    Strata &app = fresh();
    next_song_setup(app);
    FakeHost &host = FakeHost::the();
    host.set_source(ENAGA_CLOCK_MIDI);
    host.set_running(true);
    pump(2);
    key(ENAGA_KEY_PUSH_A);
    CHECK_EQ(UiProbe::notice(app), "NEXT WAITS FOR STOP");
    // SONG END cannot stop an outside clock: NEXT waits.
    const_cast<Status &>(app_engine().status()).bump_song_end();
    pump(2);
    CHECK(host.running());
    CHECK_EQ(UiProbe::notice(app), "NEXT WAITS FOR STOP");
    pump(20);
    CHECK(std::strcmp(app_storage().project_name(), "SECOND") == 0);
    // The master stops: the song loads, and the master's START plays it.
    const int starts = host.control_calls(ENAGA_CLOCK_START);
    host.set_running(false);
    app.on_transport(ENAGA_TRANSPORT_STOP, 0);
    CHECK(pump_until_opened("FIRST"));
    CHECK(!trig_at(0, 4));
    CHECK(!host.running());
    CHECK_EQ(host.control_calls(ENAGA_CLOCK_START), starts);
    host.set_source(ENAGA_CLOCK_INTERNAL);
    key(ENAGA_KEY_F4);
}

TEST(ui_projects_func_down_saves_under_a_typed_name) {
    Strata &app = fresh();
    two_projects();
    to_projects_page(app);
    shift_key(ENAGA_KEY_DOWN);
    CHECK(UiProbe::name_entry_open(app));
    CHECK(std::strcmp(UiProbe::name_entry_text(app), "SECOND") == 0);   // starts from its name

    // While it is open every key is its own: GRID does not leave.
    key(ENAGA_KEY_F4);
    CHECK(UiProbe::name_entry_open(app));
    CHECK_EQ(UiProbe::mode(app), int(Mode::project));

    type_name(app, "THIRD 2");
    key(ENAGA_KEY_OK);
    CHECK(!UiProbe::name_entry_open(app));
    CHECK(std::strcmp(UiProbe::notice(app), "SAVING") == 0);
    CHECK(pump_until_idle());
    CHECK(app_storage().last_error() == nullptr);
    CHECK(std::strcmp(app_storage().project_name(), "THIRD 2") == 0);
    // The list is read again once the save is on the card, and the new one is in it.
    for (int i = 0; i < 400 && app_storage().browse_list().find("THIRD 2") < 0; i++) pump();
    CHECK(app_storage().browse_list().find("THIRD 2") >= 0);
    CHECK(app_storage().browse_list().find("SECOND") >= 0);           // the old one stays
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

TEST(ui_projects_save_as_will_not_take_another_projects_name) {
    Strata &app = fresh();
    two_projects();
    to_projects_page(app);
    shift_key(ENAGA_KEY_DOWN);
    type_name(app, "FIRST");
    key(ENAGA_KEY_OK);
    CHECK(std::strcmp(UiProbe::notice(app), "NAME TAKEN") == 0);
    pump(8);
    CHECK(std::strcmp(app_storage().project_name(), "SECOND") == 0);

    // An empty name, and CLR, change nothing either.
    shift_key(ENAGA_KEY_DOWN);
    type_name(app, "");
    key(ENAGA_KEY_OK);
    CHECK(std::strcmp(UiProbe::notice(app), "NO NAME") == 0);
    shift_key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_CLR);
    CHECK(!UiProbe::name_entry_open(app));
    CHECK(std::strcmp(UiProbe::notice(app), "NAME KEPT") == 0);
    CHECK_EQ(UiProbe::project_page(app), 4);         // that CLR was the entry's, not the page's
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

TEST(ui_layout_the_projects_page_and_save_as) {
    Strata &app = fresh();
    to_projects_page(app);
    check_layout(app, "PROJECTS, only the default");
    // A full page and then some, with the longest names the panel can type.
    char name[24];
    for (int i = 0; i < 11; i++) {
        std::memcpy(name, "WWWWWWWWWWWWWW00", 17);
        name[14] = char('0' + i / 10);
        name[15] = char('0' + i % 10);
        CHECK(app_storage().request_save_as(name));
        CHECK(pump_until_idle());
    }
    shift_key(ENAGA_KEY_UP);
    for (int i = 0; i < 200 && app_storage().browsing(); i++) pump();
    pump();
    check_layout(app, "PROJECTS, a long list");
    key(ENAGA_KEY_F4);                               // an edit, then straight back
    step_down(0);
    step_up(0);
    pump(2);
    key(ENAGA_KEY_F3);
    for (int i = 0; i < 200 && app_storage().browsing(); i++) pump();
    pump();
    CHECK_EQ(UiProbe::project_page(app), 4);
    CHECK(app_storage().dirty());
    check_layout(app, "PROJECTS, unsaved");
    key(ENAGA_KEY_RIGHT);
    check_layout(app, "PROJECTS, page 2");
    shift_key(ENAGA_KEY_DOWN);
    app.on_encoder(0, +100);                         // the cursor at the last place
    check_layout(app, "SAVE AS");
    key(ENAGA_KEY_CLR);
    app.on_card(false);
    shift_key(ENAGA_KEY_UP);
    pump(4);
    check_layout(app, "PROJECTS, no card");
    app.on_card(true);
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

// --- PROJECTS: rename (push B) and delete (push C, then OK twice) ---------------------------

namespace {

void cursor_to(Strata &app, const char *name) {
    const int at = app_storage().browse_list().find(name);
    CHECK(at >= 0);
    app.on_encoder(0, at - UiProbe::project_cursor(app));
    CHECK_EQ(UiProbe::project_cursor(app), at);
}

void wait_for_list(Strata &app, const char *name, bool there) {
    (void)app;
    for (int i = 0; i < 800 && (app_storage().browse_list().find(name) >= 0) != there; i++) pump();
    for (int i = 0; i < 200 && app_storage().browsing(); i++) pump();
}

// PROJECTS' file menu (review 2026-11-30, proposal 8): hold OK, walk DOWN to the row (0 RENAME,
// 1 DELETE, 2 COLLECT OPEN PROJECT, 3 ADD STARTERS, 4 ADD SAMPLES) and run it with OK.
void project_menu(Strata &app, int row) {
    app.on_key(ENAGA_KEY_OK, true);
    g_ms += 600;
    pump(2);
    app.on_key(ENAGA_KEY_OK, false);
    CHECK(UiProbe::file_menu(app));
    for (int i = 0; i < row; i++) key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_OK);
    CHECK(!UiProbe::file_menu(app));
}

}  // namespace

TEST(ui_projects_menu_rename_renames_the_project_under_the_cursor) {
    Strata &app = fresh();
    two_projects();
    to_projects_page(app);
    cursor_to(app, "FIRST");
    project_menu(app, 0);
    CHECK(UiProbe::name_entry_open(app));
    CHECK(std::strcmp(UiProbe::name_entry_text(app), "FIRST") == 0);   // starts from its name
    check_layout(app, "RENAME");
    type_name(app, "THIRD");
    key(ENAGA_KEY_OK);
    CHECK(!UiProbe::name_entry_open(app));
    CHECK(std::strcmp(UiProbe::notice(app), "RENAMING") == 0);
    CHECK(pump_until_idle());
    CHECK(app_storage().last_error() == nullptr);
    wait_for_list(app, "THIRD", true);
    CHECK(app_storage().browse_list().find("THIRD") >= 0);
    CHECK(app_storage().browse_list().find("FIRST") < 0);
    CHECK(std::strcmp(app_storage().project_name(), "SECOND") == 0);

    // The open one too: the project takes the new name.
    cursor_to(app, "SECOND");
    project_menu(app, 0);
    type_name(app, "LIVE");
    key(ENAGA_KEY_OK);
    CHECK(pump_until_idle());
    CHECK(std::strcmp(app_storage().project_name(), "LIVE") == 0);
    wait_for_list(app, "SECOND", false);
    CHECK(app_storage().browse_list().find("SECOND") < 0);
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

TEST(ui_projects_rename_refuses_a_taken_name_and_keeps_an_unchanged_one) {
    Strata &app = fresh();
    two_projects();
    to_projects_page(app);
    cursor_to(app, "FIRST");
    project_menu(app, 0);
    type_name(app, "SECOND");
    key(ENAGA_KEY_OK);
    CHECK(std::strcmp(UiProbe::notice(app), "NAME TAKEN") == 0);
    project_menu(app, 0);
    key(ENAGA_KEY_OK);                               // the name as it was
    CHECK(std::strcmp(UiProbe::notice(app), "NAME KEPT") == 0);
    project_menu(app, 0);
    key(ENAGA_KEY_CLR);
    CHECK(!UiProbe::name_entry_open(app));
    CHECK_EQ(UiProbe::project_page(app), 4);
    CHECK(!app_storage().project_op_pending());
    pump(8);
    CHECK(app_storage().browse_list().find("FIRST") >= 0);
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

TEST(ui_projects_menu_delete_then_ok_twice_deletes) {
    Strata &app = fresh();
    two_projects();
    to_projects_page(app);
    cursor_to(app, "FIRST");
    project_menu(app, 1);
    CHECK(std::strcmp(UiProbe::notice(app), "OK TWICE: DELETE") == 0);
    check_layout(app, "PROJECTS, a delete asked");
    key(ENAGA_KEY_OK);
    CHECK(std::strcmp(UiProbe::notice(app), "OK AGAIN: DELETE") == 0);
    check_layout(app, "PROJECTS, a delete once confirmed");
    pump(4);
    CHECK(!app_storage().project_op_pending());      // once is not enough
    key(ENAGA_KEY_OK);
    CHECK(std::strcmp(UiProbe::notice(app), "DELETING") == 0);
    CHECK(pump_until_idle());
    CHECK(app_storage().last_error() == nullptr);
    wait_for_list(app, "FIRST", false);
    CHECK(app_storage().browse_list().find("FIRST") < 0);
    CHECK(app_storage().browse_list().find("SECOND") >= 0);
    // OK now is an open again, not a delete.
    key(ENAGA_KEY_OK);
    CHECK(std::strcmp(UiProbe::notice(app), "ALREADY OPEN") == 0);
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

TEST(ui_projects_a_delete_is_called_off_by_clr_or_another_key) {
    Strata &app = fresh();
    two_projects();
    to_projects_page(app);
    cursor_to(app, "FIRST");
    project_menu(app, 1);
    key(ENAGA_KEY_CLR);
    CHECK(std::strcmp(UiProbe::notice(app), "DELETE OFF") == 0);
    CHECK_EQ(UiProbe::project_page(app), 4);         // that CLR was the question's
    key(ENAGA_KEY_OK);
    key(ENAGA_KEY_OK);                               // an open now, not a delete
    CHECK(std::strcmp(UiProbe::notice(app), "OPENING") == 0);
    CHECK(pump_until_idle());
    CHECK(std::strcmp(app_storage().project_name(), "FIRST") == 0);
    pump_until_idle(2000);
    to_projects_page(app);
    cursor_to(app, "SECOND");
    project_menu(app, 1);
    key(ENAGA_KEY_UP);                               // moving on lets it go
    cursor_to(app, "SECOND");
    key(ENAGA_KEY_OK);
    CHECK(std::strcmp(UiProbe::notice(app), "OK AGAIN: OPEN") == 0);
    pump(8);
    CHECK(!app_storage().project_op_pending());
    CHECK(app_storage().browse_list().find("SECOND") >= 0);
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

TEST(ui_projects_the_open_project_is_not_deleted) {
    Strata &app = fresh();
    two_projects();
    to_projects_page(app);
    cursor_to(app, "SECOND");
    project_menu(app, 1);
    CHECK(std::strcmp(UiProbe::notice(app), "PROJECT IS OPEN") == 0);
    key(ENAGA_KEY_OK);
    CHECK(std::strcmp(UiProbe::notice(app), "ALREADY OPEN") == 0);
    CHECK(!app_storage().project_op_pending());
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

// Review 2026-11-30, proposal 8: RENAME, DELETE and COLLECT left pushes B, C and D (DELETE sat one
// knob from NEXT on push A) for a menu on a held OK. A tap of OK still opens.
TEST(ui_projects_a_held_ok_opens_the_file_menu_and_the_pushes_point_to_it) {
    Strata &app = fresh();
    two_projects();
    to_projects_page(app);
    cursor_to(app, "FIRST");
    for (int k : {ENAGA_KEY_PUSH_B, ENAGA_KEY_PUSH_C, ENAGA_KEY_PUSH_D}) {
        key(k);
        CHECK(std::strcmp(UiProbe::notice(app), "HOLD OK: MENU") == 0);
        CHECK(!UiProbe::name_entry_open(app));
    }
    app.on_key(ENAGA_KEY_OK, true);
    g_ms += 300;
    pump(2);
    CHECK(!UiProbe::file_menu(app));                 // not yet held long enough
    g_ms += 300;
    pump(2);
    CHECK(UiProbe::file_menu(app));
    CHECK(std::strcmp(UiProbe::notice(app), "PROJECT MENU") == 0);
    app.on_key(ENAGA_KEY_OK, false);                 // the hold's release does nothing
    CHECK(UiProbe::file_menu(app));
    check_layout(app, "PROJECTS file menu");
    key(ENAGA_KEY_UP);                               // wraps to ADD SAMPLES
    key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_CLR);
    CHECK(!UiProbe::file_menu(app));
    CHECK_EQ(UiProbe::project_page(app), 4);
    CHECK(!app_storage().project_op_pending());
    key(ENAGA_KEY_OK);                               // a tap: an open, as ever
    CHECK(std::strcmp(UiProbe::notice(app), "OK AGAIN: OPEN") == 0);
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

// ADD STARTERS: the starter projects built into the app (core/starterpack.hpp), from the file
// menu, which opens on an empty list for it; the empty page points to it.
TEST(ui_projects_add_starters_from_an_empty_card) {
    Strata &app = fresh();
    to_projects_page(app);
    CHECK_EQ(app_storage().browse_list().count(), 0);
    CHECK(screen_has(app, "HOLD OK: ADD STARTERS"));
    check_layout(app, "PROJECTS, none yet");
    project_menu(app, 0);                            // RENAME with nothing to rename
    CHECK(std::strcmp(UiProbe::notice(app), "NO PROJECTS YET") == 0);
    project_menu(app, 3);
    CHECK(std::strcmp(UiProbe::notice(app), "ADDING STARTERS") == 0);
    CHECK(app_storage().project_op_pending());
    CHECK(pump_until_idle(4000));
    wait_for_list(app, "TECHNO", true);
    for (int p = 0; p < starter_project_count(); p++) {
        CHECK(app_storage().browse_list().find(starter_project(p).name) >= 0);
    }
    // Asked again, every one is there already.
    project_menu(app, 3);
    CHECK(pump_until_idle(4000));
    pump(2);
    CHECK(std::strcmp(UiProbe::notice(app), "STARTERS ALL THERE") == 0);
    key(ENAGA_KEY_F4);
}

// ADD SAMPLES: the sample pack the Enaga Apps page installs (core/samplepack.hpp), from the file
// menu. Without the packs it says so (tests/test_samplepack.cpp has the copy itself).
TEST(ui_projects_add_samples_says_when_there_is_no_pack) {
    Strata &app = fresh();
    to_projects_page(app);
    project_menu(app, 4);
    CHECK(std::strcmp(UiProbe::notice(app), "ADDING SAMPLES") == 0);
    CHECK(app_storage().project_op_pending());
    CHECK(pump_until_idle(4000));
    pump(2);
    CHECK(std::strcmp(UiProbe::notice(app), "NO SAMPLE PACK") == 0);
    check_layout(app, "PROJECTS, NO SAMPLE PACK");
    key(ENAGA_KEY_F4);
}

// --- LFO SLOW: push WAV's knob on the LFO page ------------------------------------------------

TEST(ui_pushing_wav_on_the_lfo_page_walks_lfo_slow_and_rat_shows_the_cycle) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    const KitTrack &kit = app_engine().project().kit.tracks[0];
    key(ENAGA_KEY_F8);                                // EDIT, track 1
    goto_edit_page(app, Page::lfo);
    post_cmd_track_param(0, kLfoRate, 64);            // 8 bars, synced
    pump(2);
    CHECK_EQ(int(kit.lfo_slow), 0);
    key(ENAGA_KEY_PUSH_A);
    pump(2);
    CHECK_EQ(int(kit.lfo_slow), 1);
    CHECK(host.logged("LFO SLOW X4"));
    CHECK(app_storage().dirty());
    CHECK(screen_has(app, "32B"));                    // RAT shows the cycle it runs
    key(ENAGA_KEY_PUSH_A);
    pump(2);
    CHECK_EQ(int(kit.lfo_slow), 2);
    CHECK(screen_has(app, "128B"));
    key(ENAGA_KEY_PUSH_A);
    pump(2);
    CHECK_EQ(int(kit.lfo_slow), 0);
    CHECK(host.logged("LFO SLOW X1"));
    post_cmd_track_param(0, kLfoRate, 0);
    pump(2);
    key(ENAGA_KEY_F4);
}

// --- LFO TRIG: push RAT's knob on the LFO page ------------------------------------------------

TEST(ui_pushing_rat_on_the_lfo_page_walks_lfo_trig) {
    Strata &app = fresh();
    const KitTrack &kit = app_engine().project().kit.tracks[0];
    key(ENAGA_KEY_F8);                                // EDIT, track 1
    goto_edit_page(app, Page::lfo);
    CHECK_EQ(int(kit.lfo_trig), int(kLfoTrigFree));

    // RAT is the second knob: push B. FREE, RETRIG, ONE-SHOT and round.
    key(ENAGA_KEY_PUSH_B);
    pump(2);
    CHECK_EQ(int(kit.lfo_trig), int(kLfoTrigRetrig));
    CHECK(std::strcmp(UiProbe::notice(app), "LFO TRIG RETRIG") == 0);
    CHECK(app_storage().dirty());
    key(ENAGA_KEY_PUSH_B);
    pump(2);
    CHECK_EQ(int(kit.lfo_trig), int(kLfoTrigOneShot));
    CHECK(std::strcmp(UiProbe::notice(app), "LFO TRIG ONE-SHOT") == 0);

    // The page's last line says so while the LFO runs, in the widest case.
    post_cmd_track_param(0, kLfoDepth, 127);
    post_cmd_track_param(0, kLfoDest, lfo_dest_byte(page_first(Page::fltr) + 1));
    pump(3);
    CHECK(app_engine().lfo_on(0));
    CHECK(screen_has(app, "ONE-SHOT"));
    check_layout(app, "EDIT LFO, ONE-SHOT");

    key(ENAGA_KEY_PUSH_B);
    pump(2);
    CHECK_EQ(int(kit.lfo_trig), int(kLfoTrigFree));
    CHECK(!screen_has(app, "ONE-SHOT"));

    // Another knob, or RAT's knob on another page, does not touch it.
    key(ENAGA_KEY_PUSH_C);
    key(ENAGA_KEY_SELECT_RIGHT);
    key(ENAGA_KEY_PUSH_B);
    pump(2);
    CHECK_EQ(int(kit.lfo_trig), int(kLfoTrigFree));

    post_cmd_track_param(0, kLfoDepth, 0);
    post_cmd_track_param(0, kLfoDest, 0);
    pump(2);
    key(ENAGA_KEY_F4);
}

// --- SLC AUTO: push SLC's knob on a SAMPLE track ----------------------------------------------

TEST(ui_pushing_slc_on_a_sample_track_turns_auto_slicing_on_and_off) {
    Strata &app = fresh();
    const KitTrack &kit = app_engine().project().kit.tracks[0];
    sample_track_in_edit();
    goto_edit_page(app, Page::src);
    CHECK_EQ(int(kit.slice_mode), int(kSliceEqual));

    // SLC is the fourth knob on SRC: push D.
    key(ENAGA_KEY_PUSH_D);
    pump(2);
    CHECK_EQ(int(kit.slice_mode), int(kSliceAuto));
    CHECK(std::strcmp(UiProbe::notice(app), "SLICES AUTO") == 0);
    CHECK(app_storage().dirty());
    key(ENAGA_KEY_PUSH_D);
    pump(2);
    CHECK_EQ(int(kit.slice_mode), int(kSliceEqual));
    CHECK(std::strcmp(UiProbe::notice(app), "SLICES EVEN") == 0);

    // Pushing another knob, or on another page, does not touch it.
    key(ENAGA_KEY_PUSH_A);
    key(ENAGA_KEY_SELECT_RIGHT);
    key(ENAGA_KEY_PUSH_D);
    pump(2);
    CHECK_EQ(int(kit.slice_mode), int(kSliceEqual));
    key(ENAGA_KEY_SELECT_LEFT);

    // FUNC + push is still the kill EQ, not this.
    shift_key(ENAGA_KEY_PUSH_A);
    shift_key(ENAGA_KEY_PUSH_A);
    pump(2);
    CHECK_EQ(int(kit.slice_mode), int(kSliceEqual));

    // Nor on a track that is not SAMPLE: GRAIN has no slices.
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::grain));
    pump(4);
    key(ENAGA_KEY_PUSH_D);
    pump(2);
    CHECK_EQ(int(kit.slice_mode), int(kSliceEqual));
    key(ENAGA_KEY_F4);
}

TEST(ui_layout_slc_auto_line) {
    Strata &app = fresh();
    sample_track_in_edit();
    goto_edit_page(app, Page::src);
    check_layout(app, "EDIT SRC, SAMPLE, slices even");
    key(ENAGA_KEY_PUSH_D);
    pump(2);
    pump(2000);                                      // let the SLICES AUTO notice go
    check_layout(app, "EDIT SRC, SAMPLE, AUTO with no hits");
    const_cast<Status &>(app_engine().status()).slice_points[0].store(15);
    check_layout(app, "EDIT SRC, SAMPLE, AUTO with 15 hits");
    const_cast<Status &>(app_engine().status()).slice_points[0].store(0);
    key(ENAGA_KEY_PUSH_D);
    pump(2);
    key(ENAGA_KEY_F4);
}

// SLC MAN (PREP's SLICE page): the points decide, so SLC's knob and push say so and change
// nothing, and the value reads MAN.
TEST(ui_slc_in_man_says_slices_set_in_prep) {
    Strata &app = fresh();
    const KitTrack &kit = app_engine().project().kit.tracks[0];
    sample_track_in_edit();
    goto_edit_page(app, Page::src);
    Command command;
    command.cmd = Cmd::slice_man_count;
    command.track = 0;
    command.a = 0;
    app_engine().commands().post(command);
    post_track(Cmd::set_slice_mode, 0, kSliceMan);
    pump(2);
    CHECK_EQ(int(kit.slice_mode), int(kSliceMan));
    const uint8_t slc = app_engine().params(0).v[kSlcParam];
    app.on_encoder(3, 5);
    pump(2);
    CHECK(std::strcmp(UiProbe::notice(app), "SLICES SET IN PREP") == 0);
    CHECK_EQ(int(app_engine().params(0).v[kSlcParam]), int(slc));
    key(ENAGA_KEY_PUSH_D);
    pump(2);
    CHECK(std::strcmp(UiProbe::notice(app), "SLICES SET IN PREP") == 0);
    CHECK_EQ(int(kit.slice_mode), int(kSliceMan));
    pump(2000);
    check_layout(app, "EDIT SRC, SAMPLE, SLC MAN");
    post_track(Cmd::set_slice_mode, 0, kSliceEqual);
    pump(2);
    key(ENAGA_KEY_F4);
}

// SLC on a SAMPLE track of two or more zones reads ZON: the note picks the zone, SLC does
// nothing (docs/DESIGN_NOTES.md, "Zones"). One zone is a plain file and keeps its number.
TEST(ui_slc_reads_zon_on_a_zone_track) {
    Strata &app = fresh();
    sample_track_in_edit();
    goto_edit_page(app, Page::src);
    KitTrack &kit = app_engine().project_for_load().kit.tracks[0];
    zones_clear(kit);
    CHECK_EQ(zone_add(kit, "/SAMPLES/A.WAV"), 0);
    pump(2);
    CHECK(!screen_has(app, "ZON"));
    CHECK_EQ(zone_add(kit, "/SAMPLES/B.WAV"), 1);
    pump(2);
    CHECK(screen_has(app, "ZON"));
    check_layout(app, "EDIT SRC, SAMPLE, a zone track");
    zones_clear(kit);
    pump(2);
    CHECK(!screen_has(app, "ZON"));
    key(ENAGA_KEY_F4);
}

// --- MIDI in, and MIDI OUT's channel on the MACHINE page ------------------------------------
//
// Nothing drove `on_midi` before these: MIDI IN was note-on only and untested. Each message
// type here goes through the same Strata object the unit runs.

namespace {

enaga::MidiMessage midi(uint8_t status, uint8_t a, uint8_t b) {
    enaga::MidiMessage m;
    m.status = status;
    m.data1 = a;
    m.data2 = b;
    m.port = ENAGA_MIDI_DIN;
    return m;
}

// MIDI IN on track 1 is easiest to see through MIDI OUT: give track 1 a channel and the notes
// it is played come back out there, start and end.
void midi_through(int track, uint8_t channel) {
    post_track(Cmd::set_midi_out, track, channel);
    pump(2);
    FakeHost::the().clear_midi();
}

}  // namespace

TEST(ui_midi_in_a_note_is_held_until_its_note_off) {
    Strata &app = fresh();
    midi_through(0, 12);
    app.on_midi(midi(0x90, 60, 100));              // channel 1: track 1
    pump(400);                                     // far past a step: still held
    FakeHost &host = FakeHost::the();
    CHECK_EQ(host.midi_messages(0x90, 12, 60), 1);
    CHECK_EQ(host.midi_messages(0x80, 12, 60), 0);
    app.on_midi(midi(0x80, 60, 0));
    pump();
    CHECK_EQ(host.midi_messages(0x80, 12, 60), 1);
}

TEST(ui_midi_in_a_note_on_at_velocity_zero_is_a_note_off) {
    Strata &app = fresh();
    midi_through(0, 12);
    app.on_midi(midi(0x90, 62, 90));
    pump();
    app.on_midi(midi(0x90, 62, 0));
    pump();
    CHECK_EQ(FakeHost::the().midi_messages(0x80, 12, 62), 1);
}

TEST(ui_midi_in_a_note_off_finds_the_track_its_note_started_on) {
    // Channel 10 plays the SELECTED track. Select track 3, play, select track 5, let go: the
    // note on track 3 must end, and track 5 must get no stray release.
    Strata &app = fresh();
    midi_through(2, 3);
    midi_through(4, 5);
    app.on_pad_press(4, 100);                      // pad 4 is track 3: selected (and played)
    app.on_pad_release(4);
    pump(200);                                     // the pad's own MIDI note has ended
    FakeHost::the().clear_midi();
    app.on_midi(midi(0x99, 50, 100));
    pump();
    CHECK_EQ(FakeHost::the().midi_messages(0x90, 3, 50), 1);
    app.on_pad_press(8, 100);                      // track 5
    app.on_pad_release(8);
    pump();
    app.on_midi(midi(0x89, 50, 0));
    pump();
    CHECK_EQ(FakeHost::the().midi_messages(0x80, 3, 50), 1);
    CHECK_EQ(FakeHost::the().midi_messages(0x80, 5, 50), 0);
}

TEST(ui_midi_in_all_notes_off_lets_go_of_every_held_note_on_that_channel) {
    Strata &app = fresh();
    midi_through(1, 4);
    app.on_midi(midi(0x91, 60, 100));
    app.on_midi(midi(0x91, 63, 100));
    app.on_midi(midi(0x91, 67, 100));
    pump();
    app.on_midi(midi(0xB1, 123, 0));
    pump();
    CHECK_EQ(FakeHost::the().midi_messages(0x80, 4), 3);
    CHECK_EQ(app_engine().midi_notes().sounding(1), 0);
}

TEST(ui_midi_in_cc_16_to_31_set_the_tracks_sixteen_parameters) {
    Strata &app = fresh();
    app.on_midi(midi(0xB2, 16, 5));                // channel 3, CC 16: track 3's slot 0
    app.on_midi(midi(0xB2, 31, 120));              // CC 31: slot 15
    app.on_midi(midi(0xB2, 32, 1));                // past the map: nothing
    app.on_midi(midi(0xB2, 15, 1));
    pump();
    CHECK_EQ(int(app_engine().params(2).v[0]), 5);
    CHECK_EQ(int(app_engine().params(2).v[15]), 120);
    for (int p = 1; p < 15; p++) CHECK_EQ(int(app_engine().params(2).v[p]), p == kLvl ? 127 : 64);
    CHECK_EQ(int(app_engine().params(0).v[0]), 64);
}

TEST(ui_midi_in_program_change_on_the_midi_channel_queues_that_pattern) {
    Strata &app = fresh();
    FakeHost::the().set_midi_channel(5);           // the user's MIDI CH is 6
    app.on_midi(midi(0xC5, 37, 0));                // program 38: bank C, pattern 6
    pump(2);                                       // stopped: a queued change lands at once
    CHECK_EQ(int(app_engine().project().bank), 2);
    CHECK_EQ(int(app_engine().project().slot), 5);

    app.on_midi(midi(0xC0, 0, 0));                 // another channel: not ours
    pump(2);
    CHECK_EQ(int(app_engine().project().bank), 2);
    CHECK_EQ(int(app_engine().project().slot), 5);
}

TEST(ui_machine_encoder_b_sets_the_tracks_midi_out_channel) {
    Strata &app = fresh();
    shift_key(ENAGA_KEY_F8);
    CHECK_EQ(UiProbe::mode(app), int(Mode::machine));
    app.on_encoder(1, +3);
    pump();
    CHECK_EQ(int(app_engine().midi_out(0)), 3);
    app.on_encoder(1, -10);
    pump();
    CHECK_EQ(int(app_engine().midi_out(0)), 0);
    // C and D set nothing here, and do not fall through to track 1's parameters.
    app.on_encoder(2, +5);
    app.on_encoder(3, +5);
    pump();
    for (int p = 0; p < kParams; p++) {
        CHECK_EQ(int(app_engine().params(0).v[p]), p == kLvl ? 127 : 64);
    }
    key(ENAGA_KEY_F4);
}

// PROJECT's slots draw every bank's patterns as a map and the shown bank's as their steps
// (docs/SCREENS.md, "PROJECT"): a pattern written in another bank lights its map cell within the
// eight frames the map takes to go round, and a trig lights its track's row in its tile.
TEST(ui_project_slots_map_every_bank_and_draw_each_patterns_steps) {
    Strata &app = fresh();
    Project &project = app_engine().project_for_load();
    Pattern &far = project.patterns[7][15];                  // H16
    for (int t = 0; t < kTracks; t++) {
        for (int i = 0; i < kStepsPerTrack; i++) far.tracks[t].steps[i].flags = 0;
    }
    const auto px = [](int x, int y) { return int(g_pixels[y * enaga::Canvas::width + x]); };
    const auto frames = [&app](int n) {
        for (int i = 0; i < n; i++) (void)screen_has(app, "");
    };
    key(ENAGA_KEY_F3);
    key(ENAGA_KEY_CLR);                                      // the slots page
    CHECK_EQ(UiProbe::mode(app), int(Mode::project));
    frames(10);
    const int cell_x = 7 * 15 + 1 + 3 * 3;                   // bank H's block, slot 16's cell
    const int cell_y = 46 + 3 * 3;
    CHECK_EQ(px(cell_x, cell_y), 2);                         // empty: dim

    far.tracks[2].steps[4].flags |= kStepTrig;
    frames(10);
    CHECK_EQ(px(cell_x, cell_y), 7);                         // holds a pattern: grey

    // Bank H shown: H16's tile draws track 3's trig in its step's column.
    for (int i = 0; i < 8 && UiProbe::shown_bank(app) != 7; i++) key(ENAGA_KEY_OCTAVE_LEFT);
    CHECK_EQ(UiProbe::shown_bank(app), 7);
    frames(1);
    const int length = int(far.tracks[2].length);
    const int column = length > 16 ? (4 * 16) / length : 4;
    CHECK_EQ(px(3 * 30 + 12 + column, 61 + 3 * 14 + 3 + 2), 8);
    CHECK_EQ(px(3 * 30 + 12 + column, 61 + 3 * 14 + 3 + 1), 0);   // track 2 has none there
    CHECK(screen_has(app, "BANK H"));
    check_layout(app, "PROJECT, bank H");

    far.tracks[2].steps[4].flags = 0;
    for (int i = 0; i < 8 && UiProbe::shown_bank(app) != 0; i++) key(ENAGA_KEY_OCTAVE_RIGHT);
    key(ENAGA_KEY_F4);
}

TEST(ui_layout_machine_with_mid_and_every_midi_out_state) {
    Strata &app = fresh();
    shift_key(ENAGA_KEY_F8);
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::midi));
    pump(2);
    check_layout(app, "MACHINE, MID with MIDI OUT off");
    for (uint8_t channel = 1; channel <= 16; channel++) {
        post_track(Cmd::set_midi_out, 0, channel);
        pump(2);
        check_layout(app, "MACHINE, MID with a MIDI OUT channel");
    }
    for (int machine = 0; machine < int(MachineId::count); machine++) {
        post_track(Cmd::set_machine, 0, uint8_t(machine));
        pump(2);
        check_layout(app, "MACHINE, each machine lit");
    }
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::kick));
    pump(2);
    CHECK(screen_has(app, "KICK: SINE, PITCH SWEEP, CLICK"));   // what the track's is for
    key(ENAGA_KEY_F4);
}

// --- the controls concept (docs/CONTROLS.md) -------------------------------------------------
//
// Built from the SmplTrek's panel: each group of buttons has one job in every mode, FUNC + a
// function key is the label printed under it, the setup actions are in the FUNC menu, and the
// performance pads (printed TRK 1-7) are lit and named on the screen.

namespace {

int pad_level(const Strata &app, int pad) {
    const int r = UiProbe::pad_r(app, pad), g = UiProbe::pad_g(app, pad),
              b = UiProbe::pad_b(app, pad);
    return r > g ? (r > b ? r : b) : (g > b ? g : b);
}

}  // namespace

TEST(ui_home_is_grid_and_a_double_tap_is_keys) {
    Strata &app = fresh();
    key(ENAGA_KEY_F7);
    key(ENAGA_KEY_F4);
    CHECK_EQ(UiProbe::mode(app), int(Mode::grid));    // from anywhere: GRID
    key(ENAGA_KEY_F4);                                 // again at once: KEYS
    CHECK_EQ(UiProbe::mode(app), int(Mode::keys));
    CHECK_EQ(UiProbe::notice(app), "KEYS");
    key(ENAGA_KEY_F4);                                 // from KEYS: GRID
    CHECK_EQ(UiProbe::mode(app), int(Mode::grid));

    // A second press after the double-tap window is just HOME again: a reflex press on GRID
    // stays on GRID.
    pump(500);
    key(ENAGA_KEY_F4);
    CHECK_EQ(UiProbe::mode(app), int(Mode::grid));
    pump(500);
    key(ENAGA_KEY_F4);
    CHECK_EQ(UiProbe::mode(app), int(Mode::grid));
}

TEST(ui_func_keys_follow_their_printed_second_labels) {
    // REC "sampling", PROJECT "pool", HOME "system", MIXER "fx", EDIT "rec src".
    Strata &app = fresh();
    shift_key(ENAGA_KEY_F2);
    CHECK_EQ(UiProbe::mode(app), int(Mode::resample));
    shift_key(ENAGA_KEY_F3);
    CHECK_EQ(UiProbe::mode(app), int(Mode::samples));
    pump_until_idle();
    shift_key(ENAGA_KEY_F4);
    CHECK_EQ(UiProbe::mode(app), int(Mode::menu));
    shift_key(ENAGA_KEY_F4);                           // again: closed, back to SAMPLES
    CHECK_EQ(UiProbe::mode(app), int(Mode::samples));
    shift_key(ENAGA_KEY_F7);
    CHECK_EQ(UiProbe::mode(app), int(Mode::perform));
    shift_key(ENAGA_KEY_F8);
    CHECK_EQ(UiProbe::mode(app), int(Mode::machine));
    key(ENAGA_KEY_F4);
}

TEST(ui_the_menu_scrolls_runs_and_goes_back) {
    Strata &app = fresh();
    key(ENAGA_KEY_F8);                                  // over EDIT
    shift_key(ENAGA_KEY_F4);
    CHECK_EQ(UiProbe::menu_cursor(app), int(kMenuSave));
    key(ENAGA_KEY_UP);                                  // wraps to the last row
    CHECK_EQ(UiProbe::menu_cursor(app), int(kMenuRowCount) - 1);
    key(ENAGA_KEY_DOWN);
    CHECK_EQ(UiProbe::menu_cursor(app), int(kMenuSave));
    app.on_encoder(0, +2);                              // A scrolls too
    CHECK_EQ(UiProbe::menu_cursor(app), 2);

    // The STEP keys and the pad-row and screen keys do nothing under the menu.
    const int trigs_before = locks_on_track(0);
    key(ENAGA_KEY_STEP1 + 3);
    key(ENAGA_KEY_OCTAVE_RIGHT);
    key(ENAGA_KEY_SELECT_RIGHT);
    pump(2);
    CHECK(!trig_at(0, 3));
    CHECK_EQ(locks_on_track(0), trigs_before);
    CHECK_EQ(UiProbe::page(app), 0);
    CHECK_EQ(UiProbe::mode(app), int(Mode::menu));

    // FUNC + CLR / OK are still undo and redo in the menu.
    shift_key(ENAGA_KEY_CLR);
    CHECK_EQ(UiProbe::notice(app), "UNDO");
    CHECK_EQ(UiProbe::mode(app), int(Mode::menu));

    key(ENAGA_KEY_CLR);                                 // back where it opened
    CHECK_EQ(UiProbe::mode(app), int(Mode::edit));
    shift_key(ENAGA_KEY_F4);                            // and it opens on SAVE again
    CHECK_EQ(UiProbe::menu_cursor(app), int(kMenuSave));
    key(ENAGA_KEY_F7);                                  // a mode key leaves it too
    CHECK_EQ(UiProbe::mode(app), int(Mode::mixer));
    key(ENAGA_KEY_F4);
}

TEST(ui_the_track_menu_freeze_row_arms_a_freeze_of_the_selected_track_and_gives_it_back) {
    // FREEZE (dsp/frozen.hpp), in GRID's track menu: the row shows the bars OK records, B and
    // LEFT/RIGHT set the bars, OK arms the freeze, and OK on a frozen or arming track undoes it.
    Strata &app = fresh();
    track_menu_to(kTrackFreeze);                        // track 1
    CHECK(screen_has(app, ">FREEZE"));
    // B walks 1, 2, 4, 8 and round; the length outlives fresh(), so walk to 1 by the notice.
    for (int i = 0; i < 4 && std::strcmp(UiProbe::notice(app), "FREEZE 1 BAR") != 0; i++) {
        app.on_encoder(1, +1);
    }
    CHECK_EQ(UiProbe::notice(app), "FREEZE 1 BAR");
    app.on_encoder(1, +1);
    CHECK_EQ(UiProbe::notice(app), "FREEZE 2 BAR");
    app.on_encoder(1, -1);
    CHECK_EQ(UiProbe::notice(app), "FREEZE 1 BAR");
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "ARMED: PRESS PLAY");
    CHECK_EQ(app_storage().freezing_track(), 0);
    CHECK(UiProbe::track_menu(app));                    // the menu stays, the row says WAIT
    pump(2);
    CHECK(screen_has(app, "WAIT"));
    key(ENAGA_KEY_OK);                                  // again: the take is dropped
    CHECK_EQ(UiProbe::notice(app), "UNFROZEN");
    pump(2);
    CHECK_EQ(app_storage().freezing_track(), -1);
    CHECK_EQ(int(app_engine().status().resample_state.load(std::memory_order_relaxed)), 0);

    // A MID track has nothing to freeze.
    post_cmd(Cmd::set_machine, uint8_t(MachineId::midi));          // track 1
    pump(2);
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "MID HAS NO AUDIO");
    CHECK_EQ(app_storage().freezing_track(), -1);
    post_cmd(Cmd::set_machine, uint8_t(MachineId::kick));
    pump(2);
    key(ENAGA_KEY_CLR);
}

// RELOAD SAMPLE, in GRID's track menu: a track with no sample says so; one with a sample loads.
TEST(ui_the_track_menu_reload_sample_row_reloads_the_selected_track) {
    Strata &app = fresh();
    track_menu_to(kTrackSample);
    CHECK(screen_has(app, ">RELOAD SAMPLE"));
    check_layout(app, "track menu, RELOAD SAMPLE");
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "NO SAMPLE");        // a kick has no sample
    CHECK(UiProbe::track_menu(app));
    key(ENAGA_KEY_CLR);
    CHECK(!UiProbe::track_menu(app));
}

TEST(ui_layout_a_frozen_track_says_so_on_edit_and_in_the_menu) {
    // Frozen is the audio side's word (Status::frozen); set by hand here, as the late stream is.
    Strata &app = fresh();
    Status &status = const_cast<Status &>(UiProbe::engine(app).status());
    status.frozen.store(1u, std::memory_order_relaxed);
    key(ENAGA_KEY_F8);
    pump(400);
    check_layout(app, "EDIT, frozen");
    track_menu_to(kTrackFreeze);
    pump(400);
    CHECK(screen_has(app, "ON"));
    check_layout(app, "track menu, FREEZE on");
    key(ENAGA_KEY_CLR);
    status.frozen.store(0u, std::memory_order_relaxed);
    key(ENAGA_KEY_F4);
}

// 16th-note triplets: SPEED one step faster than 1 is 3/2, a step every 16 ticks, and each
// press logs its speed for tests/scenario_triplets.sh.
TEST(ui_track_speed_reaches_the_triplet_speed_between_2_and_1) {
    fresh();
    FakeHost &host = FakeHost::the();
    const Pattern &pattern = app_engine().pattern();
    CHECK_EQ(int(pattern.tracks[0].speed), int(Speed::x1));
    track_menu_to(kTrackSpeed);
    key(ENAGA_KEY_LEFT);
    pump(2);
    CHECK_EQ(int(pattern.tracks[0].speed), int(Speed::x3_2));
    CHECK(host.logged("T1 SPEED 3/2"));
    key(ENAGA_KEY_LEFT);
    pump(2);
    CHECK_EQ(int(pattern.tracks[0].speed), int(Speed::x2));
    key(ENAGA_KEY_RIGHT);
    pump(2);
    CHECK_EQ(int(pattern.tracks[0].speed), int(Speed::x3_2));
}

TEST(ui_the_menu_setting_rows_change_with_left_right_b_and_ok) {
    Strata &app = fresh();
    const Pattern &pattern = app_engine().pattern();

    // SPEED, in GRID's track menu: the selected track's, X1 to the right is slower.
    const uint8_t speed = pattern.tracks[0].speed;
    track_menu_to(kTrackSpeed);
    key(ENAGA_KEY_RIGHT);
    pump(2);
    CHECK(pattern.tracks[0].speed != speed);
    key(ENAGA_KEY_LEFT);
    pump(2);
    CHECK_EQ(int(pattern.tracks[0].speed), int(speed));
    // OK steps forward and goes round, so one key reaches every speed.
    for (int i = 0; i < int(Speed::count); i++) {
        key(ENAGA_KEY_OK);
        pump(2);
    }
    CHECK_EQ(int(pattern.tracks[0].speed), int(speed));

    // AUTO-FILL wraps OFF 4 8 16.
    key(ENAGA_KEY_CLR);
    menu_to(kMenuAutofill);
    const int fill = int(app_engine().auto_fill());
    app.on_encoder(1, +1);                               // B, like RIGHT
    pump(2);
    CHECK_EQ(int(app_engine().auto_fill()), (fill + 1) % int(AutoFill::count));
    key(ENAGA_KEY_LEFT);
    pump(2);
    CHECK_EQ(int(app_engine().auto_fill()), fill);

    // QUANTIZE, by fives.
    key(ENAGA_KEY_UP);
    CHECK_EQ(UiProbe::menu_cursor(app), int(kMenuQuantize));
    const int q = UiProbe::quantize(app);
    key(q >= 100 ? ENAGA_KEY_LEFT : ENAGA_KEY_RIGHT);
    pump(2);
    CHECK_EQ(UiProbe::quantize(app), q >= 100 ? q - 5 : q + 5);
    key(q >= 100 ? ENAGA_KEY_RIGHT : ENAGA_KEY_LEFT);
    pump(2);
    CHECK_EQ(UiProbe::quantize(app), q);

    // An action row ignores LEFT and RIGHT.
    key(ENAGA_KEY_CLR);
    menu_to(kMenuReload);
    key(ENAGA_KEY_RIGHT);
    pump(2);
    CHECK(!app_storage().loading_project());
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

TEST(ui_the_menu_reaches_kits_projects_and_save_as) {
    Strata &app = fresh();
    menu_run(kMenuKits);
    CHECK_EQ(UiProbe::mode(app), int(Mode::kit));
    pump_until_idle();

    menu_run(kMenuOpen);
    CHECK_EQ(UiProbe::mode(app), int(Mode::project));
    CHECK_EQ(UiProbe::project_page(app), 4);            // PROJECTS
    pump_until_idle();

    menu_run(kMenuSaveAs);
    CHECK(UiProbe::name_entry_open(app));
    key(ENAGA_KEY_CLR);                                  // cancel the entry
    CHECK(!UiProbe::name_entry_open(app));
    pump_until_idle();

    key(ENAGA_KEY_SELECT_LEFT);
    for (int i = 0; i < 4; i++) key(ENAGA_KEY_SELECT_LEFT);
    CHECK_EQ(UiProbe::project_page(app), 0);
    key(ENAGA_KEY_F4);
}

TEST(ui_each_button_group_has_one_job_in_project) {
    // The screen keys turn PROJECT's pages; the pad-row keys pick the bank the STEP keys mean.
    Strata &app = fresh();
    key(ENAGA_KEY_F3);
    CHECK_EQ(UiProbe::project_page(app), 0);
    const int bank = UiProbe::shown_bank(app);
    key(ENAGA_KEY_OCTAVE_RIGHT);
    CHECK_EQ(UiProbe::shown_bank(app), (bank + 1) % 8);
    CHECK_EQ(UiProbe::project_page(app), 0);
    CHECK_EQ(UiProbe::notice(app)[0], 'B');
    key(ENAGA_KEY_OCTAVE_LEFT);
    CHECK_EQ(UiProbe::shown_bank(app), bank);
    key(ENAGA_KEY_SELECT_RIGHT);
    CHECK_EQ(UiProbe::project_page(app), 1);
    CHECK_EQ(UiProbe::shown_bank(app), bank);
    key(ENAGA_KEY_SELECT_LEFT);
    CHECK_EQ(UiProbe::project_page(app), 0);
    key(ENAGA_KEY_F4);
}

TEST(ui_keys_and_grid_screen_keys_turn_the_knob_page) {
    Strata &app = fresh();
    const int before = UiProbe::param_page(app);
    open_keys();
    const int track = UiProbe::selected(app);
    key(ENAGA_KEY_SELECT_RIGHT);
    CHECK_EQ(UiProbe::param_page(app), (before + 1) % kEditPages);
    CHECK_EQ(UiProbe::selected(app), track);              // no longer the track
    key(ENAGA_KEY_SELECT_LEFT);
    CHECK_EQ(UiProbe::param_page(app), before);
    key(ENAGA_KEY_F4);
}

TEST(ui_pad_row_keys_do_nothing_where_the_step_keys_never_change) {
    // KIT: the STEP keys are always the sixteen slots, so the pad-row keys are not passed on to
    // a GRID that is not on screen. FUNC + them is still the track's length, as everywhere.
    Strata &app = fresh();
    const int length = int(app_engine().pattern().tracks[0].length);
    menu_run(kMenuKits);
    pump_until_idle();
    key(ENAGA_KEY_OCTAVE_RIGHT);
    shift_key(ENAGA_KEY_OCTAVE_LEFT);
    pump(2);
    CHECK_EQ(UiProbe::page(app), 0);
    CHECK_EQ(int(app_engine().pattern().tracks[0].length), length - 1);
    CHECK_EQ(UiProbe::mode(app), int(Mode::kit));
    key(ENAGA_KEY_F4);
}

TEST(ui_perform_pad_row_keys_are_the_step_page_and_arrows_pick_the_macro) {
    Strata &app = fresh();
    shift_key(ENAGA_KEY_F7);
    const int macro = UiProbe::macro_selected(app);
    key(ENAGA_KEY_OCTAVE_RIGHT);
    CHECK_EQ(UiProbe::macro_selected(app), macro);
    CHECK_EQ(UiProbe::page(app), 1);                       // the STEP keys are steps (D12)
    key(ENAGA_KEY_OCTAVE_LEFT);
    key(ENAGA_KEY_RIGHT);
    CHECK_EQ(UiProbe::macro_selected(app), (macro + 1) % 4);
    key(ENAGA_KEY_LEFT);
    key(ENAGA_KEY_F4);
}

TEST(ui_the_performance_pads_are_lit_and_named) {
    Strata &app = fresh();
    pump(2);
    // Every one of the seven is lit, dim, while nothing is held.
    for (int pad = 1; pad <= 13; pad += 2) {
        CHECK(pad_level(app, pad) > 0);
        CHECK(pad_level(app, pad) <= 2);
    }

    app.on_pad_press(1, 100);                             // FILL
    pump(2);
    CHECK(pad_level(app, 1) >= 8);
    CHECK_EQ(UiProbe::notice(app), "FILL");
    app.on_pad_release(1);
    pump(2);
    CHECK(pad_level(app, 1) <= 2);

    app.on_pad_press(5, 100);                             // MUTE MODE stays bright while on
    app.on_pad_release(5);
    pump(2);
    CHECK(pad_level(app, 5) >= 8);
    app.on_pad_press(5, 100);
    app.on_pad_release(5);
    pump(2);
    CHECK(pad_level(app, 5) <= 2);

    app.on_pad_press(11, 100);                            // THROW
    CHECK_EQ(UiProbe::notice(app), "THROW DELAY");
    pump(2);
    CHECK(pad_level(app, 11) >= 8);
    app.on_pad_release(11);

    app.on_pad_press(7, 100);                             // SCENE A
    CHECK_EQ(UiProbe::notice(app), "SCENE A: STEP PICKS");
    app.on_pad_release(7);

    for (int i = 0; i < 16; i += 4) { step_down(i); step_up(i); }   // something to mutate
    pump(4);
    app.on_pad_press(13, 100);                            // MUTATE: names what it did
    app.on_pad_release(13);
    pump(2);
    CHECK(std::strncmp(UiProbe::notice(app), "MUTATE T1 ", 10) == 0);
    CHECK(pad_level(app, 13) >= 8);                       // pending: OK keeps, CLR reverts
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK(pad_level(app, 13) <= 2);

    check_layout(app, "GRID after the performance pads");
    key(ENAGA_KEY_F4);
}

TEST(ui_the_mode_keys_light_where_you_are) {
    Strata &app = fresh();
    pump(2);
    CHECK(UiProbe::key_green(app, ENAGA_KEY_F4) > 0);    // GRID: HOME green
    CHECK_EQ(int(UiProbe::key_red(app, ENAGA_KEY_F4)), 0);
    open_keys();
    pump(2);
    CHECK(UiProbe::key_green(app, ENAGA_KEY_F4) > 0);    // KEYS: amber
    CHECK(UiProbe::key_red(app, ENAGA_KEY_F4) > 0);
    shift_key(ENAGA_KEY_F4);
    pump(2);
    CHECK(UiProbe::key_red(app, ENAGA_KEY_F4) > 0);      // the menu: red
    CHECK_EQ(int(UiProbe::key_green(app, ENAGA_KEY_F4)), 0);
    key(ENAGA_KEY_CLR);
    shift_key(ENAGA_KEY_F7);
    pump(2);
    CHECK(UiProbe::key_red(app, ENAGA_KEY_F7) > 0);      // PERFORM: MIXER red
    key(ENAGA_KEY_F7);
    pump(2);
    CHECK(UiProbe::key_green(app, ENAGA_KEY_F7) > 0);
    CHECK_EQ(int(UiProbe::key_red(app, ENAGA_KEY_F7)), 0);
    shift_key(ENAGA_KEY_F2);
    pump(2);
    CHECK(UiProbe::key_green(app, ENAGA_KEY_F2) > 0);    // RESAMPLE: REC green
    app.on_key(ENAGA_KEY_F1, true);
    pump(2);
    CHECK(UiProbe::key_green(app, ENAGA_KEY_F1) > 0);    // FUNC lit while held
    app.on_key(ENAGA_KEY_F1, false);
    pump(2);
    CHECK_EQ(int(UiProbe::key_green(app, ENAGA_KEY_F1)), 0);
    key(ENAGA_KEY_F4);
}

TEST(ui_func_held_alone_shows_the_help_and_a_chord_does_not) {
    Strata &app = fresh();
    app.on_key(ENAGA_KEY_F1, true);
    pump(100);
    CHECK(!UiProbe::func_help(app));                     // not at once: a chord is quick
    pump(600);
    CHECK(UiProbe::func_help(app));
    check_layout(app, "FUNC help");
    app.on_key(ENAGA_KEY_F1, false);
    CHECK(!UiProbe::func_help(app));

    // FUNC + a key (here a pad mute) means the hand knew: no help however long FUNC stays down.
    app.on_key(ENAGA_KEY_F1, true);
    app.on_pad_press(2, 100);
    app.on_pad_release(2);
    pump(800);
    CHECK(!UiProbe::func_help(app));
    app.on_key(ENAGA_KEY_F1, false);
    pump(2);
    app.on_key(ENAGA_KEY_F1, true);                      // and the mute back
    app.on_pad_press(2, 100);
    app.on_pad_release(2);
    app.on_key(ENAGA_KEY_F1, false);
    pump(4);
    key(ENAGA_KEY_F4);
}

TEST(ui_a_quick_tap_of_func_alone_names_the_help) {
    // Usability review, 2026-11-28: nothing on the panel said the help exists. A tap of FUNC
    // with nothing else pressed says how to get it; a chord, a long hold (the help itself) or
    // a notice already up says nothing.
    Strata &app = fresh();
    auto quiet = [&]() {                                 // a known notice, then let it fade
        key(ENAGA_KEY_F2);
        key(ENAGA_KEY_F2);
        CHECK_EQ(UiProbe::notice(app), "REC OFF");
        g_ms += 4000;
        pump(2);
    };
    auto said_help = [&]() {
        const char *now = UiProbe::notice(app);
        return now != nullptr && std::strcmp(now, "HOLD FUNC: HELP") == 0;
    };
    key(ENAGA_KEY_F4);
    quiet();
    app.on_key(ENAGA_KEY_F1, true);
    pump(20);
    app.on_key(ENAGA_KEY_F1, false);
    CHECK(said_help());
    check_layout(app, "the FUNC tap's notice");

    quiet();
    shift_key(ENAGA_KEY_F7);                             // a chord says nothing of the help
    CHECK(!said_help());
    key(ENAGA_KEY_F4);

    quiet();
    app.on_key(ENAGA_KEY_F1, true);                      // held long: the help, then nothing
    pump(700);
    CHECK(UiProbe::func_help(app));
    app.on_key(ENAGA_KEY_F1, false);
    CHECK(!said_help());

    quiet();
    key(ENAGA_KEY_F2);                                   // a notice up (REC ON) stays
    app.on_key(ENAGA_KEY_F1, true);
    pump(20);
    app.on_key(ENAGA_KEY_F1, false);
    CHECK_EQ(UiProbe::notice(app), "REC ON");
    key(ENAGA_KEY_F2);
}

// The help is for the screen that is up (Roland, 2026-11-23; core/help.hpp): its own page
// first, and the screen keys or LEFT/RIGHT, with FUNC still held, turn the pages without
// touching the screen's own.
namespace {

void hold_func(Strata &app) {
    app.on_key(ENAGA_KEY_F1, true);
    pump(700);
    CHECK(UiProbe::func_help(app));
}

void let_go_of_func(Strata &app) {
    app.on_key(ENAGA_KEY_F1, false);
    CHECK(!UiProbe::func_help(app));
}

// Every page of the help on the screen that is up, through the layout check, turning with
// RIGHT. Ends on the page it started on, so it can be called twice in a row.
void check_help_layout(Strata &app, const char *where) {
    hold_func(app);
    for (int p = 0; p < 12; p++) {
        check_layout(app, where);
        if (screen_has(app, "PAGE 1/") && p > 0) break;   // round again: every page seen
        key(ENAGA_KEY_RIGHT);
        CHECK(UiProbe::func_help(app));
    }
    let_go_of_func(app);
}

}  // namespace

TEST(ui_the_func_help_is_for_the_screen_that_is_up) {
    Strata &app = fresh();
    key(ENAGA_KEY_F4);                                   // GRID, a kick on track 1
    hold_func(app);
    CHECK(screen_has(app, "GRID SRC KCK"));
    CHECK(screen_has(app, "B FMA FM AMOUNT"));
    CHECK(screen_has(app, "PAGE 1/13"));
    CHECK(!screen_has(app, "FUNC + KEY:"));

    // LEFT/RIGHT turn the help's pages while FUNC is held, and not GRID's step page or knob
    // page.
    const int knob_page = UiProbe::param_page(app);
    const int step_page = UiProbe::page(app);
    key(ENAGA_KEY_RIGHT);
    CHECK(UiProbe::func_help(app));
    CHECK_EQ(UiProbe::page(app), step_page);
    CHECK(screen_has(app, "STEPS:"));
    CHECK(screen_has(app, "PAGE 2/13"));
    CHECK_EQ(UiProbe::param_page(app), knob_page);
    // LEFT goes back, and round: the last page is the performance mixer's slots, the upper pads
    // two before it.
    key(ENAGA_KEY_LEFT);
    key(ENAGA_KEY_LEFT);
    CHECK(UiProbe::func_help(app));
    CHECK(screen_has(app, "VALUE FX STEPS:"));
    key(ENAGA_KEY_LEFT);
    CHECK(screen_has(app, "VALUE FX MIXER:"));
    key(ENAGA_KEY_LEFT);
    CHECK(screen_has(app, "UPPER PADS TRK1-7:"));
    key(ENAGA_KEY_LEFT);
    key(ENAGA_KEY_LEFT);
    CHECK(screen_has(app, "FUNC + KEY:"));
    CHECK(screen_has(app, "MIXER  PERFORM"));
    CHECK_EQ(UiProbe::param_page(app), knob_page);
    CHECK_EQ(UiProbe::mode(app), int(Mode::grid));
    let_go_of_func(app);
    // The next hold opens on the screen's own page again.
    hold_func(app);
    CHECK(screen_has(app, "GRID SRC KCK"));
    let_go_of_func(app);

    // FUNC + a screen key is TRANSPOSE, before the help is up or after: it never turns the
    // help's pages, and the help stays away once it has been pressed.
    app.on_key(ENAGA_KEY_F1, true);
    key(ENAGA_KEY_SELECT_RIGHT);
    pump(800);
    CHECK(!UiProbe::func_help(app));
    CHECK_EQ(int(UiProbe::engine(app).transpose()), 1);
    app.on_key(ENAGA_KEY_F1, false);
    hold_func(app);
    key(ENAGA_KEY_SELECT_LEFT);
    CHECK(!UiProbe::func_help(app));
    pump(2);
    CHECK_EQ(int(UiProbe::engine(app).transpose()), 0);
    let_go_of_func(app);

    // EDIT names its page and machine; the snare's knobs are the snare's.
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::snare));
    pump(4);
    key(ENAGA_KEY_F8);
    hold_func(app);
    CHECK(screen_has(app, "EDIT SRC SNR"));
    CHECK(screen_has(app, "B SNP SNAPPY"));
    CHECK(screen_has(app, "PUSH A     NOTE VIEW"));
    let_go_of_func(app);

    // MIXER: the page that is up, the duck's here.
    mixer_page(app, 4);
    hold_func(app);
    CHECK(screen_has(app, "MIXER DUCK:"));
    CHECK(screen_has(app, "A SRC SOURCE TRACK"));
    let_go_of_func(app);
    CHECK_EQ(UiProbe::mixer_bank(app), 4);

    // PERFORM, then MACRO LEARN from it: EDIT's help says what a push does now.
    shift_key(ENAGA_KEY_F7);
    CHECK_EQ(UiProbe::mode(app), int(Mode::perform));
    hold_func(app);
    CHECK(screen_has(app, "PUSH A-D   LEARN"));
    let_go_of_func(app);
    key(ENAGA_KEY_PUSH_B);
    CHECK_EQ(UiProbe::macro_learn(app), 1);
    hold_func(app);
    CHECK(screen_has(app, "MACRO LEARN:"));
    let_go_of_func(app);
    key(ENAGA_KEY_CLR);                                  // LEARN ends
    CHECK_EQ(UiProbe::macro_learn(app), -1);

    // The step page (hold STEP + OK).
    key(ENAGA_KEY_F4);
    step_down(2);
    key(ENAGA_KEY_OK);
    step_up(2);
    CHECK(UiProbe::step_page(app));
    hold_func(app);
    CHECK(screen_has(app, "STEP PAGE:"));
    let_go_of_func(app);
    key(ENAGA_KEY_CLR);
    post_track(Cmd::set_machine, 0, 0);
    pump(4);
    key(ENAGA_KEY_F4);
}

TEST(ui_layout_every_page_of_the_func_help) {
    Strata &app = fresh();
    worst_case_content(app);
    key(ENAGA_KEY_F4);
    for (int page = 0; page < kEditPages; page++) {      // GRID, on each EDIT page A-D turn
        check_help_layout(app, "help on GRID");
        key(ENAGA_KEY_SELECT_RIGHT);
    }
    for (int machine = 0; machine < int(MachineId::count); machine++) {
        post_track(Cmd::set_machine, 0, uint8_t(machine));
        pump(4);
        key(ENAGA_KEY_F8);
        for (int page = 0; page < kEditPages; page++) {
            check_help_layout(app, machine_name(uint8_t(machine)));
            key(ENAGA_KEY_SELECT_RIGHT);
        }
    }
    post_track(Cmd::set_machine, 0, 0);
    pump(4);
    for (int page = 0; page < kMixerPageCount; page++) {
        mixer_page(app, page);
        check_help_layout(app, "help on MIXER");
    }
    shift_key(ENAGA_KEY_F7);
    check_help_layout(app, "help on PERFORM");
    key(ENAGA_KEY_PUSH_A);                               // MACRO LEARN
    check_help_layout(app, "help in MACRO LEARN");
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
    key(ENAGA_KEY_F4);                                   // HOME twice: KEYS
    if (UiProbe::mode(app) != int(Mode::keys)) key(ENAGA_KEY_F4);
    check_help_layout(app, "help on KEYS");
    key(ENAGA_KEY_F4);
    step_down(2);
    key(ENAGA_KEY_OK);
    step_up(2);
    check_help_layout(app, "help on the STEP PAGE");
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F3);
    for (int page = 0; page < 5; page++) {               // PROJECT CHAIN PATTERN SETUP PROJECTS
        check_help_layout(app, "help on PROJECT");
        key(ENAGA_KEY_SELECT_RIGHT);
    }
    shift_key(ENAGA_KEY_F8);
    check_help_layout(app, "help on MACHINE");
    shift_key(ENAGA_KEY_F8);
    check_help_layout(app, "help on KIT");
    shift_key(ENAGA_KEY_F2);
    check_help_layout(app, "help on RESAMPLE");
    shift_key(ENAGA_KEY_F3);
    check_help_layout(app, "help on SAMPLES");
    key(ENAGA_KEY_F8);
    key(ENAGA_KEY_OK);                                   // a kick: SOUNDS
    CHECK_EQ(UiProbe::mode(app), int(Mode::sounds));
    check_help_layout(app, "help on SOUNDS");
    shift_key(ENAGA_KEY_F4);
    CHECK_EQ(UiProbe::mode(app), int(Mode::menu));
    check_help_layout(app, "help on the FUNC menu");
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

TEST(ui_layout_the_func_menu) {
    Strata &app = fresh();
    worst_case_content(app);
    shift_key(ENAGA_KEY_F4);
    check_layout(app, "FUNC menu, top");
    for (int i = 0; i < kMenuRowCount; i++) {
        key(ENAGA_KEY_DOWN);
        check_layout(app, "FUNC menu, scrolled");
        // Project-wide rows only: the selected track's are in GRID's track menu.
        CHECK(!screen_has(app, "SPEED"));
        CHECK(!screen_has(app, "FREEZE"));
        CHECK(!screen_has(app, "RELOAD SAMPLE"));
    }
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

TEST(ui_layout_the_track_menu) {
    Strata &app = fresh();
    worst_case_content(app);
    track_menu_to(kTrackGenerate);
    check_layout(app, "track menu, top");
    for (int i = 0; i < kTrackRowCount; i++) {
        key(ENAGA_KEY_DOWN);
        check_layout(app, "track menu, scrolled");
    }
    for (int t = 0; t < kTracks; t++) {                  // TYPE, SPEED and PLAY at every value
        track_menu_to(kTrackType);
        for (int i = 0; i < int(GenType::count); i++) {
            key(ENAGA_KEY_OK);
            pump(2);
            check_layout(app, "track menu, TYPE");
        }
        key(ENAGA_KEY_CLR);
        track_menu_to(kTrackSpeed);
        for (int i = 0; i < int(Speed::count); i++) {
            key(ENAGA_KEY_OK);
            pump(2);
            check_layout(app, "track menu, SPEED");
        }
        key(ENAGA_KEY_DOWN);
        for (int i = 0; i < int(PlayMode::count); i++) {
            key(ENAGA_KEY_OK);
            pump(2);
            check_layout(app, "track menu, PLAY");
        }
        key(ENAGA_KEY_CLR);
        key(ENAGA_KEY_DOWN);                              // next track (GRID rows)
    }
    key(ENAGA_KEY_F4);
}

// --- the control audit: does every input show that it did something? ------------------------
//
// Roland pressed upper pad 7 on the unit and saw nothing happen. It had worked -- a velocity
// mutation of the selected track, named for a second and a half by a bare "VELOCITY" -- and
// nothing on the panel said so. So this walks every mode, presses every key, knob, knob push and
// pad in it, plain and with FUNC, and checks that the SCREEN or an LED changes, while the input
// is held or after it is let go. Sound alone does not count: on a stopped box, or on a part that
// is quiet, it is not there.

namespace {

struct Look {
    uint32_t screen;      // the pixels and every string drawn, hashed
    uint32_t leds;        // every LED level, hashed
};

uint32_t fnv(uint32_t h, const void *data, size_t size) {
    const auto *p = static_cast<const uint8_t *>(data);
    for (size_t i = 0; i < size; i++) h = (h ^ p[i]) * 16777619u;
    return h;
}

Look look(Strata &app) {
    FakeHost &host = FakeHost::the();
    enaga::Canvas canvas(g_pixels);
    host.clear_text();
    app.draw(canvas);
    // The frame's master meter (x 126-127, rows 10-117) is a live reading, like a clock: a
    // level falling or a held peak running out is not an answer to the input, so it is left out.
    for (int y = 10; y <= 117; y++) {
        g_pixels[y * enaga::Canvas::width + 126] = 0;
        g_pixels[y * enaga::Canvas::width + 127] = 0;
    }
    Look out{2166136261u, 2166136261u};
    out.screen = fnv(out.screen, g_pixels, sizeof g_pixels);
    for (int i = 0; i < host.text_count(); i++) {
        const auto &d = host.text_draw(i);
        // SETUP's draw time is a live reading too (count_draw_time).
        if (std::strncmp(d.text, "DRW ", 4) == 0) continue;
        out.screen = fnv(out.screen, d.text, std::strlen(d.text));
        out.screen = fnv(out.screen, &d.x, sizeof d.x);
        out.screen = fnv(out.screen, &d.y, sizeof d.y);
    }
    for (int a = 0; a < int(ENAGA_LED_COUNT); a++) {
        const FakeHost::LedLevel level = host.led(a);
        out.leds = fnv(out.leds, &level, sizeof level);
    }
    return out;
}

bool same(const Look &a, const Look &b) { return a.screen == b.screen && a.leds == b.leds; }


enum Screen { s_grid, s_keys, s_edit, s_machine, s_kit, s_mixer, s_perform, s_project, s_chain,
              s_pattern, s_setup, s_projects, s_resample, s_menu, s_sounds, s_launch, s_section,
              s_count };

const char *screen_name(int s) {
    static const char *names[] = {"GRID", "KEYS", "EDIT", "MACHINE", "KIT", "MIXER", "PERFORM",
                                  "PROJECT", "CHAIN", "PATTERN", "SETUP", "PROJECTS",
                                  "RESAMPLE", "MENU", "SOUNDS", "LAUNCH", "SECTION"};
    return names[s];
}

void enter(Strata &app, int s) {
    switch (s) {
        case s_grid: key(ENAGA_KEY_F4); break;
        case s_keys: open_keys(); break;
        case s_menu: key(ENAGA_KEY_F4); shift_key(ENAGA_KEY_F4); break;   // over GRID
        case s_edit:
            key(ENAGA_KEY_F8);
            while (UiProbe::param_page(app) != 0) key(ENAGA_KEY_SELECT_RIGHT);   // SRC
            break;
        case s_machine: shift_key(ENAGA_KEY_F8); break;
        case s_kit:
            shift_key(ENAGA_KEY_F8);
            shift_key(ENAGA_KEY_F8);
            key(ENAGA_KEY_STEP1);              // the cursor on slot 1: it outlives fresh()
            break;
        case s_mixer: mixer_page(app, 0); break;     // the faders, whatever was open last
        case s_perform: shift_key(ENAGA_KEY_F7); break;
        case s_resample:
            shift_key(ENAGA_KEY_F2);
            // From LINE, every time: B walks the sources and the walk outlives fresh(), and on
            // the master or a track (past HI-Z) C has nothing to set.
            for (int i = 0; i < kTakeSourceChoices; i++) app.on_encoder(1, -1);
            app.on_encoder(1, +1);
            break;
        case s_sounds: key(ENAGA_KEY_F8); key(ENAGA_KEY_OK); break;   // track 1, the kick
        case s_launch:                         // PROJECT twice, from GRID
            key(ENAGA_KEY_F4);
            key(ENAGA_KEY_F3);
            key(ENAGA_KEY_F3);
            break;
        case s_section:                        // CHAIN, OK for an entry, push A
            enter(app, s_chain);
            key(ENAGA_KEY_OK);
            pump(2);
            key(ENAGA_KEY_PUSH_A);
            break;
        default:
            key(ENAGA_KEY_F3);
            // docs/CONTROLS.md: the screen keys walk PROJECT's pages, the pad-row keys the bank.
            for (int i = 0; i < 6; i++) key(ENAGA_KEY_SELECT_LEFT);   // the slots, first
            for (int i = 0; i < 8 && UiProbe::shown_bank(app) != 0; i++) key(ENAGA_KEY_OCTAVE_RIGHT);
            for (int i = s_project; i < s; i++) key(ENAGA_KEY_SELECT_RIGHT);
            break;
    }
    (void)app;
}

// Hold the screen still before a probe, so nothing moving on its own is taken for an answer:
// every notice from getting here faded, the track-select note's tail cut (MIXER's PEAK falls
// with it), and the card read KIT starts with finished.
void settle_screen(int s) {
    post_cmd(Cmd::stop, 1);                // a = 1 cuts (it was c = 1, a release: see fresh())
    pump(2);
    // KIT reads its sixteen slots and the eight song kits from the card a pass at a time, and
    // says READING KITS until all are in, not only the eight on its first page.
    for (int i = 0; (s == s_kit || s == s_section) && i < 2000; i++) {
        bool reading = false;
        for (int k = 0; k < Storage::kKitBrowserSlots; k++) {
            reading = reading || app_storage().kit_slot(k).state == Storage::SlotState::unknown;
        }
        if (!reading) break;
        pump();
    }
    // MIXER draws the master PEAK, which moves with whatever is still ringing -- and the master
    // delay is silent BETWEEN its repeats, so it has to stay at 0 for a run of blocks (the same
    // reasoning as tests/apprig.hpp's settle()).
    for (int i = 0, quiet = 0; s == s_mixer && i < 8000 && quiet < 400; i++) {
        pump();
        quiet = app_engine().status().peak_milli.load(std::memory_order_relaxed) == 0 ? quiet + 1
                                                                                      : 0;
    }
    g_ms += 4000;
    pump(2);
}

// A track with something on it, so that a mutation, a copy or a clear has material.
void some_content() {
    for (int i = 0; i < 16; i += 2) {
        step_down(i);
        step_up(i);
    }
    pump(4);
}

enum Input { in_key, in_turn_up, in_turn_down, in_pad, in_none };

struct Probe {
    Input kind;
    int id;
    const char *name;
};

const Probe kProbes[] = {
    {in_key, ENAGA_KEY_PUSH_A, "PUSH A"}, {in_key, ENAGA_KEY_PUSH_B, "PUSH B"},
    {in_key, ENAGA_KEY_PUSH_C, "PUSH C"}, {in_key, ENAGA_KEY_PUSH_D, "PUSH D"},
    {in_key, ENAGA_KEY_PUSH_VALUE, "PUSH VALUE"},
    {in_key, ENAGA_KEY_SELECT_LEFT, "SEL LEFT"}, {in_key, ENAGA_KEY_SELECT_RIGHT, "SEL RIGHT"},
    {in_key, ENAGA_KEY_OCTAVE_LEFT, "OCT LEFT"}, {in_key, ENAGA_KEY_OCTAVE_RIGHT, "OCT RIGHT"},
    {in_key, ENAGA_KEY_UP, "UP"}, {in_key, ENAGA_KEY_DOWN, "DOWN"},
    {in_key, ENAGA_KEY_LEFT, "LEFT"}, {in_key, ENAGA_KEY_RIGHT, "RIGHT"},
    {in_key, ENAGA_KEY_OK, "OK"}, {in_key, ENAGA_KEY_CLR, "CLR"},
    {in_key, ENAGA_KEY_F2, "REC"}, {in_key, ENAGA_KEY_F5, "PLAY"}, {in_key, ENAGA_KEY_F6, "STOP"},
    {in_key, ENAGA_KEY_STEP1 + 1, "STEP 2"},
    {in_turn_up, 0, "A+"}, {in_turn_up, 1, "B+"}, {in_turn_up, 2, "C+"}, {in_turn_up, 3, "D+"},
    {in_turn_up, 4, "VALUE+"},
    {in_turn_down, 0, "A-"}, {in_turn_down, 4, "VALUE-"},
    {in_pad, 2, "LOWER 2"},
    {in_pad, 1, "UPPER 1"}, {in_pad, 3, "UPPER 2"}, {in_pad, 5, "UPPER 3"},
    {in_pad, 7, "UPPER 4"}, {in_pad, 9, "UPPER 5"}, {in_pad, 11, "UPPER 6"},
    {in_pad, 13, "UPPER 7"},
};

void press(Strata &app, const Probe &p, bool down) {
    switch (p.kind) {
        case in_key: app.on_key(p.id, down); break;
        // A short turn, three clicks: one click of a 0-127 value can be less than a pixel of a
        // bar, and nobody turns a knob one click to find out what it does.
        case in_turn_up: if (down) app.on_encoder(p.id, +3); break;
        case in_turn_down: if (down) app.on_encoder(p.id, -3); break;
        case in_pad:
            if (down) app.on_pad_press(p.id, 100);
            else app.on_pad_release(p.id);
            break;
        case in_none:
            break;
    }
}

// Does this input, in this screen, change what is visible? Held, and after it is let go.
bool visible(int s, const Probe &p, bool func) {
    Strata &app = fresh();
    some_content();
    if (s == s_projects) two_projects();
    enter(app, s);
    settle_screen(s);
    // FUNC goes down after the screen has settled and a moment before the probe, well inside
    // the 0.6 s that FUNC held alone takes to show its help (which any input then takes away,
    // and so would pass for an answer).
    if (func) app.on_key(ENAGA_KEY_F1, true);
    pump(1);
    const Look before = look(app);
    press(app, p, true);
    pump(3);
    const Look held = look(app);
    press(app, p, false);
    pump(3);
    const Look after = look(app);
    if (func) app.on_key(ENAGA_KEY_F1, false);
    // A name entry the probe opened (PROJECTS: FUNC + DOWN, push B) takes every key until it
    // closes, and the app's UI state outlives fresh(): close it, or every later probe types.
    if (UiProbe::name_entry_open(app)) {
        app.on_key(ENAGA_KEY_CLR, true);
        app.on_key(ENAGA_KEY_CLR, false);
    }
    return !same(before, held) || !same(before, after);
}

}  // namespace

namespace {

// The inputs that are ALLOWED to change nothing visible, each for a reason. Anything else that
// does is a key that looks broken on the unit, which is the bug this audit exists to catch; an
// entry here that starts doing something is reported too, so the list cannot go stale.
const char *quiet_reason(int s, const Probe &p, bool func) {
    const bool knob_push = p.kind == in_key && p.id <= ENAGA_KEY_PUSH_D;
    // The rules below allow a whole class of input to be quiet without requiring it (a knob
    // push that does have a job somewhere is fine); the table after them is exact.
    // A knob push on its own removes a lock only with a STEP held, and kills a band only on
    // MIXER's EQ page (and with FUNC, anywhere -- which does show).
    if (knob_push && !func) return "push: needs a held STEP";
    // VALUE pushed is a modifier: pushed AND turned is the swing.
    if (p.kind == in_key && p.id == ENAGA_KEY_PUSH_VALUE) return "push VALUE: a modifier";
    // docs/CONTROLS.md: FUNC + LEFT / RIGHT are free everywhere (PROJECT's card actions moved
    // to the FUNC menu).
    if (func && p.kind == in_key && (p.id == ENAGA_KEY_LEFT || p.id == ENAGA_KEY_RIGHT)) {
        return "FUNC + LEFT/RIGHT: free";
    }

    // The FUNC menu is a list: the arrows, A, B, OK and CLR, and the screen keys jump between
    // its DO and SET parts. The STEP keys and the pad-row keys do nothing in it, plain or with
    // FUNC, and C and D have nothing to turn -- but FUNC + a screen key is TRANSPOSE there too,
    // as on every screen.
    if (s == s_menu && p.kind == in_key &&
        (p.id == ENAGA_KEY_OCTAVE_LEFT || p.id == ENAGA_KEY_OCTAVE_RIGHT ||
         p.id == ENAGA_KEY_STEP1 + 1)) {
        return "menu: no job";
    }
    if (s == s_menu && p.kind == in_turn_up && (p.id == 2 || p.id == 3)) return "menu: no job";

    static const struct { int screen; bool func; const char *name; const char *why; } kQuiet[] = {
        // At the end of a range, from where every probe starts.
        {s_kit, false, "SEL LEFT", "the cursor is on slot 1"},
        {s_kit, false, "LEFT", "ditto"}, {s_kit, false, "UP", "ditto"},
        {s_kit, false, "A-", "ditto"}, {s_kit, true, "A-", "ditto"},
        // docs/CONTROLS.md: the pad-row keys choose which sixteen the STEP keys mean, and in
        // KIT, SAMPLES and the menu those sixteen never change.
        {s_kit, false, "OCT LEFT", "the STEP keys always mean the same"},
        {s_kit, false, "OCT RIGHT", "ditto"},
        // The cursor starts on SAVE, which has no value for LEFT / RIGHT or B to change.
        {s_menu, false, "LEFT", "SAVE has no value"}, {s_menu, false, "RIGHT", "ditto"},
        {s_menu, false, "B+", "ditto"}, {s_menu, true, "B+", "ditto"},
        // FUNC + UP / DOWN is copy / paste on the editing screens and read / store on the card
        // lists. PERFORM's auto-fill and PROJECT's chain and sample reload moved to the menu.
        {s_perform, true, "UP", "auto-fill is in the FUNC menu"},
        {s_perform, true, "DOWN", "ditto"},
        {s_chain, true, "UP", "CHAIN on / off is in the FUNC menu"},
        {s_chain, true, "DOWN", "ditto"},
        {s_pattern, true, "UP", "ditto"}, {s_pattern, true, "DOWN", "ditto"},
        {s_setup, true, "UP", "SETUP only shows"}, {s_setup, true, "DOWN", "ditto"},
        {s_menu, true, "UP", "no copy / paste in a list"}, {s_menu, true, "DOWN", "ditto"},
        {s_projects, false, "DOWN", "the cursor is on the last project"},
        {s_projects, false, "RIGHT", "ditto"},
        {s_projects, false, "A+", "ditto"},
        {s_projects, true, "A+", "ditto"},
        {s_project, false, "UP", "the slot cursor is on the top row"},
        {s_project, false, "LEFT", "and on A01, the first slot"},
        {s_perform, false, "VALUE-", "the morph is at rest, all the way to A"},
        {s_pattern, false, "LEFT", "the cursor is on the first field"},
        {s_chain, false, "UP", "an empty chain has no entry to move to"},
        {s_chain, false, "DOWN", "an empty chain has no entry to move to"},
        // docs/CHEATSHEET.md marks these "--": no job in that screen.
        {s_pattern, false, "OK", "no job"},
        {s_mixer, false, "OK", "no job"},
        // Knobs a screen does not use. Each is stopped from falling through to the sound
        // parameters of a screen that is not showing, which is deliberate (app/app.hpp).
        {s_machine, false, "C+", "MACHINE uses A and B"}, {s_machine, false, "D+", "ditto"},
        {s_machine, true, "C+", "ditto"}, {s_machine, true, "D+", "ditto"},
        {s_project, false, "D+", "PROJECT uses A to C"}, {s_project, true, "D+", "ditto"},
        {s_chain, false, "C+", "CHAIN uses A and B"}, {s_chain, false, "D+", "ditto"},
        {s_chain, true, "C+", "ditto"}, {s_chain, true, "D+", "ditto"},
        {s_kit, false, "B+", "KIT uses A"}, {s_kit, false, "C+", "ditto"},
        {s_kit, false, "D+", "ditto"}, {s_kit, true, "B+", "ditto"},
        {s_kit, true, "C+", "ditto"}, {s_kit, true, "D+", "ditto"},
        {s_projects, false, "B+", "PROJECTS uses A"}, {s_projects, false, "C+", "ditto"},
        {s_projects, false, "D+", "ditto"}, {s_projects, true, "B+", "ditto"},
        {s_projects, true, "C+", "ditto"}, {s_projects, true, "D+", "ditto"},
        // SOUNDS opens with the cursor on the preset the track matches, or on AS WAS, the top
        // row, when it matches none -- as the test kit's kick does. A walks it; B to D have nothing.
        {s_sounds, false, "UP", "the cursor is on AS WAS"}, {s_sounds, false, "LEFT", "ditto"},
        {s_sounds, false, "A-", "ditto"}, {s_sounds, true, "A-", "ditto"},
        {s_sounds, false, "OCT LEFT", "the STEP keys always mean the same"},
        {s_sounds, false, "OCT RIGHT", "ditto"},
        {s_sounds, false, "B+", "SOUNDS uses A"}, {s_sounds, false, "C+", "ditto"},
        {s_sounds, false, "D+", "ditto"}, {s_sounds, true, "B+", "ditto"},
        {s_sounds, true, "C+", "ditto"}, {s_sounds, true, "D+", "ditto"},
        // SECTION opens on SECT over one entry of A01 X1: the bottom of PAT and REP.
        {s_section, false, "LEFT", "the entry is on A01, the first pattern"},
        {s_section, false, "A-", "ditto"}, {s_section, true, "A-", "ditto"},
        {s_section, false, "VALUE-", "the entry plays X1, the fewest repeats"},
        {s_section, true, "UP", "CHAIN on / off is in the FUNC menu"},
        {s_section, true, "DOWN", "ditto"},
        {s_launch, false, "LEFT", "the slot cursor starts on slot 1"},
        {s_launch, false, "D+", "LAUNCH's knobs are A-C, as on the slots"},
        {s_launch, true, "D+", "ditto"},
        {s_launch, true, "UP", "no copy / paste of a lane: CAPTURE makes the pattern"},
        {s_launch, true, "DOWN", "ditto"},
        // SETUP shows settings that live in the Enaga menu; A (quantize) and BENCH are STRATA's.
        {s_setup, false, "UP", "SETUP only shows"}, {s_setup, false, "DOWN", "ditto"},
        {s_setup, false, "LEFT", "ditto"}, {s_setup, false, "RIGHT", "ditto"},
        {s_setup, false, "B+", "ditto"}, {s_setup, false, "C+", "ditto"},
        // SETUP's D is BENCH's bars, with FUNC or without; OK twice runs BENCH (app/ui_bench.hpp).
        {s_setup, true, "B+", "ditto"}, {s_setup, true, "C+", "ditto"},
    };
    for (const auto &q : kQuiet) {
        if (q.screen == s && q.func == func && std::strcmp(q.name, p.name) == 0) return q.why;
    }
    return nullptr;
}

bool is_rule(const char *why) {
    return std::strncmp(why, "push", 4) == 0 || std::strncmp(why, "FUNC + LEFT", 11) == 0;
}

}  // namespace

// The control audit: every probe on every screen, plain and with FUNC. It was one test of 40% of
// the suite's time; it is one test per screen, each weighted (TEST_WEIGHTED) so the shards spread
// them, and each probe starts from fresh() anyway.
TEST(ui_audit_every_screen_holds_still_with_no_input) {
    // That the screens hold still with no input at all: otherwise a meter or a clock moving
    // would pass for an answer and the audit would prove nothing.
    for (int s = 0; s < s_count; s++) {
        const Probe nothing = {in_none, 0, "nothing"};
        for (int func = 0; func < 2; func++) {
            const bool moved = visible(s, nothing, func != 0);
            if (moved) {
                std::printf("    %s%s moves with no input\n", func ? "FUNC+" : "", screen_name(s));
            }
            CHECK(!moved);
        }
    }
}

namespace {

void audit_screen(int s) {
    for (int func = 0; func < 2; func++) {
        for (const Probe &p : kProbes) {
            const bool shows = visible(s, p, func != 0);
            const char *why = quiet_reason(s, p, func != 0);
            if (why != nullptr && is_rule(why) && shows) continue;
            if (!shows && why == nullptr) {
                std::printf("    %s: %s%s changes nothing on screen or LEDs\n",
                            screen_name(s), func ? "FUNC+" : "", p.name);
            }
            if (shows && why != nullptr) {
                std::printf("    %s: %s%s now shows something: drop it from the list\n",
                            screen_name(s), func ? "FUNC+" : "", p.name);
            }
            CHECK(shows == (why == nullptr));
        }
    }
}

}  // namespace

// About 2 s each under ASan, against about 15 ms for a typical test.
#define STRATA_AUDIT(screen)                                                              \
    TEST_WEIGHTED(ui_audit_every_input_shows_it_did_something_on_##screen, 120) {         \
        audit_screen(screen);                                                             \
    }
STRATA_AUDIT(s_grid)
STRATA_AUDIT(s_keys)
STRATA_AUDIT(s_edit)
STRATA_AUDIT(s_machine)
STRATA_AUDIT(s_kit)
STRATA_AUDIT(s_mixer)
STRATA_AUDIT(s_perform)
STRATA_AUDIT(s_project)
STRATA_AUDIT(s_chain)
STRATA_AUDIT(s_pattern)
STRATA_AUDIT(s_setup)
STRATA_AUDIT(s_projects)
STRATA_AUDIT(s_resample)
STRATA_AUDIT(s_menu)
STRATA_AUDIT(s_sounds)
STRATA_AUDIT(s_launch)
STRATA_AUDIT(s_section)
#undef STRATA_AUDIT
// One audit per screen: a screen added to the enum needs its line above.
static_assert(s_count == 17, "a new screen needs its STRATA_AUDIT line");

// --- MUTATE on the unit: upper pad 7 "did nothing" ------------------------------------------

namespace {

FakeHost::LedLevel pad_light(int pad) { return FakeHost::the().led(ENAGA_LED_PAD + pad); }

bool lit(int pad, uint8_t r, uint8_t g, uint8_t b) {
    const FakeHost::LedLevel level = pad_light(pad);
    return level.r == r && level.g == g && level.b == b;
}

// docs/CONTROLS.md: an upper pad is always lit in its own colour, at 2 idle and 10 while held or
// on, so the row reads as tools and each says which one it is.
bool lit_dim(int pad) {
    const Rgb c = kPerformColour[pad / 2];
    return lit(pad, uint8_t(c.r * 2 / 10), uint8_t(c.g * 2 / 10), uint8_t(c.b * 2 / 10));
}

bool lit_bright(int pad) {
    const Rgb c = kPerformColour[pad / 2];
    return lit(pad, c.r, c.g, c.b);
}

void fade_notice() {
    g_ms += 4000;
    pump(2);
}

}  // namespace

TEST(ui_mutate_says_what_it_did_and_waits_for_ok_or_clr_on_screen_and_on_the_pad) {
    Strata &app = fresh();
    for (int i = 0; i < 16; i += 4) {                 // trigs for the velocity mutation to move
        step_down(i);
        step_up(i);
    }
    pump(4);
    fade_notice();
    CHECK(lit_dim(13));                               // available: its colour at 2

    app.on_pad_press(13, 100);                        // upper 7
    app.on_pad_release(13);
    pump(4);
    // What it did and to which track -- the bare "VELOCITY" did not read as anything happening.
    CHECK(screen_has(app, "MUTATE T1 VELOCITY"));
    check_layout(app, "GRID, MUTATE notice");
    CHECK(lit_bright(13));                            // waiting for a verdict: its colour at 10

    // The notice fades; the question does not.
    fade_notice();
    CHECK(screen_has(app, "OK KEEPS CLR REVERTS"));
    check_layout(app, "GRID, MUTATE waiting");
    key(ENAGA_KEY_F8);                                // EDIT has it on its second line too
    pump(2);
    // A mode change settles a pending mutation (leave_mode), so the hint goes with it.
    CHECK(!screen_has(app, "OK KEEPS CLR REVERTS"));
    CHECK(lit_dim(13));

    // In EDIT: press, fade, and the hint is on the second line.
    app.on_pad_press(13, 100);
    app.on_pad_release(13);
    pump(4);
    fade_notice();
    CHECK(screen_has(app, "OK KEEPS CLR REVERTS"));
    check_layout(app, "EDIT, MUTATE waiting");
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK(screen_has(app, "KEPT"));
    fade_notice();
    CHECK(!screen_has(app, "OK KEEPS CLR REVERTS"));
    CHECK(lit_dim(13));
}

TEST(ui_mutate_on_an_empty_track_says_there_was_nothing_to_mutate) {
    Strata &app = fresh();                            // track 1 is blank
    const uint8_t depth = undo_depth();
    app.on_pad_press(13, 100);
    app.on_pad_release(13);
    pump(4);
    CHECK(screen_has(app, "T1 NOTHING TO MUTATE"));
    check_layout(app, "GRID, nothing to mutate");
    CHECK(lit_dim(13));                               // nothing is waiting for a verdict
    fade_notice();
    CHECK(!screen_has(app, "OK KEEPS CLR REVERTS"));
    // So CLR is CLR again, not a "REVERTED" of a mutation that never happened.
    key(ENAGA_KEY_CLR);
    pump(2);
    CHECK(!screen_has(app, "REVERTED"));
    (void)depth;
}

TEST(ui_the_upper_pads_light_dim_in_their_colour_and_bright_while_active) {
    Strata &app = fresh();
    pump(2);
    for (int pad = 1; pad <= 13; pad += 2) CHECK(lit_dim(pad));

    app.on_pad_press(1, 100);                         // FILL, held
    pump(2);
    CHECK(lit_bright(1));
    app.on_pad_release(1);
    pump(2);
    CHECK(lit_dim(1));

    app.on_pad_press(11, 100);                        // THROW, held
    pump(2);
    CHECK(lit_bright(11));
    app.on_pad_release(11);
    pump(2);
    CHECK(lit_dim(11));

    app.on_pad_press(5, 100);                         // MUTE MODE: a toggle, lit while on
    app.on_pad_release(5);
    pump(2);
    CHECK(lit_bright(5));
    app.on_pad_press(5, 100);
    app.on_pad_release(5);
    pump(2);
    CHECK(lit_dim(5));

    app.on_key(ENAGA_KEY_F1, true);                   // FUNC + FILL: NOTE RPT stays lit
    app.on_pad_press(1, 100);
    app.on_pad_release(1);
    app.on_key(ENAGA_KEY_F1, false);
    pump(2);
    CHECK(lit_bright(1));
    app.on_key(ENAGA_KEY_F1, true);
    app.on_pad_press(1, 100);
    app.on_pad_release(1);
    app.on_key(ENAGA_KEY_F1, false);
    pump(2);
    CHECK(lit_dim(1));
}

// The other inputs the audit above found working with nothing on screen.
TEST(ui_inputs_that_worked_unseen_now_say_what_they_did) {
    Strata &app = fresh();

    // FUNC + pad-row key outside GRID: the track's length, live. (The speed is a FUNC menu row,
    // which shows its own value.)
    key(ENAGA_KEY_F8);
    shift_key(ENAGA_KEY_OCTAVE_LEFT);                 // a blank track is 64 long
    pump(2);
    CHECK(screen_has(app, "T1 LEN 63 X1"));           // the value AFTER the audio side applied it
    check_layout(app, "EDIT, length");
    shift_key(ENAGA_KEY_OCTAVE_RIGHT);                // put it back
    pump(2);
    CHECK(screen_has(app, "T1 LEN 64 X1"));

    // FUNC + a lower pad on a stopped box: no bar is coming, so it mutes at once.
    app.on_key(ENAGA_KEY_F1, true);
    app.on_pad_press(2, 100);
    app.on_pad_release(2);
    app.on_key(ENAGA_KEY_F1, false);
    pump(2);
    CHECK(app_engine().muted(1));
    {
        Command unmute;                                // track 2 back on, at once
        unmute.cmd = Cmd::set_mute;
        unmute.track = 1;
        app_engine().commands().post(unmute);
    }
    pump(2);
    // Running: the mute waits for the bar, so say it is armed.
    FakeHost::the().set_running(true);
    app.on_key(ENAGA_KEY_F1, true);
    app.on_pad_press(2, 100);
    app.on_pad_release(2);
    app.on_key(ENAGA_KEY_F1, false);
    pump(2);
    CHECK(screen_has(app, "T2 MUTE AT BAR"));
    check_layout(app, "EDIT, mute at bar");
    FakeHost::the().set_running(false);
    {
        Command unmute;                                // track 2 back on, at once
        unmute.cmd = Cmd::set_mute;
        unmute.track = 1;
        app_engine().commands().post(unmute);
    }
    pump(2);

    // KEYS has no knob slots: a turn says which knob and where it is now.
    open_keys();
    pump(2);
    app.on_encoder(0, +3);
    pump(2);
    CHECK(UiProbe::notice_showing(app));
    CHECK(std::strncmp(UiProbe::notice(app), "T1 ", 3) == 0);
    CHECK(std::strstr(UiProbe::notice(app), "LEN") == nullptr);
    CHECK(screen_has(app, UiProbe::notice(app)));
    check_layout(app, "KEYS, knob");

    // PERFORM: a macro turn names it, and says when it drives nothing.
    shift_key(ENAGA_KEY_F7);
    pump(2);
    while (UiProbe::macro_knob(app, 1) > 0) app.on_encoder(1, -64);   // the knob outlives fresh()
    app.on_encoder(1, +3);
    pump(2);
    CHECK(screen_has(app, "MACRO B 6"));               // three clicks of two
    check_layout(app, "PERFORM, macro");

    // CHAIN: the bank the pad-row keys pick, which CHAIN does not draw.
    key(ENAGA_KEY_F3);
    for (int i = 0; i < 6; i++) key(ENAGA_KEY_SELECT_LEFT);       // the slots, first
    key(ENAGA_KEY_SELECT_RIGHT);                                   // CHAIN
    for (int i = 0; i < 8 && UiProbe::shown_bank(app) != 0; i++) {
        key(ENAGA_KEY_OCTAVE_RIGHT);                               // it outlives fresh()
    }
    CHECK_EQ(UiProbe::shown_bank(app), 0);
    key(ENAGA_KEY_OCTAVE_RIGHT);
    pump(2);
    CHECK(screen_has(app, "BANK B"));
    key(ENAGA_KEY_OCTAVE_LEFT);

    // STOP on a stopped box arms the cut, and the second press cuts.
    key(ENAGA_KEY_F6);
    pump(2);
    CHECK(screen_has(app, "STOP") || screen_has(app, "TAILS CUT"));
    key(ENAGA_KEY_F6);
    pump(2);
    CHECK(screen_has(app, "STOP") || screen_has(app, "TAILS CUT"));
}

// --- screenshots for the README, the manual and the cheatsheet --------------------------------
//
// Not a check. With STRATA_SHOTS set to a folder, this draws every screen on the default beat
// and writes each one there as NAME.pgm (the canvas: every rect, greys 0-15) and NAME.txt (every
// string drawn, "x y grey text" a line). tools/screenshots.sh runs it alone, with --only, so the
// app is on its first init and still holds the default beat, then lays the text over the canvas
// in Enaga's own 5 x 7 font (read from third_party/enaga/firmware/hal/gfx.c) and writes PNGs.
// Without STRATA_SHOTS it returns at once, so the suite is unchanged. It sits last in the file
// because it uses the sample browser's card helpers above.

namespace {

// Blocks with the clock running at 130 BPM: 96 PPQN is 208 ticks a second, 0.277 a block. The
// fake clock delivers no ticks by itself, so without this the beat would stand still.
uint32_t g_shot_tick = 0;
float g_shot_due = 0.0f;

void play_blocks(int blocks) {
    FakeHost &host = FakeHost::the();
    constexpr float kTicksPerBlock = 130.0f / 60.0f * 96.0f * float(kBlk) / 48000.0f;
    for (int b = 0; b < blocks; b++) {
        g_shot_due += kTicksPerBlock;
        if (host.running() && g_shot_due >= 1.0f) {
            g_shot_due -= 1.0f;
            host.deliver_tick(g_shot_tick++, 0);
        }
        pump(1);
    }
}

// `settle` blocks are played first: by default past any notice (1.5 s) the last key left, fewer
// to catch the notice itself.
void write_shot(const char *folder, const char *name, int settle = 1600) {
    FakeHost &host = FakeHost::the();
    enaga::Canvas canvas(g_pixels);
    play_blocks(settle);
    host.clear_text();
    the_app().draw(canvas);

    char path[512];
    std::snprintf(path, sizeof path, "%s/%s.pgm", folder, name);
    FILE *pgm = std::fopen(path, "wb");
    CHECK(pgm != nullptr);
    if (pgm == nullptr) return;
    std::fprintf(pgm, "P5\n%d %d\n15\n", enaga::Canvas::width, enaga::Canvas::height);
    std::fwrite(g_pixels, 1, sizeof g_pixels, pgm);
    std::fclose(pgm);

    std::snprintf(path, sizeof path, "%s/%s.txt", folder, name);
    FILE *txt = std::fopen(path, "w");
    CHECK(txt != nullptr);
    if (txt == nullptr) return;
    for (int i = 0; i < host.text_count(); i++) {
        const FakeHost::TextDraw &d = host.text_draw(i);
        if (d.small) continue;                     // already in the pixels
        std::fprintf(txt, "%d %d %d %s\n", d.x, d.y, int(d.grey), d.text);
    }
    std::fclose(txt);
}

}  // namespace

// EDIT's pictures: helpers for the screenshots below and the tests at the end of the file.
namespace {

// A 48 kHz mono "break" on the fake card: four hits, each a loud burst that decays, a quarter
// of the file apart, so the picture has peaks to find and slices between them.
void card_break(const char *path, uint32_t frames = 48000) {
    static uint8_t bytes[44 + 2 * 96000];
    if (frames > 96000) frames = 96000;
    enaga::wav::Format format;
    format.channels = 1;
    format.rate = 48000;
    format.bits = 16;
    enaga::wav::header(bytes, format, frames * 2u);
    for (uint32_t f = 0; f < frames; f++) {
        const uint32_t into = f % (frames / 4u);
        const int32_t level = into < 6000u ? 30000 - int32_t(into) * 5 : 0;
        const int32_t v = (f / 24u) % 2u == 0u ? level : -level;
        bytes[44 + 2 * f] = uint8_t(uint16_t(int16_t(v)) & 0xFFu);
        bytes[45 + 2 * f] = uint8_t(uint16_t(int16_t(v)) >> 8);
    }
    FakeHost::the().write_file(path, bytes, 44u + frames * 2u);
}

void edit_page_to(Page page) {
    goto_edit_page(the_app(), page);
    CHECK_EQ(UiProbe::param_page(the_app()), int(page));
}

uint8_t pixel_at(int x, int y) { return g_pixels[y * enaga::Canvas::width + x]; }

void draw_now() {
    enaga::Canvas canvas(g_pixels);
    FakeHost::the().clear_text();
    the_app().draw(canvas);
}

// A note on track 1, as a pad plays one.
void note_on_track_1() {
    Command command;
    command.cmd = Cmd::trigger_note;
    command.track = 0;
    command.a = 60;
    command.b = 100;
    app_engine().commands().post(command);
}

// Track 1 as `machine` with the break loaded, on EDIT's SRC page.
void track_with_break(MachineId machine) {
    card_break("/SAMPLES/BREAK.WAV");
    post_track(Cmd::set_machine, 0, uint8_t(machine));
    pump(4);
    key(ENAGA_KEY_F4);
    key(ENAGA_KEY_F8);
    CHECK(app_storage().request_sample_file(0, "/SAMPLES/BREAK.WAV"));
    CHECK(pump_until_idle());
    pump(8);
    edit_page_to(Page::src);
}

void back_to_a_kick() {
    post_cmd(Cmd::stop, 1);
    post_track(Cmd::set_machine, 0, 0);
    pump(4);
    key(ENAGA_KEY_F4);
}

}  // namespace

// Every EDIT page of every track and every MIXER page, playing and stopped, for comparing the
// screens with the drafts (tools/visuals_mockup.py) while they are redrawn. Off unless
// STRATA_REDESIGN_SHOTS names a folder; writes the same NAME.pgm / NAME.txt as ui_screenshots.
TEST(ui_redesign_shots) {
    const char *folder = std::getenv("STRATA_REDESIGN_SHOTS");
    if (folder == nullptr || folder[0] == 0) return;
    FakeHost &host = FakeHost::the();
    host.reset();
    host.set_device(ENAGA_DEVICE_SMPLTREK);
    host.set_audio_load(200);
    Strata &app = the_app();
    CHECK(app.init());
    app.on_card(true);
    char name[64];
    for (int pass = 0; pass < 2; pass++) {
        key(ENAGA_KEY_F4);
        if (pass == 0) { key(ENAGA_KEY_F5); play_blocks(1700); }
        for (int t = 0; t < kTracks; t++) {
            key(ENAGA_KEY_F4);
            app.on_pad_press(2 * t, 100);
            app.on_pad_release(2 * t);
            key(ENAGA_KEY_F8);
            for (int i = 0; i < 8 && UiProbe::param_page(app) != 0; i++) key(ENAGA_KEY_SELECT_LEFT);
            for (int page = 0; page < 8; page++) {
                std::snprintf(name, sizeof name, "%s_t%d_p%d", pass == 0 ? "run" : "stop", t + 1, page);
                write_shot(folder, name, 37);
                key(ENAGA_KEY_SELECT_RIGHT);
            }
        }
        if (pass == 0) {
            // The machines the default beat has none of, and a running LFO.
            post_track(Cmd::set_machine, 5, uint8_t(MachineId::fm));
            post_track(Cmd::set_machine, 6, uint8_t(MachineId::wave_mono));
            post_track(Cmd::set_machine, 7, uint8_t(MachineId::grain));
            post_cmd_track_param(4, uint8_t(kLfoDepth), 90);
            post_cmd_track_param(4, uint8_t(kLfoDest), 30);
            post_cmd_track_param(4, uint8_t(kLfoRate), 100);
            pump(4);
            play_blocks(800);
            for (int t = 4; t < kTracks; t++) {
                key(ENAGA_KEY_F4);
                app.on_pad_press(2 * t, 100);
                app.on_pad_release(2 * t);
                key(ENAGA_KEY_F8);
                for (int i = 0; i < 8 && UiProbe::param_page(app) != 0; i++) key(ENAGA_KEY_SELECT_LEFT);
                for (int page = 0; page < 8; page++) {
                    std::snprintf(name, sizeof name, "mach_t%d_p%d", t + 1, page);
                    write_shot(folder, name, 37);
                    key(ENAGA_KEY_SELECT_RIGHT);
                }
            }
        }
        mixer_page(app, 0);
        for (int page = 0; page < kMixerPageCount; page++) {
            mixer_page(app, page);
            std::snprintf(name, sizeof name, "%s_mix_%d", pass == 0 ? "run" : "stop", page);
            write_shot(folder, name, 37);
        }
        key(ENAGA_KEY_F4);
        std::snprintf(name, sizeof name, "%s_grid", pass == 0 ? "run" : "stop");
        write_shot(folder, name, 37);
        for (int sc = 0; sc < s_count; sc++) {
            enter(app, sc);
            std::snprintf(name, sizeof name, "%s_scr_%s", pass == 0 ? "run" : "stop", screen_name(sc));
            write_shot(folder, name, 37);
            key(ENAGA_KEY_CLR);
            key(ENAGA_KEY_F4);
        }
        step_down(0);
        key(ENAGA_KEY_OK);
        step_up(0);
        std::snprintf(name, sizeof name, "%s_scr_STEPPAGE", pass == 0 ? "run" : "stop");
        write_shot(folder, name, 37);
        key(ENAGA_KEY_F4);
        if (pass == 0) { key(ENAGA_KEY_F6); key(ENAGA_KEY_F6); play_blocks(400); }
    }
}

// The screens redrawn after #175 (app/ui_listview.hpp) with something on them: a take being
// recorded, a file heard, the chain playing, kits stored, notes held, tracks swung. Off unless
// STRATA_OLDLOOK_SHOTS names a folder; writes the same NAME.pgm / NAME.txt as ui_screenshots.
namespace {

// `frames` screen frames 50 ms apart (37 blocks), drawn, so a screen that keeps a history from
// frame to frame (RESAMPLE's) has one; then one more written as `name`.
void shot_after_frames(const char *folder, const char *name, int frames) {
    for (int i = 0; i < frames; i++) {
        play_blocks(37);
        draw_now();
    }
    write_shot(folder, name, 1);
}

}  // namespace

TEST(ui_oldlook_shots) {
    const char *folder = std::getenv("STRATA_OLDLOOK_SHOTS");
    if (folder == nullptr || folder[0] == 0) return;
    FakeHost &host = FakeHost::the();
    host.reset();
    host.set_device(ENAGA_DEVICE_SMPLTREK);
    host.set_audio_load(200);
    Strata &app = the_app();
    CHECK(app.init());
    app.on_card(true);
    seed_sample_card();
    card_break("/SAMPLES/BREAK.WAV");

    key(ENAGA_KEY_F4);
    key(ENAGA_KEY_F5);                                  // the default beat, playing
    play_blocks(900);

    // RESAMPLE from the master: before, while recording, after.
    shift_key(ENAGA_KEY_F2);
    UiProbe::set_take_source(app, 0);
    shot_after_frames(folder, "res_idle", 60);
    key(ENAGA_KEY_UP);                                  // 2 BAR
    key(ENAGA_KEY_OK);
    shot_after_frames(folder, "res_armed", 2);
    for (int i = 0; i < 400 && app_engine().status().resample_state.load() != 2u; i++) {
        play_blocks(37);
        draw_now();
    }
    shot_after_frames(folder, "res_rec", 40);
    for (int i = 0; i < 400 && app_engine().status().resample_state.load() != 0u; i++) {
        play_blocks(37);
        draw_now();
    }
    shot_after_frames(folder, "res_done", 4);
    key(ENAGA_KEY_CLR);

    // SAMPLES on track 8 (the default beat's SAMPLE track): the list, then a file heard.
    key(ENAGA_KEY_F4);
    app.on_pad_press(14, 100);
    app.on_pad_release(14);
    key(ENAGA_KEY_F8);
    key(ENAGA_KEY_OK);
    for (int i = 0; i < 400 && app_storage().browsing(); i++) pump();
    write_shot(folder, "smp_list");
    const int brk = app_storage().browse_list().find("BREAK.WAV");
    for (int i = 0; i < 10 && UiProbe::sample_cursor(app) < brk; i++) key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_PUSH_A);
    for (int i = 0; i < 400 && !app_storage().audition_sounding(); i++) pump();
    write_shot(folder, "smp_hear", 300);
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_CLR);

    // SOUNDS on track 1, the kick: on the one playing, then on another.
    key(ENAGA_KEY_F4);
    app.on_pad_press(0, 100);
    app.on_pad_release(0);
    key(ENAGA_KEY_F8);
    key(ENAGA_KEY_OK);
    write_shot(folder, "snd_now");
    key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_DOWN);
    write_shot(folder, "snd_other");
    key(ENAGA_KEY_CLR);

    // CHAIN, the chain playing; one entry recalling a mute state.
    key(ENAGA_KEY_F3);
    for (int i = 0; i < 6; i++) key(ENAGA_KEY_SELECT_LEFT);
    key(ENAGA_KEY_SELECT_RIGHT);
    {
        Command command;
        command.cmd = Cmd::chain_edit;
        command.step = 2;
        command.a = uint8_t(ChainEdit::mutes_delta);
        command.b = 2;
        app_engine().commands().post(command);
    }
    post_cmd(Cmd::set_chain, 1);
    play_blocks(2400);
    write_shot(folder, "chain_play", 1);
    key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_DOWN);
    write_shot(folder, "chain_cursor");

    // PATTERN: three tracks with their own swing, the cursor on track 4's.
    key(ENAGA_KEY_SELECT_RIGHT);
    post_cmd(Cmd::set_chain, 0);
    pump(4);
    post_track(Cmd::set_track_swing, 1, 62);
    post_track(Cmd::set_track_swing, 3, 70);
    post_track(Cmd::set_track_swing, 6, 56);
    for (int i = 0; i < 6; i++) key(ENAGA_KEY_RIGHT);
    write_shot(folder, "pat");
    key(ENAGA_KEY_SELECT_RIGHT);
    write_shot(folder, "setup");
    key(ENAGA_KEY_SELECT_RIGHT);
    for (int i = 0; i < 400 && app_storage().browsing(); i++) pump();
    write_shot(folder, "projs");

    // KITS: the factory kit in slots 1 and 4, another kit in slot 2.
    shift_key(ENAGA_KEY_F8);
    shift_key(ENAGA_KEY_F8);
    pump_until_idle();
    shift_key(ENAGA_KEY_DOWN);
    pump_until_idle();
    for (int i = 0; i < 3; i++) key(ENAGA_KEY_DOWN);
    shift_key(ENAGA_KEY_DOWN);
    pump_until_idle();
    post_track(Cmd::set_machine, 4, uint8_t(MachineId::fm));
    post_track(Cmd::set_machine, 5, uint8_t(MachineId::wave_poly));
    post_track(Cmd::set_machine, 6, uint8_t(MachineId::grain));
    pump(4);
    for (int i = 0; i < 2; i++) key(ENAGA_KEY_UP);
    shift_key(ENAGA_KEY_DOWN);
    pump_until_idle();
    key(ENAGA_KEY_UP);
    write_shot(folder, "kits", 2100);
    key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_DOWN);
    write_shot(folder, "kits_empty");

    // KEYS with a chord held.
    open_keys();
    app.on_pad_press(0, 100);                           // C
    app.on_pad_press(4, 100);                           // E
    app.on_pad_press(8, 100);                           // G
    write_shot(folder, "keys", 40);
    app.on_pad_release(0);
    app.on_pad_release(4);
    app.on_pad_release(8);

    shift_key(ENAGA_KEY_F4);
    write_shot(folder, "menu");
    key(ENAGA_KEY_CLR);
    app.on_key(ENAGA_KEY_F1, true);
    write_shot(folder, "help", 800);
    app.on_key(ENAGA_KEY_F1, false);

    key(ENAGA_KEY_F6);
    host.set_device(0);
    host.set_audio_load(0);
}

TEST(ui_screenshots) {
    const char *folder = std::getenv("STRATA_SHOTS");
    if (folder == nullptr || folder[0] == '\0') return;

    // The app's first init, as on the unit: the default beat, not `fresh()`'s blank project.
    FakeHost &host = FakeHost::the();
    host.reset();
    host.set_device(ENAGA_DEVICE_SMPLTREK);
    host.set_audio_load(200);                   // 20.0%, near the emulator's cl6x figure for the beat
    Strata &app = the_app();
    CHECK(app.init());
    app.on_card(true);

    key(ENAGA_KEY_F4);                          // GRID, track 1
    app.on_pad_press(0, 100);
    app.on_pad_release(0);
    key(ENAGA_KEY_F5);                          // play, so the playhead shows
    play_blocks(900);
    write_shot(folder, "grid");

    // FUNC held alone: after 0.6 s the help over the screen (docs/CONTROLS.md, FUNC help).
    app.on_key(ENAGA_KEY_F1, true);
    write_shot(folder, "help", 800);
    CHECK(UiProbe::func_help(app));
    // LEFT/RIGHT turn it: back three pages is FUNC + each function key, on every screen.
    for (int i = 0; i < 3; i++) key(ENAGA_KEY_LEFT);
    write_shot(folder, "help_keys", 1);
    CHECK(UiProbe::func_help(app));
    app.on_key(ENAGA_KEY_F1, false);

    shift_key(ENAGA_KEY_F4);                    // the FUNC menu, cursor on SAVE
    write_shot(folder, "menu");
    CHECK_EQ(UiProbe::mode(app), int(Mode::menu));
    key(ENAGA_KEY_CLR);

    // MUTATE (upper pad 7) waits for OK or CLR and says so for as long as it waits.
    app.on_pad_press(13, 100);
    app.on_pad_release(13);
    write_shot(folder, "mutate", 200);
    key(ENAGA_KEY_CLR);                         // and reverts it, so the beat is the default again

    // SCENE A (upper pad 4) held: the notice says the STEP keys pick a scene.
    app.on_pad_press(7, 100);
    write_shot(folder, "scene", 40);
    app.on_pad_release(7);

    step_down(0);                               // the step page for track 1, step 1
    key(ENAGA_KEY_OK);
    step_up(0);
    write_shot(folder, "step");
    key(ENAGA_KEY_F4);

    key(ENAGA_KEY_F8);                          // the sound pages of the kick
    write_shot(folder, "edit");
    const char *const edit_pages[] = {"edit_fltr", "edit_amp", "edit_fx", "edit_lfo", "edit_arp"};
    for (const char *page : edit_pages) {
        key(ENAGA_KEY_SELECT_RIGHT);
        write_shot(folder, page);
    }
    // The ASR page on track 7 (VA POLY), set up as a pad; then everything back as it was, so the
    // shots after this one draw what they always drew.
    for (int i = 0; i < 6; i++) key(ENAGA_KEY_DOWN);
    edit_page_to(Page::asr);
    const uint8_t pad[kAsrParams] = {72, 89, 90, 40};    // ~400 MS, 70%, ~1.9 S, 31%
    for (int i = 0; i < kAsrParams; i++) post_cmd_track_param(6, uint8_t(kAsrFirst + i), pad[i]);
    pump();
    write_shot(folder, "edit_asr");
    for (int i = 0; i < kAsrParams; i++) post_cmd_track_param(6, uint8_t(kAsrFirst + i), 0);
    // And the OSC page on the same track: a square, OSC 2 detuned, a little sub and drive.
    edit_page_to(Page::osc);
    const TrackParams before_osc = app_engine().params(6);
    const uint8_t osc[kOscParams] = {32, 30, 40, 30};    // SQR, D14, 40, 30
    for (int i = 0; i < kOscParams; i++) post_cmd_track_param(6, uint8_t(kOscFirst + i), osc[i]);
    pump();
    write_shot(folder, "edit_osc");
    for (int i = 0; i < kOscParams; i++) {
        post_cmd_track_param(6, uint8_t(kOscFirst + i), before_osc.v[kOscFirst + i]);
    }
    pump();
    for (int i = 0; i < 6; i++) key(ENAGA_KEY_UP);
    edit_page_to(Page::src);

    mixer_page(app, 0);
    write_shot(folder, "mixer");
    mixer_page(app, kMixerDelayPage);
    write_shot(folder, "mixer_dly");
    mixer_page(app, kMixerDuckDepthPage);
    write_shot(folder, "mixer_dck");
    mixer_page(app, kMixerDuckPage);
    write_shot(folder, "mixer_duck");
    // The line input on, with some of each send and a duck, as a set would have it; put back after.
    mixer_page(app, kMixerInputPage);
    {
        static const int moves[][2] = {{int(InputField::on), 1},    {int(InputField::delay), 40},
                                       {int(InputField::reverb), 70}, {int(InputField::chorus), 20},
                                       {int(InputField::duck), 50},  {int(InputField::pan), -10}};
        for (const auto &m : moves) post_cmd(Cmd::set_input, uint8_t(m[0]), uint8_t(int8_t(m[1])));
        pump(2);
        write_shot(folder, "mixer_in");
        for (const auto &m : moves) post_cmd(Cmd::set_input, uint8_t(m[0]), uint8_t(int8_t(-m[1])));
        pump(2);
    }
    mixer_page(app, kMixerPageCount - 2);
    write_shot(folder, "mixer_mst");
    mixer_page(app, kMixerEqPage);
    write_shot(folder, "mixer_eq");

    shift_key(ENAGA_KEY_F7);
    write_shot(folder, "perform");

    open_keys();
    write_shot(folder, "keys");

    shift_key(ENAGA_KEY_F8);
    write_shot(folder, "machine");

    shift_key(ENAGA_KEY_F2);                    // FUNC + REC: RESAMPLE
    write_shot(folder, "resample");
    CHECK_EQ(UiProbe::mode(app), int(Mode::resample));
    // AUTO REC: from LINE, D at -36 dB, A on FREE.
    app.on_encoder(1, +1);
    for (int i = 0; i < kAutoRecDefault; i++) app.on_encoder(3, +1);
    app.on_encoder(0, -1);
    write_shot(folder, "resample_auto");
    app.on_encoder(1, -1);

    key(ENAGA_KEY_F3);
    write_shot(folder, "project");
    // A project on the card, so PROJECTS has one to list.
    CHECK(app_storage().request_save_as("TECHNO"));
    CHECK(pump_until_idle());
    const char *const project_pages[] = {"chain", "pattern", "setup", "projects"};
    for (int p = 0; p < 4; p++) {
        key(ENAGA_KEY_SELECT_RIGHT);
        for (int i = 0; i < 400 && app_storage().browsing(); i++) pump();
        CHECK_EQ(UiProbe::project_page(app), p + 1);
        write_shot(folder, project_pages[p]);
    }

    // SECTION: the cursor's entry with a mute recall and a scene, then a SNAP and an energy on
    // the MOVE page.
    for (int p = 0; p < 3; p++) key(ENAGA_KEY_SELECT_LEFT);
    CHECK_EQ(UiProbe::project_page(app), 1);
    key(ENAGA_KEY_PUSH_A);
    CHECK(UiProbe::section_view(app));
    app.on_encoder(3, +3);                      // SCN 3
    pump(2);
    key(ENAGA_KEY_SELECT_RIGHT);
    app.on_encoder(0, +1);                      // MRP SNAP
    app.on_encoder(1, +1);                      // NRG: the first turn takes the ENERGY playing
    pump(2);
    app.on_encoder(1, +12);
    pump(2);
    write_shot(folder, "section");
    key(ENAGA_KEY_CLR);
    for (int p = 0; p < 3; p++) key(ENAGA_KEY_SELECT_RIGHT);

    // The kit browser, with the factory kit stored in slot 1 so the screen has a kit to show.
    shift_key(ENAGA_KEY_F8);
    shift_key(ENAGA_KEY_F8);
    CHECK(pump_until_idle());
    shift_key(ENAGA_KEY_DOWN);
    for (int i = 0; i < 4000 && app_storage().kit_slot(0).state != Storage::SlotState::used; i++) {
        pump();
    }
    CHECK_EQ(int(app_storage().kit_slot(0).state), int(Storage::SlotState::used));
    pump(2100);                                 // let the SAVING KIT notice lapse
    write_shot(folder, "kit");

    // The sample browser on track 8, the default beat's SAMPLE track, with a few files on the card.
    seed_sample_card();
    key(ENAGA_KEY_F4);
    app.on_pad_press(14, 100);
    app.on_pad_release(14);
    key(ENAGA_KEY_F8);
    goto_edit_page(app, Page::src);       // OK on the ARP page, where the walk left EDIT, is ARPS
    key(ENAGA_KEY_OK);
    for (int i = 0; i < 400 && app_storage().browsing(); i++) pump();
    CHECK_EQ(UiProbe::mode(app), int(Mode::samples));
    write_shot(folder, "samples");
    key(ENAGA_KEY_CLR);

    // The factory sounds on track 1, the default beat's kick: AS WAS, then TECHNO marked NOW.
    key(ENAGA_KEY_F4);
    app.on_pad_press(0, 100);
    app.on_pad_release(0);
    key(ENAGA_KEY_F8);
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::mode(app), int(Mode::sounds));
    write_shot(folder, "sounds");
    key(ENAGA_KEY_CLR);

    // EDIT's pictures (docs/CONTROLS.md, "Waveforms and envelopes"), on track 1 so the default
    // beat's own tracks are left alone: a break with its window, slices and a playhead; the same
    // break as GRAIN, its grains in the air; SAMPLE's AMP envelope; a synth's filter envelope.
    track_with_break(MachineId::sample);
    post_cmd_track_param(0, 1, 20);                 // STA
    post_cmd_track_param(0, 2, 110);                // LEN
    post_cmd_track_param(0, 3, 25);                 // SLC 4
    post_cmd_track_param(0, 9, 127);                // DEC: hold
    play_blocks(1600);                              // past the notices the keys left
    note_on_track_1();
    write_shot(folder, "edit_wave", 50);
    edit_page_to(Page::amp);
    post_cmd_track_param(0, 8, 30);                 // ATK
    post_cmd_track_param(0, 9, 70);                 // DEC
    write_shot(folder, "edit_wave_amp");
    back_to_a_kick();
    track_with_break(MachineId::grain);
    post_cmd_track_param(0, 0, 40);                 // POS
    post_cmd_track_param(0, 3, 30);                 // SPR
    play_blocks(1600);
    note_on_track_1();
    write_shot(folder, "edit_grain", 120);
    back_to_a_kick();
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::va_mono));
    pump(4);
    key(ENAGA_KEY_F8);
    edit_page_to(Page::fltr);
    post_cmd_track_param(0, 9, 90);                 // ENV
    post_cmd_track_param(0, kSlotFdec, 50);         // FDE
    post_cmd_track_param(0, kAsrFirst + 3, 30);     // FSU
    post_cmd_track_param(0, kAsrFirst + 1, 80);     // SUS: the note holds
    write_shot(folder, "edit_vfltr");
    for (int i = 0; i < kAsrParams; i++) post_cmd_track_param(0, uint8_t(kAsrFirst + i), 0);
    back_to_a_kick();
    // WAVE MONO's SCAN page: PING from POS 2 up to END 12, slow to start.
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::wave_mono));
    pump(4);
    key(ENAGA_KEY_F8);
    post_cmd_track_param(0, 1, 16);                 // POS
    post_cmd_track_param(0, kScnFirst + 0, 5);      // MOD PING
    post_cmd_track_param(0, kScnFirst + 1, 96);     // SPD a beat
    post_cmd_track_param(0, kScnFirst + 2, 100);    // END
    post_cmd_track_param(0, kScnFirst + 3, 90);     // CRV
    edit_page_to(Page::scn);
    write_shot(folder, "edit_scan");
    back_to_a_kick();

    // Last, so the shots before it keep their timing. ZONES over the track menu, on a SAMPLE track of four zones (docs/MANUAL.md, "Zones").
    {
        key(ENAGA_KEY_F4);
        const int track = UiProbe::selected(app);
        KitTrack &kit = app_engine().project_for_load().kit.tracks[track];
        static KitTrack was;
        was = kit;
        post_track(Cmd::set_machine, track, uint8_t(MachineId::sample));
        pump(4);
        zones_clear(kit);
        for (int i = 0; i < kSamplePathBytes; i++) kit.sample[i] = '\0';
        const char *const files[4] = {"/SAMPLES/KITS/KICK.WAV", "/SAMPLES/KITS/CLAP.WAV",
                                      "/SAMPLES/KITS/HAT.WAV", "/SAMPLES/LOOPS/RUMBLE.WAV"};
        for (const char *f : files) zone_add(kit, f);
        kit.zones[1].choke = 1;
        kit.zones[2].level = -3;
        kit.zones[3].mode = kZoneModeBar4;
        kit.zones[3].choke = 1;
        app.on_key(ENAGA_KEY_OK, true);
        pump(600);
        app.on_key(ENAGA_KEY_OK, false);
        while (UiProbe::track_menu_cursor(app) != kTrackZones) key(ENAGA_KEY_DOWN);
        key(ENAGA_KEY_OK);
        key(ENAGA_KEY_DOWN);
        key(ENAGA_KEY_DOWN);
        key(ENAGA_KEY_DOWN);
        CHECK(UiProbe::zones_view(app));
        write_shot(folder, "zones", 2000);
        key(ENAGA_KEY_OK);
        key(ENAGA_KEY_CLR);
        kit = was;
    }

    // PREP on a take: a decaying hit after a little silence, trimmed and normalized
    // (docs/MANUAL.md, "Prepping a sample").
    {
        const int track = UiProbe::selected(app);
        KitTrack &kit = app_engine().project_for_load().kit.tracks[track];
        static KitTrack was;
        was = kit;
        static uint8_t bytes[44 + 2 * 8000];
        enaga::wav::Format format;
        format.channels = 1;
        format.rate = 48000;
        format.bits = 16;
        enaga::wav::header(bytes, format, 8000u * 2u);
        for (int f = 0; f < 8000; f++) {
            const int t = f - 600;
            const int phase = t % 96;
            const int tri = phase < 48 ? phase * 2 - 48 : 144 - phase * 2;     // -48..48
            const int amp = t < 0 ? 0 : (t > 6000 ? 0 : 6000 - t);
            const int16_t v = int16_t(tri * amp / 24);                         // up to 12,000
            bytes[44 + 2 * f] = uint8_t(uint16_t(v) & 0xFFu);
            bytes[45 + 2 * f] = uint8_t(uint16_t(v) >> 8);
        }
        enaga::files::make_folder("/RECORD");
        host.write_file("/RECORD/STRATA_9.WAV", bytes, sizeof bytes);
        post_track(Cmd::set_machine, track, uint8_t(MachineId::sample));
        pump(4);
        zones_clear(kit);
        CHECK(app_storage().request_sample_file(track, "/RECORD/STRATA_9.WAV"));
        CHECK(pump_until_idle());
        app.on_key(ENAGA_KEY_OK, true);
        pump(600);
        app.on_key(ENAGA_KEY_OK, false);
        while (UiProbe::track_menu_cursor(app) != kTrackPrep) key(ENAGA_KEY_DOWN);
        key(ENAGA_KEY_OK);
        key(ENAGA_KEY_PUSH_A);
        CHECK(pump_until_idle());
        app.on_encoder(1, -40);
        key(ENAGA_KEY_PUSH_D);
        pump(4);
        CHECK(UiProbe::prep_view(app));
        write_shot(folder, "prep", 2000);
        // SLICE: MAN from the cuts AUTO makes, a point added and the next one selected.
        key(ENAGA_KEY_SELECT_RIGHT);
        key(ENAGA_KEY_PUSH_D);
        pump(2);
        key(ENAGA_KEY_PUSH_D);
        pump(2);
        key(ENAGA_KEY_OK);
        pump(2);
        key(ENAGA_KEY_OK);
        pump(2);
        key(ENAGA_KEY_LEFT);
        pump(2);
        write_shot(folder, "prep_slice", 2000);
        key(ENAGA_KEY_SELECT_RIGHT);
        key(ENAGA_KEY_OK);
        write_shot(folder, "prep_write", 2000);
        key(ENAGA_KEY_CLR);
        key(ENAGA_KEY_SELECT_LEFT);
        key(ENAGA_KEY_SELECT_LEFT);
        key(ENAGA_KEY_OK);
        key(ENAGA_KEY_CLR);
        post_track(Cmd::set_slice_mode, track, kSliceEqual);
        pump(2);
        kit = was;
    }

    // After PREP, so the shots before keep their timing: the screens the emulator walk shot
    // alone before (docs/MANUAL.md, docs/CHEATSHEET.md), and the pages of 0.7.0.
    {
        // Track 1 a kick again (ZONES and PREP left it a SAMPLE track) and the beat playing.
        post_track(Cmd::set_machine, 0, uint8_t(MachineId::kick));
        pump(4);
        key(ENAGA_KEY_F4);
        key(ENAGA_KEY_F5);
        play_blocks(900);

        // The track menu, held OK in GRID, on track 1.
        key(ENAGA_KEY_F4);
        app.on_pad_press(0, 100);
        app.on_pad_release(0);
        app.on_key(ENAGA_KEY_OK, true);
        pump(600);
        app.on_key(ENAGA_KEY_OK, false);
        CHECK(UiProbe::track_menu(app));
        for (int i = 0; i < kTrackRowCount && UiProbe::track_menu_cursor(app) != 0; i++) key(ENAGA_KEY_UP);
        CHECK_EQ(UiProbe::track_menu_cursor(app), 0);
        write_shot(folder, "trackmenu");
        key(ENAGA_KEY_CLR);

        // The FUNC menu's SET part: the right screen key jumps to CLICK.
        shift_key(ENAGA_KEY_F4);
        key(ENAGA_KEY_SELECT_RIGHT);
        CHECK_EQ(UiProbe::menu_cursor(app), 14);
        write_shot(folder, "menu_click");
        key(ENAGA_KEY_CLR);

        // ENERGY +12 on GRID, its notice still up; then back to rest.
        key(ENAGA_KEY_F4);
        app.on_key(ENAGA_KEY_F1, true);
        app.on_encoder(4, +6);
        app.on_key(ENAGA_KEY_F1, false);
        CHECK_EQ(int(UiProbe::energy(app)), 12);
        write_shot(folder, "energy", 200);
        app.on_key(ENAGA_KEY_F1, true);
        app.on_encoder(4, -6);
        app.on_key(ENAGA_KEY_F1, false);
        pump(2);
        CHECK_EQ(int(UiProbe::energy(app)), 0);

        // EDIT's MIX page on track 3, the hats: some width and chorus, then put back.
        app.on_pad_press(4, 100);
        app.on_pad_release(4);
        key(ENAGA_KEY_F8);
        edit_page_to(Page::mix);
        const TrackParams before_mix = app_engine().params(2);
        const uint8_t mix[kMixParams] = {50, 24, 0, 40};      // WID, CHO, SLP, DCK
        for (int i = 0; i < kMixParams; i++) post_cmd_track_param(2, uint8_t(kMixFirst + i), mix[i]);
        pump(2);
        write_shot(folder, "edit_mix");
        for (int i = 0; i < kMixParams; i++) {
            post_cmd_track_param(2, uint8_t(kMixFirst + i), before_mix.v[kMixFirst + i]);
        }
        pump(2);
        edit_page_to(Page::src);

        // MIXER's CLIP (LOUD) and DRUMS pages, as the factory project sets them.
        mixer_page(app, kMixerShapePage + 1);
        write_shot(folder, "mixer_clip");
        mixer_page(app, kMixerShapePage + 2);
        write_shot(folder, "mixer_drums");
        mixer_page(app, 0);
    }

    // The live layer on the factory beat: TRANSPOSE on GRID, PERFORM's FUNC layer (VariSpeed and
    // LIVE RND), and LAUNCH with track 3 on slot A02's part. Each is put back after its shot.
    {
        key(ENAGA_KEY_F4);
        app.on_pad_press(4, 100);                   // track 3
        app.on_pad_release(4);
        pump(1600);
        shift_key(ENAGA_KEY_SELECT_RIGHT);
        shift_key(ENAGA_KEY_SELECT_RIGHT);
        write_shot(folder, "transpose", 200);
        shift_key(ENAGA_KEY_SELECT_LEFT);
        shift_key(ENAGA_KEY_SELECT_LEFT);
        pump(1600);

        shift_key(ENAGA_KEY_F7);                    // PERFORM
        pump(1600);
        app.on_key(ENAGA_KEY_F1, true);
        app.on_encoder(2, +12);                     // VS +1.2
        app.on_encoder(3, +2);                      // RND
        write_shot(folder, "perform_func", 40);
        app.on_encoder(2, -12);
        app.on_encoder(3, -2);
        app.on_key(ENAGA_KEY_F1, false);
        pump(2);
        CHECK_EQ(UiProbe::vari(app), 0);

        key(ENAGA_KEY_F4);
        pump(2);
        key(ENAGA_KEY_F3);                          // PROJECT twice: LAUNCH
        key(ENAGA_KEY_F3);
        pump(2);
        CHECK_EQ(UiProbe::project_page(app), 5);    // the last page, LAUNCH
        key(ENAGA_KEY_STEP1 + 1);                   // track 3 plays A02's part
        write_shot(folder, "launch");
        key(ENAGA_KEY_CLR);                         // and its own again
        pump(4);
    }

    key(ENAGA_KEY_F6);
    key(ENAGA_KEY_F4);
    host.set_device(0);
    host.set_audio_load(0);
}

// --- KEYS on the pads: the two pressure-sensitive rows are a piano ---------------------------
//
// Roland on the unit: the STEP keys are not where you play. The two pad rows are, being
// pressure-sensitive and laid out like a keyboard, upper seven between lower eight.

TEST(ui_keys_plays_the_pads_as_a_piano) {
    Strata &app = fresh();
    open_keys();
    const int c = UiProbe::pad_note(app, 0);
    CHECK_EQ(c % 12, 0);                                   // lower 1 is a C
    pump(2);
    check_layout(app, "KEYS, the piano and the step page");
    CHECK(screen_has(app, "STEP KEYS 1-16"));             // the STEP keys are steps (D12)
    // Lower row: the white keys C D E F G A B C.
    const int white[8] = {0, 2, 4, 5, 7, 9, 11, 12};
    for (int i = 0; i < 8; i++) CHECK_EQ(UiProbe::pad_note(app, 2 * i) - c, white[i]);
    // Upper row, between them: C# D#, no key between E and F, F# G# A#, none after B.
    const int black[7] = {1, 3, -1, 6, 8, 10, -1};
    for (int i = 0; i < 7; i++) {
        const int note = UiProbe::pad_note(app, 2 * i + 1);
        CHECK_EQ(note < 0 ? -1 : note - c, black[i]);
    }

    // A pad holds its note until it comes up, on the selected track, and says which note.
    key(ENAGA_KEY_DOWN);                                   // track 2
    CHECK_EQ(UiProbe::selected(app), 1);
    app.on_pad_press(4, 90);                               // E
    CHECK_EQ(UiProbe::pad_held_note(app, 4), c + 4);
    CHECK_EQ(UiProbe::selected(app), 1);                   // a pad is a note, not a track
    CHECK(std::strncmp(UiProbe::notice(app), "T2 E", 4) == 0);
    pump(2);
    check_layout(app, "KEYS, a pad held");
    app.on_pad_release(4);
    CHECK_EQ(UiProbe::pad_held_note(app, 4), -1);

    // The two upper pads with no black key walk the octave; the rest of the upper row is notes,
    // not FILL or MUTATE.
    const int octave = UiProbe::keys_octave(app);
    app.on_pad_press(13, 100);
    app.on_pad_release(13);
    CHECK_EQ(UiProbe::keys_octave(app), octave + 1);
    CHECK_EQ(UiProbe::pad_note(app, 0), c + 12);
    app.on_pad_press(5, 100);
    app.on_pad_release(5);
    CHECK_EQ(UiProbe::keys_octave(app), octave);
    app.on_pad_press(1, 100);                              // C#, not FILL
    CHECK_EQ(UiProbe::pad_held_note(app, 1), c + 1);
    CHECK(!UiProbe::fill_held(app));
    // Leaving KEYS with a pad down lets the note go.
    key(ENAGA_KEY_F4);
    CHECK_EQ(UiProbe::pad_held_note(app, 1), -1);
    app.on_pad_release(1);
    pump(2);
}

// KEYS LAYOUT SCALE (FUNC menu; review 2026-11-29, proposal 5): the lower pads are the key's
// degrees and the octave, an upper pad the lower one to its left an octave up, the octave pads
// stay; on a chord track a lower pad plays its degree's triad, recorded onto one step.
TEST(ui_keys_scale_layout_plays_the_key_and_chords_on_a_poly_track) {
    Strata &app = fresh();
    post_cmd(Cmd::set_root, 9);                            // A
    post_cmd(Cmd::set_scale, uint8_t(Scale::minor));
    post_track(Cmd::set_machine, 6, uint8_t(MachineId::va_poly));
    pump(4);
    CHECK(!app_engine().project().settings.keys_scale);
    menu_toggle(kMenuKeysLayout);
    pump(2);
    CHECK(app_engine().project().settings.keys_scale);
    open_keys();
    pump(2);
    check_layout(app, "KEYS, SCALE");

    // A minor from the A of the current octave: A B C D E F G A.
    const int a = UiProbe::pad_note(app, 0);
    CHECK_EQ(a % 12, 9);
    const int degrees[8] = {0, 2, 3, 5, 7, 8, 10, 12};
    for (int i = 0; i < 8; i++) CHECK_EQ(UiProbe::pad_note(app, 2 * i) - a, degrees[i]);
    // The upper pads: the lower pad to their left an octave up; 5 and 13 still walk the octave.
    for (int k : {0, 1, 3, 4, 5}) CHECK_EQ(UiProbe::pad_note(app, 2 * k + 1), UiProbe::pad_note(app, 2 * k) + 12);
    CHECK_EQ(UiProbe::pad_note(app, 5), -1);
    CHECK_EQ(UiProbe::pad_note(app, 13), -1);
    // Every pad is in the key: none of them dark.
    for (int pad = 0; pad < 15; pad++) {
        const int sum = UiProbe::pad_r(app, pad) + UiProbe::pad_g(app, pad) + UiProbe::pad_b(app, pad);
        CHECK(sum > 0);
    }

    // On a mono track a pad is one note.
    app.on_pad_press(0, 100);
    CHECK_EQ(UiProbe::pad_held_note(app, 0), a);
    CHECK(std::strncmp(UiProbe::notice(app), "T1 A", 4) == 0);
    app.on_pad_release(0);

    // On the POLY track the lower pads are the key's triads: i is A minor, III C major, ii dim.
    while (UiProbe::selected(app) != 6) key(ENAGA_KEY_DOWN);
    app.on_pad_press(0, 100);
    pump(2);
    CHECK(std::strstr(UiProbe::notice(app), " MIN") != nullptr);
    app.on_pad_release(0);
    app.on_pad_press(4, 100);
    CHECK(std::strstr(UiProbe::notice(app), " MAJ") != nullptr);
    app.on_pad_release(4);
    app.on_pad_press(2, 100);
    CHECK(std::strstr(UiProbe::notice(app), " DIM") != nullptr);
    app.on_pad_release(2);
    app.on_pad_press(1, 100);                              // upper: one note, a melody over them
    CHECK(std::strstr(UiProbe::notice(app), " MIN") == nullptr);
    CHECK(std::strstr(UiProbe::notice(app), " MAJ") == nullptr);
    app.on_pad_release(1);
    pump(4);
    check_layout(app, "KEYS, SCALE, a chord played");

    // Recorded, the chord is one step of three notes.
    FakeHost &host = FakeHost::the();
    host.set_running(true);
    host.set_position(96);
    key(ENAGA_KEY_F2);                                     // REC on
    app.on_pad_press(8, 90);                               // v: E minor
    pump(2);
    app.on_pad_release(8);
    pump(2);
    key(ENAGA_KEY_F2);
    host.set_running(false);
    int where = -1;
    for (int st = 0; st < kStepsPerTrack; st++) {
        if (trig_at(6, st)) where = st;
    }
    CHECK(where >= 0);
    if (where >= 0) {
        uint8_t notes[1 + kStepExtraNotes];
        notes[0] = step_of(6, where).note;
        const int count = 1 + step_extra_notes(app_engine().pattern(), 6, where, notes + 1);
        CHECK_EQ(count, 3);
        CHECK_EQ(int(notes[0]), a + 7);
    }

    menu_toggle(kMenuKeysLayout);                          // back to the piano
    pump(2);
    CHECK(!app_engine().project().settings.keys_scale);
}

// CATCH (FUNC menu; core/catchring.hpp): KEYS pads played with REC off write nothing, and CATCH
// then writes them as a take would have, with the hold's LEN; one undo level takes it back, and
// a second CATCH finds nothing, since the first emptied the ring.
TEST(ui_catch_writes_what_was_played_with_rec_off) {
    Strata &app = fresh();
    key(ENAGA_KEY_F8);
    for (int i = 0; i < 6; i++) key(ENAGA_KEY_DOWN);    // track 7, VA POLY
    CHECK_EQ(UiProbe::selected(app), 6);
    open_keys();
    FakeHost &host = FakeHost::the();
    host.set_running(true);
    host.set_position(96);                               // step 5 (index 4)
    CHECK(!UiProbe::rec(app));

    const int first = UiProbe::pad_note(app, 4);
    const int second = UiProbe::pad_note(app, 8);
    app.on_pad_press(4, 90);
    pump(2);
    host.set_position(96 + 4 * 24);                      // held four steps
    app.on_pad_release(4);
    pump(2);
    host.set_position(96 + 8 * 24);                      // step 13 (index 12), a quick tap
    app.on_pad_press(8, 70);
    app.on_pad_release(8);
    pump(2);
    for (int s = 0; s < kStepsPerTrack; s++) CHECK(!trig_at(6, s));   // REC was off

    host.set_position(96 + 10 * 24);
    menu_run(kMenuCatch);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "CATCH T7 2 NOTES");
    CHECK(trig_at(6, 4));
    CHECK_EQ(int(step_of(6, 4).note), first);
    CHECK_EQ(int(step_of(6, 4).velocity), 90);
    CHECK_EQ(int(step_of(6, 4).length), 12);             // the four-step hold
    CHECK(trig_at(6, 12));
    CHECK_EQ(int(step_of(6, 12).note), second);
    CHECK_EQ(int(step_of(6, 12).velocity), 70);
    int trigs = 0;
    for (int s = 0; s < kStepsPerTrack; s++) trigs += trig_at(6, s) ? 1 : 0;
    CHECK_EQ(trigs, 2);

    // Caught once: the ring is empty.
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "CATCH: NOTHING PLAYED");
    key(ENAGA_KEY_CLR);

    // One undo level takes the whole catch back.
    shift_key(ENAGA_KEY_CLR);
    pump(2);
    for (int s = 0; s < kStepsPerTrack; s++) CHECK(!trig_at(6, s));

    // A note from before a restart is not this run's: START empties the ring.
    app.on_pad_press(4, 90);
    app.on_pad_release(4);
    pump(2);
    app.on_transport(ENAGA_TRANSPORT_START, 0);
    menu_run(kMenuCatch);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "CATCH: NOTHING PLAYED");
    key(ENAGA_KEY_CLR);

    // Stopped: nothing to catch onto.
    host.set_running(false);
    menu_run(kMenuCatch);
    CHECK_EQ(UiProbe::notice(app), "CATCH: PLAY FIRST");
    key(ENAGA_KEY_CLR);
}

TEST(ui_keys_pads_record_at_their_own_velocity) {
    Strata &app = fresh();
    open_keys();
    FakeHost &host = FakeHost::the();
    host.set_running(true);
    host.set_position(96);
    key(ENAGA_KEY_F2);                                     // REC on
    const int note = UiProbe::pad_note(app, 8);            // G
    app.on_pad_press(8, 57);
    app.on_pad_release(8);
    pump(2);
    int trigs = 0, where = -1;
    for (int s = 0; s < kStepsPerTrack; s++) {
        if (trig_at(0, s)) { trigs++; where = s; }
    }
    CHECK_EQ(trigs, 1);
    CHECK(where >= 0);
    CHECK_EQ(int(step_of(0, where).note), note);
    CHECK_EQ(int(step_of(0, where).velocity), 57);        // the pad's, not a key's 100
    key(ENAGA_KEY_F2);
    host.set_running(false);
    (void)app;
}

TEST(ui_keys_lights_the_pads_as_a_keyboard_and_func_keeps_the_pad_jobs) {
    Strata &app = fresh();
    open_keys();
    pump(2);
    // Whatever key and scale the project has: the root bright, the scale's other notes dim, the
    // rest dark, the two octave pads dim white.
    const uint8_t root = app_engine().key_root();
    const int scale = int(app_engine().key_scale());
    int dark = 0;
    for (int pad = 0; pad < 15; pad++) {
        const int sum = UiProbe::pad_r(app, pad) + UiProbe::pad_g(app, pad) + UiProbe::pad_b(app, pad);
        const int note = UiProbe::pad_note(app, pad);
        if (note < 0) {
            CHECK_EQ(int(UiProbe::pad_r(app, pad)), 2);
            continue;
        }
        const bool in_scale = scale_fold(uint8_t(note), root, scale) == uint8_t(note);
        if (note % 12 == root) {
            CHECK(sum > UiProbe::pad_r(app, 5) * 3);
        } else if (in_scale) {
            CHECK(sum > 0);
        } else {
            CHECK_EQ(sum, 0);
            dark++;
        }
    }
    CHECK(scale == int(Scale::chromatic) || dark > 0);
    app.on_pad_press(2, 100);                              // held: white
    pump(2);
    CHECK_EQ(int(UiProbe::pad_r(app, 2)), 10);
    CHECK_EQ(int(UiProbe::pad_b(app, 2)), 10);
    app.on_pad_release(2);

    // FUNC + a lower pad is still the mute (at once here: the box is stopped).
    app.on_key(ENAGA_KEY_F1, true);
    app.on_pad_press(4, 100);
    app.on_pad_release(4);
    app.on_key(ENAGA_KEY_F1, false);
    CHECK_EQ(UiProbe::pad_held_note(app, 4), -1);
    CHECK(std::strstr(UiProbe::notice(app), "MUTE") != nullptr);
    key(ENAGA_KEY_F4);
    pump(2);
}

// --- NOTE view: TUN and PIT as notes (core/tuning.hpp) ----------------------------------------

namespace {

// Track 1 as `machine`, on its EDIT page at `page`, with its tuning byte at `value`.
void tune_track_in_edit(MachineId machine, Page page, uint8_t value) {
    post_track(Cmd::set_machine, 0, uint8_t(machine));
    pump(4);
    Command command;
    command.cmd = Cmd::set_param;
    command.a = uint8_t(tune_param(uint8_t(machine)));
    command.b = value;
    app_engine().commands().post(command);
    pump(2);
    key(ENAGA_KEY_F4);
    key(ENAGA_KEY_F8);
    while (UiProbe::param_page(the_app()) != int(page)) key(ENAGA_KEY_SELECT_RIGHT);
}

}  // namespace

TEST(ui_tun_reads_as_a_note_and_turns_a_semitone_a_click) {
    Strata &app = fresh();
    CHECK(UiProbe::tune_notes(app));                   // on from the start
    tune_track_in_edit(MachineId::va_mono, Page::src, 64);
    CHECK(screen_has(app, "C-4"));                     // TUN 64: a C-4 step plays C-4

    app.on_encoder(0, +1);
    pump(2);
    CHECK_EQ(int(app_engine().params(0).v[0]), 67);    // C#4, as near as the byte gets
    for (int i = 0; i < 6; i++) {
        app.on_encoder(0, +1);
        pump(2);
    }
    CHECK_EQ(int(app_engine().params(0).v[0]), 83);    // seven clicks: G-4, 12.5 cents sharp
    CHECK(screen_has(app, "G-4+"));
    app.on_encoder(0, +5);                             // a fast turn: five notes in one event
    pump(2);
    CHECK_EQ(int(app_engine().params(0).v[0]), 96);    // C-5 exactly
    check_layout(app, "EDIT SRC, MNO, TUN as a note");

    // The other knobs on the page are untouched by the view: TON (knob C on a VA's SRC since
    // D8; CUT moved to FLTR) still moves one count.
    const uint8_t tone = app_engine().params(0).v[kSlotTone];
    app.on_encoder(2, +1);
    pump(2);
    CHECK_EQ(int(app_engine().params(0).v[kSlotTone]), int(tone) + 1);
}

TEST(ui_pushing_the_tun_knob_switches_between_note_and_number) {
    Strata &app = fresh();
    tune_track_in_edit(MachineId::va_mono, Page::src, 64);

    key(ENAGA_KEY_PUSH_A);
    CHECK(!UiProbe::tune_notes(app));
    CHECK(std::strcmp(UiProbe::notice(app), "TUN AS NUMBERS") == 0);
    pump(2000);                                        // let the notice go
    CHECK(screen_has(app, "064"));
    CHECK(!screen_has(app, "C-4"));
    app.on_encoder(0, +1);                             // numbers: one count a click again
    pump(2);
    CHECK_EQ(int(app_engine().params(0).v[0]), 65);

    key(ENAGA_KEY_PUSH_A);
    CHECK(UiProbe::tune_notes(app));
    CHECK(std::strcmp(UiProbe::notice(app), "TUN AS NOTES") == 0);

    // Another knob's push does not switch it, nor does A on a page where A is not TUN.
    key(ENAGA_KEY_PUSH_B);
    CHECK(UiProbe::tune_notes(app));
    key(ENAGA_KEY_SELECT_RIGHT);
    key(ENAGA_KEY_PUSH_A);
    CHECK(UiProbe::tune_notes(app));
    key(ENAGA_KEY_SELECT_LEFT);

    // FUNC + push A is still the kill EQ.
    shift_key(ENAGA_KEY_PUSH_A);
    pump(2);
    CHECK(UiProbe::tune_notes(app));
    CHECK_EQ(int(app_engine().project().settings.eq_kills), 0x1);
    shift_key(ENAGA_KEY_PUSH_A);
    pump(2);

    // And on GRID, where the slots along the bottom show the same page (in the small font since
    // the live visuals' rebuild, drawn from the same append_param_value as EDIT's rows).
    key(ENAGA_KEY_F4);
    CHECK_EQ(UiProbe::mode(app), int(Mode::grid));
    key(ENAGA_KEY_PUSH_A);
    CHECK(!UiProbe::tune_notes(app));
    key(ENAGA_KEY_PUSH_A);
    CHECK(UiProbe::tune_notes(app));

    // And in KEYS, where A-D turn the EDIT page too and a turn echoes the note.
    key(ENAGA_KEY_F4);
    CHECK_EQ(UiProbe::mode(app), int(Mode::keys));
    app.on_encoder(0, +12);
    pump(2);
    CHECK_EQ(int(app_engine().params(0).v[0]), 96);
    CHECK(screen_has(app, "TUN C-5"));
    key(ENAGA_KEY_PUSH_A);
    CHECK(!UiProbe::tune_notes(app));
}

TEST(ui_a_held_step_still_takes_the_push_and_locks_tun_in_notes) {
    Strata &app = fresh();
    tune_track_in_edit(MachineId::va_mono, Page::src, 64);
    const int kStep = 4;

    step_down(kStep);
    app.on_encoder(0, +12);                            // an octave up, on this step only
    pump(2);
    uint8_t locked = 0;
    CHECK(pattern_get_lock(app_engine().pattern(), 0, kStep, 0, locked));
    CHECK_EQ(int(locked), 96);
    CHECK_EQ(int(app_engine().params(0).v[0]), 64);    // the kit did not move

    key(ENAGA_KEY_PUSH_A);                             // with the step held: clear the lock
    pump(2);
    CHECK(UiProbe::tune_notes(app));                   // not a switch of the view
    CHECK(!pattern_get_lock(app_engine().pattern(), 0, kStep, 0, locked));
    step_up(kStep);
    pump(2);
}

TEST(ui_grain_pit_is_on_amp_and_switches_there) {
    Strata &app = fresh();
    tune_track_in_edit(MachineId::grain, Page::amp, 64);
    CHECK(screen_has(app, "C-4"));
    app.on_encoder(1, -12);                            // PIT is knob B: DEC is first on AMP
    pump(2);
    CHECK_EQ(int(tune_note(uint8_t(MachineId::grain), app_engine().params(0).v[8])), 48);
    check_layout(app, "EDIT AMP, GRN, PIT as a note");
    key(ENAGA_KEY_PUSH_B);
    CHECK(!UiProbe::tune_notes(app));
    // On SRC, A is POS: no switch.
    key(ENAGA_KEY_SELECT_LEFT);
    key(ENAGA_KEY_SELECT_LEFT);
    CHECK_EQ(UiProbe::param_page(app), int(Page::src));
    key(ENAGA_KEY_PUSH_A);
    CHECK(!UiProbe::tune_notes(app));
    key(ENAGA_KEY_SELECT_RIGHT);
    key(ENAGA_KEY_SELECT_RIGHT);
    key(ENAGA_KEY_PUSH_B);
    CHECK(UiProbe::tune_notes(app));
}

TEST(ui_grain_shows_its_knobs_in_units_and_ok_on_edit_opens_its_sounds) {
    Strata &app = fresh();
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::grain));    // loads CLOUD
    pump(4);
    key(ENAGA_KEY_F8);
    pump(2);
    // EDIT keeps the page an earlier test left it on: walk back to SRC.
    for (int i = 0; i < 8 && UiProbe::param_page(app) != int(Page::src); i++) {
        key(ENAGA_KEY_SELECT_LEFT);
    }
    CHECK_EQ(UiProbe::param_page(app), int(Page::src));
    CHECK(screen_has(app, "151MS"));          // SIZ 84
    CHECK(screen_has(app, "X4.3"));           // DEN 104: grains in the air
    CHECK(screen_has(app, "NO FILE") || screen_has(app, ".WAV"));   // the file line
    check_layout(app, "EDIT SRC, GRN in units");
    key(ENAGA_KEY_SELECT_RIGHT);
    key(ENAGA_KEY_SELECT_RIGHT);
    CHECK_EQ(UiProbe::param_page(app), int(Page::amp));
    CHECK(screen_has(app, "HOLD"));           // DEC 127
    for (int i = 0; i < 5; i++) key(ENAGA_KEY_SELECT_RIGHT);
    CHECK_EQ(UiProbe::param_page(app), int(Page::osc));
    CHECK(screen_has(app, "SCN"));
    CHECK(screen_has(app, "D15"));            // PSP 24: a 15-cent detune
    check_layout(app, "EDIT OSC, GRN");
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(UiProbe::mode(app), int(Mode::sounds));
    CHECK(screen_has(app, "CLOUD"));
    key(ENAGA_KEY_CLR);
    post_track(Cmd::set_machine, 0, 0);
    pump(4);
    key(ENAGA_KEY_F4);
}

TEST(ui_layout_tun_as_a_note_on_every_pitched_machine) {
    Strata &app = fresh();
    const MachineId machines[] = {MachineId::kick, MachineId::snare, MachineId::hat,
                                  MachineId::perc, MachineId::sample, MachineId::va_mono,
                                  MachineId::va_poly};
    for (MachineId m : machines) {
        static const uint8_t kValues[] = {0, 37, 83, 127};
        for (uint8_t v : kValues) {
            tune_track_in_edit(m, Page::src, v);
            check_layout(app, "EDIT SRC, TUN as a note");
            key(ENAGA_KEY_F4);
            check_layout(app, "GRID, TUN as a note");
        }
    }
    CHECK_EQ(int(app_engine().params(0).v[0]), 127);
    key(ENAGA_KEY_F8);                                 // EDIT: its rows are in the big font
    CHECK(screen_has(app, "C-6"));                     // PLY at 127: +23.6 from C-4
}

// The sidechain duck's three MIXER pages: a depth per track, then source, attack, hold, release.
TEST(ui_the_duck_pages_set_each_tracks_depth_the_source_and_the_times) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    const Kit &kit = engine.project().kit;

    // DCK 5-8: C is track 7's depth, one percent a click.
    mixer_page(app, kMixerDuckDepthPage + 1);
    const int depth = int(kit.tracks[6].duck);
    app.on_encoder(2, +5);
    pump(2);
    CHECK_EQ(int(kit.tracks[6].duck), depth + 5);
    CHECK(app_storage().dirty());
    CHECK(std::strcmp(UiProbe::notice(app), "T7 DUCK DEPTH") == 0);
    CHECK(screen_has(app, "DCK 5-8"));                   // the page's tab
    app.on_encoder(2, -5);
    pump(2);
    CHECK_EQ(int(kit.tracks[6].duck), depth);

    // DUCK: A walks the source a track a click, D the release five milliseconds a click.
    mixer_page(app, kMixerDuckPage);
    const int source = int(kit.duck.source);
    const int release = int(kit.duck.release);
    app.on_encoder(0, +1);
    app.on_encoder(3, -2);
    pump(2);
    CHECK_EQ(int(kit.duck.source), source + 1);
    CHECK_EQ(engine.duck_source(), source + 1);
    CHECK_EQ(int(kit.duck.release), release - 2);
    CHECK(std::strcmp(UiProbe::notice(app), "DUCK RELEASE") == 0);
    CHECK(screen_has(app, "DUCKS UNDER T2"));

    // Back on DCK 1-4 the new source's strip says so instead of a depth.
    mixer_page(app, kMixerDuckDepthPage);
    draw_now();
    bool source_strip = false;
    for (int i = 0; i < FakeHost::the().text_count(); i++) {
        const FakeHost::TextDraw &t = FakeHost::the().text_draw(i);
        source_strip = source_strip || (std::strcmp(t.text, "SRC") == 0 && t.x == 16);
    }
    CHECK(source_strip);
    app.on_encoder(1, +1);
    pump(2);
    CHECK(std::strcmp(UiProbe::notice(app), "T2 IS THE SOURCE") == 0);
    app.on_encoder(1, -1);

    mixer_page(app, kMixerDuckPage);
    app.on_encoder(0, -1);
    app.on_encoder(3, +2);
    pump(2);
    CHECK_EQ(int(kit.duck.source), source);
    CHECK_EQ(int(kit.duck.release), release);
}

TEST(ui_click_and_count_in_rows_and_play_with_rec_counts_in) {
    // The FUNC menu's CLICK flips, COUNT-IN walks OFF 1 BAR 2 BAR; PLAY from stop with REC on
    // arms the count-in before it starts the clock, and without REC it does not.
    Strata &app = fresh();
    Engine &engine = app_engine();
    FakeHost::the().set_running(false);
    menu_to(kMenuClick);
    CHECK(screen_has(app, "CLICK"));
    key(ENAGA_KEY_OK);
    CHECK(std::strcmp(UiProbe::notice(app), "CLICK ON") == 0);
    key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_OK);
    CHECK(std::strcmp(UiProbe::notice(app), "COUNT-IN 1 BAR") == 0);
    key(ENAGA_KEY_RIGHT);
    CHECK(std::strcmp(UiProbe::notice(app), "COUNT-IN 2 BAR") == 0);
    key(ENAGA_KEY_RIGHT);
    CHECK(std::strcmp(UiProbe::notice(app), "COUNT-IN OFF") == 0);
    key(ENAGA_KEY_OK);                         // OK steps on and round: 1 BAR
    CHECK(std::strcmp(UiProbe::notice(app), "COUNT-IN 1 BAR") == 0);
    key(ENAGA_KEY_CLR);

    // PLAY without REC: a plain start.
    key(ENAGA_KEY_F5);
    pump(2);
    CHECK(FakeHost::the().running());
    CHECK_EQ(int(engine.status().count_in_ticks.load()), 0);
    key(ENAGA_KEY_F6);
    pump(2);

    // With REC: one bar of count-in, and the notice counts it down.
    if (!UiProbe::rec(app)) key(ENAGA_KEY_F2);
    key(ENAGA_KEY_F5);
    pump(2);
    CHECK(FakeHost::the().running());
    CHECK_EQ(int(engine.status().count_in_ticks.load()), int(kTicksPerBar));
    FakeHost::the().deliver_tick(0, 0);
    pump();
    app.update(1000);
    CHECK(std::strcmp(UiProbe::notice(app), "COUNT-IN 4") == 0);

    key(ENAGA_KEY_F6);
    key(ENAGA_KEY_F6);
    pump(2);
    if (UiProbe::rec(app)) key(ENAGA_KEY_F2);
    menu_to(kMenuCountIn);
    key(ENAGA_KEY_LEFT);                       // from 1 BAR back to OFF
    CHECK(std::strcmp(UiProbe::notice(app), "COUNT-IN OFF") == 0);
    key(ENAGA_KEY_CLR);
    menu_run(kMenuClick);
    CHECK(std::strcmp(UiProbe::notice(app), "CLICK OFF") == 0);
    key(ENAGA_KEY_CLR);
}

TEST(ui_a_downbeat_played_just_before_the_count_in_ends_records_on_step_1) {
    // A count-in is there so the player comes in on the one, and a hit on the one is as often a
    // hair early as late. Early by less than half a step it belongs to step 1 -- a loop's last
    // ticks already record forward onto the next pass's first step -- but the recorder dropped
    // everything before the count-in's last tick. Earlier than half a step stays the count-in's.
    Strata &app = fresh();
    Engine &engine = app_engine();
    FakeHost &host = FakeHost::the();
    host.set_running(false);
    menu_to(kMenuCountIn);
    key(ENAGA_KEY_OK);                         // 1 BAR
    CHECK(std::strcmp(UiProbe::notice(app), "COUNT-IN 1 BAR") == 0);
    key(ENAGA_KEY_CLR);
    if (!UiProbe::rec(app)) key(ENAGA_KEY_F2);
    key(ENAGA_KEY_F5);
    pump(2);
    CHECK(host.running());
    CHECK_EQ(int(engine.status().count_in_ticks.load()), int(kTicksPerBar));

    // Two steps before the end: still the count-in, nothing records.
    host.set_position(kTicksPerBar - 48);
    app.on_midi(midi(0x90, 36, 100));
    app.on_midi(midi(0x80, 36, 0));
    pump(2);
    for (int s = 0; s < kStepsPerTrack; s++) CHECK(!trig_at(0, s));

    // A quarter of a step early: step 1.
    host.set_position(kTicksPerBar - 6);
    app.on_midi(midi(0x90, 36, 100));
    app.on_midi(midi(0x80, 36, 0));
    pump(2);
    CHECK(trig_at(0, 0));
    int trigs = 0;
    for (int s = 0; s < kStepsPerTrack; s++) trigs += trig_at(0, s) ? 1 : 0;
    CHECK_EQ(trigs, 1);

    key(ENAGA_KEY_F6);
    key(ENAGA_KEY_F6);
    pump(2);
    if (UiProbe::rec(app)) key(ENAGA_KEY_F2);
    menu_to(kMenuCountIn);
    key(ENAGA_KEY_LEFT);                       // back to OFF
    key(ENAGA_KEY_CLR);
    host.set_position(0);
}

TEST(ui_a_hit_before_the_first_block_of_a_count_in_does_not_record) {
    // The audio side publishes the count-in's length at the end of its first block, and the
    // recorder read 0 there until then: a pad hit straight after PLAY recorded onto step 1 in
    // the middle of the count-in. The UI's own armed length covers that block.
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    host.set_running(false);
    menu_to(kMenuCountIn);
    key(ENAGA_KEY_OK);                         // 1 BAR
    key(ENAGA_KEY_CLR);
    if (!UiProbe::rec(app)) key(ENAGA_KEY_F2);
    key(ENAGA_KEY_F5);                         // no block yet: count_in_ticks still 0
    host.set_position(10);
    app.on_midi(midi(0x90, 36, 100));
    app.on_midi(midi(0x80, 36, 0));
    pump(2);
    for (int s = 0; s < kStepsPerTrack; s++) CHECK(!trig_at(0, s));

    key(ENAGA_KEY_F6);
    key(ENAGA_KEY_F6);
    pump(2);
    if (UiProbe::rec(app)) key(ENAGA_KEY_F2);
    menu_to(kMenuCountIn);
    key(ENAGA_KEY_LEFT);
    key(ENAGA_KEY_CLR);
    host.set_position(0);
}

TEST(ui_push_on_the_fader_pages_steps_a_tracks_choke_group) {
    // Choke groups (S4): push A-D on TRK 1-4 / TRK 5-8 steps that strip's track through OFF,
    // 1, 2, 3, 4 and round; the desk shows the group under the machine.
    Strata &app = fresh();
    Engine &engine = app_engine();
    const Kit &kit = engine.project().kit;
    for (uint8_t t = 0; t < kTracks; t++) strata::test::post(Cmd::set_choke, t, 0, 0);
    pump(2);

    mixer_page(app, 1);                                  // TRK 5-8: C is track 7
    key(ENAGA_KEY_PUSH_C);
    pump(2);
    CHECK_EQ(int(kit.tracks[6].choke), 1);
    CHECK(app_storage().dirty());
    CHECK(std::strcmp(UiProbe::notice(app), "T7 CHOKE GROUP 1") == 0);
    CHECK(screen_has(app, "C1"));
    for (int i = 0; i < 3; i++) {
        key(ENAGA_KEY_PUSH_C);
        pump(2);
    }
    CHECK_EQ(int(kit.tracks[6].choke), 4);
    CHECK(screen_has(app, "C4"));
    key(ENAGA_KEY_PUSH_C);
    pump(2);
    CHECK_EQ(int(kit.tracks[6].choke), 0);
    CHECK(std::strcmp(UiProbe::notice(app), "T7 CHOKE OFF") == 0);
    CHECK(!screen_has(app, "C4"));

    // The push keys are numbered B A C D: each push lands on its own strip, and the steps are
    // counted on the audio side (Cmd::set_choke c = 1), so nothing is lost between pumps.
    mixer_page(app, 0);
    key(ENAGA_KEY_PUSH_A);
    key(ENAGA_KEY_PUSH_B);
    key(ENAGA_KEY_PUSH_B);
    key(ENAGA_KEY_PUSH_D);
    pump(2);
    CHECK_EQ(int(kit.tracks[0].choke), 1);
    CHECK_EQ(int(kit.tracks[1].choke), 2);   // two fast pushes are two steps
    CHECK_EQ(int(kit.tracks[3].choke), 1);
    CHECK_EQ(int(kit.tracks[2].choke), 0);

    // Not on the other MIXER pages: the duck's depth pages keep their pushes.
    mixer_page(app, kMixerDuckDepthPage);
    key(ENAGA_KEY_PUSH_A);
    pump(2);
    CHECK_EQ(int(kit.tracks[0].choke), 1);

    for (uint8_t t = 0; t < kTracks; t++) strata::test::post(Cmd::set_choke, t, 0, 0);
    pump(2);
}

// --- the STEP lights show velocity (Roland, 2026-11-23) -------------------------------------

namespace {

void step_field(int step, StepField field, int delta) {
    Command command;
    command.cmd = Cmd::step_field_delta;
    command.track = 0;
    command.step = uint8_t(step);
    command.a = uint8_t(field);
    command.b = uint8_t(int8_t(delta));
    app_engine().commands().post(command);
}

}  // namespace

TEST(ui_the_step_lights_show_velocity_and_blink_a_condition) {
    Strata &app = fresh();
    for (int i = 0; i < 5; i++) { step_down(i); step_up(i); }
    pump(4);
    // Velocities, from whatever a toggled trig gets: 20, 60, 95, 120, and an accented one.
    const int targets[4] = {20, 60, 95, 120};
    for (int i = 0; i < 4; i++) {
        step_field(i, StepField::velocity, targets[i] - int(step_of(0, i).velocity));
    }
    step_field(4, StepField::accent, 1);
    pump(4);
    for (int i = 0; i < 4; i++) CHECK_EQ(int(step_of(0, i).velocity), targets[i]);
    CHECK(step_of(0, 4).flags & kStepAccent);
    g_ms += 1;
    pump(2);
    CHECK_EQ(int(UiProbe::step_green(app, 0)), 1);       // soft
    CHECK_EQ(int(UiProbe::step_green(app, 1)), 3);       // medium
    CHECK_EQ(int(UiProbe::step_green(app, 2)), 6);       // loud
    CHECK_EQ(int(UiProbe::step_green(app, 3)), 10);      // accent by velocity
    CHECK_EQ(int(UiProbe::step_green(app, 4)), 10);      // accent by flag
    CHECK_EQ(int(UiProbe::step_green(app, 5)), 0);       // empty

    // A probability below 100 blinks the step: lit, then dark 200 ms later, then lit again.
    step_field(2, StepField::probability, -50);
    pump(2);
    CHECK(step_of(0, 2).probability < 100);
    int lit = 0, dark = 0;
    for (int t = 0; t < 4; t++) {
        // 199 + the 1 pump adds: exactly half a blink apart. At 201 the four reads drifted 3 ms,
        // and whenever an earlier test left g_ms within 3 ms of an edge two reads fell in one
        // half and the count depended on test order.
        g_ms += 199;
        pump(1);
        if (UiProbe::step_green(app, 2) == 6) lit++;
        if (UiProbe::step_green(app, 2) == 0) dark++;
    }
    CHECK_EQ(lit, 2);
    CHECK_EQ(dark, 2);
    CHECK_EQ(int(UiProbe::step_red(app, 2)), 0);
}

// --- macro assignment says what it did (Roland, 2026-11-23: "a bit unreliable") -------------
//
// A full macro refused in the engine while the screen said "D T1 DEC" as if it had worked, and
// macro D ships with all four slots used; pressing the same STEP again filled a second slot with
// a copy. Now: n/4 on every assignment, the same parameter again takes it off, and a full macro
// says so.

TEST(ui_macro_learn_by_turning_sets_the_range_and_puts_the_knobs_back) {
    Strata &app = fresh();
    for (int m = 0; m < kMacros; m++) post_cmd(Cmd::macro_clear, uint8_t(m));
    pump(2);
    shift_key(ENAGA_KEY_F7);                               // PERFORM
    key(ENAGA_KEY_PUSH_B);                                 // learn macro B: opens EDIT
    pump(2);
    CHECK_EQ(UiProbe::mode(app), int(Mode::edit));
    CHECK(std::strncmp(UiProbe::notice(app), "LEARN B 0/4", 11) == 0);
    check_layout(app, "EDIT, learn");
    const int page = UiProbe::param_page(app);
    const int a = page_first(Page(page));
    const int c = a + 2;
    const int start_a = int(app_engine().params(0).v[a]);
    const int start_c = int(app_engine().params(0).v[c]);
    app.on_encoder(0, start_a > 63 ? -30 : +30);
    pump(2);
    const int turned_a = int(app_engine().params(0).v[a]);
    CHECK(turned_a != start_a);
    app.on_encoder(2, start_c > 63 ? -10 : +10);
    pump(2);
    key(ENAGA_KEY_PUSH_D);                                 // a push does not learn
    CHECK_EQ(UiProbe::notice(app), "TURN A KNOB TO LEARN");
    key(ENAGA_KEY_CLR);                                    // done
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "B: 2 PARAMS");
    const Macro &b = app_engine().macros().macros[1];
    CHECK_EQ(macro_count(b), 2);
    bool found_a = false;
    for (int i = 0; i < kMacroTargets; i++) {
        const MacroTarget &t = b.targets[i];
        if (t.enabled == 0 || t.param != a) continue;
        found_a = true;
        CHECK_EQ(int(t.low), start_a);
        CHECK_EQ(int(t.high), turned_a);
    }
    CHECK(found_a);
    // The knobs are back where they were: B at 0 is the old sound.
    CHECK_EQ(int(app_engine().params(0).v[a]), start_a);
    CHECK_EQ(int(app_engine().params(0).v[c]), start_c);

    // Learning the same knob again changes its range rather than adding a copy, and a push
    // while learning takes a held parameter off.
    shift_key(ENAGA_KEY_F7);
    key(ENAGA_KEY_PUSH_B);
    app.on_encoder(0, start_a > 63 ? -5 : +5);
    pump(2);
    const int again_a = int(app_engine().params(0).v[a]);
    key(ENAGA_KEY_PUSH_C);                                 // C's parameter is on B: off
    pump(2);
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(macro_count(app_engine().macros().macros[1]), 1);
    for (int i = 0; i < kMacroTargets; i++) {
        const MacroTarget &t = app_engine().macros().macros[1].targets[i];
        if (t.enabled != 0) CHECK_EQ(int(t.high), again_a);
    }
    post_cmd(Cmd::macro_clear, 1);
    pump(2);
    key(ENAGA_KEY_F4);
}

TEST(ui_macro_learn_refuses_a_fifth_knob_and_ends_on_leaving_edit) {
    Strata &app = fresh();
    for (int m = 0; m < kMacros; m++) post_cmd(Cmd::macro_clear, uint8_t(m));
    pump(2);
    shift_key(ENAGA_KEY_F7);
    key(ENAGA_KEY_PUSH_A);
    for (int e = 0; e < 4; e++) {
        app.on_encoder(e, +3);
        pump(2);
    }
    key(ENAGA_KEY_SELECT_RIGHT);                           // a fifth parameter, on another page
    app.on_encoder(0, +3);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "A FULL: KNOB NOT LEARNT");
    // Leaving EDIT ends it as CLR does: four learnt. Not for MIXER, which LEARN goes on onto
    // for the kill EQ's bands; PROJECT will do.
    key(ENAGA_KEY_F3);                                     // PROJECT
    pump(2);
    CHECK_EQ(macro_count(app_engine().macros().macros[0]), 4);
    post_cmd(Cmd::macro_clear, 0);
    pump(2);
    key(ENAGA_KEY_F4);
}

// --- MACRO LEARN: push a macro's knob in PERFORM, then push parameter knobs in EDIT ----------

// --- an EDIT knob on a parameter a turned-up macro holds says so ----------------------------

TEST(ui_an_edit_knob_under_a_turned_up_macro_says_which_macro_holds_it) {
    Strata &app = fresh();
    for (int m = 0; m < kMacros; m++) {                    // empty and at 0, whatever ran before
        post_cmd(Cmd::macro_clear, uint8_t(m));
        post_cmd(Cmd::set_macro, uint8_t(m), 0);
    }
    pump(2);
    shift_key(ENAGA_KEY_F7);                               // PERFORM
    key(ENAGA_KEY_PUSH_C);                                 // learn C, EDIT opens
    app.on_encoder(0, +20);                                // A's parameter on macro C
    pump(2);
    key(ENAGA_KEY_CLR);                                    // learn done
    pump(2);
    CHECK_EQ(macro_count(app_engine().macros().macros[2]), 1);

    app.on_encoder(0, +3);                                 // macro at 0: the knob is heard
    pump(2);
    CHECK(std::strstr(UiProbe::notice(app), "HELD BY") == nullptr);

    shift_key(ENAGA_KEY_F7);                               // turn macro C up
    app.on_encoder(2, +10);
    pump(2);
    key(ENAGA_KEY_F8);
    app.on_encoder(0, +3);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "HELD BY MACRO C");
    shift_key(ENAGA_KEY_F7);
    app.on_encoder(2, -127);
    post_cmd(Cmd::macro_clear, 2);
    pump(2);
    key(ENAGA_KEY_F4);
}

// On the unit LEARN felt inescapable and the CLR meant to leave it cleared the track (Roland,
// 2026-11-23). HOME ends it now, and a CLR right after the one that ended it clears nothing.
TEST(ui_learn_ends_on_home_and_a_second_clr_does_not_clear_the_track) {
    Strata &app = fresh();
    for (int i = 0; i < 16; i += 4) { step_down(i); step_up(i); }
    pump(2);
    shift_key(ENAGA_KEY_F7);
    key(ENAGA_KEY_PUSH_A);                                 // learn A
    CHECK_EQ(UiProbe::macro_learn(app), 0);
    key(ENAGA_KEY_F4);                                     // HOME: GRID, learn over
    CHECK_EQ(UiProbe::macro_learn(app), -1);
    CHECK_EQ(UiProbe::notice(app), "KNOBS EDIT AGAIN");

    key(ENAGA_KEY_F8);                                     // EDIT, learn again, CLR CLR
    shift_key(ENAGA_KEY_F7);
    key(ENAGA_KEY_PUSH_A);
    key(ENAGA_KEY_CLR);
    pump(2);
    key(ENAGA_KEY_CLR);
    pump(2);
    CHECK(trig_at(0, 0));                                  // the pattern is still there
    CHECK(trig_at(0, 12));
    // Later, CLR is CLR again.
    g_ms += 3000;
    pump(2);
    CHECK_EQ(UiProbe::macro_learn(app), -1);
    key(ENAGA_KEY_F4);
}

// --- a captured scene does not hold the EDIT knobs -----------------------------------------

TEST(ui_an_edit_knob_still_works_after_a_scene_capture) {
    // Roland, 2026-11-23: "the editing of sounds does not work anymore", and a p-lock on a held
    // step moved the sound while the knob alone did not. Pressing OK in PERFORM captures every
    // parameter into scene A, and the morph -- parked at 0, where it starts -- used to write
    // that capture over the kit on every rebuild. So the knob moved the kit and the screen, and
    // the sound stayed where the capture had left it. The morph now lets go at rest, as a macro
    // at 0 does (core/perform.cpp).
    Strata &app = fresh();
    for (int m = 0; m < kMacros; m++) {
        post_cmd(Cmd::macro_clear, uint8_t(m));
        post_cmd(Cmd::set_macro, uint8_t(m), 0);
    }
    post_cmd_morph(0);                                 // at rest: an earlier test left it up
    pump(2);

    shift_key(ENAGA_KEY_F7);                           // PERFORM
    key(ENAGA_KEY_OK);                                 // capture the whole kit into scene A
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "SCENE CAPTURED");

    key(ENAGA_KEY_F8);                                 // EDIT
    const int track = UiProbe::selected(app);
    const int param = encoder_param(0);
    pump(2);
    const int before = int(app_engine().performed(track, param));
    app.on_encoder(0, +6);
    pump(2);
    CHECK(int(app_engine().performed(track, param)) != before);          // the sound moved
    CHECK_EQ(int(app_engine().performed(track, param)),
             int(app_engine().params(track).v[param]));                  // and follows the kit

    // Off the rest position the scene has it again, which is what the morph is for.
    post_cmd_morph(1);
    pump(2);
    CHECK_EQ(int(app_engine().performed(track, param)),
             int(app_engine().scenes().scenes[app_engine().scene_slot(0)].values[track][param]));
    post_cmd_morph(0);
    pump(2);
    key(ENAGA_KEY_F4);
}

// --- SOUNDS: the factory sounds for one track (core/sounds.hpp) -------------------------------

namespace {

// Puts `machine` on track 1, opens EDIT and then SOUNDS with OK.
void sounds_on(Strata &app, MachineId machine) {
    post_track(Cmd::set_machine, 0, uint8_t(machine));
    pump(4);
    key(ENAGA_KEY_F8);
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(UiProbe::mode(app), int(Mode::sounds));
}

void sounds_cursor_to(int row) {
    for (int i = 0; i < 40; i++) key(ENAGA_KEY_UP);   // past any list's top
    for (int i = 0; i < row; i++) key(ENAGA_KEY_DOWN);
}

bool same_params(const TrackParams &a, const TrackParams &b) {
    return std::memcmp(a.v, b.v, sizeof a.v) == 0;
}

}  // namespace

TEST(ui_layout_sounds_on_every_machine_that_has_them) {
    Strata &app = fresh();
    for (int machine = 0; machine < int(MachineId::count); machine++) {
        if (sound_preset_count(uint8_t(machine)) == 0) continue;
        sounds_on(app, MachineId(machine));
        check_layout(app, "SOUNDS");
        // The longest row: every preset marked as the one playing, in turn.
        for (int row = 1; row <= sound_preset_count(uint8_t(machine)); row++) {
            sounds_cursor_to(row);
            key(ENAGA_KEY_OK);
            pump(2);
            check_layout(app, machine_name(uint8_t(machine)));
        }
        key(ENAGA_KEY_CLR);
        key(ENAGA_KEY_F4);
    }
    post_track(Cmd::set_machine, 0, 0);
    pump(4);
}

TEST(ui_sounds_a_list_longer_than_the_screen_scrolls_with_the_cursor) {
    Strata &app = fresh();
    sounds_on(app, MachineId::va_mono);
    const int count = sound_preset_count(uint8_t(MachineId::va_mono));
    CHECK(count >= 8);                                 // more rows than the screen's eight
    const char *last = sound_preset(uint8_t(MachineId::va_mono), count - 1)->name;
    sounds_cursor_to(0);
    CHECK(screen_has(app, "AS WAS"));
    CHECK(!screen_has(app, last));
    sounds_cursor_to(count);                           // the last preset
    CHECK(screen_has(app, last));
    CHECK(!screen_has(app, "AS WAS"));
    check_layout(app, "SOUNDS, scrolled");
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK(sound_preset_matches(uint8_t(MachineId::va_mono), count - 1, app_engine().params(0).v));
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
    post_track(Cmd::set_machine, 0, 0);
    pump(4);
}

TEST(ui_sounds_ok_loads_a_preset_into_the_selected_track_only_and_keeps_its_mix) {
    Strata &app = fresh();
    sounds_on(app, MachineId::kick);
    // Something of the user's own on the pages a preset must leave: pan, a send, the LFO.
    post_cmd(Cmd::set_param, uint8_t(page_first(Page::fx) + 1), 20);
    post_cmd(Cmd::set_param, uint8_t(page_first(Page::fx) + 3), 99);
    post_cmd(Cmd::set_param, uint8_t(kParams + 1), 77);
    pump(2);
    const TrackParams before = app_engine().params(0);
    TrackParams others[kTracks];
    for (int t = 0; t < kTracks; t++) others[t] = app_engine().params(t);

    sounds_cursor_to(2);                           // AS WAS, TECHNO, 909
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(UiProbe::mode(app), int(Mode::sounds));       // stays, for the next try
    const TrackParams &now = app_engine().params(0);
    CHECK(sound_preset_matches(uint8_t(MachineId::kick), 1, now.v));
    CHECK_EQ(int(now.v[page_first(Page::fx) + 1]), 20);
    CHECK_EQ(int(now.v[page_first(Page::fx) + 3]), 99);
    CHECK_EQ(int(now.v[kParams + 1]), 77);
    CHECK(!same_params(now, before));
    for (int t = 1; t < kTracks; t++) CHECK(same_params(app_engine().params(t), others[t]));
    // That it is what PLAYS is tests/test_sounds.cpp's, on an engine of its own.

    // AS WAS puts the sound back exactly.
    sounds_cursor_to(0);
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK(same_params(app_engine().params(0), before));

    // CLR goes back where the list came from.
    key(ENAGA_KEY_CLR);
    CHECK_EQ(UiProbe::mode(app), int(Mode::edit));
    key(ENAGA_KEY_F4);
}

TEST(ui_sounds_the_selection_keys_walk_the_track_and_as_was_follows_it) {
    Strata &app = fresh();
    sounds_on(app, MachineId::kick);
    const TrackParams kick_before = app_engine().params(0);
    sounds_cursor_to(3);
    key(ENAGA_KEY_OK);                             // track 1 gets DEEP
    pump(2);
    const TrackParams kick_deep = app_engine().params(0);
    CHECK(!same_params(kick_deep, kick_before));

    key(ENAGA_KEY_SELECT_RIGHT);                   // track 2: its own list, its own AS WAS
    pump(2);
    CHECK_EQ(UiProbe::mode(app), int(Mode::sounds));
    CHECK_EQ(UiProbe::selected(app), 1);
    const uint8_t machine = app_engine().machine_id(1);
    if (sound_preset_count(machine) > 1) {
        const TrackParams second_before = app_engine().params(1);
        sounds_cursor_to(2);
        key(ENAGA_KEY_OK);
        pump(2);
        CHECK(sound_preset_matches(machine, 1, app_engine().params(1).v));
        sounds_cursor_to(0);
        key(ENAGA_KEY_OK);
        pump(2);
        CHECK(same_params(app_engine().params(1), second_before));
    }
    // Track 1 kept the sound it was given.
    CHECK(same_params(app_engine().params(0), kick_deep));
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

TEST(ui_sounds_machine_ok_opens_it_and_marks_the_sound_playing_now) {
    Strata &app = fresh();
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::va_mono));
    pump(4);
    // Give the track ACID first, so the list opens on it.
    post_cmd(Cmd::sound_preset, uint8_t(MachineId::va_mono), 1);
    pump(2);
    shift_key(ENAGA_KEY_F8);
    CHECK_EQ(UiProbe::mode(app), int(Mode::machine));
    CHECK(screen_has(app, "OK: SOUNDS"));
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(UiProbe::mode(app), int(Mode::sounds));
    CHECK(screen_has(app, ">ACID    NOW"));
    key(ENAGA_KEY_CLR);
    CHECK_EQ(UiProbe::mode(app), int(Mode::machine));
    post_track(Cmd::set_machine, 0, 0);
    pump(4);
    key(ENAGA_KEY_F4);
}

// --- your own sounds and copy / paste in SOUNDS (core/usersounds.hpp) ------------------------

namespace {

// The track-1 KICK's sound with SRC's first knob somewhere no factory sound puts it.
void kick_of_my_own() {
    post_cmd(Cmd::set_param, 1, 101);
    pump(2);
}

// Where the list's first user row is, on a KICK track with no copied sound: AS WAS and the
// factory list above it.
int first_user_row_on_kick() { return 1 + sound_preset_count(uint8_t(MachineId::kick)); }

}  // namespace

TEST(ui_sounds_func_down_saves_the_tracks_sound_by_name_and_ok_loads_it_back) {
    Strata &app = fresh();
    sounds_on(app, MachineId::kick);
    kick_of_my_own();
    post_cmd_track(Cmd::set_lfo_trig, 0, kLfoTrigOneShot);   // a kit setting the sound keeps
    pump(2);
    const TrackParams mine = app_engine().params(0);
    CHECK(app_storage().sound_bank_state(uint8_t(MachineId::kick)) == Storage::SoundBankState::ready);

    shift_key(ENAGA_KEY_DOWN);                         // SAVE: the name entry, offering KCK 1
    CHECK(UiProbe::name_entry_open(app));
    CHECK(std::strcmp(UiProbe::name_entry_text(app), "KCK 1") == 0);
    check_layout(app, "SAVE SOUND");
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK(!UiProbe::name_entry_open(app));
    CHECK(std::strcmp(UiProbe::notice(app), "SAVED KCK 1") == 0);
    CHECK_EQ(user_bank_count(app_storage().sound_bank()), 1);
    CHECK(!app_storage().sound_write_pending());
    // The cursor is on the new row, marked as playing now, after the factory sounds.
    CHECK(screen_has(app, ">+KCK 1     NOW"));
    check_layout(app, "SOUNDS with one of your own");

    // Another sound, the pan and the LFO TRIG moved, then the saved one back: all of it, the
    // mix and the kit setting included.
    sounds_cursor_to(2);
    key(ENAGA_KEY_OK);
    post_cmd(Cmd::set_param, uint8_t(kUserSoundFxFirst + 1), 20);
    post_cmd_track(Cmd::set_lfo_trig, 0, kLfoTrigFree);
    pump(2);
    CHECK(!same_params(app_engine().params(0), mine));
    CHECK(!screen_has(app, "+KCK 1     NOW"));
    sounds_cursor_to(first_user_row_on_kick());
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK(same_params(app_engine().params(0), mine));
    CHECK_EQ(int(app_engine().project().kit.tracks[0].lfo_trig), int(kLfoTrigOneShot));
    CHECK(std::strcmp(UiProbe::notice(app), "KCK 1") == 0);

    // FUNC + DOWN on your own row replaces it, offering its name; a second save offers KCK 2.
    post_cmd(Cmd::set_param, 2, 55);
    pump(2);
    shift_key(ENAGA_KEY_DOWN);
    CHECK(std::strcmp(UiProbe::name_entry_text(app), "KCK 1") == 0);
    check_layout(app, "REPLACE SOUND");
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(user_bank_count(app_storage().sound_bank()), 1);
    CHECK_EQ(int(app_storage().sound_bank().slots[0].params[2]), 55);
    sounds_cursor_to(0);
    shift_key(ENAGA_KEY_DOWN);
    CHECK(std::strcmp(UiProbe::name_entry_text(app), "KCK 2") == 0);
    key(ENAGA_KEY_CLR);                                // cancelled: nothing saved
    pump(2);
    CHECK_EQ(user_bank_count(app_storage().sound_bank()), 1);
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

TEST(ui_sounds_push_b_renames_and_push_c_deletes_only_your_own) {
    Strata &app = fresh();
    sounds_on(app, MachineId::kick);
    kick_of_my_own();
    shift_key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_OK);
    pump(2);
    // On a factory row neither does anything to it, and says so.
    sounds_cursor_to(1);
    key(ENAGA_KEY_PUSH_B);
    CHECK(!UiProbe::name_entry_open(app));
    CHECK(std::strcmp(UiProbe::notice(app), "YOUR OWN SOUNDS ONLY") == 0);
    key(ENAGA_KEY_PUSH_C);
    CHECK(std::strcmp(UiProbe::notice(app), "YOUR OWN SOUNDS ONLY") == 0);

    // Push B: RENAME, starting from its name. UP on the first place makes it LCK 1.
    sounds_cursor_to(first_user_row_on_kick());
    key(ENAGA_KEY_PUSH_B);
    CHECK(UiProbe::name_entry_open(app));
    check_layout(app, "RENAME SOUND");
    key(ENAGA_KEY_UP);
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK(std::strcmp(app_storage().sound_bank().slots[0].name, "LCK 1") == 0);
    CHECK(screen_has(app, "+LCK 1"));

    // A name another of the machine's sounds has is refused.
    kick_of_my_own();
    sounds_cursor_to(0);
    shift_key(ENAGA_KEY_DOWN);                         // KCK 1 is free again
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(user_bank_count(app_storage().sound_bank()), 2);
    sounds_cursor_to(first_user_row_on_kick() + 1);    // KCK 1, in slot 2
    key(ENAGA_KEY_PUSH_B);
    key(ENAGA_KEY_UP);                                 // LCK 1: LCK 1's
    key(ENAGA_KEY_OK);
    CHECK(std::strcmp(UiProbe::notice(app), "NAME TAKEN") == 0);

    // Push C: OK twice deletes; CLR, or any other key, lets it go.
    sounds_cursor_to(first_user_row_on_kick());
    key(ENAGA_KEY_PUSH_C);
    CHECK(std::strcmp(UiProbe::notice(app), "OK TWICE: DELETE") == 0);
    check_layout(app, "SOUNDS asking to delete");
    key(ENAGA_KEY_CLR);
    CHECK(std::strcmp(UiProbe::notice(app), "DELETE OFF") == 0);
    CHECK_EQ(UiProbe::mode(app), int(Mode::sounds));
    key(ENAGA_KEY_PUSH_C);
    key(ENAGA_KEY_OK);
    CHECK_EQ(user_bank_count(app_storage().sound_bank()), 2);
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK(std::strcmp(UiProbe::notice(app), "DELETED") == 0);
    CHECK_EQ(user_bank_count(app_storage().sound_bank()), 1);
    CHECK(!screen_has(app, "+LCK 1"));
    // The one left is KCK 1, on the list's first user row (fifteen factory kicks above it may
    // scroll it out of view, so go there first).
    sounds_cursor_to(first_user_row_on_kick());
    draw_now();
    CHECK(screen_has(app, "+KCK 1"));
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

TEST(ui_sounds_func_up_copies_a_sound_and_paste_puts_it_on_any_track) {
    Strata &app = fresh();
    sounds_on(app, MachineId::kick);
    kick_of_my_own();
    // Kit settings of its own too: a RETRIG LFO and an arp VAR, which a copy carries.
    post_cmd_track(Cmd::set_lfo_trig, 0, kLfoTrigRetrig);
    post_cmd_track(Cmd::set_arp_ext, 0, 0, 2);
    pump(2);
    const TrackParams kick = app_engine().params(0);
    const UserSoundExtras kick_extras = user_sound_extras_of(app_engine().project().kit.tracks[0]);
    shift_key(ENAGA_KEY_UP);
    CHECK(std::strcmp(UiProbe::notice(app), "COPIED T1 KCK") == 0);

    // Track 2, another machine: the PASTE row under AS WAS switches it to KICK and is track 1's
    // sound, all of it: every parameter, mix, LFO and ARP among them, and the kit settings.
    key(ENAGA_KEY_SELECT_RIGHT);
    pump(2);
    const uint8_t was = app_engine().machine_id(1);
    CHECK(was != uint8_t(MachineId::kick));
    const TrackParams before = app_engine().params(1);
    const UserSoundExtras before_extras = user_sound_extras_of(app_engine().project().kit.tracks[1]);
    CHECK(!user_sound_extras_equal(before_extras, kick_extras));
    sounds_cursor_to(1);
    CHECK(screen_has(app, ">PASTE T1 KCK"));
    check_layout(app, "SOUNDS with PASTE");
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK(std::strcmp(UiProbe::notice(app), "PASTED TO T2") == 0);
    CHECK_EQ(int(app_engine().machine_id(1)), int(MachineId::kick));
    const TrackParams &now = app_engine().params(1);
    for (int p = 0; p < kTrackParams; p++) {
        if (kit_param_real(p)) CHECK_EQ(int(now.v[p]), int(kick.v[p]));
    }
    CHECK(user_sound_extras_equal(user_sound_extras_of(app_engine().project().kit.tracks[1]),
                                  kick_extras));
    // The list is the KICK's now, and AS WAS takes the paste back: machine and sound.
    sounds_cursor_to(0);
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(int(app_engine().machine_id(1)), int(was));
    CHECK(same_params(app_engine().params(1), before));
    CHECK(user_sound_extras_equal(user_sound_extras_of(app_engine().project().kit.tracks[1]),
                                  before_extras));
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

TEST(ui_sounds_arps_has_no_copy_or_save_and_says_so) {
    Strata &app = fresh();
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::va_mono));
    pump(4);
    key(ENAGA_KEY_F8);
    UiProbe::set_param_page(app, int(Page::arp));
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(UiProbe::mode(app), int(Mode::sounds));
    shift_key(ENAGA_KEY_UP);
    CHECK(std::strcmp(UiProbe::notice(app), "ARPS: NOT SAVED") == 0);
    shift_key(ENAGA_KEY_DOWN);
    CHECK(!UiProbe::name_entry_open(app));
    key(ENAGA_KEY_CLR);
    post_track(Cmd::set_machine, 0, 0);
    pump(4);
    key(ENAGA_KEY_F4);
}

// --- the performance mixer on VALUE (core/perffx.hpp, docs/CONTROLS.md) ----------------------

namespace {

void value_step(Strata &app, int raw) {      // push VALUE + a STEP tap
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    step_down(raw);
    step_up(raw);
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);
}

void value_key(Strata &app, int code) {      // push VALUE + a key tap
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    key(code);
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);
}

}  // namespace

TEST(ui_push_value_and_a_step_picks_an_effect_and_value_turns_its_amount) {
    Strata &app = fresh();
    const uint32_t tempo = UiProbe::tempo_tenths(app);
    value_step(app, 3);
    pump(2);
    CHECK(UiProbe::perf_picked(app) == PerfFx::echo_riser);
    CHECK(app_engine().perf_fx() == PerfFx::echo_riser);
    CHECK_EQ(int(app_engine().perf_amount()), 0);   // picked at 0: nothing changes yet
    CHECK(std::strcmp(UiProbe::notice(app), "4 ECHO RISER") == 0);
    CHECK(!trig_at(0, 3));                          // the STEP was the mixer's, not the grid's

    // VALUE is its amount now, two counts a click, and not the tempo.
    app.on_encoder(4, 5);
    pump(2);
    CHECK_EQ(int(app_engine().perf_amount()), 10);
    CHECK_EQ(UiProbe::tempo_tenths(app), tempo);
    CHECK(std::strcmp(UiProbe::notice(app), "ECHO RISER 10") == 0);
    // In every mode: PERFORM's morph waits too.
    shift_key(ENAGA_KEY_F7);
    CHECK_EQ(UiProbe::mode(app), int(Mode::perform));
    const uint16_t morph = app_engine().morph();
    app.on_encoder(4, 3);
    pump(2);
    CHECK_EQ(int(app_engine().perf_amount()), 16);
    CHECK_EQ(int(app_engine().morph()), int(morph));

    // A new effect replaces it, from 0; its own STEP again lets go and VALUE is VALUE again.
    value_step(app, 9);
    pump(2);
    CHECK(app_engine().perf_fx() == PerfFx::pump);
    CHECK_EQ(int(app_engine().perf_amount()), 0);
    value_step(app, 9);
    pump(2);
    CHECK(app_engine().perf_fx() == PerfFx::none);
    CHECK(UiProbe::perf_picked(app) == PerfFx::none);
    CHECK(std::strcmp(UiProbe::notice(app), "FX OFF: VALUE TEMPO") == 0);
    app.on_encoder(4, 3);
    pump(2);
    CHECK(app_engine().morph() != morph);           // PERFORM's VALUE is the morph again
}

TEST(ui_a_step_released_after_value_still_belongs_to_the_mixer) {
    Strata &app = fresh();
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    step_down(5);
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);        // VALUE up first
    step_up(5);
    pump(2);
    CHECK(!trig_at(0, 5));
    CHECK(app_engine().perf_fx() == PerfFx::reverb_wash);
    // And the next plain tap is a trig, as ever.
    step_down(5);
    step_up(5);
    pump(2);
    CHECK(trig_at(0, 5));
}

TEST(ui_push_value_left_right_walks_the_effects_keeping_the_amount) {
    Strata &app = fresh();
    value_step(app, 1);                             // HP SWEEP
    app.on_encoder(4, 10);
    pump(2);
    CHECK_EQ(int(app_engine().perf_amount()), 20);
    value_key(app, ENAGA_KEY_RIGHT);
    pump(2);
    CHECK(app_engine().perf_fx() == PerfFx::hp_riser);
    CHECK_EQ(int(app_engine().perf_amount()), 20);  // a scene change on a crossfader left up
    value_key(app, ENAGA_KEY_LEFT);
    value_key(app, ENAGA_KEY_LEFT);
    pump(2);
    CHECK(app_engine().perf_fx() == PerfFx::lp_sweep);
    // Round to 16, the looper: picked, not recording, and the effect stays on under it.
    value_key(app, ENAGA_KEY_LEFT);
    pump(2);
    CHECK(UiProbe::perf_picked(app) == PerfFx::looper);
    CHECK(app_engine().perf_fx() == PerfFx::lp_sweep);
    CHECK_EQ(int(app_engine().status().looper_state.load(std::memory_order_relaxed)), 0);
    // The arrows still move the cursor without VALUE: GRID's LEFT is the step page's business.
    CHECK_EQ(UiProbe::mode(app), int(Mode::grid));
}

TEST(ui_step_16_records_a_loop_value_mixes_it_and_clr_clears_it) {
    Strata &app = fresh();
    post_cmd(Cmd::resample_cancel);                 // a take an earlier test left armed
    FakeHost::the().set_running(true);
    pump();
    value_step(app, 15);
    pump(2);
    CHECK(UiProbe::perf_picked(app) == PerfFx::looper);
    CHECK_EQ(int(app_engine().status().looper_state.load(std::memory_order_relaxed)), 1);
    CHECK_EQ(int(app_engine().status().looper_bars.load(std::memory_order_relaxed)), 4);
    CHECK(std::strcmp(UiProbe::notice(app), "LOOP 4 BAR: NEXT BAR") == 0);

    // VALUE is the loop's mix.
    app.on_encoder(4, 8);
    pump(2);
    CHECK_EQ(int(UiProbe::loop_mix(app)), 16);
    CHECK_EQ(int(app_engine().looper_mix()), 16);

    // RESAMPLE and FREEZE say why they cannot start while the loop holds their buffer.
    shift_key(ENAGA_KEY_F2);
    CHECK_EQ(UiProbe::mode(app), int(Mode::resample));
    key(ENAGA_KEY_OK);
    CHECK(std::strcmp(UiProbe::notice(app), "LOOP HOLDS BUFFER") == 0);
    pump(2);
    CHECK_EQ(int(app_engine().status().resample_state.load(std::memory_order_relaxed)), 0);
    track_menu_to(kTrackFreeze);
    key(ENAGA_KEY_OK);
    CHECK(std::strcmp(UiProbe::notice(app), "LOOP HOLDS BUFFER") == 0);
    key(ENAGA_KEY_CLR);

    // Push VALUE + CLR: everything off, the loop kept; again: the loop thrown away.
    value_key(app, ENAGA_KEY_CLR);
    pump(2);
    CHECK(UiProbe::perf_picked(app) == PerfFx::none);
    CHECK_EQ(int(app_engine().looper_mix()), 0);
    CHECK_EQ(int(app_engine().status().looper_state.load(std::memory_order_relaxed)), 1);
    value_key(app, ENAGA_KEY_CLR);
    pump(2);
    CHECK(std::strcmp(UiProbe::notice(app), "LOOP CLEARED") == 0);
    CHECK_EQ(int(app_engine().status().looper_state.load(std::memory_order_relaxed)), 0);
    FakeHost::the().set_running(false);
    pump();
}

TEST(ui_step_16_again_leaves_the_looper) {
    Strata &app = fresh();
    post_cmd(Cmd::resample_cancel);
    value_key(app, ENAGA_KEY_CLR);                  // nothing on, and no loop an earlier test left
    pump(2);
    value_key(app, ENAGA_KEY_CLR);
    FakeHost::the().set_running(true);
    pump(2);
    // Armed, then STEP 16 again: the take is dropped and VALUE is the tempo's again.
    value_step(app, 15);
    pump(2);
    CHECK_EQ(int(app_engine().status().looper_state.load(std::memory_order_relaxed)), 1);
    value_step(app, 15);
    pump(2);
    CHECK(UiProbe::perf_picked(app) == PerfFx::none);
    CHECK(std::strcmp(UiProbe::notice(app), "LOOP CANCELLED") == 0);
    CHECK_EQ(int(app_engine().status().looper_state.load(std::memory_order_relaxed)), 0);
    // Once more from nothing: it records again, as the first press always did.
    value_step(app, 15);
    pump(2);
    CHECK(UiProbe::perf_picked(app) == PerfFx::looper);
    CHECK_EQ(int(app_engine().status().looper_state.load(std::memory_order_relaxed)), 1);
    value_key(app, ENAGA_KEY_CLR);
    pump(2);
    value_key(app, ENAGA_KEY_CLR);
    FakeHost::the().set_running(false);
    pump();
}

TEST(ui_the_menu_loop_len_sets_the_looper_bars) {
    Strata &app = fresh();
    menu_to(kMenuLoopLen);
    CHECK(screen_has(app, "LOOP LEN"));
    CHECK(screen_has(app, "4 BAR"));
    key(ENAGA_KEY_RIGHT);
    CHECK(screen_has(app, "8 BAR"));
    key(ENAGA_KEY_CLR);                             // close the menu
    post_cmd(Cmd::resample_cancel);                 // a take an earlier test left armed
    FakeHost::the().set_running(true);
    pump();
    value_step(app, 15);
    pump(2);
    CHECK_EQ(int(app_engine().status().looper_bars.load(std::memory_order_relaxed)), 8);
    value_key(app, ENAGA_KEY_CLR);
    value_key(app, ENAGA_KEY_CLR);
    pump(2);
    FakeHost::the().set_running(false);
    // Back to 4 for the tests after this one: the app is shared.
    menu_to(kMenuLoopLen);
    key(ENAGA_KEY_RIGHT);
    key(ENAGA_KEY_RIGHT);
    key(ENAGA_KEY_RIGHT);
    CHECK(screen_has(app, "4 BAR"));
    key(ENAGA_KEY_CLR);
    pump();
}

TEST(ui_in_mute_mode_push_value_and_steps_1_8_still_store_mute_states) {
    Strata &app = fresh();
    app.on_pad_press(5, 100);                       // MUTE mode on
    app.on_pad_release(5);
    CHECK(UiProbe::mute_mode(app));
    value_step(app, 0);
    pump(2);
    CHECK(std::strcmp(UiProbe::notice(app), "STORED 1") == 0);
    CHECK(app_engine().perf_fx() == PerfFx::none);
}

TEST(ui_value_held_lights_the_step_keys_as_the_sixteen_effects) {
    Strata &app = fresh();
    value_step(app, 3);
    app.on_encoder(4, 10);
    value_step(app, 3);                             // let go...
    value_step(app, 6);                             // ...and pick MUTE BUS, still at 0
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    pump(2);
    CHECK_EQ(int(UiProbe::step_green(app, 6)), 10); // the picked one, bright green
    CHECK_EQ(int(UiProbe::step_red(app, 6)), 0);
    CHECK_EQ(int(UiProbe::step_green(app, 0)), 2);  // the rest dim amber
    CHECK_EQ(int(UiProbe::step_red(app, 0)), 2);
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);
    pump(2);
    CHECK_EQ(int(UiProbe::step_green(app, 0)), 0);  // the grid again: an empty step
}

// --- a press of VALUE alone resets it to 0 (Roland, 2026-11-23) --------------------------------

namespace {
void value_press(Strata &app) {
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);
}
}  // namespace

TEST(ui_a_press_of_value_alone_resets_the_effect_the_loop_mix_and_the_morph) {
    Strata &app = fresh();
    // A picked effect: back to dry, still picked.
    value_step(app, 3);
    app.on_encoder(4, 20);
    pump(2);
    CHECK_EQ(int(app_engine().perf_amount()), 40);
    value_press(app);
    pump(2);
    CHECK_EQ(int(app_engine().perf_amount()), 0);
    CHECK(app_engine().perf_fx() == PerfFx::echo_riser);
    CHECK(std::strcmp(UiProbe::notice(app), "ECHO RISER 0") == 0);

    // Push VALUE + a turn is swing, not a reset.
    app.on_encoder(4, 20);
    pump(2);
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    app.on_encoder(4, 1);
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);
    pump(2);
    CHECK_EQ(int(app_engine().perf_amount()), 40);
    value_step(app, 3);                              // let go

    // PERFORM's morph, with nothing picked.
    shift_key(ENAGA_KEY_F7);
    app.on_encoder(4, 10);
    pump(2);
    CHECK(app_engine().morph() > 0);
    value_press(app);
    pump(2);
    CHECK_EQ(int(app_engine().morph()), 0);
    CHECK(std::strcmp(UiProbe::notice(app), "MORPH 0") == 0);

    // The tempo is never reset.
    key(ENAGA_KEY_F4);
    const uint32_t tempo = UiProbe::tempo_tenths(app);
    value_press(app);
    pump(2);
    CHECK_EQ(UiProbe::tempo_tenths(app), tempo);
}

TEST(ui_slot_13_is_the_morph_beside_an_effect_left_up) {
    // Backlog D2 (2026-11-25): the morph took FLANGER's slot, so the A/B switch no longer waits
    // for the mixer to be let go. It is a control like the looper: picking it leaves the effect
    // that was up, and it is the same morph PERFORM's VALUE turns (R6).
    Strata &app = fresh();
    value_step(app, 3);                             // ECHO RISER...
    app.on_encoder(4, 10);                          // ...at 20
    value_step(app, 12);                            // then MORPH
    pump(2);
    CHECK(UiProbe::perf_picked(app) == PerfFx::morph);
    CHECK(app_engine().perf_fx() == PerfFx::echo_riser);
    CHECK_EQ(int(app_engine().perf_amount()), 20);  // the effect stays where it was
    CHECK_EQ(UiProbe::notice(app), "MORPH 0");

    app.on_encoder(4, 32);                          // half way, on any screen
    pump(2);
    CHECK_EQ(int(app_engine().morph()), int(kMorphScale) / 2);
    CHECK_EQ(UiProbe::notice(app), "MORPH 63");
    CHECK_EQ(int(app_engine().perf_amount()), 20);

    // VALUE held lights STEP 13 as up while the morph is off A (amber: it is no longer the
    // picked one once its STEP lets go). Let go with VALUE still held, so it is no tap.
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    pump(2);
    CHECK_EQ(int(UiProbe::step_green(app, 12)), 10);
    step_down(12);
    step_up(12);
    pump(2);
    CHECK_EQ(int(UiProbe::step_green(app, 12)), 10);
    CHECK_EQ(int(UiProbe::step_red(app, 12)), 10);
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);

    // Let go: the morph stays where it is, as leaving PERFORM leaves it.
    CHECK(UiProbe::perf_picked(app) == PerfFx::none);
    CHECK_EQ(int(app_engine().morph()), int(kMorphScale) / 2);

    // PERFORM's VALUE carries on from there: one morph, two places to turn it.
    shift_key(ENAGA_KEY_F7);                        // nothing picked: VALUE is the morph
    app.on_encoder(4, 16);
    pump(2);
    CHECK_EQ(int(app_engine().morph()), int(kMorphScale) * 3 / 4);

    // A press of VALUE alone with the morph picked puts it back on A.
    value_step(app, 12);
    value_press(app);
    pump(2);
    CHECK_EQ(int(app_engine().morph()), 0);
    CHECK_EQ(UiProbe::notice(app), "MORPH 0");

    // Walking onto 13 is the morph too, with the walked effect left up.
    value_step(app, 12);                            // let go
    value_step(app, 11);                            // NOISE RISER
    app.on_encoder(4, 5);
    value_key(app, ENAGA_KEY_RIGHT);
    pump(2);
    CHECK(UiProbe::perf_picked(app) == PerfFx::morph);
    CHECK(app_engine().perf_fx() == PerfFx::noise_riser);
}

TEST(ui_a_long_hold_of_value_let_go_alone_resets_nothing) {
    // A tap resets; a hold of half a second or more (a chord abandoned mid-reach) does not.
    Strata &app = fresh();
    value_step(app, 3);
    app.on_encoder(4, 10);
    pump(2);
    CHECK_EQ(int(app_engine().perf_amount()), 20);
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    g_ms += 600;
    pump();
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);
    pump(2);
    CHECK_EQ(int(app_engine().perf_amount()), 20);
    // Just under the limit is still a tap.
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    g_ms += 400;
    pump();
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);
    pump(2);
    CHECK_EQ(int(app_engine().perf_amount()), 0);
    value_step(app, 3);
}

TEST(ui_a_press_of_value_with_a_step_held_resets_nothing) {
    Strata &app = fresh();
    value_step(app, 3);
    app.on_encoder(4, 10);
    pump(2);
    step_down(0);
    value_press(app);
    step_up(0);
    pump(2);
    CHECK_EQ(int(app_engine().perf_amount()), 20);
    value_step(app, 3);
}

TEST(ui_hold_ok_on_a_slot_opens_the_pattern_menu_and_double_doubles) {
    Strata &app = fresh();
    Project &project = app_engine().project_for_load();
    step_down(2);                                    // a trig on step 3 of A01's track 1
    step_up(2);
    pump(2);
    // Track 1 at 16 steps, as FUNC + LEN would leave it.
    app.on_key(ENAGA_KEY_F1, true);
    for (int i = 0; i < 48; i++) {
        app.on_key(ENAGA_KEY_OCTAVE_LEFT, true);
        app.on_key(ENAGA_KEY_OCTAVE_LEFT, false);
    }
    app.on_key(ENAGA_KEY_F1, false);
    pump(2);
    CHECK_EQ(int(project.patterns[0][0].tracks[0].length), 16);

    key(ENAGA_KEY_F3);
    key(ENAGA_KEY_CLR);
    for (int i = 0; i < 16; i++) key(ENAGA_KEY_LEFT);
    // A tap still queues (here, stopped: at once) and opens nothing.
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK(!screen_has(app, "OK: RUN"));
    // A hold opens the menu on COPY.
    app.on_key(ENAGA_KEY_OK, true);
    pump(600);
    app.on_key(ENAGA_KEY_OK, false);
    pump(2);
    CHECK(screen_has(app, "PATTERN A01"));
    CHECK(screen_has(app, ">COPY"));
    // DOWN to DOUBLE, which takes OK twice.
    key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "OK AGAIN: DOUBLE A01");
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "A01 DOUBLED");
    pump(2);
    CHECK_EQ(int(project.patterns[0][0].tracks[0].length), 32);
    CHECK(trig_at(0, 2));
    CHECK(trig_at(0, 18));
    CHECK(!screen_has(app, "OK: RUN"));               // the menu closed
    // CLR closes it without doing anything.
    app.on_key(ENAGA_KEY_OK, true);
    pump(600);
    app.on_key(ENAGA_KEY_OK, false);
    key(ENAGA_KEY_CLR);
    pump(2);
    CHECK(!screen_has(app, "OK: RUN"));
    CHECK_EQ(int(project.patterns[0][0].tracks[0].length), 32);
    key(ENAGA_KEY_F4);
    pump(2);
}

// --- locks on screen (docs/CONTROLS.md, "Locks on screen") ------------------------------------

TEST(ui_the_grid_marks_what_a_trig_carries) {
    // Steps 1-4 of track 1 each carry one thing, set with the gestures a hand uses: a lock (hold
    // STEP + turn), the FILL condition, a probability and a ratchet (hold STEP + an upper pad).
    // Each is a dark cut in its own place in the 5 x 6 cell, so any mix of them reads.
    Strata &app = fresh();
    enaga::Canvas canvas(g_pixels);
    const uint8_t *px = g_pixels;
    const auto at = [px](int x, int y) { return int(px[y * enaga::Canvas::width + x]); };
    const int top = 19;                                    // track 1's cells start at y 21
    // `fresh()` lets no modifier stay down, but a STEP key an earlier test left held would
    // turn the taps below into a range; let them all go first.
    for (int k = 0; k < 16; k++) step_up(k);
    CHECK_EQ(UiProbe::held_step(app), -1);

    for (int s = 0; s < 4; s++) {
        if (!trig_at(0, s)) key(ENAGA_KEY_STEP1 + s);
        pump(2);                                           // a hand is slower than a block
    }
    for (int s = 0; s < 4; s++) CHECK(trig_at(0, s));

    step_down(0);
    app.on_encoder(0, +6);
    pump(2);
    step_up(0);
    step_down(1);
    app.on_pad_press(1, 100);                              // FILL: the fill condition
    app.on_pad_release(1);
    step_up(1);
    step_down(2);
    app.on_pad_press(13, 100);                             // MUTATE: probability 75%
    app.on_pad_release(13);
    step_up(2);
    step_down(3);
    app.on_pad_press(3, 100);                              // REPEAT: a ratchet of 2
    app.on_pad_release(3);
    step_up(3);
    pump(2);
    CHECK(step_of(0, 0).lock_count > 0);
    CHECK_EQ(int(condition_kind(step_of(0, 1).condition)), int(Condition::FILL));
    CHECK_EQ(int(step_of(0, 2).probability), 75);
    CHECK_EQ(int(ratchet_count(step_of(0, 3).ratchet)), 2);

    app.draw(canvas);
    const int grey = at(9, top + 1);                       // an unmarked corner of step 1
    CHECK(grey >= 11);
    // Step 1: the lock's dot, two pixels tall in the middle; the corners and bottom are whole.
    CHECK_EQ(at(11, top + 2), 0);
    CHECK_EQ(at(11, top + 3), 0);
    CHECK_EQ(at(11, top + 1), grey);
    CHECK_EQ(at(13, top), grey);
    CHECK_EQ(at(10, top + 5), grey);
    // Step 2: the condition cuts the top-left corner, and nothing else.
    CHECK_EQ(at(16, top), 0);
    CHECK(at(20, top) != 0);
    CHECK(at(18, top + 2) != 0);
    // Step 3: probability cuts the top-right corner.
    CHECK_EQ(at(27, top), 0);
    CHECK(at(23, top) != 0);
    // Step 4: the ratchet's two teeth in the bottom edge.
    CHECK_EQ(at(31, top + 5), 0);
    CHECK_EQ(at(33, top + 5), 0);
    CHECK(at(32, top + 5) != 0);
    CHECK(at(30, top) != 0);
}

TEST(ui_a_held_step_shows_its_lock_against_the_kit_value) {
    // Hold STEP + turn A: the bottom line says "S1 <name> <kit>><lock>", the slot's value and bar
    // follow the lock, and a hollow tick stays at the kit value. Let go and all of it goes back
    // to the kit value -- the lock is still there, but nothing is held.
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    enaga::Canvas canvas(g_pixels);
    const uint8_t *px = g_pixels;
    key(ENAGA_KEY_STEP1);
    pump(2);

    const int index = page_first(Page(UiProbe::param_page(app)));
    const int base = app_engine().params(0).v[index];
    step_down(0);
    app.on_encoder(0, base < 64 ? +20 : -20);
    pump(2);
    uint8_t locked = 0;
    CHECK(pattern_get_lock(app_engine().pattern(), 0, 0, uint8_t(index), locked));
    CHECK(int(locked) != base);
    CHECK_EQ(int(app_engine().params(0).v[index]), base);  // the kit value did not move

    host.clear_text();
    app.draw(canvas);
    bool readout = false;
    for (int i = 0; i < host.text_count(); i++) {
        const char *text = host.text_draw(i).text;
        if (std::strncmp(text, "S1 ", 3) == 0 && std::strchr(text, '>') != nullptr) readout = true;
    }
    CHECK(readout);

    // GRID's slot A: the held step's lock lights its value (a lit box behind it), let go it is
    // plain text again.
    const auto lit = [px] {
        int n = 0;
        for (int y = 105; y <= 111; y++) {
            for (int x = 0; x < 42; x++) n += px[y * enaga::Canvas::width + x] == 15 ? 1 : 0;
        }
        return n;
    };
    CHECK(lit() >= 45);

    step_up(0);
    pump(2);
    CHECK(!screen_has(app, "S1 "));
    app.draw(canvas);
    CHECK(lit() < 45);
    (void)base;
}

TEST(ui_a_trigless_step_draws_as_an_outline_on_the_grid) {
    Strata &app = fresh();
    enaga::Canvas canvas(g_pixels);
    const uint8_t *px = g_pixels;
    const auto at = [px](int x, int y) { return int(px[y * enaga::Canvas::width + x]); };
    Command command;
    command.cmd = Cmd::toggle_trig;
    command.track = 0;
    command.step = 5;
    command.a = 1;                                         // the trigless bit
    app_engine().commands().post(command);
    pump(2);
    CHECK((step_of(0, 5).flags & kStepTrigless) != 0);
    app.draw(canvas);
    const int x = 9 + 5 * 7, y = 19;
    CHECK(at(x, y) != 0);
    CHECK(at(x + 4, y + 5) != 0);
    CHECK_EQ(at(x + 2, y + 2), 0);                         // hollow
}

// --- EDIT's pictures: the waveform and the envelopes ------------------------------------------
//
// docs/CONTROLS.md, "Waveforms and envelopes". SAMPLE's and GRAIN's SRC page draw the sample from
// the loader's overview (core/overview.hpp) with what the audio side publishes in Status::wave;
// AMP, ASR and a synth's FLTR draw the envelope their knobs shape, with the knob letters on the
// handles.

TEST(ui_wave_sample_draws_its_window_slices_and_playhead) {
    Strata &app = fresh();
    track_with_break(MachineId::sample);
    CHECK(app_storage().has_overview(0));
    CHECK_EQ(int(app_storage().overview(0).filled), kWaveColumns);

    // STA a quarter in, LEN to the end, SLC 4: the window starts about column 31 and three dotted
    // slice ticks follow.
    post_cmd_track_param(0, 1, 32);                 // STA
    post_cmd_track_param(0, 2, 127);                // LEN
    post_cmd_track_param(0, 3, 25);                 // SLC 4
    pump(8);
    const WaveView view = app_engine().status().wave[0].read();
    const int start = int(int64_t(32) * (48000 - 1) / 127 * kWaveColumns / 48000);
    CHECK(int(view.lo) >= start - 1 && int(view.lo) <= start + 1);
    CHECK_EQ(int(view.hi), kWaveColumns - 1);
    int cuts = 0;
    for (int x = 0; x < kWaveColumns; x++) cuts += wave_has_cut(view.cuts, x) ? 1 : 0;
    CHECK_EQ(cuts, 3);

    draw_now();
    check_layout(app, "EDIT SRC, SAMPLE with a file");
    // The window's start is a full-height bright column (app/ui_editview.hpp, rows 31-93).
    for (int y = 31; y <= 93; y++) CHECK_EQ(int(pixel_at(view.lo, y)), 15);
    // The sample inside the window is drawn brighter than before it: a hit starts at column 0
    // (dim, outside) and the second near STA, so look one column on from each.
    CHECK_EQ(int(pixel_at(1, 62)), 4);
    CHECK_EQ(int(pixel_at(view.lo + 1, 62)), 9);
    // A slice tick is dotted: every other row.
    int tick = -1;
    for (int x = view.lo + 1; x < kWaveColumns && tick < 0; x++) {
        if (wave_has_cut(view.cuts, x)) tick = x;
    }
    CHECK(tick > 0);
    if (tick > 0) {
        CHECK_EQ(int(pixel_at(tick, 31)), 8);
        CHECK(pixel_at(tick, 32) != 8);
    }
    CHECK(!screen_has(app, "NO FILE"));

    // A note: a playhead appears inside the window and moves on.
    post_cmd_track_param(0, 3, 0);                  // SLC 1: the whole window
    pump(4);
    note_on_track_1();
    pump(12);
    const WaveView playing = app_engine().status().wave[0].read();
    CHECK(playing.mark[0] < kWaveColumns);
    CHECK(playing.glow[0] > 0);
    CHECK(playing.mark[0] >= playing.lo);
    pump(200);
    const WaveView later = app_engine().status().wave[0].read();
    CHECK(later.mark[0] < kWaveColumns);
    CHECK(later.mark[0] > playing.mark[0]);
    draw_now();
    if (later.mark[0] < kWaveColumns) {
        CHECK(pixel_at(later.mark[0], 31) > 0);
        CHECK(pixel_at(later.mark[0], 93) > 0);
    }
    back_to_a_kick();
}

TEST(ui_wave_sample_with_no_file_draws_the_placeholder_and_says_so) {
    Strata &app = fresh();
    sample_track_in_edit();
    edit_page_to(Page::src);
    pump(8);
    CHECK(!app_storage().has_overview(0));
    CHECK(app_storage().overview(0).ready);            // the placeholder's own picture
    draw_now();
    CHECK(screen_has(app, "NO FILE"));
    int lit = 0;
    for (int x = 0; x < kWaveColumns; x++) lit += pixel_at(x, 70) != 0 ? 1 : 0;
    CHECK(lit > 10);
    check_layout(app, "EDIT SRC, SAMPLE with no file");
    back_to_a_kick();
}

TEST(ui_wave_a_new_load_takes_the_old_picture_away_first) {
    fresh();
    track_with_break(MachineId::sample);
    CHECK(app_storage().has_overview(0));
    // While the next file loads, the track plays the placeholder and the picture is its.
    card_wav("/SAMPLES/A_HIT.WAV", 4800);
    CHECK(app_storage().request_sample_file(0, "/SAMPLES/A_HIT.WAV"));
    bool gone = false;
    for (int i = 0; i < 400 && !gone; i++) {
        pump();
        gone = !app_storage().has_overview(0);
    }
    CHECK(gone);
    CHECK(pump_until_idle());
    CHECK(app_storage().has_overview(0));
    // A square at 9000: every column of the new picture reaches 9000 >> 8.
    CHECK_EQ(int(app_storage().overview(0).hi[60]), 9000 >> 8);
    CHECK_EQ(int(app_storage().overview(0).lo[60]), -9000 >> 8);
    back_to_a_kick();
}

TEST(ui_wave_grain_draws_its_bracket_and_the_grains_in_the_air) {
    Strata &app = fresh();
    track_with_break(MachineId::grain);
    post_cmd_track_param(0, 0, 64);                 // POS: the middle
    pump(4);
    note_on_track_1();
    pump(60);
    const WaveView view = app_engine().status().wave[0].read();
    CHECK(view.lo >= 60 && view.lo <= 63);          // 64/127 of the way along
    CHECK(view.hi >= view.lo && view.hi < kWaveColumns);
    int grains = 0;
    for (int i = 0; i < WaveView::kMarks; i++) {
        if (view.mark[i] < kWaveColumns) {
            grains++;
            CHECK(view.glow[i] >= 1 && view.glow[i] <= 15);
        }
    }
    CHECK(grains > 0);
    draw_now();
    check_layout(app, "EDIT SRC, GRAIN with a file");
    CHECK(screen_has(app, "BREAK.WAV"));            // the file line, as the draft has it
    draw_now();
    CHECK_EQ(int(pixel_at(view.lo, 23)), 15);       // the bracket, top and bottom
    CHECK_EQ(int(pixel_at(view.lo, 65)), 15);
    back_to_a_kick();
}

TEST(ui_envelope_on_amp_follows_the_knobs_and_letters_its_handles) {
    Strata &app = fresh();
    sample_track_in_edit();
    edit_page_to(Page::amp);
    // ATK 0, DEC 60: an instant rise, then a fall. A at the peak, B where the fall ends.
    post_cmd_track_param(0, 8, 0);
    post_cmd_track_param(0, 9, 60);
    pump(4);
    check_layout(app, "EDIT AMP, SAMPLE");
    draw_now();
    CHECK(pixel_at(2, 34) != 0);                    // the peak, at the top at once
    int letters = 0;
    for (int i = 0; i < FakeHost::the().text_count(); i++) {
        const FakeHost::TextDraw &d = FakeHost::the().text_draw(i);
        if (d.y >= 26 && d.y < 102 && d.length == 1) letters++;
    }
    CHECK_EQ(letters, 2);
    // A longer decay reaches further right: the curve leaves the floor later.
    const auto reach = [] {
        int last = 0;
        for (int x = 0; x < kWaveColumns; x++) {
            for (int y = 34; y < 100; y++) {
                if (pixel_at(x, y) >= 8 && pixel_at(x, y) < 15) last = x;
            }
        }
        return last;
    };
    const int short_reach = reach();
    post_cmd_track_param(0, 9, 120);
    pump(4);
    draw_now();
    CHECK(reach() > short_reach + 10);
    back_to_a_kick();
}

// A synth's FLTR (app/ui_editview.hpp): the response at CUT with a line and knob A's letter at the
// cutoff, and with ENV up a dim second curve where the filter envelope opens it to.
TEST(ui_a_synths_fltr_draws_its_response_and_where_env_opens_it) {
    Strata &app = fresh();
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::va_mono));
    pump(4);
    key(ENAGA_KEY_F4);
    key(ENAGA_KEY_F8);
    edit_page_to(Page::fltr);
    // The cutoff line: the one column of grey 6 running the picture's height.
    const auto cut_column = [] {
        for (int x = 0; x < 120; x++) {
            int n = 0;
            for (int y = 30; y < 90; y++) n += pixel_at(x, y) == 6 ? 1 : 0;
            if (n >= 20) return x;
        }
        return -1;
    };
    const auto right_of = [](int x0) {
        int n = 0;
        for (int y = 26; y < 96; y++) {
            for (int x = x0; x < 120; x++) n += pixel_at(x, y) >= 4 && pixel_at(x, y) <= 6 ? 1 : 0;
        }
        return n;
    };
    post_cmd_track_param(0, 9, 0);                  // ENV 0: no sweep
    post_cmd_track_param(0, 2, 40);                 // CUT low
    pump(4);
    draw_now();
    const int low = cut_column();
    CHECK(low > 0);
    const int still = right_of(low + 4);
    post_cmd_track_param(0, 9, 127);                // ENV full: the open curve, dim, to the right
    pump(4);
    draw_now();
    CHECK(right_of(low + 4) > still + 20);
    check_layout(app, "EDIT FLTR, VA MONO");
    post_cmd_track_param(0, 2, 90);                 // CUT up: the line moves right
    pump(4);
    draw_now();
    CHECK(cut_column() > low + 10);
    // FDE 0 is tied to DEC, and the hint says so.
    post_cmd_track_param(0, kSlotFdec, 0);
    pump(4);
    CHECK(screen_has(app, "FDE 0: 0.55 X DEC"));
    // CUT is knob A on this page: its letter at the line.
    bool a = false;
    for (int i = 0; i < FakeHost::the().text_count(); i++) {
        const FakeHost::TextDraw &t = FakeHost::the().text_draw(i);
        a = a || (t.y >= 26 && t.y < 102 && std::strcmp(t.text, "A") == 0);
    }
    CHECK(a);
    back_to_a_kick();
}

TEST(ui_envelope_on_asr_holds_when_sus_is_up) {
    Strata &app = fresh();
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::va_poly));
    pump(4);
    key(ENAGA_KEY_F4);
    key(ENAGA_KEY_F8);
    edit_page_to(Page::asr);
    post_cmd_track_param(0, kAsrFirst + 1, 0);      // SUS 0: a one-shot, no plateau
    pump(4);
    CHECK(screen_has(app, "SUS 0: ONE-SHOT"));
    post_cmd_track_param(0, kAsrFirst + 1, 64);     // SUS half: a plateau at half height
    pump(4);
    CHECK(screen_has(app, "HOLDS: PAD OR LEN"));
    draw_now();
    int plateau = 0;
    for (int x = 0; x < kWaveColumns; x++) plateau += pixel_at(x, 67) >= 9 ? 1 : 0;
    CHECK(plateau >= 15);
    check_layout(app, "EDIT ASR, VA POLY holding");
    // MID has no ASR: the page says so and draws nothing.
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::midi));
    pump(4);
    CHECK(screen_has(app, "NOT ON THIS MACHINE"));
    key(ENAGA_KEY_F4);
}

TEST(ui_a_kicks_osc_page_is_tail) {
    // KICK's OSC page is TAIL (dsp/kick.hpp): CHK on A, OFF at 0, then the rumble.
    Strata &app = fresh();
    key(ENAGA_KEY_F8);
    goto_edit_page(app, Page::osc);
    CHECK_EQ(UiProbe::param_page(app), int(Page::osc));
    check_layout(app, "EDIT TAIL, KICK");
    CHECK(screen_has(app, "TAIL"));
    CHECK(screen_has(app, "CHK"));
    CHECK(screen_has(app, "RMB"));
    CHECK(screen_has(app, "HLD"));
    CHECK(screen_has(app, "OFF"));
    CHECK(!screen_has(app, "NOT ON THIS MACHINE"));
    app.on_encoder(0, +10);
    pump();
    CHECK(app_engine().params(0).v[kOscFirst] > 0);
    key(ENAGA_KEY_F4);
}

TEST(ui_a_kicks_asr_page_is_pnch) {
    // KICK reads the ASR page's slots as PNCH (dsp/kick.hpp): KNK KND TCK DRP, as bars, with
    // values in their units, and an encoder there writes the kit's bytes 24-27.
    Strata &app = fresh();
    key(ENAGA_KEY_F8);                                // EDIT, track 1: the factory KICK
    goto_edit_page(app, Page::asr);
    CHECK_EQ(UiProbe::param_page(app), int(Page::asr));
    check_layout(app, "EDIT PNCH, KICK");
    CHECK(screen_has(app, "PNCH"));
    CHECK(screen_has(app, "KNK"));
    CHECK(screen_has(app, "DRP"));
    CHECK(!screen_has(app, "NOT ON THIS MACHINE"));
    CHECK(!screen_has(app, "ATK"));
    app.on_encoder(0, +10);
    app.on_encoder(3, +20);
    pump();
    CHECK(app_engine().params(0).v[kAsrFirst + 0] > 0);
    CHECK(app_engine().params(0).v[kAsrFirst + 3] > 0);
    key(ENAGA_KEY_F4);
}

TEST(ui_a_percs_asr_page_is_nois) {
    // PERC reads the ASR page's first three slots as NOIS (dsp/perc.hpp): NSE NDC NCL, with
    // OFF at NSE 0, NDC in time with HOLD at the top and NCL in Hz; the fourth slot is not read.
    Strata &app = fresh();
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::perc));
    pump(4);
    key(ENAGA_KEY_F8);                                // EDIT, track 1
    goto_edit_page(app, Page::asr);
    CHECK_EQ(UiProbe::param_page(app), int(Page::asr));
    check_layout(app, "EDIT NOIS, PERC at rest");
    CHECK(screen_has(app, "NOIS"));
    CHECK(screen_has(app, "NSE"));
    CHECK(screen_has(app, "NDC"));
    CHECK(screen_has(app, "NCL"));
    CHECK(screen_has(app, "OFF"));
    CHECK(screen_has(app, "NSE 0: NO NOISE"));
    CHECK(!screen_has(app, "NOT ON THIS MACHINE"));
    CHECK(!screen_has(app, "ATK"));
    app.on_encoder(0, +30);
    pump();
    CHECK(app_engine().params(0).v[kAsrFirst + 0] > 0);
    CHECK(screen_has(app, "NOISE BESIDE THE FM"));
    post_cmd_track_param(0, kAsrFirst + 1, 127);
    post_cmd_track_param(0, kAsrFirst + 2, 127);
    pump(4);
    CHECK(screen_has(app, "HOLD"));
    CHECK(screen_has(app, "12.0K"));
    check_layout(app, "EDIT NOIS, PERC with noise");
    post_cmd_track_param(0, kAsrFirst + 2, 0);
    pump(4);
    CHECK(screen_has(app, "400"));
    key(ENAGA_KEY_F4);
}

TEST(ui_fm4s_ninth_page_is_ops_and_wav_names_its_waves) {
    // FM4 reads the SCN page's first slot as WAV, the modulator pair's wave (dsp/fm.hpp): a
    // number that stops at the last wave, and the second as ACC. The page is OPS; two knobs are free.
    Strata &app = fresh();
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::fm));
    pump(4);
    key(ENAGA_KEY_F8);                                // EDIT, track 1
    goto_edit_page(app, Page::scn);
    CHECK_EQ(UiProbe::param_page(app), int(Page::scn));
    check_layout(app, "EDIT OPS, FM4 on the sine");
    CHECK(screen_has(app, "OPS"));
    CHECK(screen_has(app, "WAV"));
    CHECK(screen_has(app, "SIN"));
    CHECK(screen_has(app, "WAV  MODULATORS SINE"));
    CHECK(!screen_has(app, "NOT ON THIS MACHINE"));
    CHECK(!screen_has(app, "SPD"));
    CHECK_EQ(int(app_engine().params(0).v[kScnFirst]), 0);
    const char *const names[kFmWaves] = {"SIN", "SIN2", "HALF", "DBL"};
    for (int w = 1; w < kFmWaves; w++) {
        app.on_encoder(0, +1);
        pump();
        CHECK_EQ(int(app_engine().params(0).v[kScnFirst]), w);
        CHECK(screen_has(app, names[w]));
        check_layout(app, "EDIT OPS, FM4 on a wave");
    }
    CHECK(screen_has(app, "DBL  GLASSY: METAL"));
    // The knob stops on the last wave.
    app.on_encoder(0, +20);
    pump();
    CHECK_EQ(int(app_engine().params(0).v[kScnFirst]), kFmWaves - 1);
    // ACC, the second knob: a plain amount (not the WAVE pair's SPD, a rate, in the same slot).
    CHECK(screen_has(app, "ACC"));
    post_cmd_track_param(0, kScnFirst + 1, 0);
    pump(4);
    app.on_encoder(1, +5);
    pump();
    CHECK_EQ(int(app_engine().params(0).v[kScnFirst + 1]), 5);
    check_layout(app, "EDIT OPS, FM4 with ACC turned");
    // RT4 and DC4, the last two: operator 4's own ratio (RAT at 0, then the ratio it picks) and
    // its index decay (OFF at 0, the shared one).
    post_cmd_track_param(0, kScnFirst + 2, 0);
    post_cmd_track_param(0, kScnFirst + 3, 0);
    pump(4);
    CHECK(screen_has(app, "RT4"));
    CHECK(screen_has(app, "DC4"));
    CHECK(screen_has(app, "RAT"));
    app.on_encoder(2, +20);
    app.on_encoder(3, +30);
    pump();
    CHECK(app_engine().params(0).v[kScnFirst + 2] > 0);
    CHECK(app_engine().params(0).v[kScnFirst + 3] > 0);
    CHECK(!screen_has(app, "RAT"));
    check_layout(app, "EDIT OPS, FM4 with RT4 and DC4 turned");
    key(ENAGA_KEY_F4);
}

TEST(ui_hats_ninth_page_is_air_and_the_clap_page_has_bnd) {
    // HAT reads the SCN page's first slot as AIR (dsp/hat.cpp): the page is AIR, OFF at 0, and
    // the other three knobs are free. SNARE's CLAP page has BND as its fourth knob, and HAT's CYM
    // page shows OPN as OFF or its number.
    Strata &app = fresh();
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::hat));
    pump(4);
    post_cmd_track_param(0, kScnFirst, 0);
    pump(4);
    key(ENAGA_KEY_F8);                                // EDIT, track 1
    goto_edit_page(app, Page::scn);
    CHECK_EQ(UiProbe::param_page(app), int(Page::scn));
    check_layout(app, "EDIT AIR, HAT at 0");
    CHECK(screen_has(app, "AIR"));
    CHECK(screen_has(app, "OFF"));
    CHECK(screen_has(app, "AIR 0: NOISE IN THE BAND"));
    CHECK(!screen_has(app, "NOT ON THIS MACHINE"));
    CHECK(!screen_has(app, "SPD"));
    app.on_encoder(0, +10);
    pump();
    CHECK(app_engine().params(0).v[kScnFirst] > 0);
    CHECK(screen_has(app, "AIR  NOISE OVER THE METAL"));
    check_layout(app, "EDIT AIR, HAT turned up");
    // CYM: OPN reads OFF at 0 and its number above.
    post_cmd_track_param(0, kAsrFirst + 3, 0);
    pump(4);
    goto_edit_page(app, Page::asr);
    CHECK(screen_has(app, "OPN"));
    CHECK(screen_has(app, "OFF"));
    key(ENAGA_KEY_F4);

    // SNARE: BND on the CLAP page.
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::snare));
    pump(4);
    post_cmd_track_param(0, kAsrFirst + 3, 0);
    pump(4);
    key(ENAGA_KEY_F8);
    goto_edit_page(app, Page::asr);
    CHECK(screen_has(app, "BND"));
    app.on_encoder(3, +12);
    pump();
    CHECK(app_engine().params(0).v[kAsrFirst + 3] > 0);
    check_layout(app, "EDIT CLAP, SNARE with BND");
    key(ENAGA_KEY_F4);
}

TEST(ui_envelope_a_dot_rides_the_amp_curve_while_a_note_plays) {
    Strata &app = fresh();
    track_with_break(MachineId::sample);
    edit_page_to(Page::amp);
    post_cmd_track_param(0, 8, 40);                 // ATK
    post_cmd_track_param(0, 9, 90);                 // DEC: a long fall
    pump(8);
    const auto bright = [] {
        int n = 0;
        for (int y = 50; y < 118; y++) {
            for (int x = 0; x < kWaveColumns; x++) n += pixel_at(x, y) == 15 ? 1 : 0;
        }
        return n;
    };
    draw_now();
    const int idle = bright();
    CHECK_EQ(int(app_engine().status().env_stage[0].load()), 0);
    note_on_track_1();
    pump(450);                                       // 0.6 s: well down the fall, past handle A
    const uint8_t stage = app_engine().status().env_stage[0].load();
    CHECK(stage >= 1 && stage <= 3);
    CHECK(app_engine().status().env_level[0].load() > 0);
    draw_now();
    CHECK(bright() > idle);                          // the dot: a hollow square on the curve
    check_layout(app, "EDIT AMP, SAMPLE, a note playing");
    // FLTR on a synth draws the filter's envelope: no amplitude dot on it.
    back_to_a_kick();
}

// WAVE's SRC page draws the table as a waterfall (app/ui_live.hpp): BUILDING until the table is
// in, then sixteen frames stacked, the one POS plays brightest.
TEST(ui_wave_src_draws_the_table_as_a_waterfall) {
    Strata &app = fresh();
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::wave_mono));
    pump(4);
    key(ENAGA_KEY_F8);
    goto_edit_page(app, Page::src);
    post_cmd_track_param(0, 0, 4);                         // CLASSIC, table 0
    post_cmd_track_param(0, 1, 0);                         // POS at the front frame
    pump(4);
    for (int i = 0; i < 4000 && !app_engine().waves().resident(0); i++) {
        app.update(uint32_t(i));
        pump();
    }
    CHECK(app_engine().waves().resident(0));
    draw_now();
    CHECK(!screen_has(app, "BUILDING"));
    check_layout(app, "EDIT SRC, WAVE MONO, the waterfall");
    const auto count = [](int grey) {
        int n = 0;
        for (int y = 24; y < 102; y++) {
            for (int x = 0; x < 124; x++) n += pixel_at(x, y) >= grey;
        }
        return n;
    };
    CHECK(count(10) >= 30);                                // the front frame, bright
    CHECK(count(3) >= 200);                                // and the stack behind it
    // POS to the back: the brightest frame moves up and right.
    const auto bright_x = [] {
        int sum = 0, n = 0;
        for (int y = 24; y < 86; y++) {                     // the stack, not LIVE
            for (int x = 0; x < 124; x++) {
                if (pixel_at(x, y) >= 10) { sum += x; n++; }
            }
        }
        return n > 0 ? sum / n : -1;
    };
    const int front = bright_x();
    post_cmd_track_param(0, 1, 127);
    pump(4);
    draw_now();
    CHECK(bright_x() > front + 20);

    post_track(Cmd::set_machine, 0, 0);
    pump(4);
    key(ENAGA_KEY_F4);
}

// EDIT's LFO page (app/ui_editview.hpp): off, the shape dim with no dot and the hint; on, a dot
// riding the shape in its box, and the strip beside it filling with what the LFO put out.
TEST(ui_the_lfo_page_draws_its_shape_with_the_phase_riding_it) {
    Strata &app = fresh();
    key(ENAGA_KEY_F4);
    key(ENAGA_KEY_F8);
    edit_page_to(Page::lfo);
    draw_now();
    CHECK(screen_has(app, "LFO OFF: SET DEP+DST"));
    const auto count = [](int x0, int x1, int at_least) {
        int n = 0;
        for (int y = 29; y < 88; y++) {
            for (int x = x0; x <= x1; x++) n += pixel_at(x, y) >= at_least;
        }
        return n;
    };
    CHECK_EQ(count(1, 77, 15), 0);                         // no dot
    CHECK(count(1, 77, 3) >= 60);                          // but the shape

    post_cmd_track_param(0, kLfoWave, lfo_wave_byte(LfoWave::triangle));
    post_cmd_track_param(0, kLfoRate, 40);
    post_cmd_track_param(0, kLfoDepth, 100);
    post_cmd_track_param(0, kLfoDest, lfo_dest_byte(2));
    pump(4);
    CHECK(app_engine().lfo_on(0));
    for (int i = 0; i < 30; i++) {                         // frames for the strip, blocks between
        pump(40);
        draw_now();
    }
    CHECK(count(1, 77, 15) >= 1);                          // the dot
    CHECK(count(83, 118, 6) >= 25);                        // the strip
    check_layout(app, "EDIT LFO, running");

    post_cmd_track_param(0, kLfoDepth, 0);
    post_cmd_track_param(0, kLfoDest, 0);
    pump(4);
    key(ENAGA_KEY_F4);
}

TEST(ui_samples_the_browser_shows_the_waveform_of_what_the_track_plays) {
    Strata &app = fresh();
    track_with_break(MachineId::sample);
    seed_sample_card();
    key(ENAGA_KEY_OK);                              // SAMPLES on track 1
    for (int i = 0; i < 400 && app_storage().browsing(); i++) pump();
    CHECK_EQ(UiProbe::mode(app), int(Mode::samples));
    draw_now();
    // The preview under the list: the file's picture about y 95, the window bright.
    int lit = 0;
    for (int y = 85; y < 106; y++) {
        for (int x = 0; x < kWaveColumns; x++) lit += pixel_at(x, y) == 10 || pixel_at(x, y) == 4 ? 1 : 0;
    }
    CHECK(lit > 100);
    CHECK(screen_has(app, "BREAK.WAV"));
    check_layout(app, "SAMPLES with the waveform preview");
    key(ENAGA_KEY_CLR);
    back_to_a_kick();
}

// --- play modes -------------------------------------------------------------

// The track menu's PLAY row, under SPEED: the selected track's play mode, LEFT and RIGHT along
// FWD .. RND16 with stops at the ends, OK round. One undo level a change.
TEST(ui_the_track_menu_play_row_walks_the_play_modes_and_undoes) {
    Strata &app = fresh();
    const Pattern &pattern = app_engine().pattern();
    CHECK_EQ(int(pattern.tracks[0].play), int(PlayMode::fwd));

    track_menu_to(kTrackPlay);
    CHECK(screen_has(app, ">PLAY"));
    CHECK(screen_has(app, "FWD"));
    key(ENAGA_KEY_LEFT);                                 // FWD is an end
    pump(2);
    CHECK_EQ(int(pattern.tracks[0].play), int(PlayMode::fwd));
    key(ENAGA_KEY_RIGHT);
    pump(2);
    CHECK_EQ(int(pattern.tracks[0].play), int(PlayMode::rev));
    CHECK_EQ(UiProbe::notice(app), "T1 PLAY REV");
    CHECK(screen_has(app, "REV"));
    for (int i = 0; i < 10; i++) {                       // stops on RND16
        key(ENAGA_KEY_RIGHT);
        pump(2);
    }
    CHECK_EQ(int(pattern.tracks[0].play), int(PlayMode::rnd16));
    check_layout(app, "track menu, PLAY");
    key(ENAGA_KEY_OK);                                   // OK goes round
    pump(2);
    CHECK_EQ(int(pattern.tracks[0].play), int(PlayMode::fwd));
    CHECK_EQ(int(pattern.tracks[1].play), int(PlayMode::fwd));   // the selected track only

    shift_key(ENAGA_KEY_CLR);                            // undo: back to RND16
    pump(2);
    CHECK_EQ(int(pattern.tracks[0].play), int(PlayMode::rnd16));
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
    post_track(Cmd::set_track_play, 0, uint8_t(PlayMode::fwd));
    pump(2);
}

// Under REV, a note recorded in a time slot goes to the step that plays in that slot, so it
// plays back where it was played: slot s of a 16-step track is step 15 - s.
TEST(ui_a_note_recorded_under_reverse_lands_on_the_step_playing_in_that_slot) {
    Strata &app = fresh();
    post_track(Cmd::set_track_length, 0, 16);
    pump(2);
    open_keys();
    FakeHost &host = FakeHost::the();

    int slot = -1;
    for (int pass = 0; pass < 2; pass++) {
        post_track(Cmd::track_erase, 0, 0);
        post_track(Cmd::set_track_play, 0, uint8_t(pass == 0 ? PlayMode::fwd : PlayMode::rev));
        pump(2);
        host.set_running(true);
        host.set_position(96);
        key(ENAGA_KEY_F2);                                 // REC on
        app.on_pad_press(8, 90);
        app.on_pad_release(8);
        pump(2);
        key(ENAGA_KEY_F2);
        host.set_running(false);
        int where = -1, trigs = 0;
        for (int s = 0; s < kStepsPerTrack; s++) {
            if (trig_at(0, s)) { trigs++; where = s; }
        }
        CHECK_EQ(trigs, 1);
        if (pass == 0) slot = where;                       // forward: the slot is the step
        else CHECK_EQ(where, 15 - slot);
    }
    CHECK(slot >= 0);
    post_track(Cmd::set_track_play, 0, uint8_t(PlayMode::fwd));
    pump(2);
}

// A queued switch starts the new pattern at its step 1 on the boundary (Engine::origin_), and
// the scheduler counts its steps from there. The recorder counted from the clock's zero, so a
// note played after the switch landed `origin mod loop` ticks away from the step it was played on.
TEST(ui_a_note_recorded_after_a_queued_switch_lands_on_the_step_that_was_playing) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    Engine &engine = app_engine();
    post_cmd(Cmd::set_master_length, 4);           // A01: a pass of 4 steps, 96 ticks
    {
        Command clear;                             // A02, the one switched to: empty
        clear.cmd = Cmd::pattern_clear;
        clear.track = 0;
        clear.step = 1;
        engine.commands().post(clear);
    }
    pump(2);
    open_keys();
    host.set_running(true);
    host.deliver_tick(0, 0);
    pump(2);
    host.deliver_tick(48, 0);                      // half way through A01's pass
    pump(2);
    post_cmd(Cmd::queue_pattern, 0, 1, uint8_t(QueueMode::end_of_pattern));
    pump(2);
    host.deliver_tick(96, 0);                      // the boundary: A02 from its step 1
    pump(2);
    CHECK_EQ(int(engine.status().live_slot.load()), 1);
    CHECK_EQ(int(engine.status().pattern_origin.load()), 96);

    host.set_position(96 + 4 * 24);                // A02's step 5, which the scheduler plays here
    key(ENAGA_KEY_F2);                             // REC on
    app.on_pad_press(8, 90);
    app.on_pad_release(8);
    pump(2);
    key(ENAGA_KEY_F2);
    host.set_running(false);
    int where = -1, trigs = 0;
    for (int s = 0; s < kStepsPerTrack; s++) {
        if (trig_at(0, s)) { trigs++; where = s; }
    }
    CHECK_EQ(trigs, 1);
    CHECK_EQ(where, 4);                            // not 8, where the clock's zero would put it
    // The origin outlives a stop (a CONTINUE keeps it), and the next test sets the clock's
    // position without delivering a tick that would send it back to 0: a restart does.
    post_cmd(Cmd::restart);
    post_cmd(Cmd::stop, 1);
    pump(2);
    CHECK_EQ(int(engine.status().pattern_origin.load()), 0);
}

// The layout echo names the play mode when it is not FWD, and stays inside 21 characters.
TEST(ui_the_length_echo_names_a_play_mode_other_than_forward) {
    Strata &app = fresh();
    post_track(Cmd::set_track_length, 0, 64);
    post_track(Cmd::set_track_speed, 0, uint8_t(Speed::x3_4));
    post_track(Cmd::set_track_play, 0, uint8_t(PlayMode::rnd16));
    pump(2);
    key(ENAGA_KEY_F8);                                     // EDIT, where nothing else shows it
    shift_key(ENAGA_KEY_OCTAVE_LEFT);                      // FUNC + LEN-: 63, and the echo
    pump(2);
    CHECK(screen_has(app, "T1 LEN 63 X3/4 RND16"));
    check_layout(app, "EDIT, length with a play mode");
    post_track(Cmd::set_track_play, 0, uint8_t(PlayMode::fwd));
    shift_key(ENAGA_KEY_OCTAVE_RIGHT);
    pump(2);
    CHECK(screen_has(app, "T1 LEN 64 X3/4"));
    CHECK(!screen_has(app, "FWD"));
    post_track(Cmd::set_track_speed, 0, uint8_t(Speed::x1));
    pump(2);
}

// --- FX GLIDE: the mixer's button jumps ride (core/perffx.hpp) ---------------------------------

namespace {

void value_tap(Strata &app) {
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);
}

// FX GLIDE's 1 BEAT at the clock's tempo, in ms.
uint32_t beat_ms() { return perf_glide_ms(PerfGlide::beat, enaga::clock::state().tempo); }
// And the ride back to rest under it: a 1/16.
uint32_t release_ms() { return perf_release_ms(PerfGlide::beat, enaga::clock::state().tempo); }

Pattern g_before_jump;                               // ~8 KiB: file scope, never a local

void func_mutate_tap(Strata &app) {
    app.on_key(ENAGA_KEY_F1, true);
    app.on_pad_press(13, 100);
    app.on_pad_release(13);
    app.on_key(ENAGA_KEY_F1, false);
}

void func_mutate_hold(Strata &app) {
    app.on_key(ENAGA_KEY_F1, true);
    app.on_pad_press(13, 100);
    pump();
    g_ms += 600;                                     // held past half a second
    pump(2);
    app.on_pad_release(13);
    app.on_key(ENAGA_KEY_F1, false);
}

}  // namespace

TEST(ui_the_menu_fx_glide_row_walks_off_sixteenth_beat_bar) {
    Strata &app = fresh();
    CHECK(UiProbe::glide(app) == PerfGlide::off);   // fresh() turns it off for the other tests
    menu_to(kMenuGlide);
    CHECK(screen_has(app, "FX GLIDE"));
    CHECK(screen_has(app, "OFF"));
    key(ENAGA_KEY_RIGHT);
    CHECK(screen_has(app, "1/16"));
    key(ENAGA_KEY_RIGHT);
    CHECK(screen_has(app, "1 BEAT"));
    CHECK(UiProbe::glide(app) == PerfGlide::beat);
    key(ENAGA_KEY_RIGHT);
    CHECK(screen_has(app, "1 BAR"));
    key(ENAGA_KEY_RIGHT);                           // it wraps
    CHECK(screen_has(app, "OFF"));
    key(ENAGA_KEY_OK);
    CHECK(std::strcmp(UiProbe::notice(app), "FX GLIDE 1/16") == 0);
    key(ENAGA_KEY_CLR);
    UiProbe::set_glide(app, PerfGlide::off);
}

TEST(ui_a_tap_on_value_rides_the_effect_out_over_a_sixteenth_and_func_tap_cuts) {
    Strata &app = fresh();
    UiProbe::set_glide(app, PerfGlide::beat);
    value_step(app, 3);                             // ECHO RISER
    app.on_encoder(4, 50);
    pump(2);
    CHECK_EQ(int(app_engine().perf_amount()), 100);

    value_tap(app);
    pump(2);
    CHECK(std::strcmp(UiProbe::notice(app), "ECHO RISER 0") == 0);
    CHECK(app_engine().perf_amount() > 90);         // still up: riding, not cut
    CHECK(release_ms() < beat_ms() / 2);            // but back to rest well inside the beat
    g_ms += release_ms() / 2;
    pump(2);
    CHECK(app_engine().perf_amount() > 40 && app_engine().perf_amount() < 60);
    g_ms += release_ms() / 2 + 10;
    pump(2);
    CHECK_EQ(int(app_engine().perf_amount()), 0);
    CHECK(app_engine().perf_fx() == PerfFx::echo_riser);   // still picked, at rest
    CHECK(!UiProbe::perf_riding(app));

    // FUNC + tap: the hard cut, for a drop.
    app.on_encoder(4, 50);
    pump(2);
    app.on_key(ENAGA_KEY_F1, true);
    value_tap(app);
    app.on_key(ENAGA_KEY_F1, false);
    pump(2);
    CHECK_EQ(int(app_engine().perf_amount()), 0);
    UiProbe::set_glide(app, PerfGlide::off);
}

TEST(ui_a_slot_change_rides_the_old_effect_out_before_the_new_one_comes_in) {
    Strata &app = fresh();
    UiProbe::set_glide(app, PerfGlide::beat);
    value_step(app, 10);                            // CRUSH
    app.on_encoder(4, 50);
    pump(2);
    value_step(app, 9);                             // PUMP, picked at 0
    pump(2);
    CHECK(UiProbe::perf_picked(app) == PerfFx::pump);
    CHECK(app_engine().perf_fx() == PerfFx::crush); // the old one still riding out
    CHECK(app_engine().perf_amount() > 90);
    g_ms += release_ms() + 10;                      // out over the 1/16 release
    pump(2);
    CHECK(app_engine().perf_fx() == PerfFx::pump);
    CHECK_EQ(int(app_engine().perf_amount()), 0);

    // VALUE turned during a ride takes over at once, on the effect it was heading for.
    app.on_encoder(4, 30);
    pump(2);
    value_step(app, 10);                            // back to CRUSH: PUMP rides out...
    pump(2);
    CHECK(app_engine().perf_fx() == PerfFx::pump);
    app.on_encoder(4, 5);                           // ...until VALUE moves
    pump(2);
    CHECK(app_engine().perf_fx() == PerfFx::crush);
    CHECK_EQ(int(app_engine().perf_amount()), 10);
    CHECK(!UiProbe::perf_riding(app));
    UiProbe::set_glide(app, PerfGlide::off);
}

TEST(ui_push_value_and_clr_rides_everything_out) {
    Strata &app = fresh();
    UiProbe::set_glide(app, PerfGlide::sixteenth);   // 115 ms at 130 BPM
    value_step(app, 13);                             // GATE
    app.on_encoder(4, 40);
    pump(2);
    value_key(app, ENAGA_KEY_CLR);
    pump(2);
    CHECK(UiProbe::perf_picked(app) == PerfFx::none);
    CHECK(app_engine().perf_amount() > 60);
    g_ms += 130;
    pump(2);
    CHECK(app_engine().perf_fx() == PerfFx::none);
    CHECK_EQ(int(app_engine().perf_amount()), 0);
    UiProbe::set_glide(app, PerfGlide::off);
}

TEST(ui_hold_value_and_a_step_pushes_its_effect_in_while_held) {
    Strata &app = fresh();
    UiProbe::set_glide(app, PerfGlide::beat);
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    step_down(5);                                    // WASH, picked on the press
    pump(2);
    CHECK(UiProbe::perf_picked(app) == PerfFx::reverb_wash);
    CHECK_EQ(int(app_engine().perf_amount()), 0);
    g_ms += 350;                                     // held: the momentary push
    pump(2);
    CHECK(app_engine().perf_amount() < 30);          // rising over the glide, not a jump
    g_ms += beat_ms();
    pump(2);
    CHECK_EQ(int(app_engine().perf_amount()), 127);
    step_up(5);                                      // let go: it rides out, still picked
    pump(2);
    CHECK(app_engine().perf_amount() > 100);
    g_ms += release_ms() + 10;                       // in over a beat, out over a 1/16
    pump(2);
    CHECK_EQ(int(app_engine().perf_amount()), 0);
    CHECK(UiProbe::perf_picked(app) == PerfFx::reverb_wash);
    CHECK(!trig_at(0, 5));

    // Held again on the picked slot: pushes again, and does NOT let go on release.
    step_down(5);
    g_ms += 350;
    pump(2);
    g_ms += beat_ms();
    pump(2);
    CHECK_EQ(int(app_engine().perf_amount()), 127);
    step_up(5);
    g_ms += beat_ms() + 10;
    pump(2);
    CHECK(UiProbe::perf_picked(app) == PerfFx::reverb_wash);
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);

    // A quick tap on the picked slot still lets it go.
    value_step(app, 5);
    pump(2);
    CHECK(UiProbe::perf_picked(app) == PerfFx::none);
    CHECK(std::strcmp(UiProbe::notice(app), "FX OFF: VALUE TEMPO") == 0);
    UiProbe::set_glide(app, PerfGlide::off);
}

// --- LOCK: FUNC + MUTATE (core/lockstore.hpp) ---------------------------------------------------

TEST(ui_func_mutate_held_stores_a_lock_tapped_jumps_and_again_swaps_back) {
    Strata &app = fresh();
    CHECK(UiProbe::lock_mark(app) == nullptr);
    step_down(2);
    step_up(2);                                      // a trig on step 3: the state to keep
    pump(2);

    func_mutate_hold(app);
    pump(Engine::kLockCheckBlocks + 2);
    CHECK(std::strcmp(UiProbe::notice(app), "LOCK A01 STORED") == 0);
    CHECK_EQ(std::strcmp(UiProbe::lock_mark(app), "L"), 0);
    CHECK(UiProbe::pad_b(app, 13) > 2);              // MUTATE glows brighter than its dim

    // Change it, and MUTATE it: L+, and a verdict pending.
    step_down(6);
    step_up(6);
    pump(2);
    app.on_pad_press(13, 100);
    app.on_pad_release(13);
    pump(Engine::kLockCheckBlocks + 2);
    CHECK(UiProbe::mutation_pending(app));
    CHECK_EQ(std::strcmp(UiProbe::lock_mark(app), "L+"), 0);

    // An effect up, so the jump rides it to rest.
    value_step(app, 10);
    app.on_encoder(4, 40);
    pump(2);

    // A tap: back to the lock at once, the MUTATE verdict discarded, the mixer to rest.
    __builtin_memcpy(&g_before_jump, &app_engine().pattern(), sizeof g_before_jump);
    func_mutate_tap(app);
    pump(Engine::kLockCheckBlocks + 2);
    CHECK(std::strcmp(UiProbe::notice(app), "BACK TO LOCK A01") == 0);
    CHECK(trig_at(0, 2));
    CHECK(!trig_at(0, 6));
    CHECK(!UiProbe::mutation_pending(app));
    CHECK_EQ(int(app_engine().perf_amount()), 0);    // glide OFF in the tests: at once
    CHECK_EQ(std::strcmp(UiProbe::lock_mark(app), "L"), 0);

    // Again: swapped back to what the jump replaced.
    func_mutate_tap(app);
    pump(Engine::kLockCheckBlocks + 2);
    CHECK(std::strcmp(UiProbe::notice(app), "SWAPPED BACK A01") == 0);
    // The mutated pattern, whatever MUTATE did to it.
    CHECK(__builtin_memcmp(&app_engine().pattern(), &g_before_jump, sizeof g_before_jump) == 0);
    CHECK_EQ(std::strcmp(UiProbe::lock_mark(app), "L+"), 0);
}

TEST(ui_func_mutate_tapped_with_no_lock_says_how_to_store_one) {
    Strata &app = fresh();
    func_mutate_tap(app);
    pump(2);
    CHECK(std::strcmp(UiProbe::notice(app), "NO LOCK: HOLD STORES") == 0);
    CHECK(UiProbe::lock_mark(app) == nullptr);
    CHECK(!UiProbe::mutation_pending(app));
}

TEST(ui_a_lock_jump_takes_the_morph_knob_back) {
    Strata &app = fresh();
    func_mutate_hold(app);
    pump(2);
    post_cmd_morph(600);
    pump(2);
    CHECK_EQ(int(app_engine().morph()), 600);
    func_mutate_tap(app);
    pump(2);
    CHECK_EQ(int(app_engine().morph()), 0);
    CHECK_EQ(int(UiProbe::morph_knob(app)), 0);
}

// --- REL ALL, LEN ALL and FEEL (backlog Phase 5 item 5) ----------------------------------------

// FUNC + turn A / B in PERFORM: REL ALL and LEN ALL, with a detent at rest, a notice, the values
// on PERFORM's line and R / G in the live strip while they are away from rest. Without FUNC, A is
// the macro, as before.
TEST(ui_func_turn_a_and_b_in_perform_are_rel_all_and_len_all) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    shift_key(ENAGA_KEY_F7);
    CHECK_EQ(UiProbe::mode(app), int(Mode::perform));
    pump(1600);                                       // past the screen's own notice
    CHECK(screen_has(app, "FUNC+A/B REL/LEN ALL"));
    const uint8_t macro_a = engine.macro_position(0);

    app.on_key(ENAGA_KEY_F1, true);
    app.on_encoder(0, -3);
    pump(2);
    CHECK_EQ(int(engine.rel_all()), -6);
    CHECK(std::strcmp(UiProbe::notice(app), "REL ALL -6") == 0);
    CHECK_EQ(int(engine.macro_position(0)), int(macro_a));   // not the macro
    app.on_encoder(1, +16);
    pump(2);
    CHECK_EQ(int(engine.len_all()), 32);
    CHECK(std::strcmp(UiProbe::notice(app), "LEN ALL 200%") == 0);

    // The detent: a fast turn through rest stops on it.
    app.on_encoder(0, +5);
    pump(2);
    CHECK_EQ(int(engine.rel_all()), 0);
    CHECK(std::strcmp(UiProbe::notice(app), "REL ALL 0") == 0);
    app.on_encoder(0, -2);
    pump(2);
    CHECK_EQ(int(engine.rel_all()), -4);
    app.on_key(ENAGA_KEY_F1, false);

    pump(1600);                                       // the notice gone: the strip is on line 2
    CHECK(screen_has(app, "REL -4 LEN 200%"));
    CHECK(strip_has(app, "RL- LN+"));
    check_layout(app, "PERFORM, REL ALL and LEN ALL off rest");

    // Without FUNC, A is the macro again.
    app.on_encoder(0, +1);
    pump(2);
    CHECK_EQ(int(engine.rel_all()), -4);
    CHECK(engine.macro_position(0) != macro_a);
    app.on_encoder(0, -1);
    pump(2);
    CHECK_EQ(int(engine.macro_position(0)), int(macro_a));
    pump(300);                                    // the knob rests: the next turn picks its layer

    // Back to rest, both: the hint returns and the strip is empty of them.
    app.on_key(ENAGA_KEY_F1, true);
    app.on_encoder(0, +2);
    app.on_encoder(1, -16);
    app.on_key(ENAGA_KEY_F1, false);
    pump(1600);
    CHECK_EQ(int(engine.rel_all()), 0);
    CHECK_EQ(int(engine.len_all()), 0);
    CHECK(screen_has(app, "FUNC+A/B REL/LEN ALL"));
    CHECK(!strip_has(app, "RL-"));
    CHECK(!strip_has(app, "LN+"));
}

// U1 (2026-11-28): while FUNC is held in PERFORM the gauges are the Moves layer FUNC + turn
// reaches: REL LEN VS RND under the letters, each with its value, and the stopped hint goes.
// Let go, and the macros are back.
TEST(ui_perform_names_the_func_layer_while_func_is_held) {
    Strata &app = fresh();
    shift_key(ENAGA_KEY_F7);
    CHECK_EQ(UiProbe::mode(app), int(Mode::perform));
    pump(1600);
    CHECK(screen_has(app, "FUNC+A/B REL/LEN ALL"));
    CHECK(!screen_has(app, "VS"));

    app.on_key(ENAGA_KEY_F1, true);
    for (const char *name : {"REL", "LEN", "VS", "RND"}) CHECK(screen_has(app, name));
    CHECK(screen_has(app, "100"));                         // LEN ALL at rest: 100%
    CHECK(screen_has(app, "OFF"));                         // LIVE RND off
    CHECK(!screen_has(app, "FUNC+A/B REL/LEN ALL"));
    check_layout(app, "PERFORM, FUNC held");
    app.on_encoder(0, -3);                                 // REL ALL -6
    app.on_encoder(2, +5);                                 // VariSpeed +0.5
    app.on_encoder(3, +3);                                 // RND4
    pump(1600);                                            // the notices gone, FUNC still down
    CHECK(screen_has(app, "-6"));
    CHECK(screen_has(app, "+0.5"));
    CHECK(screen_has(app, "4"));
    check_layout(app, "PERFORM, FUNC held, the layer off rest");
    app.on_key(ENAGA_KEY_F1, false);
    UiProbe::moves_to_rest(app);                           // the strip says VS+ off rest
    pump(2);
    CHECK(!screen_has(app, "VS"));
}

// D2 (2026-11-28): FUNC + push D is the kill for all three bands on every screen. With some out
// it takes the rest out; with all out, all come back.
TEST(ui_func_push_d_kills_every_band_on_every_screen) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    for (const bool perform : {true, false}) {                 // PERFORM, then MIXER
        if (perform) shift_key(ENAGA_KEY_F7); else key(ENAGA_KEY_F7);
        pump(2);
        CHECK_EQ(UiProbe::mode(app), int(perform ? Mode::perform : Mode::mixer));
        app.on_key(ENAGA_KEY_F1, true);
        app.on_key(ENAGA_KEY_PUSH_A, true);                    // LOW out alone
        app.on_key(ENAGA_KEY_PUSH_A, false);
        pump(2);
        CHECK_EQ(int(engine.project().settings.eq_kills), 1);
        app.on_key(ENAGA_KEY_PUSH_D, true);
        app.on_key(ENAGA_KEY_PUSH_D, false);
        pump(2);
        CHECK_EQ(int(engine.project().settings.eq_kills), 7);
        CHECK_EQ(UiProbe::notice(app), "KILL ALL");
        CHECK_EQ(int(engine.live_rnd_armed()), int(kLiveRndAllTracks));   // not LIVE RND's
        app.on_key(ENAGA_KEY_PUSH_D, true);
        app.on_key(ENAGA_KEY_PUSH_D, false);
        pump(2);
        CHECK_EQ(int(engine.project().settings.eq_kills), 0);
        CHECK_EQ(UiProbe::notice(app), "ALL BANDS BACK");
        app.on_key(ENAGA_KEY_F1, false);
    }
}

// --- LIVE RND (core/liverand.hpp) -------------------------------------------------------------

// FUNC + turn D in PERFORM sets LIVE RND's unit for the armed tracks (every track but the kick at
// start, D3), FUNC + lower pad takes that track out or puts it back (D2). The screen line, the live strip and the
// help say so; without FUNC, D is still its macro. Nothing is saved or undone.
TEST(ui_func_d_in_perform_is_live_rnd_and_func_lower_pad_arms_a_track) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    shift_key(ENAGA_KEY_F7);
    CHECK_EQ(UiProbe::mode(app), int(Mode::perform));
    pump(1600);
    CHECK_EQ(int(engine.live_rnd_unit()), 0);
    CHECK_EQ(int(engine.live_rnd_armed()), int(kLiveRndAllTracks));
    const uint8_t macro_d = engine.macro_position(3);
    const uint8_t undo_before = undo_depth();

    app.on_key(ENAGA_KEY_F1, true);
    app.on_encoder(3, +3);
    pump(2);
    CHECK_EQ(int(engine.live_rnd_unit()), 3);
    CHECK_EQ(int(engine.machine_id(0)), int(MachineId::kick));
    CHECK_EQ(int(engine.live_rnd_armed()), 0xFE);             // the kick out (D3)
    CHECK(std::strcmp(UiProbe::notice(app), "LIVE RND4 7 TRK") == 0);
    CHECK_EQ(int(engine.macro_position(3)), int(macro_d));   // not the macro
    app.on_encoder(3, +9);                                    // stops at RND16
    pump(2);
    CHECK_EQ(int(engine.live_rnd_unit()), int(kLiveRndMax));
    CHECK(std::strcmp(UiProbe::notice(app), "LIVE RND16 7 TRK") == 0);
    app.on_encoder(3, -3);
    pump(2);
    CHECK_EQ(int(engine.live_rnd_unit()), 2);

    // FUNC + lower pad: track 2 out, then the kick in; no mute, no track selected.
    app.on_pad_press(pad_for_track(1), 100);
    app.on_pad_release(pad_for_track(1));
    pump(2);
    CHECK_EQ(int(engine.live_rnd_armed()), 0xFC);
    CHECK(std::strcmp(UiProbe::notice(app), "T2 RND OUT 6 TRK") == 0);
    CHECK(!engine.muted(1));
    app.on_pad_press(pad_for_track(0), 100);
    app.on_pad_release(pad_for_track(0));
    pump(2);
    CHECK_EQ(int(engine.live_rnd_armed()), 0xFD);
    CHECK(std::strcmp(UiProbe::notice(app), "T1 RND IN 7 TRK") == 0);
    CHECK_EQ(UiProbe::selected(app), 0);
    app.on_key(ENAGA_KEY_F1, false);

    pump(1600);
    CHECK(screen_has(app, "LIVE RND2 FUNC+D"));
    CHECK(strip_has(app, "RN2"));
    check_layout(app, "PERFORM, LIVE RND on");
    // With REL ALL away from rest the two share the line.
    app.on_key(ENAGA_KEY_F1, true);
    app.on_encoder(0, -32);
    app.on_key(ENAGA_KEY_F1, false);
    pump(1600);
    CHECK(screen_has(app, "REL -64 LEN 100% R2"));
    check_layout(app, "PERFORM, REL ALL and LIVE RND");
    app.on_key(ENAGA_KEY_F1, true);
    app.on_encoder(0, +32);
    app.on_key(ENAGA_KEY_F1, false);

    // Without FUNC, D is the macro again, and nothing went on the undo history.
    app.on_encoder(3, +1);
    pump(2);
    CHECK_EQ(int(engine.live_rnd_unit()), 2);
    CHECK(engine.macro_position(3) != macro_d);
    app.on_encoder(3, -1);
    CHECK_EQ(int(undo_depth()), int(undo_before));
    pump(300);                                    // the knob rests: the next turn picks its layer

    app.on_key(ENAGA_KEY_F1, true);
    app.on_pad_press(pad_for_track(1), 100);
    app.on_pad_release(pad_for_track(1));
    pump(2);
    CHECK_EQ(int(engine.live_rnd_armed()), int(kLiveRndAllTracks));
    CHECK(std::strcmp(UiProbe::notice(app), "T2 RND IN 8 TRK") == 0);
    app.on_encoder(3, -9);                                    // back to OFF, and it stops there
    pump(2);
    CHECK_EQ(int(engine.live_rnd_unit()), 0);
    CHECK(std::strcmp(UiProbe::notice(app), "LIVE RND OFF") == 0);
    app.on_key(ENAGA_KEY_F1, false);
    pump(1600);
    CHECK(screen_has(app, "FUNC+A/B REL/LEN ALL"));
    CHECK(!strip_has(app, "RN"));

    // Chosen by hand, the set stays as it was left when LIVE RND comes on again.
    app.on_key(ENAGA_KEY_F1, true);
    app.on_encoder(3, +1);
    app.on_key(ENAGA_KEY_F1, false);
    pump(2);
    CHECK_EQ(int(engine.live_rnd_armed()), int(kLiveRndAllTracks));
    UiProbe::moves_to_rest(app);
    pump(2);
}

// LIVE RND is in a LOCK (D4): a jump puts the unit and the armed set back, and the UI's knob
// follows, so the next click goes on from where the lock had it.
TEST(ui_a_lock_jump_puts_live_rnd_back_and_the_knob_follows) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    shift_key(ENAGA_KEY_F7);
    app.on_key(ENAGA_KEY_F1, true);
    app.on_encoder(3, +4);                                    // RND8, the kick (track 1) out
    app.on_key(ENAGA_KEY_F1, false);
    pump(2);
    func_mutate_hold(app);                                    // store
    pump(2);
    app.on_key(ENAGA_KEY_F1, true);
    app.on_encoder(3, -4);                                    // OFF
    app.on_pad_press(pad_for_track(0), 100);                  // track 1 in
    app.on_pad_release(pad_for_track(0));
    app.on_key(ENAGA_KEY_F1, false);
    pump(2);
    CHECK_EQ(int(engine.live_rnd_unit()), 0);
    func_mutate_tap(app);                                     // jump
    pump(4);
    CHECK_EQ(int(engine.live_rnd_unit()), 4);
    CHECK_EQ(int(engine.live_rnd_armed()), 0xFE);
    app.on_key(ENAGA_KEY_F1, true);
    app.on_encoder(3, -1);                                    // from the lock's RND8 to RND4
    app.on_key(ENAGA_KEY_F1, false);
    pump(2);
    CHECK_EQ(int(engine.live_rnd_unit()), 3);
    CHECK_EQ(int(engine.live_rnd_armed()), 0xFE);
    func_mutate_tap(app);                                     // swap back (D13)
    pump(4);
    CHECK_EQ(int(engine.live_rnd_unit()), 0);
    CHECK_EQ(int(engine.live_rnd_armed()), int(kLiveRndAllTracks));
    func_mutate_tap(app);                                     // and to the lock again
    pump(4);
    CHECK_EQ(int(engine.live_rnd_unit()), 4);
}

// --- ENERGY (core/energy.hpp) -----------------------------------------------------------------

// FUNC + turn VALUE is ENERGY on every screen (2026-11-30, the review's proposal 2; it was PERFORM's
// FUNC + C): two counts a click, a detent at rest, held to +-64. The notice, PERFORM's BAR line
// and the live strip say where it is; VALUE alone is still the tempo, PERFORM's morph or a picked
// effect, FUNC + tap VALUE puts ENERGY back to rest, and nothing is saved or undone.
TEST(ui_func_value_is_energy_on_every_screen_with_a_detent_at_rest) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    pump(2);
    CHECK_EQ(UiProbe::mode(app), int(Mode::grid));
    CHECK_EQ(int(engine.energy()), 0);
    const uint32_t tempo = UiProbe::tempo_tenths(app);
    const uint8_t undo_before = undo_depth();

    // GRID.
    app.on_key(ENAGA_KEY_F1, true);
    app.on_encoder(4, -10);
    pump(2);
    CHECK_EQ(int(engine.energy()), -20);
    CHECK(std::strcmp(UiProbe::notice(app), "ENERGY -20") == 0);
    CHECK_EQ(UiProbe::tempo_tenths(app), tempo);              // not the tempo
    CHECK_EQ(UiProbe::vari(app), 0);                          // and not VariSpeed
    app.on_encoder(4, -40);                                   // stops at the bottom
    pump(2);
    CHECK_EQ(int(engine.energy()), -kEnergyRange);
    app.on_encoder(4, +40);                                   // and on rest, crossing it
    pump(2);
    CHECK_EQ(int(engine.energy()), 0);
    CHECK(std::strcmp(UiProbe::notice(app), "ENERGY 0") == 0);
    app.on_encoder(4, +6);
    pump(2);
    CHECK_EQ(int(engine.energy()), 12);
    CHECK(std::strcmp(UiProbe::notice(app), "ENERGY +12") == 0);
    app.on_key(ENAGA_KEY_F1, false);
    pump(1600);
    CHECK(strip_has(app, "EN+"));

    // Without FUNC, once the knob has rested, VALUE is the tempo again.
    app.on_encoder(4, +1);
    pump(2);
    CHECK_EQ(int(engine.energy()), 12);
    CHECK_EQ(UiProbe::tempo_tenths(app), tempo + 1);
    app.on_encoder(4, -1);
    pump(300);

    // PERFORM: FUNC + VALUE is ENERGY there too, and the morph does not move.
    shift_key(ENAGA_KEY_F7);
    CHECK_EQ(UiProbe::mode(app), int(Mode::perform));
    pump(1600);
    CHECK(screen_has(app, "BAR 1 EN+12"));
    check_layout(app, "PERFORM, ENERGY up");
    const uint16_t morph = engine.morph();
    app.on_key(ENAGA_KEY_F1, true);
    app.on_encoder(4, -3);
    app.on_key(ENAGA_KEY_F1, false);
    pump(2);
    CHECK_EQ(int(engine.energy()), 6);
    CHECK_EQ(int(engine.morph()), int(morph));
    pump(300);

    // An effect picked: VALUE alone is its amount, FUNC + VALUE still ENERGY.
    value_step(app, 3);
    pump(2);
    CHECK(UiProbe::perf_picked(app) == PerfFx::echo_riser);
    app.on_key(ENAGA_KEY_F1, true);
    app.on_encoder(4, +2);
    app.on_key(ENAGA_KEY_F1, false);
    pump(2);
    CHECK_EQ(int(engine.energy()), 10);
    CHECK_EQ(int(engine.perf_amount()), 0);
    value_step(app, 3);                                       // let go of the effect
    pump(2);
    CHECK(UiProbe::perf_picked(app) == PerfFx::none);

    // FUNC + tap VALUE with nothing to cut: ENERGY back to rest at once.
    app.on_key(ENAGA_KEY_F1, true);
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);
    app.on_key(ENAGA_KEY_F1, false);
    pump(2);
    CHECK_EQ(int(engine.energy()), 0);
    CHECK(std::strcmp(UiProbe::notice(app), "ENERGY 0") == 0);
    CHECK_EQ(int(undo_depth()), int(undo_before));
    pump(1600);
    CHECK(!strip_has(app, "EN"));
    CHECK(!screen_has(app, "EN+"));
    UiProbe::moves_to_rest(app);
    pump(2);
}

// PERFORM's FUNC + turn C is VariSpeed (2026-11-30, the review's proposal 2: ENERGY took FUNC +
// VALUE). A tenth of a semitone a click, the detent at rest, the gauge `VS` with its amount
// while FUNC is held, and macro C untouched; without FUNC, C is the macro.
TEST(ui_func_c_in_perform_is_varispeed_with_a_detent_at_rest) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    FakeHost &host = FakeHost::the();
    shift_key(ENAGA_KEY_F7);
    CHECK_EQ(UiProbe::mode(app), int(Mode::perform));
    pump(1600);
    const uint8_t macro_c = engine.macro_position(2);
    const uint8_t undo_before = undo_depth();

    app.on_key(ENAGA_KEY_F1, true);
    app.on_encoder(2, +12);
    pump(2);
    CHECK_EQ(UiProbe::vari(app), 12);
    CHECK_EQ(int(engine.varispeed()), 12);
    CHECK_EQ(int(engine.energy()), 0);                        // not ENERGY any more
    CHECK_EQ(int(engine.macro_position(2)), int(macro_c));    // not the macro
    CHECK_NEAR(host.tempo(), 130.0f * vari_ratio(12), 0.01);
    CHECK_EQ(UiProbe::notice(app), "VARISPEED +1.2 139.3");
    pump(1600);                                               // the notice gone, FUNC still down
    CHECK(screen_has(app, "VS"));
    CHECK(screen_has(app, "+1.2"));
    check_layout(app, "PERFORM, FUNC held, VariSpeed up");
    app.on_encoder(2, -20);                                   // crossing rest stops on it
    pump(2);
    CHECK_EQ(UiProbe::vari(app), 0);
    CHECK_NEAR(host.tempo(), 130.0f, 0.01);
    app.on_encoder(2, -3);
    pump(2);
    CHECK_EQ(UiProbe::vari(app), -3);
    app.on_key(ENAGA_KEY_F1, false);
    pump(300);                                    // the knob rests: the next turn picks its layer

    app.on_encoder(2, +1);                                    // C alone: macro C
    pump(2);
    CHECK_EQ(UiProbe::vari(app), -3);
    CHECK(engine.macro_position(2) != macro_c);
    CHECK_EQ(int(undo_depth()), int(undo_before));
    UiProbe::moves_to_rest(app);
    pump(2);
}

// A knob still turning keeps the layer its turn started on (Roland on the unit, 2026-11-28:
// "energy also changes macro C"). VALUE does too since ENERGY moved to FUNC + VALUE: FUNC let go
// with VALUE still moving gives the last clicks to ENERGY, not to the tempo; FUNC pressed
// mid-turn leaves the tempo turn on the tempo. Once the knob has rested a quarter second, FUNC
// picks the layer again.
TEST(ui_a_knob_still_turning_keeps_its_layer_across_func) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    pump(2);
    const uint32_t tempo = UiProbe::tempo_tenths(app);

    app.on_key(ENAGA_KEY_F1, true);
    app.on_encoder(4, -4);                                    // ENERGY -8
    pump(30);
    app.on_key(ENAGA_KEY_F1, false);
    pump(30);
    app.on_encoder(4, -1);                                    // the knob still moving
    pump(30);
    app.on_encoder(4, -1);
    pump(2);
    CHECK_EQ(int(engine.energy()), -12);
    CHECK_EQ(UiProbe::tempo_tenths(app), tempo);              // the tempo never moved

    pump(300);                                                // rested: VALUE is the tempo
    app.on_encoder(4, +3);
    pump(2);
    CHECK_EQ(int(engine.energy()), -12);
    CHECK_EQ(UiProbe::tempo_tenths(app), tempo + 3);
    pump(30);
    app.on_key(ENAGA_KEY_F1, true);                           // FUNC pressed mid-turn
    pump(30);
    app.on_encoder(4, -3);
    pump(2);
    CHECK_EQ(int(engine.energy()), -12);
    CHECK_EQ(UiProbe::tempo_tenths(app), tempo);
    pump(300);                                                // rested, FUNC still held
    app.on_encoder(4, +6);
    app.on_key(ENAGA_KEY_F1, false);
    pump(2);
    CHECK_EQ(int(engine.energy()), 0);
    CHECK_EQ(UiProbe::tempo_tenths(app), tempo);
}

// PERFORM's A-D take the same path as VALUE: FUNC let go mid-turn, the last click still reaches
// REL ALL, LEN ALL, VariSpeed and LIVE RND, and the macro under the knob never moves.
TEST(ui_a_to_d_still_turning_keep_their_layer_across_func) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    shift_key(ENAGA_KEY_F7);
    pump(1600);
    for (int knob : {0, 1, 2, 3}) {
        const uint8_t macro = engine.macro_position(knob);
        app.on_key(ENAGA_KEY_F1, true);
        app.on_encoder(knob, -1);
        pump(30);
        app.on_key(ENAGA_KEY_F1, false);
        pump(30);
        app.on_encoder(knob, knob == 3 ? +2 : -1);            // still turning: the FUNC layer
        pump(2);
        CHECK_EQ(int(engine.macro_position(knob)), int(macro));
        if (knob == 0) CHECK_EQ(int(engine.rel_all()), -4);
        if (knob == 1) CHECK(engine.len_all() < 0);
        if (knob == 2) CHECK_EQ(UiProbe::vari(app), -2);
        if (knob == 3) CHECK(engine.live_rnd_unit() != kLiveRndOff);
        pump(300);                                            // rested: the macro again
        app.on_encoder(knob, +1);
        pump(2);
        CHECK_EQ(int(engine.macro_position(knob)), int(macro) + 2);
        pump(300);
    }
    UiProbe::moves_to_rest(app);
    pump(2);
}

// ENERGY is in a LOCK: a jump puts it back and the UI's knob follows.
TEST(ui_a_lock_jump_puts_energy_back_and_the_knob_follows) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    shift_key(ENAGA_KEY_F7);
    app.on_key(ENAGA_KEY_F1, true);
    app.on_encoder(4, -8);                                    // -16
    app.on_key(ENAGA_KEY_F1, false);
    pump(2);
    func_mutate_hold(app);                                    // store
    pump(2);
    app.on_key(ENAGA_KEY_F1, true);
    app.on_encoder(4, +8);                                    // rest
    app.on_encoder(4, +4);                                    // +8
    app.on_key(ENAGA_KEY_F1, false);
    pump(2);
    CHECK_EQ(int(engine.energy()), 8);
    func_mutate_tap(app);                                     // jump
    pump(4);
    CHECK_EQ(int(engine.energy()), -16);
    app.on_key(ENAGA_KEY_F1, true);
    app.on_encoder(4, -1);                                    // on from the lock's -16
    app.on_key(ENAGA_KEY_F1, false);
    pump(2);
    CHECK_EQ(int(engine.energy()), -18);
    func_mutate_tap(app);                                     // swap back
    pump(4);
    CHECK_EQ(int(engine.energy()), 8);
}

// --- TRANSPOSE (core/transpose.hpp) -----------------------------------------------------------

// FUNC + SEL< / SEL> is TRANSPOSE on every screen, a semitone a press, held to an octave; both
// screen keys together put it back to 0. The notice names the key, PERFORM and the live strip
// say where it is, and the screen keys without FUNC still turn pages. Nothing saved or undone.
TEST(ui_func_and_the_screen_keys_transpose_on_every_screen) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    post_cmd(Cmd::set_root, 9);                              // A
    pump(2);
    key(ENAGA_KEY_F4);                                       // GRID
    const int knob_page = UiProbe::param_page(app);
    const uint8_t undo_before = undo_depth();

    // Scale steps at every start.
    app.on_key(ENAGA_KEY_F1, true);
    key(ENAGA_KEY_SELECT_RIGHT);
    key(ENAGA_KEY_SELECT_RIGHT);
    key(ENAGA_KEY_SELECT_RIGHT);
    pump(2);
    CHECK_EQ(int(engine.transpose()), 3);
    CHECK(!engine.transpose_semitones());
    CHECK(std::strcmp(UiProbe::notice(app), "TRANSPOSE +3 IN KEY") == 0);
    CHECK_EQ(UiProbe::param_page(app), knob_page);           // no page turned
    key(ENAGA_KEY_SELECT_LEFT);
    pump(2);
    CHECK_EQ(int(engine.transpose()), 2);
    CHECK(std::strcmp(UiProbe::notice(app), "TRANSPOSE +2 IN KEY") == 0);
    for (int i = 0; i < 20; i++) key(ENAGA_KEY_SELECT_LEFT);  // stops at -12
    pump(2);
    CHECK_EQ(int(engine.transpose()), -kTransposeRange);
    CHECK(std::strcmp(UiProbe::notice(app), "TRANSPOSE -12 IN KEY") == 0);
    app.on_key(ENAGA_KEY_F1, false);
    pump(1600);
    CHECK(strip_has(app, "TR-12"));
    CHECK_EQ(int(undo_depth()), int(undo_before));

    // Both screen keys: the second press with the first still down is rest, from any screen.
    shift_key(ENAGA_KEY_F7);                                 // PERFORM
    app.on_key(ENAGA_KEY_F1, true);
    app.on_key(ENAGA_KEY_SELECT_LEFT, true);
    app.on_key(ENAGA_KEY_SELECT_RIGHT, true);
    app.on_key(ENAGA_KEY_SELECT_RIGHT, false);
    app.on_key(ENAGA_KEY_SELECT_LEFT, false);
    pump(2);
    CHECK_EQ(int(engine.transpose()), 0);
    CHECK(std::strcmp(UiProbe::notice(app), "TRANSPOSE 0") == 0);
    key(ENAGA_KEY_SELECT_RIGHT);
    key(ENAGA_KEY_SELECT_RIGHT);
    app.on_key(ENAGA_KEY_F1, false);
    pump(1600);
    CHECK_EQ(int(engine.transpose()), 2);
    CHECK(screen_has(app, "BAR 1 TR+2"));
    CHECK(strip_has(app, "TR+2"));
    check_layout(app, "PERFORM, TRANSPOSE up");

    // In the FUNC menu as well, where the TRANSPOSE row (under FX GLIDE) switches to semitones:
    // the amount stays, in the new unit, and the notice then names the key.
    shift_key(ENAGA_KEY_F4);
    CHECK_EQ(UiProbe::mode(app), int(Mode::menu));
    shift_key(ENAGA_KEY_SELECT_LEFT);
    pump(2);
    CHECK_EQ(int(engine.transpose()), 1);
    CHECK_EQ(UiProbe::mode(app), int(Mode::menu));
    for (int i = 0; i < kMenuTranspose; i++) key(ENAGA_KEY_DOWN);   // SAVE .. FX GLIDE, TRANSPOSE
    CHECK(screen_has(app, "TRANSPOSE"));
    CHECK(screen_has(app, "SCALE"));
    key(ENAGA_KEY_RIGHT);
    pump(2);
    CHECK(engine.transpose_semitones());
    CHECK_EQ(int(engine.transpose()), 1);
    CHECK(std::strcmp(UiProbe::notice(app), "TRANSPOSE SEMITONES") == 0);
    CHECK(screen_has(app, "SEMI"));
    check_layout(app, "the FUNC menu on TRANSPOSE");
    shift_key(ENAGA_KEY_SELECT_RIGHT);
    pump(2);
    CHECK(std::strcmp(UiProbe::notice(app), "TRANSPOSE +2 B") == 0);   // A + 2 semitones
    shift_key(ENAGA_KEY_SELECT_LEFT);
    key(ENAGA_KEY_OK);                                       // OK flips it back
    pump(2);
    CHECK(!engine.transpose_semitones());
    CHECK(std::strcmp(UiProbe::notice(app), "TRANSPOSE IN SCALE") == 0);
    key(ENAGA_KEY_CLR);

    // Back to rest: the strip and PERFORM say nothing.
    shift_key(ENAGA_KEY_SELECT_LEFT);
    pump(1600);
    CHECK_EQ(int(engine.transpose()), 0);
    CHECK(!strip_has(app, "TR"));
    post_cmd(Cmd::set_root, 0);
    pump(2);
}

// Both screen keys pressed together go straight to rest, with no step sounding first (review L3,
// 2026-11-28): a press waits kTransposeChordMs for the other key before it moves anything. Held
// past the wait it is a step without being let go; a second key after that still resets.
TEST(ui_both_screen_keys_together_reach_rest_without_a_step_first) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    key(ENAGA_KEY_F4);                                       // GRID
    app.on_key(ENAGA_KEY_F1, true);
    key(ENAGA_KEY_SELECT_RIGHT);
    key(ENAGA_KEY_SELECT_RIGHT);
    pump(2);
    CHECK_EQ(int(engine.transpose()), 2);

    // SEL< down, 20 ms of blocks, SEL> down: rest, and +1 was never posted.
    app.on_key(ENAGA_KEY_SELECT_LEFT, true);
    bool stepped = false;
    for (int i = 0; i < 20; i++) {
        pump(1);
        if (engine.transpose() == 1) stepped = true;
    }
    CHECK(!stepped);
    app.on_key(ENAGA_KEY_SELECT_RIGHT, true);
    pump(2);
    CHECK_EQ(int(engine.transpose()), 0);
    CHECK(std::strcmp(UiProbe::notice(app), "TRANSPOSE 0") == 0);
    app.on_key(ENAGA_KEY_SELECT_RIGHT, false);
    app.on_key(ENAGA_KEY_SELECT_LEFT, false);
    pump(60);
    CHECK_EQ(int(engine.transpose()), 0);                    // the releases add nothing

    // Held past the wait: a step while still down, and the release adds nothing.
    app.on_key(ENAGA_KEY_SELECT_RIGHT, true);
    pump(int(Strata::kTransposeChordMs) + 4);
    CHECK_EQ(int(engine.transpose()), 1);
    CHECK(std::strcmp(UiProbe::notice(app), "TRANSPOSE +1 IN KEY") == 0);
    // The other key now, late: still rest.
    app.on_key(ENAGA_KEY_SELECT_LEFT, true);
    pump(2);
    CHECK_EQ(int(engine.transpose()), 0);
    app.on_key(ENAGA_KEY_SELECT_LEFT, false);
    app.on_key(ENAGA_KEY_SELECT_RIGHT, false);
    app.on_key(ENAGA_KEY_F1, false);
    pump(60);
    CHECK_EQ(int(engine.transpose()), 0);
}

// TRANSPOSE is in a LOCK: a jump puts it back and the next press goes on from there.
TEST(ui_a_lock_jump_puts_transpose_back_and_the_keys_follow) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    shift_key(ENAGA_KEY_F7);
    for (int i = 0; i < 5; i++) shift_key(ENAGA_KEY_SELECT_RIGHT);   // +5
    pump(2);
    func_mutate_hold(app);                                    // store
    pump(2);
    for (int i = 0; i < 7; i++) shift_key(ENAGA_KEY_SELECT_LEFT);    // -2
    pump(2);
    CHECK_EQ(int(engine.transpose()), -2);
    func_mutate_tap(app);                                     // jump
    pump(4);
    CHECK_EQ(int(engine.transpose()), 5);
    shift_key(ENAGA_KEY_SELECT_RIGHT);                        // on from the lock's +5
    pump(2);
    CHECK_EQ(int(engine.transpose()), 6);
    func_mutate_tap(app);                                     // swap back
    pump(4);
    CHECK_EQ(int(engine.transpose()), -2);
    shift_key(ENAGA_KEY_SELECT_RIGHT);
    pump(2);
    CHECK_EQ(int(engine.transpose()), -1);
}

// The live moves and VariSpeed belong to the set being played, not to the project: a NEW or an
// OPEN starts at rest, engine and knobs both, as the LOCKs are cleared. Left as they were, ENERGY
// at -64 opened a project nearly silent and VariSpeed +12.0 an octave up.
TEST(ui_a_project_load_puts_the_moves_and_varispeed_back_to_rest) {
    Strata &app = fresh();
    Engine &engine = app_engine();
    FakeHost &host = FakeHost::the();
    shift_key(ENAGA_KEY_F7);
    CHECK_EQ(UiProbe::mode(app), int(Mode::perform));
    app.on_key(ENAGA_KEY_F1, true);
    app.on_encoder(0, -5);                                    // REL ALL
    app.on_encoder(1, +4);                                    // LEN ALL
    app.on_encoder(2, +50);                                   // VariSpeed +5.0
    app.on_encoder(3, +2);                                    // LIVE RND on
    app.on_encoder(4, -10);                                   // ENERGY -20
    app.on_key(ENAGA_KEY_F1, false);
    for (int i = 0; i < 3; i++) shift_key(ENAGA_KEY_SELECT_RIGHT);   // TRANSPOSE +3
    pump(2);
    CHECK(engine.rel_all() != 0);
    CHECK(engine.len_all() != 0);
    CHECK_EQ(int(engine.energy()), -20);
    CHECK(engine.live_rnd_unit() != kLiveRndOff);
    CHECK_EQ(int(engine.transpose()), 3);
    CHECK_EQ(int(engine.varispeed()), 50);
    CHECK(UiProbe::vari(app) == 50);

    UiProbe::storage(app).request_new();
    CHECK(pump_until_idle());
    pump(4);

    CHECK_EQ(int(engine.rel_all()), 0);
    CHECK_EQ(int(engine.len_all()), 0);
    CHECK_EQ(int(engine.energy()), 0);
    CHECK_EQ(int(engine.live_rnd_unit()), int(kLiveRndOff));
    CHECK_EQ(int(engine.live_rnd_armed()), int(kLiveRndAllTracks));
    CHECK_EQ(int(engine.transpose()), 0);
    CHECK_EQ(int(engine.varispeed()), 0);
    CHECK_EQ(UiProbe::rel_all_knob(app), 0);
    CHECK_EQ(UiProbe::len_all_knob(app), 0);
    CHECK_EQ(int(UiProbe::energy(app)), 0);
    CHECK_EQ(UiProbe::rnd_unit(app), int(kLiveRndOff));
    CHECK_EQ(UiProbe::transpose_keys(app), 0);
    CHECK_EQ(UiProbe::vari(app), 0);
    // The clock is the new project's own tempo, VariSpeed's ratio gone.
    CHECK_NEAR(host.tempo(), float(engine.project().settings.tempo_centi_bpm) * 0.01f, 0.01);

    // And the next turn starts from rest, not from where the last project left the knob.
    CHECK_EQ(UiProbe::mode(app), int(Mode::perform));
    app.on_key(ENAGA_KEY_F1, true);
    app.on_encoder(4, +1);
    app.on_key(ENAGA_KEY_F1, false);
    pump(2);
    CHECK_EQ(int(engine.energy()), 2);
    shift_key(ENAGA_KEY_SELECT_LEFT);
    pump(2);
    CHECK_EQ(int(engine.transpose()), -1);
    UiProbe::moves_to_rest(app);
    pump(2);
}

// FEEL on the PATTERN page: D turns it from anywhere on the page, the row is the field after
// SWG, and UP / DOWN walk it there.
TEST(ui_the_pattern_page_sets_feel_on_d_and_on_its_row) {
    Strata &app = fresh();
    const Pattern &pattern = app_engine().pattern();
    key(ENAGA_KEY_F3);
    // PROJECT's page survives fresh(), so walk to PATTERN by name rather than counting presses.
    for (int i = 0; i < 8 && UiProbe::project_page(app) != 2; i++) {
        key(UiProbe::project_page(app) < 2 ? ENAGA_KEY_SELECT_RIGHT : ENAGA_KEY_SELECT_LEFT);
    }
    CHECK_EQ(UiProbe::project_page(app), 2);
    for (int i = 0; i < 12; i++) key(ENAGA_KEY_LEFT);  // the field cursor survives too
    CHECK(screen_has(app, "FEEL OFF"));

    app.on_encoder(3, +3);
    pump(2);
    CHECK_EQ(int(pattern.feel), 3);
    CHECK_EQ(UiProbe::pattern_field(app), 2);
    CHECK(screen_has(app, ">FEEL DRIFT 3"));
    check_layout(app, "PATTERN, FEEL DRIFT 3");

    key(ENAGA_KEY_UP);
    pump(2);
    CHECK_EQ(int(pattern.feel), 4);
    app.on_encoder(3, +5);
    pump(2);
    CHECK_EQ(int(pattern.feel), 9);
    CHECK(screen_has(app, "FEEL WAVE 3"));
    check_layout(app, "PATTERN, FEEL WAVE 3");

    // LEFT from FEEL is SWG, RIGHT is the first track's swing.
    key(ENAGA_KEY_LEFT);
    CHECK_EQ(UiProbe::pattern_field(app), 1);
    key(ENAGA_KEY_RIGHT);
    key(ENAGA_KEY_RIGHT);
    CHECK_EQ(UiProbe::pattern_field(app), 3);

    app.on_encoder(3, -20);
    pump(2);
    CHECK_EQ(int(pattern.feel), 0);
}

// --- hold STEP + THROW: the delay-send lock (D6's last pad) ---------------------------------

TEST(ui_hold_step_and_throw_locks_the_send_full_then_off) {
    // STEP first edits: with STEP 3 held, THROW writes a lock of the delay send at full on that
    // step instead of throwing; again takes it off. FUNC makes it the reverb send. The STEP's
    // release toggles nothing, and no throw is ever performed.
    Strata &app = fresh();
    const uint8_t delay = uint8_t(page_first(Page::fx) + 2);
    const uint8_t reverb = uint8_t(page_first(Page::fx) + 3);
    const bool had = trig_at(0, 2);
    uint8_t value = 0;

    step_down(2);
    app.on_pad_press(11, 100);
    pump(2);
    CHECK_EQ(app_engine().throwing(), 0);                  // not thrown
    CHECK(pattern_get_lock(app_engine().pattern(), 0, 2, delay, value));
    CHECK_EQ(int(value), 127);
    CHECK_EQ(UiProbe::notice(app), "STEP 3 DLY FULL");
    app.on_pad_release(11);
    pump(2);
    CHECK_EQ(app_engine().throwing(), 0);

    app.on_pad_press(11, 100);                             // again: off
    app.on_pad_release(11);
    pump(2);
    CHECK(!pattern_get_lock(app_engine().pattern(), 0, 2, delay, value));
    CHECK_EQ(UiProbe::notice(app), "STEP 3 DLY OFF");

    app.on_key(ENAGA_KEY_F1, true);                        // FUNC: the reverb send
    app.on_pad_press(11, 100);
    app.on_pad_release(11);
    app.on_key(ENAGA_KEY_F1, false);
    pump(2);
    CHECK(pattern_get_lock(app_engine().pattern(), 0, 2, reverb, value));
    CHECK_EQ(int(value), 127);
    CHECK(!pattern_get_lock(app_engine().pattern(), 0, 2, delay, value));
    CHECK_EQ(UiProbe::notice(app), "STEP 3 REV FULL");
    CHECK_EQ(app_engine().throwing(), 0);

    step_up(2);
    pump(2);
    CHECK_EQ(trig_at(0, 2), had);                          // the hold was used: no toggle
    CHECK_EQ(UiProbe::held_step(app), -1);

    // A lock at another level (turned on the FX page) goes to full first, not off.
    {
        Command command;                                   // to the app's engine, not the rig's
        command.cmd = Cmd::lock_delta;
        command.track = 0;
        command.step = 5;
        command.a = delay;
        command.b = 40;
        app_engine().commands().post(command);
    }
    pump(2);
    CHECK(pattern_get_lock(app_engine().pattern(), 0, 5, delay, value));
    CHECK(value < 127u);
    step_down(5);
    app.on_pad_press(11, 100);
    app.on_pad_release(11);
    pump(2);
    CHECK(pattern_get_lock(app_engine().pattern(), 0, 5, delay, value));
    CHECK_EQ(int(value), 127);
    step_up(5);
    pump(2);

    // It is an edit: FUNC + CLR takes it back to where it was.
    shift_key(ENAGA_KEY_CLR);
    pump(2);
    CHECK(pattern_get_lock(app_engine().pattern(), 0, 5, delay, value));
    CHECK(value < 127u);

    // Pad first still performs: THROW alone is the held throw.
    app.on_pad_press(11, 100);
    pump(2);
    CHECK_EQ(app_engine().throwing(), 1);
    app.on_pad_release(11);
    pump(2);
    CHECK_EQ(app_engine().throwing(), 0);
}

// --- bounce to track: a take to the file, then one OK puts it on a track ---------------------

namespace {

// RESAMPLE from kTakeSources[source], one bar armed TO FILE and played until it is on the card.
bool take_to_file(Strata &app, int source) {
    FakeHost &host = FakeHost::the();
    shift_key(ENAGA_KEY_F2);
    CHECK_EQ(UiProbe::mode(app), int(Mode::resample));
    UiProbe::set_take_source(app, source);
    while (UiProbe::resample_track(app) != -1) {
        app.on_key(ENAGA_KEY_SELECT_LEFT, true);
        app.on_key(ENAGA_KEY_SELECT_LEFT, false);
    }
    const uint32_t before = app_storage().file_takes();
    host.set_running(true);
    key(ENAGA_KEY_OK);
    pump();
    host.deliver_tick(384, 0);
    for (int i = 0; i < 8000 && app_storage().file_takes() == before; i++) {
        if (i % 8 == 0) host.deliver_tick(uint32_t(384 + i), 0);
        pump();
    }
    pump(2);
    host.set_running(false);
    return app_storage().file_takes() != before;
}

constexpr int kSourceMaster = 0;
constexpr int kSourceTrack2 = 7;   // kTakeSources: MASTER, five inputs, then TRK 1..8

bool same_text(const char *a, const char *b) {
    for (int i = 0;; i++) {
        if (a[i] != b[i]) return false;
        if (a[i] == 0) return true;
    }
}

}  // namespace

TEST(ui_a_take_to_file_is_offered_to_a_track_and_one_ok_puts_it_there) {
    Strata &app = fresh();
    CHECK(same_text(kTakeSources[kSourceTrack2].name, "TRK 2"));
    key(ENAGA_KEY_STEP1);
    pump(2);
    post_track(Cmd::set_machine, 2, uint8_t(MachineId::grain));   // track 3 plays files
    pump(4);
    CHECK_EQ(UiProbe::take_offer(app), -1);

    CHECK(take_to_file(app, kSourceMaster));
    // Track 1 is selected and plays no file, so the offer is track 3, the one that does.
    CHECK_EQ(UiProbe::take_offer(app), 2);
    CHECK_EQ(app_engine().project().kit.tracks[2].sample[0], '\0');

    key(ENAGA_KEY_OK);                                     // one OK
    CHECK_EQ(UiProbe::take_offer(app), -1);
    CHECK_EQ(UiProbe::notice(app), "T3 GRN: TAKE ON");
    CHECK(same_text(app_engine().project().kit.tracks[2].sample, app_storage().last_take_path()));
    pump_until_idle();
    CHECK(app_storage().last_error() == nullptr);
    CHECK_EQ(int(app_engine().status().resample_state.load(std::memory_order_relaxed)), 0);

    // And the next OK arms a new take, as before.
    key(ENAGA_KEY_OK);
    pump();
    CHECK_EQ(int(app_engine().status().resample_state.load(std::memory_order_relaxed)), 1);
    key(ENAGA_KEY_CLR);
    pump();
    key(ENAGA_KEY_F4);
    pump(2);
}

// Review 2026-11-30, proposal 6: on a SAMPLE track the one OK also opens PREP on the take, to
// trim its silence; CLR walks back out to GRID.
// Review 2026-11-30, proposal 6: FREE records from the OK, with the transport stopped, until
// the next OK, and the take is offered as any other.
TEST(ui_a_free_take_records_from_ok_to_ok_with_the_transport_stopped) {
    Strata &app = fresh();
    shift_key(ENAGA_KEY_F2);
    CHECK_EQ(UiProbe::mode(app), int(Mode::resample));
    while (UiProbe::take_bars_index(app) != kTakeBarChoices) app.on_encoder(0, 1);
    while (UiProbe::resample_track(app) != -1) {
        app.on_key(ENAGA_KEY_SELECT_LEFT, true);
        app.on_key(ENAGA_KEY_SELECT_LEFT, false);
    }
    const uint32_t before = app_storage().file_takes();
    key(ENAGA_KEY_OK);
    pump(4);
    CHECK_EQ(UiProbe::notice(app), "RECORDING: OK STOPS");
    CHECK_EQ(int(app_engine().status().resample_state.load(std::memory_order_relaxed)), 2);
    for (int i = 0; i < 40; i++) pump();
    CHECK(screen_has(app, "REC 0.0S"));
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "TAKE STOPPED");
    for (int i = 0; i < 8000 && app_storage().file_takes() == before; i++) pump();
    CHECK(app_storage().file_takes() != before);
    pump(2);
    key(ENAGA_KEY_CLR);                                  // the offer kept as a file
    key(ENAGA_KEY_F4);
    pump(2);
}

TEST(ui_a_take_put_on_a_sample_track_opens_prep_on_it) {
    Strata &app = fresh();
    key(ENAGA_KEY_STEP1);
    pump(2);
    post_track(Cmd::set_machine, 2, uint8_t(MachineId::sample));
    pump(4);
    CHECK(take_to_file(app, kSourceMaster));
    CHECK_EQ(UiProbe::take_offer(app), 2);
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK(UiProbe::prep_view(app));
    CHECK_EQ(UiProbe::notice(app), "PREP T3 Z1");
    CHECK_EQ(UiProbe::mode(app), int(Mode::grid));
    CHECK(same_text(app_engine().project().kit.tracks[2].zones[0].path,
                    app_storage().last_take_path()));
    pump_until_idle();
    key(ENAGA_KEY_CLR);
    CHECK(!UiProbe::prep_view(app));
    key(ENAGA_KEY_CLR);
    CHECK(!UiProbe::track_menu(app));
}

TEST(ui_the_take_offer_walks_refuses_a_synth_and_clr_keeps_the_file) {
    Strata &app = fresh();
    key(ENAGA_KEY_STEP1);
    pump(2);
    post_track(Cmd::set_machine, 1, uint8_t(MachineId::sample));  // track 2: SAMPLE
    pump(4);

    // A bounce of track 2 offers another file track before its own: the test kit's track 8.
    CHECK(app_engine().machine_id(7) == uint8_t(MachineId::sample) ||
          app_engine().machine_id(7) == uint8_t(MachineId::grain));
    CHECK(take_to_file(app, kSourceTrack2));
    CHECK_EQ(UiProbe::take_offer(app), 7);

    // The selection keys walk it, round the eight; a track that plays no file is refused and
    // stays offered.
    app.on_key(ENAGA_KEY_SELECT_RIGHT, true);
    app.on_key(ENAGA_KEY_SELECT_RIGHT, false);
    CHECK_EQ(UiProbe::take_offer(app), 0);
    CHECK_EQ(UiProbe::resample_track(app), -1);            // the TO setting is untouched
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "T1 NOT SAMPLE/GRAIN");
    CHECK_EQ(UiProbe::take_offer(app), 0);
    CHECK_EQ(app_engine().project().kit.tracks[0].sample[0], '\0');
    for (int i = 0; i < 8; i++) {                          // round the eight, back to track 1
        app.on_key(ENAGA_KEY_SELECT_LEFT, true);
        app.on_key(ENAGA_KEY_SELECT_LEFT, false);
    }
    CHECK_EQ(UiProbe::take_offer(app), 0);

    // CLR keeps it a file: nothing armed, nothing cancelled, nothing loaded.
    key(ENAGA_KEY_CLR);
    pump();
    CHECK_EQ(UiProbe::take_offer(app), -1);
    CHECK_EQ(UiProbe::notice(app), "TAKE STAYS A FILE");
    CHECK_EQ(app_engine().project().kit.tracks[1].sample[0], '\0');
    CHECK_EQ(int(app_engine().status().resample_state.load(std::memory_order_relaxed)), 0);

    // A take put on a track before it is taken (TO TRK) is not offered again afterwards.
    // And a card pulled with a take on offer takes the offer with it.
    CHECK(take_to_file(app, kSourceMaster));
    CHECK(UiProbe::take_offer(app) >= 0);
    app.on_card(false);
    CHECK_EQ(UiProbe::take_offer(app), -1);
    app.on_card(true);
    key(ENAGA_KEY_F4);
    pump(2);
}

TEST(ui_layout_resample_with_a_take_on_offer) {
    Strata &app = fresh();
    post_track(Cmd::set_machine, 2, uint8_t(MachineId::sample));
    pump(4);
    key(ENAGA_KEY_STEP1);
    pump(2);
    CHECK(take_to_file(app, kSourceMaster));
    CHECK_EQ(UiProbe::take_offer(app), 2);
    check_layout(app, "RESAMPLE, offer");
    for (int t = 0; t < kTracks; t++) {                    // every track, file or not
        app.on_key(ENAGA_KEY_SELECT_RIGHT, true);
        app.on_key(ENAGA_KEY_SELECT_RIGHT, false);
        check_layout(app, "RESAMPLE, offer");
    }
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
    pump(2);
}

// --- MOD slots: push DEP or DST on the LFO page, then turn a knob (app/ui_modslots.hpp) ------

namespace {

void to_edit_page(Strata &app, Page page) {
    for (int i = 0; i < kEditPages && UiProbe::param_page(app) != int(page); i++) {
        key(ENAGA_KEY_SELECT_RIGHT);
    }
}

bool notice_is(Strata &app, const char *text) {
    return UiProbe::notice(app) != nullptr && std::strcmp(UiProbe::notice(app), text) == 0;
}

void post_cmd_track_mod_off(int track) {
    for (int s = 0; s < kModSlots; s++) {
        Command command;
        command.cmd = Cmd::set_mod_slot;
        command.track = uint8_t(track);
        command.a = uint8_t(s);
        app_engine().commands().post(command);
    }
    pump(2);
}

}  // namespace

TEST(ui_mod_slot_is_learnt_by_pushing_dep_and_turning_a_knob) {
    Strata &app = fresh();
    const KitModSlot *const mod = app_engine().project().kit.tracks[0].mod;
    key(ENAGA_KEY_F8);                                     // EDIT, track 1
    to_edit_page(app, Page::lfo);
    CHECK(screen_has(app, "PUSH C D: MOD SLOTS"));         // nothing set: how to set one
    check_layout(app, "EDIT LFO, no slots");

    // DEP is the third knob: push C for slot 1. It starts on LFO; again walks the source.
    key(ENAGA_KEY_PUSH_C);
    CHECK(notice_is(app, "MOD1 LFO: TURN A KNOB"));
    key(ENAGA_KEY_PUSH_C);
    CHECK(notice_is(app, "MOD1 ENV: TURN A KNOB"));
    key(ENAGA_KEY_PUSH_C);
    CHECK(notice_is(app, "MOD1 VEL: TURN A KNOB"));

    // An LFO knob cannot be a slot's.
    app.on_encoder(0, +3);
    pump(2);
    CHECK(notice_is(app, "MOD: NOT LFO OR ARP"));
    app.on_encoder(0, -3);
    pump(2);

    // Over to SRC, and turn C by 20: the slot takes it, and the line says so as it goes.
    to_edit_page(app, Page::src);
    const int param = page_first(Page::src) + 2;
    const int start = int(app_engine().params(0).v[param]);
    const int turn = start > 63 ? -20 : +20;
    app.on_encoder(2, turn);
    pump(2);
    CHECK_EQ(int(app_engine().params(0).v[param]), start + turn);
    CHECK(screen_has(app, "MOD1 VEL>"));
    check_layout(app, "EDIT, learning a MOD slot");
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK(mod[0].on());
    CHECK_EQ(int(mod[0].source), int(kModSrcVel));
    CHECK_EQ(int(mod[0].dest), param);
    CHECK_EQ(int(mod[0].depth), turn);
    CHECK(!mod[1].on());
    // The knob is back where it was: the slot is the move.
    CHECK_EQ(int(app_engine().params(0).v[param]), start);
    CHECK(std::strncmp(UiProbe::notice(app), "M1 VEL>", 7) == 0);
    CHECK(app_storage().dirty());
    check_layout(app, "EDIT, a bar with a MOD slot's range");

    // The LFO page lists both slots now.
    to_edit_page(app, Page::lfo);
    CHECK(screen_has(app, "M1 VEL>"));
    CHECK(screen_has(app, "M2 OFF"));
    check_layout(app, "EDIT LFO, a slot set");

    // A push on a slot that is set starts from its source; with no knob turned, the end keeps
    // its knob and depth and takes the new source.
    key(ENAGA_KEY_PUSH_C);
    CHECK(notice_is(app, "MOD1 VEL: TURN A KNOB"));
    key(ENAGA_KEY_PUSH_C);
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(int(mod[0].source), int(kModSrcPrs));
    CHECK_EQ(int(mod[0].dest), param);
    CHECK_EQ(int(mod[0].depth), turn);

    // Slot 2 on DST's push; ended with no knob turned it stays off.
    key(ENAGA_KEY_PUSH_D);
    CHECK(notice_is(app, "MOD2 LFO: TURN A KNOB"));
    key(ENAGA_KEY_CLR);
    pump(2);
    CHECK(notice_is(app, "NO KNOB: M2 STAYS OFF"));
    CHECK(!mod[1].on());
    // The CLR straight after is the same "get me out", as after MACRO LEARN.
    key(ENAGA_KEY_CLR);
    CHECK(notice_is(app, "KNOBS EDIT AGAIN"));

    // Walking the source to OFF clears the slot: PRS, RND, OFF.
    key(ENAGA_KEY_PUSH_C);
    key(ENAGA_KEY_PUSH_C);
    key(ENAGA_KEY_PUSH_C);
    CHECK(notice_is(app, "MOD1 OFF: OK CLEARS"));
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK(!mod[0].on());
    CHECK(notice_is(app, "M1 OFF"));
    key(ENAGA_KEY_F4);
    pump(2);
}

TEST(ui_mod_slot_learn_ends_on_leaving_edit_and_opens_edit_from_grid) {
    Strata &app = fresh();
    const KitModSlot *const mod = app_engine().project().kit.tracks[0].mod;
    key(ENAGA_KEY_F8);
    to_edit_page(app, Page::lfo);
    key(ENAGA_KEY_F4);                                     // GRID, on the LFO page
    CHECK_EQ(UiProbe::mode(app), int(Mode::grid));
    CHECK_EQ(UiProbe::param_page(app), int(Page::lfo));
    key(ENAGA_KEY_PUSH_D);                                 // slot 2: EDIT opens
    CHECK_EQ(UiProbe::mode(app), int(Mode::edit));
    key(ENAGA_KEY_PUSH_D);                                 // ENV
    to_edit_page(app, Page::amp);
    const int param = page_first(Page::amp);
    const int start = int(app_engine().params(0).v[param]);
    app.on_encoder(0, start > 63 ? -9 : +9);
    pump(2);
    key(ENAGA_KEY_F4);                                     // leaving EDIT ends it, learnt
    pump(2);
    CHECK(mod[1].on());
    CHECK_EQ(int(mod[1].source), int(kModSrcEnv));
    CHECK_EQ(int(mod[1].dest), param);
    CHECK_EQ(int(mod[1].depth), start > 63 ? -9 : 9);
    CHECK_EQ(int(app_engine().params(0).v[param]), start);
    post_cmd_track_mod_off(0);
}

TEST(ui_mod_slot_prs_hears_the_tracks_pad_and_lets_go) {
    Strata &app = fresh();
    Command command;
    command.cmd = Cmd::set_mod_slot;
    command.track = 0;
    command.a = 0;
    command.b = kModSrcPrs;
    command.c = 2;
    command.d = 40;
    app_engine().commands().post(command);
    pump(2);
    app.on_pad_press(0, 100);
    pump();
    app.on_pad_pressure(0, 127);
    pump(2);
    CHECK_EQ(app_engine().mod_value(0, 0), 1.0f);
    CHECK_EQ(int(app_engine().sounding(0).v[2]), int(app_engine().params(0).v[2]) + 40 > 127
                                                       ? 127
                                                       : int(app_engine().params(0).v[2]) + 40);
    app.on_pad_release(0);
    pump(2);
    CHECK_EQ(app_engine().mod_value(0, 0), 0.0f);
    CHECK_EQ(int(app_engine().sounding(0).v[2]), int(app_engine().params(0).v[2]));
    // Another track's pad is its own: track 1's slot hears nothing of it.
    app.on_pad_press(2, 100);
    app.on_pad_pressure(2, 90);
    pump(2);
    CHECK_EQ(app_engine().mod_value(0, 0), 0.0f);
    app.on_pad_release(2);
    pump(2);
    post_cmd_track_mod_off(0);
}

// Off unless STRATA_DRAW_BENCH is set: how long draw() takes on a few EDIT screens on the host, to
// find what is heavy before measuring on the emulator.
TEST(ui_draw_bench) {
    if (std::getenv("STRATA_DRAW_BENCH") == nullptr) return;
    Strata &app = fresh();
    enaga::Canvas canvas(g_pixels);
    const auto bench = [&](const char *name) {
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 2000; i++) app.draw(canvas);
        const auto t1 = std::chrono::steady_clock::now();
        std::printf("  %-12s %.1f us a draw\n", name,
                    std::chrono::duration<double, std::micro>(t1 - t0).count() / 2000.0);
    };
    key(ENAGA_KEY_F8);
    edit_page_to(Page::src);
    bench("kick SRC");
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::wave_mono));
    pump(4);
    for (int i = 0; i < 4000 && !app_engine().waves().resident(0); i++) { app.update(uint32_t(i)); pump(); }
    bench("wave SRC");
    key(ENAGA_KEY_F4);
    bench("grid");
    post_track(Cmd::set_machine, 0, 0);
    pump(4);
}

// --- the arp's kit settings and ARPS (core/arp.hpp, core/arppresets.hpp) ------------------------

TEST(ui_arp_page_pushes_walk_var_rhythm_accent_and_ratchet) {
    Strata &app = fresh();
    const KitTrack &kit = app_engine().project().kit.tracks[0];
    key(ENAGA_KEY_F8);                                // EDIT, track 1
    goto_edit_page(app, Page::arp);
    post_cmd_track_param(0, uint8_t(kArpFirst + 0), 32);      // UP: the info line shows them
    pump(2);
    CHECK(screen_has(app, "PUSH: VAR RHY ACC RTC"));

    // MOD's knob is VAR, RAT's RHYTHM, OCT's ACCENT, GAT's RATCHET: each one step on.
    key(ENAGA_KEY_PUSH_A);
    pump(2);
    CHECK_EQ(int(kit.arp.var), 1);
    CHECK(std::strcmp(UiProbe::notice(app), "ARP VAR CONV") == 0);
    CHECK(app_storage().dirty());
    key(ENAGA_KEY_PUSH_B);
    key(ENAGA_KEY_PUSH_C);
    key(ENAGA_KEY_PUSH_D);
    pump(2);
    CHECK_EQ(int(kit.arp.rhythm), 1);
    CHECK_EQ(int(kit.arp.accent), 1);
    CHECK_EQ(int(kit.arp.ratchet), 1);
    CHECK(std::strcmp(UiProbe::notice(app), "ARP RTC 2:4") == 0);
    CHECK(screen_has(app, "VAR CONV"));
    check_layout(app, "EDIT ARP, all four set");

    // Round each table and back to OFF, the screen in bounds at every value.
    const int pushes[kArpExtFields] = {ENAGA_KEY_PUSH_A, ENAGA_KEY_PUSH_B, ENAGA_KEY_PUSH_C,
                                       ENAGA_KEY_PUSH_D};
    for (int f = 0; f < kArpExtFields; f++) {
        for (int v = 1; v < arp_ext_count(f); v++) {
            key(pushes[f]);
            pump(2);
            check_layout(app, arp_ext_label(f));
        }
        CHECK_EQ(int(arp_ext_get(kit.arp, f)), 0);
    }

    // The pushes are the ARP page's: on the LFO page push B is still TRIG.
    goto_edit_page(app, Page::lfo);
    key(ENAGA_KEY_PUSH_B);
    pump(2);
    CHECK_EQ(int(kit.arp.rhythm), 0);
    CHECK_EQ(int(kit.lfo_trig), int(kLfoTrigRetrig));
    post_track(Cmd::set_lfo_trig, 0, kLfoTrigFree);
    post_cmd_track_param(0, uint8_t(kArpFirst + 0), 0);
    pump(2);
    goto_edit_page(app, Page::src);
    key(ENAGA_KEY_F4);
}

TEST(ui_arps_ok_on_the_arp_page_loads_an_arp_and_as_was_puts_it_back) {
    Strata &app = fresh();
    key(ENAGA_KEY_F8);
    goto_edit_page(app, Page::arp);
    post_cmd_track_param(0, uint8_t(kArpFirst + 0), 53);      // the track's own: DN
    pump(2);
    const TrackParams before = app_engine().params(0);
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(UiProbe::mode(app), int(Mode::sounds));
    CHECK(screen_has(app, "ARPS"));
    CHECK(screen_has(app, "INTO T1 ARP ONLY"));
    check_layout(app, "ARPS");

    // Every arp in turn: loaded into track 1's ARP bytes and settings, marked NOW, the sound
    // left alone.
    for (int row = 1; row <= arp_preset_count(); row++) {
        sounds_cursor_to(row);
        key(ENAGA_KEY_OK);
        pump(2);
        CHECK(arp_preset_matches(row - 1, &app_engine().params(0).v[kArpFirst],
                                 app_engine().project().kit.tracks[0].arp));
        for (int p = 0; p < kArpFirst; p++) CHECK_EQ(int(app_engine().params(0).v[p]), int(before.v[p]));
        CHECK(screen_has(app, "NOW"));
        check_layout(app, arp_preset(row - 1)->name);
    }
    CHECK(app_storage().dirty());

    // AS WAS: the track's own arp back, settings and all.
    sounds_cursor_to(0);
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK(same_params(app_engine().params(0), before));
    for (int f = 0; f < kArpExtFields; f++) CHECK_EQ(int(arp_ext_get(app_engine().project().kit.tracks[0].arp, f)), 0);

    // CLR goes back to the ARP page; OK on a sound page still opens SOUNDS.
    key(ENAGA_KEY_CLR);
    CHECK_EQ(UiProbe::mode(app), int(Mode::edit));
    CHECK_EQ(UiProbe::param_page(app), int(Page::arp));
    goto_edit_page(app, Page::src);
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(UiProbe::mode(app), int(Mode::sounds));
    CHECK(!screen_has(app, "ARP ONLY"));
    key(ENAGA_KEY_CLR);
    post_cmd_track_param(0, uint8_t(kArpFirst + 0), 0);
    pump(2);
    key(ENAGA_KEY_F4);
}

// --- live recording on a chord track: what several notes on one step become -------------------
//
// A Step holds one note and a chord byte; the other notes played into it are locks 32-36
// (core/stepnotes.hpp). These pin what REC does when several notes land on one step of VA POLY
// (track 7): played as a chord, or over a step that already has notes, under REC MODE REPLACE
// and ADD. MIDI IN is the way in because channel 7 is track 7 whatever is selected; KEYS and the
// pads post the same `record_note`.

namespace {

constexpr int kPolyTrack = 6;
constexpr int kMonoTrack = 5;

// REC on and the transport running at `tick`, on a blank project.
Strata &polyrec_start(uint32_t tick) {
    Strata &app = fresh();
    CHECK_EQ(int(app_engine().machine_id(kPolyTrack)), int(MachineId::va_poly));
    FakeHost &host = FakeHost::the();
    host.set_running(true);
    host.set_position(tick);
    key(ENAGA_KEY_F2);
    CHECK(UiProbe::rec(app));
    pump(2);
    return app;
}

void polyrec_stop() {
    key(ENAGA_KEY_F2);
    FakeHost::the().set_running(false);
    if (app_engine().project().settings.rec_add) post_cmd(Cmd::set_rec_mode, 0, 0, 0);
    pump(2);
}

void polyrec_on(Strata &app, uint8_t note, uint8_t velocity, int track = kPolyTrack) {
    app.on_midi(midi(uint8_t(0x90 | track), note, velocity));
    pump(2);
}

void polyrec_off(Strata &app, uint8_t note, int track = kPolyTrack) {
    app.on_midi(midi(uint8_t(0x80 | track), note, 0));
    pump(2);
}

int polyrec_trigs(int track = kPolyTrack) {
    int count = 0;
    for (int s = 0; s < kStepsPerTrack; s++) count += trig_at(track, s) ? 1 : 0;
    return count;
}

int polyrec_only_step(int track = kPolyTrack) {
    int where = -1;
    for (int s = 0; s < kStepsPerTrack; s++) {
        if (trig_at(track, s)) where = s;
    }
    return where;
}

// The step's notes, root first and then the extras in the order they were added.
int polyrec_notes(int step, uint8_t *out, int track = kPolyTrack) {
    out[0] = step_of(track, step).note;
    return 1 + step_extra_notes(app_engine().pattern(), track, step, out + 1);
}

uint32_t polyrec_loop_ticks() {
    return uint32_t(app_engine().pattern().tracks[kPolyTrack].length) * 24u;
}

}  // namespace

TEST(polyrec_a_chord_played_onto_an_empty_step_records_every_note) {
    // C E G at the same moment: one step holding all three -- C its note, E and G its extras --
    // at the loudest velocity. The order played does not lose a note.
    Strata &app = polyrec_start(96);
    polyrec_on(app, 60, 80);
    polyrec_on(app, 64, 100);
    polyrec_on(app, 67, 90);
    CHECK_EQ(polyrec_trigs(), 1);
    const int at = polyrec_only_step();
    CHECK(at >= 0);
    uint8_t notes[kStepMaxNotes];
    CHECK_EQ(polyrec_notes(at, notes), 3);
    CHECK_EQ(int(notes[0]), 60);
    CHECK_EQ(int(notes[1]), 64);
    CHECK_EQ(int(notes[2]), 67);
    CHECK_EQ(int(step_of(kPolyTrack, at).velocity), 100);
    CHECK_EQ(int(step_of(kPolyTrack, at).chord), 0);
    CHECK_EQ(step_param_lock_count(app_engine().pattern(), kPolyTrack, at), 0);

    // The same note again in the same pass adds nothing.
    polyrec_on(app, 64, 50);
    CHECK_EQ(polyrec_notes(at, notes), 3);
    polyrec_off(app, 60);
    polyrec_off(app, 64);
    polyrec_off(app, 67);
    polyrec_stop();
}

TEST(polyrec_a_seventh_note_on_one_step_is_refused) {
    Strata &app = polyrec_start(96);
    const uint8_t chord[] = {48, 52, 55, 59, 62, 65, 69};
    for (uint8_t n : chord) polyrec_on(app, n, 100);
    const int at = polyrec_only_step();
    CHECK(at >= 0);
    uint8_t notes[kStepMaxNotes];
    CHECK_EQ(polyrec_notes(at, notes), kStepMaxNotes);
    CHECK(!step_has_note(app_engine().pattern(), kPolyTrack, at, 69));
    for (uint8_t n : chord) polyrec_off(app, n);
    polyrec_stop();
}

TEST(polyrec_replace_a_note_over_a_chord_step_becomes_that_one_note) {
    // The step holds A MIN7 (note 57, chord MIN7) with an extra and a parameter lock. One D
    // recorded over it under REPLACE: the step is D alone, its chord type and extra gone, and
    // its parameter lock kept -- a hit replaces the notes, not the step's sound.
    fresh();
    Project &incoming = app_engine().project_for_load();
    Step &s = incoming.live().tracks[kPolyTrack].steps[4];
    s.flags = kStepTrig;
    s.note = 57;
    s.chord = chord_pack(ChordType::min7, 0);
    CHECK(step_add_note(incoming.live(), kPolyTrack, 4, 76) == NoteAdd::added);
    CHECK(pattern_set_lock(incoming.live(), kPolyTrack, 4, 3, 99));
    pump(2);

    Strata &app = the_app();
    FakeHost &host = FakeHost::the();
    host.set_running(true);
    host.set_position(96);                       // step 4
    key(ENAGA_KEY_F2);
    pump(2);
    polyrec_on(app, 62, 100);
    CHECK_EQ(polyrec_trigs(), 1);
    CHECK(trig_at(kPolyTrack, 4));
    uint8_t notes[kStepMaxNotes];
    CHECK_EQ(polyrec_notes(4, notes), 1);
    CHECK_EQ(int(notes[0]), 62);
    CHECK_EQ(int(step_of(kPolyTrack, 4).chord), 0);
    uint8_t value = 0;
    CHECK(pattern_get_lock(app_engine().pattern(), kPolyTrack, 4, 3, value));
    CHECK_EQ(int(value), 99);
    polyrec_off(app, 62);
    polyrec_stop();
}

TEST(polyrec_replace_a_later_pass_takes_the_step_over_whatever_its_pitch) {
    // REPLACE: the first note of a new pass on a step clears what the last pass left, and the
    // notes played with it in that pass join it.
    Strata &app = polyrec_start(96);
    polyrec_on(app, 60, 100);
    polyrec_on(app, 64, 100);
    polyrec_off(app, 60);
    polyrec_off(app, 64);
    const int at = polyrec_only_step();
    CHECK(at >= 0);

    FakeHost::the().set_position(96 + polyrec_loop_ticks());   // the next pass, same step
    pump(2);
    polyrec_on(app, 65, 70);
    polyrec_on(app, 69, 60);
    polyrec_off(app, 65);
    polyrec_off(app, 69);
    CHECK_EQ(polyrec_trigs(), 1);
    uint8_t notes[kStepMaxNotes];
    CHECK_EQ(polyrec_notes(at, notes), 2);
    CHECK_EQ(int(notes[0]), 65);
    CHECK_EQ(int(notes[1]), 69);
    CHECK_EQ(int(step_of(kPolyTrack, at).velocity), 70);

    // The same pitch again in the same pass: still the two notes, at its new velocity.
    polyrec_on(app, 65, 40);
    polyrec_off(app, 65);
    CHECK_EQ(polyrec_notes(at, notes), 2);
    CHECK_EQ(int(step_of(kPolyTrack, at).velocity), 40);
    polyrec_stop();
}

TEST(polyrec_add_a_later_pass_adds_its_notes_to_the_step) {
    // ADD: nothing a pass played is taken away. C on the first pass, E on the second, G on the
    // third: one step, three notes, at the loudest velocity.
    Strata &app = polyrec_start(96);
    menu_toggle(kMenuRecMode);
    pump(2);
    CHECK(app_engine().project().settings.rec_add);
    polyrec_on(app, 60, 100);
    polyrec_off(app, 60);
    const int at = polyrec_only_step();
    CHECK(at >= 0);
    for (int pass = 1; pass <= 2; pass++) {
        FakeHost::the().set_position(96 + uint32_t(pass) * polyrec_loop_ticks());
        pump(2);
        const uint8_t note = pass == 1 ? 64 : 67;
        polyrec_on(app, note, 90);
        polyrec_off(app, note);
    }
    uint8_t notes[kStepMaxNotes];
    CHECK_EQ(polyrec_notes(at, notes), 3);
    CHECK_EQ(int(notes[0]), 60);
    CHECK_EQ(int(notes[1]), 64);
    CHECK_EQ(int(notes[2]), 67);
    CHECK_EQ(int(step_of(kPolyTrack, at).velocity), 100);

    // And back to REPLACE from the menu.
    menu_toggle(kMenuRecMode);
    pump(2);
    CHECK(!app_engine().project().settings.rec_add);
    polyrec_stop();
}

TEST(polyrec_the_last_key_up_of_a_chord_gives_it_its_length) {
    // C held four steps, E one: every note of the chord is the step's, so each key-up sets
    // LEN in turn and the last one up -- C's four steps -- is what the chord keeps.
    Strata &app = polyrec_start(96);
    FakeHost &host = FakeHost::the();
    polyrec_on(app, 60, 100);
    polyrec_on(app, 64, 100);
    const int at = polyrec_only_step();
    CHECK(at >= 0);
    host.set_position(96 + 24);
    polyrec_off(app, 64);
    CHECK_EQ(int(step_of(kPolyTrack, at).length), 8);    // one step
    host.set_position(96 + 4 * 24);
    polyrec_off(app, 60);
    CHECK_EQ(int(step_of(kPolyTrack, at).length), 12);   // four steps
    polyrec_stop();
}

TEST(polyrec_a_mono_track_keeps_one_note_a_step) {
    // VA MONO plays one note, so a chord played into it is what it always was: the last note.
    Strata &app = polyrec_start(96);
    CHECK_EQ(int(app_engine().machine_id(kMonoTrack)), int(MachineId::va_mono));
    polyrec_on(app, 48, 100, kMonoTrack);
    polyrec_on(app, 52, 100, kMonoTrack);
    const int at = polyrec_only_step(kMonoTrack);
    CHECK(at >= 0);
    uint8_t notes[kStepMaxNotes];
    CHECK_EQ(polyrec_notes(at, notes, kMonoTrack), 1);
    CHECK_EQ(int(notes[0]), 52);
    polyrec_off(app, 48, kMonoTrack);
    polyrec_off(app, 52, kMonoTrack);
    polyrec_stop();
}

TEST(polyrec_a_roll_joining_a_chord_step_makes_it_roll) {
    // A held NOTE RPT pad records a roll over LEN (#187). Onto a chord step that already plays,
    // under REC MODE ADD or as a later note of the same pass, the note joined and the roll was
    // dropped: the step kept its old ratchet. Joining now brings the roll too.
    fresh();
    {
        Project &incoming = app_engine().project_for_load();
        Step &s = incoming.live().tracks[kPolyTrack].steps[3];
        s.flags = kStepTrig;
        s.note = 60;
        s.ratchet = ratchet_pack(1, RatchetRamp::none);
    }
    pump(2);
    const uint8_t roll = ratchet_pack_span(2, RatchetRamp::none);     // ROLL/32
    Command command;
    command.cmd = Cmd::record_hit;
    command.track = uint8_t(kPolyTrack);
    command.step = 3;
    command.a = 64;
    command.b = 100;
    command.d = uint8_t(RecWrite::join);
    command.e = roll;
    app_engine().commands().post(command);
    pump(2);
    CHECK(step_has_note(app_engine().pattern(), kPolyTrack, 3, 60));
    CHECK(step_has_note(app_engine().pattern(), kPolyTrack, 3, 64));
    CHECK_EQ(int(step_of(kPolyTrack, 3).ratchet), int(roll));

    // A plain note joining (no roll) leaves the step's ratchet as it is.
    command.a = 67;
    command.e = 0;
    app_engine().commands().post(command);
    pump(2);
    CHECK(step_has_note(app_engine().pattern(), kPolyTrack, 3, 67));
    CHECK_EQ(int(step_of(kPolyTrack, 3).ratchet), int(roll));
}

TEST(polyrec_a_new_take_does_not_join_the_last_one) {
    // REC off and on again, transport restarted at the same place: the pass count starts again
    // at 0, so the step is replaced, not joined, by the new take's first note.
    Strata &app = polyrec_start(96);
    polyrec_on(app, 60, 100);
    polyrec_off(app, 60);
    const int at = polyrec_only_step();
    key(ENAGA_KEY_F2);                                   // REC off
    key(ENAGA_KEY_F2);                                   // and on: a new take
    pump(2);
    polyrec_on(app, 62, 100);
    polyrec_off(app, 62);
    uint8_t notes[kStepMaxNotes];
    CHECK_EQ(polyrec_notes(at, notes), 1);
    CHECK_EQ(int(notes[0]), 62);
    polyrec_stop();
}

TEST(polyrec_replace_after_a_pattern_switch_takes_the_new_patterns_step_over) {
    // The pass marks count passes from the pattern's start, and a switch starts the count again
    // at 0. A mark left by the last pattern then read as "this pass" on the new one, so under
    // REPLACE the first note played onto the new pattern's step 2 joined the chord it held
    // instead of taking the step over.
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    Engine &engine = app_engine();
    {
        Project &incoming = engine.project_for_load();
        Pattern &a02 = incoming.patterns[0][1];
        Step &s = a02.tracks[kPolyTrack].steps[1];
        s.flags = kStepTrig;
        s.note = 60;
        CHECK(step_add_note(a02, kPolyTrack, 1, 64) == NoteAdd::added);
        CHECK(step_add_note(a02, kPolyTrack, 1, 67) == NoteAdd::added);
    }
    pump(2);
    post_cmd(Cmd::set_master_length, 4);           // A01: a pass of 4 steps, 96 ticks
    pump(2);
    host.set_running(true);
    host.deliver_tick(0, 0);
    pump(2);

    host.deliver_tick(24, 0);                      // A01's step 2, its first pass
    pump(2);
    host.set_position(24);
    key(ENAGA_KEY_F2);                             // REC on
    pump(2);
    polyrec_on(app, 50, 100);
    polyrec_off(app, 50);
    CHECK(trig_at(kPolyTrack, 1));
    CHECK_EQ(int(step_of(kPolyTrack, 1).note), 50);

    post_cmd(Cmd::queue_pattern, 0, 1, uint8_t(QueueMode::end_of_pattern));
    pump(2);
    host.deliver_tick(96, 0);                      // the boundary: A02 from its step 1
    pump(2);
    CHECK_EQ(int(engine.status().live_slot.load()), 1);
    CHECK_EQ(int(engine.status().pattern_origin.load()), 96);

    host.set_position(96 + 24);                    // A02's step 2, ITS first pass
    pump(2);
    polyrec_on(app, 55, 100);
    polyrec_off(app, 55);
    uint8_t notes[kStepMaxNotes];
    CHECK_EQ(polyrec_notes(1, notes), 1);          // 55 alone, not C E G with 55 joined
    CHECK_EQ(int(notes[0]), 55);

    polyrec_stop();
    post_cmd(Cmd::restart);
    post_cmd(Cmd::stop, 1);
    pump(2);
}

TEST(polyrec_a_note_edit_moves_the_chord_and_the_step_shows_it) {
    // NOTE turned on a chord step moves every note by the same semitones, and the step page
    // counts the extras after the note rather than as locks.
    fresh();
    Project &incoming = app_engine().project_for_load();
    Step &s = incoming.live().tracks[kPolyTrack].steps[2];
    s.flags = kStepTrig;
    s.note = 60;
    step_add_note(incoming.live(), kPolyTrack, 2, 64);
    step_add_note(incoming.live(), kPolyTrack, 2, 67);
    pump(2);
    Command command;
    command.cmd = Cmd::step_field_delta;
    command.track = uint8_t(kPolyTrack);
    command.step = 2;
    command.a = uint8_t(StepField::note);
    command.b = uint8_t(int8_t(-2));
    app_engine().commands().post(command);
    pump(2);
    uint8_t notes[kStepMaxNotes];
    CHECK_EQ(polyrec_notes(2, notes), 3);
    CHECK_EQ(int(notes[0]), 58);
    CHECK_EQ(int(notes[1]), 62);
    CHECK_EQ(int(notes[2]), 65);
    CHECK_EQ(step_param_lock_count(app_engine().pattern(), kPolyTrack, 2), 0);
}

TEST(ui_hold_ok_in_grid_opens_the_track_menu_for_gen_and_evolve) {
    // app/ui_trackmenu.hpp: a tap on OK in GRID opens nothing, a hold opens GENERATE and
    // EVOLVE for the selected track, and leaving GRID closes it.
    Strata &app = fresh();
    key(ENAGA_KEY_F4);                                   // GRID, a kick on track 1
    pump(2);
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK(!screen_has(app, "GENERATE"));
    CHECK_EQ(UiProbe::notice(app), "HOLD OK: TRACK MENU");   // the tap says where it is
    app.on_key(ENAGA_KEY_OK, true);
    pump(600);
    app.on_key(ENAGA_KEY_OK, false);
    pump(2);
    CHECK(screen_has(app, ">GENERATE"));
    CHECK(screen_has(app, "OK: RUN"));

    const uint8_t depth = app_engine().status().undo_depth.load(std::memory_order_relaxed);
    const uint32_t taken = app_engine().gen_parts_taken();
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "GEN T1 KICK BOTH");    // the kick's own type
    pump(2);
    CHECK_EQ(int(app_engine().status().undo_depth.load(std::memory_order_relaxed)), depth + 1);
    // Written in the main context and taken whole by the audio side (core/genjob.hpp).
    CHECK_EQ(app_engine().gen_parts_taken(), taken + 1);

    for (int i = 0; i < 6; i++) key(ENAGA_KEY_DOWN);
    CHECK(screen_has(app, ">EVOLVE"));
    key(ENAGA_KEY_RIGHT);
    CHECK_EQ(UiProbe::notice(app), "EVOLVE T1 1 LOOP");
    pump(2);
    CHECK_EQ(int(app_engine().evolve_period(0)), 1);
    CHECK(screen_has(app, "1 LOOP"));

    for (int i = 0; i < 5; i++) key(ENAGA_KEY_DOWN);
    CHECK(screen_has(app, ">HOME"));
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "HOME: EVOLVE OFF");
    pump(2);
    CHECK_EQ(int(app_engine().evolve_period(0)), 0);

    // CLR closes it; a hold opens it again, and leaving GRID closes it too.
    key(ENAGA_KEY_CLR);
    pump(2);
    CHECK(!screen_has(app, "OK: RUN"));
    app.on_key(ENAGA_KEY_OK, true);
    pump(600);
    app.on_key(ENAGA_KEY_OK, false);
    pump(2);
    CHECK(screen_has(app, "OK: RUN"));
    key(ENAGA_KEY_F3);
    pump(2);
    key(ENAGA_KEY_F4);
    pump(2);
    CHECK(!screen_has(app, "OK: RUN"));
}

// GEN's TYPE (core/generate.hpp, Roland 2026-11-29): the track's own, offered from its machine
// until one is chosen, going round the six; LEAP reads FILL while the type is a drum's; GEN says
// which type it wrote; a machine switch offers the new machine's.
TEST(ui_the_track_menu_type_row_picks_the_gen_type_of_the_track) {
    Strata &app = fresh();
    const ProjectSettings &settings = app_engine().project().settings;
    track_menu_to(kTrackType);                           // track 1, a kick
    CHECK(screen_has(app, "KICK"));
    CHECK(screen_has(app, " FILL"));
    CHECK(!screen_has(app, " LEAP"));
    CHECK_EQ(int(settings.gen_type[0]), int(kGenTypeMachine));
    key(ENAGA_KEY_RIGHT);
    CHECK_EQ(UiProbe::notice(app), "TYPE T1 SNARE");
    pump(2);
    CHECK(app_engine().gen_type(0) == GenType::snare);
    CHECK_EQ(int(settings.gen_type[0]), 1 + int(GenType::snare));
    key(ENAGA_KEY_LEFT);
    pump(2);
    key(ENAGA_KEY_LEFT);                                 // round from KICK to POLY
    CHECK_EQ(UiProbe::notice(app), "TYPE T1 POLY");
    pump(2);
    CHECK(screen_has(app, "POLY"));
    CHECK(screen_has(app, " LEAP"));
    CHECK(!screen_has(app, " FILL"));
    key(ENAGA_KEY_OK);                                   // OK steps forward, round to KICK
    pump(2);
    CHECK(app_engine().gen_type(0) == GenType::kick);
    key(ENAGA_KEY_LEFT);
    pump(2);

    key(ENAGA_KEY_UP);                                   // GENERATE: a part of chords
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "GEN T1 POLY BOTH");
    pump(2);
    int chords = 0;
    const TrackPattern &t = app_engine().pattern().tracks[0];
    for (int i = 0; i < int(t.length); i++) {
        chords += (t.steps[i].flags & kStepTrig) != 0 && t.steps[i].chord != 0;
    }
    CHECK(chords > 0);

    // Another track keeps its own: track 2 still offers its machine's.
    CHECK(app_engine().gen_type(1) == gen_type_for_machine(app_engine().machine_id(1), 1));

    // A machine switch offers the new machine's type again.
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::hat));
    pump(2);
    CHECK_EQ(int(settings.gen_type[0]), int(kGenTypeMachine));
    CHECK(app_engine().gen_type(0) == GenType::hats);
    key(ENAGA_KEY_CLR);
}

// JAM REC (app/storage.hpp, "jam recording"): the FUNC menu's second row, one DOWN from SAVE. OK
// starts the jam and closes the menu, the row then counts the time, a dot in the top bar blinks
// on every screen, and OK again stops it; SAVED comes once the file is closed.
// The second review (2026-11-30), proposal 8: the FUNC menu in two parts, DO (actions, SAVE then
// GEN ALL) and SET (settings); the screen keys jump between them and the bottom lines say which.
TEST(ui_func_menu_has_do_and_set_parts_and_the_screen_keys_jump_between_them) {
    Strata &app = fresh();
    shift_key(ENAGA_KEY_F4);
    CHECK_EQ(UiProbe::menu_cursor(app), int(kMenuSave));
    pump();
    CHECK(screen_has(app, "DO   OK: RUN"));
    key(ENAGA_KEY_DOWN);
    CHECK_EQ(UiProbe::menu_cursor(app), int(kMenuGenAll));   // FUNC + HOME, DOWN, OK: GEN ALL
    key(ENAGA_KEY_SELECT_RIGHT);
    CHECK_EQ(UiProbe::menu_cursor(app), int(kMenuClick));
    CHECK_EQ(UiProbe::notice(app), "SET");
    pump();
    CHECK(screen_has(app, "SET  LEFT/RIGHT: CHANGE"));
    check_layout(app, "FUNC menu, SET");
    key(ENAGA_KEY_UP);
    CHECK_EQ(UiProbe::menu_cursor(app), int(kMenuDemo));     // the last of DO, above SET
    key(ENAGA_KEY_SELECT_LEFT);
    CHECK_EQ(UiProbe::menu_cursor(app), int(kMenuSave));
    CHECK_EQ(UiProbe::notice(app), "DO");
    key(ENAGA_KEY_UP);
    CHECK_EQ(UiProbe::menu_cursor(app), int(kMenuKeysLayout));   // round, to the last of SET
    key(ENAGA_KEY_CLR);
}

TEST(ui_jam_rec_starts_and_stops_from_the_menu_and_shows_it_is_running) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    key(ENAGA_KEY_F8);                                  // EDIT
    shift_key(ENAGA_KEY_F4);
    key(ENAGA_KEY_DOWN);                                // the third row, under GEN ALL
    key(ENAGA_KEY_DOWN);
    CHECK_EQ(UiProbe::menu_cursor(app), int(kMenuJam));
    CHECK(screen_has(app, "JAM REC"));
    CHECK(screen_has(app, "OFF"));
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::mode(app), int(Mode::edit));      // closed, back over EDIT
    CHECK(std::strncmp(UiProbe::notice(app), "JAM REC JAM ", 12) == 0);
    check_layout(app, "JAM REC started");
    CHECK(app_storage().jam_recording());
    pump(2);
    CHECK(app_engine().jam_attached());

    // The dot: lit for 600 ms of each second, dark for the rest. A whole second of the test's
    // clock (a millisecond a block), drawn after each block, whatever phase it starts in.
    enaga::Canvas canvas(g_pixels);
    int lit = 0;
    for (int i = 0; i < 1000; i++) {
        pump();
        app.draw(canvas);
        lit += pixel_at(76, 3) == 15 ? 1 : 0;
    }
    CHECK(lit >= 595 && lit <= 605);

    // The row counts: a second and a bit is 0:01.
    menu_to(kMenuJam);
    CHECK(screen_has(app, "0:01"));
    key(ENAGA_KEY_OK);                                  // stop
    CHECK_EQ(UiProbe::notice(app), "JAM STOPPING");
    CHECK(UiProbe::mode(app) == int(Mode::menu));
    bool saved = false;
    for (int i = 0; i < 20 && !saved; i++) {
        pump();
        saved = std::strncmp(UiProbe::notice(app), "SAVED JAM ", 10) == 0;
    }
    CHECK(saved);
    check_layout(app, "JAM REC saved");
    CHECK(!app_storage().jam_running());
    CHECK(screen_has(app, "OFF"));
    char path[64];
    std::snprintf(path, sizeof path, "/RECORD/%s", app_storage().jam_name());
    CHECK(host.file_bytes(path) > 44 + 1000 * 64 * 6);
    key(ENAGA_KEY_CLR);
    lit = 0;
    for (int i = 0; i < 1000; i += 50) {
        pump(50);
        app.draw(canvas);
        lit += pixel_at(76, 3) == 15 ? 1 : 0;
    }
    CHECK_EQ(lit, 0);                                   // no dot once it has stopped
    host.remove_file(path);
}

// ARR REC (core/arrrec.hpp): the FUNC menu's row under JAM REC. OK arms a take and closes the
// menu; PLAY starts it; each pass is written into the chain, marked for the next save, and
// counted in the strip and on the row; the REC key blinks; OK again ends it and says how many
// sections it wrote. ARR UNDO, a row under CHAIN END, swaps the chain from before back in.
TEST(ui_arr_rec_records_the_jam_into_the_chain_from_the_menu) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    key(ENAGA_KEY_F4);                                  // GRID
    save_and_clean();
    const int chain_before = chain_length(app_engine().project());
    const uint32_t pass = uint32_t(master_loop_ticks(app_engine().project().live()));

    shift_key(ENAGA_KEY_F4);
    key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_DOWN);                                // the fourth row, under JAM REC
    CHECK_EQ(UiProbe::menu_cursor(app), int(kMenuArr));
    CHECK(screen_has(app, "ARR REC"));
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(UiProbe::mode(app), int(Mode::grid));      // closed, the music back on the screen
    CHECK_EQ(UiProbe::notice(app), "ARR: PRESS PLAY");
    CHECK_EQ(int(app_engine().status().arr_on.load()), 1);
    check_layout(app, "ARR REC armed");
    char strip[64];
    CHECK(UiProbe::live_strip(app, strip));
    CHECK(std::strncmp(strip, "ARR", 3) == 0);

    // PLAY, then two passes of the pattern: one entry, X2, and the project needs a save.
    host.set_running(true);
    for (uint32_t t = 0; t <= 2 * pass; t += pass / 4) {
        host.deliver_tick(t, 0);
        pump();
    }
    CHECK_EQ(chain_length(app_engine().project()), 1);
    CHECK_EQ(int(app_engine().project().chain[0].repeats), 2);
    CHECK(app_storage().dirty());
    CHECK(UiProbe::live_strip(app, strip));
    CHECK(std::strncmp(strip, "ARR1", 4) == 0);

    // The REC key: dim red for 600 ms of each second while the take is on.
    int lit = 0;
    for (int i = 0; i < 1000; i++) {
        pump();
        lit += UiProbe::key_red(app, ENAGA_KEY_F2) == 4 ? 1 : 0;
    }
    CHECK(lit >= 595 && lit <= 605);

    // The row says it is on and how far it has got; OK there ends the take.
    menu_to(kMenuArr);
    CHECK(screen_has(app, "ON 1"));
    check_layout(app, "ARR REC row on");
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "ARR 1 SECTION");
    CHECK_EQ(int(app_engine().status().arr_on.load()), 0);
    CHECK(screen_has(app, "OFF"));
    pump(2);
    CHECK_EQ(int(UiProbe::key_red(app, ENAGA_KEY_F2)), 0);

    // ARR UNDO: the chain from before, and again the take.
    menu_to(kMenuArrUndo);
    CHECK(screen_has(app, "ARR UNDO"));
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "ARR UNDONE");
    CHECK_EQ(chain_length(app_engine().project()), chain_before);
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "ARR REDONE");
    CHECK_EQ(chain_length(app_engine().project()), 1);
    key(ENAGA_KEY_CLR);
    // Back to bar 1 for the next test: a tick 0 resyncs the bar count, then the stop.
    host.deliver_tick(0, 0);
    pump();
    host.set_running(false);
    pump(2);
}

// Track Launch under ARR REC: a pass with a borrowed lane is captured into a free slot, the toast
// names it, and its bank is marked for the next save although no command wrote it.
TEST(ui_arr_rec_names_the_slot_a_launched_lane_was_captured_into) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    key(ENAGA_KEY_F4);                                  // GRID
    // A part to borrow on track 3 of H16, in another bank than the one playing.
    Project &project = app_engine().project_for_load();
    const int live_bank = int(project.bank);
    pattern_init(project.patterns[7][15]);
    project.patterns[7][15].tracks[2].steps[0].flags = kStepTrig;
    save_and_clean();
    const uint32_t pass = uint32_t(master_loop_ticks(app_engine().project().live()));
    Command launch;
    launch.cmd = Cmd::launch;
    launch.a = 0x04;
    launch.b = lane_source(7, 15);
    launch.c = uint8_t(QueueMode::immediate);
    app_engine().commands().post(launch);
    pump(2);
    CHECK(lane_borrowed(app_engine().project(), 2));

    menu_to(kMenuArr);
    key(ENAGA_KEY_OK);
    pump(2);
    host.set_running(true);
    for (uint32_t t = 0; t <= pass; t += pass / 4) {
        host.deliver_tick(t, 0);
        pump();
    }
    pump(2);
    CHECK_EQ(chain_length(app_engine().project()), 1);
    const ChainEntry entry = app_engine().project().chain[0];
    CHECK_EQ(int(entry.bank), live_bank);
    CHECK(entry.slot != app_engine().project().slot);
    char expected[24] = "LAUNCH IN A00";
    expected[10] = char('A' + live_bank);
    expected[11] = char('0' + (entry.slot + 1) / 10);
    expected[12] = char('0' + (entry.slot + 1) % 10);
    CHECK(std::strcmp(UiProbe::notice(app), expected) == 0);
    check_layout(app, "ARR launch kept");
    CHECK(app_storage().bank_dirty(live_bank));
    CHECK(!app_storage().bank_dirty(7));

    menu_to(kMenuArr);
    key(ENAGA_KEY_OK);
    pump(2);
    key(ENAGA_KEY_CLR);
    post_cmd(Cmd::launch, 0x04, kLaneOwn, uint8_t(QueueMode::immediate));
    host.deliver_tick(0, 0);
    pump();
    host.set_running(false);
    pump(2);
}

// A take turned on and off again before a pass was kept costs nothing: the old chain is back,
// and there is nothing for ARR UNDO to swap.
TEST(ui_arr_rec_on_and_off_at_once_keeps_the_chain) {
    Strata &app = fresh();
    menu_to(kMenuArr);
    key(ENAGA_KEY_OK);
    pump(2);
    menu_to(kMenuArr);
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "ARR NOTHING KEPT");
    menu_to(kMenuArrUndo);
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "NO ARR TO UNDO");
    key(ENAGA_KEY_CLR);
}

// JAM REC on FUNC + REC twice (usability review, 2026-11-28): the first press is RESAMPLE, the
// second starts the jam and stays there, the screen counts it and names the key that stops it, the
// REC key blinks a dim red in time with the top bar's dot, and FUNC + REC again stops it.
TEST(ui_jam_rec_on_func_rec_twice_starts_and_stops_it_from_resample) {
    Strata &app = fresh();
    key(ENAGA_KEY_F4);                                  // GRID
    shift_key(ENAGA_KEY_F2);
    CHECK_EQ(UiProbe::mode(app), int(Mode::resample));
    CHECK(!app_storage().jam_running());               // the first press is RESAMPLE alone
    CHECK(screen_has(app, "JAM OFF"));
    shift_key(ENAGA_KEY_F2);
    CHECK(app_storage().jam_recording());
    CHECK_EQ(UiProbe::mode(app), int(Mode::resample));  // still on RESAMPLE
    CHECK(std::strncmp(UiProbe::notice(app), "JAM REC JAM ", 12) == 0);
    pump(1100);                                         // a second and a bit
    CHECK(screen_has(app, "FUNC+REC: STOP JAM"));
    CHECK(screen_has(app, "0:01"));
    check_layout(app, "JAM REC on RESAMPLE");

    // The REC key: dim red for 600 ms of each second, dark for the rest; REC itself stays off.
    int lit = 0;
    for (int i = 0; i < 1000; i++) {
        pump();
        lit += UiProbe::key_red(app, ENAGA_KEY_F2) == 4 ? 1 : 0;
    }
    CHECK(lit >= 595 && lit <= 605);
    CHECK(UiProbe::key_green(app, ENAGA_KEY_F2) > 0);   // and green: RESAMPLE

    shift_key(ENAGA_KEY_F2);                            // stop
    CHECK_EQ(UiProbe::notice(app), "JAM STOPPING");
    CHECK_EQ(UiProbe::mode(app), int(Mode::resample));
    bool saved = false;
    for (int i = 0; i < 20 && !saved; i++) {
        pump();
        saved = std::strncmp(UiProbe::notice(app), "SAVED JAM ", 10) == 0;
    }
    CHECK(saved);
    CHECK(!app_storage().jam_running());
    CHECK(screen_has(app, "JAM OFF"));
    pump(2);
    CHECK_EQ(int(UiProbe::key_red(app, ENAGA_KEY_F2)), 0);
    char path[64];
    std::snprintf(path, sizeof path, "/RECORD/%s", app_storage().jam_name());
    FakeHost::the().remove_file(path);
}

// MIXER's UP/DOWN (usability review, 2026-11-28): a group of pages at a time, to each group's
// first page and round the ends, said in a toast; LEFT/RIGHT still walk page by page.
TEST(ui_mixer_up_down_jump_between_the_groups_of_pages) {
    Strata &app = fresh();
    mixer_page(app, 0);
    static const char *const kDown[] = {"DCK 1-4", "WID 1-4", "DLY", "REV", "CHO 1-4", "IN", "RUMBLE", "MST", "TRK 1-4"};
    for (const char *name : kDown) {
        key(ENAGA_KEY_DOWN);
        CHECK_EQ(std::strcmp(kMixerPages[UiProbe::mixer_bank(app)].name, name), 0);
        CHECK_EQ(UiProbe::notice(app), name);
    }
    key(ENAGA_KEY_UP);                                  // round the top: the master's group
    CHECK_EQ(std::strcmp(kMixerPages[UiProbe::mixer_bank(app)].name, "MST"), 0);
    key(ENAGA_KEY_RIGHT);                               // EQ, a page on
    CHECK_EQ(UiProbe::mixer_bank(app), kMixerEqPage);
    key(ENAGA_KEY_UP);                                  // from inside a group: the one before
    CHECK_EQ(std::strcmp(kMixerPages[UiProbe::mixer_bank(app)].name, "RUMBLE"), 0);
    key(ENAGA_KEY_DOWN);
    CHECK_EQ(std::strcmp(kMixerPages[UiProbe::mixer_bank(app)].name, "MST"), 0);
    check_layout(app, "MIXER after a group jump");
}

// The track menu in KEYS (usability review, 2026-11-28): a hold of OK opens the same GEN and
// EVOLVE menu over KEYS, a tap still does nothing, CLR goes back to KEYS, and leaving KEYS
// (to GRID too) closes it.
TEST(ui_hold_ok_in_keys_opens_the_track_menu) {
    Strata &app = fresh();
    key(ENAGA_KEY_F4);
    open_keys();
    CHECK_EQ(UiProbe::mode(app), int(Mode::keys));
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "HOLD OK: TRACK MENU");   // the tap says where it is
    pump(2);
    CHECK(!screen_has(app, "GENERATE"));
    app.on_key(ENAGA_KEY_OK, true);
    pump(600);
    app.on_key(ENAGA_KEY_OK, false);
    pump(2);
    CHECK(screen_has(app, ">GENERATE"));
    CHECK_EQ(UiProbe::notice(app), "TRACK T1");
    check_layout(app, "KEYS track menu");
    key(ENAGA_KEY_DOWN);                                // the menu's row, not the track
    CHECK(screen_has(app, ">TYPE"));
    CHECK_EQ(UiProbe::selected(app), 0);
    key(ENAGA_KEY_CLR);
    CHECK_EQ(UiProbe::notice(app), "KEYS");
    pump(2);
    CHECK(!screen_has(app, "OK: RUN"));
    CHECK_EQ(UiProbe::mode(app), int(Mode::keys));

    // Open again, then HOME: GRID, and the menu does not follow.
    app.on_key(ENAGA_KEY_OK, true);
    pump(600);
    app.on_key(ENAGA_KEY_OK, false);
    pump(2);
    CHECK(screen_has(app, "OK: RUN"));
    key(ENAGA_KEY_F4);
    pump(2);
    CHECK_EQ(UiProbe::mode(app), int(Mode::grid));
    CHECK(!screen_has(app, "OK: RUN"));
}

// STEMS (app/storage.hpp, "stems"): the FUNC menu's row under CATCH. From a stopped transport
// OK starts the stems and the transport together and closes the menu; the top bar's dot blinks
// as for a jam; the row counts the time; STOP ends the pass and the stems are saved.
TEST(ui_stems_one_ok_records_a_pass_and_stop_ends_it) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    host.set_running(false);
    pump(2);
    menu_to(kMenuStems);
    CHECK(screen_has(app, "STEMS"));
    CHECK(screen_has(app, "OFF"));
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK(app_storage().stems_recording());
    CHECK(host.running());                              // the transport started with it
    CHECK_EQ(UiProbe::mode(app), int(Mode::grid));      // closed, as JAM REC's start
    CHECK(std::strncmp(UiProbe::notice(app), "STEMS ", 6) == 0);
    check_layout(app, "STEMS started");
    char name[24];
    std::snprintf(name, sizeof name, "%s", app_storage().stems_name());
    enaga::Canvas canvas(g_pixels);
    int lit = 0;
    for (int i = 0; i < 1000; i++) {
        pump();
        app.draw(canvas);
        lit += pixel_at(76, 3) == 15 ? 1 : 0;
    }
    CHECK(lit >= 595 && lit <= 605);
    menu_to(kMenuStems);
    CHECK(screen_has(app, "0:01"));
    check_layout(app, "STEMS row running");
    key(ENAGA_KEY_CLR);
    pump(2);

    key(ENAGA_KEY_F6);                                  // STOP: the pass is over
    bool saved = false;
    for (int i = 0; i < 20 && !saved; i++) {
        pump();
        saved = std::strncmp(UiProbe::notice(app), "SAVED STEMS ", 12) == 0;
    }
    CHECK(saved);
    CHECK(!app_storage().stems_running());
    char path[64];
    std::snprintf(path, sizeof path, "/RECORD/%s", name);
    CHECK(host.file_bytes(path) > 44 + 1000 * 64 * 32);
    host.remove_file(path);
    std::snprintf(path, sizeof path, "/RECORD/%.*s_FX.WAV", int(std::strlen(name) - 4), name);
    CHECK(host.has_file(path));
    host.remove_file(path);
    host.set_running(false);
    pump(2);
}

// While the transport runs, OK starts the stems where the song is, and OK again stops them.
TEST(ui_stems_ok_again_stops_them_with_the_transport_running) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    host.set_running(true);
    menu_to(kMenuStems);
    key(ENAGA_KEY_OK);
    pump(20);
    CHECK(app_storage().stems_recording());
    menu_to(kMenuStems);
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "STEMS STOPPING");
    bool saved = false;
    for (int i = 0; i < 20 && !saved; i++) {
        pump();
        saved = std::strncmp(UiProbe::notice(app), "SAVED STEMS ", 12) == 0;
    }
    CHECK(saved);
    CHECK(host.running());                              // the music goes on
    key(ENAGA_KEY_CLR);
    char name[24];
    std::snprintf(name, sizeof name, "%s", app_storage().stems_name());
    char path[64];
    std::snprintf(path, sizeof path, "/RECORD/%s", name);
    host.remove_file(path);
    std::snprintf(path, sizeof path, "/RECORD/%.*s_FX.WAV", int(std::strlen(name) - 4), name);
    host.remove_file(path);
    host.set_running(false);
    pump(2);
}

TEST(ui_jam_rec_without_a_card_says_why) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    host.set_card(false);
    app.on_card(false);
    menu_to(kMenuJam);
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "NO CARD");
    CHECK(!app_storage().jam_running());
    CHECK_EQ(UiProbe::mode(app), int(Mode::menu));      // the menu stays: nothing started
    key(ENAGA_KEY_CLR);
    host.set_card(true);
    app.on_card(true);
}

// --- Track Launch: the LAUNCH page (app/ui_launch.hpp) ---------------------------------------

namespace {

constexpr int kLaunchPage = 5;   // ProjectPage::launch, the last page

// PROJECT twice in quick succession: LAUNCH, PROJECT's last page.
void to_launch_page(Strata &app) {
    if (UiProbe::mode(app) == int(Mode::project)) {
        key(ENAGA_KEY_F4);
        pump(2);
    }
    key(ENAGA_KEY_F3);
    key(ENAGA_KEY_F3);
    pump(2);
    CHECK_EQ(UiProbe::project_page(app), kLaunchPage);
}

uint8_t lane_source_of(int track) {
    return app_engine().project().settings.lane_source[track];
}

uint8_t triggered_on(int track) {
    return app_engine().status().triggered[track].load(std::memory_order_relaxed);
}

}  // namespace

// A pass with nothing changed writes no LED. With VALUE pushed (the perf slots over the STEP keys)
// and on LAUNCH (the slots over them), each key was written twice a pass, the step's colour and
// then the overlay's: 32 blocking sends on the unit, which made update() slow enough to miss a
// fast encoder turn while VALUE was held (the nudge in scenario_tempo).
TEST(ui_a_steady_pass_writes_no_led_with_value_pushed_or_on_launch) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    pump(4);
    int before = host.leds_set();
    app.update(g_ms);
    CHECK_EQ(host.leds_set() - before, 0);
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    pump(4);
    before = host.leds_set();
    app.update(g_ms);
    app.update(g_ms);
    CHECK_EQ(host.leds_set() - before, 0);
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);
    pump(4);
    to_launch_page(app);
    pump(4);
    before = host.leds_set();
    app.update(g_ms);
    app.update(g_ms);
    CHECK_EQ(host.leds_set() - before, 0);
}

TEST(ui_launch_project_twice_opens_launch_and_a_slow_second_press_does_not) {
    Strata &app = fresh();
    to_launch_page(app);
    CHECK(screen_has(app, "LAUNCH"));
    check_layout(app, "LAUNCH");

    // A second press long after the first is not a double tap: PROJECT stays on SLOT.
    for (int i = 0; i < 6; i++) key(ENAGA_KEY_SELECT_LEFT);
    key(ENAGA_KEY_F4);
    pump(2);
    key(ENAGA_KEY_F3);
    CHECK_EQ(UiProbe::project_page(app), 0);
    pump(800);
    key(ENAGA_KEY_F3);
    pump(2);
    CHECK(UiProbe::project_page(app) != kLaunchPage);
}

TEST(ui_launch_a_pad_selects_its_lane_silently_and_a_step_launches_on_it) {
    Strata &app = fresh();
    to_launch_page(app);
    const uint8_t before = triggered_on(2);
    app.on_pad_press(4, 100);                       // pad 4 = track 3
    pump(4);
    CHECK_EQ(UiProbe::selected(app), 2);
    CHECK_EQ(int(triggered_on(2)), int(before));    // no sound on LAUNCH
    CHECK_EQ(UiProbe::notice(app), "PADS PICK LANES");   // the first pad says why (U2)
    app.on_pad_release(4);
    pump(1600);
    app.on_pad_press(4, 100);                       // once a visit
    CHECK(!UiProbe::notice_showing(app));
    app.on_pad_release(4);
    pump(2);

    // Stopped, so it lands at once.
    key(ENAGA_KEY_STEP1 + 6);
    pump(4);
    CHECK_EQ(int(lane_source_of(2)), int(lane_source(0, 6)));
    CHECK(lane_borrowed(app_engine().project(), 2));
    CHECK(screen_has(app, "A07"));
    check_layout(app, "LAUNCH, a lane launched");

    // Two held pads launch together.
    app.on_pad_press(0, 100);
    app.on_pad_press(2, 100);
    key(ENAGA_KEY_STEP1 + 3);
    app.on_pad_release(0);
    app.on_pad_release(2);
    pump(4);
    CHECK_EQ(int(lane_source_of(0)), int(lane_source(0, 3)));
    CHECK_EQ(int(lane_source_of(1)), int(lane_source(0, 3)));
}

// CLR only resets (U2): a lane on its own part already is said, and the page stays.
TEST(ui_launch_clr_sends_the_lane_home_and_stays_on_launch) {
    Strata &app = fresh();
    to_launch_page(app);
    key(ENAGA_KEY_STEP1 + 4);
    pump(4);
    CHECK(lane_borrowed(app_engine().project(), UiProbe::selected(app)));
    key(ENAGA_KEY_CLR);
    pump(4);
    CHECK(!lane_borrowed(app_engine().project(), UiProbe::selected(app)));
    CHECK_EQ(UiProbe::project_page(app), kLaunchPage);
    key(ENAGA_KEY_CLR);
    pump(2);
    CHECK_EQ(UiProbe::project_page(app), kLaunchPage);
    CHECK_EQ(UiProbe::notice(app), "T1 PLAYS ITS OWN");
}

TEST(ui_launch_push_b_pins_and_the_arrows_move_lane_and_slot) {
    Strata &app = fresh();
    to_launch_page(app);
    const int lane = UiProbe::selected(app);
    key(ENAGA_KEY_DOWN);
    CHECK_EQ(UiProbe::selected(app), (lane + 1) % kTracks);
    key(ENAGA_KEY_UP);
    CHECK_EQ(UiProbe::selected(app), lane);
    key(ENAGA_KEY_PUSH_B);
    pump(4);
    CHECK((app_engine().project().settings.lane_pinned >> lane & 1u) != 0);
    CHECK(screen_has(app, "PINNED"));
    key(ENAGA_KEY_PUSH_B);
    pump(4);
    CHECK((app_engine().project().settings.lane_pinned >> lane & 1u) == 0);

    // RIGHT twice, then OK: A03 on the lane.
    key(ENAGA_KEY_RIGHT);
    key(ENAGA_KEY_RIGHT);
    key(ENAGA_KEY_OK);
    pump(4);
    CHECK_EQ(int(lane_source_of(lane)), int(lane_source(0, 2)));
}

TEST(ui_launch_grid_shows_the_borrowed_part_and_refuses_edits_on_it) {
    Strata &app = fresh();
    to_launch_page(app);
    key(ENAGA_KEY_STEP1 + 6);
    pump(4);
    key(ENAGA_KEY_F4);
    pump(2);
    CHECK_EQ(UiProbe::mode(app), int(Mode::grid));
    CHECK(screen_has(app, "<A07"));
    check_layout(app, "GRID, a launched lane");

    const int lane = UiProbe::selected(app);
    const bool was = trig_at(lane, 0);
    step_down(0);
    step_up(0);
    pump(4);
    CHECK_EQ(trig_at(lane, 0), was);
    CHECK_EQ(UiProbe::notice(app), "T1 A07 READ ONLY");
    CHECK(screen_has(app, "READ ONLY"));
    // And, taking turns with it, what to do about it (U2).
    pump(800);
    CHECK(screen_has(app, "HOLD OK: CAPTURE"));
    CHECK(!screen_has(app, "READ ONLY"));
    check_layout(app, "GRID, READ ONLY's second line");
    pump(800);
    CHECK(screen_has(app, "READ ONLY"));

    // The track menu's last row, one UP from GENERATE, CAPTUREs what plays into a free slot of
    // the playing bank: the lane is its own again, and A07's part plays in the new pattern.
    app.on_key(ENAGA_KEY_OK, true);
    pump(600);
    app.on_key(ENAGA_KEY_OK, false);
    CHECK(UiProbe::track_menu(app));
    key(ENAGA_KEY_UP);
    CHECK(screen_has(app, "CAPTURE"));
    CHECK(screen_has(app, "TO A"));
    check_layout(app, "GRID's track menu on CAPTURE");
    key(ENAGA_KEY_OK);
    pump(4);
    CHECK(screen_has(app, "CAPTURED"));
    CHECK_EQ(int(lane_borrowed_mask(app_engine().project())), 0);
    CHECK(UiProbe::track_menu(app));
    key(ENAGA_KEY_CLR);
}

TEST(ui_launch_a_held_ok_captures_into_a_free_slot) {
    Strata &app = fresh();
    to_launch_page(app);
    key(ENAGA_KEY_STEP1 + 6);
    pump(4);
    app.on_key(ENAGA_KEY_OK, true);
    pump(600);
    app.on_key(ENAGA_KEY_OK, false);
    pump(4);
    CHECK(screen_has(app, "CAPTURED"));
    CHECK_EQ(int(lane_borrowed_mask(app_engine().project())), 0);
    // The hold did not also launch the cursor's slot.
    CHECK_EQ(int(lane_source_of(UiProbe::selected(app))), int(kLaneOwn));
}

// --- tap tempo, the nudge, PROG CHG OUT and the song position (the MIDI batch) ---------------

namespace {

// A VALUE tap `after` ms after the last pass of the main context.
void tap_value_after(Strata &app, uint32_t after) {
    g_ms += after - 1;
    pump();
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);
}

}  // namespace

TEST(ui_value_taps_set_the_tempo_and_it_is_saved) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    pump(2);
    const uint32_t before = UiProbe::tempo_tenths(app);
    tap_value_after(app, 3000);                    // the first tap only starts the count
    CHECK_EQ(UiProbe::notice(app), "TAP TEMPO");
    CHECK_EQ(UiProbe::tempo_tenths(app), before);
    tap_value_after(app, 500);                     // two taps set nothing (the review's M5)
    CHECK_EQ(UiProbe::notice(app), "TAP TEMPO");
    CHECK_EQ(UiProbe::tempo_tenths(app), before);
    CHECK_NEAR(host.tempo(), float(before) * 0.1f, 0.01f);
    tap_value_after(app, 500);                     // the third, agreeing, sets it
    CHECK_EQ(UiProbe::tempo_tenths(app), 1200u);
    CHECK_EQ(UiProbe::notice(app), "TAP 120.0");
    CHECK_NEAR(host.tempo(), 120.0f, 0.01f);
    tap_value_after(app, 400);                     // the mean of 500 500 400: 128.6
    CHECK_EQ(UiProbe::tempo_tenths(app), 1286u);
    pump(2);
    CHECK_EQ(int(app_engine().project().settings.tempo_centi_bpm), 12860);
    check_layout(app, "GRID after tap tempo");

    // A turn of VALUE carries on from the tapped tempo.
    app.on_encoder(4, int(before) - 1286);
    pump(2);
    CHECK_EQ(UiProbe::tempo_tenths(app), before);
}

// TEMPO GUARD (FUNC menu, review 2026-11-29 proposal 9): on, VALUE's taps show the tempo and leave
// it, and its plain turn is ENERGY (review 2026-11-30, proposal 10); the nudge, VariSpeed and swing
// still move. Off again, VALUE turns the tempo.
TEST(ui_the_tempo_guard_holds_the_tempo_against_value) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    pump(2);
    const uint32_t before = UiProbe::tempo_tenths(app);
    menu_to(kMenuTempoGuard);
    CHECK(screen_has(app, "TEMPO GUARD"));
    CHECK(screen_has(app, "OFF"));
    key(ENAGA_KEY_RIGHT);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "TEMPO GUARD ON");
    CHECK(app_engine().project().settings.tempo_guard);
    CHECK(screen_has(app, "ON"));
    check_layout(app, "the FUNC menu on TEMPO GUARD");
    key(ENAGA_KEY_CLR);
    CHECK_EQ(UiProbe::mode(app), int(Mode::grid));

    // A plain turn: ENERGY, as FUNC + turn is; the clock and the project untouched.
    app.on_encoder(4, 5);
    pump(2);
    CHECK(std::strncmp(UiProbe::notice(app), "ENERGY +", 8) == 0);
    CHECK(int(app_engine().energy()) > 0);
    CHECK_EQ(UiProbe::tempo_tenths(app), before);
    CHECK_NEAR(host.tempo(), float(before) * 0.1f, 0.01f);
    CHECK_EQ(int(app_engine().project().settings.tempo_centi_bpm), int(before * 10));
    check_layout(app, "GRID, TEMPO GUARD: a turn is ENERGY");
    app.on_encoder(4, -5);                           // and back to rest
    pump(2);
    CHECK_EQ(int(app_engine().energy()), 0);
    char expect[24];
    std::snprintf(expect, sizeof(expect), "TEMPO GUARD %u.%u", unsigned(before / 10),
                  unsigned(before % 10));

    // Taps that agree: refused too, none of them counted.
    tap_value_after(app, 3000);
    CHECK(std::strcmp(UiProbe::notice(app), expect) == 0);
    tap_value_after(app, 500);
    tap_value_after(app, 500);
    tap_value_after(app, 500);
    CHECK(std::strcmp(UiProbe::notice(app), expect) == 0);
    CHECK_EQ(UiProbe::tempo_tenths(app), before);

    // Push + turn is still the swing, and FUNC + push + turn still nudges.
    const uint8_t swing = app_engine().pattern().swing;
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    app.on_encoder(4, 2);
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);
    pump(2);
    CHECK(int(app_engine().pattern().swing) != int(swing));
    app.on_key(ENAGA_KEY_F1, true);
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    app.on_encoder(4, 1);
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);
    app.on_key(ENAGA_KEY_F1, false);
    CHECK_EQ(UiProbe::notice(app), "NUDGE FASTER");
    g_ms += 300;
    pump(2);
    CHECK_EQ(UiProbe::tempo_tenths(app), before);

    // A picked effect still owns VALUE: the guard is only on the tempo.
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    key(ENAGA_KEY_STEP1 + 3);
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);
    pump(2);
    app.on_encoder(4, 4);
    pump(2);
    CHECK(app_engine().perf_fx() != PerfFx::none);
    CHECK(std::strncmp(UiProbe::notice(app), "TEMPO GUARD", 11) != 0);
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    key(ENAGA_KEY_STEP1 + 3);
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);
    pump(2);

    // Off again: VALUE turns the tempo.
    menu_to(kMenuTempoGuard);
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "TEMPO GUARD OFF");
    CHECK(!app_engine().project().settings.tempo_guard);
    key(ENAGA_KEY_CLR);
    app.on_encoder(4, 5);
    pump(2);
    CHECK_EQ(UiProbe::tempo_tenths(app), before + 5);
    app.on_encoder(4, -5);
    pump(2);
}

// Under an outside clock the tempo is not STRATA's: a tap says EXT CLOCK before the guard does,
// and a turn is ENERGY all the same, which is not the tempo.
TEST(ui_the_tempo_guard_gives_way_to_ext_clock) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    pump(2);
    post_cmd(Cmd::set_tempo_guard, 1);
    pump(2);
    host.set_source(ENAGA_CLOCK_MIDI);
    tap_value_after(app, 3000);
    CHECK_EQ(UiProbe::notice(app), "EXT CLOCK");
    app.on_encoder(4, 3);
    pump(2);
    CHECK(std::strncmp(UiProbe::notice(app), "ENERGY +", 8) == 0);
    app.on_encoder(4, -3);
    pump(2);
    host.set_source(ENAGA_CLOCK_INTERNAL);
    post_cmd(Cmd::set_tempo_guard, 0);
    pump(2);
}

TEST(ui_value_taps_are_refused_under_an_outside_clock) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    pump(2);
    const uint32_t before = UiProbe::tempo_tenths(app);
    host.set_source(ENAGA_CLOCK_MIDI);
    tap_value_after(app, 3000);
    CHECK_EQ(UiProbe::notice(app), "EXT CLOCK");
    tap_value_after(app, 500);
    CHECK_EQ(UiProbe::notice(app), "EXT CLOCK");
    CHECK_EQ(UiProbe::tempo_tenths(app), before);
    host.set_source(ENAGA_CLOCK_INTERNAL);
}

TEST(ui_a_value_tap_in_perform_is_still_the_morphs_reset_not_a_tap) {
    Strata &app = fresh();
    pump(2);
    const uint32_t before = UiProbe::tempo_tenths(app);
    shift_key(ENAGA_KEY_F7);
    CHECK_EQ(UiProbe::mode(app), int(Mode::perform));
    tap_value_after(app, 3000);
    tap_value_after(app, 500);
    CHECK_EQ(UiProbe::notice(app), "MORPH 0");
    CHECK_EQ(UiProbe::tempo_tenths(app), before);
    key(ENAGA_KEY_F4);
}

TEST(ui_func_push_value_and_turn_nudges_the_tempo_for_a_moment_and_lets_it_go) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    pump(2);
    const uint32_t tempo = UiProbe::tempo_tenths(app);
    const uint8_t swing = app_engine().pattern().swing;
    const float set = float(tempo) * 0.1f;
    app.on_key(ENAGA_KEY_F1, true);
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    app.on_encoder(4, -1);
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);
    app.on_key(ENAGA_KEY_F1, false);
    CHECK_EQ(UiProbe::notice(app), "NUDGE SLOWER");
    CHECK_NEAR(host.tempo(), set * 0.96f, 0.01f);
    pump(100);                                     // inside the quarter second: still held
    CHECK_NEAR(host.tempo(), set * 0.96f, 0.01f);
    g_ms += 200;
    pump(2);
    CHECK_NEAR(host.tempo(), set, 0.01f);          // let go: the set tempo again
    CHECK_EQ(UiProbe::tempo_tenths(app), tempo);
    CHECK_EQ(int(app_engine().project().settings.tempo_centi_bpm), int(tempo * 10));
    CHECK_EQ(int(app_engine().pattern().swing), int(swing));   // not the swing, nor a reset
    CHECK(app_engine().perf_fx() == PerfFx::none);

    // Push + turn without FUNC is still the swing.
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    app.on_encoder(4, 2);
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);
    pump(2);
    CHECK(int(app_engine().pattern().swing) != int(swing));
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    app.on_encoder(4, -2);
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);
    pump(2);

    host.set_source(ENAGA_CLOCK_MIDI);             // not STRATA's tempo to bend
    app.on_key(ENAGA_KEY_F1, true);
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    app.on_encoder(4, 1);
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);
    app.on_key(ENAGA_KEY_F1, false);
    CHECK_EQ(UiProbe::notice(app), "EXT CLOCK");
    host.set_source(ENAGA_CLOCK_INTERNAL);
}

TEST(ui_the_nudge_and_tap_tempo_ride_on_varispeed_and_leave_it_where_it_is) {
    // The clock is the project's tempo times VariSpeed's ratio (App::set_clock_tempo); a nudge
    // bends that, and its end and a tapped tempo come back to it, VariSpeed untouched.
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    pump(2);
    UiProbe::vari_turn(app, 12);                   // VariSpeed +1.2
    pump(2);
    CHECK_EQ(UiProbe::vari(app), 12);
    const float moved = host.tempo();
    CHECK(moved > float(UiProbe::tempo_tenths(app)) * 0.1f);
    app.on_key(ENAGA_KEY_F1, true);
    app.on_key(ENAGA_KEY_PUSH_VALUE, true);
    app.on_encoder(4, 1);
    app.on_key(ENAGA_KEY_PUSH_VALUE, false);
    app.on_key(ENAGA_KEY_F1, false);
    CHECK_NEAR(host.tempo(), moved * 1.04f, 0.05f);
    g_ms += 300;
    pump(2);
    CHECK_NEAR(host.tempo(), moved, 0.05f);
    CHECK_EQ(UiProbe::vari(app), 12);

    tap_value_after(app, 3000);                    // taps at 120
    tap_value_after(app, 500);
    tap_value_after(app, 500);
    pump(2);
    CHECK_EQ(UiProbe::tempo_tenths(app), 1200u);
    CHECK_EQ(UiProbe::vari(app), 12);
    CHECK_NEAR(host.tempo(), 120.0f * 1.0717735f, 0.05f);   // 2^(1.2/12)
    UiProbe::moves_to_rest(app);
}

TEST(ui_the_menus_prog_chg_out_row_switches_program_changes_out) {
    Strata &app = fresh();
    FakeHost::the().set_midi_channel(9);
    pump(2);
    CHECK(!app_engine().project().settings.program_out);
    menu_run(kMenuProgOut);
    pump(2);
    CHECK(app_engine().project().settings.program_out);
    CHECK_EQ(UiProbe::notice(app), "PROG OUT CH 10");
    check_layout(app, "FUNC menu, PROG CHG OUT");
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK(!app_engine().project().settings.program_out);
    CHECK_EQ(UiProbe::notice(app), "PROG OUT OFF");
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
    FakeHost::the().set_midi_channel(0);
}

TEST(ui_the_midi_channel_reaches_the_engine_for_program_changes) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    host.set_midi_channel(6);
    pump(2);
    post_cmd(Cmd::set_program_out, 1);
    pump(2);
    host.clear_midi();
    app.on_midi(midi(0xC6, 20, 0));                // a program change in, on MIDI CH 7: B05
    pump(2);
    CHECK_EQ(int(app_engine().project().slot), 4);
    CHECK_EQ(host.midi_messages(0xC0, 7, 20), 1);  // and out again, on the same channel
    post_cmd(Cmd::set_program_out, 0);
    post_cmd(Cmd::queue_pattern, 0, 0, uint8_t(QueueMode::end_of_pattern));
    host.set_midi_channel(0);
    pump(2);
}

TEST(ui_a_song_position_under_midi_clock_moves_the_chain_and_not_under_the_internal_clock) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    Project &incoming = app_engine().project_for_load();
    incoming.settings.chain_length = 2;
    incoming.chain[0] = ChainEntry{0, 0, 1, 0};
    incoming.chain[1] = ChainEntry{0, 1, 1, 0};
    for (int i = 2; i < kChainEntries; i++) incoming.chain[i] = ChainEntry{};
    post_cmd(Cmd::project_loaded);
    pump(2);
    post_cmd(Cmd::set_chain, 1);
    pump(2);
    CHECK_EQ(int(app_engine().project().slot), 0);

    // Under the internal clock a LOCATE is STRATA's own (a restart): it moves nothing here.
    app.on_transport(ENAGA_TRANSPORT_LOCATE, 1600);
    pump(2);
    CHECK_EQ(int(app_engine().project().slot), 0);

    host.set_source(ENAGA_CLOCK_MIDI);
    app.on_transport(ENAGA_TRANSPORT_LOCATE, 1600);   // the second entry
    pump(2);
    CHECK_EQ(int(app_engine().project().slot), 1);
    CHECK_EQ(int(app_engine().chain().entry), 1);

    host.set_source(ENAGA_CLOCK_INTERNAL);
    post_cmd(Cmd::set_chain, 0);
    post_cmd(Cmd::queue_pattern, 0, 0, uint8_t(QueueMode::end_of_pattern));
    pump(2);
}

// --- ZONES: the zone list in the track menu, and FUNC + OK in SAMPLES (zones PR 3) -----------

namespace {

// Track 1 as a SAMPLE track with `n` zones (A.WAV, B.WAV, ...), written into the kit as the
// card side would; nothing is loaded.
void zone_track(int n) {
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::sample));
    pump(4);
    KitTrack &kit = app_engine().project_for_load().kit.tracks[0];
    zones_clear(kit);
    for (int i = 0; i < kSamplePathBytes; i++) kit.sample[i] = '\0';
    // Written here, not loaded: empty the loader's zone layout as a load would, or a layout an
    // earlier test loaded for track 1 (PREP's) stands in for this one.
    app_engine().zones_for_load(0).count = 0;
    char path[] = "/SAMPLES/A.WAV";
    for (int z = 0; z < n; z++) {
        path[9] = char('A' + z);
        CHECK_EQ(zone_add(kit, path), z);
    }
}

void zones_open() {
    track_menu_to(kTrackZones);
    key(ENAGA_KEY_OK);
    pump(2);
}

const KitZone &zone_in_kit(int z) { return app_engine().project().kit.tracks[0].zones[z]; }

}  // namespace

// The second review (2026-11-30), proposal 8: the track menu's rows in groups, GEN, EVOLVE,
// PLAY, SAMPLE and CAPTURE; the screen keys jump to the first row of the next or the last.
TEST(ui_track_menu_screen_keys_jump_between_its_groups) {
    Strata &app = fresh();
    track_menu_to(kTrackGenerate);
    pump();
    CHECK(screen_has(app, "GEN  SCREEN KEYS: GROUP"));
    key(ENAGA_KEY_SELECT_RIGHT);
    CHECK_EQ(UiProbe::track_menu_cursor(app), int(kTrackEvolve));
    CHECK_EQ(UiProbe::notice(app), "EVOLVE");
    key(ENAGA_KEY_SELECT_RIGHT);
    CHECK_EQ(UiProbe::track_menu_cursor(app), int(kTrackSpeed));
    key(ENAGA_KEY_SELECT_RIGHT);
    CHECK_EQ(UiProbe::track_menu_cursor(app), int(kTrackSample));
    pump();
    CHECK(screen_has(app, "SAMPLE  SCREEN KEYS: GROUP"));
    check_layout(app, "track menu, SAMPLE group");
    key(ENAGA_KEY_DOWN);                                 // ZONES, inside the group
    key(ENAGA_KEY_SELECT_LEFT);                          // back to the group's start
    CHECK_EQ(UiProbe::track_menu_cursor(app), int(kTrackSample));
    key(ENAGA_KEY_SELECT_LEFT);                          // and on to the one before
    CHECK_EQ(UiProbe::track_menu_cursor(app), int(kTrackSpeed));
    key(ENAGA_KEY_SELECT_RIGHT);
    key(ENAGA_KEY_SELECT_RIGHT);
    key(ENAGA_KEY_SELECT_RIGHT);                         // CAPTURE, then round to GEN
    CHECK_EQ(UiProbe::track_menu_cursor(app), int(kTrackGenerate));
    CHECK(UiProbe::track_menu(app));
    key(ENAGA_KEY_CLR);
}

TEST(ui_zones_says_sample_only_on_another_machine) {
    Strata &app = fresh();
    track_menu_to(kTrackZones);                          // track 1: the kick
    CHECK(screen_has(app, ">ZONES"));
    CHECK_EQ(UiProbe::help_screen(app), int(HelpScreen::track_menu));
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "ZONES: SAMPLE ONLY");
    CHECK(!UiProbe::zones_view(app));
    key(ENAGA_KEY_CLR);
}

TEST(ui_zones_lists_the_zones_and_edits_the_sound_of_the_one_under_the_cursor) {
    Strata &app = fresh();
    worst_case_content(app);
    zone_track(3);
    zones_open();
    CHECK(UiProbe::zones_view(app));
    CHECK_EQ(UiProbe::help_screen(app), int(HelpScreen::zones));    // FUNC's help is ZONES'
    CHECK(screen_has(app, "> 1 ONE  A.WAV"));
    CHECK(screen_has(app, "  2 ONE  B.WAV"));
    check_layout(app, "ZONES, three zones");
    key(ENAGA_KEY_DOWN);
    CHECK_EQ(UiProbe::zone_cursor(app), 1);
    CHECK_EQ(UiProbe::notice(app), "ZONE 2 C#4");
    // A and B: START and END live in PREP (review 2026-11-30, proposal 5), so either turn opens
    // it on this zone and moves nothing; CLR comes back.
    app.on_encoder(0, 2);
    CHECK(UiProbe::prep_view(app));
    CHECK_EQ(UiProbe::notice(app), "PREP T1 Z2");
    CHECK_EQ(int(zone_in_kit(1).start), 0);
    key(ENAGA_KEY_CLR);
    CHECK(!UiProbe::prep_view(app));
    CHECK(UiProbe::zones_view(app));
    CHECK_EQ(UiProbe::zone_cursor(app), 1);
    app.on_encoder(1, 1);
    CHECK(UiProbe::prep_view(app));
    key(ENAGA_KEY_CLR);
    // C, D: LVL and TUN; FUNC + C: GAIN.
    app.on_encoder(2, -30);
    CHECK_EQ(int(zone_in_kit(1).level), int(kZoneLevelMin));
    CHECK_EQ(UiProbe::notice(app), "Z2 LVL -24DB");
    app.on_encoder(3, 5);
    CHECK_EQ(int(zone_in_kit(1).tune), 5);
    app.on_key(ENAGA_KEY_F1, true);
    app.on_encoder(2, 3);
    app.on_key(ENAGA_KEY_F1, false);
    CHECK_EQ(int(zone_in_kit(1).gain), 3);
    CHECK_EQ(UiProbe::notice(app), "Z2 GAIN +1.5DB");
    // Push A: MODE; LEFT / RIGHT walk it too. Push B: CHK.
    key(ENAGA_KEY_PUSH_A);
    CHECK_EQ(int(zone_in_kit(1).mode), int(kZoneModeLoop));
    key(ENAGA_KEY_RIGHT);
    CHECK_EQ(int(zone_in_kit(1).mode), int(kZoneModeBar1));
    CHECK_EQ(UiProbe::notice(app), "Z2 BAR1");
    key(ENAGA_KEY_LEFT);
    key(ENAGA_KEY_LEFT);
    key(ENAGA_KEY_LEFT);
    CHECK_EQ(int(zone_in_kit(1).mode), int(kZoneModeBar8));    // round from ONE
    key(ENAGA_KEY_PUSH_B);
    CHECK_EQ(int(zone_in_kit(1).choke), 1);
    CHECK_EQ(UiProbe::notice(app), "Z2 CHK 1");
    pump(2);
    CHECK(screen_has(app, "C#4 CHK 1 GN +1.5"));
    CHECK(screen_has(app, "LVL -24  TUN +5"));
    check_layout(app, "ZONES, a zone edited");
    // Zone 1 was left alone, and the kit is unsaved.
    CHECK_EQ(int(zone_in_kit(0).start), 0);
    CHECK_EQ(int(zone_in_kit(0).level), 0);
    CHECK(app_storage().dirty());
    // OK goes back to the track menu's rows, and so does CLR; CLR there closes it.
    key(ENAGA_KEY_OK);
    CHECK(!UiProbe::zones_view(app));
    CHECK(UiProbe::track_menu(app));
    CHECK_EQ(UiProbe::notice(app), "TRACK MENU");
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK(UiProbe::zones_view(app));
    key(ENAGA_KEY_CLR);
    CHECK(!UiProbe::zones_view(app));
    CHECK(UiProbe::track_menu(app));
    CHECK_EQ(int(app_engine().project().kit.tracks[0].zone_count), 3);
    key(ENAGA_KEY_CLR);
    CHECK(!UiProbe::track_menu(app));
}

TEST(ui_zones_the_sampler_takes_a_sound_edit_on_a_loaded_zone) {
    Strata &app = fresh();
    zone_track(2);
    // The layout as the loader hands it over, so the sampler has two zones.
    ZoneLayout &layout = app_engine().zones_for_load(0);
    layout.count = 2;
    layout.base[0] = 0;
    layout.frames[0] = 4800;
    layout.base[1] = 4800;
    layout.frames[1] = 4800;
    static int16_t pcm[9600];
    Sampler &sampler = const_cast<Sampler &>(
        static_cast<const Sampler &>(*app_engine().machine(0)));
    sampler.set_sample(pcm, 9600, 1, 48000.0f);
    sampler.set_zones(layout);
    CHECK_EQ(sampler.zone_count(), 2);
    zones_open();
    // START, as PREP's A writes it (ZONES' A opens PREP): the sampler moves its window with no
    // reload.
    UiProbe::zone_write(app, ZoneField::start, 38);
    pump(2);
    CHECK_EQ(int(zone_in_kit(0).start), 38);
    CHECK_EQ(sampler.window_start(), 38);
    key(ENAGA_KEY_CLR);                                  // ZONES -> the track menu
    key(ENAGA_KEY_CLR);
    layout.count = 0;                                    // the inbox outlives fresh()
    sampler.set_sample(nullptr, 0, 1, 48000.0f);
}

TEST(ui_zones_the_first_edit_of_a_track_loaded_as_its_file_loads_it_as_a_zone) {
    // One zone that plays its file as is loads as the plain file (a collected track), so the
    // sampler has no zone to take an edit: the first that makes it a zone loads it as one.
    Strata &app = fresh();
    zone_track(1);
    CHECK(zone_plays_as_file(app_engine().project().kit.tracks[0]));
    CHECK_EQ(int(app_engine().zones_for_load(0).count), 0);
    zones_open();
    app.on_encoder(2, 1);                                // LVL +1
    pump(40);
    CHECK_EQ(int(zone_in_kit(0).level), 1);
    // A zone load of the track began: A.WAV is not on this card, so it ends as a FAIL.
    CHECK(FakeHost::the().last_log() != nullptr &&
          std::strcmp(FakeHost::the().last_log(), "zones 0 NOT FOUND") == 0);
    key(ENAGA_KEY_OK);
    key(ENAGA_KEY_CLR);
}

namespace {

// OK held on ZONES past the hold time, then let go.
void zones_ok_hold() {
    the_app().on_key(ENAGA_KEY_OK, true);
    g_ms += 600;
    pump(2);
    the_app().on_key(ENAGA_KEY_OK, false);
    pump(1);
}

}  // namespace

// Review 2026-11-30, proposal 5: CLR is back on every sample screen, so removing a zone moved to
// OK held, asked twice (each hold within 2 s of the first).
TEST(ui_zones_ok_held_twice_removes_and_func_up_down_moves) {
    Strata &app = fresh();
    zone_track(3);
    zones_open();
    key(ENAGA_KEY_DOWN);                                 // zone 2, B.WAV
    zones_ok_hold();
    CHECK(UiProbe::zones_view(app));                     // the hold's release goes nowhere
    CHECK_EQ(UiProbe::notice(app), "HOLD AGAIN: REMOVE 2");
    CHECK_EQ(int(app_engine().project().kit.tracks[0].zone_count), 3);
    zones_ok_hold();
    CHECK_EQ(int(app_engine().project().kit.tracks[0].zone_count), 2);
    CHECK(std::strcmp(zone_in_kit(1).path, "/SAMPLES/C.WAV") == 0);
    CHECK_EQ(UiProbe::notice(app), "Z2 REMOVED");
    // A hold long after the first asks again.
    zones_ok_hold();
    g_ms += 3000;
    pump(2);
    zones_ok_hold();
    CHECK_EQ(int(app_engine().project().kit.tracks[0].zone_count), 2);
    CHECK_EQ(UiProbe::notice(app), "HOLD AGAIN: REMOVE 2");
    // A plain OK after a hold goes back and removes nothing.
    key(ENAGA_KEY_OK);
    CHECK(!UiProbe::zones_view(app));
    CHECK_EQ(int(app_engine().project().kit.tracks[0].zone_count), 2);
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK(UiProbe::zones_view(app));
    key(ENAGA_KEY_DOWN);
    // FUNC + UP: C.WAV up to zone 1, and the track's file with it.
    shift_key(ENAGA_KEY_UP);
    CHECK(std::strcmp(zone_in_kit(0).path, "/SAMPLES/C.WAV") == 0);
    CHECK(std::strcmp(app_engine().project().kit.tracks[0].sample, "/SAMPLES/C.WAV") == 0);
    CHECK_EQ(UiProbe::zone_cursor(app), 0);
    CHECK_EQ(UiProbe::notice(app), "MOVED TO 1 C4");
    shift_key(ENAGA_KEY_UP);
    CHECK_EQ(UiProbe::notice(app), "AT THE END");
    check_layout(app, "ZONES, after a move");
    key(ENAGA_KEY_OK);
    key(ENAGA_KEY_CLR);
}

TEST(ui_zones_on_a_track_with_no_zones_says_how_to_add_them) {
    Strata &app = fresh();
    zone_track(0);
    zones_open();
    CHECK(UiProbe::zones_view(app));
    CHECK(screen_has(app, "NO ZONES. IN SAMPLES"));
    check_layout(app, "ZONES, none");
    app.on_encoder(0, 1);
    CHECK_EQ(UiProbe::notice(app), "ADD ZONES IN SAMPLES");
    key(ENAGA_KEY_PUSH_A);
    CHECK_EQ(UiProbe::notice(app), "ADD ZONES IN SAMPLES");
    zones_ok_hold();
    CHECK_EQ(UiProbe::notice(app), "NO ZONES TO REMOVE");
    key(ENAGA_KEY_CLR);
    CHECK_EQ(UiProbe::notice(app), "TRACK MENU");
    key(ENAGA_KEY_CLR);
}

TEST(ui_samples_func_ok_adds_zones_and_ok_on_a_zone_track_asks_before_replacing) {
    Strata &app = fresh();
    seed_sample_card();
    sample_track_in_edit();
    KitTrack &kit = app_engine().project_for_load().kit.tracks[0];
    zones_clear(kit);
    for (int i = 0; i < kSamplePathBytes; i++) kit.sample[i] = '\0';
    key(ENAGA_KEY_OK);
    pump(4);
    CHECK_EQ(UiProbe::mode(app), int(Mode::samples));
    shift_key(ENAGA_KEY_OK);                             // on KICKS, a folder
    CHECK_EQ(UiProbe::notice(app), "FUNC+OK ADDS FILES");
    key(ENAGA_KEY_DOWN);                                 // A_HIT.WAV
    shift_key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "ZONE 1/16 ADDED");
    key(ENAGA_KEY_DOWN);                                 // b loop.wav
    shift_key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "ZONE 2/16 ADDED");
    CHECK_EQ(int(app_engine().project().kit.tracks[0].zone_count), 2);
    CHECK(std::strcmp(app_engine().project().kit.tracks[0].sample, "/SAMPLES/A_HIT.WAV") == 0);
    CHECK(std::strcmp(zone_in_kit(1).path, "/SAMPLES/b loop.wav") == 0);
    check_layout(app, "SAMPLES, a zone added");
    // Loaded as one track of two zones.
    // (The inbox may hold an older test's layout: the load is over when nothing loads.)
    for (int i = 0; i < 6000 && (app_engine().zones_for_load(0).count != 2 ||
                                 app_storage().loading_track() >= 0 ||
                                 app_storage().samples().slot(0).state != SampleState::ready);
         i++) {
        pump();
    }
    CHECK_EQ(int(app_engine().zones_for_load(0).count), 2);
    // EDIT's SRC page says the picture is zone 1's, of two.
    key(ENAGA_KEY_F8);
    goto_edit_page(app, Page::src);
    pump(2);
    CHECK(screen_has(app, "Z1/2 A-HIT.WAV ONE"));
    check_layout(app, "EDIT SRC, a zone track's file line");
    key(ENAGA_KEY_OK);                                   // back to SAMPLES
    pump(4);
    CHECK_EQ(UiProbe::mode(app), int(Mode::samples));
    // OK on a zone track: asked first, then one file in place of both.
    // To A_HIT.WAV by its row (the first frame drawn put the cursor on the track's file).
    key(ENAGA_KEY_UP);
    key(ENAGA_KEY_UP);
    key(ENAGA_KEY_DOWN);
    CHECK_EQ(UiProbe::sample_cursor(app), 1);
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "OK AGAIN: REPLACE ALL");
    CHECK_EQ(int(app_engine().project().kit.tracks[0].zone_count), 2);
    key(ENAGA_KEY_OK);
    CHECK_EQ(int(app_engine().project().kit.tracks[0].zone_count), 0);
    CHECK(std::strcmp(app_engine().project().kit.tracks[0].sample, "/SAMPLES/A_HIT.WAV") == 0);
    // GRAIN plays one file: no zones.
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::grain));
    pump(4);
    shift_key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "ZONES: SAMPLE ONLY");
    key(ENAGA_KEY_F4);
}

TEST(ui_zones_push_d_picks_a_file_for_the_zone_and_clr_comes_back) {
    Strata &app = fresh();
    seed_sample_card();
    zone_track(2);
    zones_open();
    key(ENAGA_KEY_DOWN);                                 // zone 2
    app_engine().project_for_load().kit.tracks[0].zones[1].level = -6;
    key(ENAGA_KEY_PUSH_D);
    pump(4);
    CHECK_EQ(UiProbe::mode(app), int(Mode::samples));
    CHECK(!UiProbe::track_menu(app));
    key(ENAGA_KEY_DOWN);                                 // A_HIT.WAV
    key(ENAGA_KEY_OK);
    CHECK_EQ(UiProbe::notice(app), "ZONE 2 LOADING");
    CHECK(std::strcmp(zone_in_kit(1).path, "/SAMPLES/A_HIT.WAV") == 0);
    CHECK_EQ(int(zone_in_kit(1).level), -6);             // its sound kept
    CHECK_EQ(int(app_engine().project().kit.tracks[0].zone_count), 2);
    key(ENAGA_KEY_CLR);                                  // up to the card's top
    pump(4);
    CHECK_EQ(UiProbe::mode(app), int(Mode::samples));
    key(ENAGA_KEY_CLR);                                  // and from there back to ZONES
    pump(2);
    CHECK_EQ(UiProbe::mode(app), int(Mode::grid));
    CHECK(UiProbe::track_menu(app));
    CHECK(UiProbe::zones_view(app));
    CHECK_EQ(UiProbe::zone_cursor(app), 1);
    CHECK(screen_has(app, "> 2 ONE  A-HIT.WAV"));
    key(ENAGA_KEY_OK);
    key(ENAGA_KEY_CLR);
}

TEST(ui_samples_a_collected_track_opens_in_the_projects_own_folder) {
    Strata &app = fresh();
    seed_sample_card();
    sample_track_in_edit();
    CHECK(app_storage().request_sample_file(0, "/SAMPLES/A_HIT.WAV"));
    CHECK(app_storage().request_save_as("COLLECTED"));
    CHECK(pump_until_idle());
    for (int i = 0; i < 400 && app_storage().busy_text() != nullptr; i++) pump();
    CHECK(collect_track_local(app_engine().project().kit.tracks[0]));
    char own[kSamplePathBytes];
    CHECK(app_storage().samples_folder(own, sizeof own));

    key(ENAGA_KEY_OK);
    pump(4);
    const SampleList &list = app_storage().browse_list();
    CHECK(std::strcmp(list.folder(), own) == 0);
    CHECK_EQ(list.count(), 1);
    CHECK(std::strcmp(list.name(0), "A_HIT.WAV") == 0);
    check_layout(app, "SAMPLES in PROJECT");
    // Up from it is the top level, PROJECT first and under the cursor, not the data folder.
    key(ENAGA_KEY_CLR);
    pump(4);
    {
        enaga::Canvas canvas(g_pixels);
        app.draw(canvas);
    }
    CHECK(list.at_root());
    CHECK(std::strcmp(list.name(0), "PROJECT") == 0);
    CHECK_EQ(UiProbe::sample_cursor(app), 0);
    check_layout(app, "SAMPLES top level with PROJECT");
    key(ENAGA_KEY_OK);
    pump(4);
    CHECK(std::strcmp(list.folder(), own) == 0);
    key(ENAGA_KEY_CLR);
    pump(2);
    key(ENAGA_KEY_CLR);
    CHECK_EQ(UiProbe::mode(app), int(Mode::edit));
    key(ENAGA_KEY_F4);
}

TEST(ui_projects_menu_collect_collects_the_open_project) {
    Strata &app = fresh();
    seed_sample_card();
    CHECK(app_storage().request_sample_file(0, "/SAMPLES/A_HIT.WAV"));
    app_storage().request_save();
    CHECK(pump_until_idle());
    CHECK(!collect_track_local(app_engine().project().kit.tracks[0]));
    to_projects_page(app);
    project_menu(app, 2);
    CHECK(std::strcmp(UiProbe::notice(app), "COLLECTING") == 0);
    for (int i = 0; i < 400 && std::strcmp(UiProbe::notice(app), "SAVED 1 SAMPLE") != 0; i++) {
        pump();
    }
    CHECK(std::strcmp(UiProbe::notice(app), "SAVED 1 SAMPLE") == 0);
    CHECK(collect_track_local(app_engine().project().kit.tracks[0]));
    check_layout(app, "PROJECTS after a collect");
    project_menu(app, 2);
    for (int i = 0; i < 400 && std::strcmp(UiProbe::notice(app), "NOTHING TO COLLECT") != 0;
         i++) {
        pump();
    }
    CHECK(std::strcmp(UiProbe::notice(app), "NOTHING TO COLLECT") == 0);
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F4);
}

namespace {

// A take for PREP: 1,000 frames of silence, a square wave of +-9000 (crossing zero every 16
// frames) to frame 3,000, silence to 4,000. Loaded on track 1 as a SAMPLE track.
void prep_take() {
    static uint8_t bytes[44 + 2 * 4000];
    enaga::wav::Format format;
    format.channels = 1;
    format.rate = 48000;
    format.bits = 16;
    enaga::wav::header(bytes, format, 4000u * 2u);
    for (uint32_t f = 0; f < 4000; f++) {
        const int16_t v = f < 1000 || f >= 3000 ? 0 : ((f / 16u) % 2u == 0u ? 9000 : -9000);
        bytes[44 + 2 * f] = uint8_t(uint16_t(v) & 0xFFu);
        bytes[45 + 2 * f] = uint8_t(uint16_t(v) >> 8);
    }
    enaga::files::make_folder("/SAMPLES");
    FakeHost::the().write_file("/SAMPLES/TAKE.WAV", bytes, sizeof bytes);
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::sample));
    pump(4);
    KitTrack &kit = app_engine().project_for_load().kit.tracks[0];
    zones_clear(kit);
    CHECK(app_storage().request_sample_file(0, "/SAMPLES/TAKE.WAV"));
    CHECK(pump_until_idle());
}

const KitTrack &prep_kit() { return app_engine().project().kit.tracks[0]; }

}  // namespace

TEST(ui_prep_trims_and_normalizes_a_plain_tracks_file) {
    Strata &app = fresh();
    prep_take();
    CHECK_EQ(int(prep_kit().zone_count), 0);
    track_menu_to(kTrackPrep);
    key(ENAGA_KEY_OK);
    pump(2);
    CHECK(UiProbe::prep_view(app));
    CHECK(notice_is(app, "PREP T1 Z1"));
    // The plain track is one zone now, playing exactly as before: nothing reloads.
    CHECK_EQ(int(prep_kit().zone_count), 1);
    CHECK(zone_plays_as_file(prep_kit()));
    CHECK_EQ(UiProbe::help_screen(app), int(HelpScreen::prep));     // FUNC's help is PREP's
    check_layout(app, "PREP on a plain file");

    // push A: START to the first sound, 1,000 frames in.
    key(ENAGA_KEY_PUSH_A);
    CHECK_EQ(int(prep_kit().zones[0].start), 1000);
    CHECK(notice_is(app, "TRIMMED TO 0.020S"));
    // The first edit makes it a zone: it loads again, as one.
    CHECK(pump_until_idle());
    CHECK_EQ(int(app_engine().zones_for_load(0).count), 1);
    // push B: END past the last sound.
    key(ENAGA_KEY_PUSH_B);
    CHECK_EQ(int(prep_kit().zones[0].end), 3000);
    CHECK(notice_is(app, "END AT 0.062S"));

    // A turn of A at the whole file's view: 4,000 / 120 = 33 frames, then onto a crossing.
    app.on_encoder(0, 1);
    pump(1);
    const uint32_t start = prep_kit().zones[0].start;
    CHECK(start > 1000u && start <= 1033u + 48u);
    CHECK(start == 1033u || ((start + 1u) % 16u) == 0u);      // the last frame before a flip
    // FUNC: no snap.
    app.on_key(ENAGA_KEY_F1, true);
    app.on_encoder(0, -1);
    app.on_key(ENAGA_KEY_F1, false);
    pump(1);
    CHECK_EQ(int(prep_kit().zones[0].start), int(start) - 33);
    // START never reaches END.
    app.on_encoder(0, 200);
    pump(1);
    CHECK(prep_kit().zones[0].start < prep_kit().zones[0].end);

    // ZOOM, on C and the arrows.
    app.on_encoder(2, 1);
    CHECK_EQ(UiProbe::prep_zoom(app), 1);
    key(ENAGA_KEY_RIGHT);
    CHECK_EQ(UiProbe::prep_zoom(app), 2);
    CHECK(notice_is(app, "ZOOM X16"));
    key(ENAGA_KEY_LEFT);
    key(ENAGA_KEY_LEFT);
    key(ENAGA_KEY_LEFT);
    CHECK_EQ(UiProbe::prep_zoom(app), 0);

    // push D: NORM. The peak of 9,000 is 11.2 dB under full scale: +10.0 dB to -1 dBFS.
    app.on_encoder(0, -200);
    pump(1);
    key(ENAGA_KEY_PUSH_D);
    CHECK(notice_is(app, "NORM: READING"));
    pump(4);
    CHECK_EQ(int(prep_kit().zones[0].gain), 20);
    CHECK(notice_is(app, "NORM +10.0DB"));
    CHECK_EQ(int(app_engine().zones_for_load(0).count), 1);
    // Again: back to 0.
    key(ENAGA_KEY_PUSH_D);
    CHECK_EQ(int(prep_kit().zones[0].gain), 0);
    CHECK(notice_is(app, "GAIN 0DB"));
    // D turns GAIN by hand.
    app.on_encoder(3, 3);
    pump(1);
    CHECK_EQ(int(prep_kit().zones[0].gain), 3);
    CHECK(notice_is(app, "GAIN +1.5DB"));
    check_layout(app, "PREP after a trim");

    // push C hears it, held; again stops.
    key(ENAGA_KEY_PUSH_C);
    CHECK(notice_is(app, "HEARING"));
    key(ENAGA_KEY_PUSH_C);
    CHECK(notice_is(app, "HEAR OFF"));
    // UP / DOWN: one zone only.
    key(ENAGA_KEY_DOWN);
    CHECK(notice_is(app, "ONE ZONE ONLY"));

    // OK: back to the menu, the trim kept.
    key(ENAGA_KEY_OK);
    CHECK(!UiProbe::prep_view(app));
    CHECK(UiProbe::track_menu(app));
    CHECK(notice_is(app, "TRACK MENU"));
    CHECK_EQ(int(prep_kit().zones[0].end), 3000);
    key(ENAGA_KEY_CLR);
}

// Review 2026-11-30, proposal 6: the door from SRC. Pushing STA or LEN on EDIT opens PREP on
// the track's file, over the track menu on GRID, so CLR walks back out to GRID.
TEST(ui_prep_opens_from_edit_on_a_push_of_sta_or_len) {
    Strata &app = fresh();
    prep_take();
    key(ENAGA_KEY_F4);
    key(ENAGA_KEY_F8);
    CHECK_EQ(UiProbe::mode(app), int(Mode::edit));
    key(ENAGA_KEY_PUSH_B);                            // STA's knob
    pump(2);
    CHECK(UiProbe::prep_view(app));
    CHECK(notice_is(app, "PREP T1 Z1"));
    CHECK_EQ(UiProbe::mode(app), int(Mode::grid));
    CHECK(UiProbe::track_menu(app));
    check_layout(app, "PREP from EDIT");
    key(ENAGA_KEY_CLR);
    CHECK(!UiProbe::prep_view(app));
    CHECK(UiProbe::track_menu(app));
    key(ENAGA_KEY_CLR);
    CHECK(!UiProbe::track_menu(app));
    // LEN's knob does the same; PIT's does not (it is the note view's).
    key(ENAGA_KEY_F8);
    key(ENAGA_KEY_PUSH_C);
    pump(2);
    CHECK(UiProbe::prep_view(app));
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_F8);
    key(ENAGA_KEY_PUSH_A);
    CHECK(!UiProbe::prep_view(app));
    key(ENAGA_KEY_PUSH_A);                            // the note view back off
}

TEST(ui_prep_opens_on_the_zone_under_zones_cursor_and_clr_goes_back) {
    Strata &app = fresh();
    zone_track(3);
    zones_open();
    key(ENAGA_KEY_DOWN);
    CHECK_EQ(UiProbe::zone_cursor(app), 1);
    key(ENAGA_KEY_PUSH_C);
    CHECK(UiProbe::prep_view(app));
    CHECK_EQ(UiProbe::prep_zone(app), 1);
    CHECK(notice_is(app, "PREP T1 Z2"));
    check_layout(app, "PREP on a zone not loaded");
    // Not loaded (these files are not on the card): the markers wait, GAIN does not.
    app.on_encoder(0, 1);
    CHECK(notice_is(app, "PREP: NOT LOADED"));
    app.on_encoder(3, 2);
    CHECK_EQ(int(zone_in_kit(1).gain), 2);
    // UP / DOWN walk the zones.
    key(ENAGA_KEY_DOWN);
    CHECK_EQ(UiProbe::prep_zone(app), 2);
    key(ENAGA_KEY_DOWN);
    CHECK_EQ(UiProbe::prep_zone(app), 0);
    CHECK(notice_is(app, "PREP Z1"));
    key(ENAGA_KEY_CLR);
    CHECK(!UiProbe::prep_view(app));
    CHECK(UiProbe::zones_view(app));
    CHECK_EQ(UiProbe::zone_cursor(app), 0);           // where PREP was last
    key(ENAGA_KEY_OK);
    key(ENAGA_KEY_CLR);
}

TEST(ui_prep_clr_presses_on_the_way_out_never_remove_a_zone) {
    // Review 2026-11-30, B1 and proposal 5: CLR out of PREP lands on ZONES, where CLR twice used
    // to remove the zone under the cursor. CLR is back on every sample screen now, so a run of
    // CLRs walks out, PREP to ZONES to the track menu to GRID, and removes nothing.
    Strata &app = fresh();
    zone_track(3);
    zones_open();
    key(ENAGA_KEY_DOWN);
    key(ENAGA_KEY_PUSH_C);
    CHECK(UiProbe::prep_view(app));
    key(ENAGA_KEY_CLR);                               // out of PREP, onto ZONES
    CHECK(UiProbe::zones_view(app));
    CHECK(notice_is(app, "ZONES"));
    key(ENAGA_KEY_CLR);
    CHECK(!UiProbe::zones_view(app));
    CHECK(UiProbe::track_menu(app));
    CHECK(notice_is(app, "TRACK MENU"));
    key(ENAGA_KEY_CLR);
    pump(2);
    CHECK(!UiProbe::track_menu(app));
    CHECK_EQ(int(app_engine().project().kit.tracks[0].zone_count), 3);
}

TEST(ui_prep_confirmations_lapse_after_two_seconds) {
    // Review 2026-11-30, B2: B AGAIN: REMOVE on SLICE and OK AGAIN: WRITE stayed armed until
    // another key; every confirmation lasts 2 s (docs/CONTROLS.md, rule 5).
    Strata &app = fresh();
    prep_take();
    post_cmd_track_param(0, kSlcParam, 0);
    pump(2);
    track_menu_to(kTrackPrep);
    key(ENAGA_KEY_OK);
    pump(2);
    key(ENAGA_KEY_SELECT_RIGHT);                      // SLICE
    key(ENAGA_KEY_OK);
    pump(1);
    CHECK_EQ(int(prep_kit().slice_man.count), 1);
    key(ENAGA_KEY_PUSH_B);
    CHECK(notice_is(app, "B AGAIN: REMOVE"));
    g_ms += 2500;
    pump(2);
    key(ENAGA_KEY_PUSH_B);
    pump(1);
    CHECK_EQ(int(prep_kit().slice_man.count), 1);     // asked again, not removed
    CHECK(notice_is(app, "B AGAIN: REMOVE"));
    key(ENAGA_KEY_PUSH_B);
    pump(1);
    CHECK_EQ(int(prep_kit().slice_man.count), 0);
    key(ENAGA_KEY_SELECT_RIGHT);                      // WRITE
    key(ENAGA_KEY_OK);
    CHECK(notice_is(app, "OK AGAIN: WRITE"));
    CHECK(screen_has(app, "OK AGAIN: WRITE"));
    g_ms += 2500;
    pump(2);
    CHECK(!screen_has(app, "OK AGAIN: WRITE"));
    key(ENAGA_KEY_OK);
    CHECK(notice_is(app, "OK AGAIN: WRITE"));         // asked again, nothing written
    CHECK(!app_storage().prep_writing());
    key(ENAGA_KEY_CLR);                               // back, the OK dropped with it
    CHECK(!UiProbe::prep_view(app));
    CHECK(!app_storage().prep_writing());
    key(ENAGA_KEY_CLR);
    post_track(Cmd::set_slice_mode, 0, kSliceEqual);
    pump(2);
}

TEST(ui_prep_slice_ok_chops_only_while_push_c_plays_the_slice) {
    // Review 2026-11-30, B3: the playhead mark shows whenever the track plays, but OK chops only
    // while push C's slice sounds (docs/DESIGN_NOTES.md, "Chop"). With the pattern playing the
    // track and no push C, OK adds halfway, so points can be placed while the beat runs.
    Strata &app = fresh();
    prep_take();
    post_cmd_track_param(0, kSlcParam, 0);
    pump(2);
    track_menu_to(kTrackPrep);
    key(ENAGA_KEY_OK);
    pump(2);
    key(ENAGA_KEY_SELECT_RIGHT);                      // SLICE, no push C
    note_on_track_1();                                // as the pattern or a pad plays it
    pump(8);
    CHECK(app_engine().status().wave[0].read().frame > 0);
    key(ENAGA_KEY_OK);
    pump(1);
    CHECK(notice_is(app, "POINT 1 ADDED"));
    CHECK_EQ(int(prep_kit().slice_man.at[0]), 1999);  // halfway, onto its crossing
    CHECK(FakeHost::the().last_log() == nullptr ||
          std::strstr(FakeHost::the().last_log(), " chop") == nullptr);
    key(ENAGA_KEY_OK);
    key(ENAGA_KEY_CLR);
    post_track(Cmd::set_slice_mode, 0, kSliceEqual);
    pump(2);
}

TEST(ui_prep_slice_places_moves_snaps_and_removes_points_by_hand) {
    Strata &app = fresh();
    prep_take();
    post_cmd_track_param(0, kSlcParam, 0);            // SLC 1: one slice, no cut
    pump(2);
    CHECK_EQ(int(app_engine().params(0).v[kSlcParam]), 0);
    track_menu_to(kTrackPrep);
    key(ENAGA_KEY_OK);
    pump(2);
    key(ENAGA_KEY_SELECT_RIGHT);
    CHECK_EQ(UiProbe::prep_page(app), 1);
    CHECK(notice_is(app, "PREP SLICE"));
    check_layout(app, "PREP SLICE, EVEN");
    // SLC 1, EVEN: no point to walk.
    key(ENAGA_KEY_RIGHT);
    CHECK(notice_is(app, "NO POINT: OK ADDS"));
    app.on_encoder(1, 1);
    CHECK(notice_is(app, "ON TRIM: B AND D"));

    // OK: halfway, 2,000, onto the crossing just before (the square flips at 2,000).
    key(ENAGA_KEY_OK);
    pump(1);
    CHECK(notice_is(app, "POINT 1 ADDED"));
    CHECK_EQ(int(prep_kit().slice_mode), int(kSliceMan));
    CHECK_EQ(int(prep_kit().slice_man.count), 1);
    CHECK_EQ(int(prep_kit().slice_man.at[0]), 1999);
    CHECK_EQ(int(prep_kit().slice_man.file_frames), 4000);
    CHECK_EQ(UiProbe::prep_point(app), 0);
    CHECK_EQ(static_cast<const Sampler *>(app_engine().machine(0))->slice_count(), 2);
    // The plain file still plays as itself: slicing is not a zone edit.
    CHECK(zone_plays_as_file(prep_kit()));

    // turn A: a column (33 frames) on, onto a crossing.
    app.on_encoder(0, 1);
    pump(1);
    const uint32_t moved = prep_kit().slice_man.at[0];
    CHECK(moved > 1999u && moved <= 1999u + 33u + 48u);
    // OK again: halfway from the point to the end.
    key(ENAGA_KEY_OK);
    pump(1);
    CHECK(notice_is(app, "POINT 2 ADDED"));
    CHECK_EQ(int(prep_kit().slice_man.count), 2);
    CHECK_EQ(UiProbe::prep_point(app), 1);
    CHECK(prep_kit().slice_man.at[1] > moved);
    check_layout(app, "PREP SLICE, MAN");
    // LEFT walks back; push B twice removes (CLR is back on every sample screen).
    key(ENAGA_KEY_LEFT);
    CHECK_EQ(UiProbe::prep_point(app), 0);
    key(ENAGA_KEY_RIGHT);
    key(ENAGA_KEY_PUSH_B);
    CHECK(notice_is(app, "B AGAIN: REMOVE"));
    CHECK_EQ(int(prep_kit().slice_man.count), 2);
    key(ENAGA_KEY_PUSH_B);
    pump(1);
    CHECK(notice_is(app, "POINT 2 REMOVED"));
    CHECK_EQ(int(prep_kit().slice_man.count), 1);
    CHECK_EQ(UiProbe::prep_point(app), 0);

    // push A: onto the nearest hit the loader found (here, one put there by hand).
    SlicePoints &hits = app_engine().slices_for_load(0);
    hits.count = 0;
    key(ENAGA_KEY_PUSH_A);
    CHECK(notice_is(app, "NO HITS FOUND"));
    hits.count = 1;
    hits.at[0] = 1500;
    key(ENAGA_KEY_PUSH_A);
    pump(1);
    CHECK(notice_is(app, "SNAP TO HIT"));
    CHECK_EQ(int(prep_kit().slice_man.at[0]), 1500);

    // push D: EVEN, AUTO, and MAN again with the same points.
    key(ENAGA_KEY_PUSH_D);
    pump(1);
    CHECK(notice_is(app, "SLICES EVEN 1"));
    CHECK_EQ(int(prep_kit().slice_mode), int(kSliceEqual));
    key(ENAGA_KEY_PUSH_D);
    pump(1);
    CHECK(notice_is(app, "SLICES AUTO 1"));
    key(ENAGA_KEY_PUSH_D);
    pump(1);
    CHECK(notice_is(app, "SLICES MAN 2"));
    CHECK_EQ(int(prep_kit().slice_man.at[0]), 1500);

    // push C hears the slice at the point (C#4); OK while it plays chops at the playhead.
    key(ENAGA_KEY_PUSH_C);
    CHECK(notice_is(app, "HEARING"));
    pump(8);
    const int32_t head = app_engine().status().wave[0].read().frame;
    CHECK(head > 1500);
    key(ENAGA_KEY_OK);
    pump(1);
    CHECK(notice_is(app, "POINT 2 ADDED"));
    CHECK(FakeHost::the().last_log() != nullptr &&
          std::strstr(FakeHost::the().last_log(), " chop") != nullptr);
    CHECK(prep_kit().slice_man.at[1] > 1500u);
    key(ENAGA_KEY_PUSH_C);
    CHECK(notice_is(app, "HEAR OFF"));

    // The screen key back to TRIM, and OK out.
    key(ENAGA_KEY_SELECT_LEFT);
    CHECK_EQ(UiProbe::prep_page(app), 0);
    CHECK(notice_is(app, "PREP TRIM"));
    key(ENAGA_KEY_OK);
    CHECK(!UiProbe::prep_view(app));
    key(ENAGA_KEY_CLR);
    post_track(Cmd::set_slice_mode, 0, kSliceEqual);
    pump(2);
}

TEST(ui_prep_write_asks_twice_and_puts_the_new_file_on_the_track) {
    Strata &app = fresh();
    prep_take();
    track_menu_to(kTrackPrep);
    key(ENAGA_KEY_OK);
    pump(2);
    key(ENAGA_KEY_PUSH_A);                            // START to the sound, 1,000 in
    CHECK(pump_until_idle());
    key(ENAGA_KEY_SELECT_RIGHT);
    key(ENAGA_KEY_SELECT_RIGHT);
    CHECK_EQ(UiProbe::prep_page(app), 2);
    CHECK(notice_is(app, "PREP WRITE"));
    key(ENAGA_KEY_SELECT_RIGHT);                      // the last page
    CHECK_EQ(UiProbe::prep_page(app), 2);
    check_layout(app, "PREP WRITE");
    app.on_encoder(0, 1);
    CHECK(notice_is(app, "WRITE: OK TWICE"));
    key(ENAGA_KEY_OK);
    CHECK(notice_is(app, "OK AGAIN: WRITE"));
    check_layout(app, "PREP WRITE, asked");
    key(ENAGA_KEY_LEFT);                              // any other key drops the OK
    CHECK(notice_is(app, "WRITE: OK TWICE"));
    CHECK(UiProbe::prep_view(app));
    key(ENAGA_KEY_OK);
    key(ENAGA_KEY_OK);
    CHECK(notice_is(app, "WRITING"));
    CHECK(pump_until_idle());
    pump(4);
    CHECK(notice_is(app, "WROTE TAKE-E1.WAV"));
    // The zone plays the new file from its start, and PREP shows it.
    CHECK(std::strstr(prep_kit().zones[0].path, "TAKE-E1.WAV") != nullptr);
    CHECK_EQ(int(prep_kit().zones[0].start), 0);
    CHECK(UiProbe::prep_view(app));
    pump(4);
    PrepPcm pcm;
    CHECK(app_storage().zone_pcm(0, 0, pcm));
    CHECK_EQ(int(pcm.frames), 3000);
    // CLR leaves, as on TRIM.
    key(ENAGA_KEY_CLR);
    CHECK(!UiProbe::prep_view(app));
    key(ENAGA_KEY_CLR);
}

TEST(ui_prep_slice_is_not_for_zones) {
    Strata &app = fresh();
    zone_track(3);
    zones_open();
    key(ENAGA_KEY_PUSH_C);
    CHECK(UiProbe::prep_view(app));
    // The screen key goes past SLICE, straight to WRITE, and back to TRIM.
    key(ENAGA_KEY_SELECT_RIGHT);
    CHECK(notice_is(app, "PREP WRITE"));
    CHECK_EQ(UiProbe::prep_page(app), 2);
    key(ENAGA_KEY_SELECT_LEFT);
    CHECK_EQ(UiProbe::prep_page(app), 0);
    key(ENAGA_KEY_CLR);
    key(ENAGA_KEY_OK);
    key(ENAGA_KEY_CLR);
}

TEST(ui_prep_says_sample_only_and_no_sample) {
    Strata &app = fresh();
    post_track(Cmd::set_machine, 0, uint8_t(MachineId::kick));
    pump(4);
    track_menu_to(kTrackPrep);
    key(ENAGA_KEY_OK);
    CHECK(!UiProbe::prep_view(app));
    CHECK(notice_is(app, "PREP: SAMPLE ONLY"));
    zone_track(0);
    track_menu_to(kTrackPrep);
    key(ENAGA_KEY_OK);
    CHECK(!UiProbe::prep_view(app));
    CHECK(notice_is(app, "PREP: NO SAMPLE"));
    key(ENAGA_KEY_CLR);
}

// --- BENCH (core/bench.hpp, app/ui_bench.hpp) --------------------------------------------------

namespace {

constexpr const char *kBenchPath = "/ENAGA/DATA/STRATA/BENCH.TXT";

// Run a BENCH to its end the way the unit does, a block at a time: the fake clock does not move
// by itself, so each block moves it a sixteenth on, and the load the engine reads each block is
// set from the case being played, so every case's figures are known. Returns the blocks it took;
// `stop_in_case` >= 0 presses CLR once that case has been measuring for a while.
int run_bench(Strata &app, int stop_in_case = -1) {
    FakeHost &host = FakeHost::the();
    int blocks = 0;
    int measuring = 0;
    for (; blocks < 200000 && UiProbe::bench_running(app); blocks++) {
        const int c = UiProbe::bench_case(app);
        host.set_audio_load(uint32_t(200 + 10 * c + (blocks % 2)));   // x.0 and x.1, alternating
        if (host.running()) host.set_position(host.position() + kTicksPerSixteenth);
        if (stop_in_case >= 0 && c == stop_in_case && host.running() &&
            host.position() > 2 * kTicksPerBar && ++measuring == 3) {
            key(ENAGA_KEY_CLR);
        }
        pump();
    }
    return blocks;
}

bool bench_file(char *text, uint32_t max) {
    const int32_t n = FakeHost::the().read_file(kBenchPath, text, max - 1);
    if (n < 0) return false;
    text[n] = '\0';
    return true;
}

}  // namespace

TEST_WEIGHTED(ui_bench_plays_every_case_writes_the_file_and_gives_the_project_back, 20) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    host.remove_file(kBenchPath);

    // The user's project, with an edit not yet saved: a trig on track 1's third step.
    step_down(2);
    step_up(2);
    pump(2);
    CHECK(trig_at(0, 2));
    CHECK(app_storage().dirty());

    setup_page(app, true);
    app.on_encoder(3, -6);                       // D: two bars a case
    CHECK_EQ(UiProbe::bench_bars(app), 2);
    CHECK(notice_is(app, "BENCH 2 BARS"));
    key(ENAGA_KEY_OK);
    CHECK(notice_is(app, "OK AGAIN: BENCH"));
    CHECK(!UiProbe::bench_running(app));
    key(ENAGA_KEY_OK);
    CHECK(UiProbe::bench_running(app));

    // While it runs: a save asked for writes nothing (the factory project must not land on the
    // card), and every key but CLR says so and does nothing.
    pump(200);                                  // past the snapshot's banner and into the run
    const uint32_t saves = app_storage().saves_done();
    app_storage().request_save();
    key(ENAGA_KEY_F4);
    CHECK(notice_is(app, "BENCH: CLR STOPS"));
    CHECK(UiProbe::project_setup(app));
    app.on_encoder(0, 3);
    CHECK(notice_is(app, "BENCH: CLR STOPS"));

    run_bench(app);
    CHECK(!UiProbe::bench_running(app));
    CHECK(!host.running());
    CHECK_EQ(app_storage().saves_done(), saves);

    // The file: every case, at the loads it was fed (200 + 10 per case, and .1 every other block).
    char text[1024];
    CHECK(bench_file(text, sizeof text));
    CHECK(std::strstr(text, "STRATA BENCH\nBUILD GCC  DEVICE ") == text);
    CHECK(std::strstr(text, "BARS 2 EACH\n") != nullptr);
    CHECK(std::strstr(text, "A01   20.1  20.1  20.1  ") != nullptr);
    CHECK(std::strstr(text, "A04   21.1  21.1  21.1  ") != nullptr);
    CHECK(std::strstr(text, "GEN   24.1  24.1  24.1  ") != nullptr);
    CHECK(std::strstr(text, "SKIPPED") == nullptr);

    // And the project as it was, the unsaved edit still unsaved.
    CHECK(trig_at(0, 2));
    CHECK(app_storage().dirty());
    CHECK(notice_is(app, "BENCH DONE"));
    setup_page(app, false);
}

TEST_WEIGHTED(ui_bench_stopped_by_clr_keeps_what_it_measured, 10) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    host.remove_file(kBenchPath);
    step_down(4);
    step_up(4);
    pump(2);
    setup_page(app, true);
    app.on_encoder(3, -6);
    key(ENAGA_KEY_OK);
    key(ENAGA_KEY_OK);
    run_bench(app, 1);                             // CLR during A04
    CHECK(!UiProbe::bench_running(app));
    CHECK(!host.running());
    char text[1024];
    CHECK(bench_file(text, sizeof text));
    CHECK(std::strstr(text, "A01   20.1") != nullptr);
    CHECK(std::strstr(text, "A04   SKIPPED\n") != nullptr);
    CHECK(std::strstr(text, "GEN   SKIPPED\n") != nullptr);
    CHECK(trig_at(0, 4));
    CHECK(notice_is(app, "BENCH STOPPED"));
    setup_page(app, false);
}

TEST(ui_bench_refuses_what_it_cannot_measure) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    setup_page(app, true);

    // A running transport: stop first.
    host.set_running(true);
    key(ENAGA_KEY_OK);
    key(ENAGA_KEY_OK);
    CHECK(notice_is(app, "BENCH: STOP FIRST"));
    CHECK(!UiProbe::bench_running(app));
    host.set_running(false);

    // An outside clock: STRATA could neither start the cases nor time them.
    host.set_source(ENAGA_CLOCK_MIDI);
    g_ms += 5000;
    pump();
    key(ENAGA_KEY_OK);
    key(ENAGA_KEY_OK);
    CHECK(notice_is(app, "BENCH: EXT CLOCK"));
    CHECK(!UiProbe::bench_running(app));
    host.set_source(ENAGA_CLOCK_INTERNAL);

    // No card: nowhere for the snapshot or the file.
    app.on_card(false);
    g_ms += 5000;
    pump();
    key(ENAGA_KEY_OK);
    key(ENAGA_KEY_OK);
    CHECK(notice_is(app, "BENCH: NO CARD"));
    CHECK(!UiProbe::bench_running(app));
    app.on_card(true);

    // D's bars stop at their ends.
    app.on_encoder(3, -40);
    CHECK_EQ(UiProbe::bench_bars(app), kBenchBarsMin);
    app.on_encoder(3, +40);
    CHECK_EQ(UiProbe::bench_bars(app), kBenchBarsMax);
    setup_page(app, false);
}

TEST(ui_layout_bench_running) {
    Strata &app = fresh();
    setup_page(app, true);
    check_layout(app, "SETUP BENCH IDLE");
    key(ENAGA_KEY_OK);
    key(ENAGA_KEY_OK);
    CHECK(UiProbe::bench_running(app));
    check_layout(app, "SETUP BENCH SAVING");
    // Into the second case's measured bars, with the first case's line drawn.
    FakeHost &host = FakeHost::the();
    for (int i = 0; i < 100000 && !(UiProbe::bench_case(app) == 1 && host.running() &&
                                    host.position() > 2 * kTicksPerBar);
         i++) {
        if (host.running()) host.set_position(host.position() + kTicksPerSixteenth);
        host.set_audio_load(300);
        pump();
    }
    CHECK_EQ(UiProbe::bench_case(app), 1);
    check_layout(app, "SETUP BENCH MEASURING");
    key(ENAGA_KEY_CLR);
    run_bench(app);
    CHECK(!UiProbe::bench_running(app));
    setup_page(app, false);
}

// --- the PERF lane (core/perflane.hpp) ------------------------------------------------------

TEST(ui_a_lane_move_is_said_picks_its_effect_and_value_takes_over_from_it) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    Project &incoming = app_engine().project_for_load();
    incoming.settings.chain_length = 1;
    incoming.chain[0] = ChainEntry{0, 0, 1, 0};
    for (int i = 1; i < kChainEntries; i++) incoming.chain[i] = ChainEntry{};
    for (int i = 0; i < kChainEntries; i++) incoming.chain_extra[i] = SectionExtra{};
    perf_lane_clear(incoming.perf_lane);
    PerfMove fx;
    fx.kind = uint8_t(MoveKind::fx);
    fx.a = uint8_t(PerfFx::noise_riser);
    fx.b = 127;
    fx.len = 4;
    CHECK(perf_lane_add(incoming.perf_lane, fx));
    PerfMove energy;
    energy.kind = uint8_t(MoveKind::energy);
    energy.at = 8;
    energy.a = section_energy_byte(-20);
    CHECK(perf_lane_add(incoming.perf_lane, energy));
    post_cmd(Cmd::project_loaded);
    pump(2);
    host.set_running(true);
    host.deliver_tick(0, 0);
    pump();
    post_cmd(Cmd::set_chain, 1);
    pump(2);
    for (uint32_t t = 1; t <= 4 * 24 + 1; t += 6) {
        host.deliver_tick(t, 0);
        pump();
    }
    CHECK_EQ(UiProbe::notice(app), "LANE NOISE RISER 127");
    CHECK(std::strlen(UiProbe::notice(app)) <= 21);
    CHECK(UiProbe::perf_picked(app) == PerfFx::noise_riser);
    CHECK(app_engine().perf_fx() == PerfFx::noise_riser);
    CHECK_EQ(int(app_engine().perf_amount()), 127);

    // VALUE turns the effect the lane brought up, from where the lane left it.
    app.on_encoder(4, -5);
    pump(2);
    CHECK_EQ(int(app_engine().perf_amount()), 117);

    for (uint32_t t = 4 * 24 + 6; t <= 8 * 24; t += 6) {
        host.deliver_tick(t, 0);
        pump();
    }
    CHECK_EQ(UiProbe::notice(app), "LANE ENERGY -20");
    CHECK_EQ(int(app_engine().energy()), -20);

    post_cmd(Cmd::set_chain, 0);
    post_cmd(Cmd::perf_fx, 0, 0);
    post_cmd(Cmd::set_energy, 0);
    host.set_running(false);
    pump(2);
}

// Several moves on one step land in one audio block, and the screen says the last. What the
// others set still reaches the UI: the effect the lane picked (VALUE turns it) and LIVE RND's
// unit and tracks, not only when theirs was the last move.
TEST(ui_moves_on_one_step_all_reach_the_knobs_the_ui_keeps) {
    Strata &app = fresh();
    FakeHost &host = FakeHost::the();
    Project &incoming = app_engine().project_for_load();
    incoming.settings.chain_length = 1;
    incoming.chain[0] = ChainEntry{0, 0, 1, 0};
    for (int i = 1; i < kChainEntries; i++) incoming.chain[i] = ChainEntry{};
    for (int i = 0; i < kChainEntries; i++) incoming.chain_extra[i] = SectionExtra{};
    perf_lane_clear(incoming.perf_lane);
    PerfMove fx;
    fx.kind = uint8_t(MoveKind::fx);
    fx.at = 4;
    fx.a = uint8_t(PerfFx::echo_riser);
    fx.b = 90;
    CHECK(perf_lane_add(incoming.perf_lane, fx));
    PerfMove rnd;
    rnd.kind = uint8_t(MoveKind::live_rnd);
    rnd.at = 4;
    rnd.a = 4;
    rnd.b = 0x0C;
    CHECK(perf_lane_add(incoming.perf_lane, rnd));
    PerfMove energy;
    energy.kind = uint8_t(MoveKind::energy);
    energy.at = 4;
    energy.a = section_energy_byte(10);
    CHECK(perf_lane_add(incoming.perf_lane, energy));
    post_cmd(Cmd::project_loaded);
    pump(2);
    host.set_running(true);
    host.deliver_tick(0, 0);
    pump();
    post_cmd(Cmd::set_chain, 1);
    pump(2);
    host.deliver_tick(4 * 24, 0);
    pump(2);
    CHECK_EQ(UiProbe::notice(app), "LANE ENERGY +10");    // the last of the three
    CHECK(app_engine().perf_fx() == PerfFx::echo_riser);
    CHECK(UiProbe::perf_picked(app) == PerfFx::echo_riser);
    CHECK_EQ(UiProbe::rnd_unit(app), 4);
    CHECK_EQ(int(app_engine().live_rnd_unit()), 4);

    post_cmd(Cmd::set_chain, 0);
    post_cmd(Cmd::perf_fx, 0, 0);
    post_cmd(Cmd::set_energy, 0);
    post_cmd(Cmd::set_live_rnd, kLiveRndOff, kLiveRndAllTracks);
    host.set_running(false);
    pump(2);
}
