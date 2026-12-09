// The three project files: PROJECT.BIN, KIT.BIN and BANK_A.BIN .. BANK_H.BIN.
//
// core/serialize.cpp owns the container -- magic, version, section table, CRC-32 over the
// payload -- and the Pattern round trip. This file builds three more containers out of the same
// primitives (`Writer`, `Reader`, `crc32` and the kHeader/kSection constants) instead of
// sharing a helper with serialize.cpp. That costs the fifty lines of `write_container` and
// `find_sections` below; what it buys is that the pattern format and the project format can be
// read and changed without reading each other. The rules those two helpers enforce are
// serialize.cpp's, restated and -- this part matters -- checked in the same ORDER, so that all
// four file types give the same reason for the same damage.
//
// ## The bytes
//
// PROJECT.BIN, 393 bytes, six sections (the third, the mixer's, the fourth, the live state's,
// the fifth, song mode's, and the sixth, MIDI OUT's, were added later and are OPTIONAL on read).
// Fixed size: nothing in it is variable length.
//
//     settings (id 1), 19 bytes
//         0   2  tempo, centi-BPM
//         2   1  root note
//         3   1  scale
//         4   1  REC MODE: 1 is ADD, anything else REPLACE. It was a project swing nothing
//                read, written as 50 by every build before 2026-11-26 -- so an older file is
//                REPLACE, and an older build reading this one ignores the byte as it always did
//         5   1  live-record quantize, 0..100
//         6   8  the 8 stored mute states, one bit per track
//        14   1  sample budget, MiB
//        15   1  chain entries in use
//        16   1  chain enabled, 0 or 1
//        17   1  the live pattern's bank
//        18   1  the live pattern's slot
//     chain (id 2), 192 bytes
//         64 entries of (bank, slot, repeats); repeats 0 means unused
//     mixer (id 3), the send and master bytes
//     live (id 4), 3 bytes
//         0   1  the live mutes, one bit per track
//         1   1  the scene in morph slot A
//         2   1  the scene in morph slot B
//     song (id 5), 65 bytes
//         0   1  SONG: 1 plays the chain once and stops, 0 loops it
//         1  64  each chain entry's mute recall: 0 none, 1-8 that stored mute state
//     midi (id 6), 8 bytes: each track's MIDI OUT channel, 0 off or 1-16
//
// KIT.BIN, twelve sections: the tracks (1,076 bytes alone), then the optional LFO, arp, SLC AUTO,
// ASR, duck, OSC, filter-layout, LFO TRIG, mod-slot, choke and arp-setting sections, each of
// which an older file may lack.
//
//     tracks (id 1), 8 x 131 bytes
//         0  16  the 16 parameters, 0..127
//        16   1  machine
//        17   2  mixer fader, thousandths of unity
//        19 112  sample path, NUL-terminated
//     lfo (id 2), 8 x 4 bytes: parameters 16-19
//     arp (id 3), 8 x 4 bytes: the arp's parameters
//     slices (id 4), 8 x 1 byte: KitTrack::slice_mode, 0 equal, 1 AUTO
//     asr (id 5), 8 x 4 bytes: the ASR page's parameters
//     duck (id 6), 12 bytes
//         0   8  each track's duck depth, 0-100 percent
//         8   1  the source track, 0-7
//         9   1  attack, ms
//        10   1  hold, x 5 ms
//        11   1  release, x 5 ms
//     osc (id 7), 8 x 4 bytes: the OSC page's parameters (absent: kKitOscLegacy)
//     filter (id 8), 1 byte: kKitFilterLayout (absent: the VA and WAVE tracks are mapped, D8)
//     lfo trig (id 9), 8 x 1 byte: KitTrack::lfo_trig, 0 FREE, 1 RETRIG, 2 ONE-SHOT
//     mod (id 10), 8 x 2 x 3 bytes: each track's two slots (core/modslot.hpp)
//         0   1  source, 0 OFF .. 5 RND
//         1   1  destination, a track parameter index
//         2   1  depth, -127..127 as a two's-complement byte
//     choke (id 11), 8 x 1 byte: KitTrack::choke, 0 none or a group 1-4
//     arp ext (id 12), 8 x 4 bytes: KitTrack::arp, VAR RHYTHM ACCENT RATCHET (core/arp.hpp)
//     lfo layout (id 13), chorus (id 14), width (id 15): see core/project.hpp
//     scn (id 16), 8 x 4 bytes: the SCN page's parameters, 40-43 (absent: kKitScnDefault)
//     slap (id 17), 8 x 4 bytes: KitTrack::slap, slap_time, slap_feedback, slap_tone (absent:
//         off, the defaults)
//     lfo slow (id 18), 8 x 1 byte: KitTrack::lfo_slow, 0-2 (absent: x1); then one byte, the
//         machine pages' generation: 1 (kKitDrumPagesPerc) PERC's NOIS page is real, 2
//         (kKitPagesFmWave) FM4's WAV too, 3 (kKitPagesFmAccent) FM4's ACC too, 4
//         (kKitPagesVaDrift) the VAs' DRF too, 5 (kKitPagesFmOp4) FM4's RT4 and DC4 too, 6
//         (kKitPagesGrainInt) GRAIN's INT too, 7 (kKitPagesKnockWide) KICK's KNK at twice the
//         reach, 8 (kKitPagesDrumAir) HAT's AIR and SNARE's BND. A
//         section that stops before it is a kit from before NOIS; a kit below a page's
//         generation opens with that page at 0
//     zones (id 19), only in a kit that has zones, variable length: the track count (8), the
//         record size (126), then per track a zone count 0-16 and its 126-byte records (path,
//         START, END, LVL, TUN, MODE, CHK, GAIN, FLAGS; core/project.hpp, kSectionKitZones).
//         Zone 1's path is also the track section's sample path. Absent: no zones
//     SLC MAN (id 20), only in a kit with a MAN track, variable length: the track count (8),
//         then per track a point count 0-15, the file's frames (u32) and the points (u32 each,
//         ascending; core/project.hpp, kSectionKitSliceMan). Section 4 says AUTO for a MAN track.
//         Absent: no MAN track
//
// BANK_x.BIN, one section holding 16 patterns, each one `pattern_write`'s own container back to
// back. The patterns are the section's bytes, so the bank's CRC covers them as well as its own
// table -- see "one damaged pattern" below for what that does and does not buy.
//
// ## Loading is value-tolerant but structure-strict
//
// docs/SPEC.md's rule, and the pattern serializer's. A tempo of 0, a sample budget of 255 or a
// chain entry naming bank 9 are forced into the range the rest of STRATA is allowed to assume;
// a bad magic, an unknown version, a bad CRC or a section table that does not add up is
// refused. A refused load leaves what this file owns at its defaults, never half read.
//
// Two of the clamps are worth saying out loud because they are the reason this is not just
// paranoia: a kit parameter reaches dsp/ as a table index or a x(1/127) scale, and a fader
// reaches the mixer as a gain. A 255 from a damaged card is an out-of-range read in dsp/ and an
// infinity is a blown output, so neither can be allowed out of this file.
//
// ## One damaged pattern costs one pattern
//
// `bank_read` finds each pattern's extent in that pattern's OWN container header and hands
// `pattern_read` exactly those bytes, so a pattern this build refuses -- a newer pattern
// version, a lock pool that is not compacted, a CRC that disagrees -- costs that slot and
// nothing else. The 15 others load and `refused` says 1.
//
// What that does NOT cover is a bank whose own CRC fails: the bank's CRC is over its whole
// payload, patterns included, as serialize.hpp's container says it must be, so a flipped bit
// anywhere in the file refuses all 16 slots. That is the honest answer for a file whose
// structure cannot be trusted, and it is also why the per-pattern CRCs still earn their keep
// only against pattern-level format damage rather than against card rot. Narrowing card rot to
// one slot would mean a bank CRC that covered the table alone -- a container that does not match
// the one serialize.hpp documents -- so it is a format decision for the owner of that file and
// not something to slip in here.
#include "project.hpp"

#include "clamp.hpp"
#include "generate.hpp"   // GenType: the saved GEN TYPE's domain
#include "loud.hpp"       // a master from before CLP's fixed ceiling, moved on load

namespace strata {
const char *machine_name(uint8_t id) {
    // Upper case and three characters, because that is what the device font draws and what every
    // other name in this project is (docs/ENAGA_API.md). Indexed by MachineId, so the order here
    // is the order on disk.
    static const char *const names[] = {"KCK", "SNR", "HAT", "PRC", "SMP", "GRN",
                                        "MNO", "PLY", "MID", "WMN", "WPL", "FM4"};
    static_assert(int(sizeof(names) / sizeof(names[0])) == int(MachineId::count),
                  "a machine with no name draws as the next machine's");
    return id < uint8_t(MachineId::count) ? names[id] : "---";
}

namespace {

// --- clamps ---------------------------------------------------------------

// docs/SPEC.md's figures, which core/samplepool.hpp states again as kSampleBudgetMaxMib. Stated
// here rather than included from there so that this module builds on its own; app/ is where the
// two are tied together, as it is for kKitParams.
//
// The minimum is 1 and not 0 because a budget of zero cannot hold a single sample, and a
// project that silently refuses every sample load is the least diagnosable failure there is.
// No UI offers 0, so a 0 in a file is a damaged byte.
// PROJECT.BIN settings byte 4: REC MODE ADD. Not 50, which every older build wrote there.
constexpr uint8_t kRecModeAddByte = 1;
constexpr uint8_t kBudgetMibMin = 1;
constexpr uint8_t kBudgetMibMax = 64;

// A kit parameter's domain (dsp/track.hpp: "Values are 0-127").
constexpr uint8_t kParamMax = 127;

// --- the mixer fader on disk ----------------------------------------------

// Thousandths of unity in a uint16_t, not the float's 32 bits. Same reasoning as project.hpp's
// "stored in MiB rather than bytes": a format that cannot express a NaN or an infinity cannot
// hand one to the mixer. A thousandth is 0.009 dB at unity, far below the UI's own step.
//
// The uint16_t has room to 65.535, so raising the fader's ceiling later moves this clamp and not
// the format.
constexpr uint16_t kLevelScale = 1000;
// The engine's ceiling (app/engine.cpp clamps `set_track_level` to 2.0; the mixer page reaches
// 1.5). This was 1.0, so a fader above unity came back at unity after a save and a reload.
constexpr uint16_t kLevelMilliMax = 2 * kLevelScale;
constexpr float kLevelMax = 2.0f;

uint16_t level_to_milli(float level) {
    // The value is read, not trusted, even on the way out: `level` comes from RAM, where an
    // uninitialised kit or a bad write could leave a NaN, and converting a NaN to an integer is
    // undefined. Comparison order is what catches it -- every comparison against a NaN is
    // false, so the `>= 0` test is the one that rejects it.
    if (!(level >= 0.0f)) return 0;
    if (level >= kLevelMax) return kLevelMilliMax;
    return uint16_t(level * float(kLevelScale) + 0.5f);
}

float level_from_milli(uint16_t milli) {
    // A division and not a multiply by 1/1000: the correctly rounded quotient gives back exactly
    // the float `level_to_milli` saw, where the reciprocal lands an ULP away. This runs on a
    // load, so CLAUDE.md's "no float division in hot loops" does not bite.
    const uint16_t clamped = milli > kLevelMilliMax ? kLevelMilliMax : milli;
    return float(clamped) / float(kLevelScale);
}

// --- sample paths ---------------------------------------------------------

void write_path(Writer &w, const char *path) {
    int length = 0;
    while (length < kSamplePathBytes && path[length] != '\0') length++;
    // A path filling all 112 bytes has no terminator to write, so the last character goes rather
    // than the terminator. app/ joins this to the project folder and hands it to enaga::files,
    // which reads until a NUL: a name one character short fails loudly, an unterminated one
    // reads whatever sits after it.
    if (length > kSamplePathBytes - 1) length = kSamplePathBytes - 1;
    for (int i = 0; i < length; i++) w.u8(uint8_t(path[i]));
    // Zeros, not the bytes past the terminator. A track that used to play
    // /SAMPLES/LONG NAME.WAV and now plays /SAMPLES/K.WAV would otherwise leave the tail of the
    // old name on the card, so the file would record the editing history rather than the kit.
    w.zeros(uint32_t(kSamplePathBytes - length));
}

void read_path(Reader &r, char *path) {
    bool ended = false;
    for (int i = 0; i < kSamplePathBytes; i++) {
        const uint8_t byte = r.u8();
        ended = ended || byte == 0;
        path[i] = ended ? '\0' : char(byte);
    }
    // 112 bytes with no terminator anywhere: the last character pays, because every reader of
    // `sample` stops at a NUL and there would otherwise be none.
    path[kSamplePathBytes - 1] = '\0';
}

// --- the container --------------------------------------------------------

struct Section {
    uint16_t id;
    uint32_t offset;   // from the start of the payload, so never inside the table
    uint32_t size;
};

// The 16-byte header and the section table, per serialize.hpp's layout. The CRC is left at zero
// for `finish_container` to patch once the sections are down and their bytes are known.
void write_container(Writer &w, uint16_t version, const Section *sections, uint32_t count,
                     uint32_t payload) {
    w.u8(kMagic0);
    w.u8(kMagic1);
    w.u8(kMagic2);
    w.u8(kMagic3);
    w.u16(version);
    w.u16(uint16_t(count));
    w.u32(payload);
    w.u32(0);
    for (uint32_t i = 0; i < count; i++) {
        w.u16(sections[i].id);
        w.u16(0);   // reserved
        w.u32(sections[i].offset);
        w.u32(sections[i].size);
    }
}

// Patches the CRC over the payload and reports the size. `total` is the whole file, which each
// caller has already checked it wrote -- including `bank_write`, whose patterns do not go
// through `w` at all.
SerializeResult finish_container(Writer &w, uint8_t *buffer, uint32_t total, uint32_t *written) {
    if (!w.ok()) return SerializeResult::buffer_too_small;
    w.patch_u32(kCrcOffset, crc32(buffer + kHeaderBytes, total - kHeaderBytes));
    if (!w.ok()) return SerializeResult::buffer_too_small;
    if (written != nullptr) *written = total;
    return SerializeResult::ok;
}

// Checks the header and finds each wanted section by id. `offset` and `length` are filled in the
// order of `wanted`, and every one of them has to be there -- except the last `optional`, which
// come back as offset 0 when the file does not carry them.
//
// That tolerance is what lets a file format GROW. A section the writer added later is optional
// on read, so a file written before it existed still loads with the reader's defaults; and
// because the table is a lookup by id, an older build reading a newer file simply does not ask
// for the section it has never heard of. Only a change to what an EXISTING byte means needs the
// version bumped. Sections ordered so the optional ones are last keeps that to one number.
//
// The checks are pattern_read's, in pattern_read's order: the declared payload against the
// buffer, then the CRC, then the version, then the table. The order is part of the contract --
// a file that is both truncated and from a newer build must give one answer, and the same answer
// whichever of the four file types it is.
//
// An offset of 0 is never valid, since every section starts past the table, which is what lets
// `offset[k] == 0` stand for "not found yet" without a second array.
SerializeResult find_sections(const uint8_t *buffer, uint32_t size, uint16_t version,
                              const uint16_t *wanted, uint32_t count, uint32_t *offset,
                              uint32_t *length, uint32_t optional = 0) {
    for (uint32_t k = 0; k < count; k++) {
        offset[k] = 0;
        length[k] = 0;
    }
    if (buffer == nullptr || size < kHeaderBytes) return SerializeResult::truncated;

    Reader r(buffer, size);
    const bool magic =
        r.u8() == kMagic0 && r.u8() == kMagic1 && r.u8() == kMagic2 && r.u8() == kMagic3;
    if (!magic) return SerializeResult::bad_magic;

    const uint16_t have = r.u16();
    const uint32_t sections = r.u16();
    const uint32_t payload = r.u32();
    const uint32_t want_crc = r.u32();
    if (!r.ok()) return SerializeResult::truncated;

    // The declared payload must be inside the buffer before the CRC may read it.
    if (payload > size - kHeaderBytes) return SerializeResult::truncated;
    if (crc32(buffer + kHeaderBytes, payload) != want_crc) return SerializeResult::bad_crc;
    if (have != version) return SerializeResult::bad_version;

    if (sections == 0 || sections > kMaxSections) return SerializeResult::malformed;
    const uint32_t table = sections * kSectionEntryBytes;
    if (table > payload) return SerializeResult::malformed;

    for (uint32_t i = 0; i < sections; i++) {
        if (!r.seek(kHeaderBytes + i * kSectionEntryBytes)) return SerializeResult::malformed;
        const uint16_t id = r.u16();
        r.skip(2);   // reserved
        const uint32_t at = r.u32();
        const uint32_t len = r.u32();
        if (!r.ok()) return SerializeResult::truncated;
        // Inside the payload and clear of the table. `len > payload - at` rather than
        // `at + len > payload`, which could wrap.
        if (at < table || at > payload || len > payload - at) {
            return SerializeResult::malformed;
        }
        for (uint32_t k = 0; k < count; k++) {
            if (id != wanted[k]) continue;
            if (offset[k] != 0) return SerializeResult::malformed;   // the same id twice
            offset[k] = at;
            length[k] = len;
        }
    }
    const uint32_t required = optional >= count ? 0 : count - optional;
    for (uint32_t k = 0; k < required; k++) {
        if (offset[k] == 0) return SerializeResult::malformed;
    }
    return SerializeResult::ok;
}

// --- PROJECT.BIN sizes ----------------------------------------------------

constexpr uint32_t kProjectSections = 10;
constexpr uint32_t kProjectSettingsBytes = 19;
constexpr uint32_t kProjectChainBytes = uint32_t(kChainEntries) * 3;
// The sends, the master bytes and the kill switches. The section GREW when the kill EQ came
// (three band bytes after the master's four, then the switches): a reader takes what it knows from
// the front, so an older build reads a newer file's first 14 bytes and ignores the rest, and this
// build reads an older file's 14 and defaults the EQ. No version bump, because no existing byte
// changed meaning (find_sections says why that is the rule).
//
// It grew again with the ambient modes (2026-11-22): their nine send bytes go AFTER the switches,
// not after the first ten send bytes, so that every byte an older build knows stays where it was.
// And with the chorus, send C (2026-11-27): its four bytes after the ambient modes', for the same
// reason. A section that stops before them is a file from before the chorus. And with the
// reverb's duck (RDK, 2026-11-28): one byte after the chorus's.
constexpr uint32_t kProjectMixerBytesV2 =
    uint32_t(kSendFieldsV1) + uint32_t(kMasterFieldsV2) + 1;
constexpr uint32_t kProjectMixerBytesV3 = kProjectMixerBytesV2 + uint32_t(kSendFieldsV2 - kSendFieldsV1);
constexpr uint32_t kProjectMixerBytesV4 = kProjectMixerBytesV2 + uint32_t(kSendFieldsV3 - kSendFieldsV1);
constexpr uint32_t kProjectMixerBytesV5 = kProjectMixerBytesV2 + uint32_t(kSendFieldsV4 - kSendFieldsV1);
// And PSH (2026-11-28): the master's eighth byte, after every send byte.
constexpr uint32_t kProjectMixerBytesV6 = kProjectMixerBytesV5 + uint32_t(kMasterFieldsV3 - kMasterFieldsV2);
// And the return's rumble stage (RDR RLP) then CLP and MNO (2026-11-29), after PSH.
constexpr uint32_t kProjectMixerBytesV7 = kProjectMixerBytesV6 + uint32_t(kSendFields - kSendFieldsV4) +
                                          uint32_t(kMasterFieldsV4 - kMasterFieldsV3);
// And the drum bus (DRV BOM GLU, 2026-11-29), then its OTT, the last.
constexpr uint32_t kProjectMixerBytesV8 = kProjectMixerBytesV7 + uint32_t(kMasterFieldsV5 - kMasterFieldsV4);
constexpr uint32_t kProjectMixerBytes = kProjectMixerBytesV8 + uint32_t(kMasterFields - kMasterFieldsV5);
constexpr uint32_t kProjectMixerBytesV1 = uint32_t(kSendFieldsV1) + uint32_t(kMasterFieldsV1);
constexpr uint32_t kProjectTableBytes = kProjectSections * kSectionEntryBytes;
constexpr uint32_t kProjectSettingsOffset = kProjectTableBytes;
constexpr uint32_t kProjectChainOffset = kProjectSettingsOffset + kProjectSettingsBytes;
constexpr uint32_t kProjectMixerOffset = kProjectChainOffset + kProjectChainBytes;
constexpr uint32_t kProjectLiveBytes = 3;          // live mutes, scene A, scene B
constexpr uint32_t kProjectLiveOffset = kProjectMixerOffset + kProjectMixerBytes;
// Song mode: the SONG switch, then each chain entry's mute recall.
constexpr uint32_t kProjectSongBytes = 1 + uint32_t(kChainEntries);
constexpr uint32_t kProjectSongOffset = kProjectLiveOffset + kProjectLiveBytes;
// The MIDI section: each track's MIDI OUT channel, then PROG CHG OUT (2026-11-28) on the end. A
// section that stops after the channels is a file from before it, which sent no program changes.
// Then TEMPO GUARD (2026-11-30); a section that stops before it is a file with the guard off.
constexpr uint32_t kProjectMidiBytesV1 = uint32_t(kTracks);   // MIDI OUT channel per track
constexpr uint32_t kProjectMidiBytesV2 = kProjectMidiBytesV1 + 1;
constexpr uint32_t kProjectMidiBytesV3 = kProjectMidiBytesV2 + 1;   // TEMPO GUARD
constexpr uint32_t kProjectMidiBytes = kProjectMidiBytesV3 + 1;     // KEYS LAYOUT
constexpr uint32_t kProjectMidiOffset = kProjectSongOffset + kProjectSongBytes;
// EVOLVE: each track's period, then mode, mutation and amount; then (2026-11-29) each track's
// GEN TYPE on the end, which a section from before it lacks: there every track offers its
// machine's type.
constexpr uint32_t kProjectEvolveBytesV1 = uint32_t(kTracks) + 3;
constexpr uint32_t kProjectEvolveBytes = kProjectEvolveBytesV1 + uint32_t(kTracks);
constexpr uint32_t kProjectEvolveOffset = kProjectMidiOffset + kProjectMidiBytes;
// Track Launch: each lane's source, then the pin mask.
constexpr uint32_t kProjectLaunchBytes = uint32_t(kTracks) + 1;
constexpr uint32_t kProjectLaunchOffset = kProjectEvolveOffset + kProjectEvolveBytes;
// The line input's strip, one byte a field.
constexpr uint32_t kProjectInputBytes = uint32_t(kInputFields);
constexpr uint32_t kProjectInputOffset = kProjectLaunchOffset + kProjectLaunchBytes;
// The song sections: a layout byte, then a record per chain entry, then (2026-11-30) each
// entry's KIT, a byte apiece. The KIT bytes went on the END so that every byte an older build
// reads stays where it was: that build checks for at least its own length and reads no further.
constexpr uint32_t kSectionRecordBytes = 8;
constexpr uint8_t kSectionLayout = 0;
constexpr uint32_t kProjectSectionsBytesV1 = 1 + uint32_t(kChainEntries) * kSectionRecordBytes;
constexpr uint32_t kProjectSectionsBytes = kProjectSectionsBytesV1 + uint32_t(kChainEntries);
constexpr uint32_t kProjectSectionsOffset = kProjectInputOffset + kProjectInputBytes;
constexpr uint32_t kProjectTotalBytes = kHeaderBytes + kProjectSectionsOffset + kProjectSectionsBytes;

// How many of `wanted` at the END of the list a reader may do without. Eight: the mixer, the
// live, the song, the MIDI, the EVOLVE, the launch, the input and the song-section sections, none
// of which existed when the format was first written, so a PROJECT.BIN from before them has two
// to nine sections and must still load (core/project.hpp).
constexpr uint32_t kProjectOptionalSections = 8;

static_assert(sizeof(ProjectSettings::mute_states) == 8,
              "the settings section is 19 bytes on the strength of 8 mute states");
static_assert(kProjectSettingsBytes == 2 + 4 + sizeof(ProjectSettings::mute_states) + 3 + 2,
              "the settings section and the fields written into it have diverged");
static_assert(kProjectMixerBytes == sizeof(ProjectSettings::sends) +
                                        sizeof(ProjectSettings::master) +
                                        sizeof(ProjectSettings::eq_kills),
              "the mixer section and the bytes written into it have diverged");

// --- KIT.BIN sizes --------------------------------------------------------

constexpr uint32_t kKitSections = 18;
// The second to eleventh, the LFO, the arp, SLC AUTO, the ASR page, the duck, the OSC page, the
// filter layout, LFO TRIG, the mod slots, the choke groups, the arp's settings, the LFO layout,
// the chorus sends, the widths, the SCN page, SLAP and LFO SLOW, are optional on read: see
// kSectionKitLfo.
constexpr uint32_t kKitOptionalSections = 17;
constexpr uint32_t kKitTrackBytes =
    uint32_t(kKitSoundParams) + 1 + 2 + uint32_t(kSamplePathBytes);
constexpr uint32_t kKitTracksBytes = kKitTrackBytes * uint32_t(kTracks);
constexpr uint32_t kKitLfoBytes = uint32_t(kKitLfoParams) * uint32_t(kTracks);
constexpr uint32_t kKitTableBytes = kKitSections * kSectionEntryBytes;
constexpr uint32_t kKitTracksOffset = kKitTableBytes;
constexpr uint32_t kKitLfoOffset = kKitTracksOffset + kKitTracksBytes;
constexpr uint32_t kKitArpBytes = uint32_t(kKitArpParams) * uint32_t(kTracks);
constexpr uint32_t kKitArpOffset = kKitLfoOffset + kKitLfoBytes;
constexpr uint32_t kKitSlicesBytes = uint32_t(kTracks);
constexpr uint32_t kKitSlicesOffset = kKitArpOffset + kKitArpBytes;
constexpr uint32_t kKitAsrBytes = uint32_t(kKitAsrParams) * uint32_t(kTracks);
constexpr uint32_t kKitAsrOffset = kKitSlicesOffset + kKitSlicesBytes;
constexpr uint32_t kKitDuckBytes = uint32_t(kTracks) + 4;
constexpr uint32_t kKitDuckOffset = kKitAsrOffset + kKitAsrBytes;
constexpr uint32_t kKitOscBytes = uint32_t(kKitOscParams) * uint32_t(kTracks);
constexpr uint32_t kKitOscOffset = kKitDuckOffset + kKitDuckBytes;
constexpr uint32_t kKitFilterBytes = 1;
constexpr uint32_t kKitFilterOffset = kKitOscOffset + kKitOscBytes;
constexpr uint32_t kKitLfoTrigBytes = uint32_t(kTracks);
constexpr uint32_t kKitLfoTrigOffset = kKitFilterOffset + kKitFilterBytes;
constexpr uint32_t kKitModSlotBytes = 3;
constexpr uint32_t kKitModBytes = kKitModSlotBytes * uint32_t(kModSlots) * uint32_t(kTracks);
constexpr uint32_t kKitModOffset = kKitLfoTrigOffset + kKitLfoTrigBytes;
constexpr uint32_t kKitChokeBytes = uint32_t(kTracks);
constexpr uint32_t kKitChokeOffset = kKitModOffset + kKitModBytes;
constexpr uint32_t kKitArpExtBytes = uint32_t(kArpExtFields) * uint32_t(kTracks);
constexpr uint32_t kKitArpExtOffset = kKitChokeOffset + kKitChokeBytes;
constexpr uint32_t kKitLfoLayoutBytes = 1;
constexpr uint32_t kKitLfoLayoutOffset = kKitArpExtOffset + kKitArpExtBytes;
constexpr uint32_t kKitChorusBytes = uint32_t(kTracks);
constexpr uint32_t kKitChorusOffset = kKitLfoLayoutOffset + kKitLfoLayoutBytes;
constexpr uint32_t kKitWidthBytes = uint32_t(kTracks);
constexpr uint32_t kKitWidthOffset = kKitChorusOffset + kKitChorusBytes;
constexpr uint32_t kKitScnBytes = uint32_t(kKitScnParams) * uint32_t(kTracks);
constexpr uint32_t kKitScnOffset = kKitWidthOffset + kKitWidthBytes;
constexpr uint32_t kKitSlapFields = 4;
constexpr uint32_t kKitSlapBytes = kKitSlapFields * uint32_t(kTracks);
constexpr uint32_t kKitSlapOffset = kKitScnOffset + kKitScnBytes;
constexpr uint32_t kKitLfoSlowBytes = uint32_t(kTracks);
// The section GREW by one byte when PERC took the ASR page's slots as NOIS (2026-11-30): the
// generation of the drum pages. A PERC track never read those bytes before, so a kit from
// before the page can hold anything there (a synth's envelope, left by a machine switch); a
// writer that knows NOIS says so here, and a reader zeroes the three on a kit that does not.
constexpr uint32_t kKitDrumPagesBytes = 1;
// The generations themselves are in core/project.hpp (kKitDrumPagesPerc to kKitPagesWritten),
// with kit_page_upgrade, which scenes, locks, macros and user sounds share.
constexpr uint32_t kKitLfoSlowWritten = kKitLfoSlowBytes + kKitDrumPagesBytes;
constexpr uint32_t kKitLfoSlowOffset = kKitSlapOffset + kKitSlapBytes;
constexpr uint32_t kKitTotalBytes = kHeaderBytes + kKitLfoSlowOffset + kKitLfoSlowWritten;
static_assert(kKitTotalBytes == kKitPlainBytes, "project.hpp states a zoneless KIT.BIN's size");
// The zones' section (kSectionKitZones) is the 19th, and only a kit with zones writes it, so the
// eighteen above are the whole file without zones. With them every offset moves on by the one
// extra table entry, and the section follows LFO SLOW's.
constexpr uint32_t kKitSectionsWithZones = kKitSections + 1;
constexpr uint32_t kKitSectionsWithMan = kKitSections + 2;     // zones and SLC MAN
constexpr uint32_t kKitZonesHeadBytes = 2;   // the track count, the record size
static_assert(kKitSoundParams == 16, "KIT.BIN's track section has carried 16 parameters since M4");

// --- BANK_x.BIN sizes -----------------------------------------------------

constexpr uint32_t kBankSections = 1;
constexpr uint32_t kBankTableBytes = kBankSections * kSectionEntryBytes;
constexpr uint32_t kBankPatternsOffset = kBankTableBytes;

// project.hpp's kBankMaxBytes allows exactly one section entry, which is this layout. If a bank
// ever grows a second section, that constant grows with it.
static_assert(kBankMaxBytes == kHeaderBytes + kBankTableBytes +
                                   uint32_t(kPatternsPerBank) * kPatternMaxBytes,
              "kBankMaxBytes and the bank's section table have diverged");

void kit_clear(Kit &kit) {
    // One track at a time: `kit = Kit{}` would be 18 KB of temporary (the zones are most of it),
    // and the same habit one struct up would be a megabyte (project.hpp).
    for (int t = 0; t < kTracks; t++) kit.tracks[t] = KitTrack{};
    kit.duck = KitDuck{};

    // And the eight machines docs/SPEC.md's default kit assigns, rather than eight of machine 0.
    //
    // This matters now that `KitTrack::machine` is honoured: a track hosts what its kit names, so
    // a kit of zeroes is eight KICKs and a new project would have no bass, no chord and no
    // sampler until the user switched seven tracks by hand. A NEW PROJECT SHOULD BE PLAYABLE.
    //
    // It is here rather than in app/ because it is a property of the file: a KIT.BIN written by
    // this build and read by the next one has to mean the same thing, and "what a blank kit
    // means" is as much part of the format as the field's domain is.
    static constexpr MachineId kDefaultMachines[kTracks] = {
        MachineId::kick,  MachineId::snare,   MachineId::hat,     MachineId::hat,
        MachineId::perc,  MachineId::va_mono, MachineId::va_poly, MachineId::sample,
    };
    for (int t = 0; t < kTracks; t++) {
        kit.tracks[t].machine = uint8_t(kDefaultMachines[t]);
        // A zero TON is the darkest low-pass, not "off" (D8): a blank synth track starts flat.
        if (machine_has_voice_filter(kit.tracks[t].machine)) kit.tracks[t].params[kSlotTone] = kToneFlat;
        // SCN as a kit from before it loads: no scan, but END and SPD where a turn of MOD is
        // heard at once.
        for (int p = 0; p < kKitScnParams; p++) kit.tracks[t].params[kKitScnFirst + p] = kKitScnDefault[p];
        kit_mix_to_params(kit.tracks[t]);
    }
}

}  // namespace

// --- initialising ---------------------------------------------------------

void project_init(Project &project) {
    // Field by field, and never `project = Project{}`: a Project is about 1.03 MiB and a stack
    // frame is capped at 16 KiB (CLAUDE.md).
    project.settings = ProjectSettings{};
    kit_clear(project.kit);
    for (int i = 0; i < kChainEntries; i++) project.chain[i] = ChainEntry{};
    for (int i = 0; i < kChainEntries; i++) project.chain_extra[i] = SectionExtra{};
    perf_lane_clear(project.perf_lane);
    for (int bank = 0; bank < kBanks; bank++) {
        for (int slot = 0; slot < kPatternsPerBank; slot++) {
            pattern_init(project.patterns[bank][slot]);
        }
        project.bank_dirty[bank] = false;
    }
    project.bank = 0;
    project.slot = 0;
}

// --- file names -----------------------------------------------------------

bool bank_file_name(int bank, char *out, int max) {
    const char letter = bank_letter(bank);
    if (letter == '?') return false;
    // There is no snprintf on this platform (CLAUDE.md) and the name has one variable
    // character, so it is assembled by hand. 11 bytes with the terminator.
    const char name[] = {'B', 'A', 'N', 'K', '_', letter, '.', 'B', 'I', 'N', '\0'};
    const int need = int(sizeof(name));
    if (out == nullptr || max < need) return false;
    for (int i = 0; i < need; i++) out[i] = name[i];
    return true;
}

// --- PROJECT.BIN ----------------------------------------------------------

uint32_t project_bytes() { return kProjectTotalBytes; }

uint32_t project_bytes(const Project &project) {
    const uint32_t lane = perf_lane_bytes(project.perf_lane);
    return kProjectTotalBytes + (lane == 0 ? 0u : kSectionEntryBytes + lane);
}

SerializeResult project_write(const Project &project, uint8_t *buffer, uint32_t capacity,
                              uint32_t *written) {
    if (written != nullptr) *written = 0;
    const uint32_t lane_size = perf_lane_bytes(project.perf_lane);
    const uint32_t total = project_bytes(project);
    // Checked before a byte is stored, so a buffer that is too small comes back untouched.
    if (buffer == nullptr || capacity < total) {
        return SerializeResult::buffer_too_small;
    }

    // The PERF lane's section only when it has a move: its table entry moves every offset on.
    const uint32_t count = kProjectSections + (lane_size == 0 ? 0u : 1u);
    const uint32_t shift = lane_size == 0 ? 0u : kSectionEntryBytes;
    Section sections[kProjectSections + 1] = {
        {kSectionProjectSettings, kProjectSettingsOffset, kProjectSettingsBytes},
        {kSectionProjectChain, kProjectChainOffset, kProjectChainBytes},
        {kSectionProjectMixer, kProjectMixerOffset, kProjectMixerBytes},
        {kSectionProjectLive, kProjectLiveOffset, kProjectLiveBytes},
        {kSectionProjectSong, kProjectSongOffset, kProjectSongBytes},
        {kSectionProjectMidi, kProjectMidiOffset, kProjectMidiBytes},
        {kSectionProjectEvolve, kProjectEvolveOffset, kProjectEvolveBytes},
        {kSectionProjectLaunch, kProjectLaunchOffset, kProjectLaunchBytes},
        {kSectionProjectInput, kProjectInputOffset, kProjectInputBytes},
        {kSectionProjectSections, kProjectSectionsOffset, kProjectSectionsBytes},
        {kSectionProjectLane, kProjectSectionsOffset + kProjectSectionsBytes, lane_size},
    };
    for (uint32_t i = 0; i < count; i++) sections[i].offset += shift;

    Writer w(buffer, capacity);
    write_container(w, kProjectVersion, sections, count, total - kHeaderBytes);

    // Values go down as they stand. Clamping belongs to the reader, which is the side that
    // cannot trust its bytes; a writer that clamped would make a save and a load disagree about
    // what the project currently is.
    const ProjectSettings &s = project.settings;
    w.u16(s.tempo_centi_bpm);
    w.u8(s.root);
    w.u8(s.scale);
    // REC MODE in the old swing's byte: 50 (a legal swing, what it always held) for REPLACE.
    w.u8(s.rec_add ? kRecModeAddByte : uint8_t(kSwingMin));
    w.u8(s.quantize);
    for (uint32_t i = 0; i < sizeof(s.mute_states); i++) w.u8(s.mute_states[i]);
    w.u8(s.sample_budget_mib);
    w.u8(s.chain_length);
    w.u8(s.chain_enabled ? 1 : 0);
    w.u8(project.bank);
    w.u8(project.slot);

    for (int i = 0; i < kChainEntries; i++) {
        w.u8(project.chain[i].bank);
        w.u8(project.chain[i].slot);
        w.u8(project.chain[i].repeats);
    }

    // The sends and the master, as the encoder bytes they are everywhere but inside the mixer.
    for (int i = 0; i < kSendFieldsV1; i++) w.u8(s.sends[i]);
    for (int i = 0; i < kMasterFieldsV2; i++) w.u8(s.master[i]);
    // The kill switches are a performance move and are NOT saved (Roland, 2026-11-22): a
    // project saved or autosaved with LOW killed came back with no bass. The byte stays, so the
    // layout an older build reads is unchanged; its top bit says the master is CLP's fixed
    // ceiling's (2026-12-09), which an older build skips with the rest of the byte.
    w.u8(kMixerClipCeilingBit);
    for (int i = kSendFieldsV1; i < kSendFieldsV4; i++) w.u8(s.sends[i]);
    for (int i = kMasterFieldsV2; i < kMasterFieldsV3; i++) w.u8(s.master[i]);
    for (int i = kSendFieldsV4; i < kSendFields; i++) w.u8(s.sends[i]);
    for (int i = kMasterFieldsV3; i < kMasterFields; i++) w.u8(s.master[i]);   // CLP MNO, then the drum bus

    w.u8(s.live_mutes);
    w.u8(s.scene_a);
    w.u8(s.scene_b);

    w.u8(s.chain_song ? 1 : 0);
    // A CAP entry keeps `mutes` at 0 (core/queue.cpp), so an older build reads `--` here and
    // leaves the mutes alone rather than reading a value it does not know. Written as 0 here
    // too, so a damaged pair in memory still says `--` to an older build.
    for (int i = 0; i < kChainEntries; i++) {
        w.u8(project.chain_extra[i].cap != 0 ? uint8_t(0) : project.chain[i].mutes);
    }
    for (int t = 0; t < kTracks; t++) w.u8(s.midi_out[t]);
    w.u8(s.program_out ? 1 : 0);
    w.u8(s.tempo_guard ? 1 : 0);
    w.u8(s.keys_scale ? 1 : 0);
    for (int t = 0; t < kTracks; t++) w.u8(s.evolve_period[t]);
    w.u8(s.evolve_mode);
    w.u8(s.evolve_kind);
    w.u8(s.evolve_amount);
    for (int t = 0; t < kTracks; t++) w.u8(s.gen_type[t]);
    for (int t = 0; t < kTracks; t++) w.u8(s.lane_source[t]);
    w.u8(s.lane_pinned);
    for (int i = 0; i < kInputFields; i++) w.u8(s.input[i]);

    w.u8(kSectionLayout);
    for (int i = 0; i < kChainEntries; i++) {
        const SectionExtra &e = project.chain_extra[i];
        w.u8(e.cap);
        w.u8(e.mask);
        w.u8(e.scene);
        w.u8(e.morph);
        w.u8(e.energy);
        w.u16(e.bpm);
        w.u8(e.transpose);   // TRN, in what was a reserved byte: older builds ignore it
    }
    for (int i = 0; i < kChainEntries; i++) w.u8(project.chain_extra[i].kit);

    if (lane_size != 0) {
        uint8_t lane[kPerfLaneMaxBytes];
        perf_lane_write(project.perf_lane, lane);
        for (uint32_t i = 0; i < lane_size; i++) w.u8(lane[i]);
    }

    if (!w.ok() || w.size() != total) return SerializeResult::buffer_too_small;
    return finish_container(w, buffer, total, written);
}

// Lower optimisation for THIS FUNCTION ONLY (first `-fno-unroll-loops`, now `-O1`), and it is a
// compiler bug rather than anything about the code.
//
// GCC 13.3.0 for tic6x-elf crashes compiling this function with `-O2 -funroll-loops`, which is
// what Enaga's build_app.py passes: an internal compiler error in the instruction scheduler,
// "in priority, at haifa-sched.cc:1597", reached through undo_replacements_for_backtrack. It is
// not the optimisation level and not the scheduler on its own -- `-O2`, `-O2
// -fno-schedule-insns` and `-O2 -fno-schedule-insns2` all compile this file -- it needs
// `-funroll-loops` as well. Nothing in `app/` or on the host ever sees it, because the host
// build does not unroll.
//
// The flags belong to build_app.py and CLAUDE.md forbids modifying third_party/enaga, so the
// narrowest place to turn it off is here. It is scoped to one function with push_options, and
// the cost is that the chain and track loops in a project LOAD are not unrolled -- a load, in
// the main context, once per project.
//
// Now `-O1` for this function, because the song sections (PROJECT.BIN section 10) grew it and
// it crashed again with unrolling already off, this time in the C6x delay-slot pass after
// scheduling: "in reorg_emit_nops, at config/c6x/c6x.cc:5088", "in emit_nop_after" at :4706, or
// a segfault. The message changes from run to run; the failure does not (5 of 5, 2026-11-28).
// Tried and still crashing: the new read loop moved into a noinline function, the refuse
// lambda's two loops merged, its body made a noinline function, and
// `optimize("no-schedule-insns2")` (that one works on the command line but not as a pragma:
// the C6x backend reads the flag once for the whole file). `-O1` compiles 5 of 5: no scheduler
// runs, so it also stays clear of the haifa-sched crash above. The cost is a less optimised
// project LOAD, the same once-per-project path in the main context.
//
// To be reported upstream with this file as the failing case. If a later toolchain fixes it,
// delete the pragma and this comment together.
#pragma GCC push_options
#pragma GCC optimize("O1")
SerializeResult project_read(Project &project, const uint8_t *buffer, uint32_t size) {
    // Every refusal goes through here, so a refused load leaves the defaults rather than half a
    // file -- but only of what PROJECT.BIN owns. The patterns are deliberately untouched: they
    // come from the bank files, and app/ reads PROJECT.BIN first, so emptying them here would
    // let one damaged PROJECT.BIN cost 128 patterns that are about to load perfectly well.
    const auto refuse = [&project](SerializeResult why) {
        project.settings = ProjectSettings{};
        for (int i = 0; i < kChainEntries; i++) project.chain[i] = ChainEntry{};
        for (int i = 0; i < kChainEntries; i++) project.chain_extra[i] = SectionExtra{};
        perf_lane_clear(project.perf_lane);
        project.bank = 0;
        project.slot = 0;
        return why;
    };

    // The eight optional sections (mixer, live, song, MIDI, EVOLVE, launch, input, song
    // sections) come LAST: kProjectOptionalSections.
    const uint16_t wanted[kProjectSections + 1] = {kSectionProjectSettings, kSectionProjectChain,
                                               kSectionProjectMixer, kSectionProjectLive,
                                               kSectionProjectSong, kSectionProjectMidi,
                                               kSectionProjectEvolve, kSectionProjectLaunch,
                                               kSectionProjectInput,
                                               kSectionProjectSections,
                                               kSectionProjectLane};
    uint32_t offset[kProjectSections + 1] = {};
    uint32_t length[kProjectSections + 1] = {};
    const SerializeResult found =
        find_sections(buffer, size, kProjectVersion, wanted, kProjectSections + 1, offset, length,
                      kProjectOptionalSections + 1);
    if (found != SerializeResult::ok) return refuse(found);
    if (length[0] < kProjectSettingsBytes) return refuse(SerializeResult::malformed);
    if (length[1] < kProjectChainBytes) return refuse(SerializeResult::malformed);
    // Present but SHORT is damage, not an old file: a writer that declared the section declared
    // its size too. Absent is the old file, and that is the `offset[2] != 0` test below.
    if (offset[2] != 0 && length[2] < kProjectMixerBytesV1) {
        return refuse(SerializeResult::malformed);
    }
    if (offset[3] != 0 && length[3] < kProjectLiveBytes) {
        return refuse(SerializeResult::malformed);
    }
    if (offset[4] != 0 && length[4] < kProjectSongBytes) {
        return refuse(SerializeResult::malformed);
    }
    if (offset[5] != 0 && length[5] < kProjectMidiBytesV1) {
        return refuse(SerializeResult::malformed);
    }
    if (offset[6] != 0 && length[6] < kProjectEvolveBytesV1) {
        return refuse(SerializeResult::malformed);
    }
    if (offset[7] != 0 && length[7] < kProjectLaunchBytes) {
        return refuse(SerializeResult::malformed);
    }
    if (offset[9] != 0 && length[9] < 1) return refuse(SerializeResult::malformed);

    Reader r(buffer, size);
    if (!r.seek(kHeaderBytes + offset[0])) return refuse(SerializeResult::malformed);

    const uint16_t tempo = r.u16();
    const uint8_t root = r.u8();
    const uint8_t scale = r.u8();
    const uint8_t rec_mode = r.u8();   // REC MODE, in the old project swing's byte
    const uint8_t quantize = r.u8();
    uint8_t mutes[sizeof(ProjectSettings::mute_states)] = {};
    for (uint32_t i = 0; i < sizeof(mutes); i++) mutes[i] = r.u8();
    const uint8_t budget = r.u8();
    const uint8_t chain_length = r.u8();
    const uint8_t chain_enabled = r.u8();
    const uint8_t live_bank = r.u8();
    const uint8_t live_slot = r.u8();
    if (!r.ok()) return refuse(SerializeResult::truncated);

    ProjectSettings &s = project.settings;
    s.tempo_centi_bpm = clamp_u16(tempo, kTempoCentiMin, kTempoCentiMax);
    s.root = clamp_u8(root, 0, 127);
    // `scale` is not clamped, for core/pattern.hpp's reason about a lock's param: core/ does not
    // know how many scales there are, and a scale id this build does not have should survive a
    // round trip rather than be thrown away. The UI draws an unknown id as the chromatic
    // default.
    s.scale = scale;
    s.quantize = clamp_u8(quantize, 0, 100);
    s.rec_add = rec_mode == kRecModeAddByte;
    // Every bit pattern is a legal set of mute states for 8 tracks, so these are taken as they
    // come.
    for (uint32_t i = 0; i < sizeof(mutes); i++) s.mute_states[i] = mutes[i];
    s.sample_budget_mib = clamp_u8(budget, kBudgetMibMin, kBudgetMibMax);
    s.chain_length = clamp_u8(chain_length, 0, uint8_t(kChainEntries));
    s.chain_enabled = chain_enabled != 0;

    if (!r.seek(kHeaderBytes + offset[1])) return refuse(SerializeResult::malformed);
    for (int i = 0; i < kChainEntries; i++) {
        const uint8_t bank = r.u8();
        const uint8_t slot = r.u8();
        const uint8_t repeats = r.u8();
        // An entry naming a pattern that cannot exist is dropped whole rather than clamped to
        // A01: core/queue.hpp reads entries in order and stops at the first with no repeats, so
        // a zeroed entry ends the chain where the damage is, while a clamp would quietly play a
        // pattern nobody put there. An entry with no repeats is unused, so it is canonicalised
        // to the zeroed entry that project.hpp says means exactly that.
        const bool usable = repeats != 0 && project_index_valid(bank, slot);
        project.chain[i].bank = usable ? bank : 0;
        project.chain[i].slot = usable ? slot : 0;
        project.chain[i].repeats = usable ? repeats : 0;
    }
    if (!r.ok()) return refuse(SerializeResult::truncated);

    // The sends and the master. Absent means a PROJECT.BIN written before the section existed,
    // and then these fields take the DEFAULTS -- explicitly, not by being left alone. `project`
    // is a buffer the app reuses (app/engine.hpp's `project_for_load`), so "left alone" would
    // mean the previous project's delay and reverb quietly carrying over into one whose file
    // says nothing about them. Every other field here is unconditionally read, so this is the
    // only one that can happen to.
    if (offset[2] == 0) {
        const ProjectSettings defaults;
        for (int i = 0; i < kSendFields; i++) s.sends[i] = defaults.sends[i];
        for (int i = 0; i < kMasterFields; i++) s.master[i] = defaults.master[i];
        s.eq_kills = defaults.eq_kills;
    } else {
        if (!r.seek(kHeaderBytes + offset[2])) return refuse(SerializeResult::malformed);
        // Clamped to 0-127, the encoder's range, because dsp/buses.hpp maps a byte through
        // `byte_unit` and a 255 there would be double the top of the field's range. Clamping
        // here rather than there keeps the mapping a pure function of a legal byte.
        for (int i = 0; i < kSendFieldsV1; i++) s.sends[i] = clamp_u8(r.u8(), 0, 127);
        // A section from before the kill EQ stops after the fourth master byte: the bands and
        // the switches then take the defaults, flat and off, for the same "never left alone"
        // reason as above.
        const bool has_eq = length[2] >= kProjectMixerBytesV2;
        const bool has_ambient = length[2] >= kProjectMixerBytesV3;
        const bool has_chorus = length[2] >= kProjectMixerBytesV4;
        const bool has_reverb_duck = length[2] >= kProjectMixerBytesV5;
        const bool has_push = length[2] >= kProjectMixerBytesV6;
        const bool has_shaping = length[2] >= kProjectMixerBytesV7;
        const bool has_drum_bus = length[2] >= kProjectMixerBytesV8;
        const bool has_drum_low = length[2] >= kProjectMixerBytes;
        const ProjectSettings defaults;
        const int master_fields = has_eq ? kMasterFieldsV2 : kMasterFieldsV1;
        for (int i = 0; i < master_fields; i++) s.master[i] = clamp_u8(r.u8(), 0, 127);
        for (int i = master_fields; i < kMasterFields; i++) s.master[i] = defaults.master[i];
        // The switch byte: kills are not saved, and a file from before that decision may hold
        // some, so a project always opens with every band in. Its top bit marks a master saved
        // since CLP's ceiling became full scale; without it the master is moved to keep its
        // loudness (core/loud.hpp), once all its bytes are read.
        const uint8_t switches = has_eq ? r.u8() : uint8_t(0);
        const bool clip_ceiling = (switches & kMixerClipCeilingBit) != 0;
        s.eq_kills = defaults.eq_kills;
        // The ambient modes, after the switches; an older file is classic on both sends.
        for (int i = kSendFieldsV1; i < kSendFieldsV2; i++) {
            s.sends[i] = has_ambient ? clamp_u8(r.u8(), 0, 127) : defaults.sends[i];
        }
        // The chorus, after them; an older file has the chorus at its defaults, which no track
        // sends to.
        for (int i = kSendFieldsV2; i < kSendFieldsV3; i++) {
            s.sends[i] = has_chorus ? clamp_u8(r.u8(), 0, 127) : defaults.sends[i];
        }
        // The reverb's duck, after them; an older file's reverb is never ducked.
        for (int i = kSendFieldsV3; i < kSendFieldsV4; i++) {
            s.sends[i] = has_reverb_duck ? clamp_u8(r.u8(), 0, 127) : defaults.sends[i];
        }
        // PSH; an older file pushes nothing.
        for (int i = kMasterFieldsV2; i < kMasterFieldsV3; i++) {
            s.master[i] = has_push ? clamp_u8(r.u8(), 0, 127) : defaults.master[i];
        }
        // The return's rumble stage, then CLP and MNO, last; an older file has all four off.
        for (int i = kSendFieldsV4; i < kSendFields; i++) {
            s.sends[i] = has_shaping ? clamp_u8(r.u8(), 0, 127) : defaults.sends[i];
        }
        for (int i = kMasterFieldsV3; i < kMasterFieldsV4; i++) {
            s.master[i] = has_shaping ? clamp_u8(r.u8(), 0, 127) : defaults.master[i];
        }
        // The drum bus, last; an older file has none.
        for (int i = kMasterFieldsV4; i < kMasterFieldsV5; i++) {
            s.master[i] = has_drum_bus ? clamp_u8(r.u8(), 0, 127) : defaults.master[i];
        }
        // OTT, last; an older file lifts nothing.
        for (int i = kMasterFieldsV5; i < kMasterFields; i++) {
            s.master[i] = has_drum_low ? clamp_u8(r.u8(), 0, 127) : defaults.master[i];
        }
        if (!r.ok()) return refuse(SerializeResult::truncated);
        if (!clip_ceiling) loud_migrate_clip_ceiling(s.master);
    }

    // The live mutes and the A/B scenes, defaulted rather than left alone when absent, for the
    // mixer's reason above. Every mute byte is legal; the scene ids are the engine's to check.
    if (offset[3] == 0) {
        const ProjectSettings defaults;
        s.live_mutes = defaults.live_mutes;
        s.scene_a = defaults.scene_a;
        s.scene_b = defaults.scene_b;
    } else {
        if (!r.seek(kHeaderBytes + offset[3])) return refuse(SerializeResult::malformed);
        s.live_mutes = r.u8();
        s.scene_a = r.u8();
        s.scene_b = r.u8();
        if (!r.ok()) return refuse(SerializeResult::truncated);
    }

    // Song mode, defaulted when absent for the mixer's reason: a looping chain, no mute recalls.
    // A recall past the eight states is dropped to none, and so is one on an entry the chain
    // section left unused, so an unused entry stays the zeroed entry project.hpp says it is.
    s.chain_song = false;
    for (int i = 0; i < kChainEntries; i++) project.chain[i].mutes = 0;
    if (offset[4] != 0) {
        if (!r.seek(kHeaderBytes + offset[4])) return refuse(SerializeResult::malformed);
        s.chain_song = r.u8() != 0;
        for (int i = 0; i < kChainEntries; i++) {
            const uint8_t mutes = r.u8();
            const bool usable = project.chain[i].repeats != 0 && mutes <= kChainMutesMax;
            project.chain[i].mutes = usable ? mutes : 0;
        }
        if (!r.ok()) return refuse(SerializeResult::truncated);
    }

    // The MIDI OUT channels: absent is an older file, where no track sent MIDI. A byte past 16
    // is damage and turns that track's MIDI out off rather than onto some channel nobody chose.
    for (int t = 0; t < kTracks; t++) s.midi_out[t] = kMidiOutOff;
    s.program_out = false;
    s.tempo_guard = false;
    s.keys_scale = false;
    if (offset[5] != 0) {
        if (!r.seek(kHeaderBytes + offset[5])) return refuse(SerializeResult::malformed);
        for (int t = 0; t < kTracks; t++) {
            const uint8_t channel = r.u8();
            s.midi_out[t] = channel <= kMidiChannels ? channel : kMidiOutOff;
        }
        // PROG CHG OUT: only 1 is on, so damage leaves it off rather than sending program
        // changes to gear nobody asked to have them.
        s.program_out = length[5] >= kProjectMidiBytesV2 && r.u8() == 1;
        // TEMPO GUARD, the same way: only 1 is on, and a section without it is off.
        s.tempo_guard = length[5] >= kProjectMidiBytesV3 && r.u8() == 1;
        // KEYS LAYOUT likewise: only 1 is SCALE.
        s.keys_scale = length[5] >= kProjectMidiBytes && r.u8() == 1;
        if (!r.ok()) return refuse(SerializeResult::truncated);
    }

    // EVOLVE: absent is an older file, where nothing evolved. A byte out of its range is damage
    // and takes the default rather than some period or mutation nobody chose.
    {
        const ProjectSettings defaults;
        for (int t = 0; t < kTracks; t++) s.evolve_period[t] = 0;
        s.evolve_mode = defaults.evolve_mode;
        s.evolve_kind = defaults.evolve_kind;
        s.evolve_amount = defaults.evolve_amount;
        if (offset[6] != 0) {
            if (!r.seek(kHeaderBytes + offset[6])) return refuse(SerializeResult::malformed);
            for (int t = 0; t < kTracks; t++) {
                const uint8_t period = r.u8();
                s.evolve_period[t] = period <= kEvolvePeriodMax ? period : 0;
            }
            const uint8_t mode = r.u8();
            const uint8_t kind = r.u8();
            const uint8_t amount = r.u8();
            if (!r.ok()) return refuse(SerializeResult::truncated);
            s.evolve_mode = mode <= 1 ? mode : defaults.evolve_mode;
            s.evolve_kind = kind <= kEvolveKindMax ? kind : defaults.evolve_kind;
            s.evolve_amount = amount <= 100 ? amount : defaults.evolve_amount;
        }
        // GEN TYPE: a byte past the six types is damage, and the machine's type rather than
        // some part nobody chose (core/generate.hpp, `gen_type_resolve`, reads it so anyway).
        for (int t = 0; t < kTracks; t++) s.gen_type[t] = kGenTypeMachine;
        if (offset[6] != 0 && length[6] >= kProjectEvolveBytes) {
            for (int t = 0; t < kTracks; t++) {
                const uint8_t type = r.u8();
                s.gen_type[t] = type <= uint8_t(GenType::count) ? type : kGenTypeMachine;
            }
            if (!r.ok()) return refuse(SerializeResult::truncated);
        }
    }

    // Track Launch: absent is an older file, where every lane played its own part. A source
    // past H16 is damage and puts that lane back on its own part rather than on a pattern
    // nobody chose; a source naming the live pattern is that lane's own part, and the engine
    // reads it so (core/launch.hpp). The pin mask is any byte.
    for (int t = 0; t < kTracks; t++) s.lane_source[t] = 0;
    s.lane_pinned = 0;
    if (offset[7] != 0) {
        if (!r.seek(kHeaderBytes + offset[7])) return refuse(SerializeResult::malformed);
        for (int t = 0; t < kTracks; t++) {
            const uint8_t source = r.u8();
            s.lane_source[t] = source <= uint8_t(kProjectPatterns) ? source : 0;
        }
        const uint8_t pinned = r.u8();
        if (!r.ok()) return refuse(SerializeResult::truncated);
        s.lane_pinned = pinned;
    }

    // The line input: absent is an older file, where the input was never heard, so the strip
    // takes the defaults (off) rather than whatever the reused buffer held. A section shorter
    // than this build's is a file from before a field was appended: what it has is read, the rest
    // defaults. Unlike the sections above, short is NOT damage here, because this section is
    // meant to grow on the end.
    {
        const ProjectSettings defaults;
        for (int i = 0; i < kInputFields; i++) s.input[i] = defaults.input[i];
        if (offset[8] != 0) {
            if (!r.seek(kHeaderBytes + offset[8])) return refuse(SerializeResult::malformed);
            const int present = length[8] < kProjectInputBytes ? int(length[8]) : kInputFields;
            for (int i = 0; i < present; i++) s.input[i] = input_field_sanitized(i, r.u8());
            if (!r.ok()) return refuse(SerializeResult::truncated);
        }
    }

    // The song sections: absent is an older file, where every field is `--`. A layout this build
    // does not know is a newer writer's, read as absent rather than guessed at; so is a section
    // too short for the layout it names. Each field out of its range is damage and reads `--`,
    // and an entry the chain section left unused keeps the zeroed record, as its mute recall
    // does. CAP wins over a mute recall on the same entry (only damage puts both there).
    for (int i = 0; i < kChainEntries; i++) project.chain_extra[i] = SectionExtra{};
    if (offset[9] != 0) {
        if (!r.seek(kHeaderBytes + offset[9])) return refuse(SerializeResult::malformed);
        const uint8_t layout = r.u8();
        if (!r.ok()) return refuse(SerializeResult::truncated);
        if (layout == kSectionLayout && length[9] >= kProjectSectionsBytesV1) {
            for (int i = 0; i < kChainEntries; i++) {
                const uint8_t cap = r.u8();
                const uint8_t mask = r.u8();
                const uint8_t scene = r.u8();
                const uint8_t morph = r.u8();
                const uint8_t energy = r.u8();
                const uint16_t bpm = r.u16();
                const uint8_t transpose = r.u8();   // 0 in files from before TRN
                if (project.chain[i].repeats == 0) continue;
                SectionExtra &e = project.chain_extra[i];
                e.cap = cap == 1 ? uint8_t(1) : uint8_t(0);
                e.mask = e.cap != 0 ? mask : uint8_t(0);
                e.scene = scene <= kSectionScenesMax ? scene : uint8_t(0);
                e.morph = morph <= kSectionMorphMax ? morph : kSectionMorphNone;
                e.energy = energy <= kSectionEnergyMax ? energy : uint8_t(0);
                e.bpm = bpm >= kTempoCentiMin && bpm <= kTempoCentiMax ? bpm : uint16_t(0);
                e.transpose = transpose <= kSectionTransposeMax ? transpose : uint8_t(0);
                if (e.cap != 0) project.chain[i].mutes = 0;
            }
            if (!r.ok()) return refuse(SerializeResult::truncated);
            // KIT: absent before 2026-11-30, which is every entry at `--`.
            if (length[9] >= kProjectSectionsBytes) {
                for (int i = 0; i < kChainEntries; i++) {
                    const uint8_t kit = r.u8();
                    if (project.chain[i].repeats == 0) continue;
                    project.chain_extra[i].kit = kit <= kSongKits ? kit : uint8_t(0);
                }
                if (!r.ok()) return refuse(SerializeResult::truncated);
            }
        }
    }

    // The PERF lane: absent is an older file, or a project with no moves. Read after the chain,
    // so a move naming an entry the chain does not have is dropped with it.
    perf_lane_clear(project.perf_lane);
    if (offset[10] != 0) {
        if (!perf_lane_read(project.perf_lane, buffer + kHeaderBytes + offset[10], length[10])) {
            return refuse(SerializeResult::malformed);
        }
        perf_lane_trim(project.perf_lane, int(s.chain_length));
    }

    // The live pattern. Not a user setting but project state: docs/SPEC.md reopens the last
    // project on start, and reopening it on A01 rather than where the user left off is a loss
    // these two bytes avoid.
    const bool live_ok = project_index_valid(live_bank, live_slot);
    project.bank = live_ok ? live_bank : 0;
    project.slot = live_ok ? live_slot : 0;
    // A lane whose source is the live pattern plays its own part: one way to say it, not two.
    const uint8_t live_source = uint8_t(int(project.bank) * kPatternsPerBank + int(project.slot) + 1);
    for (int t = 0; t < kTracks; t++) {
        if (s.lane_source[t] == live_source) s.lane_source[t] = 0;
    }

    // `bank_dirty` is left alone on purpose. It says whether a bank's patterns differ from its
    // file, and this function has not touched a pattern.
    return SerializeResult::ok;
}
#pragma GCC pop_options

// --- KIT.BIN --------------------------------------------------------------

namespace {

// The zones' section in bytes, 0 when no track has a zone (and then it is not written).
uint32_t kit_zones_bytes(const Kit &kit) {
    uint32_t zones = 0;
    for (int t = 0; t < kTracks; t++) {
        const int n = kit.tracks[t].zone_count;
        zones += uint32_t(n < kZonesMax ? n : kZonesMax);
    }
    if (zones == 0) return 0;
    return kKitZonesHeadBytes + uint32_t(kTracks) + zones * kKitZoneRecordBytes;
}

// SLC MAN's section (kSectionKitSliceMan), 0 for a kit with no MAN track: a track count, then
// per track a count, the file's frames and the points.
uint32_t kit_slice_man_bytes(const Kit &kit) {
    uint32_t points = 0;
    bool any = false;
    for (int t = 0; t < kTracks; t++) {
        const KitTrack &track = kit.tracks[t];
        if (track.slice_mode != kSliceMan) continue;
        any = true;
        points += uint32_t(track.slice_man.count < kSliceManMax ? track.slice_man.count : kSliceManMax);
    }
    if (!any) return 0;
    return 1 + uint32_t(kTracks) * (1 + 4) + 4 * points;
}

}  // namespace

uint32_t kit_bytes(const Kit &kit) {
    const uint32_t zones = kit_zones_bytes(kit);
    const uint32_t man = kit_slice_man_bytes(kit);
    return kKitTotalBytes + (zones == 0 ? 0 : kSectionEntryBytes + zones) +
           (man == 0 ? 0 : kSectionEntryBytes + man);
}

SerializeResult kit_write(const Kit &kit, uint8_t *buffer, uint32_t capacity, uint32_t *written) {
    if (written != nullptr) *written = 0;
    const uint32_t zones_bytes = kit_zones_bytes(kit);
    const uint32_t man_bytes = kit_slice_man_bytes(kit);
    const uint32_t total = kit_bytes(kit);
    if (buffer == nullptr || capacity < total) return SerializeResult::buffer_too_small;
    // The extra table entries the zones and the MAN points take, which every offset below moves
    // on by. Each optional section is in the table only when it is written.
    const uint32_t extra = (zones_bytes == 0 ? 0u : 1u) + (man_bytes == 0 ? 0u : 1u);
    const uint32_t shift = extra * kSectionEntryBytes;
    uint32_t count = kKitSections;

    Section sections[kKitSectionsWithMan] = {
        {kSectionKitTracks, kKitTracksOffset, kKitTracksBytes},
        {kSectionKitLfo, kKitLfoOffset, kKitLfoBytes},
        {kSectionKitArp, kKitArpOffset, kKitArpBytes},
        {kSectionKitSlices, kKitSlicesOffset, kKitSlicesBytes},
        {kSectionKitAsr, kKitAsrOffset, kKitAsrBytes},
        {kSectionKitDuck, kKitDuckOffset, kKitDuckBytes},
        {kSectionKitOsc, kKitOscOffset, kKitOscBytes},
        {kSectionKitFilter, kKitFilterOffset, kKitFilterBytes},
        {kSectionKitLfoTrig, kKitLfoTrigOffset, kKitLfoTrigBytes},
        {kSectionKitMod, kKitModOffset, kKitModBytes},
        {kSectionKitChoke, kKitChokeOffset, kKitChokeBytes},
        {kSectionKitArpExt, kKitArpExtOffset, kKitArpExtBytes},
        {kSectionKitLfoLayout, kKitLfoLayoutOffset, kKitLfoLayoutBytes},
        {kSectionKitChorus, kKitChorusOffset, kKitChorusBytes},
        {kSectionKitWidth, kKitWidthOffset, kKitWidthBytes},
        {kSectionKitScn, kKitScnOffset, kKitScnBytes},
        {kSectionKitSlap, kKitSlapOffset, kKitSlapBytes},
        {kSectionKitLfoSlow, kKitLfoSlowOffset, kKitLfoSlowWritten},
    };
    const uint32_t tail = kKitLfoSlowOffset + kKitLfoSlowWritten;
    if (zones_bytes != 0) sections[count++] = {kSectionKitZones, tail, zones_bytes};
    if (man_bytes != 0) sections[count++] = {kSectionKitSliceMan, tail + zones_bytes, man_bytes};
    for (uint32_t i = 0; i < count; i++) sections[i].offset += shift;

    Writer w(buffer, capacity);
    write_container(w, kKitVersion, sections, count, total - kHeaderBytes);

    for (int t = 0; t < kTracks; t++) {
        const KitTrack &track = kit.tracks[t];
        for (int p = 0; p < kKitSoundParams; p++) w.u8(track.params[p]);
        w.u8(track.machine);
        w.u16(level_to_milli(track.level));
        // Zone 1 is the track's sample, so a build without zones plays it.
        write_path(w, track.zone_count > 0 ? track.zones[0].path : track.sample);
    }
    for (int t = 0; t < kTracks; t++) {
        for (int p = kKitSoundParams; p < kKitLfoEnd; p++) w.u8(kit.tracks[t].params[p]);
    }
    for (int t = 0; t < kTracks; t++) {
        for (int p = kKitLfoEnd; p < kKitArpEnd; p++) w.u8(kit.tracks[t].params[p]);
    }
    for (int t = 0; t < kTracks; t++) w.u8(kit.tracks[t].slice_mode == kSliceEqual ? kSliceEqual : kSliceAuto);
    for (int t = 0; t < kTracks; t++) {
        for (int p = kKitArpEnd; p < kKitAsrEnd; p++) w.u8(kit.tracks[t].params[p]);
    }
    for (int t = 0; t < kTracks; t++) w.u8(kit.tracks[t].duck);
    w.u8(kit.duck.source);
    w.u8(kit.duck.attack_ms);
    w.u8(kit.duck.hold);
    w.u8(kit.duck.release);
    for (int t = 0; t < kTracks; t++) {
        for (int p = kKitAsrEnd; p < kKitOscEnd; p++) w.u8(kit.tracks[t].params[p]);
    }
    w.u8(kKitFilterLayout);
    for (int t = 0; t < kTracks; t++) w.u8(kit.tracks[t].lfo_trig);
    for (int t = 0; t < kTracks; t++) {
        for (int s = 0; s < kModSlots; s++) {
            const KitModSlot &slot = kit.tracks[t].mod[s];
            w.u8(slot.source);
            w.u8(slot.dest);
            w.u8(uint8_t(slot.depth));
        }
    }
    for (int t = 0; t < kTracks; t++) w.u8(choke_group_sanitized(kit.tracks[t].choke));
    for (int t = 0; t < kTracks; t++) {
        for (int f = 0; f < kArpExtFields; f++) w.u8(arp_ext_get(kit.tracks[t].arp, f));
    }
    w.u8(kLfoLayoutNumbers);
    for (int t = 0; t < kTracks; t++) w.u8(chorus_send_sanitized(kit.tracks[t].chorus));
    for (int t = 0; t < kTracks; t++) w.u8(width_sanitized(kit.tracks[t].width));
    for (int t = 0; t < kTracks; t++) {
        for (int p = kKitScnFirst; p < kKitScnEnd; p++) w.u8(kit.tracks[t].params[p]);
    }
    for (int t = 0; t < kTracks; t++) {
        const KitTrack &track = kit.tracks[t];
        w.u8(slap_sanitized(track.slap));
        w.u8(slap_time_sanitized(track.slap_time));
        w.u8(slap_sanitized(track.slap_feedback));
        w.u8(slap_sanitized(track.slap_tone));
    }
    for (int t = 0; t < kTracks; t++) w.u8(lfo_slow_sanitized(kit.tracks[t].lfo_slow));
    w.u8(kKitPagesWritten);

    if (zones_bytes != 0) {
        w.u8(uint8_t(kTracks));
        w.u8(uint8_t(kKitZoneRecordBytes));
        for (int t = 0; t < kTracks; t++) {
            const KitTrack &track = kit.tracks[t];
            const int n = track.zone_count < kZonesMax ? track.zone_count : kZonesMax;
            w.u8(uint8_t(n));
            for (int z = 0; z < n; z++) {
                const KitZone &zone = track.zones[z];
                write_path(w, zone.path);
                w.u32(zone.start);
                w.u32(zone.end);
                w.u8(uint8_t(zone_level_sanitized(zone.level)));
                w.u8(uint8_t(zone_tune_sanitized(zone.tune)));
                w.u8(zone_mode_sanitized(zone.mode));
                w.u8(zone_choke_sanitized(zone.choke));
                w.u8(zone_gain_sanitized(zone.gain));
                w.u8(zone_flags_sanitized(zone.flags));
            }
        }
    }

    if (man_bytes != 0) {
        w.u8(uint8_t(kTracks));
        for (int t = 0; t < kTracks; t++) {
            const KitTrack &track = kit.tracks[t];
            const KitSliceMan &man = track.slice_man;
            const int n = track.slice_mode != kSliceMan ? 0
                          : man.count < kSliceManMax ? int(man.count) : kSliceManMax;
            w.u8(uint8_t(n));
            w.u32(n == 0 ? 0u : man.file_frames);
            for (int i = 0; i < n; i++) w.u32(man.at[i]);
        }
    }

    if (!w.ok() || w.size() != total) return SerializeResult::buffer_too_small;
    return finish_container(w, buffer, total, written);
}

uint8_t kit_page_upgrade(uint8_t machine, int param, uint8_t value, uint8_t generation) {
    // PERC's NOIS page: the ASR bytes were never read, so whatever they hold is not a noise
    // layer. 0 is the machine as that kit played it.
    if (generation < kKitDrumPagesPerc && machine_is_perc(machine) && param >= kKitArpEnd &&
        param < kKitAsrEnd) {
        return 0;
    }
    if (machine_is_fm(machine)) {
        // FM4's WAV: the sine. Its ACC: an accent is louder and nothing else. RT4 and DC4:
        // operator 4 at RAT's ratio, its index the others'.
        if (generation < kKitPagesFmWave && param == kKitScnFirst) return 0;
        if (generation < kKitPagesFmAccent && param == kKitScnFirst + 1) return 0;
        if (generation < kKitPagesFmOp4 && (param == kKitScnFirst + 2 || param == kKitScnFirst + 3)) {
            return 0;
        }
    }
    // The VAs' DRF: oscillators that hold their pitch.
    if (generation < kKitPagesVaDrift && machine_reads_drift(machine) && param == kKitScnFirst) {
        return 0;
    }
    // GRAIN's INT: the shimmer goes up, as PSP always sent it.
    if (generation < kKitPagesGrainInt && machine_is_grain(machine) && param == kKitAsrEnd + 2) {
        return 0;
    }
    // HAT's AIR and SNARE's BND: the noise where it always joined, the clap's band as narrow.
    if (generation < kKitPagesDrumAir) {
        if (machine_reads_air(machine) && param == kKitScnFirst) return 0;
        if (machine_is_snare(machine) && param == kKitAsrEnd - 1) return 0;
    }
    // KICK's KNK, whose reach doubled: half the byte is the knock it was (rounded up, so 1
    // stays a knock and 127 is 64, 0.8% further than it reached).
    if (generation < kKitPagesKnockWide && machine_is_kick(machine) && param == kKitArpEnd) {
        return uint8_t((int(value) + 1) >> 1);
    }
    return value;
}

SerializeResult kit_read(Kit &kit, const uint8_t *buffer, uint32_t size, uint8_t *pages) {
    const auto refuse = [&kit](SerializeResult why) {
        kit_clear(kit);
        return why;
    };

    const uint16_t wanted[kKitSectionsWithMan] = {kSectionKitTracks, kSectionKitLfo, kSectionKitArp,
                                           kSectionKitSlices, kSectionKitAsr, kSectionKitDuck,
                                           kSectionKitOsc, kSectionKitFilter, kSectionKitLfoTrig,
                                           kSectionKitMod, kSectionKitChoke, kSectionKitArpExt,
                                           kSectionKitLfoLayout, kSectionKitChorus,
                                           kSectionKitWidth, kSectionKitScn, kSectionKitSlap,
                                           kSectionKitLfoSlow, kSectionKitZones,
                                           kSectionKitSliceMan};
    uint32_t offset[kKitSectionsWithMan] = {};
    uint32_t length[kKitSectionsWithMan] = {};
    const SerializeResult found =
        find_sections(buffer, size, kKitVersion, wanted, kKitSectionsWithMan, offset, length,
                      kKitOptionalSections + 2);
    if (found != SerializeResult::ok) return refuse(found);
    if (length[0] < kKitTracksBytes) return refuse(SerializeResult::malformed);
    // Present but short is damage; absent is a kit from before the LFO.
    if (offset[1] != 0 && length[1] < kKitLfoBytes) return refuse(SerializeResult::malformed);
    if (offset[2] != 0 && length[2] < kKitArpBytes) return refuse(SerializeResult::malformed);
    if (offset[3] != 0 && length[3] < kKitSlicesBytes) return refuse(SerializeResult::malformed);
    if (offset[4] != 0 && length[4] < kKitAsrBytes) return refuse(SerializeResult::malformed);
    if (offset[5] != 0 && length[5] < kKitDuckBytes) return refuse(SerializeResult::malformed);
    if (offset[6] != 0 && length[6] < kKitOscBytes) return refuse(SerializeResult::malformed);
    if (offset[7] != 0 && length[7] < kKitFilterBytes) return refuse(SerializeResult::malformed);
    if (offset[8] != 0 && length[8] < kKitLfoTrigBytes) return refuse(SerializeResult::malformed);
    if (offset[9] != 0 && length[9] < kKitModBytes) return refuse(SerializeResult::malformed);
    if (offset[10] != 0 && length[10] < kKitChokeBytes) return refuse(SerializeResult::malformed);
    if (offset[11] != 0 && length[11] < kKitArpExtBytes) return refuse(SerializeResult::malformed);
    if (offset[12] != 0 && length[12] < kKitLfoLayoutBytes) return refuse(SerializeResult::malformed);
    if (offset[13] != 0 && length[13] < kKitChorusBytes) return refuse(SerializeResult::malformed);
    if (offset[14] != 0 && length[14] < kKitWidthBytes) return refuse(SerializeResult::malformed);
    if (offset[15] != 0 && length[15] < kKitScnBytes) return refuse(SerializeResult::malformed);
    if (offset[16] != 0 && length[16] < kKitSlapBytes) return refuse(SerializeResult::malformed);
    if (offset[17] != 0 && length[17] < kKitLfoSlowBytes) return refuse(SerializeResult::malformed);

    Reader r(buffer, size);
    if (!r.seek(kHeaderBytes + offset[0])) return refuse(SerializeResult::malformed);

    for (int t = 0; t < kTracks; t++) {
        KitTrack &track = kit.tracks[t];
        // Clamped, not taken as they come: dsp/track.hpp maps a parameter either by x(1/127) or
        // as a table index, so a 255 that survived the CRC would be an out-of-range read down
        // in a machine rather than an odd sound.
        for (int p = 0; p < kKitSoundParams; p++) {
            track.params[p] = clamp_u8(r.u8(), 0, kParamMax);
        }
        const uint8_t machine = r.u8();
        // A machine this build does not have falls back to the FIRST machine, not the last one:
        // an unknown id should land somewhere known, and clamping to kMachines - 1 would hand a
        // damaged byte whichever machine happens to sit at the end of the list.
        track.machine = machine < uint8_t(kMachines) ? machine : 0;
        track.level = level_from_milli(r.u16());
        read_path(r, track.sample);
    }
    if (!r.ok()) return refuse(SerializeResult::truncated);

    // The LFO, the arp, then the ASR page. Absent means a kit written before it existed, and then
    // it is OFF (all zeros, which the ASR page reads as the VAs' old envelope) -- explicitly,
    // because `kit` may be a buffer holding the previous kit (the kit browser's inbox, a project
    // load), and "left alone" would carry its settings into a kit that has none.
    const int firsts[3] = {kKitSoundParams, kKitLfoEnd, kKitArpEnd};
    const int ends[3] = {kKitLfoEnd, kKitArpEnd, kKitAsrEnd};
    const int sections[3] = {1, 2, 4};
    for (int k = 0; k < 3; k++) {
        const uint32_t at = offset[sections[k]];
        if (at == 0) {
            for (int t = 0; t < kTracks; t++) {
                for (int p = firsts[k]; p < ends[k]; p++) kit.tracks[t].params[p] = 0;
            }
            continue;
        }
        if (!r.seek(kHeaderBytes + at)) return refuse(SerializeResult::malformed);
        for (int t = 0; t < kTracks; t++) {
            for (int p = firsts[k]; p < ends[k]; p++) {
                kit.tracks[t].params[p] = clamp_u8(r.u8(), 0, kParamMax);
            }
        }
        if (!r.ok()) return refuse(SerializeResult::truncated);
    }

    // SLC AUTO. Absent is a kit from before it: equal slices everywhere, set explicitly for the
    // reason above. Anything but 1 is equal, so a damaged byte slices as before.
    for (int t = 0; t < kTracks; t++) kit.tracks[t].slice_mode = kSliceEqual;
    if (offset[3] != 0) {
        if (!r.seek(kHeaderBytes + offset[3])) return refuse(SerializeResult::malformed);
        for (int t = 0; t < kTracks; t++) {
            kit.tracks[t].slice_mode = r.u8() == kSliceAuto ? kSliceAuto : kSliceEqual;
        }
        if (!r.ok()) return refuse(SerializeResult::truncated);
    }

    // The duck. Absent is a kit from before it was editable, and then it is the duck as it was
    // fixed -- set explicitly, for the same reason as the sections above. Clamped into the
    // domains core/project.hpp gives, so a damaged byte is an odd duck and never a divide by 0.
    for (int t = 0; t < kTracks; t++) kit.tracks[t].duck = kDuckDepthDefault;
    kit.duck = KitDuck{};
    if (offset[5] != 0) {
        if (!r.seek(kHeaderBytes + offset[5])) return refuse(SerializeResult::malformed);
        for (int t = 0; t < kTracks; t++) {
            kit.tracks[t].duck = clamp_u8(r.u8(), 0, kDuckDepthMax);
        }
        const uint8_t source = r.u8();
        kit.duck.source = source < uint8_t(kTracks) ? source : 0;
        kit.duck.attack_ms = clamp_u8(r.u8(), kDuckAttackMin, kDuckAttackMax);
        kit.duck.hold = clamp_u8(r.u8(), 0, kDuckHoldMax);
        kit.duck.release = clamp_u8(r.u8(), kDuckReleaseMin, kDuckReleaseMax);
        if (!r.ok()) return refuse(SerializeResult::truncated);
    }

    // The OSC page. Absent is a kit from before it, which gets the legacy voice (kKitOscLegacy),
    // set explicitly for the reason above.
    for (int t = 0; t < kTracks; t++) {
        for (int p = 0; p < kKitOscParams; p++) kit.tracks[t].params[kKitAsrEnd + p] = kKitOscLegacy[p];
    }
    if (offset[6] != 0) {
        if (!r.seek(kHeaderBytes + offset[6])) return refuse(SerializeResult::malformed);
        for (int t = 0; t < kTracks; t++) {
            for (int p = kKitAsrEnd; p < kKitOscEnd; p++) {
                kit.tracks[t].params[p] = clamp_u8(r.u8(), 0, kParamMax);
            }
        }
        if (!r.ok()) return refuse(SerializeResult::truncated);
    }

    // One filter on the synth machines (D8). Absent, or an older layout, is a kit whose VA and
    // WAVE tracks still hold the insert chain's DRV CUT RES MOD in slots 4-7: those become FDE
    // tied and the nearest TON (core/project.hpp, kit_track_to_voice_filter). Other machines'
    // slots 4-7 still mean the insert filter, so they are left as they are.
    uint8_t layout = 0;
    if (offset[7] != 0) {
        if (!r.seek(kHeaderBytes + offset[7])) return refuse(SerializeResult::malformed);
        layout = r.u8();
        if (!r.ok()) return refuse(SerializeResult::truncated);
    }
    if (layout < kKitFilterLayout) {
        for (int t = 0; t < kTracks; t++) {
            if (machine_has_voice_filter(kit.tracks[t].machine)) {
                kit_track_to_voice_filter(kit.tracks[t].params);
            }
        }
    }

    // LFO TRIG. Absent is a kit from before it: every LFO FREE, set explicitly for the reason
    // the LFO's section gives. A byte past ONE-SHOT is damage and runs FREE.
    for (int t = 0; t < kTracks; t++) kit.tracks[t].lfo_trig = kLfoTrigFree;
    if (offset[8] != 0) {
        if (!r.seek(kHeaderBytes + offset[8])) return refuse(SerializeResult::malformed);
        for (int t = 0; t < kTracks; t++) {
            const uint8_t trig = r.u8();
            kit.tracks[t].lfo_trig = trig < kLfoTrigs ? trig : kLfoTrigFree;
        }
        if (!r.ok()) return refuse(SerializeResult::truncated);
    }

    // The mod slots. Absent is a kit from before them: every slot OFF, set explicitly as TRIG
    // is. A slot naming an unknown source or a destination no slot can have reads as OFF.
    for (int t = 0; t < kTracks; t++) {
        for (int s = 0; s < kModSlots; s++) kit.tracks[t].mod[s] = KitModSlot{};
    }
    if (offset[9] != 0) {
        if (!r.seek(kHeaderBytes + offset[9])) return refuse(SerializeResult::malformed);
        for (int t = 0; t < kTracks; t++) {
            for (int s = 0; s < kModSlots; s++) {
                const uint8_t source = r.u8();
                const uint8_t dest = r.u8();
                const uint8_t depth = r.u8();
                kit.tracks[t].mod[s] = mod_slot_sanitized(source, dest, depth);
            }
        }
        if (!r.ok()) return refuse(SerializeResult::truncated);
    }

    // The choke groups. Absent is a kit from before them: no track in a group, set explicitly as
    // TRIG is. A byte past the last group is damage and reads as none.
    for (int t = 0; t < kTracks; t++) kit.tracks[t].choke = 0;
    if (offset[10] != 0) {
        if (!r.seek(kHeaderBytes + offset[10])) return refuse(SerializeResult::malformed);
        for (int t = 0; t < kTracks; t++) kit.tracks[t].choke = choke_group_sanitized(r.u8());
        if (!r.ok()) return refuse(SerializeResult::truncated);
    }

    // The arp's settings. Absent is a kit from before them: all four 0 on every track, the arp
    // as it played before. A value past its table is damage and reads as 0.
    for (int t = 0; t < kTracks; t++) kit.tracks[t].arp = KitArp{};
    if (offset[11] != 0) {
        if (!r.seek(kHeaderBytes + offset[11])) return refuse(SerializeResult::malformed);
        for (int t = 0; t < kTracks; t++) {
            KitArp arp;
            for (int f = 0; f < kArpExtFields; f++) arp_ext_set(arp, f, r.u8());
            kit.tracks[t].arp = arp;
        }
        if (!r.ok()) return refuse(SerializeResult::truncated);
    }

    // The LFO layout (format decision C). Absent, or an older value, is a kit whose WAV and DST
    // are the old bands: each becomes the number it meant. A kit with no LFO section has them 0,
    // which is SIN and OFF either way.
    uint8_t lfo_layout = 0;
    if (offset[12] != 0) {
        if (!r.seek(kHeaderBytes + offset[12])) return refuse(SerializeResult::malformed);
        lfo_layout = r.u8();
        if (!r.ok()) return refuse(SerializeResult::truncated);
    }
    for (int t = 0; t < kTracks; t++) {
        uint8_t *params = kit.tracks[t].params;
        if (lfo_layout < kLfoLayoutNumbers) {
            params[kKitLfoWaveIndex] = kit_lfo_from_band(kKitLfoWaveIndex, params[kKitLfoWaveIndex]);
            params[kKitLfoDestIndex] = kit_lfo_from_band(kKitLfoDestIndex, params[kKitLfoDestIndex]);
        }
        // And past the last one is damage, read as the last.
        if (params[kKitLfoWaveIndex] > kKitLfoWaveMax) params[kKitLfoWaveIndex] = kKitLfoWaveMax;
        if (params[kKitLfoDestIndex] > kKitLfoDestMax) params[kKitLfoDestIndex] = kKitLfoDestMax;
    }

    // The chorus sends. Absent is a kit from before the chorus: no track sends to it.
    for (int t = 0; t < kTracks; t++) kit.tracks[t].chorus = 0;
    if (offset[13] != 0) {
        if (!r.seek(kHeaderBytes + offset[13])) return refuse(SerializeResult::malformed);
        for (int t = 0; t < kTracks; t++) kit.tracks[t].chorus = chorus_send_sanitized(r.u8());
        if (!r.ok()) return refuse(SerializeResult::truncated);
    }

    // The widths. Absent is a kit from before them: every track mono.
    for (int t = 0; t < kTracks; t++) kit.tracks[t].width = 0;
    if (offset[14] != 0) {
        if (!r.seek(kHeaderBytes + offset[14])) return refuse(SerializeResult::malformed);
        for (int t = 0; t < kTracks; t++) kit.tracks[t].width = width_sanitized(r.u8());
        if (!r.ok()) return refuse(SerializeResult::truncated);
    }

    // The SCN page. Absent is a kit from before it: no scan (kKitScnDefault), set explicitly for
    // the reason the LFO's section gives. MOD past the last mode is damage, read as the last. The
    // hole between OSC and SCN is never stored and always 0.
    for (int t = 0; t < kTracks; t++) {
        for (int p = kKitOscEnd; p < kKitScnFirst; p++) kit.tracks[t].params[p] = 0;
        for (int p = 0; p < kKitScnParams; p++) {
            kit.tracks[t].params[kKitScnFirst + p] = kKitScnDefault[p];
        }
    }
    if (offset[15] != 0) {
        if (!r.seek(kHeaderBytes + offset[15])) return refuse(SerializeResult::malformed);
        for (int t = 0; t < kTracks; t++) {
            for (int p = kKitScnFirst; p < kKitScnEnd; p++) {
                kit.tracks[t].params[p] = clamp_u8(r.u8(), 0, kit_param_max(kit.tracks[t].machine, p));
            }
        }
        if (!r.ok()) return refuse(SerializeResult::truncated);
    }

    // SLAP. Absent is a kit from before it: off, at the defaults KitTrack holds.
    for (int t = 0; t < kTracks; t++) {
        KitTrack &track = kit.tracks[t];
        track.slap = 0;
        track.slap_time = kSlapDefaultTime;
        track.slap_feedback = kSlapDefaultFeedback;
        track.slap_tone = kSlapDefaultTone;
    }
    if (offset[16] != 0) {
        if (!r.seek(kHeaderBytes + offset[16])) return refuse(SerializeResult::malformed);
        for (int t = 0; t < kTracks; t++) {
            KitTrack &track = kit.tracks[t];
            track.slap = slap_sanitized(r.u8());
            track.slap_time = slap_time_sanitized(r.u8());
            track.slap_feedback = slap_sanitized(r.u8());
            track.slap_tone = slap_sanitized(r.u8());
        }
        if (!r.ok()) return refuse(SerializeResult::truncated);
    }

    // LFO SLOW. Absent is a kit from before it: every LFO at x1. Its last byte is the drum
    // pages' generation, 0 where the section stops before it.
    uint8_t drum_pages = 0;
    for (int t = 0; t < kTracks; t++) kit.tracks[t].lfo_slow = 0;
    if (offset[17] != 0) {
        if (!r.seek(kHeaderBytes + offset[17])) return refuse(SerializeResult::malformed);
        for (int t = 0; t < kTracks; t++) kit.tracks[t].lfo_slow = lfo_slow_sanitized(r.u8());
        if (length[17] >= kKitLfoSlowWritten) drum_pages = r.u8();
        if (!r.ok()) return refuse(SerializeResult::truncated);
    }

    // The zones. Absent is a kit without any: every track plays its sample alone, set
    // explicitly for the reason the LFO's section gives. The section's own lengths are checked
    // against its declared length, so a count that runs past it is damage, not a read into the
    // next section. A record longer than this build's is a later build's: its extra bytes are
    // skipped, and zones past the 16th are a later build's longer list, skipped too. A zone with
    // an empty path is dropped and the ones after it close up.
    for (int t = 0; t < kTracks; t++) kit.tracks[t].zone_count = 0;
    if (offset[18] != 0) {
        const uint32_t section_end = kHeaderBytes + offset[18] + length[18];
        if (length[18] < kKitZonesHeadBytes + uint32_t(kTracks)) {
            return refuse(SerializeResult::malformed);
        }
        if (!r.seek(kHeaderBytes + offset[18])) return refuse(SerializeResult::malformed);
        const uint8_t tracks = r.u8();
        const uint32_t record = r.u8();
        if (tracks != uint8_t(kTracks) || record < kKitZoneRecordBytes) {
            return refuse(SerializeResult::malformed);
        }
        for (int t = 0; t < kTracks; t++) {
            KitTrack &track = kit.tracks[t];
            const uint8_t n = r.u8();
            if (!r.ok()) return refuse(SerializeResult::truncated);
            if (r.position() + uint32_t(n) * record > section_end) {
                return refuse(SerializeResult::malformed);
            }
            // More than 16 is a later build's longer list: this one plays the first 16.
            const int take = n < kZonesMax ? int(n) : kZonesMax;
            int kept = 0;
            for (int z = 0; z < take; z++) {
                KitZone &zone = track.zones[kept];
                read_path(r, zone.path);
                zone.start = r.u32();
                zone.end = r.u32();
                zone.level = zone_level_sanitized(int8_t(r.u8()));
                zone.tune = zone_tune_sanitized(int8_t(r.u8()));
                zone.mode = zone_mode_sanitized(r.u8());
                zone.choke = zone_choke_sanitized(r.u8());
                zone.gain = zone_gain_sanitized(r.u8());
                zone.flags = zone_flags_sanitized(r.u8());
                r.skip(record - kKitZoneRecordBytes);
                if (zone.path[0] != '\0') kept++;
            }
            r.skip(uint32_t(n - take) * record);
            if (!r.ok()) return refuse(SerializeResult::truncated);
            track.zone_count = uint8_t(kept);
            // Zone 1 is the track's sample (the writer put it in the track section too; this
            // makes the two agree whatever the file says).
            if (kept > 0) {
                for (int i = 0; i < kSamplePathBytes; i++) track.sample[i] = track.zones[0].path[i];
            }
        }
    }

    // SLC MAN's points. Absent is a kit without a MAN track: every track keeps section 4's
    // mode and no points, set explicitly for the reason the LFO's section gives. A count past 15
    // is a later build's longer list: the first 15 are taken. Points that are not ascending, or
    // a count with no file length, are damage, and the track stays AUTO.
    for (int t = 0; t < kTracks; t++) kit.tracks[t].slice_man = KitSliceMan{};
    if (offset[19] != 0) {
        const uint32_t section_end = kHeaderBytes + offset[19] + length[19];
        if (length[19] < 1 + uint32_t(kTracks) * 5) return refuse(SerializeResult::malformed);
        if (!r.seek(kHeaderBytes + offset[19])) return refuse(SerializeResult::malformed);
        if (r.u8() != uint8_t(kTracks)) return refuse(SerializeResult::malformed);
        for (int t = 0; t < kTracks; t++) {
            KitTrack &track = kit.tracks[t];
            const uint8_t n = r.u8();
            const uint32_t frames = r.u32();
            if (!r.ok()) return refuse(SerializeResult::truncated);
            if (r.position() + 4u * uint32_t(n) > section_end) {
                return refuse(SerializeResult::malformed);
            }
            KitSliceMan man;
            man.file_frames = frames;
            bool ascending = true;
            uint32_t last = 0;
            for (int i = 0; i < int(n); i++) {
                const uint32_t at = r.u32();
                if (i < kSliceManMax) man.at[i] = at;
                if (i > 0 && at <= last) ascending = false;
                last = at;
            }
            if (!r.ok()) return refuse(SerializeResult::truncated);
            man.count = uint8_t(n < kSliceManMax ? n : kSliceManMax);
            if (n > 0 && ascending && frames > 0 && last < frames) {
                track.slice_man = man;
                track.slice_mode = kSliceMan;
            }
        }
    }

    // A kit from v0.6.0 or older: written without SLAP's section, the first one added after
    // that release, which every later build writes. Two kinds of byte meant nothing then and
    // mean something now. v0.6.0 left the ASR, OSC and SCN bytes alone when a track switched
    // to KICK, SNARE or HAT, so a drum track that was once a synth still holds the synth's
    // envelope; those pages are now KICK's PNCH, CUT/TAIL and TAPS, SNARE's CLAP and HAT's CYM,
    // where 0 is the drum as it played. And WID was the POLY machines' alone; on a mono machine
    // it now widens the highs. Both go to 0, so the kit opens as v0.6.0 played it.
    if (offset[16] == 0) {
        for (int t = 0; t < kTracks; t++) {
            KitTrack &track = kit.tracks[t];
            const uint8_t m = track.machine;
            if (machine_is_kick(m) || machine_is_snare(m) || machine_is_hat(m)) {
                for (int p = kKitArpEnd; p < kKitAsrEnd; p++) track.params[p] = 0;
            }
            if (machine_is_kick(m)) {
                for (int p = kKitAsrEnd; p < kKitOscEnd; p++) track.params[p] = 0;
                for (int p = kKitScnFirst; p < kKitScnEnd; p++) track.params[p] = 0;
            }
            if (!machine_is_poly(m)) track.width = 0;
        }
    }
    // A kit from before a machine page's generation: each byte that page now reads goes back to
    // what the kit played (kit_page_upgrade).
    if (drum_pages < kKitPagesWritten) {
        for (int t = 0; t < kTracks; t++) {
            KitTrack &track = kit.tracks[t];
            for (int p = 0; p < kKitParams; p++) {
                track.params[p] = kit_page_upgrade(track.machine, p, track.params[p], drum_pages);
            }
        }
    }
    if (pages != nullptr) *pages = drum_pages;
    // MIX's four parameter bytes are the fields read above (no section of their own).
    for (int t = 0; t < kTracks; t++) kit_mix_to_params(kit.tracks[t]);
    return SerializeResult::ok;
}

// --- BANK_x.BIN -----------------------------------------------------------

uint32_t bank_bytes(const Project &project, int bank) {
    if (!project_index_valid(bank, 0)) return 0;
    uint32_t total = kHeaderBytes + kBankTableBytes;
    for (int slot = 0; slot < kPatternsPerBank; slot++) {
        total += pattern_bytes(project.patterns[bank][slot]);
    }
    return total;
}

SerializeResult bank_write(const Project &project, int bank, uint8_t *buffer, uint32_t capacity,
                           uint32_t *written) {
    if (written != nullptr) *written = 0;
    // There is no result for "no such bank", and serialize.hpp is not this module's to extend,
    // so an index no pattern exists at is reported as `malformed` -- the file that would have
    // been written does not add up.
    if (!project_index_valid(bank, 0)) return SerializeResult::malformed;

    const uint32_t total = bank_bytes(project, bank);
    if (buffer == nullptr || capacity < total) return SerializeResult::buffer_too_small;

    const Section sections[kBankSections] = {
        {kSectionBankPatterns, kBankPatternsOffset, total - kHeaderBytes - kBankTableBytes},
    };

    Writer w(buffer, capacity);
    write_container(w, kBankVersion, sections, kBankSections, total - kHeaderBytes);
    if (!w.ok() || w.size() != kHeaderBytes + kBankTableBytes) {
        return SerializeResult::buffer_too_small;
    }

    // `pattern_write` takes a buffer, not a cursor, so the patterns are written past the end of
    // what `w` has stored and the position is tracked here. `w` is used once more, for the CRC.
    uint32_t at = w.size();
    for (int slot = 0; slot < kPatternsPerBank; slot++) {
        uint32_t one = 0;
        const SerializeResult res =
            pattern_write(project.patterns[bank][slot], buffer + at, capacity - at, &one);
        // `bank_bytes` sized the buffer from the same patterns, so this cannot happen unless the
        // two disagree -- in which case the file must not be handed on as valid.
        if (res != SerializeResult::ok) return res;
        at += one;
    }
    if (at != total) return SerializeResult::buffer_too_small;

    return finish_container(w, buffer, total, written);
}

void bank_pages_upgrade(Project &project, int bank, uint8_t generation) {
    if (generation >= kKitPagesWritten || !project_index_valid(bank, 0)) return;
    for (int slot = 0; slot < kPatternsPerBank; slot++) {
        Pattern &pattern = project.patterns[bank][slot];
        for (int t = 0; t < kTracks; t++) {
            const uint8_t machine = project.kit.tracks[t].machine;
            for (const Step &step : pattern.tracks[t].steps) {
                if (step.lock_count == 0 || step.lock_first == kNoLock) continue;
                for (int k = 0; k < int(step.lock_count); k++) {
                    const int at = int(step.lock_first) + k;
                    if (at >= kLockPool) break;
                    Lock &lock = pattern.locks[at];
                    const int param = int(lock_param(lock.param));
                    if (!lock_is_range(lock.param)) {
                        lock.value = kit_page_upgrade(machine, param, lock.value, generation);
                    } else if (machine_is_kick(machine) && param == kKitArpEnd) {
                        // A width: half of it, and never 0, which is no range at all.
                        const uint8_t half = kit_page_upgrade(machine, param, lock.value, generation);
                        lock.value = half > 0 ? half : lock.value;
                    }
                }
            }
        }
    }
}

SerializeResult bank_read(Project &project, int bank, const uint8_t *buffer, uint32_t size,
                          int *refused) {
    // `refused` counts patterns the file held and this build would not take. A container-level
    // refusal leaves it at 0: the file failed, not a pattern in it, and the result says which.
    if (refused != nullptr) *refused = 0;
    if (!project_index_valid(bank, 0)) return SerializeResult::malformed;

    const auto refuse = [&project, bank](SerializeResult why) {
        // All 16 slots, for pattern_read's reason one level up: a refused load leaves empty
        // patterns rather than a bank that is half this file and half whatever was there before.
        for (int slot = 0; slot < kPatternsPerBank; slot++) {
            pattern_init(project.patterns[bank][slot]);
        }
        project.bank_dirty[bank] = false;
        return why;
    };

    const uint16_t wanted[kBankSections] = {kSectionBankPatterns};
    uint32_t offset[kBankSections] = {};
    uint32_t length[kBankSections] = {};
    const SerializeResult found =
        find_sections(buffer, size, kBankVersion, wanted, kBankSections, offset, length);
    if (found != SerializeResult::ok) return refuse(found);

    int damaged = 0;
    uint32_t at = kHeaderBytes + offset[0];
    uint32_t left = length[0];

    for (int slot = 0; slot < kPatternsPerBank; slot++) {
        // Where this pattern ends, from its own container header. `pattern_read` reports nothing
        // when it refuses, so the extent has to be known before it is called -- that is what
        // makes a refused pattern cost one slot instead of every slot after it.
        uint32_t one = 0;
        if (left >= kHeaderBytes) {
            Reader probe(buffer + at, left);
            probe.skip(8);   // magic, version, section count
            const uint32_t payload = probe.u32();
            if (probe.ok() && payload <= left - kHeaderBytes) one = kHeaderBytes + payload;
        }
        if (one == 0) {
            // The section ran out, or this pattern's header does not say where it ends. Either
            // way the patterns after it cannot be found, so this one and all of them are
            // refused rather than guessed at.
            for (int rest = slot; rest < kPatternsPerBank; rest++) {
                pattern_init(project.patterns[bank][rest]);
                damaged++;
            }
            break;
        }
        // Exactly this pattern's bytes, so nothing it reads can come from its neighbour.
        if (pattern_read(project.patterns[bank][slot], buffer + at, one) !=
            SerializeResult::ok) {
            damaged++;   // left empty by pattern_read, which never half fills one
        }
        at += one;
        left -= one;
    }

    // What is in RAM is now what is in the file, damaged slots included, so nothing here is
    // waiting to be saved. A refused slot stays clean on purpose: marking the bank dirty would
    // let the next save overwrite the damaged file and with it any chance of recovering it.
    project.bank_dirty[bank] = false;
    if (refused != nullptr) *refused = damaged;
    return SerializeResult::ok;
}

}  // namespace strata
