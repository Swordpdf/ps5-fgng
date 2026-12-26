/* inject_menu.h - isolated real-core cfg.menu_fps scenario for inject_test.c.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Mode: inject_test <stub.bin> <core.img> menu
 * Runs only menu_fps scenarios against the real x86_64 stub/core and stand-in game/GPU. Output:
 *   PASS/FAIL MENU_CHECK <case>.<check> <description>
 *   METRICS <case> ...
 *   MENU_CASE <case> PASS|FAIL checks=N failed=M
 *   MENU_RESULT passed=X total=Y expect_fails=Z (total includes EXPECT failures; rc=0 only if all are 0)
 * Exit code: 0 only when all menu checks pass.
 */
static int menu_checks, menu_fails, menu_case_fail0, menu_case_checks0;
static const char *menu_case_id = "";

static void menu_case_begin(const char *id)
{
    menu_case_id = id, menu_case_fail0 = menu_fails, menu_case_checks0 = menu_checks;
    printf("MENU_CASE %s BEGIN\n", id);
}

static void menu_case_end(void)
{
    const int ok = menu_fails == menu_case_fail0;
    printf("MENU_CASE %s %s checks=%d failed=%d\n", menu_case_id, ok ? "PASS" : "FAIL",
           menu_checks - menu_case_checks0, menu_fails - menu_case_fail0);
}

static void menu_ck(const char *suffix, const char *what, int ok)
{
    ok = ok != 0;
    printf("%s MENU_CHECK %s.%s %s\n", ok ? "PASS" : "FAIL", menu_case_id, suffix, what);
    menu_checks++;
    if (!ok)
        menu_fails++, fails++;
}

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

static void menu_stop_session(struct session *t, const char *core)
{
    t->s->stop = 1;
    for (int i = 0; i < 40 && t->s->state != NG_ST_STOPPED; i++)
        frame(t, core);
    menu_ck("stop.clean", "stop reaches NG_ST_STOPPED cleanly", t->s->state == NG_ST_STOPPED);
    grid_end();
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

/* Entry, stable accounting and exit for target 60 (work 10 ms) or 120 (work 7 ms), on a 120 Hz fixed-rate
 * stand-in display with a lifted frame step. The settled loop is long enough that both 0.5 s counter windows and
 * the >=1.5 s requirement hold even if a step happened to consume only work_ns. */
static void menu_speed_case(struct session *t, const char *stub, const char *core, struct ng_launch *l, const char *id,
                            uint32_t target, uint64_t work_ns, int stable_n, int mid_i, int fps_lo, int fps_hi)
{
    menu_case_begin(id);
    struct scene_run r;
    menu_ck("setup", "session starts SHOWING with 2 added frames",
            menu_session_start(t, stub, core, l, &r, target, MENU_STEP_LIFTED));
    const int max_in = target == 120 ? 260 : 180;
    int fast_at = -1, single_since_extra = 0;
    uint32_t prev_s = t->s->show_flips, prev_e = t->s->extra_flips;
    for (int i = 0; i < max_in; i++) {
        menu_step(&r, work_ns);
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
    menu_ck("enter.fast", "detector enters menu_fast (added_per_frame=0, copy=SHOWING)",
            fast_at >= 0 && t->s->copy == NG_COPY_SHOWING && t->s->added_per_frame == 0);
    menu_ck("enter.window", "entry happens after two clean 0.5 s windows (30..260 game frames)", fast_at >= 30 && fast_at <= 260);
    menu_ck("enter.drain12", "12 MOTION_DRAIN frames plus the first menu frame emit one flip each with zero added",
            single_since_extra == 13);
    printf("METRICS %s-entry target=%u fast_at=%d single_since_extra=%d added=%u copy=%u show_flips=%u extra_flips=%u\n",
           id, target, fast_at, single_since_extra, t->s->added_per_frame, t->s->copy, t->s->show_flips, t->s->extra_flips);

    const uint32_t base_s = t->s->show_flips, base_e = t->s->extra_flips, base_ft = t->s->first_twice;
    const uint32_t base_mix = t->s->mix_frames, base_sm = t->s->scene_mix, base_sr = t->s->scene_real;
    const uint32_t base_post = t->s->post_frames, base_done = (uint32_t)done_markers;
    const uint64_t base_flip = t->s->flip_status[0];
    int mid_fps_r = -1, mid_fps_t = -1;
    uint64_t elapsed_ticks = 0;
    const uint64_t t_start = drawn_tsc;
    for (int i = 0; i < stable_n; i++) {
        menu_step(&r, work_ns);
        if (i + 1 == mid_i)
            mid_fps_r = (int)t->s->fps[0], mid_fps_t = (int)t->s->fps[2];
        if (i + 1 == stable_n)
            elapsed_ticks = drawn_tsc - t_start;
    }
    const uint32_t ds = t->s->show_flips - base_s, de = t->s->extra_flips - base_e;
    const uint32_t dft = t->s->first_twice - base_ft, dmix = t->s->mix_frames - base_mix;
    const uint32_t dsm = t->s->scene_mix - base_sm, dsr = t->s->scene_real - base_sr;
    const uint32_t dpost = t->s->post_frames - base_post, ddone = (uint32_t)done_markers - base_done;
    const uint64_t dflip = t->s->flip_status[0] - base_flip;
    menu_ck("stable.show_flips", "one game flip shown per menu frame", ds == (uint32_t)stable_n);
    menu_ck("stable.extra_zero", "delta extra_flips is 0 in stable menu", de == 0);
    menu_ck("stable.copies_zero", "delta first_twice, mix_frames, scene_mix, scene_real are all 0",
            dft == 0 && dmix == 0 && dsm == 0 && dsr == 0);
    menu_ck("stable.added_zero", "added_per_frame stays 0 and copy stays SHOWING",
            t->s->added_per_frame == 0 && t->s->copy == NG_COPY_SHOWING);
    menu_ck("stable.post_done", "post_emit and stage done marker run every menu frame", dpost == (uint32_t)stable_n && ddone >= (uint32_t)stable_n);
    menu_ck("stable.elapsed", "elapsed stable time >= 1.5 s (drawn ticks/tsc_hz)", elapsed_ticks * 1000ull >= 1500ull * t->s->tsc_hz);
    menu_ck("stable.R", "counter R matches target (and mid-window R too)",
            t->s->fps[0] >= (uint32_t)fps_lo && t->s->fps[0] <= (uint32_t)fps_hi &&
            mid_fps_r >= fps_lo && mid_fps_r <= fps_hi);
    menu_ck("stable.G0", "counter G is 0", t->s->fps[1] == 0);
    menu_ck("stable.T", "counter T advances and matches target (flip_status refreshed)",
            t->s->fps[2] >= (uint32_t)fps_lo && t->s->fps[2] <= (uint32_t)fps_hi &&
            mid_fps_t >= fps_lo && mid_fps_t <= fps_hi && dflip >= (uint64_t)(stable_n - 15) &&
            dflip <= (uint64_t)(stable_n + 5));
    printf("METRICS %s-stable frames=%d elapsed_us=%llu dshow=%u dextra=%u dfirst_twice=%u dmix=%u dscene_mix=%u dscene_real=%u dpost=%u ddone=%u dflip=%llu fps=%u/%u/%u mid_fps=%d/%d\n",
           id, stable_n, (unsigned long long)(elapsed_ticks / 1000ull), ds, de, dft, dmix, dsm, dsr, dpost, ddone,
           (unsigned long long)dflip, t->s->fps[0], t->s->fps[1], t->s->fps[2], mid_fps_r, mid_fps_t);

    int exited = -1;
    for (int i = 0; i < 8; i++) {
        grid_step_cut(&r, 10000000, 0); /* one upscaler call in this game frame */
        if (t->s->added_per_frame == 2 && t->s->copy == NG_COPY_SHOWING) {
            exited = i;
            break;
        }
    }
    menu_ck("exit.trigger", "exit to normal 40->120 by resumed upscaler in <= 6 calls", exited >= 0 && exited <= 6);
    menu_ck("exit.state", "exit restores SHOWING, added_per_frame=2 and flip_rate=0",
            t->s->copy == NG_COPY_SHOWING && t->s->added_per_frame == 2 && flip_rate == 0);
    const uint32_t ws = t->s->show_flips, we = t->s->extra_flips;
    for (int i = 0; i < 24; i++)
        grid_step_cut(&r, 10000000, 0);
    const uint32_t ds2 = t->s->show_flips - ws, de2 = t->s->extra_flips - we;
    menu_ck("exit.normal_counts", "normal exit shows 24 game frames and 46..48 added flips in 24 world frames",
            ds2 == 24 && de2 >= 46 && de2 <= 48);
    menu_ck("exit.R40", "counter R returns to about 40", t->s->fps[0] >= 35 && t->s->fps[0] <= 45);
    menu_ck("exit.G80", "counter G returns to about 80", t->s->fps[1] >= 70 && t->s->fps[1] <= 90);
    menu_ck("exit.T120", "counter T returns to about 120", t->s->fps[2] >= 110 && t->s->fps[2] <= 130);
    printf("METRICS %s-exit exited_at=%d dshow=%u dextra=%u fps=%u/%u/%u\n",
           id, exited, ds2, de2, t->s->fps[0], t->s->fps[1], t->s->fps[2]);
    menu_stop_session(t, core);
    menu_case_end();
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

    /* 60 FPS: 10 ms of game work, menu grid waits to 2 x 8.33 ms; 150 frames >= 1.5 s even at 10 ms/step. */
    menu_speed_case(t, stub, core, l, "case60", 60, 10000000ull, 150, 80, 55, 65);
    /* 120 FPS: 7 ms of game work fits one 8.33 ms vblank; 220 frames >= 1.5 s even at 7 ms/step. */
    menu_speed_case(t, stub, core, l, "case120", 120, 7000000ull, 220, 110, 110, 130);

    struct scene_run r;
    menu_case_begin("case-neg-stock");
    menu_ck("setup", "negative session starts with stock frame step",
            menu_session_start(t, stub, core, l, &r, 60, MENU_STEP_STOCK));
    const uint32_t nse = t->s->extra_flips;
    for (int i = 0; i < 160; i++)
        menu_step(&r, 10000000);
    menu_ck("no_entry", "stock step stays in normal path (added_per_frame=2, extra_flips grows)",
            t->s->added_per_frame == 2 && t->s->copy == NG_COPY_SHOWING && t->s->extra_flips > nse);
    printf("METRICS case-neg-stock added=%u copy=%u extra_flips=%u (before=%u)\n",
           t->s->added_per_frame, t->s->copy, t->s->extra_flips, nse);
    menu_stop_session(t, core);
    menu_case_end();

    menu_case_begin("case-neg-off");
    menu_ck("setup", "negative session starts with cfg.menu_fps=0 and lifted step",
            menu_session_start(t, stub, core, l, &r, 0, MENU_STEP_LIFTED));
    const uint32_t noe = t->s->extra_flips;
    for (int i = 0; i < 160; i++)
        menu_step(&r, 10000000);
    menu_ck("no_entry", "cfg.menu_fps=0 stays in normal path (added_per_frame=2, extra_flips grows)",
            t->s->added_per_frame == 2 && t->s->copy == NG_COPY_SHOWING && t->s->extra_flips > noe);
    menu_ck("base_R40", "same-build baseline R stays about 40", t->s->fps[0] >= 35 && t->s->fps[0] <= 45);
    menu_ck("base_G80", "same-build baseline G stays about 80", t->s->fps[1] >= 70 && t->s->fps[1] <= 90);
    menu_ck("base_T120", "same-build baseline T stays about 120", t->s->fps[2] >= 110 && t->s->fps[2] <= 130);
    printf("METRICS case-neg-off added=%u copy=%u extra_flips=%u (before=%u) fps=%u/%u/%u\n",
           t->s->added_per_frame, t->s->copy, t->s->extra_flips, noe, t->s->fps[0], t->s->fps[1], t->s->fps[2]);
    menu_stop_session(t, core);
    menu_case_end();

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
    const int fails0 = fails;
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
    const int ef = fails - fails0;
    printf("MENU_RESULT passed=%d total=%d expect_fails=%d\n", menu_checks - menu_fails, menu_checks + ef, ef);
    return (menu_fails || ef) != 0;
}
