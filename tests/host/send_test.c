/* send_test.c - the outbox and the sending thread of loader/send.c, with a made-up network. The made-up ng_send_post keeps
 * what it is given; the real one is tests/host/send_tls_test.c's. Usage: send_test <a folder for its files>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../../loader/report.h"
#include "../../loader/send.h"

static int failed;
#define EXPECT(c) do { if (!(c)) failed++, printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #c); } while (0)

/* --- the made-up network --- */
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int answer = 201, posts, hang, in_post;
static char head[4096], body[64], order[256];
int ng_send_post(const char *host, int port, const char *h, int fd, size_t len, int (*halt)(void), char *why, size_t cap)
{
    pthread_mutex_lock(&lock);
    EXPECT(!strcmp(host, NG_SEND_HOST) && port == 443);
    posts++, in_post = 1;
    snprintf(head, sizeof head, "%s", h);
    memset(body, 0, sizeof body);
    EXPECT(read(fd, body, sizeof body - 1) >= 0 && len > 0);
    const char *const n = strstr(h, "x-fgng-number: ");
    snprintf(order + strlen(order), sizeof order - strlen(order), "%d ", n ? atoi(n + 15) : -1);
    const int a = answer, wait = hang;
    pthread_mutex_unlock(&lock);
    while (wait && !halt())
        usleep(1000);
    pthread_mutex_lock(&lock);
    in_post = 0;
    pthread_mutex_unlock(&lock);
    if (wait || a < 0)
        snprintf(why, cap, wait ? "stopped" : "no address for the relay");
    return wait ? -1 : a;
}
static int no_random;
int ng_send_random(void *out, size_t n)
{
    static unsigned char next = 0x10;
    for (size_t i = 0; i < n; i++)
        ((unsigned char *)out)[i] = next++;
    return no_random ? -1 : 0;
}

/* --- the loader's side --- */
static char dir[256];
static long long now = 1000;
static int on = 1, in_game;
static const char *path(const char *f)
{
    static char p[2][400];
    static int k;
    k ^= 1;
    snprintf(p[k], sizeof p[k], "%s/%s", dir, f);
    return p[k];
}
static void put(const char *f, const char *text, size_t size)
{
    const int fd = open(path(f), O_WRONLY | O_CREAT | O_TRUNC, 0666);
    EXPECT(fd >= 0 && write(fd, text, strlen(text)) == (ssize_t)strlen(text));
    if (size)
        EXPECT(ftruncate(fd, (off_t)size) == 0);
    close(fd);
}
static int files(void)
{
    int n = 0;
    DIR *d = opendir(path("outbox"));
    for (struct dirent *e; d && (e = readdir(d));)
        n += e->d_name[0] != '.';
    if (d)
        closedir(d);
    return n;
}
static const char *status(void)
{
    static char s[600];
    EXPECT(ng_send_status(s, sizeof s) == (int)strlen(s) && s[strlen(s) - 1] == '\n');
    return s;
}
static int busy(void)
{
    pthread_mutex_lock(&lock);
    const int b = in_post;
    pthread_mutex_unlock(&lock);
    return b;
}
/* a tick, and time for the thread to do its pass and end */
static void ticks(int n)
{
    for (int i = 0; i < n; i++) {
        (void)ng_send_tick(on, in_game, now);
        usleep(20000);
    }
}
static int queue(unsigned number, int kind, const char *why)
{
    char text[32];
    snprintf(text, sizeof text, "PK zip %u", number);
    put("report.zip", text, 0);
    const struct ng_send_about a = { "1.0.1, release build", "PS5 Pro", "PPSA38500 01.003.001", why, kind, 0x1300, number };
    return ng_send_queue(path("report.zip"), &a);
}
static int news(const char *part)
{
    char b[400];
    int found = 0;
    while (ng_send_news(b, sizeof b))
        found |= strstr(b, part) != NULL && !strchr(b, '\n');
    return found;
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    snprintf(dir, sizeof dir, "%s/run-%d", argv[1], (int)getpid());
    mkdir(argv[1], 0777), mkdir(dir, 0777);

    EXPECT(ng_send_result_of(201) == NG_SENT && ng_send_result_of(400) == NG_SEND_REFUSED && ng_send_result_of(413) == NG_SEND_REFUSED &&
           ng_send_result_of(502) == NG_SEND_FAULT && ng_send_result_of(503) == NG_SEND_LATER && ng_send_result_of(404) == NG_SEND_LATER &&
           ng_send_result_of(429) == NG_SEND_LATER && ng_send_result_of(403) == NG_SEND_LATER && ng_send_result_of(-1) == NG_SEND_LATER);
    EXPECT(ng_send_wait_ms(0) == 0 && ng_send_wait_ms(1) == 60000 && ng_send_wait_ms(2) == 120000 && ng_send_wait_ms(6) == 1920000 &&
           ng_send_wait_ms(7) == 3600000 && ng_send_wait_ms(1000) == 3600000);

    /* what an interrupted write left goes, a report that waits stays, and so does a file that is not NG's */
    mkdir(path("outbox"), 0777);
    put("outbox/r0000000001.zip", "x", 0), put("outbox/r0000000002.txt", "x", 0), put("outbox/r0000000003.tmp", "x", 0);
    put("outbox/mine.txt", "x", 0);
    ng_send_init(dir);
    EXPECT(files() == 1 && access(path("outbox/mine.txt"), F_OK) == 0);
    unlink(path("outbox/mine.txt"));
    char id[64] = "";
    FILE *f = fopen(path("state/send-id.txt"), "r");
    EXPECT(f && fgets(id, sizeof id, f) && !strcmp(id, "1011121314151617\n"));
    if (f)
        fclose(f);

    /* nothing before the setting was read, nothing sent before the player was told */
    EXPECT(queue(1, NG_REPORT_ENDED, NULL) == 0 && files() == 0);
    EXPECT(ng_send_tick(1, 0, now) == 1 && !ng_send_on());
    EXPECT(queue(1, NG_REPORT_ENDED, NULL) == 1 && files() == 2);
    EXPECT(ng_send_tick(1, 0, now) == 1);
    usleep(50000);
    EXPECT(posts == 0 && files() == 2);
    ng_send_told();
    EXPECT(ng_send_on() && access(path("state/send-told.txt"), F_OK) == 0);
    EXPECT(ng_send_tick(1, 0, now) == 0);
    usleep(50000);
    EXPECT(posts == 1 && files() == 0 && !strcmp(body, "PK zip 1"));
    EXPECT(!strcmp(head, "POST /v1/reports HTTP/1.1\r\nHost: " NG_SEND_HOST "\r\nUser-Agent: FGNG\r\nConnection: close\r\n"
                         "Content-Type: application/zip\r\nContent-Length: 8\r\nx-fgng-console: 1011121314151617\r\n"
                         "x-fgng-build: 1.0.1, release build\r\nx-fgng-kind: ok\r\nx-fgng-number: 1\r\nx-fgng-model: PS5 Pro\r\n"
                         "x-fgng-firmware: 13.00\r\nx-fgng-game: PPSA38500 01.003.001\r\n\r\n"));
    EXPECT(news("report 1 sent") && !news(""));
    EXPECT(strstr(status(), "send=on, as console 101112: 1 sent, 0 waiting, 0 given up") && !strstr(status(), id));
    EXPECT(access(path("report.zip"), F_OK) == 0); /* the console keeps its own */

    /* never in a game; then the oldest first */
    in_game = 1, ticks(1), order[0] = 0;
    EXPECT(queue(12, NG_REPORT_ASKED, "not said") == 1 && queue(9, NG_REPORT_PROBLEM, "two\nlines\r\nx-fgng-console: 0 \x81") == 1);
    ticks(3);
    EXPECT(posts == 1 && files() == 4 && strstr(status(), "2 waiting"));
    in_game = 0, ticks(2);
    EXPECT(posts == 3 && files() == 0 && !strcmp(order, "9 12 ") && strstr(head, "kind: asked\r\n") && !strstr(head, "why"));
    in_game = 1, ticks(1), queue(13, NG_REPORT_PROBLEM, "two\nlines\r\nx-fgng-console: 0 \x81"), in_game = 0, ticks(2);
    EXPECT(strstr(head, "kind: problem\r\n") && strstr(head, "x-fgng-why: two?lines??x-fgng-console: 0 ?\r\n\r\n"));

    /* a head's file that somebody else wrote: only NG's lines, no second console, no line of its own making */
    in_game = 1, ticks(1), queue(14, NG_REPORT_ENDED, NULL);
    put("outbox/r0000000014.txt", "x-fgng-build: a\rHost: b\nHost: evil\nx-fgng-console: 0000000000000000\n\nx-fgng-kind: ok", 0);
    in_game = 0, ticks(2);
    EXPECT(strstr(head, "x-fgng-console: 1011121314151617\r\nx-fgng-build: a?Host: b\r\nx-fgng-kind: ok\r\n\r\n") && !strstr(head, "evil") && !strstr(head, "0000000000000000"));

    /* a game that starts while one is on its way stops it, and that is no failure */
    hang = 1, order[0] = 0, queue(20, NG_REPORT_ENDED, NULL), ticks(1);
    EXPECT(busy());
    in_game = 1, ticks(3);
    EXPECT(!busy() && files() == 2);
    /* and so does its start, before NG is in it */
    in_game = 0, ticks(1);
    EXPECT(busy());
    ng_send_hold(), usleep(20000);
    EXPECT(!busy() && files() == 2);
    hang = 0, ticks(2);
    EXPECT(files() == 0 && !strcmp(order, "20 20 20 "));
    (void)news("");

    /* no network: kept, and asked again after one minute, then two; a new report is tried at once */
    answer = -1, posts = 0, queue(21, NG_REPORT_ENDED, NULL), queue(22, NG_REPORT_ENDED, NULL), ticks(4);
    EXPECT(posts == 1 && files() == 4 && news("report 21 could not be sent (no address for the relay): tried again later"));
    now += 59000, ticks(2);
    EXPECT(posts == 1);
    now += 1000, ticks(4);
    EXPECT(posts == 2);
    now += 119000, ticks(2);
    EXPECT(posts == 2);
    queue(23, NG_REPORT_ENDED, NULL), ticks(4);
    EXPECT(posts == 3);
    answer = 503, now += 3600000, ticks(3);
    EXPECT(posts == 4 && files() == 6 && news("report 21 could not be sent (the relay answered 503): tried again later"));
    answer = 201, now += 3600000, order[0] = 0, ticks(3);
    EXPECT(files() == 0 && !strcmp(order, "21 22 23 "));

    /* one the relay never takes is given up at once, one it cannot hand on after six times, and others pass it */
    answer = 400, queue(30, NG_REPORT_ENDED, NULL), ticks(2);
    EXPECT(files() == 0 && news("report 30 was not taken (the relay answered 400): given up"));
    answer = 502, posts = 0, queue(31, NG_REPORT_ENDED, NULL), queue(32, NG_REPORT_ENDED, NULL), ticks(2);
    EXPECT(posts == 2 && files() == 4);
    for (int i = 0; i < 4; i++)
        now += 3600000, ticks(2);
    EXPECT(posts == 10 && files() == 4);
    now += 3600000, ticks(2);
    EXPECT(posts == 12 && files() == 0);
    now += 3600000, answer = 201, ticks(2);
    EXPECT(posts == 12);

    /* at most ten wait, and at most 24 MiB; one of more than 8 MiB is not taken, nor an empty one or none */
    in_game = 1, ticks(1);
    for (unsigned i = 40; i < 53; i++)
        EXPECT(queue(i, NG_REPORT_ENDED, NULL) == 1);
    EXPECT(files() == 20 && access(path("outbox/r0000000042.zip"), F_OK) != 0 && access(path("outbox/r0000000043.zip"), F_OK) == 0);
    const struct ng_send_about big = { "b", "", "", "", NG_REPORT_ENDED, 0, 60 };
    put("report.zip", "PK", NG_SEND_MAX_BYTES);
    EXPECT(ng_send_queue(path("report.zip"), &big) == 1);
    put("report.zip", "PK", NG_SEND_MAX_BYTES + 1);
    struct ng_send_about more = big;
    more.number = 61;
    (void)news("");
    EXPECT(ng_send_queue(path("report.zip"), &more) == -1 && files() == 20 && news("report 61 is too big to send (8192 KiB)"));
    put("report.zip", "", 0);
    EXPECT(ng_send_queue(path("report.zip"), &more) == -1);
    unlink(path("report.zip"));
    EXPECT(ng_send_queue(path("report.zip"), &more) == -1 && files() == 20);
    for (more.number = 62; more.number < 66; more.number++) {
        put("report.zip", "PK", NG_SEND_MAX_BYTES);
        EXPECT(ng_send_queue(path("report.zip"), &more) == 1);
    }
    EXPECT(files() == 6 && access(path("outbox/r0000000063.zip"), F_OK) == 0);

    /* the same number again: the new one */
    queue(65, NG_REPORT_ASKED, NULL);
    in_game = 0, order[0] = 0, ticks(3);
    EXPECT(files() == 0 && !strcmp(order, "63 64 65 ") && !strcmp(body, "PK zip 65"));

    /* turned off: what waits is gone and nothing more is kept; on again: no second notice */
    in_game = 1, ticks(1), queue(70, NG_REPORT_ENDED, NULL), posts = 0;
    put("outbox/mine.txt", "x", 0);
    on = 0, in_game = 0, ticks(3);
    EXPECT(posts == 0 && files() == 1 && !ng_send_on() && !strncmp(status(), "send=off", 8));
    unlink(path("outbox/mine.txt"));
    EXPECT(queue(71, NG_REPORT_PROBLEM, "x") == 0 && files() == 0);
    on = 1;
    EXPECT(ng_send_tick(1, 0, now) == 0);
    /* turned off while one is on its way */
    hang = 1, queue(72, NG_REPORT_ENDED, NULL), ticks(1);
    EXPECT(busy());
    on = 0, ticks(3);
    EXPECT(!busy() && files() == 0);
    on = 1, ticks(1);

    /* the loader ends with one on its way: stopped, and there at the next start */
    queue(73, NG_REPORT_ENDED, NULL), ticks(1);
    EXPECT(busy());
    ng_send_stop();
    EXPECT(!busy() && files() == 2);
    posts = 0, hang = 0, ticks(2);
    EXPECT(posts == 0);
    ng_send_init(dir);
    EXPECT(strstr(status(), "as console 101112") && strstr(status(), "1 waiting"));

    char cmd[600]; /* its own folder of this run */
    snprintf(cmd, sizeof cmd, "%s", dir);
    ng_send_tick(0, 0, now);
    EXPECT(files() == 0);
    unlink(path("state/send-id.txt")), unlink(path("state/send-told.txt")), unlink(path("report.zip"));
    rmdir(path("state")), rmdir(path("outbox"));
    EXPECT(rmdir(cmd) == 0);

    printf(failed ? "send_test: %d FAILED\n" : "send_test ok\n", failed);
    return failed != 0;
}
