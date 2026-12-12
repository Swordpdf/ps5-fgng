// motion/ui.glsl - the resolve's rules for the game's UI, by the game's own mark.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// In its 8-bit display buffer the game leaves an alpha of 0, 85 or 170 on a world pixel (255 on an overexposed
// surface) and 255 on everything it draws as UI: text with its outlines, icons, panels, prompts, markers. Where
// UI is see-through or has a soft edge the alpha lies in between: a = al * 255 + (1 - al) * a_world.
// Found and measured on the console by ps5-mvfg (Sword and contributors); the numbers are theirs.
// Values here are 0..255, as in the buffer. Needs the samplers `older` (A) and `newer` (B).

const float UI_A = 215.0;

vec4 px(sampler2D s, ivec2 q) { return texelFetch(s, clamp(q, ivec2(0), ng.display_size - 1), 0) * 255.0; }
float mx3(vec3 v) { return max(v.r, max(v.g, v.b)); }
vec3 ad3(vec4 a, vec4 b) { return abs(a.rgb - b.rgb); }

// an alpha no world pixel has: exactly (one texel), and with room for a filtered read
bool tch(float a) { return a > 0.5 && abs(a - 85.0) > 0.5 && abs(a - 170.0) > 0.5; }
bool off_level(float a) { return a > 2.0 && abs(a - 85.0) > 2.0 && abs(a - 170.0) > 2.0; }

// one of the four texels under a filtered read at q carries a value the world does not
bool touched_at(sampler2D s, vec2 q)
{
    const ivec2 i = ivec2(floor(q - 0.5));
    bool t = false;
    for (int k = 0; k < 4; k++)
        t = t || tch(px(s, i + ivec2(k & 1, k >> 1)).a);
    return t;
}

// q is UI in `own` and still UI at the same place in `other`, about the same colour (UI fading in or out counts)
bool ui_px(sampler2D own, sampler2D other, ivec2 q)
{
    const vec4 a = px(own, q);
    if (a.a < UI_A)
        return false;
    const vec4 b = px(other, q);
    return b.a >= UI_A && mx3(ad3(a, b)) < 64.0;
}

// any of the four texels a filtered read of `own` at q takes
bool ui_at(sampler2D own, sampler2D other, vec2 q)
{
    const ivec2 i = ivec2(floor(q - 0.5));
    return ui_px(own, other, i) || ui_px(own, other, i + ivec2(1, 0)) || ui_px(own, other, i + ivec2(0, 1)) ||
           ui_px(own, other, i + ivec2(1, 1));
}

// still UI with structure around q: a marked texel near it, the same in both frames, of another colour than q.
// A blown-out sky is marked too and has none. bq: q in B (px(newer, q)), which the caller has read already.
bool ui_edge_px(ivec2 q, vec4 bq)
{
    const ivec2 DIRS[4] = ivec2[4](ivec2(1, 0), ivec2(-1, 0), ivec2(0, 1), ivec2(0, -1));
    const vec3 b0 = bq.rgb;
    bool found = false;
    for (int k = 0; k < 16; k++) { // no return from inside the loop: the console's compiler did not take that form
        const ivec2 at = q + DIRS[k & 3] * (4 + 6 * (k >> 2));
        const vec4 a = px(older, at), b = px(newer, at);
        found = found || (a.a >= UI_A && b.a >= UI_A && mx3(ad3(a, b)) < 24.0 && mx3(abs(b.rgb - b0)) > 40.0);
    }
    return found;
}
