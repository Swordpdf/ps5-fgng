/* lag.c - NG's delay, measured: from the flip's entry of a frame of the game to that frame on the screen.
 *
 * show() (core/show.c) says of every frame it flipped when it came (lag_sent), and gives each flip status it reads to
 * lag_look. The status names the flip on the screen and the time it went up. Which frame that is:
 *
 *   an output at a fixed rate    by the flips counted so far: a frame's flips go up in order, so the count at the game's
 *                                own flip is known when the frame is given (`count`), and how far the count is from it says
 *                                which flip of the frame is up;
 *   a screen with VRR            by the flip's argument, which is the game's and the same for all flips of a frame, and by
 *                                the buffer shown: the pacer's thread makes flips there too, so a count says nothing.
 *
 * The game's own flip on the screen is the answer (`own`). While only one of the frame's added flips was seen up, the
 * time is that flip's plus the gaps to the game's own. A frame no status showed is counted (`unseen`), as is a flip that
 * fits no frame (`unfit`). Every half second the mean goes to the text layer (lag_ms) and to status.txt (pace_lag). */
#include "core.h"

#define SENT 8u

struct sent {
    uint64_t at;    /* the flip's entry (0 = none here) */
    uint64_t count; /* the flips counted when its last one, the game's own, is up (0 = not known) */
    uint64_t arg;   /* the flip's argument */
    uint64_t gap;   /* the time between two of its flips (0 = not known) */
    uint64_t lag;   /* the answer (0 = none yet) */
    uint32_t flips; /* its flips before the game's own */
    uint32_t n;     /* NG's buffers in `index` */
    uint32_t twice; /* the first of them was flipped twice */
    uint32_t own;   /* the answer is of the game's own flip */
    uint32_t index[2];
};
static struct sent sent[SENT];
static uint64_t last_up;        /* the last flip seen up that was not a frame's first */
static uint64_t num, sum;       /* the answers of this half second */
static uint64_t from;           /* since when */
static uint32_t since;          /* frames given since the stage started */
static uint32_t frames, own, unseen, unfit; /* status.txt lag_ms= */
static uint32_t next;
static int32_t ms = -1;

/* the text layer: NG's delay in ms, -1 = not measured */
int32_t lag_ms(void)
{
    return ms;
}

/* show: the stage starts or comes back: nothing of before counts */
void lag_reset(void)
{
    for (uint32_t i = 0; i < SENT; i++)
        sent[i].at = 0;
    last_up = 0, num = 0, sum = 0, from = 0, since = 0;
    ms = -1;
    pace_lag(0, frames, own, unseen, unfit);
}

/* show: a flip status (sceVideoOutGetFlipStatus), read at `now` */
void lag_look(const volatile uint64_t *st, uint64_t now)
{
    const uint64_t count = st[0], up = st[2], arg = st[3];
    const uint32_t shown = (uint32_t)st[7], first = launch->first_index;
    if (now < up || now - up > g->tsc_hz)
        return;
    if (g->grid_vrr && since < 2)
        return;
    const int game = shown < first; /* the game's own buffer is up */
    struct sent *hit = 0;
    uint32_t left = 0; /* its flips still to come, the game's own the last */
    for (uint32_t i = 0; i < SENT; i++) {
        struct sent *const s = &sent[i];
        if (!s->at)
            continue;
        if (g->grid_vrr) {
            if (s->arg != arg)
                continue;
            if (hit)
                return; /* two frames with this argument: it names neither */
            hit = s;
            left = 0;
            if (!game)
                for (uint32_t j = s->twice; j < s->n; j++)
                    if (s->index[j] == shown - launch->first_index)
                        left = s->n - j;
        } else if (s->count && s->count >= count && s->count - count <= s->flips) {
            hit = s;
            left = (uint32_t)(s->count - count);
        }
    }
    if (!hit)
        return;
    if (up <= hit->at || game != !left) {
        unfit += !hit->lag;
        return;
    }
    if (game) {
        hit->lag = up - hit->at;
        hit->own = 1;
    } else if (!hit->own && hit->gap) {
        uint64_t to = hit->gap; /* from this flip to the next */
        if (!g->grid_vrr) {
            /* a frame's first flip that went up between two vblanks: the next goes up at the vblank, a part of a gap later */
            const uint64_t unit = g->grid_vblank ? g->grid_vblank : g->vblank_ticks;
            if (unit && left == hit->flips && last_up && up > last_up && up - last_up < unit * 64) {
                const uint64_t part = (up - last_up) % unit;
                if (part > unit / 50 && part < unit - unit / 50)
                    to = unit - part;
            }
        }
        hit->lag = up - hit->at + to + hit->gap * (left - 1);
    }
    if (left < hit->flips)
        last_up = up;
}

/* show: a frame of the game was flipped: it came at `at`, `count` flips are counted when the game's own is up (0 = not
 * known), `arg` is the flips' argument, `gap` the time between them (0 = not known); NG's flips before it: `n` of the
 * buffers `index`, the first of them once more with `twice` */
void lag_sent(uint64_t at, uint64_t count, uint64_t arg, uint64_t gap, const uint32_t *index, uint32_t n, uint32_t twice)
{
    struct sent *const s = &sent[next++ % SENT];
    since++;
    if (s->at && s->lag) {
        sum += s->lag, num++;
        frames++;
        own += s->own;
    } else
        unseen += s->at != 0;
    s->at = at, s->count = count, s->arg = arg, s->gap = gap;
    s->lag = 0, s->own = 0;
    s->flips = n + twice, s->n = n, s->twice = twice;
    for (uint32_t i = 0; i < n && i < 2; i++)
        s->index[i] = index[i];
    if (!from)
        from = at;
    if (at - from < g->tsc_hz / 2)
        return;
    const uint64_t us = num ? sum / num * 1000000u / g->tsc_hz : 0;
    ms = num ? (int32_t)((us + 500) / 1000) : -1;
    from = at, num = 0, sum = 0;
    pace_lag((uint32_t)us, frames, own, unseen, unfit);
}
