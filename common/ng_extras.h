/* ng_extras.h - the controller extras (core/extras.c): the few words the patch vi-first-person shares with the core,
 * and the counts status.txt shows.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * They lie in the part of the game's spare data the game patches keep (common/ng_spare.h NG_SPARE_PATCH_LO .. HI; the
 * story weather fix uses +0xf00 .. +0xf07, VI-Patch's field of view +0xf80 .. +0xf8f), because the patch's code
 * (games/gta6/first_person.S) holds their addresses as they are. Zero as the game starts.
 *
 *   P   the patch's code, on the game's thread that updates the camera
 *   C   the core
 */
#ifndef NG_EXTRAS_H
#define NG_EXTRAS_H

#include <stdint.h>

#include "ng_ui.h"

#define NG_EXTRAS_AT 0xf40u /* from struct ng_shared */

struct ng_extras {
    volatile uint32_t request; /* C sets 1 = switch first person on or off; P sets 0 when it did */
    volatile uint32_t beat;    /* P  updates of a follow camera: 0 = the patch is not in */
    volatile uint32_t first;   /* P  of them, with the camera in first person */
    volatile uint32_t entered; /* P  switches into first person by the patch */
    volatile uint64_t camera;  /* P  the camera of the last switch out of it */
    /* for status.txt (C): all but the flags stop at 0xffff */
    volatile uint16_t flags;        /* NG_EXTRAS_* */
    volatile uint16_t maps;         /* maps asked for by the touchpad */
    volatile uint16_t maps_refused; /* of them, opened by Options and Cross instead: the game took no request */
    volatile uint16_t holds, clicks_back, dropped; /* first person: holds, clicks back out, switches the patch did not do */
    uint16_t spare[14];
};
enum {
    NG_EXTRAS_HOOKED = 1,   /* the core sees the controller */
};
_Static_assert(sizeof(struct ng_extras) == 0x40 && NG_EXTRAS_AT >= NG_SPARE_PATCH_LO + 8 &&
                   NG_EXTRAS_AT + sizeof(struct ng_extras) <= NG_SPARE_PATCH_HI - 0x10,
               "the extras' words lie between the weather fix's and the field of view's");

#endif
