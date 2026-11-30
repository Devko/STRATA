// AUTO REC's threshold steps and the input meter's memory. core/autorec.hpp says what each is.
#include "autorec.hpp"

namespace strata {
namespace {

// 10^(dB/20) for -60, -57 ... -6 dB, worked out offline: core has no libm.
constexpr float kGain[kAutoRecSteps - 1] = {
    0.0010000f, 0.0014125f, 0.0019953f, 0.0028184f, 0.0039811f, 0.0056234f, 0.0079433f,
    0.0112202f, 0.0158489f, 0.0223872f, 0.0316228f, 0.0446684f, 0.0630957f, 0.0891251f,
    0.1258925f, 0.1778279f, 0.2511886f, 0.3548134f, 0.5011872f};

bool valid(int index) { return index >= 1 && index < kAutoRecSteps; }

}  // namespace

int auto_rec_db(int index) { return valid(index) ? -60 + 3 * (index - 1) : 0; }

float auto_rec_gain(int index) { return valid(index) ? kGain[index - 1] : 0.0f; }

uint32_t auto_rec_milli(int index) {
    // Rounded, never 0 for a real step: -60 dB is 1 thousandth.
    return valid(index) ? uint32_t(kGain[index - 1] * 1000.0f + 0.5f) : 0u;
}

void MeterHold::update(uint32_t milli, uint32_t now_ms) {
    if (!started || milli >= hold || uint32_t(now_ms - hold_ms) >= 1000u) {
        hold = milli;
        hold_ms = now_ms;
    }
    if (milli >= kMeterClipMilli) {
        clipped = true;
        clip_ms = now_ms;
    }
    if (!started || milli <= noise) {
        noise = milli;
    } else {
        noise += (milli - noise + 15u) / 16u;
    }
    started = true;
}

}  // namespace strata
