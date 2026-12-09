/* place.h - find a free place for the stub in the game's code padding. Pure. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef NG_PLACE_H
#define NG_PLACE_H

#include <stdint.h>

#include "../common/ng_game.h"

#define NG_PLACE_MARGIN 32u   /* kept free on both sides of anything that is there */
#define NG_PLACE_ALIGN  0x40u

/* `pad` holds the bytes of game->pad_lo .. game->pad_hi as they are now. Returns the address (as an offset from
 * the game's base, like every address of the profile) of the first aligned stretch of `bytes` that is all zero,
 * clear of every non-zero byte and of every known piece by NG_PLACE_MARGIN. Returns 0 if there is none. */
uint32_t ng_place(const struct ng_game *game, const uint8_t *pad, uint32_t bytes);

#endif
