// AUTO REC (docs/DESIGN_NOTES.md, "AUTO REC"): RESAMPLE's threshold on knob D, and the input
// meter's peak hold, CLIP latch and noise floor, which RESAMPLE and MIXER's IN page share.
//
// Core, so the arithmetic is host-tested without the screen: the threshold's steps and their
// linear peaks (no libm here, so a table), and a meter's memory over time from readings in
// thousandths of full scale (Status::input_peak) and the main context's milliseconds.
#pragma once

#include <cstdint>

namespace strata {

// The threshold: 0 is OFF (today's bar-aligned RESAMPLE), then 1-19 for -60 to -6 dB in 3 dB
// steps. -36 dB is index 9.
constexpr int kAutoRecSteps = 20;
constexpr int kAutoRecDefault = 9;

// The step's level in dB (0 for OFF, which has none), and its linear peak (0 for OFF).
int auto_rec_db(int index);
float auto_rec_gain(int index);
// The same peak in thousandths of full scale, as the meters read: what the mark is drawn at.
uint32_t auto_rec_milli(int index);

// A meter's memory: the highest reading of the last second, CLIP for 2 s after a reading at
// full scale, and the noise floor, which follows a falling reading at once and a rising one
// slowly (a sixteenth of the way a reading), so a hit does not lift it but a louder hum does.
struct MeterHold {
    uint32_t hold = 0;          // thousandths
    uint32_t hold_ms = 0;
    uint32_t clip_ms = 0;
    bool clipped = false;       // a clip seen at all since reset
    uint32_t noise = 0;         // the noise floor, thousandths
    bool started = false;

    void reset() { *this = MeterHold{}; }
    void update(uint32_t milli, uint32_t now_ms);
    bool clip(uint32_t now_ms) const { return clipped && uint32_t(now_ms - clip_ms) < 2000u; }
};

// What counts as clipping on a meter, in thousandths (the RESAMPLE meter's CLIP since #174).
constexpr uint32_t kMeterClipMilli = 990;

}  // namespace strata
