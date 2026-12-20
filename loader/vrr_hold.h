/* vrr_hold.h - two folders for a payload that does LFC (low framerate compensation) on a screen with VRR by locking the
 * display's refresh below its range, as ps5-freesync-vrr-unlock does (its src/lfc/fghold.h reads them). Nothing of NG
 * waits for them or changes with them: the loader only says when its core measures and when frame generation runs.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The core's display measure (core/tests.c display_measures: three vblank waits) taken under such a lock reads the
 * locked rate, not the screen's: a 120 Hz output with VRR measured as 60 Hz gives one added frame for the whole start,
 * and the VRR rule does not see the screen. And a lock taken while frame generation pauses for a moment puts a fixed
 * refresh under NG's pacing. So, from the probe loop (loader/inject.c), on the shared block it reads every 20 ms:
 *  - NG_VRR_MEASURING while the start's measure is still to come in the stages before it (the pattern tests and the
 *    64 frames the game's frame time is measured over, NG_COPY_MEASURE: over a second at the frame rates where LFC
 *    locks, and LFC looks for the folder about every 100 ms), and while a Frame Rates change that asks for 120 Hz is
 *    not answered yet (it measures again 2 s after the request, core/show.c change_step; one that does not ask
 *    measures nothing, and LFC is not stopped for it). Held at most NG_VRR_MEASURE_MAX_MS in a row: a game that
 *    stopped flipping in the measure stage gets the folder no longer;
 *  - NG_VRR_GENERATING while the stage shows NG's frames (NG_COPY_SHOWING) or measures for it: such a payload then locks
 *    only once a low flip rate has lasted some seconds (generation really off, not a pause in it).
 * Each folder is touched every NG_VRR_TOUCH_MS while it holds; one not touched for 8 s is taken as left behind (the
 * probe ended with the game, or the loader is gone), so nothing has to remove them at the probe's many ends.
 * The black box says "vrr hold:" when the measure comes with such a payload's LFC armed.
 * Header only: loader/inject.c is its one user, so nothing of the build changes.
 * Host test: tests/host/vrr_hold_test.c (cc -Wall -Wextra -Werror tests/host/vrr_hold_test.c && ./a.out).
 */
#ifndef NG_LOADER_VRR_HOLD_H
#define NG_LOADER_VRR_HOLD_H

#include <stdint.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "../common/ng_inject.h"
#include "blackbox.h"

#define NG_VRR_STATE_DIR      "/data/ps5-fg-ng/state"
#define NG_VRR_MEASURING      NG_VRR_STATE_DIR "/measuring"
#define NG_VRR_GENERATING     NG_VRR_STATE_DIR "/generating"
#define NG_VRR_LFC_ACTIVE     "/data/ps5-vrr-unlock/lfc-active" /* the LFC payload's: there while it is armed, its pid */
#define NG_VRR_TOUCH_MS       2000
#define NG_VRR_MEASURE_MAX_MS 60000

enum { NG_VRR_HOLD_MEASURING = 1, NG_VRR_HOLD_GENERATING = 2 };

/* the folders the core's state asks for (NG_VRR_HOLD_*), from the shared block's fields */
static inline unsigned ng_vrr_hold_want(uint32_t state, uint32_t copy, uint32_t measures, uint32_t change_hz,
                                        uint32_t change_seq, uint32_t change_done)
{
    if (state != NG_ST_RUNNING)
        return 0;
    unsigned want = 0;
    const int before = copy == NG_COPY_TEST_SENT || copy == NG_COPY_TILE_SENT || copy == NG_COPY_MEASURE;
    if ((before && !measures) || (change_hz && change_seq != change_done)) /* change_hz: written before change_seq */
        want |= NG_VRR_HOLD_MEASURING;
    if (copy == NG_COPY_MEASURE || copy == NG_COPY_SHOWING)
        want |= NG_VRR_HOLD_GENERATING;
    return want;
}

/* the loader's one probe loop is the only caller (loader/inject.c includes this header, nothing else of the loader) */
static unsigned ng_vrr_held;     /* NG_VRR_HOLD_* made */
static int ng_vrr_capped;        /* the measuring folder went at NG_VRR_MEASURE_MAX_MS: not again until the state ends */
static long long ng_vrr_touched_ms, ng_vrr_measuring_ms;

static inline long long ng_vrr_mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* the LFC payload's pid while it is armed for the game, else 0: for the black box */
static inline int ng_vrr_lfc_pid(void)
{
    FILE *f = fopen(NG_VRR_LFC_ACTIVE, "r");
    int pid = 0;
    if (f) {
        if (fscanf(f, "%d", &pid) != 1)
            pid = 0;
        fclose(f);
    }
    return pid;
}

static const char *const ng_vrr_path[] = { NG_VRR_MEASURING, NG_VRR_GENERATING };

/* Each pass of the probe loop, with the shared block just read */
static inline void ng_vrr_hold(const struct ng_shared *s)
{
    unsigned want =
        ng_vrr_hold_want(s->state, s->copy, s->vblank_measures, s->change_hz, s->change_seq, s->change_done);
    const long long now = ng_vrr_mono_ms();
    if (!(want & NG_VRR_HOLD_MEASURING))
        ng_vrr_capped = 0;
    else if (ng_vrr_capped)
        want &= ~(unsigned)NG_VRR_HOLD_MEASURING;
    else if (ng_vrr_held & NG_VRR_HOLD_MEASURING && now - ng_vrr_measuring_ms > NG_VRR_MEASURE_MAX_MS) {
        ng_vrr_capped = 1;
        want &= ~(unsigned)NG_VRR_HOLD_MEASURING;
        ng_bb("vrr hold: the display measure did not come in %d s: %s goes", NG_VRR_MEASURE_MAX_MS / 1000,
              NG_VRR_MEASURING);
    }
    if (want == ng_vrr_held) {
        if (ng_vrr_held && now - ng_vrr_touched_ms >= NG_VRR_TOUCH_MS) {
            for (unsigned i = 0; i < 2; i++)
                if ((ng_vrr_held & (1u << i)) && utimes(ng_vrr_path[i], NULL) != 0)
                    mkdir(ng_vrr_path[i], 0777); /* removed by someone else: there again */
            ng_vrr_touched_ms = now;
        }
        return;
    }
    mkdir(NG_VRR_STATE_DIR, 0777);
    for (unsigned i = 0; i < 2; i++) {
        const unsigned bit = 1u << i;
        if ((want & bit) && !(ng_vrr_held & bit)) {
            if (mkdir(ng_vrr_path[i], 0777) != 0)
                utimes(ng_vrr_path[i], NULL); /* one left behind: it holds again from now */
            if (bit == NG_VRR_HOLD_MEASURING) {
                ng_vrr_measuring_ms = now;
                const int pid = ng_vrr_lfc_pid();
                if (pid > 0)
                    ng_bb("vrr hold: the display measure comes; LFC (pid %d) is armed and stands down", pid);
            }
        } else if (!(want & bit) && (ng_vrr_held & bit)) {
            rmdir(ng_vrr_path[i]);
        }
    }
    ng_vrr_held = want, ng_vrr_touched_ms = now;
}

#endif
