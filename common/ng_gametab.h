/* ng_gametab.h - FGNG's rows in a game's own Settings menu, as data (games/<name>/gametab_gen.c, made by
 * tools/gen_gametab.py from switches/switches.def). SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The loader writes the pieces at the game's start through the patch applier: each one must hold the game's bytes
 * (all zero where `was` is NULL), all or none (loader/gametab.c). Addresses are offsets from the game's base. The
 * texts are static data among the pieces: nothing is allocated in the game.
 */
#ifndef NG_GAMETAB_H
#define NG_GAMETAB_H

#include <stdint.h>

enum {
    NG_GT_DATA,   /* records, tables, texts, the context, the row blocks */
    NG_GT_VALUES, /* the rows' value words: the loader fills them from the settings */
    NG_GT_CODE,   /* the code pieces, made for code_origin; the loader puts them where it finds room in the padding */
    NG_GT_HOOK,   /* a jump or call into them, in place of the game's bytes (written last) */
    NG_GT_GAME,   /* a word of the game's own data, written only where the game's bytes (`was`) are read */
};

enum {
    NG_GT_ALWAYS,  /* in both layouts */
    NG_GT_OWN_TAB, /* only when the rows have their own tab (the tab hook) */
    NG_GT_GRAPHICS, /* not at the launch: written while the game runs, when the loader turns the second tab on with a
                     * pool too small for the whole Graphics page (menu_graphics = 1) */
    NG_GT_CAPACITY, /* not with the rest: written at the launch stop on its own, only with menu_graphics = 1 and only
                     * while the game has not made its row pool yet (a larger pool for the whole Graphics page) */
};

struct ng_gametab_chunk {
    uint32_t at, bytes;    /* CODE: at = code_origin, the place the bytes are made for */
    uint8_t kind;          /* NG_GT_* */
    uint8_t route;         /* NG_GT_ALWAYS, NG_GT_OWN_TAB, NG_GT_GRAPHICS or NG_GT_CAPACITY */
    uint16_t ptr_count, cptr_count, rel_count;
    const uint8_t *was;    /* the game's bytes; NULL = all zero */
    const uint8_t *now;    /* NG's; a pointer holds an offset from the game's base */
    const uint16_t *ptrs;  /* where in `now` the 8-byte pointers are: the loader adds the base */
    const uint16_t *cptrs; /* 8-byte pointers into the code: the base and how far the code moved are added */
    const uint16_t *rels;  /* 4-byte rel32 fields: in CODE (to anything outside it) less how far the code moved,
                            * in a HOOK (into the code) plus it */
    const uint8_t *other;  /* hooks: VI-Patch's bytes at the same place, to say why NG stands aside; may be NULL */
};

struct ng_gametab_row {
    const char *name;       /* the switch */
    uint16_t offset;        /* of the switch in struct ng_cfg */
    uint32_t word;          /* the row's value word in the game */
    uint8_t bytes;          /* 1 = ON/OFF (the game reads and writes one byte), 4 = a number */
    uint8_t restart;        /* 1 = takes effect at the next game start */
    int32_t min, max;       /* what the row shows */
    const int32_t *values;  /* NULL: the row shows the switch's value; else the switch's value for row value 0, 1, ... */
    uint32_t list;          /* 0: a number or ON/OFF row; else the game's option list its Stepper borrows (the names
                             * through NG's text hook, games/<name>/gametab.py BORROWED_LISTS) */
};

struct ng_gametab {
    const char *title_id, *version, *tab_title, *section_title, *graphics_tab_title;
    const struct ng_gametab_chunk *chunk;
    unsigned chunks;
    const struct ng_gametab_row *row;
    unsigned rows;
    uint32_t code_origin, code_bytes;
    uint32_t text_hook;            /* the text piece's offset in the code: the text site's jump finds the code */
    uint32_t page_own, page_display; /* FGNG's own page id (its tab), the game's Display page (menu_page = 1) */
    const uint32_t *page_at;       /* every u32 that holds FGNG's page id */
    unsigned pages;
    uint32_t calls_at, tabs_at;    /* u32 counters the code keeps: builds of FGNG's page, tabs added */
    unsigned texts;                /* for the tests: the key list and the text objects */
    unsigned list_texts;           /* of them the borrowed lists' option names (the game's raw keys) */
    uint32_t keys_at, objects_at;
    /* the second tab "FGNG Graphics" with the game's Graphics page (menu_graphics = 1): the page id; the code's four
     * u32 words {GTAB: the loader's 1 adds the tab, builds of the Graphics page, the page built last, second tabs
     * added}; how many of the game's rows that page takes at most without the game's first Graphics structure and as a
     * whole, with the margin kept free in the row pool */
    uint32_t page_graphics, gwords_at;
    uint32_t graphics_rows, graphics_rows_full, graphics_margin;
    /* the game's row pool: the u64 that points at it, the row size and the mark word at +0x28 it must hold; how many
     * times larger the NG_GT_CAPACITY patch makes it */
    uint32_t pool_at, pool_row_bytes, pool_mark, pool_grow_times;
};

extern const struct ng_gametab *const ng_gametabs[];
extern const unsigned ng_gametab_count;

#endif
