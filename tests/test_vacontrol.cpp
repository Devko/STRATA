// dsp/vacontrol.ti.c: the VA voice's control step against the C++ it replaced.
//
// strata_va_control exists for cl6x's sake and must not change a bit to get there. The C++ that
// VaVoice::run ran before the move is copied below as the reference, unchanged but for its
// member names, and both run side by side over glide and slide, accent, velocity, DRF, key
// tracking, the voice card spread, ACC, the resonance limiter, a changing LFO on TUN and ratio,
// LP24 or not, with and without a cache shared by two voices -- every output and every piece of
// state compared bit for bit after every step.
#include "check.hpp"

#include <cstring>

#include <enaga/dsp.hpp>

#include "va.hpp"
#include "vacontrol.h"

namespace {

using enaga::dsp::EnvelopeShape;
using enaga::dsp::SvfCoefficients;
using enaga::dsp::clamp;
using enaga::dsp::reciprocal;
using enaga::dsp::semitones;
using enaga::dsp::tan_pi;

// The cache as it was in C++ (dsp/va.hpp before the move).
struct OldCache {
    struct Entry {
        float fenv, vel, g, k;
        bool accent;
    };
    Entry entries[8] = {};
    int count = 0;
    int find(float fenv, bool accent, float vel) const {
        for (int i = 0; i < count; i++) {
            if (entries[i].fenv == fenv && entries[i].accent == accent && entries[i].vel == vel) {
                return i;
            }
        }
        return -1;
    }
    void add(float fenv, bool accent, float vel, float g, float k) {
        if (count >= 8) return;
        entries[count].fenv = fenv;
        entries[count].vel = vel;
        entries[count].accent = accent;
        entries[count].g = g;
        entries[count].k = k;
        count++;
    }
};

struct OldOut {
    float fenv, dt1, inv1, dt2, inv2, dt_sub, inv_sub, g;
    SvfCoefficients c1, c2;
};

// VaVoice's control state and step as they were (dsp/va.cpp, VaVoice::run, before the move).
struct OldVoice {
    enaga::dsp::Envelope fenv_;
    enaga_svf res{};
    float pitch_ = 60.0f, target_ = 60.0f, velocity_ = 1.0f;
    bool accent_ = false, slide_ = false;
    float sweep_charge_ = 0.0f, sweep_factor_ = 1.0f;
    uint32_t drift_rng_ = 1u;
    float drift1_ = 0.0f, drift2_ = 0.0f, aim1_ = 0.0f, aim2_ = 0.0f;
    int drift_left_ = 0;
    float cut_unit_ = 0.0f;
    float osc_pitch_ = 0.0f, osc_inv_rate_ = 0.0f, osc_ratio1_ = 0.0f, osc_ratio2_ = 0.0f;
    float track_ = 1.0f, track_pitch_ = -1000.0f, track_amount_ = 0.0f;
    float dt0_ = 0.0f, inv0_ = 0.0f, dt1_ = 0.0f, inv1_ = 0.0f, dt2_ = 0.0f, inv2_ = 0.0f;

    float drift_draw() {
        drift_rng_ ^= drift_rng_ << 13;
        drift_rng_ ^= drift_rng_ >> 17;
        drift_rng_ ^= drift_rng_ << 5;
        return float(int32_t(drift_rng_)) * (1.0f / 2147483648.0f);
    }

    OldOut step(const strata::VaSettings &s, OldCache *shared, bool lp24) {
        constexpr float kStageOneK = 1.414f;
        constexpr float kResLimitSq = 0.4f;
        constexpr float kResLimitDamp = 0.08f;
        constexpr int kDriftSteps = 96;
        constexpr float kDriftCoef = 0.0013f;
        constexpr float kMaxG = 6.3137515f;
        constexpr float kAccentCutSemis = 10.0f;
        constexpr float kAccentEnvScale = 1.5f;
        constexpr float kAccentMaxSemis = 18.0f;
        constexpr float kSweepSilent = 1e-4f;
        constexpr float kVelocityRef = 100.0f * (1.0f / 127.0f);
        constexpr float kVaKeyTrackPivot = 60.0f;

        const float coef = slide_ && s.slide_coef < s.glide_coef ? s.slide_coef : s.glide_coef;
        pitch_ += coef * (target_ - pitch_);
        EnvelopeShape shape;
        static_cast<enaga_envelope_shape &>(shape) = accent_ ? s.fenv_shape_accent : s.fenv_shape;
        const float fenv = fenv_.step(shape);
        const float pitch = pitch_ + s.pitch_mod;
        if (pitch != osc_pitch_ || s.inv_rate != osc_inv_rate_ || s.ratio1 != osc_ratio1_ ||
            s.ratio2 != osc_ratio2_) {
            osc_pitch_ = pitch;
            osc_inv_rate_ = s.inv_rate;
            osc_ratio1_ = s.ratio1;
            osc_ratio2_ = s.ratio2;
            const float hz = 440.0f * semitones(pitch - 69.0f);
            dt0_ = clamp(hz * s.inv_rate, 1e-5f, 0.45f);
            inv0_ = reciprocal(dt0_);
            if (s.ratio1 == 1.0f) {
                dt1_ = dt0_;
                inv1_ = inv0_;
            } else {
                dt1_ = clamp(dt0_ * s.ratio1, 1e-5f, 0.45f);
                inv1_ = reciprocal(dt1_);
            }
            dt2_ = clamp(dt0_ * s.ratio2, 1e-5f, 0.45f);
            inv2_ = reciprocal(dt2_);
        }
        float dt1 = dt1_;
        float inv1 = inv1_;
        float dt2 = dt2_;
        float inv2 = inv2_;
        float dt_sub = 0.5f * dt0_, inv_sub = 2.0f * inv0_;
        if (s.drift > 0.0f) {
            if (--drift_left_ <= 0) {
                aim1_ = drift_draw();
                aim2_ = drift_draw();
                drift_left_ = kDriftSteps;
            }
            drift1_ += kDriftCoef * (aim1_ - drift1_);
            drift2_ += kDriftCoef * (aim2_ - drift2_);
            const float a = s.drift * drift1_, b = s.drift * drift2_;
            dt1 *= 1.0f + a;
            inv1 *= 1.0f - a;
            dt2 *= 1.0f + b;
            inv2 *= 1.0f - b;
            dt_sub *= 1.0f + a;
            inv_sub *= 1.0f - a;
        }
        float g;
        float k;
        const float vel = s.vel_cut_semis * (velocity_ - kVelocityRef);
        const int hit = shared != nullptr ? shared->find(fenv, accent_, vel) : -1;
        if (hit >= 0) {
            g = shared->entries[hit].g;
            k = shared->entries[hit].k;
        } else {
            float semis = s.env_semis * fenv;
            if (accent_) {
                const float opened = semis * kAccentEnvScale + kAccentCutSemis;
                const float most = semis + kAccentMaxSemis;
                semis = opened < most ? opened : most;
            }
            semis += vel;
            const float cutoff = clamp(s.cutoff_hz * semitones(semis), 20.0f, 0.45f * s.rate);
            g = tan_pi(cutoff * s.inv_rate);
            k = s.k_res;
            if (shared != nullptr) shared->add(fenv, accent_, vel, g, k);
        }
        if (pitch_ != track_pitch_ || s.key_track != track_amount_) {
            track_pitch_ = pitch_;
            track_amount_ = s.key_track;
            const float above = pitch_ - kVaKeyTrackPivot;
            track_ = s.key_track > 0.0f && above > 0.0f ? semitones(s.key_track * above) : 1.0f;
        }
        if (track_ != 1.0f) {
            g *= track_;
            if (g > kMaxG) g = kMaxG;
        }
        if (s.cut_spread > 0.0f) {
            g *= 1.0f + s.cut_spread * cut_unit_;
            if (g > kMaxG) g = kMaxG;
        }
        if (s.sweep_semis > 0.0f) {
            const float aim = accent_ ? fenv : 0.0f;
            const float rate = aim > sweep_charge_ ? s.sweep_up : s.sweep_down;
            sweep_charge_ += rate * (aim - sweep_charge_);
            if (sweep_charge_ < kSweepSilent) sweep_charge_ = 0.0f;
            sweep_factor_ = sweep_charge_ > 0.0f ? semitones(s.sweep_semis * sweep_charge_) : 1.0f;
        } else {
            sweep_charge_ = 0.0f;
            sweep_factor_ = 1.0f;
        }
        if (sweep_factor_ != 1.0f) {
            g *= sweep_factor_;
            if (g > kMaxG) g = kMaxG;
        }
        const enaga_svf &st = res;
        const float level = st.s1 * st.s1 + st.s2 * st.s2;
        const float over = level - kResLimitSq;
        const float k_live = over > 0.0f ? k + kResLimitDamp * over : k;
        const SvfCoefficients c2 = SvfCoefficients::from_g(g, k_live);
        const SvfCoefficients c1 = lp24 ? SvfCoefficients::from_g(g, kStageOneK) : c2;
        return {fenv, dt1, inv1, dt2, inv2, dt_sub, inv_sub, g, c1, c2};
    }
};

bool same(float a, float b) { return std::memcmp(&a, &b, sizeof a) == 0; }

bool same_coefs(const enaga_svf_coefficients &a, const enaga_svf_coefficients &b) {
    return same(a.a1, b.a1) && same(a.a2, b.a2) && same(a.a3, b.a3) && same(a.k, b.k);
}

// Every field of the state and the step, bit for bit.
bool agree(const OldVoice &o, const OldOut &oo, const strata_va_ctl &v, const enaga_envelope &fenv,
           const strata_va_step &so) {
    return same(o.pitch_, v.pitch) && same(o.sweep_charge_, v.sweep_charge) &&
           same(o.sweep_factor_, v.sweep_factor) && o.drift_rng_ == v.drift_rng &&
           same(o.drift1_, v.drift1) && same(o.drift2_, v.drift2) && same(o.aim1_, v.aim1) &&
           same(o.aim2_, v.aim2) && o.drift_left_ == v.drift_left &&
           same(o.osc_pitch_, v.osc_pitch) && same(o.osc_inv_rate_, v.osc_inv_rate) &&
           same(o.osc_ratio1_, v.osc_ratio1) && same(o.osc_ratio2_, v.osc_ratio2) &&
           same(o.track_, v.track) && same(o.track_pitch_, v.track_pitch) &&
           same(o.track_amount_, v.track_amount) && same(o.dt0_, v.dt0) && same(o.inv0_, v.inv0) &&
           same(o.dt1_, v.dt1) && same(o.inv1_, v.inv1) && same(o.dt2_, v.dt2) &&
           same(o.inv2_, v.inv2) && o.fenv_.state_.stage == fenv.stage &&
           same(o.fenv_.state_.level, fenv.level) && o.fenv_.state_.held == fenv.held &&
           same(oo.fenv, so.fenv) && same(oo.dt1, so.dt1) && same(oo.inv1, so.inv1) &&
           same(oo.dt2, so.dt2) && same(oo.inv2, so.inv2) && same(oo.dt_sub, so.dt_sub) &&
           same(oo.inv_sub, so.inv_sub) && same(oo.g, so.g) && same_coefs(oo.c1, so.c1) &&
           same_coefs(oo.c2, so.c2);
}

}  // namespace

TEST(vacontrol_the_control_step_is_bit_exact_against_the_cpp_it_replaced) {
    constexpr float kRate = 48000.0f;
    constexpr float kControlRate = kRate / 16.0f;
    int compared = 0, failed = 0, hits = 0, limited = 0;
    // Twelve switches, each combination of them a run of 160 control steps through two voices.
    for (int combo = 0; combo < 4096; combo += 3) {
        const auto bit = [combo](int b) { return ((combo >> b) & 1) != 0; };
        strata::VaSettings s;
        s.rate = kRate;
        s.inv_rate = 1.0f / kRate;
        s.cutoff_hz = bit(0) ? 180.0f : 2200.0f;
        s.k_res = bit(1) ? -0.02f : 0.7f;
        s.env_semis = 48.0f;
        s.vel_cut_semis = bit(2) ? 24.0f : 0.0f;
        s.key_track = bit(3) ? 0.5f : 0.0f;
        s.sweep_semis = bit(4) ? 30.0f : 0.0f;
        s.sweep_up = 0.06f;
        s.sweep_down = 0.004f;
        s.glide_coef = bit(5) ? 0.05f : 1.0f;
        s.slide_coef = 0.02f;
        s.drift = bit(6) ? 0.008f : 0.0f;
        s.cut_spread = bit(7) ? 0.2f : 0.0f;
        s.ratio1 = bit(8) ? 1.003f : 1.0f;
        s.ratio2 = bit(8) ? 0.997f : 1.49f;
        s.fenv_shape = EnvelopeShape::make(0.0005f, 0.12f, bit(9) ? 0.3f : 0.0f, 0.04f, kControlRate);
        s.fenv_shape_accent = EnvelopeShape::make(0.0005f, 0.06f, 0.0f, 0.04f, kControlRate);
        const bool lp24 = bit(10);
        const bool sharing = bit(11);

        OldVoice old[2];
        strata_va_ctl ctl[2];
        enaga_envelope env[2];
        OldCache old_cache;
        strata::VaFilterCache cache;
        for (int vi = 0; vi < 2; vi++) {
            ctl[vi] = strata_va_ctl{};
            ctl[vi].pitch = old[vi].pitch_ = 48.0f;
            ctl[vi].target = old[vi].target_ = 48.0f + float(vi * 7);
            ctl[vi].velocity = old[vi].velocity_ = vi == 0 ? 100.0f / 127.0f : 0.4f;
            ctl[vi].sweep_factor = 1.0f;
            ctl[vi].track = 1.0f;
            ctl[vi].track_pitch = -1000.0f;
            ctl[vi].cut_unit = old[vi].cut_unit_ = vi == 0 ? -0.6f : 0.35f;
            ctl[vi].drift_rng = old[vi].drift_rng_ = 0x9E3779B9u * uint32_t(combo + vi + 1);
            old[vi].fenv_.gate_on(true);
            env[vi] = old[vi].fenv_.state_;
        }
        for (int step = 0; step < 160; step++) {
            if (step % 4 == 0) {
                old_cache.count = 0;
                cache.clear();
            }
            // Notes change, accent and slide come and go, the LFO and the rate move, and the
            // resonant stage's level crosses the limiter's knee.
            const bool accent = ((step / 20) & 1) != 0;
            const bool slide = ((step / 30) & 1) != 0;
            const float target = 40.0f + float((step / 25) * 5);
            s.pitch_mod = step % 7 == 0 ? 0.0f : 0.25f * float(step % 5);
            if (step == 90) s.inv_rate = 1.0f / 44100.0f;
            if (step == 120) {
                for (int vi = 0; vi < 2; vi++) {
                    old[vi].fenv_.gate_off();
                    env[vi].stage = old[vi].fenv_.state_.stage;
                }
            }
            for (int vi = 0; vi < 2; vi++) {
                old[vi].accent_ = accent;
                old[vi].slide_ = slide;
                old[vi].target_ = target + float(vi * 7);
                ctl[vi].accent = accent;
                ctl[vi].slide = slide;
                ctl[vi].target = old[vi].target_;
                const float r = 0.2f + 0.1f * float((step + vi) % 7);
                old[vi].res = {r, 0.3f * r};
                if (r * r * 1.09f > 0.4f) limited++;

                const OldOut oo = old[vi].step(s, sharing ? &old_cache : nullptr, lp24);
                strata_va_step so;
                const int before = cache.count;
                strata_va_control(&ctl[vi], &s, &env[vi], &old[vi].res, sharing ? &cache : nullptr,
                                  lp24 ? 1 : 0, &so);
                compared++;
                if (!agree(old[vi], oo, ctl[vi], env[vi], so)) failed++;
                if (sharing && cache.count == before && before < cache.kEntries) hits++;
            }
            if (cache.count != old_cache.count) failed++;
        }
    }
    CHECK_EQ(failed, 0);
    CHECK(compared > 100000);
    CHECK(limited > 1000);   // the limiter's branch ran
    CHECK(hits > 0);
}

// The C++ that was VaFilterCache's is the C lookup now: the same entries, the same misses.
TEST(vacontrol_the_shared_cache_finds_what_it_stored_and_stops_when_full) {
    strata::VaFilterCache cache;
    CHECK_EQ(cache.find(0.5f, false, 0.0f), -1);
    for (int i = 0; i < 10; i++) cache.add(float(i) * 0.1f, (i & 1) != 0, 0.0f, float(i), 1.0f);
    CHECK_EQ(cache.count, strata::VaFilterCache::kEntries);
    CHECK(cache.find(float(3) * 0.1f, true, 0.0f) >= 0);
    CHECK_EQ(cache.find(float(3) * 0.1f, false, 0.0f), -1);   // stored with accent
    CHECK_EQ(cache.find(float(9) * 0.1f, true, 0.0f), -1);    // never stored: full
    cache.clear();
    CHECK_EQ(cache.find(0.0f, false, 0.0f), -1);
}
