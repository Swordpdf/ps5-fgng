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

/* --- the console's model (common/ng_patch.h NG_MODEL_*), decided at each game start ---
 * The loader reads the console's direct memory (loader/patch.c ng_patch_model): before a game runs this process sees
 * another budget and the answer is "not known"; at the launch stop, with the game there, it is the console's. So the
 * presets and the mode a start is made for are decided there (loader/main.c), and the answer is kept in
 * state/console.txt, which is the answer when a reading is not plausible (and for the settings while no game runs) */

/* state/console.txt: "pro" or "base". NG_MODEL_UNKNOWN when there is no such file */
int ng_console_read(const char *path);

/* Writes `model` into state/console.txt when it is known and the file says otherwise. 1 = written, 0 = nothing to
 * write, -1 = it could not be written */
int ng_console_keep(const char *path, int model);

/* The game's "is a PS5 Pro" check (struct ng_game pro_check) as read at the launch stop: 1 = it answers "no" already
 * (xor eax, eax; ret at its start: another tool's write, the PS Patch System's "PSSR off" or a backport's) */
int ng_console_told_base(const uint8_t check[16]);

/* One game start's console */
struct ng_console_start {
    int decided; /* 1 = decided at this start's launch stop */
    int now;     /* the loader's reading there */
    int kept;    /* state/console.txt before it */
    int model;   /* the console: `now`, else `kept` */
    int told;    /* 1 = the game's Pro check answers "no" already: this start takes the base PS5's side */
    int start;   /* the model this start is made for (presets, patches, mode): NG_MODEL_BASE when told, else `model` */
    int wrote;   /* ng_console_keep's answer */
    int told_late; /* 1 = the check answered "no" only after the launch stop (another tool wrote it later, as the PS
                    * Patch System may): this start keeps the side it was made for */
};

/* At the launch stop: `now` the loader's reading there, `told` ng_console_told_base. state/console.txt gets `now`
 * (never what `told` says: the console stays what it is). c->decided 0 at each new start (a second call in the same
 * start keeps what the first wrote). Returns c->start */
int ng_console_decide(struct ng_console_start *c, const char *path, int now, int told);

/* After the launch stop (the probe's stops, loader/inject.c ng_inject_result told_now): `told` the check as read there
 * (1 = answers "no", 0 = not, -1 = not read). Notes c->told_late when this start was decided without it. Returns 1 when
 * it was noted now */
int ng_console_seen(struct ng_console_start *c, int told);

/* status.txt: the line console=. Returns the length written (< cap), 0 when it does not fit */
int ng_console_status(char *out, size_t cap, const struct ng_console_start *c);

struct ng_cfg;

/* What one game start is made for, decided at its launch stop (loader/main.c decided()) */
struct ng_start_made {
    int model;          /* the model this start is made for (ng_console_decide's answer): the presets' and the patches' */
    int told;           /* the game was told "base PS5" (for ng_patch_decide) */
    int skipped;        /* ng_settings_load's answer: the lines not understood, -1 = no settings file */
    int mode;           /* the setting `mode` as read with that model's preset */
    int by_preset;      /* 1 = the preset set it (ng_preset_sets) */
    struct ng_cfg *cfg; /* the settings as read (the caller's) */
};

/* At the launch stop: the console (ng_console_decide with `now` and `told`), then the settings read again with the
 * model this start is made for (the preset for that console). *made gets the settings as the patches see them: mode
 * as the start runs (ng_mode_launch with `screen`). Returns m->mode */
int ng_start_decide(struct ng_start_made *m, struct ng_cfg *made, struct ng_console_start *c, const char *console_path,
                    const char *settings_path, int now, int told, int screen);

#endif
