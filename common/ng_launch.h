/* ng_launch.h - what NG takes while the game starts, and the block that records it.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A running game has about 1 MiB of direct memory left (measured, GTA VI, PS5 Pro), and the system takes new
 * scan-out buffers only when the game registers its own. So both are taken at that moment, by a small blob the
 * game's import of its register function points at (core/regstub.c). The blob needs no loader after it is in
 * place and stays for the life of the game: a game registers again (HDR, some firmwares) and NG's buffers must
 * be appended again each time.
 *
 * The block lives in the same spare data as struct ng_shared, NG_LAUNCH_OFFSET further on. L = written by the
 * loader, R = by the blob.
 */
#ifndef NG_LAUNCH_H
#define NG_LAUNCH_H

#include <stdint.h>

#define NG_LAUNCH_MAGIC  0x32484e55414c474eull /* "NGLAUNH2" */
#define NG_LAUNCH_OFFSET 0x800u
#define NG_LAUNCH_BLOCKS 6u /* blocks asked for; `display` of them become scan-out buffers: see ng_launch_shown */
#define NG_LAUNCH_SHOWN  4u /* at most */
#define NG_OUTPUT_120HZ  15u /* the request the system's output functions take for 120 Hz */
#define NG_LAUNCH_GAME_BUFFERS 8u

struct ng_launch {
    uint64_t magic;                /* L */
    uint64_t fn_register;          /* L  the system's register function */
    uint64_t fn_alloc_direct, fn_map_direct, fn_munmap, fn_release_direct; /* L */
    uint64_t direct_end;           /* L  upper search limit */
    uint64_t block_bytes;          /* L  size of each block: one scan-out buffer of the game */
    uint32_t blocks_want;          /* L  how many blocks to take, at most NG_LAUNCH_BLOCKS */
    uint32_t display_want;         /* L  how many of them to register as scan-out buffers */
    uint64_t fn_output_supported, fn_configure_output; /* L  the system's; 0 = not found */
    uint32_t hz_want;              /* L  1 = ask for 120 Hz output before the game's first registration */
    volatile uint32_t hz_asked;    /* R  1 = the question was put */
    volatile int32_t hz_supported; /* R  the system's answer: above 0 = this screen offers 120 Hz */
    volatile int32_t hz_rc;        /* R  the answer to the request: 0 = the output is 120 Hz now */

    volatile uint32_t calls;       /* R  register calls of the game seen */
    volatile uint32_t taken;       /* R  1 = the blocks were asked for (once per game) */
    volatile uint32_t blocks;      /* R  blocks held: blocks_want or 0, never some */
    volatile int32_t take_rc;      /* R  the refusal that made it 0 */
    volatile uint64_t block_at[NG_LAUNCH_BLOCKS];   /* R  addresses */
    volatile uint64_t block_phys[NG_LAUNCH_BLOCKS]; /* R */

    volatile uint32_t expanded;    /* R  1 = NG's scan-out buffers are registered now */
    volatile uint32_t expand_calls; /* R  calls that carried them */
    volatile int32_t expand_rc;    /* R  the system's answer to the last such call */
    volatile uint32_t fallback;    /* R  calls where the larger registration was refused and the game's own went */
    volatile uint32_t first_index; /* R  index of NG's first scan-out buffer */
    volatile uint32_t game_count;  /* R  the game's own buffers in that call */
    volatile uint64_t handle, set_index, start_index; /* R  of the call NG's buffers ride on */
    volatile uint64_t game_buffer[NG_LAUNCH_GAME_BUFFERS]; /* R  the game's scan-out buffers, as last registered */
    volatile uint64_t attribute[8]; /* R  the game's buffer description at that call (pixel format, size) */
};

/* What the setting `mode` asks of the launch (loader/inject.c). The game's frame limit is lifted in every mode above
 * 30 FPS and in Unlocked (3; ps5-mvfg's UNLOCKED: his fps-unlock, no added frames). 120 Hz output is asked only in the
 * two modes that add frames at 120 (his patch-120hz with 40 -> 120 and 60 -> 120; UNLOCKED asks for none) */
static inline int ng_mode_lifts(int mode)
{
    return mode >= 1 && mode <= 3;
}
static inline int ng_mode_asks_120hz(int mode)
{
    return mode == 1 || mode == 2;
}

/* NG's scan-out buffer i is block: 0, 1, 4, 5. Blocks 2 and 3 stay plain memory (tests, captures, POST's copy) */
static inline uint32_t ng_launch_shown(uint32_t i)
{
    return i < 2 ? i : i + 2;
}

/* how many scan-out buffers of NG's a registration carries */
static inline uint32_t ng_launch_shown_count(uint32_t display_want, uint32_t blocks)
{
    uint32_t n = display_want > NG_LAUNCH_SHOWN ? NG_LAUNCH_SHOWN : display_want;
    while (n && ng_launch_shown(n - 1) >= blocks)
        n--;
    return n;
}

/* the blob: the loader patches the address of struct ng_launch over this value */
#define NG_REGSTUB_PLACEHOLDER 0x5a5a474e3247525aull

#endif
