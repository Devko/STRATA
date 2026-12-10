// The card side of STRATA. app/storage.hpp has the design and the three protocols.
#include "storage.hpp"

#include "factory.hpp"
#include "samplepack.hpp"
#include "starterpack.hpp"
#include "zones.hpp"
#include "masterloops.h"   // strata_stem_pack16

#include "engine.hpp"

#include <enaga/app.hpp>
#include <enaga/clock.hpp>
#include <enaga/dsp.hpp>
#include <enaga/wav.hpp>

namespace strata {
namespace {

// The settings keys. Up to 23 bytes each and at most 32 keys in the whole file
// (<enaga/settings.hpp>), so they are short and there are three.
constexpr const char *kKeyProject = "PROJECT";
constexpr const char *kKeyProjectSeq = "PROJSEQ";
constexpr const char *kKeyAutoSeq = "AUTOSEQ";
constexpr const char *kKeyNewSeq = "NEWSEQ";
// Resampled takes are numbered across restarts, like NEW projects are, so a take never
// overwrites an earlier one: docs/SPEC.md's /RECORD/STRATA_<n>.WAV.
constexpr const char *kKeyTakeSeq = "TAKESEQ";
// JAM REC's files the same way: /RECORD/JAM_<n>.WAV.
constexpr const char *kKeyJamSeq = "JAMSEQ";
constexpr const char *kKeyStemsSeq = "STEMSEQ";

constexpr const char *kDefaultName = "DEFAULT";

// The eleven files a project is. The order is the order they are written and read in, and
// PROJECT.BIN is first on purpose: it is the one that says which pattern was live, and
// core/project.cpp's `project_read` deliberately does not touch a pattern, so a damaged
// PROJECT.BIN (a few hundred bytes, `project_bytes()`) cannot cost the banks that follow it.
constexpr int kFileProject = 0;
constexpr int kFileKit = 1;
// PERFORM.BIN (M5): the scenes and the macros. Last of the fixed-size files and read last, so
// that a project written before it existed loads everything else and simply has no scenes --
// which is why a missing PERFORM.BIN is not an error here.
constexpr int kFilePerform = 2;
constexpr int kFileFirstBank = 3;
constexpr int kFileCount = kFileFirstBank + kBanks;

// The fixed files' names, one spelling each (the banks' come from core/project.cpp's
// bank_file_name). files::save writes NAME.TMP beside NAME and Enaga's reads fall back to it.
constexpr const char *kProjectFile = "PROJECT.BIN";
constexpr const char *kProjectTmpFile = "PROJECT.BIN.TMP";
constexpr const char *kKitFile = "KIT.BIN";
constexpr const char *kPerformFile = "PERFORM.BIN";

void append_text(char *&out, const char *text, const char *end) {
    while (*text != '\0' && out < end) *out++ = *text++;
}

void append_number(char *&out, uint32_t value, const char *end) {
    char digits[12];
    int n = 0;
    do { digits[n++] = char('0' + value % 10); value /= 10; } while (value != 0);
    while (n > 0 && out < end) *out++ = digits[--n];
}

// True when `cmd` changes the live pattern, and therefore its bank's file.
bool mutates_pattern(Cmd cmd) {
    switch (cmd) {
        case Cmd::toggle_trig:
        case Cmd::clear_lock:
        case Cmd::set_track_length:
        case Cmd::set_track_speed:
        case Cmd::set_track_play:
        case Cmd::set_pattern_swing:
        case Cmd::set_pattern_feel:
        case Cmd::set_track_swing:
        case Cmd::set_master_length:
        case Cmd::step_field_delta:
        case Cmd::lock_delta:
        case Cmd::lock_range_delta:
        case Cmd::lock_slide:
        case Cmd::undo:
        case Cmd::redo:
        case Cmd::range_paste:
        case Cmd::range_erase:
        case Cmd::range_transpose:
        case Cmd::range_nudge:
        case Cmd::track_erase:
        case Cmd::pattern_erase:
        case Cmd::pattern_copy:      // the destination's bank (note_command's target_bank)
        case Cmd::pattern_clear:
        case Cmd::pattern_double:
        case Cmd::record_hit:
        case Cmd::record_length:
        case Cmd::set_step_length:
        case Cmd::mutate:
        // The Euclidean generator writes trig bits, so it is as much a pattern edit as
        // `toggle_trig` is. It was missing here, which meant a generated rhythm left its bank
        // clean: an explicit save then skipped the bank file entirely and the rhythm was gone on
        // reopen. `Cmd::mutate` was remembered and `Cmd::euclid`, added later, was not.
        case Cmd::euclid:
        // GEN writes steps as the generator above does; EVOLVE's HOME puts steps back. An
        // EVOLVE turn is no command at all: the UI marks the bank on Status::evolve_turns.
        case Cmd::generate:
        case Cmd::generate_all:
        case Cmd::evolve_home:
        // And these two write BOTH stores. `project_.settings` holds the key and scale for
        // PROJECT.BIN, but `Engine` also writes `live().root` and `live().scale`, which
        // core/serialize puts in the BANK file (serialize.cpp:235) and which is the copy
        // core/scale actually reads. Marking only the project dirty saved half the change, and
        // the bank's untouched copy won on the next load -- so the key appeared to revert.
        case Cmd::set_root:
        case Cmd::set_scale:
        // A LOCK jump or swap-back puts a whole pattern back (core/lockstore.hpp).
        case Cmd::lock_tap:
        // CAPTURE writes a slot of the bank it names (note_command's target_bank).
        case Cmd::launch_capture:
            return true;
        default:
            return false;
    }
}

// True when `cmd` changes the kit, and therefore KIT.BIN. A sample command counts: the path a
// track plays is part of the kit even though the audio side only ever sees a pointer.
bool mutates_kit(Cmd cmd) {
    switch (cmd) {
        case Cmd::set_param:
        // Which machine a track hosts is a kit field (KitTrack::machine) and has been since M4,
        // which is the whole reason machine switching needed no file-format change.
        case Cmd::set_machine:
        // A factory sound writes a track's parameters, as a knob does.
        case Cmd::sound_preset:
        // And a saved or copied sound, eight bytes a command.
        case Cmd::sound_bytes:
        // And an arp preset and the arp's settings, the ARP page's bytes and kit fields.
        case Cmd::arp_preset:
        case Cmd::set_arp_ext:
        case Cmd::set_track_level:
        case Cmd::set_slice_mode:
        case Cmd::slice_man_point:
        case Cmd::slice_man_count:
        case Cmd::set_lfo_trig:
        case Cmd::set_mod_slot:
        case Cmd::set_choke:
        case Cmd::zone_set:
        case Cmd::set_chorus:
        case Cmd::set_width:
        case Cmd::set_slap:
        case Cmd::set_lfo_slow:
        case Cmd::set_duck:
        case Cmd::clear_sample:
        case Cmd::set_sample:
        case Cmd::set_stream:
        case Cmd::kit_store:
        // And a LOCK tap puts every track's sound bytes and fader back.
        case Cmd::lock_tap:
            return true;
        default:
            return false;
    }
}

// True when `cmd` changes something PROJECT.BIN holds: the chain, the queue's idea of which
// pattern is live, the tempo, the mutes.
bool mutates_project(Cmd cmd) {
    switch (cmd) {
        // EVOLVE's periods, mode, mutation and amount are PROJECT.BIN's (core/project.hpp), and
        // so is GEN's TYPE per track, which a machine switch puts back to the machine's.
        case Cmd::gen_type:
        case Cmd::set_machine:
        case Cmd::evolve_set:
        case Cmd::evolve_config:
        case Cmd::evolve_keep:
        case Cmd::evolve_home:
        case Cmd::set_tempo:
        case Cmd::set_chain:
        case Cmd::chain_edit:
        // ARR REC empties the chain as a take starts; ARR UNDO swaps it (core/arrrec.hpp).
        case Cmd::arr_rec:
        case Cmd::arr_undo:
        case Cmd::queue_pattern:
        case Cmd::set_mute:
        case Cmd::set_root:
        case Cmd::set_scale:
        // The eight stored mute states live in PROJECT.BIN (core/project.hpp).
        case Cmd::mute_store:
        // And so do the live mutes and which scenes are in slots A and B, so a recall and a
        // scene pick change the file too.
        case Cmd::mute_recall:
        case Cmd::scene_select:
        // The fourteen send and master bytes, which PROJECT.BIN's third section holds. Before
        // that section existed these were in no file at all, so the flag was 0 and a delay
        // setting was lost the moment the app restarted.
        case Cmd::set_sends:
        case Cmd::set_master:
        case Cmd::set_loud:
        // And the kill EQ's switches, which sit in the same section.
        case Cmd::eq_kill:
        // The live-record quantize amount, which has a field in PROJECT.BIN and until now was
        // kept only in `app/` -- settable, saved nowhere.
        case Cmd::set_quantize:
        // REC MODE, in the same section.
        case Cmd::set_rec_mode:
        // Each track's MIDI OUT channel, PROJECT.BIN's fifth section.
        case Cmd::set_midi_out:
        // And PROG CHG OUT, on the end of the same section.
        case Cmd::set_program_out:
        // And TEMPO GUARD, after it.
        case Cmd::set_tempo_guard:
        // And KEYS LAYOUT, after that.
        case Cmd::set_keys_layout:
        // A LOCK tap puts the send and master bytes and the live mutes back.
        case Cmd::lock_tap:
        // Track Launch: the lane sources and pins are PROJECT.BIN's section 8, and CAPTURE moves
        // the live pattern onto the slot it wrote.
        case Cmd::launch:
        case Cmd::launch_pin:
        case Cmd::launch_capture:
        // The line input's strip, PROJECT.BIN's section 9.
        case Cmd::set_input:
            return true;
        default:
            return false;
    }
}

// True when `cmd` changes PERFORM.BIN: the scenes and the macro setup, which docs/SPEC.md says
// save. The morph POSITION and a macro's position do not -- they are where the performer's hands
// are, not part of the project.
bool mutates_perform(Cmd cmd) {
    switch (cmd) {
        case Cmd::scene_capture:
        case Cmd::scene_erase:
        case Cmd::macro_assign:
        case Cmd::macro_clear:
            return true;
        default:
            return false;
    }
}

}  // namespace

void Storage::post(Cmd cmd) {
    Command command;
    command.cmd = cmd;
    post(command);
}

// Every command this file posts is one the protocols depend on -- a `clear_sample` the epoch wait
// is waiting for, the `set_sample` that ends a swap, the `kit_store` a save serializes, the
// `project_loaded` that tells the audio side its derived state is stale. So none may be dropped
// on a full ring. One that does not fit waits here, in order, and service() sends it before it
// does anything else; while any waits, nothing new starts, exactly as for a non-empty ring.
void Storage::post(const Command &command) {
    if (backlog_n_ == 0 && engine_->commands().post(command)) return;
    if (backlog_n_ < kBacklog) {
        backlog_[backlog_n_++] = command;
        return;
    }
    // Unreachable: no pass posts more than a dozen (unfreeze_all's ten and a load's own), and a
    // backlog holds every pass back. Counted on
    // the ring's own drop counter if it ever happens, so it is visible rather than silent.
    engine_->commands().post(command);
}

bool Storage::flush_backlog() {
    int sent = 0;
    while (sent < backlog_n_ && engine_->commands().post(backlog_[sent])) sent++;
    for (int i = sent; i < backlog_n_; i++) backlog_[i - sent] = backlog_[i];
    backlog_n_ -= sent;
    return backlog_n_ == 0;
}

// --- setting up -----------------------------------------------------------

bool Storage::init(Engine &engine) {
    engine_ = &engine;

    // Every allocation in this file, here and nowhere else. The CEILING of the sample region is
    // reserved rather than a project's budget, because a project may raise its budget long after
    // init() is over and allocating then would break CLAUDE.md's rule.
    region_ = new int16_t[kRegionBytes / sizeof(int16_t)];
    raw_ = new uint8_t[kRawBytes];
    src_ = new int16_t[kSrcBytes / sizeof(int16_t)];
    file_ = new uint8_t[kFileBytes];
    if (region_ == nullptr || raw_ == nullptr || src_ == nullptr || file_ == nullptr) return false;
    for (int r = 0; r < kStreamRings; r++) {
        rings_[r] = new uint8_t[kStreamRingBytes];
        if (rings_[r] == nullptr) return false;
    }
    audition_head_ = new uint8_t[kAuditionHeadBytes];
    audition_ring_ = new uint8_t[kAuditionRingBytes];
    if (audition_head_ == nullptr || audition_ring_ == nullptr) return false;
    jam_ring_ = new uint8_t[kJamRingBytes];
    if (jam_ring_ == nullptr) return false;
    stems_ring_ = new uint8_t[kStemsRingBytes];
    stems_returns_ring_ = new uint8_t[kStemsReturnsRingBytes];
    stems_slots_ = new float[kStemsBlocks * uint32_t(StemRing::kSlotFloats)];
    if (stems_ring_ == nullptr || stems_returns_ring_ == nullptr || stems_slots_ == nullptr) return false;
    engine_->stems_ring().attach(stems_slots_, kStemsBlocks);

    pool_.init(kSampleBudgetDefaultMib << 20);
    engine_->set_sample_region(region_, kRegionBytes);

    // The placeholder's picture: the static PCM the engine built in its own init, one pass, once.
    if (engine_->placeholder() != nullptr) {
        overview_builder_.begin(placeholder_overview_, engine_->placeholder_frames());
        overview_builder_.feed(engine_->placeholder(), 0, engine_->placeholder_frames(), 1);
        overview_builder_.finish(engine_->placeholder_frames());
    }

    // A missing settings file is empty settings, not an error: that is a first run.
    settings_.load();
    const char *last = settings_.text(kKeyProject, kDefaultName);
    char *out = name_;
    append_text(out, last, name_ + kNameBytes - 1);
    *out = '\0';
    if (name_[0] == '\0') {
        out = name_;
        append_text(out, kDefaultName, name_ + kNameBytes - 1);
        *out = '\0';
    }

    const int32_t project_seq = settings_.get(kKeyProjectSeq, 0);
    const int32_t auto_seq = settings_.get(kKeyAutoSeq, 0);
    save_seq_ = uint32_t(project_seq > auto_seq ? project_seq : auto_seq);
    return true;
}

// --- paths ----------------------------------------------------------------

// Mutation testing note: the path buffers in this file are ENAGA_FILE_PATH_MAX + 1 bytes and every
// BAD PATH below is unreachable today -- the longest path STRATA builds is the data folder, 10
// bytes of "/PROJECTS/", a 23-byte name and "/PERFORM.BIN", well under 80 of the ABI's 255. So a
// buffer two bytes smaller, or a BAD PATH branch deleted, survives the suite, and that is an
// equivalence rather than a missing test. The checks stay: the data folder is Enaga's to name.
bool Storage::folder_path(char *out, uint32_t max, bool autosave) const {
    if (max == 0) return false;
    char *p = out;
    const char *end = out + max - 1;
    append_text(p, enaga::files::data_folder(), end);
    if (autosave) {
        append_text(p, "/AUTOSAVE", end);
    } else {
        append_text(p, "/PROJECTS/", end);
        append_text(p, name_, end);
    }
    if (p >= end) return false;        // truncated: it would name the wrong folder
    *p = '\0';
    return true;
}

bool Storage::project_path(char *out, uint32_t max, bool autosave, const char *file) const {
    if (!folder_path(out, max, autosave)) return false;
    char *p = out;
    const char *end = out + max - 1;
    while (*p != '\0') p++;
    append_text(p, "/", end);
    append_text(p, file, end);
    if (p >= end) return false;
    *p = '\0';
    return true;
}

// --- requests -------------------------------------------------------------

void Storage::request_save() {
    // BENCH: RAM is the factory project, and a save would write it over the user's.
    if (bench_) return;
    // QUEUED, not dropped. This used to return when a job was in flight -- and a background
    // sample load is the normal state for a second or two after every project open, while
    // app/app.cpp says "SAVING" on the screen regardless. So pressing SAVE just after opening a
    // project did nothing at all and said it had worked. app/storage.hpp claimed requests queue;
    // now they do, and `service()` is what serialises them because it starts a job only when it
    // is idle.
    // The kit the machines read and the kit a file holds are different structures, so the audio
    // side is asked to copy one into the other. Posting it is also what defers the save: the ring
    // is now non-empty, so `service()` waits, and by the time it drains the audio side has
    // applied this and every edit before it.
    post(Cmd::kit_store);
    kit_dirty_ = true;
    save_pending_ = true;
    // Mutation-equivalent (docs/MUTATION.md): service() clears both flags when the save it
    // starts is the full one, so an autosave left pending here never runs on its own. Kept
    // because it states the rule: an explicit save stands an autosave down.
    autosave_pending_ = false;
}

void Storage::request_autosave() {
    if (bench_) return;             // BENCH: RAM is the factory project (begin_bench)
    if (save_pending_) return;      // a deliberate save is pending: it supersedes an autosave
    post(Cmd::kit_store);
    autosave_pending_ = true;
}

void Storage::request_reload() {
    // The project, not the autosave, even if this session opened the autosave: "read the card
    // again" means the last deliberate save. The UI says RELOADING first, because this throws
    // away everything unsaved.
    //
    // The folder is chosen when the load STARTS, not here: `autosave_` also says which folder a
    // save job in progress is writing, and flipping it under a running autosave sent the rest of
    // that snapshot into PROJECT/ as if it were a deliberate save -- the opposite of discarding.
    load_autosave_ = false;
    load_pending_ = true;
    new_pending_ = false;
    new_bench_ = false;
    open_pending_ = false;         // the latest ask wins: this one reads the current name
}

namespace {

bool name_char(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '+' ||
           c == '.' || c == '#' || c == '!';
}

void copy_name(char *out, const char *name, int max) {
    int i = 0;
    for (; name[i] != '\0' && i < max - 1; i++) out[i] = name[i];
    out[i] = '\0';
}

bool same_name(const char *a, const char *b) {
    // FAT compares names without regard to case, so two names differing only in case are one
    // folder.
    for (int i = 0;; i++) {
        char x = a[i], y = b[i];
        if (x >= 'a' && x <= 'z') x = char(x - 'a' + 'A');
        if (y >= 'a' && y <= 'z') y = char(y - 'a' + 'A');
        if (x != y) return false;
        if (x == '\0') return true;
    }
}

}  // namespace

bool Storage::valid_name(const char *name) {
    if (name == nullptr || name[0] == '\0' || name[0] == ' ' || name[0] == '.') return false;
    int n = 0;
    for (; name[n] != '\0'; n++) {
        // Lower case too: a folder a PC made, which FAT will find whatever its case.
        char c = name[n];
        if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
        if (!name_char(c)) return false;
    }
    return n < kNameBytes;
}

bool Storage::projects_folder(char *out, uint32_t max) const {
    if (max == 0) return false;
    char *p = out;
    const char *end = out + max - 1;
    append_text(p, enaga::files::data_folder(), end);
    append_text(p, "/PROJECTS", end);
    if (p >= end) return false;
    *p = '\0';
    return true;
}

bool Storage::request_open(const char *name) {
    if (!valid_name(name)) return false;
    copy_name(open_name_, name, kNameBytes);
    open_pending_ = true;
    load_autosave_ = false;
    load_pending_ = true;
    new_pending_ = false;
    new_bench_ = false;
    return true;
}

bool Storage::queue_next(const char *name) {
    if (!valid_name(name)) return false;
    copy_name(next_name_, name, kNameBytes);
    return true;
}

bool Storage::begin_next() {
    if (next_name_[0] == '\0') return false;
    copy_name(next_opening_, next_name_, kNameBytes);
    next_name_[0] = '\0';
    return request_open(next_opening_);
}

Storage::NextState Storage::next_state() {
    if (next_opening_[0] == '\0') return NextState::none;
    // Loading until the load has run and every sample it queued is in: a pending save (the
    // stop's autosave) runs first, so that waits too.
    if (load_pending_ || open_pending_ || job_ != Job::idle || sample_queue_ != 0 ||
        read_in_flight_) {
        return NextState::loading;
    }
    // A folder that did not open leaves the name it had (finish_job puts it back).
    const bool opened = same_name(name_, next_opening_);
    next_opening_[0] = '\0';
    return opened ? NextState::ready : NextState::failed;
}

bool Storage::request_save_as(const char *name) {
    if (!valid_name(name)) return false;
    if (!same_name(name, name_)) {
        // The files collected into the folder being left are found there by their full paths
        // from here on, as any other file the kit plays: the collect below copies them into the
        // new folder and marks the copies. (A card pulled before then leaves the kit pointing at
        // the old folder, which still holds them.)
        char old_folder[kSamplePathBytes];
        if (samples_folder(old_folder, sizeof old_folder)) {
            collect_rebase(engine_->project_for_load().kit, old_folder, false);
        }
        // A new folder: every file is written (`project_complete_`), and until that save lands
        // the screen says UNSAVED, because nothing of this project is under this name yet.
        // The song kits are files of the old folder, not of RAM: the save copies them over. Two
        // SAVE AS before the save lands copy from the first folder, the one that has them.
        if (song_kits_from_[0] == '\0') copy_name(song_kits_from_, name_, kNameBytes);
        copy_name(name_, name, kNameBytes);
        project_complete_ = false;
        forget_song_kits();
        project_dirty_ = kit_dirty_ = perform_dirty_ = true;
        for (int b = 0; b < kBanks; b++) bank_dirty_[b] = true;
    }
    collect_wanted_ = true;
    request_save();
    return true;
}

void Storage::request_collect() {
    collect_wanted_ = true;
    collect_asked_ = true;
    request_save();
}

bool Storage::samples_folder(char *out, uint32_t max) const {
    return named_path(out, max, name_, "SAMPLES");
}

// --- renaming and deleting projects ---------------------------------------------
//
// app/storage.hpp (request_rename, request_delete) has the order the files go in and why a card
// pulled at any point loses nothing. Neither touches the project in RAM, so neither waits for the
// transport or the ring the way a load does; they are queued behind any save asked for first,
// which is what makes renaming the open project with a save pending rename the saved state.

bool Storage::named_path(char *out, uint32_t max, const char *name, const char *file) const {
    if (max == 0) return false;
    char *p = out;
    const char *end = out + max - 1;
    append_text(p, enaga::files::data_folder(), end);
    append_text(p, "/PROJECTS/", end);
    append_text(p, name, end);
    if (file != nullptr) {
        append_text(p, "/", end);
        append_text(p, file, end);
    }
    if (p >= end) return false;
    *p = '\0';
    return true;
}

bool Storage::request_rename(const char *from, const char *to) {
    if (!valid_name(from) || !valid_name(to) || same_name(from, to)) return false;
    if (!card_usable_ || op_pending_ != Op::none) return false;
    copy_name(op_from_, from, kNameBytes);
    copy_name(op_to_, to, kNameBytes);
    op_pending_ = Op::rename;
    return true;
}

bool Storage::request_delete(const char *name) {
    if (!valid_name(name) || !card_usable_ || op_pending_ != Op::none) return false;
    // The open project, and one an open is about to make the open project.
    if (same_name(name, name_)) return false;
    if (open_pending_ && same_name(name, open_name_)) return false;
    copy_name(op_from_, name, kNameBytes);
    op_pending_ = Op::remove;
    return true;
}

// --- the built-in starter projects ---------------------------------------------
//
// core/starterpack.hpp has them; this writes them. step_ is the index of the next file across
// every project. A project's first file checks whether the card has that project already (its
// PROJECT.BIN, or the .TMP an interrupted save leaves, which reads fall back to): if so the whole
// project is passed over, so a starter the user has changed and saved keeps its changes. A
// folder without one -- a pulled card's half-written starter -- is written over.

bool Storage::request_starters() {
    if (!card_usable_ || starters_pending_ || job_ == Job::starters) return false;
    starters_pending_ = true;
    return true;
}

void Storage::end_starters(const char *error) {
    char *out = starters_text_;
    const char *end = starters_text_ + sizeof starters_text_ - 1;
    char line[48];
    char *log = line;
    const char *log_end = line + sizeof line - 1;
    if (error != nullptr) {
        append_text(out, "STARTERS FAILED ", end);
        append_text(out, error, end);
        append_text(log, "starters failed ", log_end);
        append_text(log, error, log_end);
    } else {
        if (starters_added_ == 0) {
            append_text(out, "STARTERS ALL THERE", end);
        } else {
            append_text(out, "ADDED ", end);
            append_number(out, uint32_t(starters_added_), end);
            if (starters_there_ == 0) {
                append_text(out, " STARTERS", end);
            } else {
                append_text(out, " ", end);
                append_number(out, uint32_t(starters_there_), end);
                append_text(out, " THERE", end);
            }
        }
        append_text(log, "starters added ", log_end);
        append_number(log, uint32_t(starters_added_), log_end);
        append_text(log, " there ", log_end);
        append_number(log, uint32_t(starters_there_), log_end);
    }
    *out = '\0';
    *log = '\0';
    enaga::log(line);
    starters_message_ = starters_text_;
    finish_job(error);
}

// The background job: a file at a time, giving way between them. Each file is unpacked and saved
// with no yield between, so file_ is the job's only while nothing else can run.
void Storage::run_starters() {
    while (starter_step()) {
        if (!job_yield()) return;
    }
}

bool Storage::starter_step() {
    const int index = step_;
    if (index >= starter_file_count()) {
        end_starters(nullptr);
        return false;
    }
    int p = 0;
    while (p + 1 < starter_project_count() && starter_project(p + 1).first_file <= index) p++;
    const StarterProject &project = starter_project(p);
    const StarterFile &file = starter_file(index);
    char path[ENAGA_FILE_PATH_MAX + 1];

    if (index == project.first_file) {
        enaga::files::Info info;
        bool there = false;
        const char *const leaves[] = {kProjectFile, kProjectTmpFile};
        for (const char *leaf : leaves) {
            if (!named_path(path, sizeof path, project.name, leaf)) {
                end_starters("BAD PATH");
                return false;
            }
            const int32_t got = enaga::files::info(path, info);
            if (got == ENAGA_FILE_OK) {
                there = true;
            } else if (got != ENAGA_FILE_NOT_FOUND) {
                end_starters(enaga::files::error_name(got));
                return false;
            }
        }
        if (there) {
            starters_there_++;
            step_ = project.first_file + project.file_count;
            return true;
        }
        if (!named_path(path, sizeof path, project.name, nullptr)) {
            end_starters("BAD PATH");
            return false;
        }
        const int32_t made = enaga::files::make_folder(path);
        if (made < 0) {
            end_starters(enaga::files::error_name(made));
            return false;
        }
    }

    // One file: unpacked into file_ (the largest is a bank, which file_ is sized for)
    // and saved. A save is blocking, about 100 KB at a time.
    const int32_t bytes = starter_unpack(file, file_, kFileBytes);
    if (bytes < 0) {
        end_starters("DAMAGED");
        return false;
    }
    if (!named_path(path, sizeof path, project.name, file.leaf)) {
        end_starters("BAD PATH");
        return false;
    }
    const int32_t wrote = enaga::files::save(path, file_, uint32_t(bytes));
    if (wrote < 0) {
        end_starters(enaga::files::error_name(wrote));
        return false;
    }
    if (index + 1 == project.first_file + project.file_count) starters_added_++;
    step_ = index + 1;
    return true;
}

// --- the Apps page's sample pack -----------------------------------------------------
//
// core/samplepack.hpp has what is where; this copies it out. The first pass checks that every
// pack is in PACKS/ at its size (a pack of another size belongs to another STRATA, and its
// offsets would cut WAVs in the wrong places). Then step_ is the next WAV: one already there at
// its size is passed over -- a few per pass, since that is only an info() each -- and the rest
// go through copy_begin, a chunk per pass, each counted once the card reports it whole.

bool Storage::request_samples() {
    if (!card_usable_ || samples_pending_ || job_ == Job::samples) return false;
    samples_pending_ = true;
    return true;
}

void Storage::end_samples(const char *error) {
    char *out = samples_text_;
    const char *end = samples_text_ + sizeof samples_text_ - 1;
    char line[48];
    char *log = line;
    const char *log_end = line + sizeof line - 1;
    if (error == kNoSamplePack) {
        append_text(out, error, end);
        append_text(log, "samples: no pack", log_end);
        error = nullptr;
    } else if (error != nullptr) {
        append_text(out, "SAMPLES FAILED ", end);
        append_text(out, error, end);
        append_text(log, "samples failed ", log_end);
        append_text(log, error, log_end);
    } else {
        if (samples_added_ == 0) {
            append_text(out, "SAMPLES ALL THERE", end);
        } else {
            append_text(out, "ADDED ", end);
            append_number(out, uint32_t(samples_added_), end);
            if (samples_there_ == 0) {
                append_text(out, " SAMPLES", end);
            } else {
                append_text(out, " ", end);
                append_number(out, uint32_t(samples_there_), end);
                append_text(out, " THERE", end);
            }
        }
        append_text(log, "samples added ", log_end);
        append_number(log, uint32_t(samples_added_), log_end);
        append_text(log, " there ", log_end);
        append_number(log, uint32_t(samples_there_), log_end);
    }
    *out = '\0';
    *log = '\0';
    enaga::log(line);
    samples_message_ = samples_text_;
    finish_job(error);
}

void Storage::step_samples() {
    char path[ENAGA_FILE_PATH_MAX + 1];
    if (!samples_checked_) {
        int found = 0;
        for (int p = 0; p < sample_pack_count(); p++) {
            if (!sample_pack_path(path, int(sizeof path), enaga::files::data_folder(), p)) {
                end_samples("BAD PATH");
                return;
            }
            enaga::files::Info info{};
            const int32_t got = enaga::files::info(path, info);
            if (got == ENAGA_FILE_NOT_FOUND) continue;
            if (got != ENAGA_FILE_OK) {
                end_samples(enaga::files::error_name(got));
                return;
            }
            if (info.size != sample_pack(p).bytes) {
                end_samples("WRONG PACK");
                return;
            }
            found++;
        }
        if (found == 0) {
            end_samples(kNoSamplePack);
            return;
        }
        if (found < sample_pack_count()) {
            end_samples("PACK MISSING");
            return;
        }
        samples_checked_ = true;
        return;
    }

    if (copy_in_.is_open()) {
        const CopyState state = copy_step();
        if (state == CopyState::busy) return;
        if (state == CopyState::failed) {
            end_samples(enaga::files::error_name(copy_error_));
            return;
        }
        samples_added_++;
        step_++;
        return;
    }

    for (int passed = 0; passed < kSamplesPassedAPass; passed++) {
        if (step_ >= sample_pack_file_count()) {
            end_samples(nullptr);
            return;
        }
        const SamplePackFile &file = sample_pack_file(step_);
        char dest[kSamplePathBytes];
        if (!sample_pack_dest(dest, int(sizeof dest), step_, false)) {
            end_samples("BAD PATH");
            return;
        }
        enaga::files::Info info{};
        const int32_t got = enaga::files::info(dest, info);
        if (got == ENAGA_FILE_OK && info.size == file.bytes) {
            samples_there_++;
            step_++;
            continue;
        }
        if (got != ENAGA_FILE_OK && got != ENAGA_FILE_NOT_FOUND) {
            end_samples(enaga::files::error_name(got));
            return;
        }
        // A WAV to copy. Its folder first: make_folder makes the parents and is OK when the
        // folder is there already.
        char folder[kSamplePathBytes];
        if (!sample_pack_dest(folder, int(sizeof folder), step_, true) ||
            !sample_pack_path(path, int(sizeof path), enaga::files::data_folder(), file.pack)) {
            end_samples("BAD PATH");
            return;
        }
        const int32_t made = enaga::files::make_folder(folder);
        if (made < 0) {
            end_samples(enaga::files::error_name(made));
            return;
        }
        const int32_t begun = copy_begin(path, dest, file.offset, file.bytes);
        if (begun < 0) end_samples(enaga::files::error_name(begun));
        return;
    }
}

void Storage::start_op() {
    const Op op = op_pending_;
    op_pending_ = Op::none;
    if (op == Op::remove) {
        begin_delete(op_from_, false, nullptr);
    } else {
        begin_job(Job::project_rename);
    }
}

void Storage::begin_delete(const char *name, bool for_rename, const char *carried) {
    copy_name(del_name_, name, kNameBytes);
    del_for_rename_ = for_rename;
    del_carried_ = carried;
    del_count_ = del_next_ = del_removed_ = 0;
    del_overflow_ = false;
    del_listed_ = false;
    del_sub_ = false;
    // begin_job, not a bare assignment, so error_ starts clear -- but a rename's tail keeps the
    // job it continues counted as one: step_ restarts for the delete's own phases.
    begin_job(Job::project_delete);
}

void Storage::step_rename() {
    char from[ENAGA_FILE_PATH_MAX + 1];
    char to[ENAGA_FILE_PATH_MAX + 1];
    const int index = step_;
    step_++;

    if (index == 0) {
        // The source must be a project: its PROJECT.BIN (or the .TMP an interrupted save left,
        // which read_all falls back to) is what makes the copy worth anything.
        if (!named_path(from, sizeof from, op_from_, kProjectFile) ||
            !named_path(to, sizeof to, op_to_, nullptr)) {
            finish_job("BAD PATH");
            return;
        }
        const int32_t got = enaga::files::read_all(from, file_, kFileBytes);
        if (got < 0) {
            finish_job(got == ENAGA_FILE_NOT_FOUND ? "NOT A PROJECT"
                                                   : enaga::files::error_name(got));
            return;
        }
        // Another folder under the new name is another project, or what is left of one: never
        // written into. (FAT compares without case, and so does files::info.)
        enaga::files::Info info;
        const int32_t there = enaga::files::info(to, info);
        if (there == ENAGA_FILE_OK) {
            finish_job("NAME TAKEN");
            return;
        }
        if (there != ENAGA_FILE_NOT_FOUND) {
            finish_job(enaga::files::error_name(there));
            return;
        }
        const int32_t made = enaga::files::make_folder(to);
        if (made < 0) {
            finish_job(enaga::files::error_name(made));
            return;
        }
        ren_stage_ = RenameStage::list;
        ren_skip_ = 0;
        return;
    }

    // The collected samples next, before any of the ten files: until PROJECT.BIN lands the new
    // folder is not a project, so a card pulled during these long copies loses nothing.
    if (index == 1 && ren_stage_ != RenameStage::done) {
        step_ = index;
        step_rename_samples();
        return;
    }

    // Steps 1 .. kFileCount - 1: KIT.BIN, PERFORM.BIN and the banks; then the eight song kits;
    // then PROJECT.BIN last.
    if (index <= kFileCount + int(kSongKits)) {
        int file = index;                    // 1 kit, 2 perform, 3.. banks
        if (index == kFileCount + int(kSongKits)) file = kFileProject;
        char name[12];
        const char *leaf = nullptr;
        if (file >= kFileCount) {
            // A song kit: KIT_1.BIN .. KIT_8.BIN, absent when never stored (below).
            name[0] = 'K'; name[1] = 'I'; name[2] = 'T'; name[3] = '_';
            name[4] = char('1' + (file - kFileCount));
            name[5] = '.'; name[6] = 'B'; name[7] = 'I'; name[8] = 'N'; name[9] = '\0';
            leaf = name;
        } else if (file == kFileProject) {
            leaf = kProjectFile;
        } else if (file == kFileKit) {
            leaf = kKitFile;
        } else if (file == kFilePerform) {
            leaf = kPerformFile;
        } else {
            if (!bank_file_name(file - kFileFirstBank, name, int(sizeof name))) return;
            leaf = name;
        }
        if (!named_path(from, sizeof from, op_from_, leaf) ||
            !named_path(to, sizeof to, op_to_, leaf)) {
            begin_delete(op_to_, true, "BAD PATH");
            return;
        }
        const int32_t got = enaga::files::read_all(from, file_, kFileBytes);
        if (got == ENAGA_FILE_NOT_FOUND && file != kFileProject) {
            // A bank never written, or a project from before PERFORM.BIN: absent there, absent
            // here, and it loads the same (load_file treats both as empty).
            return;
        }
        if (got < 0) {
            begin_delete(op_to_, true, got == ENAGA_FILE_NOT_FOUND
                                           ? "NOT A PROJECT"
                                           : enaga::files::error_name(got));
            return;
        }
        const int32_t wrote = enaga::files::save(to, file_, uint32_t(got));
        if (wrote < 0) {
            begin_delete(op_to_, true, enaga::files::error_name(wrote));
            return;
        }
        if (file != kFileProject) return;

        // Both folders are whole now. If this was the open project it is called by the new name
        // from here on, and the settings say so BEFORE the old folder starts to go: a card pulled
        // after this opens the new name, and one pulled before it the old, both complete.
        if (same_name(op_from_, name_)) {
            copy_name(name_, op_to_, kNameBytes);
            settings_.set(kKeyProject, name_);
            const int32_t saved = settings_.save();
            if (saved < 0) {
                // The settings still name the old folder, so it stays: two whole copies, and the
                // next save (which writes the settings again) puts that right.
                finish_job(enaga::files::error_name(saved));
                return;
            }
        }
        begin_delete(op_from_, true, nullptr);
    }
}

// The SAMPLES folder of a rename (core/collect.hpp): listed in rounds of kDelEntries, each file
// copied a chunk at a time, the original left for the delete that ends the rename.
void Storage::rename_entry(const enaga::files::Info &entry) {
    const int seen = ren_seen_++;
    if (seen < ren_skip_) return;
    if (del_count_ >= kDelEntries) {
        del_overflow_ = true;
        return;
    }
    ren_last_ = seen + 1;
    if ((entry.flags & ENAGA_FILE_FOLDER) != 0u) return;   // STRATA never makes one there
    delete_entry(entry);
}

void Storage::step_rename_samples() {
    char from[ENAGA_FILE_PATH_MAX + 1];
    char to[ENAGA_FILE_PATH_MAX + 1];
    if (ren_stage_ == RenameStage::list) {
        if (del_listing_) return;
        if (!named_path(from, sizeof from, op_from_, "SAMPLES")) {
            begin_delete(op_to_, true, "BAD PATH");
            return;
        }
        del_count_ = del_next_ = 0;
        del_overflow_ = false;
        del_listed_ = false;
        del_listing_ = true;
        ren_seen_ = 0;
        ren_last_ = ren_skip_;
        const int32_t queued = enaga::files::list<&Storage::rename_entry, &Storage::delete_listed>(
            from, this);
        if (queued < 0) {
            del_listing_ = false;
            begin_delete(op_to_, true, enaga::files::error_name(queued));
            return;
        }
        ren_stage_ = RenameStage::listed;
        return;
    }
    if (ren_stage_ == RenameStage::listed) {
        if (!del_listed_) return;
        del_listed_ = false;
        if (del_list_result_ == ENAGA_FILE_NOT_FOUND) {
            ren_stage_ = RenameStage::done;      // nothing collected
            return;
        }
        if (del_list_result_ < 0) {
            begin_delete(op_to_, true, enaga::files::error_name(del_list_result_));
            return;
        }
        if (del_count_ > 0) {
            if (!named_path(to, sizeof to, op_to_, "SAMPLES")) {
                begin_delete(op_to_, true, "BAD PATH");
                return;
            }
            const int32_t made = enaga::files::make_folder(to);
            if (made < 0) {
                begin_delete(op_to_, true, enaga::files::error_name(made));
                return;
            }
        }
        ren_stage_ = RenameStage::copying;
        return;
    }
    // Copying.
    if (copy_in_.is_open()) {
        const CopyState state = copy_step();
        if (state == CopyState::failed) {
            begin_delete(op_to_, true, enaga::files::error_name(copy_error_));
        }
        return;
    }
    if (del_next_ < del_count_) {
        const char *leaf = del_names_[del_next_++];
        char leaf_path[kDelNameBytes + 8];
        char *p = leaf_path;
        append_text(p, "SAMPLES/", leaf_path + sizeof leaf_path - 1);
        append_text(p, leaf, leaf_path + sizeof leaf_path - 1);
        *p = '\0';
        if (!named_path(from, sizeof from, op_from_, leaf_path) ||
            !named_path(to, sizeof to, op_to_, leaf_path)) {
            begin_delete(op_to_, true, "BAD PATH");
            return;
        }
        const int32_t begun = copy_begin(from, to);
        if (begun < 0) begin_delete(op_to_, true, enaga::files::error_name(begun));
        return;
    }
    if (del_overflow_) {
        ren_skip_ = ren_last_;
        ren_stage_ = RenameStage::list;
        return;
    }
    ren_stage_ = RenameStage::done;
}

void Storage::delete_entry(const enaga::files::Info &entry) {
    // Main context, inside the listing step_delete asked for. A name too long for the table
    // cannot be removed from it; the folder's own removal then fails, and says so.
    if (del_count_ >= kDelEntries) {
        del_overflow_ = true;
        return;
    }
    int n = 0;
    while (entry.name[n] != '\0' && n < kDelNameBytes - 1) n++;
    if (entry.name[n] != '\0') {
        del_overflow_ = true;
        return;
    }
    for (int i = 0; i <= n; i++) del_names_[del_count_][i] = entry.name[i];
    del_count_++;
}

void Storage::delete_listed(int32_t result) {
    del_listing_ = false;
    del_listed_ = true;
    del_list_result_ = result;
}

void Storage::step_delete() {
    char path[ENAGA_FILE_PATH_MAX + 1];
    // Phases: 0 PROJECT.BIN, 1 list the folder, 2 waiting for the list, 3 one entry per pass,
    // 4 the folder itself.
    if (step_ == 0) {
        // The .TMP before the file it stands in for: Enaga's reads fall back to PROJECT.BIN.TMP
        // when PROJECT.BIN is missing, so the other order could leave a folder that still opens.
        for (int i = 0; i < 2; i++) {
            if (!named_path(path, sizeof path, del_name_,
                            i == 0 ? kProjectTmpFile : kProjectFile)) {
                finish_job("BAD PATH");
                return;
            }
            const int32_t gone = enaga::files::remove(path);
            if (gone < 0 && gone != ENAGA_FILE_NOT_FOUND) {
                finish_job(enaga::files::error_name(gone));
                return;
            }
        }
        // The collected samples' folder is emptied and removed first, then the project's own.
        del_sub_ = true;
        step_ = 1;
        return;
    }
    if (step_ == 1) {
        // A listing from a job the card took away may still be answering: let it finish first.
        if (del_listing_) return;
        if (!delete_path(path, sizeof path, nullptr)) {
            finish_job("BAD PATH");
            return;
        }
        del_count_ = del_next_ = del_removed_ = 0;
        del_overflow_ = false;
        del_listed_ = false;
        del_listing_ = true;
        const int32_t queued = enaga::files::list<&Storage::delete_entry, &Storage::delete_listed>(
            path, this);
        if (queued < 0) {
            del_listing_ = false;
            finish_job(enaga::files::error_name(queued));
            return;
        }
        step_ = 2;
        return;
    }
    if (step_ == 2) {
        if (!del_listed_) return;
        del_listed_ = false;
        if (del_list_result_ == ENAGA_FILE_NOT_FOUND) {
            if (del_sub_) {                  // never collected: on to the project's folder
                del_sub_ = false;
                step_ = 1;
                return;
            }
            finish_job(nullptr);             // no folder at all: nothing left to delete
            return;
        }
        if (del_list_result_ < 0) {
            finish_job(enaga::files::error_name(del_list_result_));
            return;
        }
        step_ = 3;
        return;
    }
    if (step_ == 3) {
        if (del_next_ < del_count_) {
            const char *leaf = del_names_[del_next_++];
            if (!delete_path(path, sizeof path, leaf)) {
                del_overflow_ = true;        // cannot name it: the folder will refuse to go
                return;
            }
            // A file, or an empty folder. A folder with something in it is refused (DENIED) and
            // left, and the folder's own removal below reports it: STRATA never made one.
            const int32_t gone = enaga::files::remove(path);
            if (gone == ENAGA_FILE_OK) {
                del_removed_++;
            } else if (gone != ENAGA_FILE_NOT_FOUND && gone != ENAGA_FILE_DENIED) {
                finish_job(enaga::files::error_name(gone));
            }
            return;
        }
        // More than the table held: list again, for as long as a round gets somewhere.
        step_ = del_overflow_ && del_removed_ > 0 ? 1 : 4;
        return;
    }
    if (!delete_path(path, sizeof path, nullptr)) {
        finish_job("BAD PATH");
        return;
    }
    const int32_t gone = enaga::files::remove(path);
    if (gone < 0 && gone != ENAGA_FILE_NOT_FOUND) {
        finish_job(gone == ENAGA_FILE_DENIED ? "FOLDER NOT EMPTY" : enaga::files::error_name(gone));
        return;
    }
    if (del_sub_) {
        del_sub_ = false;
        step_ = 1;
        return;
    }
    finish_job(nullptr);
}

// The folder step_delete is emptying (the project's, or its SAMPLES while `del_sub_`), or a name
// in it.
bool Storage::delete_path(char *out, uint32_t max, const char *leaf) const {
    if (!del_sub_) return named_path(out, max, del_name_, leaf);
    char sub[kDelNameBytes + 8];
    char *p = sub;
    const char *end = sub + sizeof sub - 1;
    append_text(p, "SAMPLES", end);
    if (leaf != nullptr) {
        append_text(p, "/", end);
        append_text(p, leaf, end);
    }
    if (p >= end) return false;
    *p = '\0';
    return named_path(out, max, del_name_, sub);
}

// --- copying a file a chunk at a time (collect, rename) ------------------------------
//
// source -> raw_ -> copy, kChunkBytes at a time, one read or write in flight. raw_ is the
// loader's; both users are jobs, as a load is, so the three never overlap. `read_in_flight_`
// stands for "raw_ belongs to Enaga" during a copy's write as well, so nothing reuses it until
// the callback, even after the card went.

void Storage::copy_io_done(int32_t result) {
    read_in_flight_ = false;
    copy_io_result_ = result;
    copy_io_done_ = true;
}

bool Storage::copy_read() {
    const uint32_t left = copy_size_ - copy_pos_;
    const uint32_t want = left < kChunkBytes ? left : kChunkBytes;
    copy_writing_ = false;
    copy_io_done_ = false;
    read_in_flight_ = true;
    const int32_t queued = copy_in_.read<&Storage::copy_io_done>(raw_, want, this);
    if (queued < 0) {
        read_in_flight_ = false;
        copy_error_ = queued;
        return false;
    }
    return true;
}

int32_t Storage::copy_begin(const char *from, const char *to, uint32_t offset, uint32_t bytes) {
    copy_error_ = ENAGA_FILE_OK;
    const int32_t opened = copy_in_.open(from, ENAGA_FILE_READ);
    if (opened < 0) return opened;
    int32_t size = copy_in_.size();
    if (size < 0) {
        copy_in_.close();
        return size;
    }
    if (bytes != kWholeFile) {
        // A part of it: the reads start at `offset` and stop after `bytes`.
        if (offset > uint32_t(size) || bytes > uint32_t(size) - offset) {
            copy_in_.close();
            return ENAGA_FILE_CARD_ERROR;
        }
        const int32_t sought = copy_in_.seek(offset);
        if (sought < 0) {
            copy_in_.close();
            return sought;
        }
        size = int32_t(bytes);
    }
    int i = 0;
    for (; i < kSamplePathBytes - 1 && to[i] != '\0'; i++) copy_dest_[i] = to[i];
    copy_dest_[i] = '\0';
    if (to[i] != '\0') {
        copy_in_.close();
        return ENAGA_FILE_BAD_PATH;
    }
    const int32_t made = copy_out_.open(copy_dest_, ENAGA_FILE_WRITE);
    if (made < 0) {
        copy_in_.close();
        return made;
    }
    copy_size_ = uint32_t(size);
    copy_pos_ = 0;
    copy_chunk_ = 0;
    if (copy_size_ == 0) {
        // Nothing to read: the empty copy is the copy, finished by the first copy_step.
        copy_writing_ = true;
        copy_io_result_ = 0;
        copy_io_done_ = true;
        return ENAGA_FILE_OK;
    }
    if (!copy_read()) {
        const int32_t why = copy_error_;
        copy_abandon();
        return why;
    }
    return ENAGA_FILE_OK;
}

void Storage::copy_abandon() {
    copy_in_.close();
    if (copy_out_.is_open()) {
        copy_out_.close();
        enaga::files::remove(copy_dest_);
    }
}

Storage::CopyState Storage::copy_step() {
    if (!copy_io_done_) return CopyState::busy;
    copy_io_done_ = false;
    const int32_t result = copy_io_result_;
    if (!copy_writing_) {
        if (result <= 0) {
            copy_error_ = result < 0 ? result : int32_t(ENAGA_FILE_CARD_ERROR);
            copy_abandon();
            return CopyState::failed;
        }
        copy_chunk_ = uint32_t(result);
        copy_writing_ = true;
        read_in_flight_ = true;
        const int32_t queued = copy_out_.write<&Storage::copy_io_done>(raw_, copy_chunk_, this);
        if (queued < 0) {
            read_in_flight_ = false;
            copy_error_ = queued;
            copy_abandon();
            return CopyState::failed;
        }
        return CopyState::busy;
    }
    if (result < 0 || uint32_t(result) != copy_chunk_) {
        // A short write is the card running out of room.
        copy_error_ = result < 0 ? result : int32_t(ENAGA_FILE_FULL);
        copy_abandon();
        return CopyState::failed;
    }
    copy_pos_ += copy_chunk_;
    if (copy_pos_ < copy_size_) {
        if (copy_read()) return CopyState::busy;
        copy_abandon();
        return CopyState::failed;
    }
    copy_in_.close();
    const int32_t closed = copy_out_.close();
    // It counts once the card says it holds the whole file, and not before.
    enaga::files::Info info{};
    const int32_t asked = closed < 0 ? closed : enaga::files::info(copy_dest_, info);
    if (asked != ENAGA_FILE_OK || info.size != copy_size_) {
        copy_error_ = asked != ENAGA_FILE_OK ? asked : int32_t(ENAGA_FILE_CARD_ERROR);
        enaga::files::remove(copy_dest_);
        return CopyState::failed;
    }
    return CopyState::done;
}

// --- PREP's WRITE ----------------------------------------------------------------
//
// app/storage.hpp (request_prep_write) has what it does. The order is what makes a pulled card
// safe: the record changes only after the card says it holds the whole file.

bool Storage::prep_write_to_project() const {
    char path[ENAGA_FILE_PATH_MAX + 1];
    if (!named_path(path, sizeof path, name_, "PROJECT.BIN")) return false;
    enaga::files::Info info{};
    return enaga::files::info(path, info) == ENAGA_FILE_OK;
}

bool Storage::request_prep_write(int track, int zone) {
    if (track < 0 || track >= kTracks || !card_usable_ || prep_writing()) return false;
    PrepPcm pcm;
    if (!zone_pcm(track, zone, pcm)) return false;
    prep_write_track_ = track;
    prep_write_zone_ = zone;
    prep_write_pending_ = true;
    return true;
}

void Storage::end_prep_write(const char *error) {
    if (copy_out_.is_open()) {
        copy_out_.close();
        enaga::files::remove(copy_dest_);
    }
    prep_write_track_ = -1;
    if (error != nullptr) {
        char *out = prep_write_text_;
        const char *end = prep_write_text_ + sizeof prep_write_text_ - 1;
        append_text(out, "NOT WRITTEN: ", end);
        append_text(out, error, end);
        *out = '\0';
        prep_write_message_ = prep_write_text_;
        char line[48];
        out = line;
        append_text(out, "prep write failed ", line + sizeof line - 1);
        append_text(out, error, line + sizeof line - 1);
        *out = '\0';
        enaga::log(line);
    }
    finish_job(error);
}

// The next part of the window rendered into raw_ (after the header on the first) and queued: a
// slice of kPrepRenderFrames at a time, giving way between them, so a 512 KiB render never holds
// the main loop. raw_ is the job's: nothing outside a job uses it. 1 queued, 0 failed (the caller
// ends the job), -1 the job must return now.
int Storage::prep_write_next() {
    PrepPcm pcm;
    if (!zone_pcm(prep_write_track_, prep_write_zone_, pcm)) return 0;
    const uint32_t frame_bytes = uint32_t(pcm.channels) * 2u;
    uint32_t at = 0;
    if (prep_write_done_ == 0) {
        enaga::wav::Format format{};
        format.encoding = enaga::wav::pcm;
        format.channels = uint16_t(pcm.channels);
        format.rate = uint32_t(ENAGA_SAMPLE_RATE);
        format.bits = 16;
        enaga::wav::header(raw_, format, prep_write_frames_ * frame_bytes);
        at = prep_write_bytes_ - prep_write_frames_ * frame_bytes;     // the header's size
    }
    uint32_t frames = (kPrepWriteChunkBytes - at) / frame_bytes;
    const uint32_t left = prep_write_frames_ - prep_write_done_;
    if (frames > left) frames = left;
    for (uint32_t done = 0; done < frames;) {
        if (done > 0) {
            if (!job_yield()) return -1;
            // The PCM again: nothing replaces it while this job runs, but the pointer is cheap.
            if (!zone_pcm(prep_write_track_, prep_write_zone_, pcm)) return 0;
        }
        const uint32_t n = frames - done < kPrepRenderFrames ? frames - done : kPrepRenderFrames;
        at += prep_render(pcm, prep_write_from_ + prep_write_done_ + done, n, prep_write_gain_,
                          raw_ + at);
        done += n;
    }
    prep_write_done_ += frames;
    prep_write_chunk_ = at;
    copy_io_done_ = false;
    read_in_flight_ = true;
    const int32_t queued = copy_out_.write<&Storage::copy_io_done>(raw_, at, this);
    if (queued < 0) {
        read_in_flight_ = false;
        return 0;
    }
    return 1;
}

// The file named and opened. False when the job ended here.
bool Storage::prep_write_setup() {
    const int track = prep_write_track_;
    PrepPcm pcm;
    if (track < 0 || !zone_pcm(track, prep_write_zone_, pcm)) {
        end_prep_write("NOT LOADED");
        return false;
    }
    const KitZone &zone = engine_->project().kit.tracks[track].zones[prep_write_zone_];
    const uint32_t end = zone.end == 0 || zone.end > pcm.frames ? pcm.frames : zone.end;
    const uint32_t start = zone.start < end ? zone.start : 0u;
    prep_write_from_ = start;
    prep_write_frames_ = end - start;
    prep_write_done_ = 0;
    const float db = 0.5f * float(zone_gain_sanitized(zone.gain));
    prep_write_gain_ = db == 0.0f ? 1.0f : enaga::dsp::exp2(db * (1.0f / 6.0206f));
    if (prep_write_frames_ < 4u) {
        end_prep_write("TOO SHORT");
        return false;
    }

    // Where: the project's SAMPLES once the project is on the card, /RECORD otherwise.
    char folder[kSamplePathBytes];
    prep_write_local_ = prep_write_to_project();
    if (prep_write_local_) {
        if (!samples_folder(folder, sizeof folder)) {
            end_prep_write("BAD PATH");
            return false;
        }
        const int32_t made = enaga::files::make_folder(folder);
        if (made < 0) {
            end_prep_write(enaga::files::error_name(made));
            return false;
        }
    } else {
        // /RECORD's parents are made by the open (run_take_write says why not here).
        char *out = folder;
        append_text(out, "/RECORD", folder + sizeof folder - 1);
        *out = '\0';
    }
    int folder_length = 0;
    while (folder[folder_length] != '\0') folder_length++;
    const int room = kSamplePathBytes - 1 - (folder_length + 1);
    char dest[kSamplePathBytes];
    bool named = false;
    for (int n = 1; n <= kPrepWriteNames && !named; n++) {
        char leaf[kSamplePathBytes];
        if (!prep_write_name(zone.path, n, room, leaf, int(sizeof leaf))) break;
        if (!collect_join(folder, leaf, dest)) break;
        enaga::files::Info info{};
        named = enaga::files::info(dest, info) == ENAGA_FILE_NOT_FOUND;
    }
    if (!named) {
        end_prep_write("NO NAME LEFT");
        return false;
    }
    int i = 0;
    for (; i < kSamplePathBytes - 1 && dest[i] != '\0'; i++) copy_dest_[i] = dest[i];
    copy_dest_[i] = '\0';
    const uint32_t frame_bytes = uint32_t(pcm.channels) * 2u;
    prep_write_bytes_ = 44u + prep_write_frames_ * frame_bytes;
    const int32_t opened = copy_out_.open(copy_dest_, ENAGA_FILE_WRITE);
    if (opened < 0) {
        prep_write_track_ = -1;
        end_prep_write(enaga::files::error_name(opened));
        return false;
    }
    return true;
}

// The background job: the file named and opened, then a part rendered and written at a time,
// one write in flight, giving way while Enaga writes it.
void Storage::run_prep_write() {
    if (!prep_write_setup()) return;
    for (;;) {
        const int next = prep_write_next();
        if (next < 0) return;
        if (next == 0) {
            end_prep_write("WRITE FAILED");
            return;
        }
        while (!copy_io_done_) {                     // Enaga is writing that part
            if (!job_yield()) return;
        }
        copy_io_done_ = false;
        if (copy_io_result_ < 0 || uint32_t(copy_io_result_) != prep_write_chunk_) {
            end_prep_write(copy_io_result_ < 0 ? enaga::files::error_name(copy_io_result_)
                                               : "CARD FULL");
            return;
        }
        if (prep_write_done_ >= prep_write_frames_) break;
    }
    const int32_t closed = copy_out_.close();
    enaga::files::Info info{};
    const int32_t asked = closed < 0 ? closed : enaga::files::info(copy_dest_, info);
    if (asked != ENAGA_FILE_OK || info.size != prep_write_bytes_) {
        enaga::files::remove(copy_dest_);
        prep_write_track_ = -1;
        end_prep_write(asked != ENAGA_FILE_OK ? enaga::files::error_name(asked) : "CARD ERROR");
        return;
    }

    // Whole on the card: the record plays it from here on.
    const int track = prep_write_track_;
    const int z = prep_write_zone_;
    KitTrack &kit = engine_->project_for_load().kit.tracks[track];
    if (z < int(kit.zone_count) && zone_set_path(kit, z, copy_dest_)) {
        KitZone &zone = kit.zones[z];
        zone.start = 0;
        zone.end = 0;
        zone.gain = 0;
        zone.flags = prep_write_local_ ? kZoneFlagLocal : uint8_t(0);
        // SLC MAN's points move with the window (the audio side's: points, then the count).
        if (z == 0 && kit.zone_count < 2 && kit.slice_mode == kSliceMan) {
            KitSliceMan man = kit.slice_man;
            prep_slices_after_write(man, prep_write_from_, prep_write_from_ + prep_write_frames_);
            for (int p = 0; p < int(man.count); p++) {
                Command point;
                point.cmd = Cmd::slice_man_point;
                point.track = uint8_t(track);
                point.step = uint8_t(p);
                point.u = man.at[p];
                post(point);
            }
            Command count;
            count.cmd = Cmd::slice_man_count;
            count.track = uint8_t(track);
            count.a = man.count;
            count.u = man.file_frames;
            post(count);
        }
        kit_dirty_ = true;
    }
    char *out = prep_write_text_;
    const char *end = prep_write_text_ + sizeof prep_write_text_ - 1;
    append_text(out, "WROTE ", end);
    append_text(out, collect_leaf_of(copy_dest_), end);
    *out = '\0';
    prep_write_message_ = prep_write_text_;
    char line[64];
    out = line;
    append_text(out, "prep write ", line + sizeof line - 1);
    append_text(out, copy_dest_, line + sizeof line - 1);
    *out = '\0';
    enaga::log(line);
    prep_write_track_ = -1;
    finish_job(nullptr);
    request_sample(track);
}

// --- collecting samples into the project ---------------------------------------
//
// app/storage.hpp (request_save_as) has the order and why a pulled card loses nothing.

void Storage::collect_skip(bool card_full) {
    if (card_full) {
        collect_full_ = true;
        collect_left_ = uint16_t(collect_left_ + (collect_plan_.count - collect_index_));
        collect_index_ = collect_plan_.count;
        return;
    }
    collect_left_++;
    collect_index_++;
}

void Storage::end_collect(const char *error) {
    char *out = collect_text_;
    const char *end = collect_text_ + sizeof collect_text_ - 1;
    if (error != nullptr) {
        append_text(out, "COLLECT: ", end);
        append_text(out, error, end);
    } else if (collect_full_) {
        append_text(out, "CARD FULL: ", end);
        append_number(out, collect_left_, end);
        append_text(out, " LEFT OUT", end);
    } else if (collect_left_ > 0) {
        append_number(out, collect_left_, end);
        append_text(out, " NOT COPIED", end);
    } else if (collect_missing_ > 0) {
        append_number(out, collect_missing_, end);
        append_text(out, collect_missing_ == 1 ? " SAMPLE MISSING" : " SAMPLES MISSING", end);
    } else if (collect_copied_ > 0) {
        append_text(out, "SAVED ", end);
        append_number(out, collect_copied_, end);
        append_text(out, collect_copied_ == 1 ? " SAMPLE" : " SAMPLES", end);
    } else if (collect_asked_) {
        append_text(out, "NOTHING TO COLLECT", end);
    }
    collect_asked_ = false;
    *out = '\0';
    collect_report_ = collect_text_[0] != '\0';
    // Done for this project once nothing was left behind for the card's sake: a missing file
    // cannot be copied by trying again, a full card can once there is room.
    if (error == nullptr && collect_left_ == 0) collect_wanted_ = false;
    // A line for the scenarios: copied, missing, left out.
    char line[40];
    char *l = line;
    const char *lend = line + sizeof line - 1;
    append_text(l, "collect ", lend);
    append_number(l, collect_copied_, lend);
    append_text(l, " ", lend);
    append_number(l, collect_missing_, lend);
    append_text(l, " ", lend);
    append_number(l, collect_left_, lend);
    *l = '\0';
    enaga::log(line);
    // The save goes ahead whatever happened: what was copied is marked, the rest stays where it
    // was, and the project is written either way. Straight on when the ring allows, so the two
    // read as one SAVE; otherwise service() starts it once the ring has drained.
    collect_done_ = true;
    finish_job(nullptr);
    if (save_pending_ && engine_->commands().empty()) {
        collect_done_ = false;
        autosave_ = false;
        save_pending_ = autosave_pending_ = false;
        begin_job(Job::save);
    }
}

void Storage::step_collect() {
    char own[kSamplePathBytes];
    if (!samples_folder(own, sizeof own)) {
        end_collect("BAD PATH");
        return;
    }
    Kit &kit = engine_->project_for_load().kit;

    if (step_ == 0) {
        step_ = 1;
        collect_copied_ = collect_missing_ = collect_left_ = 0;
        collect_full_ = false;
        collect_index_ = 0;
        // The marked paths name this folder from here on (a rename leaves them naming the old
        // one until a save), and a file already in it needs no copy, only the mark.
        collect_rebase(kit, own, true);
        if (collect_adopt(kit, own) > 0) kit_dirty_ = true;
        if (collect_plan(kit, own, collect_plan_) == 0) {
            end_collect(nullptr);
            return;
        }
        const int32_t made = enaga::files::make_folder(own);
        if (made < 0) end_collect(enaga::files::error_name(made));
        return;
    }

    if (copy_in_.is_open()) {
        const CopyState state = copy_step();
        if (state == CopyState::busy) return;
        if (state == CopyState::failed) {
            collect_skip(copy_error_ == ENAGA_FILE_FULL);
            return;
        }
        // Whole on the card: every record still playing the original now plays the copy. (One
        // that changed file meanwhile no longer names it, and is left as it is.)
        if (collect_mark(kit, collect_plan_.source[collect_index_], copy_dest_) > 0) {
            kit_dirty_ = true;
        }
        collect_copied_++;
        collect_index_++;
        return;
    }

    if (collect_index_ >= collect_plan_.count) {
        end_collect(nullptr);
        return;
    }

    // The next file, under a name nothing in the folder has yet: KICK.WAV, else KICK-2.WAV...
    const char *source = collect_plan_.source[collect_index_];
    {
        enaga::files::Info info{};
        const int32_t there = enaga::files::info(source, info);
        if (there == ENAGA_FILE_NOT_FOUND) {
            collect_missing_++;
            collect_index_++;
            return;
        }
    }
    int own_length = 0;
    while (own[own_length] != '\0') own_length++;
    const int room = kSamplePathBytes - 1 - (own_length + 1);
    char dest[kSamplePathBytes];
    bool named = false;
    for (int suffix = 1; suffix <= kCollectSuffixes && !named; suffix++) {
        char leaf[kSamplePathBytes];
        if (!collect_name(source, suffix, room, leaf, int(sizeof leaf))) break;
        if (!collect_join(own, leaf, dest)) break;
        enaga::files::Info info{};
        named = enaga::files::info(dest, info) == ENAGA_FILE_NOT_FOUND;
    }
    if (!named) {
        collect_skip(false);
        return;
    }
    const int32_t begun = copy_begin(source, dest);
    if (begun == ENAGA_FILE_NOT_FOUND) {
        collect_missing_++;
        collect_index_++;
    } else if (begun < 0) {
        collect_skip(begun == ENAGA_FILE_FULL);
    }
}

void Storage::request_new(bool blank) {
    // Queued, not done here. It used to run on the spot, and the UI calls this straight from a
    // key press -- with whatever edits that same press and the ones before it left in the ring.
    // `project_init` rewrites 1.03 MiB of pattern memory from the main context, and the audio
    // side applies pending edits to that memory whether or not the clock runs: two contexts
    // writing the same bytes, which is what app/storage.hpp's first protocol exists to rule out.
    // service() starts it once the ring is empty, as it does a load.
    //
    // The latest of a new project and a reload is the one the user meant.
    new_pending_ = true;
    new_blank_ = blank;
    new_bench_ = false;
    load_pending_ = false;
    open_pending_ = false;
}

bool Storage::quiet() const {
    return job_ == Job::idle && !save_pending_ && !autosave_pending_ && !load_pending_ &&
           !open_pending_ && !new_pending_ && sample_queue_ == 0 && !read_in_flight_;
}

bool Storage::needs_every_pass() const {
    return !quiet() || backlog_n_ != 0 || audition_want_ || audition_state_ != AuditionState::idle ||
           jam_state_ != JamState::idle || stems_state_ != JamState::idle || enaga::worker::running();
}

void Storage::begin_bench(bool from_autosave) {
    bench_dirty_[0] = project_dirty_;
    bench_dirty_[1] = kit_dirty_;
    bench_dirty_[2] = perform_dirty_;
    for (int b = 0; b < kBanks; b++) bench_dirty_[3 + b] = bank_dirty_[b];
    bench_from_auto_ = from_autosave;
    bench_ = true;
}

void Storage::bench_fresh() {
    request_new(false);
    new_bench_ = true;
}

void Storage::end_bench() {
    if (!bench_) return;
    bench_ = false;
    // As request_reload, from the folder the run's save went to; the name never changed.
    new_pending_ = false;
    new_bench_ = false;
    open_pending_ = false;
    load_autosave_ = bench_from_auto_;
    load_pending_ = true;
    bench_restore_ = true;
}

void Storage::forget_song_kits() {
    // What the browser showed and what a section asked for belong to the project that was.
    for (int i = kSongKitFirst; i < kKitBrowserSlots; i++) kit_slots_[i] = KitSlot{};
    sk_failed_entry_ = -1;
    live_kit_ = 0;
    live_kit_edited_ = false;
}

void Storage::start_new() {
    banner_serial_++;
    // RAM only: nothing is written until a save, so a new project cannot lose the one on the
    // card by itself.
    collect_wanted_ = false;
    if (!enaga::clock::running() || enaga::clock::stop()) {
        // The scenes and macros FIRST, then the project, then the post. `Cmd::project_loaded` is
        // what tells the audio side that everything it derives is stale -- the performance layer
        // included (app/engine.cpp sets its own `perform_dirty_` there) -- so it has to come
        // after every write it describes. This used to post first and then call
        // `performance_changed()`, a plain bool the audio side also writes, from this context.
        //
        // The FACTORY project, not a blank one (core/factory.hpp): `project_init` alone leaves
        // LVL 0 on every track, so NEW used to give a silent instrument with nothing in it.
        if (new_blank_) {
            blank_project(engine_->project_for_load(), engine_->scenes_for_load(),
                          engine_->macros_for_load());
        } else {
            factory_project(engine_->project_for_load(), engine_->scenes_for_load(),
                            engine_->macros_for_load());
        }
        post(Cmd::project_loaded);

        // BENCH's factory project is not a project of the user's: it keeps the user's name, is
        // never saved (begin_bench holds saves back) and changes no setting, so the next start
        // still opens what it would have. Its samples are swapped like any new project's.
        const bool bench = new_bench_;
        new_bench_ = false;

        // A new project takes a NEW NAME. Keeping the old one would make the next save overwrite
        // a project the user never asked to touch, which is the one unrecoverable mistake this
        // screen could make. The counter lives in the settings so the names stay distinct across
        // restarts; there is no file browser in M4 to offer anything better.
        //
        // A new name names a folder with nothing in it, so the next save has to write all ten:
        // `project_complete_` is what makes a save write every file. The dirty flags below are a
        // second, separate fact -- that RAM differs from the card, which the screen shows -- and
        // either one alone would get this save right, which is why deleting one of them is a
        // mutation no test can kill. Both are kept because each answers its own question.
        forget_song_kits();
        song_kits_from_[0] = '\0';
        if (!bench) {
            project_complete_ = false;
            const int32_t next = settings_.get(kKeyNewSeq, 0) + 1;
            settings_.set(kKeyNewSeq, next);
            char *out = name_;
            const char *end = name_ + kNameBytes - 1;
            append_text(out, "NEW", end);
            append_number(out, uint32_t(next), end);
            *out = '\0';
            // And it is the name the next start uses, so an autosave of this project is not
            // opened under the old one -- whose folder the next save would then overwrite with
            // it. Written to the card with the next save or autosave, which both save the
            // settings.
            settings_.set(kKeyProject, name_);
        }

        // Every track goes through the swap, so the previous project's samples come off their
        // tracks without anything writing over memory a voice is reading. Not pool_.reset(),
        // for the reason run_load gives.
        unfreeze_all();         // a frozen loop is the old project's sound
        sample_queue_ = 0xFFu;
        wanted_budget_ = uint32_t(kSampleBudgetDefaultMib) << 20;
        project_dirty_ = kit_dirty_ = perform_dirty_ = true;
        for (int b = 0; b < kBanks; b++) bank_dirty_[b] = true;
        error_ = nullptr;
        project_error_ = nullptr;
    } else {
        error_ = "EXT CLOCK";
    }
}

bool Storage::open_last() {
    // The autosave is offered when it is newer, which docs/SPEC.md asks for. There is no
    // timestamp in `files::Info` -- it carries a name, a size and flags and nothing else -- so
    // "newer" is a counter STRATA keeps itself, bumped on every save of either kind.
    const int32_t project_seq = settings_.get(kKeyProjectSeq, 0);
    const int32_t auto_seq = settings_.get(kKeyAutoSeq, 0);

    char path[ENAGA_FILE_PATH_MAX + 1];
    // `>` and `>=` differ only on a tie, and the two counters cannot tie once either exists:
    // they are written from one `save_seq_` that every save bumps first. Both 0 is a card with
    // neither, where the choice does not matter.
    const bool prefer_auto = auto_seq > project_seq;
    if (prefer_auto && project_path(path, sizeof path, true, kProjectFile)) {
        enaga::files::Info info;
        if (enaga::files::info(path, info) == ENAGA_FILE_OK) {
            load_autosave_ = true;
            load_pending_ = true;
            return true;
        }
    }
    if (project_path(path, sizeof path, false, kProjectFile)) {
        enaga::files::Info info;
        if (enaga::files::info(path, info) == ENAGA_FILE_OK) {
            load_autosave_ = false;
            load_pending_ = true;
            return true;
        }
    }
    // Nothing on the card. Not an error: a first run keeps the engine's built-in default pattern.
    return false;
}

void Storage::note_command(Cmd cmd, int live_bank, int target_bank) {
    // PROJECT's slot copy and clear write the bank under the cursor, not the live one.
    const bool slot_edit = cmd == Cmd::pattern_copy || cmd == Cmd::pattern_clear ||
                           cmd == Cmd::pattern_double || cmd == Cmd::launch_capture;
    const int bank = slot_edit && target_bank >= 0 ? target_bank : live_bank;
    if (mutates_pattern(cmd) && project_index_valid(bank, 0)) {
        bank_dirty_[bank] = true;
    }
    if (mutates_kit(cmd)) {
        kit_dirty_ = true;
        if (live_kit_ != 0) live_kit_edited_ = true;
    }
    if (mutates_project(cmd)) project_dirty_ = true;
    if (mutates_perform(cmd)) perform_dirty_ = true;
}

bool Storage::dirty() const {
    if (project_dirty_ || kit_dirty_ || perform_dirty_) return true;
    for (int b = 0; b < kBanks; b++) {
        if (bank_dirty_[b]) return true;
    }
    return false;
}

// --- the card -------------------------------------------------------------

void Storage::on_card(bool usable) {
    // A card that came or went may hold anything, so forget whether the project is complete on
    // it. The flag says "all ten files are there", and after a swap that is a claim about a card
    // nobody has looked at: the one left behind might hold a different project, an older copy of
    // this one, or nothing. Getting it wrong writes only the dirty files onto a card with none,
    // which is the data-loss `project_complete_` exists to prevent, arriving by another route.
    //
    // On the transition only, so a redundant on_card(true) does not force a full save every time.
    if (usable != card_usable_) project_complete_ = false;

    // Whatever the kit library said is about a card that may no longer be in the slot.
    for (int i = 0; i < kKitBrowserSlots; i++) kit_slots_[i] = KitSlot{};
    kit_save_slot_ = kit_load_slot_ = -1;
    // And the sounds bank: read again from whatever card is there when SOUNDS next asks. A write
    // still waiting is dropped with it: it was meant for the card that went.
    sound_bank_state_ = SoundBankState::none;
    sound_read_pending_ = sound_write_pending_ = false;

    card_usable_ = usable;
    if (usable) {
        error_ = nullptr;
        // Whatever the kit names, offered again. Every track that was loading or loaded when the
        // card went out was failed below, so without this they stay silent until the user asks
        // track by track. Each one still goes through the full swap, so this is safe even while
        // something is playing.
        request_all_samples();
        return;
    }
    // Every handle opened before a removal is already dead (<enaga/app.hpp>), and a load in
    // flight owns `raw_` until its callback -- which will still arrive, with an error. So the job
    // is abandoned here but `read_in_flight_` is left alone: nothing may reuse that buffer until
    // Enaga has finished with it.
    //
    // (`sample_track_` is -1 whenever no sample job runs, so the job test is belt and braces, and
    // the `sample_queue_ = 0` below is re-filled by the request_all_samples a returning card
    // makes. Both survive mutation for that reason.)
    // An audition stops: its read or its stream is dead with the card.
    stop_audition();
    // A jam stops too: its stream died with the card. What reached the card before is kept, but
    // its header cannot be written now, so the file says it is empty (a reader that trusts the
    // data that follows still plays it).
    if (!usable && jam_state_ == JamState::recording) stop_jam("CARD OUT: JAM CUT");
    // A long file's handle is dead with the card; closing it ends its pending read CANCELLED.
    chunk_file_.close();
    chunked_ = false;
    // A take half written: its handle is dead too, and the buffer goes back to the audio side,
    // or the next RESAMPLE could never arm. The file left on the card is cut short.
    if (job_ == Job::take_write) {
        if (take_file_.is_open()) take_file_.close();
        take_write_done_ = false;
        take_track_ = -1;
        post(Cmd::resample_release);
    }
    // A collect half way: both handles are dead. What was copied and marked stays marked (the
    // copies are whole on the card), the rest is copied by the next save.
    if (job_ == Job::collect || job_ == Job::project_rename || job_ == Job::samples) {
        copy_in_.close();
        copy_out_.close();
    }
    // A WRITE half way: the track stays on its file; the part on the card is cut short, and
    // the next WRITE takes another name only if this one is still there.
    if (job_ == Job::prep_write) {
        copy_out_.close();
        prep_write_track_ = -1;
        prep_write_message_ = "CARD OUT: NOT WRITTEN";
    }
    prep_write_pending_ = false;
    collect_done_ = false;
    collect_report_ = false;
    collect_asked_ = false;
    if (job_ == Job::sample_epoch || job_ == Job::sample_read || job_ == Job::sample_convert ||
        job_ == Job::sample_resample || job_ == Job::sample_chunk || job_ == Job::sample_widen) {
        if (sample_track_ >= 0) {
            if (staging_) pool_.release(staging_slot(sample_track_));
            else pool_.fail(sample_track_);
        }
        sample_track_ = -1;
        zone_load_ = false;
        staging_ = false;
    }
    // A project load cut off half way has already written its first files into RAM: the files
    // read so far are the new project's, the rest still the old one's, and the audio side was
    // never told (Cmd::project_loaded comes last). Left like that, the next save wrote the mix
    // over a project -- over the one being OPENED, whose name was already in `name_`, with every
    // file, because a card that came back is not `project_complete_`. So the load is asked for
    // again and goes from its first file when a card returns, and an open gives the name back
    // meanwhile, as a refused open does (finish_job). Unlike a load still only PENDING, which
    // has touched nothing and is dropped below
    // (storage_a_load_already_asked_for_is_cancelled_by_pulling_the_card).
    const bool load_cut_off = job_ == Job::load;
    const bool open_cut_off = load_cut_off && opening_;
    if (open_cut_off) copy_name(name_, kept_name_, kNameBytes);
    job_ = Job::idle;
    save_pending_ = autosave_pending_ = load_pending_ = open_pending_ = opening_ = false;
    if (load_cut_off) {
        load_pending_ = true;
        load_autosave_ = autosave_;
        open_pending_ = open_cut_off;   // open_name_ still names it
    }
    kit_scan_pending_ = false;
    // A rename or delete stops where it was; the order its files go in is what makes that safe.
    // A listing it had in flight still answers, and step_delete waits for that before another.
    op_pending_ = Op::none;
    sample_queue_ = 0;
    error_ = "NO CARD";
}

// --- the job in flight ----------------------------------------------------

void Storage::begin_job(Job job) {
    job_ = job;
    job_serial_++;
    step_ = 0;      // finish_job zeroes it too; either alone suffices, and each survives deletion

    error_ = nullptr;

    // A SAVE or a LOAD also clears the PROJECT error, which the sample jobs do not.
    //
    // Why there are two. `run_load` ends by queueing the sample swaps, so the very next
    // `service()` pass used to start one and wipe the reason the load had just refused a file --
    // and `update()` runs over 750 times a second against a screen that draws at 20 fps, so a
    // damaged file was SILENT, against docs/SPEC.md's "refused with a message on screen".
    //
    // Making `error_` survive a sample job instead would have broken its own documented
    // contract, "sticky until the next job starts", which three tests rightly hold it to. So the
    // project's reason gets a slot of its own, and `last_error()` prefers the newer of the two.
    // A rename or a delete is a project job too: its reason is about a project, and it is what
    // the screen should say over a stale one from before it.
    if (job == Job::save || job == Job::load || job == Job::project_rename ||
        job == Job::project_delete) {
        project_error_ = nullptr;
    }
}

void Storage::finish_job(const char *error) {
    banner_serial_++;
    // One log line per finished SAVE or LOAD, and only those. It is the only way an emulator
    // scenario can see whether a save worked: pattern memory cannot be read from outside the
    // app and the screen comes back as a bitmap, which is the same reason app/app.cpp logs its
    // `g.... u..` edit signature (tests/scenario_m3.sh explains it at length).
    //
    // Deliberately NOT logged for the sample jobs. Enaga's log ring holds sixteen lines, and a
    // project open queues eight sample jobs -- which would push every other line out of the ring
    // and break the scenarios that read it.
    if (job_ == Job::save || job_ == Job::load) {
        const bool saving = job_ == Job::save;
        if (error != nullptr) {
            char line[40];
            char *out = line;
            const char *what = saving ? "save failed " : "load failed ";
            while (*what != '\0') *out++ = *what++;
            const char *why = error;
            // 12 + 24 + NUL fits 40 with room to spare, so `<=` here is not an overflow either.
            while (*why != '\0' && out < line + 36) *out++ = *why++;
            *out = '\0';
            enaga::log(line);
        } else {
            enaga::log(saving ? (autosave_ ? "autosaved" : "saved") : "loaded");
            if (saving) {
                saves_done_++;
                last_save_auto_ = autosave_;
            }

            // The PROJECT folder now holds all ten files: a save that got here wrote every one
            // it was asked for, and a load that got here found every one it needed. Only for the
            // project folder -- an autosave says nothing about what is in the project's own.
            // A failed save leaves this alone, so the next one writes everything again.
            if (!autosave_) project_complete_ = true;
        }
        // What the collect before it did, said once the save it was for has landed.
        if (saving && !autosave_ && collect_report_) {
            collect_report_ = false;
            if (error == nullptr) collect_message_ = collect_text_;
        }
    }

    // An open that could not read the project's PROJECT.BIN changed nothing in RAM (load_file
    // stops there), so the project keeps its own name. One that got through is now the project
    // the next start opens: named in the settings and counted newer than any autosave, which
    // still holds the project that was left.
    if (job_ == Job::load && opening_) {
        opening_ = false;
        if (error != nullptr) {
            copy_name(name_, kept_name_, kNameBytes);
        } else {
            save_seq_++;
            settings_.set(kKeyProjectSeq, int32_t(save_seq_));
            settings_.set(kKeyProject, name_);
            settings_.save();
        }
    }

    // A RESAMPLE take's write, the same: `take written` or `take failed <why>`.
    if (job_ == Job::take_write) {
        char line[40];
        char *out = line;
        const char *end = line + 36;
        append_text(out, error != nullptr ? "take failed " : "take written", end);
        if (error != nullptr) append_text(out, error, end);
        *out = '\0';
        enaga::log(line);
    }

    // The kit library's two writes and reads get a line too, for the same reason: a scenario can
    // see nothing else of them. The scan does not -- sixteen passes of it would be noise.
    if (job_ == Job::kit_save || job_ == Job::kit_load) {
        char line[40];
        char *out = line;
        const char *end = line + 36;
        append_text(out, job_ == Job::kit_save ? "kit save" : "kit load", end);
        append_text(out, error != nullptr ? " failed " : (job_ == Job::kit_save ? "d" : "ed"),
                    end);
        if (error != nullptr) append_text(out, error, end);
        *out = '\0';
        enaga::log(line);
    }

    // A rename or a delete gets a line too: the scenarios see nothing else of it. A rename's
    // reason travels through the delete of what it had made (del_carried_).
    if (job_ == Job::project_rename || job_ == Job::project_delete) {
        const bool renaming = job_ == Job::project_rename || del_for_rename_;
        if (job_ == Job::project_delete && error == nullptr) error = del_carried_;
        char line[40];
        char *out = line;
        const char *end = line + 36;
        append_text(out, renaming ? "rename" : "delete", end);
        append_text(out, error != nullptr ? " failed " : "d", end);
        if (error != nullptr) append_text(out, error, end);
        *out = '\0';
        enaga::log(line);
        del_for_rename_ = false;
        del_carried_ = nullptr;
    }

    // A long file read in chunks is finished with whichever way its job ended, and so is a
    // stream's head (a stream that got as far as hand_stream_over has its own plan by now).
    if (chunk_file_.is_open()) chunk_file_.close();
    chunked_ = false;
    streaming_ = false;

    const bool project_job = job_ == Job::save || job_ == Job::load ||
                             job_ == Job::project_rename || job_ == Job::project_delete;
    job_ = Job::idle;
    step_ = 0;
    if (error != nullptr) error_ = error;
    // And kept where the sample swaps that follow a load cannot reach it. From `error_`, not only
    // from `error`: a load that refuses one file carries on with the rest -- load_file records
    // the reason in `error_` and finishes with nullptr -- and that reason is the one the screen
    // most needs. Taking it from `error` alone left it in the slot the very next sample job
    // clears, which is the bug `project_error_` was added to fix.
    if (project_job && error_ != nullptr) project_error_ = error_;
}

// --- the background jobs ----------------------------------------------------
//
// app/storage.hpp's header comment has the design. Each runs as enaga::worker's job: in the main
// context, between Enaga's passes, never during update(), draw() or an event, so it shares this
// object with service() and the UI with no locks. It gives way at job_yield() often (Enaga stops
// an app whose job holds on for a second), and between two yields nothing else of the app runs.

void Storage::start_worker(Job job) {
    begin_job(job);
    worker_job_ = job;
    worker_serial_ = job_serial_;
    worker_stopping_ = false;
    if (enaga::worker::start(this, &Storage::worker_entry)) return;
    // Refused only while another job runs, and service() starts none then: not expected. Each
    // job's own ending, so whatever it holds goes back.
    switch (job) {
        case Job::take_write: end_take_write("BUSY"); return;
        case Job::prep_write: end_prep_write("BUSY"); return;
        case Job::starters: end_starters("BUSY"); return;
        default: finish_job("BUSY"); return;
    }
}

void Storage::worker_entry(void *self) {
    Storage &s = *static_cast<Storage *>(self);
    switch (s.worker_job_) {
        case Job::load: s.run_load(); break;
        case Job::starters: s.run_starters(); break;
        case Job::take_write: s.run_take_write(); break;
        case Job::prep_write: s.run_prep_write(); break;
        default: break;
    }
    // The app is stopping (another app chosen, or power off), and the job stopped where it was.
    // A file being written is closed: stop() runs next and nothing else will. A load is left as
    // it is: save_for_shutdown sees job_ == load and leaves the card alone (RAM is half one
    // project, half the other), and the next start opens the project again.
    if (s.worker_stopping_ && s.job_ == s.worker_job_ && s.job_serial_ == s.worker_serial_) {
        if (s.job_ == Job::take_write && s.take_file_.is_open()) s.take_file_.close();
        if (s.job_ == Job::prep_write && s.copy_out_.is_open()) {
            s.copy_out_.close();
            enaga::files::remove(s.copy_dest_);      // cut short: no use to anyone
        }
    }
}

bool Storage::job_yield() {
    if (!enaga::worker::yield()) {
        worker_stopping_ = true;
        return false;
    }
    // on_card abandoned it (job_ idle), or anything since began another.
    return job_ == worker_job_ && job_serial_ == worker_serial_;
}

bool Storage::job_quiet() {
    while (backlog_n_ != 0 || !engine_->commands().empty()) {
        if (!job_yield()) return false;
    }
    return true;
}

void Storage::job_read_done(int32_t result) {
    job_read_result_ = result;
    job_read_done_ = true;
}

int32_t Storage::job_read(const char *path) {
    job_read_done_ = false;
    const int32_t queued = enaga::files::load<&Storage::job_read_done>(path, file_, kFileBytes, this);
    if (queued < 0) return queued;
    while (!job_read_done_) {
        if (job_yield()) continue;
        // file_ is Enaga's until the callback. An abandoned job waits for it (after a removal it
        // comes at once, with an error), so nothing reuses the buffer meanwhile: service() starts
        // nothing while a job runs. A stopping app's does not wait.
        while (!job_read_done_ && !worker_stopping_ && enaga::worker::yield()) {
        }
        return kJobGone;
    }
    return job_read_result_;
}

const char *Storage::busy_text() const {
    switch (job_) {
        case Job::save: return autosave_ ? "AUTOSAVING" : "SAVING";
        case Job::load: return "LOADING";
        case Job::sample_epoch: return "SWAPPING";
        case Job::sample_read: return "READING";
        case Job::sample_convert: return "CONVERTING";
        case Job::sample_chunk: return "LOADING LONG";
        case Job::sample_resample: return "RESAMPLING";
        case Job::sample_widen: return "WIDENING";
        case Job::take_write: return "WRITING";
        case Job::prep_write: return "WRITING";
        case Job::kit_scan: return "READING KITS";
        case Job::kit_save: return "SAVING KIT";
        case Job::kit_load: return "LOADING KIT";
        case Job::project_rename: return "RENAMING";
        case Job::project_delete: return del_for_rename_ ? "RENAMING" : "DELETING";
        case Job::starters: {
            // STARTERS 3/10
            char *out = busy_line_;
            const char *end = busy_line_ + sizeof busy_line_ - 1;
            append_text(out, "STARTERS ", end);
            int p = 0;
            while (p + 1 < starter_project_count() && starter_project(p + 1).first_file <= step_) {
                p++;
            }
            append_number(out, uint32_t(p + 1), end);
            append_text(out, "/", end);
            append_number(out, uint32_t(starter_project_count()), end);
            *out = '\0';
            return busy_line_;
        }
        case Job::samples: {
            // SAMPLES 12/201
            char *out = busy_line_;
            const char *end = busy_line_ + sizeof busy_line_ - 1;
            append_text(out, "SAMPLES ", end);
            const int at = step_ < sample_pack_file_count() ? step_ + 1 : step_;
            append_number(out, uint32_t(at), end);
            append_text(out, "/", end);
            append_number(out, uint32_t(sample_pack_file_count()), end);
            *out = '\0';
            return busy_line_;
        }
        case Job::collect: {
            // COLLECT 3/11
            char *out = busy_line_;
            const char *end = busy_line_ + sizeof busy_line_ - 1;
            append_text(out, "COLLECT ", end);
            const int at = collect_index_ < collect_plan_.count ? collect_index_ + 1
                                                                 : collect_plan_.count;
            append_number(out, uint32_t(at), end);
            append_text(out, "/", end);
            append_number(out, uint32_t(collect_plan_.count), end);
            *out = '\0';
            return busy_line_;
        }
        default: return nullptr;
    }
}

namespace {
constexpr const char *kBannerLoading = "LOADING";
constexpr const char *kBannerSaving = "SAVING";
constexpr const char *kBannerAutosaving = "AUTOSAVING";
}  // namespace

const char *Storage::banner_text() const {
    // Running. COLLECT is the first part of a deliberate save (request_save_as), so it is one.
    if (job_ == Job::save) return autosave_ ? kBannerAutosaving : kBannerSaving;
    if (job_ == Job::collect) return kBannerSaving;
    if (job_ == Job::load) return kBannerLoading;
    // Asked for, and the next thing service() starts: in its order. One waiting behind another
    // job (a sample load after an open) says nothing until that job is done, as it did before.
    if (job_ != Job::idle || enaga::worker::running()) return nullptr;
    const bool saves = card_usable_ && (save_pending_ || autosave_pending_);
    if (new_pending_ && !saves) return kBannerLoading;   // NEW PROJECT, LOAD DEMO, BENCH's
    if (!card_usable_) return nullptr;                    // waits for a card: no banner
    if (load_pending_) return kBannerLoading;
    if (save_pending_) return kBannerSaving;
    if (autosave_pending_) return kBannerAutosaving;
    return nullptr;
}

int Storage::progress() const {
    switch (job_) {
        case Job::save:
            return step_ * 100 / (kFileCount + int(kSongKits));
        case Job::load:
            return step_ * 100 / kFileCount;
        // 32-bit arithmetic, deliberately. A 64-bit divide here pulled libgcc's
        // __c6xabi_divull into the link, and on this toolchain that object also drags in the
        // ARM-style unwinder, whose __exidx_start / __exidx_end the app's linker script does not
        // define -- so the whole app failed to LINK for the sake of a percentage on the screen.
        // (That is the same failure seawaffle/enaga#1 fixes from the other side, and
        // core/pcm.cpp hand-writes div_u64 rather than divide 64-bit for the same reason.)
        //
        // Both products fit: frames are capped at kSrcFrames (2,880,000) and at the 24 bits
        // Cmd::set_sample carries (16,777,215), so times 100 they stay inside a uint32_t.
        case Job::sample_convert:
        case Job::sample_chunk:
            return src_frames_ == 0 ? 0 : int(src_done_ * 100u / src_frames_);
        case Job::sample_read:
            // Between two chunks of a long file: how far it has got, not 0.
            return chunked_ && src_frames_ != 0 ? int(src_done_ * 100u / src_frames_) : 0;
        case Job::sample_resample:
            return out_frames_ == 0 ? 0 : int(out_done_ * 100u / out_frames_);
        case Job::kit_scan:
            return step_ * 100 / kKitBrowserSlots;
        case Job::project_rename:
            return step_ * 100 / (kFileCount + int(kSongKits) + 1);
        case Job::collect:
            return collect_plan_.count == 0 ? 0 : collect_index_ * 100 / collect_plan_.count;
        case Job::starters:
            return step_ * 100 / starter_file_count();
        case Job::samples: {
            // By bytes, not files: the kicks are small and the chords long. 32-bit only, so in
            // KiB (the pack is 17 MB) with the part of the WAV in flight counted too.
            uint32_t done = 0;
            for (int i = 0; i < step_ && i < sample_pack_file_count(); i++) {
                done += sample_pack_file(i).bytes >> 10;
            }
            if (copy_in_.is_open()) done += copy_pos_ >> 10;
            const uint32_t all = sample_pack_total_bytes() >> 10;
            return all == 0 ? 0 : int(done * 100u / all);
        }
        default:
            return 0;
    }
}

int Storage::loading_track() const { return sample_track_; }

void Storage::service() {
    // A command that did not fit in the ring goes first, and until it has, nothing moves on.
    if (!flush_backlog()) return;

    // Streams before anything else, every pass and whatever job runs: a restart has the head's
    // two seconds to be reopened, and a 2 MiB chunk read must not stand in its way.
    service_streams();
    // The audition likewise: a press should be heard at once, not after a save.
    service_audition();
    // And JAM REC: a full card or a stop must not wait behind a job either.
    service_jam();
    service_stems();

    // Freeze next, whatever job runs and with or without a card: it is RAM only, and a loop
    // whose slot is waiting to be given back should not wait behind a save.
    if (service_freeze()) return;

    // A new project first, and before the card check: it is RAM only, so it needs no card. It
    // waits for an idle loader and an empty ring like a load, and for a save asked for before
    // it, which belongs to the project being replaced.
    if (new_pending_ && !start_held_ && job_ == Job::idle && engine_->commands().empty() &&
        !(card_usable_ && (save_pending_ || autosave_pending_))) {
        new_pending_ = false;
        start_new();
        return;
    }

    if (!card_usable_) return;

    // A section's KIT, ahead of its boundary: between the steps of whatever else runs.
    service_section_kits();

    // A save or a load is one file per pass, and the UI runs between passes. The ring was empty
    // when the job STARTED (below), but an edit posted since can be applied by the audio side in
    // the middle of this pass -- audio() preempts the main context -- so a save would serialize
    // a step half old and half new, and a load would have two contexts writing the same pattern
    // bytes. So every pass waits for the ring exactly as the first one did. A knob turned without
    // pause holds the job back until it stops; that is the same trade the start already makes.
    if ((job_ == Job::save || job_ == Job::load) && !engine_->commands().empty()) return;

    switch (job_) {
        case Job::save: step_save(); return;
        // The background job runs these (start_worker).
        case Job::load:
        case Job::take_write:
        case Job::prep_write:
        case Job::starters: return;
        case Job::sample_epoch: step_sample_epoch(); return;
        case Job::sample_read: 
            // Nothing to do but wait: Enaga works the load in the main loop between callbacks.
            if (read_done_) {
                read_done_ = false;   // and again before every read starts, so equivalent
                if (read_result_ < 0) {
                    fail_sample(enaga::files::error_name(read_result_));
                } else if (chunked_) {
                    // The chunk is in raw_ after whatever part of a frame was carried over.
                    chunk_have_ = chunk_carry_ + uint32_t(read_result_);
                    chunk_file_pos_ += uint32_t(read_result_);
                    chunk_pos_ = 0;
                    begin_job(Job::sample_chunk);
                    step_sample_chunk();
                } else {
                    // The job has to MOVE ON here. Leaving it at sample_read would stall after
                    // this first slice: the next pass would find read_done_ false and do nothing.
                    begin_job(Job::sample_convert);
                    step_sample_convert();   // the header is parsed there, on the first slice
                }
            }
            return;
        case Job::sample_convert: step_sample_convert(); return;
        case Job::sample_resample: step_sample_resample(); return;
        case Job::sample_chunk: step_sample_chunk(); return;
        case Job::sample_widen: step_sample_widen(); return;
        case Job::kit_scan: step_kit_scan(); return;
        case Job::project_rename: step_rename(); return;
        case Job::project_delete: step_delete(); return;
        case Job::collect: step_collect(); return;
        case Job::samples: step_samples(); return;
        // Both run start to finish in the pass that begins them, so neither is ever found here.
        case Job::kit_save:
        case Job::kit_load:
        case Job::idle: break;
    }

    // A background job abandoned by on_card returns at its next yield, which may wait for a read
    // Enaga still has file_ for. Nothing starts until it has: one job at a time, and file_ free.
    if (enaga::worker::running()) return;

    // Your own sounds: one small file, no engine state, so the ring need not be empty. Not while
    // a sample read is in flight, which owns the card until its callback.
    if (sound_write_pending_ && card_usable_ && !read_in_flight_) {
        run_sound_write();
        return;
    }
    if (sound_read_pending_ && card_usable_ && !read_in_flight_) {
        run_sound_read();
        return;
    }

    // Idle. A save or a load may only start once the ring is empty: see the protocols in
    // app/storage.hpp. Nothing here spins -- an un-drained ring simply means "not this pass".
    if (!engine_->commands().empty()) return;

    // A project load or save waits for its banner to be on the screen (hold_start).
    if (start_held_ && (load_pending_ || save_pending_ || autosave_pending_)) return;

    if (load_pending_) {
        // A load writes 1.03 MiB into pattern memory, so the transport has to be stopped first.
        // Under an external clock `stop()` returns false and the load is refused, which is
        // CLAUDE.md's rule about handling the refusal rather than loading anyway.
        if (enaga::clock::running() && !enaga::clock::stop()) {
            load_pending_ = open_pending_ = false;
            error_ = "EXT CLOCK";
            return;
        }
        load_pending_ = false;
        autosave_ = load_autosave_;
        // An open reads the other project's folder: the name changes now, for project_path, and
        // goes back in finish_job if that folder turns out not to hold a project.
        opening_ = open_pending_;
        open_pending_ = false;
        if (opening_) {
            copy_name(kept_name_, name_, kNameBytes);
            copy_name(name_, open_name_, kNameBytes);
        }
        forget_song_kits();
        song_kits_from_[0] = '\0';     // a SAVE AS not yet saved is dropped with the project
        // A SAVE AS's copy not yet done belongs to the project being left.
        collect_wanted_ = false;
        start_worker(Job::load);
        return;
    }
    if (save_pending_ || autosave_pending_) {
        // A deliberate save collects first (request_save_as): after a SAVE AS, or whenever the
        // project has collected files and may have gained new ones. Its own job, so the copies
        // need no empty ring, and the save after it waits for one as always.
        // A file picked from the project's own folder (the browser's PROJECT) counts as
        // collected: marked here, so the save after it collects what else was added.
        if (save_pending_ && !collect_done_) {
            char own[kSamplePathBytes];
            if (samples_folder(own, sizeof own) &&
                collect_adopt(engine_->project_for_load().kit, own) > 0) {
                kit_dirty_ = true;
            }
        }
        if (save_pending_ && !collect_done_ &&
            (collect_wanted_ || collect_any_local(engine_->project().kit))) {
            if (read_in_flight_) return;   // raw_ is still Enaga's from a job the card cut off
            begin_job(Job::collect);
            return;
        }
        collect_done_ = false;
        autosave_ = !save_pending_;
        save_pending_ = autosave_pending_ = false;
        begin_job(Job::save);
        return;
    }
    // A rename or a delete: after a save, which belongs to the project as it was asked for.
    if (op_pending_ != Op::none) {
        start_op();
        return;
    }
    // The starter projects likewise: they touch only the card.
    if (starters_pending_) {
        starters_pending_ = false;
        starters_added_ = starters_there_ = 0;
        start_worker(Job::starters);
        return;
    }
    // And the sample pack.
    if (samples_pending_) {
        samples_pending_ = false;
        samples_added_ = samples_there_ = 0;
        samples_checked_ = false;
        begin_job(Job::samples);
        return;
    }
    // The kit library. After a project save or load -- which may be about to replace the kit a
    // save would store -- and before the samples, because a recall queues swaps of its own.
    // Each is one file, done in this pass: the ring is empty (checked above), so the audio side
    // has applied every edit and the `kit_store` a save posted, and is writing nothing.
    if (kit_save_slot_ >= 0) {
        run_kit_save();
        return;
    }
    if (kit_load_slot_ >= 0 && !read_in_flight_) {
        run_kit_load();
        return;
    }
    if (kit_scan_pending_) {
        kit_scan_pending_ = false;
        begin_job(Job::kit_scan);
        return;
    }

    // A finished take, before the sample queue: the whole point is that it is written and then
    // loaded back, and the load-back goes through that same queue.
    if (take_pending_ &&
        engine_->status().resample_state.load(std::memory_order_relaxed) == 3u) {
        take_pending_ = false;
        start_worker(Job::take_write);
        return;
    }

    // PREP's WRITE, before the sample queue: the track's PCM must be the one PREP showed.
    if (prep_write_pending_ && !read_in_flight_) {
        prep_write_pending_ = false;
        start_worker(Job::prep_write);
        return;
    }

    if (sample_queue_ != 0 && !read_in_flight_) {
        start_next_sample();
        return;
    }

    // A held section kit's files, ahead of its boundary (start_stage), once nothing the
    // playing project asked for is waiting.
    if (stage_queue_ != 0 && sk_busy_ && !read_in_flight_) {
        start_stage();
        return;
    }

    // A project's budget, applied once every track has been through the swap above. It cannot be
    // applied earlier: SamplePool::set_budget refuses to shrink below what is already reserved
    // rather than stranding a loaded sample, and until the clears have run the previous project's
    // ranges are still reserved. By here nothing is, so this cannot fail -- and if it ever does,
    // the budget stays higher than the project asked, which only ever allows more.
    if (wanted_budget_ != 0 && !read_in_flight_) {
        const uint32_t wanted = wanted_budget_;
        wanted_budget_ = 0;     // set_budget is idempotent, so re-applying it is harmless
        if (!pool_.set_budget(wanted)) error_ = "BUDGET BUSY";
    }
}

// --- saving ---------------------------------------------------------------

void Storage::step_save() {
    char path[ENAGA_FILE_PATH_MAX + 1];

    // The folder first. make_folder makes parents too and is OK if it already exists.
    if (step_ == 0) {
        if (!folder_path(path, sizeof path, autosave_)) {
            finish_job("BAD PATH");
            return;
        }
        const int32_t made = enaga::files::make_folder(path);
        if (made < 0) {
            finish_job(enaga::files::error_name(made));
            return;
        }
    }

    // One file per pass. A bank is about 129 KiB, which docs/SPEC.md budgets at tens of
    // milliseconds of the UI and none of the audio.
    const int index = step_;
    step_++;

    // An autosave writes everything: it is a snapshot, and the dirty flags describe how RAM
    // differs from the PROJECT, not from the autosave.
    //
    // And so does the FIRST save of a project, for the same reason turned around: there is no
    // file on the card for a flag to differ from, so "only what changed" is every file. Without
    // this, a first save wrote KIT.BIN alone -- `request_save` is what marks the kit -- and the
    // ten others never existed, so reloading the project failed with NOT FOUND.
    const bool all = autosave_ || !project_complete_;
    uint32_t bytes = 0;
    const char *file = nullptr;
    SerializeResult res = SerializeResult::ok;
    const Project &project = engine_->project();

    if (index == kFileProject) {
        if (!all && !project_dirty_) return;
        file = kProjectFile;
        res = project_write(project, file_, kFileBytes, &bytes);
    } else if (index == kFileKit) {
        if (!all && !kit_dirty_) return;
        file = kKitFile;
        res = kit_write(project.kit, file_, kFileBytes, &bytes);
    } else if (index == kFilePerform) {
        if (!all && !perform_dirty_) return;
        file = kPerformFile;
        res = perform_write(engine_->scenes(), engine_->macros(), file_, kFileBytes, &bytes);
    } else if (index < kFileCount) {
        // (`<=` survives: index kFileCount names bank kBanks, bank_file_name refuses it, and the
        // pass is wasted before the next one finishes the job. Equivalent, one pass slower.)
        const int bank = index - kFileFirstBank;
        if (!all && !bank_dirty_[bank]) return;
        char name[12];
        if (!bank_file_name(bank, name, int(sizeof name))) return;
        if (!project_path(path, sizeof path, autosave_, name)) {
            finish_job("BAD PATH");
            return;
        }
        // A serializer fails only for a buffer too small, and `file_` is kBankMaxBytes, the
        // largest file there is -- so these refusals cannot happen and deleting their
        // finish_job survives. Kept, because the sizes are another file's to change.
        res = bank_write(project, bank, file_, kFileBytes, &bytes);
        if (res != SerializeResult::ok) {
            finish_job(serialize_result_name(res));
            return;
        }
        const int32_t wrote = enaga::files::save(path, file_, bytes);
        if (wrote < 0) {
            finish_job(enaga::files::error_name(wrote));
            return;
        }
        if (!autosave_) bank_dirty_[bank] = false;
        return;
    } else if (index < kFileCount + int(kSongKits)) {
        // SAVE AS: the song kits from the folder the project came from. Not RAM's to write --
        // they are files only -- so copied, and a slot never stored is simply not there.
        if (autosave_ || song_kits_from_[0] == '\0' || same_name(song_kits_from_, name_)) return;
        char leaf[12] = "KIT_0.BIN";
        leaf[4] = char('1' + (index - kFileCount));
        char from[ENAGA_FILE_PATH_MAX + 1];
        if (!named_path(from, sizeof from, song_kits_from_, leaf) ||
            !named_path(path, sizeof path, name_, leaf)) {
            finish_job("BAD PATH");
            return;
        }
        const int32_t got = enaga::files::read_all(from, file_, kFileBytes);
        if (got == ENAGA_FILE_NOT_FOUND) return;
        if (got < 0) {
            finish_job(enaga::files::error_name(got));
            return;
        }
        const int32_t wrote = enaga::files::save(path, file_, uint32_t(got));
        if (wrote < 0) finish_job(enaga::files::error_name(wrote));
        return;
    } else {
        // Every file down. The sequence counter is what a later start compares, since
        // `files::Info` carries no timestamp.
        save_seq_++;
        settings_.set(autosave_ ? kKeyAutoSeq : kKeyProjectSeq, int32_t(save_seq_));
        if (!autosave_) {
            settings_.set(kKeyProject, name_);
            song_kits_from_[0] = '\0';     // copied: the new folder has them now
        }
        const int32_t saved = settings_.save();
        finish_job(saved < 0 ? enaga::files::error_name(saved) : nullptr);
        return;
    }

    if (res != SerializeResult::ok) {
        finish_job(serialize_result_name(res));
        return;
    }
    if (!project_path(path, sizeof path, autosave_, file)) {
        finish_job("BAD PATH");
        return;
    }
    // files::save writes NAME.TMP and then replaces NAME with it, so a card pulled or power lost
    // mid-save leaves either the old file or the new one -- which is what M4's exit criterion
    // ("pulling the card during a save never corrupts the project") rests on.
    const int32_t wrote = enaga::files::save(path, file_, bytes);
    if (wrote < 0) {
        finish_job(enaga::files::error_name(wrote));
        return;
    }
    if (!autosave_) {
        // `!=` survives: request_save marks the kit dirty every time, so KIT.BIN is written by
        // every deliberate save, and a clear moved onto that write ends in the same state.
        if (index == kFileProject) project_dirty_ = false;
        if (index == kFileKit) kit_dirty_ = false;
        if (index == kFilePerform) perform_dirty_ = false;
    }
}

// --- loading --------------------------------------------------------------

// One file of a load, read into file_ (`got` bytes, or Enaga's error), into RAM. False when the
// load ended here: a PROJECT.BIN that could not be read.
bool Storage::load_file(int index, int32_t got) {
    Project &project = engine_->project_for_load();

    if (index == kFileProject) {
        // The pages' generation of this project's files, until KIT.BIN says otherwise
        // (kit_read): scenes, macros and step locks follow it (kit_page_upgrade).
        load_pages_ = kKitPagesWritten;
        if (got < 0) {
            finish_job(enaga::files::error_name(got));
            return false;
        }
        const SerializeResult res = project_read(project, file_, uint32_t(got));
        // A refused PROJECT.BIN is reported but does not stop the load: core/project.cpp leaves
        // the settings at their defaults and deliberately does not touch a pattern, so the banks
        // that follow still load. One damaged PROJECT.BIN must not cost 128 patterns.
        if (res != SerializeResult::ok) error_ = serialize_result_name(res);
        return true;
    }

    if (index == kFileKit) {
        if (got < 0) {
            error_ = enaga::files::error_name(got);
            return true;
        }
        const SerializeResult res = kit_read(project.kit, file_, uint32_t(got), &load_pages_);
        if (res != SerializeResult::ok) error_ = serialize_result_name(res);
        return true;
    }

    if (index == kFilePerform) {
        if (got < 0) {
            // A project saved by an M4 build has no PERFORM.BIN. That is not damage: it means no
            // scenes and no macros, which is what an empty set is.
            if (got != ENAGA_FILE_NOT_FOUND) error_ = enaga::files::error_name(got);
            perform_init(engine_->scenes_for_load(), engine_->macros_for_load());
            engine_->performance_changed();
            return true;
        }
        const SerializeResult res = perform_read(engine_->scenes_for_load(),
                                                 engine_->macros_for_load(), file_,
                                                 uint32_t(got));
        if (res != SerializeResult::ok) error_ = serialize_result_name(res);
        if (res == SerializeResult::ok) {
            perform_pages_upgrade(engine_->scenes_for_load(), engine_->macros_for_load(),
                                  project.kit, load_pages_);
        }
        engine_->performance_changed();
        return true;
    }

    {
        const int bank = index - kFileFirstBank;
        if (got < 0) {
            // A missing bank file is an empty bank, not a failure: a project saved before a bank
            // was ever touched has no file for it.
            if (got != ENAGA_FILE_NOT_FOUND) error_ = enaga::files::error_name(got);
            for (int slot = 0; slot < kPatternsPerBank; slot++) {
                pattern_init(project.patterns[bank][slot]);
            }
            return true;
        }
        int refused = 0;
        const SerializeResult res = bank_read(project, bank, file_, uint32_t(got), &refused);
        if (res == SerializeResult::ok) bank_pages_upgrade(project, bank, load_pages_);
        if (res != SerializeResult::ok) {
            error_ = serialize_result_name(res);
        } else if (refused > 0) {
            // One damaged pattern costs one pattern, and the UI says so rather than pretending
            // the bank loaded cleanly (core/project.hpp).
            error_ = "PATTERN LOST";
        }
        return true;
    }
}

// The background job: a file at a time through job_read, so the main loop and the screen run
// while the card works. The transport was stopped before this job began (service), so writing
// pattern memory here is safe: with the clock still, `clock::ticks()` yields nothing and the
// scheduler never reads the pattern. And each file goes into RAM only once job_quiet has seen
// the ring empty, with no yield between: the protocol in app/storage.hpp, kept per file as the
// passes kept it.
void Storage::run_load() {
    char path[ENAGA_FILE_PATH_MAX + 1];
    for (int index = 0; index < kFileCount; index++) {
        step_ = index + 1;
        char name[12];
        const char *leaf = nullptr;
        if (index == kFileProject) {
            leaf = kProjectFile;
        } else if (index == kFileKit) {
            leaf = kKitFile;
        } else if (index == kFilePerform) {
            leaf = kPerformFile;
        } else if (bank_file_name(index - kFileFirstBank, name, int(sizeof name))) {
            leaf = name;
        }
        if (leaf == nullptr) continue;
        if (!project_path(path, sizeof path, autosave_, leaf)) {
            if (index == kFileProject) {
                finish_job("BAD PATH");
                return;
            }
            continue;
        }
        const int32_t got = job_read(path);
        if (got == kJobGone || !job_quiet()) return;
        if (!load_file(index, got)) return;
        if (!job_yield()) return;
    }
    if (!job_quiet()) return;
    Project &project = engine_->project_for_load();

    // Everything in. Hand it to the audio side, which re-derives the kit, the scheduler and the
    // undo history from what just arrived.
    post(Cmd::project_loaded);

    // What is in RAM is what is on the card.
    project_dirty_ = kit_dirty_ = perform_dirty_ = false;
    for (int b = 0; b < kBanks; b++) bank_dirty_[b] = false;
    // Unless this is BENCH giving the user's project back: the save it was read from may be an
    // autosave, and what was unsaved before the run is still unsaved (begin_bench).
    if (bench_restore_) {
        bench_restore_ = false;
        project_dirty_ = bench_dirty_[0];
        kit_dirty_ = bench_dirty_[1];
        perform_dirty_ = bench_dirty_[2];
        for (int b = 0; b < kBanks; b++) bank_dirty_[b] = bench_dirty_[3 + b];
    }

    // Every track, not just the ones the new kit names a file for. `pool_.reset()` would be
    // wrong here: it forgets every reservation, and its own contract says the caller must have
    // silenced every track first -- which nothing has. The samplers are still holding pointers
    // into those ranges, so the next load would write over memory a voice is reading, which is
    // exactly what the epoch protocol exists to prevent.
    //
    // So each track goes through clear -> wait for the epoch -> release in turn, and a track
    // whose new kit names no file simply stops there. Until its turn comes it keeps playing the
    // old project's sample, which is a second or two of the wrong sound rather than a corrupted
    // read.
    unfreeze_all();         // a frozen loop is the old project's sound
    sample_queue_ = 0xFFu;
    wanted_budget_ = project_budget(project.settings.sample_budget_mib);

    finish_job(nullptr);
}

// --- the kit library --------------------------------------------------------
//
// app/storage.hpp has the design. Sixteen files in one folder beside PROJECTS/, shared by every
// project, each in KIT.BIN's format.

bool Storage::kit_path(char *out, uint32_t max, int slot, bool folder_only) const {
    if (max == 0 || slot < 0 || slot >= kKitBrowserSlots) return false;
    if (song_kit_slot(slot)) {
        // The project's own: KIT_1.BIN .. KIT_8.BIN beside its KIT.BIN, under its name (not the
        // autosave's, which is a snapshot of the project, not a folder of its own).
        if (folder_only) return named_path(out, max, name_, nullptr);
        char leaf[12] = "KIT_0.BIN";
        leaf[4] = char('1' + (slot - kSongKitFirst));
        return named_path(out, max, name_, leaf);
    }
    char *p = out;
    const char *end = out + max - 1;
    append_text(p, enaga::files::data_folder(), end);
    append_text(p, "/KITS", end);
    if (!folder_only) {
        append_text(p, "/KIT_", end);
        if (p < end) *p++ = char('0' + (slot + 1) / 10);
        if (p < end) *p++ = char('0' + (slot + 1) % 10);
        append_text(p, ".BIN", end);
    }
    if (p >= end) return false;
    *p = '\0';
    return true;
}

const Storage::KitSlot &Storage::kit_slot(int slot) const {
    static const KitSlot none{};
    return slot >= 0 && slot < kKitBrowserSlots ? kit_slots_[slot] : none;
}

void Storage::request_kit_scan() {
    if (!card_usable_) return;
    kit_scan_pending_ = true;
}

bool Storage::request_kit_save(int slot) {
    if (slot < 0 || slot >= kKitBrowserSlots || !card_usable_) return false;
    // A song kit goes into the project's folder, which a project never saved does not have yet:
    // making it here would leave a folder holding nothing but a kit, which opens as NOT FOUND.
    if (song_kit_slot(slot) && !song_kits_ready()) return false;
    // The kit the machines read and the kit a file holds are different structures, so the audio
    // side copies one into the other first -- and posting it is what defers the write past every
    // edit before it, exactly as `request_save` does. It also makes the project's own KIT.BIN
    // differ from RAM, as it does for a project save.
    post(Cmd::kit_store);
    kit_dirty_ = true;
    kit_save_slot_ = slot;
    kit_load_slot_ = -1;      // the later of the two is the one the user meant
    return true;
}

bool Storage::request_kit_load(int slot) {
    if (slot < 0 || slot >= kKitBrowserSlots || !card_usable_) return false;
    kit_load_slot_ = slot;
    kit_save_slot_ = -1;
    return true;
}

// --- a section's KIT ------------------------------------------------------------
//
// app/storage.hpp (section_kit_lates) and app/engine.hpp (section_kit_inbox) have the hand-off.
// The read is one 18 KB file, done in the pass that starts it, between the steps of any sample
// job: the card is free whenever no read is in flight.

void Storage::service_section_kits() {
    const Status &status = engine_->status();
    if (sk_busy_) {
        // Held until its entry starts, or answered at once. Until then the inbox is the audio
        // side's, and it is not written.
        if (status.section_kit_done.load(std::memory_order_acquire) != sk_hand_) return;
        sk_busy_ = false;
        const uint8_t landed = status.section_kit_landed.load(std::memory_order_relaxed);
        // Only what is still staged here: a sample job on the track since (start_next_sample)
        // cleared it, and with it what the audio side took.
        const uint8_t taken =
            uint8_t(status.section_kit_staged.load(std::memory_order_relaxed) & staged_);
        if (landed != 0) section_kit_landed(landed == 2, taken);
        stage_drop(uint8_t(staged_ & ~taken));
        staged_ = 0;
        stage_queue_ = 0;
        sk_entry_ = -1;
    }
    // A project being replaced or renamed, or a sample read owning the card: not this pass.
    if (job_ == Job::save || job_ == Job::load || job_ == Job::project_rename ||
        job_ == Job::project_delete || read_in_flight_ || !card_usable_) {
        return;
    }
    const ChainPlayer &player = engine_->chain();
    const uint8_t missed = status.section_kit_missed.load(std::memory_order_acquire);
    const bool was_missed = missed != sk_missed_seen_;
    sk_missed_seen_ = missed;
    if (!player.active) return;

    // The playing entry, if it started without the kit it names; else the next entry, ahead.
    const Project &project = engine_->project();
    int entry = -1;
    bool late = false;
    if (was_missed && !player.orphaned &&
        int(status.section_kit_missed_entry.load(std::memory_order_relaxed)) == int(player.entry)) {
        entry = int(player.entry);
        late = true;
    } else {
        entry = chain_next_entry(project, player);
    }
    if (entry < 0 || entry >= kChainEntries) return;
    const uint8_t slot = project.chain_extra[entry].kit;
    if (slot == 0 || slot > kSongKits) return;
    if (entry == sk_failed_entry_ && slot == sk_failed_slot_) return;   // asked once already

    char path[ENAGA_FILE_PATH_MAX + 1];
    const int32_t got = kit_path(path, sizeof path, kSongKitFirst + int(slot) - 1, false)
                            ? enaga::files::read_all(path, file_, kFileBytes)
                            : int32_t(ENAGA_FILE_NOT_FOUND);
    // Straight into the inbox, which nothing reads until it is posted: a damaged file is
    // simply never posted.
    if (got < 0 || kit_read(engine_->section_kit_inbox(), file_, uint32_t(got)) !=
                       SerializeResult::ok) {
        sk_failed_entry_ = entry;
        sk_failed_slot_ = slot;
        sk_error_slot_ = slot;
        sk_errors_++;
        return;
    }
    sk_failed_entry_ = -1;
    sk_hand_++;
    sk_busy_ = true;
    sk_entry_ = entry;
    sk_slot_ = slot;
    sk_late_ = late;
    Command command;
    command.cmd = Cmd::section_kit;
    command.a = uint8_t(entry);
    command.b = slot;
    command.c = sk_hand_;
    command.d = late ? 1 : 0;
    post(command);
    // What to stage for it: a file a track plays whole that differs from the one it plays now.
    // A late kit lands at once, before anything could load.
    stage_queue_ = 0;
    if (late) return;
    const Kit &next = engine_->section_kit_inbox();
    const Kit &now = project.kit;
    for (int t = 0; t < kTracks; t++) {
        const KitTrack &want = next.tracks[t];
        const bool plain = (want.zone_count == 0 && want.sample[0] != '\0') ||
                           zone_plays_as_file(want);
        if (plain && !zones_same_files(now.tracks[t], want)) {
            stage_queue_ = uint8_t(stage_queue_ | (1u << t));
        }
    }
}

void Storage::start_stage() {
    for (int t = 0; t < kTracks; t++) {
        if ((stage_queue_ & (1u << t)) == 0) continue;
        stage_queue_ = uint8_t(stage_queue_ & ~(1u << t));
        // A range left from a stage that was never posted is nobody's.
        if ((staged_ & (1u << t)) == 0) pool_.release(staging_slot(t));
        const KitTrack &want = engine_->section_kit_inbox().tracks[t];
        sample_track_ = t;
        staging_ = true;
        stage_hand_ = sk_hand_;
        zone_load_ = false;
        stage_overviews_[t].ready = false;
        if (zone_plays_as_file(want)) {
            start_sample_file(want.zones[0].path, (want.zones[0].flags & kZoneFlagLocal) != 0);
        } else {
            start_sample_file(want.sample, false);
        }
        return;
    }
}

void Storage::stage_drop(uint8_t tracks) {
    // Never taken by the audio side (it holds no staged sample past letting go of its kit), so
    // the ranges are free at once.
    for (int t = 0; t < kTracks; t++) {
        if ((tracks & (1u << t)) != 0) pool_.release(staging_slot(t));
    }
}

void Storage::section_kit_landed(bool late, uint8_t taken) {
    if (late) sk_lates_++;
    // "kit landed K2" or "kit late K2", for the emulator, which cannot hear it; "kit landed K2
    // staged 1" when files loaded ahead played from the boundary.
    int staged_count = 0;
    for (int t = 0; t < kTracks; t++) staged_count += (taken >> t) & 1;
    char line[32];
    char *out = line;
    const char *end = line + sizeof line - 2;
    append_text(out, late ? "kit late K" : "kit landed K", end);
    *out++ = char('0' + sk_slot_);
    if (staged_count > 0) {
        append_text(out, " staged ", end);
        append_number(out, uint32_t(staged_count), end);
    }
    *out = '\0';
    enaga::log(line);
    // The song kit playing, for SAVE's word on it (live_kit_edited).
    live_kit_ = sk_slot_;
    live_kit_edited_ = false;
    // The staged files are the tracks' own now: the audio side took them before it answered,
    // so the ranges they replaced (and a stream's file) are read by nothing.
    for (int t = 0; t < kTracks; t++) {
        if ((taken & (1u << t)) == 0) continue;
        end_stream(t);
        pool_.swap(t, staging_slot(t));
        pool_.release(staging_slot(t));
        overviews_[t] = stage_overviews_[t];
        file_ms_[t] = stage_ms_[t];
        file_rate_[t] = stage_rate_[t];
        stage_landings_++;
    }
    // As a recall from the browser (run_kit_load), after the fact: the audio side has the new
    // sounds, and a track whose files differ goes through the ordinary swap. Until its file is
    // in it plays nothing new, which is why a KIT that changes samples is not on the bar yet.
    const Kit &landed = engine_->section_kit_inbox();
    Kit &kit = engine_->project_for_load().kit;
    for (int t = 0; t < kTracks; t++) {
        const bool same = zones_same_files(kit.tracks[t], landed.tracks[t]);
        zones_copy(kit.tracks[t], landed.tracks[t]);
        if (same || (taken & (1u << t)) != 0) continue;
        sample_queue_ = uint8_t(sample_queue_ | (1u << t));
    }
    unfreeze_all();
    kit_dirty_ = true;
}

// --- your own sounds ---------------------------------------------------------
//
// app/storage.hpp has the protocol, core/usersounds.hpp the bytes.

bool Storage::sound_bank_path(char *out, uint32_t max, uint8_t machine, bool folder_only) const {
    if (max == 0) return false;
    char file[16];
    if (!user_bank_file_name(machine, file, int(sizeof file))) return false;
    char *p = out;
    const char *end = out + max - 1;
    append_text(p, enaga::files::data_folder(), end);
    append_text(p, "/SOUNDS", end);
    if (!folder_only) {
        append_text(p, "/", end);
        append_text(p, file, end);
    }
    if (p >= end) return false;
    *p = '\0';
    return true;
}

void Storage::want_sound_bank(uint8_t machine) {
    if (!card_usable_ || !user_sounds_supported(machine)) return;
    if (sound_bank_machine_ == machine && sound_bank_state_ != SoundBankState::none) return;
    // Another machine's bank is let go of: a write it still owes goes first (run_sound_write
    // writes the bank held, whatever is asked next), so only a read is queued here.
    if (sound_write_pending_) return;
    sound_bank_machine_ = machine;
    sound_bank_state_ = SoundBankState::reading;
    sound_read_pending_ = true;
}

Storage::SoundBankState Storage::sound_bank_state(uint8_t machine) const {
    return sound_bank_machine_ == machine ? sound_bank_state_ : SoundBankState::none;
}

bool Storage::sound_bank_editable(uint8_t machine) const {
    return card_usable_ && sound_bank_machine_ == machine &&
           sound_bank_state_ == SoundBankState::ready;
}

bool Storage::request_sound_store(uint8_t machine, int slot, const char *name,
                                  const uint8_t *params, const UserSoundExtras &extras) {
    if (!sound_bank_editable(machine)) return false;
    if (!user_sound_store(sound_bank_, slot, name, params, extras)) return false;
    sound_write_pending_ = true;
    return true;
}

bool Storage::request_sound_rename(uint8_t machine, int slot, const char *name) {
    if (!sound_bank_editable(machine)) return false;
    if (!user_sound_rename(sound_bank_, slot, name)) return false;
    sound_write_pending_ = true;
    return true;
}

bool Storage::request_sound_delete(uint8_t machine, int slot) {
    if (!sound_bank_editable(machine)) return false;
    if (!user_sound_delete(sound_bank_, slot)) return false;
    sound_write_pending_ = true;
    return true;
}

void Storage::run_sound_read() {
    sound_read_pending_ = false;
    sound_bank_error_ = nullptr;
    const uint8_t machine = sound_bank_machine_;
    char path[ENAGA_FILE_PATH_MAX + 1];
    if (!sound_bank_path(path, sizeof path, machine, false)) {
        sound_bank_state_ = SoundBankState::failed;
        sound_bank_error_ = "BAD PATH";
        return;
    }
    const int32_t got = enaga::files::read_all(path, file_, kFileBytes);
    if (got == ENAGA_FILE_NOT_FOUND) {
        // No sounds saved for this machine yet: an empty bank, and the first save makes the file.
        user_bank_init(sound_bank_, machine);
        sound_bank_state_ = SoundBankState::ready;
        return;
    }
    if (got < 0) {
        sound_bank_state_ = SoundBankState::failed;
        sound_bank_error_ = enaga::files::error_name(got);
        return;
    }
    const SerializeResult res = user_bank_read(sound_bank_, machine, file_, uint32_t(got));
    if (res != SerializeResult::ok) {
        sound_bank_state_ = SoundBankState::failed;
        sound_bank_error_ = serialize_result_name(res);
        return;
    }
    sound_bank_state_ = SoundBankState::ready;
}

void Storage::run_sound_write() {
    sound_write_pending_ = false;
    sound_bank_error_ = nullptr;
    const uint8_t machine = sound_bank_machine_;
    char path[ENAGA_FILE_PATH_MAX + 1];
    if (!sound_bank_path(path, sizeof path, machine, true)) {
        sound_bank_error_ = "BAD PATH";
        return;
    }
    const int32_t made = enaga::files::make_folder(path);
    if (made < 0) {
        sound_bank_error_ = enaga::files::error_name(made);
        return;
    }
    if (!sound_bank_path(path, sizeof path, machine, false)) {
        sound_bank_error_ = "BAD PATH";
        return;
    }
    uint32_t bytes = 0;
    const SerializeResult res = user_bank_write(sound_bank_, file_, kFileBytes, &bytes);
    if (res != SerializeResult::ok) {
        sound_bank_error_ = serialize_result_name(res);
        return;
    }
    const int32_t wrote = enaga::files::save(path, file_, bytes);
    if (wrote < 0) {
        // What the list shows is no longer what the card holds: read it again on the next ask.
        sound_bank_error_ = enaga::files::error_name(wrote);
        sound_bank_state_ = SoundBankState::none;
        enaga::log("sounds write failed");
        return;
    }
    // For the emulator scenario (tests/scenario_usersounds.sh), which cannot see the card.
    enaga::log("sounds written");
}

void Storage::step_kit_scan() {
    const int slot = step_;
    step_++;
    if (slot >= kKitBrowserSlots) {
        finish_job(nullptr);
        return;
    }
    KitSlot &out = kit_slots_[slot];
    out = KitSlot{};
    char path[ENAGA_FILE_PATH_MAX + 1];
    if (!kit_path(path, sizeof path, slot, false)) {
        out.state = SlotState::bad;
        return;
    }
    const int32_t got = enaga::files::read_all(path, file_, kFileBytes);
    if (got < 0) {
        // NOT FOUND is an empty slot. Anything else is a slot that could not be read, which the
        // browser shows rather than offering it as empty and inviting an overwrite.
        out.state = got == ENAGA_FILE_NOT_FOUND ? SlotState::empty : SlotState::bad;
        return;
    }
    if (kit_read(kit_scratch_, file_, uint32_t(got)) != SerializeResult::ok) {
        out.state = SlotState::bad;
        return;
    }
    out.state = SlotState::used;
    for (int t = 0; t < kTracks; t++) out.machines[t] = kit_scratch_.tracks[t].machine;
}

void Storage::run_kit_save() {
    const int slot = kit_save_slot_;
    kit_save_slot_ = -1;
    begin_job(Job::kit_save);

    char path[ENAGA_FILE_PATH_MAX + 1];
    if (!kit_path(path, sizeof path, slot, true)) {
        finish_job("BAD PATH");
        return;
    }
    const int32_t made = enaga::files::make_folder(path);
    if (made < 0) {
        finish_job(enaga::files::error_name(made));
        return;
    }
    if (!kit_path(path, sizeof path, slot, false)) {
        finish_job("BAD PATH");
        return;
    }
    // `kit_store` has been applied -- the ring was empty to get here -- so this is the kit as it
    // sounds, sample paths included. A kit slot is recalled into other projects, so collected
    // files go in by their full paths in this project's folder, unmarked (core/collect.hpp).
    kit_scratch_ = engine_->project().kit;
    {
        char own[kSamplePathBytes];
        if (samples_folder(own, sizeof own)) collect_rebase(kit_scratch_, own, false);
    }
    const Kit &kit = kit_scratch_;
    uint32_t bytes = 0;
    const SerializeResult res = kit_write(kit, file_, kFileBytes, &bytes);
    if (res != SerializeResult::ok) {
        finish_job(serialize_result_name(res));
        return;
    }
    // files::save writes a .TMP and renames it, so a pulled card leaves the old kit or the new.
    const int32_t wrote = enaga::files::save(path, file_, bytes);
    if (wrote < 0) {
        finish_job(enaga::files::error_name(wrote));
        return;
    }
    KitSlot &shown = kit_slots_[slot];
    shown.state = SlotState::used;
    for (int t = 0; t < kTracks; t++) shown.machines[t] = kit.tracks[t].machine;
    // For the emulator scenario (tests/scenario_sectionkit.sh), which cannot see the card.
    if (song_kit_slot(slot)) enaga::log("song kit stored");
    finish_job(nullptr);
}

void Storage::run_kit_load() {
    live_kit_ = 0;               // the kit playing is the browser's now, not a section's
    live_kit_edited_ = false;
    const int slot = kit_load_slot_;
    kit_load_slot_ = -1;
    begin_job(Job::kit_load);

    char path[ENAGA_FILE_PATH_MAX + 1];
    if (!kit_path(path, sizeof path, slot, false)) {
        finish_job("BAD PATH");
        return;
    }
    const int32_t got = enaga::files::read_all(path, file_, kFileBytes);
    if (got < 0) {
        if (got == ENAGA_FILE_NOT_FOUND) kit_slots_[slot].state = SlotState::empty;
        finish_job(got == ENAGA_FILE_NOT_FOUND ? "EMPTY SLOT" : enaga::files::error_name(got));
        return;
    }
    // Into the scratch kit first, so a damaged file reaches neither the engine's inbox nor the
    // project's sample paths: a refused kit changes nothing at all.
    const SerializeResult res = kit_read(kit_scratch_, file_, uint32_t(got));
    if (res != SerializeResult::ok) {
        kit_slots_[slot].state = SlotState::bad;
        finish_job(serialize_result_name(res));
        return;
    }

    // The ring is empty (service() checked), so no recall is pending and the audio side is not
    // reading the inbox: this is the one window in which the main context may write it.
    Kit &inbox = engine_->kit_for_recall();
    inbox = kit_scratch_;

    // The sample paths are the main context's (app/engine.cpp, Cmd::kit_recall). A track whose
    // path changed goes through the full swap -- clear, wait for the epoch, release, load -- and
    // one whose path is the same keeps the sample it is playing, so recalling a kit that only
    // differs in its knobs does not drop a single note of a loop.
    // The zones are files too, and go the same way: a track whose zone list names the same files
    // keeps them loaded and takes the recalled zones' settings.
    Kit &kit = engine_->project_for_load().kit;
    for (int t = 0; t < kTracks; t++) {
        const bool same = zones_same_files(kit.tracks[t], kit_scratch_.tracks[t]);
        zones_copy(kit.tracks[t], kit_scratch_.tracks[t]);
        if (same) continue;
        sample_queue_ = uint8_t(sample_queue_ | (1u << t));
    }

    // A frozen loop is the old kit's sound.
    unfreeze_all();

    Command command;
    command.cmd = Cmd::kit_recall;
    command.a = 1;
    post(command);

    // RAM's kit now differs from the project's KIT.BIN.
    kit_dirty_ = true;
    KitSlot &shown = kit_slots_[slot];
    shown.state = SlotState::used;
    for (int t = 0; t < kTracks; t++) shown.machines[t] = kit_scratch_.tracks[t].machine;
    finish_job(nullptr);
}

// --- samples --------------------------------------------------------------
//
// The loader half of docs/SPEC.md's generation-counter handoff. The order is the whole point:
// post `clear_sample`, WAIT for the epoch, release, load, hand over. Every other order writes
// over memory a voice may still be reading.

bool Storage::take_busy() const {
    return job_ == Job::take_write || freeze_track_ >= 0 ||
           (take_pending_ &&
            engine_->status().resample_state.load(std::memory_order_relaxed) == 3u);
}

bool Storage::request_resample_write(int into_track) {
    if (into_track < -1 || into_track >= kTracks) return false;
    // A take on its way to the card keeps the destination it was asked for: the write runs over
    // many passes, and finish_take_write reads take_track_ only at the end.
    if (take_busy()) return false;
    take_track_ = into_track;
    take_pending_ = true;
    return true;
}

// --- freeze (dsp/frozen.hpp) ------------------------------------------------

bool Storage::request_freeze(int track, int bars) {
    if (track < 0 || track >= kTracks) return false;
    freeze_error_ = nullptr;
    const uint8_t bit = uint8_t(1u << track);
    const bool frozen = (engine_->status().frozen.load(std::memory_order_relaxed) & bit) != 0;
    if (frozen || (unfreeze_wait_ & bit) != 0) return false;
    if (engine_->machine_id(track) == uint8_t(MachineId::midi)) return false;
    // Any take armed, running or waiting for the card: one capture buffer, one take at a time.
    if (take_busy() || engine_->status().resample_state.load(std::memory_order_relaxed) != 0u) {
        return false;
    }
    // The performance mixer's looper holds the same buffer (dsp/looper.hpp): the engine would
    // refuse the arm, and this side would wait for a take that never comes.
    if (engine_->status().looper_state.load(std::memory_order_relaxed) != 0u) return false;
    // A write asked for a take that was then cancelled (RESAMPLE, OK then CLR) is stale: it must
    // not write this take to the card when it finishes.
    take_pending_ = false;
    take_track_ = -1;
    const int b = bars <= 1 ? 1 : bars <= 2 ? 2 : bars <= 4 ? 4 : 8;
    Command arm;
    arm.cmd = Cmd::resample_arm;
    arm.track = uint8_t(track);
    arm.a = uint8_t(b);
    arm.b = 3;                              // before the insert chain
    freeze_refused_seen_ = engine_->status().freeze_refused.load(std::memory_order_relaxed);
    post(arm);
    freeze_track_ = track;
    freeze_bars_ = uint8_t(b);
    return true;
}

bool Storage::request_unfreeze(int track) {
    if (track < 0 || track >= kTracks) return false;
    const uint8_t bit = uint8_t(1u << track);
    if (freeze_track_ == track) {
        // Its take, still on its way: thrown away, and the buffer given back either way.
        post(Cmd::resample_cancel);
        post(Cmd::resample_release);
        freeze_track_ = -1;
    }
    if ((engine_->status().frozen.load(std::memory_order_relaxed) & bit) == 0 &&
        pool_.slot(freeze_slot(track)).state == SampleState::empty) {
        return false;
    }
    if ((unfreeze_wait_ & bit) != 0) return true;           // already on its way back
    unfreeze_epoch_[track] = engine_->status().freeze_epoch[track].load(std::memory_order_relaxed);
    unfreeze_wait_ = uint8_t(unfreeze_wait_ | bit);
    Command clear;
    clear.cmd = Cmd::freeze_clear;
    clear.track = uint8_t(track);
    post(clear);
    return true;
}

void Storage::unfreeze_all() {
    if (freeze_track_ >= 0) request_unfreeze(freeze_track_);
    for (int t = 0; t < kTracks; t++) request_unfreeze(t);
}

bool Storage::service_freeze() {
    // A slot whose loop the audio side has let go of goes back to the pool.
    for (int t = 0; t < kTracks && unfreeze_wait_ != 0; t++) {
        const uint8_t bit = uint8_t(1u << t);
        if ((unfreeze_wait_ & bit) == 0) continue;
        if (engine_->status().freeze_epoch[t].load(std::memory_order_relaxed) ==
            unfreeze_epoch_[t]) {
            continue;
        }
        pool_.release(freeze_slot(t));
        unfreeze_wait_ = uint8_t(unfreeze_wait_ & ~bit);
    }

    // A take the audio side refused (the looper took the buffer in the same block, say): no
    // take is coming, so stop waiting for one and say why, rather than showing WAIT until the
    // track is unfrozen by hand.
    if (freeze_track_ >= 0 &&
        engine_->status().freeze_refused.load(std::memory_order_relaxed) != freeze_refused_seen_) {
        freeze_track_ = -1;
        freeze_error_ = "FREEZE REFUSED";
        return false;
    }

    // A zone load holds the largest free range until its last file is in (begin_zones), so a
    // take waits for it rather than finding no room: seconds at most, and the take keeps.
    if (zone_load_) return false;

    // A finished freeze take: into the slot, and the engine told. The copy is one pass over at
    // most 2.9 MiB (30 s of mono int16), a few milliseconds of DDR, done once per freeze.
    if (freeze_track_ < 0 ||
        engine_->status().resample_state.load(std::memory_order_relaxed) != 3u) {
        return false;
    }
    const int track = freeze_track_;
    freeze_track_ = -1;
    const Capture &take = engine_->capture();
    const uint32_t frames = take.frames();
    const uint32_t bytes = frames * uint32_t(sizeof(int16_t));
    const int slot = freeze_slot(track);
    if (take.channels() != 1 || frames == 0u || frames > 0xFFFFFFu ||
        !pool_.reserve(slot, bytes)) {
        freeze_error_ = "NO ROOM";
        post(Cmd::resample_release);
        return true;
    }
    const SampleSlot &where = pool_.slot(slot);
    int16_t *to = region_ + where.offset / sizeof(int16_t);
    const int16_t *from = take.data();
    for (uint32_t i = 0; i < frames; i++) to[i] = from[i];
    pool_.finish(slot, frames, 1, uint32_t(ENAGA_SAMPLE_RATE));

    Command set;
    set.cmd = Cmd::freeze_set;
    set.track = uint8_t(track);
    set.a = freeze_bars_;
    set.c = uint8_t(frames);
    set.d = uint8_t(frames >> 8);
    set.e = uint8_t(frames >> 16);
    set.u = where.offset;
    post(set);
    post(Cmd::resample_release);
    return true;
}

// --- the sample browser ---------------------------------------------------

bool Storage::folder_exists(const char *path) const {
    if (!card_usable_) return false;
    enaga::files::Info info;
    return enaga::files::info(path, info) == ENAGA_FILE_OK && (info.flags & ENAGA_FILE_FOLDER) != 0;
}

bool Storage::request_browse(const char *folder) {
    if (folder == nullptr) return false;
    int n = 0;
    while (folder[n] != '\0') n++;
    if (n + 1 > SampleList::kFolderBytes) return false;
    for (int i = 0; i <= n; i++) browse_wanted_[i] = folder[i];
    browse_error_ = nullptr;
    if (list_in_flight_) {
        browse_pending_ = true;            // started by list_done, after the one in flight
        return true;
    }
    browse_pending_ = true;
    start_browse();
    return true;
}

void Storage::start_browse() {
    browse_pending_ = false;
    if (browse_wanted_[0] == '\0') {
        // The virtual root needs no card; POOL and SMPLTREK join it when the card has the stock
        // firmware's /SmplTrek folder (one immediate files::info, milliseconds).
        // PROJECT joins them first when the open project has collected files.
        const bool smpltrek = folder_exists("/SmplTrek");
        char own[kSamplePathBytes];
        const bool project = samples_folder(own, sizeof own) && folder_exists(own);
        list_.open_root(smpltrek, project ? own : nullptr);
        // For the emulator scenario: 4 on a card with /SmplTrek, else 2 (PROJECT not counted).
        enaga::log(smpltrek ? "browse root 4" : "browse root 2");
        return;
    }
    if (!list_.open(browse_wanted_)) {
        list_.open_root(folder_exists("/SmplTrek"));
        browse_error_ = "BAD PATH";
        return;
    }
    if (!card_usable_) {
        browse_error_ = "NO CARD";
        return;
    }
    list_in_flight_ = true;
    const int32_t queued =
        enaga::files::list<&Storage::list_entry, &Storage::list_done>(list_.folder(), this);
    if (queued < 0) {
        list_in_flight_ = false;
        browse_error_ = enaga::files::error_name(queued);
    }
}

void Storage::list_entry(const enaga::files::Info &entry) {
    // Main context, from inside Enaga's list request. The table is the one start_browse opened:
    // only one listing is ever in flight, so these entries cannot belong to another folder.
    list_.add(entry.name, (entry.flags & ENAGA_FILE_FOLDER) != 0u);
}

void Storage::list_done(int32_t result) {
    list_in_flight_ = false;
    if (result < 0) browse_error_ = enaga::files::error_name(result);
    // For tests/scenario_samples.sh, which can only read the log.
    enaga::log(result < 0 ? "browse failed" : "browse listed");
    if (browse_pending_) start_browse();
}

bool Storage::request_sample_file(int track, const char *path) {
    if (track < 0 || track >= kTracks || path == nullptr || path[0] == '\0') return false;
    int n = 0;
    while (path[n] != '\0') n++;
    if (n + 1 > kSamplePathBytes) return false;
    // The sample paths are the main context's (app/engine.cpp, Cmd::kit_recall); the audio side
    // never reads them. The loader reads this path when the track's swap starts, so a second
    // pick while the first is still loading simply loads again with the newer one.
    KitTrack &kit = engine_->project_for_load().kit.tracks[track];
    // One file replaces the track's zones, if it had any (core/zones.hpp).
    zones_clear(kit);
    char *out = kit.sample;
    for (int i = 0; i <= n; i++) out[i] = path[i];
    kit_dirty_ = true;
    return request_sample(track);
}

int Storage::request_zone_add(int track, const char *path) {
    if (track < 0 || track >= kTracks || path == nullptr || path[0] == '\0') return -2;
    int n = 0;
    while (path[n] != '\0') n++;
    if (n + 1 > kSamplePathBytes) return -2;
    // The paths are the main context's, as request_sample_file's are.
    KitTrack &kit = engine_->project_for_load().kit.tracks[track];
    const int index = zone_add(kit, path);
    if (index < 0) return -1;
    kit_dirty_ = true;
    request_sample(track);
    return index;
}

bool Storage::request_zone_file(int track, int zone, const char *path) {
    if (track < 0 || track >= kTracks) return false;
    KitTrack &kit = engine_->project_for_load().kit.tracks[track];
    if (!zone_set_path(kit, zone, path)) return false;
    kit_dirty_ = true;
    return request_sample(track);
}

bool Storage::request_zone_remove(int track, int zone) {
    if (track < 0 || track >= kTracks) return false;
    KitTrack &kit = engine_->project_for_load().kit.tracks[track];
    if (!zone_remove(kit, zone)) return false;
    kit_dirty_ = true;
    // With the last zone gone the track names no file, and the swap takes it back to the
    // placeholder (step_sample_epoch), which request_sample would not start.
    sample_queue_ = uint8_t(sample_queue_ | (1u << track));
    return true;
}

bool Storage::zone_pcm(int track, int zone, PrepPcm &out) const {
    out = PrepPcm{};
    if (track < 0 || track >= kTracks || zone < 0 || streaming(track)) return false;
    if (sample_track_ == track) return false;                  // loading
    const SampleSlot &slot = pool_.slot(track);
    if (slot.state != SampleState::ready || slot.frames == 0) return false;
    if (slot.channels != 1 && slot.channels != 2) return false;
    const int16_t *data = region_ + slot.offset / sizeof(int16_t);
    const ZoneLayout &layout = engine_->zones_for_load(track);
    uint32_t first = 0, frames = slot.frames;
    if (layout.count > 0) {
        if (zone >= int(layout.count)) return false;
        first = layout.base[zone];
        frames = layout.frames[zone];
        if (first >= slot.frames || frames > slot.frames - first) return false;
    } else if (zone != 0) {
        return false;
    }
    out.data = data + size_t(first) * slot.channels;
    out.frames = frames;
    out.channels = slot.channels;
    return true;
}

bool Storage::request_zone_move(int track, int zone, int step) {
    if (track < 0 || track >= kTracks) return false;
    KitTrack &kit = engine_->project_for_load().kit.tracks[track];
    if (!zone_move(kit, zone, step)) return false;
    kit_dirty_ = true;
    return request_sample(track);
}

bool Storage::request_sample(int track) {
    if (track < 0 || track >= kTracks) return false;
    if (engine_->project().kit.tracks[track].sample[0] == '\0') return false;
    sample_queue_ = uint8_t(sample_queue_ | (1u << track));
    return true;
}

void Storage::request_all_samples() {
    for (int t = 0; t < kTracks; t++) request_sample(t);
}

void Storage::start_next_sample() {
    for (int t = 0; t < kTracks; t++) {
        if ((sample_queue_ & (1u << t)) == 0) continue;
        sample_queue_ = uint8_t(sample_queue_ & ~(1u << t));
        sample_track_ = t;
        zone_load_ = false;
        // From the clear on the track plays the placeholder, and its picture says so until the
        // new file's is complete.
        overviews_[t].ready = false;

        // Step one: take the sample away from the track and remember the epoch we are waiting to
        // see change. Reading it before the post is what makes the wait meaningful -- the audio
        // side bumps it when it has stopped reading, so a change from THIS value is the proof.
        epoch_before_ = engine_->status().sample_epoch[t].load(std::memory_order_relaxed);
        epoch_waited_ = 0;
        Command command;
        command.cmd = Cmd::clear_sample;
        command.track = uint8_t(t);
        post(command);
        begin_job(Job::sample_epoch);
        return;
    }
    sample_queue_ = 0;
}

void Storage::step_sample_epoch() {
    const int track = sample_track_;
    if (track < 0) {
        finish_job(nullptr);
        return;
    }

    const uint8_t now = engine_->status().sample_epoch[track].load(std::memory_order_relaxed);
    if (now == epoch_before_) {
        // Not yet. A wrap is harmless -- this compares against the value it saw rather than
        // counting -- but a track whose epoch never moves must not hang the loader for ever.
        if (++epoch_waited_ < kEpochPasses) return;
        // Giving the range back unconfirmed is safe for one reason only: the `clear_sample`
        // posted above is still in the ring (or in `backlog_`, if the ring was full), and
        // service() starts nothing while either holds anything. So the audio side kills the voice before anything can write here again.
        // tests/test_storage.cpp pins it; drop that gate and this line becomes the bug.
        fail_sample("NO SWAP");
        return;
    }

    // Confirmed: the audio side has stopped reading, so the memory is ours. Only now. Its
    // stream too, if it played one: clear_sample stopped the reading before the epoch moved.
    end_stream(track);
    pool_.release(track);
    // A staged file for the track was let go with the clear (Engine, Cmd::clear_sample), so its
    // range is nobody's either; the boundary loads the kit's file after it, as before preloading.
    if ((staged_ & (1u << track)) != 0) {
        staged_ = uint8_t(staged_ & ~(1u << track));
        pool_.release(staging_slot(track));
    }

    // A track the kit names no file for is finished here: back on the placeholder (Cmd::clear_sample),
    // its memory given back. That is how a project load takes the previous project's sample off a track.
    if (engine_->project().kit.tracks[track].sample[0] == '\0') {
        sample_track_ = -1;
        finish_job(nullptr);
        return;
    }

    // A zone track: its files one after another into one range (begin_zones). One zone that
    // plays its file as is (a collected plain track) is read as the plain file, so it still
    // streams when it is too long for RAM; the local mark still finds it.
    zone_load_ = false;
    const KitTrack &kit = engine_->project().kit.tracks[track];
    if (zone_plays_as_file(kit)) {
        start_sample_file(kit.zones[0].path, (kit.zones[0].flags & kZoneFlagLocal) != 0);
        return;
    }
    if (kit.zone_count > 0) {
        begin_zones();
        return;
    }
    start_sample_file(kit.sample, false);
}

// Reads one file for sample_track_: the track's own, or the zone zone_index_ of a zone track.
// A collected (`local`) file is looked for in the open project's SAMPLES folder, whatever folder
// its stored path names (core/collect.hpp): the project may have been renamed or copied.
void Storage::start_sample_file(const char *kit_path, bool local) {
    char path[ENAGA_FILE_PATH_MAX + 1];
    char *out = path;
    const char *end = path + sizeof path - 1;
    if (kit_path[0] == '\0') {
        fail_sample("NO FILE");
        return;
    }
    char own[kSamplePathBytes];
    if (!samples_folder(own, sizeof own)) own[0] = '\0';
    if (!collect_resolve_path(kit_path, local, own, load_path_)) {
        fail_sample("BAD PATH");
        return;
    }
    append_text(out, load_path_, end);
    if (out >= end) {
        fail_sample("BAD PATH");
        return;
    }
    *out = '\0';

    // A file bigger than raw_ is read a chunk at a time (app/storage.hpp, "a file bigger than
    // raw_"). Asked first, because files::load would only refuse it as TOO BIG after reading
    // nothing. An info that fails falls through to the load, which reports the same error.
    src_done_ = 0;
    out_done_ = 0;
    src_frames_ = 0;
    out_frames_ = 0;
    chunked_ = false;
    {
        enaga::files::Info info{};
        if (enaga::files::info(path, info) == ENAGA_FILE_OK && info.size > kRawBytes) {
            if (start_chunked(path, info.size)) begin_job(Job::sample_read);
            return;
        }
    }

    // Background, with the callback in the main context: docs/SPEC.md names files::load for
    // exactly this. `raw_` belongs to Enaga until the callback, which is why nothing else may
    // start a read while `read_in_flight_` is set.
    read_in_flight_ = true;
    read_done_ = false;
    const int32_t queued = enaga::files::load<&Storage::sample_loaded>(path, raw_, kRawBytes, this);
    if (queued < 0) {
        read_in_flight_ = false;
        fail_sample(enaga::files::error_name(queued));
        return;
    }
    begin_job(Job::sample_read);
    src_done_ = 0;
    out_done_ = 0;
    src_frames_ = 0;
    out_frames_ = 0;
}

void Storage::sample_loaded(int32_t result) {
    // Main context, between update() calls. It records and returns: the work belongs to
    // service(), which is where the slicing happens.
    read_in_flight_ = false;
    read_result_ = result;
    read_done_ = true;
}

void Storage::step_sample_convert() {
    const int track = sample_track_;
    if (track < 0) {
        finish_job(nullptr);
        return;
    }

    // The first slice parses the header and reserves the room. Enaga parses WAV headers
    // (<enaga/wav.hpp>); what it does not do is convert formats or resample, which is why
    // core/pcm exists.
    if (src_frames_ == 0) {
        const uint32_t got = uint32_t(read_result_);
        if (!enaga::wav::parse(raw_, got, format_)) {
            fail_sample("NOT A WAV");
            return;
        }
        encoding_ = pcm_format_of(format_.encoding, format_.bits);
        const uint32_t frame_bytes = format_.frame_bytes();
        if (encoding_ == PcmFormat::unknown || frame_bytes == 0 ||
            format_.data_offset >= got) {
            fail_sample("BAD FORMAT");
            return;
        }
        // dsp/sample.cpp plays mono and stereo. More channels are a refusable file rather than a
        // guess at which two of them the user meant.
        if (format_.channels > 2) {
            fail_sample("TOO MANY CH");
            return;
        }
        // From the data chunk's OWN length, not from "everything after the header". A WAV may
        // carry chunks after its data -- LIST, cue and id3 are all common -- and those bytes are
        // not audio: played, they are a burst of noise on the end of the sample. <enaga/wav.hpp>
        // notes that a header still being written can report 0, which is the one case where the
        // rest of the file is the better answer, so that is the fallback and not the rule. A
        // length longer than what was read means a truncated file, and takes the same fallback.
        const uint32_t rest = got - format_.data_offset;
        const uint32_t data_bytes =
            (format_.data_bytes == 0 || format_.data_bytes > rest) ? rest : format_.data_bytes;
        src_frames_ = data_bytes / frame_bytes;
        if (src_frames_ == 0) {
            fail_sample("EMPTY");
            return;
        }

        // Inactive unless this is a downsample; core/pcm.hpp says why.
        antialias_ = Antialias::make(format_.rate, uint32_t(ENAGA_SAMPLE_RATE));
        if (format_.rate == uint32_t(ENAGA_SAMPLE_RATE)) {
            out_frames_ = src_frames_;
        } else {
            // A resample reads the whole converted source, so it has to fit in src_. That buffer
            // is sized from docs/SPEC.md's own limit -- streams take over above 30 s -- counted
            // in the FILE's frames at up to 96 kHz (app/storage.hpp), so a file that does not
            // fit is longer than 30 s of itself and one the spec says should have been a stream.
            if (src_frames_ > kSrcFrames) {
                fail_sample("TOO LONG");
                return;
            }
            cursor_ = Resampler::make(format_.rate, uint32_t(ENAGA_SAMPLE_RATE));
            out_frames_ = cursor_.output_frames(src_frames_);
        }

        const uint32_t bytes = out_frames_ * uint32_t(format_.channels) * uint32_t(sizeof(int16_t));
        if (out_frames_ == 0 || !reserve_out(track, bytes)) {
            fail_sample("NO ROOM");
            return;
        }
        // The audio side refuses an odd offset, because a misaligned 16-bit read on the C674x
        // silently returns the wrong address. Every reservation is an even number of bytes, so
        // this cannot happen -- and if it ever does, it fails here rather than there.
        if ((out_offset_ % sizeof(int16_t)) != 0) {
            fail_sample("MISALIGNED");
            return;
        }
        if (drawing()) {
            overview_builder_.begin(staging_ ? stage_overviews_[track] : overviews_[track], out_frames_);
            note_file_info(track, out_frames_, uint32_t(ENAGA_SAMPLE_RATE), format_.rate);
        }
    }

    const int channels = int(format_.channels);
    const uint32_t frame_bytes = format_.frame_bytes();
    const bool resampling = format_.rate != uint32_t(ENAGA_SAMPLE_RATE);

    // 48 kHz goes straight into the region; anything else into src_, which the resample below
    // reads from.
    int16_t *destination = resampling ? src_ : region_ + out_offset_ / sizeof(int16_t);

    const uint32_t left = src_frames_ - src_done_;
    const uint32_t want = left < kSliceFrames ? left : kSliceFrames;
    const uint32_t at = format_.data_offset + src_done_ * frame_bytes;
    const uint32_t available = uint32_t(read_result_) - at;
    const uint32_t did = pcm_to_s16(raw_ + at, available, encoding_, channels,
                                    destination + size_t(src_done_) * size_t(channels), want);
    // A downsample's source is low-passed as it arrives, slice by slice, so the resample below
    // has nothing above the new Nyquist to fold back down.
    if (resampling) pcm_antialias(destination + size_t(src_done_) * size_t(channels), did, channels,
                                  antialias_);
    // At 48 kHz this IS the sample, so its slice points are found as it lands (core/onsets.hpp).
    if (!resampling) {
        onsets_.feed(destination + size_t(src_done_) * size_t(channels), src_done_, did, channels);
        if (drawing()) {
            overview_builder_.feed(destination + size_t(src_done_) * size_t(channels), src_done_,
                                   did, channels);
        }
    }
    src_done_ += did;

    if (did == 0 || src_done_ >= src_frames_) {
        // A short convert means the file held fewer whole frames than its header implied, which
        // core/pcm handles by converting as much as is actually there.
        if (did == 0) src_frames_ = src_done_;
        if (src_frames_ == 0) {
            fail_sample("EMPTY");
            return;
        }
        if (resampling) {
            begin_job(Job::sample_resample);
            // begin_job clears the error, which is right: nothing has failed.
            out_done_ = 0;
            cursor_ = Resampler::make(format_.rate, uint32_t(ENAGA_SAMPLE_RATE));
            return;
        }
        out_done_ = src_done_;
        hand_sample_over();
    }
}

bool Storage::start_chunked(const char *path, uint32_t file_bytes) {
    const int32_t opened = chunk_file_.open(path, ENAGA_FILE_READ);
    if (opened < 0) {
        fail_sample(enaga::files::error_name(opened));
        return false;
    }
    chunked_ = true;
    chunk_file_bytes_ = file_bytes;
    chunk_file_pos_ = 0;
    chunk_have_ = 0;
    chunk_pos_ = 0;
    chunk_carry_ = 0;
    if (!read_next_chunk()) {
        fail_sample("READ FAILED");
        return false;
    }
    return true;
}

// Queue the next chunk into raw_, after the `chunk_carry_` bytes already at its start. False when
// the read could not be queued; the caller fails the job.
bool Storage::read_next_chunk() {
    const uint32_t left = chunk_file_bytes_ - chunk_file_pos_;
    const uint32_t room = kChunkBytes - chunk_carry_;
    const uint32_t want = left < room ? left : room;
    read_in_flight_ = true;
    read_done_ = false;
    const int32_t queued =
        chunk_file_.read<&Storage::sample_loaded>(raw_ + chunk_carry_, want, this);
    if (queued < 0) {
        read_in_flight_ = false;
        return false;
    }
    return true;
}

void Storage::step_sample_chunk() {
    const int track = sample_track_;
    if (track < 0) {
        finish_job(nullptr);
        return;
    }

    // The first chunk: the header, the format and the reservation, as step_sample_convert does
    // for a whole file. What differs is that the file's length comes from its size, not from
    // what one read returned.
    if (src_frames_ == 0 && src_done_ == 0 && chunk_file_pos_ == chunk_have_) {
        if (!enaga::wav::parse(raw_, chunk_have_, format_)) {
            fail_sample("NOT A WAV");
            return;
        }
        encoding_ = pcm_format_of(format_.encoding, format_.bits);
        const uint32_t frame_bytes = format_.frame_bytes();
        if (encoding_ == PcmFormat::unknown || frame_bytes == 0 ||
            format_.data_offset >= chunk_have_) {
            fail_sample("BAD FORMAT");
            return;
        }
        if (format_.channels > 2) {
            fail_sample("TOO MANY CH");
            return;
        }
        // The data chunk's own length, or the rest of the file when the header says 0 or more
        // than is there -- the same rule a whole file follows.
        const uint32_t rest = chunk_file_bytes_ - format_.data_offset;
        const uint32_t data_bytes =
            (format_.data_bytes == 0 || format_.data_bytes > rest) ? rest : format_.data_bytes;
        src_frames_ = data_bytes / frame_bytes;
        if (src_frames_ == 0) {
            fail_sample("EMPTY");
            return;
        }
        antialias_ = Antialias::make(format_.rate, uint32_t(ENAGA_SAMPLE_RATE));
        // Whole if it fits, streamed if it does not (app/storage.hpp, "streaming"). `whole` is
        // why it cannot be loaded whole, and what the screen says if it cannot stream either.
        const char *whole = nullptr;
        if (format_.rate == uint32_t(ENAGA_SAMPLE_RATE)) {
            out_frames_ = src_frames_;
        } else if (src_frames_ > kSrcFrames) {
            whole = "TOO LONG";
        } else {
            cursor_ = Resampler::make(format_.rate, uint32_t(ENAGA_SAMPLE_RATE));
            out_frames_ = cursor_.output_frames(src_frames_);
        }
        // Cmd::set_sample carries 24 bits of frames: 349 s at 48 kHz. Decided before anything is
        // reserved, not after minutes of reading.
        if (whole == nullptr && out_frames_ > 0xFFFFFFu) whole = "TOO LONG";
        if (whole == nullptr &&
            !reserve_out(track, out_frames_ * uint32_t(format_.channels) *
                                    uint32_t(sizeof(int16_t)))) {
            whole = "NO ROOM";
        }
        // A zone never streams (the design: a zone must fit in RAM).
        if (whole != nullptr && (zone_load_ || staging_)) {
            fail_sample(whole);
            return;
        }
        if (whole != nullptr) {
            const char *why = begin_stream(track, whole);
            if (why != nullptr) {
                fail_sample(why);
                return;
            }
        }
        if (streaming_) out_offset_ = pool_.slot(track).offset;   // reserve_out set it otherwise
        if ((out_offset_ % sizeof(int16_t)) != 0) {
            fail_sample("MISALIGNED");
            return;
        }
        chunk_pos_ = format_.data_offset;
        // A stream's picture is on the whole file's scale, so its playhead lines up; only the
        // head is read now, so only the head is drawn (OverviewBuilder::finish_head).
        if (drawing()) {
            overview_builder_.begin(staging_ ? stage_overviews_[track] : overviews_[track],
                                   streaming_ ? stream_total_ : out_frames_);
            note_file_info(track, streaming_ ? stream_total_ : out_frames_,
                           streaming_ ? format_.rate : uint32_t(ENAGA_SAMPLE_RATE), format_.rate);
        }
    }

    const int channels = int(format_.channels);
    const uint32_t frame_bytes = format_.frame_bytes();
    // A stream's head is not resampled: the file plays at its own rate (begin_stream).
    const bool resampling = !streaming_ && format_.rate != uint32_t(ENAGA_SAMPLE_RATE);
    int16_t *destination = resampling ? src_ : region_ + out_offset_ / sizeof(int16_t);

    // One slice of this chunk.
    const uint32_t in_chunk = (chunk_have_ - chunk_pos_) / frame_bytes;
    const uint32_t left = src_frames_ - src_done_;
    uint32_t want = in_chunk < kSliceFrames ? in_chunk : kSliceFrames;
    if (want > left) want = left;
    const uint32_t did =
        want == 0 ? 0
                  : pcm_to_s16(raw_ + chunk_pos_, want * frame_bytes, encoding_, channels,
                               destination + size_t(src_done_) * size_t(channels), want);
    if (resampling && did != 0) {
        pcm_antialias(destination + size_t(src_done_) * size_t(channels), did, channels,
                      antialias_);
    }
    if (!resampling && !streaming_) {
        onsets_.feed(destination + size_t(src_done_) * size_t(channels), src_done_, did, channels);
    }
    if (!resampling && drawing()) {
        overview_builder_.feed(destination + size_t(src_done_) * size_t(channels), src_done_, did,
                               channels);
    }
    src_done_ += did;
    chunk_pos_ += did * frame_bytes;

    const bool file_done = chunk_file_pos_ >= chunk_file_bytes_;
    const bool chunk_spent = chunk_have_ - chunk_pos_ < frame_bytes;
    if (src_done_ >= src_frames_ || (chunk_spent && file_done)) {
        // All of it, or all the file holds (shorter than its header said: what is there plays).
        src_frames_ = src_done_;
        if (chunk_file_.is_open()) chunk_file_.close();
        chunked_ = false;
        if (src_frames_ == 0) {
            fail_sample("EMPTY");
            return;
        }
        if (streaming_) {
            hand_stream_over();
            return;
        }
        if (resampling) {
            begin_job(Job::sample_resample);
            out_done_ = 0;
            cursor_ = Resampler::make(format_.rate, uint32_t(ENAGA_SAMPLE_RATE));
            return;
        }
        out_done_ = src_done_;
        hand_sample_over();
        return;
    }
    if (!chunk_spent) return;                  // more of this chunk on the next pass

    // The chunk is used up: keep the part of a frame that straddles its end, read the next.
    chunk_carry_ = chunk_have_ - chunk_pos_;
    for (uint32_t i = 0; i < chunk_carry_; i++) raw_[i] = raw_[chunk_pos_ + i];
    if (!read_next_chunk()) {
        fail_sample("READ FAILED");
        return;
    }
    begin_job(Job::sample_read);
}

// The background job. The file named, the header put in front, then a chunk at a time, one
// write in flight, giving way while Enaga writes it.
void Storage::run_take_write() {
    const Capture &take = engine_->capture();
    const uint32_t frames = take.frames();
    if (frames == 0u || take.data() == nullptr) {
        finish_job("NO TAKE");
        return;
    }

    // /RECORD/STRATA_<n>.WAV, numbered from the settings so a take never overwrites an earlier
    // one across restarts -- the same counter discipline `request_new` uses for project names.
    const int32_t next = settings_.get(kKeyTakeSeq, 0) + 1;
    settings_.set(kKeyTakeSeq, next);
    {
        char *out = take_name_;
        const char *end = take_name_ + kTakeNameBytes - 1;
        append_text(out, "STRATA_", end);
        append_number(out, uint32_t(next), end);
        append_text(out, ".WAV", end);
        *out = '\0';
    }
    {
        char *out = take_path_;
        const char *end = take_path_ + sizeof take_path_ - 1;
        append_text(out, "/RECORD/", end);
        append_text(out, take_name_, end);
        *out = '\0';
    }

    // No make_folder("/RECORD"): Enaga writes only strictly INSIDE /RECORD, so naming the folder
    // alone is DENIED (firmware/kernel/files.c, check_write): every take failed in the emulator,
    // and would on the unit. The open below makes its parents, as the firmware's files_open does.

    // No copy. dsp/capture.hpp reserves the 44 header bytes IN FRONT of the audio for exactly
    // this: the header goes into them and the file is that one buffer from start to end,
    // rather than a second 5.76 MiB buffer. The take is already interleaved int16 (stereo, or
    // mono for one track), so there is no conversion pass over it in the UI thread at all.
    enaga::wav::Format format{};
    format.encoding = enaga::wav::pcm;
    format.channels = uint16_t(engine_->capture().channels());
    format.rate = uint32_t(ENAGA_SAMPLE_RATE);
    format.bits = 16;

    Capture &writable = engine_->capture_for_write();
    enaga::wav::header(writable.file_base(), format, writable.data_bytes());
    take_bytes_ = writable.file_bytes();
    take_written_ = 0;
    take_write_done_ = false;
    const int32_t opened = take_file_.open(take_path_, ENAGA_FILE_WRITE);
    if (opened < 0) {
        end_take_write(enaga::files::error_name(opened));
        return;
    }
    for (;;) {
        if (!write_next_take_chunk()) {
            end_take_write("WRITE FAILED");
            return;
        }
        while (!take_write_done_) {               // Enaga is working that chunk
            if (!job_yield()) return;
        }
        take_write_done_ = false;
        if (take_write_result_ < 0) {
            end_take_write(enaga::files::error_name(take_write_result_));
            return;
        }
        take_written_ += uint32_t(take_write_result_);
        if (take_written_ >= take_bytes_) break;
    }
    const int32_t closed = take_file_.close();
    if (closed < 0) {
        end_take_write(enaga::files::error_name(closed));
        return;
    }
    // The buffer goes back to the audio side only now, with the last byte on the card.
    post(Cmd::resample_release);
    finish_take_write();
}

bool Storage::write_next_take_chunk() {
    const uint32_t left = take_bytes_ - take_written_;
    const uint32_t want = left < kTakeChunkBytes ? left : kTakeChunkBytes;
    const uint8_t *from =
        static_cast<const uint8_t *>(engine_->capture_for_write().file_base()) + take_written_;
    take_write_in_flight_ = true;
    take_write_done_ = false;
    const int32_t queued =
        take_file_.write<&Storage::take_chunk_written>(from, want, this);
    if (queued < 0) {
        take_write_in_flight_ = false;
        return false;
    }
    return true;
}

void Storage::take_chunk_written(int32_t result) {
    take_write_in_flight_ = false;
    take_write_result_ = result;
    // A short write that made no progress would wait for ever; call it the card's fault.
    if (result == 0) take_write_result_ = ENAGA_FILE_CARD_ERROR;
    take_write_done_ = true;
}

// A failed take: the half-written file is closed, and the buffer goes back to the audio side
// either way -- a failed write must not leave a take wedged in it, because nothing else can arm
// the next one (dsp/capture.hpp).
void Storage::end_take_write(const char *error) {
    if (take_file_.is_open()) take_file_.close();
    take_write_done_ = false;
    post(Cmd::resample_release);
    take_track_ = -1;
    finish_job(error);
}

void Storage::finish_take_write() {
    // And into a track, if that is what was asked for. docs/SPEC.md wants the whole round trip
    // "in one action", so the kit's path is set and the ordinary sample loader does the rest --
    // the same swap any other sample goes through, epoch handshake included.
    if (take_track_ >= 0 && take_track_ < kTracks) {
        KitTrack &kit = engine_->project_for_load().kit.tracks[take_track_];
        zones_clear(kit);   // the take replaces the track's zones, as any one file does
        char *out = kit.sample;
        const char *end = out + kSamplePathBytes - 1;
        append_text(out, take_path_, end);
        *out = '\0';
        kit_dirty_ = true;
        const int track = take_track_;
        take_track_ = -1;
        finish_job(nullptr);
        request_sample(track);
        return;
    }
    // To the file alone: the RESAMPLE screen offers to put it on a track now that it is whole.
    file_takes_++;
    take_track_ = -1;
    finish_job(nullptr);
}

void Storage::step_sample_resample() {
    const int track = sample_track_;
    if (track < 0) {
        finish_job(nullptr);
        return;
    }

    const int channels = int(format_.channels);
    int16_t *destination = region_ + out_offset_ / sizeof(int16_t);
    const uint32_t left = out_frames_ > out_done_ ? out_frames_ - out_done_ : 0;
    const uint32_t want = left < kSliceFrames ? left : kSliceFrames;

    const uint32_t did = want == 0 ? 0
                                   : pcm_resample(src_, src_frames_, channels, cursor_,
                                                  destination + size_t(out_done_) * size_t(channels),
                                                  want);
    onsets_.feed(destination + size_t(out_done_) * size_t(channels), out_done_, did, channels);
    if (drawing()) {
        overview_builder_.feed(destination + size_t(out_done_) * size_t(channels), out_done_, did,
                               channels);
    }
    out_done_ += did;
    // 0 means the cursor has passed the end of the source, which is the end of the job as well as
    // the end of the slice.
    if (did == 0 || out_done_ >= out_frames_) hand_sample_over();
}

void Storage::hand_sample_over() {
    // A zone's file is one of several: the track is handed over once, with its last.
    if (zone_load_ && sample_track_ >= 0) {
        zone_file_done();
        return;
    }
    const int track = sample_track_;
    sample_track_ = -1;
    if (track < 0) {
        finish_job(nullptr);
        return;
    }

    const int channels = int(format_.channels);
    if (staging_) {
        hand_stage_over(track, channels);
        return;
    }
    if (out_done_ == 0) {
        pool_.fail(track);
        finish_job("EMPTY");
        return;
    }
    // `set_sample` carries the frame count in 24 bits (app/commands.hpp), which is 349 s of mono
    // at 48 kHz -- far past anything loaded whole into RAM. Checked rather than assumed, because
    // a silent truncation here would play a fraction of the file and look like a decode bug.
    if (out_done_ > 0xFFFFFFu) {
        pool_.fail(track);
        finish_job("TOO LONG");
        return;
    }
    if (!pool_.finish(track, out_done_, channels, uint32_t(ENAGA_SAMPLE_RATE))) {
        pool_.fail(track);
        finish_job("POOL REFUSED");
        return;
    }

    // Its slice points, for SLC AUTO, through the inbox the command's apply reads. A detector
    // that did not see exactly these frames, in order, gives none rather than wrong ones.
    onsets_.finish(out_done_, engine_->slices_for_load(track));
    // And its picture, which the screen may draw from now on.
    overview_builder_.finish(out_done_);
    // One file: no zones (the same inbox rule as the slice points).
    engine_->zones_for_load(track).count = 0;

    post_set_sample(track, out_offset_, out_done_, channels);
    finish_job(nullptr);
}

// A stage's handover (preload, app/storage.hpp): the staged range, its slice points and picture
// wait beside the playing ones, and Cmd::stage_sample tells the audio side where it is. A kit let
// go meanwhile, or a file the stage cannot use, gives the range back without a word.
void Storage::hand_stage_over(int track, int channels) {
    staging_ = false;
    const int slot = staging_slot(track);
    if (!sk_busy_ || sk_hand_ != stage_hand_ || out_done_ == 0 || out_done_ > 0xFFFFFFu ||
        !pool_.finish(slot, out_done_, channels, uint32_t(ENAGA_SAMPLE_RATE))) {
        pool_.release(slot);
        finish_job(nullptr);
        return;
    }
    onsets_.finish(out_done_, engine_->staged_slices_for_load(track));
    overview_builder_.finish(out_done_);
    staged_ = uint8_t(staged_ | (1u << track));
    Command command;
    command.cmd = Cmd::stage_sample;
    command.track = uint8_t(track);
    command.a = uint8_t(channels);
    command.b = stage_hand_;
    command.u = pool_.slot(slot).offset;
    command.c = uint8_t(out_done_ & 0xFFu);
    command.d = uint8_t((out_done_ >> 8) & 0xFFu);
    command.e = uint8_t((out_done_ >> 16) & 0xFFu);
    post(command);
    finish_job(nullptr);
}

// The handover: an offset, a frame count and a channel count, and nothing else crosses. The
// audio side checks all three against the region before it forms a pointer.
void Storage::post_set_sample(int track, uint32_t offset, uint32_t frames, int channels) {
    Command command;
    command.cmd = Cmd::set_sample;
    command.track = uint8_t(track);
    command.a = uint8_t(channels);
    command.u = offset;
    command.c = uint8_t(frames & 0xFFu);
    command.d = uint8_t((frames >> 8) & 0xFFu);
    command.e = uint8_t((frames >> 16) & 0xFFu);
    post(command);
}

// --- zones ------------------------------------------------------------------------
//
// app/storage.hpp, "zones", has the plan.

bool Storage::drawing() const { return !zone_load_ || zone_index_ == 0; }

// Where the file being converted goes: a range of its own, or the next free part of the zone
// track's range. Sets out_offset_. False when it does not fit.
bool Storage::reserve_out(int track, uint32_t bytes) {
    if (!zone_load_) {
        if (!pool_.reserve(load_slot(track), bytes)) return false;
        out_offset_ = pool_.slot(load_slot(track)).offset;
        return true;
    }
    const SampleSlot &slot = pool_.slot(track);
    if (slot.state != SampleState::loading || zone_used_ > slot.bytes ||
        bytes > slot.bytes - zone_used_) {
        return false;
    }
    out_offset_ = slot.offset + zone_used_;
    return true;
}

// Any failure of the file in flight. A zone track keeps the zones already in, as the design
// has it (a zone that does not fit: NO ROOM, and the zones before it play).
void Storage::fail_sample(const char *why) {
    if (zone_load_ && zone_index_ > 0 && sample_track_ >= 0) {
        finish_zones(why);
        return;
    }
    if (zone_load_) log_zones(0, why);
    const bool stage = staging_;
    staging_ = false;
    if (sample_track_ >= 0) {
        // A stage that cannot be had leaves the file to load after the boundary, as before
        // preloading, and says nothing: the track plays on.
        if (stage) pool_.release(staging_slot(sample_track_));
        else pool_.fail(sample_track_);
    }
    sample_track_ = -1;
    zone_load_ = false;
    finish_job(stage ? nullptr : why);
}

// One log line a zone track's load, `zones <n>` or `zones <n> <why>` (n of them in), so a
// scenario can see it: the sample jobs log nothing else (finish_job), and a zone track is one
// line where a project's eight plain files would be eight.
void Storage::log_zones(int count, const char *why) {
    char line[40];
    char *out = line;
    const char *end = line + 36;
    append_text(out, "zones ", end);
    append_number(out, uint32_t(count), end);
    if (why != nullptr) {
        append_text(out, " ", end);
        append_text(out, why, end);
    }
    *out = '\0';
    enaga::log(line);
}

void Storage::begin_zones() {
    const int track = sample_track_;
    // The largest free range, whole: the zones' sizes are known only as each header is read.
    // What they do not use goes back when the last is in (finish_zones). An even size, so every
    // zone starts on an int16.
    const uint32_t room = pool_.largest_free() & ~3u;
    if (room < 16u || !pool_.reserve(track, room)) {
        fail_sample("NO ROOM");
        return;
    }
    zone_load_ = true;
    zone_index_ = 0;
    zone_used_ = 0;
    {
        const KitZone &first = engine_->project().kit.tracks[track].zones[0];
        start_sample_file(first.path, (first.flags & kZoneFlagLocal) != 0);
    }
}

// One zone's file is in, at zone_used_ in the range. On to the next, or the handover.
void Storage::zone_file_done() {
    const int track = sample_track_;
    const int channels = int(format_.channels);
    if (out_done_ == 0) {
        fail_sample("EMPTY");
        return;
    }
    if (zone_index_ == 0) overview_builder_.finish(out_done_);
    zone_offset_[zone_index_] = zone_used_;
    zone_frames_[zone_index_] = out_done_;
    zone_channels_[zone_index_] = uint8_t(channels);
    zone_used_ += out_done_ * uint32_t(channels) * uint32_t(sizeof(int16_t));
    zone_index_++;
    const KitTrack &kit = engine_->project().kit.tracks[track];
    const int count = kit.zone_count < kZonesMax ? int(kit.zone_count) : kZonesMax;
    if (zone_index_ < count) {
        start_sample_file(kit.zones[zone_index_].path,
                          (kit.zones[zone_index_].flags & kZoneFlagLocal) != 0);
        return;
    }
    finish_zones(nullptr);
}

// The zones are in (zone_index_ of them; `why` says why not all, or is nullptr). One channel
// count a track, because the sampler plays one: with a stereo zone among them, the mono ones are
// widened in place first (step_sample_widen), which needs their stereo size to fit the range.
void Storage::finish_zones(const char *why) {
    if (chunk_file_.is_open()) chunk_file_.close();
    chunked_ = false;
    zone_error_ = why;
    int count = zone_index_;
    bool stereo = false;
    bool mono = false;
    for (int z = 0; z < count; z++) {
        stereo = stereo || zone_channels_[z] == 2;
        mono = mono || zone_channels_[z] == 1;
    }
    zone_stereo_ = stereo;
    if (stereo && mono) {
        // As many zones as fit once every one is stereo; the rest are NO ROOM.
        const uint32_t room = pool_.slot(sample_track_).bytes;
        uint32_t need = 0;
        int fit = 0;
        for (; fit < count; fit++) {
            const uint32_t bytes = zone_frames_[fit] * 2u * uint32_t(sizeof(int16_t));
            if (bytes > room - need) break;
            need += bytes;
        }
        if (fit < count) {
            count = fit;
            zone_error_ = "NO ROOM";
        }
        zone_index_ = count;
        widen_zone_ = count - 1;
        widen_left_ = widen_zone_ >= 0 ? zone_frames_[widen_zone_] : 0u;
        begin_job(Job::sample_widen);
        return;
    }
    complete_zones();
}

// One slice of the widening, from the last zone's last frame down: each zone moves up to where
// it sits once every zone before it is stereo, mono ones doubling as they go. Backwards, so every
// frame is read before anything is written over it (core/pcm.hpp, pcm_widen_backward).
void Storage::step_sample_widen() {
    const int track = sample_track_;
    if (track < 0) {
        zone_load_ = false;
        finish_job(nullptr);
        return;
    }
    if (widen_zone_ < 0) {
        complete_zones();
        return;
    }
    const int z = widen_zone_;
    int16_t *range = region_ + pool_.slot(track).offset / sizeof(int16_t);
    uint32_t to_frames = 0;                       // the zone's first frame once all are stereo
    for (int j = 0; j < z; j++) to_frames += zone_frames_[j];
    int16_t *from = range + zone_offset_[z] / sizeof(int16_t);
    int16_t *to = range + size_t(to_frames) * 2u;
    const uint32_t n = widen_left_ < kSliceFrames ? widen_left_ : kSliceFrames;
    const uint32_t first = widen_left_ - n;
    if (zone_channels_[z] == 1) {
        pcm_widen_backward(from, to, first, n);
    } else if (to != from) {
        for (uint32_t k = 2u * (first + n); k > 2u * first; k--) to[k - 1] = from[k - 1];
    }
    widen_left_ = first;
    if (widen_left_ == 0) {
        zone_channels_[z] = 2;
        widen_zone_--;
        if (widen_zone_ >= 0) widen_left_ = zone_frames_[widen_zone_];
    }
}

// The handover of a zone track: the range trimmed to what its zones took, the layout into the
// engine's inbox, and one set_sample for the whole buffer.
void Storage::complete_zones() {
    const int track = sample_track_;
    sample_track_ = -1;
    zone_load_ = false;
    const int count = zone_index_;
    const int channels = zone_stereo_ ? 2 : 1;
    uint32_t total = 0;
    for (int z = 0; z < count; z++) total += zone_frames_[z];
    const uint32_t bytes = total * uint32_t(channels) * uint32_t(sizeof(int16_t));
    if (count == 0 || total == 0 || total > 0xFFFFFFu || !pool_.trim(track, bytes) ||
        !pool_.finish(track, total, channels, uint32_t(ENAGA_SAMPLE_RATE))) {
        const char *why = count == 0 ? zone_error_ : (total > 0xFFFFFFu ? "TOO LONG" : "POOL REFUSED");
        log_zones(0, why);
        pool_.fail(track);
        finish_job(why);
        return;
    }

    const KitTrack &kit = engine_->project().kit.tracks[track];
    ZoneLayout &layout = engine_->zones_for_load(track);
    layout.count = uint8_t(count);
    uint32_t base = 0;
    for (int z = 0; z < kZonesMax; z++) {
        layout.base[z] = z < count ? base : 0u;
        layout.frames[z] = z < count ? zone_frames_[z] : 0u;
        layout.sound[z] = z < count ? zone_sound(kit.zones[z]) : ZoneSound{};
        if (z < count) base += zone_frames_[z];
    }
    // SLC AUTO's points belong to one file: a track of one zone keeps them, more have none
    // (SLC does nothing there).
    if (count == 1) {
        onsets_.finish(total, engine_->slices_for_load(track));
    } else {
        engine_->slices_for_load(track) = SlicePoints{};
    }

    post_set_sample(track, pool_.slot(track).offset, total, channels);
    log_zones(count, zone_error_);
    finish_job(zone_error_);
}

// --- sample audition --------------------------------------------------------------
//
// app/storage.hpp, "sample audition", has the protocol.

bool Storage::request_audition(const char *path) {
    if (path == nullptr || path[0] == '\0') return false;
    int n = 0;
    while (path[n] != '\0') n++;
    if (n + 1 > kSamplePathBytes) return false;
    for (int i = 0; i <= n; i++) audition_next_[i] = path[i];
    audition_want_ = true;
    audition_error_ = nullptr;
    // Whatever is on its way makes room: a playing one fades, a filling stream is closed, a
    // header read is let finish (its buffer is Enaga's until then) and thrown away.
    switch (audition_state_) {
        case AuditionState::playing:
            post(Cmd::audition_stop);
            audition_state_ = AuditionState::closing;
            break;
        case AuditionState::filling:
            engine_->audition_stream().close();
            audition_state_ = AuditionState::idle;
            break;
        case AuditionState::header:
            audition_cancelled_ = true;
            break;
        case AuditionState::idle:
        case AuditionState::closing:
            break;
    }
    return true;
}

void Storage::stop_audition() {
    audition_want_ = false;
    switch (audition_state_) {
        case AuditionState::playing:
            post(Cmd::audition_stop);
            audition_state_ = AuditionState::closing;
            break;
        case AuditionState::filling:
            engine_->audition_stream().close();
            audition_state_ = AuditionState::idle;
            audition_path_[0] = '\0';
            break;
        case AuditionState::header:
            // Closing the file ends its read CANCELLED; the callback still comes.
            audition_cancelled_ = true;
            audition_file_.close();
            break;
        case AuditionState::idle:
        case AuditionState::closing:
            break;
    }
}

uint32_t Storage::audition_seconds() const {
    return audition_rate_ != 0u ? audition_total_ / audition_rate_ : 0u;
}

uint32_t Storage::audition_elapsed() const {
    if (audition_state_ != AuditionState::playing || audition_rate_ == 0u) return 0u;
    return engine_->status().audition_frame.load(std::memory_order_relaxed) / audition_rate_;
}

void Storage::fail_audition(const char *why) {
    if (audition_file_.is_open()) audition_file_.close();
    engine_->audition_stream().close();
    audition_state_ = AuditionState::idle;
    audition_path_[0] = '\0';
    audition_error_ = why;
}

void Storage::audition_read(int32_t result) {
    audition_read_in_flight_ = false;
    audition_read_result_ = result;
    audition_read_done_ = true;
}

void Storage::begin_audition() {
    audition_want_ = false;
    audition_cancelled_ = false;
    for (int i = 0; i < kSamplePathBytes; i++) {
        audition_path_[i] = audition_next_[i];
        if (audition_next_[i] == '\0') break;
    }
    audition_path_[kSamplePathBytes - 1] = '\0';
    if (!card_usable_) {
        fail_audition("NO CARD");
        return;
    }
    enaga::files::Info info{};
    const int32_t found = enaga::files::info(audition_path_, info);
    if (found < 0) {
        fail_audition(enaga::files::error_name(found));
        return;
    }
    audition_file_bytes_ = info.size;
    const int32_t opened = audition_file_.open(audition_path_, ENAGA_FILE_READ);
    if (opened < 0) {
        fail_audition(enaga::files::error_name(opened));
        return;
    }
    const uint32_t want = info.size < kAuditionHeadBytes ? info.size : kAuditionHeadBytes;
    audition_read_in_flight_ = true;
    audition_read_done_ = false;
    const int32_t queued =
        audition_file_.read<&Storage::audition_read>(audition_head_, want, this);
    if (queued < 0) {
        audition_read_in_flight_ = false;
        fail_audition(enaga::files::error_name(queued));
        return;
    }
    audition_state_ = AuditionState::header;
}

void Storage::audition_header_read() {
    audition_read_done_ = false;
    if (audition_file_.is_open()) audition_file_.close();
    if (audition_cancelled_) {
        audition_cancelled_ = false;
        audition_state_ = AuditionState::idle;
        audition_path_[0] = '\0';
        return;
    }
    if (audition_read_result_ < 0) {
        fail_audition(enaga::files::error_name(audition_read_result_));
        return;
    }
    // The same checks a load makes (step_sample_convert), on the header alone.
    const uint32_t got = uint32_t(audition_read_result_);
    enaga::wav::Format format{};
    if (!enaga::wav::parse(audition_head_, got, format)) {
        fail_audition("NOT A WAV");
        return;
    }
    const PcmFormat encoding = pcm_format_of(format.encoding, format.bits);
    const uint32_t frame_bytes = format.frame_bytes();
    if (encoding == PcmFormat::unknown || frame_bytes == 0 || frame_bytes > 8 ||
        format.data_offset >= audition_file_bytes_) {
        fail_audition("BAD FORMAT");
        return;
    }
    if (format.channels > 2) {
        fail_audition("TOO MANY CH");
        return;
    }
    const uint32_t step = Audition::step_for(format.rate, uint32_t(ENAGA_SAMPLE_RATE));
    if (step == 0) {
        fail_audition("BAD RATE");
        return;
    }
    // The data chunk's own length, or the rest of the file when the header says 0 or more than
    // is there: the rule a load follows.
    const uint32_t rest = audition_file_bytes_ - format.data_offset;
    const uint32_t data_bytes =
        (format.data_bytes == 0 || format.data_bytes > rest) ? rest : format.data_bytes;
    const uint32_t total = data_bytes / frame_bytes;
    if (total == 0) {
        fail_audition("EMPTY");
        return;
    }
    const int32_t opened = engine_->audition_stream().open(audition_path_, format.data_offset,
                                                          audition_ring_, kAuditionRingBytes);
    if (opened < 0) {
        fail_audition(enaga::files::error_name(opened));
        return;
    }
    Engine::AuditionInfo &info = engine_->audition_for_load();
    info.total_frames = total;
    info.step = step;
    info.channels = uint8_t(format.channels);
    info.encoding = uint8_t(encoding);
    info.frame_bytes = uint8_t(frame_bytes);
    audition_total_ = total;
    audition_rate_ = format.rate;
    audition_state_ = AuditionState::filling;
}

void Storage::service_audition() {
    switch (audition_state_) {
        case AuditionState::playing:
        case AuditionState::closing: {
            // The audio side has stopped reading once the epoch moves: the stream is ours.
            const uint8_t now = engine_->status().audition_epoch.load(std::memory_order_acquire);
            if (now == audition_epoch_) return;
            engine_->audition_stream().close();
            audition_state_ = AuditionState::idle;
            audition_path_[0] = '\0';
            break;
        }
        case AuditionState::header:
            if (!audition_read_done_) return;
            audition_header_read();
            return;
        case AuditionState::filling: {
            enaga::files::Stream &stream = engine_->audition_stream();
            const enaga::files::Stream::Status status = stream.status();
            if (status.state < 0) {
                fail_audition("STREAM FAILED");
                return;
            }
            if (status.state < ENAGA_STREAM_RUNNING) return;     // still filling
            // The epoch BEFORE the post: the bump that ends this audition is a change from it.
            audition_epoch_ = engine_->status().audition_epoch.load(std::memory_order_acquire);
            post(Cmd::audition_start);
            audition_state_ = AuditionState::playing;
            return;
        }
        case AuditionState::idle:
            break;
    }
    // Idle: the next one, once nothing still owns the header buffer.
    if (audition_want_ && !audition_read_in_flight_) begin_audition();
}

// --- jam recording -------------------------------------------------------------
//
// app/storage.hpp, "jam recording", has the protocol.

bool Storage::request_jam_start() {
    if (jam_state_ == JamState::recording) return true;
    if (jam_state_ == JamState::closing) {
        jam_message_ = "JAM BUSY";
        return false;
    }
    if (!card_usable_) {
        jam_message_ = "NO CARD";
        return false;
    }
    // Numbered from the settings. The number is taken (and saved at once, so a restart in the
    // middle of a jam does not hand the next one the same name) only once the file exists: a
    // start the card refuses leaves the number for the next try.
    const int32_t next = settings_.get(kKeyJamSeq, 0) + 1;
    {
        char *out = jam_name_;
        const char *end = jam_name_ + sizeof jam_name_ - 1;
        append_text(out, "JAM_", end);
        append_number(out, uint32_t(next), end);
        append_text(out, ".WAV", end);
        *out = '\0';
    }
    {
        char *out = jam_path_;
        const char *end = jam_path_ + sizeof jam_path_ - 1;
        append_text(out, "/RECORD/", end);
        append_text(out, jam_name_, end);
        *out = '\0';
    }
    // 24-bit: the master runs hot into its limiter, and a jam is kept and mastered later. No
    // make_folder("/RECORD"), as for a take: Enaga makes the parents and refuses the folder alone.
    enaga::wav::Format format{};
    format.encoding = enaga::wav::pcm;
    format.channels = 2;
    format.rate = uint32_t(ENAGA_SAMPLE_RATE);
    format.bits = 24;
    const int32_t created = engine_->jam_writer().create(jam_path_, format, jam_ring_, kJamRingBytes);
    if (created < 0) {
        engine_->jam_writer().close();
        char *out = jam_text_;
        const char *end = jam_text_ + sizeof jam_text_ - 1;
        append_text(out, "JAM: ", end);
        append_text(out, created == enaga::wav::not_wav ? "BAD FORMAT" : enaga::files::error_name(created),
                    end);
        *out = '\0';
        jam_message_ = jam_text_;
        jam_name_[0] = '\0';
        return false;
    }
    settings_.set(kKeyJamSeq, next);
    settings_.save();
    // The epoch BEFORE the start: the bump that ends this jam is a change from it.
    jam_epoch_ = engine_->status().jam_epoch.load(std::memory_order_acquire);
    jam_frames_ = 0;
    jam_stop_reason_ = nullptr;
    post(Cmd::jam_start);
    jam_state_ = JamState::recording;
    return true;
}

void Storage::request_jam_stop() {
    if (jam_state_ == JamState::recording) stop_jam(nullptr);
}

uint32_t Storage::jam_lost_frames() const {
    return engine_->jam_writer().frames_lost();
}

void Storage::stop_jam(const char *why) {
    jam_stop_reason_ = why;
    post(Cmd::jam_stop);
    jam_state_ = JamState::closing;
}

void Storage::close_jam() {
    enaga::wav::Writer &writer = engine_->jam_writer();
    jam_frames_ = writer.frames();
    const int32_t closed = writer.close();
    jam_state_ = JamState::idle;
    char *out = jam_text_;
    const char *end = jam_text_ + sizeof jam_text_ - 1;
    if (jam_stop_reason_ != nullptr) {
        // A stop the user did not ask for says why first; the name is in the menu row.
        append_text(out, jam_stop_reason_, end);
    } else if (closed < 0) {
        append_text(out, "JAM: ", end);
        append_text(out, enaga::files::error_name(closed), end);
    } else {
        append_text(out, "SAVED ", end);
        // The name without its .WAV (the toast has 21 characters), and with a space for the _
        // the screen's font does not have: SAVED JAM 3.
        for (const char *c = jam_name_; *c != '\0' && *c != '.' && out < end; c++) {
            *out++ = *c == '_' ? ' ' : *c;
        }
    }
    *out = '\0';
    jam_message_ = jam_text_;
}

void Storage::service_jam() {
    switch (jam_state_) {
        case JamState::idle:
            return;
        case JamState::closing: {
            // The audio side has stopped writing once the epoch moves: the file is ours.
            const uint8_t now = engine_->status().jam_epoch.load(std::memory_order_acquire);
            if (now != jam_epoch_) close_jam();
            return;
        }
        case JamState::recording: {
            enaga::wav::Writer &writer = engine_->jam_writer();
            jam_frames_ = writer.frames();
            const enaga::files::Stream::Status status = writer.status();
            if (status.state < 0) {
                // The card filled or failed: close what is there cleanly and say so.
                stop_jam(status.state == ENAGA_FILE_FULL ? "CARD FULL: JAM SAVED" : "CARD ERROR: JAM CUT");
            } else if (status.position >= jam_limit_) {
                stop_jam("4 HOURS: JAM SAVED");
            }
            return;
        }
    }
}

void Storage::close_jam_for_shutdown() {
    if (jam_state_ == JamState::idle) return;
    // Enaga removed the audio callback before stop(): nothing writes any more, so no epoch to
    // wait for.
    close_jam();
}

// --- stems -----------------------------------------------------------------------
//
// app/storage.hpp, "stems", has the layout; the protocol is the jam's.

bool Storage::request_stems_start() {
    if (stems_state_ == JamState::recording) return true;
    if (stems_state_ == JamState::closing) {
        stems_message_ = "STEMS BUSY";
        return false;
    }
    if (!card_usable_) {
        stems_message_ = "NO CARD";
        return false;
    }
    const int32_t next = settings_.get(kKeyStemsSeq, 0) + 1;
    {
        char *out = stems_name_;
        const char *end = stems_name_ + sizeof stems_name_ - 1;
        append_text(out, "STEMS_", end);
        append_number(out, uint32_t(next), end);
        append_text(out, ".WAV", end);
        *out = '\0';
    }
    {
        char *out = stems_path_;
        const char *end = stems_path_ + sizeof stems_path_ - 1;
        append_text(out, "/RECORD/", end);
        append_text(out, stems_name_, end);
        *out = '\0';
    }
    {
        char *out = stems_returns_path_;
        const char *end = stems_returns_path_ + sizeof stems_returns_path_ - 1;
        append_text(out, "/RECORD/STEMS_", end);
        append_number(out, uint32_t(next), end);
        append_text(out, "_FX.WAV", end);
        *out = '\0';
    }
    enaga::wav::Format tracks{};
    tracks.encoding = enaga::wav::pcm;
    tracks.channels = uint16_t(2 * kTracks);
    tracks.rate = uint32_t(ENAGA_SAMPLE_RATE);
    tracks.bits = 16;
    enaga::wav::Format returns = tracks;
    returns.channels = 2;
    returns.bits = 16;
    enaga::wav::Writer &a = engine_->stems_writer();
    enaga::wav::Writer &b = engine_->stems_returns_writer();
    int32_t created = a.create(stems_path_, tracks, stems_ring_, kStemsRingBytes);
    if (created >= 0) created = b.create(stems_returns_path_, returns, stems_returns_ring_, kStemsReturnsRingBytes);
    if (created < 0) {
        a.close();
        b.close();
        // A half-made pair is no use: neither is kept.
        enaga::files::remove(stems_path_);
        enaga::files::remove(stems_returns_path_);
        char *out = stems_text_;
        const char *end = stems_text_ + sizeof stems_text_ - 1;
        append_text(out, "STEMS: ", end);
        append_text(out, created == enaga::wav::not_wav ? "BAD FORMAT" : enaga::files::error_name(created), end);
        *out = '\0';
        stems_message_ = stems_text_;
        stems_name_[0] = '\0';
        return false;
    }
    settings_.set(kKeyStemsSeq, next);
    settings_.save();
    stems_epoch_ = engine_->status().stems_epoch.load(std::memory_order_acquire);
    stems_frames_ = 0;
    stems_stop_reason_ = nullptr;
    engine_->stems_ring().clear();      // the producer is idle until stems_start lands
    post(Cmd::stems_start);
    stems_state_ = JamState::recording;
    return true;
}

void Storage::request_stems_stop() {
    if (stems_state_ == JamState::recording) stop_stems(nullptr);
}

uint32_t Storage::stems_lost_frames() const {
    const uint32_t a = engine_->stems_writer().frames_lost();
    const uint32_t b = engine_->stems_returns_writer().frames_lost();
    return (a > b ? a : b) + engine_->stems_ring().lost();
}

// What audio() has queued, packed into 16-bit frames and handed to the two Writers. A Writer
// whose ring is full drops what does not fit and counts it (frames_lost).
void Storage::drain_stems() {
    StemRing &ring = engine_->stems_ring();
    enaga::wav::Writer &a = engine_->stems_writer();
    enaga::wav::Writer &b = engine_->stems_returns_writer();
    int frames = 0;
    for (const float *slot = ring.front(frames); slot != nullptr; slot = ring.front(frames)) {
        constexpr int kF = StemRing::kFrames;
        for (int t = 0; t < kTracks; t++)
            strata_stem_pack16(stems_pcm_ + 2 * t, slot + (2 * t) * kF, slot + (2 * t + 1) * kF,
                               2 * kTracks, frames);
        a.write_bytes(stems_pcm_, uint32_t(frames) * 2u * 2u * kTracks);
        strata_stem_pack16(stems_pcm_, slot + (2 * kTracks) * kF, slot + (2 * kTracks + 1) * kF, 2,
                           frames);
        b.write_bytes(stems_pcm_, uint32_t(frames) * 2u * 2u);
        ring.pop();
    }
}

void Storage::stop_stems(const char *why) {
    stems_stop_reason_ = why;
    post(Cmd::stems_stop);
    stems_state_ = JamState::closing;
}

void Storage::close_stems() {
    enaga::wav::Writer &a = engine_->stems_writer();
    enaga::wav::Writer &b = engine_->stems_returns_writer();
    stems_frames_ = a.frames();
    const uint32_t lost = stems_lost_frames();
    const int32_t closed_a = a.close();
    const int32_t closed_b = b.close();
    const int32_t closed = closed_a < 0 ? closed_a : closed_b;
    stems_state_ = JamState::idle;
    char *out = stems_text_;
    const char *end = stems_text_ + sizeof stems_text_ - 1;
    if (stems_stop_reason_ != nullptr) {
        append_text(out, stems_stop_reason_, end);
    } else if (closed < 0) {
        append_text(out, "STEMS: ", end);
        append_text(out, enaga::files::error_name(closed), end);
    } else if (lost > 0) {
        // The card fell behind: the files are there, with gaps. Said rather than SAVED.
        append_text(out, "STEMS: CARD TOO SLOW", end);
    } else {
        append_text(out, "SAVED ", end);
        for (const char *c = stems_name_; *c != '\0' && *c != '.' && out < end; c++) {
            *out++ = *c == '_' ? ' ' : *c;
        }
    }
    *out = '\0';
    stems_message_ = stems_text_;
}

void Storage::service_stems() {
    switch (stems_state_) {
        case JamState::idle:
            return;
        case JamState::closing: {
            // Once audio() has stopped (the epoch moved), what it queued goes in, then the close.
            const uint8_t now = engine_->status().stems_epoch.load(std::memory_order_acquire);
            drain_stems();
            if (now != stems_epoch_) {
                drain_stems();
                close_stems();
            }
            return;
        }
        case JamState::recording: {
            drain_stems();
            enaga::wav::Writer &a = engine_->stems_writer();
            stems_frames_ = a.frames();
            const enaga::files::Stream::Status sa = a.status();
            const enaga::files::Stream::Status sb = engine_->stems_returns_writer().status();
            const int32_t state = sa.state < 0 ? sa.state : sb.state;
            if (state < 0) {
                stop_stems(state == ENAGA_FILE_FULL ? "CARD FULL: STEMS SAVED" : "CARD ERROR: STEMS CUT");
            } else if (sa.position >= stems_limit_) {
                stop_stems("STEMS: FILE FULL");
            }
            return;
        }
    }
}

void Storage::close_stems_for_shutdown() {
    if (stems_state_ == JamState::idle) return;
    close_stems();
}

// --- streaming ----------------------------------------------------------------
//
// app/storage.hpp, "streaming: a file too big for the pool", has the protocol.

const char *Storage::begin_stream(int track, const char *whole) {
    const uint32_t rate = format_.rate;
    // The Sampler plays a stream at its own rate, as a step. Past the rates the loader takes at
    // all, refused as before.
    if (rate < 8000u || rate > kMaxSampleSourceRate) return whole;
    const uint32_t head = rate * kStreamHeadSeconds;
    // A file no longer than its head would be a stream of nothing: it simply does not fit.
    if (src_frames_ <= head) return whole;
    if (src_frames_ > Sampler::kMaxStreamFrames) return "TOO LONG";

    int ring = -1;
    for (int r = 0; r < kStreamRings && ring < 0; r++) {
        bool used = false;
        for (int t = 0; t < kTracks; t++) used = used || (streams_[t].on && streams_[t].ring == r);
        if (!used) ring = r;
    }
    if (ring < 0) return "STREAMS FULL";

    // The head comes out of the first chunk, which is 2 MiB: two seconds of even 96 kHz stereo
    // float is 1.5 MB. Checked anyway, since a header may put its data anywhere (and 192 kHz
    // float would not fit: such a file loads whole or is refused, as before streaming).
    const uint32_t frame_bytes = format_.frame_bytes();
    if (format_.data_offset + head * frame_bytes > chunk_have_) return whole;
    if (!pool_.reserve(track, head * uint32_t(format_.channels) * uint32_t(sizeof(int16_t)))) {
        return "NO ROOM";
    }
    streaming_ = true;
    stream_total_ = src_frames_;
    stream_ring_ = int8_t(ring);
    src_frames_ = head;
    out_frames_ = head;
    return nullptr;
}

void Storage::hand_stream_over() {
    const int track = sample_track_;
    sample_track_ = -1;
    if (track < 0) {
        finish_job(nullptr);
        return;
    }
    const int channels = int(format_.channels);
    const uint32_t head = src_done_;
    if (!pool_.finish(track, head, channels, format_.rate)) {
        pool_.fail(track);
        finish_job("POOL REFUSED");
        return;
    }
    overview_builder_.finish_head();

    // The inbox first, then the plan, then the post: the audio side reads the inbox when it
    // applies the command, and the plan starts from the stream_want value BEFORE that apply, so
    // the bump the apply makes is the one service_streams answers.
    Engine::StreamInfo &info = engine_->stream_for_load(track);
    info.head_offset = out_offset_;
    info.head_frames = head;
    info.total_frames = stream_total_;
    info.rate = format_.rate;
    info.channels = uint8_t(channels);
    info.encoding = uint8_t(encoding_);
    info.frame_bytes = uint8_t(format_.frame_bytes());

    StreamPlan &plan = streams_[track];
    plan = StreamPlan{};
    plan.on = true;
    plan.ring = stream_ring_;
    plan.offset = format_.data_offset + head * format_.frame_bytes();
    plan.seq = engine_->status().stream_want[track].load(std::memory_order_acquire);
    const char *path = load_path_;
    for (int i = 0; i < kSamplePathBytes; i++) {
        plan.path[i] = path[i];
        if (path[i] == '\0') break;
    }
    plan.path[kSamplePathBytes - 1] = '\0';
    // One file: no zones, as finish_sample says for a file loaded whole.
    engine_->zones_for_load(track).count = 0;

    Command command;
    command.cmd = Cmd::set_stream;
    command.track = uint8_t(track);
    post(command);
    finish_job(nullptr);
}

void Storage::end_stream(int track) {
    StreamPlan &plan = streams_[track];
    if (!plan.on) return;
    engine_->stream(track).close();
    plan = StreamPlan{};
}

void Storage::service_streams() {
    for (int t = 0; t < kTracks; t++) {
        StreamPlan &plan = streams_[t];
        if (!plan.on) continue;
        enaga::files::Stream &stream = engine_->stream(t);
        const uint16_t want = engine_->status().stream_want[t].load(std::memory_order_acquire);
        if (want != plan.seq) {
            // The audio side stopped reading before it bumped `want`, so the stream is ours.
            stream.close();
            plan.seq = want;
            plan.attached = false;
            plan.failed = false;
            const int32_t opened =
                card_usable_ ? stream.open(plan.path, plan.offset, rings_[plan.ring],
                                           kStreamRingBytes)
                             : int32_t(ENAGA_FILE_NO_CARD);
            if (opened < 0) {
                plan.failed = true;
                error_ = "STREAM FAILED";
                continue;
            }
        }
        if (plan.attached || plan.failed || !stream.is_open()) continue;
        const enaga::files::Stream::Status status = stream.status();
        if (status.state < 0) {
            plan.failed = true;
            error_ = "STREAM FAILED";
            continue;
        }
        if (status.state < ENAGA_STREAM_RUNNING) continue;     // still filling
        Command command;
        command.cmd = Cmd::stream_attach;
        command.track = uint8_t(t);
        command.a = uint8_t(want & 0xFFu);
        command.b = uint8_t(want >> 8);
        post(command);
        plan.attached = true;
    }
}

void Storage::save_for_shutdown() {
    // App::stop has 3 s including saves, and destructors never run on this platform, so this is
    // the last chance to keep the user's work. Blocking is allowed here; it is the one place in
    // this file that waits.
    // The jam first: without its header the file says it holds nothing.
    close_jam_for_shutdown();
    close_stems_for_shutdown();
    if (!card_usable_) return;
    // BENCH: RAM is the factory project, and the save the run began with holds the user's
    // (begin_bench), which the next start opens.
    if (bench_) return;
    // Nor while a project load is half done: RAM is part the project being read and part the one
    // before (on_card says more), and both are whole on the card. An autosave of the mix would
    // count newer than either and be what the next start opens, under the old project's name.
    // And not before a load asked for has run, the boot's open_last above all: RAM is then the
    // factory project (Engine::init), or one the user has just asked to throw away, and its
    // autosave would shadow the project the card holds at the next start.
    if (job_ == Job::load || load_pending_) return;

    post(Cmd::kit_store);

    // Drain the ring. The protocol wants an empty ring before a save, and nothing else will
    // empty it: Enaga removes the audio callback BEFORE it calls stop() (its apps_unload), so
    // the spin on the audio side this used to be ran out its 100 ms and saved without the
    // `kit_store` above -- the autosave's kit lost every knob turned since the last save. With
    // the audio side gone the main context applies the commands itself (Engine says why that is
    // safe), the backlog first.
    for (int i = 0; i < 64 && !flush_backlog(); i++) engine_->drain_commands_for_shutdown();
    engine_->drain_commands_for_shutdown();

    autosave_ = true;
    begin_job(Job::save);
    // Straight through rather than a slice per pass: there is no next pass.
    while (job_ == Job::save) step_save();
}

}  // namespace strata
