// (Included inside class StrataApp; see app/app.hpp.)
//
    // --- PREP: trim and normalize one file of a SAMPLE track, over the track menu --------------
    //
    // docs/DESIGN_NOTES.md, "Prep". Opened from the track menu's PREP row (the track's file, zone
    // 1) or with push C on ZONES (the zone under the cursor). It edits the zone record's START,
    // END and GAIN, which the sampler already plays (core/zones.hpp, zone_window): the file on the
    // card is never touched. A plain track becomes one zone, which plays exactly as the file did
    // (core/zones.hpp, zone_make_one), so it has a record to hold the trim.
    //
    //   turn A / B      START / END, a column of the view a click, onto the nearest zero
    //                   crossing within 1 ms (FUNC: no snap)
    //   turn C          ZOOM: the whole file, x4, x16, x64, x256 around the marker moved last
    //                   (LEFT / RIGHT too)
    //   turn D          GAIN, half a dB a click, 0 to +48 dB
    //   push A / B      START to the first sound, END past the last (above -50 dBFS)
    //   push C          hear the zone, held until push C again or PREP closes
    //   push D          NORM: GAIN so the window peaks at -1 dBFS; again, GAIN back to 0
    //   UP / DOWN       the zone before or after, on a track with zones
    //   OK / CLR        back where PREP was opened from
    // The edits are the main context's, through ZONES' zone_write (Cmd::zone_set): no reload,
    // except the first edit of a one-zone track that loaded as its plain file.
    static constexpr int kPrepColumns = 120;
    static constexpr int kPrepMid = 57, kPrepAmp = 25;

    // The PCM PREP edits, or false (loading, failed, streamed, no file).
    bool prep_pcm(PrepPcm &pcm) const { return storage_.zone_pcm(prep_track_, prep_zone_, pcm); }

    const KitZone &prep_zone_record() const {
        return engine_.project().kit.tracks[prep_track_].zones[prep_zone_];
    }

    // END as a frame: 0 is the end of the file.
    static uint32_t prep_end_frame(const KitZone &zone, uint32_t frames) {
        return zone.end == 0 || zone.end > frames ? frames : zone.end;
    }

    void prep_notice(const char *what, uint32_t frames, const char *unit = "S") {
        char *out = notice_buffer_;
        append(out, what);
        append_zone_time(out, frames);
        append(out, unit);
        *out = 0;
        notice(notice_buffer_);
    }

    // `zone`: the zone to edit; `from_zones`: OK and CLR go back to ZONES rather than the menu.
    void open_prep(int zone, bool from_zones) {
        if (engine_.machine_id(selected_) != uint8_t(MachineId::sample)) {
            notice_logged("PREP: SAMPLE ONLY");
            return;
        }
        if (storage_.streaming(selected_)) {
            notice_logged("PREP: FILE STREAMS");
            return;
        }
        KitTrack &kit = engine_.project_for_load().kit.tracks[selected_];
        if (kit.zone_count == 0 && !zone_make_one(kit)) {
            notice_logged("PREP: NO SAMPLE");
            return;
        }
        const int count = kit.zone_count < kZonesMax ? int(kit.zone_count) : kZonesMax;
        prep_view_ = true;
        prep_track_ = selected_;
        prep_zone_ = zone >= 0 && zone < count ? zone : 0;
        prep_from_zones_ = from_zones;
        prep_zoom_ = 0;
        prep_focus_ = kit.zones[prep_zone_].start;
        prep_norm_scan_ = false;
        prep_normed_ = false;
        prep_hear_off();
        char *out = notice_buffer_;
        append(out, "PREP T");
        append_number(out, uint32_t(selected_ + 1));
        append(out, " Z");
        append_number(out, uint32_t(prep_zone_ + 1));
        *out = 0;
        notice_logged(notice_buffer_);
    }

    void close_prep() {
        if (!prep_view_) return;
        prep_hear_off();
        prep_view_ = false;
        prep_norm_scan_ = false;
        if (prep_from_zones_ && zones_view_) zone_cursor_ = prep_zone_;
    }

    // One field of the zone PREP edits: ZONES' write, on PREP's zone.
    void prep_write(ZoneField field, uint32_t value) {
        const int keep = zone_cursor_;
        zone_cursor_ = prep_zone_;
        zone_write(field, value);
        zone_cursor_ = prep_from_zones_ ? prep_zone_ : keep;
    }

    void prep_hear_off() {
        if (prep_hear_note_ < 0) return;
        post(Cmd::release_note, uint8_t(prep_hear_track_), 0, uint8_t(prep_hear_note_));
        prep_hear_note_ = -1;
    }

    // The zone's own note (C4 for zone 1), held: a LOOP or BAR zone would otherwise go on.
    void prep_hear_toggle() {
        if (prep_hear_note_ >= 0) {
            prep_hear_off();
            notice("HEAR OFF");
            return;
        }
        const uint8_t note = uint8_t(60 + prep_zone_);
        post(Cmd::trigger_note, uint8_t(prep_track_), 0, note, 100, 1);
        prep_hear_note_ = note;
        prep_hear_track_ = prep_track_;
        notice("HEARING");
    }

    void prep_trim_silence(bool start) {
        PrepPcm pcm;
        if (!prep_pcm(pcm)) {
            notice("PREP: NOT LOADED");
            return;
        }
        const KitZone &zone = prep_zone_record();
        const uint32_t end = prep_end_frame(zone, pcm.frames);
        if (start) {
            const uint32_t first = prep_first_sound(pcm, zone.start, end);
            if (first >= end) {
                notice("ALL SILENT");
                return;
            }
            prep_write(ZoneField::start, first);
            prep_focus_ = first;
            enaga::log("prep trim start");
            prep_notice("TRIMMED TO ", first);
        } else {
            const uint32_t last = prep_last_sound(pcm, zone.start, end);
            if (last <= zone.start) {
                notice("ALL SILENT");
                return;
            }
            prep_write(ZoneField::end, last >= pcm.frames ? 0u : last);
            prep_focus_ = last;
            enaga::log("prep trim end");
            prep_notice("END AT ", last);
        }
    }

    // push D: NORM, or GAIN back to 0 after one.
    void prep_norm_press() {
        if (prep_normed_ && prep_zone_record().gain != 0) {
            prep_write(ZoneField::gain, 0);
            prep_normed_ = false;
            notice("GAIN 0DB");
            return;
        }
        PrepPcm pcm;
        if (!prep_pcm(pcm)) {
            notice("PREP: NOT LOADED");
            return;
        }
        const KitZone &zone = prep_zone_record();
        prep_peak_.begin(zone.start, prep_end_frame(zone, pcm.frames));
        prep_norm_scan_ = true;
        notice("NORM: READING");
    }

    // update(): a slice of the NORM scan a pass, and PREP closes when what it edits goes away.
    void service_prep() {
        if (!prep_view_) return;
        const KitTrack &kit = engine_.project().kit.tracks[prep_track_];
        if (selected_ != prep_track_ ||
            engine_.machine_id(prep_track_) != uint8_t(MachineId::sample) ||
            prep_zone_ >= int(kit.zone_count)) {
            close_prep();
            notice("PREP CLOSED");
            return;
        }
        if (!prep_norm_scan_) return;
        PrepPcm pcm;
        if (!prep_pcm(pcm)) return;                    // loading: the scan waits for it
        if (!prep_peak_.step(pcm)) return;
        prep_norm_scan_ = false;
        const int peak = prep_peak_.peak();
        if (peak == 0) {
            notice("NORM: SILENT");
            return;
        }
        const uint8_t gain = prep_norm_gain(peak, kPrepNormTargetHalfDb);
        prep_write(ZoneField::gain, gain);
        prep_normed_ = true;
        char *out = notice_buffer_;
        append(out, "prep norm ");
        append_number(out, gain);
        *out = 0;
        enaga::log(notice_buffer_);                    // for the scenario: GAIN in half dB
        out = notice_buffer_;
        append(out, "NORM ");
        append_half_db(out, gain);
        append(out, "DB");
        *out = 0;
        notice(notice_buffer_);
    }

    void prep_step_zoom(int delta) {
        const int zoom = prep_zoom_ + (delta > 0 ? 1 : -1);
        prep_zoom_ = zoom < 0 ? 0 : (zoom >= kPrepZooms ? kPrepZooms - 1 : zoom);
        char *out = notice_buffer_;
        append(out, "ZOOM X");
        append_number(out, prep_zoom_factor(prep_zoom_));
        *out = 0;
        notice(notice_buffer_);
    }

    void on_prep_turn(int encoder, int delta) {
        if (delta == 0) return;
        if (encoder == 2) {
            prep_step_zoom(delta);
            return;
        }
        const KitZone &zone = prep_zone_record();
        if (encoder == 3) {
            int gain = int(zone.gain) + delta;
            gain = gain < 0 ? 0 : (gain > int(kZoneGainMax) ? int(kZoneGainMax) : gain);
            prep_write(ZoneField::gain, uint32_t(gain));
            prep_normed_ = false;
            char *out = notice_buffer_;
            append(out, "GAIN ");
            append_half_db(out, uint8_t(gain));
            append(out, "DB");
            *out = 0;
            notice(notice_buffer_);
            return;
        }
        if (encoder != 0 && encoder != 1) return;
        PrepPcm pcm;
        if (!prep_pcm(pcm)) {
            notice("PREP: NOT LOADED");
            return;
        }
        const uint32_t end = prep_end_frame(zone, pcm.frames);
        const uint32_t marker = encoder == 0 ? zone.start : end;
        const PrepView view = prep_view(pcm.frames, prep_zoom_, marker, kPrepColumns);
        uint32_t moved = prep_move(pcm, view, marker, delta, !shift_);
        if (encoder == 0) {
            // START stays a frame short of END: a window of nothing plays nothing.
            if (end > 0 && moved >= end) moved = end - 1;
            prep_write(ZoneField::start, moved);
            prep_notice("STA ", moved);
        } else {
            if (moved <= zone.start) moved = zone.start + 1;
            prep_write(ZoneField::end, moved >= pcm.frames ? 0u : moved);
            prep_notice("END ", moved > pcm.frames ? pcm.frames : moved);
        }
        prep_focus_ = moved;
    }

    void prep_step_zone(int step) {
        const KitTrack &kit = engine_.project().kit.tracks[prep_track_];
        const int count = kit.zone_count < kZonesMax ? int(kit.zone_count) : kZonesMax;
        if (count < 2) {
            notice("ONE ZONE ONLY");
            return;
        }
        prep_hear_off();
        prep_zone_ = step_wrap(prep_zone_, step, 0, count - 1);
        prep_focus_ = kit.zones[prep_zone_].start;
        prep_norm_scan_ = false;
        prep_normed_ = false;
        char *out = notice_buffer_;
        append(out, "PREP Z");
        append_number(out, uint32_t(prep_zone_ + 1));
        *out = 0;
        notice(notice_buffer_);
    }

    // The keys while PREP is up; true when the key was its.
    bool on_prep_key(int key, bool down) {
        const bool push = key == ENAGA_KEY_PUSH_A || key == ENAGA_KEY_PUSH_B ||
                          key == ENAGA_KEY_PUSH_C || key == ENAGA_KEY_PUSH_D;
        const bool mine = push || key == ENAGA_KEY_OK || key == ENAGA_KEY_CLR ||
                          key == ENAGA_KEY_UP || key == ENAGA_KEY_DOWN ||
                          key == ENAGA_KEY_LEFT || key == ENAGA_KEY_RIGHT;
        if (!mine) return false;
        // FUNC + OK / CLR stay redo and undo, FUNC + a push the kill switches, and FUNC + the
        // arrows are free.
        if (shift_) return false;
        if (!down) return true;
        switch (key) {
            case ENAGA_KEY_OK:
            case ENAGA_KEY_CLR:
                close_prep();
                notice_logged(zones_view_ ? "ZONES" : "TRACK MENU");
                break;
            case ENAGA_KEY_UP:
            case ENAGA_KEY_DOWN:
                prep_step_zone(key == ENAGA_KEY_UP ? -1 : 1);
                break;
            case ENAGA_KEY_LEFT:
            case ENAGA_KEY_RIGHT:
                prep_step_zoom(key == ENAGA_KEY_LEFT ? -1 : 1);
                break;
            case ENAGA_KEY_PUSH_A:
            case ENAGA_KEY_PUSH_B:
                prep_trim_silence(key == ENAGA_KEY_PUSH_A);
                break;
            case ENAGA_KEY_PUSH_C:
                prep_hear_toggle();
                break;
            default:  // push D
                prep_norm_press();
                break;
        }
        return true;
    }

    void draw_prep(enaga::Canvas &canvas) {
        char line[40];
        const KitZone &zone = prep_zone_record();
        PrepPcm pcm;
        const bool loaded = prep_pcm(pcm);
        const uint32_t frames = loaded ? pcm.frames : 0u;
        const uint32_t end = loaded ? prep_end_frame(zone, frames) : zone.end;

        char *out = line;
        append(out, "STA ");
        append_zone_time(out, zone.start);
        append(out, " END ");
        if (end == 0) append(out, "FILE");
        else append_zone_time(out, end);
        *out = 0;
        canvas.text(0, 20, line, 12);

        if (!loaded) {
            const char *why = storage_.loading_track() == prep_track_ ? "LOADING"
                              : prep_norm_scan_                       ? "WAITING"
                                                                      : "NOT LOADED";
            canvas.text(30, kPrepMid - 3, why, 15);
        } else {
            const PrepView view = prep_view(frames, prep_zoom_, prep_focus_, kPrepColumns);
            prep_columns(pcm, view, kPrepColumns, prep_lo_, prep_hi_);
            const uint32_t per = view.per_column;
            for (int x = 0; x < kPrepColumns; x++) {
                const uint32_t at = view.first + uint32_t(x) * per;
                if (at >= frames) {
                    if (x % 3 == 0) canvas.pixel(x, kPrepMid, 3);
                    continue;
                }
                const int up = int(prep_hi_[x]) > 0 ? int(prep_hi_[x]) * kPrepAmp / 127 : 0;
                const int down = int(prep_lo_[x]) < 0 ? -int(prep_lo_[x]) * kPrepAmp / 128 : 0;
                const bool in = at + per > zone.start && at < end;
                canvas.rect(x, kPrepMid - up, 1, up + down + 1, uint8_t(in ? 9 : 3));
            }
            // The markers, where they are in view.
            const uint32_t marks[2] = {zone.start, end};
            for (int i = 0; i < 2; i++) {
                if (marks[i] < view.first || marks[i] > view.first + view.frames) continue;
                int x = int((marks[i] - view.first) / per);
                if (x >= kPrepColumns) x = kPrepColumns - 1;
                canvas.rect(x, kPrepMid - kPrepAmp - 2, 1, 2 * kPrepAmp + 5, 15);
            }
        }

        out = line;
        append(out, "GAIN ");
        append_half_db(out, zone.gain);
        append(out, " ZOOM X");
        append_number(out, prep_zoom_factor(prep_zoom_));
        *out = 0;
        canvas.text(0, 86, line, 12);

        out = line;
        append(out, "T");
        append_number(out, uint32_t(prep_track_ + 1));
        append(out, " Z");
        append_number(out, uint32_t(prep_zone_ + 1));
        append(out, " PREP  OK: BACK");
        *out = 0;
        paint::small_text(canvas.data(), 0, 97, line, 10);
        paint::small_text(canvas.data(), 0, 105, "A STA B END C ZOOM D GAIN", 10);
        paint::small_text(canvas.data(), 0, 113, "PUSH A B TRIM C HEAR D NORM", 10);
    }
