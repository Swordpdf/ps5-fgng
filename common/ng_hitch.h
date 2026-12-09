/* ng_hitch.h - the hitch recorder's ring: each real frame's time and what NG was doing, in the game's spare data.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * C  written by the core at the game's flip (core/hitch.c), no waits: the entry first, then `count`.
 * The loader reads the block twice a second (loader/hitch.c) and writes /data/ps5-fg-ng/hitches.txt. It reads
 * `count` first; the two oldest places of the ring may be written again while it reads, so it does not use them.
 * The block lives NG_HITCH_OFFSET from struct ng_shared: after struct ng_launch (0x800 .. 0x988) and struct ng_pad
 * (0x9c0 .. 0x9e8), before the text
 * layer's block (0xc00), struct ng_ui (0xd00), struct ng_apply (0xe00) and the game patches' words (0xf00 .. 0xf90).
 * It starts zeroed; the core zeroes it again at its first frame.
 */
#ifndef NG_HITCH_H
#define NG_HITCH_H

#include <stdint.h>

#include "ng_apply.h"
#include "ng_launch.h"
#include "ng_pad.h"
#include "ng_text.h"
#include "ng_ui.h"

#define NG_HITCH_OFFSET 0xa00u /* from struct ng_shared */
#define NG_HITCH_RING   48u    /* entries: more than half a second at 60 frames of the game a second */

/* an entry's word */
#define NG_HITCH_US_MASK  0x3fffffu /* the frame's time in microseconds, at most 4.19 s */
#define NG_HITCH_GEN_SHIFT 22       /* 2 bits: 0 = no generator (the two frames mixed), 1 MOTION, 2 FSR3, 3 LSFG */
#define NG_HITCH_LAG_SHIFT 24       /* 2 bits: NG frames still on the GPU at the flip, at most 3 */
#define NG_HITCH_QUEUE   (1u << 26) /* the game's thread was held: flips piled up in the display's queue */
#define NG_HITCH_SCENE   (1u << 27) /* a camera cut, or a frame without new motion (a menu, a pause) */
#define NG_HITCH_MEMORY  (1u << 28) /* NG's work memory was taken anew, or the game registered its display buffers anew */
#define NG_HITCH_LATE    (1u << 29) /* a hitch: 1.5 times the frame time the mode aims at, or more */

struct ng_hitch_entry {
    uint32_t at_ms; /* from the first frame NG showed in this game */
    uint32_t word;
};

struct ng_hitch {
    volatile uint32_t count;     /* C  entries written so far */
    volatile uint32_t late;      /* C  hitches so far (also those the loader did not read in time) */
    volatile uint32_t worst_us;  /* C  the longest frame so far */
    volatile uint32_t aim_us;    /* C  the frame time the mode aims at now; 0 = not known yet */
    volatile struct ng_hitch_entry e[NG_HITCH_RING];
};

_Static_assert(NG_LAUNCH_OFFSET + sizeof(struct ng_launch) <= NG_HITCH_OFFSET, "struct ng_launch runs into struct ng_hitch");
_Static_assert(NG_LAUNCH_OFFSET + sizeof(struct ng_launch) <= NG_PAD_OFFSET, "struct ng_launch runs into struct ng_pad");
_Static_assert(NG_PAD_OFFSET + sizeof(struct ng_pad) <= NG_HITCH_OFFSET, "struct ng_pad runs into struct ng_hitch");
_Static_assert(NG_HITCH_OFFSET + sizeof(struct ng_hitch) <= NG_TEXT_OFFSET, "struct ng_hitch runs into the text layer's block");
_Static_assert(NG_HITCH_OFFSET + sizeof(struct ng_hitch) <= NG_UI_OFFSET, "struct ng_hitch runs into struct ng_ui");
_Static_assert(NG_HITCH_OFFSET + sizeof(struct ng_hitch) <= NG_SPARE_PATCH_LO, "struct ng_hitch runs into the patches' words");
_Static_assert(NG_HITCH_OFFSET + sizeof(struct ng_hitch) <= NG_APPLY_OFFSET, "struct ng_hitch runs into struct ng_apply");

#endif
