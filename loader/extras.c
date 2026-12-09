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

static int in_game;
static long long sampled_at;
static const struct ng_game *game_seen;
static char report_said[160];

int ng_extras_model(void)
{
    static int model = -1;
    if (model < 0)
        model = ng_patch_model((long long)sceKernelGetDirectMemorySize());
    return model;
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

int ng_extras_status(char *out, size_t cap)
{
    int n = ng_preset_status(out, cap);
    n += ng_hitch_status(out + n, cap - (size_t)n);
    n += ng_heat_status(out + n, cap - (size_t)n);
    if (report_said[0] && (size_t)n + strlen(report_said) < cap)
        n += snprintf(out + n, cap - (size_t)n, "%s", report_said);
    static const char stuck_text[] = "report_setting=report=1 could NOT be set back to 0 in settings.txt (8 KiB or more, or not "
                                "writable): set it to 0 yourself; until settings.txt changes no further report is written for it\n";
    if (report_once.stuck && (size_t)n + sizeof stuck_text < cap)
        n += snprintf(out + n, cap - (size_t)n, "%s", stuck_text);
    return n;
}
