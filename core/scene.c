/* scene.c - scene changes: camera cuts, and frames without new motion (a menu, a pause, a loading screen).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The method is ps5-mvfg's (Sword: mvfg.inc fg_hook_flags, mvview.inc's cut test, mvfg.comp's STALE and CUT tags):
 *   stale  the game did not call its upscaler for SCENE_STALE_RUN flips in a row. Two, not one: a single flip
 *          without a call may be timing (the call landing a flip late). In a menu the game stops calling it, so
 *          the motion it left is the last world frame's and would drag the menu's text along.
 *   cut    since the last flip the game's upscaler started a new history: the game's "camera jumped" byte, or
 *          the field of view moved more than the upscaler's own limit from its last one (the same test the
 *          game's apply makes; the blob reads the two values, core/applystub.c). Only with a call since then.
 * The added frames between A (the older game frame) and B (the newer) are then the nearer game frame as it is,
 * t < 1/2 the older (t = 1/3), else the newer (t = 1/2, 2/3), when:
 *   B is stale, or B starts a cut, or A was stale (the first frame back from a menu still has the menu in A).
 * A that started a cut is ordinary: B's motion is from after the cut.
 *
 * The setting `scenes` is ps5-mvfg's menu row "Scene changes" (its switches nostale and nocut):
 *   0 REAL   both rules on (the default)
 *   1 BLEND  frames are made across them anyway. At a cut: warped as any other frame. In a menu ps5-mvfg warps
 *            with the old motion; NG mixes the two game frames instead, so a menu is never warped
 *   2 MIXED  menus REAL, cuts BLEND (ps5-mvfg shows MIXED when only one of its two switches is set)
 * Without B's snapshot nothing can be warped, whatever the setting: the nearer game frame (motion.c).
 */
#include "core.h"

#define SCENE_STALE_RUN 2u

static uint32_t zero_run;    /* flips in a row without a call of the game's upscaler */
static uint32_t cuts_seen;   /* the blob's count of calls with the cut byte, at the last flip */
static uint32_t stale_now, stale_before, cut_now, cut_fov;
static uint32_t started;     /* the blob counted before the first flip seen here: those are not this frame's */

static float bits_float(uint32_t u)
{
    union { uint32_t u; float f; } x = { u };
    return x.f;
}

/* the game's own test (its apply compares with ucomiss / jbe: false when any of them is not a number) */
static int fov_jump(const struct ng_apply *a)
{
    if (!a->fov_read)
        return 0;
    const float now = bits_float(a->fov), was = bits_float(a->fov_was), limit = bits_float(a->fov_limit);
    const float d = was > now ? was - now : now - was;
    return d > limit;
}

/* once per flip of the game, with the upscaler's calls since the flip before: what this frame of the game is */
void scene_count(const struct ng_apply *a, uint64_t new_calls)
{
    zero_run = new_calls ? 0 : zero_run < SCENE_STALE_RUN ? zero_run + 1 : zero_run;
    stale_before = stale_now;
    stale_now = zero_run >= SCENE_STALE_RUN;
    const uint32_t cuts = a->cuts;
    if (!started)
        cuts_seen = cuts, started = 1;
    const int by_byte = cuts != cuts_seen, by_fov = !by_byte && fov_jump(a);
    cuts_seen = cuts;
    cut_now = new_calls && (by_byte || by_fov);
    cut_fov = cut_now && by_fov;
    g->scene_stale += stale_now;
    g->scene_cuts += cut_now;
    g->scene_cuts_fov += cut_fov;
}

/* what the added frames of this frame of the game are. fresh: B's snapshot is there, MOTION could warp */
uint32_t scene_plan(int fresh)
{
    const int32_t mode = NG_SW(&cfg, scenes);
    const int stale_on = mode != 1, cut_on = mode == 0;
    uint32_t plan = SCENE_WARP;
    if (!fresh)
        plan = stale_now && !stale_on ? SCENE_MIX : SCENE_REAL;
    else if ((stale_on && stale_before) || (cut_on && cut_now))
        plan = SCENE_REAL;
    g->scene_real += plan == SCENE_REAL && ((stale_on && (stale_now || stale_before)) || (cut_on && cut_now));
    g->scene_mix += plan == SCENE_MIX;
    return plan;
}
