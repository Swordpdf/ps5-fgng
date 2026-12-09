/* patch.h - the game's own patches and the players' XML patches, applied at the game's start.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Order in the loader:
 *   1. ng_patch_prepare (main, before the launch): the settings (with settings.txt's xml_<id> and patch_<id> lines),
 *      the XML files read; ng_patch_decide (main, in the launch stop): the settings and the model as decided there
 *   2. ng_patch_mark_pad (inject, before a stub is placed): every place a patch writes in the code padding is
 *      marked taken in the loader's copy, so NG's stubs keep clear of it
 *   3. ng_patch_launch (inject, the game stopped, after NG's own writes): the optional patches a patch_<id>=1 line asks
 *      for, then the game's rules pick the patches; each one all or none, then the XML entries all or none each
 *   4. ng_patch_status (main): one line per patch for status.txt; the details go to the log file
 */
#ifndef NG_LOADER_PATCH_H
#define NG_LOADER_PATCH_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#include "../common/ng_game.h"
#include "../common/ng_patch.h"

struct ng_cfg;

#define NG_PATCH_XML_DIR  "/data/ps5-fg-ng/patches"
#define NG_PATCH_PSP_FILE "/data/user/patches/xml_prospero/PPSA38500.xml" /* the PS Patch System's own file */
#define NG_PATCH_LOG      "/data/ps5-fg-ng/patches.txt"

/* ps5-mvfg's limits for players' files */
#define NG_PATCH_FILES      16
#define NG_PATCH_FILE_BYTES (1u << 20)
#define NG_PATCH_ENTRIES    64
#define NG_PATCH_RANGES     512      /* lines of players' entries written at one start */
#define NG_PATCH_UNDO_BYTES (64u * 1024u)
#define NG_PATCH_UNDO_LINES 256u
#define NG_PATCH_CHOICES    128      /* xml_<id> lines of settings.txt read, and as many patch_<id> lines */

/* reading and writing the game: the loader's own functions (inject.c); each write is read back */
struct ng_patch_io {
    pid_t pid;
    uint64_t base;
    int (*rd)(pid_t pid, uint64_t at, void *buf, size_t n);
    int (*wr)(pid_t pid, uint64_t at, const void *buf, size_t n);
};

/* psp_file: the PS Patch System's file for the game (its entries are applied only with xml_patches = 2, or one by one
 * with its line in settings.txt). settings_path: settings.txt, whose lines xml_<id>=0 or 1 turn one entry off or on
 * whatever xml_patches 1 or 2 says (ps5-mvfg's xml-<id> switches; xml_patches 0 is none at all). NULL = none */
void ng_patch_prepare(const struct ng_cfg *cfg, const char *xml_dir, const char *psp_file, const char *log_path,
                      const char *settings_path);

/* The older lines patch_<id>=1 for an optional patch that a setting decides now (common/ng_patch.h struct
 * ng_patch_switch): while `text` (settings.txt) has no line for that setting and it is 0, it takes the value of its
 * first patch whose line is 1, so the game's menu row shows what the line turns on. After the settings were read */
void ng_patch_alias(struct ng_cfg *cfg, const char *text, unsigned len);
void ng_patch_alias_file(struct ng_cfg *cfg, const char *path);

/* At the launch stop, after ng_patch_prepare: the settings as read with the console known (the preset applied, the
 * mode this start is made for) and the model the rules see (NG_MODEL_*: the base PS5's when told_base, the game's "is
 * a PS5 Pro" check answering "no" already). Without it the rules see the model by the direct memory and the settings
 * ng_patch_prepare was given */
void ng_patch_decide(const struct ng_cfg *cfg, int model, int told_base);

/* pad: the loader's copy of game->pad_lo .. pad_hi. Marks (non-zero) the places patches write, as many kinds as
 * still leave `bytes` for a stub: built-in patches always, then this start's XML entries, then every entry of the
 * PS Patch System's file (it writes the ones switched on in its own settings after NG's launch hook) */
void ng_patch_mark_pad(const struct ng_game *game, uint8_t *pad, uint32_t bytes);

/* The game must be stopped. direct_bytes: the console's direct memory; budget_places: what NG's launch lowered;
 * stub_at, stub_bytes: NG's launch blob, which no XML line may touch */
void ng_patch_launch(const struct ng_game *game, const struct ng_patch_io *io, long long direct_bytes, int budget_places,
                     uint32_t stub_at, uint32_t stub_bytes);

/* One patch that is not in the game's table (loader/gametab.c), by the same rules: every line holds `was` or `now`,
 * all or none, put back on a failure; refused when it shares bytes with a built-in patch in at this start. The
 * game must be stopped. Returns 1 applied, 2 already, 3 refused (why) */
int ng_patch_apply_def(const struct ng_patch_io *io, const struct ng_patch_def *d, char *why, size_t cap);

/* the lines for status.txt; returns the length written (< cap), 0 when nothing fits */
int ng_patch_status(char *out, size_t cap);

/* the console model (NG_MODEL_*) by its direct memory, as the patches' rules see it; also for the presets */
int ng_patch_model(long long direct_bytes);

/* The players' file names: `names` keeps the first NG_PATCH_FILES of all names offered, in name order (`n` of
 * them), whatever order they come in. Returns 1 when a name is left out (this one, or the last kept one) */
#define NG_PATCH_NAME 64
int ng_patch_keep_name(char (*names)[NG_PATCH_NAME], int *n, const char *name);

/* host tests: back to the state before ng_patch_prepare (frees the files) */
void ng_patch_reset(void);

/* host tests: a patch's result. 0 none, 1 applied, 2 already, 3 refused; why may be NULL */
int ng_patch_result(int index, const char **why);
/* host tests: an XML entry's result by its place in the list: 0 none, 1 off, 2 to apply, 3 applied, 4 already,
 * 5 refused (why); -1 = no such entry */
int ng_patch_xml_result(int index, const char **name, const char **why);

#endif
