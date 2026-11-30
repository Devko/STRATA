// Resampling's capture buffer: the finished master, recorded for a fixed number of frames.
//
// docs/SPEC.md's eighth performance tool: "Record the master or one track for 1, 2, 4 or 8 bars
// to `/RECORD` as WAV, then load it into a SAMPLE or GRAIN track in one action." This file is
// only the recording. The file goes to the card from the main context (app/storage.cpp) and the
// loading back is the sample loader that already exists.
//
// ## What it records, and from where
//
// The FINISHED master: `Engine::process` taps it after the mixer, after the limiter and after
// beat repeat, which is what comes out of the box. dsp/repeat.hpp makes the same argument for
// where it sits, and a resample that did not include the repeat would surprise anyone who had
// just played one into the take.
//
// ## int16, in the audio path
//
// The buffer holds interleaved stereo int16, converted as it is written, rather than float
// converted later in the main context. Two reasons, and the second is the real one:
//
//   * **Half the memory.** 30 s of stereo float is 11.5 MiB; int16 is 5.76 MiB. That matters
//     against docs/SPEC.md's budget, where the sample region is already 64 MiB.
//   * **The main context does no pass at all.** <enaga/wav.hpp> writes a 16-bit header and these
//     bytes are already the payload, so a save is `files::save` over the buffer -- no conversion
//     pass over 5.76 MiB in the UI thread, and no second buffer to hold the result of one.
//
// The cost is a multiply, a clamp and a convert per sample in the audio path, which is the same
// arithmetic dsp/sample.cpp's reader already does per tap and far less than one voice.
//
// ## Why the length arrives in FRAMES
//
// `start(frames)` takes a frame count, not a number of bars and a tempo. The bar maths needs the
// tempo and the pattern's master length, which live in app/engine.cpp where the clock is -- the
// same division of labour as the rest of dsp/ (CLAUDE.md: a hot path takes `dt`, and the caller
// converts at control rate where the tempo is known). It also makes every test here exact.
//
// ## Bar alignment is the CALLER's job
//
// A take that is not bar-aligned does not loop, which is the whole point of recording a round
// number of bars. So the sequence is `arm(frames)` from the command, then `begin()` from the
// engine on the next bar line, then `process()` every block. This file deliberately does not
// know what a bar is; it only knows how to be armed and then to run for exactly as long as it
// was told.
//
// ## AUTO REC: a take that starts on the input's level
//
// `arm_auto` is the other way in (docs/DESIGN_NOTES.md, "AUTO REC"): no bar line, no transport.
// The take WAITS, and every block goes through a 20 ms pre-roll ring while its peak stays under
// the threshold. The first block whose peak reaches it starts the take: the ring first, oldest
// frame first, so a soft attack that began before the crossing is kept, then that block whole.
// A BARS take is then exactly its frames long, pre-roll included, so it still loops at the tempo.
// A FREE take runs until `finish()` (OK), until the input has stayed 6 dB under the threshold
// for 2 s, or until the buffer is full; then its tail past the last loud block is cut, keeping
// half a second, because the end of a FREE take is silence by definition.
#pragma once

#include <cstdint>

namespace strata {

// How long a take can be, in seconds.
//
// 30 s, and not an hour, because of the OTHER end of the round trip: app/storage.hpp's loader
// sizes `raw_` and `src_` from `kMaxSampleSeconds`, which is 30, and a take longer than that
// could be written to the card and then not loaded back into a track. A resample that cannot be
// resampled would be a strange feature. docs/SPEC.md's 8 bars fits in it above 64 BPM; below
// that the take is clamped and `clamped()` says so, rather than being silently short.
constexpr float kCaptureSeconds = 30.0f;

// AUTO REC's pre-roll, in frames: 20 ms at 48 kHz. Stereo int16, 3.75 KiB, allocated in init().
constexpr uint32_t kCapturePrerollFrames = 960;

class Capture {
public:
    // App::init only: takes the buffer. False if the allocation failed, which the app treats as
    // a failed init rather than carrying on without resampling.
    bool init(float sample_rate);

    // How many frames the buffer can hold, so the engine can report a clamp before it starts.
    uint32_t capacity() const { return capacity_; }

    // Ask for a take of `frames`, to begin at the next bar. Replaces any take that was armed but
    // not yet begun; refuses -- returning false and changing nothing -- while one is RUNNING, so
    // a second press cannot silently restart a take halfway through.
    //
    // `frames` is clamped to `capacity()`, and `clamped()` then reports it.
    //
    // `channels` is 2 for the master or the input, 1 for one track (a bounce: tracks are mono
    // until the pan, so a stereo take of one would be the same samples twice). Anything else is
    // refused. A mono take is written with `process_mono`, a stereo one with `process`.
    bool arm(uint32_t frames, int channels = 2);

    // AUTO REC: wait for the input, then take `frames` (a BARS take) or run FREE until
    // `finish()`, 2 s under the threshold or the full buffer. `threshold` is a linear peak, over
    // 0 and at most 1. Always stereo: it records the input. Refused as `arm` is, and for a
    // threshold out of range. A FREE take asks for the whole buffer and is never `clamped()`
    // for that; it is when it runs into the end of the buffer.
    bool arm_auto(uint32_t frames, float threshold, bool free);

    // Begin the armed take. The engine calls this on a bar line. No-op unless armed (an AUTO REC
    // take waits for its input, not for a bar).
    void begin();

    // Throw away whatever is armed or running. A stop, a pattern change or a card removal.
    void cancel();

    // End a running take where it is: a FREE take, stopped by OK (review 2026-11-30, proposal 6).
    // The take is done with what was written; one with nothing written is thrown away. An AUTO
    // REC FREE take has its silent tail cut; an AUTO REC BARS take runs its length. No-op unless
    // recording.
    void finish();

    // Append this block of the finished master. `master` is interleaved stereo, 2 * frames
    // floats, and is never modified -- a capture must not change what the user hears.
    //
    // The take ends by itself at the frame it was asked for, mid-block if that is where it
    // falls: the length is exact, because a loop that is a block too long clicks.
    void process(const float *master, int frames);
    // The same for a mono take: `frames` floats. Each does nothing for a take of the other width.
    void process_mono(const float *mono, int frames);

    // --- what the engine publishes and the card reads ---------------------

    bool armed() const { return state_ == State::armed; }
    bool waiting() const { return state_ == State::waiting; }   // AUTO REC, under the threshold
    bool auto_take() const { return auto_; }     // the take armed, running or done is AUTO REC
    bool free_take() const { return free_; }     // ... and FREE
    bool recording() const { return state_ == State::recording; }

    // A finished take, waiting to be written. Stays true until `release()`.
    bool done() const { return state_ == State::done; }

    // True when the last `arm` asked for more than the buffer holds. Sticky until the next arm,
    // because the screen has to be able to say so after the take rather than during it.
    bool clamped() const { return clamped_; }

    uint32_t frames() const { return written_; }       // frames captured so far, or in the take
    int channels() const { return channels_; }         // of the take armed, running or done
    uint32_t wanted() const { return wanted_; }        // frames the take will be, once begun

    // The take, as interleaved int16: `channels() * frames()` samples. Valid from the main context
    // only once `done()`, which is the same discipline a project save uses -- the audio side has
    // finished with it by then and nothing else writes it.
    const int16_t *data() const { return buffer_; }

    // The same memory lent to the master looper (dsp/looper.hpp), `capacity()` frames of stereo.
    // The engine keeps the two apart: the looper records only while this is idle, and an arm is
    // refused while the looper holds a loop. App::init only.
    int16_t *lend() { return buffer_; }

    // --- writing it as a WAV, without copying it ---------------------------
    //
    // The buffer reserves `kHeaderBytes` in FRONT of the audio, so the main context can write a
    // 44-byte WAV header there and hand the whole thing to `files::save` in one call. Without the
    // headroom a 5.76 MiB take would need either a second buffer of the same size or two
    // asynchronous writes and a state machine to sequence them -- for a file written once a take.
    // <enaga/wav.hpp> describes the same trick for its own streams ("Stream::create reserves
    // them"), so this is the house pattern rather than a new idea.
    static constexpr uint32_t kHeaderBytes = 44;

    // Where to write the header, and how many bytes the finished file is. Main context, once
    // `done()`; the audio side never touches the reserved bytes.
    uint8_t *file_base() { return base_; }
    uint32_t file_bytes() const { return kHeaderBytes + data_bytes(); }
    uint32_t data_bytes() const { return written_ * uint32_t(channels_) * 2u; }

    // The main context has finished with the take; the buffer is free to be armed again.
    void release();

private:
    enum class State : uint8_t { idle, armed, waiting, recording, done };

    void start_from_preroll();
    void end_free();

    uint8_t *base_ = nullptr;     // the allocation: kHeaderBytes, then the audio
    int16_t *buffer_ = nullptr;   // base_ + kHeaderBytes, as int16
    uint32_t capacity_ = 0;       // frames
    uint32_t wanted_ = 0;         // frames this take should be
    uint32_t written_ = 0;        // frames written so far
    State state_ = State::idle;
    uint8_t channels_ = 2;
    bool clamped_ = false;

    // AUTO REC.
    int16_t *preroll_ = nullptr;   // kCapturePrerollFrames of stereo, a ring
    uint32_t ring_pos_ = 0;        // the next frame written
    uint32_t ring_fill_ = 0;       // frames in it, up to kCapturePrerollFrames
    float threshold_ = 1.0f;       // linear peak that starts the take
    float quiet_ = 0.5f;           // 6 dB under it: what counts as silence for FREE
    uint32_t last_loud_ = 0;       // FREE: frames written up to the end of the last loud block
    uint32_t silence_frames_ = 0;  // FREE: this long under `quiet_` ends the take (2 s)
    uint32_t tail_frames_ = 0;     // FREE: kept after the last loud block (0.5 s)
    bool auto_ = false;
    bool free_ = false;
};

}  // namespace strata
