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
static int pushes;
static uint32_t pushed_app;
static uint8_t *sys;

static void push(uint64_t queue, void *c)
{
    EXPECT(queue == (uint64_t)(uintptr_t)sys + 0x50);
    pushed_app = ((uint32_t *)c)[2];
    pushes++;
}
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

static void touchpad_map(void)
{
    cfg.touchmap = 1;
    cfg.minimap_zoom = 0;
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

static uint8_t *peek;
static void zoom(void)
{
    uint8_t *const manager = base + 0x200000;
    float *const factor = (float *)(void *)(manager + 0x4a0);
    cfg.touchmap = 0, cfg.minimap_zoom = 1;
    AT(uint8_t, AT_MAP_MADE) = 1, AT(uint64_t, AT_MAP_MANAGER) = (uint64_t)(uintptr_t)manager;
    AT(uint64_t, AT_PEEK) = (uint64_t)(uintptr_t)peek;
    *factor = 1.0f;
    /* the minimap down: the first tap is the game's, which shows it; the second is ours */
    EXPECT(feeds(15, DOWN, -1) & DOWN);
    feeds(1, 0, -1);
    ((uint32_t *)(void *)peek)[4] = 1, ((uint32_t *)(void *)peek)[2] = 5, ((uint32_t *)(void *)peek)[3] = 5000;
    AT(uint32_t, AT_UI_CLOCK) = 10;
    feeds(10, 0, -1);
    EXPECT(!(feeds(15, DOWN, -1) & DOWN) && *factor == 0.5f && w->zooms == 1);
    feeds(250, 0, -1);
    EXPECT(*factor == 0.5f);
    feeds(1800, 0, -1);
    EXPECT(*factor == 1.0f); /* 8 s */
    /* the minimap up: both taps are ours; again: back at once */
    for (int k = 0; k < 2; k++) {
        EXPECT(!(feeds(15, DOWN, -1) & DOWN) && !(feeds(15, 0, -1) & DOWN) && !(feeds(15, DOWN, -1) & DOWN));
        feeds(100, 0, -1);
        EXPECT(*factor == (k ? 1.0f : 0.5f));
    }
    /* one tap with it up: its time is over, so the game takes it down */
    EXPECT(!(feeds(15, DOWN, -1) & DOWN));
    feeds(50, 0, -1);
    EXPECT((int32_t)(AT(uint32_t, AT_UI_CLOCK) - ((uint32_t *)(void *)peek)[2]) > 5000);
    ((uint32_t *)(void *)peek)[4] = 0;
    rest();
    EXPECT(feeds(200, DOWN, -1) & DOWN); /* held: the game's */
    rest();
    /* the stop gives the game's factor back */
    ((uint32_t *)(void *)peek)[4] = 1, ((uint32_t *)(void *)peek)[2] = 5;
    feeds(15, DOWN, -1), feeds(15, 0, -1), feeds(15, DOWN, -1);
    EXPECT(*factor == 0.5f);
    g->stop = 1;
    feeds(1, 0, -1);
    EXPECT(*factor == 1.0f);
    g->stop = 0;
    feeds(1, 0, -1);
    cfg.minimap_zoom = 0;
    rest();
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
        { AT_UI_PUSH, (void *)push },
    };
    for (unsigned i = 0; i < sizeof made / sizeof made[0]; i++)
        jump(made[i].at, made[i].to);
    for (unsigned i = 0; i < sizeof made / sizeof made[0]; i++)
        mprotect(base + (made[i].at & ~0x3fffu), 0x4000, PROT_READ | PROT_EXEC);
    sys = base + 0x300000;
    peek = base + 0x310000;
    AT(uint64_t, AT_UI_SYSTEM) = (uint64_t)(uintptr_t)sys, sys[0x50 + 0x800] = 1;
    ng_cfg_defaults(&cfg);
    extras_flip();
    EXPECT(pad.fn_after && (w->flags & NG_EXTRAS_HOOKED));
    if (!pad.fn_after)
        return 1;
    touchpad_map();
    zoom();
    /* a failed read is left as it is */
    memset(d, 0xff, sizeof d);
    ((after_fn)(uintptr_t)pad.fn_after)(&pad, 7, d, -1);
    EXPECT(sees() == 0xffffffffu);
    printf("%s controls_test\n", fails ? "FAILED" : "ok");
    return fails != 0;
}
