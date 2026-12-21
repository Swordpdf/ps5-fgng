/* extras.c - the controller extras:
 *   the map on one half of the touchpad, or the whole of it
 *   first person by the touchpad
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * From krismodh's patches for ps5-mvfg (github.com/krismodh/patches), moved to NG's own hook. The controller's blob
 * (core/padstub.c) calls pad_after with what the game read; what this file takes for itself it removes from the data before the game sees it, and what it wants the
 * game to do it adds. Every switch is live (switches/switches.def, "Controls").
 *
 * Threads: pad_after on the game's threads that read the controller, one at a time (`lock`); extras_flip at the game's
 * flip.
 */
#include "core.h"
#include "extras.h"
#include "../common/ng_extras.h"
#include "../common/ng_pad.h"
#include "../games/gta6/extras_at.h"

enum {
    B_R3 = 0x4, B_OPTIONS = 0x8, B_UP = 0x10, B_RIGHT = 0x20, B_DOWN = 0x40, B_LEFT = 0x80, B_L1 = 0x400, B_R1 = 0x800,
    B_CIRCLE = 0x2000, B_CROSS = 0x4000, B_TOUCHPAD = 0x100000
};
/* the read's data (ScePadData): the buttons, the left stick, the touches of 8 bytes: x, y, id */
enum { PAD_STICK = 4, PAD_TOUCHES = 52, PAD_TOUCH = 60 };
#define PAD_MIDDLE 960 /* of 1920 across */

#define GAME(at)  ((uint64_t)(uintptr_t)g - AT_SHARED + (at))
#define POINTER(v) ((v) >= 0x100000ull && !((v) & 7u)) /* worth reading */

static uint8_t rd8(uint64_t at) { return *(const volatile uint8_t *)(uintptr_t)at; }
static uint64_t rd64(uint64_t at) { return *(const volatile uint64_t *)(uintptr_t)at; }
static struct ng_extras *words(void)
{
    return (struct ng_extras *)((uint8_t *)g + NG_EXTRAS_AT);
}

static void count(volatile uint16_t *n)
{
    if (*n != 0xffffu)
        ++*n;
}

/* whole milliseconds from t to now; 0 when t is later (another processor's counter). t 0 = long ago */
static uint32_t since(uint64_t t, uint64_t now)
{
    if (!t)
        return 0xffffffffu;
    const uint64_t ms = now > t ? (now - t) / (g->tsc_hz / 1000u) : 0;
    return ms < 0xfffffffeu ? (uint32_t)ms : 0xfffffffeu;
}

static uint32_t buttons(const uint8_t *d) { return *(const volatile uint32_t *)(const void *)d; }
static void set_buttons(uint8_t *d, uint32_t b) { *(volatile uint32_t *)(void *)d = b; }
static int touch_x(const uint8_t *d, int i) { return d[PAD_TOUCH + 8 * i] | d[PAD_TOUCH + 1 + 8 * i] << 8; }
static uint8_t touch_id(const uint8_t *d, int i) { return d[PAD_TOUCH + 4 + 8 * i]; }

/* --- the UI's queue --- */

/* a command of the UI's: the one that opens a page (48 bytes) */
struct ui_command {
    uint64_t vtable;
    uint32_t app;
    uint32_t request[7];
    uint16_t w;
    uint8_t flag, pad;
    uint32_t kind;
};
_Static_assert(sizeof(struct ui_command) == 0x30 && __builtin_offsetof(struct ui_command, kind) == 0x2c, "the game's command");
typedef void (*ui_push_fn)(uint64_t, struct ui_command *);

static uint64_t ui_queue(uint32_t *why)
{
    const uint64_t system = rd64(GAME(AT_UI_SYSTEM));
    if (!POINTER(system)) {
        *why = 1;
        return 0;
    }
    if (rd8(system + 0x50 + 0x800) != 1) {
        *why = 2;
        return 0;
    }
    return system + 0x50;
}

static void ui_clear(struct ui_command *c)
{
    volatile uint64_t *const w = (volatile uint64_t *)(void *)c;
    for (uint32_t i = 0; i < sizeof *c / 8; i++)
        w[i] = 0;
}

/* the map's page, without the pause menu under it. 1 = asked for */
static int map_push(void)
{
    uint32_t why;
    const uint64_t queue = ui_queue(&why);
    if (!queue)
        return 0;
    struct ui_command c;
    ui_clear(&c);
    c.vtable = GAME(AT_UI_VTABLE), c.app = UI_APP_MAP, c.kind = UI_KIND;
    c.request[6] = UI_CONTEXT;
    ((ui_push_fn)(uintptr_t)GAME(AT_UI_PUSH))(queue, &c);
    return 1;
}

/* --- first person (the patch vi-first-person, games/gta6/first_person.S) --- */
enum { FP_HOLD_MS = 400, FP_REQUEST_MS = 300 };
static uint32_t fp_first, fp_entered;   /* the patch's counts at the read before */
static uint64_t fp_first_at, fp_enter_at; /* the last read that found the camera in first person; the last switch in */
static uint64_t fp_request_at;          /* a switch asked for and not answered yet */

/* the touchpad's part of first person: a hold of the camera's part goes in (and out), vi_first_person 1 or 2 */
static int fp_hold_on(void)
{
    return NG_SW(&cfg, vi_first_person) != 0 && words()->beat != 0;
}

static int in_first(uint64_t now)
{
    return since(fp_first_at, now) < 250u;
}

static void fp_ask(uint64_t now)
{
    fp_request_at = now;
    words()->request = 1;
}

/* every read: what the patch did since the one before */
static void fp_look(uint64_t now)
{
    struct ng_extras *const w = words();
    const uint32_t first = w->first, entered = w->entered;
    if (first != fp_first)
        fp_first = first, fp_first_at = now;
    if (entered != fp_entered)
        fp_entered = entered, fp_enter_at = now;
    if (!fp_request_at)
        return;
    if (!w->request) {
        fp_request_at = 0;
    } else if (since(fp_request_at, now) > FP_REQUEST_MS) { /* in a car, in a cutscene: the patch says no */
        w->request = 0, fp_request_at = 0;
        count(&w->dropped);
    }
}

/* --- the touchpad's click: the map on one half, the camera or first person on the rest --- */
enum {
    TM_IDLE, TM_OPTIONS, TM_WAIT, TM_CROSS, /* the map by the pause menu's tile, when its request is refused */
    TM_FINGER,        /* until the finger is off the pad */
    TM_BACK_WAIT, TM_BACK, /* the pause menu under that map closed too: a second Circle */
    TM_WHERE,         /* a click with no place yet, decided within 100 ms */
    TM_CLOSE_MENU,    /* the click that closes a map of the pause menu: the first Circle */
    TM_CLOSE,         /* ... a map opened by its request: one Circle */
    TM_HOLD,          /* a click of the camera's half: a click or a hold? */
    TM_CLICK          /* the click given back to the game */
};
enum { PRESS_MS = 80, MENU_MS = 400, BACK_MS = 600, EDGE = 160 };
static uint32_t tm_phase, tm_reads;
static int32_t tm_handle = -1;
static uint64_t tm_at, tm_click_at, tm_open_at;
static int tm_open, tm_direct; /* a map of ours is up; it came by its request: no pause menu under it */

static struct touch_pad {
    int32_t handle;
    uint32_t known, click, circle;
    int x; /* the finger's last place; -1 none */
    uint64_t x_at;
    struct { uint32_t down; uint8_t id; uint64_t at; } finger[2];
} pads[4];

static struct touch_pad *pad_of(int32_t handle)
{
    struct touch_pad *p = 0;
    for (uint32_t i = 0; i < 4 && !p; i++)
        if (pads[i].known && pads[i].handle == handle)
            p = &pads[i];
    for (uint32_t i = 0; i < 4 && !p; i++)
        if (!pads[i].known)
            p = &pads[i], p->known = 1, p->handle = handle, p->x = -1;
    return p ? p : &pads[3];
}

/* touchmap: 0 none (the whole pad is the camera's), 1 the left half, 2 the right half, 3 the whole pad */
static int on_map_half(int x)
{
    const int32_t half = NG_SW(&cfg, touchmap);
    return half && x >= 0 && (half == 3 || (half == 2 ? x >= PAD_MIDDLE + EDGE : x < PAD_MIDDLE - EDGE));
}

/* The pad has one button: with two fingers down the one that landed last is taken as the one that clicked (a thumb that
 * rests on the pad's one half must not turn a click on the other into its own). Its x, or -1; landed: when; both: two
 * landed in one read, not both on the map's half, so nothing tells which one clicked: the click is the game's */
static int newest(struct touch_pad *p, const uint8_t *d, uint64_t now, int *fingers, uint64_t *landed, int *both)
{
    const int n = d[PAD_TOUCHES] > 2 ? 2 : d[PAD_TOUCHES];
    uint32_t was_down[2];
    uint8_t was_id[2];
    uint64_t was_at[2];
    for (int i = 0; i < 2; i++)
        was_down[i] = p->finger[i].down, was_id[i] = p->finger[i].id, was_at[i] = p->finger[i].at;
    int best = -1;
    *fingers = n, *landed = 0, *both = 0;
    for (int i = 0; i < 2; i++) {
        p->finger[i].down = i < n;
        if (i >= n)
            continue;
        p->finger[i].id = touch_id(d, i), p->finger[i].at = now;
        for (int k = 0; k < 2; k++)
            if (was_down[k] && was_id[k] == p->finger[i].id)
                p->finger[i].at = was_at[k];
        if (best >= 0 && p->finger[i].at == p->finger[best].at)
            *both = !on_map_half(touch_x(d, 0)) || !on_map_half(touch_x(d, 1));
        if (best < 0 || p->finger[i].at > p->finger[best].at)
            best = i;
    }
    if (best < 0)
        return -1;
    *landed = p->finger[best].at;
    return touch_x(d, best);
}

static void phase(uint32_t to, uint64_t now)
{
    tm_phase = to, tm_at = now, tm_reads = 0;
}

static void map_click(uint64_t now)
{
    if (tm_open) { /* the map we opened: this click closes it */
        tm_open = 0;
        phase(tm_direct ? TM_CLOSE : TM_CLOSE_MENU, now);
        return;
    }
    count(&words()->maps);
    tm_direct = map_push();
    if (tm_direct) {
        tm_open = 1, tm_open_at = now;
        phase(TM_FINGER, now);
        return;
    }
    count(&words()->maps_refused);
    phase(TM_OPTIONS, now);
}

/* a click of the camera's half that went down at `at`: ours until it is known what it is? Only when a hold switches to
 * first person, or the click leaves it */
static int camera_click(int32_t handle, uint64_t at)
{
    if (!fp_hold_on() || tm_open)
        return 0;
    tm_handle = handle;
    phase(TM_HOLD, at);
    return 1;
}

static uint32_t camera_step(uint32_t b, int touch, uint64_t now)
{
    const uint32_t ms = since(tm_at, now);
    if (tm_phase == TM_HOLD) {
        if (!touch && in_first(now)) { /* a click in first person: out (2, click to leave), or nothing (1, hold to leave) */
            if (NG_SW(&cfg, vi_first_person) == 2) {
                fp_ask(now);
                count(&words()->clicks_back);
            }
            tm_phase = TM_IDLE;
        } else if (!touch) {
            phase(TM_CLICK, now);
            tm_reads = 1;
            return b | B_TOUCHPAD;
        } else if (ms >= FP_HOLD_MS) {
            count(&words()->holds);
            fp_ask(now);
            tm_phase = TM_FINGER;
        }
        return b;
    }
    if (tm_reads < 3 || ms < 40u)
        return b | B_TOUCHPAD;
    phase(touch ? TM_HOLD : TM_IDLE, now); /* pressed again already: the next one */
    return b;
}

static void touchpad(int32_t handle, uint8_t *d, uint64_t now)
{
    uint32_t b = buttons(d);
    struct touch_pad *const p = pad_of(handle);
    const int touch = (b & B_TOUCHPAD) != 0, circle = (b & B_CIRCLE) != 0;
    const int touch_edge = touch && !p->click, circle_edge = circle && !p->circle;
    p->click = (uint32_t)touch, p->circle = (uint32_t)circle;
    int fingers, both;
    uint64_t landed;
    const int x_now = newest(p, d, now, &fingers, &landed, &both);
    if (x_now >= 0)
        p->x = x_now, p->x_at = now;
    if (tm_open && since(tm_open_at, now) > 300000u) /* five minutes: it was closed some other way */
        tm_open = 0;

    if (tm_phase == TM_IDLE) {
        if (touch_edge && !(b & (B_L1 | B_R1))) {
            const int x = x_now < 0 && p->x >= 0 && since(p->x_at, now) < 500u ? p->x : x_now;
            /* no place yet, or one finger that rested on the map's half already (the one that clicked can show up a read
             * later): the click held back, and another look */
            if (x < 0 || (fingers == 1 && on_map_half(x) && landed != now)) {
                tm_handle = handle, tm_click_at = now;
                phase(TM_WHERE, now);
                set_buttons(d, b & ~(uint32_t)B_TOUCHPAD);
                return;
            }
            if (on_map_half(x) && !both)
                tm_handle = handle, map_click(now);
            else
                (void)camera_click(handle, now);
        } else if (tm_open && handle == tm_handle && (b & B_OPTIONS)) {
            tm_open = 0;
        } else if (tm_open && handle == tm_handle && circle_edge) {
            tm_open = 0; /* the player's Circle goes through */
            if (!tm_direct) { /* to the pause menu: ours follows it */
                phase(TM_BACK_WAIT, now);
                return;
            }
        }
        if (tm_phase == TM_IDLE)
            return;
    }
    if (handle != tm_handle)
        return;
    if (tm_phase == TM_WHERE) {
        if (x_now < 0 && since(tm_click_at, now) < 100u) {
            set_buttons(d, b & ~(uint32_t)B_TOUCHPAD);
            return;
        }
        if (on_map_half(x_now) && !both) {
            map_click(now);
        } else {
            tm_phase = TM_IDLE;
            if (!camera_click(handle, tm_click_at))
                return; /* the click goes to the game as it is */
        }
    }
    tm_reads++;
    const uint32_t ms = since(tm_at, now);
    const int pressed = tm_reads >= 2 && ms >= PRESS_MS; /* long enough for the game to see it */
    /* while a phase runs the click and the finger are ours */
    b &= ~(uint32_t)B_TOUCHPAD;
    d[PAD_TOUCHES] = 0;
    switch (tm_phase) {
    case TM_HOLD:
    case TM_CLICK:
        b = camera_step(b, touch, now);
        break;
    case TM_OPTIONS:
        b |= B_OPTIONS;
        if (pressed)
            phase(TM_WAIT, now);
        break;
    case TM_WAIT:
        if (ms < MENU_MS)
            break;
        b |= B_CROSS;
        phase(TM_CROSS, now);
        break;
    case TM_CROSS:
        b |= B_CROSS;
        if (pressed)
            tm_phase = TM_FINGER, tm_open = 1, tm_open_at = now;
        break;
    case TM_FINGER:
        if (!touch)
            tm_phase = TM_IDLE;
        break;
    case TM_CLOSE:
        b |= B_CIRCLE;
        if (pressed)
            tm_phase = TM_FINGER;
        break;
    case TM_CLOSE_MENU:
        b |= B_CIRCLE;
        if (pressed)
            phase(TM_BACK_WAIT, now);
        break;
    case TM_BACK_WAIT: /* the Circle is up and the pause menu is back */
        if (circle || ms < BACK_MS)
            break;
        b |= B_CIRCLE;
        phase(TM_BACK, now);
        break;
    case TM_BACK:
        b |= B_CIRCLE;
        if (tm_reads >= 3 && pressed)
            tm_phase = TM_IDLE;
        break;
    default:
        tm_phase = TM_IDLE;
    }
    set_buttons(d, b);
}

/* --- in first person: the run kept ---
 * The game drops a run as it goes into first person; Cross pressed once more there brings it back. One press at a time,
 * 3 reads and 40 ms at least, then a quarter of a second for the game. */
static int32_t run_handle = -1; /* the pad whose left stick was pushed last */
static int running, run_first;  /* a run; it was kept in first person already (Cross there, or ours) */
static uint32_t cross_down, cross_first;
static uint64_t cross_at, stick_at, enter_seen, press_at, press_next;
static uint32_t press, press_reads;

static void press_start(uint32_t button, uint64_t now)
{
    press = button, press_at = now, press_reads = 0;
}

static void run_and_view(int32_t handle, uint8_t *d, uint64_t now)
{
    uint32_t b = buttons(d);
    const int x = d[PAD_STICK] - 128, y = d[PAD_STICK + 1] - 128;
    const int pushed = x * x + y * y > 50 * 50;
    if (pushed)
        run_handle = handle;
    if (handle != run_handle)
        return;
    const uint32_t cross = (b & B_CROSS) != 0;
    const int first = in_first(now);
    if (cross && !cross_down) {
        cross_at = now, cross_first = (uint32_t)first;
        if (first)
            run_first = 1;
    }
    cross_down = cross;
    if (pushed) {
        stick_at = now;
        if (!running && since(cross_at, now) < 600u) /* Cross, with the stick pushed or a moment before it */
            running = 1, run_first = cross_first || first, cross_at = 0;
    } else if (since(stick_at, now) > 300u) {
        running = 0;
    }
    if (!running && since(cross_at, now) >= 600u)
        run_first = 0;
    if (press) {
        if (++press_reads >= 3 && since(press_at, now) >= 40u)
            press = 0, press_next = now + g->tsc_hz / 4u;
        else
            set_buttons(d, b | press);
        return;
    }
    if (now < press_next)
        return;
    if (fp_enter_at != enter_seen && since(fp_enter_at, now) >= 120u) {
        enter_seen = fp_enter_at;
        const int32_t keep = NG_SW(&cfg, fp_run); /* 0 always, 1 only a run that began in third person, 2 never */
        if (keep != 2 && running && pushed && !cross && since(fp_enter_at, now) < 1000u && since(fp_first_at, now) < 60u &&
            !(keep == 1 && run_first))
            press_start(B_CROSS, now), run_first = 1;
    }
    if (press)
        set_buttons(d, b | press);
}

/* --- the hook --- */
static volatile uint32_t lock;

static void pad_after(struct ng_pad *p, int32_t handle, void *data, int32_t rc)
{
    (void)p;
    if (rc != 0 || !data)
        return;
    uint8_t *const d = data;
    while (__atomic_exchange_n(&lock, 1u, __ATOMIC_ACQUIRE)) /* the game may read from two threads */
        __asm__ volatile("pause");
    const uint64_t now = ticks();
    if (g->stop) { /* the core leaves: nothing more */
        __atomic_store_n(&lock, 0u, __ATOMIC_RELEASE);
        return;
    }
    fp_look(now);
    if (NG_SW(&cfg, touchmap) || fp_hold_on() || tm_phase != TM_IDLE)
        touchpad(handle, d, now);
    if (fp_hold_on())
        run_and_view(handle, d, now);
    __atomic_store_n(&lock, 0u, __ATOMIC_RELEASE);
}

void extras_flip(void)
{
    struct ng_pad *const p = g->stop || g->tsc_hz < 1000000u ? 0 : pad_block();
    if (p && !p->fn_after) {
        p->fn_after = (uint64_t)(uintptr_t)pad_after;
        words()->flags |= NG_EXTRAS_HOOKED;
    }
}
