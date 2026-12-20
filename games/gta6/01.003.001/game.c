/* games/gta6/01.003.001/game.c - game profile: Grand Theft Auto VI (PS5), 01.003.001 (PPSA01547, PPSA38500).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The same places as games/gta6/01.002.001/game.c (PPSA38500 01.002.001), found again in 01.003.001's eboot and in a memory dump
 * of it in the world (2026-12-20):
 *   - the imports by their symbol (NID), not by the stubs' order: the stubs moved by one entry here and there (the pad
 *     import's neighbour is another function). The PSSR availability check is a new import, tU5e3f9gSiU: every caller
 *     of 01.002.001's yu17wG8L5FI calls it in 01.003.001, and the old one is gone
 *   - code: each proof below is the old proof's instruction in the new game, the same bytes but for RIP-relative
 *     displacements (their targets are this game's places), checked instruction by instruction
 *   - data: through the code that reads or writes it (every mapped reference agrees), and the tables (the upscalers'
 *     functions at 13, the size function at 10) read in the dump
 * NG checks each place before it writes, as with 01.002.001.
 */
#include "../../../common/ng_game.h"

const struct ng_game ng_game_gta6_01_003_001 = {
    .name = "Grand Theft Auto VI",
    /* PPSA38500 at 01.003.001 is the same program: its eboot's code, data, relro and dynamic segments are PPSA01547's
     * byte for byte (the packages differ in their signed header and signature only) */
    .title_ids = { "PPSA01547", "PPSA38500" },
    .version = "01.003.001",

    .flip_stub = 0x8ec9200,
    .flip_slot = 0xa3477b8,
    /* the .bss ends at 0xe6e1da8; its last 16 KiB page ends at 0xe6e4000 (01.002.001: 0xe7c54e8, 0xe7c8000) */
    .image_end = 0xe6e4000,

    /* scePadReadState (NID YndgXqQVV7c): the slot 0xa346878, one entry past where the plain old-to-new shift puts it */
    .pad_stub = 0x8ec7380,
    .pad_slot = 0xa346878,

    .register_stub = 0x8ec78d0,
    .register_slot = 0xa346b20,
    .display_bytes = 33423360, /* 3840 x 2176 x 4 */
    .pro_check = 0x8ec7540, /* tU5e3f9gSiU, PSSR's availability check (games/gta6/01.003.001/patches.c PSSR_CHECK) */

    .upscaler_active = 0x0b32ed18,
    .upscaler_slot = 13,
    /* the fallback's apply 0x61f9980 compares the field of view with +0xa0 / +0xa4 as 01.002.001's did (0x61f99e5..) */
    .upscaler = { { "PSSR", 0x0b32f750, 0x0a2a8530, 0x061f5780, 0 }, { "fallback", 0x0b32f990, 0x0a2a85d0, 0x061f9980, 0xa0 } },
    /* the ten `mov reg, 0x185c00000` of the game, the same ten as 01.002.001's, in the order of game.c */
    .budget_at = { 0x00c41dd8, 0x00c42009, 0x00806e3b, 0x063b8558, 0x066c1db2,
                   0x083f7794, 0x083f7b84, 0x084b84b4, 0x08a6d8cc, 0x08a6df48 },
    .budget_value = 0x185c00000ull,
    .budget_lowered = 0x145c00000ull,
    /* the check 0x83f7730 (01.002.001: 0x8480d40), the same code */
    .budget_use = {
        .in_use = 0x0e479a70, .most = 0x0e2d9a78, .on = 0x0e479a68, .refused = 0x0e479a60,
        .proof = {
            { 0x083f7782, 7, { 0x48, 0x03, 0x15, 0xe7, 0x22, 0x08, 0x06 } }, /* add rdx, [0xe479a70] */
            { 0x083f778b, 7, { 0x80, 0x3d, 0xd6, 0x22, 0x08, 0x06, 0x00 } }, /* cmpb [0xe479a68], 0 */
            { 0x083f77a5, 7, { 0xc6, 0x05, 0xb4, 0x22, 0x08, 0x06, 0x01 } }, /* movb [0xe479a60], 1 */
            { 0x083f7ed2, 7, { 0x48, 0x8b, 0x05, 0x97, 0x1b, 0x08, 0x06 } }, /* mov rax, [0xe479a70] */
            { 0x083f7ed9, 7, { 0x48, 0x39, 0x05, 0x98, 0x1b, 0xee, 0x05 } }, /* cmp [0xe2d9a78], rax */
            { 0x083f7ee2, 7, { 0x48, 0x89, 0x05, 0x8f, 0x1b, 0xee, 0x05 } }, /* mov [0xe2d9a78], rax */
        },
    },

    /* the live render and output: game.c's places. The fallback's table 0xa2a85d0, entry 10 = 0x61f98e0 (its render size,
     * the same 18 bytes but for the displacement of the 2/3); the reset 0x84a4390; the L3+R3 effect's maker 0x23d1ed0 */
    .live = {
        .upscaler = 1, .size_slot = 10, .size_fn = 0x061f98e0,
        .kind = 0x0b32ed38, .kind_this = 6,
        .reset_pending = 0x0e2da3c0, .in_reset = 0x0e2da3c1, .renderer_up = 0x0e2a080c,
        .lod_now = 0x0e2af0c8, .haze = 0x0be6ab00,
        .scales = 0x90, .sizes = 0x44, .lod_mode = 0xa8,
        .fx = { .render = { 0x0d61ac60, 0x0becaba8 }, .output = { 0x0becada0, 0x0becadb0 },
                .vt_texture = 0x0a2f4d40, .vt_view = 0x0a2f4de8,
                .state = 0x0be2ed40, .state_index = { 0x0e5d36e8, 0x0e5d36ec }, .state_step = 0x38,
                .view_texture = 0x08, .tex_base = 0x18, .tex_size = 0x38, .tex_entry = 0x78, .mtype = 12 },
        .proof = {
            { 0x084a42e0, 8, { 0xc6, 0x05, 0xd9, 0x60, 0xe3, 0x05, 0x01, 0xc3 } }, /* movb [0xe2da3c0], 1; ret */
            { 0x084a43ed, 7, { 0xc6, 0x05, 0xcd, 0x5f, 0xe3, 0x05, 0x01 } },       /* movb [0xe2da3c1], 1 */
            { 0x084a46b0, 7, { 0x80, 0x3d, 0x09, 0x5d, 0xe3, 0x05, 0x01 } },       /* cmpb [0xe2da3c0], 1 */
            { 0x03d1b1b5, 7, { 0x80, 0x3d, 0x50, 0x56, 0x58, 0x0a, 0x01 } },       /* cmpb [0xe2a080c], 1 */
            { 0x063c6c67, 6, { 0x89, 0x05, 0xcb, 0x80, 0xf6, 0x04 } },             /* mov [0xb32ed38], eax */
            { 0x061fa5e5, 7, { 0x41, 0x8b, 0x86, 0xa8, 0x00, 0x00, 0x00 } },       /* mov eax, [r14 + 0xa8] */
            { 0x061fb8c5, 8, { 0xc4, 0xc1, 0x7a, 0x2a, 0x46, 0x44, 0xc4, 0xc1 } }, /* vcvtsi2ss [r14 + 0x44]; [r14 + 0x4c] */
            { 0x061fb905, 8, { 0xc5, 0xfa, 0x11, 0x05, 0xbb, 0x37, 0x0b, 0x08 } }, /* vmovss [0xe2af0c8], xmm0 */
            { 0x03f4e394, 7, { 0x48, 0x8b, 0x3d, 0x65, 0xc7, 0xf1, 0x07 } },       /* mov rdi, [0xbe6ab00] */
            { 0x023cb078, 7, { 0x48, 0x8d, 0x05, 0xc1, 0x9c, 0xf2, 0x07 } },       /* lea rax, [0xa2f4d40] */
            { 0x0848be4b, 7, { 0x48, 0x8d, 0x0d, 0x96, 0x8f, 0xe6, 0x01 } },       /* lea rcx, [0xa2f4de8] */
            { 0x0848be6b, 4, { 0x49, 0x89, 0x7f, 0x08 } },                         /* mov [r15 + 8], rdi */
            { 0x023d1f9e, 7, { 0x48, 0x89, 0x05, 0xbb, 0x8c, 0x24, 0x0b } },       /* mov [0xd61ac60], rax */
            { 0x023d1fff, 7, { 0x48, 0x89, 0x05, 0xa2, 0x8b, 0xaf, 0x09 } },       /* mov [0xbecaba8], rax */
            { 0x023d2258, 7, { 0x48, 0x89, 0x05, 0x41, 0x8b, 0xaf, 0x09 } },       /* mov [0xbecada0], rax */
            { 0x023d22e2, 7, { 0x48, 0x89, 0x05, 0xc7, 0x8a, 0xaf, 0x09 } },       /* mov [0xbecadb0], rax */
            { 0x036f3740, 5, { 0xb8, 0x58, 0x00, 0x00, 0x00 } },                   /* mov eax, 0x58 */
            { 0x036f374e, 5, { 0xb8, 0x5c, 0x00, 0x00, 0x00 } },                   /* mov eax, 0x5c */
            { 0x036f3753, 7, { 0x48, 0x8d, 0x0d, 0x36, 0xff, 0xed, 0x0a } },       /* lea rcx, [0xe5d3690] */
            { 0x036f375e, 7, { 0x48, 0x8d, 0x0d, 0xcb, 0xb5, 0x73, 0x08 } },       /* lea rcx, [0xbe2ed30] */
            { 0x036f3765, 8, { 0x48, 0x6b, 0xc0, 0x38, 0x80, 0x7c, 0x08, 0x10 } }, /* imul rax, 0x38; cmpb [rax + rcx + 0x10], 0 */
        },
    },

    /* "60 FPS" by Criminal at its 01.003.001 places: the two writes of the frame step, and the step itself */
    .unlock = {
        { 0x0409e2a1, 8, { 0xc5, 0xfa, 0x11, 0x05, 0x37, 0x3d, 0xa6, 0x06 }, { 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 } },
        { 0x03d1dda6, 8, { 0xc5, 0xfa, 0x11, 0x05, 0x32, 0x42, 0xde, 0x06 }, { 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 } },
        { 0x0ab01fe0, 4, { 0x89, 0x88, 0x08, 0x3d }, { 0x3e, 0xc3, 0xae, 0x39 } },
    },
    /* the frame step (1/30 s as shipped): read at 0x1079cfe (01.002.001: 0x113f246) and through its address at 0x1079ee6 */
    .unlock_data = 0x0ab01fe0,
    /* N = [[[0xe68bc40] + 8] + 0x808 + 0x614], the same chain (0x3d1dd5f, 0x409e21a) */
    .step_count = { 0x0e68bc40, 0x8, 0x808 + 0x614 },
    /* the present reads 0xe6d8228 (0x8496fd2), compares with 0xe2db954 (0x8496fdf), calls the rate import 0x8ec79f0
     * (0x84970de) and keeps the interval at 0xe2db954 (0x84970eb) */
    .flip_interval = 0x0e2db954,

    /* the code segment's file part ends at 0x8ec92cc; its page at 0x8ecc000 */
    .pad_lo = 0x8ec9300,
    .pad_hi = 0x8ecc000,
    /* VI-Patch has no version for 01.003.001: no other mod's pieces are known in this padding */
    .pad_known = { { 0, 0 } },
    .pad_seen = { { 0, 0 } },

    /* the .bss tail 0xe6e1da8 .. 0xe6e4000 holds less than 01.002.001's (0x2258 bytes against 0x2b18). NG's shared
     * block is its last page, as there. 01.002.001 kept the page before it free for ps5-mvfg's block (other_fg): there is
     * no ps5-mvfg for 01.003.001, so that page holds the Settings tab's words (games/gta6/01.003.001/gametab.py BSS) */
    .shared_at = 0xe6e3000,
    .shared_bytes = 0x1000,
    .other_fg_at = 0xe6e2000,
    .other_fg_bytes = 0,

    /* the UI layer: as 01.002.001 (the game's render targets; to be seen on the console) */
    .ui_mask = { 0, 0xffffff00u, ~0u, ~0u, ~0u, ~0u, ~0u, 0 },
    .ui_value = { 0, 0xc3800000u, 0x021bc3bfu, 0x91b00facu, 0, 0x00700000u, 0x006b0000u, 0 },
    .ui_meta = 0x1fe0000u,
    .ui_bytes = 0x1fe0000u,

    /* ps5-mvfg's frame generation magic at NG's shared page (no ps5-mvfg for 01.003.001 is known) */
    .marks = {
        { "ps5-mvfg (its frame generation)", 0xe6e3000, 0x6132334d46355350ull },
    },
};
