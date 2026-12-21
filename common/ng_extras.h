/* ng_extras.h - the controller extras (core/extras.c): the counts status.txt shows.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * They lie in the part of the game's spare data the game patches keep (common/ng_spare.h NG_SPARE_PATCH_LO .. HI; the
 * story weather fix uses +0xf00 .. +0xf07, VI-Patch's field of view +0xf80 .. +0xf8f). Zero as the game starts. The
 * core writes them, the loader reads them.
 */
#ifndef NG_EXTRAS_H
#define NG_EXTRAS_H

#include <stdint.h>

#include "ng_ui.h"

#define NG_EXTRAS_AT 0xf40u /* from struct ng_shared */

struct ng_extras {
    /* for status.txt (C): all but the flags stop at 0xffff */
    volatile uint16_t flags;        /* NG_EXTRAS_* */
    volatile uint16_t maps;         /* maps asked for by the touchpad */
    volatile uint16_t maps_refused; /* of them, opened by Options and Cross instead: the game took no request */
    volatile uint16_t swipes, radio_ran; /* radio swipes, and station changes the game's UI thread ran */
    volatile uint16_t radio_why;    /* why the last swipe did nothing: 1 no UI system, 2 its queue is off, 3 not driving,
                                     * 4 no radio here */
    volatile uint16_t cards;        /* radio cards asked for */
    uint16_t spare[25];
};
enum {
    NG_EXTRAS_HOOKED = 1,   /* the core sees the controller */
    NG_EXTRAS_FONT = 2,     /* the radio card's font is loaded */
    NG_EXTRAS_GAME_FONT = 4, /*   and it is the one in /data/ps5-fg */
    NG_EXTRAS_NO_FONT = 8,  /* no usable font file: no radio card */
};
_Static_assert(sizeof(struct ng_extras) == 0x40 && NG_EXTRAS_AT >= NG_SPARE_PATCH_LO + 8 &&
                   NG_EXTRAS_AT + sizeof(struct ng_extras) <= NG_SPARE_PATCH_HI - 0x10,
               "the extras' words lie between the weather fix's and the field of view's");

#endif
