// motion/hold.glsl - the resolve's checks of the warped samples against the pixel itself: "is this motion this
// pixel's?"
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The case: the chase camera's car and its shadow stay put on the screen while the road runs under them. The
// shadow is not in the motion buffer, so its pixels carry the road's motion, and the warp draws bright road
// where the shadow is. A pixel that is still at its own place in both game frames while its warped samples are
// unlike each other (both visible) or unlike the place (one visible) is held: taken from the two game frames
// where the player's car puts it, crossfaded.
// ps5-mvfg's r17 (after the temporal motion validation of HSgod/ps5-fpsunlocker-gta6, GPL-3.0) and r18 with its
// rounds; the numbers are theirs, found on the console and offline on capture sets. r18 and its rounds (one sample
// against the place, the tests on means) only while his travel cue has the player travelling over the ground
// (ng_hud.glsl drive_hold, his TEST 5V): without it only r17 runs, and the resolve shows a pixel it rejects from the
// nearer game frame, not held.
// Needs: older / newer, snap, motion_of(), depth_of(), mx3(), ad3().
#include "ng_hud.glsl"

// the minimap panel's rounded rectangle, grown by `grow` pixels (positions of a 3840 x 2160 picture). large: the
// Large panel's rectangle in place of the Default one's (NG's own: ng_hud.glsl hud_map_side, hud_large)
bool on_minimap(vec2 q, float grow, float k, bool large)
{
    q /= k;
    const vec2 lo = vec2(hud_map_side(0u, large), hud_map_side(1u, large));
    const vec2 hi = vec2(hud_map_side(2u, large), hud_map_side(3u, large));
    return distance(q, clamp(q, lo, hi)) <= 30.5 + grow;
}

// the player's car: the nearest of five points across the screen at 62 % of its height. Its texel in the newer
// frame's snapshot.
ivec2 car_texel(out float depth)
{
    const int y = int(float(ng.render_size.y) * 0.62);
    ivec2 at = ivec2(int(float(ng.render_size.x) * 0.44), y);
    depth = -1.0;
    for (int j = 0; j < 5; j++) {
        const ivec2 q = ivec2(int(float(ng.render_size.x) * (0.44 + 0.03 * float(j))), y);
        const float d = depth_of(ng.cur, q);
        if (d > depth) {
            depth = d;
            at = q;
        }
    }
    return at;
}

// the mean of 16 texels around q (four filtered reads 8 px out), times 4, 0..1 each
vec4 mean4(sampler2D s, vec2 q, vec2 size)
{
    vec4 sum = vec4(0.0);
    for (int k = 0; k < 4; k++)
        sum += textureLod(s, (q + vec2((k & 1) != 0 ? 8.0 : -8.0, (k & 2) != 0 ? 8.0 : -8.0)) / size, 0.0);
    return sum;
}

// The setting hold_fix, 2 (bsk193's box fix, his bottom-boxes branch, not on ps5-mvfg's main; the vault's
// findings/2026-12-06-box-around-car-view-dependent-shading.md): the same point of the road is a few percent brighter
// seen far off (A's sample, up the road) than near (B's), 15 to 35 of 255 at speed, over the tolerance of the tests on
// means; they read it as a shadow and held the road inside a box around the car. A shadow darkens by far more: a hold
// by the means also needs one side at least 20 % darker than the other (a factor, not only an amount). His code is
// not in reach here: this is the rule as the finding states it, on the luma of the means each test compares.
bool darker(vec4 a, vec4 b)
{
    const vec3 Y = vec3(0.299, 0.587, 0.114);
    const float la = dot(a.rgb, Y), lb = dot(b.rgb, Y);
    return min(la, lb) <= 0.8 * max(la, lb);
}

// Is the pixel p held (or, without travel, rejected by r17)? cA, cB: the warped samples (0..255) at qA, qB; pa, pb: p
// itself in A and in B (px(), read by the caller); m: the motion used; r: p's texel; travel: r18 and its rounds run
// (ng_hud.glsl drive_hold); car_depth: the player's car's depth (car_texel), read only with travel.
bool held(ivec2 p, ivec2 r, vec2 qA, vec2 qB, vec4 cA, vec4 cB, vec4 pa, vec4 pb, bool visA, bool visB, vec2 m, float s,
          vec2 size, bool travel, float car_depth)
{
    const vec2 c = vec2(p) + 0.5;
    bool hold = false;
#if !NG_HDR
    // the means at this place in A and in B: the same for rounds 2 and 6 (and for every added frame), so read once
    // here, at the first round that needs them (where both rounds run: 24 filtered reads, not 32)
    vec4 bA = vec4(0.0), bB = vec4(0.0);
    bool means = false;
#endif
    if (dot(m, m) > 4.0 && ((visA && visB) || (travel && (visA || visB)))) {
        const vec4 lone = visA ? cA : cB;
        // both visible: the two samples against each other; one: against this pixel in A and in B, the closer
        const float err = visA && visB ? mx3(ad3(cA, cB)) : min(mx3(ad3(lone, pa)), mx3(ad3(lone, pb)));
        const float still = mx3(ad3(pa, pb)); // how much the pixel itself changed
        const float relax = min(30.0, max(0.0, 0.5 * length(m) - 6.0)); // fast pans: both-visible only
        const float base = min(71.0, max(25.0, 0.75 * still));
        const float tol = visA && visB ? min(71.0, max(25.0, 0.75 * still) + relax) : base;
        // only where the pixel itself stays put: road passing under the car fails the colour test too.
        // hold_fix 8 (NG's own; the console, 2026-12-12, debug view 19): in the exit band at speed only A's sample is
        // there, and where it lands in the car's shadow it is far darker than this place in both game frames. Over
        // road with texture the place changes by more than 24 between A and B (the grain and its marks run under the
        // shadow), the means below change with it, and single pixels and clumps of the shadow's copy stayed: dark
        // specks on the road behind the car above 160 km/h. With one sample only, a place that changed by half of
        // what the sample is off at most still counts as staying put
        const bool put = still < 24.0 || ((ng.flags & FLAG_HOLD_LONE) != 0u && !(visA && visB) && err > 2.0 * still);
        hold = err > tol && err > still && put;
#if !NG_HDR // ps5-mvfg: the rounds on means are for 8-bit buffers only (mvfg.comp r18 rounds 2, 4 and 6)
        if (!hold && travel) {
            // over textured road the grain runs under the shadow and the pixel is not still although the shadow is:
            // the same test on means, where the grain averages out. It holds only where the place's means are still
            // (sb < 24): the samples' means are read only there, and only the visible samples' (the one compared)
            bA = mean4(older, c, size), bB = mean4(newer, c, size);
            means = true;
            const float sb = 63.75 * mx3(ad3(bA, bB));
            if (sb < 24.0) {
                const vec4 bqA = visA ? mean4(older, qA, size) : vec4(0.0), bqB = visB ? mean4(newer, qB, size) : vec4(0.0);
                const vec4 bL = visA ? bqA : bqB;
                const float eb = visA && visB ? mx3(ad3(bqA, bqB)) : min(mx3(ad3(bL, bA)), mx3(ad3(bL, bB)));
                hold = 63.75 * eb > min(71.0, max(16.0, 0.75 * sb));
                // hold_fix 2: the same pairs, by a factor
                if (hold && (ng.flags & FLAG_HOLD_DARK) != 0u)
                    hold = visA && visB ? darker(bqA, bqB) : darker(bL, bA) && darker(bL, bB);
            }
        }
#endif
    }
#if !NG_HDR
    if (!hold && travel) {
        // The tests above use the samples of this added frame's time: a pixel could be held in one added frame and
        // warped in the next (flicker). One more that is the same for both: B's own vector here, samples half way.
        // Near the player only (within twice the car's distance: the shadow is on the ground beside it).
        const vec2 m5 = motion_of(ng.cur, r) * s;
        const vec2 hA = c + 0.5 * m5, hB = c - 0.5 * m5;
        // hold_fix 1 (bsk193's edge reads, his bottom-boxes branch, not on ps5-mvfg's main; the vault's
        // findings/2026-12-06-bottom-band-edge-reads.md): both places at least 9 px inside the screen. In the exit band
        // at speed hB lies below the screen, its reads clamp to the edge rows, and that "mismatch" held a band of road
        // above the screen's lower edge, its texture from the edge rows: a seam across the band and long dark streaks.
        // His code is not in reach here: rebuilt from the finding's text (whether his bound is 9 inclusive is not
        // known), measured offline by him only; off by default until a console A/B
        const bool inside = (ng.flags & FLAG_HOLD_EDGE) == 0u ||
                            (all(greaterThanEqual(min(hA, hB), vec2(9.0))) && all(lessThanEqual(max(hA, hB), size - 9.0)));
        if (depth_of(ng.cur, r) >= 0.5 * car_depth && dot(m5, m5) > 4.0 && dot(m5, m5) < 1e6 && inside) {
            if (!means)
                bA = mean4(older, c, size), bB = mean4(newer, c, size);
            const float s6 = 63.75 * mx3(ad3(bA, bB));
            if (s6 < 24.0) { // as above: the half-way means are read only where the place's are still
                const vec4 bqA = mean4(older, hA, size), bqB = mean4(newer, hB, size);
                const float e6 = 63.75 * max(mx3(ad3(bqA, bqB)), min(mx3(ad3(bqA, bA)), mx3(ad3(bqB, bB))));
                hold = e6 > min(71.0, max(16.0, 0.75 * s6));
                if (hold && (ng.flags & FLAG_HOLD_DARK) != 0u) // hold_fix 2, as above
                    hold = darker(bqA, bqB) || (darker(bqA, bA) && darker(bqB, bB));
            }
        }
    }
#endif
    return hold;
}
