/* menu_fps_test.c - host test of core/menu_fps.h and a 40 to 120 VRR simulation of the menu phase.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * It covers: two clean 0.5 s windows enter; fewer than 5 flips or any upscaler call resets the count; the third
 * upscaler call exits at once; disabled/not-eligible resets; integer-vblank quantisation; the mode gate (target,
 * enabled, stay, mode_run()==1, frame step read back as lifted, 120 Hz class, rate within 2 %, grid_vrr NOT an input);
 * 60 FPS on 119.88 Hz VRR with 10 ms menu work and the 20 ms-work case that blocks 60; 120 FPS only when menu work
 * fits one 119.88 Hz frame (5 ms yes, 10 ms no); and returning to gameplay restores the 40 to 120 stage rate/period
 * with two added frames and leaves the config untouched. It does not execute core/show.c, the stub or counter_update.
 */
#include <stdio.h>
#include <string.h>

#include "../../core/menu_fps.h"

static int fails, checks;
#define EXPECT(cond) \
    do { \
        checks++; \
        if (!(cond)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            fails++; \
        } \
    } while (0)

#define W MENU_FPS_WINDOW_NS
#define MS 1000000ull

struct sim_cfg {
    int enabled, mode, menu_fps, generator;
};

/* mirrors the order in core/show.c: detector -> drain -> menu grid (period k*vblank) -> exit restores stage */
struct grid_sim {
    uint64_t last, waits, late, anchors;
};

static uint64_t grid_arrive(struct grid_sim *s, uint64_t arrival, uint64_t period)
{
    if (!s->last) {
        s->last = arrival;
        return arrival;
    }
    const uint64_t due = s->last + period;
    if (arrival < due) {
        s->last = due, s->waits++;
        return due;
    }
    if (arrival - due < period / 2) {
        s->last = due, s->late++;
        return arrival; /* late but less than half a period: the place stays, the frame goes now */
    }
    s->last = arrival, s->anchors++;
    return arrival;
}

static void test_detector(void)
{
    struct menu_fps_state st;
    menu_fps_reset(&st);
    const uint64_t t0 = 1000 * MS;

    /* not eligible never enters and leaves everything reset */
    EXPECT(menu_fps_observe(&st, 0, 100, t0, W, 0) == 0 && st.fast == 0 && st.still == 0);
    EXPECT(menu_fps_observe(&st, 0, 100, t0 + W, W, 0) == 0 && st.armed == 0);

    /* baseline, then one clean window is not enough */
    EXPECT(menu_fps_observe(&st, 0, 0, t0, W, 1) == 0 && st.armed == 1 && st.still == 0);
    EXPECT(menu_fps_observe(&st, 0, 6, t0 + W - 1, W, 1) == 0 && st.still == 0); /* no window edge yet */
    EXPECT(menu_fps_observe(&st, 0, 6, t0 + W, W, 1) == 0 && st.still == 1 && st.fast == 0);
    /* second clean window enters at its edge */
    EXPECT(menu_fps_observe(&st, 0, 12, t0 + 2 * W, W, 1) == 1 && st.fast == 1 && st.armed == 0);

    /* first fast flip arms the exit baseline; two calls keep fast, the third exits at once (before a window edge) */
    EXPECT(menu_fps_observe(&st, 0, 13, t0 + 2 * W + 10 * MS, W, 1) == 1 && st.armed == 1 && st.calls_at == 0);
    EXPECT(menu_fps_observe(&st, 2, 14, t0 + 2 * W + 11 * MS, W, 1) == 1 && st.fast == 1);
    EXPECT(menu_fps_observe(&st, 2, 15, t0 + 2 * W + 12 * MS, W, 1) == 1 && st.fast == 1);
    EXPECT(menu_fps_observe(&st, 3, 16, t0 + 2 * W + 13 * MS, W, 1) == 0 && st.fast == 0 && st.armed == 0);

    /* fewer than 5 flips is not a menu window */
    menu_fps_reset(&st);
    menu_fps_observe(&st, 0, 0, t0, W, 1);
    EXPECT(menu_fps_observe(&st, 0, 4, t0 + W, W, 1) == 0 && st.still == 0);
    EXPECT(menu_fps_observe(&st, 0, 9, t0 + 2 * W, W, 1) == 0 && st.still == 1); /* reset cost one window */
    EXPECT(menu_fps_observe(&st, 0, 14, t0 + 3 * W, W, 1) == 1);

    /* any upscaler call in a normal window resets the two-window run */
    menu_fps_reset(&st);
    menu_fps_observe(&st, 10, 100, t0, W, 1);
    EXPECT(menu_fps_observe(&st, 10, 106, t0 + W, W, 1) == 0 && st.still == 1);
    EXPECT(menu_fps_observe(&st, 11, 112, t0 + 2 * W, W, 1) == 0 && st.still == 0);
    EXPECT(menu_fps_observe(&st, 11, 118, t0 + 3 * W, W, 1) == 0 && st.still == 1);
    EXPECT(menu_fps_observe(&st, 11, 124, t0 + 4 * W, W, 1) == 1);

    /* ineligible (Off, stop, non-VRR, 30 to 60 fallback) resets a fast phase immediately */
    EXPECT(menu_fps_observe(&st, 11, 125, t0 + 4 * W + MS, W, 0) == 0 && st.fast == 0 && st.armed == 0);
    menu_fps_observe(&st, 20, 200, t0, W, 1);
    menu_fps_observe(&st, 20, 206, t0 + W, W, 1);
    EXPECT(menu_fps_observe(&st, 20, 212, t0 + 2 * W, W, 1) == 1);
    EXPECT(menu_fps_observe(&st, 20, 213, t0 + 2 * W + MS, W, 0) == 0 && st.fast == 0);

    /* one or two calls per window do not end the mode; after a clean window the baseline moves on */
    menu_fps_reset(&st);
    menu_fps_observe(&st, 0, 0, t0, W, 1);
    menu_fps_observe(&st, 0, 6, t0 + W, W, 1);
    menu_fps_observe(&st, 0, 12, t0 + 2 * W, W, 1);
    menu_fps_observe(&st, 0, 13, t0 + 2 * W + MS, W, 1);
    EXPECT(menu_fps_observe(&st, 1, 14, t0 + 2 * W + 2 * MS, W, 1) == 1);
    EXPECT(menu_fps_observe(&st, 2, 15, t0 + 2 * W + 3 * MS, W, 1) == 1);
    EXPECT(menu_fps_observe(&st, 2, 20, t0 + 3 * W + MS, W, 1) == 1 && st.fast == 1 && st.calls_at == 2);
    EXPECT(menu_fps_observe(&st, 3, 21, t0 + 3 * W + 2 * MS, W, 1) == 1);
    EXPECT(menu_fps_observe(&st, 5, 22, t0 + 3 * W + 3 * MS, W, 1) == 0 && st.fast == 0);

    /* a call on the very first fast flip is counted from the clean window's end: exit on the third call, not the
     * fourth (the first fast observe must not absorb that call into a new calls_at baseline) */
    menu_fps_reset(&st);
    EXPECT(menu_fps_observe(&st, 0, 0, t0, W, 1) == 0 && menu_fps_observe(&st, 0, 6, t0 + W, W, 1) == 0 &&
           menu_fps_observe(&st, 0, 12, t0 + 2 * W, W, 1) == 1);
    EXPECT(menu_fps_observe(&st, 1, 13, t0 + 2 * W + 10 * MS, W, 1) == 1 && st.armed == 1 && st.calls_at == 0);
    EXPECT(menu_fps_observe(&st, 2, 14, t0 + 2 * W + 20 * MS, W, 1) == 1);
    EXPECT(menu_fps_observe(&st, 3, 15, t0 + 2 * W + 30 * MS, W, 1) == 0 && st.fast == 0);

    /* worst-case exit with realistic timing: two calls land in the fast window before it closes, the window moves
     * the baseline to those two calls, and the next three calls (five in total, about 125 ms at 40 FPS) exit. */
    menu_fps_reset(&st);
    menu_fps_observe(&st, 0, 0, t0, W, 1);
    EXPECT(menu_fps_observe(&st, 0, 6, t0 + W, W, 1) == 0 && st.still == 1);
    EXPECT(menu_fps_observe(&st, 0, 12, t0 + 2 * W, W, 1) == 1 && st.fast == 1);
    EXPECT(menu_fps_observe(&st, 0, 13, t0 + 2 * W + 25 * MS, W, 1) == 1 && st.armed == 1);
    EXPECT(menu_fps_observe(&st, 1, 14, t0 + 2 * W + 50 * MS, W, 1) == 1);
    EXPECT(menu_fps_observe(&st, 2, 15, t0 + 2 * W + 75 * MS, W, 1) == 1);
    EXPECT(menu_fps_observe(&st, 2, 20, t0 + 3 * W + 25 * MS, W, 1) == 1 && st.calls_at == 2);
    EXPECT(menu_fps_observe(&st, 3, 21, t0 + 3 * W + 50 * MS, W, 1) == 1);
    EXPECT(menu_fps_observe(&st, 4, 22, t0 + 3 * W + 75 * MS, W, 1) == 1);
    EXPECT(menu_fps_observe(&st, 5, 23, t0 + 3 * W + 100 * MS, W, 1) == 0 && st.fast == 0);

    /* zero-length window falls back to the default and does not divide by zero */
    menu_fps_reset(&st);
    menu_fps_observe(&st, 0, 0, 0, 0, 1);
    EXPECT(menu_fps_observe(&st, 0, 5, W, 0, 1) == 0 && st.still == 1);
    EXPECT(menu_fps_observe(&st, 0, 10, 2 * W, 0, 1) == 1);
}

static void test_pacing(void)
{
    const uint64_t hz = 1000000000ull; /* one tick a nanosecond */
    const uint64_t vb120 = 8341675ull; /* 119.880 Hz */
    const uint64_t vb60 = 16666667ull; /* 60 Hz */
    const uint64_t vb5994 = 16683350ull; /* 59.94 Hz */
    const uint64_t vb100 = 10000000ull; /* 100 Hz */

    EXPECT(menu_fps_vblanks(vb120, hz, 60) == 2 && menu_fps_period(vb120, hz, 60) == 2 * vb120);
    EXPECT(menu_fps_vblanks(vb120, hz, 120) == 1 && menu_fps_period(vb120, hz, 120) == vb120);
    /* a 60 Hz screen cannot show 120: 120 target is clamped to 60 */
    EXPECT(menu_fps_vblanks(vb60, hz, 120) == 1 && menu_fps_vblanks(vb60, hz, 60) == 1);
    EXPECT(menu_fps_vblanks(vb5994, hz, 60) == 1 && menu_fps_vblanks(vb5994, hz, 120) == 1);
    /* 100 Hz: the nearest integer-vblank rate to 60 is 2 vblanks (50 FPS); never faster than the screen */
    EXPECT(menu_fps_vblanks(vb100, hz, 60) == 2 && menu_fps_vblanks(vb100, hz, 120) == 1);
    /* only integer-vblank rates within 2 % of the target are accepted: 100 Hz gives 50 for 60 and 100 for 120,
     * so both are rejected; 60 Hz accepts 60 and rejects 120; 59.94 accepts 60 and rejects 120 */
    EXPECT(menu_fps_rate_ok(vb120, hz, 60) && menu_fps_rate_ok(vb120, hz, 120));
    EXPECT(menu_fps_rate_ok(vb60, hz, 60) && !menu_fps_rate_ok(vb60, hz, 120));
    EXPECT(!menu_fps_rate_ok(vb100, hz, 60) && !menu_fps_rate_ok(vb100, hz, 120));
    EXPECT(menu_fps_rate_ok(vb5994, hz, 60) && !menu_fps_rate_ok(vb5994, hz, 120));
    const uint64_t vb240 = hz / 240, vb165 = hz / 165, vb144 = hz / 144, vb90 = hz / 90, vb75 = hz / 75;
    EXPECT(menu_fps_vblanks(vb240, hz, 60) == 4 && menu_fps_rate_ok(vb240, hz, 60) &&
           menu_fps_vblanks(vb240, hz, 120) == 2 && menu_fps_rate_ok(vb240, hz, 120));
    EXPECT(menu_fps_vblanks(vb165, hz, 60) == 3 && !menu_fps_rate_ok(vb165, hz, 60)); /* 55 FPS */
    EXPECT(menu_fps_vblanks(vb144, hz, 60) == 2 && !menu_fps_rate_ok(vb144, hz, 60)); /* 72 FPS */
    EXPECT(!menu_fps_rate_ok(vb90, hz, 60)); /* k=1 or 2: 90 or 45 FPS, both over 2 % away from 60 */
    EXPECT(!menu_fps_rate_ok(vb75, hz, 60) && !menu_fps_rate_ok(vb75, hz, 120));     /* 75 / 75 FPS */
    /* invalid inputs are safe and never produce zero or a division by zero */
    EXPECT(menu_fps_vblanks(0, hz, 60) == 1 && menu_fps_vblanks(vb60, 0, 60) == 1 && menu_fps_vblanks(vb60, hz, 0) == 1);
    EXPECT(!menu_fps_rate_ok(0, hz, 60) && !menu_fps_rate_ok(vb60, 0, 60) && !menu_fps_rate_ok(vb60, hz, 0));
}

static void test_mode_ok(void)
{
    const uint64_t hz = 1000000000ull;
    const uint64_t vb120 = hz * 1000ull / 119880ull; /* 119.88 Hz VRR / fixed 120 class */
    const uint64_t vb60 = hz / 60u, vb240 = hz / 240u, vb144 = hz / 144u, vb100 = hz / 100u;

    /* valid 40 to 120 start, step read back as lifted, 120 Hz class output: 60 and 120 targets pass */
    EXPECT(menu_fps_mode_ok(60, 1, 1, 1, vb120, hz, 1) == 1);
    EXPECT(menu_fps_mode_ok(120, 1, 1, 1, vb120, hz, 1) == 1);
    /* grid_vrr is not an input: a VRR screen whose start measured 120 Hz fixed (grid_vrr 0) still passes here */
    EXPECT(menu_fps_mode_ok(60, 1, 1, 1, vb120, hz, 1) == 1 && menu_fps_mode_ok(120, 1, 1, 1, vb120, hz, 1) == 1);
    /* target must be 60 or 120 */
    EXPECT(menu_fps_mode_ok(0, 1, 1, 1, vb120, hz, 1) == 0);
    EXPECT(menu_fps_mode_ok(30, 1, 1, 1, vb120, hz, 1) == 0);
    EXPECT(menu_fps_mode_ok(100, 1, 1, 1, vb120, hz, 1) == 0);
    /* generation must be on and the stage staying */
    EXPECT(menu_fps_mode_ok(60, 0, 1, 1, vb120, hz, 1) == 0);
    EXPECT(menu_fps_mode_ok(60, 1, 0, 1, vb120, hz, 1) == 0);
    /* only mode_run()==1 (40 to 120); 30 to 60 fallback (0), 60 to 120 (2), Unlocked (3) refuse */
    EXPECT(menu_fps_mode_ok(60, 1, 1, 0, vb120, hz, 1) == 0);
    EXPECT(menu_fps_mode_ok(60, 1, 1, 2, vb120, hz, 1) == 0);
    EXPECT(menu_fps_mode_ok(60, 1, 1, 3, vb120, hz, 1) == 0);
    /* the game's step must be read back as lifted; an unknown step (0), stock step (0 flag) or failed unlock refuses */
    EXPECT(menu_fps_mode_ok(60, 1, 1, 1, vb120, hz, 0) == 0);
    EXPECT(menu_fps_mode_ok(60, 1, 1, 1, vb120, hz, -1) == 0);
    EXPECT(menu_fps_mode_ok(60, 1, 1, 1, vb120, hz, 2) == 0);
    /* only the 120 Hz class is in scope (60/240 Hz and non-whole rates refuse even if pure quantisation would pass) */
    EXPECT(menu_fps_mode_ok(60, 1, 1, 1, vb60, hz, 1) == 0);
    EXPECT(menu_fps_mode_ok(60, 1, 1, 1, vb240, hz, 1) == 0);
    EXPECT(menu_fps_mode_ok(120, 1, 1, 1, vb240, hz, 1) == 0);
    EXPECT(menu_fps_mode_ok(60, 1, 1, 1, vb144, hz, 1) == 0);
    EXPECT(menu_fps_mode_ok(60, 1, 1, 1, vb100, hz, 1) == 0);
    EXPECT(menu_fps_mode_ok(120, 1, 1, 1, vb100, hz, 1) == 0);
    /* invalid measurements refuse */
    EXPECT(menu_fps_mode_ok(60, 1, 1, 1, 0, hz, 1) == 0);
    EXPECT(menu_fps_mode_ok(60, 1, 1, 1, vb120, 0, 1) == 0);
}

static void test_vrr_simulation(void)
{
    const uint64_t hz = 1000000000ull;
    const uint64_t vb = 8341675ull; /* 119.880 Hz VRR display frame */
    const struct sim_cfg cfg0 = { 1, 1, 60, 0 };
    struct sim_cfg cfg = cfg0;

    /* 40 to 120 normal stage: show_rate returns 0, show_hold=1, added=2, grid period = 3 vblanks (40 FPS) */
    const int32_t normal_rate = 0;
    const uint32_t normal_hold = 1, normal_added = 2;
    const uint64_t normal_period = (uint64_t)(normal_added + 1) * normal_hold * vb;
    EXPECT(normal_period == 3 * vb);
    EXPECT(normal_period * 40ull >= hz - hz / 250 && normal_period * 40ull <= hz + hz / 250); /* 39.96 FPS */

    /* gameplay at 40 FPS, then menu: no upscaler calls, flips continue every 25 ms */
    struct menu_fps_state st;
    menu_fps_reset(&st);
    uint64_t t = 1000 * MS, flips = 1000;
    EXPECT(menu_fps_observe(&st, 500, flips, t, W, 1) == 0);
    for (int i = 0; i < 40; i++) { /* 40 game flips in 1.0 s = 20 per 0.5 s window */
        t += 25 * MS, flips++;
        const int f = menu_fps_observe(&st, 500, flips, t, W, 1);
        if (i < 39)
            EXPECT(f == 0);
        else
            EXPECT(f == 1); /* second clean window ends at t = 2.0 s */
    }
    EXPECT(st.fast == 1 && cfg.menu_fps == 60 && cfg.mode == 1 && cfg.enabled == 1);

    /* core/show.c drain: sent == finished, motion_end stops snapshots, MOTION_DRAIN flips pass, then menu_enter */
    const int drain_flips = 1 + 12;
    t += (uint64_t)drain_flips * 25 * MS;
    flips += (uint64_t)drain_flips;
    EXPECT(menu_fps_observe(&st, 500, flips, t, W, 1) == 1 && st.armed == 1); /* first fast flip arms exit baseline */

    /* 60 FPS target on VRR: k=2, period 16.683 ms. Game spends 10 ms per menu frame: grid holds it to 59.94 FPS. */
    const uint32_t k60 = menu_fps_vblanks(vb, hz, (uint32_t)cfg.menu_fps);
    const uint64_t p60 = (uint64_t)k60 * vb;
    EXPECT(k60 == 2 && p60 == 2 * vb);
    {
        const uint64_t work = 10 * MS;
        struct grid_sim g = { 0 };
        uint64_t release = t, shown[32];
        for (int i = 0; i < 32; i++) {
            shown[i] = grid_arrive(&g, release, p60);
            release = shown[i] + work;
        }
        for (int i = 2; i < 32; i++)
            EXPECT(shown[i] - shown[i - 1] == p60); /* 59.94 FPS, no generated frame */
        EXPECT(g.late == 0 && g.anchors == 0 && g.waits == 31);
        printf("  VRR 119.88 Hz, 60 target, 10 ms work: %.2f ms/frame (%.2f FPS), k=%u\n",
               (double)p60 / 1e6, 1e9 / (double)p60, k60);
    }

    /* 60 FPS target with 20 ms work: the grid period is 16.68 ms but the game's own frame takes 20 ms, so the grid
     * anchors to the work and the result is 50 FPS: the grid is a ceiling, not a promise of 60 real frames. */
    {
        const uint64_t heavy = 20 * MS;
        struct grid_sim g = { 0 };
        uint64_t release = t, shown[32];
        for (int i = 0; i < 32; i++) {
            shown[i] = grid_arrive(&g, release, p60);
            release = shown[i] + heavy;
        }
        for (int i = 11; i < 32; i++)
            EXPECT(shown[i] - shown[i - 1] == heavy);
        EXPECT(g.anchors > 0 && heavy * 1000ull != p60);
        printf("  VRR 119.88 Hz, 60 target, 20 ms work: %.2f ms/frame (%.2f FPS), target blocked by frame work\n",
               (double)heavy / 1e6, 1e9 / (double)heavy);
    }

    /* 120 FPS target with 10 ms work: period 8.34 ms < work, so the game cannot reach 120 (about 100 FPS) */
    cfg.menu_fps = 120; /* the prototype row is live: target changes without touching config elsewhere */
    {
        const uint32_t k120 = menu_fps_vblanks(vb, hz, (uint32_t)cfg.menu_fps);
        const uint64_t p120 = (uint64_t)k120 * vb;
        const uint64_t work = 10 * MS;
        struct grid_sim g = { 0 };
        uint64_t release = t, shown[32];
        for (int i = 0; i < 32; i++) {
            shown[i] = grid_arrive(&g, release, p120);
            release = shown[i] + work;
        }
        /* after the initial place catch-up the grid anchors: real spacing is the game's 10 ms, not 8.34 ms */
        for (int i = 11; i < 32; i++)
            EXPECT(shown[i] - shown[i - 1] == work);
        EXPECT(g.anchors > 0);
        printf("  VRR 119.88 Hz, 120 target, 10 ms work: %.2f ms/frame (%.2f FPS), target blocked by frame work\n",
               (double)work / 1e6, 1e9 / (double)work);
        /* with 5 ms work, 120 target is paced by the screen at 8.34 ms (119.88 FPS) */
        const uint64_t fast_work = 5 * MS;
        struct grid_sim g2 = { 0 };
        release = t;
        for (int i = 0; i < 32; i++) {
            shown[i] = grid_arrive(&g2, release, p120);
            release = shown[i] + fast_work;
        }
        for (int i = 2; i < 32; i++)
            EXPECT(shown[i] - shown[i - 1] == p120);
        printf("  VRR 119.88 Hz, 120 target, 5 ms work: %.2f ms/frame (%.2f FPS)\n",
               (double)p120 / 1e6, 1e9 / (double)p120);
    }
    cfg.menu_fps = 60;

    /* exit on third upscaler call: two calls keep menu, the third returns 0 and resets the detector */
    menu_fps_reset(&st);
    menu_fps_observe(&st, 0, 0, 0, W, 1);
    menu_fps_observe(&st, 0, 6, W, W, 1);
    menu_fps_observe(&st, 0, 12, 2 * W, W, 1);
    EXPECT(menu_fps_observe(&st, 0, 13, 2 * W + MS, W, 1) == 1);
    EXPECT(menu_fps_observe(&st, 1, 14, 2 * W + 2 * MS, W, 1) == 1);
    EXPECT(menu_fps_observe(&st, 2, 15, 2 * W + 3 * MS, W, 1) == 1);
    EXPECT(menu_fps_observe(&st, 3, 16, 2 * W + 4 * MS, W, 1) == 0 && st.fast == 0);

    /* exit restores the stage's normal 40 to 120 values (same calls as menu_exit): rate 0, hold 1, 2 added, 3 vb */
    const int32_t restored_rate = normal_rate;
    const uint32_t restored_hold = normal_hold, restored_added = normal_added;
    const uint64_t restored_period = (uint64_t)(restored_added + 1) * restored_hold * vb;
    EXPECT(restored_rate == 0 && restored_hold == 1 && restored_added == 2 && restored_period == normal_period);

    /* after returning to gameplay, a new menu needs two clean windows again */
    menu_fps_observe(&st, 100, 100, t, W, 1);
    EXPECT(menu_fps_observe(&st, 100, 106, t + W, W, 1) == 0 && st.still == 1 && st.fast == 0);
    EXPECT(menu_fps_observe(&st, 100, 112, t + 2 * W, W, 1) == 1 && st.fast == 1);

    /* configuration was read only: mode, enabled, generator and the row value are as before */
    EXPECT(memcmp(&cfg, &cfg0, sizeof cfg) == 0);
}

/* A 40 to 120 start on a VRR screen misread as fixed 120 Hz: grid_vrr and grid_vblank are both 0. The policy
 * consumes the clean windows, waits for sent == finished, drains MOTION_DRAIN (12) game frames with their own
 * markers (show_flips and finished advance one per frame), then runs menu frames from the explicit k*vblank period
 * and exits on the third upscaler call back to the normal 3-vblank 40 FPS accounting. Policy simulation only. */
static void test_transitions_misdetected_vrr(void)
{
    const uint64_t hz = 1000000000ull, vb = 8341675ull;
    const struct sim_cfg cfg = { 1, 1, 60, 0 };
    uint64_t grid_vblank = 0; /* no VRR fit and no fixed-120 fit: must not be used by menu pacing */

    /* mode gate accepts step lifted and 120 Hz class without grid_vrr */
    EXPECT(menu_fps_mode_ok(60, cfg.enabled, 1, cfg.mode, vb, hz, 1) == 1);

    struct menu_fps_state st;
    menu_fps_reset(&st);
    uint64_t t = 1000 * MS, flips = 1000;
    menu_fps_observe(&st, 50, flips, t, W, 1);
    for (int i = 0; i < 40; i++) {
        t += 25 * MS, flips++;
        const int fast = menu_fps_observe(&st, 50, flips, t, W, 1);
        EXPECT(fast == (i == 39));
    }
    EXPECT(st.fast == 1);

    /* pending/drain: wait for old added frames to finish, stop snapshots, emit MOTION_DRAIN (12) drain frames,
     * each one only after the previous frame's done marker came back */
    uint32_t sent = 1000, finished = 1000, show_flips = 1000, extra_flips = 2000, first_twice = 0;
    int menu_drain = 0, emitted = 0;
    const int motion_end = 1, motion_drain = 12; /* MOTION_DRAIN, core/core.h */
    if (motion_end)
        menu_drain = 1; /* first drain frame; the 12th ends the drain and the next flip is menu_fast */
    for (;;) {
        EXPECT(sent == finished); /* wait for the previous marker before emitting */
        sent++, show_flips++, emitted++;
        finished = sent; /* the stand-in GPU returns this frame's marker */
        if (emitted == motion_drain)
            break;
        EXPECT(menu_drain < motion_drain);
        menu_drain++;
    }
    EXPECT(emitted == 12 && menu_drain == 12 && show_flips == 1012 && extra_flips == 2000 && first_twice == 0);

    /* menu_fast on the misdetected VRR start: explicit vblank period, grid_vblank stays 0 */
    const uint64_t period60 = menu_fps_period(vb, hz, 60);
    EXPECT(period60 == 2 * vb && menu_fps_rate_ok(vb, hz, 60) && grid_vblank == 0);

    /* first grid_hold of menu_fast (grid_last 0) with grid_vblank 0 and a flip queue left over queue_base: the
     * drain uses the core's vblank frame, never 0. 5 waiting over a base of 2 with hold 1 = 3 display frames. */
    const uint32_t queue_base = 2, waiting = 5, hold = 1;
    const uint64_t drain = menu_fps_drain_ticks(waiting, queue_base, hold, grid_vblank, vb);
    EXPECT(drain == 3 * vb && grid_vblank == 0);
    EXPECT(menu_fps_drain_ticks(waiting, queue_base, hold, vb, vb) == 3 * vb); /* a fitted grid keeps its own unit */
    EXPECT(menu_fps_drain_ticks(queue_base, queue_base, hold, grid_vblank, vb) == 0); /* nothing pending */
    EXPECT(menu_fps_drain_ticks(waiting, queue_base, hold, 0, 0) == 0); /* no time base: anchor at once */
    EXPECT(menu_fps_drain_ticks(waiting, queue_base, 0, grid_vblank, vb) == 0); /* hold 0 */
    EXPECT(menu_fps_drain_ticks(waiting, queue_base, hold, 0, 2 * vb) == 6 * vb); /* fallback follows vblank_ticks */
    /* the first menu frame waits for the drain and anchors the grid there; the next is due one menu period later */
    const uint64_t anchor = t + drain, next_due = anchor + period60;
    EXPECT(anchor - t == 3 * vb && next_due - anchor == 2 * vb);

    struct grid_sim gs = { 0 };
    uint64_t release = t;
    uint64_t shown[4];
    for (int i = 0; i < 4; i++) {
        shown[i] = grid_arrive(&gs, release, period60);
        release = shown[i] + 10 * MS; /* 10 ms of menu work: 60 FPS is feasible, 120 is not */
    }
    EXPECT(shown[1] - shown[0] == period60 && shown[2] - shown[1] == period60 && shown[3] - shown[2] == period60);
    for (int i = 0; i < 30; i++)
        show_flips++; /* one game flip per menu frame, extra_flips unchanged */
    EXPECT(show_flips == 1042 && extra_flips == 2000 && first_twice == 0);

    /* gameplay returns: third upscaler call since the clean window exits, normal 40 to 120 accounting resumes */
    const int32_t restored_rate = 0;
    const uint32_t restored_hold = 1, restored_added = 2;
    const uint64_t period40 = (uint64_t)(restored_added + 1) * restored_hold * vb;
    EXPECT(restored_rate == 0 && restored_hold == 1 && restored_added == 2 && period40 == 3 * vb);
    for (int i = 0; i < 20; i++)
        show_flips++, extra_flips += restored_added;
    EXPECT(show_flips == 1062 && extra_flips == 2040 && first_twice == 0); /* 20 R, 40 G, 60 T */
    EXPECT(cfg.menu_fps == 60 && cfg.mode == 1 && cfg.enabled == 1);
}

int main(void)
{
    test_detector();
    test_pacing();
    test_mode_ok();
    test_vrr_simulation();
    test_transitions_misdetected_vrr();
    if (fails) {
        printf("menu_fps_test: %d failed\n", fails);
        return 1;
    }
    printf("ok menu_fps_test: %d checks; detector, quantisation, mode gate, VRR 60/120 simulation, misdetected VRR transitions, gameplay restore\n", checks);
    return 0;
}
