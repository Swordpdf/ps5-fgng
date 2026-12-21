/* ng_radio.h - the radio card's files: what the loader makes (loader/radio.c) and the core reads (core/radio.c).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef NG_RADIO_H
#define NG_RADIO_H

#define NG_RADIO_DIR       "/data/ps5-fg-ng/radio"
#define NG_RADIO_FONT      NG_RADIO_DIR "/font.bin"           /* the loader's own, assets/radio_font.bin */
#define NG_RADIO_FONT_MVFG "/data/ps5-fg/radio-font.bin"      /* krismodh's radio-card patch's */
#define NG_RADIO_LOGOS     "/data/ps5-fg-ng/radio-logos"      /* the stations' pictures, the player's own: <8 hex digits>.rgba */
#define NG_RADIO_LOGOS_MVFG "/data/ps5-fg/radio-logos"        /*   and its pictures, read as well */
#define NG_RADIO_LOGO_SIDE 152u                               /* those: this square, RGBA8, straight alpha */
#define NG_RADIO_PIC_SIDE  160u /* <8 hex digits>.pic: rounded, with its shadow right and below: 256 colours RGBA8
                                 * multiplied by alpha (0 = nothing), then an index a texel */
#define NG_RADIO_PIC_BYTES (1024u + NG_RADIO_PIC_SIDE * NG_RADIO_PIC_SIDE)

#endif
