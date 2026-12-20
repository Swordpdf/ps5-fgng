/* tests/host/vrr_hold_test.c - when the loader holds the folders of loader/vrr_hold.h, from the core's state
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include "../../loader/vrr_hold.h"

static int fails;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL: %s\n", m); fails++; } } while (0)

#define M NG_VRR_HOLD_MEASURING
#define G NG_VRR_HOLD_GENERATING

int main(void)
{
    CHECK(ng_vrr_hold_want(NG_ST_LOADED, NG_COPY_MEASURE, 0, 0, 0, 0) == 0, "a core not running yet holds nothing");
    CHECK(ng_vrr_hold_want(NG_ST_STOPPED, NG_COPY_SHOWING, 1, 0, 0, 0) == 0, "a stopped core holds nothing");
    CHECK(ng_vrr_hold_want(NG_ST_RUNNING, NG_COPY_NONE, 0, 0, 0, 0) == 0,
          "no copy (no launch memory, or the probe did not pass): no measure comes, nothing held");
    CHECK(ng_vrr_hold_want(NG_ST_RUNNING, NG_COPY_HELD, 0, 0, 0, 0) == 0,
          "frame generation waits for the loader (the game's load): LFC runs");
    CHECK(ng_vrr_hold_want(NG_ST_RUNNING, NG_COPY_TEST_SENT, 0, 0, 0, 0) == M, "the pattern test: the measure comes");
    CHECK(ng_vrr_hold_want(NG_ST_RUNNING, NG_COPY_TILE_SENT, 0, 0, 0, 0) == M, "the tiled test: the measure comes");
    CHECK(ng_vrr_hold_want(NG_ST_RUNNING, NG_COPY_MEASURE, 0, 0, 0, 0) == (M | G), "the measure stage: both");
    CHECK(ng_vrr_hold_want(NG_ST_RUNNING, NG_COPY_MEASURE, 1, 0, 0, 0) == G,
          "measured (the stage not left yet): generating");
    CHECK(ng_vrr_hold_want(NG_ST_RUNNING, NG_COPY_SHOWING, 3, 0, 0, 0) == G, "frame generation runs: generating alone");
    CHECK(ng_vrr_hold_want(NG_ST_RUNNING, NG_COPY_SHOWING, 1, 1, 5, 4) == (M | G),
          "a Frame Rates change that asks for 120 Hz, not answered yet: it may measure again");
    CHECK(ng_vrr_hold_want(NG_ST_RUNNING, NG_COPY_SHOWING, 1, 1, 5, 5) == G, "the change answered: generating alone");
    CHECK(ng_vrr_hold_want(NG_ST_RUNNING, NG_COPY_SHOWING, 1, 0, 5, 4) == G,
          "a Frame Rates change that does not ask for 120 Hz: it measures nothing, generating alone");
    CHECK(ng_vrr_hold_want(NG_ST_RUNNING, NG_COPY_PAUSED, 1, 0, 0, 0) == 0,
          "frame generation off (enabled=0): the game's own flips, LFC as without NG");
    CHECK(ng_vrr_hold_want(NG_ST_RUNNING, NG_COPY_DONE, 1, 0, 0, 0) == 0, "the stage ended: nothing held");
    CHECK(ng_vrr_hold_want(NG_ST_RUNNING, NG_COPY_REFUSED, 0, 0, 0, 0) == 0, "the system refused: no measure comes");
    CHECK(ng_vrr_hold_want(NG_ST_RUNNING, NG_COPY_STALLED, 0, 0, 0, 0) == 0, "the GPU stalled: nothing held");
    CHECK(NG_VRR_TOUCH_MS * 3 < 8000, "touched well within the 8 s the LFC side waits before it takes a folder as stale");
    printf(fails ? "vrr_hold_test: FAIL\n" : "vrr_hold_test: ok\n");
    return fails != 0;
}
