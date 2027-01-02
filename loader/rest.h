/* rest.h - the console goes to rest mode with the game open: the loader leaves the game alone until it is awake again.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Why. While the core is in the game the loader looks at the game's memory about 50 times a second (loader/inject.c), and
 * twice a second at the console's sensors. It did so while the system froze the game for rest mode and while it brought it
 * back, too. A console with this loader in a running game then woke to a black screen and had to be forced off (a PS5 Pro
 * on 13.60, three times from 2026-12-27 to 29; also seen on 14.23); with the game closed first the same console woke well.
 * Its black box has the same steps each time: the reads fail from the freeze on, 4 s later the core counts as failed, and
 * 7 s after the freeze the loader stops the game and resumes it, to take its hook out: a SIGCONT to a game the system holds
 * for its sleep. Both are gone too (loader/inject.c hold(), and the resident loop's wait for a game that cannot be read).
 * ps5-mvfg's loader ends once its module is in the game, and had no such trouble. Contributions and prior art (all GPL-3.0):
 *   - FruitBasket (hadobedo, GPL-3.0; found by bemfavivaEC807E52) ends FGNG's loader before a rest, its core left in the
 *     game: "left running it stopped the wake". The core ran on after it. So the core has no part in this;
 *   - LPZ-Framegen (Lilpez, GPL-3.0) 1.3.4 to 1.3.6 stays quiet from the system's notice on. The notice and its two locks
 *     here (the console seen awake first, a notice nothing follows is false) are its (melon0918's PR #95);
 *   - DisBeJosh (ps5-fgng #321, GPL-3.0) brought those state-flag notices, the 15 s post-wake quiet window, and the
 *     loader-vs-game start-time shift fallback into FGNG as this header and tests/host/rest_test.c.
 *
 * What the system says, in two event flags any process can open: SceSystemStateMgrInfo, low 16 bits: 1000 = awake, 500 and
 * less = on the way to rest, in it, or on the way out; SceSystemStateMgrStatus: bits that come on for a rest, on 13.60
 * 0x40000 and 0x80000 about 130 ms before the game is frozen (LPZ's trace). On 4.51 the first flag leaves 1000 about 18 s
 * before the console sleeps and the game is frozen some 8 s later (FruitBasket). And the game's own process says when it
 * is stopped, whatever the flags say: that alone is reason enough.
 *
 * This file only decides (tests/host/rest_test.c); loader/main.c asks the system and waits. */
#ifndef NG_LOADER_REST_H
#define NG_LOADER_REST_H

#include <stdint.h>

#define NG_REST_AWAKE 1000u
#define NG_REST_BITS  (UINT64_C(0x200000) | UINT64_C(0x80000) | UINT64_C(0x40000) | UINT64_C(0x400) | UINT64_C(0x200) | UINT64_C(0x100))
/* how long the game must run again, the console awake, before it is touched: */
#define NG_REST_AFTER_SLEEP_MS 15000 /* after a sleep: the system is still finishing its wake (FruitBasket waits 20 s) */
#define NG_REST_AFTER_STOP_MS  3000  /* after a stop alone, or a notice with no stop after it (both his 3 s) */
#define NG_REST_SLEPT_MS       5000  /* a stop this long, or the console seen not awake, was a sleep */
#define NG_REST_FALSE_MS       60000 /* the game runs on this long while the first flag says "not awake": it means something else here */

enum { NG_REST_NO_GAME, NG_REST_GAME_RUNS, NG_REST_GAME_STOPPED };

struct ng_rest_in {
    int read;        /* 1 = both flags could be read just now */
    uint32_t state;  /* SceSystemStateMgrInfo, the low 16 bits */
    uint64_t status; /* SceSystemStateMgrStatus */
    int game;        /* NG_REST_*: a game that is gone, or on its way out, is NG_REST_NO_GAME */
    long long now;   /* ms */
};

struct ng_rest {
    int seen_awake, off; /* off: the flags are not used any more on this console (a false "not awake") */
    uint64_t ignored;    /* status bits that came on and nothing followed: they mean something else here */
    uint64_t stuck;      /* bits that are on with the console awake (LPZ saw some stay on after a wake): not a notice
                          * until they were off */
    int quiet;           /* 1 = leave the game and the sensors alone */
    int slept, by_flags; /* this quiet: it was a sleep; it began by the flags, not by a stop */
    long long since, stopped_at, runs_at, last; /* 0 = not */
    unsigned rests, stops, falses; /* quiets that were a sleep, only a stop, neither */
    long long quiet_ms;  /* the last one's length */
};

enum { NG_REST_SAME, NG_REST_BEGINS, NG_REST_RUNS_AGAIN, NG_REST_OVER };

/* one look; quiet says what to do until the next. Returns what changed, for the log */
static inline int ng_rest_step(struct ng_rest *r, const struct ng_rest_in *in)
{
    const long long now = in->now ? in->now : 1;
    const int use = in->read && !r->off;
    int up = !use || in->state == NG_REST_AWAKE; /* cannot tell: the game's own process decides */
    if (use)
        r->stuck &= in->status;
    uint64_t bits = use ? in->status & NG_REST_BITS & ~r->ignored & ~r->stuck : 0;
    if (use && !r->seen_awake) { /* "not awake" from the first look on may be how this console always reads: not used yet */
        if (up)
            r->seen_awake = 1, r->stuck |= bits;
        up = 1, bits = 0;
    }
    if (up && in->game == NG_REST_NO_GAME) /* nothing to leave alone, and not a notice at the next game's start */
        r->stuck |= bits, bits = 0;
    if (!r->quiet) {
        const int stopped = in->game == NG_REST_GAME_STOPPED;
        if (!stopped && up && !bits)
            return NG_REST_SAME;
        r->quiet = 1, r->since = r->last = now, r->runs_at = 0;
        r->stopped_at = stopped ? now : 0;
        r->by_flags = !up || bits;
        r->slept = !up;
        return NG_REST_BEGINS;
    }
    /* while quiet the looks come a few times a second: a hole in them is the console asleep, this process with it */
    if (!up || now - r->last > NG_REST_SLEPT_MS)
        r->slept = 1;
    r->last = now;
    int said = NG_REST_SAME;
    if (in->game == NG_REST_GAME_STOPPED) {
        if (!r->stopped_at)
            r->stopped_at = now;
        r->runs_at = 0;
        if (now - r->stopped_at >= NG_REST_SLEPT_MS)
            r->slept = 1;
        return said;
    }
    if (in->game == NG_REST_NO_GAME) { /* closed, or none: nothing to leave alone once the console is awake */
        if (!up)
            return said;
    } else {
        if (!r->runs_at) {
            r->runs_at = now;
            if (r->stopped_at)
                said = NG_REST_RUNS_AGAIN;
        }
        const long long runs = now - r->runs_at;
        if (!up) {
            if (runs < NG_REST_FALSE_MS)
                return said;
            r->off = 1; /* a minute of play "not awake": the flags are no use here, the game's process is */
        } else if (runs < (r->slept ? NG_REST_AFTER_SLEEP_MS : NG_REST_AFTER_STOP_MS)) {
            return said;
        }
        if (r->stopped_at || r->slept)
            r->stuck |= bits;
        else
            r->ignored |= bits;
    }
    if (r->stopped_at && r->slept)
        r->rests++;
    else if (r->stopped_at)
        r->stops++;
    else
        r->falses++;
    r->quiet_ms = now - r->since;
    r->quiet = 0;
    return NG_REST_OVER;
}

/* The loader knows its game by its number and its start time, to the microsecond. The system may count that time from its
 * wall clock, which a wake sets (the same black box: after the wake a game "closed" and ran on under the same number).
 * What moved the clock moved this loader's own start time just as far: 1 = the game is still the same one */
static inline int ng_rest_same_game(long long self_was, long long self_now, long long game_was, long long game_now)
{
    const long long off = (game_now - game_was) - (self_now - self_was);
    return self_was >= 0 && self_now >= 0 && game_was >= 0 && game_now >= 0 && off <= 1000 && off >= -1000; /* 1 ms */
}
#endif
