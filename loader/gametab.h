/* gametab.h - FGNG's rows in the game's own Settings menu (pause menu > Settings): put in at the game's start, then
 * kept in step with settings.txt. SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Where: a tab "FGNG Settings" of its own, the rows under their section headers (switches.def NG_SECTION); the first
 * rows_base in the game's image, the rest in NG's menu block once the loader has filled it and written the code's word
 * MENU. With the DEBUG switch menu_page = 1 the image's rows at the top of the game's Display tab instead, no tab hook
 * and no menu block (a console trial). The tab piece also adds a second tab "FGNG Graphics" with the game's own
 * Graphics page (menu_graphics: a DEBUG switch with default 1, so always in the release build); the loader turns it on
 * while the game runs, only after it has read the game's row pool and found room, and only after the game's words
 * that take the rows of no use on a PS5 off that page and give some rows their range are in (route NG_GT_PRUNE; the
 * DEBUG switch menu_graphics_all = 1 puts the game's bytes back: every row).
 *
 * Order in the loader:
 *   1. ng_gametab_prepare (main, before the launch): the settings the rows start with
 *   2. ng_gametab_launch (inject, the game stopped, after the game's patches): every piece all or none through the
 *      patch applier: the texts and records (static data), the row blocks and their values, the code at a place found
 *      in the code padding that leaves NG's own pieces their places, the hooks last. If anything is not as expected
 *      nothing is written and status.txt says why. Then the launch block asks the blob for NG's menu block. With
 *      menu_graphics = 1, on its own after that: the patch for a larger row pool, only while the game has not made its
 *      pool yet
 *   3. ng_gametab_poll (often, from the launch on): until the game has built FGNG's page, and right after each build,
 *      the rows get the settings and nothing is read from them; they are written only when FGNG's hook still jumps
 *      to its code on a read before and a read after the rows' reads (a game whose memory is going reads as zeros).
 *      Also the menu block, one step a poll: taken by the blob -> checked, filled, read back -> MENU written once the
 *      Settings menu is closed and the pool holds every row (any refusal leaves MENU 0 and the image's rows working)
 *   4. ng_gametab_tick (main's tick): a row changed in the menu (the same new value on two ticks in a row; a tick
 *      where more than 2 rows changed since the tick before is left) -> the settings and settings.txt; settings.txt
 *      changed from outside -> the row. Also the game's row pool, read for status.txt, and with menu_graphics = 1 the
 *      second tab turned on when the pool has room and the Settings menu is closed (or off again when a build of the
 *      Graphics page took more rows than counted, or the setting says 0)
 *   5. ng_gametab_status (main): lines for status.txt
 */
#ifndef NG_LOADER_GAMETAB_H
#define NG_LOADER_GAMETAB_H

#include <stddef.h>
#include <stdint.h>

#include "../common/ng_game.h"
#include "../common/ng_gametab.h"
#include "patch.h"

struct ng_cfg;

void ng_gametab_prepare(const struct ng_cfg *cfg, const char *settings_path);

/* stub_bytes, apply_bytes: NG's two pieces the probe places in the code padding later (inject.c); the rows' code
 * leaves them their places */
void ng_gametab_launch(const struct ng_game *game, const struct ng_patch_io *io, uint32_t stub_bytes, uint32_t apply_bytes);

/* the loader was sent again while the game runs: takes the rows over when an earlier run put them in */
void ng_gametab_attach(const struct ng_game *game, const struct ng_patch_io *io);

/* another mod's settings tab at NG's places (VI-Patch's "Unlock hidden settings"): a sentence for the user, or NULL */
const char *ng_gametab_other_mod(const struct ng_game *game, const struct ng_patch_io *io);

/* what ng_gametab_poll found. ng_gametab_tick reads the rows only after NG_GT_POLL_BUILT and returns at once
 * after anything else */
enum ng_gametab_poll_result {
    NG_GT_POLL_OFF,      /* no rows in this game */
    NG_GT_POLL_REFUSED,  /* the counter could not be read or dropped, or FGNG's hook did not answer: the game is
                          * closing, nothing written */
    NG_GT_POLL_SETTINGS, /* not built yet, or built again: the rows got the settings (or already showed them) */
    NG_GT_POLL_BUILT,    /* built, and not again since the last look: the rows may hold the player's changes */
};

enum ng_gametab_poll_result ng_gametab_poll(void);

/* returns 1 when a row changed in the menu changed cfg */
int ng_gametab_tick(struct ng_cfg *cfg);

int ng_gametab_status(char *out, size_t cap);

/* host tests */
void ng_gametab_reset(void);
int ng_gametab_added(void);
uint32_t ng_gametab_code_at(void);

#endif
