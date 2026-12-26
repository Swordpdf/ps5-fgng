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
static int menu_checks, menu_fails, menu_case_fail0, menu_case_expect0, menu_case_checks0;
static const char *menu_case_id = "";

static void menu_case_begin(const char *id)
{
    menu_case_id = id, menu_case_fail0 = menu_fails, menu_case_expect0 = fails, menu_case_checks0 = menu_checks;
    printf("MENU_CASE %s BEGIN\n", id);
}

static void menu_case_end(void)
{
    const int failed = (menu_fails - menu_case_fail0) + (fails - menu_case_expect0);
    const int ok = failed == 0;
    printf("MENU_CASE %s %s checks=%d failed=%d\n", menu_case_id, ok ? "PASS" : "FAIL",
           menu_checks - menu_case_checks0, failed);
}

static void menu_ck(const char *suffix, const char *what, int ok)
{
    ok = ok != 0;
    printf("%s MENU_CHECK %s.%s %s\n", ok ? "PASS" : "FAIL", menu_case_id, suffix, what);
    menu_checks++;
    if (!ok)
        menu_fails++; /* EXPECT failures only go in fails; each failure counts once */
}

static volatile uint32_t menu_step_word;
#define MENU_STEP_STOCK  0x3d088889u
#define MENU_STEP_LIFTED 0x39aec33eu

static int menu_next_clock_us; /* inject_grid's invalid-time selector for the grid_vblank=0 cases, 0 = normal */
static int menu_next_force;    /* grid_force for the next session (0 = system answer) */
static uint64_t menu_next_vrr_ns, menu_next_wait0, menu_next_wait1; /* VRR screen and its measured waits */

static void menu_grid_defaults(void)
{
    grid_force = menu_next_force, grid_wide = 0, grid_vrr_ns = menu_next_vrr_ns, grid_pace = 0, grid_own_at = 0;
    grid_waits[0] = menu_next_wait0, grid_waits[1] = menu_next_wait1, grid_waits_n = 0;
    grid_clock_us = menu_next_clock_us;
}

/* one game frame with no upscaler call (a menu screen), advancing the stand-in display clock by work_ns */
static void menu_step(struct scene_run *r, uint64_t work_ns)
{
    const uint64_t until = drawn_tsc + work_ns;
    pace_run(until);
    drawn_tsc = until;
    scene_step(r, 0, 0, 1.0f, -1);
}

/* Run menu frames (upscaler calls stay put) until menu_fast owns the flip. Returns the zero-based frame, or -1. */
static int menu_run_until_fast(struct scene_run *r, uint64_t work_ns, int max_frames)
{
    for (int i = 0; i < max_frames; i++) {
        menu_step(r, work_ns);
        if (r->t->s->added_per_frame == 0 && r->t->s->copy == NG_COPY_SHOWING)
            return i;
    }
    return -1;
}

/* Every stand-in GPU pass counted by inject_test.c/inject_text.h, for "nothing ran on a held frame". */
static int menu_all_passes(void)
{
    return copies + blends + blends_hdr + overlays + overlays_hdr + tile_copies + warps + warps_hdr + motion_passes +
           post_passes + sharpens + sharpens_hdr + post_copies + text_passes + text_hdr_passes + ui_masks_run +
           ui_checks_run + ui_huds_run + ui_motions_run;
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

/* Stable 60 FPS stretch of 150 menu frames (>= 1.5 s, mid-window after 80) on the 120 Hz display, reusing the
 * same accounting as menu_speed_case; when hdr=1 the 10-bit variant must run with no 8-bit pass. */
static void menu_stable60(struct session *t, struct scene_run *r, int hdr, uint32_t target, uint64_t work_ns,
                          int stable_n, int mid_i, int fps_lo, int fps_hi)
{
    const uint32_t base_s = t->s->show_flips, base_e = t->s->extra_flips, base_ft = t->s->first_twice;
    const uint32_t base_mix = t->s->mix_frames, base_sm = t->s->scene_mix, base_sr = t->s->scene_real;
    const uint32_t base_post = t->s->post_frames, base_done = (uint32_t)done_markers;
    const uint64_t base_flip = t->s->flip_status[0];
    const int sharp0 = sharpens, blend0 = blends, warp0 = warps, ov0 = overlays, txt0 = text_passes;
    const int sharp_h0 = sharpens_hdr, sharp_bad0 = sharpen_hdr_bad;
    const uint32_t held0 = t->s->hdr_held;
    int mid_r = -1, mid_t = -1;
    uint64_t elapsed = (uint64_t)-1, t_start = 0;
    for (int i = 0; i < stable_n; i++) {
        if (!i)
            t_start = drawn_tsc;
        menu_step(r, work_ns);
        if (i + 1 == mid_i)
            mid_r = (int)t->s->fps[0], mid_t = (int)t->s->fps[2];
        if (i + 1 == stable_n)
            elapsed = drawn_tsc - t_start;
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
    menu_ck("stable.post_done", "post_emit and stage done marker run every menu frame",
            dpost == (uint32_t)stable_n && ddone >= (uint32_t)stable_n);
    menu_ck("stable.elapsed", "elapsed stable time >= 1.5 s (drawn ticks/tsc_hz)",
            elapsed * 1000ull >= 1500ull * t->s->tsc_hz);
    menu_ck("stable.R", "counter R matches target (and mid-window R too)",
            t->s->fps[0] >= (uint32_t)fps_lo && t->s->fps[0] <= (uint32_t)fps_hi &&
            mid_r >= fps_lo && mid_r <= fps_hi);
    menu_ck("stable.G0", "counter G is 0", t->s->fps[1] == 0);
    menu_ck("stable.T", "counter T advances and matches target (flip_status refreshed)",
            t->s->fps[2] >= (uint32_t)fps_lo && t->s->fps[2] <= (uint32_t)fps_hi &&
            mid_t >= fps_lo && mid_t <= fps_hi && dflip >= (uint64_t)(stable_n - 15) &&
            dflip <= (uint64_t)(stable_n + 5));
    if (hdr)
        menu_ck("stable.hdr_10bit", "10-bit menu frames use HDR sharpening and no 8-bit pass; hdr_hold stays quiet",
                t->s->hdr_on == 1 && (t->s->hdr_why == NG_HDR_TESTED || t->s->hdr_why == NG_HDR_FORCED_ON) &&
                sharpens_hdr - sharp_h0 >= stable_n && sharpen_hdr_bad == sharp_bad0 && sharpens == sharp0 &&
                blends == blend0 && warps == warp0 && overlays == ov0 && text_passes == txt0 && t->s->hdr_held == held0);
    printf("METRICS %s-stable target=%u frames=%d elapsed_us=%llu dshow=%u dextra=%u dfirst=%u dmix=%u dsm=%u dsr=%u "
           "dpost=%u ddone=%u dflip=%llu fps=%u/%u/%u mid=%d/%d sharp8=%d sharp10=%d\n",
           menu_case_id, target, stable_n, (unsigned long long)(elapsed / 1000ull), ds, de, dft, dmix, dsm, dsr, dpost,
           ddone, (unsigned long long)dflip, t->s->fps[0], t->s->fps[1], t->s->fps[2], mid_r, mid_t,
           sharpens - sharp0, sharpens_hdr - sharp_h0);
}

/* Leave menu_fast by resuming the upscaler, then 24 gameplay frames at 40/80/120 */
static void menu_exit_normal_checks(struct session *t, struct scene_run *r)
{
    int exited = -1;
    for (int i = 0; i < 8; i++) {
        grid_step_cut(r, 10000000ull, 0);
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
        grid_step_cut(r, 10000000ull, 0);
    const uint32_t ds2 = t->s->show_flips - ws, de2 = t->s->extra_flips - we;
    menu_ck("exit.normal_counts", "normal exit shows 24 game frames and 46..48 added flips in 24 world frames",
            ds2 == 24 && de2 >= 46 && de2 <= 48);
    menu_ck("exit.R40", "counter R returns to about 40", t->s->fps[0] >= 35 && t->s->fps[0] <= 45);
    menu_ck("exit.G80", "counter G returns to about 80", t->s->fps[1] >= 70 && t->s->fps[1] <= 90);
    menu_ck("exit.T120", "counter T returns to about 120", t->s->fps[2] >= 110 && t->s->fps[2] <= 130);
    printf("METRICS %s-exit exited_at=%d dshow=%u dextra=%u fps=%u/%u/%u\n",
           menu_case_id, exited, ds2, de2, t->s->fps[0], t->s->fps[1], t->s->fps[2]);
}

/* Forced HDR 10-bit from the start (cfg.hdr=1, 10-bit registration and buffers): immediate hdr_on, no hold, no
 * veto, stable 60 FPS menu on the 10-bit variant with no 8-bit passes, then normal 40/80/120 exit. */
static void menu_hdr_settled_case(struct session *t, const char *stub, const char *core, struct ng_launch *l)
{
    menu_case_begin("case-hdr");
    struct scene_run r;
    const uint64_t attr4 = l->attribute[4], exp0 = l->expand_calls;
    const int sharp_pre = sharpens, blend_pre = blends, warp_pre = warps, ov_pre = overlays, txt_pre = text_passes;
    scene_fill = 0xc5;
    l->attribute[4] = 0x8100000022000000ull;
    grid_cfg_hdr = 1; /* cfg.hdr=1 for this session */
    menu_ck("setup", "forced HDR 10-bit session starts SHOWING with 2 added frames",
            menu_session_start(t, stub, core, l, &r, 60, MENU_STEP_LIFTED));
    grid_cfg_hdr = 0;
    menu_ck("hdr.forced_on", "hdr=1 is immediate (hdr_on=1, FORCED_ON, no hold, no test, no veto)",
            t->s->hdr_on == 1 && t->s->hdr_why == NG_HDR_FORCED_ON && t->s->hdr_test == NG_HDR_TEST_NONE &&
            t->s->hdr_held == 0 && t->s->hdr_held_out == 0 && t->s->hdr_pauses == 0 && !t->s->hdr_paused &&
            t->s->copy == NG_COPY_SHOWING && t->s->added_per_frame == 2);
    const int fast = menu_run_until_fast(&r, 10000000ull, 320);
    menu_ck("enter.fast", "detector reaches menu_fast with added_per_frame=0 and HDR already settled",
            fast >= 0 && t->s->added_per_frame == 0 && t->s->copy == NG_COPY_SHOWING && t->s->hdr_on == 1);
    menu_ck("enter.no_8bit", "delta of 8-bit sharpen/mix/motion/text passes is 0 across setup and menu entry",
            sharpens == sharp_pre && blends == blend_pre && warps == warp_pre && overlays == ov_pre &&
            text_passes == txt_pre);
    menu_stable60(t, &r, 1, 60, 10000000ull, 150, 80, 55, 65);
    menu_exit_normal_checks(t, &r);
    menu_stop_session(t, core);
    l->attribute[4] = attr4, l->expand_calls = exp0;
    scene_fill = -1;
    menu_case_end();
}

/* Self-detected 10-bit from the start (hdr=0, registration 0x81, 0xc5 buffers): the initial hdr_hold lasts ~48
 * frames (47..49) before settling; then the 120 FPS menu runs on the 10-bit variant. */
static void menu_hdr_auto_case(struct session *t, const char *stub, const char *core, struct ng_launch *l)
{
    menu_case_begin("case-hdr-auto");
    struct scene_run r;
    const uint64_t attr4 = l->attribute[4], exp0 = l->expand_calls;
    const int sharp_pre = sharpens, blend_pre = blends, warp_pre = warps, ov_pre = overlays, txt_pre = text_passes;
    scene_fill = 0xc5;
    l->attribute[4] = 0x8100000022000000ull;
    menu_ck("setup", "self-detected HDR 10-bit session starts SHOWING with 2 added frames",
            menu_session_start(t, stub, core, l, &r, 120, MENU_STEP_LIFTED));
    menu_ck("hdr.hold_initial", "initial hdr_hold lasts 47..49 frames; path settles on TESTED",
            t->s->hdr_on == 1 && t->s->hdr_why == NG_HDR_TESTED && t->s->hdr_test == 1 &&
            t->s->hdr_held >= 47 && t->s->hdr_held <= 49 && t->s->hdr_held_out == 0 && t->s->hdr_pauses == 0);
    const int fast = menu_run_until_fast(&r, 7000000ull, 320);
    menu_ck("enter.fast", "detector reaches menu_fast with added_per_frame=0 on settled 10-bit",
            fast >= 0 && t->s->added_per_frame == 0 && t->s->copy == NG_COPY_SHOWING && t->s->hdr_on == 1);
    menu_ck("enter.no_8bit", "delta of 8-bit sharpen/mix/motion/text passes is 0 across setup and menu entry",
            sharpens == sharp_pre && blends == blend_pre && warps == warp_pre && overlays == ov_pre &&
            text_passes == txt_pre);
    menu_stable60(t, &r, 1, 120, 7000000ull, 220, 110, 110, 130);
    menu_stop_session(t, core);
    l->attribute[4] = attr4, l->expand_calls = exp0;
    scene_fill = -1;
    menu_case_end();
}

/* HDR 10-bit registration arriving mid-menu: hdr_poll sees the new buffers, hdr_hold shows the game's own frames
 * with no NG pass (no 8-bit pass over 10-bit buffers), then the settled 10-bit path resumes with HDR sharpening and
 * still no 8-bit sharpen/mix/text pass. hdr_rehold=1 makes the hold apply to the mid-session registration. */
static void menu_hdr_case(struct session *t, const char *stub, const char *core, struct ng_launch *l)
{
    menu_case_begin("case-hdr-hold");
    struct scene_run r;
    const uint64_t attr4 = l->attribute[4], exp0 = l->expand_calls;
    menu_ck("setup", "8-bit menu session starts SHOWING with 2 added frames",
            menu_session_start(t, stub, core, l, &r, 60, MENU_STEP_LIFTED));
    const int fast = menu_run_until_fast(&r, 10000000ull, 320);
    menu_ck("enter.fast", "detector reaches menu_fast with added_per_frame=0",
            fast >= 0 && t->s->added_per_frame == 0 && t->s->copy == NG_COPY_SHOWING);
    const int sharp_pre = sharpens, post_pre = post_passes;
    for (int i = 0; i < 8; i++)
        menu_step(&r, 10000000ull);
    menu_ck("menu.8bit_passes", "steady 8-bit menu frames run POST sharpening before the HDR switch",
            sharpens > sharp_pre && post_passes > post_pre && t->s->hdr_on == 0 && t->s->copy == NG_COPY_SHOWING);

    const int sharp_b = sharpens, sharp_h_b = sharpens_hdr, blend_b = blends, blend_h_b = blends_hdr;
    const int warp_b = warps, warp_h_b = warps_hdr, ov_b = overlays, ov_h_b = overlays_hdr;
    const int text_b = text_passes, text_h_b = text_hdr_passes, postcopy_b = post_copies;
    const uint32_t held0 = t->s->hdr_held, held_out0 = t->s->hdr_held_out;
    const uint32_t gw0 = t->s->grid_waits, fl0 = t->s->flip_status[0], ef0_b = t->s->extra_flips;
    t->s->cfg.hdr_rehold = 1, t->s->cfg_set = 1;
    scene_fill = 0xc5; /* opaque 10-bit words (top byte >= 0xc0, not 0xff) */
    l->attribute[4] = 0x8100000022000000ull, l->expand_calls = exp0 + 1;
    memset((void *)(uintptr_t)l->game_buffer[0], 0xc5, l->block_bytes);
    memset((void *)(uintptr_t)l->game_buffer[1], 0xc5, l->block_bytes);
    int hdr_at = -1, held_frames = 0, held_pass_bad = 0, held_show_bad = 0;
    for (int i = 0; i < 160; i++) {
        const uint32_t hb = t->s->hdr_held, sb = t->s->show_flips, pb = t->s->post_frames;
        const int p0 = menu_all_passes();
        menu_step(&r, 10000000ull);
        if (t->s->hdr_held != hb) {
            held_frames++;
            if (menu_all_passes() != p0)
                held_pass_bad = 1;
            if (t->s->show_flips != sb || t->s->post_frames != pb)
                held_show_bad = 1;
        }
        if (t->s->hdr_on) {
            hdr_at = i;
            break;
        }
    }
    menu_ck("hdr.settle", "hdr_poll settles on 10-bit path (NG_HDR_TESTED) after 3 buffer-test answers",
            hdr_at >= 45 && hdr_at <= 52 && t->s->hdr_on == 1 && t->s->hdr_why == NG_HDR_TESTED && t->s->hdr_test == 1);
    menu_ck("hdr.hold_frames", "hdr_hold held the 47-ish unsettled 10-bit frames and never ran out",
            held_frames >= 44 && held_frames <= 50 && held_frames == (int)(t->s->hdr_held - held0) &&
            t->s->hdr_held_out == held_out0);
    menu_ck("hdr.hold_no_passes", "every hdr_held frame showed the game's frame alone: zero NG passes, show_flips and post_frames still",
            held_pass_bad == 0 && held_show_bad == 0);
    menu_ck("hdr.hold_pacing", "while held, k*vblank grid pacing and flip_status continue without added frames",
            t->s->grid_waits - gw0 >= (uint32_t)held_frames - 1u && t->s->flip_status[0] >= fl0 + (uint32_t)held_frames / 2u &&
            t->s->grid_period == 2ull * t->s->vblank_ticks && t->s->added_per_frame == 0 && t->s->extra_flips == ef0_b);
    menu_ck("hdr.no_8bit_before", "no 8-bit sharpen/mix/motion/text pass ran over the 10-bit buffers or during hold",
            sharpens == sharp_b && blends == blend_b && warps == warp_b && overlays == ov_b && text_passes == text_b);

    menu_stable60(t, &r, 1, 60, 10000000ull, 150, 80, 55, 65);
    menu_ck("hdr.no_8bit_after", "still no 8-bit sharpen/mix/motion/text pass after settling on 10-bit",
            sharpens == sharp_b && blends == blend_b && warps == warp_b && overlays == ov_b && text_passes == text_b);
    printf("METRICS case-hdr-hold fast=%d hdr_at=%d held=%d/%u held_out=%u sharp8=%d sharp10=%d blend8=%d warp8=%d "
           "overlay8=%d text8=%d postcopy=%d blendh10=%d warph10=%d overlayh10=%d texth10=%d\n",
           fast, hdr_at, held_frames, t->s->hdr_held, t->s->hdr_held_out, sharpens - sharp_b, sharpens_hdr - sharp_h_b,
           blends - blend_b, warps - warp_b, overlays - ov_b, text_passes - text_b, post_copies - postcopy_b,
           blends_hdr - blend_h_b, warps_hdr - warp_h_b, overlays_hdr - ov_h_b, text_hdr_passes - text_h_b);

    t->s->cfg.hdr_rehold = 0, t->s->cfg_set = 1;
    l->attribute[4] = attr4, l->expand_calls = exp0;
    scene_fill = -1;
    menu_stop_session(t, core);
    menu_case_end();
}

/* enabled=0 while menu_fast owns the stage: PAUSED at once, no added frames or menu passes while paused, then
 * enabled=1 resumes normal gameplay. After that, re-entering menu_fast needs two fresh 0.5 s clean windows. */
static void menu_live_off_case(struct session *t, const char *stub, const char *core, struct ng_launch *l)
{
    menu_case_begin("case-exit-off");
    struct scene_run r;
    menu_ck("setup", "menu session starts SHOWING with 2 added frames",
            menu_session_start(t, stub, core, l, &r, 60, MENU_STEP_LIFTED));
    const int fast = menu_run_until_fast(&r, 10000000ull, 320);
    menu_ck("enter.fast", "detector reaches menu_fast with added_per_frame=0",
            fast >= 0 && t->s->added_per_frame == 0 && t->s->copy == NG_COPY_SHOWING);
    for (int i = 0; i < 10; i++)
        menu_step(&r, 10000000ull);

    const uint32_t sf0 = t->s->show_flips, ef0 = t->s->extra_flips, pf0 = t->s->post_frames;
    const int sharp0 = sharpens, sharp_h0 = sharpens_hdr, pp0 = post_passes;
    t->s->cfg.enabled = 0, t->s->cfg_set = 1;
    menu_step(&r, 10000000ull);
    menu_ck("pause.state", "enabled=0 inside menu_fast ends the stage to PAUSED, added=0 and restores the game's flip rate",
            t->s->copy == NG_COPY_PAUSED && t->s->state == NG_ST_RUNNING && t->s->gpu_busy == 0 &&
            t->s->added_per_frame == 0 && flip_rate == t->s->rate_restore);
    menu_ck("pause.no_menu_work", "the pause flip emits no menu show_flip, added flip, POST or sharpening pass",
            t->s->show_flips == sf0 && t->s->extra_flips == ef0 && t->s->post_frames == pf0 && sharpens == sharp0 &&
            sharpens_hdr == sharp_h0 && post_passes == pp0);

    const uint32_t sf_p = t->s->show_flips, ef_p = t->s->extra_flips, pf_p = t->s->post_frames;
    const uint32_t stub_flips0 = t->s->flips;
    const int sharp_p = sharpens, sharp_hp = sharpens_hdr, pp_p = post_passes;
    for (int i = 0; i < 20; i++)
        menu_step(&r, 10000000ull);
    menu_ck("paused.stays_paused", "20 paused frames keep PAUSED, added=0, no menu/added flips or POST/sharpening, game keeps flipping",
            t->s->copy == NG_COPY_PAUSED && t->s->state == NG_ST_RUNNING && t->s->added_per_frame == 0 &&
            t->s->show_flips == sf_p && t->s->extra_flips == ef_p && t->s->post_frames == pf_p && sharpens == sharp_p &&
            sharpens_hdr == sharp_hp && post_passes == pp_p && t->s->flips >= stub_flips0 + 20);
    menu_ck("paused.off_row", "Frame Generation Off reaches its 40 FPS row decision (OWN or HELD)",
            t->s->off_fps == 40 && (t->s->off_why == NG_OFF_OWN || t->s->off_why == NG_OFF_HELD));

    t->s->cfg.enabled = 1, t->s->cfg_set = 1;
    int resumed = -1;
    for (int i = 0; i < 8; i++) {
        grid_step_cut(&r, 10000000ull, 0);
        if (t->s->copy == NG_COPY_SHOWING && t->s->added_per_frame == 2) {
            resumed = i;
            break;
        }
    }
    menu_ck("resume.showing", "enabled=1 on an upscaler call returns to SHOWING with 2 added frames and rate 0",
            resumed >= 0 && resumed <= 6 && t->s->copy == NG_COPY_SHOWING && t->s->added_per_frame == 2 &&
            flip_rate == 0 && t->s->gpu_busy == 1);
    const uint32_t sf_r = t->s->show_flips, ef_r = t->s->extra_flips;
    for (int i = 0; i < 24; i++)
        grid_step_cut(&r, 10000000ull, 0);
    menu_ck("resume.normal", "24 gameplay frames keep SHOWING, added_per_frame=2 and grow added flips",
            t->s->copy == NG_COPY_SHOWING && t->s->added_per_frame == 2 && t->s->extra_flips > ef_r &&
            t->s->show_flips >= sf_r + 24);
    menu_ck("resume.R40", "counter R returns to about 40", t->s->fps[0] >= 35 && t->s->fps[0] <= 45);
    menu_ck("resume.G80", "counter G returns to about 80", t->s->fps[1] >= 70 && t->s->fps[1] <= 90);
    menu_ck("resume.T120", "counter T returns to about 120", t->s->fps[2] >= 110 && t->s->fps[2] <= 130);

    const uint64_t t_switch = drawn_tsc, tsc = t->s->tsc_hz ? t->s->tsc_hz : 1000000000ull;
    const uint32_t ef_switch = t->s->extra_flips;
    int re_at = -1, early = 0;
    uint64_t re_elapsed = 0;
    for (int i = 0; i < 360; i++) {
        menu_step(&r, 10000000ull);
        const uint64_t el = drawn_tsc - t_switch;
        if (t->s->added_per_frame == 0 && t->s->copy == NG_COPY_SHOWING) {
            re_at = i, re_elapsed = el;
            if (el * 1000ull < 950ull * tsc)
                early = 1;
            break;
        }
    }
    const uint64_t re_ms = re_elapsed * 1000ull / tsc;
    menu_ck("reenter.two_windows", "after resume, menu_fast re-entry needs two fresh 0.5 s windows (>=950 ms, <=2500 ms)",
            re_at >= 0 && early == 0 && re_ms >= 950 && re_ms <= 2500);
    const uint32_t sf_m = t->s->show_flips, ef_m = t->s->extra_flips;
    for (int i = 0; i < 8; i++)
        menu_step(&r, 10000000ull);
    menu_ck("reenter.stable", "re-entered menu_fast runs 8 clean frames with zero added flips",
            t->s->added_per_frame == 0 && t->s->copy == NG_COPY_SHOWING && t->s->show_flips - sf_m == 8 &&
            t->s->extra_flips == ef_m);
    printf("METRICS case-exit-off pause_flips=%u extra_before=%u extra_resume=%u reenter_at=%d reenter_ms=%llu extra_switch=%u "
           "off_why=%u off_fps=%u\n", t->s->show_flips - sf_m, ef0, ef_r - ef0, re_at, (unsigned long long)re_ms,
           t->s->extra_flips - ef_switch, t->s->off_why, (unsigned)t->s->off_fps);
    menu_stop_session(t, core);
    menu_case_end();
}

/* stop=1 while the menu phase runs: the first flip ends the stage (DONE, rate restored, gpu_busy 0), the next frees
 * NG's GPU and core memory and reaches NG_ST_STOPPED without any NG pass on those flips. */
static void menu_live_stop_case(struct session *t, const char *stub, const char *core, struct ng_launch *l)
{
    menu_case_begin("case-stop-menu");
    struct scene_run r;
    menu_ck("setup", "menu session starts SHOWING with 2 added frames",
            menu_session_start(t, stub, core, l, &r, 60, MENU_STEP_LIFTED));
    const int fast = menu_run_until_fast(&r, 10000000ull, 320);
    menu_ck("enter.fast", "detector reaches menu_fast with added_per_frame=0",
            fast >= 0 && t->s->added_per_frame == 0 && t->s->copy == NG_COPY_SHOWING);
    for (int i = 0; i < 10; i++)
        menu_step(&r, 10000000ull);
    const uint32_t sf = t->s->show_flips, ef = t->s->extra_flips, pf = t->s->post_frames;
    const int sharp0 = sharpens, sharp_h0 = sharpens_hdr, pp0 = post_passes;
    menu_ck("stop.pre", "menu is live before stop with gpu_busy set", t->s->state == NG_ST_RUNNING &&
            t->s->copy == NG_COPY_SHOWING && t->s->gpu_busy == 1);
    t->s->stop = 1;
    menu_step(&r, 10000000ull);
    int stop_frames = 1;
    menu_ck("stop.first_flip", "stop=1 in menu ends the stage on the first flip: DONE, rate restored, gpu_busy=0, no NG work",
            t->s->state == NG_ST_RUNNING && t->s->copy == NG_COPY_DONE && t->s->gpu_busy == 0 &&
            flip_rate == t->s->rate_restore && t->s->show_flips == sf && t->s->extra_flips == ef &&
            t->s->post_frames == pf && sharpens == sharp0 && sharpens_hdr == sharp_h0 && post_passes == pp0);
    menu_step(&r, 10000000ull);
    stop_frames++;
    menu_ck("stop.second_flip", "next flip returns NG GPU/core memory and reaches NG_ST_STOPPED cleanly",
            t->s->state == NG_ST_STOPPED && (t->s->released & 3u) == 3u && t->s->gpu_busy == 0 &&
            flip_rate == t->s->rate_restore && t->s->show_flips == sf && t->s->extra_flips == ef &&
            t->s->post_frames == pf);
    for (int i = 0; i < 5; i++)
        menu_step(&r, 10000000ull);
    menu_ck("stop.idle_clean", "5 flips after stop keep NG_ST_STOPPED with no added frames or POST passes",
            t->s->state == NG_ST_STOPPED && t->s->show_flips == sf && t->s->extra_flips == ef &&
            t->s->post_frames == pf && sharpens == sharp0 && sharpens_hdr == sharp_h0 && post_passes == pp0);
    menu_ck("stop.within40", "NG_ST_STOPPED reached cleanly in <= 40 frames", stop_frames <= 40);
    printf("METRICS case-stop-menu fast=%d stop_frames=%d released=%u rate=%d restore=%d show_flips=%u extra_flips=%u\n",
           fast, stop_frames, t->s->released, flip_rate, (int)t->s->rate_restore, t->s->show_flips, t->s->extra_flips);
    menu_stop_session(t, core);
    menu_case_end();
}

/* VRR screen misread as fixed 120 Hz (grid_vrr=0, no grid_vblank; microsecond status times block the fit): a pile
 * over queue_base is pending at the first menu_fast grid_hold; it drains once using g->vblank_ticks and the next
 * frames pace at 2*vblank_ticks (60->120 target 60). Reports the expected and observed first wait. */
static void menu_vrr_queue_case(struct session *t, const char *stub, const char *core, struct ng_launch *l)
{
    menu_case_begin("case-vrr-queue");
    struct scene_run r;
    menu_next_clock_us = 1;
    menu_next_force = 0;
    menu_next_vrr_ns = ng_vblank_119hz(1000000000ull);
    menu_next_wait0 = menu_next_wait1 = ng_vblank_119hz(1000000000ull) - 1000ull; /* plus 1 us tick read = exact 119.88 Hz */
    menu_ck("setup", "VRR screen measured as fixed 120 Hz starts SHOWING with 2 added frames",
            menu_session_start(t, stub, core, l, &r, 60, MENU_STEP_LIFTED));
    menu_next_clock_us = 0, menu_next_force = 0, menu_next_vrr_ns = 0, menu_next_wait0 = menu_next_wait1 = 0;
    menu_ck("start.misread", "display runs at 119.88 Hz, grid_vrr=0, grid_vblank=0/no fit",
            t->s->grid_vrr == 0 && t->s->grid_vblank == 0 && t->s->grid_fits == 0 &&
            t->s->vblank_ticks == ng_vblank_119hz(t->s->tsc_hz) && t->s->copy == NG_COPY_SHOWING &&
            t->s->added_per_frame == 2);

    int fast = -1, waiting = -1, q_after = -1, drains = 0, seen_trigger = 0, menu_enter_seen = 0;
    uint64_t wait_obs = 0;
    uint32_t prev_s = t->s->show_flips, prev_e = t->s->extra_flips, prev_p = t->s->post_frames;
    for (int i = 0; i < 600; i++) {
        const int first_menu = menu_enter_seen;
        const uint64_t gw0 = t->s->grid_wait_ticks;
        const int q0 = (int)(sim_tail - sim_head);
        menu_step(&r, first_menu ? 0ull : 6000000ull);
        const uint32_t s = t->s->show_flips, e = t->s->extra_flips, p = t->s->post_frames;
        if (first_menu) {
            if (t->s->added_per_frame == 0 && t->s->copy == NG_COPY_SHOWING) {
                fast = i, waiting = q0, wait_obs = t->s->grid_wait_ticks - gw0;
                q_after = (int)(sim_tail - sim_head);
            }
            break;
        }
        if (!seen_trigger) {
            if (s == prev_s && e == prev_e && p == prev_p)
                seen_trigger = 1;
        } else if (!menu_enter_seen) {
            if (s == prev_s + 1 && p == prev_p + 1 && e == prev_e)
                drains++;
            else if (s == prev_s && e == prev_e && p == prev_p && (drains == 0 || drains >= 12))
                menu_enter_seen = 1;
        }
        prev_s = s, prev_e = e, prev_p = p;
    }
    const uint64_t show_hold = (uint64_t)t->s->rate_asked + 1u;
    const uint64_t unit = show_hold * t->s->vblank_ticks;
    uint64_t expected = waiting > (int)t->s->queue_base
                            ? (uint64_t)(waiting - (int)t->s->queue_base) * unit
                            : 0;
    /* A tick read before grid_hold may let sim_run show one VRR flip of the pile already due; the observed
     * wait then belongs to waiting-1. Both candidates still verify the exact formula. */
    const int candidate_ok = expected > 0 && wait_obs >= expected && wait_obs <= expected + 4000ull;
    if (!candidate_ok && waiting - 1 > (int)t->s->queue_base) {
        const uint64_t alt = (uint64_t)(waiting - 1 - (int)t->s->queue_base) * unit;
        if (wait_obs >= alt && wait_obs <= alt + 4000ull)
            waiting--, expected = alt;
    }
    menu_ck("enter.fast", "detector reaches menu_fast with added_per_frame=0", fast >= 0 &&
            t->s->added_per_frame == 0 && t->s->copy == NG_COPY_SHOWING);
    menu_ck("enter.drain12", "pending drain emits 12 flips with zero added before the first menu frame", drains == 12);
    menu_ck("drain.pending", "flip queue over queue_base is pending at the first grid_hold",
            waiting > (int)t->s->queue_base);
    menu_ck("drain.used", "first grid_hold drains once from core vblank_ticks with grid_vblank=0",
            t->s->grid_drains == 1 && t->s->grid_vblank == 0 && t->s->grid_fits == 0 && t->s->grid_vrr == 0);
    menu_ck("drain.first_wait", "first grid_hold waits (waiting-queue_base)*show_hold*vblank_ticks",
            show_hold == 1 && expected > 0 && wait_obs >= expected && wait_obs <= expected + 4000ull);
    menu_ck("drain.queue_after", "after the drain the queue is no higher than queue_base + 1",
            q_after >= 0 && q_after <= (int)t->s->queue_base + 1);
    menu_ck("drain.queue_base", "flip_status read after grid_hold sees the waiting queue at or under queue_base",
            (uint32_t)(t->s->flip_status[6] >> 32) <= t->s->queue_base);

    const uint32_t sf = t->s->show_flips, ef = t->s->extra_flips, gw = t->s->grid_waits, ga = t->s->grid_anchors;
    const uint32_t base_post = t->s->post_frames, base_done = (uint32_t)done_markers;
    const uint32_t base_ft = t->s->first_twice, base_mix = t->s->mix_frames;
    const uint32_t base_sm = t->s->scene_mix, base_sr = t->s->scene_real;
    const uint64_t base_flip = t->s->flip_status[0], t0 = drawn_tsc;
    enum { stable_n = 120 };
    for (int i = 0; i < stable_n; i++)
        menu_step(&r, 6000000ull);
    const uint64_t elapsed = drawn_tsc - t0;
    const uint32_t ds = t->s->show_flips - sf, de = t->s->extra_flips - ef;
    const uint32_t dpost = t->s->post_frames - base_post, ddone = (uint32_t)done_markers - base_done;
    const uint32_t dft = t->s->first_twice - base_ft, dmix = t->s->mix_frames - base_mix;
    const uint32_t dsm = t->s->scene_mix - base_sm, dsr = t->s->scene_real - base_sr;
    const uint64_t dflip = t->s->flip_status[0] - base_flip;
    menu_ck("stable.show_flips", "one game flip shown per menu frame", ds == stable_n);
    menu_ck("stable.extra_zero", "delta extra_flips is 0 in stable menu", de == 0);
    menu_ck("stable.copies_zero", "delta first_twice, mix_frames, scene_mix, scene_real are all 0",
            dft == 0 && dmix == 0 && dsm == 0 && dsr == 0);
    menu_ck("stable.added_zero", "added_per_frame stays 0 and copy stays SHOWING",
            t->s->added_per_frame == 0 && t->s->copy == NG_COPY_SHOWING);
    menu_ck("stable.post_done", "post_emit and stage done marker run every menu frame",
            dpost == stable_n && ddone >= stable_n);
    menu_ck("stable.elapsed", "elapsed stable time >= 1.5 s", elapsed * 1000ull >= 1500ull * t->s->tsc_hz);
    menu_ck("stable.paced", "120 menu frames pace at 2*vblank_ticks using vblank_ticks, grid_vblank still 0",
            t->s->grid_vblank == 0 && t->s->grid_fits == 0 && t->s->grid_vrr == 0 && t->s->grid_drains == 1 &&
            t->s->grid_period == 2ull * t->s->vblank_ticks && t->s->grid_waits - gw >= (uint32_t)stable_n - 5u &&
            t->s->grid_anchors - ga <= 1u);
    menu_ck("stable.R", "counter R matches 60", t->s->fps[0] >= 55 && t->s->fps[0] <= 65);
    menu_ck("stable.G0", "counter G is 0", t->s->fps[1] == 0);
    menu_ck("stable.T", "counter T advances and matches 60",
            t->s->fps[2] >= 55 && t->s->fps[2] <= 65 && dflip >= (uint64_t)(stable_n - 15) &&
            dflip <= (uint64_t)(stable_n + 5));
    printf("METRICS case-vrr-queue fast=%d waiting=%d queue_base=%u expected_wait=%llu observed_wait=%llu "
           "waiting_unit=%llu vblank_ticks=%llu show_hold=%llu drains=%u q_after=%d stable_dshow=%u dflip=%llu fps=%u/%u/%u\n",
           fast, waiting, t->s->queue_base, (unsigned long long)expected, (unsigned long long)wait_obs,
           (unsigned long long)unit, (unsigned long long)t->s->vblank_ticks, (unsigned long long)show_hold,
           t->s->grid_drains, q_after, ds, (unsigned long long)dflip, t->s->fps[0], t->s->fps[1], t->s->fps[2]);
    menu_exit_normal_checks(t, &r);
    menu_stop_session(t, core);
    grid_clock_us = 0, sim_clock_us = 0, menu_next_clock_us = 0, menu_next_force = 0;
    menu_next_vrr_ns = 0, menu_next_wait0 = menu_next_wait1 = 0;
    menu_case_end();
}

/* After leaving menu_fast by resumed upscaler and returning to normal 40->120, a new stretch without upscaler calls
 * must not enter before two fresh 0.5 s clean windows: the first window keeps adding frames, entry takes ~1 s plus
 * the 12 MOTION_DRAIN frames, then the 60 FPS menu keeps the stable accounting. */
static void menu_reentry_case(struct session *t, const char *stub, const char *core, struct ng_launch *l)
{
    menu_case_begin("case-reentry");
    struct scene_run r;
    menu_ck("setup", "menu session starts SHOWING with 2 added frames",
            menu_session_start(t, stub, core, l, &r, 60, MENU_STEP_LIFTED));
    const int fast = menu_run_until_fast(&r, 10000000ull, 320);
    menu_ck("enter.fast", "detector reaches menu_fast with added_per_frame=0",
            fast >= 0 && t->s->added_per_frame == 0 && t->s->copy == NG_COPY_SHOWING);
    for (int i = 0; i < 10; i++)
        menu_step(&r, 10000000ull);
    menu_exit_normal_checks(t, &r);

    const uint64_t t_switch = drawn_tsc, tsc = t->s->tsc_hz ? t->s->tsc_hz : 1000000000ull;
    const uint32_t extra_switch = t->s->extra_flips;
    uint32_t prev_s = t->s->show_flips, prev_e = t->s->extra_flips;
    int single = 0, first_win_grew = 0, re_at = -1, early = 0;
    uint64_t re_elapsed = 0;
    for (int i = 0; i < 400; i++) {
        menu_step(&r, 10000000ull);
        const uint32_t s = t->s->show_flips, e = t->s->extra_flips;
        if (e > prev_e)
            single = 0;
        else if (s == prev_s + 1)
            single++;
        prev_s = s, prev_e = e;
        const uint64_t el = drawn_tsc - t_switch;
        if (el < 450000000ull && e > extra_switch)
            first_win_grew = 1;
        if (t->s->added_per_frame == 0 && t->s->copy == NG_COPY_SHOWING) {
            re_at = i, re_elapsed = el;
            if (el * 1000ull < 950ull * tsc)
                early = 1;
            break;
        }
    }
    const uint64_t re_ms = re_elapsed * 1000ull / tsc;
    menu_ck("reentry.two_windows", "re-entry needs two fresh 0.5 s windows (>=950 ms, <=2500 ms)",
            re_at >= 0 && early == 0 && re_ms >= 950 && re_ms <= 2500);
    menu_ck("reentry.first_window_adds", "first clean window keeps adding frames (extra_flips grows before entry)",
            first_win_grew == 1);
    menu_ck("reentry.drain12", "12 MOTION_DRAIN frames plus first menu frame emit one flip each with zero added",
            single == 13);
    printf("METRICS case-reentry fast=%d reenter_at=%d reenter_ms=%llu extra_switch=%u extra_at_entry=%u single=%d\n",
           fast, re_at, (unsigned long long)re_ms, extra_switch, t->s->extra_flips - extra_switch, single);
    menu_stable60(t, &r, 0, 60, 10000000ull, 150, 80, 55, 65);
    menu_exit_normal_checks(t, &r);
    menu_stop_session(t, core);
    menu_case_end();
}

/* 8-bit registration with 10-bit pixels (0xc5): the buffer test vetoes (NG_HDR_VETO), hdr_paused exits menu_fast
 * through PAUSED without menu work; restoring 8-bit pixels lifts the veto and re-entry needs two fresh clean windows. */
static void menu_hdr_veto_case(struct session *t, const char *stub, const char *core, struct ng_launch *l)
{
    menu_case_begin("case-hdr-veto");
    struct scene_run r;
    const uint64_t attr4 = l->attribute[4];
    scene_fill = 0xff;
    menu_ck("setup", "8-bit SDR menu session starts SHOWING with 2 added frames",
            menu_session_start(t, stub, core, l, &r, 60, MENU_STEP_LIFTED));
    const int fast = menu_run_until_fast(&r, 10000000ull, 320);
    menu_ck("enter.fast", "detector reaches menu_fast with hdr_on=0",
            fast >= 0 && t->s->added_per_frame == 0 && t->s->copy == NG_COPY_SHOWING && t->s->hdr_on == 0);
    for (int i = 0; i < 8; i++)
        menu_step(&r, 10000000ull);
    scene_fill = 0xc5; /* 10-bit pixels over an 8-bit registration: three buffer answers veto */
    int veto_at = -1;
    for (int i = 0; i < 120 && veto_at < 0; i++) {
        menu_step(&r, 10000000ull);
        if (t->s->hdr_paused)
            veto_at = i;
    }
    menu_ck("veto.trigger", "buffer test vetoes 10-bit pixels on 8-bit registration (hdr_paused, NG_HDR_VETO)",
            veto_at >= 0 && t->s->hdr_paused && t->s->hdr_why == NG_HDR_VETO && t->s->hdr_test == 1 && t->s->hdr_on == 0);
    menu_step(&r, 10000000ull);
    menu_ck("veto.paused_exit", "hdr_paused leaves menu_fast to NG_COPY_PAUSED cleanly",
            t->s->copy == NG_COPY_PAUSED && t->s->state == NG_ST_RUNNING && t->s->hdr_paused && t->s->hdr_why == NG_HDR_VETO);
    const uint32_t sf_p = t->s->show_flips, ef_p = t->s->extra_flips, pf_p = t->s->post_frames;
    const int sharp_p = sharpens, pp_p = post_passes;
    for (int i = 0; i < 20; i++)
        menu_step(&r, 10000000ull);
    menu_ck("veto.no_menu_work", "20 paused veto frames keep PAUSED with no show/add flip or POST pass",
            t->s->copy == NG_COPY_PAUSED && t->s->hdr_paused && t->s->show_flips == sf_p &&
            t->s->extra_flips == ef_p && t->s->post_frames == pf_p && sharpens == sharp_p && post_passes == pp_p);
    scene_fill = 0xff; /* back to 8-bit pixels: buffer answers clear the veto via hdr_watch */
    int resumed = -1;
    uint64_t resume_start = 0, resume_end = 0;
    for (int i = 0; i < 200 && resumed < 0; i++) {
        const uint64_t t_step = drawn_tsc; /* start of this 10 ms frame, before detector arms inside show_flip */
        menu_step(&r, 10000000ull);
        if (t->s->copy == NG_COPY_SHOWING)
            resumed = i, resume_start = t_step, resume_end = drawn_tsc;
    }
    menu_ck("veto.lift_8bit", "restoring 8-bit pixels lifts the veto and resumes SHOWING with added=2",
            resumed >= 0 && t->s->copy == NG_COPY_SHOWING && !t->s->hdr_paused && t->s->hdr_on == 0 &&
            t->s->hdr_why == NG_HDR_REGISTERED_8 && t->s->added_per_frame == 2);
    /* menu_flip arms the detector after this frame's 10 ms work step, so arm >= resume_start + 10 ms; require
     * entry at least 1000 ms after that lower bound (>= 1010 ms from resume_start) and <= 2500 ms. */
    const uint64_t tsc = t->s->tsc_hz ? t->s->tsc_hz : 1000000000ull;
    const uint64_t work_ticks = 10000000ull * tsc / 1000000000ull;
    const uint64_t min_reentry_ticks = tsc + work_ticks;
    int re_at = -1;
    uint64_t re_elapsed = 0, re_elapsed_end = 0;
    for (int i = 0; i < 360; i++) {
        menu_step(&r, 10000000ull);
        if (t->s->added_per_frame == 0 && t->s->copy == NG_COPY_SHOWING) {
            re_at = i, re_elapsed = drawn_tsc - resume_start, re_elapsed_end = drawn_tsc - resume_end;
            break;
        }
    }
    const uint64_t re_ms = re_elapsed * 1000ull / tsc;
    const uint64_t re_ms_end = re_elapsed_end * 1000ull / tsc;
    const uint64_t re_ms_arm_lb = re_elapsed > work_ticks ? (re_elapsed - work_ticks) * 1000ull / tsc : 0ull;
    const uint64_t resume_frame_us = (resume_end - resume_start) * 1000000ull / tsc;
    menu_ck("veto.reentry_two_windows",
            "two complete 0.5 s windows after arm lower bound (resume_start+10 ms): re-entry >=1000 ms from arm_lb and <=2500 ms",
            re_at >= 0 && re_elapsed >= min_reentry_ticks && re_ms <= 2500);
    const uint32_t sf_m = t->s->show_flips, ef_m = t->s->extra_flips;
    for (int i = 0; i < 8; i++)
        menu_step(&r, 10000000ull);
    menu_ck("veto.reentry_stable", "re-entered SDR menu runs 8 clean frames without added flips",
            t->s->added_per_frame == 0 && t->s->copy == NG_COPY_SHOWING && t->s->hdr_on == 0 &&
            t->s->show_flips - sf_m == 8 && t->s->extra_flips == ef_m);
    printf("METRICS case-hdr-veto fast=%d veto_at=%d resumed=%d resume_frame_us=%llu reentry_at=%d "
           "reentry_ms=%llu reentry_ms_arm_lb=%llu reentry_ms_end=%llu hdr_test=%u pauses=%u\n",
           fast, veto_at, resumed, (unsigned long long)resume_frame_us, re_at, (unsigned long long)re_ms,
           (unsigned long long)re_ms_arm_lb, (unsigned long long)re_ms_end, t->s->hdr_test, t->s->hdr_pauses);
    menu_stop_session(t, core);
    l->attribute[4] = attr4;
    scene_fill = -1;
    menu_case_end();
}

/* enabled=0 from launch with menu_fps=60: menu_mode_allowed is false and the stage never enters menu_fast; with
 * stay=1 it ends at NG_COPY_PAUSED (Frame Generation Off), not confused with menu_fps=0. */
static void menu_neg_enabled_off_case(struct session *t, const char *stub, const char *core, struct ng_launch *l)
{
    menu_case_begin("case-neg-enabled-off");
    struct scene_run r;
    menu_grid_defaults();
    grid_begin(1000000000ull / 120, 5000000);
    start(t, stub, core);
    t->s->launch_at = (uint64_t)(uintptr_t)l;
    t->s->stay = 1;
    t->s->tsc_hz = 1000000000ull;
    t->s->fn_usleep = (uint64_t)(uintptr_t)fake_usleep;
    t->s->cfg.enabled = 0, t->s->cfg.queue = 2, t->s->cfg.guard = 1, t->s->cfg.mode = 1;
    t->s->cfg.pace_grid = 1, t->s->cfg.rate_again = NG_DEF_rate_again, t->s->cfg.hdr = grid_cfg_hdr;
    t->s->cfg.menu_fps = 60, t->s->cfg.fps_counter = 1, t->s->cfg.sharpen = 40, t->s->cfg.color = 0;
    t->s->run_mode = 1, t->s->run_force = grid_force, t->s->run_flip_wide = grid_wide;
    t->s->rate_own_at = grid_own_at, t->s->cfg.vrr_pace = grid_pace;
    pace_sim_set(grid_pace ? t->s : NULL);
    t->s->cfg_set = 1;
    flip_rate = 1, rate_calls = queue_now = 0;
    menu_step_word = MENU_STEP_LIFTED;
    t->s->step_at = (uint64_t)(uintptr_t)&menu_step_word, t->s->step_stock = MENU_STEP_STOCK;
    r = (struct scene_run){ t, l, core, (struct ng_apply *)((uint8_t *)t->s + NG_APPLY_OFFSET), 1, 1, 1.0f, 0 };
    struct ng_apply *a = r.apply;
    a->magic = NG_APPLY_MAGIC;
    a->words_at[NG_APPLY_MOTION] = 1;
    for (int i = 0; i < 8; i++)
        a->words[NG_APPLY_MOTION][i] = 0x55550000u + (uint32_t)i;
    a->words[NG_APPLY_MOTION][1] = 0xc1d00000u, a->words[NG_APPLY_MOTION][2] = 23u | 63u << 14;
    a->words_at[NG_APPLY_DEPTH] = 1;
    a->words[NG_APPLY_DEPTH][0] = 0x66660000u;
    int paused_at = -1;
    for (int i = 0; i < 400; i++) {
        grid_step(&r, 40000000ull);
        if (t->s->copy == NG_COPY_PAUSED) {
            paused_at = i;
            break;
        }
    }
    t->s->queue_base = 2;
    menu_ck("setup.paused", "enabled=0 from launch reaches PAUSED without menu_fast (added/show/extra/warps 0)",
            paused_at >= 0 && t->s->copy == NG_COPY_PAUSED && t->s->state == NG_ST_RUNNING &&
            t->s->added_per_frame == 0 && t->s->show_flips == 0 && t->s->extra_flips == 0 && t->s->warp_frames == 0);
    const uint32_t flips0 = t->s->flips;
    for (int i = 0; i < 30; i++)
        menu_step(&r, 10000000ull);
    menu_ck("stays_off_no_menu", "30 more frames stay PAUSED with no menu path, show/extra/post/warps 0, game flips continue",
            t->s->copy == NG_COPY_PAUSED && t->s->state == NG_ST_RUNNING && t->s->added_per_frame == 0 &&
            t->s->show_flips == 0 && t->s->extra_flips == 0 && t->s->post_frames == 0 && t->s->warp_frames == 0 &&
            t->s->flips >= flips0 + 30);
    menu_ck("off_row", "reaches the 40 FPS Off row decision (OWN or HELD)",
            t->s->off_fps == 40 && (t->s->off_why == NG_OFF_OWN || t->s->off_why == NG_OFF_HELD));
    printf("METRICS case-neg-enabled-off paused_at=%d copy=%u added=%u show_flips=%u extra_flips=%u post=%u warps=%u off_fps=%u\n",
           paused_at, t->s->copy, t->s->added_per_frame, t->s->show_flips, t->s->extra_flips, t->s->post_frames,
           t->s->warp_frames, (unsigned)t->s->off_fps);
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

    menu_hdr_settled_case(t, stub, core, l);
    menu_hdr_auto_case(t, stub, core, l);
    menu_hdr_case(t, stub, core, l);
    menu_hdr_veto_case(t, stub, core, l);
    menu_live_off_case(t, stub, core, l);
    menu_live_stop_case(t, stub, core, l);
    menu_vrr_queue_case(t, stub, core, l);
    menu_reentry_case(t, stub, core, l);
    menu_neg_enabled_off_case(t, stub, core, l);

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
    const int ef = fails - fails0; /* independent EXPECT failures (grid_start/grid_stop/start); menu_ck only bumps menu_fails */
    printf("MENU_RESULT passed=%d total=%d expect_fails=%d\n", menu_checks - menu_fails, menu_checks + ef, ef);
    return (menu_fails || ef) != 0;
}
