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

#include "../common/ng_launch.h"
#include "../common/ng_switch.h"
#include "access.h"
#include "gametab.h"
#include "place.h"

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
} S;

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
 * on its own) */
static int at_launch(const struct ng_gametab_chunk *c, int route)
{
    if (c->route == NG_GT_GRAPHICS || c->route == NG_GT_CAPACITY || c->route == NG_GT_PRUNE)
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
    if (!menu_has_rows(t))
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
    const uint64_t want = t->menu_bytes, at = S.launch_at + offsetof(struct ng_launch, menu_bytes);
    uint64_t back = 0;
    if (S.io.wr(S.io.pid, at, &want, 8) != 0 || S.io.rd(S.io.pid, at, &back, 8) != 0 || back != want) {
        const uint64_t none = 0;
        S.io.wr(S.io.pid, at, &none, 8);
        MB_WHY("refused: the launch block's word that asks for it could not be written");
        return;
    }
    S.menu = NG_MB_ASKED;
    MB_WHY("waiting: asked for at the launch; the launch blob takes it at the game's first register call");
}

void ng_gametab_launch(const struct ng_game *game, const struct ng_patch_io *io, uint32_t stub_bytes, uint32_t apply_bytes)
{
    begin(io);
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
            (t->gwords_at >= c->at && t->gwords_at < c->at + c->bytes))
            continue; /* the values are the player's, the counters, the context and the second tab's words the code's */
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
    if (!ng_access_region_ok(l.menu_at, l.menu_bytes, t->menu_bytes, 0x20000, S.img_lo, S.img_hi, S.blk_lo, S.blk_hi) ||
        t->menu_content > t->menu_bytes) {
        S.menu = NG_MB_REFUSED;
        MB_WHY("refused: the launch block names a block at %#llx of %#llx bytes, which is not one NG asked for",
               (unsigned long long)l.menu_at, (unsigned long long)l.menu_bytes);
        return;
    }
    if (!hook_answers(t))
        return;
    S.menu_at = l.menu_at;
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

int ng_gametab_tick(struct ng_cfg *cfg)
{
    const struct ng_gametab *t = S.tab;
    if (!S.added || !t)
        return 0;
    S.cfg = *cfg; /* what main's tick read from settings.txt */
    S.took = 0;   /* one a poll took between ticks is in settings.txt, which main's tick read */
    const enum ng_gametab_poll_result polled = ng_gametab_poll();
    if (polled == NG_GT_POLL_SETTINGS || polled == NG_GT_POLL_BUILT)
        graphics_step(t);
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
                             S.tab->menu_bytes, block, S.tab->rows, S.mcalls, S.mcalls == 1 ? "" : "s");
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
    if (n < 0 || (size_t)n >= cap) {
        out[0] = 0;
        return 0;
    }
    return n;
}
