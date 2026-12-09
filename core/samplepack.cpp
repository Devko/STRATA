#include "samplepack.hpp"

namespace strata {

namespace {

// Appends `text` at out[*at], keeping room for the NUL. False when it would not fit.
bool put(char *out, int max, int *at, const char *text, int count = -1) {
    for (int i = 0; count < 0 ? text[i] != '\0' : i < count; i++) {
        if (*at + 1 >= max) return false;
        out[(*at)++] = text[i];
    }
    out[*at] = '\0';
    return true;
}

}  // namespace

bool sample_pack_path(char *out, int max, const char *data_folder, int pack) {
    if (max <= 0) return false;
    out[0] = '\0';
    if (pack < 0 || pack >= sample_pack_count() || data_folder == nullptr) return false;
    int at = 0;
    if (put(out, max, &at, data_folder) && put(out, max, &at, "/PACKS/") &&
        put(out, max, &at, sample_pack(pack).leaf)) {
        return true;
    }
    out[0] = '\0';
    return false;
}

bool sample_pack_dest(char *out, int max, int file, bool folder_only) {
    if (max <= 0) return false;
    out[0] = '\0';
    if (file < 0 || file >= sample_pack_file_count()) return false;
    const char *path = sample_pack_file(file).path;
    int length = 0;
    int last_slash = -1;
    for (; path[length] != '\0'; length++) {
        if (path[length] == '/') last_slash = length;
    }
    int at = 0;
    bool fits = put(out, max, &at, "/SAMPLES/");
    if (fits && !folder_only) {
        fits = put(out, max, &at, path);
    } else if (fits && last_slash < 0) {
        out[at - 1] = '\0';   // a file at the top: /SAMPLES itself
    } else if (fits) {
        fits = put(out, max, &at, path, last_slash);
    }
    if (!fits) out[0] = '\0';
    return fits;
}

}  // namespace strata
