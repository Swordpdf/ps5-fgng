/* extras_test.c - host test of the loader's extras: the hitch recorder's file and summary (loader/hitch.c), the presets
 * (loader/preset.c), the report bundle and the heat warning (loader/report.c). Built twice: release and debug.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * argv[1]: an empty folder to write in. The zip it leaves there (report.zip) is checked again by Python's zipfile in the
 * Makefile.
 */
#define _GNU_SOURCE /* memmem */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../../common/ng_patch.h"
#include "../../common/ng_switch.h"
#include "../../loader/hitch.h"
#include "../../loader/preset.h"
#include "../../loader/report.h"

static int fails;
#define EXPECT(cond) \
    do { \
        if (!(cond)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            fails++; \
        } \
    } while (0)

static char dir[256];

static char *path(const char *name)
{
    static char p[4][512];
    static int k;
    k = (k + 1) % 4;
    snprintf(p[k], sizeof p[k], "%s/%s", dir, name);
    return p[k];
}

static long file_text(const char *name, char *out, size_t cap)
{
    FILE *f = fopen(path(name), "rb");
    if (!f)
        return -1;
    const size_t n = fread(out, 1, cap - 1, f);
    fclose(f);
    out[n] = 0;
    return (long)n;
}

static int count_lines(const char *text, const char *starting)
{
    int n = 0;
    for (const char *p = text; p && *p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : NULL)
        n += !strncmp(p, starting, strlen(starting));
    return n;
}

static void put_file(const char *name, const char *text)
{
    FILE *f = fopen(path(name), "wb");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

/* the core's side, as core/hitch.c writes it */
static struct ng_hitch ring;
static void core_frame(uint32_t at_ms, uint32_t us, uint32_t flags)
{
    const uint32_t n = ring.count;
    ring.e[n % NG_HITCH_RING].at_ms = at_ms;
    ring.e[n % NG_HITCH_RING].word = us | flags;
    ring.count = n + 1;
    ring.late += !!(flags & NG_HITCH_LATE);
    if (us > ring.worst_us)
        ring.worst_us = us;
}

static void test_hitches(void)
{
    static char text[1 << 20], line[1024];
    char hp[512], pp[512]; /* path() keeps only its last four answers */
    snprintf(hp, sizeof hp, "%s", path("hitches.txt"));
    snprintf(pp, sizeof pp, "%s", path("hitches-prev.txt"));
    put_file("hitches.txt", "an older game's\n");
    ng_hitch_begin(hp, pp);
    EXPECT(file_text("hitches-prev.txt", text, sizeof text) > 0 && !strcmp(text, "an older game's\n"));
    EXPECT(ng_hitch_status(line, sizeof line) > 0 && strstr(line, "no frame measured yet"));

    /* 30 FPS aimed at (33.3 ms): ten seconds of even frames, taken twice a second as the loader does */
    memset(&ring, 0, sizeof ring);
    ring.aim_us = 33333;
    uint32_t at = 0;
    for (int tick = 0; tick < 20; tick++) {
        for (int i = 0; i < 15; i++, at += 33)
            core_frame(at, 33333, 1u << NG_HITCH_GEN_SHIFT);
        ng_hitch_take(&ring, hp, pp);
    }
    /* then one second with four hitches of 100 ms (MOTION, GPU 2 behind, queue, scene, memory) among 6 frames */
    at = 10000;
    for (int i = 0; i < 4; i++, at += 100)
        core_frame(at, 100000, NG_HITCH_LATE | 1u << NG_HITCH_GEN_SHIFT | 2u << NG_HITCH_LAG_SHIFT | NG_HITCH_QUEUE |
                                   (i == 1 ? NG_HITCH_SCENE | NG_HITCH_MEMORY : 0));
    for (int i = 0; i < 6; i++, at += 33)
        core_frame(at, 33333, 2u << NG_HITCH_GEN_SHIFT);
    ng_hitch_take(&ring, hp, pp);
    at = 11000;
    for (int i = 0; i < 30; i++, at += 33) /* the next second ends the slow one */
        core_frame(at, 33333, 2u << NG_HITCH_GEN_SHIFT);
    ng_hitch_take(&ring, hp, pp);
    EXPECT(file_text("hitches.txt", text, sizeof text) > 0);
    EXPECT(count_lines(text, "#") == 5 && count_lines(text, "  ") == 4); /* the head, four hitches */
    EXPECT(strstr(text, "| MOTION | gpu 2 | queue | scene | memory\n") && strstr(text, "  100.0 ms | aim  33.3 ms | MOTION"));
    EXPECT(ng_hitch_status(line, sizeof line) > 0);
    EXPECT(strstr(line, "hitches=4 ") && strstr(line, "worst 100.0 ms") && strstr(line, "frames 340,") &&
           strstr(line, "not read in time 0"));
    /* the slowest 1 % of 340 frames: three, all 100 ms; the lowest second: 10 frames in 0.6 s */
    EXPECT(strstr(line, "1% low of the last minute 10.0 FPS"));
    EXPECT(strstr(line, "lowest FPS 16.7 "));

    /* the loader came late: more than the ring holds was written; the oldest are counted as not read */
    for (int i = 0; i < 100; i++, at += 33)
        core_frame(at, 33333, 1u << NG_HITCH_GEN_SHIFT);
    ng_hitch_take(&ring, hp, pp);
    EXPECT(ng_hitch_status(line, sizeof line) > 0 && strstr(line, "frames 386,") && strstr(line, "not read in time 54"));

    /* the 1 % low is of the last minute only: two minutes later the hitches are out of it */
    for (int s = 0; s < 61; s++) {
        for (int i = 0; i < 30; i++, at += 33)
            core_frame(at, 33333, 1u << NG_HITCH_GEN_SHIFT);
        ng_hitch_take(&ring, hp, pp);
    }
    EXPECT(ng_hitch_status(line, sizeof line) > 0 && strstr(line, "1% low of the last minute 30.0 FPS") &&
           strstr(line, "hitches=4 ") && strstr(line, "lowest FPS 16.7 "));

    /* a pause: no entries for 20 s. It is no slow second */
    at += 20000;
    for (int s = 0; s < 3; s++) {
        for (int i = 0; i < 30; i++, at += 33)
            core_frame(at, 33333, 1u << NG_HITCH_GEN_SHIFT);
        ng_hitch_take(&ring, hp, pp);
    }
    EXPECT(ng_hitch_status(line, sizeof line) > 0 && strstr(line, "lowest FPS 16.7 "));

    /* the cap: hitches past NG_HITCH_FILE_MAX are counted, not written */
    for (int k = 0; k < 150; k++) {
        for (int i = 0; i < 40; i++, at += 100)
            core_frame(at, 100000, NG_HITCH_LATE | 2u << NG_HITCH_GEN_SHIFT);
        ng_hitch_take(&ring, hp, pp);
    }
    struct stat st;
    EXPECT(stat(hp, &st) == 0 && st.st_size <= (off_t)NG_HITCH_FILE_MAX && st.st_size > (off_t)NG_HITCH_FILE_MAX - 200);
    EXPECT(file_text("hitches.txt", text, sizeof text) > 0 && strstr(text, "# the file is full"));
    EXPECT(ng_hitch_status(line, sizeof line) > 0 && strstr(line, "hitches=6004 ") && strstr(line, "(full)"));

    /* the core started again (a lower count): a new file, the last one kept */
    memset(&ring, 0, sizeof ring);
    ring.aim_us = 25000;
    core_frame(10, 25000, 0), core_frame(60, 50000, NG_HITCH_LATE | 2u << NG_HITCH_GEN_SHIFT);
    ng_hitch_take(&ring, hp, pp); /* count 2 < the last one: a new start */
    EXPECT(file_text("hitches.txt", text, sizeof text) > 0 && count_lines(text, "  ") == 1 && strstr(text, "FSR3"));
    EXPECT(file_text("hitches-prev.txt", text, sizeof text) > 0 && strstr(text, "# the file is full"));
    EXPECT(ng_hitch_status(line, sizeof line) > 0 && strstr(line, "hitches=1 ") && strstr(line, "frames 2,"));
}

static int set(struct ng_cfg *cfg, const char *text)
{
    ng_cfg_defaults(cfg);
    ng_cfg_parse(cfg, text, (unsigned)strlen(text));
    return 0;
}

static void test_presets(void)
{
    struct ng_cfg cfg, def;
    char line[1024];
    ng_cfg_defaults(&def);
    /* none: nothing changes */
    set(&cfg, "preset=0\nsharpen=10\n");
    EXPECT(ng_preset_apply(&cfg, "preset=0\nsharpen=10\n", 20, NG_MODEL_PRO) == 0 && cfg.sharpen == 10 && cfg.generator == 0);
    EXPECT(ng_preset_status(line, sizeof line) > 0 && strstr(line, "preset=0 (none"));

    /* PERFORMANCE on a Pro: FSR3, no sharpening, PSSR 35 %, PS5 graphics, 40 to 120 */
    const char *t = "preset=4\n";
    set(&cfg, t);
    EXPECT(ng_preset_apply(&cfg, t, (unsigned)strlen(t), NG_MODEL_PRO) == 10);
    EXPECT(cfg.generator == 1 && cfg.sharpen == 0 && cfg.upscaler == 2 && cfg.graphics == 1 && cfg.no_blur == 1 &&
           cfg.mode == 1 && cfg.ui_masks == 1 && cfg.scenes == 0);
    EXPECT(ng_preset_status(line, sizeof line) > 0 && strstr(line, "preset=4 PERFORMANCE for a PS5 Pro: sets mode=1 generator=1 ") &&
           strstr(line, " upscaler=2 graphics=1\n") && !strstr(line, "settings.txt sets itself"));

    /* a setting written in the file wins, also when it is the default's value */
    t = "preset=2\nsharpen=0\n  color = 1 # mine\n";
    set(&cfg, t);
    EXPECT(ng_preset_apply(&cfg, t, (unsigned)strlen(t), NG_MODEL_PRO) == 8);
    EXPECT(cfg.sharpen == 0 && cfg.color == 1 && cfg.upscaler == 1 && cfg.graphics == 2 && cfg.mode == 0);
    /* the mode written in the file wins over the preset's */
    t = "preset=1\nmode=2\n";
    set(&cfg, t);
    EXPECT(ng_preset_apply(&cfg, t, (unsigned)strlen(t), NG_MODEL_PRO) == 7 && cfg.mode == 2);
    t = "preset=2\nsharpen=0\n  color = 1 # mine\n";
    set(&cfg, t);
    ng_preset_apply(&cfg, t, (unsigned)strlen(t), NG_MODEL_PRO);
    EXPECT(ng_preset_status(line, sizeof line) > 0 && strstr(line, "settings.txt sets itself: sharpen color\n"));
    /* a line behind # or out of range is no setting of the user's: the preset sets it */
    t = "preset=2\n#sharpen=0\ncolor=9\n";
    set(&cfg, t);
    ng_preset_apply(&cfg, t, (unsigned)strlen(t), NG_MODEL_PRO);
    EXPECT(cfg.sharpen == 68 && cfg.color == 3);

    /* a base PS5: no upscaler or graphics (Pro settings), QUALITY gives AUTO's values; an unknown model is a base PS5 */
    t = "preset=2\n";
    set(&cfg, t);
    EXPECT(ng_preset_apply(&cfg, t, (unsigned)strlen(t), NG_MODEL_BASE) == 8);
    EXPECT(cfg.sharpen == 0 && cfg.color == 0 && cfg.upscaler == 0 && cfg.graphics == 0 && cfg.mode == 0);
    EXPECT(ng_preset_status(line, sizeof line) > 0 && strstr(line, "base PS5 (QUALITY is a PS5 Pro's"));
    t = "preset=3\n";
    set(&cfg, t);
    ng_preset_apply(&cfg, t, (unsigned)strlen(t), NG_MODEL_UNKNOWN);
    EXPECT(cfg.upscaler == 0 && cfg.graphics == 0 && cfg.sharpen == 0);
    /* AUTO on a Pro: 40 to 120, no sharpening; the Upscaling page left alone. On a base PS5: 30 to 60 */
    t = "preset=1\n";
    set(&cfg, t);
    ng_preset_apply(&cfg, t, (unsigned)strlen(t), NG_MODEL_BASE);
    EXPECT(cfg.mode == 0);
    t = "preset=1\nupscaler=3\n";
    set(&cfg, t);
    ng_preset_apply(&cfg, t, (unsigned)strlen(t), NG_MODEL_PRO);
    EXPECT(cfg.sharpen == 0 && cfg.mode == 1 && cfg.upscaler == 3 && cfg.graphics == 0);

    /* every value of every preset is inside its setting's limits */
    for (int p = 1; p < NG_PRESET_COUNT; p++)
        for (int m = NG_MODEL_UNKNOWN; m <= NG_MODEL_PRO; m++) {
            char text[32];
            snprintf(text, sizeof text, "preset=%d\n", p);
            set(&cfg, text);
            ng_preset_apply(&cfg, text, (unsigned)strlen(text), m);
            for (unsigned i = 0; i < ng_switch_count; i++) {
                const struct ng_switch_row *r = &ng_switch_table[i];
                const int32_t v = *(const int32_t *)((const char *)&cfg + r->offset);
                EXPECT(v >= r->min && v <= r->max);
            }
        }

    /* the first-run file, no preset chosen: every line active, as without presets (review: no '#sharpen=0') */
    static char out[8192];
    ng_cfg_defaults(&cfg);
    EXPECT(cfg.preset == 1); /* the default: AUTO */
    cfg.preset = 0;
    int n = ng_preset_print(&cfg, NULL, 0, out, sizeof out);
    EXPECT(n > 0 && strstr(out, "\nsharpen=0\n") && strstr(out, "\ngenerator=0\n") && strstr(out, "\nmode=0\n") &&
           strstr(out, "\npreset=0\n") && strstr(out, "\nreport=0\n") && count_lines(out, "#") == 1);
    /* with a preset chosen: the preset's settings behind a #, so it decides them */
    cfg.preset = 3;
    n = ng_preset_print(&cfg, NULL, 0, out, sizeof out);
    EXPECT(n > 0 && strstr(out, "\n#sharpen=0\n") && strstr(out, "\n#generator=0\n") && strstr(out, "\n#mode=0\n") &&
           strstr(out, "\npreset=3\n"));
    set(&cfg, out);
    EXPECT(ng_preset_apply(&cfg, out, (unsigned)n, NG_MODEL_PRO) == 10 && cfg.upscaler == 2 && cfg.graphics == 2);
    /* written again from a file that sets sharpen: that line stays open */
    const char *mine = "sharpen=20\n";
    EXPECT(ng_preset_print(&cfg, mine, (unsigned)strlen(mine), out, sizeof out) > 0 && strstr(out, "\nsharpen=") &&
           strstr(out, "\n#color="));
    EXPECT(ng_preset_print(&cfg, NULL, 0, out, 64) == -1);

    /* one line set, the rest kept as written */
    put_file("settings.txt", "# mine\nreportx=1\n  report = 1 # ask\npreset=3\nsharpen=7");
    EXPECT(ng_settings_set(path("settings.txt"), "report", 0) == 0);
    EXPECT(file_text("settings.txt", out, sizeof out) > 0 &&
           !strcmp(out, "# mine\nreportx=1\nreport=0\npreset=3\nsharpen=7\n"));
    EXPECT(ng_settings_set(path("settings.txt"), "color", 2) == 0 && file_text("settings.txt", out, sizeof out) > 0 &&
           !strcmp(out, "# mine\nreportx=1\nreport=0\npreset=3\nsharpen=7\ncolor=2\n"));

    /* review finding 1: report=1 twice in the file. Every such line goes back to 0 (the parser takes the last) */
    struct ng_once once = { 0 };
    put_file("settings.txt", "report=0\nsharpen=7\n#report=1\nreport = 1\n");
    EXPECT(ng_settings_once(path("settings.txt"), "report", &once) == 1 && !once.stuck);
    EXPECT(file_text("settings.txt", out, sizeof out) > 0 && !strcmp(out, "report=0\nsharpen=7\n#report=1\nreport=0\n"));
    set(&cfg, out);
    EXPECT(cfg.report == 0);
    /* a file of 8192 bytes or more cannot be set back: one report for it, not one each tick, until it changes */
    {
        static char big[9000];
        int k = snprintf(big, sizeof big, "report=1\n");
        while (k < 8300)
            k += snprintf(big + k, sizeof big - (size_t)k, "# a long comment line of the player's own, to make the file big\n");
        put_file("settings.txt", big);
        EXPECT(ng_settings_once(path("settings.txt"), "report", &once) == 1 && once.stuck);
        EXPECT(ng_settings_once(path("settings.txt"), "report", &once) == 0 && once.stuck);
        EXPECT(ng_settings_once(path("settings.txt"), "report", &once) == 0);
        EXPECT(file_text("settings.txt", out, sizeof out) > 0 && !strncmp(out, "report=1\n", 9)); /* unchanged */
        big[k++] = '\n', big[k] = 0; /* the player edits it: a new request */
        put_file("settings.txt", big);
        EXPECT(ng_settings_once(path("settings.txt"), "report", &once) == 1 && once.stuck);
        put_file("settings.txt", "report=1\n"); /* short again: set back, not stuck any more */
        EXPECT(ng_settings_once(path("settings.txt"), "report", &once) == 1 && !once.stuck);
        EXPECT(file_text("settings.txt", out, sizeof out) > 0 && !strcmp(out, "report=0\n"));
    }

    /* the preset taking its settings when it is chosen (ng_settings_load). The first read of a run takes nothing:
     * preset=3 there with the player's own sharpen keeps it */
    put_file("settings.txt", "# mine\npreset=3\nsharpen=7\ncolor=0\n");
    EXPECT(ng_settings_load(path("settings.txt"), &cfg, NG_MODEL_PRO) == 0 && cfg.sharpen == 7 && cfg.upscaler == 2);
    EXPECT(file_text("settings.txt", out, sizeof out) > 0 && !strcmp(out, "# mine\npreset=3\nsharpen=7\ncolor=0\n"));
    /* the first-run file, then preset=4 chosen, with color=2 changed in the same edit: the preset's other lines go
     * behind a #, color stays as written */
    ng_cfg_defaults(&def);
    def.preset = 0;
    n = ng_preset_print(&def, NULL, 0, out, sizeof out);
    put_file("settings.txt", out);
    EXPECT(ng_settings_load(path("settings.txt"), &cfg, NG_MODEL_PRO) == 0 && cfg.preset == 0 && cfg.sharpen == 0);
    char *p = strstr(out, "\npreset=0");
    EXPECT(p);
    if (p)
        p[8] = '4';
    p = strstr(out, "\ncolor=0");
    EXPECT(p);
    if (p)
        p[7] = '2';
    put_file("settings.txt", out);
    EXPECT(ng_settings_load(path("settings.txt"), &cfg, NG_MODEL_PRO) == 0);
    EXPECT(cfg.preset == 4 && cfg.generator == 1 && cfg.sharpen == 0 && cfg.upscaler == 2 && cfg.graphics == 1 && cfg.color == 2 && cfg.mode == 1);
    EXPECT(file_text("settings.txt", out, sizeof out) > 0 && strstr(out, "\n#generator=0\n") && strstr(out, "\n#sharpen=0\n") &&
           strstr(out, "\n#upscaler=0\n") && strstr(out, "\n#graphics=0\n") && strstr(out, "\n#no_blur=1\n") &&
           strstr(out, "\ncolor=2\n") && strstr(out, "\n#mode=0\n") && strstr(out, "\npreset=4\n"));
    EXPECT(ng_preset_status(line, sizeof line) > 0 && strstr(line, "; 9 lines of settings.txt put behind a # when it was chosen") &&
           strstr(line, "settings.txt sets itself: color"));
    /* read again: nothing more changes; then a line the player writes wins again */
    long before = file_text("settings.txt", out, sizeof out);
    EXPECT(ng_settings_load(path("settings.txt"), &cfg, NG_MODEL_PRO) == 0 && file_text("settings.txt", out, sizeof out) == before);
    strcat(out, "sharpen=30\n");
    put_file("settings.txt", out);
    EXPECT(ng_settings_load(path("settings.txt"), &cfg, NG_MODEL_PRO) == 0 && cfg.sharpen == 30 && cfg.generator == 1);
    EXPECT(file_text("settings.txt", out, sizeof out) > 0 && strstr(out, "\nsharpen=30\n"));
    /* back to none: nothing is put behind a #, the settings are the defaults where the file has a # */
    p = strstr(out, "\npreset=4");
    EXPECT(p);
    if (p)
        p[8] = '0';
    put_file("settings.txt", out);
    before = (long)strlen(out);
    EXPECT(ng_settings_load(path("settings.txt"), &cfg, NG_MODEL_PRO) == 0 && cfg.generator == 0 && cfg.sharpen == 30);
    EXPECT(file_text("settings.txt", out, sizeof out) == before);
    (void)def;
}

static int has(const char *buf, size_t n, const char *what)
{
    return memmem(buf, n, what, strlen(what)) != NULL;
}

static void test_report(void)
{
    static char text[1 << 16], said[200];
    /* the heat warning: nothing below 85 C */
    struct ng_sensors s = { 70, 80, 40, 50, 2230, 180 };
    const long long t0 = (long long)time(NULL) - 699;
    ng_heat_begin();
    for (int i = 0; i < 700; i++) { /* more than the ring keeps */
        s.soc_c = i == 650 ? 86 : 80;
        if (i < 650)
            ng_report_sample(&s, t0 + i);
        if (i == 649)
            EXPECT(ng_heat_status(text, sizeof text) == 0);
        if (i >= 650)
            ng_report_sample(&s, t0 + i);
        if (i == 650)
            EXPECT(ng_heat_status(text, sizeof text) > 0 && strstr(text, "heat=warning: the console runs hot") &&
                   strstr(text, "SoC 86 C"));
    }
    EXPECT(ng_heat_status(text, sizeof text) > 0 && strstr(text, "the console ran hot") && strstr(text, "SoC 86 C."));
    ng_heat_begin();
    EXPECT(ng_heat_status(text, sizeof text) == 0);

    /* the bundle: NG's files by name, a long debug.txt cut to its last 2 MiB, XML files named, nothing else */
    put_file("status.txt", "version=ng-test\nbuild=release\nfirmware=11.60\ngame=Grand Theft Auto VI\nstate=running\ncode=0\n");
    put_file("settings.txt", "# my own note: Jane Doe, jane@example.com\npreset=3\n  #sharpen = 40\nsharpen=x\n");
    put_file("hitches.txt", "# hitches\n");
    put_file("status-prev.txt", "version=ng-test\nstate=stopped\ncode=8\nwhy=the core stopped: reason 3, detail 0\n");
    unlink(path("hitches-prev.txt"));
    put_file("other.txt", "not NG's: never bundled\n");
    FILE *f = fopen(path("debug.txt"), "wb");
    for (int i = 0; f && i < (3 << 20) / 64; i++)
        fprintf(f, "%063d\n", i);
    if (f)
        fclose(f);
    mkdir(path("patches"), 0777);
    put_file("patches/mine.xml", "<xml/>");
    put_file("report.zip", "the last one");
    const struct ng_report_in in = { dir, path("patches"), path("none.xml"), "console: PS5 Pro (direct memory 13654 MiB)\n" };
    EXPECT(ng_report_write(&in, said, sizeof said) == 0 && strstr(said, "report=report.zip written") && strstr(said, ": 7 files"));
    EXPECT(file_text("report-prev.zip", text, sizeof text) == 12);
    FILE *z = fopen(path("report.zip"), "rb");
    static char zip[4 << 20];
    const size_t zn = z ? fread(zip, 1, sizeof zip, z) : 0;
    if (z)
        fclose(z);
    EXPECT(zn > (2u << 20) && zn < (2u << 20) + 200000);
    /* report.txt is first and stored as it is: its text is in the zip as written */
    const char *r = memmem(zip, zn, "ps5-fg-ng report", 16);
    EXPECT(r && r - zip < 64);
    if (r) {
        const char *end = memmem(r, zn - (size_t)(r - zip), "PK\003\004", 4);
        const size_t rl = end ? (size_t)(end - r) : 0;
        static char rt[1 << 16];
        memcpy(rt, r, rl < sizeof rt - 1 ? rl : sizeof rt - 1);
        rt[rl < sizeof rt - 1 ? rl : sizeof rt - 1] = 0;
        EXPECT(strstr(rt, "\nversion=ng-test\nbuild=release\nfirmware=11.60\ngame=Grand Theft Auto VI\nstate=running\n"));
        EXPECT(strstr(rt, "console: PS5 Pro") && strstr(rt, "your XML patch files: patches/mine.xml (6 bytes)\n"));
        EXPECT(strstr(rt, "  debug.txt, 2097152, ") && strstr(rt, "(its last 2 MiB only)") && strstr(rt, "sensors.txt (the loader's samples, 600)"));
        EXPECT(strstr(rt, "not there: patches.txt hitches-prev.txt\n") && strstr(rt, "no IP"));
        /* the game before: its status kept (loader/life.c) is bundled, and its state and why head report.txt */
        EXPECT(strstr(rt, "the game before (status-prev.txt):\nversion=ng-test\nstate=stopped\nwhy=the core stopped: reason 3") &&
               strstr(rt, "  status-prev.txt, "));
        EXPECT(strstr(rt, "  settings.txt, 25, ") && strstr(rt, "(its setting lines only: 2 comment lines left out"));
    }
    /* settings.txt in the bundle: its setting lines only, the player's own text left out */
    EXPECT(has(zip, zn, "settings.txtpreset=3\n  #sharpen = 40\nhitches.txt") || has(zip, zn, "preset=3\n  #sharpen = 40\nPK"));
    EXPECT(!has(zip, zn, "Jane") && !has(zip, zn, "example.com") && !has(zip, zn, "sharpen=x"));
    EXPECT(!has(zip, zn, "other.txt") && !has(zip, zn, "not NG's") && !has(zip, zn, "<xml/>"));
    EXPECT(has(zip, zn, "sensors.txt") && has(zip, zn, " | 70 | 80 | 40 | 50 | 2230 | 180\n"));
    /* the second report: the first becomes report-prev.zip */
    EXPECT(ng_report_write(&in, said, sizeof said) == 0);
    struct stat st;
    EXPECT(stat(path("report-prev.zip"), &st) == 0 && (size_t)st.st_size == zn);
    /* more XML files than the loader reads: the same first 16 by name that loader/patch.c reads, a dot file never */
    char name[64], xml_dir[512], psp[512];
    snprintf(xml_dir, sizeof xml_dir, "%s/patches", dir); /* not path(): it reuses its buffers */
    snprintf(psp, sizeof psp, "%s/none.xml", dir);
    const struct ng_report_in many = { dir, xml_dir, psp, in.head };
    put_file("patches/.hidden.xml", "<xml/>");
    for (int i = 16; i >= 0; i--) {
        snprintf(name, sizeof name, "patches/p%02d.xml", i);
        put_file(name, "<xml/>");
    }
    EXPECT(ng_report_write(&many, said, sizeof said) == 0);
    z = fopen(path("report.zip"), "rb");
    const size_t zn2 = z ? fread(zip, 1, sizeof zip, z) : 0;
    if (z)
        fclose(z);
    const char *list = memmem(zip, zn2, "your XML patch files:", 21);
    const char *list_end = list ? memchr(list, '\n', zn2 - (size_t)(list - zip)) : NULL;
    EXPECT(list_end && memmem(list, (size_t)(list_end - list), " patches/mine.xml (6 bytes), patches/p00.xml", 44) &&
           memmem(list, (size_t)(list_end - list), "patches/p14.xml (6 bytes) (2 more in patches/ not read", 54) &&
           !memmem(list, (size_t)(list_end - list), "p15", 3) && !memmem(list, (size_t)(list_end - list), "hidden", 6));
    unlink(path("patches/.hidden.xml"));
    for (int i = 0; i <= 16; i++) {
        snprintf(name, sizeof name, "patches/p%02d.xml", i);
        unlink(path(name));
    }
    unlink(path("debug.txt"));
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        printf("usage: extras_test <empty folder>\n");
        return 2;
    }
    snprintf(dir, sizeof dir, "%s", argv[1]);
    test_hitches();
    test_presets();
    test_report();
    printf("%s extras_test (%s)\n", fails ? "FAILED" : "ok",
#ifdef NG_DEBUG_BUILD
           "debug"
#else
           "release"
#endif
    );
    return fails != 0;
}
