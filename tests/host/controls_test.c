/* controls_test.c - the controller extras (core/extras.c) against a made-up game: its memory is an empty mapping with the
 * few words the extras read, its functions are this file's. SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A read every 4 ms, as the game does them: the data the game would see is checked after each.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

#include "../../core/core.h"
#include "../../core/extras.h"
#include "../../common/ng_extras.h"
#include "../../common/ng_pad.h"
#include "../../games/gta6/extras_at.h"

static int fails;
#define EXPECT(c) \
    do { \
        if (!(c)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            fails++; \
        } \
    } while (0)

enum { R3 = 0x4, OPTIONS = 0x8, RIGHT = 0x20, DOWN = 0x40, CIRCLE = 0x2000, CROSS = 0x4000, CLICK = 0x100000 };

/* what the core's other files give */
struct ng_shared *g;
struct ng_cfg cfg;
static struct ng_pad pad;
static uint64_t now = 1000000000;
uint64_t ticks(void) { return now; }
struct ng_pad *pad_block(void) { return &pad; }
void copy(void *to, const void *from, uint64_t n) { memcpy(to, from, n); }

static uint8_t *base;
#define AT(type, at) (*(type *)(void *)(base + (at)))
static struct ng_extras *w;
static int pushes, nexts, tunes;
static uint32_t pushed_app;
static uint64_t tuned;
static struct { uint64_t q[6]; } queued;
static int have_queued;
static uint8_t *sys, *radio, *player, *station[3], *set[3];

static void push(uint64_t queue, void *c)
{
    EXPECT(queue == (uint64_t)(uintptr_t)sys + 0x50);
    memcpy(&queued, c, 0x30);
    pushed_app = ((uint32_t *)c)[2];
    pushes++, have_queued = 1;
}
static uint64_t the_player(uint64_t m, int one) { EXPECT(m == (uint64_t)(uintptr_t)radio && one == 1); return (uint64_t)(uintptr_t)player; }
static void next(void) { nexts++; }
struct entry { uint64_t station; uint32_t a, b, c; uint16_t d, e; };
static void tune(uint64_t at, int one, struct entry e) { EXPECT(at == (uint64_t)(uintptr_t)player + 0x290 && one == 1 && e.c == 4); tunes++, tuned = e.station; }
static uint8_t is_on(uint64_t p) { (void)p; return 1; }
static uint64_t stream(uint64_t s) { (void)s; return 0; }
static void nothing(uint64_t p) { (void)p; }
static uint64_t text(uint64_t *b, uint32_t key, int c, void *d) { (void)b, (void)key, (void)c, (void)d; return 0; }

static void jump(uint32_t at, void *to)
{
    uint8_t c[12] = { 0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0 };
    memcpy(c + 2, &to, 8);
    memcpy(base + at, c, 12);
}

static uint8_t d[120];
static uint32_t sees(void) { uint32_t b; memcpy(&b, d, 4); return b; }
typedef void (*after_fn)(struct ng_pad *, int32_t, void *, int32_t);

/* one read: the buttons, a finger at x, y (x < 0: none), the left stick */
static int finger_id, stick = 128;
static uint32_t feed(uint32_t b, int x, int y)
{
    now += 4000000; /* 1 GHz */
    memset(d, 0, sizeof d);
    memcpy(d, &b, 4);
    d[4] = d[5] = 128, d[5] = (uint8_t)stick;
    if (x >= 0) {
        d[52] = 1, d[60] = (uint8_t)x, d[61] = (uint8_t)(x >> 8), d[62] = (uint8_t)y, d[63] = (uint8_t)(y >> 8);
        d[64] = (uint8_t)finger_id;
    } else {
        finger_id++;
    }
    ((after_fn)(uintptr_t)pad.fn_after)(&pad, 7, d, 0);
    return sees();
}
/* n reads; the buttons the game saw in any of them */
static uint32_t feeds(int n, uint32_t b, int x)
{
    uint32_t any = 0;
    while (n--)
        any |= feed(b, x, 400);
    return any;
}
static void rest(void) { feeds(300, 0, -1); }

/* the game's UI thread: the command's type function, as its queue's runner calls it */
static void run_queued(void)
{
    uint32_t type = 0;
    if (!have_queued)
        return;
    have_queued = 0;
    uint64_t *const table = (uint64_t *)(uintptr_t)queued.q[0];
    uint64_t copied[6];
    ((void (*)(void *, void *))(uintptr_t)table[9])(&queued, copied);
    EXPECT(!memcmp(copied, &queued, 0x30));
    ((uint32_t *(*)(uint32_t *, void *))(uintptr_t)table[1])(&type, copied);
    EXPECT(type == 0x51ab1e01);
    const uint32_t busy = pad.busy;
    ((uint32_t *(*)(uint32_t *, void *))(uintptr_t)table[1])(&type, copied); /* asked twice: once */
    EXPECT(pad.busy == busy);
}

static void touchpad_map(void)
{
    cfg.touchmap = 1;
    cfg.radio = 0;
    pushes = 0;
    EXPECT(!(feeds(20, CLICK, 300) & CLICK) && pushes == 1 && pushed_app == UI_APP_MAP && pad.busy == 0);
    rest();
    const uint32_t closed = feeds(30, CLICK, 300); /* again: closed by one Circle */
    EXPECT(pushes == 1 && (closed & CIRCLE) && !(closed & CLICK));
    rest();
    EXPECT((feeds(20, CLICK, 1500) & CLICK) && pushes == 1); /* the other half is the game's */
    rest();
    cfg.touchmap = 2;
    EXPECT((feeds(20, CLICK, 300) & CLICK) && pushes == 1);
    rest();
    EXPECT(!(feeds(20, CLICK, 1500) & CLICK) && pushes == 2);
    rest();
    EXPECT(feeds(1, CIRCLE, -1) & CIRCLE); /* the player closes it */
    rest();
    cfg.touchmap = 3; /* the whole pad: both halves open it, and close it */
    EXPECT(!(feeds(20, CLICK, 1500) & CLICK) && pushes == 3);
    rest();
    EXPECT(!(feeds(20, CLICK, 300) & CLICK) && pushes == 3);
    rest();
    EXPECT(!(feeds(20, CLICK, 300) & CLICK) && pushes == 4);
    rest();
    EXPECT(feeds(1, CIRCLE, -1) & CIRCLE);
    rest();
    cfg.touchmap = 2;
    /* no queue: by the pause menu: Options, then Cross */
    sys[0x50 + 0x800] = 0;
    const uint32_t by_menu = feeds(20, CLICK, 1500) | feeds(200, 0, -1);
    EXPECT((by_menu & OPTIONS) && (by_menu & CROSS) && !(by_menu & CLICK) && w->maps_refused == 1);
    sys[0x50 + 0x800] = 1;
    EXPECT(feeds(1, OPTIONS, -1) & OPTIONS);
    rest();
    cfg.touchmap = 0;
    EXPECT((feeds(20, CLICK, 300) & CLICK) && (feeds(20, CLICK, 1500) & CLICK));
    rest();
}

static void swipe(int from, int to, uint32_t b)
{
    for (int i = 0; i <= 40; i++)
        feed(b, from + (to - from) * i / 40, 400);
    feeds(2, 0, -1);
}

static void stations(void)
{
    cfg.radio = 2, cfg.touchmap = 1;
    pushes = 0;
    AT(uint64_t, AT_RADIO) = (uint64_t)(uintptr_t)radio;
    swipe(300, 1500, 0);
    EXPECT(pushes == 0); /* on foot */
    rest();
    *(uint64_t *)(void *)(radio + 0xf98) = 1, radio[0x1006] = radio[0x1007] = 1;
    swipe(300, 1500, 0);
    EXPECT(pushes == 1 && pushed_app == 0x51ab1e02 && pad.busy == 1 && pad.settle == 3);
    run_queued();
    EXPECT(pad.busy == 0 && nexts == 1 && tunes == 0 && w->radio_why == 0);
    struct extras_station st;
    uint32_t seq = 0;
    EXPECT(extras_station(&st, &seq) && seq == 2 && st.station == (uint64_t)(uintptr_t)station[2] && st.key == 0xc0de02);
    rest();
    swipe(1500, 300, 0); /* back: past the one "next" skips, too */
    run_queued();
    EXPECT(tunes == 1 && tuned == (uint64_t)(uintptr_t)station[2] && pad.busy == 0);
    rest();
    pushes = 0;
    swipe(300, 700, 0), rest(); /* too short */
    swipe(300, 1500, CLICK), rest(); /* a click */
    EXPECT(pushes == 1 && pushed_app == UI_APP_MAP); /* which opens the map */
    feeds(1, CIRCLE, -1), rest();
    pushes = 0;
    cfg.radio = 0;
    swipe(300, 1500, 0);
    EXPECT(pushes == 0);
}

int main(void)
{
    const size_t size = 0xe7d0000;
    base = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
    if (base == MAP_FAILED)
        return 2;
    g = (struct ng_shared *)(void *)(base + AT_SHARED);
    g->tsc_hz = 1000000000;
    w = (struct ng_extras *)(void *)((uint8_t *)g + NG_EXTRAS_AT);
    pad.magic = NG_PAD_MAGIC;
    static const struct { uint32_t at; void *to; } made[] = {
        { AT_UI_PUSH, (void *)push }, { AT_RADIO_PLAYER, (void *)the_player }, { AT_RADIO_NEXT, (void *)next },
        { AT_RADIO_TUNE, (void *)tune }, { AT_RADIO_STREAM, (void *)stream }, { AT_TEXT, (void *)text },
        { AT_LOCK, (void *)nothing }, { AT_UNLOCK, (void *)nothing },
    };
    for (unsigned i = 0; i < sizeof made / sizeof made[0]; i++)
        jump(made[i].at, made[i].to);
    for (unsigned i = 0; i < sizeof made / sizeof made[0]; i++)
        mprotect(base + (made[i].at & ~0x3fffu), 0x4000, PROT_READ | PROT_EXEC);
    sys = base + 0x300000;
    radio = base + 0x320000, player = base + 0x330000;
    AT(uint64_t, AT_UI_SYSTEM) = (uint64_t)(uintptr_t)sys, sys[0x50 + 0x800] = 1;
    static uint64_t player_table[16];
    player_table[0x70 / 8] = (uint64_t)(uintptr_t)is_on;
    *(uint64_t **)(void *)player = player_table, player[0x3d7] = 1;
    for (int i = 0; i < 3; i++) {
        station[i] = base + 0x340000 + i * 0x1000, set[i] = base + 0x350000 + i * 0x100;
        *(uint8_t **)(void *)(station[i] + 0x368) = set[i];
        *(uint32_t *)(void *)(set[i] + 8) = 0xc0de00u + (uint32_t)i;
        ((uint8_t **)(void *)(radio + 0x40))[i] = station[i];
    }
    set[1][1] = 0x10; /* next skips it */
    *(uint32_t *)(void *)(radio + 0x840) = 3;
    *(uint8_t **)(void *)(player + 0x1c0) = station[0];

    ng_cfg_defaults(&cfg);
    extras_flip();
    EXPECT(pad.fn_after && (w->flags & NG_EXTRAS_HOOKED));
    if (!pad.fn_after)
        return 1;
    touchpad_map();
    stations();
    /* a failed read is left as it is */
    memset(d, 0xff, sizeof d);
    ((after_fn)(uintptr_t)pad.fn_after)(&pad, 7, d, -1);
    EXPECT(sees() == 0xffffffffu);
    printf("%s controls_test\n", fails ? "FAILED" : "ok");
    return fails != 0;
}
