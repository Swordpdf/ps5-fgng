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
// With 10-bit display buffers (NG_HDR=1) every round runs as with 8-bit ones, with the same numbers on the PQ codes
// as they are ("The numbers with 10-bit buffers" below).
// And NG's own, the setting hold_fix 16: the contact shadow under the car, where the tests on means go by a share of
// the light ("The setting hold_fix, 16" below).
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

// The numbers with 10-bit buffers. A 10-bit pixel is a PQ code (ST 2084), here 0..255; the numbers of the tests below
// are ps5-mvfg's, found on 8-bit sRGB pictures. His 10-bit resolve runs the first test with the same numbers on the PQ
// codes as they are, and so does every round here.
// What a number means there: the game shows its picture with the UI's paper white at code 166 (hdr.glsl HDR_WHITE: 394
// nits), so a pixel of sRGB code v has the light 394 nits * srgb_to_linear(v / 255) and the PQ code c(v) of that light.
// One step of v is 0.99 steps of c at v = 30, 0.60 at 78, 0.35 at 166 and 0.24 at 255. A difference of 24 codes is
// the same contrast in both in the shadow and that of about 60 sRGB codes on a lit road (the owner's captures of
// 2026-12-13: codes 135 to 150): there a sample must be 2.5 times as far off as in an 8-bit picture to count as
// unlike, and a place may change 2.5 times as much and count as still. The shadow on that road (codes 50 to 60) is 85
// codes off, over every number here.
// No one factor on the numbers fits the road and the shadow, and the tests take the difference between the two. Tried
// in its place, 2026-12-13: the colours taken back to v (v = 31.08 * 2^(c / 50.81) - 44.23, within 0.5 from code 36 to
// 178), so that the numbers mean the same contrast in both. On the host scene with the captures' road contrast
// (tests/host/motion_test.cpp "coarse10"; the road's texture is 2.8 times as strong in v as in c) that left 6175 specks
// with hold_fix 8 and held 56 % of the plain road, as the 8-bit resolve does on that road in 8-bit frames; on the PQ
// codes 366 specks and 18 %. Not taken.
// (Until 2026-12-13 NG's 10-bit resolve ran the first test alone, as ps5-mvfg's does. On the console, HDR output at 170
// km/h, dev issue #7's specks were there with hold_fix 0 and with 8; on that host scene 8412 and 3011 specks.)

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

// The setting hold_fix, 16 (NG's own; ps5-mvfg has no rule for it. Dev issue #7, the owner's captures of 2026-12-13 at
// 170 km/h, 8-bit and 10-bit output): the contact shadow. Under the car's lower edge the road is darker again than at
// the far end of the car's shadow, and that darkening stays with the car on the screen as the shadow does. In an 8-bit
// capture the road is at 13 to 16 of 255 for some 40 rows of 1080 under the bumper and rises to 30 at the shadow's end,
// 100 rows below it: 10 apart one step of the road's motion on, under every number of the tests below (25 a pixel, 16
// on means), which are amounts found on a lit road beside its shadow. So there the warp stood. In the strip the road
// crosses in the added frame's time only B's sample is there (A's is the car), and it is the lighter road from further
// down: the contact shadow was gone, except where a round held a patch of it (dark blocks and specks in a lighter strip
// under the bumper). Below the strip A's sample comes out of the contact shadow and drew it once more: a dark copy of
// the car's lower outline, fins and all.
// In the dark a contrast is a share of the light, not an amount. One mean is the darker of two where the other is under
// DIM_LEVEL and it is darker by more than DIM_UNLIKE of that one, and the place is still where its means in A and in B
// are within half of that. Under a level of DIM_FLOOR / DIM_UNLIKE the share is taken of that level (DIM_FLOOR apart:
// the frame's own steps and its grain). DIM_LEVEL is where the share is the 16 of the tests on means: above it those are
// the tighter ones.
// With 10-bit buffers a level is its PQ code taken back to sRGB's code (the fit of "The numbers with 10-bit buffers"
// above), so that a share of it is a share of the same light in both. (In the dark one step of the PQ code is about one
// of sRGB's: the amounts hold as little there, 12 apart in that capture's levels.)
// The rule is the contact shadow's alone, by two things it has and a dim road with texture has not (a road at 15 % of
// the light, no car: without them the rule held 7.8 % of the coarse road of tests/host/chase_scene.hpp near the
// player). The side nearer the car is the darker one: A's sample against B's, a lone A sample against the place, the
// place against a lone B sample. And the car is there: at the place of A's sample, or DIM_REACH further up the road's
// motion (under_car). DIM_REACH is how far below the car that capture's darkening goes, in pixels of a 3840 x 2160
// picture. So the rule runs in a band of that height under the car and its strip, with the car ahead of the road's
// motion (driving forwards). With both, that road without a car: no pixel more held. A dim road with texture can still
// be held inside the band (that road under the car: 11 % of the band against 4 %, no further from the true frame).
// What it reads more: B's depth at this texel for every pixel that reaches the hold, and for a pixel that passes the
// tests on the means two snapshot texels (under_car); no filtered read.
const float DIM_LEVEL = 64.0, DIM_UNLIKE = 0.25, DIM_FLOOR = 4.0, DIM_REACH = 200.0;

// two means of mean4 (the sums of its four reads): x = how much darker a is than b as a share of b (under 0: lighter),
// y = b's level in sRGB's codes, 0..255
vec2 dim_gap(vec4 a, vec4 b)
{
    const vec3 Y = vec3(0.299, 0.587, 0.114);
    float la = 63.75 * dot(a.rgb, Y), lb = 63.75 * dot(b.rgb, Y);
#if NG_HDR
    la = max(31.08 * exp2(la / 50.81) - 44.23, 0.0), lb = max(31.08 * exp2(lb / 50.81) - 44.23, 0.0);
#endif
    return vec2((lb - la) / max(lb, DIM_FLOOR / DIM_UNLIKE), lb);
}
bool dim_darker(vec4 a, vec4 b)
{
    const vec2 g = dim_gap(a, b);
    return g.x > DIM_UNLIKE && g.y < DIM_LEVEL;
}
// (either may be the lighter one: the share is of that one)
bool dim_still(vec4 a, vec4 b) { return max(dim_gap(a, b).x, dim_gap(b, a).x) <= 0.5 * DIM_UNLIKE; }

// the player's car at the shown place q, seen from the road at r, whose motion is m (shown pixels): a texel of B's
// snapshot that moves under a quarter as fast as that road. Road further up moves slower too, by the square of its
// distance: that slow it is twice as far as r. So the texel also has to be at most 1.5 times as far as r, and as near
// as the car (the hold's own limit). With no car on the screen no texel is all three
bool car_at(vec2 q, vec2 m, ivec2 r, float s, float car_depth)
{
    const ivec2 x = ivec2(q / s);
    const vec2 mq = motion_of(ng.cur, x) * s;
    const float d = depth_of(ng.cur, x);
    return 16.0 * dot(mq, mq) < dot(m, m) && d >= 0.5 * car_depth && 1.5 * d >= depth_of(ng.cur, r);
}
// q, the place of a round's A sample, is on the car or at most DIM_REACH below it along the road's motion m
bool under_car(vec2 q, vec2 m, ivec2 r, float s, vec2 size, float car_depth)
{
    return car_at(q, m, r, s, car_depth) || car_at(q + normalize(m) * (DIM_REACH * size.y / 2160.0), m, r, s, car_depth);
}

// Is the pixel p held (or, without travel, rejected by r17)? cA, cB: the warped samples (0..255) at qA, qB; pa, pb: p
// itself in A and in B (px(), read by the caller); m: the motion used; r: p's texel; travel: r18 and its rounds run
// (ng_hud.glsl drive_hold); car_depth: the player's car's depth (car_texel), read only with travel.
// The reads a pixel can take, the same with 8-bit and with 10-bit buffers (the 10-bit images have the display's own
// format, so a filtered read is the hardware's in both): 24 filtered reads for the means (8 at the place, 8 at the two
// samples, 8 half way), where the place's means are still and the round before did not hold.
bool held(ivec2 p, ivec2 r, vec2 qA, vec2 qB, vec4 cA, vec4 cB, vec4 pa, vec4 pb, bool visA, bool visB, vec2 m, float s,
          vec2 size, bool travel, float car_depth)
{
    const vec2 c = vec2(p) + 0.5;
    bool hold = false;
    // the means at this place in A and in B: the same for rounds 2 and 6 (and for every added frame), so read once
    // here, at the first round that needs them (where both rounds run: 24 filtered reads, not 32)
    vec4 bA = vec4(0.0), bB = vec4(0.0);
    bool means = false;
    // hold_fix 16 (the contact shadow, above): near the player only, as the half-way round below
    const bool contact = (ng.flags & FLAG_HOLD_DIM) != 0u && travel && depth_of(ng.cur, r) >= 0.5 * car_depth;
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
        // (ps5-mvfg runs the rounds on means, mvfg.comp r18 rounds 2, 4 and 6, with 8-bit buffers only: his 10-bit
        // images are RGBA8 views he unpacks himself, and a filtered read of one is four unpacked texels, too much
        // code for his pass. NG's 10-bit images have the display's format: the same hardware read)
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
                // hold_fix 16: the same pairs in the dark, by a share of the light, the side nearer the car the darker
                // one. After hold_fix 2, which it is not put to: its share is the larger one in sRGB's codes, and on PQ
                // codes hold_fix 2's factor would undo it (in the dark a quarter of the light is a tenth of the code)
                if (!hold && contact && dim_still(bA, bB) &&
                    (visA && visB ? dim_darker(bqA, bqB) : visA ? dim_darker(bL, bA) && dim_darker(bL, bB)
                                                                : dim_darker(bA, bL) && dim_darker(bB, bL)))
                    hold = under_car(qA, m, r, s, size, car_depth);
            }
        }
    }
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
                // hold_fix 16, as above: A's half-way place is the one nearer the car
                if (!hold && contact && dim_still(bA, bB) &&
                    (dim_darker(bqA, bqB) || (dim_darker(bqA, bA) && dim_darker(bB, bqB))))
                    hold = under_car(hA, m5, r, s, size, car_depth);
            }
        }
    }
    return hold;
}
