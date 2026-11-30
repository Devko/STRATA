// Resampling's capture buffer. dsp/capture.hpp says what it records, why it is int16, and why
// bar alignment is the caller's job.
#include "capture.hpp"

#include <cstddef>   // std::size_t, rather than relying on <cstdint> to drag it in

namespace strata {
namespace {

// Float to int16, the way dsp/sample.cpp's writer does it: scale by 32767 and clamp, so a master
// that has been through the limiter at exactly +/-1.0 lands on full scale rather than wrapping.
//
// Branch-free on purpose. This runs twice per frame of a take, which at 48 kHz is 96,000 times a
// second, and the C674x pays for a mispredicted branch (CLAUDE.md: hot loops use `?:`).
int16_t to_s16(float x) {
    const float scaled = x * 32767.0f;
    const float low = scaled < -32768.0f ? -32768.0f : scaled;
    const float high = low > 32767.0f ? 32767.0f : low;
    return int16_t(high);
}

// The block's peak, |x| over both channels, branch-free.
float block_peak(const float *x, uint32_t samples) {
    float m = 0.0f;
    for (uint32_t i = 0; i < samples; i++) {
        const float a = x[i] < 0.0f ? -x[i] : x[i];
        m = a > m ? a : m;
    }
    return m;
}

}  // namespace

bool Capture::init(float sample_rate) {
    const float rate = sample_rate > 1.0f ? sample_rate : 48000.0f;
    capacity_ = uint32_t(rate * kCaptureSeconds);
    if (capacity_ < 2u) capacity_ = 2u;

    // Interleaved stereo int16, with kHeaderBytes reserved in front for a WAV header: 5.76 MiB
    // at 48 kHz. Allocated once, here, as CLAUDE.md requires.
    //
    // `new uint8_t[]` and then a cast would not be enough -- int16 needs two-byte alignment and
    // kHeaderBytes is 44, which is even, so the audio starts aligned. Allocating as int16 and
    // offsetting by 22 of them says that in the type system instead of relying on the arithmetic.
    static_assert(kHeaderBytes % sizeof(int16_t) == 0,
                  "the reserved header must be a whole number of samples, or the audio after it "
                  "would be misaligned");
    const std::size_t reserved = kHeaderBytes / sizeof(int16_t);
    int16_t *allocation = new int16_t[reserved + 2u * std::size_t(capacity_)];
    if (allocation == nullptr) return false;
    base_ = reinterpret_cast<uint8_t *>(allocation);
    buffer_ = allocation + reserved;
    for (std::size_t i = 0; i < reserved + 2u * std::size_t(capacity_); i++) allocation[i] = 0;

    preroll_ = new int16_t[2u * kCapturePrerollFrames];
    if (preroll_ == nullptr) return false;
    for (uint32_t i = 0; i < 2u * kCapturePrerollFrames; i++) preroll_[i] = 0;
    silence_frames_ = uint32_t(rate * 2.0f);
    tail_frames_ = uint32_t(rate * 0.5f);

    wanted_ = 0;
    written_ = 0;
    state_ = State::idle;
    clamped_ = false;
    auto_ = false;
    free_ = false;
    return true;
}

bool Capture::arm(uint32_t frames, int channels) {
    // A take in flight is not interrupted. A second press on the resample key during a take
    // would otherwise throw away what had been recorded and start again from the next bar, which
    // is never what someone pressing it wants and is unrecoverable.
    if (state_ == State::recording) return false;

    // Nor is a finished take overwritten before the card has had it. `release()` is the main
    // context saying it is done, and until then this buffer is the take.
    if (state_ == State::done) return false;

    if (frames == 0u || buffer_ == nullptr) return false;
    if (channels != 1 && channels != 2) return false;
    channels_ = uint8_t(channels);

    clamped_ = frames > capacity_;
    wanted_ = clamped_ ? capacity_ : frames;
    written_ = 0;
    auto_ = false;
    free_ = false;
    state_ = State::armed;
    return true;
}

bool Capture::arm_auto(uint32_t frames, float threshold, bool free) {
    if (state_ == State::recording || state_ == State::done) return false;
    if (buffer_ == nullptr || preroll_ == nullptr) return false;
    if (!(threshold > 0.0f) || threshold > 1.0f) return false;
    if (!free && frames == 0u) return false;
    channels_ = 2;
    clamped_ = !free && frames > capacity_;
    wanted_ = free || frames > capacity_ ? capacity_ : frames;
    written_ = 0;
    threshold_ = threshold;
    quiet_ = threshold * 0.5f;
    last_loud_ = 0;
    ring_pos_ = 0;
    ring_fill_ = 0;
    auto_ = true;
    free_ = free;
    state_ = State::waiting;
    return true;
}

// The crossing: the ring into the take, oldest frame first. Never more than half a BARS take, so
// a take shorter than the pre-roll (a tempo near nothing) still has the crossing in it.
void Capture::start_from_preroll() {
    uint32_t n = ring_fill_;
    if (n > wanted_ / 2u) n = wanted_ / 2u;
    uint32_t from = (ring_pos_ + kCapturePrerollFrames - n) % kCapturePrerollFrames;
    for (uint32_t i = 0; i < n; i++) {
        buffer_[2u * i] = preroll_[2u * from];
        buffer_[2u * i + 1u] = preroll_[2u * from + 1u];
        from = from + 1u == kCapturePrerollFrames ? 0u : from + 1u;
    }
    written_ = n;
    last_loud_ = n;
    state_ = State::recording;
}

// A FREE take's end: everything after the last loud block past half a second goes.
void Capture::end_free() {
    const uint32_t keep = last_loud_ + tail_frames_;
    if (written_ > keep) written_ = keep;
    state_ = State::done;
}

void Capture::begin() {
    if (state_ != State::armed) return;
    // `arm` has already zeroed this and `armed` is only reachable through `arm`, so the line is
    // redundant today -- a mutation that removes it survives, and that is honest rather than a
    // missing test. It stays because "a take starts at frame 0" belongs to the function that
    // starts the take: the day something else arms a capture, the invariant is still here.
    written_ = 0;
    state_ = State::recording;
}

void Capture::finish() {
    if (state_ != State::recording) return;
    if (auto_) {                        // AUTO REC: FREE has its silent tail cut, BARS runs
        if (free_) end_free();          // its length
        return;
    }
    if (written_ == 0) {
        state_ = State::idle;
        return;
    }
    wanted_ = written_;
    state_ = State::done;
}

void Capture::cancel() {
    // Not `done`: a finished take belongs to the main context until it releases it, and a stop
    // or a pattern change must not pull a buffer out from under a save in progress.
    if (state_ == State::armed || state_ == State::waiting || state_ == State::recording) {
        state_ = State::idle;
        wanted_ = 0;
        written_ = 0;
        auto_ = false;
        free_ = false;
    }
}

void Capture::process(const float *master, int frames) {
    if (master == nullptr || frames <= 0 || channels_ != 2) return;

    // AUTO REC: under the threshold the block goes to the pre-roll ring; the first block that
    // reaches it starts the take, and is recorded whole below.
    float peak = 0.0f;
    if (state_ == State::waiting || (state_ == State::recording && free_)) {
        peak = block_peak(master, 2u * uint32_t(frames));
    }
    if (state_ == State::waiting) {
        if (peak >= threshold_) {
            start_from_preroll();
        } else {
            uint32_t pos = ring_pos_;
            for (int i = 0; i < frames; i++) {
                preroll_[2u * pos] = to_s16(master[2 * i]);
                preroll_[2u * pos + 1u] = to_s16(master[2 * i + 1]);
                pos = pos + 1u == kCapturePrerollFrames ? 0u : pos + 1u;
            }
            ring_pos_ = pos;
            const uint32_t fill = ring_fill_ + uint32_t(frames);
            ring_fill_ = fill > kCapturePrerollFrames ? kCapturePrerollFrames : fill;
            return;
        }
    }
    if (state_ != State::recording) return;

    uint32_t room = wanted_ - written_;
    uint32_t take = uint32_t(frames);
    if (take > room) take = room;      // the take ends on its exact frame, mid-block if need be

    int16_t *out = buffer_ + 2u * std::size_t(written_);
    for (uint32_t i = 0; i < take; i++) {
        out[2u * i] = to_s16(master[2u * i]);
        out[2u * i + 1u] = to_s16(master[2u * i + 1u]);
    }
    written_ += take;

    if (free_) {
        // FREE: a loud block moves the end of the music; 2 s under it, or the full buffer, ends
        // the take with its tail cut. Running into the buffer's end is the 30 s clamp.
        if (peak >= quiet_) last_loud_ = written_;
        if (written_ >= wanted_) {
            clamped_ = true;
            end_free();
        } else if (written_ - last_loud_ >= silence_frames_) {
            end_free();
        }
        return;
    }
    if (written_ >= wanted_) state_ = State::done;
}

void Capture::process_mono(const float *mono, int frames) {
    if (state_ != State::recording || mono == nullptr || frames <= 0 || channels_ != 1) return;

    const uint32_t room = wanted_ - written_;
    uint32_t take = uint32_t(frames);
    if (take > room) take = room;

    int16_t *out = buffer_ + std::size_t(written_);
    for (uint32_t i = 0; i < take; i++) out[i] = to_s16(mono[i]);
    written_ += take;

    if (written_ >= wanted_) state_ = State::done;
}

void Capture::release() {
    if (state_ != State::done) return;
    state_ = State::idle;
    auto_ = false;
    free_ = false;
    wanted_ = 0;
    written_ = 0;
}

}  // namespace strata
