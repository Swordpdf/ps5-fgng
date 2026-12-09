/* text_test.c - the text layer's parts that need nothing of the game, on the PC: the grid and its upload choice
 * (core/textgrid.c), the lines of the rates and the stats, the graph, the banner's and the intro's clocks
 * (core/textinfo.c).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../core/text.h"
#include "../../common/ng_text.h"

static int fails;
#define EXPECT(c) \
    do { \
        if (!(c)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            fails++; \
        } \
    } while (0)

static struct text_draft d;

/* row r as text (cells with nothing are spaces, the end trimmed) */
static const char *row_text(uint32_t r)
{
    static char s[TEXT_COLS + 1];
    uint32_t n = 0;
    for (uint32_t c = 0; c < TEXT_COLS; c++) {
        const uint32_t code = d.grid.cells[r * TEXT_COLS + c] & 127u;
        s[n++] = code ? (char)code : ' ';
    }
    while (n && s[n - 1] == ' ')
        n--;
    s[n] = 0;
    return s;
}

/* the palette index of the first cell of `what` in row r, or -1 */
static int colour_of(uint32_t r, const char *what)
{
    const char *t = row_text(r), *at = strstr(t, what);
    return at ? (int)(d.grid.cells[r * TEXT_COLS + (uint32_t)(at - t)] >> 8 & 15u) : -1;
}

static int row_has(uint32_t r, const char *what)
{
    return strstr(row_text(r), what) != NULL;
}

static void grid_tests(void)
{
    EXPECT(tg_frame(&d, 3840, 2160) && d.grid.head.shift == 0 && d.layout_w == 3840 && d.layout_h == 2160);
    EXPECT(tg_frame(&d, 2560, 1440) && d.grid.head.shift == 0 && d.layout_w == 2560 && d.layout_h == 1440);
    EXPECT(tg_frame(&d, 1280, 720) == 0 && tg_frame(&d, 256, 8) == 0);
    EXPECT(tg_frame(&d, 1920, 1080) && d.grid.head.shift == 1 && d.layout_w == 3840 && d.layout_h == 2160);
    d.rows_lo = 0, d.rows_hi = TEXT_ROWS;
    tg_clear(&d);
    EXPECT(d.x1 == 0 && d.rows_lo == TEXT_ROWS && d.rows_hi == 0);
    /* a string: its cells, its rectangle with the shadow; lower case as capitals, unknown codes as '?' */
    EXPECT(tg_put(&d, 4, 2, "Ab\x01", 5, 1) == 7);
    EXPECT(d.grid.cells[2 * TEXT_COLS + 4] == ('A' | 0x80 | 5 << 8) && d.grid.cells[2 * TEXT_COLS + 5] == ('B' | 0x80 | 5 << 8) &&
           (d.grid.cells[2 * TEXT_COLS + 6] & 127) == '?');
    EXPECT(d.x0 == 80 && d.y0 == 64 && d.x1 == 140 + TEXT_SHADOW && d.y1 == 96 + TEXT_SHADOW && d.rows_lo == 2 && d.rows_hi == 3);
    /* a box grows it; one outside the frame is left out */
    tg_box(&d, 60, 50, 400, 200, 1, 2, 8, 0, 0, 0);
    tg_box(&d, 3800, 0, 3900, 10, 1, 2, 0, 0, 0, 0);
    EXPECT(d.grid.head.boxes == 1 && d.x0 == 60 && d.y0 == 50 && d.x1 == 400 && d.y1 == 200);
    /* half size: the dispatch covers the frame texels under it, rounded out */
    tg_finish(&d, 1920, 1080);
    EXPECT(d.grid.head.origin == (30u | 25u << 16) && d.grid.head.size == (170u | 75u << 16));
    tg_frame(&d, 3840, 2160);
    tg_finish(&d, 3840, 2160);
    EXPECT(d.grid.head.origin == (60u | 50u << 16) && d.grid.head.size == (340u | 150u << 16));
    /* the graph: its rectangle and bars */
    const uint32_t lines[3] = { 10, 20, 999 };
    tg_graph(&d, 100, 300, 580, 452, 0x1234, lines);
    for (uint32_t i = 0; i < TEXT_BARS + 5; i++)
        tg_bar(&d, i * 50, i % 3);
    EXPECT(d.grid.head.graph_n == TEXT_BARS && d.grid.head.graph_line[2] == 0 && d.grid.head.graph_pal == 0x1234);
    EXPECT(d.grid.head.bar[1] == (50 | 1 << 12) && d.grid.head.bar[119] == (0xfff | 2 << 12) && d.y1 == 452);
    /* clear: the rows written and the boxes, nothing else left */
    tg_clear(&d);
    int left = 0;
    for (uint32_t i = 0; i < TEXT_COLS * TEXT_ROWS; i++)
        left += d.grid.cells[i] != 0;
    EXPECT(left == 0 && d.grid.head.boxes == 0 && d.grid.head.graph_n == 0 && d.x1 == 0);

    /* the upload: the same draft keeps its grid; a new one goes to the other grid once no frame in flight reads it */
    struct text_up u;
    memset(&u, 0, sizeof u);
    int copy = 0;
    EXPECT(tg_pick(&u, 111, 0x100040, 0, &copy) == 1 && copy == 1);
    u.seq[1] = 1; /* frame 1 reads grid 1 */
    EXPECT(tg_pick(&u, 111, 0x100040, 0, &copy) == 1 && copy == 0);
    u.seq[1] = 2;
    EXPECT(tg_pick(&u, 222, 0x200080, 0, &copy) == 0 && copy == 1); /* grid 0 was never used: free */
    u.seq[0] = 3;
    EXPECT(tg_pick(&u, 333, 0x100030, 1, &copy) == 0 && copy == 0); /* grid 1 is read by frame 2, the GPU is at 1: grid 0 again */
    u.seq[0] = 4;
    EXPECT(tg_pick(&u, 333, 0x100030, 2, &copy) == 1 && copy == 1); /* frame 2 is done */
    u.seq[1] = 5;
    EXPECT(tg_pick(&u, 333, 0x100030, 2, &copy) == 1 && copy == 0);
    EXPECT(tg_pick(&u, 222, 0x200080, 0xffffffffu, &copy) == 1 && copy == 0); /* 4 is newer than 0xffffffff: still read */

    /* review: a frame dispatches over the size of the grid it reads. A draft that shrinks while the other grid is in
     * flight reads the old grid once more: its size, not the draft's (else its right edge is cut for a frame). Played
     * with a stand-in for the GPU's grids: what each holds, and the size the pass is dispatched over */
    struct text_head gpu_head[2];
    memset(&u, 0, sizeof u), memset(gpu_head, 0, sizeof gpu_head);
    const uint32_t sizes[6] = { 0x200140, 0x200130, 0x200140, 0x200120, 0x200120, 0x200110 };
    const uint32_t gpu_at[6] = { 0, 0, 1, 1, 3, 3 }; /* the end marker the GPU wrote last before each frame */
    int cut = 0, old_kept = 0;
    for (uint32_t f = 0; f < 6; f++) {
        const uint32_t grid = tg_pick(&u, 1000 + sizes[f], sizes[f], gpu_at[f], &copy);
        if (grid > 1) {
            cut++;
            continue;
        }
        if (copy)
            gpu_head[grid].size = sizes[f]; /* the draft goes into that grid */
        old_kept += !copy && u.sum[grid] != 1000 + sizes[f];
        cut += u.size[grid] != gpu_head[grid].size; /* the pass's size against the grid's own */
        u.seq[grid] = f + 1;
    }
    EXPECT(cut == 0 && old_kept >= 1);
    if (fails)
        printf("  grid sizes: cut %d old grid kept %d\n", cut, old_kept);
}

static struct ng_stats stats;
static struct ti_times times;

static void view_base(struct text_view *v)
{
    memset(v, 0, sizeof *v);
    v->level = 1;
    v->fps[0] = 30, v->fps[1] = 30, v->fps[2] = 60;
    v->gen = TI_GEN_MOTION;
    v->render_w = 2560, v->render_h = 1440, v->shown_w = 3840, v->shown_h = 2160;
    v->lag_ms = 33;
    v->stats = &stats;
    v->times = &times;
    v->slot = 1667;
    v->version = "1.0.0-beta1";
    v->running = 1;
}

static void compose_tests(void)
{
    struct text_view v;
    tg_frame(&d, 3840, 2160);
    /* nothing to show: nothing drawn */
    view_base(&v);
    v.level = 0;
    EXPECT(ti_compose(&d, &v) == 0 && d.x1 == 0);
    /* level 1: the rates in the counter's old place (64, 64), on a dark backing */
    view_base(&v);
    EXPECT(ti_compose(&d, &v) == 1);
    EXPECT(!strcmp(row_text(2), "    R 30  G 30  T 60") && colour_of(2, "R") == PAL_LABEL && colour_of(2, "30") == PAL_VALUE);
    EXPECT(d.grid.head.boxes == 1 && !row_has(3, "MOTION"));
    v.fps[0] = v.fps[1] = v.fps[2] = -1;
    ti_compose(&d, &v);
    EXPECT(!strcmp(row_text(2), "    R --  G --  T --") && colour_of(2, "--") == PAL_LABEL);
    v.running = 0, v.fps[0] = 29;
    ti_compose(&d, &v);
    EXPECT(!strcmp(row_text(2), "    FG OFF  R 29") && colour_of(2, "FG OFF") == PAL_AMBER);
    /* 1920 x 1080: the same place on screen, twice the layout texels */
    tg_frame(&d, 1920, 1080);
    view_base(&v);
    ti_compose(&d, &v);
    EXPECT(!strcmp(row_text(4), "       R 30  G 30  T 60"));
    tg_frame(&d, 3840, 2160);

    /* level 2: the stats; unknown readings as "--", warm and hot colours */
    view_base(&v);
    v.level = 2;
    stats = (struct ng_stats){ 7, 63, 75, 91, 41, 2230, 212 };
    for (int i = 0; i < 40; i++)
        ti_time(&times, 1000000ull + (uint64_t)i * 33333ull, 1000000ull);
    ti_compose(&d, &v);
    EXPECT(row_has(3, "MOTION  2560X1440 > 3840X2160") && colour_of(3, "MOTION") == PAL_CYAN);
    EXPECT(row_has(4, "FRAME 33.3 MS  LAG 33 MS"));
    EXPECT(!strcmp(row_text(5), "    CPU  63\x7f" "C  41%") && colour_of(5, "63") == PAL_VALUE);
    EXPECT(!strcmp(row_text(6), "    GPU  75\x7f" "C  2230 MHZ") && colour_of(6, "75") == PAL_AMBER);
    EXPECT(!strcmp(row_text(7), "    FAN  91%   POWER 212 W") && colour_of(7, "91") == PAL_RED);
    stats.seq = 0; /* nothing sampled yet */
    v.render_w = 0, v.lag_ms = -1, v.gen = TI_GEN_MIX, v.hdr = 1;
    ti_compose(&d, &v);
    EXPECT(row_has(3, "MIX  3840X2160 HDR") && colour_of(3, "MIX") == PAL_AMBER && row_has(4, "LAG --"));
    EXPECT(!strcmp(row_text(5), "    CPU  --    --") && !strcmp(row_text(7), "    FAN  --    POWER --"));
    EXPECT(!row_has(8, "MAX") && d.grid.head.graph_n == 0);

    /* level 3: the graph. 33.3 ms as usual, a 60 ms frame red (over 1.75 x), a 45 ms one amber (over 1.25 x) */
    v.level = 3;
    ti_time(&times, 1000000ull + 39 * 33333ull + 60000ull, 1000000ull);
    ti_time(&times, 1000000ull + 39 * 33333ull + 60000ull + 45000ull, 1000000ull);
    ti_compose(&d, &v);
    struct ti_times_sum s;
    ti_times_sum(&times, &s);
    EXPECT(s.n == 41 && s.usual == 3325 && s.max == 6000 && s.spikes == 1);
    const struct text_head *h = &d.grid.head;
    EXPECT(h->graph_n == 41 && (h->bar[0] >> 12) == 0 && (h->bar[39] >> 12) == 2 && (h->bar[40] >> 12) == 1);
    /* 4 display frames of 16.67 ms tall: 33.3 ms is half */
    const uint32_t gh = (h->graph_z >> 16) - (h->graph_a >> 16);
    EXPECT((h->bar[0] & 0xfff) == gh * 3333 / 6668 && h->graph_line[1] == gh / 2);
    EXPECT(row_has(13, "MAX 60 MS  SPIKES 1") && colour_of(13, "60 MS") == PAL_RED && colour_of(13, "1") == PAL_RED);
    EXPECT((h->graph_a & 0xffff) == 80 && (h->graph_z & 0xffff) == 80 + TEXT_BARS * 4);
}

static void banner_intro_tests(void)
{
    struct text_view v;
    tg_frame(&d, 3840, 2160);
    /* the banner at the right edge: version and rates, then what runs */
    view_base(&v);
    v.level = 0, v.banner = NG_BANNER_START, v.banner_alpha = 255, v.mode = 1;
    EXPECT(ti_compose(&d, &v) == 1);
    const char *want = "PS5 FGNG 1.0.0-BETA1 - 40 TO 120 FPS";
    EXPECT(!strcmp(row_text(2) + 192 - 3 - strlen(want), want) && colour_of(2, "PS5") == PAL_BANNER_TITLE);
    EXPECT(row_has(3, "FRAME GEN ON: MOTION") && (uint8_t)(d.grid.head.palette[PAL_BANNER_TITLE] >> 24) == 255);
    /* Unlocked (mode 3): named so, no frame rates of the generator's */
    EXPECT(!strcmp(ti_mode_text(3), "UNLOCKED") && !strcmp(ti_mode_text(2), "60 TO 120 FPS") && !strcmp(ti_mode_text(0), "30 TO 60 FPS"));
    v.mode = 3;
    ti_compose(&d, &v);
    EXPECT(row_has(2, "PS5 FGNG 1.0.0-BETA1 - UNLOCKED"));
    v.mode = 1;
    v.banner = NG_BANNER_FSR3_4K, v.banner_alpha = 128;
    ti_compose(&d, &v);
    EXPECT(row_has(3, "FSR3 NEEDS A 4K OUTPUT: MOTION IS USED") && colour_of(3, "FSR3") == PAL_BANNER_WARN);
    EXPECT((uint8_t)(d.grid.head.palette[PAL_BANNER_WARN] >> 24) == 128);
    for (uint32_t r = NG_BANNER_FSR3_MEMORY; r < NG_BANNER_COUNT; r++)
        EXPECT(strlen(ti_banner_text(r)) > 20 && strlen(ti_banner_text(r)) < 64);

    /* the intro: the logo alone in the middle, a third of the frame wide, fading with its alpha. No version, no state,
     * no patch counts, no text at all without a refusal */
    view_base(&v);
    v.level = 0, v.intro = 1, v.intro_alpha = 200, v.patches_on = 6, v.patches_refused = 1, v.xml_on = 2;
    v.generator = 1, v.gen = TI_GEN_MIX;
    EXPECT(ti_compose(&d, &v) == 1);
    const struct text_head *h = &d.grid.head;
    EXPECT(h->logo_a == (1330u | 900u << 16) && h->logo_z == (2510u | 1260u << 16) && h->logo_pal == PAL_LOGO);
    EXPECT(h->boxes == 0 && d.rows_lo == TEXT_ROWS && !row_has(2, "PS5 FGNG") && !row_has(0, "FGNG"));
    /* the pink of the game's VI, fading with the intro; no mark without v.mark */
    EXPECT((uint8_t)(h->palette[PAL_LOGO] >> 24) == 200 && (h->palette[PAL_LOGO] & 0xffffffu) == (255u | 131u << 8 | 185u << 16));
    EXPECT(h->palette[PAL_MARK] == (255u | 131u << 8 | 185u << 16 | 255u << 24) && h->mark_z == 0);
    /* the logo's field keeps its shape: 5 layout texels a field texel at 4K */
    EXPECT((h->logo_z & 0xffff) - (h->logo_a & 0xffff) == 5 * TEXT_LOGO_W && (h->logo_z >> 16) - (h->logo_a >> 16) == 5 * TEXT_LOGO_H);
    tg_finish(&d, 3840, 2160);
    EXPECT(h->origin == (1330u | 900u << 16) && h->size == (1180u | 360u << 16));
    /* a refusal keeps its line under the logo: centred, on a dark backing that fades with it */
    v.refusal = NG_BANNER_NO_MOTION;
    ti_compose(&d, &v);
    const char *why = ti_banner_text(NG_BANNER_NO_MOTION);
    EXPECT(row_has(40, why) && colour_of(40, "THE") == PAL_INTRO_WARN && h->logo_z != 0);
    EXPECT((uint32_t)(strstr(row_text(40), why) - row_text(40)) == (192 - (uint32_t)strlen(why)) / 2);
    EXPECT(h->boxes == 1 && (h->box[0].c0 >> 24) == (150 * 200 + 127) / 255 && (h->box[0].a >> 16) >= 1260 - 10);
    /* laid out unseen (the first look, alpha 0): there all the same, so the pass measures the picture under it */
    v.refusal = 0, v.intro_alpha = 0;
    EXPECT(ti_compose(&d, &v) == 1 && h->logo_z != 0 && (h->palette[PAL_LOGO] >> 24) == 0);
    v.intro = 0;
    EXPECT(ti_compose(&d, &v) == 0 && h->logo_z == 0);
    /* 1920 x 1080: the same place on screen; 2560 x 1440: a whole number of layout texels a field texel */
    v.intro = 1, v.intro_alpha = 255;
    tg_frame(&d, 1920, 1080);
    ti_compose(&d, &v);
    tg_finish(&d, 1920, 1080);
    EXPECT(h->logo_a == (1330u | 900u << 16) && h->origin == (665u | 450u << 16) && h->size == (590u | 180u << 16));
    tg_frame(&d, 2560, 1440);
    ti_compose(&d, &v);
    EXPECT(h->logo_a == (926u | 612u << 16) && h->logo_z == (1634u | 828u << 16));
    tg_frame(&d, 3840, 2160);

    /* the pass's measurement: more than 1 in 64 texels under the logo not black is the game's own picture */
    EXPECT(ti_picture(0, 0) == -1 && ti_picture(640, 0) == 0 && ti_picture(640, 10) == 0 && ti_picture(640, 11) == 1);
    EXPECT(ti_picture(100, 100) == 1);
    /* the pass's counts as it leaves them: the black texels and the others apart, the samples the two together. The
     * console's three readings of 2026-12-09 ("lit 229222", "lit 413400", "lit 7491 of 1000") were these counts with
     * the black ones taken for the samples: 2072 samples each (one 4K frame under the old logo), 9, 5 and 244 black */
    uint32_t samples, per_mille;
    EXPECT(ti_seen(9, 2063, &samples, &per_mille) == 1 && samples == 2072 && per_mille == 995 && 2063u * 1000u / 9u == 229222u);
    EXPECT(ti_seen(5, 2067, &samples, &per_mille) == 1 && per_mille == 997 && 2067u * 1000u / 5u == 413400u);
    EXPECT(ti_seen(244, 1828, &samples, &per_mille) == 1 && per_mille == 882 && 1828u * 1000u / 244u == 7491u);
    /* a black screen: lit 0, black; all lit: the game's picture, where the old reading saw no samples at all */
    EXPECT(ti_seen(2072, 0, &samples, &per_mille) == 0 && samples == 2072 && per_mille == 0);
    EXPECT(ti_seen(0, 2072, &samples, &per_mille) == 1 && samples == 2072 && per_mille == 1000);
    EXPECT(ti_seen(0, 0, &samples, &per_mille) == -1 && samples == 0 && per_mille == 0);

    /* the intro's clock: waits for the first frame it may draw in, looks unseen until a measurement says black, fades
     * in, shows until the world ran 1.5 s, fades out */
    struct ti_intro in;
    memset(&in, 0, sizeof in);
    uint32_t ms = 1000, a = 0;
    EXPECT(ti_intro_step(&in, ms, 0, 0, 0, 1, 1, -1) == 0 && in.state == TI_INTRO_WAIT);
    EXPECT(ti_intro_step(&in, ms += 33, 1, 0, 0, 1, 1, -1) == 0 && in.state == TI_INTRO_LOOK);
    EXPECT(ti_intro_step(&in, ms += 33, 1, 0, 0, 1, 1, -1) == 0 && in.state == TI_INTRO_LOOK);
    EXPECT(ti_intro_step(&in, ms += 33, 1, 0, 0, 1, 1, 0) == 0 && in.state == TI_INTRO_SHOW);
    EXPECT(ti_intro_step(&in, ms + TI_FADE_IN_MS / 2, 1, 0, 0, 1, 1, 0) == 127);
    for (ms += TI_FADE_IN_MS; ms < 30000; ms += 33) /* the game's black screen: no upscaler, black under the logo */
        a = ti_intro_step(&in, ms, 1, 0, 0, 1, 1, (ms / 33) % 4 ? -1 : 0);
    EXPECT(a == 255 && in.state == TI_INTRO_SHOW);
    for (uint32_t i = 0; i < 40; i++, ms += 33) /* the world, one flip without a call in between */
        a = ti_intro_step(&in, ms, 1, i == 20 ? 0 : 1, 100 + i, 1, 1, -1);
    EXPECT(in.state == TI_INTRO_SHOW);
    uint32_t fade_seen = 0;
    for (uint32_t i = 0; i < 100; i++, ms += 33) {
        a = ti_intro_step(&in, ms, 1, 1, 200 + i, 1, 1, -1);
        fade_seen += a > 0 && a < 255;
    }
    EXPECT(in.state == TI_INTRO_DONE && a == 0 && fade_seen >= 22 && fade_seen <= 25);
    EXPECT(in.end == NG_INTRO_WORLD && in.shown_ms > 28000 && in.black_ms == 0);
    EXPECT(ti_intro_step(&in, ms, 1, 0, 0, 1, 1, 0) == 0 && in.state == TI_INTRO_DONE); /* over for good */
    /* two misses in a row start the world's wait again */
    memset(&in, 0, sizeof in);
    ti_intro_step(&in, 0, 1, 0, 0, 1, 1, -1);
    ti_intro_step(&in, 1, 1, 0, 0, 1, 1, 0);
    for (ms = 33; ms < 6000; ms += 33)
        ti_intro_step(&in, ms, 1, (ms / 33) % 30 < 28, 10, 1, 1, -1);
    EXPECT(in.state == TI_INTRO_SHOW);

    /* the game's own picture under the logo: three measurements in a row end it, not before TI_INTRO_MIN_MS; a black
     * one between starts the count again, a frame with none new does not */
    memset(&in, 0, sizeof in);
    ti_intro_step(&in, 0, 1, 0, 0, 1, 1, -1);
    ti_intro_step(&in, 33, 1, 0, 0, 1, 1, 0);
    const int seq[6] = { 1, 1, 0, 1, -1, 1 };
    for (ms = 66; ms < 66 + 6 * 33; ms += 33)
        a = ti_intro_step(&in, ms, 1, 0, 0, 1, 1, seq[(ms - 66) / 33]);
    EXPECT(in.state == TI_INTRO_SHOW && in.lit_run == 2 && in.black_ms == 67);
    for (; ms < 33 + TI_INTRO_MIN_MS; ms += 33)
        a = ti_intro_step(&in, ms, 1, 0, 0, 1, 1, 1);
    EXPECT(in.state == TI_INTRO_SHOW && a == 255); /* the game moved on: the logo stays its least time */
    EXPECT(ti_intro_step(&in, 33 + TI_INTRO_MIN_MS, 1, 0, 0, 1, 1, 1) == 255 && in.state == TI_INTRO_FADE);
    EXPECT(in.end == NG_INTRO_PICTURE && in.shown_ms == TI_INTRO_MIN_MS);
    EXPECT(ti_intro_step(&in, 33 + TI_INTRO_MIN_MS + TI_FADE_MS, 1, 0, 0, 1, 1, 1) == 0 && in.state == TI_INTRO_DONE);
    /* after a long black screen: the third measurement in a row */
    memset(&in, 0, sizeof in);
    ti_intro_step(&in, 0, 1, 0, 0, 1, 1, -1);
    ti_intro_step(&in, 33, 1, 0, 0, 1, 1, 0);
    ti_intro_step(&in, 5000, 1, 0, 0, 1, 1, 1);
    ti_intro_step(&in, 5033, 1, 0, 0, 1, 1, -1);
    EXPECT(ti_intro_step(&in, 5066, 1, 0, 0, 1, 1, 1) == 255 && in.state == TI_INTRO_SHOW);
    EXPECT(ti_intro_step(&in, 5099, 1, 0, 0, 1, 1, 1) == 255 && in.state == TI_INTRO_FADE && in.black_ms == 5001);
    /* NG came in after the game's own picture was there: it keeps looking, unseen, for TI_LOOK_PICTURE_MS; the
     * picture all that time (measurements or none between them): no logo */
    memset(&in, 0, sizeof in);
    ti_intro_step(&in, 0, 1, 0, 0, 1, 1, -1);
    EXPECT(ti_intro_step(&in, 33, 1, 0, 0, 1, 1, 1) == 0 && in.state == TI_INTRO_LOOK);
    for (ms = 66; ms < TI_LOOK_PICTURE_MS; ms += 33)
        EXPECT(ti_intro_step(&in, ms, 1, 0, 0, 1, 1, (ms / 33) % 2 ? 1 : -1) == 0 && in.state == TI_INTRO_LOOK);
    EXPECT(ti_intro_step(&in, TI_LOOK_PICTURE_MS, 1, 0, 0, 1, 1, -1) == 0 && in.state == TI_INTRO_DONE &&
           in.end == NG_INTRO_PICTURE_FIRST);
    EXPECT(in.shown_ms == 0 && ti_intro_step(&in, ms + 33, 1, 0, 0, 1, 1, 0) == 0 && in.state == TI_INTRO_DONE);
    EXPECT(in.black_ms == 0); /* the screen was never black under the logo: no black time */
    /* a picture at the first look, black after it (the game's first frames before its black screen): the logo shows
     * at the third measurement of black in a row, a frame with none new between them does not count */
    memset(&in, 0, sizeof in);
    ti_intro_step(&in, 0, 1, 0, 0, 1, 1, -1);
    ti_intro_step(&in, 33, 1, 0, 0, 1, 1, 1);
    ti_intro_step(&in, 66, 1, 0, 0, 1, 1, 1);
    EXPECT(ti_intro_step(&in, 1434, 1, 0, 0, 1, 1, 0) == 0 && in.state == TI_INTRO_LOOK);
    EXPECT(ti_intro_step(&in, 1467, 1, 0, 0, 1, 1, -1) == 0 && in.state == TI_INTRO_LOOK);
    EXPECT(ti_intro_step(&in, 1480, 1, 0, 0, 1, 1, 0) == 0 && in.state == TI_INTRO_LOOK);
    EXPECT(ti_intro_step(&in, 1500, 1, 0, 0, 1, 1, 0) == 0 && in.state == TI_INTRO_SHOW && in.black_ms == 0);
    EXPECT(ti_intro_step(&in, 1500 + TI_FADE_IN_MS, 1, 0, 0, 1, 1, -1) == 255 && in.state == TI_INTRO_SHOW);
    /* the game's splash cards with a short dip to black between them: picture, black, picture keeps looking, unseen,
     * and the pictures until TI_LOOK_PICTURE_MS end it without a logo */
    memset(&in, 0, sizeof in);
    ti_intro_step(&in, 0, 1, 0, 0, 1, 1, -1);
    ti_intro_step(&in, 33, 1, 0, 0, 1, 1, 1);
    EXPECT(ti_intro_step(&in, 66, 1, 0, 0, 1, 1, 0) == 0 && in.state == TI_INTRO_LOOK);
    EXPECT(ti_intro_step(&in, 99, 1, 0, 0, 1, 1, 0) == 0 && in.state == TI_INTRO_LOOK);
    EXPECT(ti_intro_step(&in, 132, 1, 0, 0, 1, 1, 1) == 0 && in.state == TI_INTRO_LOOK && in.black_run == 0);
    for (ms = 165; ms < TI_LOOK_PICTURE_MS; ms += 33)
        EXPECT(ti_intro_step(&in, ms, 1, 0, 0, 1, 1, (ms / 33) % 3 ? 1 : 0) == 0 && in.state == TI_INTRO_LOOK);
    EXPECT(ti_intro_step(&in, TI_LOOK_PICTURE_MS, 1, 0, 0, 1, 1, 0) == 0 && in.state == TI_INTRO_DONE &&
           in.end == NG_INTRO_PICTURE_FIRST && in.shown_ms == 0);
    /* no measurement back in TI_LOOK_MS: no logo */
    memset(&in, 0, sizeof in);
    ti_intro_step(&in, 5, 1, 0, 0, 1, 1, -1);
    EXPECT(ti_intro_step(&in, 5 + TI_LOOK_MS - 1, 1, 0, 0, 1, 1, -1) == 0 && in.state == TI_INTRO_LOOK);
    EXPECT(ti_intro_step(&in, 5 + TI_LOOK_MS, 1, 0, 0, 1, 1, -1) == 0 && in.end == NG_INTRO_UNMEASURED);
    /* not shown at all (10-bit frames while frame generation waits, core/text.c): only before the first frame it may
     * draw in; once it looked, the call changes nothing */
    memset(&in, 0, sizeof in);
    ti_intro_step(&in, 5, 0, 0, 0, 1, 1, -1);
    ti_intro_skip(&in, NG_INTRO_DEPTH);
    EXPECT(in.state == TI_INTRO_DONE && in.end == NG_INTRO_DEPTH && in.shown_ms == 0 && in.black_ms == 0);
    EXPECT(ti_intro_step(&in, 40, 1, 0, 0, 1, 1, 0) == 0 && in.state == TI_INTRO_DONE && in.end == NG_INTRO_DEPTH);
    memset(&in, 0, sizeof in);
    ti_intro_step(&in, 5, 1, 0, 0, 1, 1, -1);
    ti_intro_skip(&in, NG_INTRO_DEPTH);
    EXPECT(in.state == TI_INTRO_LOOK && in.end == NG_INTRO_NOT_YET);
    /* the time limit */
    memset(&in, 0, sizeof in);
    ti_intro_step(&in, 5, 1, 0, 0, 1, 1, -1);
    ti_intro_step(&in, 6, 1, 0, 0, 1, 1, 0);
    EXPECT(ti_intro_step(&in, 6 + TI_INTRO_MS - 1, 1, 0, 0, 1, 1, 0) == 255);
    EXPECT(ti_intro_step(&in, 6 + TI_INTRO_MS, 1, 0, 0, 1, 1, 0) == 255 && in.state == TI_INTRO_FADE && in.end == NG_INTRO_TIME);
    EXPECT(ti_intro_step(&in, 6 + TI_INTRO_MS + TI_FADE_MS / 2, 1, 0, 0, 1, 1, 0) == 128);
    /* switched off: never, or ends at once; switched off while fading keeps the reason it faded */
    memset(&in, 0, sizeof in);
    EXPECT(ti_intro_step(&in, 5, 1, 0, 0, 0, 1, -1) == 0 && in.state == TI_INTRO_DONE && in.end == NG_INTRO_OFF);
    memset(&in, 0, sizeof in);
    ti_intro_step(&in, 5, 1, 0, 0, 1, 1, -1);
    ti_intro_step(&in, 6, 1, 0, 0, 1, 1, 0);
    EXPECT(ti_intro_step(&in, 40, 1, 0, 0, 0, 1, -1) == 0 && in.state == TI_INTRO_DONE && in.end == NG_INTRO_OFF);
    EXPECT(in.shown_ms == 34); /* switched off while shown: how long it was up */
    memset(&in, 0, sizeof in);
    ti_intro_step(&in, 5, 1, 0, 0, 1, 1, -1);
    ti_intro_step(&in, 6, 1, 0, 0, 1, 1, 0);
    ti_intro_step(&in, 6 + TI_INTRO_MS, 1, 0, 0, 1, 1, 0);
    EXPECT(ti_intro_step(&in, 7 + TI_INTRO_MS, 1, 0, 0, 0, 1, -1) == 0 && in.end == NG_INTRO_TIME);
    /* NG came in while the world already runs (the loader sent mid-game): no intro */
    memset(&in, 0, sizeof in);
    EXPECT(ti_intro_step(&in, 5, 1, 1, TI_WORLD_CALLS, 1, 1, -1) == 0 && in.state == TI_INTRO_DONE &&
           in.end == NG_INTRO_WORLD_FIRST);
    /* review: without the upscaler's hook the world is never seen (no calls): the intro ends after a short time, not
     * after 120 s over the game */
    memset(&in, 0, sizeof in);
    ti_intro_step(&in, 5, 1, 0, 0, 1, 0, -1);
    ti_intro_step(&in, 6, 1, 0, 0, 1, 0, 0);
    EXPECT(ti_intro_step(&in, 6 + TI_INTRO_BLIND_MS - 1, 1, 0, 0, 1, 0, 0) == 255 && in.state == TI_INTRO_SHOW);
    EXPECT(ti_intro_step(&in, 6 + TI_INTRO_BLIND_MS, 1, 0, 0, 1, 0, 0) == 255 && in.state == TI_INTRO_FADE);
    EXPECT(ti_intro_step(&in, 6 + TI_INTRO_BLIND_MS + TI_FADE_MS, 1, 0, 0, 1, 0, 0) == 0 && in.state == TI_INTRO_DONE &&
           in.end == NG_INTRO_BLIND);
    EXPECT(TI_INTRO_BLIND_MS + TI_FADE_MS <= 15000u && TI_FADE_IN_MS < TI_INTRO_MIN_MS);

    /* the banner's clock: START after the intro, each reason once, a stage's end at once */
    struct ti_banner b;
    memset(&b, 0, sizeof b);
    const uint32_t start = 1u << NG_BANNER_START, fsr = 1u << NG_BANNER_FSR3_4K, refused = 1u << NG_BANNER_REFUSED;
    EXPECT(ti_banner_step(&b, 100, start | fsr, 1, &a) == 0 && a == 0); /* the intro is up */
    EXPECT(ti_banner_step(&b, 200, start | fsr, 0, &a) == NG_BANNER_START && a == 255);
    EXPECT(ti_banner_step(&b, 200 + TI_BANNER_MS - 250, start | fsr, 0, &a) == NG_BANNER_START && a == 127);
    EXPECT(ti_banner_step(&b, 200 + TI_BANNER_MS, start | fsr, 0, &a) == NG_BANNER_FSR3_4K && a == 255);
    EXPECT(ti_banner_step(&b, 300 + TI_BANNER_MS, start | fsr | refused, 0, &a) == NG_BANNER_REFUSED);
    EXPECT(ti_banner_step(&b, 400 + TI_BANNER_MS + TI_REFUSAL_MS, start | fsr | refused, 0, &a) == 0 && a == 0);
    EXPECT(b.done == (start | fsr | refused));
    memset(&b, 0, sizeof b);
    EXPECT(ti_banner_step(&b, 10, refused, 1, &a) == NG_BANNER_REFUSED); /* also while the intro is up */
}

/* the mark in place of the game's VI: its boxes and probes scale with the output's height, the same place on screen */
static void mark_tests(void)
{
    struct text_view v;
    const struct text_head *h = &d.grid.head;
    view_base(&v);
    v.level = 0, v.mark = 1;
    tg_frame(&d, 3840, 2160);
    EXPECT(ti_compose(&d, &v) == 1 && h->logo_z == 0 && h->boxes == 0 && d.rows_lo == TEXT_ROWS);
    /* 4K: the VI's box (with 3 texels of its 1080p view around it) covered, the field's 681 layout texels wide, its
     * letters from the VI's left and top edges (54 + 4 x 2.886 = 65.5, 80 + 11.5 = 91.5: 32.8 and 45.8 at 1080p) */
    EXPECT(h->mark_a == (58u | 84u << 16) && h->mark_z == (324u | 284u << 16));
    EXPECT(h->mark_fa == (54u | 80u << 16) && h->mark_fz == (735u | 288u << 16));
    EXPECT(h->mark_pal == (PAL_MARK | TEXT_PROBES << 8 | 4u << 16 | TEXT_MARK_ALONE)); /* nothing else in the grid */
    /* the probes in frame texels, two texels each way down a column for the pink ones */
    EXPECT(h->probe[0] == (80u | 94u << 13 | TEXT_PROBE_PINK << 26 | 2u << 28));
    EXPECT(h->probe[3] == (282u | 273u << 13 | TEXT_PROBE_PINK << 26 | 2u << 28));
    EXPECT(h->probe[4] == (274u | 156u << 13 | TEXT_PROBE_COVER << 26 | 2u << 28));
    EXPECT(h->probe[8] == (36u | 182u << 13 | TEXT_PROBE_PANEL << 26 | 2u << 28));
    uint32_t pink = 0, panel = 0, cover = 0;
    for (uint32_t i = 0; i < TEXT_PROBES; i++) {
        const uint32_t kind = h->probe[i] >> 26 & 3u, x = h->probe[i] & 0x1fffu, y = h->probe[i] >> 13 & 0x1fffu;
        pink += kind == TEXT_PROBE_PINK, panel += kind == TEXT_PROBE_PANEL, cover += kind == TEXT_PROBE_COVER;
        EXPECT(x < 3840 && y < 2160 && x * 2 < 3840 / 4 && y < 2160 / 6); /* all at the top left */
    }
    EXPECT(pink == 4 && panel == 6 && cover == 4);
    tg_finish(&d, 3840, 2160);
    EXPECT(h->origin == (54u | 80u << 16) && h->size == (681u | 208u << 16)); /* the pass covers both boxes */
    /* 1080p: the same layout texels, the probes at half, one texel each way */
    tg_frame(&d, 1920, 1080);
    v.shown_w = 1920, v.shown_h = 1080;
    ti_compose(&d, &v);
    EXPECT(h->mark_a == (58u | 84u << 16) && h->mark_fz == (735u | 288u << 16));
    EXPECT(h->probe[0] == (40u | 47u << 13 | TEXT_PROBE_PINK << 26 | 1u << 28));
    tg_finish(&d, 1920, 1080);
    EXPECT(h->origin == (27u | 40u << 16) && h->size == (341u | 104u << 16));
    /* 1440p: two thirds of the 4K places */
    tg_frame(&d, 2560, 1440);
    v.shown_w = 2560, v.shown_h = 1440;
    ti_compose(&d, &v);
    EXPECT(h->mark_fa == (36u | 53u << 16) && h->probe[0] == (53u | 62u << 13 | TEXT_PROBE_PINK << 26 | 1u << 28));
    /* not 16:9: the VI's place is not known, no mark; nor without v.mark */
    tg_frame(&d, 1920, 1200);
    v.shown_w = 1920, v.shown_h = 1200;
    EXPECT(ti_compose(&d, &v) == 0 && h->mark_z == 0);
    tg_frame(&d, 3840, 2160);
    v.shown_w = 3840, v.shown_h = 2160, v.mark = 0;
    EXPECT(ti_compose(&d, &v) == 0 && h->mark_z == 0);
    /* with the rates and the intro: all of them in one draft */
    v.mark = 1, v.level = 1, v.intro = 1, v.intro_alpha = 255;
    EXPECT(ti_compose(&d, &v) == 1 && h->mark_z != 0 && h->logo_z != 0 && h->boxes == 1 && row_has(2, "R 30"));
    EXPECT(h->mark_pal == (PAL_MARK | TEXT_PROBES << 8 | 4u << 16)); /* not alone: the pass reads the frame */
    /* each of the others alone with the mark also takes the flag away: the counter, the banner, the intro */
    v.intro = 0;
    EXPECT(ti_compose(&d, &v) == 1 && !(h->mark_pal & TEXT_MARK_ALONE));
    v.level = 0, v.intro = 1;
    EXPECT(ti_compose(&d, &v) == 1 && !(h->mark_pal & TEXT_MARK_ALONE));
    v.intro = 0, v.banner = NG_BANNER_START, v.banner_alpha = 255;
    EXPECT(ti_compose(&d, &v) == 1 && !(h->mark_pal & TEXT_MARK_ALONE) && row_has(2, "PS5 FGNG"));
    v.banner_alpha = 0; /* a banner not drawn: the mark alone again */
    EXPECT(ti_compose(&d, &v) == 1 && (h->mark_pal & TEXT_MARK_ALONE) && !row_has(2, "PS5 FGNG"));
}

int main(void)
{
    grid_tests();
    compose_tests();
    banner_intro_tests();
    mark_tests();
    if (fails) {
        printf("text_test: %d failed\n", fails);
        return 1;
    }
    printf("ok text_test\n");
    return 0;
}
