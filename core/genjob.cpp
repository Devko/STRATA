// GEN off the audio path. core/genjob.hpp has the hand-over and why a torn copy is safe.
#include "genjob.hpp"

#include <cstddef>

namespace strata {

void gen_job_run(GenJob &job) {
    job.after = job.before;
    if (job.all) {
        job.changed = generate_all(job.after, job.info, job.settings, job.variant);
        return;
    }
    const int track = job.track < kTracks ? int(job.track) : 0;
    job.changed = generate_track(job.after, track, job.info[track].type, job.settings, job.variant,
                                 gen_context(job.after, job.info, track))
                      ? 1
                      : 0;
}

namespace {

bool info_same(const GenTrackInfo &a, const GenTrackInfo &b) {
    return a.skip == b.skip && a.type == b.type && a.sub == b.sub && a.clp == b.clp &&
           a.opn == b.opn && a.slices == b.slices && a.zones == b.zones;
}

}  // namespace

bool gen_job_fits(const GenJob &job, bool all, int track, const GenSettings &settings,
                  uint32_t variant, const Pattern &live, const GenTrackInfo (&info)[kTracks]) {
    if (job.all != all || job.variant != variant) return false;
    if (!all && int(job.track) != track) return false;
    if (job.settings.density != settings.density || job.settings.range != settings.range ||
        job.settings.leap != settings.leap || job.settings.what != settings.what) {
        return false;
    }
    for (int t = 0; t < kTracks; t++) {
        if (!info_same(job.info[t], info[t])) return false;
    }
    return pattern_same(job.before, live);
}

// A word at a time through a type that may alias the pattern, as app/paint.cpp reads its pixels;
// the differences are ORed rather than branched on, so the loop has no exit to predict. The
// pattern is a whole number of words (alignof 4 from its seed), so no byte is left over.
bool pattern_same(const Pattern &a, const Pattern &b) {
    using Word = uint32_t __attribute__((may_alias));
    static_assert(sizeof(Pattern) % sizeof(Word) == 0, "a pattern is a whole number of words");
    static_assert(alignof(Pattern) >= alignof(Word), "and starts on one");
    constexpr size_t kWords = sizeof(Pattern) / sizeof(Word);
    const Word *x = reinterpret_cast<const Word *>(&a);
    const Word *y = reinterpret_cast<const Word *>(&b);
    uint32_t diff = 0;
    for (size_t i = 0; i < kWords; i++) diff |= x[i] ^ y[i];
    return diff == 0;
}

}  // namespace strata
