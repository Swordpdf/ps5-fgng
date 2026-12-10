/* gametab.c - see gametab.h. SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The game keeps FGNG's rows in its own Settings menu; it never saves their values. So the loader writes each row's
 * value from settings.txt before the menu can open, reads the rows twice a second while it stays, and keeps
 * settings.txt (every line it does not change stays as it is) and the core's settings in step with them.
 *
 * A row's word counts as the player's change only once the game has built FGNG's page and has not built it again
 * since the last look: before that, and right after each build, the loader writes the settings into every row that
 * differs and reads nothing from them (whatever the game may write there while it builds the page never reaches
 * settings.txt). Even then a changed row is taken only when two ticks in a row read the same new value, and a tick
 * where more than 2 rows changed at once is left whole. A page counter that reads 0 after a build, or less than
 * before, means the game's memory went: nothing is written into the rows then.
 *
 * "Changed at once" means changed since the tick before read them: a row that waits for its second read and still
 * holds its value does not count again, so changes made on neighbouring ticks never add up to a refusal that stays.
 * A game whose memory is going answers a read with an empty copy, which leaves the buffer as it was: every buffer is
 * zeroed before its read, and the rows are written only when FGNG's hook, read before and after the rows, still
 * jumps to FGNG's code.
 *
 * NG's menu block. The rows past the first rows_base live in a block of NG's (common/ng_gametab.h), which the launch
 * blob takes at the game's first register call when the launch asked for it (only when NG takes its own blocks at
 * that start, and only with FGNG's own tab). Once the blob has it, the loader checks its address and that it reads
 * all zero, writes its content (the rows' values from the settings), reads all of it back, and only then, with the
 * Settings menu closed and the game's row pool large enough for every row and section header and the margin, writes
 * the code's word MENU: from the next build of FGNG's page on, the code adds the block's rows after the image's, and
 * the text piece answers their keys. Anything not as expected leaves MENU 0: the tab shows the image's rows, as
 * before the block, and status.txt game_menu_block= says why. A later run of the loader never fills a block: it takes
 * the block's rows over only when MENU is the launch block's block and the block holds what this build would write.
 *
 * The second tab "FGNG Graphics" (menu_graphics, a DEBUG switch, 1: always on in the release build). The game's
 * "Graphics" settings page has no tab on PS5. The tab piece adds a second tab with that page id once the loader sets
 * the code's word GTAB, so the game's page build puts its own Graphics rows there; FGNG's rows stay in the tab "FGNG
 * Settings". Every row of a
 * page comes from the game's row pool, and a full pool stops the game when the page is built. The Settings screen
 * builds one page at a time and frees the rows of the one before (games/gta6/gametab.py), so the pool must hold the
 * largest page. At the launch stop, while the game has not made its pool yet, the loader puts in a patch that makes
 * it 3 times larger (80 rows on the console). While the game runs it reads the pool: when it holds the whole Graphics
 * page and a margin, the tab shows the whole page; when it holds only the page without the game's first Graphics
 * structure (80 rows), the loader takes that structure off the page first; when it holds less, it refuses. It turns
 * the tab on only while no row is in use, which means the Settings menu is closed. Otherwise status.txt says why it
 * waits or refuses. After each build of the Graphics page it reads the pool again (status.txt says how many rows the
 * page took): when more rows are in use than it counted, it turns the tab off again (GTAB = 2, kept for the game's
 * life). The tab comes and goes at the next opening of the Settings menu, when the game builds its tab list.
 *
 * Each time it turns the tab on, whole page or not, the loader first writes the game's words of route NG_GT_PRUNE: the
 * Graphics rows that are of no use on a PS5 (PC only, no title, a guessed name) leave the page, and the rows the game
 * gives no bound get one (games/gta6/graphics_titles.py). Every such word must hold the game's bytes or NG's, or the tab
 * is refused; a write that fails puts the game's bytes back and refuses the tab. The DEBUG switch menu_graphics_all = 1
 * writes the game's bytes instead (every row, for console probes); a change of it is taken while the menu is closed.
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../common/ng_inject.h"
#include "../common/ng_launch.h"
#include "../common/ng_switch.h"
#include "access.h"
#include "gametab.h"
#include "place.h"
#include "undo.h"

#define NG_GT_ROWS 64
#define NG_GT_CHUNKS 64
#define NG_GT_BUF (24u << 10) /* every piece's bytes for this base */

static struct {
    const struct ng_gametab *tab;
    struct ng_patch_io io;
    struct ng_cfg cfg; /* the settings the rows show: ng_gametab_prepare's, then each tick's */
    char settings[128];
    int prepared, ran, added, route;
    uint32_t code_at;
    char why[240];
    uint32_t last[NG_GT_ROWS]; /* each row's value as last written or seen */
    uint32_t prev[NG_GT_ROWS]; /* each row as the tick before read it from a live game (or as last written) */
    uint32_t pending[NG_GT_ROWS]; /* a changed value read on the tick before, not taken yet (when pending_set) */
    uint8_t pending_set[NG_GT_ROWS];
    unsigned from_menu, from_file, file_failed;
    unsigned closing; /* looks refused: the counter dropped, FGNG's hook did not answer, or a row held a value its
                       * widget cannot give */
    unsigned too_many; /* ticks left because more than 2 rows changed since the tick before */
    unsigned lost; /* menu changes not taken yet when the page was built again: the settings went back in */
    unsigned took; /* menu changes the poll took at a rebuild, not yet handed to a tick's cfg */
    uint32_t calls, calls_seen, tabs;
    /* the second tab "FGNG Graphics" (menu_graphics = 1) */
    int graphics; /* NG_GR_* */
    int graphics_whole; /* with the whole Graphics page (the pool is large enough), else without its first structure */
    int graphics_all; /* the PRUNE words as last written or read: 0 NG's (the rows of use on a PS5), 1 the game's (every
                       * row, menu_graphics_all = 1), -1 not known */
    char graphics_why[240];
    uint32_t gcalls, gtabs; /* the code's counts at the last look: builds of the Graphics page, second tabs added */
    uint32_t graphics_used; /* the most rows of the pool seen in use right after a build of the Graphics page; ~0 none */
    int grow; /* NG_GROW_*: the larger pool asked for at the launch stop */
    uint32_t grow_rows; /* NG_GROW_LATE: the rows the pool already held at the stop */
    char grow_why[200];
    /* the game's row pool at the last look: 0 not read, 1 not as NG reads it, 2 read */
    int pool_state;
    uint32_t pool_rows, pool_used, pool_used_max, pool_size_seen, pool_mark_seen;
    /* NG's menu block (NG_MB_*): the launch block and the menu block (real addresses), where the block may not be (the
     * game's image, NG's spare block), the system's answer, the code's count of builds with the block's rows */
    int menu;
    uint64_t launch_at, menu_at, img_lo, img_hi, blk_lo, blk_hi;
    int32_t menu_rc;
    uint32_t mcalls;
    char menu_why[240];
    /* the pause image (pause_image, read at the game's start; NG_IM_*, stage 2's NG_I2_*): the hook's state, stage 2's
     * state, the piece's counts at the last look, NG's object (a real address) once it is ready, the menu block once
     * it was checked for the image (its address) */
    int img, img_mode, img_step, img2;
    uint32_t img_seen, img_answered;
    uint64_t img_obj, img_block;
    char img_why[240], img2_why[240];
    /* stage 2: a check of the live texture that failed at the last tick (its object's address and why), refused only
     * when the next tick reads the same; NG's object written and waiting for the core's flush (its address, the
     * request's number, 0 = not asked yet) */
    uint64_t img_doubt_at, img_ready_at, img_live;
    uint32_t img_flush_req;
    char img_doubt[200];
    /* the size of the menu block asked for at the launch (the rows' part alone unless pause_image = 2) */
    uint64_t menu_want;
} S;

/* the pause image's hook: not asked for (pause_image = 0), not put in (img_why says why), put in at this start, put in
 * by an earlier run of the loader, taken out at NG's stop, left in at NG's stop (img_why says why) */
enum { NG_IM_OFF, NG_IM_NOT_IN, NG_IM_IN, NG_IM_EARLIER, NG_IM_OUT, NG_IM_LEFT };
/* stage 2 (pause_image = 2): not asked for; waiting (img2_why); NG's object written, waiting for the core to push it
 * out of the CPU's cache; NG's object ready (IMG_OBJ written); refused for the game's life (img2_why) */
enum { NG_I2_NONE, NG_I2_WAIT, NG_I2_FLUSH, NG_I2_READY, NG_I2_REFUSED };
#define IM_WHY(...) snprintf(S.img_why, sizeof S.img_why, __VA_ARGS__)
#define I2_WHY(...) snprintf(S.img2_why, sizeof S.img2_why, __VA_ARGS__)
/* the code's words (struct ng_gametab_image words_at): u64 IMG_OBJ, u32 IMG_MODE, IMG_SEEN, IMG_ANSWERED */
#define IW_OBJ 0u
#define IW_MODE 8u
#define IW_SEEN 12u
#define IW_ANSWERED 16u
#define NG_IMG_TEXELS_MAX 0x20000u

/* NG's texels for the pause image, made at build time (tools/gen_pause_image.py, tools/bin2c.py): NG's mark FGNG, and
 * in the debug build a test card (pause_image_step = 2) */
extern const unsigned char ng_pause_image_bin[];
extern const unsigned ng_pause_image_bin_len;
#ifdef NG_DEBUG_BUILD
extern const unsigned char ng_pause_card_bin[];
extern const unsigned ng_pause_card_bin_len;
#endif

/* NG's menu block: no rows past the image's, or the table has none; asked for at the launch, the blob's answer not
 * read yet; filled and read back, MENU not written yet; MENU written (or taken over): the block's rows are live;
 * refused (MENU stays 0 for the game's life) */
enum { NG_MB_NONE, NG_MB_ASKED, NG_MB_FILLED, NG_MB_LIVE, NG_MB_REFUSED };

enum { NG_GR_OFF, NG_GR_WAIT, NG_GR_ON, NG_GR_REFUSED, NG_GR_TURNED_OFF };
/* the larger pool: not asked (menu_graphics = 0, or menu_page = 1), put in at the stop, the pool was made before the
 * stop, refused; a later run of the loader found it in, or not */
enum { NG_GROW_NONE, NG_GROW_IN, NG_GROW_LATE, NG_GROW_REFUSED, NG_GROW_SEEN, NG_GROW_NOT_SEEN };
/* the code's four words for the second tab (struct ng_gametab gwords_at): GTAB is 0 (no tab), 1 (the tab) or 2 (turned
 * off by the loader, for the game's life) */
enum { GW_TAB, GW_CALLS, GW_LAST, GW_TABS, GW_WORDS };
#define GTAB_ON 1u
#define GTAB_TURNED_OFF 2u

static uint8_t buf[NG_GT_BUF], zero[4096], have[4096], mbuf[4096];
static int prune_read(const struct ng_gametab *t);
static void image_launch(const struct ng_gametab *t);
static void image_attach(const struct ng_gametab *t);
static void image_tick(const struct ng_gametab *t);

void ng_gametab_reset(void)
{
    memset(&S, 0, sizeof S);
}

int ng_gametab_added(void)
{
    return S.added;
}

uint32_t ng_gametab_code_at(void)
{
    return S.added ? S.code_at : 0;
}

void ng_gametab_prepare(const struct ng_cfg *cfg, const char *settings_path)
{
    memset(&S, 0, sizeof S);
    S.prepared = 1;
    S.cfg = *cfg;
    snprintf(S.settings, sizeof S.settings, "%s", settings_path ? settings_path : "");
}

static const struct ng_gametab *tab_for(const struct ng_game *game)
{
    for (unsigned i = 0; i < ng_gametab_count; i++)
        if (!strcmp(ng_gametabs[i]->title_id, game->title_id) && !strcmp(ng_gametabs[i]->version, game->version))
            return ng_gametabs[i];
    return NULL;
}

static int32_t *field(struct ng_cfg *cfg, const struct ng_gametab_row *r)
{
    return (int32_t *)((char *)cfg + r->offset);
}

/* a row the loader keeps in step: the image's always, the menu block's once its rows are live */
static int row_live(const struct ng_gametab_row *r)
{
    return !r->space || S.menu == NG_MB_LIVE;
}

/* where a row's value word is in the game */
static uint64_t row_at(const struct ng_gametab_row *r)
{
    return (r->space ? S.menu_at : S.io.base) + r->word;
}

/* the switch's value as the row shows it */
static uint32_t to_row(const struct ng_gametab_row *r, int32_t v)
{
    if (r->values) {
        for (int32_t i = 0; i <= r->max; i++)
            if (r->values[i] == v)
                return (uint32_t)i;
        return 0;
    }
    if (r->bytes == 1)
        return v != 0;
    return (uint32_t)(v < r->min ? r->min : v > r->max ? r->max : v);
}

static int32_t from_row(const struct ng_gametab_row *r, uint32_t w)
{
    if (r->bytes == 1)
        return w != 0;
    if (r->values)
        return r->values[w];
    return (int32_t)w;
}

/* the hook that jumps to the text piece (find_text = 1), or the tab hook */
static const struct ng_gametab_chunk *hook(const struct ng_gametab *t, int find_text)
{
    for (unsigned i = 0; i < t->chunks; i++) {
        const struct ng_gametab_chunk *c = &t->chunk[i];
        int32_t rel;
        if (c->kind != NG_GT_HOOK || c->bytes < 5)
            continue;
        memcpy(&rel, c->now + 1, 4);
        if (find_text ? (int64_t)c->at + 5 + rel == (int64_t)t->code_origin + t->text_hook : c->route == NG_GT_OWN_TAB)
            return c;
    }
    return NULL;
}

const char *ng_gametab_other_mod(const struct ng_game *game, const struct ng_patch_io *io)
{
    const struct ng_gametab *t = tab_for(game);
    uint8_t at[16];
    for (unsigned i = 0; t && i < t->chunks; i++) {
        const struct ng_gametab_chunk *c = &t->chunk[i];
        if (c->kind == NG_GT_HOOK && c->other && c->bytes <= sizeof at && io->rd(io->pid, io->base + c->at, at, c->bytes) == 0 &&
            !memcmp(at, c->other, c->bytes))
            return "VI-Patch's \"Unlock hidden settings\" is in this game: it and NG cannot run together. Set "
                   "\"Unlock hidden settings=0\" in /data/vi-patch/vipatch.txt and start the game again";
    }
    return NULL;
}

/* The layouts (S.route): 0 = FGNG's own tab (and with menu_graphics = 1 the second tab), 1 = a section of the game's
 * Display tab (menu_page = 1). A piece goes in with the rest at the launch unless it belongs to another layout; the
 * game's words for the second tab never do (the Graphics word is written while the game runs, the larger pool's patch
 * on its own), nor does the pause image's hook (on its own, only with pause_image = 1 or 2) */
static int at_launch(const struct ng_gametab_chunk *c, int route)
{
    if (c->route == NG_GT_GRAPHICS || c->route == NG_GT_CAPACITY || c->route == NG_GT_PRUNE || c->route == NG_GT_IMAGE)
        return 0;
    return !(c->route == NG_GT_OWN_TAB && route == 1);
}

static uint32_t page_of(const struct ng_gametab *t, int route)
{
    return route == 1 ? t->page_display : t->page_own;
}

/* every piece for this base, code place and layout, with the rows' values filled in, as patch lines */
static int build(const struct ng_gametab *t, uint64_t base, uint32_t code_at, int route, struct ng_patch_line *line,
                 unsigned *lines)
{
    const int64_t moved = (int64_t)code_at - (int64_t)t->code_origin;
    const uint32_t page = page_of(t, route);
    uint32_t used = 0;
    unsigned n = 0;
    for (unsigned i = 0; i < t->chunks; i++) {
        const struct ng_gametab_chunk *c = &t->chunk[i];
        if (!at_launch(c, route))
            continue;
        if (n >= NG_GT_CHUNKS || used + c->bytes > sizeof buf || c->bytes > sizeof zero)
            return -1;
        uint8_t *b = buf + used;
        memcpy(b, c->now, c->bytes);
        for (unsigned k = 0; k < c->ptr_count; k++) {
            uint64_t v;
            memcpy(&v, b + c->ptrs[k], 8);
            v += base;
            memcpy(b + c->ptrs[k], &v, 8);
        }
        for (unsigned k = 0; k < c->cptr_count; k++) {
            uint64_t v;
            memcpy(&v, b + c->cptrs[k], 8);
            v += base + (uint64_t)moved;
            memcpy(b + c->cptrs[k], &v, 8);
        }
        for (unsigned k = 0; k < c->rel_count; k++) {
            int32_t v;
            memcpy(&v, b + c->rels[k], 4);
            v = (int32_t)(c->kind == NG_GT_CODE ? v - moved : v + moved);
            memcpy(b + c->rels[k], &v, 4);
        }
        if (c->kind == NG_GT_DATA)
            for (unsigned p = 0; p < t->pages; p++)
                if (t->page_at[p] >= c->at && t->page_at[p] + 4 <= c->at + c->bytes)
                    memcpy(b + (t->page_at[p] - c->at), &page, 4);
        if (c->kind == NG_GT_VALUES)
            for (unsigned r = 0; r < t->rows; r++) {
                const struct ng_gametab_row *row = &t->row[r];
                if (row->space)
                    continue; /* the menu block's: written when the block is filled */
                if (row->word < c->at || row->word + 4 > c->at + c->bytes)
                    return -1;
                const uint32_t w = to_row(row, *field(&S.cfg, row));
                memcpy(b + (row->word - c->at), &w, 4);
                S.last[r] = S.prev[r] = w;
            }
        line[n++] = (struct ng_patch_line){ c->kind == NG_GT_CODE ? code_at : c->at, c->bytes, c->was ? c->was : zero, b };
        used += c->bytes;
    }
    *lines = n;
    return 0;
}

/* a new start: what ng_gametab_prepare gave is kept, the rest cleared */
static void begin(const struct ng_patch_io *io)
{
    struct ng_cfg keep = S.cfg;
    const int prepared = S.prepared;
    char settings[sizeof S.settings];
    memcpy(settings, S.settings, sizeof settings);
    memset(&S, 0, sizeof S);
    S.prepared = prepared, S.cfg = keep;
    memcpy(S.settings, settings, sizeof settings);
    if (!S.prepared)
        ng_cfg_defaults(&S.cfg);
    S.ran = 1;
    S.io = *io;
    S.graphics_used = ~0u;
}

/* where the code goes: first the places NG's own two pieces will take at the probe (the same search on the same
 * padding finds them again then: the code keeps its margin from them), then the code. 0 = no room, why says so */
static uint32_t code_place(const struct ng_game *game, const struct ng_gametab *t, const struct ng_patch_io *io,
                           uint32_t stub_bytes, uint32_t apply_bytes, char *why, size_t cap)
{
    const uint32_t pad_bytes = game->pad_hi - game->pad_lo;
    uint8_t *pad = pad_bytes ? malloc(pad_bytes) : NULL;
    if (!pad || io->rd(io->pid, io->base + game->pad_lo, pad, pad_bytes) != 0) {
        free(pad);
        snprintf(why, cap, "the game's code padding cannot be read");
        return 0;
    }
    uint32_t at = 0;
    if (stub_bytes) {
        ng_patch_mark_pad(game, pad, stub_bytes); /* as the probe marks it */
        const uint32_t stub = ng_place(game, pad, stub_bytes);
        if (stub)
            memset(pad + (stub - game->pad_lo), 0xcc, stub_bytes);
        const uint32_t apply = stub && apply_bytes ? ng_place(game, pad, apply_bytes) : stub;
        if (!stub || !apply) {
            snprintf(why, cap, "the game's code padding has no room for NG's own pieces (other mods use it): the rows are "
                               "left out so frame generation keeps its place");
            free(pad);
            return 0;
        }
        memset(pad + (apply - game->pad_lo), 0xcc, apply_bytes);
    }
    at = ng_place(game, pad, t->code_bytes);
    free(pad);
    if (!at)
        snprintf(why, cap, "no room for its %u bytes of code in the game's code padding beside NG's own pieces (other "
                           "mods use it)", t->code_bytes);
    return at;
}

/* The larger row pool for the whole Graphics page (menu_graphics = 1), in the launch stop, on its own: whatever
 * happens to it, FGNG's rows stay. Only while the pool pointer reads 0 (the game has not made its pool yet); the
 * patch's line must hold the game's bytes. Whether the game takes it is read later, from the pool itself */
static void grow_at_launch(const struct ng_gametab *t, const struct ng_patch_io *io)
{
    uint64_t q = 1;
    if (!t->pool_at || io->rd(io->pid, io->base + t->pool_at, &q, 8) != 0) {
        S.grow = NG_GROW_REFUSED;
        snprintf(S.grow_why, sizeof S.grow_why, "the game's pool pointer could not be read");
        return;
    }
    if (q) {
        uint32_t rows = 0;
        S.grow = NG_GROW_LATE;
        S.grow_rows = io->rd(io->pid, q + 0x0C, &rows, 4) == 0 ? rows : 0;
        return;
    }
    struct ng_patch_line line[4];
    unsigned n = 0;
    for (unsigned i = 0; i < t->chunks && n < 4; i++) {
        const struct ng_gametab_chunk *c = &t->chunk[i];
        if (c->route == NG_GT_CAPACITY && c->kind == NG_GT_GAME && c->was)
            line[n++] = (struct ng_patch_line){ c->at, c->bytes, c->was, c->now };
    }
    char why[160];
    const struct ng_patch_def def = { "game_menu_pool", "a larger row pool for the game's Settings pages (the whole "
                                      "Graphics page in the tab FGNG Graphics)", "NG", 0, 1, (uint16_t)n, line };
    const int r = n ? ng_patch_apply_def(io, &def, why, sizeof why) : 3;
    if (r == 3) {
        S.grow = NG_GROW_REFUSED;
        snprintf(S.grow_why, sizeof S.grow_why, "%s", n ? why : "this game's table has no line for it");
        return;
    }
    S.grow = NG_GROW_IN;
}

#define MB_WHY(...) snprintf(S.menu_why, sizeof S.menu_why, __VA_ARGS__)

/* where the launch block is, and where the menu block may not be */
static void menu_places(const struct ng_game *game)
{
    S.launch_at = S.io.base + game->shared_at + NG_LAUNCH_OFFSET;
    S.img_lo = S.io.base, S.img_hi = S.io.base + game->image_end;
    S.blk_lo = S.io.base + game->shared_at, S.blk_hi = S.blk_lo + game->shared_bytes;
}

static int menu_has_rows(const struct ng_gametab *t)
{
    return t->menu_chunks && t->menu_bytes && t->rows > t->rows_base;
}

/* the block is wanted: for its rows, or for the pause image's stage 2 */
static int menu_wanted(const struct ng_gametab *t)
{
    return menu_has_rows(t) || (S.img_mode == 2 && t->image && t->menu_bytes);
}

/* The size of the menu block to ask for: all of it with pause_image = 2, else only the rows' part before the pause
 * image's (whole steps of 128 KiB, the blob's alignment), so a start without stage 2 takes no memory for the image */
static uint64_t menu_size(const struct ng_gametab *t)
{
    if (!t->image || S.img_mode == 2)
        return t->menu_bytes;
    const uint64_t rows = ((uint64_t)t->image->block_texels + 0x1ffffu) & ~(uint64_t)0x1ffffu;
    return rows && rows < t->menu_bytes ? rows : t->menu_bytes;
}

/* The menu block's piece c as this build writes it into a block at S.menu_at: the block's pointers and the game's
 * relocated; with_values: the rows' values from the settings (else their words stay 0) */
static int menu_piece(const struct ng_gametab *t, const struct ng_gametab_chunk *c, uint8_t *b, int with_values)
{
    if (c->bytes > sizeof mbuf || c->at + c->bytes > t->menu_content)
        return -1;
    memcpy(b, c->now, c->bytes);
    for (unsigned k = 0; k < c->ptr_count; k++) {
        uint64_t v;
        memcpy(&v, b + c->ptrs[k], 8);
        v += S.io.base;
        memcpy(b + c->ptrs[k], &v, 8);
    }
    for (unsigned k = 0; k < c->mptr_count; k++) {
        uint64_t v;
        memcpy(&v, b + c->mptrs[k], 8);
        v += S.menu_at;
        memcpy(b + c->mptrs[k], &v, 8);
    }
    for (unsigned r = 0; with_values && r < t->rows; r++) {
        const struct ng_gametab_row *row = &t->row[r];
        if (row->space && row->word >= c->at && row->word + 4 <= c->at + c->bytes) {
            const uint32_t w = to_row(row, *field(&S.cfg, row));
            memcpy(b + (row->word - c->at), &w, 4);
        }
    }
    return 0;
}

/* In the launch stop, the game held, after FGNG's pieces went in: the launch block (written just before) asks the
 * blob for the menu block, only when NG takes its own blocks at this start and the rows have FGNG's own tab */
static void menu_launch(const struct ng_game *game, const struct ng_gametab *t)
{
    menu_places(game);
    if (!menu_wanted(t))
        return;
    S.menu = NG_MB_REFUSED;
    if (S.route) {
        MB_WHY("refused: menu_page=1 puts the rows on the game's Display tab; the block's rows go only into FGNG's own tab");
        return;
    }
    struct ng_launch l;
    memset(&l, 0, sizeof l);
    if (S.io.rd(S.io.pid, S.launch_at, &l, sizeof l) != 0 || l.magic != NG_LAUNCH_MAGIC) {
        MB_WHY("refused: NG's launch block could not be read");
        return;
    }
    if (!l.blocks_want) {
        MB_WHY("refused: NG takes no memory at this start (the game's memory budget was not lowered: status.txt "
               "launch_budget=)");
        return;
    }
    if (l.menu_bytes || l.menu_taken) {
        MB_WHY("refused: the launch block already asks for a menu block");
        return;
    }
    const uint64_t want = menu_size(t), at = S.launch_at + offsetof(struct ng_launch, menu_bytes);
    uint64_t back = 0;
    if (S.io.wr(S.io.pid, at, &want, 8) != 0 || S.io.rd(S.io.pid, at, &back, 8) != 0 || back != want) {
        const uint64_t none = 0;
        S.io.wr(S.io.pid, at, &none, 8);
        MB_WHY("refused: the launch block's word that asks for it could not be written");
        return;
    }
    S.menu = NG_MB_ASKED;
    S.menu_want = want;
    MB_WHY("waiting: asked for at the launch; the launch blob takes it at the game's first register call");
}

/* pause_image and pause_image_step as read at the game's start; until the hook is in, the line says why it is not */
static void image_begin(const char *why)
{
    S.img_mode = NG_SW(&S.cfg, pause_image);
    S.img_step = NG_SW(&S.cfg, pause_image_step);
    S.img = S.img_mode ? NG_IM_NOT_IN : NG_IM_OFF;
    IM_WHY("%s", why);
}

void ng_gametab_launch(const struct ng_game *game, const struct ng_patch_io *io, uint32_t stub_bytes, uint32_t apply_bytes)
{
    begin(io);
    image_begin("its piece is in FGNG's code, which is not in the game (game_menu= says why)");
#define NO(...) \
    do { \
        snprintf(S.why, sizeof S.why, __VA_ARGS__); \
        return; \
    } while (0)
    const struct ng_gametab *t = tab_for(game);
    if (!t)
        NO("NG has no rows for %s %s", game->title_id, game->version);
    S.tab = t;
    if (!NG_SW(&S.cfg, game_menu))
        NO("setting game_menu = 0");
    S.route = NG_SW(&S.cfg, menu_page) != 0;
    if (t->rows > NG_GT_ROWS || t->chunks > NG_GT_CHUNKS)
        NO("the table is larger than the loader takes");
    const char *other = ng_gametab_other_mod(game, io);
    if (other)
        NO("%s", other);
    char why[200];
    const uint32_t at = code_place(game, t, io, stub_bytes, apply_bytes, why, sizeof why);
    if (!at)
        NO("%s", why);

    static struct ng_patch_line line[NG_GT_CHUNKS];
    unsigned lines = 0;
    if (build(t, io->base, at, S.route, line, &lines) != 0)
        NO("the table does not fit the loader");
    const struct ng_patch_def def = { "game_menu", "FGNG's rows in the game's Settings menu",
                                      "NG; how the game takes rows and adds a tab: VI-Patch (ZiZc3)", 0, 1, (uint16_t)lines, line };
    const int r = ng_patch_apply_def(io, &def, why, sizeof why);
    if (r == 3)
        NO("%s", why);
    S.added = 1;
    S.code_at = at;
    snprintf(S.why, sizeof S.why, "%s", r == 2 ? "already in this game" : "put in");
    menu_launch(game, t);
    if (NG_SW(&S.cfg, menu_graphics)) {
        S.graphics = S.route ? NG_GR_REFUSED : NG_GR_WAIT;
        snprintf(S.graphics_why, sizeof S.graphics_why, "%s",
                 S.route ? "refused: menu_page=1 puts FGNG's rows on the Display tab with no tab hook, and it wins over "
                           "menu_graphics=1"
                         : "waiting: the game's row pool was not read yet");
        if (!S.route)
            grow_at_launch(t, io);
    }
    image_launch(t);
#undef NO
}

/* A later run of the loader: the menu block's rows are taken over only when the code's word MENU is the block the
 * launch block names and the block holds what this build would write there (the rows' values left out). It never
 * fills a block and never writes MENU */
static void menu_attach(const struct ng_game *game, const struct ng_gametab *t, int route)
{
    menu_places(game);
    if (!menu_has_rows(t))
        return;
    uint64_t word = 0;
    struct ng_launch l;
    memset(&l, 0, sizeof l);
    S.menu = NG_MB_REFUSED;
    if (S.io.rd(S.io.pid, S.io.base + t->menu_word_at, &word, 8) != 0 || S.io.rd(S.io.pid, S.launch_at, &l, sizeof l) != 0 ||
        l.magic != NG_LAUNCH_MAGIC) {
        MB_WHY("refused: the code's word MENU or the launch block could not be read");
        return;
    }
    if (!word) {
        MB_WHY("refused: an earlier run of the loader %s; its rows stay out until the game starts again (a later run never "
               "fills a block)", l.menu_at ? "took the block but did not publish its rows" : "took no menu block");
        return;
    }
    if (route || word != l.menu_at) {
        MB_WHY("refused: the code's word MENU (%#llx) is not the launch block's menu block (%#llx): the rows in it are "
               "left as they are and not kept in step", (unsigned long long)word, (unsigned long long)l.menu_at);
        return;
    }
    S.menu_at = word;
    S.menu_want = l.menu_bytes;
    for (unsigned i = 0; i < t->menu_chunks; i++) {
        const struct ng_gametab_chunk *c = &t->menu_chunk[i];
        if (menu_piece(t, c, mbuf, 0) != 0 || S.io.rd(S.io.pid, S.menu_at + c->at, have, c->bytes) != 0)
            goto differs;
        for (unsigned r = 0; r < t->rows; r++) { /* the values are the player's */
            const struct ng_gametab_row *row = &t->row[r];
            if (row->space && row->word >= c->at && row->word + 4 <= c->at + c->bytes)
                memcpy(mbuf + (row->word - c->at), have + (row->word - c->at), 4);
        }
        if (memcmp(mbuf, have, c->bytes))
            goto differs;
    }
    for (unsigned r = 0; r < t->rows; r++)
        if (t->row[r].space) {
            S.last[r] = 0;
            if (S.io.rd(S.io.pid, S.menu_at + t->row[r].word, &S.last[r], t->row[r].bytes) != 0)
                goto differs;
            S.prev[r] = S.last[r];
        }
    S.io.rd(S.io.pid, S.io.base + t->mcalls_at, &S.mcalls, 4);
    S.menu = NG_MB_LIVE;
    MB_WHY("live at %#llx: taken over from an earlier run of the loader", (unsigned long long)S.menu_at);
    return;
differs:
    S.menu_at = 0;
    MB_WHY("refused: the block at %#llx does not hold what this build writes there: its rows are left as they are and "
           "not kept in step", (unsigned long long)word);
}

void ng_gametab_attach(const struct ng_game *game, const struct ng_patch_io *io)
{
    begin(io);
    image_begin("the game was already running when the loader came: the hook is written only at a game start");
    const struct ng_gametab *t = tab_for(game);
    /* nothing is written into a running game: only rows an earlier run of the loader put in are taken over */
    snprintf(S.why, sizeof S.why, "the game was already running when the loader came");
    const struct ng_gametab_chunk *text = t ? hook(t, 1) : NULL, *tab = t ? hook(t, 0) : NULL;
    uint8_t site[16];
    if (!text || !tab || text->bytes > sizeof site || tab->bytes > sizeof site || t->rows > NG_GT_ROWS ||
        t->chunks > NG_GT_CHUNKS || io->rd(io->pid, io->base + text->at, site, text->bytes) != 0)
        return;
    /* the code is where the text site jumps; the layout is the one whose tab site the game holds */
    int32_t rel;
    memcpy(&rel, site + 1, 4);
    const uint32_t at = (uint32_t)((int64_t)text->at + 5 + rel - t->text_hook);
    if (site[0] != text->now[0] || at < game->pad_lo || at + t->code_bytes > game->pad_hi)
        return;
    if (io->rd(io->pid, io->base + tab->at, site, tab->bytes) != 0)
        return;
    const int route = !memcmp(site, tab->was, tab->bytes);
    static struct ng_patch_line line[NG_GT_CHUNKS];
    unsigned lines = 0;
    if (build(t, io->base, at, route, line, &lines) != 0)
        return;
    for (unsigned i = 0, k = 0; i < t->chunks; i++) {
        const struct ng_gametab_chunk *c = &t->chunk[i];
        if (!at_launch(c, route))
            continue;
        const struct ng_patch_line *l = &line[k++];
        if (c->kind == NG_GT_VALUES || (t->calls_at >= c->at && t->calls_at < c->at + c->bytes) ||
            (t->gwords_at >= c->at && t->gwords_at < c->at + c->bytes) ||
            (t->image && t->image->words_at >= c->at && t->image->words_at < c->at + c->bytes))
            continue; /* the values are the player's, the counters, the context, the second tab's and the pause image's
                       * words the code's */
        if (l->bytes > sizeof have || io->rd(io->pid, io->base + l->at, have, l->bytes) != 0)
            return;
        memcpy(mbuf, l->now, l->bytes);
        for (uint32_t k = 0; t->menu_word_at && k < 16; k++) /* MENU and MCALLS: the loader's and the code's */
            if (t->menu_word_at + k >= l->at && t->menu_word_at + k < l->at + l->bytes)
                mbuf[t->menu_word_at + k - l->at] = have[t->menu_word_at + k - l->at];
        if (memcmp(have, mbuf, l->bytes))
            return;
    }
    for (unsigned r = 0; r < t->rows; r++)
        if (!t->row[r].space && io->rd(io->pid, io->base + t->row[r].word, &S.last[r], t->row[r].bytes) != 0)
            return;
    memcpy(S.prev, S.last, sizeof S.prev);
    io->rd(io->pid, io->base + t->calls_at, &S.calls, 4);
    S.calls_seen = S.calls;
    S.tab = t;
    S.route = route;
    S.code_at = at;
    S.added = 1;
    snprintf(S.why, sizeof S.why, "put in by an earlier run of the loader");
    menu_attach(game, t, route);
    /* the second tab as an earlier run left it: its word GTAB, and the game's words */
    uint32_t w[GW_WORDS] = { 0 };
    S.graphics_used = ~0u;
    if (route == 0 && io->rd(io->pid, io->base + t->gwords_at, w, sizeof w) == 0) {
        S.gcalls = w[GW_CALLS], S.gtabs = w[GW_TABS];
        if (w[GW_TAB] == GTAB_ON) {
            S.graphics = NG_GR_ON;
            S.graphics_whole = 1;
            for (unsigned i = 0; i < t->chunks; i++) {
                const struct ng_gametab_chunk *c = &t->chunk[i];
                if (c->route == NG_GT_GRAPHICS && (c->bytes > sizeof have || io->rd(io->pid, io->base + c->at, have, c->bytes) != 0 ||
                                                    !memcmp(have, c->now, c->bytes)))
                    S.graphics_whole = 0;
            }
            S.graphics_all = prune_read(t);
            snprintf(S.graphics_why, sizeof S.graphics_why, "on: an earlier run of the loader turned the tab \"%s\" on (%s, %s)",
                     t->graphics_tab_title, S.graphics_whole ? "the whole Graphics page" : "without the game's first Graphics structure",
                     S.graphics_all == 0 ? "only the rows of use on a PS5" : S.graphics_all == 1 ? "every row" : "some rows hidden");
        } else if (w[GW_TAB] == GTAB_TURNED_OFF) {
            S.graphics = NG_GR_TURNED_OFF;
            snprintf(S.graphics_why, sizeof S.graphics_why, "turned off by an earlier run of the loader (a build of the "
                     "Graphics page took more rows than counted): it stays off until the game starts again");
        } else if (NG_SW(&S.cfg, menu_graphics)) {
            S.graphics = NG_GR_WAIT;
            snprintf(S.graphics_why, sizeof S.graphics_why, "waiting: the game's row pool was not read yet");
        }
    }
    for (unsigned i = 0; i < t->chunks; i++) { /* the larger pool: only the launch puts it in */
        const struct ng_gametab_chunk *c = &t->chunk[i];
        if (c->route == NG_GT_CAPACITY && c->bytes <= sizeof have && io->rd(io->pid, io->base + c->at, have, c->bytes) == 0)
            S.grow = !memcmp(have, c->now, c->bytes) ? NG_GROW_SEEN : S.graphics != NG_GR_OFF ? NG_GROW_NOT_SEEN : S.grow;
    }
    image_attach(t);
}

/* a changed row counts only when two ticks in a row read it: a tick that cannot be taken breaks the run */
static void forget_pending(void)
{
    memset(S.pending_set, 0, sizeof S.pending_set);
}

/* FGNG's text hook still jumps to FGNG's code: the game answers as a live one. The site is zeroed before its read,
 * so an empty copy from a game whose memory is going never passes */
static int hook_answers(const struct ng_gametab *t)
{
    const struct ng_gametab_chunk *text = hook(t, 1);
    uint8_t site[16] = { 0 };
    int32_t rel;
    if (!text || text->bytes > sizeof site || text->bytes < 5 || S.io.rd(S.io.pid, S.io.base + text->at, site, text->bytes) != 0)
        return 0;
    memcpy(&rel, site + 1, 4);
    return site[0] == text->now[0] && (uint32_t)((int64_t)text->at + 5 + rel - t->text_hook) == S.code_at;
}

/* the rows show the settings; nothing is read from them as the player's. A game whose memory is going answers a read
 * with an empty copy, and the zeros left in the buffer would differ from most settings: nothing is written unless
 * FGNG's hook answers on a read before the rows' reads and on one after them. Returns how many rows differed, or -1
 * when the game did not answer so and nothing was written */
static int push_rows(const struct ng_gametab *t, const struct ng_cfg *cfg)
{
    uint32_t now[NG_GT_ROWS];
    memset(now, 0, sizeof now);
    if (!hook_answers(t))
        return -1;
    for (unsigned r = 0; r < t->rows; r++)
        if (row_live(&t->row[r]) && S.io.rd(S.io.pid, row_at(&t->row[r]), &now[r], t->row[r].bytes) != 0)
            return -1;
    if (!hook_answers(t))
        return -1;
    int differed = 0;
    for (unsigned r = 0; r < t->rows; r++) {
        const struct ng_gametab_row *row = &t->row[r];
        if (!row_live(row))
            continue;
        const uint32_t want = to_row(row, *field((struct ng_cfg *)cfg, row));
        if (now[r] != want) {
            differed++;
            S.io.wr(S.io.pid, row_at(row), &want, row->bytes);
        }
        S.last[r] = S.prev[r] = want;
    }
    return differed;
}

static void pool_look(const struct ng_gametab *t);

/* the blob took the block: its address checked, all zero, its content written and read back; MENU stays 0 */
static void menu_fill(const struct ng_gametab *t)
{
    struct ng_launch l;
    memset(&l, 0, sizeof l);
    if (S.io.rd(S.io.pid, S.launch_at, &l, sizeof l) != 0 || l.magic != NG_LAUNCH_MAGIC)
        return; /* not answered as a live game: a later look */
    if (!l.menu_taken)
        return;
    S.menu_rc = l.menu_rc;
    if (l.menu_rc != 0 || !l.menu_at) {
        S.menu = NG_MB_REFUSED;
        if (l.menu_rc == 1)
            MB_WHY("refused: not asked for by the launch blob, NG's own memory was not taken at this start");
        else
            MB_WHY("refused: the system did not give it (answer %#x)", (unsigned)l.menu_rc);
        return;
    }
    if (!ng_access_region_ok(l.menu_at, l.menu_bytes, S.menu_want, 0x20000, S.img_lo, S.img_hi, S.blk_lo, S.blk_hi) ||
        t->menu_content > S.menu_want) {
        S.menu = NG_MB_REFUSED;
        MB_WHY("refused: the launch block names a block at %#llx of %#llx bytes, which is not one NG asked for",
               (unsigned long long)l.menu_at, (unsigned long long)l.menu_bytes);
        return;
    }
    if (!hook_answers(t))
        return;
    S.menu_at = l.menu_at;
    if (!menu_has_rows(t)) { /* asked for the pause image alone: its part is checked when the image is built */
        S.img_block = S.menu_at;
        S.menu = NG_MB_NONE;
        S.menu_why[0] = 0;
        return;
    }
    for (unsigned i = 0; i < t->menu_chunks; i++) { /* a fresh block: all zero (a buffer an empty copy leaves is not) */
        const struct ng_gametab_chunk *c = &t->menu_chunk[i];
        memset(have, 0xa5, sizeof have);
        if (c->bytes > sizeof have || S.io.rd(S.io.pid, S.menu_at + c->at, have, c->bytes) != 0 || memcmp(have, zero, c->bytes)) {
            S.menu = NG_MB_REFUSED;
            MB_WHY("refused: the block at %#llx is not all zero at +%#x: nothing written into it",
                   (unsigned long long)S.menu_at, c->at);
            return;
        }
    }
    for (unsigned i = 0; i < t->menu_chunks; i++) {
        const struct ng_gametab_chunk *c = &t->menu_chunk[i];
        memset(have, 0xa5, sizeof have);
        if (menu_piece(t, c, mbuf, 1) != 0 || S.io.wr(S.io.pid, S.menu_at + c->at, mbuf, c->bytes) != 0 ||
            S.io.rd(S.io.pid, S.menu_at + c->at, have, c->bytes) != 0 || memcmp(have, mbuf, c->bytes)) {
            S.menu = NG_MB_REFUSED;
            MB_WHY("refused: the block at %#llx could not be written at +%#x (or did not read back): MENU stays 0",
                   (unsigned long long)S.menu_at, c->at);
            return;
        }
    }
    for (unsigned r = 0; r < t->rows; r++)
        if (t->row[r].space)
            S.last[r] = S.prev[r] = to_row(&t->row[r], *field(&S.cfg, &t->row[r]));
    S.menu = NG_MB_FILLED;
    S.img_block = S.menu_at; /* the pause image's part (after the rows' content) is checked when the image is built */
    MB_WHY("filled at %#llx and read back; waiting for the game's row pool", (unsigned long long)S.menu_at);
}

/* filled: MENU written last, with the Settings menu closed and the pool large enough for every row and header */
static void menu_publish(const struct ng_gametab *t)
{
    pool_look(t);
    if (S.pool_state != 2) {
        MB_WHY("filled at %#llx; waiting: the game's row pool is %s", (unsigned long long)S.menu_at,
               S.pool_state ? "not as NG reads it" : "not made yet");
        return;
    }
    const uint32_t need = t->rows + t->sections + t->graphics_margin;
    if (S.pool_rows < need) {
        S.menu = NG_MB_REFUSED;
        MB_WHY("refused: the game's row pool holds %u rows; with the block's rows FGNG's page needs %u (%u rows, %u section "
               "headers, %u kept free)", S.pool_rows, need, t->rows, t->sections, t->graphics_margin);
        return;
    }
    if (S.pool_used) {
        MB_WHY("filled at %#llx; waiting for the Settings menu to close (%u rows of the game's row pool in use)",
               (unsigned long long)S.menu_at, S.pool_used);
        return;
    }
    if (!hook_answers(t))
        return;
    const uint64_t v = S.menu_at;
    uint64_t back = 0;
    if (S.io.wr(S.io.pid, S.io.base + t->menu_word_at, &v, 8) != 0 ||
        S.io.rd(S.io.pid, S.io.base + t->menu_word_at, &back, 8) != 0 || back != v) {
        const uint64_t none = 0;
        S.io.wr(S.io.pid, S.io.base + t->menu_word_at, &none, 8);
        S.menu = NG_MB_REFUSED;
        MB_WHY("refused: the code's word MENU could not be written");
        return;
    }
    S.menu = NG_MB_LIVE;
    MB_WHY("live at %#llx: its rows show from the next opening of the Settings menu", (unsigned long long)S.menu_at);
}

/* the menu block, one step a poll: after the launch only (a later run takes it over or leaves it, menu_attach) */
static void menu_step(const struct ng_gametab *t)
{
    if (S.menu == NG_MB_ASKED)
        menu_fill(t);
    if (S.menu == NG_MB_FILLED)
        menu_publish(t);
}

static int write_settings(const struct ng_cfg *cfg, const uint8_t *changed);

/* The page built again before a changed row's second read. A row whose word still holds the value the tick before
 * read is that second read (the build left the player's value in it): taken into S.cfg and settings.txt, as the tick
 * takes it. Read as push_rows reads, between two answers of FGNG's hook. Returns the rows taken */
static unsigned take_pending(const struct ng_gametab *t)
{
    uint32_t now[NG_GT_ROWS];
    uint8_t changed[NG_GT_ROWS] = { 0 };
    unsigned waiting = 0, taken = 0;
    for (unsigned r = 0; r < t->rows; r++)
        waiting += S.pending_set[r];
    if (!S.calls_seen || !waiting || !hook_answers(t))
        return 0;
    for (unsigned r = 0; r < t->rows; r++) {
        now[r] = 0;
        if (S.pending_set[r] && S.io.rd(S.io.pid, S.io.base + t->row[r].word, &now[r], t->row[r].bytes) != 0)
            return 0;
    }
    if (!hook_answers(t))
        return 0;
    for (unsigned r = 0; r < t->rows; r++) {
        const struct ng_gametab_row *row = &t->row[r];
        if (!S.pending_set[r] || now[r] != S.pending[r] || now[r] < (uint32_t)row->min || now[r] > (uint32_t)row->max)
            continue;
        S.pending_set[r] = 0;
        const int32_t v = from_row(row, now[r]);
        if (*field(&S.cfg, row) != v) {
            *field(&S.cfg, row) = v;
            changed[r] = 1;
            taken++;
            S.from_menu++;
        }
    }
    if (taken && write_settings(&S.cfg, changed) != 0)
        S.file_failed++;
    return taken;
}

enum ng_gametab_poll_result ng_gametab_poll(void)
{
    const struct ng_gametab *t = S.tab;
    if (!S.added || !t)
        return NG_GT_POLL_OFF;
    uint32_t calls = 0;
    if (S.io.rd(S.io.pid, S.io.base + t->calls_at, &calls, 4) != 0) {
        forget_pending();
        return NG_GT_POLL_REFUSED; /* the game is going */
    }
    /* The counter only grows while the game runs. 0 after a build, or less than before, means the page's memory went
     * (a closing game): nothing is written into it, and the last count stays for status.txt. */
    if (calls < S.calls_seen) {
        S.closing++;
        forget_pending();
        return NG_GT_POLL_REFUSED;
    }
    S.calls = calls;
    menu_step(t); /* the game answers as a live one */
    S.io.rd(S.io.pid, S.io.base + t->tabs_at, &S.tabs, 4);
    if (S.menu == NG_MB_LIVE)
        S.io.rd(S.io.pid, S.io.base + t->mcalls_at, &S.mcalls, 4);
    if (calls == S.calls_seen && calls != 0)
        return NG_GT_POLL_BUILT; /* built, and not again since the last look */
    /* not built yet, or built again since the last look: the rows get the settings, with a change the build left in
     * its row taken first */
    S.took += take_pending(t);
    if (push_rows(t, &S.cfg) < 0) {
        S.closing++;
        forget_pending();
        return NG_GT_POLL_REFUSED;
    }
    /* built again before a changed row's second read, and the build changed the row: the settings went back in and
     * that change is lost (the page's build wins); status.txt counts it */
    for (unsigned r = 0; r < t->rows; r++)
        S.lost += S.pending_set[r];
    forget_pending();
    S.calls_seen = calls; /* not built yet: stays 0 */
    return NG_GT_POLL_SETTINGS;
}

/* settings.txt with the lines of the changed switches replaced (or added); every other line stays */
static int write_settings(const struct ng_cfg *cfg, const uint8_t *changed)
{
    static char in[8192], out[8192 + 1024];
    const struct ng_gametab *t = S.tab;
    if (!S.settings[0])
        return -1;
    int fd = open(S.settings, O_RDONLY);
    ssize_t n = fd >= 0 ? read(fd, in, sizeof in - 1) : 0;
    if (fd >= 0)
        close(fd);
    if (n < 0 || n >= (ssize_t)sizeof in - 1)
        return -1;
    in[n] = 0;
    uint8_t done[NG_GT_ROWS] = { 0 };
    size_t o = 0;
    /* by length, as the settings are parsed (common/ng_switch.c): a NUL byte in the file stops nothing, and every line
     * that does not change is copied as it is */
    for (char *p = in; p < in + n;) {
        char *end = memchr(p, '\n', (size_t)(in + n - p));
        const size_t len = end ? (size_t)(end - p) + 1 : (size_t)(in + n - p);
        const char *q = p;
        while (q < p + len && (*q == ' ' || *q == '\t'))
            q++;
        int hit = -1;
        for (unsigned r = 0; r < t->rows && hit < 0; r++) {
            const size_t k = strlen(t->row[r].name);
            if (changed[r] && (size_t)(p + len - q) > k && !memcmp(q, t->row[r].name, k) &&
                (q[k] == '=' || q[k] == ' ' || q[k] == '\t'))
                hit = (int)r;
        }
        if (hit >= 0) {
            const int w = snprintf(out + o, sizeof out - o, "%s=%d\n", t->row[hit].name,
                                   (int)*field((struct ng_cfg *)cfg, &t->row[hit]));
            if (w < 0 || (size_t)w >= sizeof out - o)
                return -1;
            o += (size_t)w;
            done[hit] = 1;
        } else {
            if (len + 1 >= sizeof out - o)
                return -1;
            memcpy(out + o, p, len);
            o += len;
            if (!end)
                out[o++] = '\n';
        }
        p += len;
    }
    for (unsigned r = 0; r < t->rows; r++)
        if (changed[r] && !done[r]) {
            const int w = snprintf(out + o, sizeof out - o, "%s=%d\n", t->row[r].name, (int)*field((struct ng_cfg *)cfg, &t->row[r]));
            if (w < 0 || (size_t)w >= sizeof out - o)
                return -1;
            o += (size_t)w;
        }
    char tmp[sizeof S.settings + 8];
    snprintf(tmp, sizeof tmp, "%s.tmp", S.settings);
    fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
        return -1;
    const ssize_t put = write(fd, out, o);
    close(fd);
    if (put != (ssize_t)o || rename(tmp, S.settings) != 0) {
        unlink(tmp);
        return -1;
    }
    return 0;
}

/* The game's row pool, read only: how many rows it holds and how many are in use. An empty copy from a game whose
 * memory is going reads as no pool, or as one that is not as NG reads it */
static void pool_look(const struct ng_gametab *t)
{
    uint64_t q = 0;
    uint8_t h[0x30];
    memset(h, 0, sizeof h);
    if (!t->pool_at || S.io.rd(S.io.pid, S.io.base + t->pool_at, &q, 8) != 0 || !q || S.io.rd(S.io.pid, q, h, sizeof h) != 0) {
        S.pool_state = 0;
        return;
    }
    uint32_t size, rows, used, mark;
    memcpy(&size, h + 0x08, 4);
    memcpy(&rows, h + 0x0C, 4);
    memcpy(&used, h + 0x10, 4);
    memcpy(&mark, h + 0x28, 4);
    S.pool_size_seen = size, S.pool_mark_seen = mark;
    if (size != t->pool_row_bytes || mark != t->pool_mark || used > rows) {
        S.pool_state = 1;
        return;
    }
    S.pool_state = 2;
    S.pool_rows = rows, S.pool_used = used;
    if (used > S.pool_used_max)
        S.pool_used_max = used;
}

#define GR_WHY(...) snprintf(S.graphics_why, sizeof S.graphics_why, __VA_ARGS__)

/* the code's words for the second tab; a zeroed buffer, so an empty copy reads as all 0 */
static int gwords_read(const struct ng_gametab *t, uint32_t w[GW_WORDS])
{
    memset(w, 0, GW_WORDS * sizeof w[0]);
    return S.io.rd(S.io.pid, S.io.base + t->gwords_at, w, GW_WORDS * sizeof w[0]);
}

/* GTAB to `v`: the tab piece reads it each time the game builds its tab list (the Settings menu opens) */
static int gtab_set(const struct ng_gametab *t, uint32_t v)
{
    uint32_t back = ~v;
    return S.io.wr(S.io.pid, S.io.base + t->gwords_at + 4 * GW_TAB, &v, 4) == 0 &&
                   S.io.rd(S.io.pid, S.io.base + t->gwords_at + 4 * GW_TAB, &back, 4) == 0 && back == v
               ? 0
               : -1;
}

/* A game word of the second tab as the game ships it (ng = 0) or as NG writes it (ng = 1), with the game's base added
 * to its pointers: the game's own (wptrs) or the ones into NG's data (ptrs). c->bytes is at most 16 (checked first) */
static void game_word(const struct ng_gametab_chunk *c, int ng, uint8_t *out)
{
    const uint16_t *at = ng ? c->ptrs : c->wptrs;
    const unsigned n = ng ? c->ptr_count : c->wptr_count;
    memcpy(out, ng ? c->now : c->was, c->bytes);
    for (unsigned k = 0; k < n; k++) {
        uint64_t v;
        if (at[k] + 8u > c->bytes)
            continue;
        memcpy(&v, out + at[k], 8);
        v += S.io.base;
        memcpy(out + at[k], &v, 8);
    }
}

/* the second tab's words written while the game runs: the first Graphics structure's, and the rows hidden or bounded */
static int second_tab_word(const struct ng_gametab_chunk *c)
{
    return c->route == NG_GT_GRAPHICS || c->route == NG_GT_PRUNE;
}

/* Every game word of `route` to NG's bytes (ng = 1) or the game's (ng = 0), each read back. Returns 0, or -1 at the
 * first that could not be written (its place in *bad) */
static int words_set(const struct ng_gametab *t, int route, int ng, uint32_t *bad)
{
    uint8_t want[16], now[16];
    for (unsigned i = 0; i < t->chunks; i++) {
        const struct ng_gametab_chunk *c = &t->chunk[i];
        if (c->route != route || c->kind != NG_GT_GAME || !c->was || c->bytes > sizeof want)
            continue;
        game_word(c, ng, want);
        memset(now, 0, sizeof now);
        if (S.io.rd(S.io.pid, S.io.base + c->at, now, c->bytes) == 0 && !memcmp(now, want, c->bytes))
            continue; /* already so */
        memset(now, 0, sizeof now);
        if (S.io.wr(S.io.pid, S.io.base + c->at, want, c->bytes) != 0 ||
            S.io.rd(S.io.pid, S.io.base + c->at, now, c->bytes) != 0 || memcmp(now, want, c->bytes)) {
            *bad = c->at;
            return -1;
        }
    }
    return 0;
}

/* The PRUNE words for menu_graphics_all = `all`: 1 the game's bytes (every row), 0 NG's (only the rows of use on a
 * PS5, with their ranges). Only while no Graphics page is alive (the Settings menu closed). A write that fails puts
 * the game's bytes back: the page is then as the game ships it. Returns 0, or -1 (the word's place in *bad) */
static int prune_set(const struct ng_gametab *t, int all, uint32_t *bad)
{
    if (words_set(t, NG_GT_PRUNE, !all, bad) == 0) {
        S.graphics_all = all;
        return 0;
    }
    uint32_t again = 0;
    S.graphics_all = words_set(t, NG_GT_PRUNE, 0, &again) == 0 ? 1 : -1;
    return -1;
}

/* the PRUNE words as the game holds them: 0 all NG's, 1 all the game's, -1 neither or not read */
static int prune_read(const struct ng_gametab *t)
{
    uint8_t now[16], want[16];
    int ng = 1, game = 1;
    for (unsigned i = 0; i < t->chunks; i++) {
        const struct ng_gametab_chunk *c = &t->chunk[i];
        if (c->route != NG_GT_PRUNE)
            continue;
        memset(now, 0, sizeof now);
        if (c->kind != NG_GT_GAME || !c->was || c->bytes > sizeof now || S.io.rd(S.io.pid, S.io.base + c->at, now, c->bytes) != 0)
            return -1;
        game_word(c, 1, want);
        ng &= !memcmp(now, want, c->bytes);
        game_word(c, 0, want);
        game &= !memcmp(now, want, c->bytes);
    }
    return ng ? 0 : game ? 1 : -1;
}

/* the Settings menu is closed and the pool has room. The rows of no use on a PS5 leave the page first and some rows
 * get their range (the PRUNE words; every row with menu_graphics_all = 1). Without room for the whole page the game's
 * first Graphics structure leaves the page too (with room, it is put back if an earlier run of the loader had taken it
 * off: no Graphics page is alive while GTAB is not 1 and the menu is closed). Then GTAB = 1. Every game word is read
 * first and must hold the game's bytes or NG's; a game that stops answering in between leaves everything for a later
 * tick */
static void graphics_on(const struct ng_gametab *t, int whole)
{
    uint8_t now[16], was[16], ng[16];
    int any = 0;
    const struct ng_gametab_chunk *odd = NULL;
    for (unsigned i = 0; i < t->chunks; i++) {
        const struct ng_gametab_chunk *c = &t->chunk[i];
        if (!second_tab_word(c))
            continue;
        memset(now, 0, sizeof now);
        if (c->kind != NG_GT_GAME || !c->was || c->bytes > sizeof now || S.io.rd(S.io.pid, S.io.base + c->at, now, c->bytes) != 0)
            return;
        game_word(c, 0, was);
        game_word(c, 1, ng);
        if (!odd && memcmp(now, was, c->bytes) && memcmp(now, ng, c->bytes))
            odd = c;
        any |= c->route == NG_GT_GRAPHICS;
    }
    if (!hook_answers(t))
        return; /* the reads may be an empty copy */
    if (!any || odd) {
        S.graphics = NG_GR_REFUSED;
        if (!any)
            GR_WHY("refused: this game's table has no word for the game's first Graphics structure");
        else if (odd->route == NG_GT_GRAPHICS)
            GR_WHY("refused: the game's word that takes its first Graphics structure off the page holds neither the game's "
                   "bytes nor NG's (another mod?)");
        else
            GR_WHY("refused: the game's word at %#x that hides a Graphics row or gives it its range holds neither the "
                   "game's bytes nor NG's (another mod?)", odd->at);
        return;
    }
    const int all = NG_SW(&S.cfg, menu_graphics_all) != 0;
    uint32_t bad = 0;
    if (prune_set(t, all, &bad) != 0) {
        S.graphics = NG_GR_REFUSED;
        GR_WHY("refused: the game's word at %#x that hides a Graphics row or gives it its range could not be written "
               "(the game's bytes %s)", bad, S.graphics_all == 1 ? "were put back" : "could not all be put back");
        return;
    }
    for (unsigned i = 0; i < t->chunks; i++) {
        const struct ng_gametab_chunk *c = &t->chunk[i];
        if (c->route != NG_GT_GRAPHICS)
            continue;
        const uint8_t *want = whole ? c->was : c->now;
        memset(now, 0, sizeof now);
        if (S.io.rd(S.io.pid, S.io.base + c->at, now, c->bytes) == 0 && !memcmp(now, want, c->bytes))
            continue; /* already so */
        memset(now, 0, sizeof now);
        if (S.io.wr(S.io.pid, S.io.base + c->at, want, c->bytes) != 0 ||
            S.io.rd(S.io.pid, S.io.base + c->at, now, c->bytes) != 0 || memcmp(now, want, c->bytes)) {
            S.io.wr(S.io.pid, S.io.base + c->at, c->now, c->bytes); /* off the page: that can only leave rows out */
            S.graphics = NG_GR_REFUSED;
            GR_WHY("refused: the game's word at %#x could not be written", c->at);
            return;
        }
    }
    if (gtab_set(t, GTAB_ON) != 0) {
        gtab_set(t, 0);
        S.graphics = NG_GR_REFUSED;
        GR_WHY("refused: the code's word that adds the tab could not be written");
        return;
    }
    S.graphics = NG_GR_ON;
    S.graphics_whole = whole;
    S.graphics_used = ~0u;
    const char *rows = all ? "every row (menu_graphics_all=1)" : "only the rows of use on a PS5";
    if (whole)
        GR_WHY("on: the tab \"%s\" shows the whole Graphics page, %s, from the next opening of the Settings menu (the "
               "game's row pool holds %u rows; the page takes %u at most)", t->graphics_tab_title, rows, S.pool_rows,
               t->graphics_rows_full);
    else
        GR_WHY("on: the tab \"%s\" shows the Graphics page without the game's first Graphics structure, %s, from the "
               "next opening of the Settings menu (the game's row pool holds %u rows, the whole page needs %u; without "
               "it the page takes %u at most)", t->graphics_tab_title, rows, S.pool_rows,
               t->graphics_rows_full + t->graphics_margin, t->graphics_rows);
}

/* Once a tick, after a poll that found the game alive: the pool for status.txt; the second tab turned on when the
 * pool has room and the Settings menu is closed, off when the setting says 0, and checked after each build of the
 * Graphics page */
static void graphics_step(const struct ng_gametab *t)
{
    uint32_t w0[GW_WORDS], w1[GW_WORDS];
    int gw = gwords_read(t, w0) == 0;
    pool_look(t);
    /* the words did not move while the pool was read: the pool holds the page built last (or nothing, closed) */
    gw = gw && gwords_read(t, w1) == 0 && !memcmp(w0, w1, sizeof w0) && hook_answers(t);
    if (gw)
        S.gcalls = w1[GW_CALLS], S.gtabs = w1[GW_TABS];
    if (!NG_SW(&S.cfg, menu_graphics)) {
        if (S.graphics == NG_GR_ON && gw && w1[GW_TAB] == GTAB_ON) {
            if (gtab_set(t, 0) == 0) {
                S.graphics = NG_GR_OFF;
                GR_WHY("off: menu_graphics=0; the tab \"%s\" goes at the next opening of the Settings menu",
                       t->graphics_tab_title);
            }
        } else if (S.graphics == NG_GR_WAIT) {
            S.graphics = NG_GR_OFF;
            GR_WHY("off (menu_graphics=0)");
        }
        return;
    }
    if (S.graphics == NG_GR_OFF) { /* turned on in settings.txt while the game runs */
        S.graphics = S.route ? NG_GR_REFUSED : NG_GR_WAIT;
        GR_WHY("%s", S.route ? "refused: menu_page=1 puts FGNG's rows on the Display tab with no tab hook, and it wins "
                               "over menu_graphics=1"
                             : "waiting: the game's row pool was not read yet");
    }
    if (S.graphics == NG_GR_ON) {
        /* menu_graphics_all changed in settings.txt (or an earlier run left the rows otherwise): taken while the
         * Settings menu is closed, so no Graphics page is alive */
        const int all = NG_SW(&S.cfg, menu_graphics_all) != 0;
        uint32_t bad = 0;
        if (all != S.graphics_all && gw && S.pool_state == 2 && !S.pool_used) {
            if (prune_set(t, all, &bad) == 0)
                GR_WHY("on: the tab \"%s\" shows %s from the next opening of the Settings menu", t->graphics_tab_title,
                       all ? "every row of the Graphics page (menu_graphics_all=1)" : "only the Graphics rows of use on a PS5");
            else if (gtab_set(t, GTAB_TURNED_OFF) == 0) {
                S.graphics = NG_GR_TURNED_OFF;
                GR_WHY("turned off: the game's word at %#x that hides a Graphics row or gives it its range could not be "
                       "written: the tab \"%s\" goes at the next opening of the Settings menu and stays off until the game "
                       "starts again", bad, t->graphics_tab_title);
            }
            return;
        }
        if (!gw || S.pool_state != 2 || w1[GW_LAST] != t->page_graphics || !w1[GW_CALLS] || !S.pool_used)
            return;
        /* the Graphics page was built last and is alive: every row in use is its own */
        if (S.graphics_used == ~0u || S.pool_used > S.graphics_used)
            S.graphics_used = S.pool_used;
        const uint32_t most = S.graphics_whole ? t->graphics_rows_full : t->graphics_rows;
        if (S.pool_used > most && gtab_set(t, GTAB_TURNED_OFF) == 0) {
            S.graphics = NG_GR_TURNED_OFF;
            GR_WHY("turned off: right after a build of the Graphics page %u rows of the game's row pool were in use, more "
                   "than the %u counted: the tab \"%s\" goes at the next opening of the Settings menu and stays off until "
                   "the game starts again", S.pool_used, most, t->graphics_tab_title);
        }
        return;
    }
    if (S.graphics != NG_GR_WAIT)
        return;
    if (S.pool_state != 2) {
        if (S.pool_state)
            GR_WHY("waiting: the game's row pool is not as NG reads it (row size %#x, word +0x28 %#x)", S.pool_size_seen,
                   S.pool_mark_seen);
        else
            GR_WHY("waiting: the game's row pool is not made yet");
        return;
    }
    const uint32_t part = t->graphics_rows + t->graphics_margin, whole = t->graphics_rows_full + t->graphics_margin;
    if (S.pool_rows < part || S.pool_rows < t->rows + t->graphics_margin) {
        S.graphics = NG_GR_REFUSED;
        GR_WHY("refused: the game's row pool holds %u rows; the Graphics page without its first structure takes %u at "
               "most, and %u are kept free", S.pool_rows, t->graphics_rows, t->graphics_margin);
        return;
    }
    if (S.pool_used) {
        GR_WHY("waiting for the Settings menu to close (%u rows of the game's row pool in use)", S.pool_used);
        return;
    }
    if (!gw)
        return;
    graphics_on(t, S.pool_rows >= whole);
}

#undef GR_WHY

/* ---- the pause menu's image (pause_image) ----
 *
 * The game's pause menu shows its "VI" mark as a texture of one of its texture dictionaries, and every request for it
 * comes through the game's texture lookup (struct ng_gametab_image). With pause_image = 1 or 2 the loader writes, in
 * the launch stop and on its own, first the code's word IMG_MODE and then a jump at the lookup's first byte into the
 * piece img_hook, all or none, and only where the lookup's first 9 bytes are as the game ships them. pause_image = 1,
 * the proof: the piece asks the game for one of the same dictionary's icons in place of the VI. pause_image = 2: the
 * piece answers with NG's own texture object, once the loader has built it (IMG_OBJ). The hook is taken out at NG's
 * stop (ng_gametab_image_out); the piece and NG's object stay for the game's life.
 *
 * Stage 2's object is built once a tick until it is ready or refused: the dictionary is looked up as the game's own
 * lookup walks the texture store; the live texture object, its descriptor and its name entry must be as NG read them
 * on the console (every byte the table marks, its pointers to itself, its name's hash); then NG's texels, descriptor,
 * name entry and object go into NG's menu block (after the rows' content, which must read all zero there), each read
 * back. The system's writes stay in the CPU's cache, which the GPU does not see, so NG's core is asked to flush that
 * part of the block (struct ng_shared flush_req), and only after it says so is IMG_OBJ written, last. NG's object holds
 * no pointer into the game's dictionary: it stays right when the dictionary goes. A check of the live texture that
 * fails on two ticks in a row (one tick can read the dictionary while the closing menu takes it down), or anything
 * else not as expected, refuses stage 2 for the game's life (IMG_OBJ stays 0, the game shows its own VI) and the line
 * pause_image= says why. */

/* the hook's chunk (route NG_GT_IMAGE) */
static const struct ng_gametab_chunk *image_chunk(const struct ng_gametab *t)
{
    for (unsigned i = 0; t->image && i < t->chunks; i++)
        if (t->chunk[i].kind == NG_GT_HOOK && t->chunk[i].route == NG_GT_IMAGE && t->chunk[i].bytes >= 5 &&
            t->chunk[i].bytes <= 16 && t->chunk[i].rel_count == 1 && t->chunk[i].rels[0] == 1)
            return &t->chunk[i];
    return NULL;
}

/* NG's bytes at the hook's site for the code at code_at */
static void image_site_now(const struct ng_gametab *t, const struct ng_gametab_chunk *c, uint32_t code_at, uint8_t *out)
{
    int32_t rel;
    memcpy(out, c->now, c->bytes);
    memcpy(&rel, out + 1, 4);
    rel = (int32_t)(rel + ((int64_t)code_at - (int64_t)t->code_origin));
    memcpy(out + 1, &rel, 4);
}

/* the piece's counts; they only grow while the game runs, so a read that comes back empty changes nothing */
static void image_counts(const struct ng_gametab *t)
{
    uint32_t w[2] = { 0, 0 };
    if (S.io.rd(S.io.pid, S.io.base + t->image->words_at + IW_SEEN, w, sizeof w) != 0)
        return;
    if (w[0] > S.img_seen)
        S.img_seen = w[0];
    if (w[1] > S.img_answered)
        S.img_answered = w[1];
}

/* In the launch stop, after FGNG's pieces and the menu block's request: IMG_MODE, then the hook, all or none */
static void image_launch(const struct ng_gametab *t)
{
    if (!S.img_mode)
        return;
    const struct ng_gametab_image *im = t->image;
    const struct ng_gametab_chunk *c = image_chunk(t);
    if (!im || !c) {
        IM_WHY("this game's table has no pause image");
        return;
    }
    if (S.img_mode == 2) {
        uint8_t got[64];
        for (unsigned i = 0; i < im->makers; i++) {
            const struct ng_gametab_check *k = &im->maker[i];
            memset(got, 0, sizeof got);
            if (k->bytes > sizeof got || S.io.rd(S.io.pid, S.io.base + k->at, got, k->bytes) != 0 || memcmp(got, k->was, k->bytes)) {
                IM_WHY("the game's code at %#x is not as NG read it (stage 2 answers through the game's own tail and image "
                       "maker): not written", k->at);
                return;
            }
        }
        if (S.menu != NG_MB_ASKED) {
            IM_WHY("stage 2 needs NG's menu block, which was not asked for: %s", S.menu_why[0] ? S.menu_why : "no block");
            return;
        }
    }
    uint8_t site[16] = { 0 }, now[16];
    image_site_now(t, c, S.code_at, now);
    if (S.io.rd(S.io.pid, S.io.base + c->at, site, c->bytes) != 0) {
        IM_WHY("the %u bytes at %#x cannot be read: not written", c->bytes, c->at);
        return;
    }
    if (memcmp(site, c->was, c->bytes) && memcmp(site, now, c->bytes)) {
        IM_WHY("the %u bytes at %#x are not the game's (another mod, or another version of the game): not written",
               c->bytes, c->at);
        return;
    }
    const uint32_t mode = (uint32_t)S.img_mode;
    const struct ng_patch_line line[2] = { { im->words_at + IW_MODE, 4, zero, (const uint8_t *)&mode },
                                           { c->at, c->bytes, c->was, now } };
    const struct ng_patch_def def = { "pause_image", "the pause menu's image: NG's hook at the game's texture lookup", "NG",
                                      0, 1, 2, line };
    char why[200];
    if (ng_patch_apply_def(&S.io, &def, why, sizeof why) == 3) {
        IM_WHY("%s", why);
        return;
    }
    S.img = NG_IM_IN;
    if (S.img_mode == 2) {
        S.img2 = NG_I2_WAIT;
        I2_WHY("waiting: NG's menu block is not taken yet");
    }
}

/* A later run of the loader writes nothing: it reads what an earlier run left */
static void image_attach(const struct ng_gametab *t)
{
    const struct ng_gametab_chunk *c = t->image ? image_chunk(t) : NULL;
    uint8_t site[16] = { 0 }, now[16];
    if (!c)
        return;
    image_site_now(t, c, S.code_at, now);
    if (S.io.rd(S.io.pid, S.io.base + c->at, site, c->bytes) != 0 || memcmp(site, now, c->bytes)) {
        if (S.img_mode)
            IM_WHY("not in this game: a later run of the loader writes no hook (it comes at the game's next start)");
        return;
    }
    uint8_t w[24] = { 0 };
    if (S.io.rd(S.io.pid, S.io.base + t->image->words_at, w, sizeof w) != 0)
        return;
    uint32_t mode;
    memcpy(&S.img_obj, w + IW_OBJ, 8);
    memcpy(&mode, w + IW_MODE, 4);
    S.img = NG_IM_EARLIER;
    S.img_mode = (int)mode;
    image_counts(t);
    if (mode == 2) {
        S.img2 = S.img_obj ? NG_I2_READY : NG_I2_REFUSED;
        if (S.img_obj)
            I2_WHY("ready at %#llx (built by an earlier run of the loader)", (unsigned long long)S.img_obj);
        else
            I2_WHY("refused: the earlier run did not build it, and a later run never builds it");
    }
}

/* the live texture object's dictionary entry: 0 found (*tex), 1 not there (the pause menu's dictionary not loaded),
 * 2 the dictionary has no such texture. Read as the game's own lookup reads it; a read that fails or comes back empty
 * reads as not there */
static int image_find(const struct ng_gametab_image *im, uint64_t *tex)
{
    const uint64_t b = S.io.base;
    uint32_t count = 0, stride = 0, head = 0xffffffffu;
    uint64_t buckets = 0, entries = 0, pool = 0;
    if (S.io.rd(S.io.pid, b + im->txd_count, &count, 4) || S.io.rd(S.io.pid, b + im->txd_buckets, &buckets, 8) ||
        S.io.rd(S.io.pid, b + im->txd_entries, &entries, 8) || S.io.rd(S.io.pid, b + im->txd_pool, &pool, 8) ||
        S.io.rd(S.io.pid, b + im->txd_stride, &stride, 4) || !count || !buckets || !entries || !pool || !stride ||
        S.io.rd(S.io.pid, buckets + 4 * (im->key % count), &head, 4))
        return 1;
    uint32_t value = 0xffffffffu;
    for (unsigned steps = 0; head != 0xffffffffu && steps < 64; steps++) {
        uint8_t e[16] = { 0 };
        uint64_t key;
        if (S.io.rd(S.io.pid, entries + 16ull * head, e, sizeof e))
            return 1;
        memcpy(&key, e, 8);
        if (key == im->key) {
            memcpy(&value, e + 8, 4);
            break;
        }
        memcpy(&head, e + 12, 4);
    }
    const uint32_t slot = value & 0x3fffffu;
    uint64_t dict = 0, hashes = 0, objects = 0;
    uint16_t n = 0;
    if (value == 0xffffffffu || slot == 0x3fffffu ||
        S.io.rd(S.io.pid, pool + (uint32_t)(slot * stride), &dict, 8) || !dict ||
        S.io.rd(S.io.pid, dict + im->dict_hashes, &hashes, 8) || S.io.rd(S.io.pid, dict + im->dict_count, &n, 2) ||
        S.io.rd(S.io.pid, dict + im->dict_objects, &objects, 8) || !n || !hashes || !objects)
        return 1;
    static uint32_t h[4096];
    if (n > sizeof h / sizeof h[0] || S.io.rd(S.io.pid, hashes, h, 4u * n))
        return 1;
    for (unsigned i = 0; i < n; i++)
        if (h[i] == im->hash) {
            *tex = 0;
            return S.io.rd(S.io.pid, objects + 8ull * i, tex, 8) || !*tex ? 1 : 0;
        }
    return 2;
}

static uint32_t image_joaat(const uint8_t *s, size_t n)
{
    uint32_t h = 0;
    for (size_t i = 0; i < n && s[i]; i++) {
        h += s[i];
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    return h + (h << 15);
}

/* `n` bytes into NG's menu block at `at`, in pieces of 4 KiB, each read back; 0 = all went in */
static int image_put(uint64_t at, const uint8_t *b, uint32_t n)
{
    for (uint32_t o = 0; o < n; o += sizeof have) {
        const uint32_t k = n - o < sizeof have ? n - o : (uint32_t)sizeof have;
        memset(have, 0xa5, k);
        if (S.io.wr(S.io.pid, at + o, b + o, k) != 0 || S.io.rd(S.io.pid, at + o, have, k) != 0 || memcmp(have, b + o, k))
            return -1;
    }
    return 0;
}

static uint64_t q_at(const uint8_t *b, unsigned off)
{
    uint64_t v;
    memcpy(&v, b + off, 8);
    return v;
}

#define I2_REFUSE(...) \
    do { \
        S.img2 = NG_I2_REFUSED; \
        I2_WHY(__VA_ARGS__); \
        return; \
    } while (0)

/* A check of the live texture that failed. The pause menu's dictionary is loaded when the menu opens and unloaded
 * when it closes, so one tick can read it while it is being taken down: refused only when the tick before read the
 * same at the same place; otherwise the next tick reads again */
#define I2_DOUBT(at_, ...) \
    do { \
        char doubt_[sizeof S.img_doubt]; \
        snprintf(doubt_, sizeof doubt_, __VA_ARGS__); \
        if (had_doubt && doubt_at == (at_) && !strcmp(doubt, doubt_)) \
            I2_REFUSE("refused: %s", doubt_); \
        S.img_doubt_at = (at_); \
        memcpy(S.img_doubt, doubt_, sizeof doubt_); \
        I2_WHY("waiting: read again at the next tick: %s", doubt_); \
        return; \
    } while (0)

static void image_publish(const struct ng_gametab *t);

/* stage 2, one step a tick: NG's object built and written, or why not yet, or refused */
static void image_build(const struct ng_gametab *t)
{
    const struct ng_gametab_image *im = t->image;
    static uint8_t tex[NG_IMG_TEXELS_MAX];
    uint8_t live[256], obj[256], desc[32], name[64];
    /* the last tick's doubt, if any: a doubt counts only on two ticks in a row */
    char doubt[sizeof S.img_doubt];
    const int had_doubt = S.img_doubt[0] != 0;
    const uint64_t doubt_at = S.img_doubt_at;
    memcpy(doubt, S.img_doubt, sizeof doubt);
    S.img_doubt[0] = 0;
    S.img_doubt_at = 0;
    if (!S.img_block) {
        if (S.menu == NG_MB_ASKED)
            I2_WHY("waiting: NG's menu block is not taken yet (the launch blob takes it at the game's first register call)");
        else
            I2_REFUSE("refused: NG's menu block: %s", S.menu_why[0] ? S.menu_why : "not taken");
        return;
    }
    if (im->object_bytes > sizeof obj || im->name_bytes > sizeof name || im->name_bytes < 9 || im->texel_bytes > sizeof tex ||
        im->block_object + im->object_bytes > S.menu_want)
        I2_REFUSE("refused: the table's image is larger than the loader takes");
    uint64_t T = 0;
    const int found = image_find(im, &T);
    if (found == 2)
        I2_DOUBT(0, "the pause menu's dictionary %#llx has no texture %#x", (unsigned long long)im->key, im->hash);
    if (found) {
        I2_WHY("waiting: the pause menu's dictionary %#llx is not loaded (open the pause menu)", (unsigned long long)im->key);
        return;
    }
    /* the live object as NG read it on the console: every byte the table checks, its pointers to itself */
    memset(live, 0, sizeof live);
    if (S.io.rd(S.io.pid, T, live, im->object_bytes) || !hook_answers(t))
        return; /* the game did not answer as a live one: a later tick */
    memcpy(obj, im->object, im->object_bytes);
    for (unsigned k = 0; k < im->gptrs; k++) {
        const uint64_t v = q_at(obj, im->gptr[k]) + S.io.base;
        memcpy(obj + im->gptr[k], &v, 8);
    }
    for (unsigned i = 0; i < im->object_bytes; i++)
        if (im->checked[i] && live[i] != obj[i]) {
            uint32_t r, e;
            memcpy(&r, live + (i & ~3u), 4);
            memcpy(&e, obj + (i & ~3u), 4);
            I2_DOUBT(T, "the live texture object at %#llx differs at +%#x (read %#010x, NG expects %#010x)",
                     (unsigned long long)T, i & ~3u, r, e);
        }
    const uint64_t texels = q_at(live, im->at_texels), live_desc = q_at(live, im->at_desc), live_name = q_at(live, im->at_name);
    if (q_at(live, im->at_self) != T || q_at(live, im->at_self2) != T + im->self2_to || !texels || texels % 256 ||
        !live_desc || !live_name)
        I2_DOUBT(T, "the live texture object at %#llx does not point at itself, or has no texels, descriptor or name",
                 (unsigned long long)T);
    /* its descriptor: the game's words, the address its texels */
    uint32_t w[8] = { 0 };
    if (S.io.rd(S.io.pid, live_desc, w, sizeof w) || !hook_answers(t))
        return; /* the game did not answer as a live one: a later tick */
    for (unsigned k = 0; k < 8; k++) {
        const uint32_t want = k == 0 ? (uint32_t)(texels >> 8) : k == 1 ? (im->desc[1] & ~0xffu) | (uint32_t)((texels >> 40) & 0xff)
                                                                        : im->desc[k];
        if (w[k] != want)
            I2_DOUBT(T, "the live texture's descriptor word %u is %#010x, NG expects %#010x", k, w[k], want);
    }
    /* its name entry: 8 zero bytes, then the name, whose joaat is the texture's hash */
    memset(name, 0xa5, sizeof name);
    if (S.io.rd(S.io.pid, live_name, name, im->name_bytes) || !hook_answers(t))
        return; /* the game did not answer as a live one: a later tick */
    if (q_at(name, 0) != 0 || !memchr(name + 8, 0, im->name_bytes - 8) || image_joaat(name + 8, im->name_bytes - 8) != im->hash)
        I2_DOUBT(T, "the live texture's name entry is not one whose name hashes to %#x", im->hash);
    /* NG's texels: the mark, the game's own (pause_image_step = 1) or the test card (2) */
    const unsigned char *src = ng_pause_image_bin;
    unsigned src_len = ng_pause_image_bin_len;
#ifdef NG_DEBUG_BUILD
    if (S.img_step == 2)
        src = ng_pause_card_bin, src_len = ng_pause_card_bin_len;
#endif
    if (S.img_step == 1) {
        memset(tex, 0, im->texel_bytes);
        for (uint32_t o = 0; o < im->texel_bytes; o += 4096)
            if (S.io.rd(S.io.pid, texels + o, tex + o, im->texel_bytes - o < 4096 ? im->texel_bytes - o : 4096))
                return;
    } else {
        if (src_len != im->texel_bytes)
            I2_REFUSE("refused: this build's image has %u bytes, the texture %u", src_len, im->texel_bytes);
        memcpy(tex, src, src_len);
    }
    if (!hook_answers(t))
        return;
    /* NG's part of the block reads all zero (nothing of anybody's is there), then everything goes in, each read back */
    const uint64_t blk = S.img_block;
    for (uint32_t o = im->block_texels; o < im->block_object + im->object_bytes; o += sizeof have) {
        const uint32_t k = im->block_object + im->object_bytes - o < sizeof have ? im->block_object + im->object_bytes - o
                                                                                  : (uint32_t)sizeof have;
        memset(have, 0xa5, k);
        if (S.io.rd(S.io.pid, blk + o, have, k) || memcmp(have, zero, k))
            I2_REFUSE("refused: NG's menu block at %#llx is not all zero at +%#x: nothing written", (unsigned long long)blk, o);
    }
    const uint64_t at_tex = blk + im->block_texels, at_desc = blk + im->block_desc, at_name = blk + im->block_name,
                   at_obj = blk + im->block_object;
    w[0] = (uint32_t)(at_tex >> 8);
    w[1] = (w[1] & ~0xffu) | (uint32_t)((at_tex >> 40) & 0xff);
    memcpy(desc, w, sizeof desc);
    for (unsigned i = 0; i < im->object_bytes; i++) /* NG's fields: what the template does not check */
        if (!im->checked[i])
            obj[i] = 0;
    const uint64_t self2 = at_obj + im->self2_to;
    memcpy(obj + im->at_texels, &at_tex, 8);
    memcpy(obj + im->at_self2, &self2, 8);
    memcpy(obj + im->at_name, &at_name, 8);
    memcpy(obj + im->at_refs, &im->refs, 2);
    memcpy(obj + im->at_self, &at_obj, 8);
    memcpy(obj + im->at_desc, &at_desc, 8);
    if (image_put(at_tex, tex, im->texel_bytes) || image_put(at_desc, desc, sizeof desc) ||
        image_put(at_name, name, im->name_bytes) || image_put(at_obj, obj, im->object_bytes))
        I2_REFUSE("refused: NG's menu block at %#llx could not be written (or did not read back): IMG_OBJ stays 0",
                  (unsigned long long)blk);
    /* the system's writes stay in the CPU's cache: the core pushes them out before the game may use them */
    S.img_ready_at = at_obj;
    S.img_live = T;
    S.img_flush_req = 0;
    S.img2 = NG_I2_FLUSH;
    image_publish(t);
}

/* NG's object is in the block: the core is asked to flush NG's part of the block (struct ng_shared flush_req) and,
 * once it says it did, IMG_OBJ is written, last. The request is written again when it is not there (the loader writes
 * the whole shared block when the core goes in). While the core does not answer (it is not in, or it failed), the
 * game keeps its own VI */
static void image_publish(const struct ng_gametab *t)
{
    const struct ng_gametab_image *im = t->image;
    const uint64_t sh = S.blk_lo, at = S.img_block + im->block_texels,
                   n = (uint64_t)im->block_object + im->object_bytes - im->block_texels;
    uint64_t f_at = 0, f_bytes = 0;
    uint32_t f_req = 0, f_done = 0;
    if (S.io.rd(S.io.pid, sh + offsetof(struct ng_shared, flush_at), &f_at, 8) ||
        S.io.rd(S.io.pid, sh + offsetof(struct ng_shared, flush_bytes), &f_bytes, 8) ||
        S.io.rd(S.io.pid, sh + offsetof(struct ng_shared, flush_req), &f_req, 4) ||
        S.io.rd(S.io.pid, sh + offsetof(struct ng_shared, flush_done), &f_done, 4) || !hook_answers(t))
        return; /* the game did not answer as a live one: a later tick */
    if (!S.img_flush_req || f_req != S.img_flush_req || f_at != at || f_bytes != n) {
        uint32_t req = f_done + 1u;
        if (!req)
            req = 1;
        if (S.io.wr(S.io.pid, sh + offsetof(struct ng_shared, flush_at), &at, 8) ||
            S.io.wr(S.io.pid, sh + offsetof(struct ng_shared, flush_bytes), &n, 8) ||
            S.io.wr(S.io.pid, sh + offsetof(struct ng_shared, flush_req), &req, 4))
            req = 0;
        S.img_flush_req = req;
        I2_WHY("waiting: NG's object is written at %#llx; NG's core has not yet pushed it out of the CPU's cache (it does "
               "at its next frame, once it runs)", (unsigned long long)S.img_ready_at);
        return;
    }
    if (f_done != f_req) {
        I2_WHY("waiting: NG's object is written at %#llx; NG's core has not yet pushed it out of the CPU's cache (it does "
               "at its next frame, once it runs)", (unsigned long long)S.img_ready_at);
        return;
    }
    uint64_t back = 0;
    const uint64_t word = S.io.base + im->words_at + IW_OBJ, at_obj = S.img_ready_at;
    if (S.io.wr(S.io.pid, word, &at_obj, 8) || S.io.rd(S.io.pid, word, &back, 8) || back != at_obj) {
        const uint64_t none = 0;
        S.io.wr(S.io.pid, word, &none, 8);
        I2_REFUSE("refused: the code's word IMG_OBJ could not be written");
    }
    S.img_obj = at_obj;
    S.img2 = NG_I2_READY;
    I2_WHY("ready at %#llx (%s; the live texture %#llx)", (unsigned long long)at_obj,
           S.img_step == 1 ? "a copy of the game's own texels, pause_image_step=1"
                           : S.img_step == 2 ? "the test card, pause_image_step=2" : "NG's mark FGNG",
           (unsigned long long)S.img_live);
}

#undef I2_DOUBT
#undef I2_REFUSE

/* once a tick, after a poll that found the game alive */
static void image_tick(const struct ng_gametab *t)
{
    if (!t->image || (S.img != NG_IM_IN && S.img != NG_IM_EARLIER))
        return;
    image_counts(t);
    if (S.img == NG_IM_IN && S.img_mode == 2 && S.img2 == NG_I2_WAIT)
        image_build(t);
    else if (S.img == NG_IM_IN && S.img_mode == 2 && S.img2 == NG_I2_FLUSH)
        image_publish(t);
}

/* every byte of the site is the game's or NG's (a write of the game's bytes that went in part way) */
static int image_site_mix(const uint8_t *site, const uint8_t *was, const uint8_t *now, unsigned n)
{
    for (unsigned i = 0; i < n; i++)
        if (site[i] != was[i] && site[i] != now[i])
            return 0;
    return 1;
}

/* the hook is in this game and not taken out yet (loader/inject.c takes it out with the game held) */
int ng_gametab_image_in(void)
{
    return S.tab && image_chunk(S.tab) && (S.img == NG_IM_IN || S.img == NG_IM_EARLIER);
}

int ng_gametab_image_out(void)
{
    const struct ng_gametab *t = S.tab;
    const struct ng_gametab_chunk *c = t ? image_chunk(t) : NULL;
    if (!c || (S.img != NG_IM_IN && S.img != NG_IM_EARLIER))
        return 0;
    image_counts(t);
    const uint32_t none = 0;
    S.io.wr(S.io.pid, S.io.base + t->image->words_at + IW_MODE, &none, 4); /* from here on the piece passes everything */
    uint8_t now[16], site[16];
    image_site_now(t, c, S.code_at, now);
    int read = -1;
    for (int i = 0; i < NG_SLOT_READS && read; i++) {
        memset(site, 0, sizeof site);
        read = S.io.rd(S.io.pid, S.io.base + c->at, site, c->bytes);
    }
    /* NG's bytes: the game's go back. A write that failed part way leaves each byte the game's or NG's, which is no
     * instruction stream at all: written again, up to NG_SLOT_READS times, until the site reads as the game's */
    if (!read && !memcmp(site, now, c->bytes)) {
        for (int i = 0; i < NG_SLOT_READS; i++) {
            if (S.io.wr(S.io.pid, S.io.base + c->at, c->was, c->bytes) == 0) {
                memcpy(site, c->was, c->bytes);
                break;
            }
            memset(site, 0, sizeof site);
            read = S.io.rd(S.io.pid, S.io.base + c->at, site, c->bytes);
            if (read || !image_site_mix(site, c->was, now, c->bytes) || !memcmp(site, c->was, c->bytes))
                break;
        }
    }
    if (!read && !memcmp(site, c->was, c->bytes)) {
        S.img = NG_IM_OUT;
        return 1;
    }
    S.img = NG_IM_LEFT;
    IM_WHY("%s", read ? "the hook's site could not be read: left as it is (the piece passes every request)"
                 : image_site_mix(site, c->was, now, c->bytes)
                     ? "the game's bytes could not be written back: the hook's site holds part of NG's bytes"
                     : "the hook's site holds neither the game's bytes nor NG's: left as it is (the piece passes every "
                       "request)");
    return -1;
}

/* the line pause_image= */
static int image_status(char *out, size_t cap)
{
    const struct ng_gametab *t = S.tab;
    const struct ng_gametab_image *im = t ? t->image : NULL;
    if (S.img == NG_IM_OFF)
        return snprintf(out, cap, "pause_image=off (pause_image=0): no hook\n");
    if (S.img == NG_IM_NOT_IN || !im)
        return snprintf(out, cap, "pause_image=not in: %s\n", S.img_why);
    const struct ng_gametab_chunk *c = image_chunk(t);
    char head[120], what[300], tail[200];
    snprintf(head, sizeof head, "pause_image=%d%s: hook at %#x%s", S.img_mode, S.img_mode == 1 ? " (proof)" : "",
             c ? c->at : 0, S.img == NG_IM_EARLIER ? ", put in by an earlier run of the loader" : "");
    if (S.img_mode == 1)
        snprintf(what, sizeof what, "the pause menu's image %#x of dictionary %#llx asked %u time%s, answered %u time%s "
                 "with the icon %#x", im->hash, (unsigned long long)im->key, S.img_seen, S.img_seen == 1 ? "" : "s",
                 S.img_answered, S.img_answered == 1 ? "" : "s", im->icon);
    else
        snprintf(what, sizeof what, "NG's image %s; asked %u time%s, answered %u time%s",
                 S.img2_why, S.img_seen, S.img_seen == 1 ? "" : "s",
                 S.img_answered, S.img_answered == 1 ? "" : "s");
    tail[0] = 0;
    if (S.img == NG_IM_OUT)
        snprintf(tail, sizeof tail, "; taken out at NG's stop");
    else if (S.img == NG_IM_LEFT)
        snprintf(tail, sizeof tail, "; at NG's stop: %s", S.img_why);
    return snprintf(out, cap, "%s; %s%s\n", head, what, tail);
}

int ng_gametab_tick(struct ng_cfg *cfg)
{
    const struct ng_gametab *t = S.tab;
    if (!S.added || !t)
        return 0;
    S.cfg = *cfg; /* what main's tick read from settings.txt */
    S.took = 0;   /* one a poll took between ticks is in settings.txt, which main's tick read */
    const enum ng_gametab_poll_result polled = ng_gametab_poll();
    if (polled == NG_GT_POLL_SETTINGS || polled == NG_GT_POLL_BUILT) {
        graphics_step(t);
        image_tick(t);
    }
    if (S.took) { /* a change taken at a rebuild (take_pending): cfg follows at once */
        S.took = 0;
        *cfg = S.cfg;
        return 1;
    }
    if (polled != NG_GT_POLL_BUILT)
        return 0; /* the page was not built yet, or built again: the rows got the settings, nothing is the player's;
                   * or the game did not answer as a live one: nothing more is read from it */
    uint8_t changed[NG_GT_ROWS] = { 0 };
    int any = 0;
    uint32_t now[NG_GT_ROWS];
    for (unsigned r = 0; r < t->rows; r++) {
        now[r] = 0;
        if (row_live(&t->row[r]) && S.io.rd(S.io.pid, row_at(&t->row[r]), &now[r], t->row[r].bytes) != 0) {
            forget_pending();
            return 0; /* the game is going: nothing more */
        }
    }
    /* A game that is closing still answers reads for a moment, with zeros where its memory already went: that is not
     * the player. The rows count only when, after they were read, the page's counter and the jump into FGNG's code
     * are still what they were, and no changed row holds a value its widget cannot give. The player changes one row
     * at a time: more than 2 rows changed at once is not the player either, and the whole tick is left.
     * "At once" counts the rows that differ from what the tick before read (from a live game): a row that waits for
     * its second read and holds its value is not counted again. A tick left for this still becomes the read the next
     * tick counts from, so rows that keep their new values are taken two ticks later and nothing stays refused. */
    {
        uint32_t calls = 0;
        unsigned changes = 0;
        if (S.io.rd(S.io.pid, S.io.base + t->calls_at, &calls, 4) != 0) {
            forget_pending();
            return 0;
        }
        if (calls > S.calls_seen)
            return 0; /* built again while the rows were read: the next poll gives the rows the settings */
        if (calls != S.calls_seen || !hook_answers(t)) {
            S.closing++;
            forget_pending();
            return 0;
        }
        for (unsigned r = 0; r < t->rows; r++)
            if (row_live(&t->row[r]) && now[r] != S.last[r] &&
                (now[r] < (uint32_t)t->row[r].min || now[r] > (uint32_t)t->row[r].max)) {
                S.closing++;
                forget_pending();
                return 0;
            }
        for (unsigned r = 0; r < t->rows; r++)
            if (row_live(&t->row[r])) {
                changes += now[r] != S.prev[r];
                S.prev[r] = now[r];
            }
        if (changes > 2) {
            S.too_many++;
            forget_pending();
            return 0;
        }
    }
    for (unsigned r = 0; r < t->rows; r++) {
        const struct ng_gametab_row *row = &t->row[r];
        const uint32_t w = now[r];
        if (!row_live(row))
            continue;
        if (w != S.last[r]) { /* changed in the menu, or a glitch of one read: taken when the tick before read the same */
            if (!S.pending_set[r] || S.pending[r] != w) {
                S.pending[r] = w;
                S.pending_set[r] = 1;
                continue; /* nothing written into the row while it is not settled */
            }
            S.pending_set[r] = 0;
            S.last[r] = w;
            const int32_t v = from_row(row, w);
            if (*field(cfg, row) != v) {
                *field(cfg, row) = v;
                changed[r] = 1;
                any = 1;
                S.from_menu++;
            }
            continue;
        }
        S.pending_set[r] = 0; /* back to what it was: the read before was not the player's */
        const uint32_t want = to_row(row, *field(cfg, row));
        if (want != w && S.io.wr(S.io.pid, row_at(row), &want, row->bytes) == 0) { /* changed in settings.txt */
            S.last[r] = S.prev[r] = want; /* the next read of it is not a change */
            S.from_file++;
        }
    }
    if (any && write_settings(cfg, changed) != 0)
        S.file_failed++;
    S.cfg = *cfg;
    return any;
}

int ng_gametab_status(char *out, size_t cap)
{
    if (!cap)
        return 0;
    int n;
    if (!S.ran)
        n = snprintf(out, cap, "game_menu=not added: the launch did not reach the game's start\n");
    else if (!S.added)
        n = snprintf(out, cap, "game_menu=not added: %s\n", S.why);
    else {
        char where[160];
        if (S.route == 1)
            snprintf(where, sizeof where, "on the game's Display tab (menu_page=1)");
        else if (S.graphics == NG_GR_ON)
            snprintf(where, sizeof where, "in its own tab \"%s\", with a second tab \"%s\" for the game's Graphics page "
                     "(menu_graphics=1)", S.tab->tab_title, S.tab->graphics_tab_title);
        else
            snprintf(where, sizeof where, "in its own tab \"%s\"", S.tab->tab_title);
        const unsigned block = S.tab->rows - S.tab->rows_base;
        n = snprintf(out, cap,
                     "game_menu=added: %u rows %s of the game's Settings menu (%u in the game's memory, %u in NG's menu "
                     "block%s), code at %#x (%s)\n"
                     "game_menu_game=FGNG's page built %u time%s, tab added %u time%s\n"
                     "game_menu_changes=%u from the menu, %u from settings.txt%s\n"
                     "game_menu_refused=%u looks the game did not answer as a live one (the game was closing: page counter "
                     "dropped, FGNG's hook gone, or a row held a value its widget cannot give), %u ticks with more than 2 "
                     "rows changed at once (left for one tick), %u menu changes lost to a page rebuild (the settings went "
                     "back in)\n",
                     S.menu == NG_MB_LIVE ? S.tab->rows : S.tab->rows_base, where, S.tab->rows_base, block,
                     !block || S.menu == NG_MB_LIVE ? "" : ", not shown: see game_menu_block=", S.code_at, S.why, S.calls,
                     S.calls == 1 ? "" : "s", S.tabs,
                     S.tabs == 1 ? "" : "s", S.from_menu, S.from_file, S.file_failed ? "; settings.txt could NOT be written" : "",
                     S.closing, S.too_many, S.lost);
        int m = 0;
        if (n > 0 && (size_t)n < cap) {
            /* NG's menu block: taken or refused, its size, how many rows are on */
            if (!block)
                m = snprintf(out + n, cap - (size_t)n, "game_menu_block=none: every row is in the game's memory\n");
            else if (S.menu == NG_MB_LIVE)
                m = snprintf(out + n, cap - (size_t)n, "game_menu_block=%s; %u of its %#x bytes filled, %u rows on (%u rows "
                             "in all), FGNG's page built with them %u time%s\n", S.menu_why, S.tab->menu_content,
                             (unsigned)(S.menu_want ? S.menu_want : S.tab->menu_bytes), block, S.tab->rows, S.mcalls, S.mcalls == 1 ? "" : "s");
            else
                m = snprintf(out + n, cap - (size_t)n, "game_menu_block=%s; 0 of its %u rows on: FGNG Settings shows its "
                             "first %u rows\n", S.menu_why[0] ? S.menu_why : "not asked for", block, S.tab->rows_base);
            if (m < 0 || (size_t)m >= cap - (size_t)n)
                m = 0;
            n += m;
        }
        if (n > 0 && (size_t)n < cap) {
            if (S.pool_state == 2)
                m = snprintf(out + n, cap - (size_t)n, "game_menu_pool=the game's row pool holds %u rows, %u in use at the "
                             "last look, at most %u seen in use\n", S.pool_rows, S.pool_used, S.pool_used_max);
            else if (S.pool_state == 1)
                m = snprintf(out + n, cap - (size_t)n, "game_menu_pool=not as NG reads it (row size %#x, word +0x28 %#x)\n",
                             S.pool_size_seen, S.pool_mark_seen);
            else
                m = snprintf(out + n, cap - (size_t)n, "game_menu_pool=not read (not made yet, or the game did not answer)"
                             "%s\n", S.pool_used_max ? "; it was read before" : "");
            if (m < 0 || (size_t)m >= cap - (size_t)n)
                m = 0;
            n += m;
        }
        if (n > 0 && (size_t)n < cap) {
            char seen[200] = "";
            if (S.gcalls || S.gtabs || S.graphics_used != ~0u)
                snprintf(seen, sizeof seen, "; the Graphics page built %u time%s, the tab added %u time%s%s", S.gcalls,
                         S.gcalls == 1 ? "" : "s", S.gtabs, S.gtabs == 1 ? "" : "s",
                         S.graphics_used != ~0u ? ", at most " : "");
            if (S.graphics_used != ~0u && strlen(seen) + 64 < sizeof seen)
                snprintf(seen + strlen(seen), sizeof seen - strlen(seen), "%u rows of the pool in use right after its builds",
                         S.graphics_used);
            m = snprintf(out + n, cap - (size_t)n, "game_menu_graphics=%s%s\n",
                         S.graphics_why[0] ? S.graphics_why : "off (menu_graphics=0)", seen);
            if (m < 0 || (size_t)m >= cap - (size_t)n)
                m = 0;
            n += m;
        }
        if (n > 0 && (size_t)n < cap && S.grow != NG_GROW_NONE) {
            /* the larger pool, and the answer to console probe L1: was the pool made before NG's launch stop? */
            if (S.grow == NG_GROW_IN)
                m = snprintf(out + n, cap - (size_t)n, "game_menu_pool_start=the pool was not made yet at NG's launch stop: "
                             "the patch for a pool %u times larger was put in (game_menu_pool= says what the game made)\n",
                             S.tab->pool_grow_times);
            else if (S.grow == NG_GROW_LATE)
                m = snprintf(out + n, cap - (size_t)n, "game_menu_pool_start=the game had made its pool before NG's launch "
                             "stop (%u rows): not changed\n", S.grow_rows);
            else if (S.grow == NG_GROW_REFUSED)
                m = snprintf(out + n, cap - (size_t)n, "game_menu_pool_start=refused: %s\n", S.grow_why);
            else if (S.grow == NG_GROW_SEEN)
                m = snprintf(out + n, cap - (size_t)n, "game_menu_pool_start=an earlier run of the loader put the patch for a "
                             "larger pool in at the launch stop\n");
            else
                m = snprintf(out + n, cap - (size_t)n, "game_menu_pool_start=the patch for a larger pool is not in this game\n");
            if (m < 0 || (size_t)m >= cap - (size_t)n)
                m = 0;
            n += m;
        }
        if (n > 0 && (size_t)n < cap) {
            /* rows that show the game's Stepper on a borrowed list, by name and list id (for the screen check) */
            char lists[256] = "";
            unsigned k = 0;
            for (unsigned r = 0; r < S.tab->rows; r++) {
                if (!S.tab->row[r].list)
                    continue;
                if (strlen(lists) + 48 < sizeof lists)
                    snprintf(lists + strlen(lists), sizeof lists - strlen(lists), "%s%s %#x", k ? ", " : "",
                             S.tab->row[r].name, S.tab->row[r].list);
                k++;
            }
            if (k)
                m = snprintf(out + n, cap - (size_t)n, "game_menu_lists=%u row%s show the game's Stepper with FGNG's "
                             "names: %s\n", k, k == 1 ? "" : "s", lists);
            else
                m = snprintf(out + n, cap - (size_t)n, "game_menu_lists=none: named rows show a number, the names in "
                             "their description\n");
            if (m < 0 || (size_t)m >= cap - (size_t)n)
                m = 0;
            n += m;
        }
    }
    if (S.ran && n > 0 && (size_t)n < cap) { /* the pause image's line */
        const int m = image_status(out + n, cap - (size_t)n);
        if (m > 0 && (size_t)m < cap - (size_t)n)
            n += m;
    }
    if (n < 0 || (size_t)n >= cap) {
        out[0] = 0;
        return 0;
    }
    return n;
}
