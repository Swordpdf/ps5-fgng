/* screen.c - what NG knows of the screen from one game start to the next: does it offer 120 Hz output.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The modes 40 to 120 and 60 to 120 need a 120 Hz screen. The system answers that only inside the game, at its first
 * registration of its scan-out buffers (core/regstub.c asks there, at every start), and that is after the launch stop,
 * where the game's frame limit is lifted and the mode's patches (the upscaler's and graphics' autos) go in. The loader
 * cannot ask before: the question needs the game's video output, and the payload SDK has no call for the loader. So:
 *   - each start's answer is kept here (state/screen.txt), and the next start uses it: a 120 Hz mode on a screen
 *     that offered none starts as 30 to 60 (ng_mode_launch: no frame limit lifted, no 120 Hz asked, the autos as for
 *     30 to 60). The question is still put at that start, so a 120 Hz screen plugged in since is found and the start
 *     after it gets its mode again;
 *   - at a start with no such knowledge (the first, or a screen changed since), the answer makes the start run as 30
 *     to 60 all the same (ng_mode_run): the core shows by it; the game's frame limit stays lifted unless the trial
 *     switch limit_back puts it back (loader/inject.c, ng_screen_step_back), and the autos stay as the mode set them
 *     until the next start.
 *   - an error code from the system's question counts as no 120 Hz (ng_screen_answer): one failed question makes the
 *     next start a 30 to 60 one, which asks again.
 * ps5-mvfg's AUTO learns the screen the same way (IsOutputSupported at its bring-up, m3b3/menu.inc menu_hz_apply) and
 * its first-install preset takes effect at the next launch.
 * The setting `mode` itself is never changed: the player's choice stays, the status line and a notification say why
 * this start runs another one.
 */
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "../common/ng_patch.h"
#include "preset.h"
#include "screen.h"

static const char *mode_name(int mode)
{
    return mode == 1 ? "40 to 120" : mode == 2 ? "60 to 120" : mode == 3 ? "Unlocked" : "30 to 60";
}

int ng_screen_read(const char *path)
{
    char text[256];
    const int fd = open(path, O_RDONLY);
    if (fd < 0)
        return NG_SCREEN_UNKNOWN;
    const ssize_t n = read(fd, text, sizeof text - 1);
    close(fd);
    if (n <= 0)
        return NG_SCREEN_UNKNOWN;
    text[n] = 0;
    for (const char *p = text; (p = strstr(p, "hz120=")) != NULL; p += 6)
        if (p == text || p[-1] == '\n')
            return p[6] == '1' && (p[7] == '\n' || !p[7]) ? 1 : p[6] == '0' && (p[7] == '\n' || !p[7]) ? 0 : NG_SCREEN_UNKNOWN;
    return NG_SCREEN_UNKNOWN;
}

int ng_screen_answer(const struct ng_launch *l)
{
    if (!l || l->magic != NG_LAUNCH_MAGIC || l->hz_asked != 2)
        return NG_SCREEN_UNKNOWN;
    return l->hz_supported > 0; /* an error code (the system refuses the question) counts as none */
}

int ng_screen_keep(const char *path, const struct ng_launch *l, int known)
{
    const int now = ng_screen_answer(l);
    if (now == NG_SCREEN_UNKNOWN || now == known)
        return 0;
    char text[200], tmp[300];
    const int n = snprintf(text, sizeof text,
                           "# what the screen offered at the last game start (loader/screen.c): 120 Hz output 1 = yes, 0 = no\n"
                           "hz120=%d\n", now);
    if (n <= 0 || (size_t)n >= sizeof text || snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp)
        return -1;
    const int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
        return -1;
    const ssize_t w = write(fd, text, (size_t)n);
    close(fd);
    if (w != n || rename(tmp, path) != 0) {
        unlink(tmp);
        return -1;
    }
    return 1;
}

int ng_screen_mode(const struct ng_screen_run *s)
{
    if (s->launch < 0)
        return s->mode;
    const int run = ng_mode_run(s->mode, s->l);
    /* no answer, but the core measured the display: not 120 Hz, the core shows as 30 to 60 (core/core.h mode_run, the
     * same test: a frame of 10 ms or more). An answer wins over a measure taken while the output may still switch */
    return ng_mode_asks_120hz(run) && ng_launch_120hz(s->l) < 0 && s->display_ms >= 10.0 ? 0 : run;
}

int ng_screen_status(char *out, size_t cap, const struct ng_screen_run *s)
{
    const struct ng_launch *l = s->l;
    const int now = ng_screen_answer(l), run = ng_screen_mode(s);
    static const char *const said[] = { "no", "yes" };
    char asked[96];
    if (s->launch < 0 || !l)
        snprintf(asked, sizeof asked, "no launch of NG's at this start");
    else if (now == NG_SCREEN_UNKNOWN)
        snprintf(asked, sizeof asked, "not answered (the system's video functions not found, or no call seen)");
    else if (l->hz_want == 1)
        snprintf(asked, sizeof asked, "offered %#x, 120 Hz requested: answer %#x", (unsigned)l->hz_supported, (unsigned)l->hz_rc);
    else
        snprintf(asked, sizeof asked, "offered %#x, not requested", (unsigned)l->hz_supported);
    int n = snprintf(out, cap, "screen_120hz=%s (this start: %s; known at the launch: %s)\n",
                     now == NG_SCREEN_UNKNOWN ? (s->known == NG_SCREEN_UNKNOWN ? "not known" : said[s->known]) : said[now],
                     asked, s->known == NG_SCREEN_UNKNOWN ? "not known" : said[s->known]);
    if (n <= 0 || (size_t)n >= cap)
        return 0;
    const char *const from = s->by_preset ? "the preset's" : "set in settings.txt or the game's menu";
    int m;
    if (run == s->mode) {
        m = snprintf(out + n, cap - (size_t)n, "mode_run=%d (%s): as set (%s)\n", run, mode_name(run), from);
    } else if (s->launch >= 0 && s->launch != s->mode) {
        m = snprintf(out + n, cap - (size_t)n,
                     "mode_run=%d (%s) for this start: mode=%d (%s, %s) needs a 120 Hz screen, and this screen offered none "
                     "at the last start, so the start was made for 30 to 60 (frame limit, upscaler and graphics)%s\n",
                     run, mode_name(run), s->mode, mode_name(s->mode), from,
                     now == 1 ? ". It offers 120 Hz now: the next start is made for the mode set" : "");
    } else if (ng_launch_120hz(l) == 0) {
        const char *back = s->limit_back > 0 ? "the game's frame limit is back"
                           : s->limit_back < 0 ? "the game's frame limit could NOT be put back (it stays lifted)"
                           : s->unlock > 0 ? "the game's frame limit stays lifted (limit_back=0)"
                                           : "the game's frame limit was not lifted";
        char why[64];
        if (l->hz_supported <= 0)
            snprintf(why, sizeof why, "this screen offers none (answer %#x)", (unsigned)l->hz_supported);
        else
            snprintf(why, sizeof why, "the system refused it (answer %#x)", (unsigned)l->hz_rc);
        m = snprintf(out + n, cap - (size_t)n,
                     "mode_run=%d (%s) for this start: mode=%d (%s, %s) needs a 120 Hz screen, and %s. Since the answer "
                     "came: %s; the upscaler and graphics stay as for %s until the next start%s\n",
                     run, mode_name(run), s->mode, mode_name(s->mode), from, why, back, mode_name(s->mode),
                     now == 0 ? ", which is made for 30 to 60" : "");
    } else {
        m = snprintf(out + n, cap - (size_t)n,
                     "mode_run=%d (%s) for this start: mode=%d (%s, %s) needs a 120 Hz screen, and the display measures "
                     "%.2f ms a frame: the core shows as 30 to 60 (no answer from the system: the frame limit stays as "
                     "the launch set it)\n",
                     run, mode_name(run), s->mode, mode_name(s->mode), from, s->display_ms);
    }
    if (m <= 0 || (size_t)m >= cap - (size_t)n)
        return 0;
    return n + m;
}

int ng_screen_note(char *out, size_t cap, const struct ng_screen_run *s)
{
    const int run = ng_screen_mode(s);
    if (run == s->mode || !ng_mode_asks_120hz(s->mode))
        return 0;
    snprintf(out, cap, "%s FPS needs a 120 Hz screen, and this one offers none: the game runs at %s FPS.",
             mode_name(s->mode), mode_name(run));
    return 1;
}

int ng_screen_step_back(uint8_t put[4], const uint8_t have[4], const uint8_t lifted[4], int32_t n)
{
    if (n < 1 || n > 240)
        return -1;
    const float step = 1.0f / (float)n; /* the game's own: vcvtsi2ss, then vdivss of 1.0f (games/gta6/game.c) */
    memcpy(put, &step, 4);
    if (!memcmp(have, put, 4))
        return 0;
    return memcmp(have, lifted, 4) ? -1 : 1;
}

/* --- the console's model --- */

int ng_console_read(const char *path)
{
    char said[16] = "";
    const int fd = open(path, O_RDONLY);
    if (fd < 0)
        return NG_MODEL_UNKNOWN;
    const ssize_t n = read(fd, said, sizeof said - 1);
    close(fd);
    if (n <= 0)
        return NG_MODEL_UNKNOWN;
    return !strncmp(said, "pro", 3) ? NG_MODEL_PRO : !strncmp(said, "base", 4) ? NG_MODEL_BASE : NG_MODEL_UNKNOWN;
}

int ng_console_keep(const char *path, int model)
{
    if ((model != NG_MODEL_PRO && model != NG_MODEL_BASE) || ng_console_read(path) == model)
        return 0;
    char tmp[300];
    if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp)
        return -1;
    const char *text = model == NG_MODEL_PRO ? "pro\n" : "base\n";
    const int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
        return -1;
    const ssize_t w = write(fd, text, strlen(text));
    close(fd);
    if (w != (ssize_t)strlen(text) || rename(tmp, path) != 0) {
        unlink(tmp);
        return -1;
    }
    return 1;
}

int ng_console_told_base(const uint8_t check[16])
{
    static const uint8_t no[3] = { 0x31, 0xc0, 0xc3 }; /* xor eax, eax; ret */
    return !memcmp(check, no, sizeof no);
}

int ng_console_decide(struct ng_console_start *c, const char *path, int now, int told)
{
    const int wrote = c->decided ? c->wrote : 0; /* a second launch stop of the same start (the lookups waited) */
    const int late = c->decided ? c->told_late : 0;
    c->decided = 1;
    c->now = now;
    c->kept = ng_console_read(path);
    c->model = now != NG_MODEL_UNKNOWN ? now : c->kept;
    c->told = told != 0;
    c->start = c->told ? NG_MODEL_BASE : c->model;
    c->told_late = late && !c->told;
    c->wrote = ng_console_keep(path, now);
    if (!c->wrote)
        c->wrote = wrote;
    return c->start;
}

int ng_console_seen(struct ng_console_start *c, int told)
{
    if (!c->decided || c->told || c->told_late || told != 1)
        return 0;
    c->told_late = 1;
    return 1;
}

int ng_start_decide(struct ng_start_made *m, struct ng_cfg *made, struct ng_console_start *c, const char *console_path,
                    const char *settings_path, int now, int told, int screen)
{
    m->model = ng_console_decide(c, console_path, now, told); /* state/console.txt when `now` is not plausible */
    m->told = c->told;
    m->skipped = ng_settings_load(settings_path, m->cfg, m->model);
    m->mode = NG_SW(m->cfg, mode), m->by_preset = ng_preset_sets("mode");
    *made = *m->cfg;
    made->mode = ng_mode_launch(m->mode, screen);
    return m->mode;
}

static const char *model_name(int model)
{
    return model == NG_MODEL_PRO ? "PS5 Pro" : model == NG_MODEL_BASE ? "base PS5" : "not known";
}

int ng_console_status(char *out, size_t cap, const struct ng_console_start *c)
{
    int n;
    if (!c->decided)
        n = snprintf(out, cap, "console=%s (no launch stop at this start: the console as known before it)\n", model_name(c->model));
    else if (c->told && c->model != NG_MODEL_BASE)
        n = snprintf(out, cap, "console=%s, the game was told base PS5 by another tool: NG takes the base PS5's side\n",
                     model_name(c->model));
    else
        n = snprintf(out, cap, "console=%s (%s%s)%s\n", model_name(c->model),
                     c->now != NG_MODEL_UNKNOWN ? "read at the game's start"
                     : c->kept != NG_MODEL_UNKNOWN ? "not readable at the game's start: state/console.txt"
                                                  : "not readable at the game's start, no state/console.txt",
                     c->wrote > 0 ? ", kept in state/console.txt" : c->wrote < 0 ? ", state/console.txt could NOT be written" : "",
                     c->model == NG_MODEL_UNKNOWN ? ": the presets take it as a base PS5"
                     : c->told ? "; the game's Pro check answers \"no\" too" : "");
    /* told after the launch stop: the presets, the patches and the mode were made for the side the stop decided */
    if (n > 0 && (size_t)n < cap && c->decided && c->told_late) {
        out[--n] = 0;
        const int more = snprintf(out + n, cap - (size_t)n, "%s\n", c->start == NG_MODEL_PRO
                                  ? "; the game was told base PS5 by another tool only after NG's launch stop: this start "
                                    "keeps the PS5 Pro's side (presets, patches, mode) while the game runs as a base PS5"
                                  : "; the game's Pro check answers \"no\" too (another tool's write after NG's launch stop)");
        n = more > 0 ? n + more : -1;
    }
    return n > 0 && (size_t)n < cap ? n : 0;
}
