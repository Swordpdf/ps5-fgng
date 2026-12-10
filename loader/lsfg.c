/* lsfg.c - the loader's part of LSFG: the user's lsfg.ngp checked before the core goes in, and its status line.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The file sits next to the core image (/data/ps5-fg-ng/lsfg.ngp). The loader reads it once, checks its header,
 * entries and sum (common/ng_lsfg_file.h) and hands its path, size and sum to the core in struct ng_shared. The core
 * reads it itself inside the game when LSFG starts (core/lsfg.c), as the stub reads the core image, and uses it only
 * if it still has that sum. Nothing of the file is logged or sent anywhere.
 */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../common/ng_lsfg_file.h"
#include "../common/ng_shader_file.h"
#include "lsfg.h"

static int check(struct ng_shared *s, const char *path, uint32_t set)
{
    struct stat st;
    if (stat(path, &st) != 0)
        return NGP_MISSING;
    if (!S_ISREG(st.st_mode) || st.st_size <= 0 || (uint64_t)st.st_size > NGP_MAX_BYTES)
        return NGP_UNREADABLE;
    const uint64_t bytes = (uint64_t)st.st_size;
    uint8_t *p = malloc(bytes);
    const int fd = open(path, O_RDONLY);
    uint64_t done = 0;
    while (p && fd >= 0 && done < bytes) {
        const ssize_t n = read(fd, p + done, bytes - done);
        if (n <= 0)
            break;
        done += (uint64_t)n;
    }
    if (fd >= 0)
        close(fd);
    int why = !p || done != bytes ? NGP_UNREADABLE : ngp_check(p, bytes, bytes, NGS_MAGIC, 1);
    if (why == NGP_OK && !(((const struct ngp_header *)p)->sets >> set & 1))
        why = NGP_NO_SET;
    if (why == NGP_OK) {
        s->lsfg_file_bytes = bytes;
        s->lsfg_file_sum = ngp_fnv64(NGP_FNV64_START, p, bytes);
        s->lsfg_dll_version = ((const struct ngp_header *)p)->dll_version;
    }
    free(p);
    return why;
}

void ng_lsfg_hand(struct ng_shared *s, const char *core_path, const struct ng_cfg *cfg)
{
    s->lsfg_file_bytes = 0;
    if (NG_SW(cfg, generator) != 2) {
        s->lsfg_file = NGP_NOT_ASKED;
        return;
    }
    /* next to the core image */
    const char *slash = strrchr(core_path, '/');
    const int dir = slash ? (int)(slash - core_path) : 0;
    if (snprintf(s->lsfg_path, sizeof s->lsfg_path, "%.*s/lsfg.ngp", dir, core_path) >= (int)sizeof s->lsfg_path) {
        s->lsfg_file = NGP_UNREADABLE;
        return;
    }
    s->lsfg_file = (uint32_t)check(s, s->lsfg_path, NG_SW(cfg, lsfg_perf) ? NGP_SET_PERFORMANCE : NGP_SET_QUALITY);
}

int ng_lsfg_status(char *out, size_t room, const struct ng_shared *p)
{
    static const char *const file[] = { "ok", "lsfg.ngp not looked at (generator was not 2 when the game started)",
                                        "no lsfg.ngp in /data/ps5-fg-ng (docs/LSFG.md says how to make it)",
                                        "lsfg.ngp could not be read", "not an lsfg.ngp file",
                                        "lsfg.ngp is from another version of the tool: make it again",
                                        "lsfg.ngp is damaged: make it again",
                                        "lsfg.ngp lacks the shader set lsfg_perf asks for",
                                        "lsfg.ngp changed after the loader checked it" };
    static const char *const why[] = { "", "its file (see file)", "NG's GPU block is too small",
                                       "a shader of the set is missing in lsfg.ngp",
                                       "a shader in lsfg.ngp is not usable", "a shader's bindings are not LSFG's",
                                       "its code and tables do not fit NG's GPU block",
                                       "its mipmaps or generate table is too big", "the display size changed",
                                       "too little free memory", "memory refused", "memory not mapped",
                                       "lsfg.ngp could not be read again" };
    static const char *const state[] = { "not started", "off (generator is not 2)", "waiting for the first frames",
                                         "on", "refused: MOTION runs", "cannot run: MOTION runs",
                                         "reading lsfg.ngp (the mix is shown)" };
    /* the LSFG Guard (core/guard.c) */
    static const char *const guard[] = { "off", "waiting for the game's motion", "on", "memory refused",
                                         "render size outgrew its memory" };
    const int absent = ngp_absent(p->lsfg_file); /* core/lsfg.c lsfg_absent */
    /* generator 0 or 1, and not 2 since the game started: nothing of LSFG ran, no line */
    if (p->lsfg_file == NGP_NOT_ASKED && p->cfg.generator != 2 && p->lsfg_state <= 1) {
        if (room)
            *out = 0;
        return 0;
    }
    /* generator 2 without the file: NG runs exactly as with generator 0, and this one plain line says why */
    if (absent && p->lsfg_state <= 1)
        return snprintf(out, room, "lsfg=%s: MOTION runs, as with generator 0\n", file[p->lsfg_file]);
    return snprintf(out, room,
                    "lsfg=state %u (%s) why %d (%s) file %u (%s) dll %x set %s flow %u asked %llu gpu %u generated %u "
                    "warmup %u passes %u words %u guard %u (%s) %u frames %llu bytes\n",
                    p->lsfg_state, p->lsfg_state < sizeof state / sizeof state[0] ? state[p->lsfg_state] : "?", p->lsfg_why,
                    p->lsfg_why >= 0 && p->lsfg_why < (int)(sizeof why / sizeof why[0]) ? why[p->lsfg_why] : "?",
                    p->lsfg_file, p->lsfg_file < sizeof file / sizeof file[0] ? file[p->lsfg_file] : "?",
                    p->lsfg_dll_version, p->lsfg_set ? "quality" : "performance", p->lsfg_flow,
                    (unsigned long long)p->lsfg_bytes, p->lsfg_gpu, p->lsfg_generated, p->lsfg_warmup, p->lsfg_passes,
                    p->lsfg_words, p->guard_state,
                    p->guard_state < sizeof guard / sizeof guard[0] ? guard[p->guard_state] : "?", p->guard_frames,
                    (unsigned long long)p->guard_bytes);
}

int ng_lsfg_generator(const struct ng_shared *p, const struct ng_cfg *cfg)
{
    const int generator = NG_SW(cfg, generator);
    return generator == 2 && ngp_absent(p->lsfg_file) ? 0 : generator;
}

const char *ng_lsfg_note(const struct ng_shared *p, const struct ng_cfg *cfg)
{
    return NG_SW(cfg, enabled) && NG_SW(cfg, mode) != 3 && NG_SW(cfg, generator) == 2 && !ng_lsfg_generator(p, cfg)
               ? "LSFG needs lsfg.ngp in /data/ps5-fg-ng at the game's start: MOTION runs in its place (Generator row: "
                 "pick FSR3, or step it and back to MOTION)."
               : "";
}
