/* screen.h - what NG knows of the screen from one game start to the next: does it offer 120 Hz output.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef NG_LOADER_SCREEN_H
#define NG_LOADER_SCREEN_H

#include <stddef.h>
#include <stdint.h>

#include "../common/ng_launch.h"

/* The screen as the last start found it: 1 = 120 Hz offered, 0 = none, NG_SCREEN_UNKNOWN = no file (or not ours) */
int ng_screen_read(const char *path);

/* This start's answer in its launch block: 1, 0, or NG_SCREEN_UNKNOWN when the question was not answered */
int ng_screen_answer(const struct ng_launch *l);

/* Keeps this start's answer for the next start, when there is one and it is not `known` already. 1 = written, 0 =
 * nothing to write, -1 = the file could not be written */
int ng_screen_keep(const char *path, const struct ng_launch *l, int known);

/* One start's frame rates, for the status file and the player's notification */
struct ng_screen_run {
    int mode;                   /* the setting `mode` */
    int by_preset;              /* 1 = the preset set it (loader/preset.c), 0 = settings.txt or the game's menu */
    int known;                  /* the screen at the launch (ng_screen_read) */
    int launch;                 /* the mode the start was made for (ng_mode_launch); -1 = NG made no launch here */
    int unlock;                 /* struct ng_launch_result unlock and limit_back */
    int limit_back;
    double display_ms;          /* the display's frame time as the core measured it; 0 = not yet */
    const struct ng_launch *l;  /* this start's launch block (NULL = none) */
};

/* The mode this start runs (ng_mode_run; the setting when NG made no launch) */
int ng_screen_mode(const struct ng_screen_run *s);

/* status.txt: the lines screen_120hz= and mode_run=. Returns the length written (< cap), 0 when it does not fit */
int ng_screen_status(char *out, size_t cap, const struct ng_screen_run *s);

/* The player's notification when this start runs another mode than the one set: the text into out, 1; else 0 */
int ng_screen_note(char *out, size_t cap, const struct ng_screen_run *s);

/* The game's frame limit back (the switch limit_back, loader/inject.c): the 4 bytes of the game's frame step as its own
 * writers store them, the float 1.0f / n (games/<name> step_count), into `put`. `have` is the step in the game now and
 * `lifted` NG's value there. 0 = the step is that value already, nothing to write; 1 = write `put`; -1 = nothing may be
 * written: n is not a count the game could ask for (1 to 240), or the step holds neither (not NG's bytes) */
int ng_screen_step_back(uint8_t put[4], const uint8_t have[4], const uint8_t lifted[4], int32_t n);

#endif
