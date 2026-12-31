/* lag_test.c - core/lag.c: NG's delay, measured, against a drawn display: frames given with their flips, statuses read at
 * times of the test's choosing, and the mean that comes out. SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdio.h>
#include <string.h>

#include "../../core/lag.c"

static int fails;
#define EXPECT(c) \
    do { \
        if (!(c)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            fails++; \
        } \
    } while (0)

static struct ng_shared shared;
static struct ng_launch launched;
struct ng_shared *g = &shared;
struct ng_launch *launch = &launched;

/* what lag.c reported last (core/pace.c pace_lag) */
static struct {
    uint32_t us, frames, own, unseen, unfit, calls;
} said;
void pace_lag(uint32_t lag, uint32_t n, uint32_t o, uint32_t un, uint32_t uf)
{
    said.us = lag, said.frames = n, said.own = o, said.unseen = un, said.unfit = uf, said.calls++;
}

#define MS(x) ((uint64_t)((x) * 1000000.0)) /* a clock of 1 GHz */
#define FIRST 3u                          /* NG's first buffer; 0 and 1 are the game's */

static void start(int vrr, uint64_t vblank)
{
    memset(sent, 0, sizeof sent);
    frames = own = unseen = unfit = next = 0;
    shared.tsc_hz = 1000000000ull, shared.grid_vrr = (uint32_t)vrr, shared.vblank_ticks = vblank, shared.grid_vblank = 0;
    launched.first_index = FIRST;
    lag_reset();
}

static void status(uint64_t count, uint64_t up, uint64_t arg, uint32_t buffer, uint64_t now)
{
    uint64_t st[16] = { 0 };
    st[0] = count, st[2] = up, st[3] = arg, st[7] = buffer;
    lag_look(st, now);
}

/* 60 frames of a game at 30 FPS on 60 Hz, one added frame each: the added one up `late` after the entry, the game's own a
 * display frame later. `see`: 1 = the status is read when the added frame is up, 2 = when the game's own is, 3 = both */
static void fixed_rate(uint64_t late, int see)
{
    const uint64_t v = MS(16.666);
    static const uint32_t index[2] = { 0, 1 };
    start(0, v);
    uint64_t count = 100;
    for (int i = 0; i < 60; i++) {
        const uint64_t at = MS(1000) + (uint64_t)i * v * 2;
        lag_sent(at, count + 2, 7, v, index, 1, 0);
        if (see & 1)
            status(count + 1, at + late, 7, FIRST, at + late + MS(1));
        if (see & 2)
            status(count + 2, at + late + v, 7, 0, at + late + v + MS(1));
        count += 2;
    }
}

int main(void)
{
    static const uint32_t index[2] = { 0, 1 };
    const uint64_t v = MS(16.666);

    /* nothing measured: -1 for the counter, 0 for status.txt */
    start(0, v);
    EXPECT(lag_ms() == -1 && said.calls && !said.us);

    /* a fixed rate: 20 ms to the added frame, 36.7 ms to the game's own, whichever of the two was seen */
    for (int see = 1; see <= 3; see++) {
        fixed_rate(MS(20), see);
        EXPECT(lag_ms() == 37 && said.us >= 36660 && said.us <= 36670 && !said.unfit && !said.unseen);
        EXPECT(said.frames > 40 && said.own == (see == 1 ? 0 : said.frames));
    }
    /* no status shows a frame: counted, and the counter says so */
    fixed_rate(MS(20), 0);
    EXPECT(lag_ms() == -1 && !said.us && !said.frames && said.unseen > 40);

    /* the stage starts anew: the number goes, the counts stay */
    fixed_rate(MS(20), 2);
    const uint32_t had = said.frames;
    lag_reset();
    EXPECT(lag_ms() == -1 && !said.us && said.frames == frames && frames >= had && had > 40);

    /* times that cannot be the frame's: a flip that was up before the frame came is counted once a look, not taken */
    start(0, v);
    lag_sent(MS(1000), 102, 7, v, index, 1, 0);
    status(102, MS(999), 7, 0, MS(1001));
    EXPECT(unfit == 1 && !sent[0].lag);
    status(102, MS(1040), 7, FIRST, MS(1041)); /* the count says the game's own, the buffer NG's */
    EXPECT(unfit == 2 && !sent[0].lag);
    status(90, MS(1010), 7, 0, MS(1011)); /* a flip of long before: no frame's */
    status(102, MS(1040), 7, 0, MS(1030)); /* a time after the read */
    status(102, MS(1040), 7, 0, MS(3000)); /* one over a second old */
    EXPECT(unfit == 2 && !sent[0].lag);
    status(102, MS(1040), 7, 0, MS(1041));
    EXPECT(sent[0].lag == MS(40) && sent[0].own == 1);
    /* the game's own frame seen: an added one does not change it any more */
    status(101, MS(1050), 7, FIRST, MS(1051));
    EXPECT(sent[0].lag == MS(40));

    /* two added frames, the first flipped twice: three flips before the game's own */
    start(0, v);
    lag_sent(MS(1000), 104, 7, v, index, 2, 1);
    status(101, MS(1010), 7, FIRST, MS(1011));
    EXPECT(sent[0].flips == 3 && sent[0].lag == MS(10) + 3 * v);
    status(103, MS(1010) + 2 * v, 7, FIRST + 1, MS(1011) + 2 * v);
    EXPECT(sent[0].lag == MS(10) + 3 * v && !sent[0].own);

    /* a frame's first flip that went up in the middle of a display frame: the next one is at the vblank */
    start(0, v);
    lag_sent(MS(1000), 102, 7, v, index, 1, 0);
    status(102, MS(1040), 7, 0, MS(1041));
    lag_sent(MS(1045), 104, 7, v, index, 1, 0);
    status(103, MS(1040) + v / 2 + v, 7, FIRST, MS(1041) + v / 2 + v);
    EXPECT(sent[1].lag == MS(1040) + v / 2 + v - MS(1045) + v - v / 2);

    /* a screen with VRR: by the flip's argument and the buffer, whatever the count says */
    start(1, v);
    lag_sent(MS(1000), 0, 50, MS(10), index, 1, 0);
    status(500, MS(1015), 50, FIRST, MS(1016)); /* the stage's first frame: the screen is not taken yet */
    EXPECT(!sent[0].lag && !unfit);
    lag_sent(MS(1020), 0, 51, MS(10), index, 1, 0);
    status(502, MS(1036), 51, FIRST, MS(1037));
    EXPECT(sent[1].lag == MS(16) + MS(10) && !sent[1].own);
    status(503, MS(1046.5), 51, 1, MS(1047));
    EXPECT(sent[1].lag == MS(26.5) && sent[1].own == 1);
    status(504, MS(1048), 51, FIRST + 1, MS(1049)); /* a buffer the frame did not flip */
    EXPECT(sent[1].lag == MS(26.5) && !unfit);
    /* two frames with one argument: neither */
    lag_sent(MS(1040), 0, 51, MS(10), index, 1, 0);
    status(505, MS(1060), 51, 0, MS(1061));
    EXPECT(!sent[2].lag && sent[1].lag == MS(26.5));

    if (fails) {
        printf("lag_test: %d FAILED\n", fails);
        return 1;
    }
    printf("ok lag_test\n");
    return 0;
}
