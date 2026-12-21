/* radio.c - the radio card: the station's picture, its name, the song and the artist, for a few seconds after a swipe.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * krismodh's radio-card patch for ps5-mvfg on NG's text layer. All of it at the game's flip. The text is drawn into an
 * 8-bit picture on the processor when it changes (core/radiocard.c) and the pass shows it as one of its two picture
 * parts, the station's picture as the other (core/text.h TEXT_PART_OWN: each with its own 256 colours in front of it).
 * Two places for each: the one the GPU may still read is never written.
 *
 * Files: the stations' pictures are NG_RADIO_DIR/<the station's key, 8 hex digits>.pic, 256 colours and an index a
 * texel, made by the loader from the .rgba files of krismodh's tools/radio_logos.py (loader/radio.c); the font is the one
 * of that patch, /data/ps5-fg/radio-font.bin, or the loader's own (assets/radio_font.bin). None of the game's art or
 * type is in this program.
 */
#include "core.h"
#include "extras.h"
#include "radiocard.h"
#include "../common/ng_extras.h"
#include "../common/ng_radio.h"

#define TEXT_BYTES  (1024u + RC_W * RC_H)
#define LOGO_BYTES  NG_RADIO_PIC_BYTES
#define TEXT_AT(i)  (OFF_RADIO + (i) * TEXT_BYTES)
/* the font's glyphs, then their texels; the rest of those at OFF_RADIO_FONT2 */
#define INK_AT      (OFF_RADIO_FONT + RC_GLYPHS * (uint32_t)sizeof(struct rc_glyph))
#define LOGO_AT(i)  (OFF_RADIO + 2u * TEXT_BYTES + (i) * LOGO_BYTES)
_Static_assert(OFF_RADIO + 2 * TEXT_BYTES + 2 * LOGO_BYTES <= OFF_RADIO_END, "the card's pictures fit their place");
_Static_assert(TEXT_BYTES % 4 == 0 && LOGO_BYTES % 4 == 0 && RC_W % 4 == 0, "whole words");
_Static_assert(RC_W == TEXT_RADIO_W && RC_H == TEXT_RADIO_H && RC_TOP == TEXT_RADIO_TOP && RC_LEFT == TEXT_RADIO_LEFT &&
               NG_RADIO_PIC_SIDE == TEXT_RADIO_LOGO, "core/textinfo.c lays out these pictures");

enum { UP_MS = 3500, LATE_MS = 2500, MOST_MS = 5000, LONG_MS = 11000, IN_MS = 150, OUT_MS = 400,
       LOOK_MS = 100, OTHER_MS = 600, REST_MS = 1500, TEXELS_S = 100, ROUND_MS = 8000, STEP = 3 };

typedef int (*open_fn)(const char *, int, int);
typedef int64_t (*read_fn)(int, void *, uint64_t);
typedef int (*close_fn)(int);

static struct rc_font font;
static uint32_t font_state; /* 0 = not looked for, 1 = loaded, 2 = none */
/* two places of a kind: the one shown, the marker each was last read by, and frames since they changed places */
struct pair {
    uint32_t front, filled, seq[2], young;
};
static struct pair text_pair, logo_pair;
static uint32_t laid_text, laid_logo;
static struct extras_station station;
static struct extras_song song_now;
static uint32_t station_seq, song_seq;
static uint64_t is, end, title_at; /* the station shown; the card's end; since when the title is there (ticks) */
static char name[64], title[128], artist[128];
static uint32_t title_w, drawn_shift, width, changed;
static uint32_t logo_key, logo_ok, logo_want;

static uint64_t ms_ticks(uint32_t ms) { return (uint64_t)ms * (g->tsc_hz / 1000u); }

static int same(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

static void text_set(char *to, const char *from, uint32_t cap)
{
    uint32_t i = 0;
    for (; from[i] && i + 1 < cap; i++)
        ((volatile char *)to)[i] = from[i];
    ((volatile char *)to)[i] = 0;
}

static int read_all(int fd, void *to, uint32_t n)
{
    uint32_t done = 0;
    while (done < n) {
        const int64_t got = ((read_fn)(uintptr_t)g->fn_read)(fd, (uint8_t *)to + done, n - done);
        if (got <= 0)
            return 0;
        done += (uint32_t)got;
    }
    return 1;
}

static int font_load(const char *path)
{
    const int fd = ((open_fn)(uintptr_t)g->fn_open)(path, 0, 0);
    if (fd < 0)
        return 0;
    uint8_t head[RC_GLYPHS_AT], more;
    font.glyph = (const struct rc_glyph *)(const void *)(gpu + OFF_RADIO_FONT);
    int ok = read_all(fd, head, sizeof head) && rc_head(&font, head) &&
             font.bytes <= (FSR3_END - INK_AT) + (OFF_RADIO_FONT2_END - OFF_RADIO_FONT2) &&
             read_all(fd, gpu + OFF_RADIO_FONT, font.glyphs * (uint32_t)sizeof font.glyph[0]) && rc_check(&font);
    if (ok) {
        font.ink[0] = gpu + INK_AT, font.ink[1] = gpu + OFF_RADIO_FONT2;
        font.split = FSR3_END - INK_AT;
        const uint32_t first = font.bytes < font.split ? font.bytes : font.split;
        ok = read_all(fd, gpu + INK_AT, first) && read_all(fd, gpu + OFF_RADIO_FONT2, font.bytes - first) &&
             !read_all(fd, &more, 1);
    }
    ((close_fn)(uintptr_t)g->fn_close)(fd);
    return ok;
}

static void font_look(void)
{
    struct ng_extras *const w = (struct ng_extras *)((uint8_t *)g + NG_EXTRAS_AT);
    font_state = 2;
    const int theirs = font_load(NG_RADIO_FONT_MVFG);
    if (theirs || font_load(NG_RADIO_FONT)) {
        font_state = 1;
        w->flags = (uint16_t)((w->flags & ~NG_EXTRAS_NO_FONT) | NG_EXTRAS_FONT | (theirs ? NG_EXTRAS_GAME_FONT : 0));
        for (uint32_t i = 0; i < 2; i++)
            rc_palette((volatile uint32_t *)(gpu + TEXT_AT(i)));
    } else {
        w->flags |= NG_EXTRAS_NO_FONT;
    }
}

/* the place that may be written now, or 2: the GPU may still read it */
static uint32_t back_of(const struct pair *p, uint32_t done)
{
    const uint32_t back = p->front ^ 1u;
    return (int32_t)(done - p->seq[back]) >= 0 ? back : 2u;
}

static void turn(struct pair *p)
{
    p->front ^= 1u, p->filled = 1, p->young = 0;
}

/* the picture of the station `key`: 1 = it is in the front place now, 0 = the station has none, -1 = not yet */
static int logo_look(uint32_t key, uint32_t done)
{
    if (key == logo_key)
        return (int)logo_ok;
    const uint32_t back = back_of(&logo_pair, done);
    if (back > 1u)
        return -1;
    logo_key = key, logo_ok = 0;
    if (!key)
        return 0;
    char path[sizeof NG_RADIO_DIR + 14];
    uint32_t n = 0;
    for (const char *s = NG_RADIO_DIR "/"; *s; s++)
        path[n++] = *s;
    for (uint32_t i = 8; i-- > 0;)
        path[n++] = "0123456789abcdef"[key >> 4 * i & 15u];
    for (const char *s = ".pic"; *s; s++)
        path[n++] = *s;
    path[n] = 0;
    const int fd = ((open_fn)(uintptr_t)g->fn_open)(path, 0, 0);
    if (fd < 0)
        return 0;
    logo_ok = (uint32_t)read_all(fd, gpu + LOGO_AT(back), LOGO_BYTES);
    ((close_fn)(uintptr_t)g->fn_close)(fd);
    if (logo_ok) {
        flush(gpu + LOGO_AT(back), LOGO_BYTES);
        turn(&logo_pair);
    }
    return (int)logo_ok;
}

static void later(uint64_t t, uint64_t most)
{
    const uint64_t to = t < most ? t : most;
    end = to > end ? to : end;
}

/* the title moves left once it has rested, once round: texels */
static uint32_t shift_of(uint64_t now)
{
    if (title_w <= RC_COLUMN || now <= title_at + ms_ticks(REST_MS))
        return 0;
    const uint32_t ms = (uint32_t)((now - title_at) / (g->tsc_hz / 1000u)) - REST_MS, whole = title_w + RC_GAP;
    const uint32_t speed = whole * 1000u / ROUND_MS > TEXELS_S ? whole * 1000u / ROUND_MS : TEXELS_S;
    const uint32_t at = (uint32_t)((uint64_t)ms * speed / 1000u);
    return at < whole ? at / STEP * STEP : 0;
}

static void song_take(uint64_t now)
{
    uint32_t seq;
    if (!extras_song(&song_now, &seq) || !seq || seq == song_seq || !song_now.station)
        return;
    /* the station shown, or (after a moment) whatever really plays: the change may have gone elsewhere */
    const int other = now > station.at + ms_ticks(OTHER_MS) && song_now.station == extras_playing(station.player);
    if (song_now.station != is && !other)
        return;
    song_seq = seq;
    const int had = title[0] || artist[0];
    if (song_now.station != is)
        is = song_now.station, logo_want = song_now.key;
    if (song_now.name[0] && !same(name, song_now.name))
        text_set(name, song_now.name, sizeof name), changed = 1;
    if (same(title, song_now.title) && same(artist, song_now.artist))
        return;
    text_set(title, song_now.title, sizeof title);
    text_set(artist, song_now.artist, sizeof artist);
    changed = 1, title_at = now;
    title_w = rc_title_width(&font, title, artist);
    if (!had && (title[0] || artist[0])) /* found late */
        later(now + ms_ticks(LATE_MS), station.at + ms_ticks(MOST_MS));
    if (title_w > RC_COLUMN) { /* until it went round once */
        const uint32_t whole = title_w + RC_GAP, by_speed = whole * 1000u / TEXELS_S;
        later(now + ms_ticks(REST_MS + (by_speed < ROUND_MS ? by_speed : ROUND_MS) + 1000u + OUT_MS),
              station.at + ms_ticks(LONG_MS));
    }
}

void radio_step(struct text_view *v, int draw, uint64_t now, uint32_t done)
{
    v->radio_alpha = 0;
    laid_text = laid_logo = 0;
    if (NG_SW(&cfg, radio) != 2 || !gpu || g->gpu_bytes < OFF_RADIO_END || g->tsc_hz < 1000000u)
        return;
    if (!font_state && draw)
        font_look();
    uint32_t seq;
    if (extras_station(&station, &seq) && seq && seq != station_seq) {
        station_seq = seq;
        is = station.station, logo_want = station.key;
        text_set(name, station.name, sizeof name);
        title[0] = artist[0] = 0;
        title_w = 0, song_seq = 0, changed = 1, end = station.at + ms_ticks(UP_MS), title_at = station.at;
        struct ng_extras *const w = (struct ng_extras *)((uint8_t *)g + NG_EXTRAS_AT);
        w->cards += w->cards != 0xffffu;
    }
    if (font_state != 1 || !station_seq || now >= end) {
        extras_song_until(0);
        return;
    }
    const uint64_t age = now > station.at ? now - station.at : 0;
    if (!is && age >= ms_ticks(LOOK_MS) && (is = extras_playing(station.player)) != 0)
        logo_want = extras_key(is);
    if (!is && age >= ms_ticks(OTHER_MS) && !name[0])
        text_set(name, "Off", sizeof name), changed = 1;
    extras_song_until(end);
    song_take(now);
    if (!name[0] || !draw)
        return;
    const int logo = logo_look(logo_want, done);
    const uint32_t shift = shift_of(now);
    const uint32_t back = changed || shift != drawn_shift ? back_of(&text_pair, done) : 2u;
    if (back < 2u) {
        const struct rc_lines l = { name, title, artist, shift };
        width = rc_draw(&font, &l, (volatile uint32_t *)(gpu + TEXT_AT(back) + 1024u));
        flush(gpu + TEXT_AT(back), TEXT_BYTES);
        turn(&text_pair);
        changed = 0, drawn_shift = shift;
    }
    if (changed || logo < 0) /* the old card's pictures: nothing until the new ones are in */
        return;
    const uint64_t left = end - now;
    uint32_t a = age < ms_ticks(IN_MS) ? (uint32_t)(age * 255u / ms_ticks(IN_MS)) : 255u;
    if (left < ms_ticks(OUT_MS))
        a = (uint32_t)(left * 255u / ms_ticks(OUT_MS));
    v->radio_alpha = a ? a : 1u;
    v->radio_w = width;
    v->radio_text_at = TEXT_AT(text_pair.front) + 1024u - OFF_TEXT_PICTURE;
    v->radio_logo_at = logo ? LOGO_AT(logo_pair.front) + 1024u - OFF_TEXT_PICTURE : 0;
    laid_text = 1, laid_logo = (uint32_t)logo;
}

void radio_laid(uint32_t seq)
{
    /* a frame may be drawn from the grid before (core/textgrid.c tg_pick): for a few frames after the two places changed
     * the one before counts as read, too */
    if (laid_text) {
        text_pair.seq[text_pair.front] = seq;
        if (text_pair.young < 4u)
            text_pair.young++, text_pair.seq[text_pair.front ^ 1u] = text_pair.filled ? seq : 0;
    }
    if (laid_logo) {
        logo_pair.seq[logo_pair.front] = seq;
        if (logo_pair.young < 4u)
            logo_pair.young++, logo_pair.seq[logo_pair.front ^ 1u] = logo_pair.filled ? seq : 0;
    }
}
