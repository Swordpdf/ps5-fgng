/* extras.c - the controller extras:
 *   the map on one half of the touchpad, or the whole of it
 *   radio stations by a swipe, and what the radio card shows
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * From krismodh's patches for ps5-mvfg (github.com/krismodh/patches), moved to NG's own hook. The controller's blob
 * (core/padstub.c) calls pad_after with what the game read; what this file takes for itself it removes from the data before the game sees it, and what it wants the
 * game to do it adds. Every switch is live (switches/switches.def, "Controls").
 *
 * Threads: pad_after on the game's threads that read the controller, one at a time (`lock`); extras_flip at the game's
 * flip.
 * The radio's work runs on the game's UI thread, as a command through the UI's own queue (radio_run); what they share is
 * a word each, or the song behind a sequence count.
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
/* four bytes at any address */
static uint32_t rd32u(uint64_t at) { return rd8(at) | (uint32_t)rd8(at + 1) << 8 | (uint32_t)rd8(at + 2) << 16 | (uint32_t)rd8(at + 3) << 24; }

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
static int touch_y(const uint8_t *d, int i) { return d[PAD_TOUCH + 2 + 8 * i] | d[PAD_TOUCH + 3 + 8 * i] << 8; }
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

/* --- the radio --- */
static int driving(void)
{
    const uint64_t m = rd64(GAME(AT_RADIO));
    return POINTER(m) && rd64(m + 0xf98) && rd8(m + 0x1006) == 1 && rd8(m + 0x1007) == 1;
}

/* One finger, 700 of the pad's 1920 across at least, nearly level, 50 to 500 ms, decided when it lifts. A press of the
 * pad at any moment of the touch, or up to 0.3 s before it, makes it a click. 1 = to the right, -1 = to the left */
enum { SWIPE_X = 700, SWIPE_MIN_MS = 50, SWIPE_MAX_MS = 500, SWIPE_CLICK_MS = 300, SWIPE_AGAIN_MS = 400 };
static int32_t sw_handle = -1;
static int sw_touch, sw_bad, sw_x0, sw_x, sw_lo, sw_hi, sw_far;
static uint8_t sw_id;
static uint64_t sw_at, sw_click_at, sw_last_at;

static int swipe(int32_t handle, const uint8_t *d, uint64_t now)
{
    const int click = (buttons(d) & B_TOUCHPAD) != 0, n = d[PAD_TOUCHES];
    if (handle != sw_handle) {
        if (!n)
            return 0;
        sw_handle = handle, sw_touch = 0, sw_bad = 0;
    }
    if (click)
        sw_click_at = now, sw_bad = 1;
    if (n) {
        const int x = touch_x(d, 0), y = touch_y(d, 0);
        if (!sw_touch) {
            sw_touch = 1, sw_id = touch_id(d, 0), sw_at = now, sw_far = 0, sw_x0 = x, sw_lo = sw_hi = y;
            sw_bad = click || since(sw_click_at, now) < SWIPE_CLICK_MS;
        }
        if (n != 1 || touch_id(d, 0) != sw_id)
            sw_bad = 1;
        sw_x = x, sw_lo = y < sw_lo ? y : sw_lo, sw_hi = y > sw_hi ? y : sw_hi;
        const int far = x > sw_x0 ? x - sw_x0 : sw_x0 - x;
        if (far + 150 < sw_far) /* it turned back */
            sw_bad = 1;
        sw_far = far > sw_far ? far : sw_far;
        return 0;
    }
    const int ended = sw_touch, bad = sw_bad;
    sw_touch = 0, sw_bad = 0;
    if (!ended || bad)
        return 0;
    const uint32_t took = since(sw_at, now);
    const int dx = sw_x - sw_x0, across = dx < 0 ? -dx : dx;
    if (across < SWIPE_X || (sw_hi - sw_lo) * 3 > across || took < SWIPE_MIN_MS || took > SWIPE_MAX_MS ||
        since(sw_last_at, now) < SWIPE_AGAIN_MS)
        return 0;
    sw_last_at = now;
    return dx > 0 ? 1 : -1;
}

/* what runs on the game's UI thread */
struct radio_entry { /* what AT_RADIO_TUNE takes by value */
    uint64_t station;
    uint32_t token, source, priority;
    uint16_t flags, pad;
};
_Static_assert(sizeof(struct radio_entry) == 24, "the radio's entry");
typedef uint64_t (*radio_player_fn)(uint64_t, int);
typedef void (*radio_next_fn)(void);
typedef void (*radio_tune_fn)(uint64_t, int, struct radio_entry);
typedef uint8_t (*radio_on_fn)(uint64_t);
typedef uint64_t (*radio_stream_fn)(uint64_t);
typedef double (*stream_time_fn)(uint64_t);
typedef void (*lock_fn)(uint64_t);
typedef uint64_t (*text_fn)(uint64_t *, uint32_t, int, void *);

static struct extras_song song;         /* behind song_seq: odd while it is written */
static volatile uint32_t song_seq;
static volatile uint64_t song_until;    /* the card wants it until then */
static struct extras_station shown;     /* behind shown_seq, the same way */
static volatile uint32_t shown_seq;

static void seq_step(volatile uint32_t *seq)
{
    __atomic_add_fetch(seq, 1u, __ATOMIC_SEQ_CST);
}

static uint32_t joaat_add(uint32_t h, uint8_t c)
{
    h += c, h += h << 10;
    return h ^ h >> 6;
}

/* the text's key: joaat of the song's number and a letter, "<id>s" its title, "<id>a" its artist */
static uint32_t song_key(uint32_t id, char letter)
{
    char digits[10];
    uint32_t n = 0, h = 0;
    do
        digits[n++] = (char)('0' + id % 10u), id /= 10u;
    while (id);
    while (n)
        h = joaat_add(h, (uint8_t)digits[--n]);
    h = joaat_add(h, (uint8_t)letter);
    h += h << 3, h ^= h >> 11;
    return h + (h << 15);
}

/* the game's text for key (UTF-8), its ~x~ codes left out, a line break as a space */
static void game_text(uint32_t key, char *out, uint32_t cap)
{
    uint32_t n = 0;
    out[0] = 0;
    if (!key)
        return;
    uint64_t block = 0xffffffff00000000ull; /* the default one; the lookup writes it back */
    ((lock_fn)(uintptr_t)GAME(AT_LOCK))(GAME(AT_TEXT_LOCK));
    const uint64_t o = ((text_fn)(uintptr_t)GAME(AT_TEXT))(&block, key, 0, 0);
    if (POINTER(o) && rd64(o) == GAME(AT_TEXT_VTABLE) && rd64(o + 8) >= 0x100000ull) {
        const volatile char *const s = (const volatile char *)(uintptr_t)rd64(o + 8);
        for (uint32_t i = 0; i < 512u && s[i] && n + 1 < cap; i++) {
            if (s[i] == '~') {
                uint32_t j = i + 1;
                while (j < i + 16u && s[j] && s[j] != '~')
                    j++;
                if (s[j] == '~') {
                    if (j == i + 2 && (s[i + 1] == 'n' || s[i + 1] == 'N') && n && out[n - 1] != ' ')
                        out[n++] = ' ';
                    i = j;
                    continue;
                }
            }
            out[n++] = s[i];
        }
    }
    ((lock_fn)(uintptr_t)GAME(AT_UNLOCK))(GAME(AT_TEXT_LOCK));
    while (n && out[n - 1] == ' ')
        n--;
    if (n + 1 >= cap) /* cut: not inside a character */
        while (n && ((uint8_t)out[n - 1] & 0xc0u) == 0x80u)
            n--;
    if (n && ((uint8_t)out[n - 1] & 0xc0u) == 0xc0u)
        n--;
    out[n] = 0;
}

static uint32_t station_key(uint64_t station)
{
    const uint64_t set = POINTER(station) ? rd64(station + 0x368) : 0;
    return set >= 0x100000ull ? rd32u(set + 8) : 0;
}

/* the song the station plays (the radio wheel's own steps); 0 = none, or one without a text */
static uint32_t station_song(uint64_t station)
{
    uint32_t id = 0;
    ((lock_fn)(uintptr_t)GAME(AT_LOCK))(GAME(AT_RADIO_LOCK));
    const uint64_t s = ((radio_stream_fn)(uintptr_t)GAME(AT_RADIO_STREAM))(station);
    if (POINTER(s)) {
        const uint32_t n = rd32(s + 0xbc);
        const uint64_t marks = rd64(s + 0xc0), table = rd64(s);
        if (n && n < 100000u && marks >= 0x100000ull && POINTER(table)) {
            const double t = ((stream_time_fn)(uintptr_t)rd64(table + 0x90))(s);
            const uint32_t ms = t > 0.0 && t < 4.0e6 ? (uint32_t)(int64_t)(t * 1000.0) : 0;
            if (rd32(marks) <= ms) {
                uint32_t i = 0;
                while (i + 1 < n && rd32(marks + 8ull * (i + 1u)) <= ms)
                    i++;
                id = rd32(marks + 8ull * i + 4u);
            }
        }
    }
    ((lock_fn)(uintptr_t)GAME(AT_UNLOCK))(GAME(AT_RADIO_LOCK));
    return id > 1u ? id : 0;
}

static uint64_t player_of(uint64_t m)
{
    return ((radio_player_fn)(uintptr_t)GAME(AT_RADIO_PLAYER))(m, 1);
}

static void song_look(void)
{
    if (!driving())
        return;
    const uint64_t player = player_of(rd64(GAME(AT_RADIO)));
    const uint64_t station = POINTER(player) ? rd64(player + 0x1c0) : 0;
    if (!POINTER(station))
        return;
    const uint32_t track = station_song(station);
    if (station == song.station && track == song.track && song_seq)
        return;
    static struct extras_song found; /* only this thread */
    found.station = station, found.key = station_key(station), found.track = track;
    game_text(found.key, found.name, sizeof found.name);
    found.title[0] = found.artist[0] = 0;
    if (track) {
        game_text(song_key(track, 's'), found.title, sizeof found.title);
        game_text(song_key(track, 'a'), found.artist, sizeof found.artist);
    }
    seq_step(&song_seq);
    copy(&song, &found, sizeof song);
    seq_step(&song_seq);
}

/* the station k steps on from `from` that "next" would not skip */
static uint64_t station_from(uint64_t m, int32_t n, int32_t from, int32_t way)
{
    for (int32_t k = 1; k < n; k++) {
        const uint64_t station = rd64(m + 0x40 + 8ull * (uint32_t)((from + way * k + n) % n));
        const uint64_t set = POINTER(station) ? rd64(station + 0x368) : 0;
        if (set < 0x100000ull)
            continue;
        const uint32_t f = rd32u(set + 1);
        if ((f & 0x30u) != 0x10u && (f & 0xcu) != 0x4u)
            return station;
    }
    return 0;
}

static void station_change(int32_t way)
{
    struct ng_extras *const w = words();
    if (!driving()) {
        w->radio_why = 3;
        return;
    }
    const uint64_t m = rd64(GAME(AT_RADIO)), player = player_of(m);
    if (!POINTER(player)) {
        w->radio_why = 4;
        return;
    }
    const int32_t n = (int32_t)rd32(m + 0x840);
    const uint64_t is = rd64(player + 0x1c0);
    int32_t at = -1;
    for (int32_t i = 0; is && i < n && i < 256 && at < 0; i++)
        at = rd64(m + 0x40 + 8ull * (uint32_t)i) == is ? i : -1;
    const int on = rd8(player + 0x3d7) == 1 && ((radio_on_fn)(uintptr_t)rd64(rd64(player) + 0x70))(player);
    /* the station it goes to (the change itself can land a frame later); 0 = the radio goes on, the card looks */
    const uint64_t to = on && at >= 0 && n > 1 && n <= 256 ? station_from(m, n, at, way) : 0;
    if (way > 0 || !to) {
        ((radio_next_fn)(uintptr_t)GAME(AT_RADIO_NEXT))();
    } else {
        const struct radio_entry e = { to, 0xffffffffu, 0xffffffffu, 4, 0, 0 };
        ((radio_tune_fn)(uintptr_t)GAME(AT_RADIO_TUNE))(player + 0x290, 1, e);
    }
    w->radio_why = 0;
    count(&w->radio_ran);
    seq_step(&shown_seq);
    shown.station = to, shown.player = player, shown.at = ticks(), shown.key = station_key(to);
    game_text(shown.key, shown.name, sizeof shown.name);
    seq_step(&shown_seq);
}

/* Our own command in the UI's queue. The queue's runner asks each command for its type on the UI's thread: ours does its
 * work then and answers a type nobody handles. The core's memory must stay until it ran: each counts in struct ng_pad's
 * busy, which the stub waits for at the stop, and `settle` gives the runner time to be done with the command after */
enum { RADIO_APP = 0x51ab1e02, RADIO_TYPE = 0x51ab1e01, RADIO_SONG = 2, RADIO_LIVE = 0x50a6 };
static uint64_t radio_table[UI_VTABLE_WORDS];

static uint32_t *radio_run(uint32_t *type, struct ui_command *c)
{
    const uint32_t work = c->request[0], live = c->request[1];
    c->request[0] = c->request[1] = 0; /* asked again: nothing more */
    *type = RADIO_TYPE;
    if (live != RADIO_LIVE)
        return type;
    if (work == RADIO_SONG)
        song_look();
    else
        station_change((int32_t)work);
    __atomic_fetch_sub(&pad_block()->busy, 1u, __ATOMIC_SEQ_CST);
    return type;
}

static void radio_copy(const struct ui_command *c, struct ui_command *to)
{
    if (to)
        copy(to, c, sizeof *to);
}

static void radio_push(int32_t work)
{
    uint32_t why = 0;
    const uint64_t queue = ui_queue(&why);
    words()->radio_why = (uint16_t)why;
    if (!queue)
        return;
    struct ng_pad *const p = pad_block();
    if (!radio_table[0]) {
        for (uint32_t i = UI_VTABLE_WORDS; i-- > 0;)
            radio_table[i] = i == 4 ? (uint64_t)(uintptr_t)radio_run : i == 12 ? (uint64_t)(uintptr_t)radio_copy
                             : rd64(GAME(AT_UI_VTABLE) - 0x18 + 8ull * i);
    }
    struct ui_command c;
    ui_clear(&c);
    c.vtable = (uint64_t)(uintptr_t)&radio_table[3], c.app = RADIO_APP;
    c.request[0] = (uint32_t)work, c.request[1] = RADIO_LIVE;
    p->settle = 3;
    __atomic_fetch_add(&p->busy, 1u, __ATOMIC_SEQ_CST);
    ((ui_push_fn)(uintptr_t)GAME(AT_UI_PUSH))(queue, &c);
}

static void radio(int32_t handle, const uint8_t *d, uint64_t now)
{
    static uint64_t asked;
    const int way = NG_SW(&cfg, radio) ? swipe(handle, d, now) : 0;
    if (way && !tm_open && tm_phase == TM_IDLE && driving()) {
        count(&words()->swipes);
        radio_push(way);
    }
    if (now < song_until && since(asked, now) >= 200u && driving()) {
        asked = now;
        radio_push(RADIO_SONG);
    }
}

/* for the card (core/radio.c), at the flip */
static int read_behind(volatile uint32_t *seq, void *out, const void *in, uint64_t n, uint32_t *got)
{
    const uint32_t s = __atomic_load_n(seq, __ATOMIC_SEQ_CST);
    if (s & 1u)
        return 0;
    copy(out, in, n);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    *got = s;
    return __atomic_load_n(seq, __ATOMIC_SEQ_CST) == s;
}

int extras_station(struct extras_station *out, uint32_t *seq)
{
    return read_behind(&shown_seq, out, &shown, sizeof shown, seq);
}

int extras_song(struct extras_song *out, uint32_t *seq)
{
    return read_behind(&song_seq, out, &song, sizeof song, seq);
}

void extras_song_until(uint64_t t)
{
    song_until = t;
}

uint32_t extras_key(uint64_t station)
{
    return station_key(station);
}

uint64_t extras_playing(uint64_t player)
{
    return POINTER(player) ? rd64(player + 0x1c0) : 0;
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
    radio(handle, d, now);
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
