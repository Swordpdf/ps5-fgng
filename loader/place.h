/* place.h - find a free place for the stub in the game's code padding (pure), and keep one taken until its blobs go
 * in. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef NG_PLACE_H
#define NG_PLACE_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#include "../common/ng_game.h"

#define NG_PLACE_MARGIN 32u   /* kept free on both sides of anything that is there */
#define NG_PLACE_ALIGN  0x40u

/* `pad` holds the bytes of game->pad_lo .. game->pad_hi as they are now. Returns the address (as an offset from
 * the game's base, like every address of the profile) of the first aligned stretch of `bytes` that is all zero,
 * clear of every non-zero byte and of every known piece by NG_PLACE_MARGIN. Returns 0 if there is none. */
uint32_t ng_place(const struct ng_game *game, const uint8_t *pad, uint32_t bytes);

/* The early path (loader/inject.c: the core goes in for the intro's logo, frame generation waits for the loader's
 * waits). The place of the upscaler's piece and the controller's blob is found when the core goes in, but their blobs
 * go in only at frame generation's release, 10 to 35 s later, while other tools may write into the game. Meanwhile
 * NG_PLACE_HELD bytes keep the place: nothing jumps there, and a search for zero bytes (another tool's, NG's own) sees
 * it taken. Only the bytes NG put there are cleared at the end */
#define NG_PLACE_HELD 0xccu
#define NG_PLACE_HELD_MAX 0x800u /* the most bytes one stretch may have */

struct ng_place_hold {
    uint64_t at;                   /* the place in the game */
    uint32_t piece, pad_from, pad; /* NG's stretches there: [at, at + piece) and [at + pad_from, at + pad_from + pad) */
    int piece_in, pad_in;          /* 1 = NG's blob was written into that stretch (else it holds NG_PLACE_HELD bytes) */
};

typedef int (*ng_place_rd)(pid_t pid, uint64_t at, void *buf, size_t n);
typedef int (*ng_place_wr)(pid_t pid, uint64_t at, const void *buf, size_t n);

/* The game stopped: NG_PLACE_HELD over both stretches. 0 = written */
int ng_place_hold(const struct ng_place_hold *h, pid_t pid, ng_place_wr wr);

/* The game stopped, before the blobs go in: 1 = every byte of both stretches still is NG_PLACE_HELD (0 also when a
 * stretch is empty, too long or cannot be read) */
int ng_place_still_held(const struct ng_place_hold *h, pid_t pid, ng_place_rd rd);

/* The game stopped, at the end: zero each stretch NG's blob went into, or that still holds only NG_PLACE_HELD bytes; a
 * stretch another tool wrote into stays as it is. The piece only when piece_free (loader/live.h NG_LIVE_FREE_PIECE: no
 * entry of the game points into it). Returns the stretches cleared: 1 the piece, 2 the controller's blob */
int ng_place_clear(const struct ng_place_hold *h, pid_t pid, ng_place_rd rd, ng_place_wr wr, int piece_free);

#endif
