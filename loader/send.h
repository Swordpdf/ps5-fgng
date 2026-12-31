/* send.h - each report.zip goes to FGNG's developers by itself (loader/send.c, loader/send_tls.c).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef NG_SEND_H
#define NG_SEND_H

#include <stddef.h>

/* the relay (tools/log-relay): it posts a report to the channel for the reports. The channel's own address is a secret
 * of the relay and in no file here */
#define NG_SEND_HOST "fgng-logs.ps5sx2.workers.dev"
#define NG_SEND_PORT 443
#define NG_SEND_PATH "/v1/reports"

#define NG_SEND_MAX_BYTES (8u << 20)   /* a bigger report.zip stays on the console (the relay's limit too) */
#define NG_SEND_KEEP 10                /* reports that wait: the oldest go first when there are more */
#define NG_SEND_KEEP_BYTES (24u << 20) /* ... or when they are bigger than this together */
#define NG_SEND_FAULTS 6               /* a report the relay could not hand on this often is given up */

/* what the relay's line in the channel says of a report */
struct ng_send_about {
    const char *build, *model, *game, *why; /* why: for a problem; any may be NULL */
    int kind;                               /* loader/report.h NG_REPORT_... */
    unsigned firmware, number;              /* 0x1300 = 13.00; the report's number */
};

/* once, at the loader's start: `dir` is NG's folder. Reads what waits from before */
void ng_send_init(const char *dir);

/* a copy of the report `zip` into the outbox: 1 = it waits to be sent, 0 = the setting is off, -1 = it cannot be (too
 * big, or no room). Nothing is sent from here */
int ng_send_queue(const char *zip, const struct ng_send_about *about);

/* at each of the loader's ticks. `on`: the setting report_send (0: what waits is removed). `in_game`: NG is in a game:
 * nothing is sent, and a report on its way is stopped and sent again later. Starts the sending thread when something
 * waits and its time has come. Returns 1 while the player has not been told yet that reports are sent (then nothing is
 * sent): tell them, then ng_send_told */
int ng_send_tick(int on, int in_game, long long now_ms);
void ng_send_told(void);

/* a game starts: as in_game from now on, until the next ng_send_tick says otherwise */
void ng_send_hold(void);

/* 1 = reports are sent (the setting is on and the player was told) */
int ng_send_on(void);

/* the next line for blackbox.txt about what the sending thread did: 1, or 0 when there is none. The thread itself writes
 * none of NG's files */
int ng_send_news(char *out, size_t cap);

/* the line send= for status.txt; returns its length */
int ng_send_status(char *out, size_t cap);

/* before the loader ends: a report on its way is stopped (it is sent at the next start) */
void ng_send_stop(void);

/* --- the pieces, for loader/send.c and its test --- */

/* one POST over TLS (loader/send_tls.c), with the server's certificate checked: `head` is the whole head with its empty
 * line, the body is `len` bytes of the open file `fd`. halt() is asked all the time until the body is out: not 0 stops
 * it. Returns the answer's HTTP status, or -1 with the reason in `why` */
int ng_send_post(const char *host, int port, const char *head, int fd, size_t len, int (*halt)(void), char *why,
                 size_t why_cap);

/* `n` random bytes of the system's own generator; 0, or -1 (never weaker ones instead) */
int ng_send_random(void *out, size_t n);

/* what an answer means for the report */
enum ng_send_result { NG_SENT, NG_SEND_LATER, NG_SEND_FAULT, NG_SEND_REFUSED };
enum ng_send_result ng_send_result_of(int status);

/* the wait before the next try after `fails` failed ones in a row: 1 minute, doubled each time, an hour at most */
long long ng_send_wait_ms(int fails);

#endif
