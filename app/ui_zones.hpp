// (Included inside class StrataApp; see app/app.hpp.)
//
    // --- ZONES: a SAMPLE track's zone list, from the track menu --------------------------------
    //
    // docs/DESIGN_NOTES.md, "Zones" (zones PR 3). The track menu's ZONES row opens it over the
    // menu, on the selected track: one row per zone (its number, which is its note from C4, its
    // MODE and its file), and under them the zone under the cursor: START, END, LVL, TUN, the note
    // that plays it, CHK and GAIN. The zone list is the main context's (KitTrack::zones): a sound
    // edit writes the record and posts Cmd::zone_set, which the sampler takes at once; a file edit
    // (add, replace, remove, move) goes through Storage, which loads the track again.
    //
    //   UP / DOWN       the zone; it plays (a BAR zone does not: nothing would stop it)
    //   FUNC + UP/DOWN  moves the zone up or down the list, which changes its note
    //   turn A / B      START / END, a 128th of the file a click; FUNC: a millisecond
    //   turn C          LVL, a dB a click; FUNC: GAIN, half a dB
    //   turn D          TUN, a semitone a click
    //   push A          MODE: ONE, LOOP, BAR 1, 2, 4, 8 (LEFT / RIGHT walk it too)
    //   push B          CHK: OFF, 1-4
    //   push C          PREP for this zone: trim and normalize it (app/ui_prep.hpp)
    //   push D          SAMPLES for this zone: OK there puts the file on it, FUNC + OK adds one
    //   CLR twice       removes the zone (CLR AGAIN: REMOVE 3)
    //   OK              back to the track menu's rows
    // A zone is added from SAMPLES with FUNC + OK (ui_browsers.hpp), on any SAMPLE track; the first
    // add on a one-file track makes that file zone 1.
    static constexpr int kZoneRowsShown = 5;
    static constexpr uint32_t kZoneFineFrames = 48;     // FUNC + turn A / B: a millisecond
    static constexpr uint32_t kZoneStepUnknown = 480;   // a click before the file's length is known

    bool zone_track() const {
        return engine_.machine_id(selected_) == uint8_t(MachineId::sample);
    }

    const KitTrack &zone_kit() const { return engine_.project().kit.tracks[selected_]; }

    int zone_count_now() const {
        const int n = zone_kit().zone_count;
        return n < kZonesMax ? n : kZonesMax;
    }

    // The frames of zone `z`'s file as loaded (the loader's layout for the track), 0 while that
    // is not known: loading, failed, or a layout from before the list changed.
    uint32_t zone_file_frames(int z) {
        const ZoneLayout &layout = engine_.zones_for_load(selected_);
        return z >= 0 && z < int(layout.count) && z < zone_count_now() ? layout.frames[z] : 0u;
    }

    static const char *zone_mode_name(uint8_t mode) {
        switch (mode) {
            case kZoneModeLoop: return "LOOP";
            case kZoneModeBar1: return "BAR1";
            case kZoneModeBar2: return "BAR2";
            case kZoneModeBar4: return "BAR4";
            case kZoneModeBar8: return "BAR8";
            default:            return "ONE";
        }
    }

    // Frames at 48 kHz as seconds in at most five characters: "1.250", "12.25", "123.4".
    static void append_zone_time(char *&out, uint32_t frames) {
        const uint32_t ms = frames / 48u;
        if (ms < 10000u) {
            append_number(out, ms / 1000u);
            *out++ = '.';
            append_padded(out, ms % 1000u, 3);
        } else if (ms < 100000u) {
            append_number(out, ms / 1000u);
            *out++ = '.';
            append_padded(out, (ms % 1000u) / 10u, 2);
        } else {
            append_tenths(out, ms / 100u);
        }
    }

    // GAIN in half dB as "+1.5" (or "0").
    static void append_half_db(char *&out, uint8_t gain) {
        if (gain == 0) {
            *out++ = '0';
            return;
        }
        *out++ = '+';
        append_number(out, uint32_t(gain / 2));
        *out++ = '.';
        *out++ = (gain & 1u) != 0 ? '5' : '0';
    }

    // The zone's note: C4 for zone 1, C#4 for zone 2 (core/zones.hpp, zone_for_note).
    static void append_zone_note(char *&out, int z) {
        const uint8_t note = uint8_t(60 + z);
        append(out, note_name(note));
        append_number(out, uint32_t(note_octave(note)));
    }

    // `keep`: the cursor stays where it was (back from SAMPLES); else it starts on zone 1.
    void open_zones(bool keep = false) {
        if (!zone_track()) {
            notice_logged("ZONES: SAMPLE ONLY");
            return;
        }
        zones_view_ = true;
        zone_remove_armed_ = -1;
        zone_clr_guard_ = false;
        if (!keep || zone_cursor_ >= zone_count_now()) zone_cursor_ = 0;
        char *out = notice_buffer_;
        append(out, "ZONES T");
        append_number(out, uint32_t(selected_ + 1));
        *out = 0;
        notice_logged(notice_buffer_);
    }

    void close_zones() {
        zone_preview_off();
        zones_view_ = false;
        zone_remove_armed_ = -1;
    }

    // Hear zone `z` as UP / DOWN lands on it: held until the cursor moves on or the list closes
    // (a LOOP zone would otherwise go on), and not a BAR zone, which nothing but a cut stops.
    void zone_preview(int z) {
        zone_preview_off();
        if (z < 0 || z >= zone_count_now()) return;
        if (zone_bars(zone_kit().zones[z].mode) != 0) return;
        const uint8_t note = uint8_t(60 + z);
        post(Cmd::trigger_note, uint8_t(selected_), 0, note, 100, 1);
        zone_preview_note_ = note;
        zone_preview_track_ = selected_;
    }

    void zone_preview_off() {
        if (zone_preview_note_ < 0) return;
        post(Cmd::release_note, uint8_t(zone_preview_track_), 0, uint8_t(zone_preview_note_));
        zone_preview_note_ = -1;
    }

    // "Z3 " and what changed, as a toast.
    void zone_notice(int z, const char *what, const char *tail = nullptr) {
        char *out = notice_buffer_;
        *out++ = 'Z';
        append_number(out, uint32_t(z + 1));
        *out++ = ' ';
        append(out, what);
        if (tail != nullptr) append(out, tail);
        *out = 0;
        notice(notice_buffer_);
    }

    // One field of the zone under the cursor: the record in the kit and the sampler's copy.
    void zone_write(ZoneField field, uint32_t value) {
        KitTrack &kit = engine_.project_for_load().kit.tracks[selected_];
        const bool as_file = zone_plays_as_file(kit);
        if (as_file && storage_.streaming(selected_)) {
            // A file too long for RAM streams, and a zone must fit in RAM: it stays the file.
            KitTrack trial = kit;
            if (zone_set_field(trial, zone_cursor_, field, value) && !zone_plays_as_file(trial)) {
                notice("FILE STREAMS: NO EDIT");
                return;
            }
        }
        if (!zone_set_field(kit, zone_cursor_, field, value)) return;
        // A one-zone track that played its file as is was loaded as the plain file, with no zone
        // in the sampler to take the field: the first edit that makes it a zone loads it as one.
        const bool reload = as_file && !zone_plays_as_file(kit) &&
                            engine_.zones_for_load(selected_).count == 0;
        Command command;
        command.cmd = Cmd::zone_set;
        command.track = uint8_t(selected_);
        command.step = uint8_t(zone_cursor_);
        command.a = uint8_t(field);
        command.u = zone_field(zone_sound(kit.zones[zone_cursor_]), field);
        post_command(command);
        if (reload) storage_.request_sample(selected_);
    }

    // A sound edit on a track with no zones has nothing to edit: says how to make one.
    bool zone_edit_target() {
        if (zone_cursor_ < zone_count_now()) return true;
        notice("ADD ZONES IN SAMPLES");
        return false;
    }

    void zone_step_mode(int delta) {
        if (!zone_edit_target()) return;
        uint8_t mode = zone_kit().zones[zone_cursor_].mode;
        if (delta > 0) {
            mode = zone_mode_next(mode);
        } else {
            mode = mode == 0 ? uint8_t(kZoneModes - 1) : uint8_t(mode - 1);
        }
        zone_write(ZoneField::mode, mode);
        zone_notice(zone_cursor_, zone_mode_name(mode));
    }

    void zone_step_choke() {
        if (!zone_edit_target()) return;
        const uint8_t group = zone_choke_next(zone_kit().zones[zone_cursor_].choke);
        zone_write(ZoneField::choke, group);
        char *out = notice_buffer_;
        *out++ = 'Z';
        append_number(out, uint32_t(zone_cursor_ + 1));
        append(out, " CHK ");
        if (group == 0) append(out, "OFF");
        else append_number(out, group);
        *out = 0;
        notice(notice_buffer_);
    }

    void on_zones_turn(int encoder, int delta) {
        if (delta == 0 || !zone_edit_target()) return;
        const KitZone &zone = zone_kit().zones[zone_cursor_];
        char text[24];
        char *out = text;
        switch (encoder) {
            case 0:
            case 1: {
                const uint32_t frames = zone_file_frames(zone_cursor_);
                uint32_t step = shift_ ? kZoneFineFrames
                                       : (frames > 0 ? (frames + 127u) / 128u : kZoneStepUnknown);
                if (step == 0) step = 1;
                const int32_t by = int32_t(step) * (delta < 0 ? -1 : 1) *
                                   (delta < 0 ? -delta : delta);
                if (encoder == 0) {
                    const uint32_t start = zone_start_moved(zone.start, by, frames);
                    zone_write(ZoneField::start, start);
                    append(out, "STA ");
                    append_zone_time(out, start);
                    *out++ = 'S';
                } else {
                    const uint32_t end = zone_end_moved(zone.end, by, frames);
                    zone_write(ZoneField::end, end);
                    append(out, "END ");
                    if (end == 0) {
                        append(out, "OF FILE");
                    } else {
                        append_zone_time(out, end);
                        *out++ = 'S';
                    }
                }
                break;
            }
            case 2:
                if (shift_) {
                    int gain = int(zone.gain) + delta;
                    gain = gain < 0 ? 0 : (gain > int(kZoneGainMax) ? int(kZoneGainMax) : gain);
                    zone_write(ZoneField::gain, uint32_t(gain));
                    append(out, "GAIN ");
                    append_half_db(out, uint8_t(gain));
                } else {
                    int level = int(zone.level) + delta;
                    level = level < kZoneLevelMin ? kZoneLevelMin
                                                  : (level > kZoneLevelMax ? kZoneLevelMax : level);
                    zone_write(ZoneField::level, uint32_t(uint8_t(int8_t(level))));
                    append(out, "LVL ");
                    append_signed(out, level);
                }
                append(out, "DB");
                break;
            case 3: {
                int tune = int(zone.tune) + delta;
                tune = tune < kZoneTuneMin ? kZoneTuneMin : (tune > kZoneTuneMax ? kZoneTuneMax : tune);
                zone_write(ZoneField::tune, uint32_t(uint8_t(int8_t(tune))));
                append(out, "TUN ");
                append_signed(out, tune);
                break;
            }
            default:
                return;
        }
        *out = 0;
        zone_notice(zone_cursor_, text);
    }

    void zone_remove_press() {
        const int count = zone_count_now();
        if (count == 0) {
            notice("NO ZONES TO REMOVE");
            return;
        }
        if (zone_remove_armed_ != zone_cursor_ ||
            uint32_t(last_ms_ - zone_remove_at_ms_) >= kSaveArmMs) {
            zone_remove_armed_ = zone_cursor_;
            zone_remove_at_ms_ = last_ms_;
            char *out = notice_buffer_;
            append(out, "CLR AGAIN: REMOVE ");
            append_number(out, uint32_t(zone_cursor_ + 1));
            *out = 0;
            notice(notice_buffer_);
            return;
        }
        zone_remove_armed_ = -1;
        zone_preview_off();
        const int removed = zone_cursor_;
        if (!storage_.request_zone_remove(selected_, removed)) return;
        if (zone_cursor_ >= zone_count_now() && zone_cursor_ > 0) zone_cursor_--;
        zone_notice(removed, "REMOVED");
        enaga::log("zone removed");
    }

    void zone_move_press(int step) {
        const int count = zone_count_now();
        const int to = zone_cursor_ + step;
        if (count < 2 || to < 0 || to >= count) {
            notice(count < 2 ? "ONE ZONE: NOTHING TO MOVE" : "AT THE END");
            return;
        }
        zone_preview_off();
        if (!storage_.request_zone_move(selected_, zone_cursor_, step)) return;
        zone_cursor_ = to;
        char *out = notice_buffer_;
        append(out, "MOVED TO ");
        append_number(out, uint32_t(to + 1));
        *out++ = ' ';
        append_zone_note(out, to);
        *out = 0;
        notice(notice_buffer_);
    }

    // The keys while ZONES is up; true when the key was its.
    bool on_zones_key(int key, bool down) {
        const bool push = key == ENAGA_KEY_PUSH_A || key == ENAGA_KEY_PUSH_B ||
                          key == ENAGA_KEY_PUSH_C || key == ENAGA_KEY_PUSH_D;
        const bool mine = push || key == ENAGA_KEY_OK || key == ENAGA_KEY_UP ||
                          key == ENAGA_KEY_DOWN || key == ENAGA_KEY_CLR ||
                          key == ENAGA_KEY_LEFT || key == ENAGA_KEY_RIGHT;
        if (!mine) return false;
        // FUNC + OK / CLR stay redo and undo, FUNC + push A / B / D the kill switches, and
        // FUNC + LEFT / RIGHT are free everywhere.
        if (shift_ && key != ENAGA_KEY_UP && key != ENAGA_KEY_DOWN) return false;
        if (!down) return true;
        if (key != ENAGA_KEY_CLR) {
            zone_remove_armed_ = -1;
            zone_clr_guard_ = false;
        } else if (zone_clr_guard_ && uint32_t(last_ms_ - zone_clr_guard_ms_) < kSaveArmMs) {
            // Still the run of CLRs that left PREP: no removal armed, and the run goes on.
            zone_clr_guard_ms_ = last_ms_;
            notice_logged("OK GOES BACK");
            return true;
        } else {
            zone_clr_guard_ = false;
        }
        const int count = zone_count_now();
        switch (key) {
            case ENAGA_KEY_OK:
                close_zones();
                notice_logged("TRACK MENU");
                break;
            case ENAGA_KEY_CLR:
                zone_remove_press();
                break;
            case ENAGA_KEY_UP:
            case ENAGA_KEY_DOWN: {
                const int step = key == ENAGA_KEY_UP ? -1 : 1;
                if (shift_) {
                    zone_move_press(step);
                    break;
                }
                if (count == 0) {
                    notice("ADD ZONES IN SAMPLES");
                    break;
                }
                zone_cursor_ = step_wrap(zone_cursor_, step, 0, count - 1);
                zone_preview(zone_cursor_);
                char *out = notice_buffer_;
                append(out, "ZONE ");
                append_number(out, uint32_t(zone_cursor_ + 1));
                *out++ = ' ';
                append_zone_note(out, zone_cursor_);
                *out = 0;
                notice(notice_buffer_);
                break;
            }
            case ENAGA_KEY_LEFT:
            case ENAGA_KEY_RIGHT:
                zone_step_mode(key == ENAGA_KEY_LEFT ? -1 : 1);
                break;
            case ENAGA_KEY_PUSH_A:
                zone_step_mode(1);
                break;
            case ENAGA_KEY_PUSH_B:
                zone_step_choke();
                break;
            case ENAGA_KEY_PUSH_C:
                if (count == 0) {
                    notice("ADD ZONES IN SAMPLES");
                    break;
                }
                zone_preview_off();
                open_prep(zone_cursor_, true);
                break;
            default:  // push D: SAMPLES for this zone
                zone_preview_off();
                open_samples_for_zone(count > 0 ? zone_cursor_ : -1);
                break;
        }
        return true;
    }

    // SAMPLES, opened by push D on ZONES: OK there puts the file on zone `zone` (or, with no
    // zones, on the track as ever), FUNC + OK adds one, and CLR at the top comes back here.
    void open_samples_for_zone(int zone) {
        const char *current = zone >= 0 ? zone_kit().zones[zone].path : nullptr;
        const int track = selected_;
        open_samples(current);
        zones_return_ = true;
        zone_target_ = zone;
        zone_target_track_ = track;
        enaga::log("zones samples");
    }

    // SAMPLES' CLR at the top, opened from ZONES: back to ZONES over GRID or KEYS.
    void return_to_zones() {
        zones_return_ = false;
        zone_target_ = -1;
        mode_ = samples_return_;
        leave_mode();
        if (!track_menu_screen()) {
            notice(mode_name(mode_));
            return;
        }
        track_menu_ = true;
        track_menu_mode_ = mode_;
        track_ok_held_ = false;
        open_zones(true);
    }

    void draw_zones(enaga::Canvas &canvas) {
        char line[40];
        const KitTrack &kit = zone_kit();
        const int count = zone_count_now();
        if (zone_cursor_ >= count) zone_cursor_ = count > 0 ? count - 1 : 0;
        if (count == 0) {
            // No zones: the one file, if any, and how to make zones of it.
            char *out = line;
            append(out, " - ");
            if (kit.sample[0] != '\0') append_shown(out, SampleList::name_of(kit.sample), 17);
            else append(out, "NO FILE");
            *out = 0;
            list_row(canvas, 0, 20, line, false, 9);
            canvas.text(0, 38, "NO ZONES. IN SAMPLES", 9);
            canvas.text(0, 47, "FUNC+OK ADDS A FILE", 9);
            canvas.text(0, 56, "AS THE NEXT ZONE.", 9);
        } else {
            int first = zone_cursor_ - kZoneRowsShown / 2;
            if (first > count - kZoneRowsShown) first = count - kZoneRowsShown;
            if (first < 0) first = 0;
            for (int row = 0; row < kZoneRowsShown && first + row < count; row++) {
                const int z = first + row;
                const bool here = z == zone_cursor_;
                char *out = line;
                *out++ = here ? '>' : ' ';
                if (z + 1 < 10) *out++ = ' ';
                append_number(out, uint32_t(z + 1));
                *out++ = ' ';
                const char *mode = zone_mode_name(kit.zones[z].mode);
                int width = 0;
                for (; mode[width] != '\0'; width++) *out++ = mode[width];
                for (; width < 5; width++) *out++ = ' ';      // ONE pads to LOOP's width
                append_shown(out, SampleList::name_of(kit.zones[z].path), 12);
                *out = 0;
                list_row(canvas, 0, 20 + row * 9, line, here, 9);
            }

            // The zone under the cursor.
            const KitZone &zone = kit.zones[zone_cursor_];
            const uint32_t frames = zone_file_frames(zone_cursor_);
            char *out = line;
            append(out, "STA ");
            append_zone_time(out, zone.start);
            append(out, " END ");
            if (zone.end != 0 && (frames == 0 || zone.end < frames)) append_zone_time(out, zone.end);
            else if (frames > 0) append_zone_time(out, frames);
            else append(out, "FILE");
            *out = 0;
            canvas.text(0, 67, line, 12);
            out = line;
            append(out, "LVL ");
            append_signed(out, zone.level);
            append(out, "  TUN ");
            append_signed(out, zone.tune);
            *out = 0;
            canvas.text(0, 76, line, 12);
            out = line;
            append_zone_note(out, zone_cursor_);
            append(out, " CHK ");
            if (zone.choke == 0) append(out, "-");
            else append_number(out, zone.choke);
            append(out, " GN ");
            append_half_db(out, zone.gain);
            *out = 0;
            canvas.text(0, 85, line, 12);
        }
        char *out = line;
        append(out, "T");
        append_number(out, uint32_t(selected_ + 1));
        append(out, " ZONES ");
        append_number(out, uint32_t(count));
        append(out, "/16  OK: BACK");
        *out = 0;
        paint::small_text(canvas.data(), 0, 97, line, 10);
        paint::small_text(canvas.data(), 0, 105, "A STA B END C LVL D TUN", 10);
        paint::small_text(canvas.data(), 0, 113, "PUSH A MODE B CHK C PREP D FILE", 10);
    }
