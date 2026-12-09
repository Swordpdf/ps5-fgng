/* ng_apply.h - what NG learns from the game's upscaler each frame.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The game runs its upscaler once a frame through an entry of the upscaler's table of functions (the game
 * profile says which). That call gets the frame's colour, depth and motion images. The loader points the entry
 * at a small blob (core/applystub.c) that notes how the game describes those three images to the GPU, then
 * runs the game's own function. The block below sits in the game's spare data after struct ng_launch.
 *
 *   L   written by the loader before the hook is set
 *   A   written by the blob, on the game's render thread
 */
#ifndef NG_APPLY_H
#define NG_APPLY_H

#include <stdint.h>

#define NG_APPLY_MAGIC  0x31594c5050414e47ull /* "GNAPPLY1" */
#define NG_APPLY_OFFSET 0xe00u                /* from struct ng_shared */

enum { NG_APPLY_COLOUR, NG_APPLY_DEPTH, NG_APPLY_MOTION, NG_APPLY_IMAGES };

struct ng_apply {
    uint64_t magic;            /* L */
    uint64_t fn_original;      /* L  the game's own function: the blob always ends in it */
    volatile uint64_t calls;   /* A */
    volatile uint32_t seq;     /* A  odd while the fields below are being written */
    volatile uint32_t cut;     /* A  the game's "the camera jumped" byte for this frame */
    volatile uint32_t fov;     /* A  the field of view, the bits of a float */
    volatile uint32_t pad;
    volatile uint64_t object[NG_APPLY_IMAGES];   /* A  the game's image objects, 0 = none given */
    volatile uint64_t words_at[NG_APPLY_IMAGES]; /* A  where the game keeps each image's 8 descriptor words */
    volatile uint32_t words[NG_APPLY_IMAGES][8]; /* A  those words: address, format, size, layout */
    volatile uint64_t fn_after; /* C  0, or the core's function the blob calls after the game's own, with this block
                                 *    and the render thread's context (see core/motion.c, the snapshot) */
    volatile uint32_t busy;     /* A  not 0 while the blob may be inside fn_after */
    volatile uint32_t pad2;
    /* camera cuts (core/scene.c), the game's own test as ps5-mvfg makes it (Sword, mvview.inc): a new history when
     * the byte `cut` is set, or when the field of view moved more than the upscaler's limit from its last one. The
     * last one is read before the game's function overwrites it; the blob has no floating point, the core compares */
    volatile uint32_t cuts;     /* A  calls with `cut` set, all of them (two calls in one frame of the game miss none) */
    volatile uint32_t fov_read; /* A  1 = the two below are this call's (the upscaler called is the one at fov_object) */
    volatile uint32_t fov_was;  /* A  the upscaler's last field of view before this call, the bits of a float */
    volatile uint32_t fov_limit; /* A  the upscaler's limit for a jump of it, the bits of a float */
    uint64_t fov_object;        /* L  the upscaler object that keeps those two, 0 = none (no field of view test) */
    uint32_t fov_last;          /* L  their place in it: the last field of view, the limit 4 bytes on */
    uint32_t pad3;
};

_Static_assert(NG_APPLY_OFFSET + sizeof(struct ng_apply) <= 0x1000, "struct ng_apply must fit the spare data");

/* the blob: the loader patches the address of struct ng_apply over this value */
#define NG_APPLYSTUB_PLACEHOLDER 0x5a5a474e3341505aull

#endif
