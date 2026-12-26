/* counter_test.c - host test of core/counter.c with the values the menu_fast path produces.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * This links the real core/counter.c. It does not link core/show.c: the caller supplies the same counters show.c
 * updates (show_flips = R, extra_flips = G, flip_status[0] - first_twice = T) and checks that counter_update()
 * turns them into 60/0/60 for a menu at 60 FPS and back to 40/80/120 for 40 to 120 gameplay.
 */
#include <stdio.h>
#include <string.h>

#include "../../core/core.h"

struct ng_shared *g;
uint8_t *gpu;

static uint8_t fake_gpu[OFF_OVERLAY + 32];

void copy(void *dst, const void *src, uint64_t n)
{
    memcpy(dst, src, (size_t)n);
}

void flush(const void *at, uint64_t n)
{
    (void)at, (void)n;
}

static int fails, checks;
#define EXPECT(cond) \
    do { \
        checks++; \
        if (!(cond)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            fails++; \
        } \
    } while (0)

static void feed(uint64_t t, uint32_t show, uint32_t extra, uint64_t display_flips, uint32_t first_twice)
{
    g->show_flips = show;
    g->extra_flips = extra;
    g->flip_status[0] = display_flips;
    g->first_twice = first_twice;
    counter_update(t);
}

int main(void)
{
    static struct ng_shared shared;
    g = &shared;
    gpu = fake_gpu;
    memset(gpu, 0, sizeof fake_gpu);
    g->tsc_hz = 1000000000ull; /* one tick a nanosecond */
    g->first_twice = 0;

    /* 40 to 120 gameplay for 0.5 s: 20 game frames, 40 added, 60 display flips: R=40, G=80, T=120 */
    counter_restart();
    feed(1000000000ull, 1000, 2000, 100000, 0); /* non-zero start: counter_t0 is initialised here */
    feed(1500000000ull, 1020, 2040, 100060, 0);
    EXPECT(g->fps[0] == 40 && g->fps[1] == 80 && g->fps[2] == 120);
    {
        const int32_t *ov = (const int32_t *)(gpu + OFF_OVERLAY);
        EXPECT(ov[0] == 40 && ov[1] == 80 && ov[2] == 120 && ov[3] == 0);
    }

    /* menu_fast for 0.5 s: show_flips +1 per game frame (R), extra_flips unchanged (G=0), one display flip per game
     * frame (T), first_twice unchanged: 30 frames in 0.5 s gives R=60, G=0, T=60, and the overlay receives it. */
    counter_restart(); /* menu_enter does this */
    feed(2100000000ull, 1020, 2040, 100060, 0);
    feed(2600000000ull, 1050, 2040, 100090, 0);
    EXPECT(g->fps[0] == 60 && g->fps[1] == 0 && g->fps[2] == 60);
    {
        const int32_t *ov = (const int32_t *)(gpu + OFF_OVERLAY);
        EXPECT(ov[0] == 60 && ov[1] == 0 && ov[2] == 60 && ov[3] == 0);
    }

    /* back to gameplay after counter_restart() in menu_exit: 0.5 s of 40 to 120: R +20, G +40, T +60 -> 40/80/120 */
    counter_restart();
    feed(3000000000ull, 1050, 2040, 100090, 0);
    feed(3500000000ull, 1070, 2080, 100150, 0);
    EXPECT(g->fps[0] == 40 && g->fps[1] == 80 && g->fps[2] == 120);
    EXPECT(g->show_flips == 1070 && g->extra_flips == 2080 && g->first_twice == 0);

    if (fails) {
        printf("counter_test: %d failed\n", fails);
        return 1;
    }
    printf("ok counter_test: %d checks; menu 60/0/60 and gameplay 40/80/120 through core/counter.c\n", checks);
    return 0;
}
