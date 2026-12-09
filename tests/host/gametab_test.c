/* gametab_test.c - host test of FGNG's rows in the game's Settings menu (loader/gametab.c with the generated
 * games/gta6/gametab_gen.c) against a stand-in game in memory: the pieces go in all or none, the code goes where the
 * padding has room and leaves NG's own two pieces their places, the texts are there before anything can ask for
 * them, the rows start with the settings, nothing is read from them before the game built FGNG's page or right after
 * it built it again, a row changed in the menu reaches the settings and settings.txt (other lines kept), a change of
 * settings.txt reaches the row, and every refusal leaves the game as it was. SPDX-License-Identifier: GPL-3.0-or-later
 *
 *   gametab_test <scratch dir>
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "../../common/ng_switch.h"
#include "../../loader/gametab.h"
#include "../../loader/patch.h"
#include "../../loader/place.h"

static int fails;
#define EXPECT(cond) \
    do { \
        if (!(cond)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            fails++; \
        } \
    } while (0)

extern const struct ng_game ng_game_gta6;
extern const struct ng_gametab ng_gametab_gta6;
static const struct ng_gametab *const T = &ng_gametab_gta6;
static const struct ng_game *const G = &ng_game_gta6;

#define GAME_BASE 0x800000000ull
#define STUB_BYTES 1916u  /* NG's flip piece and the upscaler's, as big as in the console's dump */
#define APPLY_BYTES 412u
#define TEXT_SITE 0x1f6b340u
#define TAB_SITE 0x51d207eu
#define REG_SITE 0x52bf070u
static uint8_t *mem, *pad_was;
static uint32_t mem_bytes, fail_lo, fail_hi;
static int fail_left; /* writes into [fail_lo, fail_hi) that fail */
static int empty_reads; /* a game whose memory is going: a read says done and leaves the buffer as it was */
static unsigned empty_after; /* not 0: the reads come back empty from this many reads on (the game goes mid-poll) */
static unsigned reads, writes; /* every read and every write that was done */

static int rd(pid_t pid, uint64_t at, void *buf, size_t n)
{
    (void)pid;
    reads++;
    if (empty_after && !--empty_after)
        empty_reads = 1;
    if (at < GAME_BASE || at - GAME_BASE + n > mem_bytes)
        return -1;
    if (!empty_reads)
        memcpy(buf, mem + (at - GAME_BASE), n);
    return 0;
}

static int wr(pid_t pid, uint64_t at, const void *buf, size_t n)
{
    (void)pid;
    if (at < GAME_BASE || at - GAME_BASE + n > mem_bytes)
        return -1;
    const uint32_t off = (uint32_t)(at - GAME_BASE);
    if (fail_left && off < fail_hi && fail_lo < off + n) {
        fail_left--;
        mem[off] ^= 0xff; /* half in */
        return -1;
    }
    memcpy(mem + off, buf, n);
    writes++;
    return 0;
}

static const struct ng_patch_io io = { 1, GAME_BASE, rd, wr };
static char dir[512], settings[600];

static const struct ng_gametab_chunk *chunk_at(uint32_t at)
{
    for (unsigned i = 0; i < T->chunks; i++)
        if (T->chunk[i].at == at)
            return &T->chunk[i];
    return NULL;
}

/* the game as it ships, with NG's launch piece in the padding as the launch leaves it before the rows */
static void fresh_game(void)
{
    memset(mem, 0, mem_bytes);
    for (unsigned i = 0; i < T->chunks; i++)
        if (T->chunk[i].was)
            memcpy(mem + T->chunk[i].at, T->chunk[i].was, T->chunk[i].bytes);
    memset(mem + 0x8f69300, 0x55, 0x4c0); /* the launch piece (0x8f69300..0x8f697c0 in the dump) */
    memcpy(pad_was, mem + G->pad_lo, G->pad_hi - G->pad_lo);
    fail_lo = fail_hi = 0, fail_left = 0;
}

static int as_shipped(void)
{
    for (unsigned i = 0; i < T->chunks; i++) {
        const struct ng_gametab_chunk *c = &T->chunk[i];
        if (c->kind == NG_GT_CODE)
            continue;
        for (uint32_t k = 0; k < c->bytes; k++)
            if (mem[c->at + k] != (c->was ? c->was[k] : 0))
                return 0;
    }
    return !memcmp(pad_was, mem + G->pad_lo, G->pad_hi - G->pad_lo);
}

static const struct ng_gametab_row *row(const char *name)
{
    for (unsigned i = 0; i < T->rows; i++)
        if (!strcmp(T->row[i].name, name))
            return &T->row[i];
    printf("FAIL: no row %s\n", name);
    fails++;
    return &T->row[0];
}

static uint32_t word(const char *name)
{
    const struct ng_gametab_row *r = row(name);
    uint32_t w = 0;
    memcpy(&w, mem + r->word, r->bytes);
    return w;
}

static void set_word(const char *name, uint32_t w)
{
    const struct ng_gametab_row *r = row(name);
    memcpy(mem + r->word, &w, r->bytes);
}

static uint64_t q(uint64_t at)
{
    uint64_t v;
    memcpy(&v, mem + (at >= GAME_BASE ? at - GAME_BASE : at), 8);
    return v;
}

static uint32_t u32(uint32_t at)
{
    uint32_t v;
    memcpy(&v, mem + at, 4);
    return v;
}

/* the game builds FGNG's page n more times (what the register piece counts) */
static void built(uint32_t n)
{
    const uint32_t c = u32(T->calls_at) + n;
    memcpy(mem + T->calls_at, &c, 4);
}

static void put_file(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

/* `line` is a whole line of the file */
static int file_has(const char *path, const char *line)
{
    static char text[8192];
    FILE *f = fopen(path, "r");
    if (!f)
        return 0;
    text[0] = '\n';
    const size_t n = fread(text + 1, 1, sizeof text - 3, f);
    fclose(f);
    text[n + 1] = '\n', text[n + 2] = 0;
    char want[128];
    snprintf(want, sizeof want, "\n%s\n", line);
    return strstr(text, want) != NULL;
}

/* the text piece as the game meets it: the object for a key, or 0 when it goes on to the game's own lookup */
static uint64_t text_object(uint32_t key)
{
    for (unsigned i = 0; i < T->texts; i++)
        if (u32(T->keys_at + 4 * i) == key)
            return GAME_BASE + T->objects_at + 16 * i;
    return 0;
}

static uint32_t joaat(const char *s)
{
    uint32_t h = 0;
    for (; *s; s++) {
        h += (uint8_t)*s;
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    return h + (h << 15);
}

/* where the probe puts NG's two pieces in the padding as it is now */
static void probe_places(uint32_t *stub, uint32_t *apply)
{
    const uint32_t n = G->pad_hi - G->pad_lo;
    uint8_t *pad = malloc(n);
    memcpy(pad, mem + G->pad_lo, n);
    ng_patch_mark_pad(G, pad, STUB_BYTES);
    *stub = ng_place(G, pad, STUB_BYTES);
    *apply = 0;
    if (*stub) {
        memset(pad + (*stub - G->pad_lo), 0xcc, STUB_BYTES);
        *apply = ng_place(G, pad, APPLY_BYTES);
    }
    free(pad);
}

/* every piece in, for code at `at` and the given page; the tab hook only with `tab` */
static void check_pieces(uint32_t at, uint32_t page, int tab)
{
    const int64_t moved = (int64_t)at - T->code_origin;
    for (unsigned i = 0; i < T->chunks; i++) {
        const struct ng_gametab_chunk *c = &T->chunk[i];
        if (c->kind == NG_GT_VALUES || c->kind == NG_GT_GAME)
            continue; /* the game's own words: game_words() */
        static uint8_t want[4096];
        memcpy(want, c->now, c->bytes);
        for (unsigned k = 0; k < c->ptr_count; k++) {
            uint64_t v;
            memcpy(&v, want + c->ptrs[k], 8);
            v += GAME_BASE;
            memcpy(want + c->ptrs[k], &v, 8);
        }
        for (unsigned k = 0; k < c->cptr_count; k++) {
            uint64_t v;
            memcpy(&v, want + c->cptrs[k], 8);
            v += GAME_BASE + (uint64_t)moved;
            memcpy(want + c->cptrs[k], &v, 8);
            EXPECT(v >= GAME_BASE + at && v < GAME_BASE + at + T->code_bytes); /* into the code where it is */
        }
        for (unsigned p = 0; p < T->pages; p++)
            if (c->kind == NG_GT_DATA && T->page_at[p] >= c->at && T->page_at[p] < c->at + c->bytes)
                memcpy(want + (T->page_at[p] - c->at), &page, 4);
        if (c->kind == NG_GT_CODE) {
            EXPECT(c->rel_count > 0);
            for (unsigned k = 0; k < c->rel_count; k++) {
                int32_t v; /* each rel32 still reaches the same place outside the code */
                memcpy(&v, want + c->rels[k], 4);
                const int64_t to = (int64_t)c->at + c->rels[k] + 4 + v;
                int32_t got;
                memcpy(&got, mem + at + c->rels[k], 4);
                EXPECT((int64_t)at + c->rels[k] + 4 + got == to);
                memcpy(want + c->rels[k], &got, 4);
            }
            EXPECT(!memcmp(mem + at, want, c->bytes));
            continue;
        }
        if (c->kind == NG_GT_HOOK) {
            if (c->route == NG_GT_OWN_TAB && !tab) {
                EXPECT(!memcmp(mem + c->at, c->was, c->bytes)); /* the tab site stays the game's */
                continue;
            }
            int32_t rel, got;
            memcpy(&rel, c->now + 1, 4);
            memcpy(&got, mem + c->at + 1, 4);
            EXPECT((int64_t)got == rel + moved);
            const uint32_t to = c->at + 5 + (uint32_t)got;
            EXPECT(to >= at && to < at + T->code_bytes);
            memcpy(want + 1, &got, 4);
        }
        EXPECT(!memcmp(mem + c->at, want, c->bytes));
    }
}

/* every game word NG changes for the second tab on `route` holds NG's bytes (ng = 1) or the game's (ng = 0) */
static int game_words(int route, int ng)
{
    int n = 0, ok = 1;
    for (unsigned i = 0; i < T->chunks; i++) {
        const struct ng_gametab_chunk *c = &T->chunk[i];
        if (c->kind != NG_GT_GAME || c->route != route)
            continue;
        n++;
        ok &= c->was && !memcmp(mem + c->at, ng ? c->now : c->was, c->bytes);
    }
    return n > 0 && ok;
}

/* every page word holds `page` */
static int pages_are(uint32_t page)
{
    for (unsigned p = 0; p < T->pages; p++)
        if (u32(T->page_at[p]) != page)
            return 0;
    return 1;
}

/* the code's words for the second tab: GTAB, builds of the Graphics page, the page built last, second tabs added */
static uint32_t gword(unsigned i)
{
    return u32(T->gwords_at + 4 * i);
}

static void set_gword(unsigned i, uint32_t v)
{
    memcpy(mem + T->gwords_at + 4 * i, &v, 4);
}

/* the game's row pool, as the game makes it: {+0 storage, +8 row size, +0xC rows, +0x10 in use, ..., +0x28 mark} */
#define POOL_AT 0xe7c8800u
static void pool(uint32_t rows, uint32_t used, uint32_t size, uint32_t mark)
{
    const uint64_t at = GAME_BASE + POOL_AT;
    memset(mem + POOL_AT, 0, 0x30);
    memcpy(mem + T->pool_at, &at, 8);
    memcpy(mem + POOL_AT + 0x08, &size, 4);
    memcpy(mem + POOL_AT + 0x0C, &rows, 4);
    memcpy(mem + POOL_AT + 0x10, &used, 4);
    memcpy(mem + POOL_AT + 0x28, &mark, 4);
}

static void no_pool(void)
{
    memset(mem + T->pool_at, 0, 8);
    memset(mem + POOL_AT, 0, 0x30);
}

static void happy_path(void)
{
    struct ng_cfg cfg;
    ng_cfg_defaults(&cfg);
    cfg.enabled = 1, cfg.sharpen = 40, cfg.fov = 120, cfg.generator = 1, cfg.queue = 3;
    put_file(settings, "# my settings\nenabled=1\nsharpen=40\nfov=120\nsomething_new=7\ngenerator=1\nqueue=3");
    fresh_game();
    ng_patch_prepare(&cfg, NULL, NULL, NULL, NULL);
    uint32_t stub0, apply0;
    probe_places(&stub0, &apply0);
    EXPECT(stub0 && apply0);
    ng_gametab_prepare(&cfg, settings);
    ng_gametab_launch(G, &io, STUB_BYTES, APPLY_BYTES);
    EXPECT(ng_gametab_added());
    const uint32_t at = ng_gametab_code_at();
    EXPECT(at >= G->pad_lo && at + T->code_bytes <= G->pad_hi && at % NG_PLACE_ALIGN == 0);
    check_pieces(at, T->page_own, 1);
    /* the probe still finds its two places, the same as without the rows */
    uint32_t stub1, apply1;
    probe_places(&stub1, &apply1);
    EXPECT(stub1 == stub0 && apply1 == apply0);
    EXPECT(at + T->code_bytes <= stub0 || at >= stub0 + STUB_BYTES);
    EXPECT(at + T->code_bytes <= apply0 || at >= apply0 + APPLY_BYTES);

    /* the texts are in before anything can ask: tabs, section, every row's title and description, as NG's objects */
    const uint64_t tab = text_object(joaat("ng_tab")), sec = text_object(joaat("ng_sec_fgng"));
    EXPECT(tab && sec && text_object(joaat("ng_sharpen")) && text_object(joaat("ng_sharpen_desc")) && !text_object(0x12345678));
    EXPECT(tab && !strcmp((const char *)mem + (q(tab + 8) - GAME_BASE), "FGNG"));
    EXPECT(sec && !strcmp((const char *)mem + (q(sec + 8) - GAME_BASE), "FGNG Settings"));
    const uint64_t tab2 = text_object(joaat("ng_tab_graphics")); /* the second tab's title, there before it is turned on */
    EXPECT(tab2 && !strcmp((const char *)mem + (q(tab2 + 8) - GAME_BASE), "FGNG Graphics"));
    unsigned options = 0; /* a row on a borrowed list has a text for each option, under the list's own keys */
    for (unsigned i = 0; i < T->rows; i++)
        options += T->row[i].list ? (unsigned)(T->row[i].max - T->row[i].min + 1) : 0;
    EXPECT(T->list_texts == options && T->texts == 3 + 2 * T->rows + options);
    for (unsigned i = 0; i < T->texts; i++) { /* each object's table: 8 entries, all NG's code */
        const uint64_t vt = q(GAME_BASE + T->objects_at + 16 * i);
        for (int s = 0; s < 8; s++)
            EXPECT(q(vt + 8 * s) >= GAME_BASE + at && q(vt + 8 * s) < GAME_BASE + at + T->code_bytes);
    }

    /* each row block points at its value word; the rows start with the settings */
    for (unsigned i = 0; i < T->rows; i++) {
        int found = 0;
        for (unsigned c = 0; c < T->chunks; c++)
            for (uint32_t b = T->chunk[c].at; T->chunk[c].kind == NG_GT_DATA && b + 0x68 <= T->chunk[c].at + T->chunk[c].bytes; b += 8)
                found += q(b) == GAME_BASE + b + 0x18 && q(b + 0x10) == GAME_BASE + T->row[i].word;
        EXPECT(found == 1);
    }
    EXPECT(word("enabled") == 1 && word("sharpen") == 40 && word("generator") == 1 && word("queue") == 3);
    EXPECT(word("fov") == 2); /* 0, 110, 120, ... : row value 2 */
    EXPECT(word("color") == 0 && word("no_blur") == 1);

    /* nothing is read from the rows before the game built FGNG's page: the game writing them changes nothing */
    set_word("enabled", 0);
    set_word("sharpen", 0);
    set_word("queue", 0);
    ng_gametab_poll();
    EXPECT(word("enabled") == 1 && word("sharpen") == 40 && word("queue") == 3);
    set_word("enabled", 0);
    EXPECT(ng_gametab_tick(&cfg) == 0 && cfg.enabled == 1 && word("enabled") == 1);
    EXPECT(file_has(settings, "enabled=1") && file_has(settings, "sharpen=40") && !file_has(settings, "queue=1"));
    /* the page is built: the look right after it still only writes the settings in */
    built(1);
    set_word("sharpen", 0);
    EXPECT(ng_gametab_tick(&cfg) == 0 && cfg.sharpen == 40 && word("sharpen") == 40);

    /* a row changed in the menu: taken on the second tick that reads it, into the settings and settings.txt, every
     * other line kept */
    set_word("sharpen", 68);
    EXPECT(ng_gametab_tick(&cfg) == 0 && cfg.sharpen == 40 && word("sharpen") == 68 && file_has(settings, "sharpen=40"));
    EXPECT(ng_gametab_tick(&cfg) == 1 && cfg.sharpen == 68);
    EXPECT(file_has(settings, "sharpen=68") && file_has(settings, "# my settings") && file_has(settings, "something_new=7") &&
           file_has(settings, "fov=120") && !file_has(settings, "sharpen=40"));
    set_word("fov", 4); /* two rows at once are still the player's */
    set_word("enabled", 0);
    EXPECT(ng_gametab_tick(&cfg) == 0 && cfg.fov == 120 && cfg.enabled == 1);
    EXPECT(ng_gametab_tick(&cfg) == 1 && cfg.fov == 140 && cfg.enabled == 0);
    EXPECT(file_has(settings, "fov=140") && file_has(settings, "enabled=0") && file_has(settings, "queue=3"));
    set_word("color", 2); /* not in the file yet: added */
    EXPECT(ng_gametab_tick(&cfg) == 0 && cfg.color == 0 && !file_has(settings, "color=2"));
    EXPECT(ng_gametab_tick(&cfg) == 1 && cfg.color == 2 && file_has(settings, "color=2"));
    /* a value the row's widget cannot give is not the player's: nothing is taken, nothing written into the game */
    const uint32_t sharpen_was = word("sharpen");
    set_word("sharpen", 250);
    set_word("color", 1);
    EXPECT(ng_gametab_tick(&cfg) == 0 && cfg.sharpen == (int32_t)sharpen_was && cfg.color == 2 && word("sharpen") == 250);
    EXPECT(file_has(settings, "color=2"));
    set_word("sharpen", sharpen_was);
    set_word("color", 2);
    /* a game that is closing reads as zeros (queue's row starts at 1): settings.txt keeps the player's values */
    {
        uint32_t keep[64];
        EXPECT(T->rows <= 64);
        for (unsigned i = 0; i < T->rows; i++) {
            keep[i] = word(T->row[i].name);
            set_word(T->row[i].name, 0);
        }
        EXPECT(ng_gametab_tick(&cfg) == 0 && cfg.queue == 3 && cfg.fov == 140 && file_has(settings, "queue=3") &&
               file_has(settings, "fov=140") && !file_has(settings, "queue=1"));
        for (unsigned i = 0; i < T->rows; i++)
            set_word(T->row[i].name, keep[i]);
    }
    /* nothing changed: nothing written */
    EXPECT(ng_gametab_tick(&cfg) == 0);
    /* settings.txt changed from outside (main's tick read it into cfg): the row follows */
    cfg.scenes = 2, cfg.weather = 1, cfg.fov = 110;
    EXPECT(ng_gametab_tick(&cfg) == 0 && word("scenes") == 2 && word("weather") == 1 && word("fov") == 1);
    EXPECT(cfg.scenes == 2 && cfg.fov == 110);
    cfg.fov = 115; /* not a value the row has: the row shows 0 and the setting is left alone */
    EXPECT(ng_gametab_tick(&cfg) == 0 && word("fov") == 0 && cfg.fov == 115);
    EXPECT(ng_gametab_tick(&cfg) == 0 && cfg.fov == 115);
    cfg.fov = 110;
    EXPECT(ng_gametab_tick(&cfg) == 0 && word("fov") == 1);

    /* the page built again (another tab and back): what the game wrote then is not the player's */
    built(1);
    set_word("color", 0);
    set_word("queue", 0);
    EXPECT(ng_gametab_tick(&cfg) == 0 && cfg.color == 2 && cfg.queue == 3 && word("color") == 2 && word("queue") == 3);
    EXPECT(file_has(settings, "color=2") && file_has(settings, "queue=3"));

    char status[1024];
    ng_gametab_status(status, sizeof status);
    EXPECT(strstr(status, "game_menu=added: section \"FGNG Settings\" in its own tab \"FGNG\"") &&
           strstr(status, "page built 2 times") && strstr(status, "4 from the menu"));
    EXPECT(strstr(status, "game_menu_refused=2 looks the game did not answer as a live one") &&
           strstr(status, " 0 ticks with more than 2 rows") && strstr(status, " 0 menu changes lost"));
    EXPECT(options ? strstr(status, "game_menu_lists=") && !strstr(status, "game_menu_lists=none")
                   : strstr(status, "game_menu_lists=none: named rows show a number") != NULL);

    /* the loader sent again while the game runs: it takes the rows over where they are, writes nothing new */
    ng_gametab_attach(G, &io);
    EXPECT(ng_gametab_added() && ng_gametab_code_at() == at);
    cfg.sharpen = 10;
    EXPECT(ng_gametab_tick(&cfg) == 0 && word("sharpen") == 10);
    set_word("sharpen", 12); /* and a menu change after it still reaches settings.txt */
    EXPECT(ng_gametab_tick(&cfg) == 0 && cfg.sharpen == 10);
    EXPECT(ng_gametab_tick(&cfg) == 1 && cfg.sharpen == 12 && file_has(settings, "sharpen=12") && file_has(settings, "# my settings"));

    /* a value seen on one tick only is not taken, and a row that goes back to its value starts over */
    set_word("sharpen", 30);
    EXPECT(ng_gametab_tick(&cfg) == 0 && cfg.sharpen == 12);
    set_word("sharpen", 12);
    EXPECT(ng_gametab_tick(&cfg) == 0 && cfg.sharpen == 12 && word("sharpen") == 12);
    set_word("sharpen", 30);
    EXPECT(ng_gametab_tick(&cfg) == 0 && cfg.sharpen == 12);
    set_word("sharpen", 31); /* a different value on the next tick: still not settled */
    EXPECT(ng_gametab_tick(&cfg) == 0 && cfg.sharpen == 12);
    set_word("sharpen", 12);
    EXPECT(ng_gametab_tick(&cfg) == 0 && ng_gametab_tick(&cfg) == 0 && cfg.sharpen == 12 && file_has(settings, "sharpen=12"));

    /* 3 rows changed at once (each a value its widget can give) are not the player: the whole tick is left. Going
     * back before the next tick is 3 rows at once again; nothing is taken, nothing written into the game */
    set_word("sharpen", 50);
    set_word("color", 1);
    set_word("scenes", 1);
    EXPECT(ng_gametab_tick(&cfg) == 0);
    EXPECT(cfg.sharpen == 12 && cfg.color == 2 && cfg.scenes == 2 && word("sharpen") == 50 && word("color") == 1);
    EXPECT(file_has(settings, "sharpen=12") && file_has(settings, "color=2"));
    set_word("sharpen", 12);
    set_word("color", 2);
    set_word("scenes", 2);
    EXPECT(ng_gametab_tick(&cfg) == 0 && ng_gametab_tick(&cfg) == 0 && ng_gametab_tick(&cfg) == 0);
    EXPECT(cfg.sharpen == 12 && cfg.color == 2 && cfg.scenes == 2 && file_has(settings, "sharpen=12"));
    ng_gametab_status(status, sizeof status);
    EXPECT(strstr(status, "=0 looks the game did not answer") && strstr(status, " 2 ticks with more than 2 rows"));

    /* the page's counter drops to 0, or below the last look (the game's memory went): nothing is written into the rows */
    const uint32_t calls_was = u32(T->calls_at);
    EXPECT(calls_was >= 2);
    for (int k = 0; k < 2; k++) {
        const uint32_t calls = k ? calls_was - 1 : 0;
        memcpy(mem + T->calls_at, &calls, 4);
        set_word("queue", 0);
        set_word("sharpen", 77);
        ng_gametab_poll();
        EXPECT(word("queue") == 0 && word("sharpen") == 77);
        EXPECT(ng_gametab_tick(&cfg) == 0 && ng_gametab_tick(&cfg) == 0);
        EXPECT(word("queue") == 0 && word("sharpen") == 77 && cfg.queue == 3 && cfg.sharpen == 12);
        EXPECT(file_has(settings, "queue=3") && file_has(settings, "sharpen=12"));
    }
    ng_gametab_status(status, sizeof status);
    EXPECT(strstr(status, "=6 looks the game did not answer") && strstr(status, " 2 ticks with more than 2 rows") &&
           strstr(status, "page built 2 times"));
    /* the counter back where it was: the rows are as before, and nothing was the player's */
    memcpy(mem + T->calls_at, &calls_was, 4);
    set_word("queue", 3);
    set_word("sharpen", 12);
    EXPECT(ng_gametab_tick(&cfg) == 0 && ng_gametab_tick(&cfg) == 0 && cfg.sharpen == 12 && cfg.queue == 3);
}

/* the menu and settings.txt kept in step when it goes less plainly: a game whose memory goes before the page was
 * ever built, a refused look that ends the tick, changes on neighbouring ticks, 3 rows that keep their new values,
 * and the page built again over a change that waits for its second read */
static void menu_sync(void)
{
    struct ng_cfg cfg;
    char status[1024];
    ng_cfg_defaults(&cfg);
    cfg.sharpen = 12, cfg.color = 2, cfg.scenes = 2, cfg.queue = 3;
    put_file(settings, "sharpen=12\ncolor=2\nscenes=2\nqueue=3\n");
    fresh_game();
    ng_patch_prepare(&cfg, NULL, NULL, NULL, NULL);
    ng_gametab_prepare(&cfg, settings);
    ng_gametab_launch(G, &io, STUB_BYTES, APPLY_BYTES);
    EXPECT(ng_gametab_added());

    /* the page never built (both counters 0) and every read comes back empty: the zeros are not taken as rows that
     * differ, and nothing is written into the game, by the poll or by the tick */
    set_word("sharpen", 7);
    empty_reads = 1;
    writes = 0;
    EXPECT(ng_gametab_poll() == NG_GT_POLL_REFUSED);
    EXPECT(ng_gametab_tick(&cfg) == 0);
    empty_reads = 0;
    EXPECT(writes == 0 && word("sharpen") == 7);
    /* ... or FGNG's hook no longer jumps to its code: nothing written either */
    const uint8_t site_was = mem[TEXT_SITE];
    mem[TEXT_SITE] = 0;
    EXPECT(ng_gametab_poll() == NG_GT_POLL_REFUSED && writes == 0 && word("sharpen") == 7);
    mem[TEXT_SITE] = site_was;
    /* ... or the game goes after the poll's first look at the hook: the rows read empty, and so does the hook after
     * them: nothing written */
    empty_after = 4; /* the counter, the tab counter and the hook read as they are */
    EXPECT(ng_gametab_poll() == NG_GT_POLL_REFUSED && writes == 0 && word("sharpen") == 7);
    empty_reads = 0, empty_after = 0;
    /* the game answers: the rows get the settings */
    EXPECT(ng_gametab_poll() == NG_GT_POLL_SETTINGS && word("sharpen") == 12 && writes == 1);
    EXPECT(ng_gametab_poll() == NG_GT_POLL_SETTINGS && writes == 1); /* not built yet: still nothing taken */

    /* the page built; the look right after it gives the rows the settings */
    built(1);
    EXPECT(ng_gametab_tick(&cfg) == 0 && ng_gametab_poll() == NG_GT_POLL_BUILT);

    /* the counter drops: the tick ends at the poll's one read, nothing more is read from the game */
    const uint32_t calls_was = u32(T->calls_at), calls_none = 0;
    memcpy(mem + T->calls_at, &calls_none, 4);
    reads = 0;
    EXPECT(ng_gametab_tick(&cfg) == 0 && reads == 1);
    memcpy(mem + T->calls_at, &calls_was, 4);
    /* FGNG's hook gone while the page's counter stays: a changed row is not taken, nothing is written */
    mem[TEXT_SITE] = 0;
    set_word("sharpen", 55);
    writes = 0;
    EXPECT(ng_gametab_tick(&cfg) == 0 && ng_gametab_tick(&cfg) == 0 && ng_gametab_tick(&cfg) == 0);
    EXPECT(cfg.sharpen == 12 && writes == 0 && file_has(settings, "sharpen=12"));
    mem[TEXT_SITE] = site_was;
    set_word("sharpen", 12);

    /* two rows changed on one tick, a third before the next: each is taken on its second read, nothing is refused,
     * and a change of settings.txt after it still reaches its row */
    set_word("sharpen", 55);
    set_word("color", 1);
    EXPECT(ng_gametab_tick(&cfg) == 0 && cfg.sharpen == 12 && cfg.color == 2);
    set_word("scenes", 1);
    EXPECT(ng_gametab_tick(&cfg) == 1 && cfg.sharpen == 55 && cfg.color == 1 && cfg.scenes == 2);
    EXPECT(ng_gametab_tick(&cfg) == 1 && cfg.scenes == 1);
    EXPECT(file_has(settings, "sharpen=55") && file_has(settings, "color=1") && file_has(settings, "scenes=1"));
    cfg.queue = 2;
    EXPECT(ng_gametab_tick(&cfg) == 0 && word("queue") == 2 && cfg.queue == 2);
    EXPECT(ng_gametab_tick(&cfg) == 0 && cfg.queue == 2 && word("queue") == 2);
    ng_gametab_status(status, sizeof status);
    EXPECT(strstr(status, " 0 ticks with more than 2 rows") && strstr(status, "3 from the menu, 1 from settings.txt"));

    /* 3 rows changed at once that keep their new values: the tick is left, the next reads count from it, and they are
     * taken two ticks later (nothing stays refused) */
    set_word("sharpen", 20);
    set_word("color", 0);
    set_word("scenes", 0);
    EXPECT(ng_gametab_tick(&cfg) == 0 && ng_gametab_tick(&cfg) == 0 && cfg.sharpen == 55 && cfg.color == 1);
    EXPECT(ng_gametab_tick(&cfg) == 1 && cfg.sharpen == 20 && cfg.color == 0 && cfg.scenes == 0);
    EXPECT(file_has(settings, "sharpen=20") && file_has(settings, "color=0") && file_has(settings, "scenes=0"));
    ng_gametab_status(status, sizeof status);
    EXPECT(strstr(status, " 1 ticks with more than 2 rows"));

    /* the page built again while a change waits for its second read: the build wins (the settings go back in), the
     * change is counted as lost, and the same value set again starts over at its first read */
    set_word("sharpen", 33);
    EXPECT(ng_gametab_tick(&cfg) == 0 && cfg.sharpen == 20);
    built(1);
    EXPECT(ng_gametab_tick(&cfg) == 0 && cfg.sharpen == 20 && word("sharpen") == 20 && file_has(settings, "sharpen=20"));
    set_word("sharpen", 33);
    EXPECT(ng_gametab_tick(&cfg) == 0 && cfg.sharpen == 20);
    EXPECT(ng_gametab_tick(&cfg) == 1 && cfg.sharpen == 33 && file_has(settings, "sharpen=33"));
    ng_gametab_status(status, sizeof status);
    EXPECT(strstr(status, " 1 menu changes lost to a page rebuild") && strstr(status, "page built 2 times"));
    EXPECT(strstr(status, "game_menu_refused=8 looks the game did not answer"));
}

/* another mod in the padding: the code goes elsewhere, the probe's places stay as they would be */
static void other_padding(void)
{
    struct ng_cfg cfg;
    ng_cfg_defaults(&cfg);
    fresh_game();
    memset(mem + 0x8f6bac0, 0x90, 0x200); /* where the rows' code would go */
    memcpy(pad_was, mem + G->pad_lo, G->pad_hi - G->pad_lo);
    uint32_t stub0, apply0, stub1, apply1;
    probe_places(&stub0, &apply0);
    ng_gametab_prepare(&cfg, settings);
    ng_gametab_launch(G, &io, STUB_BYTES, APPLY_BYTES);
    if (ng_gametab_added()) {
        const uint32_t at = ng_gametab_code_at();
        EXPECT(at + T->code_bytes + NG_PLACE_MARGIN <= 0x8f6bac0 || at >= 0x8f6bcc0 + NG_PLACE_MARGIN);
        check_pieces(at, T->page_own, 1);
        probe_places(&stub1, &apply1);
        EXPECT(stub1 == stub0 && apply1 == apply0);
    } else {
        char status[512];
        ng_gametab_status(status, sizeof status);
        EXPECT(strstr(status, "no room") && as_shipped());
    }
}

static void display_route(void)
{
#ifdef NG_DEBUG_BUILD
    struct ng_cfg cfg;
    ng_cfg_defaults(&cfg);
    cfg.menu_page = 1;
    fresh_game();
    ng_patch_prepare(&cfg, NULL, NULL, NULL, NULL);
    ng_gametab_prepare(&cfg, settings);
    ng_gametab_launch(G, &io, STUB_BYTES, APPLY_BYTES);
    EXPECT(ng_gametab_added());
    check_pieces(ng_gametab_code_at(), T->page_display, 0);
    EXPECT(!memcmp(mem + TAB_SITE, chunk_at(TAB_SITE)->was, 7));
    char status[1024];
    ng_gametab_status(status, sizeof status);
    EXPECT(strstr(status, "on the game's Display tab"));
    /* taken over by a later run as the same layout */
    const uint32_t at = ng_gametab_code_at();
    ng_gametab_attach(G, &io);
    EXPECT(ng_gametab_added() && ng_gametab_code_at() == at);
    ng_gametab_status(status, sizeof status);
    EXPECT(strstr(status, "on the game's Display tab"));
#endif
}

/* the game builds `page` (what the register piece keeps), and `used` rows of the pool are in use after it */
static void page_built(uint32_t page, uint32_t rows, uint32_t used)
{
    if (page == T->page_graphics)
        set_gword(1, gword(1) + 1);
    set_gword(2, page);
    pool(rows, used, 0x90, 0x1ffff);
}

/* menu_graphics = 1: the second tab "FGNG Graphics". At the launch stop the patch for a larger pool goes in on its own,
 * only while the game has not made its pool. While the game runs the tab is turned on (GTAB = 1) only when the Settings
 * menu is closed and the pool has room: with room for the whole Graphics page the game's words stay as they ship, else
 * the game's first Graphics structure leaves the page first. A build of the Graphics page that takes more rows than
 * counted turns the tab off for the game's life (GTAB = 2); a later run of the loader takes the state over */
static void graphics_route(void)
{
    struct ng_cfg cfg;
    char status[3072], want[200];
    const uint32_t part = T->graphics_rows + T->graphics_margin, whole = T->graphics_rows_full + T->graphics_margin;
    const uint32_t grown = 80 * T->pool_grow_times;
    EXPECT(T->page_graphics == 0x7a62ca2d && T->pool_at == 0xafac7b0 && T->pool_row_bytes == 0x90 && T->pool_mark == 0x1ffff);
    EXPECT(T->graphics_rows >= 19 && part <= 80 && whole > 80 && whole <= grown); /* the console's pool: 80 rows (P2) */
    EXPECT(!strcmp(T->graphics_tab_title, "FGNG Graphics") && !strcmp(T->tab_title, "FGNG"));

    /* off by default: the pool is read for status.txt, nothing of the second tab is written */
    ng_cfg_defaults(&cfg);
    put_file(settings, "enabled=1\n");
    fresh_game();
    no_pool();
    ng_patch_prepare(&cfg, NULL, NULL, NULL, NULL);
    ng_gametab_prepare(&cfg, settings);
    ng_gametab_launch(G, &io, STUB_BYTES, APPLY_BYTES);
    EXPECT(ng_gametab_added() && game_words(NG_GT_CAPACITY, 0));
    pool(80, 0, 0x90, 0x1ffff);
    EXPECT(ng_gametab_tick(&cfg) == 0);
    EXPECT(pages_are(T->page_own) && game_words(NG_GT_GRAPHICS, 0) && gword(0) == 0);
    ng_gametab_status(status, sizeof status);
    EXPECT(strstr(status, "game_menu_graphics=off (menu_graphics=0)\n") && !strstr(status, "game_menu_pool_start="));
    EXPECT(strstr(status, "game_menu_pool=the game's row pool holds 80 rows, 0 in use at the last look, at most 0 seen"));

    /* on, and the pool not made yet at the stop: the larger pool's patch goes in, nothing else changes */
    cfg.menu_graphics = 1;
    fresh_game();
    no_pool();
    ng_gametab_prepare(&cfg, settings);
    ng_gametab_launch(G, &io, STUB_BYTES, APPLY_BYTES);
    EXPECT(ng_gametab_added());
    const uint32_t at = ng_gametab_code_at();
    check_pieces(at, T->page_own, 1);
    EXPECT(game_words(NG_GT_CAPACITY, 1) && game_words(NG_GT_GRAPHICS, 0) && gword(0) == 0);
    EXPECT(ng_gametab_tick(&cfg) == 0 && gword(0) == 0);
    ng_gametab_status(status, sizeof status);
    EXPECT(strstr(status, "game_menu_graphics=waiting: the game's row pool is not made yet"));
    EXPECT(strstr(status, "game_menu_pool_start=the pool was not made yet at NG's launch stop: the patch for a pool 3 times"));
    /* a pool that is not as NG reads it, or one in use (the Settings menu is open): still waiting */
    pool(grown, 0, 0x80, 0x1ffff);
    EXPECT(ng_gametab_tick(&cfg) == 0 && gword(0) == 0);
    ng_gametab_status(status, sizeof status);
    EXPECT(strstr(status, "waiting: the game's row pool is not as NG reads it (row size 0x80"));
    pool(grown, 21, 0x90, 0x1ffff);
    EXPECT(ng_gametab_tick(&cfg) == 0 && gword(0) == 0);
    ng_gametab_status(status, sizeof status);
    EXPECT(strstr(status, "waiting for the Settings menu to close (21 rows of the game's row pool in use)"));
    /* closed, and the game took the larger pool: the whole page, the game's words as they ship */
    pool(grown, 0, 0x90, 0x1ffff);
    EXPECT(ng_gametab_tick(&cfg) == 0 && gword(0) == 1);
    EXPECT(pages_are(T->page_own) && game_words(NG_GT_GRAPHICS, 0)); /* FGNG's tab keeps its own page */
    ng_gametab_status(status, sizeof status);
    EXPECT(strstr(status, "with a second tab \"FGNG Graphics\" for the game's Graphics page"));
    EXPECT(strstr(status, "game_menu_graphics=on: the tab \"FGNG Graphics\" shows the whole Graphics page"));
    /* the Graphics page built: its rows counted; another page built after it with more rows: not the Graphics page's */
    set_gword(3, 1);
    page_built(T->page_graphics, grown, T->graphics_rows_full);
    EXPECT(ng_gametab_tick(&cfg) == 0 && gword(0) == 1);
    page_built(0x1b243adf, grown, T->graphics_rows_full + 10);
    EXPECT(ng_gametab_tick(&cfg) == 0 && gword(0) == 1);
    ng_gametab_status(status, sizeof status);
    snprintf(want, sizeof want, "; the Graphics page built 1 time, the tab added 1 time, at most %u rows of the pool in use "
             "right after its builds", T->graphics_rows_full);
    EXPECT(strstr(status, want));
    /* FGNG's rows still go both ways */
    built(1);
    EXPECT(ng_gametab_tick(&cfg) == 0);
    EXPECT(ng_gametab_tick(&cfg) == 0);
    set_word("sharpen", 61);
    EXPECT(ng_gametab_tick(&cfg) == 0 && ng_gametab_tick(&cfg) == 1 && cfg.sharpen == 61);
    /* a later run of the loader takes it over */
    ng_gametab_attach(G, &io);
    EXPECT(ng_gametab_added() && ng_gametab_code_at() == at);
    ng_gametab_status(status, sizeof status);
    EXPECT(strstr(status, "game_menu_graphics=on: an earlier run of the loader turned the tab \"FGNG Graphics\" on (the whole"));
    EXPECT(strstr(status, "game_menu_pool_start=an earlier run of the loader put the patch for a larger pool in"));
    /* a build of the Graphics page that takes more rows than counted: off for the game's life, also for a later run */
    page_built(T->page_graphics, grown, T->graphics_rows_full + 1);
    EXPECT(ng_gametab_tick(&cfg) == 0 && gword(0) == 2);
    ng_gametab_status(status, sizeof status);
    EXPECT(strstr(status, "game_menu_graphics=turned off: right after a build of the Graphics page"));
    EXPECT(strstr(status, "in its own tab \"FGNG\" of the game's Settings menu") && !strstr(status, "with a second tab"));
    pool(grown, 0, 0x90, 0x1ffff);
    EXPECT(ng_gametab_tick(&cfg) == 0 && gword(0) == 2);
    ng_gametab_attach(G, &io);
    EXPECT(ng_gametab_added());
    pool(grown, 0, 0x90, 0x1ffff);
    EXPECT(ng_gametab_tick(&cfg) == 0 && gword(0) == 2);
    ng_gametab_status(status, sizeof status);
    EXPECT(strstr(status, "game_menu_graphics=turned off by an earlier run of the loader"));

    /* on, and the pool made before the stop with the game's 80 rows: no patch; the page without the first structure */
    fresh_game();
    pool(80, 0, 0x90, 0x1ffff);
    ng_gametab_prepare(&cfg, settings);
    ng_gametab_launch(G, &io, STUB_BYTES, APPLY_BYTES);
    EXPECT(ng_gametab_added() && game_words(NG_GT_CAPACITY, 0));
    ng_gametab_status(status, sizeof status);
    EXPECT(strstr(status, "game_menu_pool_start=the game had made its pool before NG's launch stop (80 rows): not changed"));
    EXPECT(ng_gametab_tick(&cfg) == 0 && gword(0) == 1 && game_words(NG_GT_GRAPHICS, 1) && pages_are(T->page_own));
    ng_gametab_status(status, sizeof status);
    EXPECT(strstr(status, "shows the Graphics page without the game's first Graphics structure"));
    page_built(T->page_graphics, 80, T->graphics_rows);
    EXPECT(ng_gametab_tick(&cfg) == 0 && gword(0) == 1); /* within the count */
    ng_gametab_attach(G, &io);
    ng_gametab_status(status, sizeof status);
    EXPECT(strstr(status, "turned the tab \"FGNG Graphics\" on (without the game's first Graphics structure)"));
    EXPECT(strstr(status, "game_menu_pool_start=the patch for a larger pool is not in this game"));
    page_built(T->page_graphics, 80, T->graphics_rows + 1);
    EXPECT(ng_gametab_tick(&cfg) == 0 && gword(0) == 2); /* the smaller count holds for it */
    /* menu_graphics = 0 while the tab is on: GTAB 0, the tab goes at the next opening */
    fresh_game();
    pool(80, 0, 0x90, 0x1ffff);
    ng_gametab_prepare(&cfg, settings);
    ng_gametab_launch(G, &io, STUB_BYTES, APPLY_BYTES);
    EXPECT(ng_gametab_tick(&cfg) == 0 && gword(0) == 1);
    cfg.menu_graphics = 0;
    EXPECT(ng_gametab_tick(&cfg) == 0 && gword(0) == 0);
    ng_gametab_status(status, sizeof status);
    EXPECT(strstr(status, "game_menu_graphics=off: menu_graphics=0; the tab \"FGNG Graphics\" goes at the next opening"));
    /* and on again in settings.txt while the game runs: no patch at that time, the tab when the menu is closed */
    cfg.menu_graphics = 1;
    EXPECT(ng_gametab_tick(&cfg) == 0 && gword(0) == 1 && game_words(NG_GT_CAPACITY, 0));

    /* a pool too small even without the first structure: refused, nothing written, and it stays */
    fresh_game();
    pool(part - 1, 0, 0x90, 0x1ffff);
    ng_gametab_prepare(&cfg, settings);
    ng_gametab_launch(G, &io, STUB_BYTES, APPLY_BYTES);
    EXPECT(ng_gametab_tick(&cfg) == 0 && gword(0) == 0 && game_words(NG_GT_GRAPHICS, 0));
    ng_gametab_status(status, sizeof status);
    snprintf(want, sizeof want, "game_menu_graphics=refused: the game's row pool holds %u rows", part - 1);
    EXPECT(strstr(status, want));
    pool(part, 0, 0x90, 0x1ffff);
    EXPECT(ng_gametab_tick(&cfg) == 0 && gword(0) == 0);

    /* the game's word is not as it ships (another mod): refused, nothing written */
    fresh_game();
    pool(80, 0, 0x90, 0x1ffff);
    ng_gametab_prepare(&cfg, settings);
    ng_gametab_launch(G, &io, STUB_BYTES, APPLY_BYTES);
    const struct ng_gametab_chunk *gw = NULL;
    for (unsigned i = 0; i < T->chunks; i++)
        if (T->chunk[i].kind == NG_GT_GAME && T->chunk[i].route == NG_GT_GRAPHICS)
            gw = &T->chunk[i];
    EXPECT(gw != NULL);
    if (gw) {
        mem[gw->at] ^= 0x11;
        writes = 0;
        EXPECT(ng_gametab_tick(&cfg) == 0 && gword(0) == 0 && writes == 0);
        ng_gametab_status(status, sizeof status);
        EXPECT(strstr(status, "refused: the game's word that takes its first Graphics structure off the page"));
        mem[gw->at] ^= 0x11;
    }

    /* GTAB cannot be written: refused, GTAB 0 again */
    fresh_game();
    pool(80, 0, 0x90, 0x1ffff);
    ng_gametab_prepare(&cfg, settings);
    ng_gametab_launch(G, &io, STUB_BYTES, APPLY_BYTES);
    fail_lo = T->gwords_at, fail_hi = fail_lo + 4, fail_left = 1;
    EXPECT(ng_gametab_tick(&cfg) == 0 && gword(0) == 0);
    ng_gametab_status(status, sizeof status);
    EXPECT(strstr(status, "refused: the code's word that adds the tab could not be written"));
    fail_left = 0;

    /* the pool's patch site is not as the game ships it: that patch is refused, FGNG's rows and the tab still go in */
    fresh_game();
    no_pool();
    const struct ng_gametab_chunk *grow = NULL;
    for (unsigned i = 0; i < T->chunks; i++)
        if (T->chunk[i].route == NG_GT_CAPACITY)
            grow = &T->chunk[i];
    EXPECT(grow && grow->kind == NG_GT_GAME && grow->at == 0x2baf356 && grow->bytes == 3);
    if (grow) {
        mem[grow->at] = 0x90;
        ng_gametab_prepare(&cfg, settings);
        ng_gametab_launch(G, &io, STUB_BYTES, APPLY_BYTES);
        EXPECT(ng_gametab_added() && mem[grow->at] == 0x90 && !memcmp(mem + grow->at + 1, grow->was + 1, 2));
        ng_gametab_status(status, sizeof status);
        EXPECT(strstr(status, "game_menu_pool_start=refused: "));
        pool(80, 0, 0x90, 0x1ffff);
        EXPECT(ng_gametab_tick(&cfg) == 0 && gword(0) == 1);
        mem[grow->at] = grow->was[0];
    }

    /* the game is going (empty reads): nothing written, still waiting */
    fresh_game();
    pool(80, 0, 0x90, 0x1ffff);
    ng_gametab_prepare(&cfg, settings);
    ng_gametab_launch(G, &io, STUB_BYTES, APPLY_BYTES);
    empty_reads = 1;
    writes = 0;
    EXPECT(ng_gametab_tick(&cfg) == 0 && writes == 0);
    empty_reads = 0;
    EXPECT(gword(0) == 0 && game_words(NG_GT_GRAPHICS, 0));

#ifdef NG_DEBUG_BUILD
    /* menu_page = 1 wins: no tab hook, so no second tab, and no patch for the pool */
    cfg.menu_page = 1;
    fresh_game();
    no_pool();
    ng_gametab_prepare(&cfg, settings);
    ng_gametab_launch(G, &io, STUB_BYTES, APPLY_BYTES);
    EXPECT(ng_gametab_added() && game_words(NG_GT_CAPACITY, 0));
    pool(80, 0, 0x90, 0x1ffff);
    EXPECT(ng_gametab_tick(&cfg) == 0 && pages_are(T->page_display) && gword(0) == 0 && game_words(NG_GT_GRAPHICS, 0));
    ng_gametab_status(status, sizeof status);
    EXPECT(strstr(status, "game_menu_graphics=refused: menu_page=1"));
#endif
    no_pool();
}

static void refusals(void)
{
    struct ng_cfg cfg;
    ng_cfg_defaults(&cfg);
    char status[1024];

    /* VI-Patch's tab is in: nothing written, and the reason names it */
    fresh_game();
    const struct ng_gametab_chunk *text = chunk_at(TEXT_SITE);
    EXPECT(text && text->other);
    memcpy(mem + TEXT_SITE, text->other, text->bytes);
    EXPECT(ng_gametab_other_mod(G, &io) != NULL);
    ng_gametab_prepare(&cfg, settings);
    ng_gametab_launch(G, &io, STUB_BYTES, APPLY_BYTES);
    ng_gametab_status(status, sizeof status);
    EXPECT(!ng_gametab_added() && strstr(status, "not added: VI-Patch"));
    memcpy(mem + TEXT_SITE, text->was, text->bytes);
    EXPECT(as_shipped() && word("enabled") == 0);

    /* another mod's bytes at a site */
    fresh_game();
    mem[REG_SITE] = 0xe9;
    ng_gametab_launch(G, &io, STUB_BYTES, APPLY_BYTES);
    ng_gametab_status(status, sizeof status);
    EXPECT(!ng_gametab_added() && strstr(status, "neither the game's bytes"));
    mem[REG_SITE] = 0xe8;
    EXPECT(as_shipped());

    /* a free place that is not free: the writable one, the read-only one */
    for (unsigned i = 0; i < T->chunks; i++) {
        const struct ng_gametab_chunk *c = &T->chunk[i];
        if (c->kind != NG_GT_DATA && c->kind != NG_GT_VALUES)
            continue;
        fresh_game();
        mem[c->at + c->bytes / 2] = 1;
        ng_gametab_launch(G, &io, STUB_BYTES, APPLY_BYTES);
        ng_gametab_status(status, sizeof status);
        EXPECT(!ng_gametab_added() && strstr(status, "neither the game's bytes"));
        mem[c->at + c->bytes / 2] = 0;
        EXPECT(as_shipped());
    }

    /* a write fails half way: everything put back */
    fresh_game();
    fail_lo = REG_SITE, fail_hi = REG_SITE + 5, fail_left = 1; /* the last piece */
    ng_gametab_launch(G, &io, STUB_BYTES, APPLY_BYTES);
    ng_gametab_status(status, sizeof status);
    EXPECT(!ng_gametab_added() && strstr(status, "all of it put back"));
    EXPECT(as_shipped());

    /* no room left for the code once NG's own two pieces have theirs */
    fresh_game();
    memset(mem + 0x8f6bac0, 0x90, 0x8f6bf00 - 0x8f6bac0);
    memcpy(pad_was, mem + G->pad_lo, G->pad_hi - G->pad_lo);
    ng_gametab_launch(G, &io, STUB_BYTES, APPLY_BYTES);
    ng_gametab_status(status, sizeof status);
    EXPECT(!ng_gametab_added() && strstr(status, "bytes of code in the game's code padding"));
    EXPECT(as_shipped());

    /* no room even for NG's own pieces: the rows are left out, so frame generation keeps its place */
    fresh_game();
    memset(mem + 0x8f69800, 0x90, 0x8f6a000 - 0x8f69800);
    memcpy(pad_was, mem + G->pad_lo, G->pad_hi - G->pad_lo);
    ng_gametab_launch(G, &io, STUB_BYTES, APPLY_BYTES);
    ng_gametab_status(status, sizeof status);
    EXPECT(!ng_gametab_added() && strstr(status, "frame generation keeps its place"));
    EXPECT(as_shipped());

    /* the game was already running and has no rows: none are put in */
    fresh_game();
    ng_gametab_attach(G, &io);
    EXPECT(!ng_gametab_added() && as_shipped());
    /* ... or the text site jumps somewhere else */
    fresh_game();
    mem[TEXT_SITE] = 0xe9;
    ng_gametab_attach(G, &io);
    EXPECT(!ng_gametab_added());
}

int main(int argc, char **argv)
{
    snprintf(dir, sizeof dir, "%s", argc > 1 ? argv[1] : "/tmp/ng_gametab_test");
    mkdir(dir, 0777);
    snprintf(settings, sizeof settings, "%s/settings.txt", dir);
    mem_bytes = 0xe7c9000u;
    mem = calloc(1, mem_bytes);
    pad_was = malloc(G->pad_hi - G->pad_lo);
    if (!mem || !pad_was) {
        printf("FAILED gametab_test: no memory for the stand-in game\n");
        return 1;
    }
    EXPECT(T->rows > 0 && T->pages == 2 * T->rows + 2 && T->page_own != T->page_display && T->page_display == 0x8cb118f1);
    happy_path();
    menu_sync();
    other_padding();
    display_route();
    graphics_route();
    refusals();
    free(mem);
    free(pad_was);
    printf("%s gametab_test\n", fails ? "FAILED" : "ok");
    return fails != 0;
}
