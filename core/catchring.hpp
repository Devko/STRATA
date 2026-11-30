// CATCH: what was played on the pads, KEYS or MIDI IN while REC was off, kept so one press can
// write it into the pattern afterwards (the second review's proposal 12, option A, Roland
// 2026-11-30). The classic retrospective record: play, and when it was good, keep it.
//
// The UI stamps every note it would have recorded (app/ui_lights.hpp, record_note) and, with REC
// off, hands the stamp here instead of to the engine. A ring per track holds the last
// kCatchHits; CATCH then takes the ones from the start of the pass before the current one to
// now (catch_window_start) and posts them exactly as a live take would have: the same
// quantize, the same step, the same micro-timing, the same LEN from the key's hold.
//
// Stamps are the pattern's own ticks (the clock less a count-in, less where the pattern
// started), with that origin kept beside each hit: a hit from before a pattern switch or a
// chain entry belongs to another pattern and is never caught into this one.
//
// Fixed arrays, no allocation: 8 tracks x 256 hits x 32 bytes is 64 KiB, part of the app.
#pragma once

#include "record.hpp"

#include <cstdint>

namespace strata {

constexpr int kCatchHits = 256;      // per track: two passes of 64 steps with chords to spare
constexpr int kCatchTracks = 8;
// The most notes one CATCH writes: each posts a hit and a LEN, and the command ring is 256.
constexpr int kCatchMostNotes = 96;

struct CatchHit {
    Stamp hit;              // where it was played, the pad latency taken off (stamp_back)
    Stamp down;             // the raw press, on the clock less the count-in: the hold's start
    uint32_t origin = 0;    // the pattern's origin when it was played
    uint8_t note = 0;
    uint8_t velocity = 0;
    uint8_t roll = 0;       // a NOTE RPT roll's ratchet byte, 0 for a plain hit
    uint8_t length = 0;     // held_length_index once the key came up, if `held`
    bool held = false;      // the note has a key-up to wait for, which gives it a LEN
    bool has_length = false;
};

class CatchRing {
public:
    void clear();
    void clear_track(int track);

    // A note played with REC off. The oldest hit of the track gives way when the ring is full.
    void add(int track, const CatchHit &hit);

    // The key of the latest caught `note` on `track` that is still held came up: its LEN.
    // Returns the hit's down stamp through `down` so the caller can measure; false if none.
    bool find_held(int track, uint8_t note, Stamp &down) const;
    void set_length(int track, uint8_t note, uint8_t length_index);

    // The track's hits on `origin` at or after tick `from` (and not after `to`), oldest first,
    // into `out` (at most `max`). Returns how many.
    int window(int track, uint32_t origin, uint32_t from, uint32_t to, CatchHit *out, int max) const;

    int count(int track) const;

private:
    struct Track {
        CatchHit hits[kCatchHits];
        uint16_t next = 0;      // where the next hit goes
        uint16_t count = 0;     // how many are held, up to kCatchHits
    };
    Track tracks_[kCatchTracks];

    const CatchHit &at(const Track &t, int age) const;   // 0 = the newest
    int latest_held(int track, uint8_t note) const;      // its age, or -1
};

// Where CATCH starts on a track whose loop is `loop_ticks` long, at pattern tick `now`: the start
// of the pass before the one playing, so a whole loop is caught even just after the wrap. 0 in
// the first two passes.
uint32_t catch_window_start(uint32_t now, uint32_t loop_ticks);

}  // namespace strata
