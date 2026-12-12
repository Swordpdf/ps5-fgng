/* motion_flags.h - MOTION's rule flags from the settings, for its block's `flags` (shaders/common/ng_motion.glsl).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Shared by core/motion.c and the host test that runs the MOTION shaders on the PC (tests/host/motion_test.cpp), so
 * that the test sets the very bits the core sets for a setting. Plain C, no state.
 *   same_place  0 = ps5-mvfg's two same-place rules nowhere (NG's beta1), 1 = everywhere (his default), 2 = where the
 *               UI is not known (his nostillmean)
 *   hold_fix    bits: 1 = the hold's half-way test only with both its places 9 px inside the screen, 2 = the hold's
 *               tests on means also need one side 20 % darker (both bsk193's, shaders/motion/hold.glsl), 4 = the hold
 *               without the travel cue, everywhere (ps5-mvfg's holdalways)
 *   pan_fix     NG's fast-pan fixes, its bits 1 to 16 and 64 (32 is FSR3's: core/fsr3.c)
 */
#ifndef NG_MOTION_FLAGS_H
#define NG_MOTION_FLAGS_H

#include <stdint.h>

#define MOTION_FLAG_SAME       32u
#define MOTION_FLAG_PAN_SHIFT  16u
#define MOTION_FLAG_PAN_BITS   31u
#define MOTION_FLAG_SAME_UNKNOWN 0x200000u
#define MOTION_FLAG_HOLD_EDGE  0x400000u
#define MOTION_FLAG_HOLD_DARK  0x800000u
#define MOTION_FLAG_HOLD_ALWAYS 0x1000000u
#define MOTION_FLAG_PASS_RING  0x2000000u /* pan_fix 64 */

static inline uint32_t motion_rule_flags(int32_t same_place, int32_t hold_fix, int32_t pan_fix)
{
    return (same_place == 1 ? MOTION_FLAG_SAME : same_place == 2 ? MOTION_FLAG_SAME_UNKNOWN : 0u) |
           ((hold_fix & 1) ? MOTION_FLAG_HOLD_EDGE : 0u) | ((hold_fix & 2) ? MOTION_FLAG_HOLD_DARK : 0u) |
           ((hold_fix & 4) ? MOTION_FLAG_HOLD_ALWAYS : 0u) | ((pan_fix & 64) ? MOTION_FLAG_PASS_RING : 0u) |
           ((uint32_t)pan_fix & MOTION_FLAG_PAN_BITS) << MOTION_FLAG_PAN_SHIFT;
}

#endif
