// A fake Enaga, so app/ can be host-tested.
//
// ## Why this exists
//
// `app/` is about 5,000 lines -- the engine, the card protocols and every gesture the instrument
// has -- and until this file it had NO tests at all. `host/Makefile` compiled `core/` and `dsp/`
// only, so the whole of `app/` was verified by two things: that it compiles for the C674x, and
// four emulator scenarios that can press one key (`emulate.py` exposes `--key` and nothing else:
// no pads, no encoders). A review of `app/` found ten bugs, three of which a mechanical test of
// `effective_` after each command would have caught on the day they were written.
//
// ## Why it is small
//
// Enaga's C++ API is header-only: every call in <enaga/app.hpp>, <enaga/clock.hpp> and
// <enaga/files.hpp> is an inline function over `enaga::host()`, which returns a reference to one
// plain C struct of 38 function pointers (<enaga/abi.h>) and is "defined by the app runtime".
// `host/Makefile` does not link Enaga's `runtime.cpp`, so this file can define it instead and
// nothing clashes. No #ifdef reaches production code, and `app/` is compiled for the tests
// exactly as it is compiled for the device.
//
// Of the 38 pointers, twelve do real work here -- the clock, six file calls, the log -- and the
// rest are safe no-ops. That is the entire surface `app/` touches.
//
// ## What it gives that the emulator cannot
//
// **A programmable clock.** `deliver_tick(24, 37)` says "tick 24 falls on frame 37 of the next
// block", which is how micro-timing, ratchets and swing are actually specified, and an assertion
// can then be exact instead of a listen. The emulator has one real clock and no way to steer it.
//
// **Held asynchrony.** A `files::load` does not complete until `complete_loads()` is called, so a
// test can hold a project load in flight and check what the app refuses meanwhile. That is the
// shape of a bug this review found (PLAY during a load reads pattern memory mid-rewrite) and
// there is no way to produce it in the emulator on purpose.
//
// **Failure injection.** No card, a full card, a missing file, a card that fails mid-read. Every
// refusal path in `app/storage.cpp` is reachable, which on real hardware needs someone pulling an
// SD card at the right moment.
//
// ## The rules it keeps
//
// It is a FAKE, not a mock: it has working behaviour (a card that stores bytes, a clock that
// advances) rather than recorded expectations. Tests assert on what the app did to it.
//
// It obeys the ABI's contracts, because a fake that is more forgiving than the real thing tests
// nothing: paths are rejected the way <enaga/abi.h> says (not absolute, "." or "..", too long),
// at most ENAGA_FILES_OPEN handles exist at once, `file_read_all` returns ENAGA_FILE_TOO_BIG
// rather than truncating, and a file call made from the audio context returns
// ENAGA_FILE_WRONG_CONTEXT.
#pragma once

#include <cstdint>

#include <enaga/abi.h>

namespace strata::test {

// The fake. One instance, because `enaga::host()` takes no argument and the real one is a
// singleton too; `reset()` is what separates one test from the next.
class FakeHost {
public:
    static FakeHost &the();

    // Forget everything: the card, the clock, the queued ticks, the counters. Every test that
    // touches app/ starts with this, or it inherits the last one's card.
    void reset();

    // --- the clock --------------------------------------------------------
    //
    // `source` is ENAGA_CLOCK_INTERNAL, _MIDI or _SYNC. Under MIDI and SYNC the transport calls
    // are REFUSED, exactly as the real clock refuses them, which is the behaviour CLAUDE.md
    // requires STRATA to handle and which nothing has ever exercised.

    void set_source(uint32_t source);
    void set_tempo(float bpm);                 // whatever the source, as a measured tempo would be
    void set_running(bool running);            // without going through clock_control
    void set_position(uint32_t ticks, float fraction = 0.0f);

    bool running() const { return clock_.running != 0; }
    float tempo() const { return clock_.tempo; }
    uint32_t position() const { return clock_.position; }

    // Queue a tick for the NEXT block. `clock_ticks` hands the queue out once and empties it, so
    // a block that is not given ticks reports none -- which is the common case and the one a
    // scheduler bug hides in.
    void deliver_tick(uint32_t tick, uint32_t frame);

    // Queue `count` ticks `step` apart starting at `first`, spread over a block of `frames`.
    // The shorthand for "play normally for a block".
    void deliver_ticks(uint32_t first, uint32_t count, uint32_t step, uint32_t frames);

    int ticks_pending() const { return tick_count_; }

    // How many times the app asked the transport to do something: ENAGA_CLOCK_START, _STOP,
    // _CONTINUE, _LOCATE, _TEMPO. `control_value` is the last value passed with that command.
    int control_calls(uint32_t command) const;
    int32_t control_value(uint32_t command) const;

    // --- the card ---------------------------------------------------------

    void set_card(bool present);               // false: every file call gives ENAGA_FILE_NO_CARD
    void set_full(bool full);                  // true: writes give ENAGA_FILE_FULL
    void set_read_error(bool fail);            // true: reads give ENAGA_FILE_CARD_ERROR
    void set_audio_context(bool in_audio);     // true: file calls give ENAGA_FILE_WRONG_CONTEXT
    // true: `files::save` into a folder nobody made gives ENAGA_FILE_NOT_FOUND, as a FAT driver
    // does (FatFs answers FR_NO_PATH). Off by default, because the ABI comment does not say what
    // Enaga's own save does with a missing parent -- so this is the strict reading, opted into by
    // the tests that check STRATA makes its folders before it writes into them. The data folder
    // counts as existing: Enaga names it, and STRATA's settings live there.
    void set_require_folders(bool require);

    // Seed or inspect the card directly, without going through the app.
    bool write_file(const char *path, const void *data, uint32_t bytes);
    // A folder put on the card as a PC would, anywhere: not through the app's write rule.
    bool seed_folder(const char *path);
    // A file of `bytes`, to be filled in place through the pointer returned (nullptr when the
    // card has no room). For files too big for any buffer a test could hold.
    uint8_t *create_file(const char *path, uint32_t bytes);
    int32_t read_file(const char *path, void *out, uint32_t max) const;

    // The first `max` bytes, however big the file is. `read_file` mirrors the ABI and refuses a
    // buffer smaller than the file (ENAGA_FILE_TOO_BIG), which is right for the app and useless
    // for a test that wants to look at a 44-byte header on a 5 MiB take.
    int32_t read_prefix(const char *path, void *out, uint32_t max) const;
    bool has_file(const char *path) const;
    int32_t file_bytes(const char *path) const;   // -1 when there is no such file
    bool remove_file(const char *path);
    int file_count() const { return count_; }
    const char *file_name(int index) const;       // for "which files did a save write?"

    // How many times each file call was made, so a test can assert that a save wrote TEN files
    // and not nine, or that a clean project wrote none at all.
    int saves() const { return saves_; }
    int loads() const { return loads_; }
    int read_alls() const { return read_alls_; }
    int folders_made() const { return folders_made_; }

    // --- the audio input (enaga::system::input) and headphones ----------------
    //
    // The route last chosen, -1 before any; `set_input_result` makes the next calls answer as the
    // codec would (-1 unknown source or level, -2 no answer). Headphones are out by default.
    int input_source() const { return input_source_; }
    int input_level() const { return input_level_; }
    int input_calls() const { return input_calls_; }
    void set_input_result(int32_t result) { input_result_ = result; }
    void set_headphones(bool in) { headphones_ = in; }

    // --- streams (files::Stream, playback only) -----------------------------
    //
    // A playback stream reads the card's file from its offset. It reports FILLING for the
    // first `set_stream_fill_polls` status calls after an open, and reads nothing meanwhile, as
    // a ring that has not yet been full; `set_stream_stall` makes every read come back empty, as
    // a card that cannot keep up. Recording streams are JAM REC's (below); STRATA writes takes with
    // files::save.
    void set_stream_fill_polls(int polls) { stream_fill_polls_ = polls; }
    void set_stream_stall(bool stall) { stream_stall_ = stall; }
    // At most this many bytes per read (0: no limit), as a ring that holds less than was asked
    // for: a frame then arrives split across two reads.
    void set_stream_read_limit(uint32_t bytes) { stream_read_limit_ = bytes; }
    // A recording stream (stream_create) writes straight into a file of `set_record_room` bytes
    // (default 4 MiB), the reserved header included: past that the card is FULL, as Enaga says it
    // in the stream's state, and writes take nothing. `set_stream_stall` makes writes take
    // nothing too, as a ring the card has not emptied. Closing writes the header over the start.
    void set_record_room(uint32_t bytes) { record_room_ = bytes; }
    int records_made() const { return records_made_; }
    int stream_opens() const { return stream_opens_; }
    int streams_open() const;
    uint32_t last_stream_offset() const { return last_stream_offset_; }

    // --- held asynchrony --------------------------------------------------
    //
    // `file_load` queues its completion instead of calling `done` straight away, so a load is in
    // flight until a test says otherwise. The real host completes from its main loop, which is
    // the same ordering: never inside the call.

    int pending_loads() const { return pending_; }
    void complete_loads();                     // fire every queued completion, oldest first
    void fail_pending_loads(int32_t error);    // fire them with an error instead

    // --- the panel --------------------------------------------------------

    const char *last_log() const { return log_[0] == '\0' ? nullptr : log_; }
    int log_lines() const { return log_lines_; }
    bool logged(const char *text) const;       // did any line equal this?

    int leds_set() const { return leds_; }
    // The last level each LED was set to, red, green, blue. NOT cleared by reset(): the app's
    // LED shadow sends only changes, so the panel's state is whatever was last sent -- as on the
    // unit, where an LED keeps its level until told otherwise.
    struct LedLevel { uint8_t r, g, b; };
    LedLevel led(int address) const { return led_level_[address]; }
    void set_audio_load(uint32_t per_mille);   // what enaga::audio_load() reports
    // What enaga::audio_load_average() reports. Until set, it follows set_audio_load (a steady
    // load averages to itself); reset() goes back to following.
    void set_audio_load_average(uint32_t per_mille);
    // enaga::audio_overruns() counts up from the app's start and never goes back, so the fake
    // only adds to it, and reset() leaves it: an engine that remembers the last count must never
    // see it fall.
    void add_audio_overruns(uint32_t blocks) { audio_overruns_ += blocks; }
    uint32_t audio_overruns() const { return audio_overruns_; }
    void set_device(uint32_t device);          // what enaga::system::device() reports; 0 after reset

    // Every `Canvas::text` call since the last `clear_text()`, in order. The real host draws the
    // string with Enaga's 5 x 7 font; this one only records it, so a test can check where text
    // lands (tests/test_ui.cpp's layout checks) without a copy of the font's bitmaps.
    // The small labels app/paint.hpp draws into the pixels are recorded too, marked `small`
    // (3 x 5, four pixels a character), through paint::small_text_hook.
    struct TextDraw {
        int x, y;
        uint8_t grey;
        bool small;
        int length;                            // the whole string's, even past `text`'s room
        char text[48];
    };
    static constexpr int kTextDraws = 160;
    void clear_text() { text_count_ = 0; text_dropped_ = 0; }
    int text_count() const { return text_count_; }
    int text_dropped() const { return text_dropped_; }   // calls past kTextDraws
    const TextDraw &text_draw(int index) const { return text_[index]; }

    // --- MIDI --------------------------------------------------------------
    //
    // Every message `midi_send` queued since the last `clear_midi()`, three bytes each (a
    // two-byte message is padded with 0). `set_midi_full` makes it refuse, as a full 2 KiB queue
    // does: nothing queued, -1. `set_midi_channel` is the user's MIDI CH, 0-15.
    struct MidiSent {
        uint8_t status, a, b;
    };
    static constexpr int kMidiLog = 1024;
    void clear_midi() { midi_count_ = 0; midi_refused_ = 0; }
    int midi_count() const { return midi_count_; }
    int midi_refused() const { return midi_refused_; }
    const MidiSent &midi_sent(int index) const { return midi_[index]; }
    void set_midi_full(bool full) { midi_full_ = full; }
    void set_midi_channel(uint32_t channel) { midi_channel_ = channel; }
    // Messages of this kind (0x90, 0x80, 0xB0...) on channel 1-16, optionally only `a` (note or
    // controller) when `a` >= 0.
    int midi_messages(uint8_t kind, int channel, int a = -1) const;

    // --- USB's Out 1-8 (enaga::usb) ----------------------------------------
    //
    // `set_usb_outputs(8)` is a computer recording the Multitrack device (ENAGA_USB_OUTPUTS), 0
    // none. Each `usb_send` adds into its Out's block as the firmware does, and the block is
    // kept until `clear_usb()`: frames past the first block's worth are refused, as a wrong Out
    // or a call while nobody records is ignored. `usb_sends(out)` counts the calls taken.
    static constexpr int kUsbFrames = 64;
    void set_usb_outputs(int outputs) { usb_outputs_ = outputs; }
    void clear_usb();
    int usb_sends(int out) const { return out >= 1 && out <= 8 ? usb_sends_[out - 1] : 0; }
    // Out `out`'s (1-8) frame `frame`, side 0 left or 1 right, as the sends added it up.
    float usb_sample(int out, int frame, int side) const {
        return usb_[out - 1][2 * frame + side];
    }

    // --- the background worker (enaga::worker) -------------------------------
    //
    // The job runs on a thread of its own but never beside the test: control passes by hand, one
    // side waiting while the other runs, as on the unit, where the job is a slice of Enaga's main
    // loop and never meets update(), draw() or an event. `worker_slice()` runs the job until its
    // next `yield()` or its end. Every yield gives way here, the strictest reading of Enaga's
    // 1 ms slice, so a test sees the job between any two of its steps. tests/apprig.cpp calls it
    // after each pass, as Enaga's loop runs the job where it would otherwise sleep.
    // `worker_wind_up()` is the app stopping (Enaga's apps_unload, before stop()): `yield()`
    // returns false and the job gets slices until it returns; false if it never did, and the job
    // is then abandoned, as Enaga drops it after 0.5 s. reset() winds up a job left running.
    void worker_slice();
    bool worker_wind_up(int slices = 1000);
    bool worker_active() const;
    int worker_starts() const { return worker_starts_; }
    int worker_slices() const { return worker_slices_; }

    // The struct the app sees. `enaga::host()` returns this.
    const enaga_host_t &abi() const { return abi_; }

    // --- L2CFG, for L2 HOLD (app/l2hold.hpp) ---------------------------------
    //
    // Not Enaga's: the one megamodule register STRATA writes itself, through l2cfg_read and
    // l2cfg_write (app/l2reg.cpp on the device). Here a word that keeps L2MODE and L2CC as the
    // chip does (the megamodule's number in the bits above reads back unchanged), and the count
    // of writes. reset() gives what Enaga's cache_setup leaves: L2MODE 4, all cache, not frozen.
    uint32_t l2cfg() const { return l2cfg_; }
    bool l2_frozen() const { return ((l2cfg_ >> 3) & 3u) == 1u; }
    int l2cfg_writes() const { return l2cfg_writes_; }
    void set_l2cfg(uint32_t value) { l2cfg_ = value; }
    void l2cfg_write(uint32_t value) {
        l2cfg_ = (l2cfg_ & ~0x1fu) | (value & 0x1fu);
        l2cfg_writes_++;
    }

private:
    FakeHost();
    void install();                            // fill abi_ with the trampolines below

    // --- the card's storage ---
    //
    // One arena and a table, both fixed: 4 MiB holds a whole project (a bank file is about
    // 129 KiB and there are eight) with room for a WAV or two, and there is no allocation here
    // for the same reason there is none in the app.
    // ENAGA_FILES_OPEN is an unsigned macro and this build is -Werror=sign-compare, so the
    // handle count gets a signed name rather than a cast at each of its six comparisons.
    uint32_t l2cfg_ = 0x01010004u;
    int l2cfg_writes_ = 0;

    static constexpr int kHandles = int(ENAGA_FILES_OPEN);

    // 320: the sample pack is 201 WAVs, their folders and its packs (tests/test_samplepack.cpp);
    // the ten built-in starter projects are 120 entries with their folders
    // (tests/test_starterpack.cpp); and room for the project a test has open.
    static constexpr int kMaxFiles = 320;
    // 48 MiB: a project or two, and the long WAVs the chunked loader is tested with (a file
    // bigger than the loader's 16.5 MiB staging buffer, and one past Cmd::set_sample's 24 bits).
    static constexpr uint32_t kArenaBytes = 48u << 20;
    static constexpr uint32_t kPathMax = ENAGA_FILE_PATH_MAX + 1u;

    struct Entry {
        char path[kPathMax];
        uint32_t offset;
        uint32_t bytes;
        uint32_t capacity;                     // so a rewrite in place does not move the arena
        bool folder;
    };

    struct Handle {
        bool open;
        int entry;
        uint32_t position;
        uint32_t mode;
    };

    struct FakeStream {
        bool open;
        int entry;
        uint32_t position;     // the next byte of the file a read returns, or a write fills
        uint32_t offset;       // where it was opened; a recording's reserved header bytes
        int fill_polls;        // status calls left that say FILLING
        bool record;           // made by stream_create
        int32_t error;         // a recording's failure (the card filled), sticky like Enaga's
    };
    static constexpr int kStreams = int(ENAGA_STREAMS);
    FakeStream streams_[kStreams]{};
    int stream_fill_polls_ = 0;
    bool stream_stall_ = false;
    uint32_t stream_read_limit_ = 0;
    int stream_opens_ = 0;
    uint32_t last_stream_offset_ = 0;
    uint32_t record_room_ = 4u << 20;
    int records_made_ = 0;

    struct Pending {
        enaga_file_done_t done;
        void *user;
        int32_t result;
    };

    int find(const char *path) const;
    int add(const char *path, uint32_t bytes, bool folder);
    int32_t path_check(const char *path) const;   // ENAGA_FILE_OK or the ABI's refusal
    int32_t write_check(const char *path) const;  // inside the data folder, /SAMPLES or /RECORD
    int32_t card_check() const;                   // no card, wrong context

    // --- the trampolines the ABI needs ---
    //
    // The ABI is C function pointers, so each one is a static that forwards to `the()`. Written
    // out rather than generated by a macro: a reader comparing this file with <enaga/abi.h>
    // should be able to see every one of the 38 at a glance.
    static void t_log(const char *text);
    static uint32_t t_ms();
    static void t_fatal(const char *reason);
    static void t_text(uint8_t *canvas, int x, int y, const char *text, uint8_t grey);
    static void record_text(int x, int y, const char *text, uint8_t grey, bool small);
    static void record_small(int x, int y, const char *text, int grey);
    static uint32_t t_audio_load();
    static uint32_t t_audio_load_peak();
    static uint32_t t_audio_load_average();
    static uint32_t t_audio_load_max(int32_t reset);
    static uint32_t t_audio_overruns();
    static void t_led(uint32_t led, uint32_t red, uint32_t green, uint32_t blue);
    static int32_t t_file_open(const char *path, uint32_t mode);
    static int32_t t_file_close(int32_t file);
    static int32_t t_file_size(int32_t file);
    static int32_t t_file_seek(int32_t file, uint32_t position);
    static int32_t t_file_info(const char *path, enaga_file_info_t *info);
    static int32_t t_file_remove(const char *path);
    static int32_t t_file_make_folder(const char *path);
    static int32_t t_file_read_all(const char *path, void *buffer, uint32_t max);
    static int32_t t_file_save(const char *path, const void *data, uint32_t bytes);
    static int32_t t_file_read(int32_t file, void *buffer, uint32_t bytes, enaga_file_done_t done,
                               void *user);
    static int32_t t_file_write(int32_t file, const void *data, uint32_t bytes,
                                enaga_file_done_t done, void *user);
    static int32_t t_file_load(const char *path, void *buffer, uint32_t max,
                               enaga_file_done_t done, void *user);
    static int32_t t_file_list(const char *path, enaga_file_entry_t entry, enaga_file_done_t done,
                               void *user);
    static const char *t_file_data_folder();
    static int32_t t_stream_open(const char *path, uint32_t offset, void *ring,
                                 uint32_t ring_bytes);
    static int32_t t_stream_create(const char *path, uint32_t reserve, void *ring,
                                   uint32_t ring_bytes);
    static uint32_t t_stream_read(int32_t stream, void *out, uint32_t bytes);
    static uint32_t t_stream_write(int32_t stream, const void *data, uint32_t bytes);
    static int32_t t_stream_status(int32_t stream, enaga_stream_status_t *status);
    static int32_t t_stream_close(int32_t stream, const void *header, uint32_t header_bytes);
    static void t_open_menu();
    static void t_set_busy(uint32_t busy);
    static void t_speaker(uint32_t on);
    static int32_t t_headphones();
    static uint32_t t_device();
    static int32_t t_input(uint32_t source, uint32_t level);
    static int32_t t_midi_send(uint32_t ports, const uint8_t *data, uint32_t bytes);
    static uint32_t t_midi_channel();
    static int32_t t_clock_control(uint32_t command, int32_t value);
    static void t_clock_state(enaga_clock_state_t *state);
    static uint32_t t_clock_ticks(enaga_clock_tick_t *ticks, uint32_t max);
    static void t_usb_send(uint32_t out, const float *stereo, uint32_t frames);
    static int32_t t_usb_outputs();
    static int32_t t_worker_start(void (*job)(void *), void *user);
    static int32_t t_worker_yield();
    static int32_t t_worker_running();

    enaga_host_t abi_{};

    // --- the clock ---
    enaga_clock_state_t clock_{};
    static constexpr int kMaxTicks = 32;
    enaga_clock_tick_t ticks_[kMaxTicks]{};
    int tick_count_ = 0;
    int control_[8]{};                        // indexed by ENAGA_CLOCK_* command, 1-5
    int32_t control_value_[8]{};

    // --- the card ---
    uint8_t *arena_ = nullptr;
    uint32_t used_ = 0;
    Entry files_[kMaxFiles]{};
    int count_ = 0;
    Handle handles_[kHandles]{};
    static constexpr int kMaxPending = 16;
    Pending pending_queue_[kMaxPending]{};
    int pending_ = 0;

    bool card_ = true;
    bool full_ = false;
    bool require_folders_ = false;
    bool parent_exists(const char *path) const;
    bool read_error_ = false;
    bool in_audio_ = false;

    int input_source_ = -1;
    int input_level_ = -1;
    int input_calls_ = 0;
    int32_t input_result_ = 0;
    bool headphones_ = false;
    int saves_ = 0;
    int loads_ = 0;
    int read_alls_ = 0;
    int folders_made_ = 0;

    // --- USB ---
    int usb_outputs_ = 0;
    int worker_starts_ = 0;
    int worker_slices_ = 0;
    int usb_sends_[8]{};
    float usb_[8][2 * kUsbFrames]{};

    // --- MIDI ---
    MidiSent midi_[kMidiLog]{};
    int midi_count_ = 0;
    int midi_refused_ = 0;
    bool midi_full_ = false;
    uint32_t midi_channel_ = 0;

    // --- the panel ---
    static constexpr int kLogMax = 128;
    char log_[kLogMax]{};                     // the most recent line
    static constexpr int kLogHistory = 32;
    char log_history_[kLogHistory][kLogMax]{};
    int log_lines_ = 0;
    TextDraw text_[kTextDraws]{};
    int text_count_ = 0;
    int text_dropped_ = 0;
    int leds_ = 0;
    LedLevel led_level_[ENAGA_LED_COUNT]{};
    uint32_t audio_load_ = 0;
    uint32_t audio_average_ = kFollowLoad;
    static constexpr uint32_t kFollowLoad = 0xFFFFFFFFu;
    uint32_t audio_overruns_ = 0;
    uint32_t device_ = 0;
    uint32_t ms_ = 0;
};

}  // namespace strata::test
