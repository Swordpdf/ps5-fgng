/* place_test.c - host test of the stub placement. SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdio.h>
#include <string.h>

#include "../../loader/place.h"

static int fails;
#define EXPECT(cond) \
    do { \
        if (!(cond)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            fails++; \
        } \
    } while (0)

extern const struct ng_game ng_game_gta6;

int main(void)
{
    /* a small made-up game: padding 0x1000..0x2000, one known piece at 0x1400..0x1500 */
    static const struct ng_game g = { .pad_lo = 0x1000, .pad_hi = 0x2000, .pad_known = { { 0x1400, 0x100 } } };
    static uint8_t pad[0x1000];

    EXPECT(ng_place(&g, pad, 0x3b0) == 0x1000);            /* empty: the first aligned place */
    EXPECT(ng_place(&g, pad, 0x3e1) == 0x1540);            /* would touch the known piece's margin: goes after it */
    EXPECT(ng_place(&g, pad, 0x3e0) == 0x1000);            /* ends exactly at the margin */
    pad[0x10] = 0x90;                                       /* one byte in use at 0x1010 */
    EXPECT(ng_place(&g, pad, 0x100) == 0x1040);            /* 0x1011 + 32 = 0x1031 -> aligned 0x1040 */
    pad[0x150] = 1;
    EXPECT(ng_place(&g, pad, 0x100) == 0x1180);            /* 0x1040..0x1140 + margin hits 0x1150; next 0x1180 */
    EXPECT(ng_place(&g, pad, 0x300) == 0x1540);
    pad[0xfff] = 1;                                         /* the very last byte in use */
    EXPECT(ng_place(&g, pad, 0xa9f) == 0x1540);            /* 0x1540 + 0xa9f + 32 = 0x1fff: just clear of it */
    EXPECT(ng_place(&g, pad, 0xaa0) == 0);
    EXPECT(ng_place(&g, pad, 0) == 0 && ng_place(&g, pad, 0x2000) == 0);
    memset(pad, 0, sizeof pad);
    EXPECT(ng_place(&g, pad, 0x1000) == 0);                /* the known piece is in the way of the whole padding */
    EXPECT(ng_place(&g, pad, 0xac0) == 0x1540);            /* to the end of the padding: no margin needed there */

    /* the real profile, empty padding: the stub lands before every known piece */
    static uint8_t real[0x8f6c000 - 0x8f69300];
    const uint32_t at = ng_place(&ng_game_gta6, real, 944);
    EXPECT(at == 0x8f69300 && at + 944 + NG_PLACE_MARGIN <= 0x8f6a000);

    printf("%s place_test\n", fails ? "FAILED" : "ok");
    return fails != 0;
}
