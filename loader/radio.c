/* radio.c - see radio.h. SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The stations' pictures are the player's own files (krismodh's tools/radio_logos.py takes them from the player's copy of
 * the game); this turns each into the form NG's text layer draws: 256 colours, the corners round, its shadow beside it.
 */
#include "radio.h"

#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define SIDE ((int)NG_RADIO_LOGO_SIDE)
#define OUT  ((int)NG_RADIO_PIC_SIDE)
#define N    (OUT * OUT)
#define CORNER 20.0f

extern const unsigned char ng_radio_font[], ng_radio_font_licence[];
extern const unsigned ng_radio_font_len, ng_radio_font_licence_len;

/* how much of a texel at x, y lies inside the rounded square, 0 to 1 */
static float inside(float x, float y)
{
    const float half = (float)SIDE * 0.5f, r = half - CORNER;
    const float dx = fabsf(x + 0.5f - half) - r, dy = fabsf(y + 0.5f - half) - r;
    const float ox = dx > 0.0f ? dx : 0.0f, oy = dy > 0.0f ? dy : 0.0f;
    const float d = sqrtf(ox * ox + oy * oy) + fminf(fmaxf(dx, dy), 0.0f) - CORNER;
    return d <= -0.5f ? 1.0f : d >= 0.5f ? 0.0f : 0.5f - d;
}

struct box {
    int from, n;
};

static int channel; /* qsort's */
static const uint8_t (*texel)[4];
static int by_channel(const void *a, const void *b)
{
    return (int)texel[*(const uint16_t *)a][channel] - (int)texel[*(const uint16_t *)b][channel];
}

/* the widest channel of a box and its spread */
static int widest(const uint16_t *order, const struct box *b, int *spread)
{
    int lo[4] = { 255, 255, 255, 255 }, hi[4] = { 0, 0, 0, 0 }, best = 0;
    for (int i = b->from; i < b->from + b->n; i++)
        for (int c = 0; c < 4; c++) {
            const int v = texel[order[i]][c];
            lo[c] = v < lo[c] ? v : lo[c], hi[c] = v > hi[c] ? v : hi[c];
        }
    for (int c = 1; c < 4; c++)
        if (hi[c] - lo[c] > hi[best] - lo[best])
            best = c;
    *spread = hi[best] - lo[best];
    return best;
}

void ng_radio_pic(const uint8_t *rgba, uint8_t *pic)
{
    static uint8_t px[N][4];
    static uint16_t order[N];
    int n = 0;
    for (int y = 0; y < OUT; y++)
        for (int x = 0; x < OUT; x++) {
            uint8_t *const p = px[y * OUT + x];
            /* the shadow: two of the square, 2 right and 3 down, and 5 and 6 */
            const float s = 1.0f - (1.0f - 0.26f * inside((float)x - 2.0f, (float)y - 3.0f)) *
                                       (1.0f - 0.16f * inside((float)x - 5.0f, (float)y - 6.0f));
            float a = 0.0f, c[3] = { 0.0f, 0.0f, 0.0f };
            if (x < SIDE && y < SIDE) {
                const uint8_t *const q = rgba + (y * SIDE + x) * 4;
                a = (float)q[3] / 255.0f * inside((float)x, (float)y);
                for (int k = 0; k < 3; k++)
                    c[k] = (float)q[k] * a;
            }
            for (int k = 0; k < 3; k++)
                p[k] = (uint8_t)(c[k] + 0.5f);
            p[3] = (uint8_t)((a + (1.0f - a) * s) * 255.0f + 0.5f);
            if (p[3])
                order[n++] = (uint16_t)(y * OUT + x);
        }
    memset(pic, 0, NG_RADIO_PIC_BYTES); /* colour 0: nothing */
    if (!n)
        return;
    /* median cut into 255 boxes */
    texel = (const uint8_t (*)[4])px;
    static struct box box[255];
    static int spread[255], chan[255];
    int boxes = 1;
    box[0] = (struct box){ 0, n };
    chan[0] = widest(order, &box[0], &spread[0]);
    while (boxes < 255) {
        int best = -1;
        double most = 0.0;
        for (int i = 0; i < boxes; i++) {
            const double weight = (double)spread[i] * sqrt((double)box[i].n);
            if (box[i].n > 1 && spread[i] && weight > most)
                best = i, most = weight;
        }
        if (best < 0)
            break;
        struct box *const b = &box[best];
        channel = chan[best];
        qsort(order + b->from, (size_t)b->n, sizeof order[0], by_channel);
        const int half = b->n / 2;
        box[boxes] = (struct box){ b->from + half, b->n - half };
        b->n = half;
        chan[best] = widest(order, b, &spread[best]);
        chan[boxes] = widest(order, &box[boxes], &spread[boxes]);
        boxes++;
    }
    for (int i = 0; i < boxes; i++) {
        unsigned sum[4] = { 0, 0, 0, 0 };
        for (int k = box[i].from; k < box[i].from + box[i].n; k++) {
            for (int c = 0; c < 4; c++)
                sum[c] += px[order[k]][c];
            pic[1024 + order[k]] = (uint8_t)(i + 1);
        }
        for (int c = 0; c < 4; c++)
            pic[(i + 1) * 4 + c] = (uint8_t)((sum[c] + (unsigned)box[i].n / 2) / (unsigned)box[i].n);
    }
}

static int write_file(const char *path, const void *data, size_t n)
{
    char part[300];
    snprintf(part, sizeof part, "%s.part", path);
    FILE *f = fopen(part, "wb");
    if (!f)
        return 0;
    const int ok = fwrite(data, 1, n, f) == n;
    if (fclose(f) || !ok || rename(part, path)) {
        remove(part);
        return 0;
    }
    return 1;
}

static void keep_file(const char *dir, const char *name, const void *data, unsigned n)
{
    char path[280];
    struct stat st;
    snprintf(path, sizeof path, "%s/%s", dir, name);
    if (stat(path, &st) || (unsigned long long)st.st_size != n)
        write_file(path, data, n);
}

int ng_radio_files(const char *dir, const char *logos)
{
    mkdir(dir, 0777);
    keep_file(dir, "font.bin", ng_radio_font, ng_radio_font_len);
    keep_file(dir, "font.LICENSE.txt", ng_radio_font_licence, ng_radio_font_licence_len);
    DIR *d = opendir(logos);
    if (!d)
        return 0;
    static uint8_t rgba[NG_RADIO_LOGO_SIDE * NG_RADIO_LOGO_SIDE * 4], pic[NG_RADIO_PIC_BYTES];
    int made = 0;
    for (struct dirent *e; (e = readdir(d)) != NULL;) {
        char from[280], to[280];
        struct stat a, b;
        if (strlen(e->d_name) != 13 || strcmp(e->d_name + 8, ".rgba") || strspn(e->d_name, "0123456789abcdef") != 8)
            continue;
        snprintf(from, sizeof from, "%s/%s", logos, e->d_name);
        snprintf(to, sizeof to, "%s/%.8s.pic", dir, e->d_name);
        if (stat(from, &a) || (unsigned long long)a.st_size != sizeof rgba ||
            (!stat(to, &b) && b.st_size == (off_t)sizeof pic && b.st_mtime >= a.st_mtime))
            continue;
        FILE *f = fopen(from, "rb");
        if (!f)
            continue;
        const int ok = fread(rgba, 1, sizeof rgba, f) == sizeof rgba;
        fclose(f);
        if (!ok)
            continue;
        ng_radio_pic(rgba, pic);
        made += write_file(to, pic, sizeof pic);
    }
    closedir(d);
    return made;
}
