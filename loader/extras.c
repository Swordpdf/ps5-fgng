/* extras.c - the loader's extras from ps5-mvfg that need no hook in the game: the hitch recorder (loader/hitch.c),
 * the presets (loader/preset.c), the tester's report and the heat warning (loader/report.c). This file only joins
 * them to the loader's loop (main.c calls the three functions of extras.h).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "../common/ng_game.h"
#include "extras.h"
#include "hitch.h"
#include "patch.h"
#include "report.h"

int64_t sceKernelGetDirectMemorySize(void);

#define NG_DIR       "/data/ps5-fg-ng"
#define NG_SETTINGS_PATH NG_DIR "/settings.txt"
#define NG_CONSOLE_PATH NG_DIR "/state/console.txt" /* "pro" or "base": the console, once known */

static int in_game;
static long long sampled_at;
static const struct ng_game *game_seen;
static char report_said[160];

static int as_base; /* the setting as_base as settings.txt said it at this game's start (ng_extras_start) */

static int real_model(void)
{
    /* Before a game runs this process sees another budget, so the answer is "not known" just when the presets need
     * it: the mode is chosen before the game starts (seen 2026-12-09: AUTO gave a Pro the base PS5's mode). A console
     * does not change, so the first good answer is kept in state/console.txt and read from there until then; the very
     * first start on a console still runs as not known. Asked again while it is not known */
    static int model = NG_MODEL_UNKNOWN;
    if (model == NG_MODEL_UNKNOWN) {
        model = ng_patch_model((long long)sceKernelGetDirectMemorySize());
        char said[16] = "";
        const int fd = open(NG_CONSOLE_PATH, model == NG_MODEL_UNKNOWN ? O_RDONLY : O_WRONLY | O_CREAT | O_TRUNC, 0666);
        if (fd >= 0) {
            if (model == NG_MODEL_UNKNOWN) {
                if (read(fd, said, sizeof said - 1) > 0)
                    model = !strncmp(said, "pro", 3) ? NG_MODEL_PRO : !strncmp(said, "base", 4) ? NG_MODEL_BASE : NG_MODEL_UNKNOWN;
            } else if (write(fd, model == NG_MODEL_PRO ? "pro\n" : "base\n", model == NG_MODEL_PRO ? 4 : 5) < 0) {
                /* not kept: asked again at the next loader start */
            }
            close(fd);
        }
    }
    return model;
}

int ng_extras_model(void)
{
    return ng_model_as(real_model(), as_base);
}

void ng_extras_start(void)
{
    struct ng_cfg now;
    ng_settings_read(NG_SETTINGS_PATH, &now); /* no preset sets as_base: the file alone says it; the default without one */
    as_base = NG_SW(&now, as_base);
}

/* the console for status.txt and the report */
static const char *console_name(void)
{
    const int model = real_model();
    return model == NG_MODEL_PRO ? (as_base ? "PS5 Pro acting as a base PS5" : "PS5 Pro")
           : model == NG_MODEL_BASE ? "base PS5"
                                    : "not known";
}

/* the settings file as it is now, the preset applied: for the report and for report=1 while no game runs */
static int settings_now(struct ng_cfg *cfg)
{
    return ng_settings_load(NG_SETTINGS_PATH, cfg, ng_extras_model()) < 0 ? -1 : 0;
}

static struct ng_once report_once; /* report=1: one request, one report (loader/preset.c ng_settings_once) */

static void report(const struct ng_cfg *cfg)
{
    static char head[4096];
    int n = snprintf(head, sizeof head, "console: %s (direct memory %lld MiB)\n", console_name(),
                     (long long)sceKernelGetDirectMemorySize() >> 20);
    for (unsigned i = 0; i < ng_game_count; i++)
        if (!game_seen || ng_games[i] == game_seen)
            n += snprintf(head + n, sizeof head - (size_t)n, "game profile: %s %s, game version %s%s\n", ng_games[i]->name,
                          ng_games[i]->title_id, ng_games[i]->version,
                          game_seen ? " (found in this run)" : " (NG knows it; no game seen in this run yet)");
    n += snprintf(head + n, sizeof head - (size_t)n, "settings not at their default:");
    struct ng_cfg def;
    ng_cfg_defaults(&def);
    for (unsigned i = 0; i < ng_switch_count && n > 0 && (size_t)n < sizeof head - 64; i++) {
        const struct ng_switch_row *row = &ng_switch_table[i];
        const int32_t v = *(const int32_t *)((const char *)cfg + row->offset);
        if (v != *(const int32_t *)((const char *)&def + row->offset))
            n += snprintf(head + n, sizeof head - (size_t)n, " %s=%d", row->name, v);
    }
    n += snprintf(head + n, sizeof head - (size_t)n, "\n");
    if (n > 0 && (size_t)n < sizeof head)
        n += ng_extras_status(head + n, sizeof head - (size_t)n);
    const struct ng_report_in in = { NG_DIR, NG_PATCH_XML_DIR, NG_PATCH_PSP_FILE, head };
    ng_report_write(&in, report_said, sizeof report_said);
}

void ng_extras_tick(const struct ng_inject_result *r, const struct ng_sensors *s, struct ng_cfg *cfg)
{
    if (!r)
        in_game = 0;
    else {
        if (!in_game) {
            ng_hitch_begin(NG_HITCH_PATH, NG_HITCH_PREV_PATH);
            ng_heat_begin();
            in_game = 1;
        }
        ng_hitch_take(&r->hitch, NG_HITCH_PATH, NG_HITCH_PREV_PATH);
        if (r->game)
            game_seen = r->game;
    }
    const long long now = (long long)time(NULL);
    if (s && now != sampled_at) {
        ng_report_sample(s, now);
        sampled_at = now;
    }
    /* a report: the file /data/ps5-fg-ng/report (removed), or the setting report=1 (set back to 0) */
    struct ng_cfg idle;
    if (!cfg && settings_now(&idle) == 0)
        cfg = &idle;
    const int by_file = unlink(NG_REPORT_REQUEST) == 0 || rmdir(NG_REPORT_REQUEST) == 0;
    int by_setting = cfg && NG_SW(cfg, report);
    if (by_setting) {
        cfg->report = 0;
        by_setting = ng_settings_once(NG_SETTINGS_PATH, "report", &report_once);
    }
    if (!by_file && !by_setting)
        return;
    if (cfg)
        report(cfg);
    else {
        struct ng_cfg def;
        ng_cfg_defaults(&def);
        report(&def);
    }
}

/* n characters in the buffer and a part's length after them, which may run past cap: what the buffer holds then
 * (snprintf's cut text, cap - 1 characters) */
static int add(int n, int part, size_t cap)
{
    return part <= 0 ? n : (size_t)n + (size_t)part < cap ? n + part : (int)cap - 1;
}

int ng_extras_status(char *out, size_t cap)
{
    int n = snprintf(out, cap, "console=%s (direct memory %lld MiB)%s\n", console_name(),
                     (long long)sceKernelGetDirectMemorySize() >> 20,
                     real_model() == NG_MODEL_PRO && as_base
                         ? "; as_base=1: NG's choices and the game's graphics as a base PS5's, the GPU and memory still a Pro's"
                         : "");
    if (n < 0 || (size_t)n >= cap)
        n = 0, out[0] = 0;
    /* each part's length kept inside cap: a part cut short by snprintf returns more than it wrote */
    n = add(n, ng_preset_status(out + n, cap - (size_t)n), cap);
    n = add(n, ng_hitch_status(out + n, cap - (size_t)n), cap);
    n = add(n, ng_heat_status(out + n, cap - (size_t)n), cap);
    if (report_said[0] && (size_t)n + strlen(report_said) < cap)
        n += snprintf(out + n, cap - (size_t)n, "%s", report_said);
    static const char stuck_text[] = "report_setting=report=1 could NOT be set back to 0 in settings.txt (8 KiB or more, or not "
                                "writable): set it to 0 yourself; until settings.txt changes no further report is written for it\n";
    if (report_once.stuck && (size_t)n + sizeof stuck_text < cap)
        n += snprintf(out + n, cap - (size_t)n, "%s", stuck_text);
    return n;
}
