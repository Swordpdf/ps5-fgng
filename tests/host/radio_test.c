/* radio_test.c - the radio card's text picture (core/radiocard.c) and the station pictures (loader/radio.c).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 *   radio_test <assets/radio_font.bin> [<out.ppm> [<logo.rgba>]]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../core/radiocard.h"
#include "../../loader/radio.h"

const unsigned char ng_radio_font[1] = { 0 }, ng_radio_font_licence[1] = { 0 };
const unsigned ng_radio_font_len = 1, ng_radio_font_licence_len = 1;

static int fails;
#define EXPECT(c) \
    do { \
        if (!(c)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            fails++; \
        } \
    } while (0)

static struct rc_font font;
static struct rc_glyph glyphs[RC_GLYPHS];
static uint32_t pal[256], px[RC_W * RC_H / 4];
static uint8_t rgba[NG_RADIO_LOGO_SIDE * NG_RADIO_LOGO_SIDE * 4], pic[NG_RADIO_PIC_BYTES];

static unsigned alpha(uint32_t x, uint32_t y) { return pal[((uint8_t *)px)[y * RC_W + x]] >> 24; }
static int row_used(uint32_t y)
{
    for (uint32_t x = 0; x < RC_W; x++)
        if (alpha(x, y))
            return 1;
    return 0;
}

static void put(FILE *f, uint32_t c) /* over a grey */
{
    for (int k = 0; k < 3; k++)
        fputc((int)((c >> 8 * k & 255u) + 120u * (255u - (c >> 24)) / 255u), f);
}

int main(int argc, char **argv)
{
    FILE *f = argc > 1 ? fopen(argv[1], "rb") : NULL;
    if (!f)
        return 2;
    static uint8_t file[1 << 20];
    const size_t n = fread(file, 1, sizeof file, f);
    fclose(f);
    EXPECT(rc_head(&font, file));
    const size_t at = RC_GLYPHS_AT + font.glyphs * sizeof font.glyph[0];
    EXPECT(n == at + font.bytes);
    if (fails)
        return 1;
    font.glyph = glyphs;
    memcpy(glyphs, file + RC_GLYPHS_AT, at - RC_GLYPHS_AT);
    EXPECT(rc_check(&font));
    /* in two pieces, as the core keeps it */
    font.split = 50001;
    font.ink[0] = file + at, font.ink[1] = malloc(font.bytes - font.split);
    memcpy((void *)(uintptr_t)font.ink[1], file + at + font.split, font.bytes - font.split);
    memset(file + at + font.split, 0xff, font.bytes - font.split);
    file[0] = 'X';
    struct rc_font other;
    EXPECT(!rc_head(&other, file));
    glyphs[3].at = font.bytes;
    const int16_t wide = font.glyph[3].w;
    glyphs[3].w = 10;
    EXPECT(!rc_check(&font));
    memcpy(&glyphs[3], file + RC_GLYPHS_AT + 3 * sizeof font.glyph[3], sizeof font.glyph[3]);
    EXPECT(font.glyph[3].w == wide && rc_check(&font));

    rc_palette(pal);
    EXPECT(pal[0] == 0 && pal[15] == 168u << 24);
    for (int i = 0; i < 256; i++) /* multiplied by alpha: no colour above it */
        EXPECT((pal[i] & 255u) <= pal[i] >> 24 && (pal[i] >> 8 & 255u) <= pal[i] >> 24 && (pal[i] >> 16 & 255u) <= pal[i] >> 24);

    const struct rc_lines three = { "Station One", "A Song Title", "Some Artist", 0 };
    const uint32_t w = rc_draw(&font, &three, px);
    EXPECT(w > 100 && w < RC_COLUMN);
    EXPECT(!row_used(0) && row_used(20) && row_used(60) && row_used(105) && !row_used(RC_H - 1));
    for (uint32_t y = 0; y < RC_H; y++)
        for (uint32_t x = w + RC_LEFT + 6; x < RC_W; x++)
            EXPECT(alpha(x, y) == 0);
    if (argc > 2 && (f = fopen(argv[2], "wb"))) {
        FILE *l = argc > 3 ? fopen(argv[3], "rb") : NULL;
        if (l)
        {
            EXPECT(fread(rgba, 1, sizeof rgba, l) == sizeof rgba);
            fclose(l);
        }
        ng_radio_pic(rgba, pic);
        fprintf(f, "P6 %d %d 255\n", (int)(180 + RC_W), 160);
        for (uint32_t y = 0; y < 160; y++)
            for (uint32_t x = 0; x < 180 + RC_W; x++) {
                uint32_t c = 0;
                if (x < 160)
                    memcpy(&c, pic + 4 * pic[1024 + y * 160 + x], 4);
                else if (x >= 180 - RC_LEFT && x - (180 - RC_LEFT) < RC_W && y >= RC_TOP && y - RC_TOP < RC_H)
                    c = pal[((uint8_t *)px)[(y - RC_TOP) * RC_W + x - (180 - RC_LEFT)]];
                put(f, c);
            }
        fclose(f);
    }
    /* the station alone; a title that is too wide moves, an artist that is too wide is cut */
    const struct rc_lines one = { "Station One", "", "", 0 };
    rc_draw(&font, &one, px);
    EXPECT(!row_used(20) && row_used(60) && !row_used(110));
    static const char song[] = "A very long song title that does not fit into the column of the card at all, not at any size";
    EXPECT(rc_title_width(&font, song, "x") > RC_COLUMN && rc_title_width(&font, "", "x") < 60 && rc_title_width(&font, "", "") == 0);
    struct rc_lines round = { "Station One", song, song, 0 };
    EXPECT(rc_draw(&font, &round, px) == RC_COLUMN);
    static uint32_t before[RC_W * RC_H / 4];
    memcpy(before, px, sizeof px);
    round.shift = 300;
    rc_draw(&font, &round, px);
    EXPECT(memcmp(before, px, sizeof px) != 0);
    round.shift = rc_title_width(&font, song, "") + RC_GAP; /* once round: as at the start */
    rc_draw(&font, &round, px);
    EXPECT(!memcmp(before, px, sizeof px));
    for (uint32_t y = 0; y < RC_H; y++)
        EXPECT(alpha(RC_W - 1, y) == 0);
    const struct rc_lines odd = { NULL, "\xff\xc3", NULL, 7 }; /* broken text */
    rc_draw(&font, &odd, px);

    /* a picture: the corners clear, the middle its colour, at most 256 colours */
    for (size_t i = 0; i < sizeof rgba; i += 4)
        rgba[i] = 200, rgba[i + 1] = (uint8_t)(i / 1000), rgba[i + 2] = 10, rgba[i + 3] = 255;
    ng_radio_pic(rgba, pic);
    const uint8_t *const middle = pic + 4 * pic[1024 + 76 * 160 + 76];
    EXPECT(pic[1024] == 0 && pic[3] == 0 && middle[3] == 255 && abs(middle[0] - 200) < 3 && abs(middle[1] - 46) < 4);
    EXPECT(pic[4 * pic[1024 + 155 * 160 + 80] + 3] > 20 && pic[4 * pic[1024 + 155 * 160 + 80]] == 0); /* the shadow */
    memset(rgba, 0, sizeof rgba);
    ng_radio_pic(rgba, pic);
    printf("%s radio_test\n", fails ? "FAILED" : "ok");
    return fails != 0;
}
