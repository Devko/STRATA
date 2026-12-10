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
    //   screen keys     the pages: TRIM (above), SLICE and WRITE (below)
    // The edits are the main context's, through ZONES' zone_write (Cmd::zone_set): no reload,
    // except the first edit of a one-zone track that loaded as its plain file.
    //
    // SLICE (a track's one file; zones do not slice): SLC's cuts, and SLC MAN's hand-placed points
    // (KitTrack::slice_man, the audio side's: Cmd::slice_man_point / slice_man_count).
    //   push D          EVEN, AUTO, MAN and round; MAN starts from the cuts heard now
    //   LEFT / RIGHT    the point
    //   turn A          moves it, onto a zero crossing (FUNC: no snap); push A: onto the nearest hit
    //   turn C          ZOOM
    //   push C          hear the slice that starts at the point, held; again stops
    //   OK              a point at the playhead while push C plays it, else halfway to the next
    //                   (the pattern playing the track does not chop: review 2026-11-30, B3)
    //   CLR, CLR        the point removed
    // An edit in EVEN or AUTO makes the cuts heard MAN points first, so nothing jumps.
    //
    // WRITE: OK twice renders START..END with GAIN into a new file (Storage::request_prep_write)
    // and the zone plays it; CLR, or any other key, takes the OK back; CLR again leaves.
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
        prep_page_ = kPrepTrim;
        prep_point_ = -1;
        prep_clear_armed_ = false;
        prep_write_armed_ = false;
        prep_hear_off();
        char *out = notice_buffer_;
        append(out, "PREP T");
        append_number(out, uint32_t(selected_ + 1));
        append(out, " Z");
        append_number(out, uint32_t(prep_zone_ + 1));
        *out = 0;
        notice_logged(notice_buffer_);
    }

    // Push STA or LEN on EDIT's SRC page (a SAMPLE track): PREP on the track's file, over the
    // track menu on GRID, so CLR walks back through the menu to GRID.
    void open_prep_from_edit() {
        if (engine_.machine_id(selected_) != uint8_t(MachineId::sample)) return;
        mode_ = Mode::grid;
        leave_mode();
        track_menu_ = true;
        track_menu_mode_ = mode_;
        track_menu_cursor_ = int(TrackRow::prep);
        track_ok_held_ = false;
        open_prep(0, false);
        if (!prep_view_) track_menu_ = false;
    }

    void close_prep() {
        if (!prep_view_) return;
        prep_hear_off();
        prep_view_ = false;
        prep_norm_scan_ = false;
        if (prep_from_zones_ && zones_view_) zone_cursor_ = prep_zone_;
    }

    // OK (TRIM) or CLR (any page) out of PREP. CLR is back on every sample screen, so the CLRs
    // that follow walk on out: ZONES, then the track menu (review 2026-11-30, proposal 5).
    void prep_leave() {
        close_prep();
        notice_logged(zones_view_ ? "ZONES" : "TRACK MENU");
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

    // The zone's own note (C4 for zone 1), held: a LOOP or BAR zone would otherwise go on. On
    // SLICE, the slice's note (C4 for slice 1).
    void prep_hear_toggle(int offset) {
        if (prep_hear_note_ >= 0) {
            prep_hear_off();
            notice("HEAR OFF");
            return;
        }
        const uint8_t note = uint8_t(60 + offset);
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
        if (prep_page_ == kPrepSlice && !prep_slices_here()) prep_page_ = kPrepTrim;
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
        prep_clear_armed_ = false;
        if (encoder == 2) {
            prep_step_zoom(delta);
            return;
        }
        if (prep_page_ == kPrepWrite) {
            prep_write_armed_ = false;
            notice("WRITE: OK TWICE");
            return;
        }
        if (prep_page_ == kPrepSlice) {
            if (encoder == 0) prep_slice_turn(delta);
            else notice("ON TRIM: B AND D");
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
        if (prep_page_ == kPrepSlice) prep_page_ = kPrepTrim;
        prep_write_armed_ = false;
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

    // CLR AGAIN: REMOVE and OK AGAIN: WRITE last 2 s, as every confirmation (docs/CONTROLS.md,
    // rule 5; review 2026-11-30, B2).
    void prep_lapse() {
        if ((prep_clear_armed_ || prep_write_armed_) &&
            uint32_t(last_ms_ - prep_armed_at_ms_) >= kSaveArmMs) {
            prep_clear_armed_ = false;
            prep_write_armed_ = false;
        }
    }

    // The keys while PREP is up; true when the key was its.
    bool on_prep_key(int key, bool down) {
        const bool push = key == ENAGA_KEY_PUSH_A || key == ENAGA_KEY_PUSH_B ||
                          key == ENAGA_KEY_PUSH_C || key == ENAGA_KEY_PUSH_D;
        const bool page = key == ENAGA_KEY_SELECT_LEFT || key == ENAGA_KEY_SELECT_RIGHT;
        const bool mine = push || page || key == ENAGA_KEY_OK || key == ENAGA_KEY_CLR ||
                          key == ENAGA_KEY_UP || key == ENAGA_KEY_DOWN ||
                          key == ENAGA_KEY_LEFT || key == ENAGA_KEY_RIGHT;
        if (!mine) return false;
        // FUNC + OK / CLR stay redo and undo, FUNC + a push the kill switches, FUNC + a screen
        // key TRANSPOSE, and FUNC + the arrows are free.
        if (shift_) return false;
        if (!down) return true;
        prep_lapse();
        if (page) {
            prep_clear_armed_ = false;
            prep_write_armed_ = false;
            prep_step_page(key == ENAGA_KEY_SELECT_LEFT ? -1 : 1);
            return true;
        }
        if (prep_page_ == kPrepWrite && key != ENAGA_KEY_UP && key != ENAGA_KEY_DOWN) {
            on_prep_write_key(key);
            return true;
        }
        prep_write_armed_ = false;
        if (prep_page_ == kPrepSlice && key != ENAGA_KEY_UP && key != ENAGA_KEY_DOWN) {
            if (key != ENAGA_KEY_PUSH_B) prep_clear_armed_ = false;
            on_prep_slice_key(key);
            return true;
        }
        switch (key) {
            case ENAGA_KEY_OK:
            case ENAGA_KEY_CLR:
                prep_leave();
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
                prep_hear_toggle(prep_zone_);
                break;
            default:  // push D
                prep_norm_press();
                break;
        }
        return true;
    }

    void draw_prep(enaga::Canvas &canvas) {
        prep_lapse();
        if (prep_page_ == kPrepSlice) {
            draw_prep_slice(canvas);
            return;
        }
        if (prep_page_ == kPrepWrite) {
            draw_prep_write(canvas);
            return;
        }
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
                paint::fill(canvas.data(), x, kPrepMid - up, 1, up + down + 1, uint8_t(in ? 9 : 3));
            }
            // The markers, where they are in view.
            const uint32_t marks[2] = {zone.start, end};
            for (int i = 0; i < 2; i++) {
                if (marks[i] < view.first || marks[i] > view.first + view.frames) continue;
                int x = int((marks[i] - view.first) / per);
                if (x >= kPrepColumns) x = kPrepColumns - 1;
                paint::fill(canvas.data(), x, kPrepMid - kPrepAmp - 2, 1, 2 * kPrepAmp + 5, 15);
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

    // --- SLICE ---------------------------------------------------------------------------------

    static constexpr int kPrepTrim = 0, kPrepSlice = 1, kPrepWrite = 2;

    const KitTrack &prep_kit_track() const { return engine_.project().kit.tracks[prep_track_]; }

    // Zones beyond one do not slice (the note picks the zone), so SLICE is the one file's.
    bool prep_slices_here() const { return prep_kit_track().zone_count < 2; }

    // The screen keys: TRIM, SLICE, WRITE, SLICE left out on a track of zones.
    void prep_step_page(int step) {
        int page = prep_page_ + step;
        if (page == kPrepSlice && !prep_slices_here()) page += step;
        if (page < kPrepTrim || page > kPrepWrite) page = prep_page_;
        prep_set_page(page);
    }

    void prep_set_page(int page) {
        if (page != prep_page_) prep_hear_off();
        // Where a WRITE goes, asked of the card once here rather than every frame.
        if (page == kPrepWrite) prep_write_local_ = storage_.prep_write_to_project();
        prep_page_ = page;
        if (page == kPrepSlice) {
            const int n = prep_list(nullptr);
            if (prep_point_ >= n) prep_point_ = n - 1;
            if (prep_point_ < 0 && n > 0) prep_point_ = 0;
        }
        notice(page == kPrepWrite ? "PREP WRITE" : page == kPrepSlice ? "PREP SLICE" : "PREP TRIM");
    }

    // The window slices act in: zone 1's START..END, in file frames. False when not loaded.
    bool prep_slice_window(PrepPcm &pcm, uint32_t &first, uint32_t &end) const {
        if (!prep_pcm(pcm)) return false;
        const KitZone &zone = prep_zone_record();
        end = prep_end_frame(zone, pcm.frames);
        first = zone.start < end ? zone.start : 0u;
        return true;
    }

    // The points the page walks: MAN's own (all of them), or the cuts EVEN or AUTO make now.
    // `out` may be null for the count. Not loaded: MAN's points, or none.
    int prep_list(uint32_t *out) const {
        const KitTrack &kit = prep_kit_track();
        if (kit.slice_mode == kSliceMan) {
            const int n = kit.slice_man.count > kSliceManMax ? kSliceManMax : int(kit.slice_man.count);
            for (int i = 0; out != nullptr && i < n; i++) out[i] = kit.slice_man.at[i];
            return n;
        }
        PrepPcm pcm;
        uint32_t first = 0, end = 0;
        if (!prep_slice_window(pcm, first, end)) return 0;
        uint32_t cuts[kSliceManMax];
        const int n = prep_slice_cuts(kit.slice_mode, first, end, prep_slc_count(engine_.params(prep_track_).v[kSlcParam]),
                                      engine_.slices_loaded(prep_track_), kit.slice_man, cuts);
        for (int i = 0; out != nullptr && i < n; i++) out[i] = cuts[i];
        return n;
    }

    // MAN's points to edit: the kit's in MAN (if they were placed on this file), otherwise the
    // cuts heard now, so a first edit in EVEN or AUTO moves nothing else.
    KitSliceMan prep_man_now(uint32_t file_frames) const {
        const KitTrack &kit = prep_kit_track();
        KitSliceMan man;
        if (kit.slice_mode == kSliceMan && kit.slice_man.file_frames == file_frames) {
            man = kit.slice_man;
        } else {
            man.count = uint8_t(prep_list(man.at));
        }
        man.file_frames = file_frames;
        return man;
    }

    // The points to the audio side, then the count, then MAN.
    void prep_man_send(const KitSliceMan &man) {
        for (int i = 0; i < int(man.count) && i < kSliceManMax; i++) {
            Command command;
            command.cmd = Cmd::slice_man_point;
            command.track = uint8_t(prep_track_);
            command.step = uint8_t(i);
            command.u = man.at[i];
            post_command(command);
        }
        Command command;
        command.cmd = Cmd::slice_man_count;
        command.track = uint8_t(prep_track_);
        command.a = man.count;
        command.u = man.file_frames;
        post_command(command);
        if (prep_kit_track().slice_mode != kSliceMan) {
            post(Cmd::set_slice_mode, uint8_t(prep_track_), 0, kSliceMan);
        }
    }

    // "POINT 3/8 0.920S": the point, of how many, and where.
    void prep_point_notice(const char *what, int index, int count, uint32_t at) {
        char *out = notice_buffer_;
        append(out, what);
        append_number(out, uint32_t(index + 1));
        *out++ = '/';
        append_number(out, uint32_t(count));
        *out++ = ' ';
        append_zone_time(out, at);
        append(out, "S");
        *out = 0;
        notice(notice_buffer_);
    }

    void prep_mode_notice(uint8_t mode, int cuts) {
        char *out = notice_buffer_;
        append(out, mode == kSliceMan ? "SLICES MAN " : mode == kSliceAuto ? "SLICES AUTO "
                                                                           : "SLICES EVEN ");
        append_number(out, uint32_t(cuts + 1));
        *out = 0;
        notice_logged(notice_buffer_);
    }

    // push D: EVEN, AUTO, MAN and round.
    void prep_slice_mode_step() {
        PrepPcm pcm;
        uint32_t first = 0, end = 0;
        const KitTrack &kit = prep_kit_track();
        if (kit.slice_mode == kSliceEqual) {
            post(Cmd::set_slice_mode, uint8_t(prep_track_), 0, kSliceAuto);
            uint32_t cuts[kSliceManMax];
            const int n = prep_slice_window(pcm, first, end)
                              ? prep_slice_cuts(kSliceAuto, first, end,
                                                prep_slc_count(engine_.params(prep_track_).v[kSlcParam]),
                                                engine_.slices_loaded(prep_track_),
                                                kit.slice_man, cuts)
                              : 0;
            prep_point_ = n > 0 ? 0 : -1;
            prep_mode_notice(kSliceAuto, n);
            return;
        }
        if (kit.slice_mode == kSliceAuto) {
            if (!prep_slice_window(pcm, first, end)) {
                notice("PREP: NOT LOADED");
                return;
            }
            // The kit's earlier MAN points, if they were placed on this file; else AUTO's cuts.
            KitSliceMan man = prep_man_now(pcm.frames);
            if (kit.slice_man.count > 0 && kit.slice_man.file_frames == pcm.frames) {
                man = kit.slice_man;
            }
            prep_man_send(man);
            prep_point_ = man.count > 0 ? 0 : -1;
            prep_mode_notice(kSliceMan, int(man.count));
            return;
        }
        post(Cmd::set_slice_mode, uint8_t(prep_track_), 0, kSliceEqual);
        uint32_t cuts[kSliceManMax];
        const int n = prep_slice_window(pcm, first, end)
                          ? prep_slice_cuts(kSliceEqual, first, end,
                                            prep_slc_count(engine_.params(prep_track_).v[kSlcParam]),
                                            engine_.slices_loaded(prep_track_), kit.slice_man,
                                            cuts)
                          : 0;
        prep_point_ = n > 0 ? 0 : -1;
        prep_mode_notice(kSliceEqual, n);
    }

    // The slice that starts at point `index`: its note offset from C4 (slice 1 is the window's
    // start, before every point).
    int prep_slice_of_point(int index) const {
        uint32_t list[kSliceManMax];
        const int n = prep_list(list);
        if (index < 0 || index >= n) return 0;
        PrepPcm pcm;
        uint32_t first = 0, end = 0;
        if (!prep_slice_window(pcm, first, end)) return index + 1;
        int slice = 0;
        for (int i = 0; i < n; i++) {
            if (list[i] > first && list[i] < end && list[i] <= list[index]) slice++;
        }
        return list[index] > first && list[index] < end ? slice : 0;
    }

    void prep_slice_turn(int delta) {
        PrepPcm pcm;
        uint32_t first = 0, end = 0;
        if (!prep_slice_window(pcm, first, end)) {
            notice("PREP: NOT LOADED");
            return;
        }
        KitSliceMan man = prep_man_now(pcm.frames);
        if (prep_point_ < 0 || prep_point_ >= int(man.count)) {
            notice("NO POINT: OK ADDS");
            return;
        }
        const uint32_t at = man.at[prep_point_];
        const PrepView view = prep_view(pcm.frames, prep_zoom_, at, kPrepColumns);
        const uint32_t moved = prep_move(pcm, view, at, delta, !shift_);
        man.at[prep_point_] = prep_slice_clamp(man, prep_point_, moved, first, end);
        prep_man_send(man);
        prep_focus_ = man.at[prep_point_];
        prep_point_notice("POINT ", prep_point_, int(man.count), man.at[prep_point_]);
    }

    void on_prep_slice_key(int key) {
        uint32_t list[kSliceManMax];
        const int n = prep_list(list);
        switch (key) {
            case ENAGA_KEY_LEFT:
            case ENAGA_KEY_RIGHT: {
                if (n == 0) {
                    notice("NO POINT: OK ADDS");
                    return;
                }
                const int from = prep_point_ < 0 ? 0 : prep_point_;
                prep_point_ = step_wrap(from, key == ENAGA_KEY_LEFT ? -1 : 1, 0, n - 1);
                prep_focus_ = list[prep_point_];
                prep_point_notice("POINT ", prep_point_, n, list[prep_point_]);
                return;
            }
            case ENAGA_KEY_PUSH_C:
                prep_hear_toggle(prep_slice_of_point(prep_point_));
                return;
            case ENAGA_KEY_PUSH_D:
                prep_slice_mode_step();
                return;
            case ENAGA_KEY_CLR:
                prep_leave();
                return;
            default:
                break;
        }
        PrepPcm pcm;
        uint32_t first = 0, end = 0;
        if (!prep_slice_window(pcm, first, end)) {
            notice("PREP: NOT LOADED");
            return;
        }
        KitSliceMan man = prep_man_now(pcm.frames);
        const int count = int(man.count);
        if (key == ENAGA_KEY_PUSH_A) {
            if (prep_point_ < 0 || prep_point_ >= count) {
                notice("NO POINT: OK ADDS");
                return;
            }
            uint32_t hit = 0;
            if (!prep_nearest_hit(engine_.slices_loaded(prep_track_), man.at[prep_point_], hit)) {
                notice("NO HITS FOUND");
                return;
            }
            man.at[prep_point_] = prep_slice_clamp(man, prep_point_, hit, first, end);
            prep_man_send(man);
            prep_focus_ = man.at[prep_point_];
            notice("SNAP TO HIT");
            return;
        }
        if (key == ENAGA_KEY_PUSH_B) {
            // Push B removes the point, asked twice; CLR is back (review 2026-11-30, proposal 5).
            if (prep_point_ < 0 || prep_point_ >= count) {
                prep_clear_armed_ = false;
                notice("NO POINT TO REMOVE");
                return;
            }
            if (!prep_clear_armed_) {
                prep_clear_armed_ = true;
                prep_armed_at_ms_ = last_ms_;
                notice("B AGAIN: REMOVE");
                return;
            }
            prep_clear_armed_ = false;
            const int removed = prep_point_;
            prep_slice_remove(man, removed);
            prep_man_send(man);
            if (prep_point_ >= int(man.count)) prep_point_ = int(man.count) - 1;
            char *out = notice_buffer_;
            append(out, "POINT ");
            append_number(out, uint32_t(removed + 1));
            append(out, " REMOVED");
            *out = 0;
            notice_logged(notice_buffer_);
            return;
        }
        // OK: a point at the playhead while the track plays, else halfway to the next.
        const WaveView wave = engine_.status().wave[prep_track_].read();
        uint32_t at = 0;
        bool chop = false;
        if (prep_hear_note_ >= 0 && wave.frame > 0 && uint32_t(wave.frame) > first &&
            uint32_t(wave.frame) < end) {
            at = uint32_t(wave.frame);
            chop = true;
        } else {
            const bool selected = prep_point_ >= 0 && prep_point_ < count;
            const uint32_t lo = selected ? man.at[prep_point_] : first;
            uint32_t hi = end;
            for (int i = 0; i < count; i++) {
                if (man.at[i] > lo) {
                    hi = man.at[i];
                    break;
                }
            }
            if (hi <= lo + 1) {
                notice("NO ROOM HERE");
                return;
            }
            at = lo + (hi - lo) / 2u;
        }
        at = prep_snap_zero(pcm, at);
        if (at <= first || at >= end) {
            notice("NO ROOM HERE");
            return;
        }
        if (count >= kSliceManMax) {
            notice("15 POINTS: FULL");
            return;
        }
        const int index = prep_slice_add(man, at);
        if (index < 0) {
            notice("A POINT IS THERE");
            return;
        }
        prep_man_send(man);
        prep_point_ = index;
        prep_focus_ = at;
        char *out = notice_buffer_;
        append(out, "prep slice add ");
        append_number(out, at);
        append(out, chop ? " chop" : "");
        *out = 0;
        enaga::log(notice_buffer_);                    // for the scenario
        out = notice_buffer_;
        append(out, "POINT ");
        append_number(out, uint32_t(index + 1));
        append(out, " ADDED");
        *out = 0;
        notice(notice_buffer_);
    }

    void draw_prep_slice(enaga::Canvas &canvas) {
        char line[40];
        const KitTrack &kit = prep_kit_track();
        uint32_t list[kSliceManMax];
        const int n = prep_list(list);
        PrepPcm pcm;
        uint32_t first = 0, end = 0;
        const bool loaded = prep_slice_window(pcm, first, end);

        char *out = line;
        append(out, kit.slice_mode == kSliceMan ? "MAN " : kit.slice_mode == kSliceAuto ? "AUTO " : "EVEN ");
        append_number(out, uint32_t(n + 1));
        append(out, " SLICES");
        if (prep_point_ >= 0 && prep_point_ < n) {
            append(out, " P");
            append_number(out, uint32_t(prep_point_ + 1));
        }
        *out = 0;
        canvas.text(0, 20, line, 12);

        if (!loaded) {
            const char *why = storage_.loading_track() == prep_track_ ? "LOADING" : "NOT LOADED";
            canvas.text(30, kPrepMid - 3, why, 15);
        } else {
            const uint32_t frames = pcm.frames;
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
                const bool in = at + per > first && at < end;
                paint::fill(canvas.data(), x, kPrepMid - up, 1, up + down + 1, uint8_t(in ? 6 : 2));
            }
            // The points: the selected one full height and bright, the rest a dashed line.
            for (int i = 0; i < n; i++) {
                if (list[i] < view.first || list[i] > view.first + view.frames) continue;
                int x = int((list[i] - view.first) / per);
                if (x >= kPrepColumns) x = kPrepColumns - 1;
                if (i == prep_point_) {
                    paint::fill(canvas.data(), x, kPrepMid - kPrepAmp - 2, 1, 2 * kPrepAmp + 5, 15);
                } else {
                    for (int y = kPrepMid - kPrepAmp; y <= kPrepMid + kPrepAmp; y += 2) {
                        canvas.pixel(x, y, 11);
                    }
                }
            }
            // The playhead while the track plays.
            const WaveView wave = engine_.status().wave[prep_track_].read();
            if (wave.frame >= 0 && uint32_t(wave.frame) >= view.first &&
                uint32_t(wave.frame) < view.first + view.frames) {
                int x = int((uint32_t(wave.frame) - view.first) / per);
                if (x >= kPrepColumns) x = kPrepColumns - 1;
                paint::fill(canvas.data(), x, kPrepMid + kPrepAmp + 4, 1, 3, 15);
            }
        }

        out = line;
        if (prep_point_ >= 0 && prep_point_ < n) {
            append(out, "AT ");
            append_zone_time(out, list[prep_point_]);
            append(out, "S ");
        }
        append(out, "ZOOM X");
        append_number(out, prep_zoom_factor(prep_zoom_));
        *out = 0;
        canvas.text(0, 86, line, 12);

        out = line;
        append(out, "T");
        append_number(out, uint32_t(prep_track_ + 1));
        append(out, " SLICE  OK ADD CLR DEL");
        *out = 0;
        paint::small_text(canvas.data(), 0, 97, line, 10);
        paint::small_text(canvas.data(), 0, 105, "A MOVE C ZOOM < > POINT", 10);
        paint::small_text(canvas.data(), 0, 113, "PUSH A HIT C HEAR D MODE", 10);
    }

    // SLC MAN's points dropped on a load (the file's length changed, Engine::check_slice_man):
    // said once, wherever the screen is.
    void service_slices_reset() {
        const Status &status = engine_.status();
        const uint8_t resets = status.slices_reset.load(std::memory_order_acquire);
        if (resets == slices_reset_seen_) return;
        slices_reset_seen_ = resets;
        char *out = notice_buffer_;
        append(out, "T");
        append_number(out, uint32_t(status.slices_reset_track.load(std::memory_order_relaxed) + 1));
        append(out, " SLICES RESET");
        *out = 0;
        notice_logged(notice_buffer_);
        if (prep_view_) prep_point_ = -1;
    }

    // --- WRITE ---------------------------------------------------------------------------------

    void on_prep_write_key(int key) {
        if (key == ENAGA_KEY_OK) {
            if (storage_.prep_writing()) {
                notice("WRITING");
                return;
            }
            PrepPcm pcm;
            if (!prep_pcm(pcm)) {
                prep_write_armed_ = false;
                notice("PREP: NOT LOADED");
                return;
            }
            if (!prep_write_armed_) {
                prep_write_armed_ = true;
                prep_armed_at_ms_ = last_ms_;
                notice("OK AGAIN: WRITE");
                return;
            }
            prep_write_armed_ = false;
            prep_hear_off();
            if (!storage_.request_prep_write(prep_track_, prep_zone_)) {
                notice_logged("WRITE REFUSED");
                return;
            }
            notice_logged("WRITING");
            return;
        }
        if (key == ENAGA_KEY_CLR) {
            // Back, as on every sample screen; an OK waiting for its second press lapses with it.
            prep_write_armed_ = false;
            prep_leave();
            return;
        }
        prep_write_armed_ = false;
        notice("WRITE: OK TWICE");
    }

    void draw_prep_write(enaga::Canvas &canvas) {
        char line[40];
        const KitZone &zone = prep_zone_record();
        PrepPcm pcm;
        const bool loaded = prep_pcm(pcm);

        char *out = line;
        append(out, "WRITE T");
        append_number(out, uint32_t(prep_track_ + 1));
        append(out, " Z");
        append_number(out, uint32_t(prep_zone_ + 1));
        *out = 0;
        canvas.text(0, 20, line, 12);

        out = line;
        append_shown(out, SampleList::name_of(zone.path), 21);
        *out = 0;
        canvas.text(0, 34, line, 9);

        out = line;
        if (loaded) {
            const uint32_t end = prep_end_frame(zone, pcm.frames);
            const uint32_t start = zone.start < end ? zone.start : 0u;
            append(out, "LEN ");
            append_zone_time(out, end - start);
            append(out, "S OF ");
            append_zone_time(out, pcm.frames);
            append(out, "S");
        } else {
            append(out, storage_.loading_track() == prep_track_ ? "LOADING" : "NOT LOADED");
        }
        *out = 0;
        canvas.text(0, 48, line, 12);

        out = line;
        append(out, "GAIN ");
        append_half_db(out, zone.gain);
        append(out, "DB");
        *out = 0;
        canvas.text(0, 60, line, 12);

        canvas.text(0, 72, prep_write_local_ ? "TO PROJECT SAMPLES" : "TO /RECORD", 12);

        const char *state = storage_.prep_writing() ? "WRITING..."
                            : prep_write_armed_      ? "OK AGAIN: WRITE"
                                                     : "OK TWICE: WRITE";
        canvas.text(0, 86, state, 15);

        out = line;
        append(out, "T");
        append_number(out, uint32_t(prep_track_ + 1));
        append(out, " WRITE  CLR: BACK");
        *out = 0;
        paint::small_text(canvas.data(), 0, 97, line, 10);
        paint::small_text(canvas.data(), 0, 105, "WRITES A NEW FILE", 10);
        paint::small_text(canvas.data(), 0, 113, "THE ORIGINAL STAYS", 10);
    }

