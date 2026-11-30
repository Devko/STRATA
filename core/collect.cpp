#include "collect.hpp"

namespace strata {

namespace {

char upper(char c) { return c >= 'a' && c <= 'z' ? char(c - 'a' + 'A') : c; }

// FAT names compare without case, and so do these.
bool same_path(const char *a, const char *b) {
    for (int i = 0; i < kSamplePathBytes; i++) {
        if (upper(a[i]) != upper(b[i])) return false;
        if (a[i] == '\0') return true;
    }
    return true;
}

int length(const char *s) {
    int n = 0;
    while (s[n] != '\0') n++;
    return n;
}

void copy_path(char *to, const char *from) {
    int i = 0;
    for (; i < kSamplePathBytes - 1 && from[i] != '\0'; i++) to[i] = from[i];
    for (; i < kSamplePathBytes; i++) to[i] = '\0';
}

bool has_file(const KitTrack &track) {
    return track.zone_count > 0 ? track.zones[0].path[0] != '\0' : track.sample[0] != '\0';
}

// A plain track's one file as zone 1, so it has a record to carry the flag.
void make_one_zone(KitTrack &track) {
    if (track.zone_count > 0) return;
    KitZone &zone = track.zones[0];
    copy_path(zone.path, track.sample);
    zone.start = 0;
    zone.end = 0;
    zone.level = 0;
    zone.tune = 0;
    zone.mode = kZoneModeOne;
    zone.choke = 0;
    zone.gain = 0;
    zone.flags = 0;
    track.zone_count = 1;
}

int zones_of(const KitTrack &track) {
    return track.zone_count < kZonesMax ? track.zone_count : kZonesMax;
}

}  // namespace

const char *collect_leaf_of(const char *path) {
    const char *leaf = path;
    for (const char *p = path; *p != '\0'; p++) {
        if (*p == '/') leaf = p + 1;
    }
    return leaf;
}

bool collect_in_folder(const char *path, const char *folder) {
    int i = 0;
    for (; folder[i] != '\0'; i++) {
        if (upper(path[i]) != upper(folder[i])) return false;
    }
    // The folder itself, then a name in it: not a name that only starts the same.
    return path[i] == '/' && path[i + 1] != '\0';
}

bool collect_name(const char *source, int suffix, int max_chars, char *out, int out_bytes) {
    const char *leaf = collect_leaf_of(source);
    const int total = length(leaf);
    // The extension is the part from the last dot, when that is short enough to be one.
    int dot = -1;
    for (int i = 0; i < total; i++) {
        if (leaf[i] == '.') dot = i;
    }
    if (dot <= 0 || total - dot > 5) dot = total;
    const int ext = total - dot;

    char tail[8];
    int tail_n = 0;
    if (suffix >= 2) {
        tail[tail_n++] = '-';
        char digits[4];
        int d = 0;
        int v = suffix > 999 ? 999 : suffix;
        while (v > 0 && d < 4) {
            digits[d++] = char('0' + v % 10);
            v /= 10;
        }
        while (d > 0) tail[tail_n++] = digits[--d];
    }

    int stem = dot;
    const int room = (max_chars < out_bytes - 1 ? max_chars : out_bytes - 1);
    if (stem + tail_n + ext > room) stem = room - tail_n - ext;
    if (stem < 1) return false;

    int n = 0;
    for (int i = 0; i < stem; i++) out[n++] = leaf[i];
    for (int i = 0; i < tail_n; i++) out[n++] = tail[i];
    for (int i = 0; i < ext; i++) out[n++] = leaf[dot + i];
    out[n] = '\0';
    return true;
}

bool collect_join(const char *folder, const char *leaf, char *out) {
    const int f = length(folder);
    const int l = length(leaf);
    if (l == 0 || f + 1 + l + 1 > kSamplePathBytes) return false;
    int n = 0;
    for (int i = 0; i < f; i++) out[n++] = folder[i];
    out[n++] = '/';
    for (int i = 0; i < l; i++) out[n++] = leaf[i];
    while (n < kSamplePathBytes) out[n++] = '\0';
    return true;
}

int collect_plan(const Kit &kit, const char *own, CollectPlan &plan) {
    plan.count = 0;
    for (int t = 0; t < kTracks; t++) {
        const KitTrack &track = kit.tracks[t];
        const int zones = zones_of(track);
        const int records = zones > 0 ? zones : 1;
        for (int z = 0; z < records; z++) {
            const char *path = zones > 0 ? track.zones[z].path : track.sample;
            if (path[0] == '\0') continue;
            if (zones > 0 && (track.zones[z].flags & kZoneFlagLocal) != 0) continue;
            if (collect_in_folder(path, own)) continue;
            bool seen = false;
            for (int i = 0; i < plan.count && !seen; i++) seen = same_path(plan.source[i], path);
            if (seen || plan.count >= CollectPlan::kMax) continue;
            copy_path(plan.source[plan.count++], path);
        }
    }
    return plan.count;
}

int collect_mark(Kit &kit, const char *source, const char *copy) {
    int changed = 0;
    for (int t = 0; t < kTracks; t++) {
        KitTrack &track = kit.tracks[t];
        if (track.zone_count == 0) {
            if (track.sample[0] == '\0' || !same_path(track.sample, source)) continue;
            make_one_zone(track);
        }
        const int zones = zones_of(track);
        for (int z = 0; z < zones; z++) {
            KitZone &zone = track.zones[z];
            if ((zone.flags & kZoneFlagLocal) != 0 || !same_path(zone.path, source)) continue;
            copy_path(zone.path, copy);
            zone.flags = uint8_t(zone.flags | kZoneFlagLocal);
            changed++;
        }
        copy_path(track.sample, track.zones[0].path);
    }
    return changed;
}

int collect_adopt(Kit &kit, const char *own) {
    int changed = 0;
    for (int t = 0; t < kTracks; t++) {
        KitTrack &track = kit.tracks[t];
        if (track.zone_count == 0) {
            if (!collect_in_folder(track.sample, own)) continue;
            make_one_zone(track);
        }
        const int zones = zones_of(track);
        for (int z = 0; z < zones; z++) {
            KitZone &zone = track.zones[z];
            if ((zone.flags & kZoneFlagLocal) != 0 || !collect_in_folder(zone.path, own)) continue;
            zone.flags = uint8_t(zone.flags | kZoneFlagLocal);
            changed++;
        }
    }
    return changed;
}

int collect_rebase(Kit &kit, const char *folder, bool keep_local) {
    int changed = 0;
    for (int t = 0; t < kTracks; t++) {
        KitTrack &track = kit.tracks[t];
        const int zones = zones_of(track);
        for (int z = 0; z < zones; z++) {
            KitZone &zone = track.zones[z];
            if ((zone.flags & kZoneFlagLocal) == 0) continue;
            char path[kSamplePathBytes];
            // Always fits for a folder STRATA names (core/collect.hpp's caller sizes the names to
            // it); a path that would not keeps its old text rather than a cut one.
            if (collect_join(folder, collect_leaf_of(zone.path), path)) copy_path(zone.path, path);
            if (!keep_local) zone.flags = uint8_t(zone.flags & ~kZoneFlagLocal);
            changed++;
        }
        if (zones > 0) copy_path(track.sample, track.zones[0].path);
    }
    return changed;
}

bool collect_any_local(const Kit &kit) {
    for (int t = 0; t < kTracks; t++) {
        const KitTrack &track = kit.tracks[t];
        for (int z = 0; z < zones_of(track); z++) {
            if ((track.zones[z].flags & kZoneFlagLocal) != 0) return true;
        }
    }
    return false;
}

bool collect_track_local(const KitTrack &track) {
    return track.zone_count > 0 && (track.zones[0].flags & kZoneFlagLocal) != 0;
}

bool collect_resolve_path(const char *path, bool local, const char *own, char *out) {
    if (path[0] == '\0') return false;
    if (local && own != nullptr && own[0] != '\0') {
        return collect_join(own, collect_leaf_of(path), out);
    }
    copy_path(out, path);
    return true;
}

bool collect_resolve(const KitTrack &track, const char *own, char *out) {
    if (!has_file(track)) return false;
    return collect_resolve_path(track.zone_count > 0 ? track.zones[0].path : track.sample,
                                collect_track_local(track), own, out);
}

}  // namespace strata
