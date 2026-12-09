/* loader/text.h - the loader's side of the text on screen (common/ng_text.h): what it tells the core.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef NG_LOADER_TEXT_H
#define NG_LOADER_TEXT_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/types.h>

#include "../common/ng_text.h"
#include "sensors.h"

/* the block the loader writes into the game (loader/inject.c): filled by main.c */
extern struct ng_text ng_text_block;

/* a new block: the version and this start's patch counts (after the launch applied them) */
void ng_text_begin(const char *version);

/* the console's readings, once a second */
void ng_text_sensors(const struct ng_sensors *s);

/* a write into the game's memory (loader/inject.c's wr): 0 = done */
typedef int (*ng_text_wr)(pid_t pid, uint64_t at, const void *buf, size_t n);

/* the block has its place in the game's spare data of `shared_bytes` (the profile's) */
static inline int ng_text_fits(uint32_t shared_bytes)
{
    return NG_TEXT_OFFSET + sizeof(struct ng_text) <= shared_bytes;
}

/* the block's place cleared: on every way out once the game was written to, whether or not the block went in (the
 * core may have been there; a later attach takes the spare data only when it is all zero). 0 = cleared or no place */
static inline int ng_text_clear(pid_t pid, uint64_t shared_at, uint32_t shared_bytes, ng_text_wr wr)
{
    static const uint8_t zero[sizeof(struct ng_text)];
    if (!ng_text_fits(shared_bytes))
        return 0;
    return wr(pid, shared_at + NG_TEXT_OFFSET, zero, sizeof zero);
}

/* the status file's line about the text layer, from the core's counters (a copy of the block); what snprintf returns.
 * At most NG_TEXT_STATUS_MAX bytes */
#define NG_TEXT_STATUS_MAX 160
static inline int ng_text_status(char *out, size_t cap, const struct ng_text *t)
{
    if (t->magic != NG_TEXT_MAGIC)
        return snprintf(out, cap, "text=no block (the profile has no room for it, or it was not written)\n");
    return snprintf(out, cap, "text=frames %u skipped %u intro %u banner %u hold %u stats %u\n", t->frames, t->skipped,
                    t->intro, t->banner, t->hold, t->stats.seq);
}

#endif
