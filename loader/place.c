/* place.c - see place.h. SPDX-License-Identifier: GPL-3.0-or-later */
#include "place.h"

#include <string.h>

static int taken(const struct ng_game *game, const uint8_t *pad, uint32_t at)
{
    if (pad[at - game->pad_lo] != 0)
        return 1;
    for (unsigned i = 0; i < sizeof game->pad_known / sizeof game->pad_known[0]; i++) {
        const struct ng_range *r = &game->pad_known[i];
        if (r->bytes && at >= r->at && at - r->at < r->bytes)
            return 1;
    }
    return 0;
}

uint32_t ng_place(const struct ng_game *game, const uint8_t *pad, uint32_t bytes)
{
    const uint32_t lo = game->pad_lo, hi = game->pad_hi;
    if (bytes == 0 || hi <= lo || hi - lo < bytes)
        return 0;
    uint32_t start = (lo + NG_PLACE_ALIGN - 1) / NG_PLACE_ALIGN * NG_PLACE_ALIGN;
    while (start + bytes <= hi) {
        /* the stretch with its margins, cut at the padding's ends */
        const uint32_t from = start - lo > NG_PLACE_MARGIN ? start - NG_PLACE_MARGIN : lo;
        const uint32_t to = hi - (start + bytes) > NG_PLACE_MARGIN ? start + bytes + NG_PLACE_MARGIN : hi;
        uint32_t bad = 0;
        int found = 0;
        for (uint32_t at = to; at > from; at--) /* the last taken byte decides where to try next */
            if (taken(game, pad, at - 1)) {
                bad = at - 1;
                found = 1;
                break;
            }
        if (!found)
            return start;
        start = (bad + 1 + NG_PLACE_MARGIN + NG_PLACE_ALIGN - 1) / NG_PLACE_ALIGN * NG_PLACE_ALIGN;
    }
    return 0;
}

/* each of the two stretches: its start and length */
static void stretch(const struct ng_place_hold *h, int i, uint64_t *at, uint32_t *bytes)
{
    *at = i ? h->at + h->pad_from : h->at;
    *bytes = i ? h->pad : h->piece;
}

static int all_held(pid_t pid, ng_place_rd rd, uint64_t at, uint32_t bytes)
{
    static uint8_t now[NG_PLACE_HELD_MAX];
    if (!bytes || bytes > sizeof now || rd(pid, at, now, bytes) != 0)
        return 0;
    for (uint32_t i = 0; i < bytes; i++)
        if (now[i] != NG_PLACE_HELD)
            return 0;
    return 1;
}

int ng_place_hold(const struct ng_place_hold *h, pid_t pid, ng_place_wr wr)
{
    static uint8_t held[NG_PLACE_HELD_MAX];
    memset(held, NG_PLACE_HELD, sizeof held);
    int rc = 0;
    for (int i = 0; i < 2; i++) {
        uint64_t at;
        uint32_t bytes;
        stretch(h, i, &at, &bytes);
        if (bytes > sizeof held || (bytes && wr(pid, at, held, bytes) != 0))
            rc = -1;
    }
    return rc;
}

int ng_place_still_held(const struct ng_place_hold *h, pid_t pid, ng_place_rd rd)
{
    if (!h->piece)
        return 0;
    for (int i = 0; i < 2; i++) {
        uint64_t at;
        uint32_t bytes;
        stretch(h, i, &at, &bytes);
        if ((bytes || !i) && !all_held(pid, rd, at, bytes))
            return 0;
    }
    return 1;
}

int ng_place_clear(const struct ng_place_hold *h, pid_t pid, ng_place_rd rd, ng_place_wr wr, int piece_free)
{
    static const uint8_t zero[NG_PLACE_HELD_MAX];
    int cleared = 0;
    for (int i = 0; i < 2; i++) {
        uint64_t at;
        uint32_t bytes;
        stretch(h, i, &at, &bytes);
        const int in = i ? h->pad_in : h->piece_in;
        if (!bytes || bytes > sizeof zero || (!i && !piece_free) || (!in && !all_held(pid, rd, at, bytes)))
            continue;
        if (wr(pid, at, zero, bytes) == 0)
            cleared |= 1 << i;
    }
    return cleared;
}
