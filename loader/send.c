/* send.c - each report.zip goes to FGNG's developers by itself.
 *
 * What is sent is loader/report.c's bundle as it is, and with it what the relay's line in the channel says: the build,
 * the console's model and firmware, the game's version, the report's number, why for a problem, and a random number this
 * console made for itself once (state/send-id.txt), so that two reports can be told to be of one console. No account, no
 * user name, no id of the console's own.
 *
 * How: when a report is written, a copy goes into the folder outbox/ (ng_send_queue). A thread sends what waits there,
 * the oldest first, and ends; the loader's ticks start it again when something waits and its time has come. So there is
 * no thread while there is nothing to send, and none at all with the setting report_send at 0. Nothing is sent from a
 * game's start until NG is out of it. A console without a network, or a relay that is not there, keeps the reports for later: after 1 minute,
 * then 2, 4 ... up to an hour, and at the loader's next start; a new report is tried at once.
 *
 * The thread touches the network and outbox/ only. The rest of the loader is made for one thread: its files, notes and
 * the black box are left to the ticks (ng_send_news), and what both read is behind one lock, never held over a network
 * call.
 *
 * The order in outbox/: r<number>.zip first, then r<number>.txt with the head's lines. Only a .txt makes a report; the
 * .txt goes first when it was sent.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "report.h"
#include "send.h"

enum { NAME = 16, HEAD = 1536, STACK = 512 << 10 };

static struct {
    pthread_mutex_t lock;
    char dir[128];
    char id[17];          /* 16 hex digits */
    pthread_t thread;
    int started;          /* a thread was started and not joined yet */
    int running, stop, on, held, told, was;
    int waiting, sent, dropped, fails;
    long long next_at, now;
    char last[200];       /* the last thing that happened, for status.txt */
    char news[640];       /* lines for blackbox.txt that nobody took yet */
    struct { char name[NAME]; int n; } faults[NG_SEND_KEEP];
} S = { .lock = PTHREAD_MUTEX_INITIALIZER, .was = -1 };

static void lock(void) { pthread_mutex_lock(&S.lock); }
static void unlock(void) { pthread_mutex_unlock(&S.lock); }

/* --- outbox/ --- */
static void box(char *out, size_t cap, const char *name, const char *end)
{
    snprintf(out, cap, "%s/outbox%s%s%s", S.dir, name[0] ? "/" : "", name, end);
}

/* r and ten digits: a report's name without its ending. `end`: what must follow it, or NULL for one of NG's own three */
static int ours(const char *f, const char *end)
{
    if (f[0] != 'r')
        return 0;
    for (int i = 1; i <= 10; i++)
        if (f[i] < '0' || f[i] > '9')
            return 0;
    return end ? !strcmp(f + 11, end) : !strcmp(f + 11, ".zip") || !strcmp(f + 11, ".txt") || !strcmp(f + 11, ".tmp");
}

static void drop(const char *name)
{
    char p[192];
    box(p, sizeof p, name, ".txt"), unlink(p);
    box(p, sizeof p, name, ".zip"), unlink(p);
}

/* the first report by number after `after` ("" = the first of all) into `name`; returns how many there are after it,
 * and their bytes */
static int look(const char *after, char *name, unsigned long long *bytes)
{
    char p[192];
    int n = 0;
    box(p, sizeof p, "", "");
    DIR *d = opendir(p);
    if (bytes)
        *bytes = 0;
    if (!d)
        return 0;
    char first[NAME] = "";
    for (struct dirent *e; (e = readdir(d));) {
        if (!ours(e->d_name, ".txt"))
            continue;
        char one[NAME];
        memcpy(one, e->d_name, 11), one[11] = 0;
        if (strcmp(one, after) <= 0)
            continue;
        struct stat st;
        box(p, sizeof p, one, ".zip");
        if (stat(p, &st) != 0)
            continue;
        n++;
        if (bytes)
            *bytes += (unsigned long long)st.st_size;
        if (!first[0] || strcmp(one, first) < 0)
            memcpy(first, one, sizeof first);
    }
    closedir(d);
    if (name)
        memcpy(name, first, sizeof first);
    return n;
}

/* NG's own files in outbox/ that are no report: all of them (`all`), or the halves an interrupted write left */
static void sweep(int all)
{
    char p[192], other[192];
    box(p, sizeof p, "", "");
    DIR *d = opendir(p);
    if (!d)
        return;
    for (struct dirent *e; (e = readdir(d));) {
        if (!ours(e->d_name, NULL))
            continue;
        char one[NAME];
        memcpy(one, e->d_name, 11), one[11] = 0;
        const int txt = !strcmp(e->d_name + 11, ".txt"), tmp = !strcmp(e->d_name + 11, ".tmp");
        box(other, sizeof other, one, txt ? ".zip" : ".txt");
        if (all || tmp || access(other, F_OK) != 0) {
            box(p, sizeof p, one, e->d_name + 11);
            unlink(p);
        }
    }
    closedir(d);
}

/* --- small things --- */
/* printable ASCII only, so a value is one line of the head */
static const char *clean(char *out, size_t cap, const char *s)
{
    size_t n = 0;
    for (; s && *s && n + 1 < cap; s++)
        out[n++] = *s >= 0x20 && *s < 0x7f ? *s : '?';
    out[n] = 0;
    return out;
}

/* with the lock held: what happened, for status.txt and for blackbox.txt */
static void say(const char *text)
{
    snprintf(S.last, sizeof S.last, "%s", text);
    const size_t n = strlen(S.news);
    if (n + strlen(text) + 2 < sizeof S.news)
        snprintf(S.news + n, sizeof S.news - n, "%s\n", text);
}

static int write_new(const char *path, const char *text)
{
    const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
        return -1;
    const size_t n = strlen(text);
    const int good = write(fd, text, n) == (ssize_t)n;
    return close(fd) == 0 && good ? 0 : -1;
}

/* this console's random number: made once, kept in state/send-id.txt; without a file to keep it in, a new one at each
 * loader start. "" when the system gives no random numbers */
static void id_load(void)
{
    char p[192], b[32] = "";
    snprintf(p, sizeof p, "%s/state/send-id.txt", S.dir);
    const int fd = open(p, O_RDONLY);
    if (fd >= 0) {
        const ssize_t n = read(fd, b, sizeof b - 1);
        close(fd);
        b[n > 0 ? n : 0] = 0;
        if (strspn(b, "0123456789abcdef") == 16 && (b[16] == '\n' || !b[16])) {
            memcpy(S.id, b, 16), S.id[16] = 0;
            return;
        }
    }
    unsigned char r[8];
    if (ng_send_random(r, sizeof r) != 0)
        return;
    for (int i = 0; i < 8; i++)
        snprintf(S.id + 2 * i, 3, "%02x", r[i]);
    snprintf(b, sizeof b, "%s\n", S.id);
    (void)write_new(p, b);
}

void ng_send_init(const char *dir)
{
    char p[192];
    lock();
    snprintf(S.dir, sizeof S.dir, "%s", dir);
    snprintf(p, sizeof p, "%s/state", S.dir), mkdir(p, 0777);
    box(p, sizeof p, "", ""), mkdir(p, 0777);
    snprintf(p, sizeof p, "%s/state/send-told.txt", S.dir);
    S.told = access(p, F_OK) == 0;
    id_load();
    sweep(0);
    S.waiting = look("", NULL, NULL);
    unlock();
}

/* --- a new report --- */
static int copy(const char *from, const char *to, unsigned long long *bytes)
{
    static char b[64 << 10];
    struct stat st = { 0 };
    const int in = open(from, O_RDONLY);
    if (in < 0)
        return -1;
    if (fstat(in, &st) != 0 || st.st_size <= 0 || (unsigned long long)st.st_size > NG_SEND_MAX_BYTES) {
        *bytes = (unsigned long long)st.st_size;
        close(in);
        return -1;
    }
    *bytes = (unsigned long long)st.st_size;
    const int out = open(to, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    unsigned long long done = 0;
    int good = out >= 0;
    for (ssize_t n; good && (n = read(in, b, sizeof b)) > 0; done += (unsigned long long)n)
        good = write(out, b, (size_t)n) == n;
    close(in);
    if (out >= 0 && close(out) != 0)
        good = 0;
    return good && done == *bytes ? 0 : -1;
}

int ng_send_queue(const char *zip, const struct ng_send_about *a)
{
    char name[NAME], tmp[192], to[192], head[HEAD], v[4][176], text[200];
    unsigned long long bytes = 0;
    lock();
    if (!S.on || !S.id[0]) {
        unlock();
        return 0;
    }
    snprintf(name, sizeof name, "r%010u", a->number);
    const char *const kind = a->kind == NG_REPORT_PROBLEM ? "problem" : a->kind == NG_REPORT_ENDED ? "ok" : "asked";
    int n = snprintf(head, sizeof head, "x-fgng-build: %s\nx-fgng-kind: %s\nx-fgng-number: %u\n",
                     clean(v[0], 61, a->build), kind, a->number);
    if (a->model && a->model[0])
        n += snprintf(head + n, sizeof head - (size_t)n, "x-fgng-model: %s\n", clean(v[1], 21, a->model));
    if (a->firmware)
        n += snprintf(head + n, sizeof head - (size_t)n, "x-fgng-firmware: %x.%02x\n", a->firmware >> 8, a->firmware & 0xff);
    if (a->game && a->game[0])
        n += snprintf(head + n, sizeof head - (size_t)n, "x-fgng-game: %s\n", clean(v[2], 61, a->game));
    if (a->kind == NG_REPORT_PROBLEM && a->why && a->why[0])
        snprintf(head + n, sizeof head - (size_t)n, "x-fgng-why: %s\n", clean(v[3], 161, a->why));
    box(tmp, sizeof tmp, name, ".tmp");
    box(to, sizeof to, name, ".zip");
    drop(name); /* the number again (the count's file was removed): the new one counts */
    int good = copy(zip, tmp, &bytes) == 0 && rename(tmp, to) == 0;
    if (good) {
        box(to, sizeof to, name, ".txt");
        good = write_new(tmp, head) == 0 && rename(tmp, to) == 0;
    }
    if (!good) {
        unlink(tmp);
        drop(name);
        if (bytes > NG_SEND_MAX_BYTES)
            snprintf(text, sizeof text, "report %u is too big to send (%llu KiB): it stays on the console", a->number, bytes >> 10);
        else
            snprintf(text, sizeof text, "report %u could not be put into outbox/: it stays on the console", a->number);
        say(text);
        S.waiting = look("", NULL, NULL);
        unlock();
        return -1;
    }
    char oldest[NAME];
    while ((S.waiting = look("", oldest, &bytes)) > NG_SEND_KEEP || (S.waiting > 1 && bytes > NG_SEND_KEEP_BYTES))
        drop(oldest), S.dropped++;
    S.next_at = 0; /* a new report is tried at once */
    unlock();
    return 1;
}

/* --- the sending thread --- */
static int halt(void)
{
    lock();
    const int h = S.stop || !S.on || S.held;
    unlock();
    return h;
}

enum ng_send_result ng_send_result_of(int status)
{
    if (status >= 200 && status < 300)
        return NG_SENT;
    if (status == 400 || status == 411 || status == 413 || status == 415)
        return NG_SEND_REFUSED; /* this report, always */
    if (status == 500 || status == 502)
        return NG_SEND_FAULT; /* maybe this report, maybe the relay or Discord */
    return NG_SEND_LATER;     /* no network, no relay, not set up yet, too many, busy: nothing to do with the report */
}

long long ng_send_wait_ms(int fails)
{
    return fails < 1 ? 0 : fails > 6 ? 3600000ll : 60000ll << (fails - 1);
}

/* one report: its status, or -1. A report that cannot be read is refused as 400 */
static int send_one(const char *name, char *why, size_t cap, unsigned *kib)
{
    char p[192], lines[HEAD], head[HEAD + 512];
    box(p, sizeof p, name, ".txt");
    int fd = open(p, O_RDONLY);
    if (fd < 0)
        return 400;
    const ssize_t got = read(fd, lines, sizeof lines - 1);
    close(fd);
    lines[got > 0 ? got : 0] = 0;
    box(p, sizeof p, name, ".zip");
    struct stat st;
    fd = open(p, O_RDONLY);
    if (fd < 0)
        return 400;
    if (fstat(fd, &st) != 0 || st.st_size <= 0 || (unsigned long long)st.st_size > NG_SEND_MAX_BYTES) {
        close(fd);
        return 400;
    }
    *kib = (unsigned)(st.st_size >> 10);
    int n = snprintf(head, sizeof head, "POST " NG_SEND_PATH " HTTP/1.1\r\nHost: " NG_SEND_HOST "\r\nUser-Agent: FGNG\r\n"
                     "Connection: close\r\nContent-Type: application/zip\r\nContent-Length: %llu\r\nx-fgng-console: %s\r\n",
                     (unsigned long long)st.st_size, S.id);
    /* only NG's own lines, each cleaned again: the file is on a disk others can write to */
    for (char *l = lines, *e; *l; l = e) {
        e = l + strcspn(l, "\n");
        if (*e)
            *e++ = 0;
        char v[256];
        if (!strncmp(l, "x-fgng-", 7) && strncmp(l, "x-fgng-console", 14) && n + strlen(l) + 5 < sizeof head)
            n += snprintf(head + n, sizeof head - (size_t)n, "%s\r\n", clean(v, sizeof v, l));
    }
    snprintf(head + n, sizeof head - (size_t)n, "\r\n");
    const int status = ng_send_post(NG_SEND_HOST, NG_SEND_PORT, head, fd, (size_t)st.st_size, halt, why, cap);
    close(fd);
    return status;
}

/* with the lock held: once more for this report; 1 = that was the last time */
static int fault(const char *name)
{
    int at = 0;
    for (int i = 0; i < NG_SEND_KEEP; i++) {
        if (!strcmp(S.faults[i].name, name)) {
            at = i;
            break;
        }
        if (S.faults[i].n < S.faults[at].n)
            at = i;
    }
    if (strcmp(S.faults[at].name, name))
        snprintf(S.faults[at].name, NAME, "%s", name), S.faults[at].n = 0;
    return ++S.faults[at].n >= NG_SEND_FAULTS;
}

static void *work(void *none)
{
    char name[NAME], after[NAME] = "", why[160], text[320];
    int later = 0;
    while (!halt() && look(after, name, NULL) > 0) {
        unsigned kib = 0;
        why[0] = 0;
        const int status = send_one(name, why, sizeof why, &kib);
        if (status < 0 && halt())
            break; /* stopped by a game, the setting or the loader's end: no failure of anything */
        const unsigned number = (unsigned)strtoul(name + 1, NULL, 10);
        if (status >= 0)
            snprintf(why, sizeof why, "the relay answered %d", status);
        enum ng_send_result r = ng_send_result_of(status);
        lock();
        if (r == NG_SEND_FAULT && fault(name))
            r = NG_SEND_REFUSED;
        if (r == NG_SENT) {
            drop(name);
            S.sent++, S.fails = 0;
            const time_t t = time(NULL);
            struct tm tm;
            char when[32] = "";
            if (gmtime_r(&t, &tm))
                strftime(when, sizeof when, " %Y-%m-%d %H:%M UTC", &tm);
            snprintf(text, sizeof text, "report %u sent%s, %u KiB", number, when, kib);
        } else if (r == NG_SEND_REFUSED) {
            drop(name);
            S.dropped++;
            snprintf(text, sizeof text, "report %u was not taken (%s): given up", number, why);
        } else {
            later = 1;
            memcpy(after, name, sizeof after);
            snprintf(text, sizeof text, "report %u could not be sent (%s): tried again later", number, why);
        }
        S.waiting = look("", NULL, NULL);
        say(text);
        unlock();
        if (r == NG_SEND_LATER)
            break; /* the next one would fare the same */
    }
    lock();
    if (later) {
        S.fails++;
        S.next_at = S.now + ng_send_wait_ms(S.fails);
    }
    S.waiting = look("", NULL, NULL);
    S.running = 0;
    unlock();
    return none;
}

/* --- the loader's side --- */
static void start(void)
{
    pthread_attr_t a;
    if (S.started)
        pthread_join(S.thread, NULL), S.started = 0; /* it has ended: running is 0 */
    if (pthread_attr_init(&a) != 0)
        return;
    pthread_attr_setstacksize(&a, STACK);
    S.running = 1; /* no other thread there: no lock needed yet */
    S.started = pthread_create(&S.thread, &a, work, NULL) == 0;
    pthread_attr_destroy(&a);
    if (!S.started) {
        S.running = 0;
        S.fails++;
        S.next_at = S.now + ng_send_wait_ms(S.fails);
    }
}

int ng_send_tick(int on, int in_game, long long now_ms)
{
    lock();
    S.on = on != 0, S.held = in_game != 0, S.now = now_ms;
    if (!S.on && S.was != 0) { /* turned off (or off at the start): what waits is not sent later either */
        sweep(1);
        S.waiting = 0, S.fails = 0, S.next_at = 0, S.last[0] = 0;
    }
    S.was = S.on;
    const int tell = S.on && S.id[0] && !S.told;
    const int go = S.on && S.told && !S.held && !S.stop && !S.running && S.waiting > 0 && S.now >= S.next_at;
    unlock();
    if (go)
        start();
    return tell;
}

void ng_send_hold(void)
{
    lock();
    S.held = 1;
    unlock();
}

void ng_send_told(void)
{
    char p[192];
    lock();
    S.told = 1;
    snprintf(p, sizeof p, "%s/state/send-told.txt", S.dir);
    (void)write_new(p, "The player was told once that report.zip is sent to FGNG's developers by itself (report_send).\n");
    unlock();
}

int ng_send_on(void)
{
    lock();
    const int on = S.on && S.told && S.id[0];
    unlock();
    return on;
}

int ng_send_news(char *out, size_t cap)
{
    lock();
    const size_t n = strcspn(S.news, "\n");
    const int some = S.news[0] != 0;
    if (some) {
        snprintf(out, cap, "%.*s", (int)n, S.news);
        memmove(S.news, S.news + n + 1, strlen(S.news + n + 1) + 1);
    }
    unlock();
    return some;
}

int ng_send_status(char *out, size_t cap)
{
    lock();
    int n;
    if (!S.on)
        n = snprintf(out, cap, "send=off (the setting report_send is 0): report.zip stays on the console\n");
    else if (!S.id[0])
        n = snprintf(out, cap, "send=not possible: the system gave no random numbers\n");
    else
        n = snprintf(out, cap, "send=on, as console %.6s: %d sent, %d waiting, %d given up since the loader's start%s%s\n",
                     S.id, S.sent, S.waiting, S.dropped, S.last[0] ? "; " : "", S.last);
    unlock();
    return n < 0 ? 0 : (size_t)n < cap ? n : (int)cap - 1;
}

void ng_send_stop(void)
{
    lock();
    S.stop = 1;
    unlock();
    /* it looks at `stop` every fifth of a second; only the system's search for the relay's address can take longer, and
     * the process ends then with the thread in it */
    for (int i = 0; i < 40; i++) {
        lock();
        const int running = S.running;
        unlock();
        if (!running) {
            if (S.started)
                pthread_join(S.thread, NULL), S.started = 0;
            return;
        }
        usleep(50000);
    }
}
