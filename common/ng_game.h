/* ng_game.h - a game profile: everything NG knows about one game, as data.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The loader and the core hold no game address. A game is one `struct ng_game` in games/<name>/game.c.
 * All addresses are offsets from where the game's main program is loaded.
 */
#ifndef NG_GAME_H
#define NG_GAME_H

#include <stdint.h>

struct ng_range {
    uint32_t at, bytes;
};

struct ng_game {
    const char *name;      /* for people */
    const char *title_id;  /* how the system names the game, for example "PPSA38500" */
    const char *version;   /* the game version these addresses belong to */

    /* the game's import of its flip function: a 6-byte "jmp through slot" stub, and the slot */
    uint32_t flip_stub, flip_slot;
    uint32_t image_end;    /* end of the main program in memory */

    /* the same for the system's controller read (scePadReadState), which the game calls once a frame of its simulation:
     * Anti-Lag's place (common/ng_pad.h). 0 = not known for this game: no Anti-Lag */
    uint32_t pad_stub, pad_slot;

    /* the same for the function the game registers its scan-out buffers with, and the size of one such buffer.
     * 0 = not known for this game: NG then cannot take memory at launch */
    uint32_t register_stub, register_slot;
    uint32_t display_bytes;

    /* The game's own budget of GPU memory: a 64-bit constant at several places of its code. NG lowers it at
     * launch by what it takes for itself, or the game runs out of memory later. All places must hold
     * budget_value, or none is changed and NG takes no memory. budget_at ends with 0 */
    uint32_t budget_at[12];
    uint64_t budget_value, budget_lowered;

    /* The game's upscalers: where the pointer to the one in use is, and for each one NG knows its object, its
     * table of functions and the function that runs it once a frame (entry upscaler_slot of the table). That
     * function gets the frame's colour, depth and motion images: what a generator needs. 0 = not known */
    uint32_t upscaler_active, upscaler_slot;
    struct ng_upscaler {
        const char *name;
        uint32_t object, table, apply;
        uint32_t fov_last; /* in its object: the last frame's field of view, then the limit of a jump that is a
                            * camera cut (the game's own test, core/scene.c). 0 = not known */
    } upscaler[2];

    /* The game's own frame limit, lifted for the modes above 30 FPS: each place must hold `was`, or none is
     * written. at = 0 ends the list */
    struct ng_patch {
        uint32_t at, bytes;
        uint8_t was[8], now[8];
    } unlock[4];
    /* the place of `unlock` that is data the game reads at each frame, whose own writes the other places take out:
     * written back to `was` while the game runs, it gives the game its own frame limit again (a 120 Hz mode on a
     * screen without 120 Hz, loader/inject.c). 0 = none */
    uint32_t unlock_data;
    /* where the game keeps N, the count its own writers of unlock_data divide 1.0 by (they store the float 1.0f / N):
     * a pointer in the game's data at `at`, a pointer at +`next` in what that names, and N, 32 bits, at +`off` in
     * what the second one names. Read only (loader/inject.c). at = 0: not known */
    struct {
        uint32_t at, next, off;
    } step_count;

    /* unused bytes between the end of the code and the next section, where the stub goes */
    uint32_t pad_lo, pad_hi;
    /* places in that padding other known mods use; kept clear even when they are empty now */
    struct ng_range pad_known[8];

    /* unused, writable, zeroed bytes of the game's data for struct ng_shared, and a neighbour that must be
     * zero too (another frame generation's block lives there) */
    uint32_t shared_at, shared_bytes;
    uint32_t other_fg_at, other_fg_bytes;

    /* The game's UI layer (common/ng_ui.h): how its descriptor looks where the game's draws name it. Word i must
     * be ui_value[i] under ui_mask[i] (mask 0: any); word 7 must name the image's address + ui_meta (its
     * compression data); the address is in words 0 and 1. ui_bytes = 0: not known, no UI layer */
    uint32_t ui_mask[8], ui_value[8];
    uint32_t ui_meta;  /* bytes from the image to what word 7 names */
    uint32_t ui_bytes; /* the image's bytes: the loader checks they are readable before the GPU reads them */

    /* Other mods' marks, read only, to name the mod when NG refuses a start because its places are in use: the 8
     * bytes at `at` hold `magic` (0: any value but 0). The first mark that matches names the mod; mod = NULL ends */
    struct ng_mark {
        const char *mod;
        uint32_t at;
        uint64_t magic;
    } marks[6];
};

extern const struct ng_game *const ng_games[];
extern const unsigned ng_game_count;

#endif
