/* send_tls_test.c - one report over loader/send_tls.c, for tests/host/send_tls_test.py:
 *   send_tls_test <host> <port> <authority.pem or -> <head file> <report> [stop after this many asks of halt()]
 * prints the status and the reason. SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "../../loader/send.h"

const char *ng_send_test_ca;

/* a console with a wrong clock: NG_TEST_CLOCK, seconds since 1970 */
time_t time(time_t *t)
{
    const char *const c = getenv("NG_TEST_CLOCK");
    struct timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    const time_t v = c ? (time_t)atoll(c) : now.tv_sec;
    if (t)
        *t = v;
    return v;
}

static char *slurp(const char *path)
{
    static char b[2][16384];
    static int k;
    FILE *f = fopen(path, "rb");
    if (!f)
        exit(2);
    k ^= 1;
    b[k][fread(b[k], 1, sizeof b[k] - 1, f)] = 0;
    fclose(f);
    return b[k];
}

static int left = -1;
static int halt(void)
{
    return left >= 0 && left-- == 0 ? (left = 0, 1) : 0;
}

int main(int argc, char **argv)
{
    if (argc < 6)
        return 2;
    if (strcmp(argv[3], "-"))
        ng_send_test_ca = slurp(argv[3]);
    const char *const head = slurp(argv[4]);
    if (argc > 6)
        left = atoi(argv[6]);
    const int fd = open(argv[5], O_RDONLY);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) != 0)
        return 2;
    char why[160] = "";
    const int status = ng_send_post(argv[1], atoi(argv[2]), head, fd, (size_t)st.st_size, halt, why, sizeof why);
    close(fd);
    printf("%d %s\n", status, why);
    return 0;
}
