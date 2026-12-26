/* inject_menu.h - real-core menu_fps scenario for inject_test.c.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Runs with the real x86_64 stub and core image against the stand-in game and GPU. It activates the opt-in
 * cfg.menu_fps path (cfg.menu_fps=60, mode 1, frame step read back as lifted, 120 Hz output), feeds two clean
 * 0.5 s detector windows without upscaler calls, checks the 12-frame drain and stable menu accounting (R/G/T,
 * show_flips, post_frames, dm done markers), then resumes the upscaler and checks the return to 40->120 gameplay.
 * A negative session leaves the step at its stock value and requires the detector gate to refuse entry.
 */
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
    /* 1. Entry at 60 FPS: two clean 0.5 s windows, no upscaler calls, lifted frame step. */
    EXPECT(menu_session_start(t, stub, core, l, &r, 60, MENU_STEP_LIFTED));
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
    EXPECT(fast_at >= 30 && fast_at <= 170);
    EXPECT(t->s->copy == NG_COPY_SHOWING && t->s->added_per_frame == 0);
    /* 12 drain frames (motion_end + MOTION_DRAIN) plus the first stable menu frame, each with one flip and no added */
    EXPECT(single_since_extra == 13);

    /* 2. Stable menu >= 1.5 s and >= 60 real game frames: R/G/T and delta-0 copy/mix/scene accounting. */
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
    EXPECT(t->s->show_flips - base_s == 90);
    EXPECT(t->s->extra_flips == base_e && t->s->first_twice == base_ft);
    EXPECT(t->s->mix_frames == base_mix && t->s->scene_mix == base_sm && t->s->scene_real == base_sr);
    EXPECT(t->s->added_per_frame == 0 && t->s->copy == NG_COPY_SHOWING);
    EXPECT(t->s->post_frames - base_post == 90);
    EXPECT((uint32_t)done_markers - base_done >= 90);
    EXPECT(t->s->flip_status[0] - base_flip >= 75 && t->s->flip_status[0] - base_flip <= 95);
    EXPECT(t->s->fps[1] == 0);
    EXPECT(t->s->fps[0] >= 55 && t->s->fps[0] <= 65 && t->s->fps[2] >= 55 && t->s->fps[2] <= 65);
    EXPECT(mid_fps_r >= 55 && mid_fps_r <= 65 && mid_fps_t >= 55 && mid_fps_t <= 65);

    /* 3. Return to gameplay by resuming one upscaler call per game frame. */
    int exited = -1;
    for (int i = 0; i < 8; i++) {
        grid_step_cut(&r, 10000000, 0); /* one upscaler call in this game frame */
        if (t->s->added_per_frame == 2 && t->s->copy == NG_COPY_SHOWING) {
            exited = i;
            break;
        }
    }
    EXPECT(exited >= 0 && exited <= 6);
    EXPECT(t->s->copy == NG_COPY_SHOWING && t->s->added_per_frame == 2 && flip_rate == 0);
    const uint32_t ws = t->s->show_flips, we = t->s->extra_flips;
    for (int i = 0; i < 24; i++)
        grid_step_cut(&r, 10000000, 0);
    EXPECT(t->s->show_flips - ws == 24);
    EXPECT(t->s->extra_flips - we >= 46 && t->s->extra_flips - we <= 48);
    EXPECT(t->s->fps[0] >= 35 && t->s->fps[0] <= 45);
    EXPECT(t->s->fps[1] >= 70 && t->s->fps[1] <= 90);
    EXPECT(t->s->fps[2] >= 110 && t->s->fps[2] <= 130);
    grid_stop(t, core);

    /* 4. Negative gate: stock step value must never enter menu_fast. */
    EXPECT(menu_session_start(t, stub, core, l, &r, 60, MENU_STEP_STOCK));
    const uint32_t ne = t->s->extra_flips;
    for (int i = 0; i < 160; i++)
        menu_step(&r, 10000000);
    EXPECT(t->s->added_per_frame == 2 && t->s->copy == NG_COPY_SHOWING);
    EXPECT(t->s->extra_flips > ne);
    grid_stop(t, core);

    l->blocks = blocks, l->display_want = want;
    l->hz_want = keep.hz_want, l->hz_asked = keep.hz_asked;
    l->hz_supported = keep.hz_supported, l->hz_rc = keep.hz_rc;
}
