/* games/gta6/patches.c - which of the game's patches a start wants (ps5-mvfg's rules), and what players' XML patches
 * may not touch. SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The table itself is games/gta6/patches_gen.c (tools/gen_patches.py). The rules are ps5-mvfg's one_patch_game
 * (native/one/patches.inc) with his switch files turned into NG's settings:
 *   - a Pro keeps PSSR; in the modes above 30 FPS it runs at 35 % with the PS5 preset, his default, which is how
 *     the game reaches 40 FPS there. 35 % brings bsk's jitter and texture bias patches, 50 % the jitter only.
 *   - "game TAA" on a Pro: PSSR's check answers "no PSSR", the TAA preset (with the Pro's own graphics: without
 *     the PSSR preset's 22 places) and the effect image fix; none of them unless PSSR's check is really off.
 *   - a base PS5: the GPU memory cut, lighter shadows and the effect image fix go on by themselves.
 *   - a Pro acting as a base PS5 (setting as_base, NG's own, for testing on a Pro): a base PS5's rules, and the game's
 *     TAA with the PS5 preset in place of PSSR (rules below).
 *   - the close game fix is always on. One weather patch and one field of view at a time (one setting each).
 *   - the launch render size (setting `render`): two patches made at the start (render_size below).
 * The frame rate patches stay in the table for the XML checks only: NG lifts the frame limit itself (game.c unlock).
 *
 * VI-Patch's game patches NG does not have in this table are its optional table (games/gta6/patches_vipatch.c,
 * tools/gen_vipatch.py, docs/PATCHES.md): none of them by a rule here, each one only by its own line patch_<id>=1 in
 * settings.txt (loader/patch.c).
 */
#include <stdio.h>
#include <string.h>

#include "../../common/ng_patch.h"
#include "../../common/ng_switch.h"
#include "patches_gen.h"
#include "patches_vipatch.h"

extern const struct ng_patch_def ng_gta6_patch[];
extern const unsigned ng_gta6_patch_count;
extern const struct ng_patch_def ng_gta6_vipatch[];
extern const struct ng_patch_need ng_gta6_vipatch_need[];

/* the PSSR availability check's import stub as the game ships it: jmp [slot]; push; jmp to the lazy binder */
#define PSSR_CHECK 0x8f67550u
static const uint8_t pssr_stock[16] = { 0xff, 0x25, 0x0a, 0x33, 0x48, 0x01, 0x68, 0x06,
                                        0x01, 0x00, 0x00, 0xe9, 0x80, 0xef, 0xff, 0xff };
static const uint8_t pssr_off[3] = { 0x31, 0xc0, 0xc3 }; /* xor eax, eax; ret */

enum { PSSR_NO, PSSR_LIVE, PSSR_RESTORE };

/* Can PSSR be live at this start? Read only. A copy whose check is "PSSR off" (the PS Patch System's, a backport's)
 * can have it back when the rest of the stub is the game's and its import slot is linked to a system library or to
 * the stub's own lazy path; a backport that fixed the slot to its own "no" took PSSR out for good. */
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
    if (memcmp(cur, pssr_off, 3) || memcmp(cur + 3, pssr_stock + 3, sizeof cur - 3)) {
        *said = "PSSR check holds unknown bytes: left as it is";
        return PSSR_NO;
    }
    int32_t rel;
    memcpy(&rel, pssr_stock + 2, 4);
    const uint64_t stub = env->base + PSSR_CHECK, slot = stub + 6 + (int64_t)rel;
    uint64_t target = 0;
    const int linked = env->rd(env->pid, slot, &target, 8) == 0 && target;
    const int inside = target >= env->base && target < env->base + env->image_end;
    if (!linked || (inside && target != stub + 6)) {
        *said = "this copy took PSSR out (its import slot is empty or its own): PSSR cannot be on";
        return PSSR_NO;
    }
    *said = "this copy has the PSSR check off: put back";
    return PSSR_RESTORE;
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
 * Each is written only over the bytes the game ships (or its own), as every built-in patch (loader/patch.c). */
#define RENDER_TAA 0x62eadc0u
#define RENDER_MIN 27
#define RENDER_MAX 40
static const uint8_t taa_stock[18] = { 0xc4, 0xe2, 0x79, 0x18, 0x05, 0x23, 0x0c, 0x99, 0x03,
                                       0xc5, 0xf8, 0x13, 0x87, 0x90, 0x00, 0x00, 0x00, 0xc3 };
static const uint8_t taa_tail[13] = { 0x89, 0x87, 0x90, 0x00, 0x00, 0x00, 0x89, 0x87, 0x94, 0x00, 0x00, 0x00, 0xc3 };
static uint8_t taa_now[sizeof taa_stock], pssr_now[11];
static struct ng_patch_line render_line[NG_PATCH_MADE];
static struct ng_patch_def render_def[NG_PATCH_MADE];
static char render_name[NG_PATCH_MADE][64];
_Static_assert(NG_GTA6_PATCH_COUNT + NG_GTA6_VIPATCH_COUNT + NG_PATCH_MADE <= NG_PATCH_MAX,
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
 * would be slower); restore: PSSR comes back at this start (pssr-on first). Returns the text for the plan's line */
static const char *render_size(const struct ng_patch_set *set, const struct ng_patch_env *env, struct ng_patch_plan *p,
                               int pssr, int restore, char *said, size_t cap)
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
        if (restore)
            p->needs[made_at(set, 1)] = (int8_t)find(set, "pssr-on");
    }
    snprintf(said, cap, "; render %d/60 (%d x %d)%s", nn, w, h, pssr ? ", PSSR's share too" : "");
    return said;
}

static void rules(const struct ng_patch_set *set, const struct ng_patch_env *env, struct ng_patch_plan *p)
{
    static const char *const up_name[] = { "auto", "PSSR as the game ships it", "PSSR 35 %", "PSSR 50 %", "game TAA" };
    const struct ng_cfg *c = env->cfg;
    const int pro = env->model == NG_MODEL_PRO, base_ps5 = env->model == NG_MODEL_BASE;
    const int as_base = env->as_base && base_ps5; /* a PS5 Pro acting as a base PS5: model is NG_MODEL_BASE */
    const int fast = NG_SW(c, mode) != 0;
    int up = NG_SW(c, upscaler), gfx = NG_SW(c, graphics);
    const int up_asked = up, gfx_asked = gfx;
    if (!up) /* ps5-mvfg's default on a Pro: PSSR at 35 % with the PS5 preset; NG keeps the game's own at 30 -> 60 */
        up = pro && fast ? 2 : 1;
    if (!gfx)
        gfx = pro && fast ? 1 : 2;
    const char *pssr_said = "PSSR: not a PS5 Pro";
    int pssr = PSSR_NO;

    /* A Pro acting as a base PS5 (setting as_base): a base PS5 has no PSSR, and the game picks its graphics by its own
     * "PS5 Pro" flag (0xe0e7650 in this version). So the game's TAA and the PS5 preset with TAA, whatever upscaler
     * and graphics say: ps5-preset-taa turns every read of that flag in the game's code (44 by its address, all of
     * them; the 56 other places that name it set it, none takes its address) to a byte that holds 0, and pssr-off
     * makes PSSR's check answer "no PSSR". Every patch this start then wants is one the rules below want on a Pro for some setting too
     * (tests/host/patch_test.c as_base), so none of them is a base PS5's only */
    if (as_base) {
        static const char *const ids[] = { "", "", "pssr-35", "pssr-50", "" };
        if (up_asked >= 2 && up_asked <= 3)
            refuse(set, p, ids[up_asked], "PS5 Pro acting as a base PS5 (as_base=1): no PSSR");
        if (gfx_asked == 2)
            refuse(set, p, "ps5-preset-taa-pro", "PS5 Pro acting as a base PS5 (as_base=1): the PS5 graphics");
        up = 4, gfx = 1;
    }

    if (!pro && !as_base) {
        static const char *const ids[] = { "", "", "pssr-35", "pssr-50", "pssr-off" };
        if (up_asked >= 2 && up_asked <= 4)
            refuse(set, p, ids[up_asked], env->model == NG_MODEL_UNKNOWN ? "the console model is not known" : "not a PS5 Pro");
        if (gfx_asked == 1)
            refuse(set, p, "ps5-preset", env->model == NG_MODEL_UNKNOWN ? "the console model is not known" : "not a PS5 Pro");
        up = 1;
    } else if (up <= 3) {
        pssr = pssr_state(env, &pssr_said);
        if (pssr == PSSR_RESTORE)
            want(set, p, "pssr-on", "the setting keeps PSSR; this copy had its check off");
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
            if (pssr == PSSR_RESTORE) {
                needs(set, p, "pssr-35", "pssr-on");
                needs(set, p, "pssr-50", "pssr-on");
                needs(set, p, "ps5-preset", "pssr-on");
            }
        }
    } else { /* game TAA: the game's own upscaler, never with PSSR still live */
        pssr_said = as_base ? "PSSR check: switched off (a base PS5 has no PSSR)" : "PSSR check: switched off for game TAA";
        want(set, p, "pssr-off", as_base ? "PS5 Pro acting as a base PS5: no PSSR" : "upscaler game TAA");
        want(set, p, gfx == 1 ? "ps5-preset-taa" : "ps5-preset-taa-pro",
             as_base    ? "PS5 Pro acting as a base PS5: the game reads no PS5 Pro"
             : gfx == 1 ? "graphics PS5 with game TAA"
                        : "graphics PS5 Pro with game TAA");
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
        want(set, p, "gpumem", as_base ? "PS5 Pro acting as a base PS5: as on a base PS5"
                                       : "base PS5: the game does not start with frame generation without it");
    else if (pro && up <= 3 && pssr != PSSR_NO)
        want(set, p, "gpumem", "PSSR live on a Pro: its memory and NG's do not both fit otherwise");
    if (base_ps5)
        want(set, p, "fx-lifetime", as_base ? "PS5 Pro acting as a base PS5: the render can be below the output"
                                            : "base PS5: the render can be below the output");

    const int shadows = NG_SW(c, shadows);
    if (shadows == 1)
        want(set, p, "lightgfx", "setting shadows = 1");
    else if (shadows == 0 && base_ps5)
        want(set, p, "lightgfx", as_base ? "PS5 Pro acting as a base PS5: shadows auto as on a base PS5"
                                         : "base PS5: GPU time for frame generation");

    want(set, p, "closefix", "always on");
    if (NG_SW(c, no_blur))
        want(set, p, "noblur", "setting no_blur = 1");
    if (NG_SW(c, skip_intro))
        want(set, p, "skipintro", "setting skip_intro = 1");
    if (NG_SW(c, game_fps))
        want(set, p, "fpscounter", "setting game_fps = 1");
    if (NG_SW(c, weather) == 1)
        want(set, p, "weather", "setting weather = 1");
    else if (NG_SW(c, weather) == 2)
        want(set, p, "weather-story", "setting weather = 2");

    char render_said[96];
    const char *rs = render_size(set, env, p, pro && up == 1 && pssr != PSSR_NO, pssr == PSSR_RESTORE, render_said,
                                 sizeof render_said);

    const int fov = NG_SW(c, fov);
    char fov_said[48] = "";
    if (fov == 110 || fov == 120 || fov == 130 || fov == 140) {
        char id[8];
        snprintf(id, sizeof id, "fov-%d", fov);
        want(set, p, id, "setting fov");
    } else if (fov)
        snprintf(fov_said, sizeof fov_said, "; fov %d is not 110, 120, 130 or 140: none", fov);

    snprintf(p->summary, sizeof p->summary, "%s, direct memory %lld MiB; %s; upscaler %s%s; graphics %s%s",
             as_base ? "PS5 Pro acting as a base PS5 (as_base=1)" : pro ? "PS5 Pro" : base_ps5 ? "base PS5" : "console not known",
             env->direct_mib, pssr_said, up_name[up], as_base ? " (as_base)" : up_asked ? "" : " (auto)",
             as_base ? "PS5 (as_base)" : !pro ? "as the game picks" : gfx == 1 ? "PS5" : "PS5 Pro",
             gfx_asked || !pro ? "" : " (auto)");
    if (rs[0] && strlen(p->summary) + strlen(rs) < sizeof p->summary)
        strcat(p->summary, rs);
    if (fov_said[0] && strlen(p->summary) + strlen(fov_said) < sizeof p->summary)
        strcat(p->summary, fov_said);
}

/* what a player's XML patch may not change, besides NG's own hooks (loader/patch.c takes those from game.c) */
static const struct ng_patch_keep keep[] = {
    { 0x8f67550, 0x10, "the PSSR check (NG's upscaler setting sets it)" },
    { 0xa3ea860, 8, "the PSSR check (NG's upscaler setting sets it)" },
    { 0x2afbfc0, 0x100, "the upscaler the motion vectors come from" },
    { 0x62e8200, 0xe00, "the upscaler the motion vectors come from" },
    { 0x62eae60, 0x800, "the upscaler the motion vectors come from" },
    { 0xe7c5500, 0xe7c8000 - 0xe7c5500, "frame generation's shared data" },
};

/* ps5-mvfg's UP_RES_SITES: every frame rate, "1080p" and "PSSR scale" entry seen writes one of these, and NG sets
 * them itself (frame limit, upscaler setting) */
static const uint32_t blocked[] = {
    0x3f73db4, 0x3f73dc9, 0x3f73dd7,            /* output size */
    0x3f73e51, 0x3f73e57, 0x3f73ecd, 0x3f73ef3, /* frame rate limit */
    0x40d2bc8, 0x40d2be1, 0x41ec831,            /* frame rate limit */
    0xabab49c, 0xabab4a0,                       /* the game's frame step */
    0x44a3300, 0x851c8a8, 0x8522321,            /* flip interval */
    0x62eadc0,                                  /* the TAA upscaler's render size */
    0x62e6bc5,                                  /* PSSR's render share */
};

/* ps5-mvfg's fingerprint (fingerprint.h) less the PSSR check, which settings, backports and the PS Patch System change */
static const struct ng_patch_keep print[] = {
    { 0x8f678e0, 0x10, "the register import" },
    { 0x8f69210, 0x10, "the flip import" },
    { 0x2afbfc0, 0x100, "the fallback upscaler's constructor" },
    { 0x62e8200, 0xe00, "the upscaler's shader set-up" },
    { 0x62eae60, 0x800, "the upscaler's apply" },
};
static const uint64_t print_sum[] = { 0x67e83ac8ec94c69full, 0x98ae345bbab3a60full, 0x28d428654a87a242ull,
                                      0xa68698685bec133full, 0x8cebdd6ee94c9d7eull };

const struct ng_patch_set ng_patch_set_gta6 = {
    .title_id = "PPSA38500",
    .version = "01.002.001",
    .patch = ng_gta6_patch,
    .count = NG_GTA6_PATCH_COUNT,
    .rules = rules,
    .opt = ng_gta6_vipatch,
    .opt_count = NG_GTA6_VIPATCH_COUNT,
    .need = ng_gta6_vipatch_need,
    .need_count = NG_GTA6_VIPATCH_NEED_COUNT,
    .xml_base = 0x400000,
    .xml_elf = "eboot.bin",
    .keep = keep,
    .keep_count = sizeof keep / sizeof keep[0],
    .blocked = blocked,
    .blocked_count = sizeof blocked / sizeof blocked[0],
    .blocked_why = "NG sets resolution and frame rate itself",
    /* every Weather fix seen hooks here; with frame generation the game crashed while loading (ps5-mvfg v0.6) */
    .crash_at = 0x151bf25,
    .crash_bytes = 7,
    .crash_why = "built in as the Story Mode Weather Fix (setting weather = 2)",
    .print = print,
    .print_sum = print_sum,
    .print_count = sizeof print / sizeof print[0],
};
