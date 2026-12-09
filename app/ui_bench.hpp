// BENCH (core/bench.hpp): SETUP's OK twice plays the factory cases and writes the unit's load
// figures to <data>/BENCH.TXT. Included inside class App (app/app.hpp), like the other ui_*.hpp.
//
// One step per update(), never a wait: the transport, the loads and the meter's hand-over all
// move between passes. The run, in order:
//
//   snapshot  an autosave (the user's project, unsaved edits and all), waited for
//   fresh     the factory project into RAM, then the case's pattern and moves, then PLAY
//   settle    one bar, not measured: the start and the first trigs are not the pattern's cost
//   measure   `bench_bars_` bars, every block into the engine's meter (Engine::bench_arm)
//   closing   the audio side lets go of the meter; its figures are copied; STOP; next case
//   restore   the file written, the user's project read back from the snapshot
//
// While it runs every input but CLR says BENCH: CLR STOPS, and CLR stops it: the cases done are
// written, the rest are SKIPPED, and the project comes back all the same. Saves are held back
// for the whole run (Storage::begin_bench), so the factory project never lands on the card.

    enum class BenchStep : uint8_t { off, snapshot, fresh, settle, measure, closing, restore };

    bool bench_running() const { return bench_step_ != BenchStep::off; }

    // SETUP's D: the bars measured per case.
    void bench_bars_delta(int delta) {
        bench_bars_ = bench_bars_clamp(bench_bars_ + delta);
        char *out = notice_buffer_;
        append(out, "BENCH ");
        append_number(out, uint32_t(bench_bars_));
        append(out, bench_bars_ == 1 ? " BAR" : " BARS");
        *out = 0;
        notice(notice_buffer_);
    }

    // The second OK (arm_card_action). Refused, with the reason, where a run could not be
    // honest: a running transport (stop first, which also autosaves), an outside clock (STRATA
    // could neither start nor time the cases), or no card for the snapshot and the file.
    void bench_start() {
        if (enaga::clock::running()) {
            notice("BENCH: STOP FIRST");
            return;
        }
        if (int(enaga::clock::source()) != ENAGA_CLOCK_INTERNAL) {
            notice("BENCH: EXT CLOCK");
            return;
        }
        if (!storage_.card_usable()) {
            notice("BENCH: NO CARD");
            return;
        }
        for (int i = 0; i < kBenchCases; i++) bench_results_[i] = BenchResult{};
        bench_case_ = 0;
        bench_tempo_tenths_ = 0;
        bench_saves_ = storage_.saves_done();
        storage_.request_autosave();
        bench_step_ = BenchStep::snapshot;
        notice_logged("BENCH STARTED");
    }

    // CLR while it runs. Whatever was measured is kept; a case cut off is not.
    void bench_stop() {
        if (bench_step_ == BenchStep::snapshot) {
            // Nothing is in RAM but the user's project yet: there is nothing to give back.
            bench_step_ = BenchStep::off;
            notice_logged("BENCH STOPPED");
            return;
        }
        if (bench_step_ == BenchStep::restore) return;      // on its way out already
        engine_.bench_disarm();
        if (enaga::clock::running()) enaga::clock::stop();
        bench_finish("BENCH STOPPED");
    }

    void service_bench() {
        switch (bench_step_) {
            case BenchStep::off:
                return;

            case BenchStep::snapshot: {
                if (!storage_.quiet()) return;
                if (storage_.saves_done() == bench_saves_) {
                    // The autosave did not land (a full or pulled card): without it there would
                    // be nothing to give back, so the run does not start.
                    bench_step_ = BenchStep::off;
                    notice_logged("BENCH: SAVE FAILED");
                    return;
                }
                storage_.begin_bench(storage_.last_save_auto());
                storage_.bench_fresh();
                bench_step_ = BenchStep::fresh;
                return;
            }

            case BenchStep::fresh: {
                if (!storage_.quiet()) return;
                const BenchCase &c = kBenchCaseList[bench_case_];
                // With the transport stopped every queue mode switches at once (Engine's
                // queue_pattern), and the edits below land on the pattern it switched to: the
                // ring keeps their order.
                post(Cmd::queue_pattern, 0, 0, 0, c.slot, uint8_t(QueueMode::immediate));
                if (c.ambient) {
                    // MIXER's DLY+ and REV+ push A: LONG and HALL (a byte of 64 or more).
                    post_delta(Cmd::set_sends, 0, 0, uint8_t(SendField::delay_mode), 120);
                    post_delta(Cmd::set_sends, 0, 0, uint8_t(SendField::reverb_mode), 120);
                }
                if (c.gen_all) {
                    // GEN ALL as the FUNC menu does it, with the track menu's starting knobs and
                    // the first variant, so every run writes the same parts. Written on the audio
                    // side (no post_generate): the switch to the case's pattern is still in the
                    // ring, so a copy taken here would be of the pattern before it, and the
                    // press's block is a bar before the meter arms.
                    Command command;
                    command.cmd = Cmd::generate_all;
                    command.a = uint8_t(kBenchGenDensity);
                    command.b = uint8_t(kBenchGenRange);
                    command.c = uint8_t(kBenchGenLeap);
                    command.d = 0;
                    command.u = 1;
                    post_command(command);
                }
                if (!enaga::clock::start()) {
                    // The source moved to an outside clock under the run.
                    bench_finish("BENCH: EXT CLOCK");
                    return;
                }
                bench_step_ = BenchStep::settle;
                return;
            }

            case BenchStep::settle:
                if (enaga::clock::position() < kTicksPerBar) return;
                engine_.bench_arm();
                bench_step_ = BenchStep::measure;
                return;

            case BenchStep::measure: {
                const uint32_t end = uint32_t(1 + bench_bars_) * kTicksPerBar;
                if (enaga::clock::position() < end) return;
                engine_.bench_disarm();
                bench_tempo_tenths_ = uint32_t(enaga::clock::state().tempo * 10.0f + 0.5f);
                bench_step_ = BenchStep::closing;
                return;
            }

            case BenchStep::closing: {
                if (!engine_.bench_stopped()) return;
                BenchResult &r = bench_results_[bench_case_];
                r = BenchResult::from(engine_.bench_meter());
                char line[40];
                bench_log_line(line, int(sizeof line), kBenchCaseList[bench_case_], r);
                enaga::log(line);
                enaga::clock::stop();
                bench_case_++;
                if (bench_case_ < kBenchCases) {
                    storage_.bench_fresh();
                    bench_step_ = BenchStep::fresh;
                } else {
                    bench_finish("BENCH DONE");
                }
                return;
            }

            case BenchStep::restore:
                if (!storage_.quiet()) return;
                bench_step_ = BenchStep::off;
                notice_logged(bench_message_);
                return;
        }
    }

    // The file, then the user's project back. `message` is said once the project is in.
    void bench_finish(const char *message) {
        bench_message_ = message;
        static char text[640];               // main context only; kept off the stack
        bench_report(text, int(sizeof text), bench_results_, device_name(enaga::system::device()),
                     strata_bench_cl6x() != 0 ? "CL6X" : "GCC", bench_bars_,
                     bench_tempo_tenths_ != 0 ? bench_tempo_tenths_ : 1300u,
                     l2hold_name(l2hold_.mode()));
        char path[ENAGA_FILE_PATH_MAX + 1];
        char *out = path;
        const char *end = path + sizeof path - 1;
        const char *folder = enaga::files::data_folder();
        while (*folder != '\0' && out < end) *out++ = *folder++;
        const char *name = "/BENCH.TXT";
        while (*name != '\0' && out < end) *out++ = *name++;
        *out = '\0';
        uint32_t bytes = 0;
        while (text[bytes] != '\0') bytes++;
        // Blocking, and small: one file of a few hundred bytes, as the settings are written.
        const int32_t wrote = enaga::files::save(path, text, bytes);
        if (wrote < 0) bench_message_ = "BENCH: WRITE FAILED";
        storage_.end_bench();
        bench_step_ = BenchStep::restore;
    }

    // Every input but CLR, while a run is on: said, not done (the probe audit's rule).
    bool bench_takes_key(int key, bool down) {
        if (!bench_running()) return false;
        if (!down) return true;
        if (key == ENAGA_KEY_CLR) {
            bench_stop();
            return true;
        }
        notice("BENCH: CLR STOPS");
        return true;
    }

    bool bench_takes_input() {
        if (!bench_running()) return false;
        notice("BENCH: CLR STOPS");
        return true;
    }

    // SETUP while a run is on: which case, how far, and what the cases done read.
    void draw_bench(enaga::Canvas &canvas) {
        char line[40];
        char *out = line;
        const int shown = bench_case_ < kBenchCases ? bench_case_ : kBenchCases - 1;
        append(out, "BENCH ");
        append_number(out, uint32_t(shown + 1));
        append(out, "/");
        append_number(out, uint32_t(kBenchCases));
        append(out, " ");
        append(out, kBenchCaseList[shown].name);
        *out = 0;
        canvas.text(0, 34, line, 15);

        out = line;
        if (bench_step_ == BenchStep::measure) {
            const uint32_t bar = enaga::clock::position() / kTicksPerBar;   // 1 is the first
            append(out, "BAR ");
            append_number(out, bar < 1u ? 1u : bar);
            append(out, "/");
            append_number(out, uint32_t(bench_bars_));
        } else if (bench_step_ == BenchStep::restore) {
            append(out, "LOADING BACK");
        } else if (bench_step_ == BenchStep::snapshot) {
            append(out, "SAVING");
        } else {
            append(out, "STARTING");
        }
        *out = 0;
        canvas.text(0, 46, line, 13);

        // The cases done: peak and mean, as the file has them.
        int y = 60;
        for (int i = 0; i < kBenchCases; i++) {
            const BenchResult &r = bench_results_[i];
            if (!r.done) continue;
            out = line;
            append(out, kBenchCaseList[i].name);
            append(out, " PK ");
            append_tenths(out, r.peak);
            append(out, " AV ");
            append_tenths(out, r.mean);
            *out = 0;
            paint::small_text(canvas.data(), 0, y, line, 12);
            y += 8;
        }
        paint::small_text(canvas.data(), 0, 113, "CLR STOPS", 10);
    }
