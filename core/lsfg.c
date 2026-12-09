/* lsfg.c - LSFG: the added frames from Lossless Scaling's frame generation, with the user's own shaders.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * NG carries none of Lossless Scaling's code. The user makes /data/ps5-fg-ng/lsfg.ngp on their PC from their own
 * Lossless.dll (tools/lsfg_import.py, docs/LSFG.md); the loader checks it (loader/lsfg.c) and this file reads it when
 * LSFG starts. What runs, in which order, with which images and constants, is ps5-mvfg's chain (Sword's
 * third_party/lsfg-vk: lsfg-vk and Eden's frame generation, GPL-3.0-or-later; lsfg_chain.cpp and the passes it calls),
 * written again here as NG's precompiled dispatches. Each frame of the game, B being the newer game frame:
 *   mipmaps   B at the flow scale, seven levels (R8)
 *   alpha     four stages, each over the seven levels; the last writes this frame's history slot (frame % 3)
 *   beta      five passes over the three newest history slots; six flow levels (R8)
 *   then per added frame (its time 1/2, or 1/3 and 2/3), level 6 to 0:
 *   gamma     five passes, each level refining the level before (RGBA16F)
 *   delta     ten passes, from level 2 on, three instances
 *   generate  the added frame from the two game frames and the last gamma and delta, into NG's buffer
 * Sword's performance set (lsfg-vk's ids 255, 256, 280..302) or his quality set (255..279; four channels in place of
 * two): the setting lsfg_perf. Flow scale: lsfg_flow. His LSFG ran at 3840x2160 only; here the shown size is used.
 * The first two frames after a start or a gap only fill the history: their passes run, and the mix is shown.
 * Not here: his LSFG in HDR (opt-in there, experimental): with 10-bit buffers MOTION runs (core/show.c).
 * After generate: the LSFG Guard (core/guard.c, his mvfg.comp PASS 9 with the head fix), from the game's own motion.
 *
 * Memory: every image is counted from the shown size and the flow scale, then taken from the game's free direct memory,
 * with the file at the first start (held in struct ng_shared's motion_* fields: one generator holds work memory at a
 * time). The file is read once, READ_STEP bytes a frame while the mix is shown (ST_READING): its code stays in NG's GPU block and the modules' headers and bindings are kept here
 * (kept[]), so a restart (a switch back to LSFG, another count of added frames or shown size) reads nothing on the
 * game's flip thread and takes no memory for the file. Only another shader set (lsfg_perf) reads the file again. A switch to another generator, another count of added frames than it started with, or another shown size:
 * core/show.c gives it back once nothing of it is in flight (lsfg_fits, lsfg_drop), and asked again LSFG starts anew.
 * The file missing, damaged, not fitting NG's GPU block, or the memory refused: MOTION runs and lsfg_why says why.
 * No file at all (lsfg_absent): generator 2 is generator 0, and only the loader's status line says so.
 * GPU block 0x1c0000 .. 0x1fffff: fence, constants, a ring of the per-frame tables (mipmaps and generate: they hold
 * the game's buffers), then the code and every other table, written once.
 */
#include "core.h"

#include "../common/ng_lsfg_file.h"

#define OFF_LSFG_UBO   (OFF_LSFG + 0x40u)  /* constants, 64 bytes apart */
#define OFF_LSFG_RING  (OFF_LSFG + 0x400u) /* RING places of 3 tables of RING_TABLE */
#define OFF_LSFG_CODE  (OFF_LSFG + 0x2000u)
#define RING           FRAME_RING /* core.h: core/show.c keeps fewer frames in flight */
#define RING_TABLE     0x200u
#define LEVELS         7u   /* LSFG_MIP_LEVELS */
#define HIST           3u   /* LSFG_HISTORY_SLOTS */
#define BETA_OUT       6u
#define DELTAS         3u
#define FIRST_DELTA    4u
#define SLOTS_MAX      3u   /* generation slots: 0 for one added frame, 1 and 2 for two */
#define TABLES_MAX     (49u + SLOTS_MAX * 49u + SLOTS_MAX * 42u)
#define PLAN_MAX       (34u + 2u * 66u)
#define WORK_ALIGN     0x1000u
#define WARMUP         2u   /* frames that only fill the history: beta reads three */
#define KEPT_BINDINGS  40u  /* the most bindings a role has (layout()) */
#define KEPT_STEP      ((uint32_t)(sizeof(struct ngs_header) + KEPT_BINDINGS * sizeof(struct ngs_binding) + 15u) & ~15u)

_Static_assert(OFF_LSFG_UBO + 11u * 64u <= OFF_LSFG_RING, "lsfg constants");
_Static_assert(OFF_LSFG_RING + RING * 3u * RING_TABLE <= OFF_LSFG_CODE, "lsfg ring");
_Static_assert(LSFG_END <= GPU_BYTES_WANT, "lsfg region");

/* roles: what a dispatch is in the chain; a module serves one or two roles (280: gamma 0 and delta 0) */
enum { R_MIP, R_GEN, R_A0, R_B0 = R_A0 + 4, R_G0 = R_B0 + 5, R_D0 = R_G0 + 5, R_COUNT = R_D0 + 10 };
/* lsfg-vk's ids per role (Sword's lossless_dll.h PerformanceShader, patch_lsfg_quality.py QualityShader) */
static const uint16_t ids[2][R_COUNT] = {
    { 255, 256, 290, 291, 292, 293, 298, 299, 300, 301, 302, 280, 282, 283, 284, 285,
      280, 286, 287, 288, 289, 281, 294, 295, 296, 297 },
    { 255, 256, 267, 268, 269, 270, 275, 276, 277, 278, 279, 257, 259, 260, 261, 262,
      257, 263, 264, 265, 266, 258, 271, 272, 273, 274 },
};
#define MODULES 25u

enum { K_U = NGS_UNIFORM_BUFFER, K_S = NGS_SAMPLER, K_T = NGS_TEXTURE, K_W = NGS_STORAGE_IMAGE };

/* each role's bindings in order, as Sword's passes declare them (lsfg_*.cpp LsfgPass), for c channels (2 or 4) */
static uint32_t layout(uint32_t role, uint32_t c, uint8_t *out)
{
    uint8_t u = 0, s = 1, t = 0, w = 0;
    const uint8_t h = (uint8_t)(c / 2);
    switch (role) {
    case R_MIP: u = 1, t = 1, w = LEVELS; break;
    case R_GEN: u = 1, s = 2, t = 5, w = 1; break;
    case R_A0: t = 1, w = h; break;
    case R_A0 + 1: t = h, w = h; break;
    case R_A0 + 2: t = h, w = (uint8_t)c; break;
    case R_A0 + 3: t = (uint8_t)c, w = (uint8_t)c; break;
    case R_B0: t = (uint8_t)(3 * c), w = 2; break;
    case R_B0 + 4: u = 1, t = 2, w = BETA_OUT; break;
    case R_G0: case R_D0: u = 1, s = 2, t = (uint8_t)(2 * c + 1), w = 3; break;
    case R_G0 + 1: case R_D0 + 1: t = 3, w = (uint8_t)c; break;
    case R_G0 + 4: case R_D0 + 4: u = 1, s = 2, t = (uint8_t)(c + 2), w = 1; break;
    case R_D0 + 5: u = 1, s = 2, t = (uint8_t)(2 * c + 2), w = h; break;
    case R_D0 + 9: u = 1, s = 2, t = (uint8_t)(h + 1), w = 1; break;
    default:
        if (role >= R_D0 + 6) /* delta 6..8 */
            t = h, w = h;
        else if (role >= R_B0) /* beta 1..3, gamma and delta 2, 3 */
            t = role < R_G0 ? 2 : (uint8_t)c, w = role < R_G0 ? 2 : (uint8_t)c;
    }
    uint32_t n = 0;
    for (uint8_t i = 0; i < u; i++) out[n++] = K_U;
    for (uint8_t i = 0; i < s; i++) out[n++] = K_S;
    for (uint8_t i = 0; i < t; i++) out[n++] = K_T;
    for (uint8_t i = 0; i < w; i++) out[n++] = K_W;
    return n;
}

enum { ST_NONE, ST_OFF, ST_WAIT, ST_ON, ST_REFUSED, ST_UNFIT, ST_READING };
#ifndef LSFG_READ_STEP
#define LSFG_READ_STEP (512u << 10) /* tests/host/lsfg_unit_test.c: 4096, to see the parts with its small file */
#endif
#define READ_STEP LSFG_READ_STEP /* bytes of lsfg.ngp read in one frame of the game (ST_READING: the mix is shown) */
enum { W_FILE = 1, W_GPU_BLOCK, W_NO_MODULE, W_BAD_SHADER, W_LAYOUT, W_NO_ROOM, W_RING_TABLE, W_SIZE_CHANGED,
       W_MEM_FREE = 9, W_MEM_ALLOC, W_MEM_MAP, W_READ };

struct lsfg_constants { /* Sword's lsfg_common.cpp LsfgConstants */
    uint32_t input_offset[2], first_iter, first_iter_s, advanced_color_kind, hdr_support;
    float resolution_inv_scale, timestamp, ui_threshold;
    uint32_t pad[3];
};
_Static_assert(sizeof(struct lsfg_constants) == 48, "lsfg constants");

typedef int (*open_fn)(const char *, int);
typedef int64_t (*read_fn)(int, void *, uint64_t);
typedef int (*close_fn)(int);

static uint32_t state, chans, nslots, gens_max, run_w, run_h, flow_w, flow_h;
static const struct ngs_header *sh[R_COUNT];
static uint32_t code_off[R_COUNT], tbl_off[TABLES_MAX];
/* each role's module header and bindings from the last file read, and the set whose code is in NG's GPU block at
 * OFF_LSFG_CODE + code_off (nothing else writes there); NO_SET = nothing kept, the next start reads the file */
#define NO_SET 0xffffffffu
static uint8_t kept[R_COUNT * KEPT_STEP] __attribute__((aligned(16)));
static uint32_t kept_set = NO_SET, kept_tables_start;
static uint8_t *work;
static uint64_t work_bytes, work_phys;
/* the file's read (ST_READING): open from start() until read_more() has it all, or LSFG's memory goes back */
static int fd = -1;
static uint64_t read_done, file_at; /* file_at: where the file goes in `work` */
static uint64_t read_sum;           /* the whole-file sum of the read_done bytes so far (read_more, a step a frame) */
static uint32_t read_set, run_flow;

/* the images: the frame's mip levels, then per level alpha's, beta's, gamma's and delta's (Sword's chain) */
static struct ng_image mip[LEVELS], a_t1[LEVELS][2], a_t2[LEVELS][2], a_t3[LEVELS][4], a_out[LEVELS][HIST][4],
    b_t1[2], b_t2[2], b_out[BETA_OUT], g_t1[LEVELS][4], g_t2[LEVELS][4], g_out[LEVELS], d_t1[DELTAS][4],
    d_t2[DELTAS][4], d_out1[DELTAS], d_out2[DELTAS], null_image;

/* this frame's plan, from lsfg_ready to lsfg_emit */
static struct pass {
    uint8_t role, barrier;
    uint32_t table, gx, gy;
} plan[PLAN_MAX];
static uint32_t plan_count, frame_no, barrier_no, seen, h_next;
static uint64_t last_flip = ~0ull;

static uint32_t half(uint32_t v) { return (v + 1) >> 1; }
static uint32_t groups(uint32_t v, uint32_t shift) { return (v + (1u << shift) - 1) >> shift; }
static uint8_t *ubo(uint32_t k) { return gpu + OFF_LSFG_UBO + k * 64u; }
/* constants: 0 the mipmaps', 1 beta's (time 0.5), then per slot: plain, gamma's first level, delta's first */
static uint32_t ubo_of(uint32_t slot, uint32_t first) { return 2u + slot * 3u + first; }

/* --- the images --- */

static uint64_t layout_images(uint64_t base)
{
    uint64_t at = 0;
#define PLACE(img, fmt, w, h) \
    do { \
        ng_image_linear(&(img), (fmt), (w) ? (w) : 1u, (h) ? (h) : 1u); \
        (img).address = base + at; \
        at = (at + (img).bytes + WORK_ALIGN - 1) & ~(uint64_t)(WORK_ALIGN - 1); \
    } while (0)
    const uint32_t hc = chans / 2;
    for (uint32_t l = 0; l < LEVELS; l++)
        PLACE(mip[l], NG_FMT_R8, flow_w >> l, flow_h >> l);
    for (uint32_t l = 0; l < LEVELS; l++) {
        const uint32_t hw = half(mip[l].width), hh = half(mip[l].height), qw = half(hw), qh = half(hh);
        for (uint32_t i = 0; i < hc; i++) {
            PLACE(a_t1[l][i], NG_FMT_RGBA8, hw, hh);
            PLACE(a_t2[l][i], NG_FMT_RGBA8, hw, hh);
        }
        for (uint32_t i = 0; i < chans; i++) {
            PLACE(a_t3[l][i], NG_FMT_RGBA8, qw, qh);
            for (uint32_t k = 0; k < HIST; k++)
                PLACE(a_out[l][k][i], NG_FMT_RGBA8, qw, qh);
        }
    }
    const uint32_t bw = a_out[0][0][0].width, bh = a_out[0][0][0].height;
    for (uint32_t i = 0; i < 2; i++) {
        PLACE(b_t1[i], NG_FMT_RGBA8, bw, bh);
        PLACE(b_t2[i], NG_FMT_RGBA8, bw, bh);
    }
    for (uint32_t i = 0; i < BETA_OUT; i++)
        PLACE(b_out[i], NG_FMT_R8, bw >> i, bh >> i);
    const uint32_t t1 = chans > 3 ? chans : 3;
    for (uint32_t i = 0; i < LEVELS; i++) {
        const struct ng_image *e = &a_out[LEVELS - 1 - i][0][0];
        for (uint32_t k = 0; k < t1; k++)
            PLACE(g_t1[i][k], NG_FMT_RGBA8, e->width, e->height);
        for (uint32_t k = 0; k < chans; k++)
            PLACE(g_t2[i][k], NG_FMT_RGBA8, e->width, e->height);
        PLACE(g_out[i], NG_FMT_RGBA16F, e->width, e->height);
    }
    for (uint32_t j = 0; j < DELTAS; j++) {
        const struct ng_image *e = &a_out[LEVELS - 1 - FIRST_DELTA - j][0][0];
        for (uint32_t k = 0; k < t1; k++)
            PLACE(d_t1[j][k], NG_FMT_RGBA8, e->width, e->height);
        for (uint32_t k = 0; k < chans; k++)
            PLACE(d_t2[j][k], NG_FMT_RGBA8, e->width, e->height);
        PLACE(d_out1[j], NG_FMT_RGBA16F, e->width, e->height);
        PLACE(d_out2[j], NG_FMT_RGBA16F, e->width, e->height);
    }
    PLACE(null_image, NG_FMT_RGBA8, 1, 1); /* Sword's black 1x1 for a missing image */
#undef PLACE
    return at;
}

/* --- tables --- */

struct tb {
    uint8_t *t;
    const struct ngs_header *sh;
    uint32_t b;
};

static void entry(struct tb *x, uint32_t type, const uint32_t *words, uint32_t bytes)
{
    const struct ngs_binding *b = ng_shader_binding(x->sh, x->b++);
    if (x->t && b && b->type == type) /* a binding the compiler removed is left out */
        copy(x->t + b->offset, words, bytes);
}

static void bind_u(struct tb *x, uint32_t k)
{
    uint32_t e[4];
    ng_desc_uniform_buffer(e, (uint64_t)(uintptr_t)ubo(k), sizeof(struct lsfg_constants));
    entry(x, K_U, e, 16);
}

static void bind_s(struct tb *x, enum ng_address address)
{
    uint32_t e[12];
    ng_desc_sampler(e, address);
    entry(x, K_S, e, 48);
}

static void bind_t(struct tb *x, const struct ng_image *image, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        uint32_t e[12];
        ng_desc_sampled_image(e, image ? &image[i] : &null_image, NG_BILINEAR);
        entry(x, K_T, e, 48);
    }
}

static void bind_w(struct tb *x, const struct ng_image *image, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        uint32_t e[8];
        ng_desc_storage_image(e, &image[i]);
        entry(x, K_W, e, 32);
    }
}

/* the table of `tid` for `role`: on the first walk its place is counted, on the second it is written. Both walks
 * count place_at the same way, so after the second it is the length of what was written: that much is flushed */
static uint32_t place_at;
static uint32_t tables_start; /* where the static tables start, from OFF_LSFG_CODE */
static struct tb table(uint32_t tid, uint32_t role, int write)
{
    if (!write)
        tbl_off[tid] = place_at;
    place_at += (sh[role]->table_bytes + 63u) & ~63u;
    return (struct tb){ write ? gpu + OFF_LSFG_CODE + tbl_off[tid] : 0, sh[role], 0 };
}

/* the table numbers (each history slot h and generation slot index si its own) */
#define TID_A(l, st)     ((l) * 3u + (st))                     /* alpha stages 0..2 */
#define TID_A3(l, h)     (21u + (l) * 3u + (h))
#define TID_B0(h)        (42u + (h))
#define TID_B(st)        (44u + (st))                          /* beta 1..4 */
#define TID_G(si, i, k)  (49u + ((si) * LEVELS + (i)) * 7u + (k)) /* k: 0..2 gamma 0 per h, 3..6 gamma 1..4 */
#define TID_D(si, j, k)  (49u + nslots * 49u + ((si) * DELTAS + (j)) * 14u + (k)) /* 0..2 d0, 3..6 d1..4, 7..9 d5, 10..13 d6..9 */

static void static_tables(int write)
{
    const uint32_t c = chans, hc = c / 2;
    place_at = 0;
    for (uint32_t l = 0; l < LEVELS; l++) { /* alpha: Sword's lsfg_alpha.cpp */
        struct tb x = table(TID_A(l, 0), R_A0, write);
        bind_s(&x, NG_BORDER_BLACK), bind_t(&x, &mip[l], 1), bind_w(&x, a_t1[l], hc);
        x = table(TID_A(l, 1), R_A0 + 1, write);
        bind_s(&x, NG_BORDER_BLACK), bind_t(&x, a_t1[l], hc), bind_w(&x, a_t2[l], hc);
        x = table(TID_A(l, 2), R_A0 + 2, write);
        bind_s(&x, NG_BORDER_BLACK), bind_t(&x, a_t2[l], hc), bind_w(&x, a_t3[l], c);
        for (uint32_t h = 0; h < HIST; h++) {
            x = table(TID_A3(l, h), R_A0 + 3, write);
            bind_s(&x, NG_BORDER_BLACK), bind_t(&x, a_t3[l], c), bind_w(&x, a_out[l][h], c);
        }
    }
    for (uint32_t h = 0; h < HIST; h++) { /* beta: lsfg_beta.cpp */
        struct tb x = table(TID_B0(h), R_B0, write);
        bind_s(&x, NG_BORDER_WHITE);
        bind_t(&x, a_out[0][(h + 1) % HIST], c), bind_t(&x, a_out[0][(h + 2) % HIST], c), bind_t(&x, a_out[0][h], c);
        bind_w(&x, b_t1, 2);
    }
    for (uint32_t st = 1; st <= 3; st++) {
        struct tb x = table(TID_B(st), R_B0 + st, write);
        bind_s(&x, NG_BORDER_BLACK), bind_t(&x, st == 2 ? b_t2 : b_t1, 2), bind_w(&x, st == 2 ? b_t1 : b_t2, 2);
    }
    struct tb x = table(TID_B(4), R_B0 + 4, write);
    bind_u(&x, 1), bind_s(&x, NG_BORDER_BLACK), bind_t(&x, b_t2, 2), bind_w(&x, b_out, BETA_OUT);
    for (uint32_t si = 0; si < nslots; si++) {
        const uint32_t slot = nslots == 1 ? 0 : si;
        for (uint32_t i = 0; i < LEVELS; i++) { /* gamma: lsfg_gamma.cpp */
            const uint32_t level = LEVELS - 1 - i, beta = level < BETA_OUT - 1 ? level : BETA_OUT - 1;
            const struct ng_image *prev = i ? &g_out[i - 1] : 0;
            const uint32_t k = ubo_of(slot, i == 0 ? 1 : 0);
            for (uint32_t h = 0; h < HIST; h++) {
                x = table(TID_G(si, i, h), R_G0, write);
                bind_u(&x, k), bind_s(&x, NG_BORDER_WHITE), bind_s(&x, NG_EDGE);
                bind_t(&x, a_out[level][(h + 2) % HIST], c), bind_t(&x, a_out[level][h], c), bind_t(&x, prev, 1), bind_w(&x, g_t1[i], 3);
            }
            x = table(TID_G(si, i, 3), R_G0 + 1, write);
            bind_s(&x, NG_BORDER_BLACK), bind_t(&x, g_t1[i], 3), bind_w(&x, g_t2[i], c);
            x = table(TID_G(si, i, 4), R_G0 + 2, write);
            bind_s(&x, NG_BORDER_BLACK), bind_t(&x, g_t2[i], c), bind_w(&x, g_t1[i], c);
            x = table(TID_G(si, i, 5), R_G0 + 3, write);
            bind_s(&x, NG_BORDER_BLACK), bind_t(&x, g_t1[i], c), bind_w(&x, g_t2[i], c);
            x = table(TID_G(si, i, 6), R_G0 + 4, write);
            bind_u(&x, k), bind_s(&x, NG_BORDER_BLACK), bind_s(&x, NG_EDGE), bind_t(&x, g_t2[i], c), bind_t(&x, prev, 1), bind_t(&x, &b_out[beta], 1);
            bind_w(&x, &g_out[i], 1);
        }
        for (uint32_t j = 0; j < DELTAS; j++) { /* delta: lsfg_delta.cpp */
            const uint32_t i = FIRST_DELTA + j, level = LEVELS - 1 - i;
            const struct ng_image *pg = j ? &g_out[i - 1] : 0, *p1 = j ? &d_out1[j - 1] : 0, *p2 = j ? &d_out2[j - 1] : 0;
            const uint32_t k = ubo_of(slot, j == 0 ? 2 : 0);
            for (uint32_t h = 0; h < HIST; h++) {
                x = table(TID_D(si, j, h), R_D0, write);
                bind_u(&x, k), bind_s(&x, NG_BORDER_WHITE), bind_s(&x, NG_EDGE);
                bind_t(&x, a_out[level][(h + 2) % HIST], c), bind_t(&x, a_out[level][h], c), bind_t(&x, pg, 1), bind_w(&x, d_t1[j], 3);
                x = table(TID_D(si, j, 7 + h), R_D0 + 5, write);
                bind_u(&x, k), bind_s(&x, NG_BORDER_WHITE), bind_s(&x, NG_EDGE);
                bind_t(&x, a_out[level][(h + 2) % HIST], c), bind_t(&x, a_out[level][h], c), bind_t(&x, pg, 1), bind_t(&x, p1, 1);
                bind_w(&x, d_t2[j], hc);
            }
            x = table(TID_D(si, j, 3), R_D0 + 1, write);
            bind_s(&x, NG_BORDER_BLACK), bind_t(&x, d_t1[j], 3), bind_w(&x, d_t2[j], c);
            x = table(TID_D(si, j, 4), R_D0 + 2, write);
            bind_s(&x, NG_BORDER_BLACK), bind_t(&x, d_t2[j], c), bind_w(&x, d_t1[j], c);
            x = table(TID_D(si, j, 5), R_D0 + 3, write);
            bind_s(&x, NG_BORDER_BLACK), bind_t(&x, d_t1[j], c), bind_w(&x, d_t2[j], c);
            x = table(TID_D(si, j, 6), R_D0 + 4, write);
            bind_u(&x, k), bind_s(&x, NG_BORDER_BLACK), bind_s(&x, NG_EDGE), bind_t(&x, d_t2[j], c), bind_t(&x, pg, 1), bind_t(&x, &b_out[level], 1);
            bind_w(&x, &d_out1[j], 1);
            for (uint32_t st = 6; st <= 8; st++) { /* temp2 -> temp1 -> temp2 -> temp1, on half the channels */
                x = table(TID_D(si, j, 4 + st), R_D0 + st, write);
                bind_s(&x, NG_BORDER_BLACK), bind_t(&x, st == 7 ? d_t1[j] : d_t2[j], hc), bind_w(&x, st == 7 ? d_t2[j] : d_t1[j], hc);
            }
            x = table(TID_D(si, j, 13), R_D0 + 9, write);
            bind_u(&x, k), bind_s(&x, NG_BORDER_BLACK), bind_s(&x, NG_EDGE), bind_t(&x, d_t1[j], hc), bind_t(&x, p2, 1), bind_w(&x, &d_out2[j], 1);
        }
    }
    if (write) /* every table the GPU reads from now on, out of the CPU's cache (review: the length was 0) */
        flush(gpu + OFF_LSFG_CODE + tables_start, place_at);
}

/* --- start --- */

static void read_close(void)
{
    if (fd >= 0)
        ((close_fn)g->fn_close)(fd);
    fd = -1;
}

static void give_back(void)
{
    read_close(); /* a read that had not ended: the file is closed with the memory it went into */
    if (!work)
        return;
    g->motion_base = 0; /* first: the stub must not give it back again */
    if (g->fn_munmap && g->fn_release_direct && ((int32_t (*)(void *, uint64_t))g->fn_munmap)(work, work_bytes) == 0)
        ((release_fn)g->fn_release_direct)((int64_t)work_phys, work_bytes);
    g->motion_phys = g->motion_bytes = 0;
    work = 0;
}

/* the memory, counted first: 0 = taken, else W_MEM_* */
static int work_take(uint64_t bytes)
{
    uint64_t free_bytes = 0;
    int64_t free_at = 0, phys = 0;
    g->lsfg_bytes = bytes;
    if (g->fn_avail_direct &&
        ((avail_fn)g->fn_avail_direct)(0, (int64_t)g->direct_end, GPU_ALIGN, &free_at, &free_bytes) == 0 &&
        free_bytes < bytes + MOTION_RESERVE)
        return W_MEM_FREE; /* the game keeps what it needs */
    int32_t rc = -1;
    for (int32_t type = 0; type <= 12 && rc != 0; type += 12)
        rc = ((alloc_fn)g->fn_alloc_direct)(0, (int64_t)g->direct_end, bytes, GPU_ALIGN, type, &phys);
    if (rc != 0)
        return W_MEM_ALLOC;
    void *at = 0;
    if (((map_fn)g->fn_map_direct)(&at, bytes, 0x33, 0, phys, GPU_ALIGN) != 0 || !at) {
        if (g->fn_release_direct)
            ((release_fn)g->fn_release_direct)(phys, bytes);
        return W_MEM_MAP;
    }
    work = at, work_bytes = bytes, work_phys = (uint64_t)phys;
    g->motion_phys = (uint64_t)phys, g->motion_bytes = bytes;
    g->motion_base = (uint64_t)(uintptr_t)at; /* last: from here on the stub gives it back at the stop */
    return 0;
}

/* the work memory is LSFG's (struct ng_shared motion_*, as only one generator holds work memory) */
int lsfg_holds(void)
{
    return work != 0;
}

/* this frame's added frames fit what LSFG started with: as many as its memory and tables are for, at the shown size
 * its images were made for. Else core/show.c gives its memory back once nothing of it is in flight, and it starts anew */
int lsfg_fits(uint32_t count)
{
    return !work || (count <= gens_max && shown_w == run_w && shown_h == run_h);
}

/* core/show.c: nothing of LSFG is in flight. Its memory goes back; asked again, it starts anew (from what was kept of
 * the file: not read again) */
void lsfg_drop(void)
{
    guard_drop(); /* its snapshots were stopped with LSFG's passes (core/show.c): its memory goes too */
    give_back();
    state = ST_OFF;
    g->lsfg_state = state;
}

/* core/show.c: the stage ends or pauses. A read of the file that had not ended stops: its memory goes back (nothing of
 * it is on the GPU) and the file is closed; LSFG starts anew when asked again */
void lsfg_end(void)
{
    if (state != ST_READING)
        return;
    give_back();
    state = ST_OFF;
    g->lsfg_state = state;
}

/* core/util.c fail(): the core is not called again, so a read of lsfg.ngp that had not ended closes its file here (its
 * memory goes back with the stub's stop, as for every generator) */
void lsfg_failed(void)
{
    read_close();
}

/* LSFG without its file (none, or the loader did not look: generator was not 2 when the game started): the setting
 * generator 2 then is generator 0 exactly (core/show.c, core/text.c); only the loader's status line says why */
int lsfg_absent(void)
{
    return g->lsfg_file == NGP_MISSING || g->lsfg_file == NGP_NOT_ASKED;
}

/* the setting is not 2 (now): LSFG is off unless it still holds memory (core/show.c gives that back first). A refusal
 * is kept only while LSFG stays chosen: chosen again, it tries again */
void lsfg_unchosen(void)
{
    if (!work && state > ST_OFF) {
        state = ST_OFF;
        g->lsfg_state = state;
        g->lsfg_why = 0;
    }
}

/* the file into `work` at file_at, as the loader checked it, READ_STEP bytes a frame (verify finding: one read of the
 * whole file stalled the game's flip thread). Its sum is taken with each step, so the last frame hashes no more than
 * one step; the header's body_sum is not hashed again: bytes with the loader's whole-file sum are the bytes it checked
 * (loader/lsfg.c ran ngp_check with the body). 0: not all read yet; 1: all of it, checked; -1: W_READ (g->lsfg_file
 * says more). The file is closed at the end either way */
static int read_more(void)
{
    uint8_t *const to = work + file_at;
    uint64_t step = 0;
    int64_t n = 1;
    while (read_done < g->lsfg_file_bytes && step < READ_STEP) {
        const uint64_t left = g->lsfg_file_bytes - read_done, room = READ_STEP - step;
        n = ((read_fn)g->fn_read)(fd, to + read_done, left < room ? left : room);
        if (n <= 0)
            break;
        read_sum = ngp_fnv64(read_sum, to + read_done, (uint64_t)n);
        read_done += (uint64_t)n, step += (uint64_t)n;
    }
    if (n > 0 && read_done < g->lsfg_file_bytes)
        return 0; /* the next frame reads on */
    read_close();
    if (read_done != g->lsfg_file_bytes || read_sum != g->lsfg_file_sum || ngp_check(to, read_done, read_done, NGS_MAGIC, 0) != NGP_OK) {
        g->lsfg_file = NGP_CHANGED;
        return -1;
    }
    return 1;
}

/* each role's module found, checked and its layout as the chain binds it. 0 or W_* */
static int modules_fit(const uint8_t *file, uint32_t set)
{
    uint32_t at = 0;
    for (uint32_t r = 0; r < R_COUNT; r++) {
        const struct ngp_entry *e = ngp_find(file, set, ids[set][r]);
        if (!e)
            return W_NO_MODULE;
        sh[r] = (const struct ngs_header *)(file + e->offset);
        if (ng_shader_check(sh[r], e->bytes) != 0 || sh[r]->address32_hi != shader->address32_hi)
            return W_BAD_SHADER;
        uint8_t want[40];
        const uint32_t n = layout(r, chans, want);
        const struct ngs_binding *b = (const struct ngs_binding *)(sh[r] + 1);
        for (uint32_t i = 0; i < sh[r]->binding_count; i++)
            if (b[i].binding >= n || b[i].type != want[b[i].binding])
                return W_LAYOUT;
        uint32_t same = r;
        for (uint32_t q = 0; q < r; q++)
            if (ids[set][q] == ids[set][r])
                same = q;
        code_off[r] = same < r ? code_off[same] : at; /* a module of two roles is placed once */
        if (same == r)
            at += (sh[r]->code_bytes + 0xffu) & ~0xffu;
    }
    if (sh[R_MIP]->table_bytes > RING_TABLE || sh[R_GEN]->table_bytes > RING_TABLE)
        return W_RING_TABLE;
    tables_start = (at + 63u) & ~63u;
    return 0;
}

/* the modules' headers and bindings into kept[], sh[] pointed at them: the file's memory may go back from here on.
 * Their code must be in NG's GPU block already */
static void keep(uint32_t set)
{
    for (uint32_t r = 0; r < R_COUNT; r++)
        if (sh[r]->binding_count > KEPT_BINDINGS)
            return; /* modules_fit's layout check refuses more; nothing kept then, the next start reads the file */
    for (uint32_t r = 0; r < R_COUNT; r++) {
        uint8_t *const to = kept + r * KEPT_STEP;
        copy(to, (const uint8_t *)sh[r], (uint32_t)(sizeof(struct ngs_header) + sh[r]->binding_count * sizeof(struct ngs_binding)));
        sh[r] = (const struct ngs_header *)to;
    }
    kept_set = set, kept_tables_start = tables_start;
}

static int finish(int rc, int again);

static int start(uint32_t count)
{
    state = ST_UNFIT;
    if (g->lsfg_file != NGP_OK || !g->lsfg_file_bytes) {
        g->lsfg_why = W_FILE;
        return 0;
    }
    if (g->gpu_bytes < LSFG_END) {
        g->lsfg_why = W_GPU_BLOCK;
        return 0;
    }
    const uint32_t set = NG_SW(&cfg, lsfg_perf) ? NGP_SET_PERFORMANCE : NGP_SET_QUALITY;
    chans = set == NGP_SET_PERFORMANCE ? 2 : 4;
    gens_max = mode_run() == 1 || count > 1 ? 2 : 1; /* the memory and tables of a second only then (as this start runs) */
    nslots = gens_max == 2 ? SLOTS_MAX : 1;
    /* Sword's flow scale: 0.5 with two added frames, else 1.0; or the setting's 50, 75, 100 */
    const int32_t want = NG_SW(&cfg, lsfg_flow);
    const uint32_t flow = want == 0 ? (gens_max == 2 ? 50u : 100u) : want < 50 ? 50u : (uint32_t)want;
    run_w = shown_w, run_h = shown_h;
    seen = 0, h_next = 0, last_flip = ~0ull; /* new memory: the history is filled anew */
    flow_w = run_w * flow / 100, flow_h = run_h * flow / 100;
    g->lsfg_flow = flow, g->lsfg_set = set;
    const uint64_t images = layout_images(0);
    const int again = kept_set == set; /* the file was read before: its code is in place, its headers kept */
    const uint64_t bytes = (images + (again ? 0 : g->lsfg_file_bytes) + GPU_ALIGN - 1) & ~(uint64_t)(GPU_ALIGN - 1);
    int rc = work_take(bytes);
    if (rc != 0) {
        state = ST_REFUSED;
        g->lsfg_why = rc;
        return 0;
    }
    layout_images((uint64_t)(uintptr_t)work);
    read_set = set, run_flow = flow, file_at = images;
    if (again) {
        for (uint32_t r = 0; r < R_COUNT; r++)
            sh[r] = (const struct ngs_header *)(kept + r * KEPT_STEP);
        tables_start = kept_tables_start;
        return finish(0, 1);
    }
    kept_set = NO_SET; /* the code in the GPU block is about to change */
    read_close();
    fd = ((open_fn)g->fn_open)((const char *)g->lsfg_path, 0);
    if (fd < 0)
        return finish(W_READ, 0);
    read_done = 0, read_sum = NGP_FNV64_START;
    state = ST_READING; /* lsfg_ready reads it, READ_STEP bytes a frame, then finish() */
    return 0;
}

/* the rest of a start, once the modules are known (rc 0) or why not (rc W_*). 1 = LSFG runs */
static int finish(int rc, int again)
{
    const uint32_t set = read_set, flow = run_flow;
    if (rc == 0 && !again)
        rc = modules_fit(work + file_at, set);
    if (rc == 0) {
        static_tables(0);
        g->lsfg_gpu = OFF_LSFG_CODE - OFF_LSFG + tables_start + place_at;
        if (OFF_LSFG_CODE + tables_start + place_at > LSFG_END)
            rc = W_NO_ROOM;
    }
    if (rc != 0) {
        state = ST_UNFIT;
        give_back();
        g->lsfg_why = rc;
        return 0;
    }
    for (uint32_t r = 0; r < R_COUNT && !again; r++) {
        uint8_t *const at = gpu + OFF_LSFG_CODE + code_off[r];
        copy(at, (const uint8_t *)sh[r] + sh[r]->header_bytes, sh[r]->code_bytes);
        flush(at, sh[r]->code_bytes);
    }
    if (!again)
        keep(set);
    for (uint32_t i = 0; i < TABLES_MAX; i++)
        tbl_off[i] += tables_start;
    static_tables(1);
    /* the constants: Sword's GetBuffer(timestamp, first_iter, first_iter_s) */
    for (uint32_t k = 0; k < 2u + nslots * 3u; k++) {
        const uint32_t slot = k < 2 ? 0 : (k - 2) / 3;
        const uint32_t n = slot == 0 ? 1 : 2, gen = slot == 0 ? 0 : slot - 1;
        struct lsfg_constants c = { { 0, 0 }, 0, 0, 0, 0, 100.0f / (float)flow, 0.0f, 0.5f, { 0, 0, 0 } };
        c.timestamp = k == 0 ? 0.0f : k == 1 ? 0.5f : (float)(gen + 1) / (float)(n + 1);
        c.first_iter = k >= 2 && (k - 2) % 3 == 1;
        c.first_iter_s = k >= 2 && (k - 2) % 3 == 2;
        copy(ubo(k), &c, sizeof c);
    }
    flush(ubo(0), (2u + nslots * 3u) * 64u);
    for (uint32_t i = 0; i < 4; i++) /* black, transparent */
        ((volatile uint8_t *)(uintptr_t)null_image.address)[i] = 0;
    flush((const void *)(uintptr_t)null_image.address, 4);
    *(volatile uint64_t *)(gpu + OFF_LSFG) = 0;
    flush(gpu + OFF_LSFG, 8);
    guard_start(); /* the LSFG Guard: its memory once the game's render size is known (core/guard.c) */
    g->lsfg_why = 0;
    state = ST_ON;
    return 1;
}

/* LSFG was chosen and cannot run: MOTION takes its place (core/show.c). What start() refuses before it takes anything
 * is known here already, so a switch to LSFG where it cannot run never gives MOTION's memory back for nothing */
int lsfg_fallback(void)
{
    if (state == ST_REFUSED || state == ST_UNFIT)
        return 1;
    const int file = g->lsfg_file == NGP_OK && g->lsfg_file_bytes;
    if (!work && overlay_shader && (!file || g->gpu_bytes < LSFG_END)) {
        state = ST_UNFIT;
        g->lsfg_why = !file ? W_FILE : W_GPU_BLOCK;
        g->lsfg_state = state;
        return 1;
    }
    return 0;
}

/* --- each frame --- */

static void add(uint32_t role, uint32_t table, uint32_t gx, uint32_t gy, int barrier)
{
    plan[plan_count++] = (struct pass){ (uint8_t)role, (uint8_t)barrier, table, gx, gy };
}

static void add_static(uint32_t role, uint32_t tid, const struct ng_image *e, uint32_t shift, int barrier)
{
    add(role, OFF_LSFG_CODE + tbl_off[tid], groups(e->width, shift), groups(e->height, shift), barrier);
}

/* Can LSFG make this frame's added frames (into NG's buffers `buffers`, the game's newer frame being its buffer
 * `index`)? 1: planned, lsfg_emit puts the passes. 2: the first frames: the passes fill the history and the caller
 * shows the mix. 0: the caller shows something else. */
int lsfg_ready(const uint32_t *buffers, uint32_t count, uint32_t index, int idle)
{
    /* idle: nothing of a frame in flight is written again (the static tables never, the ring's after RING); the Guard
     * stages its snapshot's tables by it */
    if (state == ST_NONE || state == ST_OFF) /* core/show.c asks only while LSFG is chosen */
        state = ST_WAIT;
    g->lsfg_state = state;
    if ((state != ST_WAIT && state != ST_ON && state != ST_READING) || !overlay_shader)
        return 0; /* overlay_shader: set when the tile test passed */
    if (state == ST_WAIT && !start(count)) {
        g->lsfg_state = state;
        return 0;
    }
    if (state == ST_READING) { /* the file, a part a frame; the mix is shown meanwhile */
        const int got = read_more();
        if (got == 0 || !finish(got < 0 ? W_READ : 0, 0)) {
            g->lsfg_state = state;
            return 0;
        }
    }
    g->lsfg_state = state;
    if (count > gens_max || count == 0)
        return 0;
    if (shown_w != run_w || shown_h != run_h) { /* the images were made for the size at the start */
        g->lsfg_why = W_SIZE_CHANGED;
        return 0;
    }
    const uint64_t flip = g->flips;
    if (flip != last_flip + 1) /* a start, a pause or a skipped frame: the history anew */
        seen = 0, h_next = 0;
    last_flip = flip;
    const uint32_t h = h_next, warm = seen < WARMUP; /* h: this frame's history slot (Sword's frame_count % 3) */
    h_next = (h_next + 1) % HIST;
    if (seen < WARMUP)
        seen++;
    const uint32_t place = frame_no++ % RING;
    plan_count = 0;

    /* mipmaps of the newer game frame (a ring table: it holds the game's buffer) */
    uint8_t *const ring = gpu + OFF_LSFG_RING + place * 3u * RING_TABLE;
    struct ng_image frame[2];
    for (uint32_t i = 0; i < 2; i++) {
        ng_image_tiled(&frame[i], NG_FMT_RGBA8, shown_w, shown_h);
        /* [0] the older: without NG's text, its copy from before the text went in (core/text.c); [1] the newer */
        frame[i].address = i ? launch->game_buffer[index] : text_older(index);
    }
    struct tb x = { ring, sh[R_MIP], 0 };
    bind_u(&x, 0), bind_s(&x, NG_BORDER_BLACK), bind_t(&x, &frame[1], 1), bind_w(&x, mip, LEVELS);
    add(R_MIP, OFF_LSFG_RING + place * 3u * RING_TABLE, groups(flow_w, 6), groups(flow_h, 6), 1);
    /* alpha: each stage over every level, one barrier a stage */
    for (uint32_t st = 0; st < 4; st++)
        for (uint32_t l = 0; l < LEVELS; l++)
            add_static(R_A0 + st, st < 3 ? TID_A(l, st) : TID_A3(l, h), st < 2 ? &a_t1[l][0] : &a_t3[l][0], 3, l == 0);
    /* beta */
    add_static(R_B0, TID_B0(h), &b_t1[0], 3, 1);
    for (uint32_t st = 1; st <= 4; st++)
        add_static(R_B0 + st, TID_B(st), &b_t1[0], st == 4 ? 5 : 3, 1);
    if (!warm) {
        for (uint32_t j = 0; j < count; j++) {
            const uint32_t slot = (count - 1) * count / 2 + j, si = nslots == 1 ? 0 : slot;
            for (uint32_t i = 0; i < LEVELS; i++) {
                for (uint32_t st = 0; st < 5; st++)
                    add_static(R_G0 + st, TID_G(si, i, st == 0 ? h : 2 + st), &g_t1[i][0], 3, 1);
                if (i < FIRST_DELTA)
                    continue;
                for (uint32_t st = 0; st < 10; st++) {
                    const uint32_t k = st == 0 ? h : st < 5 ? 2 + st : st == 5 ? 7 + h : 4 + st;
                    add_static(R_D0 + st, TID_D(si, i - FIRST_DELTA, k), &d_t1[i - FIRST_DELTA][0], 3, 1);
                }
            }
            /* generate, into NG's buffer */
            struct ng_image target;
            ng_image_tiled(&target, NG_FMT_RGBA8, shown_w, shown_h);
            target.address = launch->block_at[buffers[j]];
            const uint32_t at = OFF_LSFG_RING + (place * 3u + 1u + j) * RING_TABLE;
            x = (struct tb){ gpu + at, sh[R_GEN], 0 };
            bind_u(&x, ubo_of(slot, 0)), bind_s(&x, NG_BORDER_BLACK), bind_s(&x, NG_EDGE), bind_t(&x, frame, 2);
            bind_t(&x, &g_out[LEVELS - 1], 1), bind_t(&x, &d_out1[DELTAS - 1], 1), bind_t(&x, &d_out2[DELTAS - 1], 1), bind_w(&x, &target, 1);
            add(R_GEN, at, groups(shown_w, 4), groups(shown_h, 4), 1);
        }
        g->lsfg_generated++;
        g->warp_frames++;
    } else {
        g->lsfg_warmup++;
    }
    flush(ring, 3u * RING_TABLE);
    guard_frame(buffers, count, index, idle, !warm); /* the LSFG Guard after generate (core/guard.c) */
    g->lsfg_passes = plan_count;
    return warm ? 2 : 1;
}

/* the passes lsfg_ready planned, a barrier where Sword's chain has one. 0, or fail() was called */
int lsfg_emit(struct cb_head *cb)
{
    uint32_t words_all = 0;
    for (uint32_t i = 0; i < plan_count; i++) {
        uint32_t words[NG_BARRIER_WORDS + NG_DISPATCH_MAX_WORDS];
        struct ng_words wd = { words, words + sizeof words / sizeof words[0], 0 };
        const struct pass *p = &plan[i];
        if (p->barrier)
            ng_emit_barrier(&wd, (uint64_t)(uintptr_t)gpu + OFF_LSFG, ++barrier_no);
        if (ng_emit_dispatch(&wd, sh[p->role], (uint64_t)(uintptr_t)gpu + OFF_LSFG_CODE + code_off[p->role],
                             (uint64_t)(uintptr_t)gpu + p->table, p->gx, p->gy) != 0) {
            fail(NG_FAIL_CMD_SPACE, -6);
            return -1;
        }
        words_all += (uint32_t)(wd.at - words);
        if (put(cb, words, (uint32_t)(wd.at - words)) != 0)
            return -1;
    }
    g->lsfg_words = words_all;
    return guard_emit(cb);
}
