/* games/gta6/game.c - game profile: Grand Theft Auto VI (PS5).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The addresses are those ps5-mvfg V0.10 uses for the same game version, and the padding pieces of other mods
 * are the ones it lists (VI-Patch). NG checks each place before it writes: the stub bytes, the slot the stub
 * jumps through, the padding and the data must look as expected, or the loader stops and says which did not.
 */
#include "../../common/ng_game.h"

const struct ng_game ng_game_gta6 = {
    .name = "Grand Theft Auto VI",
    .title_id = "PPSA38500",
    .version = "01.002.001",

    .flip_stub = 0x8f69210,
    .flip_slot = 0xa3eb6c0,
    .image_end = 0xe7c8000,

    /* ps5-mvfg's (native/m3b3/menu.inc MENU_PAD_GOT: libScePad's scePadReadState, NID YndgXqQVV7c). The stub that jumps
     * through it is in the dump (the only one); the slot held a library address there. The loader also checks that the
     * slot holds what the system names scePadReadState before it changes it */
    .pad_stub = 0x8f67390,
    .pad_slot = 0xa3ea780,

    .register_stub = 0x8f678e0,
    .register_slot = 0xa3eaa28,
    .display_bytes = 33423360, /* 3840 x 2176 x 4 */

    /* 6236 MiB, lowered by 1 GiB: the places and the value ps5-mvfg uses ("GPU memory -1 GiB"), proven there.
     * NG takes 128 MiB now; a smaller cut is to be tried once the rest runs */
    .upscaler_active = 0x0b3d2138,
    .upscaler_slot = 13,
    /* fallback's 0xa0 / 0xa4: what its apply compares the field of view with (0x62eae60 + 0x65..0xa9, as ps5-mvfg reads it) */
    .upscaler = { { "PSSR", 0x0b3d2b70, 0x0a34c440, 0x062e6c60, 0 }, { "fallback", 0x0b3d2db0, 0x0a34c4e0, 0x062eae60, 0xa0 } },
    .budget_at = { 0x00c7a3e1, 0x00c7a627, 0x0148f3b7, 0x064a230e, 0x067a2cf2, /* ps5-mvfg's, less its 0x400000 base */
                   0x08480de4, 0x084811d7, 0x085443a4, 0x08b032ec, 0x08b03968 },
    .budget_value = 0x185c00000ull,
    .budget_lowered = 0x145c00000ull,

    /* "60 FPS" by Criminal, as ps5-mvfg ships it (its patches/PPSA38500.xml, less its 0x400000 base): the game's
     * two writes of its frame step are taken out, and the step (1/30 s) is made tiny. What then holds the frame
     * rate is the display: the game's own flip rate, or NG's pacing while it shows added frames */
    .unlock = {
        { 0x041ec831, 8, { 0xc5, 0xfa, 0x11, 0x05, 0x67, 0xec, 0x9b, 0x06 }, { 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 } },
        { 0x03f73ef3, 8, { 0xc5, 0xfa, 0x11, 0x05, 0xa5, 0x75, 0xc3, 0x06 }, { 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 } },
        { 0x0abab4a0, 4, { 0x89, 0x88, 0x08, 0x3d }, { 0x3e, 0xc3, 0xae, 0x39 } },
    },
    /* the frame step (1/30 s as shipped) is game data: the game's time step function reads it at each frame
     * (0x113f246, 0x113f4d9, 0x113f7c4, 0x113f80e, and through its address taken at 0x113f41a, read at 0x113f437)
     * and only the two writes above, taken out, change it */
    .unlock_data = 0x0abab4a0,
    /* what those two writes store: 1.0f / N (0x3f73eac..0x3f73eeb and 0x41ec7aa..0x41ec7f2: N = [[[0xe76f510] + 8] +
     * 0x808 + 0x614], each write only when N is not 0, vcvtsi2ss then vdivss of 1.0f at 0x9c7a2dc). N is not in the
     * dump (the data holds 1/30 before the game first writes it; that N is 30 then is not proven) */
    .step_count = { 0x0e76f510, 0x8, 0x808 + 0x614 },

    .pad_lo = 0x8f69300,
    .pad_hi = 0x8f6c000,
    .pad_known = {
        { 0x8f6a220, 76 },  /* VI-Patch: ultrawide */
        { 0x8f6a270, 302 }, /* VI-Patch: field of view */
        { 0x8f6a400, 506 }, /* VI-Patch: weather fix */
        { 0x8f6b880, 79 },  /* VI-Patch: hidden settings */
        { 0x8f6bfa8, 80 },  /* VI-Patch: field of view */
        /* ps5-mvfg's usual places: an NG stub must not sit where its pieces would go on the next start */
        { 0x8f6a000, 0x1000 },
        { 0x8f6b000, 0x800 },
    },

    .shared_at = 0xe7c7000,
    .shared_bytes = 0x1000,
    .other_fg_at = 0xe7c6000,
    .other_fg_bytes = 0x1000,

    /* the UI layer: 3840 x 2160 RGBA8, its compression data right after its 3840 x 2176 x 4 bytes. ps5-mvfg's
     * signature (dcbprobe.inc, uiauto; the search is #153 by Arctco), the same on base PS5 and Pro */
    .ui_mask = { 0, 0xffffff00u, ~0u, ~0u, ~0u, ~0u, ~0u, 0 },
    .ui_value = { 0, 0xc3800000u, 0x021bc3bfu, 0x91b00facu, 0, 0x00700000u, 0x006b0000u, 0 },
    .ui_meta = 0x1fe0000u,
    .ui_bytes = 0x1fe0000u,

    /* ps5-mvfg: its launch hook's block and its module's block, by their magics (native/m2r/reg_shared.h REG_MAGIC
     * "PS5FmReg", native/m3b2/alloc_shared.h A_MAGIC "PS5FM32a"); VI-Patch: its settings tab's context and row table
     * (games/gta6/gametab_vipatch.py VIPATCH_TAB ctx, rowtab), any value. ps5-mvfg first: its magics are exact */
    .marks = {
        { "ps5-mvfg (its launch hook)", 0xe7c6000, 0x6765526d46355350ull },
        { "ps5-mvfg (its frame generation)", 0xe7c7000, 0x6132334d46355350ull },
        { "VI-Patch (its settings tab)", 0xe7c7200, 0 },
        { "VI-Patch (its settings tab)", 0xe7c72c0, 0 },
    },
};
