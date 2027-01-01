/* spare_test.c - host test of common/ng_spare.h: the chain over NG's blocks in the game's spare data.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Built once as it is (it must compile and run), then once for each BREAK = 1, 2, ...: common/ng_spare.h included
 * again with one block moved onto a neighbour. Each of those must fail to compile, by a static assert (the Makefile
 * checks it), so a link taken out of the chain fails this test. The Makefile also refuses a NG_..._OFFSET of common/
 * that the chain does not hold: a new block cannot be left out of it.
 */
#include <stdio.h>

#include "../../common/ng_spare.h"

#ifdef BREAK
#if BREAK == 1 /* 1.0.0-beta7-test1: the pacer's block at the live render's place */
#undef NG_PACE_OFFSET
#define NG_PACE_OFFSET NG_LIVE_OFFSET
#elif BREAK == 2 /* the pacer's block where it would end inside struct ng_ui */
#undef NG_PACE_OFFSET
#define NG_PACE_OFFSET (NG_UI_OFFSET - 32)
#elif BREAK == 3 /* the controller's block inside the hitch ring */
#undef NG_PAD_OFFSET
#define NG_PAD_OFFSET (NG_HITCH_OFFSET - 8u)
#elif BREAK == 4 /* the launch block inside the settings page's */
#undef NG_LAUNCH_OFFSET
#define NG_LAUNCH_OFFSET (NG_WEBQR_OFFSET + 8u)
#elif BREAK == 5 /* the effect's block past the end of the spare data */
#undef NG_FX_OFFSET
#define NG_FX_OFFSET (NG_SPARE_END - 8u)
#elif BREAK == 6 /* the upscaler's block inside the game patches' words */
#undef NG_APPLY_OFFSET
#define NG_APPLY_OFFSET (NG_SPARE_PATCH_LO - 8u)
#elif BREAK == 7 /* 1.0.1: the hitch ring's last 8 bytes where VI.QSSR b12's state starts */
#undef NG_HITCH_OFFSET
#define NG_HITCH_OFFSET 0xa00u
#elif BREAK == 8 /* 1.0.1: the upscaler's block a little earlier would be inside VI.QSSR's words */
#undef NG_APPLY_OFFSET
#define NG_APPLY_OFFSET (NG_SPARE_GAP_HI - 8u)
#elif BREAK == 9 /* the UI layer's block where it would end inside the words of VI.QSSR for FGNG */
#undef NG_UI_OFFSET
#define NG_UI_OFFSET (NG_SPARE_LOW_END - 8)
#else
#error "no such BREAK"
#endif
#include "../../common/ng_spare.h"
#endif

int main(void)
{
    /* what other payloads keep in the same page, from struct ng_shared (their sources, 2027-01-01): VI.QSSR b12's state
     * 0xE6E3BF0 .. 0xE6E3E00 and 0xE7C7BF0 .. 0xE7C7E00 (src/game/<version>/data_qssr.h), VI.QSSR for FGNG's
     * 0xE6E2D00 .. 0xE6E2F00 and 0xE7C6D00 .. 0xE7C6F00 and 24 bytes at 0x10 after it, and the place that one reads
     * NG's launch block at. No block of NG's may reach into them */
    static const struct { int lo, hi; } theirs[] = { { 0xbf0, 0xe00 }, { -0x300, -0x100 }, { -0xf0, -0xd8 } };
    static const struct { const char *name; int at; unsigned bytes; } ours[] = {
        { "ng_shared", 0, sizeof(struct ng_shared) }, { "ng_webqr", NG_WEBQR_OFFSET, sizeof(struct ng_webqr) },
        { "ng_launch", NG_LAUNCH_OFFSET, sizeof(struct ng_launch) }, { "ng_pad", NG_PAD_OFFSET, sizeof(struct ng_pad) },
        { "ng_hitch", NG_HITCH_OFFSET, sizeof(struct ng_hitch) }, { "ng_apply", NG_APPLY_OFFSET, sizeof(struct ng_apply) },
        { "ng_fx_block", NG_FX_OFFSET, sizeof(struct ng_fx_block) }, { "ng_text", NG_TEXT_OFFSET, sizeof(struct ng_text) },
        { "ng_live", NG_LIVE_OFFSET, sizeof(struct ng_live) }, { "ng_pace", NG_PACE_OFFSET, sizeof(struct ng_pace) },
        { "ng_ui", NG_UI_OFFSET, sizeof(struct ng_ui) },
    };
    int bad = NG_LAUNCH_OFFSET != 0x800;
    for (unsigned i = 0; i < sizeof ours / sizeof ours[0]; i++)
        for (unsigned k = 0; k < sizeof theirs / sizeof theirs[0]; k++)
            if (ours[i].at < theirs[k].hi && ours[i].at + (int)ours[i].bytes > theirs[k].lo)
                bad++, printf("FAIL spare_test: struct %s reaches into another payload's words\n", ours[i].name);
    if (bad)
        return 1;
    printf("ok spare_test: %u blocks clear of VI.QSSR's words and of VI.QSSR for FGNG's, the launch block at %#x\n",
           (unsigned)(sizeof ours / sizeof ours[0]), NG_LAUNCH_OFFSET);
    return 0;
}
