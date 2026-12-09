/* guard.c - the LSFG Guard: the player taken from the newer game frame over LSFG's added frames, with the head fix.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * ps5-mvfg's LSFG Guard (Sword's mvfg.inc lsfg_guard_record, mvfg.comp PASS 9; #153, Arctco): LSFG makes its added
 * frames from the pictures alone and tears the player apart where she moves against the background. After LSFG's
 * generate, MOTION's Guard runs over each added frame from the game's own motion and depth: her silhouette is found
 * (shaders/motion/guard.comp steps 0..3, as for MOTION) and taken from the newer game frame along her motion; around her
 * LPZ Framegen v1.2.1's head fix (Lilpez, GPL-3.0) puts back what LSFG left in neither game frame (step 4 with
 * -DHEADFIX=1). The head fix is always on: ps5-mvfg's switch that turned it off is not carried over (NG has no switch
 * that turns a fix off). The setting guard (a DEBUG switch, 1) turns the LSFG Guard off with MOTION's.
 * Not here: the game's UI layer's masks (core/ui.c runs for MOTION and FSR3): step 4 leaves the game's UI alone by its
 * alpha mark, as ps5-mvfg's Guard does without masks. And not with 10-bit frames: LSFG has no 10-bit path (core/show.c).
 *
 * The snapshot. The game's motion and depth images are only sure to hold this frame's while its upscaler reads them,
 * so the snapshot runs on the render thread right after it (after_apply, as core/motion.c's: MOTION's snap shader from
 * MOTION's code), into SLOTS slots: B's, A's, and one the game's next frame may already write.
 *
 * Memory: the slots and the Guard's buffer, for the render size it first sees, from the game's free direct memory,
 * apart from LSFG's (LSFG starts before the game's render size may be known). Given back with LSFG's (lsfg_drop: the
 * snapshots were stopped and nothing of LSFG is in flight) and by the stub at the stop (struct ng_shared guard_*). A
 * render size that outgrows it: no Guard until LSFG starts anew (guard_state 4).
 *
 * NG's GPU block OFF_GUARD .. GUARD_END: its fence, a UI block and buffer of zeros, the snapshot's blocks and tables
 * (two sets: when the game makes its images anew the other is written, as in core/motion.c), then FRAME_RING places of
 * the per-frame blocks and tables. Its passes are put after LSFG's (lsfg_emit), each behind a barrier.
 */
#include "core.h"

#define SLOTS   3u
#define FRAMES  2u /* added frames for one frame of the game, at most */
#define G_FENCE      (OFF_GUARD)
#define G_UI_BLOCK   (OFF_GUARD + 0x100u) /* the Guard's UI block: zeros, no masks */
#define G_UI_BUF     (OFF_GUARD + 0x200u) /* the UI buffer it binds: 0x100 bytes of zeros, never read without masks */
#define G_SNAP_BLOCK (OFF_GUARD + 0x300u) /* [set][slot] blocks of UBO_BYTES */
#define G_SNAP_TABLE (OFF_GUARD + 0x800u) /* [set][slot] tables of TABLE2_STEP */
#define G_RING       (OFF_GUARD + 0x1000u)
#define G_PLACE      0x800u               /* a ring place: FRAMES blocks, then from G_TABLES its tables */
#define G_TABLES     0x100u
enum { T_REF, T_MASK, T_GROW, T_REC, T_HEAD, T_COUNT = T_HEAD + FRAMES };
#define PLAN_MAX (4u + FRAMES)

_Static_assert(G_SNAP_BLOCK + 2u * SLOTS * UBO_BYTES <= G_SNAP_TABLE, "the guard's snapshot blocks run into its tables");
_Static_assert(G_SNAP_TABLE + 2u * SLOTS * TABLE2_STEP <= G_RING, "the guard's snapshot tables run into its ring");
_Static_assert(FRAMES * UBO_BYTES <= G_TABLES, "a guard ring place's blocks run into its tables");
_Static_assert(G_TABLES + T_COUNT * TABLE2_STEP <= G_PLACE, "a guard ring place holds less than a frame's tables");
_Static_assert(G_RING + FRAME_RING * G_PLACE <= GUARD_END, "the guard's ring runs out of its region");

enum { GS_OFF, GS_WAIT, GS_ON, GS_REFUSED, GS_OUTGROWN };

static const struct ngs_header *sh[MOTION_GUARD_COUNT];
static uint64_t code[MOTION_GUARD_COUNT];
static uint8_t *mem;
static int64_t mem_phys;
static uint64_t mem_bytes, room, snap_bytes, guard_at, guard_bytes; /* room: the most render texels it holds */
static uint32_t refused; /* the memory was refused: not asked again until LSFG starts anew */

static uint32_t snap_words[16];
static uint32_t settle = WARP_SETTLE, last_set = 1;
static volatile uint32_t snap_set = ~0u;
static volatile uint32_t snap_w, snap_h;
static volatile uint64_t snap_count;
static volatile uint32_t snap_count_set;
static uint64_t snap_used;
static uint32_t had_snapshot, frame_no, barrier_no;

static struct pass {
    uint8_t shader, table;
    uint16_t place;
    uint32_t width, height;
} plan[PLAN_MAX];
static uint32_t plan_count;

static uint8_t *snap_block(uint32_t set, uint32_t slot) { return gpu + G_SNAP_BLOCK + (set * SLOTS + slot) * UBO_BYTES; }
static uint8_t *snap_table(uint32_t set, uint32_t slot) { return gpu + G_SNAP_TABLE + (set * SLOTS + slot) * TABLE2_STEP; }
static uint8_t *ring_block(uint32_t place, uint32_t j) { return gpu + G_RING + place * G_PLACE + j * UBO_BYTES; }
static uint8_t *ring_table(uint32_t place, uint32_t t) { return gpu + G_RING + place * G_PLACE + G_TABLES + t * TABLE2_STEP; }

static void set_entry(uint8_t *table, uint32_t s, uint32_t binding, const uint32_t *entry, uint32_t bytes)
{
    const struct ngs_binding *b = ng_shader_binding(sh[s], binding);
    if (b) /* a binding the compiler removed is left out */
        copy(table + b->offset, entry, bytes);
}

static void bind_block(uint8_t *table, uint32_t s, uint32_t binding, const uint8_t *block)
{
    uint32_t e[4];
    ng_desc_uniform_buffer(e, (uint64_t)(uintptr_t)block, UBO_BYTES);
    set_entry(table, s, binding, e, 16);
}

static void bind_buffer(uint8_t *table, uint32_t s, uint32_t binding, uint64_t at, uint64_t bytes)
{
    uint32_t e[4];
    ng_desc_storage_buffer(e, at, (uint32_t)bytes);
    set_entry(table, s, binding, e, 16);
}

/* a frame of the game or of NG, as shown (8 bits a channel: LSFG has no 10-bit path) */
static void bind_frame(uint8_t *table, uint32_t s, uint32_t binding, uint64_t address, int write)
{
    uint32_t e[12];
    struct ng_image image;
    ng_image_tiled(&image, NG_FMT_RGBA8, shown_w, shown_h);
    image.address = address;
    if (write)
        ng_desc_storage_image(e, &image);
    else
        ng_desc_sampled_image(e, &image, NG_BILINEAR);
    set_entry(table, s, binding, e, write ? 32 : 48);
}

/* an image of the game by its own words (they name its layout and compression data) */
static void bind_game_image(uint8_t *table, uint32_t s, uint32_t binding, const uint32_t *words)
{
    uint32_t e[12];
    struct ng_image image;
    ng_image_tiled(&image, NG_FMT_RGBA8, shown_w, shown_h);
    ng_desc_sampled_image(e, &image, NG_NEAREST); /* for the sampler's words */
    copy(e, words, 32);
    set_entry(table, s, binding, e, 48);
}

static void words_size(const uint32_t *words, uint32_t *w, uint32_t *h)
{
    *w = ((words[2] & 0xfffu) << 2 | words[1] >> 30) + 1;
    *h = (words[2] >> 14 & 0x3fffu) + 1;
}

/* the render thread's command buffer, as core/motion.c reads it */
struct thread_cb {
    uint32_t *bottom, *top, *up, *down;
    uint64_t grow, grow_arg;
    uint32_t held;
};
#define CONTEXT_CB      0x12610u
#define CONTEXT_CHANGED 0x12124u

/* called by the upscaler's blob on the render thread, after the game's own function: the snapshot */
static void after_apply(struct ng_apply *a, uint64_t context)
{
    const uint32_t set = snap_set;
    if (set > 1 || !context || (context & 7) || (a->seq & 1))
        return;
    struct thread_cb *cb = (struct thread_cb *)(uintptr_t)(context + CONTEXT_CB);
    if (!cb->bottom || cb->bottom > cb->up || cb->up > cb->down) {
        g->snap_refused++;
        return;
    }
    const uint32_t slot = (uint32_t)(snap_count % SLOTS);
    uint32_t words[NG_DISPATCH_MAX_WORDS];
    struct ng_words w = { words, words + NG_DISPATCH_MAX_WORDS, 0 };
    if (ng_emit_dispatch(&w, sh[MOTION_SNAP], code[MOTION_SNAP], (uint64_t)(uintptr_t)snap_table(set, slot),
                         ng_groups(snap_w, sh[MOTION_SNAP]->workgroup[0]), ng_groups(snap_h, sh[MOTION_SNAP]->workgroup[1])) != 0)
        return;
    const uint64_t need = (uint64_t)(w.at - words);
    uint64_t space = (uint64_t)(cb->down - cb->up) > cb->held ? (uint64_t)(cb->down - cb->up) - cb->held : 0;
    if (space < need && cb->grow) {
        ((void (*)(struct thread_cb *, uint64_t, uint64_t))(uintptr_t)cb->grow)(cb, cb->held + need, cb->grow_arg);
        space = cb->up <= cb->down && (uint64_t)(cb->down - cb->up) > cb->held ? (uint64_t)(cb->down - cb->up) - cb->held : 0;
    }
    if (space < need) {
        g->snap_refused++;
        return;
    }
    copy(cb->up, words, need * 4);
    cb->up += need;
    *(volatile uint8_t *)(uintptr_t)(context + CONTEXT_CHANGED) = 1;
    snap_count_set = set;
    snap_count++;
    g->snaps++;
}

/* the snapshot's tables for the game's images as they are now, into the set that is not in use */
static void snap_stage(uint32_t set, const uint32_t *words, uint32_t w, uint32_t h)
{
    for (uint32_t slot = 0; slot < SLOTS; slot++) {
        struct motion_block block = { 0 };
        block.render_w = (int32_t)w, block.render_h = (int32_t)h;
        block.display_w = (int32_t)shown_w, block.display_h = (int32_t)shown_h;
        block.cur = slot * w * h * 2;
        copy(snap_block(set, slot), &block, sizeof block);
        flush(snap_block(set, slot), sizeof block);
        uint8_t *const t = snap_table(set, slot);
        bind_block(t, MOTION_SNAP, 0, snap_block(set, slot));
        bind_game_image(t, MOTION_SNAP, 1, words);
        bind_game_image(t, MOTION_SNAP, 2, words + 8);
        bind_buffer(t, MOTION_SNAP, 3, (uint64_t)(uintptr_t)mem, snap_bytes);
        flush(t, TABLE2_STEP);
    }
}

/* the memory for a render size: 1 = there (taken now or before) */
static int take(uint32_t w, uint32_t h)
{
    const uint64_t texels = (uint64_t)w * h;
    if (mem)
        return texels <= room;
    if (refused || !g->fn_alloc_direct || !g->fn_map_direct)
        return 0;
    /* the slots, then the Guard's buffer (shaders/motion/guard.comp): a word, two masks of 8x8 blocks, a record a texel */
    const uint64_t guard = (1 + 2 * (uint64_t)((w + 7) / 8) * ((h + 7) / 8) + texels) * 4;
    const uint64_t bytes = (texels * 8 * SLOTS + guard + GPU_ALIGN - 1) & ~(uint64_t)(GPU_ALIGN - 1);
    uint64_t free_bytes = 0;
    int64_t free_at = 0, phys = 0;
    refused = 1;
    if (g->fn_avail_direct &&
        ((avail_fn)g->fn_avail_direct)(0, (int64_t)g->direct_end, GPU_ALIGN, &free_at, &free_bytes) == 0 &&
        free_bytes < bytes + MOTION_RESERVE)
        return 0; /* the game keeps what it needs */
    int32_t rc = -1;
    for (int32_t type = 0; type <= 12 && rc != 0; type += 12)
        rc = ((alloc_fn)g->fn_alloc_direct)(0, (int64_t)g->direct_end, bytes, GPU_ALIGN, type, &phys);
    if (rc != 0)
        return 0;
    void *at = 0;
    if (((map_fn)g->fn_map_direct)(&at, bytes, 0x33, 0, phys, GPU_ALIGN) != 0 || !at) {
        if (g->fn_release_direct)
            ((release_fn)g->fn_release_direct)(phys, bytes);
        return 0;
    }
    refused = 0;
    mem = at, mem_phys = phys, mem_bytes = bytes, room = texels;
    snap_bytes = texels * 8 * SLOTS, guard_at = snap_bytes, guard_bytes = guard;
    g->guard_phys = (uint64_t)phys, g->guard_bytes = bytes;
    g->guard_base = (uint64_t)(uintptr_t)at; /* last: from here on the stub gives it back at the stop */
    return 1;
}

/* LSFG starts (core/lsfg.c start): the Guard's GPU block set up, its snapshots anew. 0 = its shaders do not fit */
int guard_start(void)
{
    for (uint32_t i = 0; i < MOTION_GUARD_COUNT; i++)
        if (!(sh[i] = motion_guard_shader(i, &code[i]))) {
            sh[0] = 0, g->guard_state = GS_OFF;
            return 0;
        }
    for (uint32_t i = 0; i < 0x300u; i += 8) /* the fence (its wait reads all 64 bits), the UI block and buffer */
        *(volatile uint64_t *)(gpu + OFF_GUARD + i) = 0;
    flush(gpu + OFF_GUARD, 0x300u);
    snap_set = ~0u, settle = WARP_SETTLE, had_snapshot = 0, refused = 0;
    g->guard_state = GS_WAIT;
    return 1;
}

/* core/lsfg.c lsfg_drop: the snapshots were stopped (motion_end) and nothing of LSFG is in flight. The memory goes back */
void guard_drop(void)
{
    snap_set = ~0u, had_snapshot = 0, plan_count = 0;
    g->guard_state = GS_OFF;
    if (!mem)
        return;
    g->guard_base = 0; /* first: the stub must not give it back again */
    if (g->fn_munmap && g->fn_release_direct && ((int32_t (*)(void *, uint64_t))g->fn_munmap)(mem, mem_bytes) == 0)
        ((release_fn)g->fn_release_direct)(mem_phys, mem_bytes);
    g->guard_phys = g->guard_bytes = 0;
    mem = 0, mem_bytes = room = 0;
}

/* Each frame LSFG plans (core/lsfg.c lsfg_ready, after its passes): the snapshot kept going, and when LSFG made
 * `count` added frames into NG's buffers `buffers` and B's snapshot is fresh without a cut, the Guard over each.
 * idle: nothing of NG is in flight */
void guard_frame(const uint32_t *buffers, uint32_t count, uint32_t index, int idle, int generated)
{
    plan_count = 0;
    struct ng_apply *a = (struct ng_apply *)((uint8_t *)g + NG_APPLY_OFFSET);
    if (!sh[0] || a->magic != NG_APPLY_MAGIC || g->guard_state == GS_OFF)
        return;
    if (settle < WARP_SETTLE)
        settle++;
    /* the stage ended or paused since (core/motion.c motion_end took the blob's call away): the snapshots anew */
    if (snap_set <= 1 && a->fn_after != (uint64_t)(uintptr_t)&after_apply) {
        last_set = snap_set;
        snap_set = ~0u;
        had_snapshot = 0;
    }
    uint32_t words[16];
    copy(words, (const void *)a->words[NG_APPLY_MOTION], 32);
    copy(words + 8, (const void *)a->words[NG_APPLY_DEPTH], 32);
    const int described = !(a->seq & 1) && a->words_at[NG_APPLY_MOTION] && words[0] && a->words_at[NG_APPLY_DEPTH] && words[8];
    int same = snap_set <= 1;
    for (uint32_t i = 0; i < 16; i++)
        same = same && words[i] == snap_words[i];
    int fresh = 0;
    if (described && !same) {
        /* the game made its images anew: the other set, once nothing reads what it held */
        if (snap_set <= 1) {
            last_set = snap_set;
            snap_set = ~0u;
        }
        had_snapshot = 0;
        uint32_t w, h;
        words_size(words, &w, &h);
        if (w < 64 || h < 64 || !(idle || settle >= WARP_SETTLE))
            return;
        if (!take(w, h)) {
            g->guard_state = mem ? GS_OUTGROWN : GS_REFUSED;
            return;
        }
        const uint32_t set = last_set ^ 1;
        snap_stage(set, words, w, h);
        copy(snap_words, words, sizeof words);
        settle = 0;
        last_set = set;
        snap_w = w, snap_h = h;
        snap_used = snap_count;
        snap_set = set;
        a->fn_after = (uint64_t)(uintptr_t)&after_apply;
        g->guard_state = GS_WAIT;
        return; /* the first snapshot comes with the game's next frame */
    } else if (described && snap_set <= 1) {
        const uint64_t snaps = snap_count;
        fresh = snaps == snap_used + 1 && snap_count_set == snap_set;
        snap_used = snaps;
    }
    const int prev = fresh && had_snapshot;
    had_snapshot = (uint32_t)fresh;
    if (!generated || !fresh || a->cut || count == 0 || count > FRAMES || !NG_SW(&cfg, guard))
        return;
    g->guard_state = GS_ON;

    const uint32_t place = frame_no++ % FRAME_RING;
    const uint32_t texel_words = snap_w * snap_h * 2;
    const uint32_t cur = (uint32_t)((snap_used + SLOTS - 1) % SLOTS) * texel_words;
    const uint32_t before = (uint32_t)((snap_used + SLOTS - 2) % SLOTS) * texel_words;
    const uint64_t older = text_older(index), newer = launch->game_buffer[index];
    for (uint32_t j = 0; j < count; j++) {
        struct motion_block block = { 0 };
        block.render_w = (int32_t)snap_w, block.render_h = (int32_t)snap_h;
        block.display_w = (int32_t)shown_w, block.display_h = (int32_t)shown_h;
        block.t = (float)(j + 1) / (float)(count + 1);
        block.cur = cur, block.prev = before, block.flags = prev ? 1u : 0u; /* FLAG_PREV: A's snapshot is there */
        copy(ring_block(place, j), &block, sizeof block);
    }
    flush(ring_block(place, 0), FRAMES * UBO_BYTES);
    /* she is found once (steps 0..3); each added frame takes her from the records (step 4, with the head fix) */
    static const uint8_t reads_snap[4] = { 1, 1, 0, 1 };
    const uint32_t bw = (snap_w + 7) / 8, bh = (snap_h + 7) / 8;
    const uint32_t width[4] = { 1, bw, bw, snap_w }, height[4] = { 1, bh, bh, snap_h };
    const uint64_t at = (uint64_t)(uintptr_t)mem;
    for (uint32_t i = 0; i < 4; i++) {
        uint8_t *const t = ring_table(place, T_REF + i);
        bind_block(t, MOTION_GUARD_REF + i, 0, ring_block(place, 0));
        if (reads_snap[i])
            bind_buffer(t, MOTION_GUARD_REF + i, 1, at, snap_bytes);
        bind_buffer(t, MOTION_GUARD_REF + i, 2, at + guard_at, guard_bytes);
        plan[plan_count++] = (struct pass){ (uint8_t)(MOTION_GUARD_REF + i), (uint8_t)(T_REF + i), (uint16_t)place, width[i], height[i] };
    }
    for (uint32_t j = 0; j < count; j++) {
        uint8_t *const t = ring_table(place, T_HEAD + j);
        bind_block(t, MOTION_GUARD_HEAD, 0, ring_block(place, j));
        bind_buffer(t, MOTION_GUARD_HEAD, 1, at, snap_bytes);
        bind_buffer(t, MOTION_GUARD_HEAD, 2, at + guard_at, guard_bytes);
        bind_frame(t, MOTION_GUARD_HEAD, 3, older, 0);
        bind_frame(t, MOTION_GUARD_HEAD, 4, newer, 0);
        bind_frame(t, MOTION_GUARD_HEAD, 5, launch->block_at[buffers[j]], 1);
        bind_buffer(t, MOTION_GUARD_HEAD, 6, (uint64_t)(uintptr_t)gpu + G_UI_BUF, 0x100);
        bind_block(t, MOTION_GUARD_HEAD, 7, gpu + G_UI_BLOCK);
        plan[plan_count++] = (struct pass){ MOTION_GUARD_HEAD, (uint8_t)(T_HEAD + j), (uint16_t)place, shown_w, shown_h };
    }
    flush(ring_table(place, 0), T_COUNT * TABLE2_STEP);
    g->guard_frames++;
}

/* the passes guard_frame planned, each behind a barrier: it reads what the one before wrote (LSFG's generate first).
 * 0, or fail() was called */
int guard_emit(struct cb_head *cb)
{
    for (uint32_t i = 0; i < plan_count; i++) {
        uint32_t words[NG_BARRIER_WORDS + NG_DISPATCH_MAX_WORDS];
        struct ng_words w = { words, words + sizeof words / sizeof words[0], 0 };
        const struct pass *p = &plan[i];
        ng_emit_barrier(&w, (uint64_t)(uintptr_t)gpu + G_FENCE, ++barrier_no);
        if (ng_emit_dispatch(&w, sh[p->shader], code[p->shader], (uint64_t)(uintptr_t)ring_table(p->place, p->table),
                             ng_groups(p->width, sh[p->shader]->workgroup[0]),
                             ng_groups(p->height, sh[p->shader]->workgroup[1])) != 0) {
            fail(NG_FAIL_CMD_SPACE, -8);
            return -1;
        }
        if (put(cb, words, (uint32_t)(w.at - words)) != 0)
            return -1;
    }
    return 0;
}
