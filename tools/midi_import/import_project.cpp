// A STRATA project from als2strata.py's project.inc: the files, read back, and renders through the
// real Engine (host build) with the project's samples loaded, as the unit would play them.
//
//   import_project OUTDIR [--no-render] [--stems] [--from DIR]
//
// writes OUTDIR/card/ENAGA/DATA/STRATA/PROJECTS/<kName>/*.BIN, OUTDIR/audio/<kName>_ARRANGEMENT.wav
// (the chain, start to end) and with --stems one solo render of the chain per track,
// OUTDIR/audio/STEM_T<n>_<NAME>.wav. Built by build_import.sh with -include of the generated
// project.inc's folder on the include path; not part of the device or test build.
//
// OUTDIR/tweak.txt, when there is one, holds mixer and kit settings applied on top of the import
// (tools/showcases/showcase_tweak.inc has the syntax): the master's CLP, MNO and DRUMS, WID,
// SLAP, faders. The STRATA_TWEAK environment variable is applied after it, to try changes.
// --from DIR renders the project saved in DIR (an older copy of the same song) in place of the
// import, with the import's samples, and writes no files but audio.
//
// A project.inc may also set up the performance (a live set's): defining STRATA_IMPORT_PERFORM
// and `import_perform(Project &, SceneSet &, MacroSet &)` there sets scenes, macros, mute
// states, chain sections and set settings after the tweaks, and STRATA_IMPORT_CHAIN_OFF saves
// the project with the chain off while the render still plays it.
//
// Song kits (the KIT field of a chain section, docs/MANUAL.md "A kit per section"): defining
// STRATA_IMPORT_SONG_KITS and `uint8_t import_song_kits(const Kit &kit, Kit (&kits)[kSongKits])`
// there fills them, each starting as a copy of the project's kit after the tweaks and
// import_perform; bit n of the result writes kits[n] as KIT_<n+1>.BIN beside KIT.BIN. The render
// hands them to the engine as the unit's Storage does: read ahead for the next entry that names
// one, landing on its first step. A song kit must name the same samples as the project's kit
// (the render loads samples once, at the start).
//
// A hits or blocks track comes as zones (STRATA_IMPORT_ZONES and kImportZones: one file a zone,
// its MODE and CHK) unless als2strata.py ran with --merged, which gives one WAV of equal slices.
// The render loads a zone track as the unit's loader does: the files one after another in the
// track's range, mono ones widened when any is stereo, the layout in Engine::zones_for_load.
#include "showcase_head.inc"
#include "showcase_tweak.inc"
#include "imported.inc"
#include "project.inc"
#include "zones.hpp"

namespace {

constexpr int kStemSlot = 0;
const char *const kTrackNames[kTracks] = {
    kImportTracks[0].name, kImportTracks[1].name, kImportTracks[2].name, kImportTracks[3].name,
    kImportTracks[4].name, kImportTracks[5].name, kImportTracks[6].name, kImportTracks[7].name,
};

#define CHECK(cond, what) do { if (!(cond)) { std::fprintf(stderr, "CHECK FAILED: %s\n", what); std::exit(1); } } while (0)

// SLC's knob for n equal slices: dsp/sample.cpp reads 1 + round(knob / 127 * 15).
uint8_t slice_knob(int n) { return uint8_t((n - 1) * 127 / 15 + ((n - 1) * 127 % 15 ? 1 : 0)); }

void kit(Kit &kit) {
    clear_kit(kit);
    for (int t = 0; t < kTracks; t++) {
        const ImportTrack &it = kImportTracks[t];
        KitTrack &k = kit.tracks[t];
        k.machine = uint8_t(it.machine);
        if (it.preset) {
            preset(k, MachineId(it.machine), it.preset);
        } else {
            machine_defaults_apply(k.machine, k.params);
        }
        if (it.machine == int(MachineId::sample)) {
            // The whole sample, cut into the importer's equal slices; no attack, held to the
            // slice's end (DEC 127), forward one-shot, full level.
            const uint8_t src[4] = {64, 0, 127, slice_knob(it.slices > 0 ? it.slices : 1)};
            const uint8_t amp[4] = {0, 127, 0, 127};
            for (int i = 0; i < 4; i++) { k.params[kSrc0 + i] = src[i]; k.params[kAmp0 + i] = amp[i]; }
            k.slice_mode = kSliceEqual;
            if (it.card) std::snprintf(k.sample, sizeof k.sample, "%s", it.card);
        }
        float level = it.level;
        if (level > 1.5f) level = 1.5f;     // the MIXER's ceiling
        k.level = level;
        k.params[kPan] = uint8_t(it.pan);
        k.params[kSna] = uint8_t(it.sna);
        k.params[kSnb] = uint8_t(it.snb);
        k.duck = uint8_t(it.duck);
    }
    for (const ImportParam &p : kImportParams)
        if (p.track >= 0) kit.tracks[p.track].params[p.slot] = uint8_t(p.value);
#ifdef STRATA_IMPORT_ZONES
    // The zones replace the one file: the list, in the importer's order (its notes), each with
    // its MODE and CHK. SLC does nothing on a zone track; it is left at one slice.
    for (int t = 0; t < kTracks; t++) {
        KitTrack &k = kit.tracks[t];
        bool first = true;
        for (const ImportZone &z : kImportZones) {
            if (z.track != t) continue;
            if (first) {
                zones_clear(k);
                k.sample[0] = '\0';
                k.params[kSrc3] = 0;
                first = false;
            }
            const int i = zone_add(k, z.card);
            CHECK(i >= 0, "zone_add");
            CHECK(zone_set_field(k, i, ZoneField::mode, uint32_t(z.mode)) &&
                  zone_set_field(k, i, ZoneField::choke, uint32_t(z.choke)), "zone fields");
        }
    }
#endif
    kit.duck.source = 0;
    kit.duck.attack_ms = 2;
    kit.duck.hold = 4;
    kit.duck.release = 40;
}

void build(Project &project, SceneSet &scenes, MacroSet &macros) {
    project_init(project);
    perform_init(scenes, macros);
    kit(project.kit);
    ProjectSettings &s = project.settings;
    s.tempo_centi_bpm = kTempoCenti;
    s.root = uint8_t(48 + kRoot);
    s.scale = uint8_t(kScale);
    for (int i = 0; i < kPatterns; i++) {
        Pattern &p = project.patterns[i / kPatternsPerBank][i % kPatternsPerBank];
        begin(p, 0x1A500u + uint32_t(i), kRoot, kScale, kSwing);
        place_all(p, kPatternFrom[i]);
    }
    for (int i = 0; i < kChainEntries; i++) project.chain[i] = ChainEntry{};
    for (int i = 0; i < kChainLength; i++) {
        const int pat = kImportChain[i].pattern;
        project.chain[i] = ChainEntry{uint8_t(pat / kPatternsPerBank), uint8_t(pat % kPatternsPerBank),
                                      uint8_t(kImportChain[i].repeats), 0};
    }
    project.settings.chain_length = uint8_t(kChainLength);
    project.settings.chain_enabled = true;
    project.settings.chain_song = false;
    project.bank = 0;
    project.slot = 0;
}

static uint8_t g_buf[kBankMaxBytes + 65536];
static Project g_project, g_check;
// The project's song kits (STRATA_IMPORT_SONG_KITS), bit n of g_song_kit_mask for kits[n].
static Kit g_song_kits[kSongKits];
static uint8_t g_song_kit_mask = 0;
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
}

void write_and_verify(const char *dir) {
    mkdirs(dir);
    uint32_t n = 0;
    CHECK(project_write(g_project, g_buf, sizeof g_buf, &n) == SerializeResult::ok, "project_write");
    save(dir, "PROJECT.BIN", n);
    project_init(g_check);
    CHECK(project_read(g_check, g_buf, n) == SerializeResult::ok, "project_read");
    CHECK(g_check.settings.chain_length == g_project.settings.chain_length, "chain");
    for (int i = 0; i < kChainLength; i++)
        CHECK(std::memcmp(&g_check.chain[i], &g_project.chain[i], sizeof(ChainEntry)) == 0 &&
              std::memcmp(&g_check.chain_extra[i], &g_project.chain_extra[i], sizeof(SectionExtra)) == 0,
              "chain entry");
    CHECK(g_check.settings.chain_enabled == g_project.settings.chain_enabled &&
          std::memcmp(g_check.settings.mute_states, g_project.settings.mute_states,
                      sizeof g_project.settings.mute_states) == 0 &&
          g_check.settings.tempo_guard == g_project.settings.tempo_guard &&
          g_check.settings.keys_scale == g_project.settings.keys_scale, "set settings");
    CHECK(kit_write(g_project.kit, g_buf, sizeof g_buf, &n) == SerializeResult::ok, "kit_write");
    save(dir, "KIT.BIN", n);
    CHECK(kit_read(g_check.kit, g_buf, n) == SerializeResult::ok, "kit_read");
    for (int t = 0; t < kTracks; t++) {
        CHECK(g_check.kit.tracks[t].machine == g_project.kit.tracks[t].machine, "machine");
        CHECK(std::memcmp(g_check.kit.tracks[t].params, g_project.kit.tracks[t].params, kKitParams) == 0, "params");
        CHECK(std::strcmp(g_check.kit.tracks[t].sample, g_project.kit.tracks[t].sample) == 0, "sample path");
        const KitTrack &a = g_project.kit.tracks[t], &c = g_check.kit.tracks[t];
        CHECK(a.zone_count == c.zone_count, "zone count");
        for (int z = 0; z < a.zone_count; z++)
            CHECK(std::strcmp(a.zones[z].path, c.zones[z].path) == 0 && a.zones[z].mode == c.zones[z].mode &&
                  a.zones[z].choke == c.zones[z].choke, "zone");
    }
    CHECK(perform_write(g_scenes, g_macros, g_buf, sizeof g_buf, &n) == SerializeResult::ok, "perform_write");
    save(dir, "PERFORM.BIN", n);
    CHECK(perform_read(g_scenes_check, g_macros_check, g_buf, n) == SerializeResult::ok, "perform_read");
    for (int m = 0; m < kMacros; m++)
        for (int i = 0; i < kMacroTargets; i++) {
            const MacroTarget &x = g_macros.macros[m].targets[i], &y = g_macros_check.macros[m].targets[i];
            CHECK(x.enabled == y.enabled && x.track == y.track && x.param == y.param && x.high == y.high,
                  "macro");
        }
    for (int s = 0; s < kScenes; s++)
        for (int t = 0; t < kTracks; t++)
            for (int k = 0; k < kKitParams; k++)
                CHECK(scene_has(g_scenes.scenes[s], t, k) == scene_has(g_scenes_check.scenes[s], t, k) &&
                      (!scene_has(g_scenes.scenes[s], t, k) ||
                       g_scenes.scenes[s].values[t][k] == g_scenes_check.scenes[s].values[t][k]), "scene");
    for (int i = 0; i < int(kSongKits); i++) {
        if (!(g_song_kit_mask & (1u << i))) continue;
        char leaf[16];
        std::snprintf(leaf, sizeof leaf, "KIT_%d.BIN", i + 1);
        CHECK(kit_write(g_song_kits[i], g_buf, sizeof g_buf, &n) == SerializeResult::ok, "song kit_write");
        save(dir, leaf, n);
        CHECK(kit_read(g_check.kit, g_buf, n) == SerializeResult::ok, "song kit_read");
        for (int t = 0; t < kTracks; t++)
            CHECK(g_check.kit.tracks[t].machine == g_song_kits[i].tracks[t].machine &&
                  std::memcmp(g_check.kit.tracks[t].params, g_song_kits[i].tracks[t].params, kKitParams) == 0,
                  "song kit");
    }
    for (int b = 0; b < kBanks; b++) {
        char leaf[16];
        CHECK(bank_file_name(b, leaf, sizeof leaf), "bank name");
        CHECK(bank_write(g_project, b, g_buf, sizeof g_buf, &n) == SerializeResult::ok, "bank_write");
        save(dir, leaf, n);
        int refused = -1;
        CHECK(bank_read(g_check, b, g_buf, n, &refused) == SerializeResult::ok && refused == 0, "bank_read");
    }
    for (int i = 0; i < kPatterns; i++) {
        const Pattern &a = g_project.patterns[i / kPatternsPerBank][i % kPatternsPerBank];
        const Pattern &c = g_check.patterns[i / kPatternsPerBank][i % kPatternsPerBank];
        for (int t = 0; t < kTracks; t++)
            for (int s = 0; s < kStepsPerTrack; s++) {
                const Step &x = a.tracks[t].steps[s], &y = c.tracks[t].steps[s];
                CHECK(x.flags == y.flags && x.note == y.note && x.velocity == y.velocity &&
                      x.length == y.length && x.chord == y.chord && x.micro == y.micro, "step");
            }
    }
}

// --- rendering ---------------------------------------------------------------

Engine g_engine;
constexpr int kBlock = int(ENAGA_BLOCK_FRAMES);
constexpr float kRate = float(ENAGA_SAMPLE_RATE);
constexpr int kMaxFrames = 48000 * 1800;   // half an hour: a long song renders whole
static float g_block[2 * kBlock];
static int16_t g_pcm[2 * kMaxFrames];
constexpr uint32_t kRegionBytes = 64u << 20;
static int16_t g_region[kRegionBytes / 2];
uint32_t g_region_used = 0;

void post(Command c) { g_engine.commands().post(c); }
void post(Cmd cmd, uint8_t track = 0, uint8_t step = 0, uint8_t a = 0, uint8_t b = 0) {
    Command c; c.cmd = cmd; c.track = track; c.step = step; c.a = a; c.b = b; post(c);
}
void run_blocks(int n) { for (int i = 0; i < n; i++) g_engine.process(nullptr, g_block, uint32_t(kBlock)); }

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

uint32_t rd32(const uint8_t *p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

// The importer's WAVs are 16-bit PCM at 48 kHz, mono or stereo. Opens one at its data chunk.
FILE *open_wav(const char *path, int *channels, uint32_t *bytes) {
    FILE *f = std::fopen(path, "rb");
    if (!f) { std::fprintf(stderr, "cannot read %s\n", path); std::exit(1); }
    uint8_t head[12];
    CHECK(std::fread(head, 1, 12, f) == 12 && std::memcmp(head, "RIFF", 4) == 0, "RIFF");
    *channels = 0;
    *bytes = 0;
    for (;;) {
        uint8_t ch[8];
        if (std::fread(ch, 1, 8, f) != 8) break;
        const uint32_t size = rd32(ch + 4);
        if (std::memcmp(ch, "fmt ", 4) == 0) {
            uint8_t fmt[16];
            CHECK(size >= 16 && std::fread(fmt, 1, 16, f) == 16, "fmt");
            *channels = fmt[2];
            CHECK(fmt[0] == 1 && (fmt[14] | fmt[15] << 8) == 16 && rd32(fmt + 4) == 48000, "16-bit 48 kHz PCM");
            std::fseek(f, long(size - 16 + (size & 1)), SEEK_CUR);
        } else if (std::memcmp(ch, "data", 4) == 0) {
            *bytes = size;
            break;
        } else {
            std::fseek(f, long(size + (size & 1)), SEEK_CUR);
        }
    }
    CHECK(*channels == 1 || *channels == 2, "channels");
    return f;
}

void post_sample(int track, uint32_t offset, uint32_t frames, int channels) {
    Command c;
    c.cmd = Cmd::set_sample;
    c.track = uint8_t(track);
    c.a = uint8_t(channels);
    c.u = offset;
    c.c = uint8_t(frames & 0xFF);
    c.d = uint8_t((frames >> 8) & 0xFF);
    c.e = uint8_t(frames >> 16);
    post(c);
    run_blocks(4);
}

// Copied into the sample region and handed to the track as the loader would.
void load_sample(int track, const char *path) {
    int channels = 0;
    uint32_t bytes = 0;
    FILE *f = open_wav(path, &channels, &bytes);
    CHECK(g_region_used + bytes <= kRegionBytes, "64 MiB of samples");
    const uint32_t offset = g_region_used;
    CHECK(std::fread(reinterpret_cast<uint8_t *>(g_region) + offset, 1, bytes, f) == bytes, "data");
    std::fclose(f);
    g_region_used += (bytes + 3u) & ~3u;
    const uint32_t frames = bytes / uint32_t(2 * channels);
    g_engine.zones_for_load(track).count = 0;
    post_sample(track, offset, frames, channels);
    std::printf("T%d %-8s %s, %u frames x %d\n", track + 1, kTrackNames[track], path, frames, channels);
}

#ifdef STRATA_IMPORT_ZONES
// A zone track: its files one after another in one range, all stereo when any is (a mono file
// widened, L = R), the layout and each zone's sound in the engine's inbox, then one set_sample:
// what app/storage.cpp's zone load hands over.
void load_zones(int track) {
    const KitTrack &k = g_engine.project_for_load().kit.tracks[track];
    int channels = 1;
    for (const ImportZone &z : kImportZones) {
        if (z.track != track) continue;
        int ch = 0;
        uint32_t bytes = 0;
        std::fclose(open_wav(z.wav, &ch, &bytes));
        if (ch == 2) channels = 2;
    }
    ZoneLayout &layout = g_engine.zones_for_load(track);
    layout = ZoneLayout{};
    const uint32_t offset = g_region_used;
    uint32_t total = 0;
    int n = 0;
    for (const ImportZone &z : kImportZones) {
        if (z.track != track) continue;
        int ch = 0;
        uint32_t bytes = 0;
        FILE *f = open_wav(z.wav, &ch, &bytes);
        const uint32_t frames = bytes / uint32_t(2 * ch);
        CHECK(offset + (total + frames) * uint32_t(2 * channels) <= kRegionBytes, "64 MiB of samples");
        int16_t *dst = g_region + offset / 2 + total * uint32_t(channels);
        CHECK(std::fread(dst, 1, bytes, f) == bytes, "data");
        std::fclose(f);
        if (ch == 1 && channels == 2)
            for (uint32_t i = frames; i-- > 0;) dst[2 * i] = dst[2 * i + 1] = dst[i];
        CHECK(n < kZonesMax && std::strcmp(k.zones[n].path, z.card) == 0, "zone order");
        layout.base[n] = total;
        layout.frames[n] = frames;
        layout.sound[n] = zone_sound(k.zones[n]);
        total += frames;
        n++;
    }
    layout.count = uint8_t(n);
    g_engine.slices_for_load(track) = SlicePoints{};
    g_region_used += (total * uint32_t(2 * channels) + 3u) & ~3u;
    post_sample(track, offset, total, channels);
    std::printf("T%d %-8s %d zones, %u frames x %d\n", track + 1, kTrackNames[track], n, total, channels);
}
#endif

void load_into_engine() {
    post(Cmd::stop, 0, 0, 1);
    run_blocks(3000);
    Project &p = g_engine.project_for_load();
    std::memcpy(&p, &g_project, sizeof p);
    g_engine.scenes_for_load() = g_scenes;
    g_engine.macros_for_load() = g_macros;
    g_engine.performance_changed();
    post(Cmd::project_loaded);
    run_blocks(20);
    for (int t = 0; t < kTracks; t++) {
        if (kImportTracks[t].wav) load_sample(t, kImportTracks[t].wav);
#ifdef STRATA_IMPORT_ZONES
        else if (g_project.kit.tracks[t].zone_count > 0) load_zones(t);
#endif
    }
}

// A section's KIT, as app/storage.cpp's service_section_kits hands it over: the next entry's
// song kit into the engine's inbox ahead of its boundary, or the playing entry's at once when it
// started without its kit (the chain's first entry). Called once a block.
struct SongKitService {
    bool busy = false;
    uint8_t hand = 0;
    uint8_t missed_seen = 0;
    int lands = 0, lates = 0;

    void reset() {
        busy = false;
        missed_seen = g_engine.status().section_kit_missed.load(std::memory_order_acquire);
    }
    void service() {
        if (g_song_kit_mask == 0) return;
        const Status &status = g_engine.status();
        if (busy) {
            if (status.section_kit_done.load(std::memory_order_acquire) != hand) return;
            busy = false;
            const uint8_t landed = status.section_kit_landed.load(std::memory_order_relaxed);
            if (landed != 0) lands++;
            if (landed == 2) lates++;
        }
        const ChainPlayer &player = g_engine.chain();
        const uint8_t missed = status.section_kit_missed.load(std::memory_order_acquire);
        const bool was_missed = missed != missed_seen;
        missed_seen = missed;
        if (!player.active) return;
        const Project &project = g_engine.project();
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
        CHECK(g_song_kit_mask & (1u << (slot - 1)), "a section names a song kit the project has not");
        g_engine.section_kit_inbox() = g_song_kits[slot - 1];
        hand++;
        busy = true;
        Command c;
        c.cmd = Cmd::section_kit;
        c.a = uint8_t(entry);
        c.b = slot;
        c.c = hand;
        c.d = late ? 1 : 0;
        post(c);
    }
};
SongKitService g_kits;

struct Stats { double peak, rms; };

Stats play_chain(int bars, int *frames_out, int solo) {
    FakeHost &host = FakeHost::the();
    Project &p = g_engine.project_for_load();
    p.bank = 0;
    p.slot = 0;
    post(Cmd::project_loaded);
    for (int t = 0; t < kTracks; t++) post(Cmd::set_mute, uint8_t(t), 0, uint8_t(solo >= 0 && t != solo));
    run_blocks(20);
    g_kits.reset();
    const float bpm = float(kTempoCenti) / 100.0f;
    host.set_tempo(bpm);
    host.set_running(true);
    const double fpt = double(kRate) * 60.0 / (double(bpm) * 96.0);
    const uint32_t ticks = uint32_t(bars) * 384u;
    const int frames = int(double(ticks) * fpt) + int(kRate * 60.0f / bpm * 4.0f);
    int done = 0;
    uint32_t next_tick = 0;
    double peak = 0, sum = 0;
    while (done + kBlock <= frames && done + kBlock <= kMaxFrames) {
        while (next_tick < ticks) {
            const double at = double(next_tick) * fpt;
            if (at >= double(done + kBlock)) break;
            host.deliver_tick(next_tick, uint32_t(at - double(done)));
            next_tick++;
        }
        for (float &x : g_block) x = 0.0f;
        g_engine.process(nullptr, g_block, uint32_t(kBlock));
        for (int i = 0; i < 4 && g_engine.step_waves(); i++) {}
        g_kits.service();
        for (int i = 0; i < 2 * kBlock; i++) {
            const float x = g_block[i];
            peak = std::fmax(peak, std::fabs(double(x)));
            sum += double(x) * double(x);
            const float c = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
            g_pcm[2 * done + i] = int16_t(std::lround(c * 32767.0f));
        }
        done += kBlock;
    }
    host.set_running(false);
    post(Cmd::stop, 0, 0, 1);
    run_blocks(3000);
    // The stop let go of a kit held ahead; the project's own kit back for the next pass, as a
    // fresh load would play it.
    g_kits.service();
    g_engine.project_for_load().kit = g_project.kit;
    post(Cmd::kit_recall, 0, 0, 0);
    run_blocks(4);
    *frames_out = done;
    return {peak, std::sqrt(sum / double(2 * (done ? done : 1)))};
}

double db(double x) { return x > 0 ? 20.0 * std::log10(x) : -999.0; }

uint32_t load_file(const char *dir, const char *leaf) {
    char path[512];
    std::snprintf(path, sizeof path, "%s/%s", dir, leaf);
    FILE *f = std::fopen(path, "rb");
    if (!f) { std::fprintf(stderr, "cannot read %s\n", path); std::exit(1); }
    const size_t n = std::fread(g_buf, 1, sizeof g_buf - 1, f);
    std::fclose(f);
    return uint32_t(n);
}

void read_project(const char *dir) {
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

// OUTDIR/tweak.txt, if it is there.
void tweak_from_file(const char *out) {
    char path[512];
    std::snprintf(path, sizeof path, "%s/tweak.txt", out);
    FILE *f = std::fopen(path, "rb");
    if (!f) return;
    static char text[8192];
    const size_t n = std::fread(text, 1, sizeof text - 1, f);
    std::fclose(f);
    text[n] = '\0';
    tweak_apply(g_project, text);
    std::printf("tweak.txt applied\n");
}

}  // namespace

int main(int argc, char **argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s OUTDIR [--no-render] [--stems] [--from DIR]\n", argv[0]);
        return 2;
    }
    const char *out = argv[1];
    const char *from = nullptr;
    bool render = true, stems = false;
    for (int i = 2; i < argc; i++) {
        if (std::strcmp(argv[i], "--no-render") == 0) render = false;
        else if (std::strcmp(argv[i], "--stems") == 0) stems = true;
        else if (std::strcmp(argv[i], "--from") == 0 && i + 1 < argc) from = argv[++i];
    }
    build(g_project, g_scenes, g_macros);
    if (from != nullptr) {
        read_project(from);
        std::printf("%s: read from %s\n", kName, from);
    } else {
        tweak_from_file(out);
    }
    tweak_from_env(g_project);
#ifdef STRATA_IMPORT_PERFORM
    // project.inc's own performance setup (a live set's): scenes, macros, mute states, chain
    // sections and set settings such as TEMPO GUARD, applied after the tweaks.
    if (from == nullptr) import_perform(g_project, g_scenes, g_macros);
#endif
#ifdef STRATA_IMPORT_SONG_KITS
    if (from == nullptr) {
        for (Kit &k : g_song_kits) k = g_project.kit;
        g_song_kit_mask = import_song_kits(g_project.kit, g_song_kits);
        for (int i = 0; i < int(kSongKits); i++) {
            if (!(g_song_kit_mask & (1u << i))) continue;
            for (int t = 0; t < kTracks; t++) {
                const KitTrack &a = g_song_kits[i].tracks[t], &b = g_project.kit.tracks[t];
                CHECK(std::strcmp(a.sample, b.sample) == 0 && a.zone_count == b.zone_count,
                      "a song kit names other samples than the project's kit");
                kit_mix_to_params(g_song_kits[i].tracks[t]);
            }
        }
    }
#endif
    // The fields (fader-side WID, duck ...) are what the import and the tweaks set; the MIX page's
    // parameter bytes mirror them, as a load would make them.
    for (int t = 0; t < kTracks; t++) kit_mix_to_params(g_project.kit.tracks[t]);
    if (from == nullptr) {
        char dir[512];
        std::snprintf(dir, sizeof dir, "%s/card/ENAGA/DATA/STRATA/PROJECTS/%s", out, kName);
#ifdef STRATA_IMPORT_CHAIN_OFF
        // A set played by hand: the files open with the chain off (CHAIN ON plays it), while
        // the render below still plays the chain.
        g_project.settings.chain_enabled = false;
        write_and_verify(dir);
        g_project.settings.chain_enabled = true;
#else
        write_and_verify(dir);
#endif
        std::printf("%s: %d patterns, chain of %d, %d bars; files verified\n", kName, kPatterns, kChainLength,
                    kArrangementBars);
    }
    if (!render) return 0;

    FakeHost::the().reset();
    if (!g_engine.init(kRate)) { std::fprintf(stderr, "engine init failed\n"); return 1; }
    g_engine.set_sample_region(g_region, kRegionBytes);
    char path[512];
    std::snprintf(path, sizeof path, "%s/audio", out);
    mkdirs(path);
    load_into_engine();
    int frames = 0;
    Stats s = play_chain(kArrangementBars, &frames, -1);
    std::snprintf(path, sizeof path, "%s/audio/%s_ARRANGEMENT.wav", out, kName);
    write_wav(path, frames);
    std::printf("ARRANGEMENT %.1f s peak %6.1f dBFS rms %6.1f dBFS\n", frames / 48000.0, db(s.peak), db(s.rms));
    if (g_song_kit_mask != 0) std::printf("song kits: %d landed, %d late\n", g_kits.lands, g_kits.lates);
    if (stems) {
        for (int t = 0; t < kTracks; t++) {
            s = play_chain(kArrangementBars, &frames, t);
            std::snprintf(path, sizeof path, "%s/audio/STEM_T%d_%s.wav", out, t + 1, kTrackNames[t]);
            write_wav(path, frames);
            std::printf("T%d %-8s peak %6.1f dBFS rms %6.1f dBFS\n", t + 1, kTrackNames[t], db(s.peak), db(s.rms));
        }
    }
    return 0;
}
