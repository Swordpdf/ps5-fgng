/* lsfg_unit_test.c - core/lsfg.c alone on the PC: what the GPU can see of what the CPU wrote, and LSFG's memory.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 *   lsfg_unit_test <lsfg_test.ngp>
 *
 * inject_test's stand-in GPU reads the CPU's memory directly, so it cannot see a table the core forgot to flush. Here
 * core/lsfg.c runs against stand-ins of the core's helpers, and flush() is the only way bytes reach "the GPU's view":
 * a copy of NG's GPU block that takes each 64-byte line flush() names, as clflush pushes a line out of the cache. After
 * each call the CPU's block and the GPU's view must be the same in LSFG's region (0x1c0000 .. 0x1fffff). Then LSFG's
 * memory: two added frames asked after it started with one (lsfg_fits), given back (lsfg_drop), started anew.
 * The ngp is tests/host/lsfg_import_test.py's stand-in, made from NG's own GLSL: no Lossless.dll is used.
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "../../core/core.h"
#include "../../common/ng_lsfg_file.h"

unsigned long long ngp_hashed; /* bytes ngp_fnv64 hashed, here and in core/lsfg.c (built with NGP_FNV64_COUNTED) */

static int fails;
#define EXPECT(cond) \
    do { \
        if (!(cond)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            fails++; \
        } \
    } while (0)

/* --- what core/lsfg.c needs of the rest of the core --- */
struct ng_shared *g;
uint8_t *gpu;
const struct ngs_header *shader, *overlay_shader;
struct ng_cfg cfg;
struct ng_launch *launch;
uint32_t shown_w, shown_h;

static uint8_t *view; /* the GPU's view of NG's GPU block */
static int fail_calls, flush_calls;

void copy(void *dst, const void *src, uint64_t n) { memcpy(dst, src, n); }

void flush(const void *at, uint64_t n)
{
    flush_calls++;
    const uintptr_t lo = (uintptr_t)at & ~(uintptr_t)63, hi = (uintptr_t)at + n;
    for (uintptr_t p = lo; p < hi; p += 64)
        if (p >= (uintptr_t)gpu && p + 64 <= (uintptr_t)gpu + GPU_BYTES_WANT)
            memcpy(view + (p - (uintptr_t)gpu), (const void *)p, 64);
}

int fail(uint32_t why, int64_t detail)
{
    (void)why, (void)detail;
    lsfg_failed(); /* as core/util.c fail() */
    return fail_calls++, -1;
}

int put(struct cb_head *cb, const uint32_t *words, uint32_t count)
{
    (void)cb, (void)words, (void)count;
    return 0;
}

uint64_t text_older(uint32_t index) { return launch->game_buffer[1 - index]; }
/* the LSFG Guard (core/guard.c): inject_test runs it; here LSFG alone */
int guard_start(void) { return 0; }
void guard_drop(void) {}
void guard_frame(const uint32_t *buffers, uint32_t count, uint32_t index, int idle, int generated)
{
    (void)buffers, (void)count, (void)index, (void)idle, (void)generated;
}
int guard_emit(struct cb_head *cb) { (void)cb; return 0; }

/* --- the system's functions --- */
static int maps, unmaps, releases;
static int32_t fake_alloc(int64_t lo, int64_t hi, uint64_t bytes, uint64_t align, int32_t type, int64_t *phys)
{
    (void)lo, (void)hi, (void)align, (void)type;
    *phys = (int64_t)bytes;
    return 0;
}
static int32_t fake_map(void **at, uint64_t bytes, int32_t prot, int32_t flags, int64_t phys, uint64_t align)
{
    (void)prot, (void)flags, (void)phys, (void)align;
    void *p = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED)
        return -1;
    maps++;
    *at = p;
    return 0;
}
static int32_t fake_munmap(void *at, uint64_t bytes) { return unmaps++, munmap(at, bytes) == 0 ? 0 : -1; }
static int32_t fake_release(int64_t phys, uint64_t bytes) { return releases++, (uint64_t)phys == bytes ? 0 : -1; }
static int opens, closes;
static uint64_t read_bytes;
static int fake_open(const char *path, int flags) { return opens++, open(path, flags); }
static int64_t fake_read(int fd, void *buf, uint64_t n)
{
    const int64_t got = read(fd, buf, n > 3000 ? 3000 : n); /* short reads, as inject_test's */
    read_bytes += got > 0 ? (uint64_t)got : 0;
    return got;
}
static int fake_close(int fd) { return closes++, close(fd); }

/* LSFG's region: every byte the CPU wrote is in the GPU's view. Prints the first line that is not */
static int unflushed(void)
{
    for (uint32_t at = OFF_LSFG; at < LSFG_END; at += 64)
        if (memcmp(gpu + at, view + at, 64)) {
            printf("  the GPU does not see line %#x of NG's block (CPU %08x, GPU %08x)\n", at,
                   *(const uint32_t *)(gpu + at), *(const uint32_t *)(view + at));
            return 1;
        }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        printf("usage: lsfg_unit_test <lsfg_test.ngp>\n");
        return 2;
    }
    /* the file, checked as the loader checks it */
    FILE *f = fopen(argv[1], "rb");
    static uint8_t file[NGP_MAX_BYTES];
    const size_t n = f ? fread(file, 1, sizeof file, f) : 0;
    if (f)
        fclose(f);
    if (!n || ngp_check(file, n, n, NGS_MAGIC, 1) != NGP_OK) {
        printf("FAILED lsfg_unit_test: %s is no lsfg.ngp\n", argv[1]);
        return 1;
    }
    const struct ngp_entry *e = (const struct ngp_entry *)(file + sizeof(struct ngp_header));
    const struct ngs_header *first = (const struct ngs_header *)(file + e[0].offset);

    /* NG's GPU block in the window the modules' tables must lie in, as the console's */
    gpu = mmap((void *)((uint64_t)first->address32_hi << 32 | 0x40000000u), GPU_BYTES_WANT, PROT_READ | PROT_WRITE,
               MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    view = calloc(1, GPU_BYTES_WANT);
    if (gpu == MAP_FAILED || !view) {
        printf("FAILED lsfg_unit_test: no memory\n");
        return 1;
    }
    static struct ngs_header probe; /* the probe's shader: only its window is read */
    probe.address32_hi = first->address32_hi;
    shader = overlay_shader = &probe;
    static uint8_t shared[0x1000] __attribute__((aligned(64)));
    g = (struct ng_shared *)shared;
    g->gpu_bytes = GPU_BYTES_WANT;
    g->fn_alloc_direct = (uint64_t)(uintptr_t)fake_alloc, g->fn_map_direct = (uint64_t)(uintptr_t)fake_map;
    g->fn_munmap = (uint64_t)(uintptr_t)fake_munmap, g->fn_release_direct = (uint64_t)(uintptr_t)fake_release;
    g->fn_open = (uint64_t)(uintptr_t)fake_open, g->fn_read = (uint64_t)(uintptr_t)fake_read;
    g->fn_close = (uint64_t)(uintptr_t)fake_close;
    snprintf((char *)g->lsfg_path, sizeof g->lsfg_path, "%s", argv[1]);
    g->lsfg_file = NGP_OK, g->lsfg_file_bytes = n, g->lsfg_file_sum = ngp_fnv64(NGP_FNV64_START, file, n);
    cfg.generator = 2, cfg.lsfg_perf = 1, cfg.lsfg_flow = 0, cfg.mode = 0;
    static struct ng_launch l;
    launch = &l;
    for (uint32_t i = 0; i < 2; i++)
        l.game_buffer[i] = 0x300000000ull + i * 0x1000000ull;
    for (uint32_t i = 0; i < 6; i++)
        l.block_at[i] = 0x310000000ull + i * 0x1000000ull;
    l.blocks = 6;
    shown_w = 1920, shown_h = 1080;
    const uint32_t buffers[2] = { 3, 4 };

    /* verify finding 2: lsfg.ngp is read a part a frame (LSFG_READ_STEP, here 4096 bytes), the mix shown meanwhile
     * (lsfg_ready 0, state 6). The stage's end in the middle of it closes the file and gives the memory back */
    EXPECT(lsfg_ready(buffers, 1, 0, 1) == 0 && g->lsfg_state == 6 && opens == 1 && read_bytes == 0 && lsfg_holds());
    EXPECT(lsfg_ready(buffers, 1, 0, 1) == 0 && g->lsfg_state == 6 && read_bytes == 4096 && !lsfg_fallback());
    lsfg_end();
    EXPECT(g->lsfg_state == 1 && !lsfg_holds() && closes == 1 && unmaps == 1 && releases == 1 && g->motion_base == 0);
    maps = unmaps = releases = 0, opens = closes = 0, read_bytes = 0;
    /* fail() in the middle of the read (the core is not called again): the file is closed, nothing else is touched */
    {
        const int opens_was = opens, closes_was = closes;
        EXPECT(lsfg_ready(buffers, 1, 0, 1) == 0 && g->lsfg_state == 6 && opens == opens_was + 1); /* a start */
        EXPECT(lsfg_ready(buffers, 1, 0, 1) == 0 && closes == closes_was);
        fail(NG_FAIL_CMD_SPACE, -1);
        EXPECT(closes == closes_was + 1 && fail_calls == 1);
        lsfg_failed(); /* a second call: no second close */
        EXPECT(closes == closes_was + 1);
        lsfg_end(); /* the stage's end after it: memory back, the file is not closed again */
        EXPECT(closes == closes_was + 1 && !lsfg_holds());
        fail_calls = 0;
        maps = unmaps = releases = 0, opens = closes = 0, read_bytes = 0;
    }
    /* asked again: read anew from the start, never more than a part in one frame */
    uint64_t most = 0, most_hashed = 0;
    int frames = 0, got;
    do {
        const uint64_t was = read_bytes, hashed_was = ngp_hashed;
        got = lsfg_ready(buffers, 1, 0, 1);
        most = read_bytes - was > most ? read_bytes - was : most;
        most_hashed = ngp_hashed - hashed_was > most_hashed ? ngp_hashed - hashed_was : most_hashed;
        frames++;
    } while (got == 0 && g->lsfg_state == 6 && frames < 100);
    EXPECT(frames == 1 + (int)((n + 4095) / 4096) && most <= 4096 && read_bytes == n && opens == 1 && closes == 1);
    /* the file's sum a step a frame too: the last frame hashed no more than a step (before: the whole file twice) */
    EXPECT(most_hashed <= 4096 && n > 8192);
    if (fails)
        printf("  read: frames %d most %llu bytes %llu of %zu opens %d closes %d\n", frames, (unsigned long long)most,
               (unsigned long long)read_bytes, n, opens, closes);
    /* review, must fix: the start writes the code, the constants and every static table (about 300 of them); the
     * first frame its ring tables. The GPU must see all of it */
    EXPECT(got == 2); /* the first frames fill the history */
    EXPECT(g->lsfg_state == 3 && g->lsfg_why == 0 && lsfg_holds() && maps == 1 && fail_calls == 0);
    EXPECT(g->lsfg_gpu > 0x4000); /* the stand-in modules' code and tables */
    EXPECT(!unflushed());
    for (uint64_t flip = 1; flip < 8; flip++) { /* the warm-up, then frames with generate: their ring places too */
        g->flips = flip;
        EXPECT(lsfg_ready(buffers, 1, (uint32_t)(flip & 1), 1) == (flip < 2 ? 2 : 1));
        EXPECT(!unflushed());
    }

    /* review: two added frames asked of an LSFG that started with one (the mode "40 to 120" set while paused). It does
     * not fit: core/show.c gives its memory back once nothing of it is in flight, then it starts anew for two */
    EXPECT(lsfg_fits(1) && !lsfg_fits(2));
    lsfg_drop();
    EXPECT(!lsfg_holds() && g->lsfg_state == 1 && unmaps == 1 && releases == 1 && g->motion_base == 0);
    EXPECT(lsfg_fits(2)); /* nothing held */
    memset(gpu + OFF_LSFG, 0xee, LSFG_END - OFF_LSFG); /* what the old start left there, as the GPU still has it */
    memcpy(view + OFF_LSFG, gpu + OFF_LSFG, LSFG_END - OFF_LSFG);
    g->flips = 20;
    EXPECT(lsfg_ready(buffers, 2, 0, 1) == 2 && lsfg_holds() && maps == 2 && lsfg_fits(2) && g->lsfg_state == 3);
    EXPECT(g->motion_base && g->motion_bytes == g->lsfg_bytes);
    EXPECT(!unflushed());
    for (uint64_t flip = 21; flip < 26; flip++) {
        g->flips = flip;
        EXPECT(lsfg_ready(buffers, 2, (uint32_t)(flip & 1), 1) == (flip < 22 ? 2 : 1) && g->lsfg_passes == (flip < 22 ? 34u : 166u));
        EXPECT(!unflushed());
    }
    /* a new shown size: it does not fit either */
    shown_w = 1280, shown_h = 720;
    EXPECT(!lsfg_fits(1));
    shown_w = 1920, shown_h = 1080;

    /* the setting is not 2 any more: off once its memory went back (until then it stays on) */
    lsfg_unchosen();
    EXPECT(g->lsfg_state == 3 && lsfg_holds());
    lsfg_drop();
    lsfg_unchosen();
    EXPECT(g->lsfg_state == 1 && !lsfg_holds() && unmaps == 2 && !lsfg_fallback());
    /* LSFG's file absent: generator 2 is generator 0 (core/show.c generator_setting) */
    EXPECT(!lsfg_absent());
    g->lsfg_file = NGP_MISSING;
    EXPECT(lsfg_absent());
    g->lsfg_file = NGP_NOT_ASKED;
    EXPECT(lsfg_absent());
    g->lsfg_file = NGP_DAMAGED;
    EXPECT(!lsfg_absent());

    printf("%s lsfg_unit_test (%d flushes)\n", fails ? "FAILED" : "ok", flush_calls);
    return fails != 0;
}
