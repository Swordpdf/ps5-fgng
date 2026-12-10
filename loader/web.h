/* web.h - see web.c. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef NG_LOADER_WEB_H
#define NG_LOADER_WEB_H

#include <stddef.h>
#include <stdint.h>

#include "../common/ng_switch.h"
#include "../common/ng_webqr.h"

/* the page (web/index.html with the settings table in it, tools/gen_webui.py), gzip: a file of each build */
extern const unsigned char ng_webui_gz[];
extern const unsigned ng_webui_gz_len;

#define NG_WEB_REQ_MAX  1536u /* a request's head: longer ones are refused */
#define NG_WEB_OUT_MAX  4096u /* an answer made here (the settings as JSON), and a file's piece */
#define NG_WEB_CLIENTS  4u
#define NG_WEB_KEY_LEN  6u
#define NG_WEB_TRIES    5u     /* wrong codes in a row before the lock */
#define NG_WEB_LOCK_MS  60000  /* then no code is taken for this long */

/* the loader's side (tests/host/web_test.c brings its own) */
struct ng_web_host {
    const char *dir;      /* NG's folder: web-key.txt (the page's code), web.txt (the address, for the player),
                           * settings.txt, status.txt and report.zip in it */
    const char *version, *flavour;
    /* NG's start-screen mark, the sunset picture as the text pass gets it (tools/gen_sunset.py, core/text.h
     * TEXT_PICTURE_*): the page draws it as its logo. The loader has it inside the core's image (ng_web_picture):
     * nothing is carried twice. NULL = none, the page then writes the mark as text */
    const unsigned char *picture;
    unsigned picture_len;
    int (*load)(struct ng_cfg *cfg); /* settings.txt as the loader reads it now, the preset applied */
    /* JSON members about the game now, each followed by a comma, for example "game":"running", ; what snprintf
     * returns. May be NULL */
    int (*live)(char *out, size_t cap);
    long long (*now_ms)(void);
    void (*random)(void *out, size_t n);
};

/* --- the server --- */
/* Listen on `port` (the setting web_port). 0 = listening, or -1: asked again by itself every few seconds (the port
 * may be an older loader's for a moment). Nothing blocks: the sockets are served from ng_web_wait and ng_web_poll */
int ng_web_start(const struct ng_web_host *host, int port);
void ng_web_stop(void);    /* every socket closed: nothing listens */
int ng_web_on(void);       /* 1 = started (listening or still asking for its port) */
/* A nap of `ms`, as usleep, the page's clients served meanwhile; without a server usleep itself */
void ng_web_wait(unsigned ms);
void ng_web_poll(void);    /* what is there now, no wait */
unsigned ng_web_opens(void); /* pages given to a browser that came with the right code (the QR code's address) */
int ng_web_changed(void);    /* 1 = the page set a setting since this was last asked: the loader reads its settings anew */
/* The page's address for the screen (common/ng_webqr.h): the block as the core gets it; magic 0 while nothing listens
 * or the console's address is not known. seq changes when the address or the code does. frames is left alone */
void ng_web_qr(struct ng_webqr *out);
/* status.txt's line; what snprintf returns. Neither the address nor the code: status.txt goes into a tester's report */
int ng_web_status(char *out, size_t cap);

/* --- the setting web_qr's own end (loader/main.c web_tick) ---
 * The core lays the card out only while the game's Settings menu is open (core/text.c qr_step), as long as web_qr is
 * 1. The loader puts web_qr back to 0 by itself when the menu was left: NG_WEB_QR_LEFT_MS after the game's Settings
 * menu closed (common/ng_webqr.h menu, by the game's row pool), once it was seen open since web_qr came on; where that
 * is not known, NG_WEB_QR_LEFT_MS after the core's count of the frames it laid the card out on last moved. At once
 * when there is no address to show. Nothing else ends it: the owner turns it off in the menu, or leaves the menu (until
 * 2026-12-10 also a scan and 90 s did, and the menu's row still said On over a card that was gone) */
#define NG_WEB_QR_LEFT_MS 2000
enum ng_web_qr_end { NG_WEB_QR_KEEP, NG_WEB_QR_LEFT, NG_WEB_QR_NO_ADDR, NG_WEB_QR_ENDS };
struct ng_web_qr_watch {
    long long since;     /* when web_qr was seen on (ms, never 0); 0 = off, or put back to 0 since */
    long long laid_at;   /* when the core's count last moved since then (ms, never 0); 0 = not since then */
    long long closed_at; /* when the menu was first seen closed after it was open (ms, never 0); 0 = open or not seen */
    uint32_t laid;       /* the core's count then */
    int open_seen;       /* the menu was seen open since web_qr came on */
    unsigned ends[NG_WEB_QR_ENDS]; /* how often it was put back to 0 in this game, by reason (status.txt) */
};
/* One tick. on: the setting web_qr now; now: ms; frames: the core's count; menu: NG_WEBQR_MENU_*; addr: 1 = the block
 * has an address. NG_WEB_QR_KEEP while web_qr may stay as it is (always while it is 0), else why it goes back to 0 now:
 * the caller writes the 0 into settings.txt and, once it is there, calls ng_web_qr_ended */
enum ng_web_qr_end ng_web_qr_watch(struct ng_web_qr_watch *w, int on, long long now, uint32_t frames, unsigned menu, int addr);
void ng_web_qr_ended(struct ng_web_qr_watch *w, enum ng_web_qr_end why);

/* The game's Settings menu as the loader keeps it in the game's block (common/ng_webqr.h menu and menu_beat), one
 * look at the game's row pool at a time (loader/inject.c, 25 a second): open 1 open, 0 closed, -1 not readable; on 0
 * when web_qr is 0. Returns 1 when menu and beat are to be written into the game. A closed menu at once (the card never
 * stays over the game); a pool that cannot be read keeps the last answer for NG_WEB_MENU_FAILS looks, then not known;
 * an open menu changes its beat each NG_WEB_MENU_BEAT_LOOKS looks */
#define NG_WEB_MENU_FAILS      25
#define NG_WEB_MENU_BEAT_LOOKS 5
struct ng_web_menu {
    uint8_t menu, beat; /* as written into the game */
    unsigned fails;     /* looks in a row that could not read the pool */
    unsigned looks;     /* looks since the beat last changed */
};
int ng_web_menu_look(struct ng_web_menu *m, int on, int open);

/* --- the pieces, apart from the sockets (tests/host/web_test.c) --- */
enum { NG_WEB_GET, NG_WEB_POST, NG_WEB_OTHER };
struct ng_web_req {
    int method;
    int gzip;       /* 1 = the client takes gzip */
    char path[24];  /* without the query; "" = one this server has no answer for */
    char key[8];    /* k=: the page's code; "" = none, or not 6 digits */
    char name[40];  /* name=: a setting; "" = none, or not a name */
    char value[16]; /* value=: a number; "" = none, or not a number */
};
/* A request's head. 1 = whole and read into q; 0 = not whole yet; -1 = not a request (or NG_WEB_REQ_MAX bytes without
 * its end) */
int ng_web_parse(const char *buf, unsigned len, struct ng_web_req *q);
/* The settings as JSON: {"version":..,"build":..,"auth":a,<live>"s":{"<name>":[value,by preset],..}}. DEBUG settings
 * only in the debug build. Returns the length, or -1 when cap is too small */
int ng_web_state(char *out, size_t cap, const struct ng_cfg *cfg, int auth, const char *version, const char *flavour,
                 const char *live);
/* One setting from the page: 0 = name and value are one of this build's settings and in its range (*number the
 * value), else the reason as text in *why */
int ng_web_check(const char *name, const char *value, int *number, const char **why);
/* The sunset picture inside the core's image `img`: its head (the magic, the size `size` = width | height << 16, at
 * most 256 colours, a zero word) with `bytes` bytes from it inside the image. NULL when it is not there, or there
 * more than once */
const unsigned char *ng_web_picture(const unsigned char *img, unsigned len, uint32_t magic, uint32_t size, unsigned bytes);
/* The text of the QR code: http://<addr>/?k=<code>. Returns its length, 0 when it does not fit cap */
unsigned ng_web_url(char *out, size_t cap, const char *addr, const char *code);

#endif
