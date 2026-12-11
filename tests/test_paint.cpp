// app/paint: the drawing kit the live screens draw with.
#include "paint.hpp"

#include "check.hpp"

using namespace strata;
using namespace strata::paint;

namespace {

// The canvas with guard bytes on both sides: a write off the screen lands in a guard.
constexpr int kGuard = 512;
uint8_t g_mem[kGuard + kWidth * kHeight + kGuard];
uint8_t *const g_px = g_mem + kGuard;

void wipe() {
    for (uint8_t &b : g_mem) b = 0;
}

bool guards_clean() {
    for (int i = 0; i < kGuard; i++) {
        if (g_mem[i] != 0 || g_mem[kGuard + kWidth * kHeight + i] != 0) return false;
    }
    return true;
}

int at(int x, int y) { return g_px[y * kWidth + x]; }

int lit_count() {
    int n = 0;
    for (int i = 0; i < kWidth * kHeight; i++) n += g_px[i] != 0;
    return n;
}

// Enaga's Canvas::rect, pixel by pixel (third_party/enaga/include/enaga/app.hpp): what fill
// must match exactly, because 209 rects on the screens moved to it.
void reference_rect(uint8_t *px, int x, int y, int w, int h, uint8_t grey) {
    for (int j = y; j < y + h; j++) {
        for (int i = x; i < x + w; i++) {
            if (unsigned(i) < unsigned(kWidth) && unsigned(j) < unsigned(kHeight)) {
                px[j * kWidth + i] = grey;
            }
        }
    }
}

// The small font as it was drawn before the fast path: a 15-bit glyph, a pixel at a time through
// plot, from `bits`, the glyphs as the clipped path draws them (read back in the test below).
void reference_small(uint8_t *px, int x, int y, const char *text, int grey, const uint16_t *bits) {
    for (; *text != '\0'; text++) {
        const uint16_t b = bits[static_cast<unsigned char>(*text) & 127u];
        for (int i = 0; i < 15; i++) {
            if ((b >> (14 - i)) & 1u) plot(px, x + i % 3, y + i / 3, grey);
        }
        x += kSmallAdvance;
    }
}

}  // namespace

TEST(paint_clear_sets_every_pixel_and_nothing_else) {
    wipe();
    for (int i = 0; i < kWidth * kHeight; i++) g_px[i] = uint8_t(i * 7);
    clear(g_px);
    CHECK_EQ(lit_count(), 0);
    clear(g_px, 9);
    int nines = 0;
    for (int i = 0; i < kWidth * kHeight; i++) nines += g_px[i] == 9;
    CHECK_EQ(nines, kWidth * kHeight);
    CHECK(guards_clean());
    // From an address that is not eight-aligned: the head and the tail go a byte at a time.
    wipe();
    clear(g_px + 3, 5);
    CHECK_EQ(at(0, 0), 0);
    CHECK_EQ(at(3, 0), 5);
    CHECK_EQ(int(g_px[kWidth * kHeight + 2]), 5);    // the last of the shifted canvas, in the guard
    CHECK_EQ(int(g_px[kWidth * kHeight + 3]), 0);
}

TEST(paint_fill_writes_the_same_pixels_as_enagas_rect) {
    static uint8_t want[kWidth * kHeight];
    // Every edge: inside, across each side and corner, wholly off, empty and negative sizes.
    const int xs[] = {-200, -9, -1, 0, 1, 5, 60, 120, 126, 127, 128, 300};
    const int ws[] = {-3, 0, 1, 2, 3, 4, 5, 7, 8, 9, 12, 13, 17, 128, 129, 400};
    int checked = 0;
    for (int x : xs) {
        for (int w : ws) {
            for (int y : xs) {
                for (int h : ws) {
                    if ((x + y + w + h) % 3 != 0) continue;      // a third of the grid is plenty
                    wipe();
                    for (int i = 0; i < kWidth * kHeight; i++) want[i] = 0;
                    reference_rect(want, x, y, w, h, 11);
                    fill(g_px, x, y, w, h, 11);
                    int differ = 0;
                    for (int i = 0; i < kWidth * kHeight; i++) differ += want[i] != g_px[i];
                    CHECK_EQ(differ, 0);
                    CHECK(guards_clean());
                    checked++;
                }
            }
        }
    }
    CHECK(checked > 3000);
    // The grey as given, as Canvas::rect writes it: no clamp.
    wipe();
    fill(g_px, 0, 0, 1, 1, 200);
    CHECK_EQ(at(0, 0), 200);
}

TEST(paint_plot_clips_to_the_screen_and_plot_max_keeps_the_brighter) {
    wipe();
    plot(g_px, -1, 0, 15);
    plot(g_px, 128, 5, 15);
    plot(g_px, 3, -1, 15);
    plot(g_px, 3, 128, 15);
    CHECK(guards_clean());
    CHECK_EQ(lit_count(), 0);
    plot(g_px, 4, 4, 20);                      // greys are 0-15
    CHECK_EQ(at(4, 4), 15);
    plot_max(g_px, 4, 4, 3);
    CHECK_EQ(at(4, 4), 15);
    plot(g_px, 4, 4, 3);
    CHECK_EQ(at(4, 4), 3);
    plot_max(g_px, 4, 4, 9);
    CHECK_EQ(at(4, 4), 9);
}

TEST(paint_a_line_on_a_whole_row_is_one_pixel_deep_and_end_to_end) {
    wipe();
    line(g_px, q4(10), q4(20), q4(40), q4(20), 12);
    for (int x = 10; x <= 40; x++) {
        CHECK_EQ(at(x, 20), 12);
        CHECK_EQ(at(x, 19), 0);
        CHECK_EQ(at(x, 21), 0);
    }
    CHECK_EQ(at(9, 20), 0);
    CHECK_EQ(at(41, 20), 0);
    CHECK_EQ(lit_count(), 31);
}

TEST(paint_a_line_between_two_rows_shares_its_grey_between_them) {
    wipe();
    line(g_px, q4(10), q4(20) + kSub / 2, q4(30), q4(20) + kSub / 2, 14);   // y 20.5
    for (int x = 10; x <= 30; x++) {
        CHECK_EQ(at(x, 20), 7);
        CHECK_EQ(at(x, 21), 7);
    }
    // A quarter of the way down: three quarters above.
    wipe();
    line(g_px, q4(10), q4(50) + kSub / 4, q4(30), q4(50) + kSub / 4, 12);
    CHECK_EQ(at(20, 50), 9);
    CHECK_EQ(at(20, 51), 3);
}

TEST(paint_a_steep_line_lights_every_row_once_and_either_direction_is_the_same) {
    wipe();
    line(g_px, q4(60), q4(10), q4(64), q4(90), 15);
    for (int y = 10; y <= 90; y++) {
        int sum = 0;
        for (int x = 55; x < 70; x++) sum += at(x, y);
        CHECK(sum >= 14 && sum <= 16);         // the grey, shared between two columns
    }
    uint8_t first[kWidth * kHeight];
    for (int i = 0; i < kWidth * kHeight; i++) first[i] = g_px[i];
    wipe();
    line(g_px, q4(64), q4(90), q4(60), q4(10), 15);
    int differ = 0;
    for (int i = 0; i < kWidth * kHeight; i++) differ += first[i] != g_px[i];
    CHECK_EQ(differ, 0);
}

namespace {

// The line as it was drawn before its slope was divided in 32 bits (one 64-bit divide a line,
// every major-axis pixel walked, on the screen or not): every line must be the same.
void reference_line(uint8_t *px, int x0, int y0, int x1, int y1, int grey) {
    grey = grey < 0 ? 0 : (grey > 15 ? 15 : grey);
    int ax0 = x0 * 16, ay0 = y0 * 16, ax1 = x1 * 16, ay1 = y1 * 16;
    const int dxa = ax1 > ax0 ? ax1 - ax0 : ax0 - ax1;
    const int dya = ay1 > ay0 ? ay1 - ay0 : ay0 - ay1;
    const bool steep = dya > dxa;
    if (steep) {
        int t = ax0; ax0 = ay0; ay0 = t;
        t = ax1; ax1 = ay1; ay1 = t;
    }
    if (ax0 > ax1) {
        int t = ax0; ax0 = ax1; ax1 = t;
        t = ay0; ay0 = ay1; ay1 = t;
    }
    const int dx = ax1 - ax0;
    const int dy = ay1 - ay0;
    const int64_t slope = dx > 0 ? (int64_t(dy) << 16) / dx : 0;
    for (int i = (ax0 + 128) >> 8; i <= (ax1 + 128) >> 8; i++) {
        const int64_t minor = int64_t(ay0) + (((int64_t(i) * 256 - ax0) * slope) >> 16);
        const int whole = int(minor >> 8);
        const int frac = int(minor & 255);
        const int lit = (grey * (256 - frac) + 128) >> 8;
        const int rest = (grey * frac + 128) >> 8;
        plot_max(px, steep ? whole : i, steep ? i : whole, lit);
        plot_max(px, steep ? whole + 1 : i, steep ? i : whole + 1, rest);
    }
}

}  // namespace

TEST(paint_a_line_is_the_same_with_its_slope_divided_in_32_bits) {
    static uint8_t want[kWidth * kHeight];
    uint32_t seed = 12345;
    const auto next = [&seed](int lo, int hi) {
        seed = seed * 1664525u + 1013904223u;
        return lo + int((seed >> 8) % uint32_t(hi - lo + 1));
    };
    for (int n = 0; n < 4000; n++) {
        // In Q4: on the screen, across its edges, and far past them, where a run of more than 128
        // pixels keeps the 64-bit divide.
        const int span = n % 4 == 0 ? 6000 : (n % 4 == 1 ? 2200 : 2047);
        const int lo = n % 4 == 3 ? 0 : -span / 3;
        const int x0 = next(lo, span), y0 = next(lo, span), x1 = next(lo, span), y1 = next(lo, span);
        wipe();
        for (int i = 0; i < kWidth * kHeight; i++) want[i] = 0;
        reference_line(want, x0, y0, x1, y1, 13);
        line(g_px, x0, y0, x1, y1, 13);
        int differ = 0;
        for (int i = 0; i < kWidth * kHeight; i++) differ += want[i] != g_px[i];
        CHECK_EQ(differ, 0);
        CHECK(guards_clean());
    }
}

// Long lines, both spans past 128 pixels, where the slope is found without a 64-bit divide; the
// slope's 32-bit edge (a minor span of 128 pixels, dy = 32768 in Q8, either side and either
// sign); and the widest the polylines can draw (int16 Q4, 2047 pixels past the screen).
TEST(paint_a_long_line_is_the_same_without_a_64_bit_divide) {
    static uint8_t want[kWidth * kHeight];
    const auto same = [](int x0, int y0, int x1, int y1) {
        wipe();
        for (int i = 0; i < kWidth * kHeight; i++) want[i] = 0;
        reference_line(want, x0, y0, x1, y1, 11);
        line(g_px, x0, y0, x1, y1, 11);
        int differ = 0;
        for (int i = 0; i < kWidth * kHeight; i++) differ += want[i] != g_px[i];
        CHECK_EQ(differ, 0);
        CHECK(guards_clean());
    };
    for (int d = -3; d <= 3; d++) {
        for (int run = 2040; run <= 2100; run += 7) {          // Q4: 127.5 to 131 pixels
            const int minor = 2048 + d;                          // dy = 32768 + 16 d in Q8
            same(0, 0, run, minor);
            same(run, 0, 0, minor);
            same(0, minor, run, 0);
            same(minor, 0, 0, run);
            same(-run / 2, 9, run / 2, 9 + minor);
        }
    }
    uint32_t seed = 777;
    const auto next = [&seed](int lo, int hi) {
        seed = seed * 1664525u + 1013904223u;
        return lo + int((seed >> 8) % uint32_t(hi - lo + 1));
    };
    for (int n = 0; n < 6000; n++) {
        const int span = n % 3 == 0 ? 32767 : (n % 3 == 1 ? 8000 : 4100);
        same(next(-span, span), next(-span, span), next(-span, span), next(-span, span));
    }
}

TEST(paint_lines_off_the_screen_write_nothing_outside_it) {
    wipe();
    line(g_px, q4(-200), q4(-50), q4(400), q4(300), 15);
    line(g_px, q4(-10), q4(127), q4(140), q4(127), 15);
    line(g_px, q4(127), q4(-30), q4(127), q4(200), 15);
    line(g_px, q4(5), q4(5), q4(5), q4(5), 15);   // a point
    CHECK(guards_clean());
    CHECK_EQ(at(5, 5), 15);
    CHECK_EQ(at(0, 127), 15);
    CHECK_EQ(at(127, 0), 15);
}

TEST(paint_polyline_joins_its_points) {
    wipe();
    const int16_t xs[3] = {int16_t(q4(0)), int16_t(q4(10)), int16_t(q4(10))};
    const int16_t ys[3] = {int16_t(q4(0)), int16_t(q4(0)), int16_t(q4(10))};
    polyline(g_px, xs, ys, 3, 10);
    CHECK_EQ(at(5, 0), 10);
    CHECK_EQ(at(10, 5), 10);
    CHECK_EQ(at(10, 10), 10);
    CHECK_EQ(lit_count(), 21);
    polyline(g_px, xs, ys, 1, 15);             // one point: nothing
    CHECK_EQ(at(0, 0), 10);
}

TEST(paint_a_dot_is_bright_in_the_middle_and_softer_round_it) {
    wipe();
    dot(g_px, 20, 20, 15);
    CHECK_EQ(at(20, 20), 15);
    CHECK_EQ(at(19, 20), 10);
    CHECK_EQ(at(20, 21), 10);
    CHECK_EQ(at(21, 21), 5);
    CHECK_EQ(at(22, 20), 0);
    dot(g_px, 0, 0, 15);                       // in the corner, clipped
    CHECK(guards_clean());
}

TEST(paint_dotted_guides_skip_every_other_pixel) {
    wipe();
    dotted_h(g_px, 0, 9, 3, 4);
    dotted_v(g_px, 50, 0, 9, 4, 3);
    CHECK_EQ(at(0, 3), 4);
    CHECK_EQ(at(1, 3), 0);
    CHECK_EQ(at(8, 3), 4);
    CHECK_EQ(at(50, 0), 4);
    CHECK_EQ(at(50, 1), 0);
    CHECK_EQ(at(50, 9), 4);
    CHECK_EQ(lit_count(), 5 + 4);
}

TEST(paint_sine_and_cosine_go_round_a_turn_of_256) {
    CHECK_EQ(sin_q12(0), 0);
    CHECK_EQ(sin_q12(64), 4096);
    CHECK_EQ(sin_q12(128), 0);
    CHECK_EQ(sin_q12(192), -4096);
    CHECK_EQ(sin_q12(256), 0);
    CHECK_EQ(sin_q12(-64), -4096);
    CHECK_EQ(cos_q12(0), 4096);
    CHECK_EQ(cos_q12(128), -4096);
    CHECK_EQ(sin_q12(32), 2896);               // 45 degrees: 4096 / sqrt 2
    CHECK_EQ(sin_q12(96), 2896);
    CHECK_EQ(sin_q12(160), -2896);
    CHECK_EQ(sin_q12(224), -2896);
}

TEST(paint_an_arc_runs_clockwise_from_its_start_and_stops_at_its_span) {
    wipe();
    arc(g_px, 60, 60, 10, 0, 64, 15);          // three o'clock round to six
    CHECK(at(70, 60) >= 12);
    CHECK(at(60, 70) >= 12);
    CHECK(at(67, 67) + at(68, 67) + at(67, 68) >= 12);   // 45 degrees, about (67.1, 67.1)
    CHECK_EQ(at(50, 60), 0);                   // nine o'clock: not on it
    CHECK_EQ(at(60, 50), 0);                   // twelve: not on it
    wipe();
    arc(g_px, 60, 60, 10, 0, 64, 15, 3);       // three rings deep
    CHECK(at(68, 60) >= 12);
    CHECK_EQ(at(66, 60), 0);
    wipe();
    arc(g_px, 2, 2, 20, 0, kTurn, 15, 2);      // off the corner, clipped
    CHECK(guards_clean());
}

TEST(paint_the_small_font_is_the_same_on_and_off_the_fast_path) {
    // The glyphs read back through the clipped path only, so the reference owes nothing to the
    // fast one: each character half off the right edge (x 126: its first two columns show) and
    // half off the left (x -1: its last two show).
    uint16_t bits[128];
    for (int c = 0; c < 128; c++) {
        const char one[2] = {char(c == 0 ? ' ' : c), '\0'};
        uint16_t b = 0;
        wipe();
        small_glyphs(g_px, 126, 20, one, 15);
        for (int r = 0; r < 5; r++) {
            if (at(126, 20 + r) != 0) b = uint16_t(b | (1u << (14 - 3 * r)));
        }
        wipe();
        small_glyphs(g_px, -1, 20, one, 15);
        for (int r = 0; r < 5; r++) {
            if (at(0, 20 + r) != 0) b = uint16_t(b | (1u << (13 - 3 * r)));
            if (at(1, 20 + r) != 0) b = uint16_t(b | (1u << (12 - 3 * r)));
        }
        bits[c] = b;
    }
    CHECK_EQ(int(bits[int('?')]), 0x7282);
    CHECK_EQ(int(bits[int('a')]), int(bits[int('A')]));
    CHECK_EQ(int(bits[int('@')]), 0x7282);
    // Every position across the edges, with a string that holds every kind of character: the
    // whole-glyph rows and the clipped pixels must draw what plot alone drew.
    static uint8_t want[kWidth * kHeight];
    const char text[] = "Az09?@%<_ ~";
    for (int y = -6; y <= kHeight + 1; y += (y > 4 && y < kHeight - 7) ? 9 : 1) {
        for (int x = -50; x <= kWidth + 1; x += (x > 4 && x < kWidth - 8) ? 13 : 1) {
            wipe();
            for (int i = 0; i < kWidth * kHeight; i++) want[i] = 0;
            reference_small(want, x, y, text, 12, bits);
            const int end = small_glyphs(g_px, x, y, text, 12);
            CHECK_EQ(end, x + 11 * kSmallAdvance);
            int differ = 0;
            for (int i = 0; i < kWidth * kHeight; i++) differ += want[i] != g_px[i];
            CHECK_EQ(differ, 0);
            CHECK(guards_clean());
        }
    }
    // Characters past 7 bits are '?', and a grey past 15 is 15, as plot clamps it.
    wipe();
    const char high[2] = {char(0xC9), '\0'};
    small_glyphs(g_px, 0, 0, high, 40);
    CHECK_EQ(at(0, 0), 15);
    CHECK_EQ(at(1, 0), 15);
    CHECK_EQ(at(0, 1), 0);
}


TEST(paint_the_small_font_draws_three_by_five_with_a_four_pixel_advance) {
    wipe();
    const int end = small_text(g_px, 10, 10, "A1", 13);
    CHECK_EQ(end, 18);
    // A:  .X.  X.X  XXX  X.X  X.X
    CHECK_EQ(at(10, 10), 0);
    CHECK_EQ(at(11, 10), 13);
    CHECK_EQ(at(10, 12), 13);
    CHECK_EQ(at(11, 12), 13);
    CHECK_EQ(at(12, 12), 13);
    CHECK_EQ(at(11, 13), 0);
    CHECK_EQ(at(12, 14), 13);
    CHECK_EQ(at(13, 12), 0);                   // the gap column
    // 1:  .X.  XX.  .X.  .X.  XXX
    CHECK_EQ(at(15, 10), 13);
    CHECK_EQ(at(14, 11), 13);
    CHECK_EQ(at(16, 14), 13);
    CHECK_EQ(small_width("A1"), 7);
    CHECK_EQ(small_width(""), 0);

    // Lower case is upper case; a character it lacks is '?'.
    uint8_t upper[kWidth * 8];
    wipe();
    small_text(g_px, 0, 0, "CUT", 15);
    for (int i = 0; i < kWidth * 8; i++) upper[i] = g_px[i];
    wipe();
    small_text(g_px, 0, 0, "cut", 15);
    int differ = 0;
    for (int i = 0; i < kWidth * 8; i++) differ += upper[i] != g_px[i];
    CHECK_EQ(differ, 0);
    wipe();
    small_text(g_px, 0, 0, "?", 15);
    for (int i = 0; i < kWidth * 8; i++) upper[i] = g_px[i];
    wipe();
    small_text(g_px, 0, 0, "@", 15);
    differ = 0;
    for (int i = 0; i < kWidth * 8; i++) differ += upper[i] != g_px[i];
    CHECK_EQ(differ, 0);
    small_text(g_px, 126, 126, "WW", 15);      // past the corner: clipped
    CHECK(guards_clean());
}

TEST(paint_every_small_glyph_stays_in_its_three_by_five_cell) {
    const char all[] = " !#'()*+,-./0123456789:=>?ABCDEFGHIJKLMNOPQRSTUVWXYZ[]_%<";
    for (int i = 0; all[i] != '\0'; i++) {
        wipe();
        const char one[2] = {all[i], '\0'};
        small_text(g_px, 20, 20, one, 15);
        for (int y = 15; y < 30; y++) {
            for (int x = 15; x < 30; x++) {
                const bool inside = x >= 20 && x < 23 && y >= 20 && y < 25;
                if (!inside) CHECK_EQ(at(x, y), 0);
            }
        }
        if (all[i] != ' ') CHECK(lit_count() > 0);
    }
}

TEST(paint_levels_in_decibels_from_thousandths_of_full_scale) {
    CHECK_EQ(level_db_q8(1000), 0);
    CHECK_EQ(level_db_q8(5000), 0);            // above full scale reads full scale
    CHECK_EQ(level_db_q8(0), -kDbFloor * 256);
    CHECK_EQ(level_db_q8(1), -kDbFloor * 256); // -60 dB is the floor
    const int half = level_db_q8(500);         // -6.02 dB
    CHECK(half <= -6 * 256 + 10 && half >= -7 * 256 + 230);
    const int tenth = level_db_q8(100);        // -20 dB
    CHECK(tenth <= -20 * 256 + 20 && tenth >= -20 * 256 - 20);
    // Louder is never fewer decibels.
    int prev = level_db_q8(0);
    for (uint32_t m = 1; m <= 1000; m++) {
        const int db = level_db_q8(m);
        CHECK(db >= prev);
        prev = db;
    }
}

TEST(paint_level_rows_fill_a_meter_by_decibels) {
    CHECK_EQ(level_rows(1000, 100, 48), 100);
    CHECK_EQ(level_rows(0, 100, 48), 0);
    CHECK_EQ(level_rows(4, 100, 48), 0);       // -48 dB: the bottom
    const int half = level_rows(63, 100, 48);  // -24 dB: half way up
    CHECK(half >= 49 && half <= 51);
    CHECK_EQ(level_rows(1000, 0, 48), 0);
    CHECK_EQ(level_rows(1000, 50, 0), 0);
}

TEST(paint_a_glow_fades_and_lays_over_the_canvas_brighter_winning) {
    static Glow<8, 4> glow;
    glow.clear();
    glow.plot(1, 1, 15);
    glow.plot(-1, 0, 15);                      // outside the patch: ignored
    glow.plot(8, 0, 15);
    glow.span(5, 3, 0, 8);                     // either way round
    CHECK_EQ(int(glow.level[1 * 8 + 1]), 15);
    CHECK_EQ(int(glow.level[0 * 8 + 5]), 8);
    CHECK_EQ(int(glow.level[3 * 8 + 5]), 8);
    glow.fade(128);
    CHECK_EQ(int(glow.level[1 * 8 + 1]), 7);
    CHECK_EQ(int(glow.level[2 * 8 + 5]), 4);

    wipe();
    plot(g_px, 21, 31, 12);                    // brighter than the glow there: stays
    glow.blit(g_px, 20, 30);
    CHECK_EQ(at(21, 31), 12);
    CHECK_EQ(at(25, 30), 4);
    CHECK_EQ(at(20, 30), 0);
    glow.blit(g_px, 124, 126);                 // half off the screen: clipped
    CHECK(guards_clean());
    for (int i = 0; i < 8; i++) glow.fade(128);
    int left = 0;
    for (const uint8_t g : glow.level) left += g;
    CHECK_EQ(left, 0);                         // it does go dark
}
