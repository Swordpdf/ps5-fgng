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
 * The game's Graphics rows (menu_graphics = 1, off by default). The game's "Graphics" settings page has no tab on PS5.
 * With the switch on, the loader gives FGNG's tab that page id while the game runs, so the game's page build puts its
 * own Graphics rows into the tab below FGNG's rows. Every row of a page comes from the game's row pool, and a full
 * pool stops the game when the page is built. So the loader first takes one of the game's two Graphics structures (80
 * rows) off the page, and it changes the page words only when it has read the pool: it must hold FGNG's rows, the
 * Graphics rows that are left (GRAPHICS_ROWS in games/gta6/gametab.py) and a margin, and no row may be in use, which
 * means the Settings menu is closed. Otherwise status.txt says why it waits or refuses. Right after each build of the
 * page it reads the pool again: when more rows are in use than it counted, it gives the tab FGNG's own page back.
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../common/ng_switch.h"
#include "gametab.h"
#include "place.h"

#define NG_GT_ROWS 64
#define NG_GT_CHUNKS 32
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
    uint32_t calls, calls_seen, tabs;
    /* the game's Graphics rows (menu_graphics = 1) */
    int graphics; /* NG_GR_* */
    char graphics_why[240];
    uint32_t graphics_calls; /* the page count when the Graphics rows went on, or at the last look after a build */
    uint32_t graphics_used;  /* rows of the pool in use at the first look after the last build with them; ~0 none yet */
    /* the game's row pool at the last look: 0 not read, 1 not as NG reads it, 2 read */
    int pool_state;
    uint32_t pool_rows, pool_used, pool_used_max, pool_size_seen, pool_mark_seen;
} S;

enum { NG_GR_OFF, NG_GR_WAIT, NG_GR_ON, NG_GR_REFUSED, NG_GR_TURNED_OFF };

static uint8_t buf[NG_GT_BUF], zero[4096], have[4096];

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

/* The layouts (S.route): 0 = FGNG's own tab, 1 = a section of the game's Display tab (menu_page = 1), 2 = FGNG's own
 * tab with the game's Graphics page id (menu_graphics = 1), which the loader switches to only while the game runs.
 * A piece goes in at the launch unless it belongs to another layout; the Graphics pieces never do */
static int at_launch(const struct ng_gametab_chunk *c, int route)
{
    if (c->route == NG_GT_GRAPHICS)
        return 0;
    return !(c->route == NG_GT_OWN_TAB && route == 1);
}

static uint32_t page_of(const struct ng_gametab *t, int route)
{
    return route == 1 ? t->page_display : route == 2 ? t->page_graphics : t->page_own;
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
    if (NG_SW(&S.cfg, menu_graphics)) {
        S.graphics = S.route ? NG_GR_REFUSED : NG_GR_WAIT;
        snprintf(S.graphics_why, sizeof S.graphics_why, "%s",
                 S.route ? "refused: menu_page=1 puts FGNG's rows on the Display tab, and it wins over menu_graphics=1"
                         : "waiting: the game's row pool was not read yet");
    }
#undef NO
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
    int route = !memcmp(site, tab->was, tab->bytes);
    uint32_t page_word = 0;
    if (!route && io->rd(io->pid, io->base + t->page_word_at, &page_word, 4) == 0 && page_word == t->page_graphics)
        route = 2; /* an earlier run turned the game's Graphics rows on */
    static struct ng_patch_line line[NG_GT_CHUNKS];
    unsigned lines = 0;
    if (build(t, io->base, at, route, line, &lines) != 0)
        return;
    for (unsigned i = 0, k = 0; i < t->chunks; i++) {
        const struct ng_gametab_chunk *c = &t->chunk[i];
        if (c->route == NG_GT_GRAPHICS && route == 2) { /* the game's words NG changed with the Graphics rows */
            if (c->bytes > sizeof have || io->rd(io->pid, io->base + c->at, have, c->bytes) != 0 || memcmp(have, c->now, c->bytes))
                return;
            continue;
        }
        if (!at_launch(c, route))
            continue;
        const struct ng_patch_line *l = &line[k++];
        if (c->kind == NG_GT_VALUES || (t->calls_at >= c->at && t->calls_at < c->at + c->bytes))
            continue; /* the values are the player's, the counters and the context the code's */
        if (l->bytes > sizeof have || io->rd(io->pid, io->base + l->at, have, l->bytes) != 0 || memcmp(have, l->now, l->bytes))
            return;
    }
    for (unsigned r = 0; r < t->rows; r++)
        if (io->rd(io->pid, io->base + t->row[r].word, &S.last[r], t->row[r].bytes) != 0)
            return;
    memcpy(S.prev, S.last, sizeof S.prev);
    io->rd(io->pid, io->base + t->calls_at, &S.calls, 4);
    S.calls_seen = S.calls;
    S.tab = t;
    S.route = route;
    S.code_at = at;
    S.added = 1;
    snprintf(S.why, sizeof S.why, "put in by an earlier run of the loader");
    if (route == 2) {
        S.graphics = NG_GR_ON;
        S.graphics_calls = S.calls;
        S.graphics_used = ~0u;
        snprintf(S.graphics_why, sizeof S.graphics_why, "on: an earlier run of the loader put the game's Graphics rows in");
    } else if (route == 0 && NG_SW(&S.cfg, menu_graphics)) {
        S.graphics = NG_GR_WAIT;
        snprintf(S.graphics_why, sizeof S.graphics_why, "waiting: the game's row pool was not read yet");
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
        if (S.io.rd(S.io.pid, S.io.base + t->row[r].word, &now[r], t->row[r].bytes) != 0)
            return -1;
    if (!hook_answers(t))
        return -1;
    int differed = 0;
    for (unsigned r = 0; r < t->rows; r++) {
        const struct ng_gametab_row *row = &t->row[r];
        const uint32_t want = to_row(row, *field((struct ng_cfg *)cfg, row));
        if (now[r] != want) {
            differed++;
            S.io.wr(S.io.pid, S.io.base + row->word, &want, row->bytes);
        }
        S.last[r] = S.prev[r] = want;
    }
    return differed;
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
    S.io.rd(S.io.pid, S.io.base + t->tabs_at, &S.tabs, 4);
    if (calls == S.calls_seen && calls != 0)
        return NG_GT_POLL_BUILT; /* built, and not again since the last look */
    /* not built yet, or built again since the last look: the rows get the settings */
    if (push_rows(t, &S.cfg) < 0) {
        S.closing++;
        forget_pending();
        return NG_GT_POLL_REFUSED;
    }
    /* built again before a changed row's second read: the settings went back in and that change is lost (the simple
     * rule: the page's build wins); status.txt counts it */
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
    for (char *p = in; *p;) {
        char *end = strchr(p, '\n');
        const size_t len = end ? (size_t)(end - p) + 1 : strlen(p);
        const char *q = p;
        while (*q == ' ' || *q == '\t')
            q++;
        int hit = -1;
        for (unsigned r = 0; r < t->rows && hit < 0; r++) {
            const size_t k = strlen(t->row[r].name);
            if (changed[r] && !strncmp(q, t->row[r].name, k) && (q[k] == '=' || q[k] == ' ' || q[k] == '\t'))
                hit = (int)r;
        }
        int w;
        if (hit >= 0) {
            w = snprintf(out + o, sizeof out - o, "%s=%d\n", t->row[hit].name, (int)*field((struct ng_cfg *)cfg, &t->row[hit]));
            done[hit] = 1;
        } else
            w = snprintf(out + o, sizeof out - o, "%.*s%s", (int)len, p, end ? "" : "\n");
        if (w < 0 || (size_t)w >= sizeof out - o)
            return -1;
        o += (size_t)w;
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

/* FGNG's page words back to FGNG's own page (the game's structure stays off the page: that only leaves rows out) */
static void graphics_off(const struct ng_gametab *t)
{
    unsigned failed = 0;
    for (unsigned p = 0; p < t->pages; p++) {
        uint32_t w = 0;
        if (S.io.rd(S.io.pid, S.io.base + t->page_at[p], &w, 4) == 0 && w == t->page_own)
            continue;
        failed += S.io.wr(S.io.pid, S.io.base + t->page_at[p], &t->page_own, 4) != 0;
    }
    S.route = 0;
    if (failed)
        { /* added behind the text: the buffer may not be its own %s source */
            const size_t had = strlen(S.graphics_why);
            snprintf(S.graphics_why + had, sizeof S.graphics_why - had, "; %u of FGNG's page words could not be written back",
                     failed);
        }
}

/* the Settings menu is closed and the pool has room: the game's structure leaves the page, then FGNG's page words get
 * the Graphics page. In that order, a page the game builds while the words change never takes more rows than with
 * all of them changed. Every word is read first and must be as the launch left it (or, for the game's own words,
 * already NG's); a game that stops answering in between leaves everything for a later tick */
static void graphics_on(const struct ng_gametab *t)
{
    uint8_t now[16];
    uint32_t w[3 * NG_GT_ROWS];
    if (t->pages > sizeof w / sizeof w[0]) {
        S.graphics = NG_GR_REFUSED;
        GR_WHY("refused: more page words than the loader takes");
        return;
    }
    memset(w, 0, sizeof w);
    int game_ok = 1;
    if (!hook_answers(t))
        return;
    for (unsigned i = 0; i < t->chunks; i++) {
        const struct ng_gametab_chunk *c = &t->chunk[i];
        if (c->route != NG_GT_GRAPHICS)
            continue;
        memset(now, 0, sizeof now);
        if (c->kind != NG_GT_GAME || !c->was || c->bytes > sizeof now || S.io.rd(S.io.pid, S.io.base + c->at, now, c->bytes) != 0)
            return;
        game_ok &= !memcmp(now, c->was, c->bytes) || !memcmp(now, c->now, c->bytes);
    }
    for (unsigned p = 0; p < t->pages; p++)
        if (S.io.rd(S.io.pid, S.io.base + t->page_at[p], &w[p], 4) != 0)
            return;
    if (!hook_answers(t))
        return; /* the reads may be an empty copy */
    if (!game_ok) {
        S.graphics = NG_GR_REFUSED;
        GR_WHY("refused: the game's words that take its first Graphics structure off the page hold neither the game's "
               "bytes nor NG's (another mod?)");
        return;
    }
    for (unsigned p = 0; p < t->pages; p++)
        if (w[p] != t->page_own) {
            S.graphics = NG_GR_REFUSED;
            GR_WHY("refused: FGNG's page word at %#x holds %#x, not FGNG's page", t->page_at[p], w[p]);
            return;
        }
    for (unsigned i = 0; i < t->chunks; i++) {
        const struct ng_gametab_chunk *c = &t->chunk[i];
        if (c->route != NG_GT_GRAPHICS)
            continue;
        if (S.io.wr(S.io.pid, S.io.base + c->at, c->now, c->bytes) != 0) {
            S.graphics = NG_GR_REFUSED;
            GR_WHY("refused: the game's word at %#x could not be written", c->at);
            return;
        }
    }
    for (unsigned p = 0; p < t->pages; p++)
        if (S.io.wr(S.io.pid, S.io.base + t->page_at[p], &t->page_graphics, 4) != 0) {
            S.graphics = NG_GR_REFUSED;
            GR_WHY("refused: FGNG's page word at %#x could not be written", t->page_at[p]);
            graphics_off(t);
            return;
        }
    S.route = 2;
    S.graphics = NG_GR_ON;
    S.graphics_calls = S.calls;
    S.graphics_used = ~0u;
    GR_WHY("on: the game's Graphics rows are in the FGNG tab (the game's row pool holds %u rows; FGNG's %u and the "
           "Graphics rows' %u at most)", S.pool_rows, t->rows, t->graphics_rows);
}

/* Once a tick, after a poll that found the game alive: the pool for status.txt; the Graphics rows turned on when the
 * pool has room, or checked after each build of FGNG's page */
static void graphics_step(const struct ng_gametab *t)
{
    pool_look(t);
    if (S.graphics == NG_GR_ON) {
        if (S.calls == S.graphics_calls || S.pool_state != 2)
            return;
        /* built since the last look: the pool now holds FGNG's page (or the tab the player went on to) */
        S.graphics_calls = S.calls;
        S.graphics_used = S.pool_used;
        const uint32_t most = t->rows + t->graphics_rows;
        if (S.pool_used > most) {
            S.graphics = NG_GR_TURNED_OFF;
            GR_WHY("turned off: right after a build of FGNG's page %u rows of the game's row pool were in use, more than "
                   "the %u counted (FGNG's %u and the Graphics rows' %u): the tab has FGNG's own page again",
                   S.pool_used, most, t->rows, t->graphics_rows);
            graphics_off(t);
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
    const uint32_t need = t->rows + t->graphics_rows + t->graphics_margin;
    if (S.pool_rows < need) {
        S.graphics = NG_GR_REFUSED;
        GR_WHY("refused: the game's row pool holds %u rows; FGNG's %u, the Graphics rows' %u at most and %u kept free "
               "need %u", S.pool_rows, t->rows, t->graphics_rows, t->graphics_margin, need);
        return;
    }
    if (S.pool_used) {
        GR_WHY("waiting for the Settings menu to close (%u rows of the game's row pool in use)", S.pool_used);
        return;
    }
    graphics_on(t);
}

#undef GR_WHY

int ng_gametab_tick(struct ng_cfg *cfg)
{
    const struct ng_gametab *t = S.tab;
    if (!S.added || !t)
        return 0;
    S.cfg = *cfg; /* what main's tick read from settings.txt */
    const enum ng_gametab_poll_result polled = ng_gametab_poll();
    if (polled == NG_GT_POLL_SETTINGS || polled == NG_GT_POLL_BUILT)
        graphics_step(t);
    if (polled != NG_GT_POLL_BUILT)
        return 0; /* the page was not built yet, or built again: the rows got the settings, nothing is the player's;
                   * or the game did not answer as a live one: nothing more is read from it */
    uint8_t changed[NG_GT_ROWS] = { 0 };
    int any = 0;
    uint32_t now[NG_GT_ROWS];
    for (unsigned r = 0; r < t->rows; r++) {
        now[r] = 0;
        if (S.io.rd(S.io.pid, S.io.base + t->row[r].word, &now[r], t->row[r].bytes) != 0) {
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
            if (now[r] != S.last[r] && (now[r] < (uint32_t)t->row[r].min || now[r] > (uint32_t)t->row[r].max)) {
                S.closing++;
                forget_pending();
                return 0;
            }
        for (unsigned r = 0; r < t->rows; r++) {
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
        if (want != w && S.io.wr(S.io.pid, S.io.base + row->word, &want, row->bytes) == 0) { /* changed in settings.txt */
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
        char where[128];
        if (S.route == 1)
            snprintf(where, sizeof where, "on the game's Display tab (menu_page=1)");
        else if (S.route == 2)
            snprintf(where, sizeof where, "in its own tab \"%s\" with the game's Graphics rows (menu_graphics=1)", S.tab->tab_title);
        else
            snprintf(where, sizeof where, "in its own tab \"%s\"", S.tab->tab_title);
        n = snprintf(out, cap,
                     "game_menu=added: section \"%s\" %s of the game's Settings menu, %u rows, code at %#x (%s)\n"
                     "game_menu_game=FGNG's page built %u time%s, tab added %u time%s\n"
                     "game_menu_changes=%u from the menu, %u from settings.txt%s\n"
                     "game_menu_refused=%u looks the game did not answer as a live one (the game was closing: page counter "
                     "dropped, FGNG's hook gone, or a row held a value its widget cannot give), %u ticks with more than 2 "
                     "rows changed at once (left for one tick), %u menu changes lost to a page rebuild (the settings went "
                     "back in)\n",
                     S.tab->section_title, where, S.tab->rows, S.code_at, S.why, S.calls, S.calls == 1 ? "" : "s", S.tabs,
                     S.tabs == 1 ? "" : "s", S.from_menu, S.from_file, S.file_failed ? "; settings.txt could NOT be written" : "",
                     S.closing, S.too_many, S.lost);
        int m = 0;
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
            if (S.graphics == NG_GR_OFF)
                m = snprintf(out + n, cap - (size_t)n, "game_menu_graphics=off (menu_graphics=0)\n");
            else if (S.graphics == NG_GR_ON && S.graphics_used != ~0u)
                m = snprintf(out + n, cap - (size_t)n, "game_menu_graphics=%s; %u rows of the pool were in use right after the "
                             "last build of FGNG's page\n", S.graphics_why, S.graphics_used);
            else
                m = snprintf(out + n, cap - (size_t)n, "game_menu_graphics=%s\n", S.graphics_why);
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
