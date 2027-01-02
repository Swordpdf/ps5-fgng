/* rest_test.c - loader/rest.h against rests as consoles were seen to make them: what the loader would touch, and when.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <string.h>

#include "../../loader/rest.h"

static int bad;
#define EXPECT(x) do { if (!(x)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); bad++; } } while (0)

static struct ng_rest r;
static long long now;
static int read_ok;
static uint32_t state;
static uint64_t status;
static int game;
static int over, begins, again;

/* `ms` of the loader's looks: every 20 ms while it works, every 250 while quiet. Returns the looks it was not quiet at:
 * at each of those it touches the game */
static int run(long long ms)
{
    int touched = 0;
    for (const long long end = now + ms; now < end; now += r.quiet ? 250 : 20) {
        const struct ng_rest_in in = { read_ok, state, status, game, now };
        const int said = ng_rest_step(&r, &in);
        begins += said == NG_REST_BEGINS, again += said == NG_REST_RUNS_AGAIN, over += said == NG_REST_OVER;
        EXPECT(said != NG_REST_BEGINS || r.quiet);
        EXPECT(said != NG_REST_OVER || !r.quiet);
        touched += !r.quiet;
    }
    return touched;
}
static void fresh(int flags)
{
    memset(&r, 0, sizeof r);
    now = 1000, read_ok = flags, state = 1000, status = 0x10, game = NG_REST_GAME_RUNS;
    over = begins = again = 0;
}

int main(void)
{
    /* a PS5 Pro, 13.60 (LPZ's trace): two bits 130 ms before the freeze, a third after it, asleep 8 hours, then the wake */
    fresh(1);
    EXPECT(run(60000) == 3000 && !begins);
    status |= 0x40000;
    EXPECT(run(130) == 0 && begins == 1 && r.by_flags); /* nothing from the first look on */
    status |= 0x80000, game = NG_REST_GAME_STOPPED;
    EXPECT(run(300) == 0);
    status |= 0x200000, state = 500;
    EXPECT(run(1000) == 0);
    now += 8 * 3600 * 1000ll;       /* this process asleep too */
    EXPECT(run(4000) == 0);         /* the system wakes, the game still frozen */
    game = NG_REST_GAME_RUNS;
    EXPECT(run(2000) == 0 && again == 1);
    state = 1000, status = 0x10;
    EXPECT(run(12000) == 0 && !over); /* 15 s from when the game ran again */
    EXPECT(run(2000) > 0 && over == 1 && r.rests == 1 && !r.ignored && !r.off);
    /* and the next rest is seen the same way */
    status |= 0x40000;
    EXPECT(run(130) == 0 && begins == 2);

    /* the same, one of the bits stays on after the wake: it goes on all the same, and the next rest is still seen */
    fresh(1), run(100);
    status |= 0xc0000;
    EXPECT(run(130) == 0);
    game = NG_REST_GAME_STOPPED;
    EXPECT(run(20000) == 0);
    game = NG_REST_GAME_RUNS, status = 0x40010;
    EXPECT(run(14900) == 0 && run(1000) > 0 && over == 1 && r.stuck == 0x40000);
    EXPECT(run(60000) == 3000 && begins == 1);
    status = 0xc0010;
    EXPECT(run(100) == 0 && begins == 2);
    /* off at last: a notice again when it comes on */
    fresh(1), status = 0x40010;
    EXPECT(run(5000) == 250 && !begins && r.stuck == 0x40000);
    status = 0x10, run(100);
    status = 0x40010;
    EXPECT(run(100) == 0 && begins == 1);

    /* a bit that stays on after a wake with no game open: the wait for a game goes on as ever, line by line nothing, and
     * the start of the next game is not taken for a rest */
    fresh(1), game = NG_REST_NO_GAME, run(100);
    status |= 0x40000;
    EXPECT(run(5000) == 250 && !begins);
    game = NG_REST_GAME_RUNS;
    EXPECT(run(5000) == 250 && !begins);
    /* the same with the game closed while it is quiet */
    fresh(1), run(100);
    status |= 0x40000;
    run(1000);
    game = NG_REST_NO_GAME, run(500);
    EXPECT(run(5000) == 250 && begins == 1 && over == 1);
    game = NG_REST_GAME_RUNS;
    EXPECT(run(5000) == 250 && begins == 1);

    /* a base PS5, 4.51 (FruitBasket's): the state leaves 1000 18 s before the sleep, the game runs on for 8 of them */
    fresh(1), run(100);
    state = 500;
    EXPECT(run(8000) == 0 && begins == 1);
    game = NG_REST_GAME_STOPPED;
    EXPECT(run(9000) == 0);
    state = 300;
    EXPECT(run(1000) == 0);
    now += 60000;
    state = 1000;
    EXPECT(run(3000) == 0);
    game = NG_REST_GAME_RUNS;
    EXPECT(run(14900) == 0 && run(600) > 0 && r.rests == 1);

    /* flags no process may open: the game's own state is enough */
    fresh(0), run(100);
    game = NG_REST_GAME_STOPPED;
    EXPECT(run(10000) == 0 && begins == 1 && !r.by_flags);
    now += 3600 * 1000;
    EXPECT(run(500) == 0);
    game = NG_REST_GAME_RUNS;
    EXPECT(run(14900) == 0 && run(600) > 0 && r.rests == 1);
    /* ... also where only the hole in the looks tells of the sleep */
    game = NG_REST_GAME_STOPPED;
    run(300);
    now += 3600 * 1000;
    game = NG_REST_GAME_RUNS;
    EXPECT(run(14000) == 0 && run(1500) > 0 && r.rests == 2);

    /* a close: the game stopped for a moment, then gone. The next start must not wait */
    fresh(1), run(100);
    game = NG_REST_GAME_STOPPED;
    EXPECT(run(3000) == 0);
    game = NG_REST_NO_GAME;
    EXPECT(run(500) > 0 && over == 1);
    /* closed after a wake, before the 15 s are over: the same */
    status |= 0x40000, game = NG_REST_GAME_RUNS;
    run(100);
    game = NG_REST_GAME_STOPPED, run(30000);
    game = NG_REST_GAME_RUNS, status = 0x10, run(2000);
    EXPECT(r.quiet);
    game = NG_REST_NO_GAME;
    EXPECT(run(500) > 0);

    /* a short stop (a debugger): 3 s after it */
    fresh(1), run(100);
    game = NG_REST_GAME_STOPPED;
    EXPECT(run(1000) == 0);
    game = NG_REST_GAME_RUNS;
    EXPECT(run(2700) == 0 && run(800) > 0 && r.stops == 1 && !r.rests);

    /* a rest with no game: quiet while the console is not awake, and at work at the first look after */
    fresh(1), game = NG_REST_NO_GAME, run(100);
    state = 500, status |= 0x40000;
    EXPECT(run(5000) == 0);
    now += 3600 * 1000, state = 1000, status = 0x10;
    EXPECT(run(500) > 0);

    /* a console whose flags mean something else. Bits that are on in play from the start: not used, no quiet at all */
    fresh(1), status = 0x40100;
    EXPECT(run(60000) == 3000 && !begins && r.stuck == 0x40100);
    /* a state that never says 1000: not used either, the game's own state is */
    fresh(1), state = 700, status = 0xffffffff;
    EXPECT(run(60000) == 3000 && !begins && !r.seen_awake);
    game = NG_REST_GAME_STOPPED;
    EXPECT(run(8000) == 0 && begins == 1);
    game = NG_REST_GAME_RUNS;
    EXPECT(run(14900) == 0 && run(600) > 0);
    /* a notice that nothing follows: 3 s, and that bit no more */
    fresh(1), run(100);
    status |= 0x100;
    EXPECT(run(2900) == 0 && run(600) > 0 && r.falses == 1 && r.ignored == 0x100);
    EXPECT(run(60000) == 3000 && begins == 1);
    /* a state that leaves 1000 in play and stays: a minute, then the flags are not used */
    fresh(1), run(100);
    state = 700;
    EXPECT(run(59500) == 0 && run(1500) > 0 && r.off);
    EXPECT(run(60000) == 3000 && begins == 1);
    game = NG_REST_GAME_STOPPED;
    EXPECT(run(1000) == 0);

    /* the system's clock moved over the sleep: the game is known by this loader's own start time having moved as far */
    EXPECT(ng_rest_same_game(1000, 1000, 5000, 5000) && ng_rest_same_game(1000, 500, 5000, 4500));
    EXPECT(!ng_rest_same_game(1000, 1000, 5000, 7000) && !ng_rest_same_game(9000, 500, 15000, 15000));
    EXPECT(!ng_rest_same_game(-1, -1, 5000, 5000) && !ng_rest_same_game(1000, 1000, 5000, -1));

    if (bad)
        return 1;
    printf("ok rest_test\n");
    return 0;
}
