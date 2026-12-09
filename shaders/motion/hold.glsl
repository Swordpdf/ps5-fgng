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
// rounds; the numbers are theirs, found on the console and offline on capture sets.
// Needs: older / newer, snap, motion_of(), depth_of(), px(), mx3(), ad3().

// the minimap panel's rounded rectangle, grown by `grow` pixels (positions of a 3840 x 2160 picture)
bool on_minimap(vec2 q, float grow, float k)
{
    q /= k;
    return distance(q, clamp(q, vec2(94.0, 1797.0), vec2(638.0, 2075.0))) <= 30.5 + grow;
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

// Is the pixel p held? cA, cB: the warped samples (0..255) at qA, qB; m: the motion used; r: p's texel.
bool held(ivec2 p, ivec2 r, vec2 qA, vec2 qB, vec4 cA, vec4 cB, bool visA, bool visB, vec2 m, float s, vec2 size, float car_depth)
{
    const vec2 c = vec2(p) + 0.5;
    bool hold = false;
    if (dot(m, m) > 4.0 && (visA || visB)) {
        const vec4 pa = px(older, p), pb = px(newer, p);
        const vec4 lone = visA ? cA : cB;
        // both visible: the two samples against each other; one: against this pixel in A and in B, the closer
        const float err = visA && visB ? mx3(ad3(cA, cB)) : min(mx3(ad3(lone, pa)), mx3(ad3(lone, pb)));
        const float still = mx3(ad3(pa, pb)); // how much the pixel itself changed
        const float relax = min(30.0, max(0.0, 0.5 * length(m) - 6.0)); // fast pans: both-visible only
        const float base = min(71.0, max(25.0, 0.75 * still));
        const float tol = visA && visB ? min(71.0, max(25.0, 0.75 * still) + relax) : base;
        // only where the pixel itself stays put: road passing under the car fails the colour test too
        hold = err > tol && err > still && still < 24.0;
#if !NG_HDR // ps5-mvfg: the rounds on means are for 8-bit buffers only (mvfg.comp r18 rounds 2, 4 and 6)
        if (!hold) {
            // over textured road the grain runs under the shadow and the pixel is not still although the shadow is:
            // the same test on means, where the grain averages out
            const vec4 bA = mean4(older, c, size), bB = mean4(newer, c, size);
            const vec4 bqA = mean4(older, qA, size), bqB = mean4(newer, qB, size);
            const vec4 bL = visA ? bqA : bqB;
            const float sb = 63.75 * mx3(ad3(bA, bB));
            const float eb = visA && visB ? mx3(ad3(bqA, bqB)) : min(mx3(ad3(bL, bA)), mx3(ad3(bL, bB)));
            hold = 63.75 * eb > min(71.0, max(16.0, 0.75 * sb)) && sb < 24.0;
        }
#endif
    }
#if !NG_HDR
    if (!hold) {
        // The tests above use the samples of this added frame's time: a pixel could be held in one added frame and
        // warped in the next (flicker). One more that is the same for both: B's own vector here, samples half way.
        // Near the player only (within twice the car's distance: the shadow is on the ground beside it).
        const vec2 m5 = motion_of(ng.cur, r) * s;
        if (depth_of(ng.cur, r) >= 0.5 * car_depth && dot(m5, m5) > 4.0 && dot(m5, m5) < 1e6) {
            const vec4 bA = mean4(older, c, size), bB = mean4(newer, c, size);
            const vec4 bqA = mean4(older, c + 0.5 * m5, size), bqB = mean4(newer, c - 0.5 * m5, size);
            const float s6 = 63.75 * mx3(ad3(bA, bB));
            const float e6 = 63.75 * max(mx3(ad3(bqA, bqB)), min(mx3(ad3(bqA, bA)), mx3(ad3(bqB, bB))));
            hold = e6 > min(71.0, max(16.0, 0.75 * s6)) && s6 < 24.0;
        }
    }
#endif
    return hold;
}
