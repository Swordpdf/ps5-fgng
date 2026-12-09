/* place.c - see place.h. SPDX-License-Identifier: GPL-3.0-or-later */
#include "place.h"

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
