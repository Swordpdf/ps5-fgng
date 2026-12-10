/* lsfg_test.h - LSFG (core/lsfg.c, loader/lsfg.c) in inject_test: the stand-in GPU's part and the sessions.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Included by inject_test.c before main(). The shaders are stand-ins: lsfg_test.ngp is made by
 * tests/host/lsfg_import_test.py from a synthetic Lossless.dll whose modules bind what ps5-mvfg's chain binds. The
 * stand-in GPU runs none of them. It finds which module a dispatch runs by its code, notes the order and the
 * barriers, and follows every table: each texture read must have been written by an earlier pass with a barrier
 * between (or be a game frame, or the black 1x1), each sampler must be one of LSFG's three, the history slots must
 * be the frames Sword's chain reads (beta: f-2, f-1, f; gamma and delta: f-1, f), and generate must read the game's
 * two frames and write the buffer that is flipped, at the right time (1/2, or 1/3 and 2/3).
 *
 * The two warm-up flips read history nothing wrote yet (as Sword's chain does): only there are history reads let be.
 *
 * Sessions (generator 2):
 *   performance, one added frame; performance, two (mode "40 to 120", 4K, flow auto = 50 %); quality, one added frame
 *   refused, MOTION in its place: no file, a damaged file, a file without the set asked for, a file that changed after
 *   the loader's check, a module whose bindings are not LSFG's, too little memory
 *   no file at all: exactly generator 0 (the same flips, passes, banners and counters), plus one plain status line
 *   switched at run time (the review): to generator 0 in a gap (LSFG's first frames again) while the GPU is late, back
 *   to 2, then 10-bit frames (hdr = 1): one generator holds work memory, the old block goes back only once nothing of
 *   it is in flight, no block is left at the stop, and every added frame flipped was made in that flip
 *   two added frames from a resume ("40 to 120", the core's run_mode put there by hand while paused), after LSFG
 *   started with one added frame: it starts anew with two. A state the loader no longer makes (run_mode is the
 *   start's, and a start for 40 to 120 sizes LSFG for two added frames even while the flip check, force_120hz=1, still
 *   adds one), kept as a guard for memory and tables sized for one added frame
 * In every session: the text layer draws into LSFG's added frames and the game's, and no generator reads NG's text.
 */
#include <sys/stat.h>

#include "../../common/ng_lsfg_file.h"
#include "../../loader/lsfg.h"

static const char *lt_ngp, *lt_ngp_perf; /* argv[3], argv[4] */
static uint8_t *lt_file;
static uint64_t lt_file_bytes;
static uint32_t lt_set, lt_chans;
static struct { uint32_t sid; const struct ngs_header *sh; } lt_mod[NGP_MAX_MODULES];
static int lt_nmod;
static struct { uint64_t at; int frame; uint32_t barrier; } lt_img[2048];
static int lt_nimg, lt_frame, lt_bad, lt_index;
static uint32_t lt_barriers, lt_seq[400], lt_nseq;
static uint64_t lt_game[2], lt_gen_out[2];
static float lt_gen_ts[2];
static int lt_gens, lt_first[32], lt_nfirst;
static int lt_flip_bad; /* this flip's; the warm-up flips read history nothing wrote yet, as Sword's do */
static char lt_why[160], lt_flip_why[160];
static uint32_t lt_cb[65536]; /* 166 dispatches a flip do not fit inject_test's 4096 words */

static const uint16_t lt_ids[2][26] = {
    { 255, 256, 290, 291, 292, 293, 298, 299, 300, 301, 302, 280, 282, 283, 284, 285,
      280, 286, 287, 288, 289, 281, 294, 295, 296, 297 },
    { 255, 256, 267, 268, 269, 270, 275, 276, 277, 278, 279, 257, 259, 260, 261, 262,
      257, 263, 264, 265, 266, 258, 271, 272, 273, 274 },
};
#define LT_BARRIER 0xffffffffu

static void lt_fail(const char *why)
{
    if (!lt_bad++)
        snprintf(lt_why, sizeof lt_why, "%s (flip %d, pass %u)", why, lt_frame, lt_nseq);
}

/* a history read: wrong only once the warm-up flips have filled the history */
static void lt_fail_history(const char *why)
{
    if (!lt_flip_bad++)
        snprintf(lt_flip_why, sizeof lt_flip_why, "%s (flip %d, pass %u)", why, lt_frame, lt_nseq);
}

static void lsfg_wait(void)
{
    lt_barriers++;
    if (lt_nseq < 400)
        lt_seq[lt_nseq++] = LT_BARRIER;
}

/* the modules of one set of the file, as the core sees them */
static void lt_load(const char *path, uint32_t set)
{
    free(lt_file);
    size_t n;
    lt_file = read_file(path, &n);
    lt_file_bytes = n;
    lt_set = set, lt_chans = set ? 4 : 2, lt_nmod = 0;
    const struct ngp_header *h = (const void *)lt_file;
    const struct ngp_entry *e = (const void *)(h + 1);
    for (uint32_t i = 0; i < h->module_count; i++)
        if (e[i].set == set) {
            lt_mod[lt_nmod].sid = e[i].shader_id;
            lt_mod[lt_nmod++].sh = (const void *)(lt_file + e[i].offset);
        }
}

static int lt_written(uint64_t at)
{
    for (int i = lt_nimg - 1; i >= 0; i--)
        if (lt_img[i].at == at)
            return i;
    return -1;
}

static int lsfg_gpu(uint64_t code, const uint32_t *user, const uint32_t *groups, const uint32_t *threads)
{
    (void)threads;
    int m = -1;
    for (int i = 0; i < lt_nmod && m < 0; i++)
        if (!memcmp((const void *)(uintptr_t)code, (const uint8_t *)lt_mod[i].sh + lt_mod[i].sh->header_bytes,
                    lt_mod[i].sh->code_bytes))
            m = i;
    if (m < 0)
        return -60; /* code that is no module of the file */
    const struct ngs_header *sh = lt_mod[m].sh;
    const uint32_t sid = lt_mod[m].sid;
    if (lt_nseq < 400)
        lt_seq[lt_nseq++] = sid;
    if (!groups[0] || !groups[1])
        lt_fail("an empty dispatch");
    const uint8_t *t = (const uint8_t *)(uintptr_t)(0x200000000ull | user[sh->table_user_word]);
    const struct ngs_binding *b = (const void *)(sh + 1);
    uint64_t tex[16];
    int ntex = 0, nw = 0;
    const float *ubo = 0;
    for (uint32_t i = 0; i < sh->binding_count; i++) {
        const uint32_t *e = (const uint32_t *)(t + b[i].offset);
        const uint64_t at = (uint64_t)e[0] << 8 | (uint64_t)(e[1] & 0xff) << 40;
        if (b[i].type == NGS_UNIFORM_BUFFER) {
            ubo = (const float *)(uintptr_t)(e[0] | (uint64_t)(e[1] & 0xffff) << 32);
            if (e[2] != 3)
                lt_fail("constants not 48 bytes");
        } else if (b[i].type == NGS_SAMPLER) {
            if (!((e[8] == 0x1b6 && (e[11] == 0 || e[11] == 0x80000000u)) || (e[8] == 0x92 && e[11] == 0)) ||
                e[10] != 0x09500000u)
                lt_fail("a sampler that is none of LSFG's three");
        } else if (b[i].type == NGS_TEXTURE) {
            const uint32_t w1 = ((e[2] & 0x3fff) << 2 | e[1] >> 30), h1 = e[2] >> 14 & 0x3fff;
            const int k = lt_written(at);
            if (at == lt_game[0] || at == lt_game[1] || (w1 == 0 && h1 == 0))
                ; /* a game frame, or the black 1x1 */
            else if (k < 0)
                lt_fail_history("a texture read that nothing wrote");
            else if (lt_img[k].barrier >= lt_barriers)
                lt_fail("a texture read without a barrier after its write");
            if (ntex < 16)
                tex[ntex++] = at;
        } else if (b[i].type == NGS_STORAGE_IMAGE) {
            const int k = lt_written(at);
            if (k >= 0)
                lt_img[k].frame = lt_frame, lt_img[k].barrier = lt_barriers;
            else if (lt_nimg < 2048)
                lt_img[lt_nimg].at = at, lt_img[lt_nimg].frame = lt_frame, lt_img[lt_nimg++].barrier = lt_barriers;
            nw++;
            if (sid == 256 && nw == 1 && lt_gens < 2)
                lt_gen_out[lt_gens] = at;
        }
    }
    const uint32_t c = lt_chans;
#define FRAME_OF(i) (lt_written(tex[i]) >= 0 ? lt_img[lt_written(tex[i])].frame : -100)
    if (sid == lt_ids[lt_set][6]) { /* beta 0: alpha's outputs of f-2, f-1, f, in that order */
        for (uint32_t i = 0; i < 3 * c && (int)i < ntex; i++)
            if (FRAME_OF(i) != lt_frame - 2 + (int)(i / c))
                lt_fail_history("beta reads the wrong history slot");
    }
    if (sid == lt_ids[lt_set][11] || sid == lt_ids[lt_set][21]) { /* gamma 0 and delta 0 (one module), delta 5 */
        for (uint32_t i = 0; i < 2 * c && (int)i < ntex; i++)
            if (FRAME_OF(i) != lt_frame - 1 + (int)(i / c))
                lt_fail_history("gamma or delta reads the wrong history slot");
        if (ubo && sid == lt_ids[lt_set][11] && lt_nfirst < 32) /* first_iter * 2 + first_iter_s */
            lt_first[lt_nfirst++] = (int)(((const uint32_t *)ubo)[2] * 2 + ((const uint32_t *)ubo)[3]);
    }
    if (sid == lt_ids[lt_set][0] && (ntex != 1 || tex[0] != lt_game[1]))
        lt_fail("mipmaps does not read the newer game frame");
    if (sid == lt_ids[lt_set][0] && ntex >= 1)
        text_in_inputs += text_seen(tex[0]); /* NG's text is drawn after the generator: never in what it reads */
    if (sid == 256) {
        /* lt_game[0]: the older frame without NG's text, its copy in block 2 when the text went into it (core/text.c) */
        if (ntex != 5 || tex[0] != lt_game[0] || tex[1] != lt_game[1])
            lt_fail("generate does not read the older (without NG's text), then the newer game frame");
        text_in_inputs += text_seen(tex[0]) + text_seen(tex[1]);
        if (!ubo || ((const uint32_t *)ubo)[2] || ((const uint32_t *)ubo)[3] || ubo[8] != 0.5f)
            lt_fail("generate's constants");
        if (lt_gens < 2 && ubo)
            lt_gen_ts[lt_gens] = ubo[7];
        lt_gens++;
    }
#undef FRAME_OF
    return 0;
}

/* the LSFG Guard (core/guard.c) in the stand-in: MOTION's code with its tables in 0xf0000 .. 0xfffff. The snapshot
 * (on the render thread: its tables at 0xf0800), steps 0..3 and the last step per added frame (ring places of 0x800
 * from 0xf1000, tables from 0x100 in). The last step's table, in binding order: its block, the snapshot, the guard
 * buffer, A, B (sampled), the added frame (written), the UI buffer and block */
static int guard_snaps, guard_steps, guard_heads, guard_bad;
static uint64_t guard_dst[2];
static float guard_t[2];
static int guard_gpu(uint64_t code, const uint32_t *user, const uint32_t *groups, const uint32_t *threads)
{
    (void)code, (void)threads;
    const uint32_t off = user[2] & 0x1fffff;
    if (!groups[0] || !groups[1])
        guard_bad++;
    if (off >= 0xf0800 && off < 0xf1000) {
        guard_snaps++;
        return 0;
    }
    if (off < 0xf1000 || off >= 0xf1000 + 4 * 0x800 || (off - 0xf1000) % 0x800 < 0x100)
        return -70; /* none of the Guard's tables */
    const uint32_t tix = ((off - 0xf1000) % 0x800 - 0x100) / 0x100;
    if (tix < 4) {
        guard_bad += guard_heads != 0 || guard_steps != (int)tix; /* steps 0..3 once, in order, before the last */
        guard_steps++;
        return 0;
    }
    const struct { uint32_t ubo[4], snap[4], guard[4], a[12], b[12], dst[8], uibuf[4], uiblk[4]; } *t =
        (void *)(uintptr_t)(0x200000000ull | user[2]);
    const uint64_t a_at = (uint64_t)t->a[0] << 8 | (uint64_t)(t->a[1] & 0xff) << 40;
    const uint64_t b_at = (uint64_t)t->b[0] << 8 | (uint64_t)(t->b[1] & 0xff) << 40;
    const uint64_t to = (uint64_t)t->dst[0] << 8 | (uint64_t)(t->dst[1] & 0xff) << 40;
    const struct { int32_t render_w, render_h, display_w, display_h; float t; uint32_t cur, prev, flags; } *block = (const void *)(uintptr_t)(t->ubo[0] | (uint64_t)(t->ubo[1] & 0xffff) << 32);
    const uint32_t *ui = (const uint32_t *)(uintptr_t)(t->uiblk[0] | (uint64_t)(t->uiblk[1] & 0xffff) << 32);
    /* the last step is the head fix's variant (guard_head: guard.comp -DHEADFIX=1), not MOTION's (guard_apply) */
    guard_bad += hz_n <= 13 || strcmp(hz_sh[13].name, "motion/guard_head") || (code & 0x1fffff) != hz_sh[13].code_at;
    guard_bad += guard_steps != 4 || tix - 4 != (uint32_t)guard_heads || a_at != lt_game[0] || b_at != lt_game[1] ||
                 block->render_w != 256 || block->render_h != 144 || ui[0] != 0; /* no UI masks: flags 0 */
    if (guard_heads < 2)
        guard_dst[guard_heads] = to, guard_t[guard_heads] = block->t;
    guard_heads++;
    return 0;
}

/* the order Sword's chain dispatches in, barriers included (lsfg_chain.cpp) */
static uint32_t lt_want(uint32_t *out, int gens)
{
    const uint16_t *id = lt_ids[lt_set];
    uint32_t n = 0;
    out[n++] = LT_BARRIER, out[n++] = id[0];
    for (int st = 0; st < 4; st++) {
        out[n++] = LT_BARRIER;
        for (int l = 0; l < 7; l++)
            out[n++] = id[2 + st];
    }
    for (int st = 0; st < 5; st++)
        out[n++] = LT_BARRIER, out[n++] = id[6 + st];
    for (int j = 0; j < gens; j++) {
        for (int i = 0; i < 7; i++) {
            for (int st = 0; st < 5; st++)
                out[n++] = LT_BARRIER, out[n++] = id[11 + st];
            for (int st = 0; i >= 4 && st < 10; st++)
                out[n++] = LT_BARRIER, out[n++] = id[16 + st];
        }
        out[n++] = LT_BARRIER, out[n++] = id[1];
    }
    return n;
}

struct lt_result {
    int lsfg_flips, warm, wrong, motion_runs, warps, stale, two, leaks, gpu_late_drop, motion_early_drop, blocks;
    int guarded, guard_wrong; /* flips the LSFG Guard ran in (core/guard.c), and those it ran wrong in */
    int guard_blocks, guard_leaks, guard_dropped; /* its memory: blocks taken, not given back, given back before the stop */
    uint32_t state, why, file, banners;
    uint64_t bytes, shape;
};

/* what a session does at flip i before the game's flip; `on` = the flip LSFG first made frames (-1 before). *index:
 * the game's buffer this flip */
struct lt_case {
    const char *file;
    int damage;
    uint32_t width, height, blocks, mode, perf, fast;
    int32_t generator;
    uint64_t free_bytes;
    int frames; /* flips after the game's upscaler is there */
    void (*script)(struct session *t, int i, int on, int *index);
};

static int lt_silent_from = -1, lt_silent_to = -1, lt_back_at = -1; /* lt_script_switch's moments */
/* a late GPU: while lt_late, each flip's commands wait here; the first flip after, the GPU runs them all in order
 * before the game's next flip (as a GPU some frames behind, which still runs everything it was given) */
static int lt_late;
static int lt_skip; /* set by a script: NG skips this flip (the display not expanded), the game flips its own frame */
static int lt_lost; /* set by a script: the registration is refused (expanded 0) until the script clears it */
static uint64_t lt_format; /* the registered format; 0 = 8-bit (0x80..) */
static int32_t lt_hdr;     /* the setting hdr */
static uint8_t lt_top;     /* each pixel's top byte in the game's buffers at the start (0: left zero, 8-bit) */
static uint64_t lt_reg_to; /* set by a script: the game registers anew with this format before this flip */
static uint32_t lt_lost_copy, lt_lost_rate, lt_lost_back; /* lt_script_lost's looks: the stage and the flip rate */
static uint32_t lt_backlog[8 * 65536], lt_backlog_n;
static uint32_t lt_seg_at[16], lt_seg_n;     /* where each late flip's commands start in the backlog */
static uint64_t lt_seg_drawn[16];            /* the game's frame it drew anew before them (0 = none) */

/* one session: `file` copied to <dir>/lsfg.ngp ("" = none), the loader's check, then the game */
static void lsfg_run(struct session *t, const char *stub_path, const char *core_path, const struct lt_case *c,
                     struct lt_result *r)
{
    memset(r, 0, sizeof *r);
    r->shape = 1469598103934665603ull;
    /* the processor's counter is drawn (inject_test.c): 1000000 ticks a read are a third of a second at the 3 MHz the
     * session names, so the banners follow each other within the flips, and the same flips, banners and counters come
     * out on a busy host as on an idle one. The vblank this makes (half a step) is no 120 Hz one at 3 MHz, as the real
     * one never was, and it is a fast one at the huge rate of the modes that add two frames */
    const uint64_t spin_was = vblank_spin;
    vblank_spin = 0;
    drawn_tsc_set(1000000);
    /* the loader's place: build/host/lsfg_case/lsfg.ngp, next to a core image path */
    static char dir[200], path[260], core_at[260];
    snprintf(dir, sizeof dir, "%.*s/lsfg_case", (int)(strrchr(lt_ngp, '/') - lt_ngp), lt_ngp);
    mkdir(dir, 0755);
    snprintf(path, sizeof path, "%s/lsfg.ngp", dir);
    snprintf(core_at, sizeof core_at, "%s/core.img", dir);
    unlink(path);
    if (*c->file) {
        size_t n;
        uint8_t *p = read_file(c->file, &n);
        if (c->damage == 1) /* a byte of a shader */
            p[n - 9] ^= 0x10;
        if (c->damage == 3) { /* gamma 1's first binding made a texture where it is a sampler, the sums made right */
            const struct ngp_header *h = (const void *)p;
            const struct ngp_entry *e = (const void *)(h + 1);
            for (uint32_t i = 0; i < h->module_count; i++)
                if (e[i].set == 0 && e[i].shader_id == 282) {
                    struct ngs_binding *bb = (void *)(p + e[i].offset + sizeof(struct ngs_header));
                    bb[0].type = NGS_TEXTURE;
                }
            ((struct ngp_header *)p)->body_sum = ngp_fnv64(NGP_FNV64_START, p + sizeof *h, n - sizeof *h);
        }
        FILE *f = fopen(path, "wb");
        fwrite(p, 1, n, f);
        fclose(f);
        free(p);
    }
    lt_load(lt_ngp, c->perf ? 0 : 1);

    static struct ng_launch l;
    memset(&l, 0, sizeof l);
    struct ng_image tiled;
    ng_image_tiled(&tiled, NG_FMT_RGBA8, c->width, c->height);
    const uint64_t bytes = (tiled.bytes + 4096 * 4 - 1) / (4096 * 4) * (4096 * 4);
    l.magic = NG_LAUNCH_MAGIC, l.block_bytes = bytes, l.blocks = c->blocks, l.display_want = c->blocks >= 6 ? 4 : 2;
    l.expanded = 1, l.expand_calls = 1, l.game_count = 2, l.first_index = 2, l.handle = 2;
    l.attribute[1] = (uint64_t)c->width << 32, l.attribute[2] = c->height;
    l.attribute[4] = lt_format ? lt_format : 0x8000000022000000ull;
    uint8_t *mem[8];
    for (uint32_t i = 0; i < c->blocks + 2; i++) {
        mem[i] = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (i < c->blocks)
            l.block_at[i] = (uint64_t)(uintptr_t)mem[i];
        else
            l.game_buffer[i - c->blocks] = overlay_into[i - c->blocks] = (uint64_t)(uintptr_t)mem[i];
        for (uint64_t k = 3; i >= c->blocks && lt_top && k < bytes; k += 4)
            mem[i][k] = lt_top; /* 10-bit words to core/hdr.c's buffer test */
    }
    gpu_mode = GPU_RIGHT, tile_fault = 0, refuse_extra = 0;
    flip_rate = 1, rate_calls = vblank_waits = queue_now = 0;
    start(t, stub_path, core_path);
    t->s->launch_at = (uint64_t)(uintptr_t)&l;
    t->s->stay = 1;
    t->s->tsc_hz = c->mode == 1 || c->fast ? 100000000000000ull : 3000000;
    t->s->cfg.enabled = 1, t->s->cfg.queue = 2, t->s->cfg.guard = 1, t->s->cfg.mode = c->mode;
    t->s->run_mode = c->mode;
    t->s->cfg.generator = c->generator, t->s->cfg.lsfg_perf = c->perf, t->s->cfg.lsfg_flow = 0;
    t->s->cfg.fps_counter = 1, t->s->cfg.intro = 0; /* the rates: the text layer draws each flip */
    t->s->cfg.hdr = lt_hdr;
    t->s->cfg_set = 1;
    struct ng_text *tx = (struct ng_text *)((uint8_t *)t->s + NG_TEXT_OFFSET);
    tx->magic = NG_TEXT_MAGIC; /* the loader's block: the banners can be read */
    struct ng_cfg cfg_copy;
    memcpy(&cfg_copy, (const void *)&t->s->cfg, sizeof cfg_copy);
    ng_lsfg_hand(t->s, core_at, &cfg_copy); /* the loader's part, as on the console */
    if (c->damage == 2) { /* the file changes after the loader's check */
        FILE *f = fopen(path, "r+b");
        fseek(f, -9, SEEK_END);
        fputc(0x5a, f);
        fclose(f);
    }
    fake_free = c->free_bytes;
    t->s->fn_avail_direct = (uint64_t)(uintptr_t)fake_avail;
    /* the game's upscaler as in fsr3_session: MOTION needs it when it takes over */
    struct ng_apply *apply = (struct ng_apply *)((uint8_t *)t->s + NG_APPLY_OFFSET);
    memset(apply, 0, sizeof *apply);
    static uint8_t context[0x12700] __attribute__((aligned(16)));
    static uint32_t render_words[256];
    struct { uint32_t *bottom, *top, *up, *down; uint64_t grow, grow_arg; uint32_t held; } *render_cb = (void *)(context + 0x12610);
    for (int i = 0; i < 8; i++)
        motion_words[i] = 0x11110000u + (uint32_t)i;
    motion_words[1] = 0xc1d00000u, motion_words[2] = 63u | 143u << 14;
    static uint32_t want0[400], want1[400], want2[400];
    const uint32_t warm_n = lt_want(want0, 0), want1_n = lt_want(want1, 1), want2_n = lt_want(want2, 2);
    blends = warps = motion_passes = 0;
    lt_bad = 0, lt_nimg = 0, lt_barriers = 0, text_in_inputs = 0;
    uint64_t bases[16], gbases[16];
    int ngb = 0, nbases = 0, apply_from = -1, prev_warm = -1, run = 0, on = -1, text_before = 0;
    for (int i = 0; i < 3000 && (apply_from < 0 || i < apply_from + c->frames); i++) {
        mem_frame = i;
        if (apply_from < 0 && t->s->copy == NG_COPY_SHOWING && t->s->show_flips > 20) {
            apply_from = i;
            apply->magic = NG_APPLY_MAGIC;
            apply->words_at[NG_APPLY_MOTION] = 1;
            memcpy((void *)apply->words[NG_APPLY_MOTION], motion_words, 32);
            apply->words_at[NG_APPLY_DEPTH] = 1;
            apply->words[NG_APPLY_DEPTH][0] = 0x22220000u;
        }
        if (apply_from >= 0) {
            apply->calls++;
            apply->busy++;
            if (apply->fn_after) {
                render_cb->bottom = render_cb->up = render_words, render_cb->down = render_cb->top = render_words + 256;
                ((void (*)(struct ng_apply *, uint64_t))(uintptr_t)apply->fn_after)(apply, (uint64_t)(uintptr_t)context);
                if (render_cb->up != render_words && gpu_run(render_words, render_cb->up) < 0)
                    fails++;
            }
            apply->busy--;
        }
        lt_index = i & 1;
        if (c->script)
            c->script(t, i, on, &lt_index);
        if (lt_reg_to)
            l.attribute[4] = lt_reg_to, l.expand_calls++, lt_reg_to = 0;
        if (!lt_late && lt_seg_n) { /* the GPU catches up: each flip's frame of the game, then NG's passes, in order */
            for (uint32_t k = 0; k < lt_seg_n; k++) {
                text_game_draws(lt_seg_drawn[k]);
                const uint32_t end = k + 1 < lt_seg_n ? lt_seg_at[k + 1] : lt_backlog_n;
                if (end > lt_seg_at[k] && gpu_run(lt_backlog + lt_seg_at[k], lt_backlog + end) < 0)
                    fails++;
            }
            lt_backlog_n = lt_seg_n = 0;
        }
        guard_steps = guard_heads = 0;
        flip_n = 0, lt_nseq = 0, lt_gens = 0, lt_nfirst = 0, lt_frame = i, lt_flip_bad = 0, text_n = 0, resolve_n = 0, resolve_hdr_n = 0;
        const int blends_was = blends + blends_hdr, motion_was = motion_passes, dispatches_was = gpu_dispatches;
        const int text_was = text_before && lt_index < 2;
        if (lt_index < 2) {
            if (!lt_late)
                text_game_draws(l.game_buffer[lt_index]); /* the game's frame drawn anew: none of NG's text in it */
            lt_game[0] = text_was ? l.block_at[2] : l.game_buffer[1 - lt_index], lt_game[1] = l.game_buffer[lt_index];
        }
        t->dcb = (struct cb_head){ lt_cb, lt_cb + 65536, lt_cb, lt_cb + 65536 };
        l.expanded = !lt_skip && !lt_lost;
        t->stub((uint64_t)(uintptr_t)&t->dcb, 2, (uint64_t)lt_index, 4, 5, 6);
        l.expanded = 1, lt_skip = 0;
        if (t->s->state == NG_ST_LOADED && !t->s->go) {
            mprotect((void *)(uintptr_t)t->s->region, t->s->region_bytes, PROT_READ | PROT_WRITE | PROT_EXEC);
            t->s->go = 1;
        }
        if (lt_late) { /* the game's frame and NG's passes wait for the GPU together */
            const uint32_t words = (uint32_t)(t->dcb.up - lt_cb);
            if (lt_seg_n < 16 && lt_backlog_n + words <= sizeof lt_backlog / 4) {
                lt_seg_at[lt_seg_n] = lt_backlog_n, lt_seg_drawn[lt_seg_n++] = lt_index < 2 ? l.game_buffer[lt_index] : 0;
                memcpy(lt_backlog + lt_backlog_n, lt_cb, words * 4), lt_backlog_n += words;
            } else {
                fails++;
            }
            continue; /* nothing of this flip ran yet: nothing to check */
        }
        if (t->dcb.up != lt_cb && gpu_run(lt_cb, t->dcb.up) < 0) {
            fails++;
            printf("  lsfg: the stand-in GPU refused flip %d\n", i);
        }
        if (lt_index < 2)
            text_before = text_n > 0 && text_into[text_n - 1 < 3 ? text_n - 1 : 3] == l.game_buffer[lt_index];
        if (t->s->motion_base && (!nbases || bases[nbases - 1] != t->s->motion_base) && nbases < 16)
            bases[nbases++] = t->s->motion_base; /* each work block a generator held */
        if (t->s->guard_base && (!ngb || gbases[ngb - 1] != t->s->guard_base) && ngb < 16)
            gbases[ngb++] = t->s->guard_base; /* each block the LSFG Guard held */
        /* review: every added frame flipped is a frame some pass of this flip wrote (the mix, MOTION's resolve,
         * LSFG's generate), never what a buffer held from before */
        uint64_t made[12];
        int nm = 0;
        if (blends + blends_hdr != blends_was)
            made[nm++] = blend_dst;
        for (int k = 0; k < resolve_n && k < 4; k++)
            made[nm++] = resolve_dst[k];
        for (int k = 0; k < resolve_hdr_n && k < 2; k++)
            made[nm++] = resolve_hdr_dst[k];
        for (int k = 0; k < lt_gens && k < 2; k++)
            made[nm++] = lt_gen_out[k];
        for (int j = 0; j + 1 < flip_n; j++) {
            const uint64_t shown = l.block_at[ng_launch_shown((uint32_t)flip_log[j] - 2)];
            int k = 0;
            while (k < nm && made[k] != shown)
                k++;
            if (k == nm && r->stale++ < 2)
                printf("  lsfg: flip %d showed NG's buffer %d, which nothing of this flip wrote\n", i, j);
        }
        r->two += lt_gens == 2 && flip_n == 3;
        r->banners |= 1u << tx->banner;
        /* the flip's shape: what ran and what was shown, to compare two sessions */
        const uint32_t shape[6] = { (uint32_t)flip_n, (uint32_t)resolve_n, (uint32_t)(blends + blends_hdr - blends_was),
                                    (uint32_t)lt_gens, (uint32_t)(motion_passes - motion_was),
                                    (uint32_t)(gpu_dispatches - dispatches_was) };
        for (int k = 0; k < 6; k++)
            r->shape = (r->shape ^ shape[k]) * 1099511628211ull;
        /* this flip's LSFG part: from the barrier before its mipmaps */
        uint32_t from = 0;
        while (from < lt_nseq && lt_seq[from] != lt_ids[lt_set][0])
            from++;
        if (from >= lt_nseq)
            continue;
        from -= from > 0 && lt_seq[from - 1] == LT_BARRIER;
        uint32_t got = lt_nseq - from;
        while (got && lt_seq[from + got - 1] == LT_BARRIER)
            got--; /* the text layer's barriers after LSFG's last pass (its passes are not LSFG's) */
        const int warm = got == warm_n;
        const int gens = got == want2_n ? 2 : 1;
        const uint32_t *w = warm ? want0 : gens == 2 ? want2 : want1;
        if (warm) {
            r->warm++;
            run = prev_warm == i - 1 ? run + 1 : 1;
            r->wrong += run > 2; /* two warm-up flips together, then frames */
            prev_warm = i;
        } else {
            r->wrong += run == 1;
            run = 0;
            r->lsfg_flips++;
            on = on < 0 ? i : on;
            if (lt_flip_bad && !lt_bad++)
                memcpy(lt_why, lt_flip_why, sizeof lt_why);
        }
        if ((!warm && got != want1_n && got != want2_n) || memcmp(lt_seq + from, w, got * 4)) {
            if (r->wrong++ < 2)
                printf("  lsfg flip %d: %u passes, %u expected\n", i, got, warm ? warm_n : gens == 2 ? want2_n : want1_n);
            continue;
        }
        if (!warm) {
            /* generate read the two game frames, wrote the buffers that were flipped, at 1/2 or 1/3 and 2/3 */
            const float ts0 = gens == 2 ? 1.0f / 3.0f : 0.5f;
            r->wrong += lt_gens != gens || flip_n != gens + 1 || lt_gen_ts[0] != ts0 || (gens == 2 && lt_gen_ts[1] != 2.0f / 3.0f);
            for (int j = 0; j < gens && flip_n == gens + 1; j++)
                r->wrong += lt_gen_out[j] != l.block_at[ng_launch_shown((uint32_t)flip_log[j] - 2)];
            /* the text layer after generate: into each added frame, then the game's */
            r->wrong += text_n != gens + 1 || text_into[gens] != l.game_buffer[lt_index];
            for (int j = 0; j < gens && text_n == gens + 1; j++)
                r->wrong += text_into[j] != lt_gen_out[j];
            /* module 280 (257) runs as gamma 0 on levels 0..6 and as delta 0 from level 4: first_iter on gamma's first
             * level only, first_iter_s on delta's first only (Sword's GetBuffer(ts, previous == nullptr, ...)) */
            static const int first[10] = { 2, 0, 0, 0, 0, 1, 0, 0, 0, 0 };
            r->wrong += lt_nfirst != 10 * gens;
            /* the LSFG Guard: once B's snapshot is there, after generate over each added frame at its time */
            if (guard_heads || guard_steps) {
                r->guarded++;
                r->guard_wrong += guard_heads != gens || guard_steps != 4;
                for (int j = 0; j < gens && j < guard_heads; j++)
                    r->guard_wrong += guard_dst[j] != lt_gen_out[j] || guard_t[j] != (float)(j + 1) / (float)(gens + 1);
            }
            for (int k = 0; k < lt_nfirst; k++)
                r->wrong += lt_first[k] != first[k % 10];
        }
    }
    r->motion_runs = motion_passes, r->warps = warps;
    r->guard_wrong += guard_bad;
    guard_bad = 0;
    r->state = t->s->lsfg_state, r->why = (uint32_t)t->s->lsfg_why, r->file = t->s->lsfg_file, r->bytes = t->s->lsfg_bytes;
    if (getenv("LT_DEBUG") || fails)
        printf("  lsfg session: state %u why %u file %u flips %d warm %d wrong %d motion %d warps %d passes %u gen %llu "
               "stale %d two %d text read %d guard %u/%d/%d/%u snaps %d\n",
               r->state, r->why, r->file, r->lsfg_flips, r->warm, r->wrong, r->motion_runs, r->warps, t->s->lsfg_passes,
               (unsigned long long)t->s->lsfg_generated, r->stale, r->two, text_in_inputs, t->s->guard_state, r->guarded,
               r->guard_wrong, t->s->guard_frames, guard_snaps);
    if (r->lsfg_flips && (lt_bad || r->wrong))
        printf("  lsfg: %s; wrong %d\n", lt_bad ? lt_why : "", r->wrong);
    EXPECT(lt_bad == 0 && text_in_inputs == 0 && r->stale == 0);
    /* the switches' moments: MOTION's block (the second) went back only MOTION_DRAIN flips after the switch back to
     * LSFG; LSFG's second block (the third) only after the GPU finished its passes (it was late from lt_silent_from to
     * lt_silent_to) */
    if (lt_silent_to >= 0 && nbases >= 4)
        r->gpu_late_drop = mem_unmapped_at(bases[2]) >= 0 && mem_unmapped_at(bases[2]) <= lt_silent_to;
    if (lt_back_at >= 0 && nbases >= 3)
        r->motion_early_drop = mem_unmapped_at(bases[1]) >= 0 && mem_unmapped_at(bases[1]) < lt_back_at + 12;
    t->s->stop = 1;
    for (int i = 0; i < 40 && t->s->state != NG_ST_STOPPED; i++) {
        mem_frame = 100000 + i;
        t->dcb = (struct cb_head){ lt_cb, lt_cb + 65536, lt_cb, lt_cb + 65536 };
        t->stub((uint64_t)(uintptr_t)&t->dcb, 2, 3, 4, 5, 6);
        if (t->dcb.up != lt_cb && gpu_run(lt_cb, t->dcb.up) < 0)
            fails++;
    }
    EXPECT(t->s->state == NG_ST_STOPPED);
    /* review: no work block of any generator is left in the game after the stop */
    for (int k = 0; k < nbases; k++)
        if (mem_unmapped_at(bases[k]) < 0 && r->leaks++ < 2)
            printf("  lsfg: work block %d of %d (%#llx) was never given back\n", k, nbases, (unsigned long long)bases[k]);
    r->leaks += nbases == 16; /* too many to follow */
    for (int k = 0; k < ngb; k++) {
        r->guard_leaks += mem_unmapped_at(gbases[k]) < 0;
        r->guard_dropped += mem_unmapped_at(gbases[k]) >= 0 && mem_unmapped_at(gbases[k]) < 100000;
    }
    r->guard_blocks = ngb;
    r->blocks = nbases;
    for (uint32_t i = 0; i < c->blocks + 2; i++)
        munmap(mem[i], bytes);
    t->s->fn_avail_direct = 0;
    fake_free = ~0ull;
    unlink(path);
    drawn_tsc_set(0);
    vblank_spin = spin_was;
}

static void lsfg_session(struct session *t, const char *stub_path, const char *core_path, const char *file,
                         int damage, uint32_t width, uint32_t height, uint32_t blocks, uint32_t mode, uint32_t perf,
                         uint64_t free_bytes, struct lt_result *r)
{
    const struct lt_case c = { file, damage, width, height, blocks, mode, perf, 0, 2, free_bytes, 400, 0 };
    lsfg_run(t, stub_path, core_path, &c, r);
    EXPECT(r->leaks == 0);
}

/* the review's switches at run time: to generator 0 in a gap (LSFG's next frames would be first ones again); back to 2
 * (MOTION's snapshots must drain); then 10-bit frames (hdr = 1: MOTION's 10-bit path) while the GPU is late */
static void lt_script_switch(struct session *t, int i, int on, int *index)
{
    (void)index;
    if (on < 0)
        return;
    if (i == on + 30) {
        t->s->cfg.generator = 0, t->s->cfg_set = 1;
        lt_skip = 1; /* a flip NG skips: LSFG's next frame would be a first one again */
    }
    if (i == on + 200)
        t->s->cfg.generator = 2, t->s->cfg_set = 1, lt_back_at = i;
    if (i == on + 399)
        lt_late = 1, lt_silent_from = i; /* the GPU runs this flip's passes (LSFG's last) only some flips later */
    if (i == on + 400)
        t->s->cfg.hdr = 1, t->s->cfg_set = 1;
    if (i == on + 406)
        lt_late = 0, lt_silent_to = i - 1; /* it ran them all before this flip */
}

/* a registration the system refused (expanded 0) for 170 flips while LSFG shows, then one that rides again: the stage
 * pauses (the game's flip rate back), and shows again after it */
static void lt_script_lost(struct session *t, int i, int on, int *index)
{
    (void)index;
    if (on >= 0 && i == on + 30)
        lt_lost = 1;
    if (on >= 0 && i == on + 199)
        lt_lost_copy = t->s->copy, lt_lost_rate = (uint32_t)flip_rate;
    if (on >= 0 && i == on + 200)
        lt_lost = 0;
    if (on >= 0 && i == on + 260)
        lt_lost_back = t->s->copy;
}

/* 10-bit registrations and LSFG (core/hdr.c hdr_may_be_ten): the flip the stage first showed, the flip LSFG first
 * made frames; lt_script_ten also registers 0x81 30 flips after that one, and notes LSFG's frames there and 47 flips
 * after */
static int lt_show_at, lt_on_at, lt_ten_at;
static uint32_t lt_gen_ten, lt_gen_ten_after;
static void lt_script_note(struct session *t, int i, int on, int *index)
{
    (void)index;
    if (lt_show_at < 0 && t->s->copy == NG_COPY_SHOWING)
        lt_show_at = i;
    if (lt_on_at < 0 && on >= 0)
        lt_on_at = on;
}
static void lt_script_ten(struct session *t, int i, int on, int *index)
{
    lt_script_note(t, i, on, index);
    if (on >= 0 && i == on + 30)
        lt_reg_to = 0x8100000022000000ull, lt_ten_at = i, lt_gen_ten = t->s->lsfg_generated;
    if (lt_ten_at >= 0 && i == lt_ten_at + 47)
        lt_gen_ten_after = t->s->lsfg_generated;
}

/* two added frames from a resume (run_mode 1 by hand, see the top), LSFG having started with one on a 120 Hz display */
static void lt_script_mode(struct session *t, int i, int on, int *index)
{
    (void)index;
    if (on >= 0 && i == on + 30)
        t->s->cfg.enabled = 0, t->s->cfg_set = 1;
    if (on >= 0 && i == on + 60)
        t->s->run_mode = 1, t->s->cfg.enabled = 1, t->s->cfg_set = 1; /* by hand: a state the loader no longer makes (the top) */
}

/* the session's settings as the loader reads them (struct ng_shared cfg is the loader's volatile copy) */
static const struct ng_cfg *lt_cfg(struct session *t)
{
    static struct ng_cfg c;
    memcpy(&c, (const void *)&t->s->cfg, sizeof c);
    return &c;
}

static void lsfg_tests(struct session *t, const char *stub_path, const char *core_path)
{
    struct lt_result r;
    /* performance, one added frame: two warm-up flips, then Sword's chain every flip */
    lsfg_session(t, stub_path, core_path, lt_ngp, 0, 1920, 1080, 4, 0, 1, ~0ull, &r);
    EXPECT(r.state == 3 && r.why == 0 && r.file == NGP_OK && r.warm == 2 && r.lsfg_flips > 300 && r.wrong == 0);
    EXPECT(r.motion_runs == 0 && t->s->lsfg_generated == (uint32_t)r.lsfg_flips && t->s->lsfg_passes == 100);
    EXPECT((t->s->released & 8) && t->s->lsfg_flow == 100 && t->s->lsfg_set == 0);
    /* the LSFG Guard (core/guard.c, the head fix's last step): every flip from the game's second frame with its upscaler
     * (the first stages the snapshot), after generate; its memory given back by the stub at the stop (bit 5) */
    EXPECT(r.guarded > 390 && r.guard_wrong == 0 && t->s->guard_state == 2 && t->s->guard_frames == (uint32_t)r.guarded);
    EXPECT(r.guard_blocks == 1 && r.guard_leaks == 0 && r.guard_dropped == 0 && (t->s->released & 32));
    {
        char gl[512];
        EXPECT(ng_lsfg_status(gl, sizeof gl, t->s) > 0 && strstr(gl, " guard 2 (on) ") && strstr(gl, " frames "));
    }
    if (fails)
        printf("  lsfg guard: guarded %d wrong %d state %u frames %u blocks %d leaks %d dropped %d\n", r.guarded,
               r.guard_wrong, t->s->guard_state, t->s->guard_frames, r.guard_blocks, r.guard_leaks, r.guard_dropped);
    const uint64_t perf_1080 = r.bytes;
    char line[512];
    EXPECT(ng_lsfg_status(line, sizeof line, t->s) > 0 && strstr(line, "lsfg=state 3 (on) why 0 () file 0 (ok) dll 0 set "
                                                                       "performance flow 100") == line);
    /* two added frames, 4K: flow scale auto = 50 % */
    lsfg_session(t, stub_path, core_path, lt_ngp, 0, 3840, 2160, 6, 1, 1, ~0ull, &r);
    EXPECT(r.state == 3 && r.warm == 2 && r.lsfg_flips > 300 && r.wrong == 0 && r.motion_runs == 0 && r.two == r.lsfg_flips);
    EXPECT(t->s->lsfg_passes == 166 && t->s->lsfg_flow == 50 && t->s->added_per_frame == 2);
    EXPECT(r.guarded > 390 && r.guard_wrong == 0 && r.guard_blocks == 1 && r.guard_leaks == 0); /* over both added frames */
    const uint64_t perf_4k2 = r.bytes;
    const uint32_t words_4k2 = t->s->lsfg_words, gpu_4k2 = t->s->lsfg_gpu;
    /* the quality set */
    lsfg_session(t, stub_path, core_path, lt_ngp, 0, 1920, 1080, 4, 0, 0, ~0ull, &r);
    EXPECT(r.state == 3 && r.warm == 2 && r.lsfg_flips > 300 && r.wrong == 0 && t->s->lsfg_set == 1);
    EXPECT(r.bytes > perf_1080);
    printf("  lsfg: memory %llu MiB (1080p, performance, 1 added), %llu MiB (4K, performance, 2 added, flow 50), "
           "%llu MiB (1080p, quality); 4K x2: %u command words a flip, %u bytes of the GPU block (stand-in shaders)\n",
           (unsigned long long)(perf_1080 >> 20), (unsigned long long)(perf_4k2 >> 20),
           (unsigned long long)(r.bytes >> 20), words_4k2, gpu_4k2);

    /* no lsfg.ngp: generator 2 is generator 0 exactly (the same flips, passes, banners, counters), plus one plain
     * status line that says the file is missing; generator 0 has no lsfg line at all */
    struct lt_result r0;
    const struct lt_case zero = { "", 0, 1920, 1080, 4, 0, 1, 0, 0, ~0ull, 400, 0 }, two = { "", 0, 1920, 1080, 4, 0, 1, 0, 2, ~0ull, 400, 0 };
    lsfg_run(t, stub_path, core_path, &zero, &r0);
    const uint32_t mix0 = t->s->mix_frames, warp0 = t->s->warp_frames, real0 = t->s->real_frames, flips0 = t->s->show_flips;
    const uint64_t motion0 = t->s->motion_bytes;
    EXPECT(r0.file == NGP_NOT_ASKED && r0.state == 0 && r0.warps > 100 && ng_lsfg_status(line, sizeof line, t->s) == 0);
    /* generator 0: the start's notification names MOTION and adds nothing */
    EXPECT(ng_lsfg_generator(t->s, lt_cfg(t)) == 0 && !ng_lsfg_note(t->s, lt_cfg(t))[0]);
    lsfg_run(t, stub_path, core_path, &two, &r);
    EXPECT(r.file == NGP_MISSING && r.state == 0 && r.why == 0 && r.lsfg_flips == 0 && r.warps == r0.warps);
    EXPECT(r.shape == r0.shape && r.banners == r0.banners && r.motion_runs == r0.motion_runs && r.stale == 0);
    EXPECT(t->s->mix_frames == mix0 && t->s->warp_frames == warp0 && t->s->real_frames == real0 &&
           t->s->show_flips == flips0 && t->s->motion_bytes == motion0 && t->s->lsfg_bytes == 0 && t->s->fsr3_state == 0);
    EXPECT(ng_lsfg_status(line, sizeof line, t->s) > 0 &&
           !strcmp(line, "lsfg=no lsfg.ngp in /data/ps5-fg-ng (docs/LSFG.md says how to make it): MOTION runs, as with "
                         "generator 0\n"));
    /* the start's notification names MOTION, the generator this start runs (ng_lsfg_generator), and adds why, with
     * the row; not with frame generation off or Unlocked (no added frames) */
    {
        struct ng_cfg c = *lt_cfg(t);
        EXPECT(c.generator == 2 && c.enabled && c.mode != 3 && ng_lsfg_generator(t->s, &c) == 0);
        EXPECT(!strcmp(ng_lsfg_note(t->s, &c), "LSFG needs lsfg.ngp in /data/ps5-fg-ng at the game's start: MOTION runs "
                                               "in its place (Generator row: pick FSR3, or step it and back to MOTION)."));
        c.mode = 3;
        EXPECT(!ng_lsfg_note(t->s, &c)[0]);
        c.mode = 0, c.enabled = 0;
        EXPECT(!ng_lsfg_note(t->s, &c)[0]);
    }
    if (fails)
        printf("  lsfg absent: shape %d banners %#x/%#x warps %d/%d mix %u/%u\n", r.shape == r0.shape, r.banners, r0.banners,
               r.warps, r0.warps, t->s->mix_frames, mix0);

    /* refused: MOTION runs in LSFG's place, and the status says why */
    lsfg_session(t, stub_path, core_path, lt_ngp, 1, 1920, 1080, 4, 0, 1, ~0ull, &r);
    EXPECT(r.file == NGP_DAMAGED && r.state == 5 && r.why == 1 && r.lsfg_flips == 0 && r.warps > 100);
    EXPECT(r.banners >> NG_BANNER_LSFG & 1); /* on screen: LSFG cannot run, MOTION is used */
    /* a file that is there but refused: the banner says it, not the note; the setting is named, as before */
    EXPECT(ng_lsfg_generator(t->s, lt_cfg(t)) == 2 && !ng_lsfg_note(t->s, lt_cfg(t))[0]);
    lsfg_session(t, stub_path, core_path, lt_ngp_perf, 0, 1920, 1080, 4, 0, 0, ~0ull, &r);
    EXPECT(r.file == NGP_NO_SET && r.state == 5 && r.lsfg_flips == 0 && r.warps > 100);
    lsfg_session(t, stub_path, core_path, lt_ngp, 2, 1920, 1080, 4, 0, 1, ~0ull, &r);
    EXPECT(r.file == NGP_CHANGED && r.state == 5 && r.why == 12 && r.lsfg_flips == 0 && r.warps > 100);
    EXPECT(t->s->released & 8); /* LSFG's memory went back at once; MOTION's at the stop */
    lsfg_session(t, stub_path, core_path, lt_ngp, 3, 1920, 1080, 4, 0, 1, ~0ull, &r);
    EXPECT(r.file == NGP_OK && r.state == 5 && r.why == 5 && r.lsfg_flips == 0 && r.warps > 100);
    lsfg_session(t, stub_path, core_path, lt_ngp, 0, 1920, 1080, 4, 0, 1, 80ull << 20, &r);
    EXPECT(r.state == 4 && r.why == 9 && r.lsfg_flips == 0 && r.warps > 100);
    EXPECT(ng_lsfg_status(line, sizeof line, t->s) > 0 && strstr(line, "(refused: MOTION runs) why 9 (too little free memory)"));

    /* the review's switches at run time */
    const struct lt_case sw = { lt_ngp, 0, 1920, 1080, 4, 0, 1, 0, 2, ~0ull, 700, lt_script_switch };
    lt_silent_from = lt_silent_to = lt_back_at = -1;
    const int warps_hdr_was = warps_hdr;
    lsfg_opens = 0;
    lsfg_run(t, stub_path, core_path, &sw, &r);
    /* verify finding: the file is read at the first start only; the start after the switch back reads nothing */
    EXPECT(lsfg_opens == 1);
    EXPECT(r.stale == 0 && r.leaks == 0 && !r.gpu_late_drop && !r.motion_early_drop && r.wrong == 0);
    EXPECT(r.warm == 4 && r.lsfg_flips > 150 && r.warps > 100 && warps_hdr > warps_hdr_was + 100 && t->s->hdr_on);
    EXPECT(lt_silent_to > 0 && r.blocks == 4); /* LSFG's, MOTION's, LSFG's, MOTION's: one at a time */
    /* the Guard's memory went back with LSFG's at each switch away, never at the stop: nothing of it stays */
    EXPECT(r.guarded > 100 && r.guard_wrong == 0 && r.guard_blocks == 2 && r.guard_leaks == 0 && r.guard_dropped == 2);
    EXPECT(t->s->guard_base == 0 && t->s->guard_state == 0);
    if (fails)
        printf("  lsfg switch: stale %d leaks %d late drop %d early motion drop %d warm %d flips %d warps %d\n", r.stale,
               r.leaks, r.gpu_late_drop, r.motion_early_drop, r.warm, r.lsfg_flips, r.warps);
    lt_silent_from = lt_silent_to = lt_back_at = -1;
    /* two added frames from a resume: LSFG starts anew with two (review: before, only the mix) */
    const struct lt_case md = { lt_ngp, 0, 1920, 1080, 6, 0, 1, 1, 2, ~0ull, 400, lt_script_mode };
    lsfg_opens = 0;
    lsfg_run(t, stub_path, core_path, &md, &r);
    EXPECT(lsfg_opens == 1); /* the restart with two added frames: the kept modules, no read */
    EXPECT(r.stale == 0 && r.leaks == 0 && r.wrong == 0 && r.warm == 4 && r.two > 200 && t->s->lsfg_passes == 166);
    EXPECT(t->s->added_per_frame == 2 && t->s->lsfg_flow == 50 && r.state == 3);
    EXPECT(r.guarded > 300 && r.guard_wrong == 0 && r.guard_leaks == 0);

    /* a 10-bit registration (0x81) with the setting hdr=2, always 8-bit: LSFG runs (before, the registration alone
     * kept it out, MOTION ran, and the banner said LSFG cannot run) */
    lt_format = 0x8100000022000000ull, lt_hdr = 2;
    lsfg_session(t, stub_path, core_path, lt_ngp, 0, 1920, 1080, 4, 0, 1, ~0ull, &r);
    EXPECT(r.state == 3 && r.lsfg_flips > 300 && r.wrong == 0 && r.motion_runs == 0 && !(r.banners >> NG_BANNER_LSFG & 1));
    EXPECT(t->s->hdr_on == 0 && t->s->hdr_why == NG_HDR_FORCED_OFF);
    if (fails)
        printf("  lsfg 0x81 hdr=2: state %u flips %d motion %d banners %#x\n", r.state, r.lsfg_flips, r.motion_runs, r.banners);
    lt_format = 0, lt_hdr = 0;

    /* 0x81 with hdr=0 over 10-bit frames: LSFG never starts. Before, an answer of 0 in hdr_test counted as a test that
     * said 8-bit, and 0 is what the zeroed block holds before the first answer (16 showing flips): LSFG was chosen,
     * took its memory and read 10-bit frames as 8-bit, then was drained */
    const struct lt_case note = { lt_ngp, 0, 1920, 1080, 4, 0, 1, 0, 2, ~0ull, 400, lt_script_note };
    lt_format = 0x8100000022000000ull, lt_top = 0xe0;
    lt_show_at = lt_on_at = -1;
    lsfg_opens = 0;
    const int warps_ten_was = warps_hdr;
    lsfg_run(t, stub_path, core_path, &note, &r);
    EXPECT(lt_show_at >= 0 && lsfg_opens == 0 && r.lsfg_flips == 0 && r.warm == 0 && r.state == 0 && r.wrong == 0);
    /* MOTION in LSFG's place, on the 10-bit path */
    EXPECT(t->s->hdr_on == 1 && t->s->lsfg_generated == 0 && warps_hdr > warps_ten_was + 100 && (r.banners >> NG_BANNER_LSFG & 1));
    if (fails)
        printf("  lsfg 0x81 10-bit: shown from %d opens %d flips %d warm %d state %u hdr_on %u warps %d/%d\n", lt_show_at,
               lsfg_opens, r.lsfg_flips, r.warm, r.state, t->s->hdr_on, r.warps, warps_hdr - warps_ten_was);
    lt_top = 0;
    /* ... over 8-bit frames (the Pro at 13.00): LSFG runs, but only once the test said 8-bit VOTES (3) times, an
     * answer each 16 showing flips */
    lt_show_at = lt_on_at = -1;
    lsfg_run(t, stub_path, core_path, &note, &r);
    EXPECT(lt_show_at >= 0 && lt_on_at >= lt_show_at + 3 * 16 && r.state == 3 && r.lsfg_flips > 200 && r.wrong == 0);
    EXPECT(t->s->hdr_on == 0 && t->s->hdr_test == 0);
    if (fails)
        printf("  lsfg 0x81 8-bit: shown from %d LSFG from %d state %u flips %d\n", lt_show_at, lt_on_at, r.state,
               r.lsfg_flips);
    /* 0x80, LSFG running, then the game registers 0x81 (HDR turned on in the game): LSFG makes no frame from the first
     * 0x81 flip until the new buffers were tested. Before, the 0x80 test's answer 0 stayed and LSFG went on */
    const struct lt_case ten = { lt_ngp, 0, 1920, 1080, 4, 0, 1, 0, 2, ~0ull, 400, lt_script_ten };
    lt_format = 0;
    lt_show_at = lt_on_at = lt_ten_at = -1, lt_gen_ten = lt_gen_ten_after = 0;
    lsfg_run(t, stub_path, core_path, &ten, &r);
    EXPECT(lt_ten_at > 0 && lt_gen_ten > 20 && lt_gen_ten_after == lt_gen_ten && t->s->lsfg_generated > lt_gen_ten);
    EXPECT(r.stale == 0 && r.leaks == 0 && r.wrong == 0 && t->s->hdr_on == 0);
    if (fails)
        printf("  lsfg 0x80 to 0x81: at %d generated %u, 47 flips on %u, end %u\n", lt_ten_at, lt_gen_ten,
               lt_gen_ten_after, t->s->lsfg_generated);
    lt_format = 0;

    /* a registration NG cannot ride for 170 flips: paused with the game's flip rate, then showing again (before, the
     * stage stayed SHOWING at NG's rate with nothing of NG's shown) */
    const struct lt_case lost = { lt_ngp, 0, 1920, 1080, 4, 0, 1, 0, 2, ~0ull, 400, lt_script_lost };
    lt_lost_copy = lt_lost_rate = lt_lost_back = 0;
    lsfg_run(t, stub_path, core_path, &lost, &r);
    EXPECT(lt_lost_copy == NG_COPY_PAUSED && lt_lost_rate == (uint32_t)t->s->rate_restore && lt_lost_back == NG_COPY_SHOWING);
    EXPECT(r.stale == 0 && r.leaks == 0 && r.wrong == 0 && r.warm == 4 && r.lsfg_flips > 150 && r.state == 3);
    if (fails)
        printf("  lsfg lost: copy %u rate %u (restore %d) back %u warm %d flips %d wrong %d\n", lt_lost_copy, lt_lost_rate,
               (int)t->s->rate_restore, lt_lost_back, r.warm, r.lsfg_flips, r.wrong);
    lt_lost = 0;
    if (fails)
        printf("  lsfg mode: two %d warm %d flips %d passes %u opens %d\n", r.two, r.warm, r.lsfg_flips, t->s->lsfg_passes, lsfg_opens);
}
