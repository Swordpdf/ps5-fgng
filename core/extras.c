/* extras.c - the controller extras:
 *   the map on one half of the touchpad, or the whole of it
 *   the minimap's zoom on a double tap of D-pad Down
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
static uint32_t rd32(uint64_t at) { return *(const volatile uint32_t *)(uintptr_t)at; }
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

/* --- the touchpad's click: the map on one half, the camera on the rest --- */
enum {
    TM_IDLE, TM_OPTIONS, TM_WAIT, TM_CROSS, /* the map by the pause menu's tile, when its request is refused */
    TM_FINGER,        /* until the finger is off the pad */
    TM_BACK_WAIT, TM_BACK, /* the pause menu under that map closed too: a second Circle */
    TM_WHERE,         /* a click with no place yet, decided within 100 ms */
    TM_CLOSE_MENU,    /* the click that closes a map of the pause menu: the first Circle */
    TM_CLOSE          /* ... a map opened by its request: one Circle */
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

/* --- the minimap's zoom: D-pad Down twice ---
 * The game's own peek (AT_PEEK): letting go of D-pad Down shows the minimap for a while, or hides it when it is up. So in
 * a double tap the taps that would hide it are kept from the game. The minimap down: the first tap goes through (it
 * shows), the second is ours once the game shows it. The minimap up: the first tap waits for a second; without one the
 * peek's own time is ended, which hides it at once. The scale's factor is halved for 8 s, and the game eases to it. */
enum { TAP_MS = 250, TAP_GAP_MS = 300, ZOOM_MS = 8000 };
enum { MZ_IDLE, MZ_FIRST, MZ_SECOND, MZ_HELD, MZ_HELD_SECOND, MZ_GIVE, MZ_OURS, MZ_IS_UP, MZ_GAMES, MZ_HIDING };
static uint32_t mz_state, mz_reads, mz_down;
static int32_t mz_handle = -1;
static uint64_t mz_at;
static int zoomed;
static uint64_t zoom_at;
static float zoom_game = 1.0f, zoom_ours; /* the game's own factor, and the one written over it (0 = none yet) */

/* the peek while it shows the minimap, else 0 */
static uint64_t peek(void)
{
    const uint64_t o = rd64(GAME(AT_PEEK));
    if (!POINTER(o))
        return 0;
    const uint32_t mode = rd32(o + 0x10);
    return (mode == 1 || mode == 2) && rd32(o + 8) ? o : 0;
}

/* the peek's start set so that `left` ms of its time remain (below 0: it is over). 0 = it has no time to end */
static int peek_left(uint64_t o, int32_t left)
{
    const int32_t len = (int32_t)rd32(o + 0xc);
    if (len <= 0 || len >= 600000)
        return 0;
    const uint32_t start = rd32(GAME(AT_UI_CLOCK)) - (uint32_t)(len - left);
    *(volatile uint32_t *)(uintptr_t)(o + 8) = start ? start : 1u; /* 0 means no peek */
    return 1;
}

/* changes D-pad Down in d; 1 = a double tap ended with this read */
static int double_tap(int32_t handle, uint8_t *d, uint64_t now)
{
    uint32_t b = buttons(d);
    const int down = (b & B_DOWN) != 0;
    if (handle != mz_handle) {
        if (!down || mz_state)
            return 0;
        mz_handle = handle, mz_down = 0;
    }
    const int other = (b & (B_L1 | B_R1 | B_UP | B_LEFT | B_RIGHT | B_TOUCHPAD | B_OPTIONS)) != 0;
    const int edge = down && !mz_down;
    mz_down = (uint32_t)down;
    int hit = 0, take = 0;
    const uint32_t ms = since(mz_at, now);
    if (mz_state == MZ_SECOND && (other || ms > TAP_GAP_MS))
        mz_state = MZ_IDLE;
    if (mz_state == MZ_IDLE) {
        if (edge)
            mz_state = other ? MZ_GAMES : peek() ? MZ_HELD : MZ_FIRST, mz_at = now, take = mz_state == MZ_HELD;
    } else if (mz_state == MZ_FIRST) {
        if (other)
            mz_state = down ? MZ_GAMES : MZ_IDLE;
        else if (!down)
            mz_state = ms <= TAP_MS ? MZ_SECOND : MZ_IDLE, mz_at = now;
    } else if (mz_state == MZ_SECOND) {
        if (down)
            mz_state = MZ_IS_UP, mz_at = now;
    } else if (mz_state == MZ_HELD) { /* mz_at stays the first press */
        if (down && (other || ms > TAP_MS))
            mz_state = MZ_GAMES;
        else
            take = 1, mz_state = down ? MZ_HELD : MZ_HELD_SECOND;
    } else if (mz_state == MZ_HELD_SECOND) {
        if (edge && !other && ms <= TAP_MS) {
            hit = 1, take = 1, mz_state = MZ_OURS;
        } else if (other || ms > TAP_MS) { /* a single tap: the minimap goes (a press in this read is the game's) */
            const uint64_t o = peek();
            mz_at = now, mz_reads = 0;
            if (!o)
                mz_state = down ? MZ_GAMES : MZ_IDLE;
            else if (peek_left(o, -1))
                mz_state = down ? MZ_GAMES : MZ_HIDING;
            else
                mz_state = MZ_GIVE, mz_down = 0;
        }
    }
    if (mz_state == MZ_HIDING) { /* the game's next frames take it down; if not, the tap after all */
        if (!peek())
            mz_state = down ? MZ_GAMES : MZ_IDLE;
        else if (since(mz_at, now) >= 150u)
            mz_state = MZ_GIVE, mz_at = now, mz_reads = 0, mz_down = 0;
        else if (down)
            mz_state = MZ_GAMES;
    }
    if (mz_state == MZ_IS_UP) { /* the second tap is here: does the game show the minimap yet? */
        const uint32_t waited = since(mz_at, now);
        if (peek())
            hit = 1, take = 1, mz_state = MZ_OURS;
        else if (!other && waited <= 60u && down)
            take = 1;
        else if (!other && waited <= 60u) /* up again before that was known: the game gets it late */
            hit = 1, mz_state = MZ_GIVE, mz_at = now, mz_reads = 0;
        else
            hit = !other, mz_state = down ? MZ_GAMES : MZ_IDLE;
    }
    if (mz_state == MZ_GIVE) {
        take = 1;
        if (++mz_reads > 3 && since(mz_at, now) >= 40u)
            mz_state = MZ_IDLE, mz_down = 0;
        else
            b |= B_DOWN, take = 0;
    } else if (mz_state == MZ_OURS) {
        take = 1;
        if (!down)
            mz_state = MZ_IDLE;
    } else if (mz_state == MZ_GAMES && !down) {
        mz_state = MZ_IDLE;
    }
    set_buttons(d, take ? b & ~(uint32_t)B_DOWN : b);
    return hit;
}

static volatile float *zoom_factor(void)
{
    if (!rd8(GAME(AT_MAP_MADE)))
        return 0;
    const uint64_t m = rd64(GAME(AT_MAP_MANAGER));
    return POINTER(m) ? (volatile float *)(uintptr_t)(m + 0x4a0) : 0;
}

/* every read: the factor halved while zoomed out (a script may set its own meanwhile), the game's back after */
static void zoom_step(uint64_t now)
{
    if (!zoomed)
        return;
    volatile float *const f = zoom_factor();
    if (!f) {
        zoomed = 0, zoom_ours = 0.0f;
        return;
    }
    const float is = *f;
    if (!NG_SW(&cfg, minimap_zoom) || since(zoom_at, now) >= ZOOM_MS) {
        if (zoom_ours != 0.0f && is == zoom_ours)
            *f = zoom_game;
        zoomed = 0, zoom_ours = 0.0f;
        return;
    }
    const uint64_t o = peek(); /* and the peek does not run out meanwhile: 1.5 s of it stay */
    if (o) {
        const int32_t len = (int32_t)rd32(o + 0xc);
        if (len > 1500 && (int32_t)(rd32(GAME(AT_UI_CLOCK)) - rd32(o + 8)) > len - 1500)
            (void)peek_left(o, 1500);
    }
    if (is != zoom_ours && is > 0.01f && is < 100.0f)
        zoom_game = is, *f = zoom_ours = is * 0.5f;
}

static void minimap(int32_t handle, uint8_t *d, uint64_t now)
{
    zoom_step(now);
    if ((!NG_SW(&cfg, minimap_zoom) && !mz_state) || !double_tap(handle, d, now) || tm_open)
        return;
    count(&words()->zooms);
    if (zoomed)
        zoom_at = 0; /* over: the next step gives it back */
    else
        zoomed = 1, zoom_at = now, zoom_ours = 0.0f;
    zoom_step(now);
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
    if (g->stop) { /* the core leaves: the minimap as the game has it, and nothing more */
        zoom_at = 0;
        zoom_step(now);
        __atomic_store_n(&lock, 0u, __ATOMIC_RELEASE);
        return;
    }
    minimap(handle, d, now);
    if (NG_SW(&cfg, touchmap) || tm_phase != TM_IDLE)
        touchpad(handle, d, now);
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
