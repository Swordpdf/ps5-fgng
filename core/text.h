/* text.h - the parts of the text layer that need nothing of the game: the draft of a frame's grid and the choice of
 * the GPU's grid (core/textgrid.c), what is shown and the intro's and the banner's clocks (core/textinfo.c).
 * core/text.c puts them on the GPU. The PC test builds the two files alone (tests/host/text_test.c).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef NG_CORE_TEXT_H
#define NG_CORE_TEXT_H

#include <stdint.h>

#include "../common/ng_stats.h"

#define TEXT_COLS       192u
#define TEXT_ROWS       68u
#define TEXT_CELL_W     20u     /* layout texels */
#define TEXT_CELL_H     32u
#define TEXT_BOXES      16u
#define TEXT_BARS       120u    /* frames of the game in the graph */
#define TEXT_SHADOW     3u      /* shaders/text/text.comp SHADOW */
#define TEXT_GLYPH_BYTES 15360u /* tools/gen_font.py: 96 glyphs of 40 words */
#define TEXT_LOGO_W     160u    /* the intro's logo after them: a distance field of a byte a texel (tools/gen_font.py) */
#define TEXT_LOGO_H     64u
#define TEXT_FONT_BYTES (TEXT_GLYPH_BYTES + TEXT_LOGO_W * TEXT_LOGO_H) /* the whole file, binding 3 */
#define TEXT_MIN_W      1920u   /* frames narrower get no text */

/* the grid as shaders/text/text.comp reads it */
struct text_box_words {
    uint32_t a, z, c0, c1, radius, border, border_w, unused;
};
struct text_head {
    uint32_t origin, size, shift, boxes; /* frame texels; shift 1: a frame texel is two layout texels */
    uint32_t palette[16];
    uint32_t graph_a, graph_z, graph_n, graph_pal; /* layout texels; bars in use; palette indexes, 4 bits each */
    uint32_t graph_line[3];
    uint32_t unused[5];
    struct text_box_words box[TEXT_BOXES];
    uint16_t bar[TEXT_BARS]; /* height | kind << 12 */
    uint32_t logo_a, logo_z;  /* the intro's logo: layout texels, x1 y1 outside; logo_z 0 = none */
    uint32_t logo_pal;        /* palette indexes: top | bottom << 4 | glow << 8 */
    uint32_t unused2[33];
};
_Static_assert(sizeof(struct text_head) == 1024, "the cells start at word 256 (shaders/text/text.comp)");
struct text_grid {
    struct text_head head;
    uint16_t cells[TEXT_COLS * TEXT_ROWS]; /* code | shadow 0x80 | palette << 8 */
};

/* the palette */
enum { PAL_NONE, PAL_VALUE, PAL_LABEL, PAL_CYAN, PAL_AMBER, PAL_RED, PAL_PINK, PAL_GREEN, PAL_LINE,
       PAL_LOGO_TOP, PAL_LOGO_BOTTOM, PAL_LOGO_GLOW, PAL_INTRO_WARN, PAL_BANNER_TITLE, PAL_BANNER_TEXT, PAL_BANNER_WARN };

/* this frame's grid, filled on the CPU */
struct text_draft {
    struct text_grid grid;
    uint32_t x0, y0, x1, y1;        /* layout texels with anything, x1 y1 outside; x1 = 0: nothing */
    uint32_t rows_lo, rows_hi;      /* rows with cells in them */
    uint32_t layout_w, layout_h;    /* the frame in layout texels */
};

/* the frame's size: 0 = too small for text. Then tg_clear */
int tg_frame(struct text_draft *d, uint32_t shown_w, uint32_t shown_h);
void tg_clear(struct text_draft *d);
void tg_palette(struct text_draft *d, uint32_t index, uint32_t rgba);
/* a string from cell (col, row) in palette colour `colour`, with a shadow or not; returns the cell after it.
 * Lower case is drawn as capitals */
uint32_t tg_put(struct text_draft *d, uint32_t col, uint32_t row, const char *s, uint32_t colour, uint32_t shadow);
uint32_t tg_len(const char *s);
/* a box in layout texels: c0 to c1 (RGBA8) top to bottom, or left to right, rounded, with a border */
void tg_box(struct text_draft *d, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t c0, uint32_t c1, uint32_t radius,
            uint32_t along_x, uint32_t border, uint32_t border_w);
/* the intro's logo (the font file's field) over the box x0 y0 to x1 y1 in layout texels, its top, bottom and glow
 * colours palette indexes */
void tg_logo(struct text_draft *d, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint32_t top, uint32_t bottom,
             uint32_t glow);
/* the graph's place and its lines; its bars by tg_bar, oldest first */
void tg_graph(struct text_draft *d, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint32_t pal, const uint32_t line[3]);
void tg_bar(struct text_draft *d, uint32_t height, uint32_t kind);
/* the part of the frame the pass covers (head origin and size), in frame texels */
void tg_finish(struct text_draft *d, uint32_t shown_w, uint32_t shown_h);
uint64_t tg_sum(const struct text_draft *d);

/* the two grids in NG's GPU block: the frames in flight keep the one they were given. size: the part of the frame
 * each covers (its head's size): a pass is dispatched over the size of the grid it reads, not the draft's */
struct text_up {
    uint32_t now, ok[2], seq[2];
    uint64_t sum[2];
    uint32_t size[2];
};
/* the grid this frame reads, from the draft's sum and size and the end marker the GPU wrote last; *copy = 1: the
 * draft must go into it first. 2 = none (never after the first frame) */
uint32_t tg_pick(struct text_up *u, uint64_t sum, uint32_t size, uint32_t marker, int *copy);

/* --- what is shown (core/textinfo.c) --- */

/* the frame times of the game, in hundredths of a ms, oldest first */
struct ti_times {
    uint16_t t[TEXT_BARS];
    uint32_t n, next;
    uint64_t last;
};
void ti_time(struct ti_times *t, uint64_t ticks, uint64_t tsc_hz);
uint32_t ti_time_at(const struct ti_times *t, uint32_t i); /* i = 0 the oldest */
/* the usual frame time (the most common 0.5 ms step), the longest, how many over 1.5 x usual, the mean of the last 30 */
struct ti_times_sum {
    uint32_t usual, max, spikes, mean, n;
};
void ti_times_sum(const struct ti_times *t, struct ti_times_sum *out);

enum { TI_GEN_MIX, TI_GEN_MOTION, TI_GEN_FSR3, TI_GEN_LSFG, TI_GEN_OFF }; /* the first four: core.h's GEN_* */
enum { TI_INTRO_WAIT, TI_INTRO_LOOK, TI_INTRO_SHOW, TI_INTRO_FADE, TI_INTRO_DONE };

struct text_view {
    uint32_t level;           /* the setting fps_counter: 0 nothing, 1 the rates, 2 the stats, 3 the stats and the graph */
    int32_t fps[3];           /* R G T; -1 = not known */
    uint32_t gen;             /* TI_GEN_* this frame */
    uint32_t render_w, render_h, shown_w, shown_h; /* render 0 = not known */
    int32_t lag_ms;           /* -1 = not known */
    const struct ng_stats *stats; /* 0 = none */
    const struct ti_times *times;
    uint32_t slot;            /* the display's frame, hundredths of a ms; 0 = not known */
    const char *version;      /* 0 = not known */
    uint32_t mode, generator, hdr; /* the settings mode and generator; 1 = 10-bit output */
    uint32_t banner, banner_alpha; /* enum ng_text_banner, 0..255 */
    uint32_t intro;           /* 1 = the intro's logo is laid out (its alpha may be 0: the picture under it is measured) */
    uint32_t intro_alpha;     /* 0..255 */
    uint32_t running;         /* 1 = the stage shows added frames, 0 = it is paused */
    uint32_t patches_on, patches_refused, xml_on, xml_refused;
    uint32_t refusal;         /* the first refusal now (enum ng_text_banner), for the intro's last line; 0 = none */
};
/* the draft for this frame; 0 = nothing to draw */
int ti_compose(struct text_draft *d, const struct text_view *v);
const char *ti_mode_text(uint32_t mode);
const char *ti_banner_text(uint32_t banner);

/* the intro: the logo in the middle of the screen while the game shows black at its start (its logo movie skipped).
 * From the first frame the layer may draw in, the logo is laid out unseen (alpha 0) and the pass measures the game's
 * picture under it (ti_picture). Still black: the logo fades in over TI_FADE_IN_MS. Not black any more (the game's own
 * picture came before NG could draw), the world already running (TI_WORLD_CALLS calls of the upscaler seen), or no
 * answer within TI_LOOK_MS: no intro. Shown, it stays until the game's own picture is under it TI_LIT_RUNS
 * measurements in a row, but at least TI_INTRO_MIN_MS; until the world runs (the upscaler in each frame for
 * TI_WORLD_MS), at once; or until TI_INTRO_MS passed. Then it fades out over TI_FADE_MS. Without the upscaler's hook NG
 * cannot see the world: the intro ends after TI_INTRO_BLIND_MS (the banner saying so follows it) */
#define TI_INTRO_MS       120000u
#define TI_INTRO_BLIND_MS 10000u
#define TI_INTRO_MIN_MS   2000u
#define TI_LOOK_MS        1000u
#define TI_LIT_RUNS       3u
#define TI_WORLD_MS       1500u
#define TI_FADE_IN_MS     600u
#define TI_FADE_MS        800u
#define TI_WORLD_CALLS    60u
struct ti_intro {
    uint32_t state, t0, shown_at, fade_at, from, world_at, miss, lit_run;
    uint32_t end;      /* enum ng_intro_end (common/ng_text.h) */
    uint32_t shown_ms; /* the logo was up this long before its fade; 0 = never */
    uint32_t black_ms; /* from the first frame the layer could draw to the first measurement of the game's own picture
                        * while the logo was up (a picture at the first look is none); 0 = none seen */
};
/* the pass's measurement (core/text.c): of `samples` texels under the logo where it draws nothing (beyond its glow),
 * `lit` were not black. 1 = the game's own picture, 0 = black, -1 = nothing measured */
int ti_picture(uint32_t samples, uint32_t lit);
/* once a frame of the game. ms: a millisecond clock; can_draw: the layer may draw this frame; calls: the upscaler's
 * calls since the frame before; total: all its calls so far; on: the setting intro; hooked: the upscaler's hook is
 * in (calls and total mean something); picture: ti_picture of a frame drawn with the logo laid out, -1 = none new.
 * Returns the alpha, 0..255; the logo is laid out in TI_INTRO_LOOK, TI_INTRO_SHOW and TI_INTRO_FADE */
uint32_t ti_intro_step(struct ti_intro *s, uint32_t ms, int can_draw, uint32_t calls, uint64_t total, int on, int hooked,
                       int picture);
/* the intro will not be shown (end: enum ng_intro_end): only while it waits for its first frame, before it looked */
void ti_intro_skip(struct ti_intro *s, uint32_t end);

/* the banner: each reason once, START after the intro (stage-ending reasons at once), TI_BANNER_MS each (refusals
 * TI_REFUSAL_MS), the last TI_BANNER_FADE_MS fading */
#define TI_BANNER_MS      6000u
#define TI_REFUSAL_MS     10000u
#define TI_BANNER_FADE_MS 500u
struct ti_banner {
    uint32_t done, now, since;
};
/* want: a bit for each reason true now; intro: 1 while the intro is up. Returns the reason on screen (0 none) and its
 * alpha in *alpha */
uint32_t ti_banner_step(struct ti_banner *b, uint32_t ms, uint32_t want, int intro, uint32_t *alpha);

#endif
