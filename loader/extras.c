/* extras.c - the loader's extras from ps5-mvfg that need no hook in the game: the hitch recorder (loader/hitch.c),
 * the presets (loader/preset.c), the tester's report and the heat warning (loader/report.c), the report's timeline
 * (loader/timeline.c). This file only joins them to the loader's loop (main.c calls the three functions of extras.h).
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
#include "live.h"
#include "patch.h"
#include "report.h"
#include "timeline.h"

int64_t sceKernelGetDirectMemorySize(void);

#define NG_DIR       "/data/ps5-fg-ng"
#define NG_SETTINGS_PATH NG_DIR "/settings.txt"
#define NG_CONSOLE_PATH NG_DIR "/state/console.txt" /* "pro" or "base": the console, once known */

static int in_game;
static long long sampled_at;
static const struct ng_game *game_seen;
static char report_said[160];

int ng_extras_model(void)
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

static int settings_now(struct ng_cfg *cfg);

void ng_extras_launched(void)
{
    /* ps5-mvfg's Upscaling page at a game's start: native unless kept (loader/live.c). His Pro started on the game's
     * TAA (upscaler 4) is switched to live_taa=1 at 720p: left out until a console run proves the live render */
    struct ng_cfg c;
    if (settings_now(&c) == 0)
        ng_live_start(&c, NG_SETTINGS_PATH);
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
    const int model = ng_extras_model();
    int n = snprintf(head, sizeof head, "console: %s (direct memory %lld MiB)\n",
                     model == NG_MODEL_PRO ? "PS5 Pro" : model == NG_MODEL_BASE ? "base PS5" : "not known",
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
    ng_preset_output_hdr(r && r->shared.hdr_on); /* the presets follow the output (loader/preset.c) */
    if (!r)
        in_game = 0;
    else {
        if (!in_game) {
            ng_hitch_begin(NG_HITCH_PATH, NG_HITCH_PREV_PATH);
            ng_heat_begin();
            ng_timeline_begin();
            in_game = 1;
        }
        ng_hitch_take(&r->hitch, NG_HITCH_PATH, NG_HITCH_PREV_PATH);
        struct timespec mono;
        clock_gettime(CLOCK_MONOTONIC, &mono);
        ng_timeline_take(&r->shared, s, (long long)mono.tv_sec * 1000 + mono.tv_nsec / 1000000);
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

/* a part's length kept inside cap: a part cut short by snprintf returns more than it wrote */
static int add(int n, int part, size_t cap)
{
    if (part < 0)
        part = 0;
    return (size_t)n + (size_t)part >= cap ? (int)cap - 1 : n + part;
}

int ng_extras_status(char *out, size_t cap)
{
    int n = add(0, ng_preset_status(out, cap), cap);
    n = add(n, ng_hitch_status(out + n, cap - (size_t)n), cap);
    n = add(n, ng_heat_status(out + n, cap - (size_t)n), cap);
    n = add(n, ng_live_status(out + n, cap - (size_t)n), cap);
    if (report_said[0] && (size_t)n + strlen(report_said) < cap)
        n += snprintf(out + n, cap - (size_t)n, "%s", report_said);
    static const char stuck_text[] = "report_setting=report=1 could NOT be set back to 0 in settings.txt (8 KiB or more, or not "
                                "writable): set it to 0 yourself; until settings.txt changes no further report is written for it\n";
    if (report_once.stuck && (size_t)n + sizeof stuck_text < cap)
        n += snprintf(out + n, cap - (size_t)n, "%s", stuck_text);
    return n;
}
