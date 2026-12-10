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
#include "screen.h"
#include "timeline.h"

int64_t sceKernelGetDirectMemorySize(void);

#define NG_DIR       "/data/ps5-fg-ng"
#define NG_SETTINGS_PATH NG_DIR "/settings.txt"
#define NG_CONSOLE_PATH NG_DIR "/state/console.txt" /* "pro" or "base": the console, once known (loader/screen.c) */

static int in_game;
static long long sampled_at;
static const struct ng_game *game_seen;
static char report_said[160];
static struct ng_console_start console; /* this game start's, decided at its launch stop (ng_extras_launch_start) */
static int known = NG_MODEL_UNKNOWN; /* the console as known in this loader's life */

int ng_extras_model(void)
{
    /* At a game's launch stop the model is read with the game there and decided for that start (loader/screen.c
     * ng_console_decide): the presets of that start follow it while the game runs. Else (no game yet, or a start NG
     * made no launch in) the console as known: this process's reading when it is plausible, which before a game runs
     * it is not (seen 2026-12-09), else state/console.txt. Asked again while it is not known */
    if (console.decided)
        return console.start;
    if (known == NG_MODEL_UNKNOWN) {
        known = ng_patch_model((long long)sceKernelGetDirectMemorySize());
        if (known == NG_MODEL_UNKNOWN)
            known = ng_console_read(NG_CONSOLE_PATH);
        else
            (void)ng_console_keep(NG_CONSOLE_PATH, known); /* not kept: asked again at the next loader start */
    }
    return known;
}

int ng_extras_launch_start(struct ng_start_made *m, struct ng_cfg *made, const char *settings_path, int now, int told,
                           int screen)
{
    const int mode = ng_start_decide(m, made, &console, NG_CONSOLE_PATH, settings_path, now, told, screen);
    if (console.model != NG_MODEL_UNKNOWN)
        known = console.model;
    return mode;
}

int ng_extras_told_seen(int told)
{
    return ng_console_seen(&console, told);
}

void ng_extras_new_start(void)
{
    console.decided = 0; /* the console as known, until this start's launch stop decides */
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

static int report(const struct ng_cfg *cfg, const char *auto_why)
{
    static char head[4096];
    const int model = ng_extras_model();
    int n = snprintf(head, sizeof head, "console: %s (direct memory %lld MiB)%s\n",
                     model == NG_MODEL_PRO ? "PS5 Pro" : model == NG_MODEL_BASE ? "base PS5" : "not known",
                     (long long)sceKernelGetDirectMemorySize() >> 20,
                     console.decided && console.told ? ", the base PS5's side: the game was told base PS5 by another tool" : "");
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
    const struct ng_report_in in = { NG_DIR, NG_PATCH_XML_DIR, NG_PATCH_PSP_FILE, head, auto_why };
    return ng_report_write(&in, report_said, sizeof report_said);
}

int ng_extras_report_auto(const struct ng_cfg *cfg, const char *why)
{
    return report(cfg, why && why[0] ? why : "a start that was refused or went wrong");
}

const char *ng_extras_report_said(void)
{
    return report_said;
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
        by_setting = ng_settings_once(NG_SETTINGS_PATH, "report", 0, &report_once);
    }
    if (!by_file && !by_setting)
        return;
    if (cfg)
        report(cfg, NULL);
    else {
        struct ng_cfg def;
        ng_cfg_defaults(&def);
        report(&def, NULL);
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
    if (!console.decided)
        console.model = ng_extras_model();
    int n = add(0, ng_console_status(out, cap, &console), cap);
    n = add(n, ng_preset_status(out + n, cap - (size_t)n), cap);
    n = add(n, ng_settings_file_status(out + n, cap - (size_t)n), cap);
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
