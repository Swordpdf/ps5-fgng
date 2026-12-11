/* screen.h - what NG knows of the screen from one game start to the next: does it offer 120 Hz output.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef NG_LOADER_SCREEN_H
#define NG_LOADER_SCREEN_H

#include <stddef.h>
#include <stdint.h>

#include "../common/ng_launch.h"

struct ng_shared; /* common/ng_inject.h */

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
    int forced;                 /* 1 = the core runs on 119.88 Hz in the measure's place (common/ng_launch.h
                                 * ng_display_taken: force_120hz=2, or the VRR rule of force_120hz=1) */
    uint32_t flip_check;        /* the flip check (force_120hz=1): 0 = none, 1 = timing, 2 = 120 Hz shown by the flips */
    uint32_t flip_runs, flip_short; /* its runs timed, and those at the flip check's limit (ng_flip_limit_us) */
    uint64_t flip_min;          /* the shortest time a flip of a run; 0 = none yet */
    uint32_t flip_mode;         /* the game's flip mode at its last flip (NG_FLIP_MODE_VSYNC = at the next vblank); 0 = none */
    int hdr;                    /* the core's HDR path: 1 = 10-bit (hdr_on) */
    uint32_t mode_live;         /* the stage's mode + 1, 0 = not shown yet */
    uint32_t added;             /* frames added to each frame of the game as last shown, 0 = none yet */
    uint64_t vblank;            /* the display frame the core runs on (vblank_ticks): the measure, or 119.88 Hz */
    uint32_t shown, mix;        /* frames of the game shown with NG's (show_flips), and of them with the mix only (mix_frames) */
    int32_t rate_found;         /* the flips' rate found (-1 = not measured) and the one NG set (rate_asked) */
    uint32_t rate_asked;
    int rate_other;             /* 1 = found, and not NG's (common/ng_inject.h ng_rate_live) */
    uint32_t floor_fps;         /* the time grid's floor (grid_floor_fps): 30 = the game's frame step is its own 1/30 s */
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
                                 * force_120hz=2, the VRR rule or the flip check); 0 = not yet */
    const struct ng_launch *l;  /* this start's launch block (NULL = none) */
    int force;                  /* the switch force_120hz at the start */
    int back_on;                /* the switch limit_back at the start (a Frame Rates change while the game runs takes
                                 * the game's frame limit by it: ng_change_answer) */
    int no_measure;             /* 1 = the core's display measure will not come (loader/main.c): a notification that
                                 * waited for it goes as the system's answer says */
    int flip_wide;              /* the switch flip_wide at the start: the flip check's limit (ng_flip_limit_us), the
                                 * core's too (ng_inject_run_set) */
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

/* status.txt pace_grid=: the words after vblank_ms=, which say what the time grid's display frame and period are: the
 * frame fitted to the flips, or with `vrr` 1 (struct ng_shared grid_vrr: a screen with VRR by the VRR rule) the core's
 * 119.88 Hz with no fit and the game's own frame time the period follows (`game_ms`, grid_game; core/show.c
 * grid_follow). Ends with a space. Returns the length written (< cap), 0 when it does not fit */
int ng_screen_grid(char *out, size_t cap, int vrr, double game_ms);

/* What holds this start below the mode set, the first that holds (status.txt added_why=; ng_screen_added) */
enum ng_added_why { NG_ADDED_NOT_YET, NG_ADDED_AS_SET, NG_ADDED_RUN, NG_ADDED_DISPLAY, NG_ADDED_MIX, NG_ADDED_RATE, NG_ADDED_LIMIT };

/* status.txt: the line added_why=, every decision that holds this start below the mode set, the first in *head (enum
 * ng_added_why; head may be NULL). Returns the length written (< cap), 0 when it does not fit */
int ng_screen_added(char *out, size_t cap, const struct ng_screen_run *s, int *head);

/* blackbox.txt's lines of added_why='s head (loader/main.c tick): a head is written once it held at two ticks in a row,
 * so one of a single tick (the mix while a stage starts, a flip rate read slow for a while) writes none, and at most
 * NG_ADDED_LOGS lines a start. Returns 1 = write this tick's line */
#define NG_ADDED_LOGS 16
struct ng_added_log {
    int head;  /* the head blackbox.txt last has; -1 = none yet */
    int next;  /* the head at the tick before; -1 = none */
    int lines; /* lines written this start */
};
#define NG_ADDED_LOG_INIT { -1, -1, 0 }
int ng_screen_added_log(struct ng_added_log *g, int head);

/* The player's notification when this start runs another mode than the one set: the text into out, 1; else 0; -1 = not
 * known yet: the system said no, and a display that measures 120 Hz would still give the mode (ng_mode_run_waits: ask
 * again once seen.measured is in, or with no_measure set) */
int ng_screen_note(char *out, size_t cap, const struct ng_screen_run *s);

/* --- A Frame Rates change while the game runs (the switch mode_now=1), as ps5-mvfg's Mode takes effect at once. One
 * place carries it out, loader/main.c mode_change, in this order: the decision (ng_change_next); the ask to the core
 * (ng_change_ask: the mode, a 120 Hz request where it is needed), which the core answers at a frame of the game with the
 * stage ended as at a pause (core/show.c change_step: its memory check, the 120 Hz request, the display measured
 * again, the mode and the frame limit it decides by); the answer (ng_change_answer); then the game's frame limit as a
 * start made for the mode now would leave it (ng_change_limit), the screen kept, the notification (ng_change_note) and
 * status.txt mode_change= (ng_change_status). Unlocked, to or from it, waits for the next start: the core decides it
 * once for its life (core/show.c show_first_rate). So do the upscaler's and graphics' autos, which are code patches of
 * the launch */
struct ng_change {
    int asked;                  /* the mode asked of the core, -1 = none waits */
    int from;                   /* the mode that ran the start when asked */
    int hz;                     /* 1 = 120 Hz output asked for with it */
    int why;                    /* the core's last answer (enum ng_change_why) */
    int refused;                /* the setting the core refused, -1 = none: not asked again until the setting changes */
    int refused_mode;           /* the mode the last refusal was for */
    uint64_t refused_bytes;     /* NG_CHANGE_MEMORY: the memory FSR3 would take for two added frames */
    int applied;                /* changes applied so far at this start */
    int last_from, last_to;     /* the last one applied */
    uint32_t last_did;          /* what the core did for it (struct ng_shared change_did, NG_CHANGE_DID_*) */
    int32_t last_offer, last_rc; /* the system's answers then (launch block hz_supported, hz_rc) */
    double last_hz_ms;          /* the question and request on the game's flip thread, in ms */
    int last_act, last_act_rc;  /* its frame limit (ng_change_limit) and loader/inject.c ng_inject_limit_live's answer:
                                 * 1 written, 0 nothing to write, -1 could not */
    int limit_act, limit_rc;    /* the last write of the frame limit while the game runs, for status.txt
                                 * frame_limit=: limit_rc 0 = none yet */
};
#define NG_CHANGE_INIT { .asked = -1, .from = -1, .refused = -1, .refused_mode = -1 }

enum ng_change_next {
    NG_CHANGE_NEXT_NONE,     /* the setting is the mode the start runs */
    NG_CHANGE_NEXT_START,    /* waits for the next game start: mode_now=0 */
    NG_CHANGE_NEXT_UNLOCKED, /* waits for the next game start: to or from Unlocked */
    NG_CHANGE_NEXT_REFUSED,  /* the core refused this setting: not asked again until the setting changes */
    NG_CHANGE_NEXT_ASK,      /* ask the core now */
    NG_CHANGE_NEXT_WAIT,     /* asked, the core's answer not in yet */
};

/* What a Frame Rates setting `want` asks while the start runs the mode `running` (struct ng_screen_run mode), with the
 * switch mode_now `now` */
int ng_change_next(const struct ng_change *c, int want, int running, int now);

/* The ask (NG_CHANGE_NEXT_ASK): c->asked, c->hz. The core takes s->back_on with it (struct ng_shared change_back_on) */
void ng_change_ask(struct ng_change *c, const struct ng_screen_run *s, int want);

/* The core's answer (struct ng_shared change_why, change_did, change_bytes, change_hz_ticks), with s->l the launch block
 * as the core left it. Applied: s->mode is the mode asked (by_preset: the preset set it), and with a 120 Hz mode
 * s->limit_back by common/ng_launch.h ng_mode_change_back as the core decided; returns 1. Refused: nothing changes,
 * returns 0 */
int ng_change_answer(struct ng_change *c, struct ng_screen_run *s, const struct ng_shared *p, int by_preset);

/* The game's frame limit after a change applied (s->mode the mode set, `run` the one the start runs now,
 * ng_screen_mode), as a start made for that mode now would leave it: 1 = lifted (the mode lifts it and runs, or a 120
 * Hz mode runs as 30 to 60 with the limit kept lifted: limit_back=0 after a refused request, no answer), 0 = the game's
 * own (30 to 60; or s->limit_back > 0: the system's "no" with limit_back=1, a screen that offers none) */
int ng_change_limit(const struct ng_screen_run *s, int run);

/* A refused setting is asked again once the setting changed since */
void ng_change_refusal_clear(struct ng_change *c, int want);

/* The player's notification for the core's answer. 1 = text in out */
int ng_change_note(char *out, size_t cap, const struct ng_change *c, const struct ng_screen_run *s);

/* status.txt mode_change=: what a Frame Rates change while the game runs applied and what waits. Returns the length
 * written (< cap), 0 when it does not fit */
int ng_change_status(char *out, size_t cap, const struct ng_change *c, const struct ng_screen_run *s, int want, int now);

/* The game's frame limit lifted while the game runs (loader/inject.c ng_inject_limit_live, ng_inject_limit_hold;
 * ps5-mvfg's live_step): `have` the game's frame step now, `lifted` NG's value, `stock` the game's as it ships, `n` its
 * frame step count (games/<name> step_count). 0 = NG's already, nothing to write; 1 = write `lifted`: the step holds
 * the stock value or the game's own 1.0f / n (ng_screen_step_back); -1 = nothing may be written: neither (not a value
 * NG knows, another tool's) */
int ng_screen_step_lift(const uint8_t have[4], const uint8_t lifted[4], const uint8_t stock[4], int32_t n);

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
