/* inject_menu.h - isolated real-core cfg.menu_fps scenario for inject_test.c.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Mode: inject_test <stub.bin> <core.img> menu
 * Runs only the menu scenario against the real x86_64 stub/core and stand-in game/GPU. Every assertion prints one
 * PASS/FAIL line with a case id, followed by METRICS and MENU SUMMARY lines. Cases in this first slice:
 * case60 (detector entry, 12-frame drain, stable 60 FPS R/G/T, exit to gameplay), case-neg-stock (step not lifted),
 * case-neg-off (cfg.menu_fps=0). Not yet included here: 120 target, HDR 10-bit, enabled=0/stop/reentry, VRR grid0.
 */
static int menu_checks, menu_fails;
#define MCHECK(id, what, cond) \
    do { \
        const int menu_ok = (cond) ? 1 : 0; \
        printf("%s %s %s\n", menu_ok ? "PASS" : "FAIL", id, what); \
        menu_checks++; \
        if (!menu_ok) \
            menu_fails++, fails++; \
    } while (0)

static volatile uint32_t menu_step_word;
#define MENU_STEP_STOCK  0x3d088889u
#define MENU_STEP_LIFTED 0x39aec33eu

static void menu_grid_defaults(void)
{
    grid_force = 0, grid_wide = 0, grid_vrr_ns = 0, grid_pace = 0, grid_own_at = 0;
    grid_waits[0] = grid_waits[1] = 0, grid_waits_n = 0, grid_clock_us = 0;
}

/* one game frame with no upscaler call (a menu screen), advancing the stand-in display clock by work_ns */
static void menu_step(struct scene_run *r, uint64_t work_ns)
{
    const uint64_t until = drawn_tsc + work_ns;
    pace_run(until);
    drawn_tsc = until;
    scene_step(r, 0, 0, 1.0f, -1);
}

static int menu_session_start(struct session *t, const char *stub, const char *core, struct ng_launch *l,
                              struct scene_run *r, uint32_t target, uint32_t step_value)
{
    menu_grid_defaults();
    grid_start(t, stub, core, l, r, 1, 1000000000ull / 120, 1, 5000000, 0);
    menu_step_word = step_value;
    t->s->step_at = (uint64_t)(uintptr_t)&menu_step_word;
    t->s->step_stock = MENU_STEP_STOCK;
    t->s->cfg.menu_fps = (int32_t)target;
    t->s->cfg.fps_counter = 1;
    t->s->cfg.sharpen = 40; /* exercise post_emit each menu frame */
    t->s->cfg.color = 0;
    t->s->cfg_set = 1;
    return t->s->copy == NG_COPY_SHOWING && t->s->added_per_frame == 2;
}

static void menu_tests(struct session *t, const char *stub, const char *core, struct ng_launch *l)
{
    struct ng_launch keep = *l;
    const uint32_t blocks = l->blocks, want = l->display_want;
    for (int i = 4; i < 6; i++)
        if (!l->block_at[i])
            l->block_at[i] = (uint64_t)(uintptr_t)mmap(NULL, l->block_bytes, PROT_READ | PROT_WRITE,
                                                        MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    l->blocks = 6, l->display_want = 4;
    l->hz_want = 1, l->hz_asked = 2, l->hz_supported = 1, l->hz_rc = 0;

    struct scene_run r;
    /* -------- case60: entry by two clean windows, stable R/G/T, exit to gameplay -------- */
    MCHECK("case60.enter.setup", "session starts SHOWING with 2 added frames", menu_session_start(t, stub, core, l, &r, 60, MENU_STEP_LIFTED));
    int fast_at = -1, single_since_extra = 0;
    uint32_t prev_s = t->s->show_flips, prev_e = t->s->extra_flips;
    for (int i = 0; i < 180; i++) {
        menu_step(&r, 10000000); /* 10 ms of game work; menu grid waits to 2 x 8.33 ms */
        const uint32_t s = t->s->show_flips, e = t->s->extra_flips;
        if (e > prev_e)
            single_since_extra = 0;
        else if (s == prev_s + 1)
            single_since_extra++;
        prev_s = s, prev_e = e;
        if (t->s->added_per_frame == 0 && t->s->copy == NG_COPY_SHOWING) {
            fast_at = i;
            break;
        }
    }
    MCHECK("case60.enter.fast", "detector reaches menu_fast with added_per_frame=0", fast_at >= 0 && t->s->copy == NG_COPY_SHOWING && t->s->added_per_frame == 0);
    MCHECK("case60.enter.window", "entry occurs after two clean 0.5 s windows (30..170 game frames)", fast_at >= 30 && fast_at <= 170);
    MCHECK("case60.enter.drain12", "12 drain frames plus first menu frame emit one flip each with no added flip", single_since_extra == 13);
    printf("METRICS case60-entry fast_at=%d single_since_extra=%d added=%u copy=%u show_flips=%u extra_flips=%u\n",
           fast_at, single_since_extra, t->s->added_per_frame, t->s->copy, t->s->show_flips, t->s->extra_flips);

    /* stable menu >= 1.5 s and 90 real game frames */
    const uint32_t base_s = t->s->show_flips, base_e = t->s->extra_flips, base_ft = t->s->first_twice;
    const uint32_t base_mix = t->s->mix_frames, base_sm = t->s->scene_mix, base_sr = t->s->scene_real;
    const uint32_t base_post = t->s->post_frames, base_done = (uint32_t)done_markers;
    const uint64_t base_flip = t->s->flip_status[0];
    int mid_fps_r = -1, mid_fps_t = -1;
    for (int i = 0; i < 90; i++) {
        menu_step(&r, 10000000);
        if (i == 44)
            mid_fps_r = (int)t->s->fps[0], mid_fps_t = (int)t->s->fps[2];
    }
    const uint32_t ds = t->s->show_flips - base_s, de = t->s->extra_flips - base_e;
    const uint32_t dft = t->s->first_twice - base_ft, dmix = t->s->mix_frames - base_mix;
    const uint32_t dsm = t->s->scene_mix - base_sm, dsr = t->s->scene_real - base_sr;
    const uint32_t dpost = t->s->post_frames - base_post, ddone = (uint32_t)done_markers - base_done;
    const uint64_t dflip = t->s->flip_status[0] - base_flip;
    MCHECK("case60.stable.show_flips", "one game frame flip shown per menu frame (90 frames)", ds == 90);
    MCHECK("case60.stable.extra_zero", "delta extra_flips is 0 in stable menu", de == 0);
    MCHECK("case60.stable.copies_zero", "delta first_twice, mix_frames, scene_mix, scene_real are all 0", dft == 0 && dmix == 0 && dsm == 0 && dsr == 0);
    MCHECK("case60.stable.added_zero", "added_per_frame stays 0 and copy stays SHOWING", t->s->added_per_frame == 0 && t->s->copy == NG_COPY_SHOWING);
    MCHECK("case60.stable.post_text_done", "post_emit and stage done marker run every menu frame", dpost == 90 && ddone >= 90);
    MCHECK("case60.stable.R60", "counter R is about 60 (and mid-window R is about 60)", t->s->fps[0] >= 55 && t->s->fps[0] <= 65 && mid_fps_r >= 55 && mid_fps_r <= 65);
    MCHECK("case60.stable.G0", "counter G is 0", t->s->fps[1] == 0);
    MCHECK("case60.stable.T60", "counter T advances and is about 60 (flip_status refreshed)", t->s->fps[2] >= 55 && t->s->fps[2] <= 65 && mid_fps_t >= 55 && mid_fps_t <= 65 && dflip >= 75 && dflip <= 95);
    printf("METRICS case60-stable frames=90 dshow=%u dextra=%u dfirst_twice=%u dmix=%u dscene_mix=%u dscene_real=%u dpost=%u ddone=%u dflip=%llu fps=%u/%u/%u mid_fps=%d/%d\n",
           ds, de, dft, dmix, dsm, dsr, dpost, ddone, (unsigned long long)dflip, t->s->fps[0], t->s->fps[1], t->s->fps[2],
           mid_fps_r, mid_fps_t);

    /* exit by resuming one upscaler call per game frame */
    int exited = -1;
    for (int i = 0; i < 8; i++) {
        grid_step_cut(&r, 10000000, 0);
        if (t->s->added_per_frame == 2 && t->s->copy == NG_COPY_SHOWING) {
            exited = i;
            break;
        }
    }
    MCHECK("case60.exit.trigger", "exit to normal 40->120 by resumed upscaler in <= 6 calls", exited >= 0 && exited <= 6);
    MCHECK("case60.exit.normal", "exit restores SHOWING, added_per_frame=2 and flip_rate=0", t->s->copy == NG_COPY_SHOWING && t->s->added_per_frame == 2 && flip_rate == 0);
    const uint32_t ws = t->s->show_flips, we = t->s->extra_flips;
    for (int i = 0; i < 24; i++)
        grid_step_cut(&r, 10000000, 0);
    const uint32_t ds2 = t->s->show_flips - ws, de2 = t->s->extra_flips - we;
    MCHECK("case60.exit.reset", "normal exit shows 24 game frames and ~48 added flips in 24 world frames", ds2 == 24 && de2 >= 46 && de2 <= 48);
    MCHECK("case60.exit.R40", "counter R returns to about 40", t->s->fps[0] >= 35 && t->s->fps[0] <= 45);
    MCHECK("case60.exit.G80", "counter G returns to about 80", t->s->fps[1] >= 70 && t->s->fps[1] <= 90);
    MCHECK("case60.exit.T120", "counter T returns to about 120", t->s->fps[2] >= 110 && t->s->fps[2] <= 130);
    printf("METRICS case60-exit exited_at=%d dshow=%u dextra=%u fps=%u/%u/%u\n",
           exited, ds2, de2, t->s->fps[0], t->s->fps[1], t->s->fps[2]);
    grid_stop(t, core);

    /* -------- case-neg-stock: step_at == step_stock must not enter -------- */
    MCHECK("case-neg-stock.setup", "negative session starts with stock frame step", menu_session_start(t, stub, core, l, &r, 60, MENU_STEP_STOCK));
    const uint32_t nse = t->s->extra_flips;
    for (int i = 0; i < 160; i++)
        menu_step(&r, 10000000);
    MCHECK("case-neg-stock.no_entry", "stock step stays in normal path (added_per_frame=2, extra_flips grows)", t->s->added_per_frame == 2 && t->s->copy == NG_COPY_SHOWING && t->s->extra_flips > nse);
    printf("METRICS case-neg-stock added=%u copy=%u extra_flips=%u (before=%u)\n",
           t->s->added_per_frame, t->s->copy, t->s->extra_flips, nse);
    grid_stop(t, core);

    /* -------- case-neg-off: cfg.menu_fps=0 must not enter even with lifted step -------- */
    MCHECK("case-neg-off.setup", "negative session starts with menu_fps=0 and lifted step", menu_session_start(t, stub, core, l, &r, 0, MENU_STEP_LIFTED));
    const uint32_t noe = t->s->extra_flips;
    for (int i = 0; i < 160; i++)
        menu_step(&r, 10000000);
    MCHECK("case-neg-off.no_entry", "menu_fps=0 stays in normal path (added_per_frame=2, extra_flips grows)", t->s->added_per_frame == 2 && t->s->copy == NG_COPY_SHOWING && t->s->extra_flips > noe);
    printf("METRICS case-neg-off added=%u copy=%u extra_flips=%u (before=%u)\n",
           t->s->added_per_frame, t->s->copy, t->s->extra_flips, noe);
    grid_stop(t, core);

    l->blocks = blocks, l->display_want = want;
    l->hz_want = keep.hz_want, l->hz_asked = keep.hz_asked;
    l->hz_supported = keep.hz_supported, l->hz_rc = keep.hz_rc;
}

/* Isolated menu-only entry point: does not run the giant inject_test regression. */
static int menu_isolated(const char *stub, const char *core)
{
    enum { BLOCK = 4096 * 8 * 4 };
    static struct ng_launch l;
    static struct session t;
    memset(&l, 0, sizeof l);
    l.magic = NG_LAUNCH_MAGIC;
    l.block_bytes = BLOCK;
    l.blocks = 6;
    l.display_want = 4;
    l.expanded = 1;
    l.expand_calls = 1;
    l.game_count = 2;
    l.first_index = 2;
    l.handle = 2;
    l.attribute[1] = 256ull << 32;
    l.attribute[2] = 8;
    l.attribute[4] = 0x8000000022000000ull;
    for (int i = 0; i < 6; i++) {
        void *p = mmap(NULL, BLOCK, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (p == MAP_FAILED)
            return 1;
        l.block_at[i] = (uint64_t)(uintptr_t)p;
    }
    for (int i = 0; i < 2; i++) {
        void *p = mmap(NULL, BLOCK, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (p == MAP_FAILED)
            return 1;
        l.game_buffer[i] = (uint64_t)(uintptr_t)p;
        overlay_into[i] = l.game_buffer[i];
    }
    memset(&t, 0, sizeof t);
    gpu_mode = GPU_RIGHT, digest_on = 0, tile_fault = 0, refuse_extra = 0, fail_always = 0, fail_alloc_at = 0, map_outside_window = 0;
    menu_tests(&t, stub, core, &l);
    printf("MENU SUMMARY checks=%d failed=%d\n", menu_checks, menu_fails);
    return menu_fails != 0;
}
