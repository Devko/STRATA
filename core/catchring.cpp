#include "catchring.hpp"

namespace strata {

void CatchRing::clear() {
    for (int t = 0; t < kCatchTracks; t++) clear_track(t);
}

void CatchRing::clear_track(int track) {
    if (track < 0 || track >= kCatchTracks) return;
    tracks_[track].next = 0;
    tracks_[track].count = 0;
}

void CatchRing::add(int track, const CatchHit &hit) {
    if (track < 0 || track >= kCatchTracks) return;
    Track &t = tracks_[track];
    t.hits[t.next] = hit;
    t.next = uint16_t(t.next + 1 >= kCatchHits ? 0 : t.next + 1);
    if (t.count < kCatchHits) t.count++;
}

const CatchHit &CatchRing::at(const Track &t, int age) const {
    int index = int(t.next) - 1 - age;
    if (index < 0) index += kCatchHits;
    return t.hits[index];
}

int CatchRing::latest_held(int track, uint8_t note) const {
    if (track < 0 || track >= kCatchTracks) return -1;
    const Track &t = tracks_[track];
    for (int age = 0; age < t.count; age++) {
        const CatchHit &h = at(t, age);
        if (h.note != note) continue;
        // The newest press of this note: still waiting for its key, or already measured.
        return h.held && !h.has_length ? age : -1;
    }
    return -1;
}

bool CatchRing::find_held(int track, uint8_t note, Stamp &down) const {
    const int age = latest_held(track, note);
    if (age < 0) return false;
    down = at(tracks_[track], age).down;
    return true;
}

void CatchRing::set_length(int track, uint8_t note, uint8_t length_index) {
    const int age = latest_held(track, note);
    if (age < 0) return;
    Track &t = tracks_[track];
    int index = int(t.next) - 1 - age;
    if (index < 0) index += kCatchHits;
    t.hits[index].length = length_index;
    t.hits[index].has_length = true;
}

int CatchRing::window(int track, uint32_t origin, uint32_t from, uint32_t to, CatchHit *out,
                      int max) const {
    if (track < 0 || track >= kCatchTracks) return 0;
    const Track &t = tracks_[track];
    int n = 0;
    for (int age = t.count - 1; age >= 0 && n < max; age--) {
        const CatchHit &h = at(t, age);
        if (h.origin != origin || h.hit.tick < from || h.hit.tick > to) continue;
        out[n++] = h;
    }
    return n;
}

int CatchRing::count(int track) const {
    return track < 0 || track >= kCatchTracks ? 0 : tracks_[track].count;
}

uint32_t catch_window_start(uint32_t now, uint32_t loop_ticks) {
    if (loop_ticks == 0) return 0;
    const uint32_t pass_start = now - now % loop_ticks;
    return pass_start >= loop_ticks ? pass_start - loop_ticks : 0;
}

}  // namespace strata
