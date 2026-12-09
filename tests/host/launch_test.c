/* launch_test.c - the registration blob (core/regstub.c) against a stand-in system.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The blob's bytes run from a page that can be executed but not read, as in the game.
 */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#include "../../common/ng_launch.h"

static int fails;
#define EXPECT(c) \
    do { \
        if (!(c)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            fails++; \
        } \
    } while (0)

struct record {
    uint64_t data, meta, r0, r1;
};
typedef uint64_t (*reg_entry)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);

static int allocs, maps, unmaps, releases, refuse_alloc_at, refuse_map_at, refuse_big;
static int64_t held; /* bytes of direct memory out */
static struct record seen[16];
static int seen_count, reg_calls;
static uint64_t seen_args[4];

static int32_t fake_alloc(int64_t lo, int64_t hi, uint64_t bytes, uint64_t align, int32_t type, int64_t *phys)
{
    (void)lo;
    if (hi != 0x380000000ll || align != 0x20000 || type != 12)
        return -9;
    if (++allocs == refuse_alloc_at)
        return (int32_t)0x80020023;
    held += (int64_t)bytes;
    *phys = 0x100000000ll * allocs;
    return 0;
}
static int32_t fake_map(void **at, uint64_t bytes, int32_t prot, int32_t flags, int64_t phys, uint64_t align)
{
    (void)flags, (void)phys;
    if (prot != 0x33 || align != 0x20000)
        return -9;
    if (++maps == refuse_map_at)
        return (int32_t)0x80020016;
    *at = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return 0;
}
static int32_t fake_munmap(void *at, uint64_t bytes)
{
    unmaps++;
    return munmap(at, bytes);
}
static int32_t fake_release(int64_t phys, uint64_t bytes)
{
    (void)phys;
    releases++;
    held -= (int64_t)bytes;
    return 0;
}
static int32_t fake_register(int32_t handle, int32_t set, int32_t start, void *buffers, int32_t count, void *attr,
                             int32_t a7, void *a8)
{
    reg_calls++;
    seen_args[0] = (uint64_t)handle, seen_args[1] = (uint64_t)set, seen_args[2] = (uint64_t)start;
    seen_args[3] = (uint64_t)a7 + (uint64_t)(uintptr_t)a8 + (uint64_t)(uintptr_t)attr;
    seen_count = count;
    memcpy(seen, buffers, sizeof(struct record) * (size_t)(count > 16 ? 16 : count));
    if (refuse_big && count > 2)
        return (int32_t)0x8029000a;
    return 0;
}

static int output_calls, output_offered = 1, output_reg_calls = -1; /* reg_calls when 120 Hz was requested */
static int output_refuse; /* 1 = the request is refused */
static int32_t fake_supported(int32_t handle, uint32_t request, const void *a, const void *b, const void *c)
{
    (void)a, (void)b, (void)c;
    output_calls++;
    return handle == 7 && request == NG_OUTPUT_120HZ ? output_offered : -1;
}
static int32_t fake_configure(int32_t handle, uint32_t request, const void *a, const void *b, const void *c)
{
    (void)a, (void)b, (void)c;
    output_calls++;
    output_reg_calls = reg_calls;
    if (output_refuse)
        return (int32_t)0x8029000b;
    return handle == 7 && request == NG_OUTPUT_120HZ ? 0 : -1;
}

static struct ng_launch *l;
static reg_entry entry;

static void start(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        exit(2);
    uint8_t blob[4096];
    const size_t n = fread(blob, 1, sizeof blob, f);
    fclose(f);
    l = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    l->magic = NG_LAUNCH_MAGIC;
    l->fn_register = (uint64_t)(uintptr_t)fake_register;
    l->fn_alloc_direct = (uint64_t)(uintptr_t)fake_alloc;
    l->fn_map_direct = (uint64_t)(uintptr_t)fake_map;
    l->fn_munmap = (uint64_t)(uintptr_t)fake_munmap;
    l->fn_release_direct = (uint64_t)(uintptr_t)fake_release;
    l->direct_end = 0x380000000ull;
    l->block_bytes = 33423360;
    l->blocks_want = 4;
    l->display_want = 2;
    uint8_t *code = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    memcpy(code, blob, n);
    const uint64_t placeholder = NG_REGSTUB_PLACEHOLDER, address = (uint64_t)(uintptr_t)l;
    uint8_t *at = memmem(code, n, &placeholder, 8);
    EXPECT(at != NULL);
    if (at)
        memcpy(at, &address, 8);
    mprotect(code, 4096, PROT_EXEC);
    entry = (reg_entry)(uintptr_t)code;
    allocs = maps = unmaps = releases = reg_calls = 0;
    held = 0;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        printf("usage: launch_test <regstub.bin>\n");
        return 2;
    }
    struct record game[2] = { { 0x1111000, 1, 2, 3 }, { 0x2222000, 4, 5, 6 } };
    uint64_t attr[8] = { 10, 11, 12, 13, 14, 15, 16, 17 };

    /* 1. the usual start: four blocks taken, two of them appended to the game's two */
    start(argv[1]);
    uint64_t rc = entry(7, 0, 0, (uint64_t)(uintptr_t)game, 2, (uint64_t)(uintptr_t)attr, 0, 0);
    EXPECT(rc == 0 && reg_calls == 1 && seen_count == 4 && seen_args[0] == 7);
    EXPECT(l->blocks == 4 && l->expanded == 1 && l->first_index == 2 && l->game_count == 2 && l->calls == 1);
    EXPECT(held == 4 * 33423360ll && allocs == 4 && maps == 4);
    EXPECT(!memcmp(&seen[0], &game[0], sizeof game) && seen[2].data == l->block_at[0] && seen[3].data == l->block_at[1]);
    EXPECT(seen[2].meta == 1 && seen[2].r0 == 2 && seen[3].r1 == 3 && l->block_at[2] && l->block_at[3]);
    EXPECT(l->game_buffer[0] == 0x1111000 && l->game_buffer[1] == 0x2222000 && l->game_buffer[2] == 0);
    EXPECT(l->attribute[0] == 10 && l->attribute[7] == 17);
    EXPECT(l->menu_taken == 0 && l->menu_at == 0); /* no menu block asked for: none taken */
    /* the game registers the same buffers again, with a new first one: NG's ride again, nothing new is taken */
    game[0].data = 0x3333000;
    rc = entry(7, 0, 0, (uint64_t)(uintptr_t)game, 2, (uint64_t)(uintptr_t)attr, 0, 0);
    EXPECT(rc == 0 && seen_count == 4 && allocs == 4 && l->expand_calls == 2 && l->game_buffer[0] == 0x3333000);
    /* another set of buffers on the same handle goes through unchanged, and NG stands down: the buffers it rode on
     * may be gone (show() skips while expanded is 0) */
    rc = entry(7, 1, 0, (uint64_t)(uintptr_t)game, 2, (uint64_t)(uintptr_t)attr, 0, 0);
    EXPECT(rc == 0 && seen_count == 2 && l->expanded == 0 && seen_args[1] == 1 && l->game_buffer[0] == 0 && l->game_buffer[1] == 0);
    /* the old set again: NG's ride again */
    rc = entry(7, 0, 0, (uint64_t)(uintptr_t)game, 2, (uint64_t)(uintptr_t)attr, 0, 0);
    EXPECT(rc == 0 && seen_count == 4 && l->expanded == 1 && l->expand_calls == 3 && l->game_buffer[0] == 0x3333000);
    /* another start index, then another count: the same */
    rc = entry(7, 0, 1, (uint64_t)(uintptr_t)game, 2, (uint64_t)(uintptr_t)attr, 0, 0);
    EXPECT(rc == 0 && seen_count == 2 && l->expanded == 0 && l->game_buffer[0] == 0 && l->expand_calls == 3);
    rc = entry(7, 0, 0, (uint64_t)(uintptr_t)game, 2, (uint64_t)(uintptr_t)attr, 0, 0);
    EXPECT(l->expanded == 1 && l->game_buffer[1] == 0x2222000);
    rc = entry(7, 0, 0, (uint64_t)(uintptr_t)game, 1, (uint64_t)(uintptr_t)attr, 0, 0);
    EXPECT(rc == 0 && seen_count == 1 && l->expanded == 0 && l->game_buffer[0] == 0 && l->game_buffer[1] == 0);
    /* another handle (another output) is left alone */
    rc = entry(7, 0, 0, (uint64_t)(uintptr_t)game, 2, (uint64_t)(uintptr_t)attr, 0, 0);
    rc = entry(8, 1, 0, (uint64_t)(uintptr_t)game, 2, (uint64_t)(uintptr_t)attr, 0, 0);
    EXPECT(rc == 0 && seen_count == 2 && l->expanded == 1 && l->game_buffer[0] == 0x3333000);

    /* 2. the third block is refused: none is kept, the game's call goes unchanged */
    start(argv[1]);
    refuse_alloc_at = 3;
    rc = entry(7, 0, 0, (uint64_t)(uintptr_t)game, 2, (uint64_t)(uintptr_t)attr, 0, 0);
    EXPECT(rc == 0 && seen_count == 2 && l->blocks == 0 && l->expanded == 0 && held == 0);
    EXPECT(l->take_rc == (int32_t)0x80020023 && unmaps == 2 && releases == 2 && l->block_at[0] == 0);
    rc = entry(7, 0, 0, (uint64_t)(uintptr_t)game, 2, (uint64_t)(uintptr_t)attr, 0, 0);
    EXPECT(allocs == 3 && seen_count == 2); /* asked once per game, not again */
    refuse_alloc_at = 0;

    /* 3. a block that cannot be mapped goes back too */
    start(argv[1]);
    refuse_map_at = 2;
    rc = entry(7, 0, 0, (uint64_t)(uintptr_t)game, 2, (uint64_t)(uintptr_t)attr, 0, 0);
    EXPECT(rc == 0 && seen_count == 2 && l->blocks == 0 && held == 0 && l->take_rc == (int32_t)0x80020016);
    refuse_map_at = 0;

    /* 4. the system refuses the larger registration: the game's own goes through, the memory stays NG's */
    start(argv[1]);
    refuse_big = 1;
    rc = entry(7, 0, 0, (uint64_t)(uintptr_t)game, 2, (uint64_t)(uintptr_t)attr, 0, 0);
    EXPECT(rc == 0 && reg_calls == 2 && seen_count == 2 && l->expanded == 0 && l->fallback == 1 && l->blocks == 4);
    EXPECT(l->expand_rc == (int32_t)0x8029000a);
    refuse_big = 0;

    /* 5. more game buffers than NG can copy: left alone */
    start(argv[1]);
    struct record many[9] = { { 0 } };
    rc = entry(7, 0, 0, (uint64_t)(uintptr_t)many, 9, (uint64_t)(uintptr_t)attr, 5, 0);
    EXPECT(rc == 0 && seen_count == 9 && l->expanded == 0 && l->blocks == 4);

    /* 6. six blocks: four of them appended (blocks 0, 1, 4, 5), and 120 Hz asked for once, before the registration */
    start(argv[1]);
    l->blocks_want = 6, l->display_want = 4;
    l->fn_output_supported = (uint64_t)(uintptr_t)fake_supported;
    l->fn_configure_output = (uint64_t)(uintptr_t)fake_configure;
    l->hz_want = 1;
    rc = entry(7, 0, 0, (uint64_t)(uintptr_t)game, 2, (uint64_t)(uintptr_t)attr, 0, 0);
    EXPECT(rc == 0 && seen_count == 6 && l->blocks == 6 && l->expanded == 1 && l->first_index == 2);
    EXPECT(seen[2].data == l->block_at[0] && seen[3].data == l->block_at[1] && seen[4].data == l->block_at[4] &&
           seen[5].data == l->block_at[5]);
    EXPECT(output_calls == 2 && output_reg_calls == 0 && l->hz_asked == 2 && l->hz_supported == 1 && l->hz_rc == 0);
    EXPECT(ng_launch_120hz(l) == 1 && ng_mode_run(1, l) == 1 && ng_mode_run(2, l) == 2);
    rc = entry(7, 0, 0, (uint64_t)(uintptr_t)game, 2, (uint64_t)(uintptr_t)attr, 0, 0);
    EXPECT(rc == 0 && output_calls == 2 && l->expand_calls == 2);
    /* a screen without 120 Hz: asked, not requested; a 120 Hz mode runs as 30 to 60 */
    start(argv[1]);
    l->blocks_want = 6, l->display_want = 4;
    l->fn_output_supported = (uint64_t)(uintptr_t)fake_supported;
    l->fn_configure_output = (uint64_t)(uintptr_t)fake_configure;
    l->hz_want = 1;
    output_offered = 0, output_calls = 0;
    rc = entry(7, 0, 0, (uint64_t)(uintptr_t)game, 2, (uint64_t)(uintptr_t)attr, 0, 0);
    EXPECT(rc == 0 && output_calls == 1 && l->hz_supported == 0 && l->hz_rc == -1 && l->expanded == 1 && l->hz_asked == 2);
    EXPECT(ng_launch_120hz(l) == 0 && ng_mode_run(1, l) == 0 && ng_mode_run(2, l) == 0 && ng_mode_run(3, l) == 3 &&
           ng_mode_run(0, l) == 0);
    /* the system's refusal (an error code) counts as none */
    start(argv[1]);
    l->fn_output_supported = (uint64_t)(uintptr_t)fake_supported;
    l->fn_configure_output = (uint64_t)(uintptr_t)fake_configure;
    l->hz_want = 1;
    output_offered = (int32_t)0x80290001, output_calls = 0;
    rc = entry(7, 0, 0, (uint64_t)(uintptr_t)game, 2, (uint64_t)(uintptr_t)attr, 0, 0);
    EXPECT(rc == 0 && output_calls == 1 && l->hz_asked == 2 && ng_mode_run(1, l) == 0);
    /* offered, but the request refused: 30 to 60 */
    start(argv[1]);
    l->fn_output_supported = (uint64_t)(uintptr_t)fake_supported;
    l->fn_configure_output = (uint64_t)(uintptr_t)fake_configure;
    l->hz_want = 1;
    output_offered = 1, output_calls = 0, output_refuse = 1;
    rc = entry(7, 0, 0, (uint64_t)(uintptr_t)game, 2, (uint64_t)(uintptr_t)attr, 0, 0);
    EXPECT(rc == 0 && output_calls == 2 && l->hz_supported == 1 && l->hz_rc == (int32_t)0x8029000b &&
           ng_launch_120hz(l) == 0 && ng_mode_run(1, l) == 0);
    output_refuse = 0;
    /* the question at every start, the request only with hz_want 1: a 30 to 60 start (0) and a start made for 30 to 60
     * because the screen had no 120 Hz last time (2) learn the screen and change nothing */
    for (uint32_t want = 0; want <= 2; want += 2) {
        start(argv[1]);
        l->fn_output_supported = (uint64_t)(uintptr_t)fake_supported;
        l->fn_configure_output = (uint64_t)(uintptr_t)fake_configure;
        l->hz_want = want;
        output_offered = 1, output_calls = 0, output_reg_calls = -1;
        rc = entry(7, 0, 0, (uint64_t)(uintptr_t)game, 2, (uint64_t)(uintptr_t)attr, 0, 0);
        EXPECT(rc == 0 && output_calls == 1 && output_reg_calls == -1 && l->hz_asked == 2 && l->hz_supported == 1 &&
               l->hz_rc == -1 && l->expanded == 1);
        EXPECT(ng_launch_120hz(l) == (want == 2 ? 0 : -1) && ng_mode_run(1, l) == (want == 2 ? 0 : 1));
    }
    /* no answer: the system's functions not found. Nothing asked, nothing known, the mode as set */
    start(argv[1]);
    l->hz_want = 1;
    rc = entry(7, 0, 0, (uint64_t)(uintptr_t)game, 2, (uint64_t)(uintptr_t)attr, 0, 0);
    EXPECT(rc == 0 && l->hz_asked == 0 && ng_launch_120hz(l) == -1 && ng_mode_run(1, l) == 1);
    EXPECT(ng_launch_120hz(NULL) == -1 && ng_mode_run(2, NULL) == 2);
    /* the start's mode from what the screen was at the last start */
    EXPECT(ng_mode_launch(1, 0) == 0 && ng_mode_launch(2, 0) == 0 && ng_mode_launch(1, 1) == 1 &&
           ng_mode_launch(1, NG_SCREEN_UNKNOWN) == 1 && ng_mode_launch(3, 0) == 3 && ng_mode_launch(0, 1) == 0);

    /* 7. NG's menu block (loader/gametab.c asks with menu_bytes): taken after NG's blocks, the same way, once */
    start(argv[1]);
    l->menu_bytes = 0x20000;
    rc = entry(7, 0, 0, (uint64_t)(uintptr_t)game, 2, (uint64_t)(uintptr_t)attr, 0, 0);
    EXPECT(rc == 0 && seen_count == 4 && l->blocks == 4 && l->expanded == 1 && allocs == 5 && maps == 5);
    EXPECT(l->menu_taken == 1 && l->menu_rc == 0 && l->menu_at != 0 && l->menu_phys == 0x500000000ull &&
           held == 4 * 33423360ll + 0x20000);
    const uint64_t menu_at = l->menu_at;
    rc = entry(7, 0, 0, (uint64_t)(uintptr_t)game, 2, (uint64_t)(uintptr_t)attr, 0, 0);
    EXPECT(allocs == 5 && l->menu_at == menu_at); /* once per game */
    /* NG's blocks refused: the menu block is not asked for (1), nothing more taken */
    start(argv[1]);
    l->menu_bytes = 0x20000;
    refuse_alloc_at = 3;
    rc = entry(7, 0, 0, (uint64_t)(uintptr_t)game, 2, (uint64_t)(uintptr_t)attr, 0, 0);
    EXPECT(rc == 0 && l->blocks == 0 && allocs == 3 && held == 0 && l->menu_taken == 1 && l->menu_rc == 1 && l->menu_at == 0);
    /* the menu block refused by the system: NG's blocks stay, the answer is kept */
    start(argv[1]);
    l->menu_bytes = 0x20000;
    refuse_alloc_at = 5;
    rc = entry(7, 0, 0, (uint64_t)(uintptr_t)game, 2, (uint64_t)(uintptr_t)attr, 0, 0);
    EXPECT(rc == 0 && l->blocks == 4 && l->expanded == 1 && l->menu_taken == 1 && l->menu_rc == (int32_t)0x80020023 &&
           l->menu_at == 0 && held == 4 * 33423360ll);
    refuse_alloc_at = 0;
    /* ... or it cannot be mapped: given back */
    start(argv[1]);
    l->menu_bytes = 0x20000;
    refuse_map_at = 5;
    rc = entry(7, 0, 0, (uint64_t)(uintptr_t)game, 2, (uint64_t)(uintptr_t)attr, 0, 0);
    EXPECT(rc == 0 && l->blocks == 4 && l->menu_taken == 1 && l->menu_rc == (int32_t)0x80020016 && l->menu_at == 0 &&
           releases == 1 && held == 4 * 33423360ll);
    refuse_map_at = 0;

    printf("%s launch_test\n", fails ? "FAILED" : "ok");
    return fails != 0;
}
