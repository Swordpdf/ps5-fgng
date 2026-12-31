/* send_tls.c - one HTTPS POST for loader/send.c, with Mbed TLS: the system's own library does not work for a payload.
 *
 * The server's certificate is always checked, with its name, against the authorities compiled in (loader/tls/ca.h).
 * Only the sending thread comes here, one call at a time, so nothing in here is locked. After PS5SX1's
 * installer/src/tls.c and net.c, Copyright (C) 2026 swordpdf.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#ifdef __linux__ /* the test on a PC */
#include <sys/random.h>
#else
#include <sys/sysctl.h>
#endif
#include <time.h>
#include <unistd.h>

#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/error.h"
#include "mbedtls/net_sockets.h" /* its error codes only */
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "psa/crypto.h"

#include "send.h"
#include "tls/ca.h"

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

enum { CONNECT_MS = 15000, IO_MS = 30000, SLICE_MS = 200 };

/* 2026-12-01: this file is newer. A console whose clock says an earlier day has it wrong (never set, as one that was
 * never online), and a certificate "from the future" says nothing then: that one fault is passed over, all the others
 * and the name are still checked */
#define CLOCK_FLOOR 1796083200ll

#ifdef NG_SEND_TEST_CA
extern const char *ng_send_test_ca; /* the test's own authority (tests/host/send_tls_test.c), never in a build for the PS5 */
#endif

int ng_send_random(void *out, size_t n)
{
    unsigned char *p = out;
    while (n) {
        size_t part = n > 256 ? 256 : n, got = part; /* the kernel gives at most 256 at once */
#ifdef __linux__
        const ssize_t r = getrandom(p, part, 0);
        if (r <= 0)
            return -1;
        got = (size_t)r;
#else
        const int mib[2] = { CTL_KERN, KERN_ARND };
        if (sysctl(mib, 2, p, &got, NULL, 0) != 0 || got == 0) {
            const int fd = open("/dev/urandom", O_RDONLY); /* the same generator */
            if (fd < 0)
                return -1;
            const ssize_t r = read(fd, p, part);
            close(fd);
            if (r <= 0)
                return -1;
            got = (size_t)r;
        }
        if (got > part)
            return -1;
#endif
        p += got, n -= got;
    }
    return 0;
}

/* Mbed TLS's only source of random numbers (loader/tls/ng_mbedtls_config.h) */
int mbedtls_hardware_poll(void *none, unsigned char *out, size_t len, size_t *got);
int mbedtls_hardware_poll(void *none, unsigned char *out, size_t len, size_t *got)
{
    (void)none;
    *got = 0;
    if (ng_send_random(out, len) != 0)
        return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
    *got = len;
    return 0;
}

struct line {
    int fd;
    int (*halt)(void); /* NULL once the body is out: the answer is waited for */
};

/* until the socket is ready for `events`: 1, 0 = not within `ms`, -1 = stopped or an error */
static int ready(const struct line *l, short events, int ms)
{
    for (int t = 0; t < ms; t += SLICE_MS) {
        if (l->halt && l->halt())
            return -1;
        struct pollfd p = { l->fd, events, 0 };
        const int r = poll(&p, 1, SLICE_MS);
        if (r > 0)
            return 1;
        if (r < 0 && errno != EINTR)
            return -1;
    }
    return 0;
}

static int out_to(void *ctx, const unsigned char *b, size_t n)
{
    const struct line *l = ctx;
    for (;;) {
        const ssize_t w = send(l->fd, b, n, MSG_NOSIGNAL);
        if (w >= 0)
            return (int)w;
        if (errno == EINTR)
            continue;
        if (errno != EAGAIN && errno != EWOULDBLOCK)
            return MBEDTLS_ERR_NET_SEND_FAILED;
        const int r = ready(l, POLLOUT, IO_MS);
        if (r <= 0)
            return r ? MBEDTLS_ERR_NET_SEND_FAILED : MBEDTLS_ERR_SSL_TIMEOUT;
    }
}

static int in_from(void *ctx, unsigned char *b, size_t n)
{
    const struct line *l = ctx;
    for (;;) {
        const ssize_t r = recv(l->fd, b, n, 0);
        if (r >= 0)
            return (int)r;
        if (errno == EINTR)
            continue;
        if (errno != EAGAIN && errno != EWOULDBLOCK)
            return MBEDTLS_ERR_NET_RECV_FAILED;
        const int k = ready(l, POLLIN, IO_MS);
        if (k <= 0)
            return k ? MBEDTLS_ERR_NET_RECV_FAILED : MBEDTLS_ERR_SSL_TIMEOUT;
    }
}

static int dial(struct line *l, const char *host, int port, char *why, size_t cap)
{
    struct addrinfo want, *all = NULL;
    char p[8];
    memset(&want, 0, sizeof want);
    want.ai_family = AF_INET, want.ai_socktype = SOCK_STREAM, want.ai_protocol = IPPROTO_TCP;
    snprintf(p, sizeof p, "%d", port);
    const int g = getaddrinfo(host, p, &want, &all);
    if (g != 0 || !all) {
        snprintf(why, cap, "no address for %s, error %d: no network, or its name server does not know it", host, g);
        return -1;
    }
    snprintf(why, cap, "no connection to %s", host);
    for (const struct addrinfo *a = all; a && l->fd < 0; a = a->ai_next) {
        l->fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (l->fd < 0)
            continue;
#ifdef SO_NOSIGPIPE
        const int one = 1;
        setsockopt(l->fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
        const int f = fcntl(l->fd, F_GETFL, 0);
        int e = -1;
        socklen_t el = sizeof e;
        if (f >= 0 && fcntl(l->fd, F_SETFL, f | O_NONBLOCK) == 0 &&
            (connect(l->fd, a->ai_addr, a->ai_addrlen) == 0 ||
             (errno == EINPROGRESS && ready(l, POLLOUT, CONNECT_MS) > 0 &&
              getsockopt(l->fd, SOL_SOCKET, SO_ERROR, &e, &el) == 0 && e == 0)))
            break;
        snprintf(why, cap, "no connection to %s (errno %d)", host, e > 0 ? e : errno);
        close(l->fd);
        l->fd = -1;
        if (l->halt && l->halt())
            break;
    }
    freeaddrinfo(all);
    if (l->fd < 0)
        return -1;
    why[0] = 0;
    return 0;
}

static int clock_wrong(void *none, mbedtls_x509_crt *crt, int depth, uint32_t *flags)
{
    (void)none, (void)crt, (void)depth;
    if ((long long)time(NULL) < CLOCK_FLOOR)
        *flags &= ~(uint32_t)MBEDTLS_X509_BADCERT_FUTURE;
    return 0;
}

static int say(char *why, size_t cap, const char *what, int rc)
{
    char t[96];
    mbedtls_strerror(rc, t, sizeof t);
    snprintf(why, cap, "%s: %s", what, t);
    return -1;
}

static int put(mbedtls_ssl_context *ssl, const void *data, size_t n)
{
    const unsigned char *p = data;
    while (n) {
        const int r = mbedtls_ssl_write(ssl, p, n);
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE)
            continue;
        if (r <= 0)
            return r ? r : MBEDTLS_ERR_NET_SEND_FAILED;
        p += r, n -= (size_t)r;
    }
    return 0;
}

/* the answer's first line: its status, or -1 */
static int answer(mbedtls_ssl_context *ssl, char *why, size_t cap)
{
    char b[256];
    size_t n = 0;
    int r = 0;
    while (n < sizeof b - 1 && !memchr(b, '\n', n)) {
        r = mbedtls_ssl_read(ssl, (unsigned char *)b + n, sizeof b - 1 - n);
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE ||
            r == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET)
            continue;
        if (r <= 0)
            break;
        n += (size_t)r;
    }
    b[n] = 0;
    int status;
    if (sscanf(b, "HTTP/1.%*1[01] %3d", &status) == 1 && status >= 100)
        return status;
    if (r < 0)
        return say(why, cap, "no answer", r);
    snprintf(why, cap, "no answer that makes sense");
    return -1;
}

/* everything of one connection, so that one place frees it all */
struct tls {
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context drbg;
    mbedtls_x509_crt ca;
    mbedtls_ssl_config conf;
    mbedtls_ssl_context ssl;
    char part[16 << 10];
};

static int post(struct tls *t, struct line *l, const char *host, int port, const char *head, int fd, size_t len, char *why,
                size_t cap)
{
    int rc = mbedtls_ctr_drbg_seed(&t->drbg, mbedtls_entropy_func, &t->entropy, (const unsigned char *)"FGNG", 4);
    if (rc != 0 || psa_crypto_init() != PSA_SUCCESS)
        return say(why, cap, "no random numbers", rc);
    rc = mbedtls_x509_crt_parse(&t->ca, (const unsigned char *)ng_send_ca, sizeof ng_send_ca);
#ifdef NG_SEND_TEST_CA
    if (ng_send_test_ca)
        rc = mbedtls_x509_crt_parse(&t->ca, (const unsigned char *)ng_send_test_ca, strlen(ng_send_test_ca) + 1);
#endif
    if (rc != 0)
        return say(why, cap, "the list of authorities", rc < 0 ? rc : MBEDTLS_ERR_X509_INVALID_FORMAT);
    rc = mbedtls_ssl_config_defaults(&t->conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
    if (rc != 0)
        return say(why, cap, "TLS", rc);
    mbedtls_ssl_conf_authmode(&t->conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&t->conf, &t->ca, NULL);
    mbedtls_ssl_conf_verify(&t->conf, clock_wrong, NULL);
    mbedtls_ssl_conf_rng(&t->conf, mbedtls_ctr_drbg_random, &t->drbg);
    mbedtls_ssl_conf_min_tls_version(&t->conf, MBEDTLS_SSL_VERSION_TLS1_2);
    if ((rc = mbedtls_ssl_setup(&t->ssl, &t->conf)) != 0 || (rc = mbedtls_ssl_set_hostname(&t->ssl, host)) != 0)
        return say(why, cap, "TLS", rc);
    if (dial(l, host, port, why, cap) != 0)
        return -1;
    mbedtls_ssl_set_bio(&t->ssl, l, out_to, in_from, NULL);
    while ((rc = mbedtls_ssl_handshake(&t->ssl)) == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE)
        ;
    if (rc == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED) {
        const uint32_t f = mbedtls_ssl_get_verify_result(&t->ssl);
        snprintf(why, cap, "the certificate of %s was not accepted (0x%x)%s", host, (unsigned)f,
                 f & (MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE) ? ": is the console's date right?" : "");
        return -1;
    }
    if (rc != 0)
        return say(why, cap, "no secure connection", rc);

    rc = put(&t->ssl, head, strlen(head));
    for (size_t left = len; rc == 0 && left;) {
        if (l->halt && l->halt()) {
            snprintf(why, cap, "stopped");
            return -1;
        }
        const ssize_t n = read(fd, t->part, left < sizeof t->part ? left : sizeof t->part);
        if (n <= 0) {
            snprintf(why, cap, "the report could not be read");
            return -1;
        }
        rc = put(&t->ssl, t->part, (size_t)n);
        left -= (size_t)n;
    }
    if (rc == 0)
        l->halt = NULL; /* all of it is out: stopped now, it would be sent twice */
    else if (l->halt && l->halt())
        return say(why, cap, "stopped", rc);
    /* also after a failed write: a server that refuses early says why before it closes */
    const int status = answer(&t->ssl, why, cap);
    if (status < 0 && rc != 0)
        return say(why, cap, "it could not be sent", rc);
    if (status > 0)
        (void)mbedtls_ssl_close_notify(&t->ssl);
    return status;
}

int ng_send_post(const char *host, int port, const char *head, int fd, size_t len, int (*halt)(void), char *why,
                 size_t why_cap)
{
    struct tls *t = calloc(1, sizeof *t);
    if (!t) {
        snprintf(why, why_cap, "no memory");
        return -1;
    }
    struct line l = { -1, halt };
    mbedtls_entropy_init(&t->entropy);
    mbedtls_ctr_drbg_init(&t->drbg);
    mbedtls_x509_crt_init(&t->ca);
    mbedtls_ssl_config_init(&t->conf);
    mbedtls_ssl_init(&t->ssl);
    const int status = post(t, &l, host, port, head, fd, len, why, why_cap);
    if (l.fd >= 0)
        close(l.fd);
    mbedtls_ssl_free(&t->ssl);
    mbedtls_ssl_config_free(&t->conf);
    mbedtls_x509_crt_free(&t->ca);
    mbedtls_ctr_drbg_free(&t->drbg);
    mbedtls_entropy_free(&t->entropy);
    mbedtls_psa_crypto_free();
    free(t);
    return status;
}
