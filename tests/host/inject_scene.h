/* inject_scene.h - part of inject_test.c: scene changes (core/scene.c) with the real stub and core.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The game's upscaler is played as its blob would note it (calls, the cut byte, the field of view with the
 * upscaler's last one and its limit). A script of frames - ordinary, a camera cut by the byte, a small turn of the
 * zoom, a jump of the field of view, a menu (no calls), the way back - runs with one added frame (t = 1/2) and with
 * two (t = 1/3, 2/3), for each value of the setting `scenes`. After every frame of the game the resolves the
 * stand-in GPU ran are checked: warped or not, mixed or not, their times, which of NG's buffers each wrote, that
 * those were flipped in that order before the game's own, and what they hold (the stand-in writes the nearer game
 * frame for FLAG_REAL, as shaders/motion/scene.glsl does).
 */

enum { EXP_WARP, EXP_REAL, EXP_MIX };

struct scene_run {
    struct session *t;
    struct ng_launch *l;
    const char *core;
    struct ng_apply *apply;
    uint32_t frame, added;
    float fov_last;
    int bad;
};

static uint32_t scene_bits(float f)
{
    uint32_t u;
    memcpy(&u, &f, 4);
    return u;
}

static int scene_fill = -1; /* >= 0: every frame of the game this byte (the HDR pause's test, inject_text.h) */

static uint8_t scene_value(uint32_t frame)
{
    return (uint8_t)(frame * 37u + 11u);
}

/* one frame of the game: maybe its upscaler (and NG's snapshot after it), then its flip; the resolves checked */
static void scene_step(struct scene_run *r, int calls, int cut, float fov, int expect)
{
    static uint8_t context[0x12700] __attribute__((aligned(16)));
    static uint32_t render_words[256];
    struct { uint32_t *bottom, *top, *up, *down; uint64_t grow, grow_arg; uint32_t held; } *render_cb = (void *)(context + 0x12610);
    struct session *t = r->t;
    struct ng_apply *a = r->apply;
    const uint64_t index = r->frame & 1u;
    uint8_t *const newer = (uint8_t *)(uintptr_t)r->l->game_buffer[index];
    memset(newer, scene_fill >= 0 ? scene_fill : scene_value(r->frame), r->l->block_bytes);
    const uint8_t va = scene_value(r->frame - 1), vb = scene_value(r->frame);
    if (calls) { /* as core/applystub.c notes it */
        a->seq++;
        a->cut = (uint32_t)cut;
        a->fov = scene_bits(fov);
        a->cuts += cut != 0;
        a->fov_read = 1;
        a->fov_was = scene_bits(r->fov_last);
        a->fov_limit = scene_bits(0.05f);
        a->seq++;
        a->calls++;
        r->fov_last = fov; /* the game's function keeps this one */
        a->busy++;
        if (a->fn_after) {
            render_cb->bottom = render_cb->up = render_words, render_cb->down = render_cb->top = render_words + 256;
            ((void (*)(struct ng_apply *, uint64_t))(uintptr_t)a->fn_after)(a, (uint64_t)(uintptr_t)context);
        }
        a->busy--;
    }
    flip_n = 0, resolve_n = 0;
    const int passes0 = motion_passes;
    t->dcb = (struct cb_head){ t->dcb_words, t->dcb_words + 4096, t->dcb_words, t->dcb_words + 4096 };
    t->stub((uint64_t)(uintptr_t)&t->dcb, 2, index, 4, 5, 6);
    if (t->s->state == NG_ST_LOADED && !t->s->go) {
        mprotect((void *)(uintptr_t)t->s->region, t->s->region_bytes, PROT_READ | PROT_WRITE | PROT_EXEC);
        t->s->go = 1;
    }
    if (t->dcb.up != t->dcb_words && gpu_take(t->dcb_words, t->dcb.up) < 0)
        fails++;
    r->frame++;
    if (expect < 0)
        return; /* not checked (before MOTION runs) */
    const uint32_t c = r->added;
    int bad = resolve_n != (int)c || flip_n != (int)c + 1 || last_index != index;
    for (uint32_t j = 0; j < c && !bad; j++) {
        const float want_t = (float)(j + 1) / (float)(c + 1);
        const uint32_t f = resolve_flags[j];
        bad += resolve_t[j] < want_t - 1e-6f || resolve_t[j] > want_t + 1e-6f;
        bad += expect == EXP_WARP ? (f & 8u) != 0 : expect == EXP_REAL ? (f & 72u) != 8u : (f & 72u) != 72u;
        /* the j-th of NG's flips shows the j-th resolve's picture */
        const uint32_t shown = (uint32_t)flip_log[j] - r->l->first_index;
        bad += shown >= 4 || r->l->block_at[ng_launch_shown(shown)] != resolve_dst[j];
        if (!bad && expect != EXP_WARP) {
            const uint8_t got = *(const uint8_t *)(uintptr_t)resolve_dst[j];
            const uint8_t want = expect == EXP_REAL ? (want_t < 0.5f ? va : vb) : (uint8_t)(va + (vb - (float)va) * want_t + 0.5f);
            bad += got != want;
        }
    }
    if (expect != EXP_WARP)
        bad += motion_passes != passes0; /* nothing of MOTION runs but the resolve */
    if (bad) {
        printf("FAIL scene: frame %u added %u expect %d: resolves %d flips %d flags %#x %#x t %.3f %.3f\n", r->frame - 1, c,
               expect, resolve_n, flip_n, resolve_flags[0], resolve_flags[1], resolve_t[0], resolve_t[1]);
        fails++;
        r->bad++;
    }
}

static void scene_session(struct session *t, const char *stub, const char *core, struct ng_launch *l, uint32_t added,
                          int32_t scenes)
{
    start(t, stub, core);
    t->s->launch_at = (uint64_t)(uintptr_t)l;
    t->s->stay = 1;
    t->s->tsc_hz = 3000000000ull; /* a display frame of the stand-in is far under 10 ms: 120 Hz */
    t->s->cfg.enabled = 1, t->s->cfg.queue = 2, t->s->cfg.guard = 1;
    t->s->cfg.mode = added == 2 ? 1 : 0;
    t->s->cfg.scenes = scenes;
    t->s->cfg_set = 1;
    flip_rate = 1, rate_calls = queue_now = 0;
    struct scene_run r = { t, l, core, (struct ng_apply *)((uint8_t *)t->s + NG_APPLY_OFFSET), 1, added, 1.0f, 0 };
    struct ng_apply *a = r.apply;
    a->magic = NG_APPLY_MAGIC;
    a->words_at[NG_APPLY_MOTION] = 1;
    uint32_t words[8];
    for (int i = 0; i < 8; i++)
        words[i] = 0x33330000u + (uint32_t)i;
    words[1] = 0xc1d00000u, words[2] = 23u | 63u << 14; /* 96 x 64 */
    memcpy((void *)a->words[NG_APPLY_MOTION], words, 32);
    a->words_at[NG_APPLY_DEPTH] = 1;
    a->words[NG_APPLY_DEPTH][0] = 0x44440000u;
    /* until MOTION warps: the tests of the path, the measuring, the work memory, the first snapshots */
    for (int i = 0; i < 3000 && t->s->warp_frames < 8; i++)
        scene_step(&r, 1, 0, 1.0f, -1);
    EXPECT(t->s->warp_frames >= 8 && t->s->added_per_frame == added);
    const uint32_t cuts0 = t->s->scene_cuts, fov0 = t->s->scene_cuts_fov, stale0 = t->s->scene_stale;
    const uint32_t real0 = t->s->scene_real, mix0 = t->s->scene_mix;
    const int cut_real = scenes == 0, menu_real = scenes != 1;

    scene_step(&r, 1, 0, 1.0f, EXP_WARP);
    scene_step(&r, 1, 1, 1.0f, cut_real ? EXP_REAL : EXP_WARP); /* B starts a cut: its byte */
    scene_step(&r, 1, 0, 1.0f, EXP_WARP);                       /* A started it: ordinary */
    scene_step(&r, 1, 0, 1.02f, EXP_WARP);                      /* the zoom moved, under the game's limit */
    scene_step(&r, 1, 0, 1.5f, cut_real ? EXP_REAL : EXP_WARP); /* the field of view jumped: a cut */
    scene_step(&r, 1, 0, 1.5f, EXP_WARP);
    scene_step(&r, 1, 0, __builtin_nanf(""), EXP_WARP);         /* not a number: no cut, as the game's own test */
    scene_step(&r, 1, 0, 1.5f, EXP_WARP);
    /* a menu: the game stops calling its upscaler. The first flip without a call may be timing (not stale yet),
     * but B has no snapshot: the nearer frame whatever the setting. From the second on: stale */
    scene_step(&r, 0, 0, 0, EXP_REAL);
    scene_step(&r, 0, 0, 0, menu_real ? EXP_REAL : EXP_MIX);
    scene_step(&r, 0, 0, 0, menu_real ? EXP_REAL : EXP_MIX);
    scene_step(&r, 0, 0, 0, menu_real ? EXP_REAL : EXP_MIX);
    scene_step(&r, 1, 0, 1.5f, menu_real ? EXP_REAL : EXP_WARP); /* back: A is still the menu */
    scene_step(&r, 1, 0, 1.5f, EXP_WARP);
    scene_step(&r, 1, 0, 1.5f, EXP_WARP);

    EXPECT(t->s->scene_cuts - cuts0 == 2 && t->s->scene_cuts_fov - fov0 == 1 && t->s->scene_stale - stale0 == 3);
    EXPECT(t->s->scene_real - real0 == (uint32_t)(scenes == 0 ? 2 + 3 + 1 : scenes == 2 ? 3 + 1 : 0));
    EXPECT(t->s->scene_mix - mix0 == (uint32_t)(scenes == 1 ? 3 : 0));
    if (r.bad || fails)
        printf("  scene session: added %u scenes %d: cuts %u fov %u stale %u real %u mix %u\n", added, scenes,
               t->s->scene_cuts - cuts0, t->s->scene_cuts_fov - fov0, t->s->scene_stale - stale0, t->s->scene_real - real0,
               t->s->scene_mix - mix0);
    t->s->stop = 1;
    for (int i = 0; i < 40 && t->s->state != NG_ST_STOPPED; i++)
        frame(t, core);
    EXPECT(t->s->state == NG_ST_STOPPED);
}

static void scene_tests(struct session *t, const char *stub, const char *core, struct ng_launch *l)
{
    /* four of NG's scan-out buffers (blocks 0, 1, 4, 5): two added frames need them */
    const uint32_t blocks = l->blocks, want = l->display_want;
    for (int i = 4; i < 6; i++)
        if (!l->block_at[i])
            l->block_at[i] = (uint64_t)(uintptr_t)mmap(NULL, l->block_bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    l->blocks = 6, l->display_want = 4;
    for (uint32_t added = 1; added <= 2; added++)
        for (int32_t scenes = 0; scenes <= 2; scenes++)
            scene_session(t, stub, core, l, added, scenes);
    l->blocks = blocks, l->display_want = want;
}
