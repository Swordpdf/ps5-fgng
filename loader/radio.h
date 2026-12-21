/* radio.h - the radio card's files (common/ng_radio.h). SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef NG_LOADER_RADIO_H
#define NG_LOADER_RADIO_H

#include <stdint.h>

#include "../common/ng_radio.h"

/* at the loader's start: the font with its licence, and a .pic for every .rgba that has none or a newer one. Returns the
 * pictures made */
int ng_radio_files(const char *dir, const char *logos);
/* one picture: NG_RADIO_LOGO_SIDE square RGBA8 -> 256 colours and an index a texel (NG_RADIO_PIC_BYTES) */
void ng_radio_pic(const uint8_t *rgba, uint8_t *pic);

#endif
