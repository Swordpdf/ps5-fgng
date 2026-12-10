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

/* What the core found of the display and the output while it runs (struct ng_shared), for status.txt output_decision=
 * and output_status=. Times in the processor's ticks, as the core has them: decided by common/ng_launch.h's functions
 * alone, in ms only where printed */
struct ng_screen_seen {
    uint64_t tsc_hz;            /* ticks a second; 0 = the core's block not read yet */
    uint64_t measured;          /* the display measure (vblank_measured); 0 = not yet */
    uint64_t wait[2];           /* its two vblank waits */
    int32_t wait_rc;            /* the last refusal of a wait, 0 = none */
    int forced;                 /* 1 = the core runs on 119.88 Hz in the measure's place (force_120hz=2) */
    uint32_t flip_check;        /* the flip check (force_120hz=1): 0 = none, 1 = timing, 2 = 120 Hz shown by the flips */
    uint32_t flip_runs, flip_short; /* its runs timed, and those at 12.5 ms a flip or less */
    uint64_t flip_min;          /* the shortest time a flip of a run; 0 = none yet */
    uint32_t flip_mode;         /* the game's flip mode at its last flip (NG_FLIP_MODE_VSYNC = at the next vblank); 0 = none */
    int hdr;                    /* the core's HDR path: 1 = 10-bit (hdr_on) */
    uint32_t mode_live;         /* the stage's mode + 1, 0 = not shown yet */
    uint32_t added;             /* frames added to each frame of the game as last shown, 0 = none yet */
    int output_read;            /* 1 = the output's status is read (output_read was 1 when NG went into the game); 0 =
                                 * not; -1 = output_read is 1 now, but was 0 then or the system's function not found */
    uint32_t out_reads, out_changes;
    int32_t out_rc[2];          /* [0] at the display measure, [1] the last */
    uint32_t out_refresh[2], out_w[2], out_h[2];
};

/* One start's frame rates, for the status file and the player's notification */
struct ng_screen_run {
    int mode;                   /* the setting `mode` */
    int by_preset;              /* 1 = the preset set it (loader/preset.c), 0 = settings.txt or the game's menu */
    int known;                  /* the screen at the launch (ng_screen_read) */
    int launch;                 /* the mode the start was made for (ng_mode_launch); -1 = NG made no launch here */
    int unlock;                 /* struct ng_launch_result unlock and limit_back */
    int limit_back;
    double display_ms;          /* the display's frame time the core runs on (the measure, or 119.88 Hz by
                                 * force_120hz=2 or the flip check); 0 = not yet */
    const struct ng_launch *l;  /* this start's launch block (NULL = none) */
    int force;                  /* the switch force_120hz at the start */
    int no_measure;             /* 1 = the core's display measure will not come (loader/main.c): a notification that
                                 * waited for it goes as the system's answer says */
    struct ng_screen_seen seen;
};

/* The display measure of this start as ng_mode_run_why takes it: ng_display_120hz_sure (common/ng_launch.h) of the
 * core's measure and its waits (seen); -1 while not measured */
int ng_screen_measured(const struct ng_screen_run *s);

/* The mode this start runs (ng_mode_run_why, as the core decides it; the setting when NG made no launch) */
int ng_screen_mode(const struct ng_screen_run *s);

/* The screen as the launch takes it (ng_mode_launch): a "no" from the last start does not count with force_120hz=2 */
int ng_screen_launch_known(int known, int force);

/* Keeps this start's screen for the next one at the core's display measure, for a start whose "no" waited for it
 * (ng_mode_run_waits, loader/main.c): "120 Hz" when the measure gives the mode (ng_screen_measured 1: both waits
 * answered, each 120 Hz; ps5-mvfg's menu_screen_120 takes a measured 100 Hz or more as a 120 Hz screen too), else the
 * answer as ng_screen_keep. 1 = written, 0 = nothing to write, -1 = the file could not be written */
int ng_screen_keep_measured(const char *path, const struct ng_screen_run *s);

/* status.txt: the lines screen_120hz= and mode_run=. Returns the length written (< cap), 0 when it does not fit */
int ng_screen_status(char *out, size_t cap, const struct ng_screen_run *s);

/* status.txt: the lines output_decision= (which case this start was, and everything it was decided by) and
 * output_status= (the output's own status, the switch output_read). Returns the length written (< cap), 0 when it does
 * not fit */
int ng_screen_output(char *out, size_t cap, const struct ng_screen_run *s);

/* The player's notification when this start runs another mode than the one set: the text into out, 1; else 0; -1 = not
 * known yet: the system said no, and a display that measures 120 Hz would still give the mode (ng_mode_run_waits: ask
 * again once seen.measured is in, or with no_measure set) */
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
