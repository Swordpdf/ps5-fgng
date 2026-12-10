/* textgrid.c - the text layer's grid, filled on the CPU each frame, and which of NG's two GPU grids a frame reads.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Nothing here knows the game or the GPU: core/text.c copies the draft into a GPU grid when tg_pick says so.
 * Everything is placed in layout texels: a frame 2560 wide or more has its own texels (a 4K frame 3840 x 2160, a
 * 1440p one 2560 x 1440), a frame 1920 wide two layout texels a texel, so text keeps its size on screen.
 * No libc: this file is built for the core and for the PC test.
 */
#include "text.h"

int tg_frame(struct text_draft *d, uint32_t shown_w, uint32_t shown_h)
{
    if (shown_w < TEXT_MIN_W || shown_h < 1000u)
        return 0;
    const uint32_t shift = shown_w >= 2560u ? 0u : 1u;
    d->grid.head.shift = shift;
    d->layout_w = shown_w << shift, d->layout_h = shown_h << shift;
    if (d->layout_w > TEXT_COLS * TEXT_CELL_W)
        d->layout_w = TEXT_COLS * TEXT_CELL_W;
    if (d->layout_h > TEXT_ROWS * TEXT_CELL_H)
        d->layout_h = TEXT_ROWS * TEXT_CELL_H;
    return 1;
}

static void grow(struct text_draft *d, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1)
{
    if (!d->x1) {
        d->x0 = x0, d->y0 = y0, d->x1 = x1, d->y1 = y1;
        return;
    }
    d->x0 = x0 < d->x0 ? x0 : d->x0, d->y0 = y0 < d->y0 ? y0 : d->y0;
    d->x1 = x1 > d->x1 ? x1 : d->x1, d->y1 = y1 > d->y1 ? y1 : d->y1;
}

void tg_clear(struct text_draft *d)
{
    for (uint32_t r = d->rows_lo; r < d->rows_hi && r < TEXT_ROWS; r++) {
        volatile uint64_t *row = (volatile uint64_t *)&d->grid.cells[r * TEXT_COLS]; /* volatile: a loop, not a call */
        for (uint32_t i = 0; i < TEXT_COLS / 4; i++)
            row[i] = 0;
    }
    d->rows_lo = TEXT_ROWS, d->rows_hi = 0;
    d->grid.head.boxes = 0;
    d->grid.head.graph_n = 0;
    d->grid.head.logo_a = d->grid.head.logo_z = 0;
    d->grid.head.pic_a = d->grid.head.pic_z = d->grid.head.pic_pal = 0;
    d->grid.head.mark_a = d->grid.head.mark_z = d->grid.head.mark_fa = d->grid.head.mark_fz = d->grid.head.mark_pal = 0;
    d->x0 = d->y0 = d->x1 = d->y1 = 0;
}

void tg_palette(struct text_draft *d, uint32_t index, uint32_t rgba)
{
    if (index < 16)
        d->grid.head.palette[index] = rgba;
}

uint32_t tg_len(const char *s)
{
    uint32_t n = 0;
    while (s[n])
        n++;
    return n;
}

uint32_t tg_put(struct text_draft *d, uint32_t col, uint32_t row, const char *s, uint32_t colour, uint32_t shadow)
{
    if (row >= TEXT_ROWS)
        return col;
    const uint32_t from = col;
    for (; *s && col < TEXT_COLS; s++, col++) {
        uint32_t c = (uint8_t)*s;
        if (c >= 'a' && c <= 'z')
            c -= 32;
        if (c < 32 || c > 127)
            c = '?';
        d->grid.cells[row * TEXT_COLS + col] = (uint16_t)(c | (shadow ? 0x80u : 0) | (colour & 15u) << 8);
    }
    if (col > from) {
        d->rows_lo = row < d->rows_lo ? row : d->rows_lo, d->rows_hi = row + 1 > d->rows_hi ? row + 1 : d->rows_hi;
        grow(d, from * TEXT_CELL_W, row * TEXT_CELL_H, col * TEXT_CELL_W + TEXT_SHADOW, row * TEXT_CELL_H + TEXT_CELL_H + TEXT_SHADOW);
    }
    return col;
}

void tg_box(struct text_draft *d, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t c0, uint32_t c1, uint32_t radius,
            uint32_t along_x, uint32_t border, uint32_t border_w)
{
    struct text_head *h = &d->grid.head;
    if (h->boxes >= TEXT_BOXES || x0 < 0 || y0 < 0 || x1 <= x0 || y1 <= y0 || (uint32_t)x1 > d->layout_w ||
        (uint32_t)y1 > d->layout_h)
        return;
    struct text_box_words *b = &h->box[h->boxes++];
    b->a = (uint32_t)x0 | (uint32_t)y0 << 16, b->z = (uint32_t)x1 | (uint32_t)y1 << 16;
    b->c0 = c0, b->c1 = c1, b->radius = radius | (along_x ? 1u << 16 : 0), b->border = border, b->border_w = border_w;
    b->unused = 0;
    grow(d, (uint32_t)x0, (uint32_t)y0, (uint32_t)x1, (uint32_t)y1);
}

void tg_logo(struct text_draft *d, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint32_t colour)
{
    struct text_head *h = &d->grid.head;
    if (x1 <= x0 || y1 <= y0 || x1 > d->layout_w || y1 > d->layout_h)
        return;
    h->logo_a = x0 | y0 << 16, h->logo_z = x1 | y1 << 16;
    h->logo_pal = colour & 15u;
    grow(d, x0, y0, x1, y1);
}

void tg_picture(struct text_draft *d, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint32_t colour)
{
    struct text_head *h = &d->grid.head;
    if (x1 <= x0 || y1 <= y0 || x1 > d->layout_w || y1 > d->layout_h)
        return;
    h->pic_a = x0 | y0 << 16, h->pic_z = x1 | y1 << 16;
    h->pic_pal = colour & 15u;
    grow(d, x0, y0, x1, y1);
}

uint32_t tq_picture(const uint8_t *bits, uint32_t side, volatile uint32_t *out, uint32_t cap)
{
    if (side < 21u || side > NG_QR_MAX_SIDE || (side - 21u) % 4u)
        return 0;
    const uint32_t n = (side + 2u * TEXT_QR_QUIET) * TEXT_QR_SCALE; /* a multiple of 4: each line ends on a word */
    const uint32_t bytes = 16u + 1024u + n * n;
    if (bytes > cap)
        return 0;
    uint32_t at = 0;
    out[at++] = TEXT_PICTURE_MAGIC;
    out[at++] = n | n << 16;
    out[at++] = TEXT_QR_DARK + 1u; /* colours in use */
    out[at++] = 0;
    for (uint32_t c = 0; c < 256u; c++) /* RGBA8, red in the low byte, multiplied by alpha: white and black, opaque */
        out[at++] = c == TEXT_QR_LIGHT ? 0xffffffffu : c == TEXT_QR_DARK ? 0xff000000u : 0u;
    for (uint32_t y = 0; y < n; y++) {
        const uint32_t my = y / TEXT_QR_SCALE;
        for (uint32_t x = 0; x < n; x += 4u) { /* four texels of one module */
            const uint32_t mx = x / TEXT_QR_SCALE;
            const int inside = mx >= TEXT_QR_QUIET && mx < side + TEXT_QR_QUIET && my >= TEXT_QR_QUIET && my < side + TEXT_QR_QUIET;
            const uint32_t i = inside && ng_qr_dark(bits, side, mx - TEXT_QR_QUIET, my - TEXT_QR_QUIET) ? TEXT_QR_DARK : TEXT_QR_LIGHT;
            out[at++] = i * 0x01010101u;
        }
    }
    return bytes;
}
_Static_assert(TEXT_QR_SCALE == 4u, "tq_picture writes a module's four texels of a line as one word");

void tg_mark(struct text_draft *d, const uint32_t box[4], const uint32_t field[4], uint32_t colour, const uint32_t *probe,
             uint32_t count, uint32_t cover)
{
    struct text_head *h = &d->grid.head;
    if (box[2] <= box[0] || box[3] <= box[1] || field[2] <= field[0] || field[3] <= field[1] || box[2] > d->layout_w ||
        box[3] > d->layout_h || field[2] > d->layout_w || field[3] > d->layout_h || !count || count > TEXT_PROBES || !cover ||
        cover > 4) /* the shader adds the cover probes' colours, 10 bits a channel: 4 of 255 at most */
        return;
    h->mark_a = box[0] | box[1] << 16, h->mark_z = box[2] | box[3] << 16;
    h->mark_fa = field[0] | field[1] << 16, h->mark_fz = field[2] | field[3] << 16;
    h->mark_pal = (colour & 15u) | count << 8 | cover << 16;
    for (uint32_t i = 0; i < TEXT_PROBES; i++)
        h->probe[i] = i < count ? probe[i] : 0;
    grow(d, box[0], box[1], box[2], box[3]);
    grow(d, field[0], field[1], field[2], field[3]);
}

void tg_graph(struct text_draft *d, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint32_t pal, const uint32_t line[3])
{
    struct text_head *h = &d->grid.head;
    if (x1 <= x0 || y1 <= y0 || x1 > d->layout_w || y1 > d->layout_h)
        return;
    h->graph_a = x0 | y0 << 16, h->graph_z = x1 | y1 << 16, h->graph_pal = pal, h->graph_n = 0;
    for (uint32_t i = 0; i < 3; i++)
        h->graph_line[i] = line[i] < y1 - y0 ? line[i] : 0;
    grow(d, x0, y0, x1, y1);
}

void tg_bar(struct text_draft *d, uint32_t height, uint32_t kind)
{
    struct text_head *h = &d->grid.head;
    if (h->graph_n < TEXT_BARS)
        h->bar[h->graph_n++] = (uint16_t)((height > 0xfffu ? 0xfffu : height) | (kind & 3u) << 12);
}

void tg_finish(struct text_draft *d, uint32_t shown_w, uint32_t shown_h)
{
    struct text_head *h = &d->grid.head;
    const uint32_t s = h->shift;
    if (!d->x1) {
        h->origin = h->size = 0;
        return;
    }
    const uint32_t x0 = d->x0 >> s, y0 = d->y0 >> s;
    uint32_t x1 = (d->x1 + (1u << s) - 1) >> s, y1 = (d->y1 + (1u << s) - 1) >> s;
    x1 = x1 > shown_w ? shown_w : x1, y1 = y1 > shown_h ? shown_h : y1;
    h->origin = x0 | y0 << 16;
    h->size = (x1 > x0 ? x1 - x0 : 0) | (y1 > y0 ? y1 - y0 : 0) << 16;
}

uint64_t tg_sum(const struct text_draft *d)
{
    const uint64_t *w = (const uint64_t *)&d->grid;
    uint64_t h = 1469598103934665603ull;
    for (uint64_t i = 0; i < sizeof d->grid / 8; i++)
        h = (h ^ w[i]) * 1099511628211ull;
    return h;
}

uint32_t tg_pick(struct text_up *u, uint64_t sum, uint32_t size, uint32_t marker, int *copy)
{
    *copy = 0;
    if (u->ok[u->now] && u->sum[u->now] == sum)
        return u->now;
    const uint32_t other = u->now ^ 1u;
    if (u->ok[other] && (int32_t)(marker - u->seq[other]) < 0)
        return u->ok[u->now] ? u->now : 2u; /* a frame in flight still reads the other: this one once more, its size */
    *copy = 1;
    u->ok[other] = 1, u->sum[other] = sum, u->size[other] = size, u->now = other;
    return other;
}
