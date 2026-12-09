// (Included inside class StrataApp; see app/app.hpp.)
//
    // --- the track menu: hold OK in GRID or KEYS ----------------------------------------------
    //
    // Everything that belongs to the selected track: GEN and EVOLVE (Roland, 2026-11-27), and
    // SPEED, PLAY, FREEZE and RELOAD SAMPLE (moved here from the FUNC menu, 2026-11-28). Opened
    // the way the pattern menu opens on PROJECT's slots: a hold of kTrackMenuHoldMs on OK in GRID
    // or KEYS with nothing held. A tap does what OK there always did, which is nothing, so the
    // hold costs no gesture. KEYS has it too (usability review, 2026-11-28): GEN on a melodic
    // track while playing the pads. In KEYS the pads stay the piano; the arrows are the menu's
    // while it is open.
    //
    // UP/DOWN or A pick a row, LEFT/RIGHT or B change it, OK runs an action row (and steps a
    // setting row forward, wrapping), CLR closes. A lower pad still selects the track, so one menu
    // walks GEN over a whole kit; the menu keeps its row between openings.
    //
    //   GENERATE      OK: a new part, one undo level (core/generate.hpp)
    //   TYPE          KICK, SNARE, HATS, PERC, MONO, POLY: this track's, saved in the project;
    //                 the machine's until one is chosen (Roland, 2026-11-29)
    //   DENSITY       0-100 in tens
    //   RANGE         1-3 octaves on MONO; on POLY 1 three-note chords, 2-3 four
    //   LEAP          0-100 in tens: how often the melody jumps; FILL on a drum type (SNARE's
    //                 fill, HATS' ratchets)
    //   WHAT          BOTH, RHYTHM, NOTES
    //   EVOLVE        OFF, 1, 2, 4, 8 loops: this track's (core/evolve.hpp)
    //   MODE          ORBIT or DRIFT, for every track
    //   MUTATION      which mutation EVOLVE plays: PERFORM's MUTATE setting, shared; MIX draws
    //                 a different one each turn
    //   AMOUNT        and how hard, also shared
    //   KEEP          OK: what plays becomes HOME, EVOLVE stops
    //   HOME          OK: back to HOME (one undo level), EVOLVE stops
    //   SPEED         the track's step speed (core/timing.hpp, kSpeedDisplayOrder)
    //   PLAY          its play mode: FWD, REV, PING, RND1-RND16
    //   FREEZE        OK freezes it for the bars on the row (LEFT/RIGHT: 1, 2, 4, 8), or gives
    //                 it back (dsp/frozen.hpp)
    //   RELOAD SAMPLE OK: load its sample again, the way back from a FAIL or a pulled card
    //   ZONES         OK: a SAMPLE track's zone list, to edit (app/ui_zones.hpp); the value is
    //                 how many zones it has
    //   PREP          OK: trim and normalize the track's file, zone 1 (app/ui_prep.hpp)
    //   CAPTURE       OK: what plays, launched lanes and all, into the first free slot of the
    //                 playing bank (Track Launch's CAPTURE, core/launch.hpp; U2, D4). Last, so
    //                 UP from GENERATE reaches it: it is the answer to READ ONLY
    static constexpr uint32_t kTrackMenuHoldMs = 500;
    enum class TrackRow : uint8_t { generate, type, density, range, leap, what, evolve, mode, kind,
                                    amount, keep, home, speed, play, freeze, sample, zones,
                                    prep, capture, count };
    static constexpr int kTrackRows = int(TrackRow::count);
    static constexpr int kTrackRowsShown = 9;

    static const char *track_row_name(TrackRow row) {
        switch (row) {
            case TrackRow::generate: return "GENERATE";
            case TrackRow::type:     return "TYPE";
            case TrackRow::density:  return "DENSITY";
            case TrackRow::range:    return "RANGE";
            case TrackRow::leap:     return "LEAP";
            case TrackRow::what:     return "WHAT";
            case TrackRow::evolve:   return "EVOLVE";
            case TrackRow::mode:     return "MODE";
            case TrackRow::kind:     return "MUTATION";
            case TrackRow::amount:   return "AMOUNT";
            case TrackRow::keep:     return "KEEP";
            case TrackRow::home:     return "HOME";
            case TrackRow::speed:    return "SPEED";
            case TrackRow::play:     return "PLAY";
            case TrackRow::freeze:   return "FREEZE";
            case TrackRow::capture:  return "CAPTURE";
            case TrackRow::zones:    return "ZONES";
            case TrackRow::prep:     return "PREP";
            default:                 return "RELOAD SAMPLE";
        }
    }

    // The rows in groups (the second review, 2026-11-30, proposal 8): the screen keys jump to the
    // first row of the group before or after, round, so no row is more than a few presses away.
    struct TrackGroup { TrackRow first; const char *name; };
    static constexpr TrackGroup kTrackGroups[] = {
        {TrackRow::generate, "GEN"}, {TrackRow::evolve, "EVOLVE"}, {TrackRow::speed, "PLAY"},
        {TrackRow::sample, "SAMPLE"}, {TrackRow::capture, "CAPTURE"}};
    static constexpr int kTrackGroupCount = int(sizeof kTrackGroups / sizeof kTrackGroups[0]);

    static int track_group_of(int row) {
        int group = 0;
        for (int g = 0; g < kTrackGroupCount; g++)
            if (row >= int(kTrackGroups[g].first)) group = g;
        return group;
    }

    // LEFT: the start of this group, or of the one before when already there; RIGHT: the next.
    void track_group_jump(int delta) {
        int group = track_group_of(track_menu_cursor_);
        if (delta > 0 || track_menu_cursor_ == int(kTrackGroups[group].first))
            group = (group + delta + kTrackGroupCount) % kTrackGroupCount;
        track_menu_cursor_ = int(kTrackGroups[group].first);
        notice(kTrackGroups[group].name);
    }

    // The screens the menu opens over, and draws in place of.
    bool track_menu_screen() const {
        return (mode_ == Mode::grid || mode_ == Mode::keys) && !step_page_;
    }

    bool track_ok_target() const {
        return track_menu_screen() && held_step_ < 0 && range_first_ < 0 && !shift_ &&
               !mutation_pending_;
    }

    // A row's name as the menu draws it: LEAP is FILL while the track's type is a drum's.
    const char *track_row_label(TrackRow row) const {
        if (row == TrackRow::leap && !gen_type_melodic(engine_.gen_type(selected_))) return "FILL";
        return track_row_name(row);
    }

    void track_row_value(TrackRow row, char *out) {
        switch (row) {
            case TrackRow::type:    append(out, gen_type_name(engine_.gen_type(selected_))); break;
            case TrackRow::density: append_number(out, uint32_t(gen_density_)); break;
            case TrackRow::range:
                append_number(out, uint32_t(gen_range_));
                append(out, " OCT");
                break;
            case TrackRow::leap:    append_number(out, uint32_t(gen_leap_)); break;
            case TrackRow::what:    append(out, gen_what_name(GenWhat(gen_what_))); break;
            case TrackRow::evolve:
                append(out, evolve_period_name(int(engine_.evolve_period(selected_))));
                break;
            case TrackRow::mode:    append(out, evolve_mode_name(evolve_mode_ui_)); break;
            case TrackRow::kind:    append(out, mutation_name(mutation_)); break;
            case TrackRow::amount:  append_number(out, uint32_t(mutate_amount_)); break;
            case TrackRow::speed:
                append(out, speed_name(Speed(engine_.pattern().tracks[selected_].speed)));
                break;
            case TrackRow::play:
                append(out, play_mode_name(PlayMode(engine_.pattern().tracks[selected_].play)));
                break;
            case TrackRow::freeze:
                // Frozen, recording its loop, or how many bars OK records.
                if (frozen(selected_)) {
                    append(out, "ON");
                } else if (storage_.freezing_track() == selected_) {
                    const uint8_t state =
                        engine_.status().resample_state.load(std::memory_order_relaxed);
                    append(out, state == 2u ? "REC" : "WAIT");
                } else {
                    append_number(out, uint32_t(kTakeBars[freeze_bars_index_]));
                    append(out, " BAR");
                }
                break;
            case TrackRow::prep:
                if (!zone_track()) *out++ = '-';
                break;
            case TrackRow::zones:
                if (!zone_track()) {
                    *out++ = '-';
                } else {
                    append_number(out, uint32_t(zone_count_now()));
                }
                break;
            case TrackRow::capture:
                // Where it goes: the playing bank.
                append(out, "TO ");
                *out++ = bank_letter(int(engine_.project().bank));
                break;
            default: break;
        }
        *out = 0;
    }

    // EVOLVE's shared settings to the engine: on every change here, and when PERFORM changes
    // the mutation or its amount, so EVOLVE always plays what the screens say.
    void post_evolve_config() {
        post(Cmd::evolve_config, 0, 0, uint8_t(evolve_mode_ui_), uint8_t(mutation_),
             uint8_t(mutate_amount_));
    }

    static int step_wrap(int value, int delta, int low, int high) {
        const int span = high - low + 1;
        return low + ((value - low + delta) % span + span) % span;
    }

    static int step_stop(int value, int delta, int low, int high) {
        const int next = value + delta;
        return next < low ? low : (next > high ? high : next);
    }

    // A setting row by `delta`; `wrap` is OK's forward step, which goes round.
    void track_row_change(int delta, bool wrap) {
        const TrackRow row = TrackRow(track_menu_cursor_);
        auto walk = [&](int value, int by, int low, int high) {
            return wrap ? step_wrap(value, by, low, high) : step_stop(value, by, low, high);
        };
        switch (row) {
            case TrackRow::type: {
                // Always goes round: six names, and the user's choice from here on.
                const int next = step_wrap(int(engine_.gen_type(selected_)), delta, 0,
                                           int(GenType::count) - 1);
                post(Cmd::gen_type, uint8_t(selected_), 0, uint8_t(1 + next));
                char *out = notice_buffer_;
                append(out, "TYPE T");
                append_number(out, uint32_t(selected_ + 1));
                *out++ = ' ';
                append(out, gen_type_name(GenType(next)));
                *out = 0;
                notice_logged(notice_buffer_);
                break;
            }
            case TrackRow::density: gen_density_ = walk(gen_density_, delta * 10, 0, 100); break;
            case TrackRow::range:   gen_range_ = walk(gen_range_, delta, kGenRangeMin, kGenRangeMax); break;
            case TrackRow::leap:    gen_leap_ = walk(gen_leap_, delta * 10, 0, 100); break;
            case TrackRow::what:
                gen_what_ = step_wrap(gen_what_, delta, 0, int(GenWhat::count) - 1);
                break;
            case TrackRow::evolve: {
                const int now = int(engine_.evolve_period(selected_));
                const int next = walk(now, delta, 0, kEvolvePeriods - 1);
                post_evolve_config();
                post(Cmd::evolve_set, uint8_t(selected_), 0, uint8_t(next));
                char *out = notice_buffer_;
                append(out, "EVOLVE T");
                append_number(out, uint32_t(selected_ + 1));
                *out++ = ' ';
                append(out, evolve_period_name(next));
                *out = 0;
                notice_logged(notice_buffer_);
                break;
            }
            case TrackRow::mode:
                evolve_mode_ui_ = EvolveMode(step_wrap(int(evolve_mode_ui_), delta, 0,
                                                       int(EvolveMode::count) - 1));
                post_evolve_config();
                break;
            case TrackRow::kind:
                mutation_ = Mutation(step_wrap(int(mutation_), delta, 0, int(Mutation::count) - 1));
                post_evolve_config();
                {
                    char *out = notice_buffer_;
                    append(out, "MUTATION ");
                    append(out, mutation_name(mutation_));
                    *out = 0;
                    notice_logged(notice_buffer_);
                }
                break;
            case TrackRow::amount:
                mutate_amount_ = walk(mutate_amount_, delta * 10, 0, 100);
                post_evolve_config();
                break;
            case TrackRow::speed: {
                // The arrows stop at the ends; OK's step goes round from the slowest.
                const uint8_t current = engine_.pattern().tracks[selected_].speed;
                const bool slowest =
                    uint8_t(kSpeedDisplayOrder[int(Speed::count) - 1]) == current;
                if (wrap && slowest) walk_speed(-int(Speed::count));
                else walk_speed(delta);
                break;
            }
            case TrackRow::play:
                walk_play(delta, wrap);
                break;
            case TrackRow::freeze: {
                // The length, 1, 2, 4 or 8 bars, as RESAMPLE's; it wraps.
                freeze_bars_index_ = step_wrap(freeze_bars_index_, delta, 0, kTakeBarChoices - 1);
                char *out = notice_buffer_;
                append(out, "FREEZE ");
                append_number(out, uint32_t(kTakeBars[freeze_bars_index_]));
                append(out, " BAR");
                *out = 0;
                notice(notice_buffer_);
                break;
            }
            default:
                break;
        }
    }

    void track_generate() {
        mark(GestureKind::paste, selected_, 0);
        Command command;
        command.cmd = Cmd::generate;
        command.track = uint8_t(selected_);
        command.a = uint8_t(gen_density_);
        command.b = uint8_t(gen_range_);
        command.c = uint8_t(gen_leap_);
        command.d = uint8_t(gen_what_);
        command.u = gen_variant_++;          // a new part each press
        post_generate(command);
        end_gesture();
        mutate_track_ = selected_;           // NOTHING TO MUTATE names this track if it did nothing
        char *out = notice_buffer_;
        append(out, "GEN T");
        append_number(out, uint32_t(selected_ + 1));
        *out++ = ' ';
        append(out, gen_type_name(engine_.gen_type(selected_)));
        *out++ = ' ';
        append(out, gen_what_name(GenWhat(gen_what_)));
        *out = 0;
        notice_logged(notice_buffer_);
    }

    void track_row_run() {
        switch (TrackRow(track_menu_cursor_)) {
            case TrackRow::generate:
                track_generate();
                break;
            case TrackRow::keep:
                post(Cmd::evolve_keep, uint8_t(selected_));
                notice_logged(engine_.evolve_period(selected_) != 0 ? "KEPT: EVOLVE OFF"
                                                                    : "EVOLVE IS OFF");
                break;
            case TrackRow::home:
                if (engine_.evolve_period(selected_) == 0) {
                    notice_logged("EVOLVE IS OFF");
                    break;
                }
                mark(GestureKind::paste, selected_, 0);
                post(Cmd::evolve_home, uint8_t(selected_));
                end_gesture();
                notice_logged("HOME: EVOLVE OFF");
                break;
            case TrackRow::freeze:
                // The menu stays open: the row shows WAIT, REC and ON as the take goes.
                toggle_freeze();
                break;
            case TrackRow::sample:
                // The one thing a user can do about a FAIL, and the only way back after a card
                // has been out.
                notice(storage_.request_sample(selected_) ? "LOADING" : "NO SAMPLE");
                break;
            case TrackRow::zones:
                open_zones();
                break;
            case TrackRow::prep:
                open_prep(0, false);
                break;
            case TrackRow::capture:
                // As a held OK on LAUNCH, into the playing bank: the audio side answers
                // CAPTURED or NO FREE SLOT IN BANK (service_launch). The menu stays.
                post(Cmd::launch_capture, uint8_t(engine_.project().bank));
                notice_logged("CAPTURING");
                break;
            default:
                track_row_change(+1, true);
                break;
        }
    }

    // True when the key was the menu's, or the OK hold's.
    bool on_track_menu_key(int key, bool down) {
        if (track_menu_ && prep_view_) return on_prep_key(key, down);
        if (track_menu_ && zones_view_) return on_zones_key(key, down);
        if (track_menu_) {
            const bool mine = key == ENAGA_KEY_OK || key == ENAGA_KEY_UP ||
                              key == ENAGA_KEY_DOWN || key == ENAGA_KEY_CLR ||
                              key == ENAGA_KEY_LEFT || key == ENAGA_KEY_RIGHT ||
                              key == ENAGA_KEY_SELECT_LEFT || key == ENAGA_KEY_SELECT_RIGHT;
            if (!mine || shift_) return false;  // F1 + OK / CLR stay redo and undo
            if (!down) return true;
            switch (key) {
                case ENAGA_KEY_SELECT_LEFT:
                case ENAGA_KEY_SELECT_RIGHT:
                    track_group_jump(key == ENAGA_KEY_SELECT_LEFT ? -1 : 1);
                    break;
                case ENAGA_KEY_CLR:
                    track_menu_ = false;
                    close_prep();
                    close_zones();
                    notice_logged(mode_ == Mode::keys ? "KEYS" : "GRID");
                    break;
                case ENAGA_KEY_UP:
                case ENAGA_KEY_DOWN:
                    track_menu_cursor_ = step_wrap(track_menu_cursor_,
                                                   key == ENAGA_KEY_UP ? -1 : 1, 0, kTrackRows - 1);
                    break;
                case ENAGA_KEY_LEFT:
                case ENAGA_KEY_RIGHT:
                    track_row_change(key == ENAGA_KEY_LEFT ? -1 : 1, false);
                    break;
                default:
                    track_row_run();
                    break;
            }
            return true;
        }
        if (key != ENAGA_KEY_OK) return false;
        if (down) {
            if (!track_ok_target()) return false;
            track_ok_held_ = true;
            track_ok_down_ms_ = last_ms_;
            return true;
        }
        if (track_ok_held_) {
            // A tap: OK in GRID and KEYS has no other job, so it says where the menu is
            // (usability review, 2026-11-28: the hold was only in the FUNC help's sixth page).
            track_ok_held_ = false;
            notice("HOLD OK: TRACK MENU");
            return true;
        }
        return false;
    }

    // update(): a held OK opens the menu, and leaving the screen it opened over closes it (GRID
    // to KEYS too: HOME twice is a screen change).
    void service_track_menu() {
        if (track_menu_ && (!track_menu_screen() || mode_ != track_menu_mode_)) track_menu_ = false;
        if (!track_menu_ && prep_view_) close_prep();
        if (!track_menu_ && zones_view_) close_zones();
        service_prep();
        service_zones();
        if (!track_ok_held_) return;
        if (!track_ok_target()) {
            track_ok_held_ = false;
            return;
        }
        if (uint32_t(last_ms_ - track_ok_down_ms_) < kTrackMenuHoldMs) return;
        track_ok_held_ = false;
        track_menu_ = true;
        track_menu_mode_ = mode_;
        close_prep();
        close_zones();
        post_evolve_config();
        char *out = notice_buffer_;
        append(out, "TRACK T");
        append_number(out, uint32_t(selected_ + 1));
        *out = 0;
        notice_logged(notice_buffer_);
    }

    void draw_track_menu(enaga::Canvas &canvas) {
        if (prep_view_) {
            draw_prep(canvas);
            return;
        }
        if (zones_view_) {
            draw_zones(canvas);
            return;
        }
        char line[40];
        char value[24];
        int first = track_menu_cursor_ - kTrackRowsShown / 2;
        if (first > kTrackRows - kTrackRowsShown) first = kTrackRows - kTrackRowsShown;
        if (first < 0) first = 0;
        for (int row = 0; row < kTrackRowsShown && first + row < kTrackRows; row++) {
            const int i = first + row;
            const bool here = i == track_menu_cursor_;
            char *out = line;
            *out++ = here ? '>' : ' ';
            append(out, track_row_label(TrackRow(i)));
            *out = 0;
            const int y = 20 + row * 9;
            list_row(canvas, 0, y, line, here, 9);
            track_row_value(TrackRow(i), value);
            int length = 0;
            while (value[length] != '\0') length++;
            if (length > 0) canvas.text(kFrameMeterX - length * 6, y, value, here ? 0 : 9);
        }
        char *out = line;
        append(out, "T");
        append_number(out, uint32_t(selected_ + 1));
        append(out, "  OK: RUN  CLR: BACK");
        *out = 0;
        paint::small_text(canvas.data(), 0, 105, line, 10);
        out = line;
        append(out, kTrackGroups[track_group_of(track_menu_cursor_)].name);
        append(out, "  SCREEN KEYS: GROUP");
        *out = 0;
        paint::small_text(canvas.data(), 0, 113, line, 10);
    }
