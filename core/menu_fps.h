/* menu_fps.h - menu/map frame-rate detector and its display pacing (pure host-tested logic).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The game calls its upscaler once per 3D frame, but not while it draws a pause menu, the map or a loading screen:
 * there its flips go on while the upscaler's count (core/applystub.c, struct ng_apply calls) stands still.
 * The flip counter is the stub's count (struct ng_shared flips): one per game flip, added flips do not increment it.
 * A window is about half a second. Two windows in a row with no call and at least five game flips (about 10 FPS)
 * identify such a screen; three calls of the upscaler after the clean window's baseline mean gameplay is back. This
 * is behavioural: it cannot tell a pause menu from a loading screen, and it does not use core/text.c in_menu(),
 * which is tied to the settings card and the FPS counter.
 *
 * The pacing target is in vblanks: k = round(display_hz / target_fps), at least 1. A 60 Hz display asking for 120
 * is rejected by menu_fps_rate_ok (it cannot show 120); a 100 Hz display asking for 60 gives k=2 (50 FPS) and is
 * rejected too. Only rates within 2 % of the target are accepted: 119.88 Hz gives 59.94 with k=2 and 119.88 with
 * k=1; 60/120/240 Hz give their exact rate. The show.c gate (menu_fps_mode_ok) further limits this prototype to
 * the 120 Hz class (ng_display_120hz == 1): 60/240 Hz are refused there even though the pure quantisation can pace
 * them, and 30 to 60, 60 to 120 or Unlocked are outside it.
 */
#ifndef NG_CORE_MENU_FPS_H
#define NG_CORE_MENU_FPS_H

#include <stdint.h>
#include "../common/ng_launch.h" /* ng_display_120hz: the 120 Hz class of output this phase runs on */

#define MENU_FPS_WINDOW_NS   500000000ull /* 0.5 s */
#define MENU_FPS_STILL_WINDOWS 2u         /* windows in a row before entering */
#define MENU_FPS_MIN_FLIPS   5u           /* flips in a window: a living screen, not a stopped one */
#define MENU_FPS_BACK_CALLS  3u           /* upscaler calls that end the mode */

struct menu_fps_state {
    uint64_t win_at;    /* start of the current window, ns */
    uint64_t calls_at;  /* upscaler calls at its start */
    uint64_t flips_at;  /* display flips at its start */
    uint8_t armed;      /* 1 = a window is open */
    uint8_t still;      /* clean windows in a row */
    uint8_t fast;       /* 1 = in a menu-like screen, running at the menu rate */
};

static inline void menu_fps_reset(struct menu_fps_state *st)
{
    st->win_at = 0, st->calls_at = 0, st->flips_at = 0;
    st->armed = 0, st->still = 0, st->fast = 0;
}

/* One display flip. `calls` and `flips` are monotonic totals (struct ng_apply calls, the stub's flips), or any
 * monotonically advancing counters with the same meaning. eligible = 0 resets the detector and can never enter.
 * Returns st->fast after the observation. Entry happens at the end of the second clean window. Exit happens at
 * once when the third upscaler call since the current window baseline is seen while fast. If two calls land in a
 * window that closes before gameplay settles, that window moves the baseline and exit can take up to five calls
 * (about 125 ms at 40 FPS), not always three.
 */
static inline int menu_fps_observe(struct menu_fps_state *st, uint64_t calls, uint64_t flips, uint64_t now_ns,
                                   uint64_t window_ns, int eligible)
{
    if (!eligible) {
        menu_fps_reset(st);
        return 0;
    }
    if (!window_ns)
        window_ns = MENU_FPS_WINDOW_NS;
    if (st->fast && calls - st->calls_at >= MENU_FPS_BACK_CALLS) {
        menu_fps_reset(st);
        return 0;
    }
    if (!st->armed) {
        st->win_at = now_ns, st->flips_at = flips, st->armed = 1;
        if (!st->fast)
            st->calls_at = calls; /* while fast keep the window's end baseline: a call on the first fast flip counts */
        return st->fast;
    }
    if (now_ns - st->win_at < window_ns)
        return st->fast;
    const uint64_t dcalls = calls - st->calls_at, dflips = flips - st->flips_at;
    st->win_at = now_ns, st->calls_at = calls, st->flips_at = flips;
    if (st->fast)
        return 1; /* calls < MENU_FPS_BACK_CALLS, else the early check above ended it */
    if (dcalls == 0 && dflips >= MENU_FPS_MIN_FLIPS) {
        if (++st->still >= MENU_FPS_STILL_WINDOWS) {
            st->fast = 1, st->still = 0, st->armed = 0; /* re-arm the baseline at the first fast flip */
        }
    } else {
        st->still = 0;
    }
    return st->fast;
}

/* Ticks a grid that starts must wait for the flips already queued over queue_base to drain (show.c grid_hold).
 * `grid_vblank` is the display frame the grid was fitted to; when there is none (menu_fast on a 40 to 120 start
 * whose VRR screen was misread as fixed 120 Hz, so grid_vblank is 0) the core's vblank_ticks is that display frame.
 * Returns 0 when nothing is pending or there is no time base, so the caller anchors the grid at once. */
static inline uint64_t menu_fps_drain_ticks(uint32_t waiting, uint32_t queue_base, uint32_t show_hold,
                                            uint64_t grid_vblank, uint64_t vblank_ticks)
{
    const uint64_t unit = grid_vblank ? grid_vblank : vblank_ticks;
    if (waiting <= queue_base || !unit || !show_hold)
        return 0;
    return (uint64_t)(waiting - queue_base) * show_hold * unit;
}

/* Whole display frames each menu frame waits: round(display/target), never below 1 (so never above the display) */
static inline uint32_t menu_fps_vblanks(uint64_t vblank_ticks, uint64_t tsc_hz, uint32_t target_fps)
{
    if (!vblank_ticks || !tsc_hz || !target_fps)
        return 1;
    const uint64_t want = tsc_hz / target_fps; /* processor ticks of the wanted frame */
    uint64_t k = (want + vblank_ticks / 2) / vblank_ticks;
    if (k < 1)
        k = 1;
    if (k > 16)
        k = 16;
    return (uint32_t)k;
}

static inline uint64_t menu_fps_period(uint64_t vblank_ticks, uint64_t tsc_hz, uint32_t target_fps)
{
    return (uint64_t)menu_fps_vblanks(vblank_ticks, tsc_hz, target_fps) * vblank_ticks;
}

/* 1 = the integer-vblank period is within 2 % of the target frame time. Rejects 50 FPS for 60 on 100 Hz, 60 for
 * 120 on 60 Hz, 55 for 60 on 165 Hz, and accepts 59.94/119.88 Hz, 60/120/240 Hz for their matching targets. */
static inline int menu_fps_rate_ok(uint64_t vblank_ticks, uint64_t tsc_hz, uint32_t target_fps)
{
    if (!vblank_ticks || !tsc_hz || !target_fps)
        return 0;
    const uint64_t period = menu_fps_period(vblank_ticks, tsc_hz, target_fps);
    const uint64_t want = tsc_hz / target_fps;
    const uint64_t diff = period > want ? period - want : want - period;
    return diff * 50u <= want;
}

/* May the menu phase run at all? Only for a mode_run()==1 start (40 to 120, not the 30 to 60 fallback), with
 * generation enabled, the stage staying up, the game's frame step really lifted (step_lifted == 1: read back from
 * g->step_at, not assumed from the mode), on a display frame in the 120 Hz class (ng_display_120hz == 1) and with
 * the target at 60 or 120 FPS within 2 % of k whole vblanks. grid_vrr is deliberately NOT an input: a VRR screen
 * whose start measured 120 Hz fixed (grid_vrr 0) still runs on vblank_ticks = 119.88 Hz and uses explicit k*vblank.
 * 60 Hz and 240 Hz screens are outside this prototype's scope even though the pure quantisation can pace them. */
static inline int menu_fps_mode_ok(int target_fps, int enabled, int stay, int mode_run, uint64_t vblank_ticks,
                                   uint64_t tsc_hz, int step_lifted)
{
    return (target_fps == 60 || target_fps == 120) && enabled && stay && mode_run == 1 && step_lifted == 1 &&
           vblank_ticks && tsc_hz && ng_display_120hz(vblank_ticks, tsc_hz) == 1 &&
           menu_fps_rate_ok(vblank_ticks, tsc_hz, (uint32_t)target_fps);
}

#endif
