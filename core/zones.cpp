#include "zones.hpp"

namespace strata {

namespace {

void copy_path(char *to, const char *from) {
    int i = 0;
    for (; i < kSamplePathBytes - 1 && from[i] != '\0'; i++) to[i] = from[i];
    // Zeros to the end, as write_path does on the card: the path never carries the tail of an
    // older, longer one.
    for (; i < kSamplePathBytes; i++) to[i] = '\0';
}

bool same_path(const char *a, const char *b) {
    for (int i = 0; i < kSamplePathBytes; i++) {
        if (a[i] != b[i]) return false;
        if (a[i] == '\0') return true;
    }
    return true;
}

// The rule in zones.hpp: zone 1 is the sample. With no zones left the track has no file.
void sync_sample(KitTrack &track) {
    if (track.zone_count > 0) {
        copy_path(track.sample, track.zones[0].path);
    } else {
        copy_path(track.sample, "");
    }
}

}  // namespace

void zone_reset(KitZone &zone) {
    copy_path(zone.path, "");
    zone.start = 0;
    zone.end = 0;
    zone.level = 0;
    zone.tune = 0;
    zone.mode = kZoneModeOne;
    zone.choke = 0;
    zone.gain = 0;
    zone.flags = 0;
}

int zone_add(KitTrack &track, const char *path) {
    if (path == nullptr || path[0] == '\0') return -1;
    int length = 0;
    while (path[length] != '\0') length++;
    if (length + 1 > kSamplePathBytes) return -1;

    // The one file the track already plays becomes zone 1.
    if (track.zone_count == 0 && track.sample[0] != '\0') {
        zone_reset(track.zones[0]);
        copy_path(track.zones[0].path, track.sample);
        track.zone_count = 1;
    }
    if (track.zone_count >= kZonesMax) return -1;

    const int index = track.zone_count;
    zone_reset(track.zones[index]);
    copy_path(track.zones[index].path, path);
    track.zone_count = uint8_t(index + 1);
    sync_sample(track);
    return index;
}

bool zone_remove(KitTrack &track, int index) {
    if (index < 0 || index >= track.zone_count) return false;
    for (int z = index; z + 1 < track.zone_count; z++) track.zones[z] = track.zones[z + 1];
    track.zone_count = uint8_t(track.zone_count - 1);
    zone_reset(track.zones[track.zone_count]);
    sync_sample(track);
    return true;
}

bool zone_move(KitTrack &track, int index, int step) {
    if (step != -1 && step != 1) return false;
    const int other = index + step;
    if (index < 0 || index >= track.zone_count) return false;
    if (other < 0 || other >= track.zone_count) return false;
    const KitZone held = track.zones[index];
    track.zones[index] = track.zones[other];
    track.zones[other] = held;
    sync_sample(track);
    return true;
}

void zones_clear(KitTrack &track) {
    for (int z = 0; z < track.zone_count && z < kZonesMax; z++) zone_reset(track.zones[z]);
    track.zone_count = 0;
}

bool zone_make_one(KitTrack &track) {
    if (track.zone_count > 0 || track.sample[0] == '\0') return false;
    zone_reset(track.zones[0]);
    copy_path(track.zones[0].path, track.sample);
    track.zone_count = 1;
    return true;
}

bool zone_plays_as_file(const KitTrack &track) {
    if (track.zone_count != 1) return false;
    const ZoneSound sound = zone_sound(track.zones[0]);
    return sound.start == 0 && sound.end == 0 && sound.level == 0 && sound.tune == 0 &&
           sound.mode == kZoneModeOne && sound.choke == 0 && sound.gain == 0;
}

bool zones_same_files(const KitTrack &a, const KitTrack &b) {
    if (a.zone_count != b.zone_count) return false;
    if (zone_plays_as_file(a) != zone_plays_as_file(b)) return false;
    if (a.zone_count == 0) return same_path(a.sample, b.sample);
    for (int z = 0; z < a.zone_count && z < kZonesMax; z++) {
        if (!same_path(a.zones[z].path, b.zones[z].path)) return false;
    }
    return true;
}

void zones_copy(KitTrack &to, const KitTrack &from) {
    const int n = from.zone_count < kZonesMax ? from.zone_count : kZonesMax;
    for (int z = 0; z < n; z++) to.zones[z] = from.zones[z];
    for (int z = n; z < kZonesMax; z++) zone_reset(to.zones[z]);
    to.zone_count = uint8_t(n);
    if (n > 0) {
        sync_sample(to);
    } else {
        copy_path(to.sample, from.sample);
    }
}

bool zone_set_path(KitTrack &track, int index, const char *path) {
    if (index < 0 || index >= track.zone_count || index >= kZonesMax) return false;
    if (path == nullptr || path[0] == '\0') return false;
    int length = 0;
    while (path[length] != '\0') length++;
    if (length + 1 > kSamplePathBytes) return false;
    copy_path(track.zones[index].path, path);
    track.zones[index].flags = 0;          // another file: not the one collected, if it was
    sync_sample(track);
    return true;
}

uint32_t zone_field(const ZoneSound &sound, ZoneField field) {
    switch (field) {
        case ZoneField::start: return sound.start;
        case ZoneField::end:   return sound.end;
        case ZoneField::level: return uint32_t(uint8_t(sound.level));
        case ZoneField::tune:  return uint32_t(uint8_t(sound.tune));
        case ZoneField::mode:  return sound.mode;
        case ZoneField::choke: return sound.choke;
        case ZoneField::gain:  return sound.gain;
        default:               return 0;
    }
}

void zone_set_field(ZoneSound &sound, ZoneField field, uint32_t value) {
    switch (field) {
        case ZoneField::start: sound.start = value; break;
        case ZoneField::end:   sound.end = value; break;
        case ZoneField::level: sound.level = zone_level_sanitized(int8_t(uint8_t(value))); break;
        case ZoneField::tune:  sound.tune = zone_tune_sanitized(int8_t(uint8_t(value))); break;
        case ZoneField::mode:
            sound.mode = zone_mode_sanitized(value > 255u ? uint8_t(255) : uint8_t(value));
            break;
        case ZoneField::choke:
            sound.choke = zone_choke_sanitized(value > 255u ? uint8_t(255) : uint8_t(value));
            break;
        case ZoneField::gain:
            sound.gain = zone_gain_sanitized(value > 255u ? uint8_t(255) : uint8_t(value));
            break;
        default: break;
    }
}

bool zone_set_field(KitTrack &track, int index, ZoneField field, uint32_t value) {
    if (index < 0 || index >= track.zone_count || index >= kZonesMax) return false;
    KitZone &zone = track.zones[index];
    ZoneSound sound = zone_sound(zone);
    zone_set_field(sound, field, value);
    zone.start = sound.start;
    zone.end = sound.end;
    zone.level = sound.level;
    zone.tune = sound.tune;
    zone.mode = sound.mode;
    zone.choke = sound.choke;
    zone.gain = sound.gain;
    return true;
}

uint32_t zone_start_moved(uint32_t start, int32_t delta, uint32_t file_frames) {
    int64_t next = int64_t(start) + int64_t(delta);
    if (next < 0) next = 0;
    if (file_frames > 0 && next > int64_t(file_frames)) next = int64_t(file_frames);
    if (next > int64_t(UINT32_MAX)) next = int64_t(UINT32_MAX);
    return uint32_t(next);
}

uint32_t zone_end_moved(uint32_t end, int32_t delta, uint32_t file_frames) {
    if (file_frames == 0) return delta < 0 ? end : 0u;       // no length known: only "to the end"
    const int64_t from = end == 0 || end > file_frames ? int64_t(file_frames) : int64_t(end);
    int64_t next = from + int64_t(delta);
    if (next >= int64_t(file_frames)) return 0u;               // at or past the end: to the end
    if (next < 1) next = 1;
    return uint32_t(next);
}

ZoneSound zone_sound(const KitZone &zone) {
    ZoneSound sound;
    sound.start = zone.start;
    sound.end = zone.end;
    sound.level = zone_level_sanitized(zone.level);
    sound.tune = zone_tune_sanitized(zone.tune);
    sound.mode = zone_mode_sanitized(zone.mode);
    sound.choke = zone_choke_sanitized(zone.choke);
    sound.gain = zone_gain_sanitized(zone.gain);
    return sound;
}

int zone_for_note(int note, int count) {
    if (count <= 1) return 0;
    int zone = note - 60;
    while (zone < 0) zone += count;
    while (zone >= count) zone -= count;
    return zone;
}

void zone_window(const ZoneSound &sound, uint32_t file_frames, uint32_t &first, uint32_t &length) {
    first = 0;
    length = 0;
    if (sound.start >= file_frames) return;
    const uint32_t end = sound.end == 0 || sound.end > file_frames ? file_frames : sound.end;
    if (end <= sound.start) return;
    first = sound.start;
    length = end - sound.start;
}

}  // namespace strata
