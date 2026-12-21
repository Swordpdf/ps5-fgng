/* radiocard.c - see radiocard.h. SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The card's look is krismodh's radio-card patch for ps5-mvfg: the station in small capitals, the title, the artist,
 * each with a soft shadow and no box. Each texel's colour index holds its line's colour, its ink (16 steps) and its
 * shadow (5 steps beside ink, 16 alone).
 */
#include "radiocard.h"

enum { INKS = 3, SHADOWS = 5, LEVELS = 15, LINE_MAX = 128 };
static const uint8_t ink_colour[INKS][3] = { { 214, 220, 232 }, { 252, 252, 254 }, { 196, 203, 218 } };
static const uint8_t ink_alpha[INKS] = { 235, 255, 242 };
#define SHADOW_FULL 168u /* of 255: three shadows of 30 % on each other */

static uint32_t u32_at(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

int rc_head(struct rc_font *f, const uint8_t *head)
{
    if (head[0] != 'R' || head[1] != 'F' || head[2] != 'N' || head[3] != 'T' || u32_at(head + 4) != 1 ||
        u32_at(head + 8) != RC_FACES)
        return 0;
    f->glyphs = u32_at(head + 12), f->bytes = u32_at(head + 16);
    if (!f->glyphs || f->glyphs > RC_GLYPHS || !f->bytes || f->bytes > 1u << 20)
        return 0;
    for (uint32_t i = 0; i < RC_FACES; i++) {
        for (uint32_t k = 0; k < 3; k++)
            f->face[i][k] = (uint16_t)(head[RC_HEAD_BYTES + i * 6 + k * 2] | head[RC_HEAD_BYTES + i * 6 + k * 2 + 1] << 8);
        if ((uint32_t)f->face[i][0] + f->face[i][1] > f->glyphs)
            return 0;
    }
    return 1;
}

int rc_check(const struct rc_font *f)
{
    for (uint32_t i = 0; i < f->glyphs; i++) {
        const struct rc_glyph *const c = &f->glyph[i];
        if (c->w < 0 || c->h < 0 || c->w > 160 || c->h > 160 || c->x < -160 || c->x > 160 || c->y < -160 || c->y > 160 ||
            !(c->advance >= 0.0f && c->advance < 200.0f) || c->at > f->bytes ||
            ((uint32_t)c->w * (uint32_t)c->h + 1u) / 2u > f->bytes - c->at)
            return 0;
    }
    return 1;
}

static uint32_t next_code(const char **s)
{
    const uint8_t *p = (const uint8_t *)*s;
    uint32_t c = *p++, more = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
    if (more)
        c &= 0x3fu >> more;
    while (more-- && (*p & 0xc0u) == 0x80u)
        c = c << 6 | (*p++ & 0x3fu);
    *s = (const char *)p;
    return c;
}

static const struct rc_glyph *glyph_of(const struct rc_font *f, uint32_t face, uint32_t code)
{
    for (uint32_t i = f->face[face][0], n = i + f->face[face][1]; i < n; i++)
        if (f->glyph[i].code == code)
            return &f->glyph[i];
    return 0;
}

struct run {
    uint32_t n;
    int32_t width; /* texels */
    struct { uint16_t glyph; int16_t x; } at[LINE_MAX];
};

/* s laid out from pen 0: glyphs it has; capitals when caps; cut with an ellipsis at `room` texels (0 = not cut) */
static void lay(struct run *r, const struct rc_font *f, uint32_t face, const char *s, float space, int caps, int32_t room)
{
    const struct rc_glyph *const dots = glyph_of(f, face, 0x2026);
    float pen = 0.0f, fit_pen = 0.0f;
    uint32_t fit = 0;
    int cut = 0;
    r->n = 0;
    while (s && *s && r->n < LINE_MAX - 1 && !cut) {
        uint32_t c = next_code(&s);
        if (caps && ((c >= 'a' && c <= 'z') || (c >= 0xe0 && c <= 0xfe && c != 0xf7)))
            c -= 32;
        const struct rc_glyph *const q = glyph_of(f, face, c);
        if (!q)
            continue;
        const float end = pen + q->advance;
        if (room && end > (float)room) {
            cut = 1;
            break;
        }
        r->at[r->n].glyph = (uint16_t)(q - f->glyph), r->at[r->n].x = (int16_t)(pen + 0.5f);
        r->n++;
        if (c != ' ' && (!room || (dots && end + space + dots->advance <= (float)room)))
            fit = r->n, fit_pen = end + space;
        pen = end + space;
    }
    if (cut) {
        r->n = fit, pen = fit_pen;
        if (dots) {
            r->at[r->n].glyph = (uint16_t)(dots - f->glyph), r->at[r->n].x = (int16_t)(pen + 0.5f);
            r->n++, pen += dots->advance + space;
        }
    }
    r->width = r->n ? (int32_t)(pen - space + 0.99f) : 0;
}

static struct run runs[INKS]; /* one card is drawn at a time, at the flip */

static int given(const char *s)
{
    return s && s[0];
}

uint32_t rc_title_width(const struct rc_font *f, const char *title, const char *artist)
{
    const char *const t = given(title) ? title : artist;
    if (!given(t))
        return 0;
    lay(&runs[RC_TITLE], f, RC_TITLE, t, 0.0f, 0, 0);
    return (uint32_t)runs[RC_TITLE].width;
}

void rc_palette(volatile uint32_t *out)
{
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t v = 0;
        if (i <= LEVELS) {
            v = i * SHADOW_FULL / LEVELS << 24;
        } else if (i - 16 < INKS * LEVELS * SHADOWS) {
            const uint32_t k = i - 16, line = k / (LEVELS * SHADOWS), level = k / SHADOWS % LEVELS + 1, dark = k % SHADOWS;
            const uint32_t a = level * ink_alpha[line] / LEVELS, s = dark * SHADOW_FULL / (SHADOWS - 1);
            v = (a + (255 - a) * s / 255) << 24;
            for (uint32_t c = 0; c < 3; c++)
                v |= (ink_colour[line][c] * a + 127) / 255 << (8 * c);
        }
        out[i] = v;
    }
}

/* row y of a run whose line starts at row `top`: the most of its ink (0..15) into row[], and whose it is. Between lo and
 * hi when hi is not 0, faded over 28 texels at both ends (lo < 0: not at the left) */
static void ink_row(const struct rc_font *f, const struct run *r, uint32_t line, int32_t top, int32_t y, int32_t shift,
                    int32_t hi, volatile uint8_t *row, volatile uint8_t *whose)
{
    for (uint32_t i = 0; i < r->n; i++) {
        const struct rc_glyph *const q = &f->glyph[r->at[i].glyph];
        const int32_t j = y - top - q->y;
        if (j < 0 || j >= q->h)
            continue;
        const int32_t x0 = r->at[i].x + q->x - shift;
        for (int32_t k = 0; k < q->w; k++) {
            const int32_t pen = x0 + k, x = pen + (int32_t)RC_LEFT;
            if (x < 0 || x >= (int32_t)RC_W - 4)
                continue;
            const uint32_t n = (uint32_t)(j * q->w + k), at = q->at + n / 2u;
            const uint8_t two = at < f->split ? f->ink[0][at] : f->ink[1][at - f->split];
            uint32_t v = two >> (n & 1u) * 4u & 15u;
            if (hi) {
                const int32_t right = hi - pen, left = shift ? pen + 1 : 28, e = left < right ? left : right;
                v = e <= 0 ? 0 : e < 28 ? v * (uint32_t)e / 28u : v;
            }
            if (v > row[x])
                row[x] = (uint8_t)v, whose[x] = (uint8_t)line;
        }
    }
}

uint32_t rc_draw(const struct rc_font *f, const struct rc_lines *l, volatile uint32_t *out)
{
    const char *const title = given(l->title) ? l->title : l->artist;
    const int two = given(title), three = given(l->title) && given(l->artist);
    /* the station alone: in the title's size and colour */
    const uint32_t first = two ? RC_STATION : RC_TITLE;
    int32_t top[INKS] = { 0, 0, 0 }, y = three ? 18 : two ? 37 : 54, widest = 0;
    runs[RC_STATION].n = runs[RC_TITLE].n = runs[RC_ARTIST].n = 0;
    lay(&runs[first], f, first, given(l->station) ? l->station : "Radio", two ? 3.0f : 1.0f, 1, RC_COLUMN);
    top[first] = y, widest = runs[first].width, y += 36;
    int32_t round = 0;
    if (two) {
        lay(&runs[RC_TITLE], f, RC_TITLE, title, 0.0f, 0, 0);
        top[RC_TITLE] = y, y += 47;
        if (runs[RC_TITLE].width > (int32_t)RC_COLUMN)
            round = runs[RC_TITLE].width + (int32_t)RC_GAP;
        const int32_t w = round ? (int32_t)RC_COLUMN : runs[RC_TITLE].width;
        widest = w > widest ? w : widest;
    }
    if (three) {
        lay(&runs[RC_ARTIST], f, RC_ARTIST, l->artist, 0.0f, 0, RC_COLUMN);
        top[RC_ARTIST] = y;
        widest = runs[RC_ARTIST].width > widest ? runs[RC_ARTIST].width : widest;
    }
    const int32_t shift = round ? (int32_t)(l->shift % (uint32_t)round) : 0;
    /* a texel's shadow: of the ink 2 left and 2 up, 3 up, and 3 left: the last four rows are kept */
    static volatile uint8_t row[4][RC_W], whose[4][RC_W];
    for (uint32_t i = 0; i < 4; i++)
        for (uint32_t x = 0; x < RC_W; x++)
            row[i][x] = 0;
    for (uint32_t j = 0; j < RC_H; j++) {
        volatile uint8_t *const ink = row[j & 3], *const line = whose[j & 3];
        const volatile uint8_t *const up2 = row[j - 2 & 3], *const up3 = row[j - 3 & 3];
        for (uint32_t x = 0; x < RC_W; x++)
            ink[x] = 0, line[x] = 0;
        for (uint32_t i = 0; i < INKS; i++) {
            const int32_t hi = round && i == RC_TITLE ? (int32_t)RC_COLUMN : 0;
            if (hi || runs[i].width)
                ink_row(f, &runs[i], i, top[i], (int32_t)(j + RC_TOP), hi ? shift : 0, hi, ink, line);
            if (hi && shift) /* the same title again, after the gap */
                ink_row(f, &runs[i], i, top[i], (int32_t)(j + RC_TOP), shift - round, hi, ink, line);
        }
        uint32_t word = 0;
        for (uint32_t x = 0; x < RC_W; x++) {
            uint32_t light = 255u * 256u;
            const uint32_t by[3] = { x >= 2 ? up2[x - 2] : 0u, up3[x], x >= 3 ? ink[x - 3] : 0u };
            for (uint32_t i = 0; i < 3; i++)
                light -= light / 50u * by[i]; /* 15 of 50: 30 % */
            const uint32_t dark = 255u - light / 256u; /* 0..168 */
            const uint32_t v = ink[x];
            const uint32_t index = v ? 16u + (line[x] * (uint32_t)LEVELS + v - 1u) * SHADOWS +
                                           (dark * (SHADOWS - 1u) + SHADOW_FULL / 2u) / SHADOW_FULL
                                     : (dark * LEVELS + SHADOW_FULL / 2u) / SHADOW_FULL;
            word |= index << (x & 3u) * 8u;
            if ((x & 3u) == 3u)
                out[(j * RC_W + x) / 4u] = word, word = 0;
        }
    }
    return (uint32_t)widest;
}
