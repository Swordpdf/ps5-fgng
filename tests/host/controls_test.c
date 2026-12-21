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
    cfg.vi_first_person = 0;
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

/* the patch: an update of the camera at every read */
static int first;
static uint32_t with_patch(int n, uint32_t b, int x)
{
    uint32_t any = 0;
    while (n--) {
        w->beat++;
        if (w->request) {
            w->request = 0, first = !first;
            if (first)
                w->entered++;
            else
                w->camera = (uint64_t)(uintptr_t)(base + 0x100000);
        }
        if (first)
            w->first++;
        any |= feed(b, x, 400);
    }
    return any;
}

static void first_person(void)
{
    cfg.touchmap = 1, cfg.vi_first_person = 2, cfg.fp_run = 0;
    with_patch(10, 0, -1);
    /* a click of the camera's half still is the game's, given back as it lifts */
    EXPECT(!(with_patch(20, CLICK, 1500) & CLICK) && (with_patch(40, 0, -1) & CLICK) && !first);
    with_patch(100, 0, -1);
    EXPECT(!(with_patch(150, CLICK, 1500) & CLICK) && first && w->holds == 1); /* held: first person */
    EXPECT(!(with_patch(100, 0, -1) & CLICK) && first);
    EXPECT(!(with_patch(20, CLICK, 1500) & CLICK) && !(with_patch(40, 0, -1) & CLICK) && !first && w->clicks_back == 1);
    with_patch(100, 0, -1);
    /* a run goes on: Cross pressed once more */
    for (int keep = 0; keep < 3; keep++) {
        cfg.fp_run = keep;
        stick = 0;
        with_patch(5, CROSS, -1);
        EXPECT(!(with_patch(100, 0, -1) & CROSS) && !first);
        const uint32_t run = with_patch(120, CLICK, 1500) | with_patch(60, 0, -1); /* held: in, after 100 reads */
        EXPECT(first && !(run & CROSS) == (keep == 2)); /* 2: off */
        EXPECT(!(with_patch(100, 0, -1) & CROSS));       /* once */
        stick = 128;
        with_patch(200, 0, -1);
        if (keep == 2)
            break;
        with_patch(20, CLICK, 1500), with_patch(100, 0, -1);
        EXPECT(!first);
    }
    cfg.fp_run = 0;
    /* standing still: no Cross */
    with_patch(20, CLICK, 1500), with_patch(100, 0, -1);
    EXPECT(!first && !((with_patch(150, CLICK, 1500) | with_patch(100, 0, -1)) & CROSS) && first);
    /* 1, hold to leave: a click in first person does nothing (not the game's either), a hold goes out */
    cfg.vi_first_person = 1;
    const uint32_t back = w->clicks_back;
    EXPECT(!(with_patch(20, CLICK, 1500) & CLICK) && !(with_patch(40, 0, -1) & CLICK) && first && w->clicks_back == back);
    EXPECT(!(with_patch(150, CLICK, 1500) & CLICK) && !(with_patch(100, 0, -1) & CLICK) && !first);
    /* and a click out of first person is still the game's camera step */
    EXPECT(!(with_patch(20, CLICK, 1500) & CLICK) && (with_patch(40, 0, -1) & CLICK) && !first);
    with_patch(100, 0, -1);
    cfg.vi_first_person = 2;
    /* the patch says no (a car): the request is taken back */
    const uint32_t dropped = w->dropped;
    for (int i = 0; i < 250; i++)
        w->beat++, feed(i < 150 ? CLICK : 0, i < 150 ? 1500 : -1, 400);
    EXPECT(w->request == 0 && w->dropped == dropped + 1);
    /* without first person the click is the game's at once */
    cfg.vi_first_person = 0;
    EXPECT(feeds(1, 0, -1) == 0 && (feeds(1, CLICK, 1500) & CLICK));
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
    AT(uint64_t, AT_UI_SYSTEM) = (uint64_t)(uintptr_t)sys, sys[0x50 + 0x800] = 1;
    ng_cfg_defaults(&cfg);
    extras_flip();
    EXPECT(pad.fn_after && (w->flags & NG_EXTRAS_HOOKED));
    if (!pad.fn_after)
        return 1;
    touchpad_map();
    first_person();
    /* a failed read is left as it is */
    memset(d, 0xff, sizeof d);
    ((after_fn)(uintptr_t)pad.fn_after)(&pad, 7, d, -1);
    EXPECT(sees() == 0xffffffffu);
    printf("%s controls_test\n", fails ? "FAILED" : "ok");
    return fails != 0;
}
