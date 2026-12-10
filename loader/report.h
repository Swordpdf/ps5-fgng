/* report.h - see report.c. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef NG_LOADER_REPORT_H
#define NG_LOADER_REPORT_H

#include <stddef.h>

#include "sensors.h"

#define NG_REPORT_REQUEST  "/data/ps5-fg-ng/report"   /* a file (or folder) the user makes: one report, then it is removed */
#define NG_REPORT_SAMPLES  600                        /* sensor samples kept: 10 minutes, one a second */
#define NG_REPORT_MAX_FILE (2u << 20)                 /* one file in the bundle: a longer one gives its last 2 MiB */
#define NG_REPORT_MAX_ALL  (16u << 20)                /* the whole bundle */
#define NG_HEAT_WARN_C     85                         /* the stats' red (ps5-mvfg md_level_col: 70 warm, 85 hot) */

/* one sensor sample (about once a second while the core stays); t = seconds of the console's clock */
void ng_report_sample(const struct ng_sensors *s, long long t);

/* a new game: the hottest values start again (the samples stay) */
void ng_heat_begin(void);

/* the status line when the console runs hot now or ran hot this game; 0 (nothing written) otherwise. NG changes
 * nothing for it: ps5-mvfg has no guard either, only the colours of its stats */
int ng_heat_status(char *out, size_t cap);

struct ng_report_in {
    const char *dir;       /* NG's folder: the files are taken from here and the bundle is written here */
    const char *xml_dir;   /* the players' XML patch files: names and sizes only */
    const char *psp_file;  /* the PS Patch System's file: its size only */
    const char *head;      /* lines the caller knows (console, game profile, preset, hitches), each ending in \n */
    const char *auto_why;  /* NULL: asked for (Write Report, the report file). Else written by itself at a start that
                            * was refused or went wrong, and why (report.txt says so) */
};

/* report.zip in in->dir (the one before becomes report-prev.zip; a bundle written by itself replaces only one written
 * by itself, so one asked for stays as report-prev.zip): report.txt, sensors.txt and NG's own files.
 * Returns 0, or -1 with the last bundle left as it was. `said`: one line for status.txt about the result */
int ng_report_write(const struct ng_report_in *in, char *said, size_t said_cap);

#endif
