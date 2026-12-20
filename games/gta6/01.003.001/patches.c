/* games/gta6/01.003.001/patches.c - which of the game's patches a start wants, for 01.003.001 (PPSA01547, PPSA38500): the rules of
 * games/gta6/01.002.001/patches.c (ps5-mvfg's, with NG's settings), over this version's table games/gta6/01.003.001/patches_gen.c
 * (ported from games/gta6/01.002.001/patches_gen.c). SPDX-License-Identifier: GPL-3.0-or-later
 *
 * What differs from 01.002.001:
 *   - the close game fix and both weather patches are not in the table: Rockstar fixed both in 01.003.001. The setting
 *     weather has nothing to choose here, and status.txt has no weather= line (no watch)
 *   - VI-Patch's optional table (vi_*) is not here: VI-Patch has no version for 01.003.001
 *   - the PSSR availability check is the import tU5e3f9gSiU (01.002.001: yu17wG8L5FI); its stub and slot below
 */
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "../../../common/ng_patch.h"
#include "../../../common/ng_switch.h"
#include "patches_gen.h"

extern const struct ng_patch_def ng_gta6_01_003_001_patch[];
extern const unsigned ng_gta6_01_003_001_patch_count;

/* the PSSR availability check's import stub as the game ships it: jmp [slot]; push; jmp to the lazy binder */
#define PSSR_CHECK 0x8ec7540u
static const uint8_t pssr_stock[16] = { 0xff, 0x25, 0x12, 0xf4, 0x47, 0x01, 0x68, 0x07,
                                        0x01, 0x00, 0x00, 0xe9, 0x70, 0xef, 0xff, 0xff };
static const uint8_t pssr_off[3] = { 0x31, 0xc0, 0xc3 }; /* xor eax, eax; ret */

enum { PSSR_NO, PSSR_LIVE };

/* Can PSSR be live at this start? Read only. A copy whose check answers "no" (the PS Patch System's "PSSR off", a
 * backport's: xor eax, eax; ret) is a game another tool told "base PS5": the loader takes the base PS5's side for that
 * start (loader/screen.c ng_console_told_base; the owner's rule of 2026-12-09) and the rules never get here with it. Should
 * they, the check is left as it is: ps5-mvfg's keep-pssr put its first bytes back (pssr-on), NG writes nothing there */
static int pssr_state(const struct ng_patch_env *env, const char **said)
{
    uint8_t cur[16];
    if (env->rd(env->pid, env->base + PSSR_CHECK, cur, sizeof cur) != 0) {
        *said = "PSSR check cannot be read";
        return PSSR_NO;
    }
    if (!memcmp(cur, pssr_stock, sizeof cur)) {
        *said = "PSSR check as the game ships it";
        return PSSR_LIVE;
    }
    *said = memcmp(cur, pssr_off, 3) ? "PSSR check holds unknown bytes: left as it is"
                                     : "PSSR check answers \"no\" (another tool's): left as it is";
    return PSSR_NO;
}

static int find(const struct ng_patch_set *set, const char *id)
{
    const int i = ng_patch_find(set, id);
    return i < NG_PATCH_MAX ? i : -1;
}

static void want(const struct ng_patch_set *set, struct ng_patch_plan *p, const char *id, const char *note)
{
    const int i = find(set, id);
    if (i >= 0)
        p->want[i] = 1, p->note[i] = note;
}

/* asked for, but not for this console or copy: shown as refused */
static void refuse(const struct ng_patch_set *set, struct ng_patch_plan *p, const char *id, const char *note)
{
    const int i = find(set, id);
    if (i >= 0)
        p->want[i] = 0, p->note[i] = note;
}

static void needs(const struct ng_patch_set *set, struct ng_patch_plan *p, const char *id, const char *first)
{
    const int i = find(set, id), j = find(set, first);
    if (i >= 0 && j >= 0)
        p->needs[i] = (int8_t)j;
}

/* --- the launch render size: ps5-mvfg's render profiles (native/one/patches.inc gp_apply_res_profile, profile-s<NN>);
 * the two sites and the rule that keeps both sides a multiple of 4 are HSgod's (ps5-fpsunlocker-gta6) and Lilpez's
 * (LPZ Framegen), as he credits them. The share of 4K is NN/60 and a hair ((NN + 0.002) / 60 as a float: 31/60 alone is
 * 0.51666665, and 3840 times that 1983.9999), so the game's sizes come out whole: 64 NN x 36 NN. NN 27 to 40, his test
 * range: 40 is the size the game ships, 35, 33 and 31 his Balanced, Fast and Perf (his Fast is 0.55 itself: the same
 * 2112 x 1188). Made at the start, as data:
 *   TAA2U::Update (the game's own upscaler: a base PS5, game TAA, a copy without PSSR)
 *     vbroadcastss xmm0, [rip + d32]; vmovups [rdi + 0x90], xmm0; ret
 *     -> mov eax, share; mov [rdi + 0x90], eax; mov [rdi + 0x94], eax; ret   (18 bytes, his GP_TAA2U_ORIG / _TAIL)
 *   PSSR::GetRenderDimensions (a Pro whose PSSR runs at the share the game ships): the same 11 bytes as PSSR 35 %, with
 *     this share: mov eax, share; vmovd xmm0, eax; jmp. Its shipped and patched bytes come from the table's pssr-35.
 * Each is written only over the bytes the game ships (or its own), as every built-in patch (loader/patch.c).
 * With the game's TAA both scales get the share, as the game's own function gives both its 2/3: the render and the
 * post chain (the TAA's output, which the game's last passes take into its 4K display buffers) are the same size, and
 * the TAA does not upscale. This is not the live TAA Render row (loader/live.c), which lowers the render scale only and
 * keeps the post chain at the size the game started with, so the TAA upscales to it. The two differ on purpose: with
 * the render below the post chain from the game's first frame, the game draws its L3+R3 effect into its render-size
 * images while its tonemap samples the output-size ones, which nothing draws (ps5-mvfg's finding of 2026-12-04: garbage
 * after a live change, never after a launch at that size); NG fixes that only while a live render is applied
 * (core/fx.h). His launch sizes, HSgod's and VI-Patch's write both scales too. Texture Detail (lod_bias) acts only
 * where the render is below the output: never at a launch size alone, where the game's own bias is the right one for
 * the picture's size. */
#define RENDER_TAA 0x61f98e0u
#define RENDER_MIN 27
#define RENDER_MAX 40
static const uint8_t taa_stock[18] = { 0xc4, 0xe2, 0x79, 0x18, 0x05, 0x1b, 0x09, 0x9e, 0x03,
                                       0xc5, 0xf8, 0x13, 0x87, 0x90, 0x00, 0x00, 0x00, 0xc3 };
static const uint8_t taa_tail[13] = { 0x89, 0x87, 0x90, 0x00, 0x00, 0x00, 0x89, 0x87, 0x94, 0x00, 0x00, 0x00, 0xc3 };
static uint8_t taa_now[sizeof taa_stock], pssr_now[11];
static struct ng_patch_line render_line[NG_PATCH_MADE];
static struct ng_patch_def render_def[NG_PATCH_MADE];
static char render_name[NG_PATCH_MADE][64];
_Static_assert(NG_GTA6_01_003_001_PATCH_COUNT + NG_PATCH_MADE <= NG_PATCH_MAX,
               "no room for the patches made at the start");
_Static_assert(sizeof taa_tail + 5 == sizeof taa_stock, "mov eax, imm32 and the tail fill the function");

static uint32_t render_share(int nn)
{
    const float share = (float)(((double)nn + 0.002) / 60.0); /* his Balanced and Perf bits exactly (0x3f155785, 0x3f044674) */
    uint32_t bits;
    memcpy(&bits, &share, 4);
    return bits;
}

/* the index of the made patch k: after the table's and the optional ones */
static unsigned made_at(const struct ng_patch_set *set, int k)
{
    return set->count + set->opt_count + (unsigned)k;
}

/* the made patch k: wanted, with its note */
static void made(const struct ng_patch_set *set, struct ng_patch_plan *p, int k, const char *note)
{
    p->made[k] = &render_def[k];
    p->want[made_at(set, k)] = 1;
    p->note[made_at(set, k)] = note;
}

/* pssr: a Pro whose PSSR runs at the share the game ships (PSSR 35 % and 50 % keep theirs, as his rule: a size there
 * would be slower). Returns the text for the plan's line */
static const char *render_size(const struct ng_patch_set *set, const struct ng_patch_env *env, struct ng_patch_plan *p,
                               int pssr, char *said, size_t cap)
{
    const int nn = NG_SW(env->cfg, render);
    if (!nn)
        return "";
    if (nn < RENDER_MIN || nn > RENDER_MAX) {
        snprintf(said, cap, "; render %d is not %d to %d: as the game ships it", nn, RENDER_MIN, RENDER_MAX);
        return said;
    }
    const uint32_t bits = render_share(nn);
    const int w = 64 * nn, h = 36 * nn;
    taa_now[0] = 0xb8;
    memcpy(taa_now + 1, &bits, 4);
    memcpy(taa_now + 5, taa_tail, sizeof taa_tail);
    render_line[0] = (struct ng_patch_line){ RENDER_TAA, sizeof taa_stock, taa_stock, taa_now };
    snprintf(render_name[0], sizeof render_name[0], "Render size %d/60 of 4K (%d x %d)", nn, w, h);
    render_def[0] = (struct ng_patch_def){ "render", render_name[0], "HSgod, Lilpez (LPZ Framegen); sizes by ps5-mvfg", 0, 1, 1,
                                           &render_line[0] };
    made(set, p, 0, "setting render");
    const int k = find(set, "pssr-35");
    const struct ng_patch_line *l = k >= 0 && set->patch[k].lines == 1 ? &set->patch[k].line[0] : NULL;
    if (pssr && l && l->bytes == sizeof pssr_now && l->now[0] == 0xb8) {
        memcpy(pssr_now, l->now, sizeof pssr_now);
        memcpy(pssr_now + 1, &bits, 4);
        render_line[1] = (struct ng_patch_line){ l->at, l->bytes, l->was, pssr_now };
        snprintf(render_name[1], sizeof render_name[1], "PSSR render share %d/60 (%d x %d at 4K)", nn, w, h);
        render_def[1] = (struct ng_patch_def){ "render-pssr", render_name[1], set->patch[k].credit, set->patch[k].group, 1, 1,
                                               &render_line[1] };
        made(set, p, 1, "setting render, PSSR at the share the game ships");
    }
    snprintf(said, cap, "; render %d/60 (%d x %d), with the game's TAA its output the same size%s", nn, w, h,
             pssr ? "; PSSR's share too" : "");
    return said;
}

static void rules(const struct ng_patch_set *set, const struct ng_patch_env *env, struct ng_patch_plan *p)
{
    static const char *const up_name[] = { "auto", "PSSR as the game ships it", "PSSR 35 %", "PSSR 50 %", "game TAA" };
    const struct ng_cfg *c = env->cfg;
    const int pro = env->model == NG_MODEL_PRO, base_ps5 = env->model == NG_MODEL_BASE;
    const int fast = NG_SW(c, mode) != 0;
    int up = NG_SW(c, upscaler), gfx = NG_SW(c, graphics);
    const int up_asked = up, gfx_asked = gfx;
    if (!up) /* ps5-mvfg's default on a Pro: PSSR at 35 % with the PS5 preset; NG keeps the game's own at 30 -> 60 */
        up = pro && fast ? 2 : 1;
    if (!gfx)
        gfx = pro && fast ? 1 : 2;
    const char *pssr_said = env->told_base ? "PSSR check answers \"no\" (another tool told the game base PS5): left as it is"
                                           : "PSSR: not a PS5 Pro";
    int pssr = PSSR_NO;

    if (!pro) {
        static const char *const ids[] = { "", "", "pssr-35", "pssr-50", "pssr-off" };
        if (up_asked >= 2 && up_asked <= 4)
            refuse(set, p, ids[up_asked], env->model == NG_MODEL_UNKNOWN ? "the console model is not known" : "not a PS5 Pro");
        if (gfx_asked == 1)
            refuse(set, p, "ps5-preset", env->model == NG_MODEL_UNKNOWN ? "the console model is not known" : "not a PS5 Pro");
        up = 1;
    } else if (up <= 3) {
        pssr = pssr_state(env, &pssr_said);
        if (pssr == PSSR_NO) {
            if (up >= 2)
                refuse(set, p, up == 2 ? "pssr-35" : "pssr-50", "PSSR cannot be live in this copy");
            if (gfx == 1)
                refuse(set, p, "ps5-preset", "PSSR cannot be live in this copy (game TAA takes the PS5 graphics)");
        } else {
            if (up == 2) {
                want(set, p, "pssr-35", "upscaler PSSR 35 %");
                want(set, p, "pssr-jitter", "with PSSR 35 %: 128 jitter phases");
                want(set, p, "pssr-lodbias", "with PSSR 35 %: texture bias");
            } else if (up == 3) {
                want(set, p, "pssr-50", "upscaler PSSR 50 %");
                want(set, p, "pssr-jitter", "with PSSR 50 %: 128 jitter phases");
            }
            if (gfx == 1)
                want(set, p, "ps5-preset", "graphics PS5 with PSSR");
        }
    } else { /* game TAA: the game's own upscaler, never with PSSR still live */
        pssr_said = "PSSR check: switched off for game TAA";
        want(set, p, "pssr-off", "upscaler game TAA");
        want(set, p, gfx == 1 ? "ps5-preset-taa" : "ps5-preset-taa-pro",
             gfx == 1 ? "graphics PS5 with game TAA" : "graphics PS5 Pro with game TAA");
        want(set, p, "fx-lifetime", "game TAA: the render is below the output");
        needs(set, p, "ps5-preset-taa", "pssr-off");
        needs(set, p, "ps5-preset-taa-pro", "pssr-off");
        needs(set, p, "fx-lifetime", "pssr-off");
    }

    /* the game's GPU budget less 1 GiB: NG's launch does it whenever it takes its memory; ps5-mvfg's rule (a base
     * PS5, or a Pro with PSSR live) is kept for a start where the launch did not */
    if (env->budget_places)
        want(set, p, "gpumem", "lowered by NG's launch for its memory");
    else if (base_ps5)
        want(set, p, "gpumem", "base PS5: the game does not start with frame generation without it");
    else if (pro && up <= 3 && pssr != PSSR_NO)
        want(set, p, "gpumem", "PSSR live on a Pro: its memory and NG's do not both fit otherwise");
    if (base_ps5)
        want(set, p, "fx-lifetime", "base PS5: the render can be below the output");

    const int shadows = NG_SW(c, shadows);
    if (shadows == 1)
        want(set, p, "lightgfx", "setting shadows = 1");
    else if (shadows == 0 && base_ps5)
        want(set, p, "lightgfx", "base PS5: GPU time for frame generation");

    if (NG_SW(c, no_blur))
        want(set, p, "noblur", "setting no_blur = 1");
    if (NG_SW(c, skip_intro))
        want(set, p, "skipintro", "setting skip_intro = 1");
    if (NG_SW(c, game_fps))
        want(set, p, "fpscounter", "setting game_fps = 1");

    char render_said[96];
    const char *rs = render_size(set, env, p, pro && up == 1 && pssr != PSSR_NO, render_said, sizeof render_said);

    const int fov = NG_SW(c, fov);
    char fov_said[48] = "";
    if (fov == 110 || fov == 120 || fov == 130 || fov == 140) {
        char id[8];
        snprintf(id, sizeof id, "fov-%d", fov);
        want(set, p, id, "setting fov");
        /* the ultrawide patches make the projection at another shape (21:9 or 32:9 for the game's 16:9), which shows
         * more at the sides already, and VI-Patch's own field of view did nothing at any shape but 16:9: one of them at
         * a time, as when both hooked the same place */
        static const char *const wide[] = { "vi-ultrawide-21-9", "vi-ultrawide-32-9" };
        for (unsigned k = 0; k < sizeof wide / sizeof wide[0]; k++) {
            const int i = find(set, wide[k]);
            if (i >= 0 && p->want[i])
                refuse(set, p, wide[k], "not with fov: the field of view wins");
        }
    } else if (fov)
        snprintf(fov_said, sizeof fov_said, "; fov %d is not 110, 120, 130 or 140: none", fov);

    snprintf(p->summary, sizeof p->summary, "%s, direct memory %lld MiB; %s; upscaler %s%s; graphics %s%s",
             pro ? "PS5 Pro" : env->told_base ? "base PS5's side (the game was told base PS5)" : base_ps5 ? "base PS5"
                                                                                                  : "console not known",
             env->direct_mib, pssr_said, up_name[up],
             up_asked ? "" : " (auto)", !pro ? "as the game picks" : gfx == 1 ? "PS5" : "PS5 Pro",
             gfx_asked || !pro ? "" : " (auto)");
    if (rs[0] && strlen(p->summary) + strlen(rs) < sizeof p->summary)
        strcat(p->summary, rs);
    if (fov_said[0] && strlen(p->summary) + strlen(fov_said) < sizeof p->summary)
        strcat(p->summary, fov_said);
}

/* The patches that go in and out while the game runs (loader/patch.c ng_patch_live): the field of view only, as in
 * 01.002.001 (games/gta6/01.002.001/patches.c has the reasoning). Its hook is at 0x4a5baee, the director update's way out
 * `add rsp, 0x120` (7 bytes), which becomes `jmp cave; int3; int3`; its pops and ret after it are the game's (one
 * register fewer than 01.002.001's). Nothing in the game jumps into those 7 bytes (every rel8 / rel32 in the code was
 * checked); the cave at 0x8eca270 ends with the add and a jmp to 0x4a5baf5. rbx holds the director from 0x4a5b229 to
 * the way out (nothing else writes it), the director's field of view is +0x1d0, made again from +0x70 at each call
 * (0x199864a), and the game's director word is 0xad0fd40 */
#define LIVE(field, v, id, apart) { #field, (uint16_t)offsetof(struct ng_cfg, field), v, id, apart }
static const struct ng_patch_live live[] = {
    LIVE(fov, 110, "fov-110", NULL),
    LIVE(fov, 120, "fov-120", NULL),
    LIVE(fov, 130, "fov-130", NULL),
    LIVE(fov, 140, "fov-140", NULL),
};
#undef LIVE

/* what a player's XML patch may not change, besides NG's own hooks (loader/patch.c takes those from game.c) */
static const struct ng_patch_keep keep[] = {
    { 0x8ec7540, 0x10, "the PSSR check (NG's upscaler setting sets it)" },
    { 0xa346958, 8, "the PSSR check (NG's upscaler setting sets it)" },
    { 0x299add0, 0x100, "the upscaler the motion vectors come from" },
    { 0x61f6d20, 0xe00, "the upscaler the motion vectors come from" },
    { 0x61f9980, 0x800, "the upscaler the motion vectors come from" },
    { 0xe6e1db0, 0xe6e4000 - 0xe6e1db0, "frame generation's shared data" },
    { 0xa349b50, 0xa34c000 - 0xa349b50, "FGNG's Settings tab (its read-only data)" },
};

/* ps5-mvfg's UP_RES_SITES at their 01.003.001 places (each the same instruction as in 01.002.001) */
static const uint32_t blocked[] = {
    0x3d1dc67, 0x3d1dc7c, 0x3d1dc8a,            /* output size */
    0x3d1dd04, 0x3d1dd0a, 0x3d1dd80, 0x3d1dda6, /* frame rate limit */
    0x3fc24d8, 0x3fc24f1, 0x409e2a1,            /* frame rate limit */
    0xab01fdc, 0xab01fe0,                       /* the game's frame step */
    0x4358240, 0x8491658, 0x84970d1,            /* flip interval */
    0x61f98e0,                                  /* the TAA upscaler's render size */
    0x61f56e5,                                  /* PSSR's render share */
};

/* the same five pieces as 01.002.001's fingerprint, at their 01.003.001 places (FNV-1a 64 of the eboot's bytes) */
static const struct ng_patch_keep print[] = {
    { 0x8ec78d0, 0x10, "the register import" },
    { 0x8ec9200, 0x10, "the flip import" },
    { 0x299add0, 0x100, "the fallback upscaler's constructor" },
    { 0x61f6d20, 0xe00, "the upscaler's shader set-up" },
    { 0x61f9980, 0x800, "the upscaler's apply" },
};
static const uint64_t print_sum[] = { 0xd19daa0cd2b6a234ull, 0x2d77be576413370cull, 0x8e9d2527a86f6b9cull,
                                      0xc161fcf7aaacbc37ull, 0x50fa445cca88cd3cull };

extern const struct ng_game ng_game_gta6_01_003_001;

const struct ng_patch_set ng_patch_set_gta6_01_003_001 = {
    .game = &ng_game_gta6_01_003_001,
    .patch = ng_gta6_01_003_001_patch,
    .count = NG_GTA6_01_003_001_PATCH_COUNT,
    .rules = rules,
    .xml_base = 0x400000,
    .xml_elf = "eboot.bin",
    .keep = keep,
    .keep_count = sizeof keep / sizeof keep[0],
    .blocked = blocked,
    .blocked_count = sizeof blocked / sizeof blocked[0],
    .blocked_why = "NG sets resolution and frame rate itself",
    .print = print,
    .print_sum = print_sum,
    .print_count = sizeof print / sizeof print[0],
    .live = live,
    .live_count = sizeof live / sizeof live[0],
};
