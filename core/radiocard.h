/* radiocard.h - the radio card's text as a picture, from a font file. Pure: the PC test builds it alone
 * (tests/host/radio_test.c). SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The font file (assets/radio_font.bin; on the console also the one krismodh's patches for ps5-mvfg use): "RFNT", u32
 * version 1, u32 faces (3), u32 glyphs, u32 bytes of coverage; the faces (u16 first glyph, u16 glyphs, u16 size); at the
 * next multiple of 8 the glyphs (struct rc_glyph); then their coverage, 4 bits a texel, the low half first.
 */
#ifndef NG_CORE_RADIOCARD_H
#define NG_CORE_RADIOCARD_H

#include <stdint.h>

enum { RC_STATION, RC_TITLE, RC_ARTIST, RC_FACES };
#define RC_GLYPHS     700u       /* at most */
#define RC_HEAD_BYTES 20u
#define RC_FACE_BYTES (RC_FACES * 6u)
#define RC_GLYPHS_AT  ((RC_HEAD_BYTES + RC_FACE_BYTES + 7u) & ~7u)

struct rc_glyph {
    uint32_t code;
    int16_t w, h, x, y; /* the box with ink, from the pen and the line's top */
    float advance;
    uint32_t at;        /* texels' bytes in the coverage */
};
_Static_assert(sizeof(struct rc_glyph) == 20, "the file's glyphs");

struct rc_font {
    uint16_t face[RC_FACES][3];
    uint32_t glyphs, bytes;
    const struct rc_glyph *glyph; /* the caller's memory: RC_GLYPHS at most */
    const uint8_t *ink[2]; /* the coverage in two pieces: the first holds `split` bytes */
    uint32_t split;
};
/* the file's first RC_GLYPHS_AT bytes: 1 = a font of this kind, with glyphs and bytes set */
int rc_head(struct rc_font *f, const uint8_t *head);
/* after the glyphs were read: 1 = every one of them lies in the file */
int rc_check(const struct rc_font *f);

/* the picture: RC_COLUMN texels of text at most, RC_LEFT in front of the pen's start, the shadow after */
#define RC_W        768u
#define RC_H        132u
#define RC_LEFT     4u
#define RC_TOP      14u  /* its first row, in rows from the card's top */
#define RC_COLUMN   760u
#define RC_GAP      90u  /* a title that comes round again: the space before it */
struct rc_lines {
    const char *station, *title, *artist;
    uint32_t shift; /* a title wider than the column: moved left by this, round after its width + RC_GAP */
};
/* 256 colours (RGBA8, red in the low byte, multiplied by alpha) */
void rc_palette(volatile uint32_t *out);
/* the texels, an index a byte, RC_W x RC_H, word by word. Returns the widest line, RC_COLUMN at most */
uint32_t rc_draw(const struct rc_font *f, const struct rc_lines *l, volatile uint32_t *out);
/* the title line's whole width (a talk show has only an artist: that is the title then) */
uint32_t rc_title_width(const struct rc_font *f, const char *title, const char *artist);

#endif
