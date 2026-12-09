/* preset.c - the setting `preset`: one choice that sets a group of other settings, as data in one table.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * ps5-mvfg's built-in presets (m3b3/menu.inc mp_builtin, by Sword) in NG's settings. Each of his starts from AUTO's
 * values and changes some; the table below holds the result. -1 = the preset leaves that setting alone.
 * The mode is his: AUTO 40 to 120 on a Pro, else 30 to 60; QUALITY 30 to 60; the other two as AUTO (owner's decision
 * 2026-12-09: a base PS5 stays at 30 to 60 until 60 is proven to hold there). His AUTO also asks for a 120 Hz screen:
 * the loader learns the screen only while the game starts, so that part is not in this table: a 120 Hz mode on a
 * screen without 120 Hz runs as 30 to 60, whoever set it (loader/screen.c, common/ng_launch.h ng_mode_run).
 * Sharpening: his AUTO and BALANCED have LOW (40) on a Pro; NG has 0 (owner's decision 2026-12-09).
 * The HUD: DETECT (0), and ALWAYS (1) while the output is HDR (his mp_builtin: "in HDR the HUD is harder to see:
 * always from the real frame"; every one of his presets starts from AUTO's and keeps it). As his, the presets follow
 * the output: the loader tells this file what the core decided (ng_preset_output_hdr, loader/extras.c), and the next
 * read of the settings applies it.
 * What NG does not take from him:
 *   - his Guard (NG: debug only), LSFG flow, anti-lag and timing: not NG settings;
 *   - his base PS5 upscaling (his Upscaling page; NG: live_taa, live_render, live_output, live_keep, loader/live.c):
 *     BALANCED the game's own 1440p, PERFORMANCE the game's TAA from 1080p, kept after a restart. Left out until a
 *     console run proves NG's live render (its reset taken, the size back, a restart with live_keep): until then a
 *     preset turns it on nowhere. A tester sets those lines in settings.txt.
 *   - QUALITY is a Pro's only in his menu; on a base PS5 (or when the model is not known) NG gives AUTO's values.
 * His sharpness LOW / MED / HIGH is NG's sharpen 40 / 68 / 92; PSSR NATIVE is upscaler 1 (as the game ships it);
 * his Graphics PS5 / PS5 PRO is graphics 1 / 2.
 *
 * A setting written in settings.txt wins over the preset. So that a preset chosen later still decides its settings,
 * the loader puts the preset's lines of settings.txt behind a # when the preset changes while it runs (in the file, or
 * through a row once there is one): ng_settings_load. A line the same edit changed stays as written. A line written
 * afterwards (or a row of the game's menu changed afterwards, which writes its line) wins again. The first-run file
 * (ng_preset_print) has every line active while no preset is chosen, as without presets.
 */
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../common/ng_patch.h"
#include "preset.h"

struct row {
    const char *name;
    uint16_t offset;
    int16_t pro[NG_PRESET_COUNT - 1];  /* AUTO, QUALITY, BALANCED, PERFORMANCE on a PS5 Pro */
    int16_t base[NG_PRESET_COUNT - 1]; /* the same on a base PS5 */
};
#define ROW(field, ...) { #field, (uint16_t)offsetof(struct ng_cfg, field), __VA_ARGS__ }

/*                    PS5 Pro: AUTO QUAL BAL PERF     base PS5: AUTO QUAL BAL PERF */
static const struct row rows[] = {
    ROW(mode,      {  1,  0,  1,  1 }, { 0, 0, 0, 0 }), /* a Pro: 40 to 120, QUALITY 30 to 60; a base PS5: 30 to 60 */
    ROW(generator, {  0,  0,  0,  1 }, { 0, 0, 0, 1 }), /* PERFORMANCE: FSR3, the lightest generator */
    ROW(sharpen,   {  0, 68,  0,  0 }, { 0, 0, 0, 0 }), /* a base PS5 keeps its GPU time */
    ROW(color,     {  0,  3,  0,  0 }, { 0, 0, 0, 0 }), /* QUALITY: cinema */
    ROW(no_blur,   {  1,  1,  1,  1 }, { 1, 1, 1, 1 }),
    ROW(hud,       {  0,  0,  0,  0 }, { 0, 0, 0, 0 }),
    ROW(ui_masks,  {  1,  1,  1,  1 }, { 1, 1, 1, 1 }),
    ROW(scenes,    {  0,  0,  0,  0 }, { 0, 0, 0, 0 }),
    ROW(upscaler,  { -1,  1,  2,  2 }, { -1, -1, -1, -1 }), /* PSSR native, 35 %, 35 % */
    ROW(graphics,  { -1,  2,  2,  1 }, { -1, -1, -1, -1 }), /* PS5 Pro, PS5 Pro, PS5 */
};
enum { ROWS = sizeof rows / sizeof rows[0] };
_Static_assert(ROWS <= 32, "one bit per row");

static const char *const names[NG_PRESET_COUNT] = { "none", "AUTO", "QUALITY", "BALANCED", "PERFORMANCE" };

#define UNSET ((int32_t)0x80808080) /* no setting's value: every minimum is 0 or more */

static int output_hdr; /* the core's last answer: the game's frames are 10-bit (struct ng_shared hdr_on) */

static struct {
    int preset, model, hdr;
    uint32_t set, own; /* rows the preset set; rows settings.txt sets itself */
    int taken;         /* lines put behind a # when this preset was chosen; -1 = that rewrite failed */
    int cut;           /* settings.txt was longer than the read's 8 KiB at the last load */
} last;

static int32_t *at(struct ng_cfg *cfg, const struct row *r)
{
    return (int32_t *)((char *)cfg + r->offset);
}

/* which settings the text sets itself: parsed over a struct of UNSET */
static void given(struct ng_cfg *g, const char *text, unsigned len)
{
    memset(g, 0x80, sizeof *g);
    if (text)
        ng_cfg_parse(g, text, len);
}

void ng_preset_output_hdr(int on)
{
    output_hdr = on != 0;
}

/* a row's value for a preset: the table's, the HUD ALWAYS with HDR output */
static int16_t value_of(unsigned i, int preset, int model, int hdr)
{
    const int16_t value = (model == NG_MODEL_PRO ? rows[i].pro : rows[i].base)[preset - 1];
    return hdr && value >= 0 && rows[i].offset == offsetof(struct ng_cfg, hud) ? 1 : value;
}

int ng_preset_apply(struct ng_cfg *cfg, const char *text, unsigned len, int model)
{
    if (cfg->preset != last.preset)
        last.taken = 0;
    last.preset = cfg->preset, last.model = model, last.hdr = output_hdr, last.set = last.own = 0;
    if (cfg->preset <= NG_PRESET_NONE || cfg->preset >= NG_PRESET_COUNT)
        return 0;
    struct ng_cfg g;
    given(&g, text, len);
    int count = 0;
    for (unsigned i = 0; i < ROWS; i++) {
        const int16_t value = value_of(i, cfg->preset, model, last.hdr);
        if (value < 0)
            continue;
        if (*at(&g, &rows[i]) != UNSET) {
            last.own |= 1u << i;
            continue;
        }
        *at(cfg, &rows[i]) = value;
        last.set |= 1u << i;
        count++;
    }
    return count;
}

int ng_preset_sets(const char *name)
{
    for (unsigned i = 0; i < ROWS; i++)
        if (!strcmp(rows[i].name, name))
            return (int)(last.set >> i & 1);
    return 0;
}

int ng_preset_status(char *out, size_t cap)
{
    int n;
    if (last.preset <= NG_PRESET_NONE || last.preset >= NG_PRESET_COUNT)
        n = snprintf(out, cap, "preset=%d (none: each setting as settings.txt or its default says)", last.preset);
    else {
        const int pro = last.model == NG_MODEL_PRO;
        n = snprintf(out, cap, "preset=%d %s for a %s%s: sets", last.preset, names[last.preset],
                     pro ? "PS5 Pro" : last.model == NG_MODEL_BASE ? "base PS5" : "console not known (as a base PS5)",
                     !pro && last.preset == NG_PRESET_QUALITY ? " (QUALITY is a PS5 Pro's: AUTO's values here)" : "");
        for (unsigned i = 0; i < ROWS && n > 0 && (size_t)n < cap; i++)
            if (last.set >> i & 1)
                n += snprintf(out + n, cap - (size_t)n, " %s=%d", rows[i].name, value_of(i, last.preset, last.model, last.hdr));
        if (last.hdr && n > 0 && (size_t)n < cap)
            n += snprintf(out + n, cap - (size_t)n, " (HDR output: the HUD always)");
        if (last.own && n > 0 && (size_t)n < cap) {
            n += snprintf(out + n, cap - (size_t)n, "; settings.txt sets itself:");
            for (unsigned i = 0; i < ROWS && n > 0 && (size_t)n < cap; i++)
                if (last.own >> i & 1)
                    n += snprintf(out + n, cap - (size_t)n, " %s", rows[i].name);
        }
        if (last.taken && n > 0 && (size_t)n < cap)
            n += snprintf(out + n, cap - (size_t)n, last.taken < 0 ? "; settings.txt could NOT be changed when it was chosen"
                                                                   : "; %d line%s of settings.txt put behind a # when it was chosen",
                          last.taken, last.taken == 1 ? "" : "s");
    }
    if (last.cut && n > 0 && (size_t)n < cap)
        n += snprintf(out + n, cap - (size_t)n, "; settings.txt is 8 KiB or more: only its first 8 KiB are read (a "
                      "line cut there is left out), and changes from the game menu cannot be saved");
    if (n > 0 && (size_t)n < cap)
        n += snprintf(out + n, cap - (size_t)n, "\n");
    return n > 0 && (size_t)n < cap ? n : 0;
}

static int is_row(const char *name, unsigned len)
{
    for (unsigned i = 0; i < ROWS; i++)
        if (strlen(rows[i].name) == len && !memcmp(rows[i].name, name, len))
            return (int)i;
    return -1;
}

int ng_preset_print(const struct ng_cfg *cfg, const char *text, unsigned len, char *out, unsigned cap)
{
    static const char head[] = "# NG's settings (docs/SWITCHES.md). A line behind # is not set here: the preset or the "
                               "default decides it. Take the # away to set it yourself.\n";
    const int chosen = cfg->preset > NG_PRESET_NONE && cfg->preset < NG_PRESET_COUNT;
    static char plain[4096];
    const int n = ng_cfg_print(cfg, plain, sizeof plain);
    if (n < 0 || sizeof head - 1 >= cap)
        return -1;
    struct ng_cfg g;
    given(&g, text, len);
    unsigned o = sizeof head - 1;
    memcpy(out, head, o);
    for (int i = 0; i < n;) {
        int e = i;
        while (e < n && plain[e] != '\n')
            e++;
        int eq = i;
        while (eq < e && plain[eq] != '=')
            eq++;
        const int r = is_row(plain + i, (unsigned)(eq - i));
        const int hide = chosen && r >= 0 && *at(&g, &rows[r]) == UNSET; /* no preset: every line active */
        if (o + (unsigned)hide + (unsigned)(e - i) + 2 > cap)
            return -1;
        if (hide)
            out[o++] = '#';
        memcpy(out + o, plain + i, (size_t)(e - i));
        o += (unsigned)(e - i);
        out[o++] = '\n';
        i = e + 1;
    }
    out[o] = 0;
    return (int)o;
}

/* the name of a line "name = value" (blanks allowed before and around the =): its start and length; 0 = not such a
 * line (a comment, an empty line) */
static unsigned line_name(const char *s, const char *e, const char **name)
{
    while (s < e && (*s == ' ' || *s == '\t'))
        s++;
    const char *q = s;
    while (q < e && ((*q >= 'a' && *q <= 'z') || (*q >= '0' && *q <= '9') || *q == '_'))
        q++;
    const unsigned len = (unsigned)(q - s);
    while (q < e && (*q == ' ' || *q == '\t'))
        q++;
    *name = s;
    return len && q < e && *q == '=' ? len : 0;
}

static int write_whole(const char *path, const char *out, size_t o)
{
    char tmp[300];
    if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp)
        return -1;
    const int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
        return -1;
    const ssize_t w = write(fd, out, o);
    close(fd);
    if (w != (ssize_t)o || rename(tmp, path) != 0) {
        unlink(tmp);
        return -1;
    }
    return 0;
}

int ng_settings_set(const char *path, const char *name, int value)
{
    static char text[8192], out[8192 + 256];
    int fd = open(path, O_RDONLY);
    ssize_t n = 0;
    if (fd >= 0) {
        n = read(fd, text, sizeof text);
        close(fd);
    }
    if (n < 0 || n == (ssize_t)sizeof text)
        return -1;
    const size_t name_len = strlen(name);
    size_t o = 0;
    int done = 0;
    for (ssize_t i = 0; i < n;) {
        ssize_t e = i;
        while (e < n && text[e] != '\n')
            e++;
        const char *at_name;
        const unsigned len = line_name(text + i, text + e, &at_name);
        int w;
        if (len == name_len && !memcmp(at_name, name, name_len)) { /* every such line: the parser takes the last */
            w = snprintf(out + o, sizeof out - o, "%s=%d\n", name, value);
            done = 1;
        } else
            w = snprintf(out + o, sizeof out - o, "%.*s\n", (int)(e - i), text + i);
        if (w < 0 || (size_t)w >= sizeof out - o)
            return -1;
        o += (size_t)w;
        i = e + 1;
    }
    if (!done) {
        const int w = snprintf(out + o, sizeof out - o, "%s=%d\n", name, value);
        if (w < 0 || (size_t)w >= sizeof out - o)
            return -1;
        o += (size_t)w;
    }
    return write_whole(path, out, o);
}

static void stamp(const char *path, struct ng_once *o)
{
    struct stat st;
    if (stat(path, &st) != 0)
        o->sec = o->nsec = o->size = -1;
    else
        o->sec = (long long)st.st_mtim.tv_sec, o->nsec = (long long)st.st_mtim.tv_nsec, o->size = (long long)st.st_size;
}

int ng_settings_once(const char *path, const char *name, struct ng_once *o)
{
    if (o->stuck) {
        struct ng_once now = *o;
        stamp(path, &now);
        if (now.sec == o->sec && now.nsec == o->nsec && now.size == o->size)
            return 0; /* the same file: done for it already */
    }
    if (ng_settings_set(path, name, 0) == 0)
        o->stuck = 0;
    else {
        o->stuck = 1;
        stamp(path, o);
    }
    return 1;
}

/* The preset's lines of the file `text` behind a #: each active line of a setting the preset sets on this model whose
 * value is the same as at the last read (`before`), so a line the same edit changed stays. Returns the lines put
 * behind a #, or -1 when the file could not be written */
static int take(const char *path, const char *text, unsigned n, const struct ng_cfg *now, const struct ng_cfg *before,
                int preset, int model)
{
    static char out[8192 + 8192 / 2 + 2];
    unsigned o = 0;
    int count = 0;
    for (unsigned i = 0; i < n;) {
        unsigned e = i;
        while (e < n && text[e] != '\n')
            e++;
        const char *at_name;
        const unsigned len = line_name(text + i, text + e, &at_name);
        const int r = len ? is_row(at_name, len) : -1;
        if (r >= 0 && (model == NG_MODEL_PRO ? rows[r].pro : rows[r].base)[preset - 1] >= 0 &&
            *at((struct ng_cfg *)now, &rows[r]) == *at((struct ng_cfg *)before, &rows[r])) {
            out[o++] = '#';
            count++;
        }
        memcpy(out + o, text + i, e - i);
        o += e - i;
        out[o++] = '\n';
        i = e + 1;
    }
    if (!count)
        return 0;
    return write_whole(path, out, o) == 0 ? count : -1;
}

int ng_settings_load(const char *path, struct ng_cfg *cfg, int model)
{
    static char text[8192];
    static struct {
        int have, preset;
        struct ng_cfg given;
    } seen; /* the last read in this run of the loader */
    int took = 0;
    for (int pass = 0;; pass++) {
        ng_cfg_defaults(cfg);
        const int fd = open(path, O_RDONLY);
        if (fd < 0)
            return -1;
        ssize_t n = read(fd, text, sizeof text);
        close(fd);
        if (n < 0)
            return -1;
        /* a file of 8 KiB or more is read in part: its last line, which may be cut (sharpen=100 read as 10), is not
         * taken, and status.txt says so. The menu's changes cannot be written into such a file (loader/gametab.c) */
        last.cut = n == (ssize_t)sizeof text;
        if (last.cut)
            while (n > 0 && text[n - 1] != '\n')
                n--;
        const int skipped = ng_cfg_parse(cfg, text, (unsigned)n);
        struct ng_cfg g;
        given(&g, text, (unsigned)n);
        const int chosen = seen.have && cfg->preset != seen.preset && cfg->preset > NG_PRESET_NONE &&
                           cfg->preset < NG_PRESET_COUNT;
        if (chosen && pass == 0) {
            /* a file cut by the read is never written back */
            took = !last.cut ? take(path, text, (unsigned)n, &g, &seen.given, cfg->preset, model) : -1;
            if (took > 0)
                continue; /* read again: the lines behind a # are the preset's now */
        }
        seen.have = 1, seen.preset = cfg->preset, seen.given = g;
        ng_preset_apply(cfg, text, (unsigned)n, model);
        if (chosen)
            last.taken = took;
        return skipped;
    }
}
