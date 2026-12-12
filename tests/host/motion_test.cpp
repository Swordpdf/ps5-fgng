/* motion_test.cpp - MOTION's shaders run on the PC, on made-up game frames, pass by pass as core/motion.c puts them.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Each pass is its .comp file as written, turned into C++ by tools/glsl2cpp.py (tests/host/glsl.hpp has the GLSL
 * it needs): snap for each game frame, then for the added frame prep (the clear with the dilation, as a game frame's
 * first added frame has it), keys, write, the pyramid down and up, holes and the resolve, with the blocks and flags
 * core/motion.c gives them (core/motion_flags.h for the rule settings); and the HUD check's half 0 (uihud.comp) for
 * the travel cue the resolve reads. The resolve is built with NG_DEBUG_BUILD, so a run with debug view 13 shows which
 * rule drew each pixel: the tests read that picture (white = held by hold.glsl, yellow = the still overlay rule)
 * besides the real one.
 * The scenes are at 960 x 540 shown from a 480 x 270 render (s = 2), a quarter of 4K, at driving speed (120 shown
 * pixels a game frame here: 480 at 4K); one added frame at t = 1/2 (30 to 60). The HUD's places scale with the
 * size as the resolve scales them. The Guard (guard.comp) is not run: the scenes have no "player" it would take.
 * What a test proves: the shaders' own logic on these frames. Not the console's compiler, precision or timing.
 * Usage: motion_test [rule]  (no argument: every test)
 */
#include <cstdio>
#include <cstring>
#include <vector>

#include "glsl.hpp"
#include "../../common/ng_switch.h"
#include "../../core/motion_flags.h"

using namespace glsl;

#define PASS(name) namespace glsl { namespace name { void run(Env &env, int w, int h); } }
PASS(pass_snap)
PASS(pass_prep)
PASS(pass_keys)
PASS(pass_write)
PASS(pass_down)
PASS(pass_up)
PASS(pass_holes)
PASS(pass_resolve)
PASS(pass_hud0)

static int fails;
#define EXPECT(cond, ...) \
    do { \
        if (!(cond)) { \
            printf("FAIL motion_test:%d: %s: ", __LINE__, #cond); \
            printf(__VA_ARGS__); \
            printf("\n"); \
            fails++; \
        } \
    } while (0)

/* shaders/common/ng_motion.glsl's block and flags; ng_ui.glsl's block (the same members, so the same C++ layout as
 * the generated passes: glsl2cpp's run() checks the size) */
struct NgMotion {
    ivec2 render_size, display_size;
    float t;
    uint cur, prev, flags;
    ivec2 fine_size;
    uint fine, reach;
    ivec2 coarse_size;
    uint coarse, pad1;
};
struct NgUi {
    uint flags, frame, maskB, maskA, list, ntimes;
    float t0, t1;
    ivec2 render_size;
    float to_render;
    uint snapB;
    ivec2 display_size;
    uint sampB, result;
};
enum : uint { FLAG_PREV = 1u, FLAG_LEVEL0 = 4u, FLAG_VIEW = 16u };
/* ng_hud.glsl's UI flags: the masks of A and B there, the exact masks in use, the HUD rules, hud 0 with no UI layer in
 * use, hud_fix 8 (ps5-mvfg's nearhudskip) */
enum : uint { UI_MASKS = 1u, UI_EXACT = 2u, UI_HUD = 16u, UI_MARKS_ONLY = 128u, UI_NEARHUD_SKIP = 1024u };
static const uint UI_WORDS = 6u * 120u * 2160u + 3u * 4096u + 2u * 8160u + 3u * 8160u * 8u, ST_WORDS = 32u + 256u;
static const uint ST_DRIVE = 18u; /* ng_ui.glsl: the travel cue's state word (ng_hud.glsl drive_next) */

static const int W = 960, H = 540, RW = 480, RH = 270, S = 2, LEVELS = 10;

/* a game frame: its shown picture (rgba8 values / 255), its motion (render texels, to the frame before) and depth */
struct Frame {
    std::vector<vec4> rgba = std::vector<vec4>(W * H);
    std::vector<vec4> motion = std::vector<vec4>(RW * RH);
    std::vector<vec4> depth = std::vector<vec4>(RW * RH);
};

static float q8(float v) { return (float)(int)(clamp(v, 0.0f, 255.0f) + 0.5f) / 255.0f; } /* a byte of the frame */

/* the settings a run takes (their defaults unless a test says otherwise) and what it gives */
struct Run {
    int32_t same_place = NG_DEF_same_place, hold_fix = NG_DEF_hold_fix, pan_fix = NG_DEF_pan_fix;
    uint ui_flags = UI_HUD | UI_MARKS_ONLY; /* hud 0, no UI layer: the rules by the game's mark */
    uint view = 0;                          /* debug view (13: the rule per pixel) */
    uint drive = 0;                         /* the travel cue's word (ST_DRIVE) as the HUD check left it; 0: none for
                                             * this frame (the hold runs, as before the cue) */
    std::vector<uint8_t> out = std::vector<uint8_t>(W * H * 4);
};

/* sums over what the passes wrote in every run of this test (the field after the holes pass, the resolve's picture):
 * a change that must keep the picture bit for bit keeps both (printed at the end) */
static uint64_t sum_field = 1469598103934665603ull, sum_picture = 1469598103934665603ull;
static int sum_runs;
static void sum_add(uint64_t *sum, const void *p, size_t n)
{
    for (size_t i = 0; i < n; i++)
        *sum = (*sum ^ ((const uint8_t *)p)[i]) * 1099511628211ull;
}

/* core/motion.c motion_ready + motion_emit for one added frame at t = 1/2 from A (older) and B (newer) */
static void generate(const Frame &A, const Frame &B, Run &run)
{
    const uint texels = RW * RH, slotA = 0, slotB = texels * 2u;
    int lw[LEVELS], lh[LEVELS];
    uint at[LEVELS], cells = 0;
    for (int i = 0, w = RW, h = RH; i < LEVELS; i++, w = (w + 1) / 2, h = (h + 1) / 2)
        lw[i] = w, lh[i] = h, at[i] = cells * 2u, cells += (uint)(w * h);
    std::vector<uint32_t> snap(texels * 2u * 3u), dil(texels * 2u), keys(texels), field(cells * 2u), uibuf(UI_WORDS),
        uist(ST_WORDS);
    Env env = {};
    env.NgSnap = snap.data(), env.NgDil = dil.data(), env.NgKeys = keys.data(), env.NgField = field.data();
    env.NgUiBuf = uibuf.data(), env.NgUiState = uist.data();
    uist[ST_DRIVE] = run.drive;
    NgMotion blk = {};
    blk.render_size = ivec2(RW, RH), blk.display_size = ivec2(W, H);
    env.NgMotion = &blk, env.NgMotion_size = sizeof blk;
    /* the snapshots: A's into slot 0, B's into slot 1 (motion.c: snap_stage's block.cur) */
    for (int k = 0; k < 2; k++) {
        const Frame &f = k ? B : A;
        blk.cur = k ? slotB : slotA;
        env.motion = sampler2D{ f.motion.data(), RW, RH };
        env.depth = sampler2D{ f.depth.data(), RW, RH };
        pass_snap::run(env, RW, RH);
    }
    blk.t = 0.5f, blk.cur = slotB, blk.prev = slotA;
    const uint flags = FLAG_PREV | motion_rule_flags(run.same_place, run.hold_fix, run.pan_fix) |
                       (run.view ? FLAG_VIEW | run.view << 8 : 0u);
    auto pair = [&](int i) {
        blk.flags = flags | (i == 0 ? FLAG_LEVEL0 : 0u);
        blk.fine_size = ivec2(lw[i], lh[i]), blk.fine = at[i], blk.reach = at[6]; /* motion.c's REACH_LEVEL */
        blk.coarse_size = ivec2(lw[i + 1], lh[i + 1]), blk.coarse = at[i + 1];
    };
    pair(0);
    pass_prep::run(env, RW, RH);
    pass_keys::run(env, RW, RH);
    pass_write::run(env, RW, RH);
    for (int i = 0; i < LEVELS - 1; i++)
        pair(i), pass_down::run(env, lw[i + 1], lh[i + 1]);
    for (int i = LEVELS - 2; i >= 0; i--)
        pair(i), pass_up::run(env, lw[i], lh[i]);
    pair(0);
    pass_holes::run(env, RW, RH);
    NgUi ui = {};
    ui.flags = run.ui_flags, ui.frame = 2, ui.ntimes = 1, ui.t0 = 0.5f, ui.t1 = 0.5f;
    ui.render_size = ivec2(RW, RH), ui.display_size = ivec2(W, H), ui.to_render = (float)RW / 3840.0f;
    env.NgUi = &ui, env.NgUi_size = sizeof ui;
    env.older = sampler2D{ A.rgba.data(), W, H };
    env.newer = sampler2D{ B.rgba.data(), W, H };
    env.dst = image2D{ run.out.data(), W, H };
    pass_resolve::run(env, W, H);
    sum_add(&sum_field, field.data(), field.size() * 4);
    sum_add(&sum_picture, run.out.data(), run.out.size());
    sum_runs++;
}

/* debug view 13 at p: the rule that drew the pixel, by its colour over the dimmed picture (resolve.comp's end) */
enum { R_WARP, R_BAND, R_HELD, R_STILL, R_OTHER };
static int rule_at(const Run &r, int x, int y)
{
    const uint8_t *o = &r.out[4 * (y * W + x)];
    const int R = o[0], G = o[1], B = o[2];
    if (B >= 176 && R >= 176 && G >= 176)
        return R_HELD; /* white: rule 10, held by hold.glsl */
    if (R >= 176 && G >= 176 && B < 80)
        return R_STILL; /* yellow: rule 2, the still overlay */
    if (R >= 176 && G >= 88 && G < 168 && B < 80)
        return R_BAND; /* orange: the exit band, warped */
    if (R < 80 && G < 80 && B < 80)
        return R_WARP; /* the dimmed picture alone: warped */
    return R_OTHER;
}

static int count_rule(const Run &r, int x0, int y0, int x1, int y1, int rule, int *all)
{
    int n = 0, a = 0;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++, a++)
            n += rule_at(r, x, y) == rule;
    if (all)
        *all = a;
    return n;
}

/* a smooth noise of the world (value noise on a 16-unit grid), 0..1 */
static float hash(int x, int y)
{
    uint h = (uint)x * 374761393u + (uint)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float)((h ^ (h >> 16)) & 0xffffu) / 65535.0f;
}
static float noise(float x, float y)
{
    const int ix = (int)floor(x / 16.0f), iy = (int)floor(y / 16.0f);
    const float fx = x / 16.0f - (float)ix, fy = y / 16.0f - (float)iy;
    const float a = hash(ix, iy), b = hash(ix + 1, iy), c = hash(ix, iy + 1), d = hash(ix + 1, iy + 1);
    const float sx = fx * fx * (3 - 2 * fx), sy = fy * fy * (3 - 2 * fy);
    return mix(mix(a, b, sx), mix(c, d, sx), sy);
}

static void set_px(Frame &f, int x, int y, float r, float g, float b)
{
    f.rgba[y * W + x] = vec4(q8(r), q8(g), q8(b), 0.0f); /* alpha 0: a world pixel by the game's mark */
}
/* the render texels: one motion (render texels, to the frame before) and metres for the whole frame */
static void set_field(Frame &f, vec2 m, float metres)
{
    for (int i = 0; i < RW * RH; i++)
        f.motion[i] = vec4(m.x, m.y, 0, 0), f.depth[i] = vec4(0.05f / metres, 0, 0, 0);
}

/* ---- 1. same_place: a place the motion does not describe, where the UI is not known ----
 * A textured background pans at driving speed (120 px a game frame) behind the player's car, which stays put on the
 * screen near the camera. A patch at a fixed place on the screen, the same in both game frames, carries the
 * background's motion and no UI mark: something the game's vectors do not describe (an overlay with 10-bit buffers
 * and no UI masks, where no rule by the mark can see it). ps5-mvfg keeps it in place by his still-pixel mean (rule 2
 * here) in both of his settings (same_place 1 and 2); with the rules off (same_place 0, the default, as 1.0.0-beta1)
 * it is warped away and the background shows through. */
static void scene_overlay(Frame &A, Frame &B)
{
    const float V = 120.0f; /* the background's move from A to B, shown pixels, to the right */
    for (int k = 0; k < 2; k++) {
        Frame &f = k ? B : A;
        const float shift = k ? V : 0.0f;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                const float u = (float)x - shift, n = noise(u, (float)y);
                float r = 40 + 180 * n, g = 60 + 150 * noise(u + 999.0f, (float)y), b = 90 + 100 * n;
                if (x >= 400 && x < 560 && y >= 280 && y < 370) /* the car */
                    r = 30 + 40 * noise((float)x * 3, (float)y * 3), g = 30, b = 120;
                if (x >= 600 && x < 640 && y >= 100 && y < 160) /* the overlay: narrower than half the move, so no warped
                                                                   sample of the pixels measured lands on it */
                    r = 230, g = 40, b = 40;
                set_px(f, x, y, r, g, b);
            }
        set_field(f, vec2(-V / S, 0.0f), 80.0f);
        for (int y = 140; y < 185; y++)
            for (int x = 200; x < 280; x++) /* the car's texels: no motion, 6 m away */
                f.motion[y * RW + x] = vec4(0.0f), f.depth[y * RW + x] = vec4(0.05f / 6.0f, 0, 0, 0);
    }
}

static int overlay_kept(const Run &r)
{
    int bad = 0;
    for (int y = 110; y < 150; y++)
        for (int x = 605; x < 635; x++) {
            const uint8_t *o = &r.out[4 * (y * W + x)];
            bad += o[0] < 222 || o[1] > 48 || o[2] > 48;
        }
    return bad; /* pixels of the overlay not shown as it is (of 1200) */
}

static void test_same_place(void)
{
    Frame A, B;
    scene_overlay(A, B);
    /* the default, same_place 0: the rules nowhere, as 1.0.0-beta1, also where the UI is not known (hud 2, no UI
     * masks): the overlay is warped away, the pixels keep their detail */
    EXPECT(NG_DEF_same_place == 0, "same_place's default is %d", NG_DEF_same_place);
    Run off;
    off.ui_flags = 0;
    generate(A, B, off);
    EXPECT(overlay_kept(off) > 1100, "same_place 0, UI not known: the overlay was kept (%d lost), as only 1 and 2 do",
           overlay_kept(off));
    off.view = 13;
    generate(A, B, off);
    int all;
    EXPECT(count_rule(off, 0, 0, W, H, R_STILL, &all) == 0, "same_place 0: rule 2 on %d pixels",
           count_rule(off, 0, 0, W, H, R_STILL, nullptr));
    Run marks0; /* the default with hud 0 too */
    marks0.view = 13;
    generate(A, B, marks0);
    EXPECT(count_rule(marks0, 0, 0, W, H, R_STILL, nullptr) == 0, "same_place 0 with the mark: rule 2 on %d pixels",
           count_rule(marks0, 0, 0, W, H, R_STILL, nullptr));

    Run hud2; /* same_place 2 (his nostillmean), hud 2, no UI masks: the UI is not known */
    hud2.same_place = 2, hud2.ui_flags = 0;
    generate(A, B, hud2);
    const int lost = overlay_kept(hud2);
    EXPECT(lost == 0, "same_place 2, UI not known: %d of 1200 overlay pixels not kept (ps5-mvfg keeps them)", lost);
    hud2.view = 13;
    generate(A, B, hud2);
    const int still = count_rule(hud2, 605, 110, 635, 150, R_STILL, &all);
    EXPECT(still == all, "same_place 2, UI not known: rule 2 on %d of %d overlay pixels", still, all);

    Run marks; /* same_place 2 with hud 0: the rules by the game's mark know the UI; nostillmean leaves the two rules out */
    marks.same_place = 2;
    generate(A, B, marks);
    EXPECT(overlay_kept(marks) > 1100, "same_place 2 with the mark: the overlay was kept (%d lost), as only same_place 1 does",
           overlay_kept(marks));
    Run every;
    every.same_place = 1;
    generate(A, B, every);
    EXPECT(overlay_kept(every) == 0, "same_place 1 with the mark: %d overlay pixels not kept", overlay_kept(every));
    /* the background beside the overlay is warped in every case (not held in place) */
    const int warped = count_rule(hud2, 600, 200, 700, 260, R_WARP, &all);
    EXPECT(warped * 100 >= all * 99, "the background beside the overlay: %d of %d warped", warped, all);
    printf("  same_place: overlay pixels lost: 0 (hud 2) %d, 2 (hud 2) %d, 2 (mark) %d, 1 (mark) %d (of 1200)\n",
           overlay_kept(off), lost, overlay_kept(marks), overlay_kept(every));
}

/* ---- 2. hold_fix 1: the hold's half-way test at the screen's lower edge ----
 * Driving forward at speed: the road runs down the screen, 120 px a game frame. At t = 1/2 its bottom 60 rows are the
 * exit band: what is there has left the screen in B. hold.glsl's half-way test reads B at c - m/2, below the screen
 * for those rows: the read clamps to B's last rows, here a dark line on the road that has just reached them, and the
 * band's smooth road was held (shown unmoved) as if it were the car's shadow. */
static void scene_band(Frame &A, Frame &B)
{
    const float V = 120.0f; /* down */
    for (int k = 0; k < 2; k++) {
        Frame &f = k ? B : A;
        const float shift = k ? V : 0.0f;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                const float v = (float)y - shift; /* the road's own row */
                float g = 120 + 2 * noise((float)x, v);
                if (v >= 412 && v < 420) /* a dark line across the road: B's rows 532..539, A's 412..419 */
                    g = 40;
                set_px(f, x, y, g, g, g);
            }
        set_field(f, vec2(0.0f, -V / S), 8.0f);
    }
}

static void test_hold_edge(void)
{
    Frame A, B;
    scene_band(A, B);
    /* rows 490..523: their half-way place in B lies 60 px further down, below the screen; their own place, their A
     * sample and its half-way place are smooth road (the line is in neither) */
    Run fixed;
    fixed.view = 13, fixed.hold_fix = 1;
    generate(A, B, fixed);
    int all;
    const int held = count_rule(fixed, 300, 490, 900, 524, R_HELD, &all);
    const int band = count_rule(fixed, 300, 490, 900, 524, R_BAND, nullptr);
    EXPECT(NG_DEF_hold_fix == 0, "hold_fix's default is %d (ps5-mvfg's main until a console A/B)", NG_DEF_hold_fix);
    EXPECT(held == 0, "hold_fix 1: %d of %d pixels of the exit band held by a read past the screen's edge", held, all);
    EXPECT(band == all, "hold_fix 1: %d of %d pixels of the exit band warped as the band", band, all);
    Run old; /* the default, hold_fix 0 */
    old.view = 13;
    generate(A, B, old);
    const int held0 = count_rule(old, 300, 490, 900, 524, R_HELD, nullptr);
    EXPECT(held0 > all / 2, "hold_fix 0 (ps5-mvfg's main): only %d of %d held; the scene no longer shows the edge read", held0, all);
    /* above the band, where both half-way places are on the screen, nothing is held either way */
    EXPECT(count_rule(fixed, 300, 300, 900, 400, R_HELD, nullptr) == 0, "road held above the band");
    printf("  hold_fix 1: exit band rows 490..523 held %d of %d (hold_fix 0: %d)\n", held, all, held0);
}

/* ---- 3. hold_fix 2: the box around the car ----
 * The player's car stays put on the screen while the road runs down under it at speed. The road is lit by the view:
 * the same point is brighter seen far off (higher on the screen, A's sample) than near (B's), here 13 % over the
 * move of a game frame (about 20 of 255), with a smooth surface. The tests on means read that as a shadow and held
 * the road all round the car (the box). Beside the car a real shadow stays on the screen, at half the light. Below
 * the car a strip of road comes out from under it (holes at t = 1/2): no rule of this test is asked there. */
static void scene_box(Frame &A, Frame &B)
{
    const float V = 120.0f;
    for (int k = 0; k < 2; k++) {
        Frame &f = k ? B : A;
        const float shift = k ? V : 0.0f;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                const float v = (float)y - shift, light = 1.3f - 0.6f * (float)y / (float)H;
                float r = (130 + 3 * noise((float)x, v)) * light, g = r, b = r * 0.9f;
                if (x >= 600 && x < 700 && y >= 300 && y < 370) /* the car's shadow, on the screen in both */
                    r *= 0.5f, g *= 0.5f, b *= 0.5f;
                if (x >= 400 && x < 560 && y >= 280 && y < 370) /* the car */
                    r = 30 + 40 * noise((float)x * 3, (float)y * 3), g = 30, b = 120;
                set_px(f, x, y, r, g, b);
            }
        set_field(f, vec2(0.0f, -V / S), 7.0f);
        for (int y = 140; y < 185; y++)
            for (int x = 200; x < 280; x++)
                f.motion[y * RW + x] = vec4(0.0f), f.depth[y * RW + x] = vec4(0.05f / 6.0f, 0, 0, 0);
    }
}

static void test_hold_dark(void)
{
    Frame A, B;
    scene_box(A, B);
    Run box; /* hold_fix 1 alone */
    box.view = 13, box.hold_fix = 1;
    generate(A, B, box);
    int left, right, shadow_all;
    const int road0 = count_rule(box, 250, 150, 360, 480, R_HELD, &left) + count_rule(box, 740, 150, 900, 480, R_HELD, &right);
    const int road_all = left + right;
    Run dark;
    dark.view = 13, dark.hold_fix = 3;
    generate(A, B, dark);
    const int road = count_rule(dark, 250, 150, 360, 480, R_HELD, nullptr) + count_rule(dark, 740, 150, 900, 480, R_HELD, nullptr);
    const int shadow = count_rule(dark, 615, 315, 685, 355, R_HELD, &shadow_all);
    const int shadow0 = count_rule(box, 615, 315, 685, 355, R_HELD, nullptr);
    EXPECT(road0 > road_all / 4, "hold_fix 1: only %d of %d road pixels held; the scene no longer shows the box", road0, road_all);
    EXPECT(road * 50 <= road_all, "hold_fix 3: %d of %d road pixels around the car held (the box)", road, road_all);
    EXPECT(shadow == shadow_all, "hold_fix 3: the car's shadow held on %d of %d pixels only", shadow, shadow_all);
    EXPECT(shadow0 == shadow_all, "hold_fix 1: the car's shadow held on %d of %d pixels only", shadow0, shadow_all);
    printf("  hold_fix 2: road held %d of %d (hold_fix 1: %d); shadow held %d of %d (hold_fix 1: %d)\n", road, road_all, road0,
           shadow, shadow_all, shadow0);
}

/* ---- 4. ps5-mvfg's TEST 5Y: the HUD's places skipped only without the exact UI masks ----
 * Driving forward at speed, as in 2: the road runs down the screen, 120 px a game frame, and its bottom 60 rows are
 * the exit band at t = 1/2 (B's sample below the screen). In A alone a thin pole stands nearer, one render texel wide
 * and moving as the road does: a band pixel next to it fails A's neighbour depth test, so neither sample is visible
 * and B's is off the screen. The resolve's off-screen rule then keeps the nearer game frame as it is, except where
 * the HUD is drawn (nearhud: the corner beside the minimap, x < 850 and y > 1600 at 4K, and the top 300 rows); there
 * it blends. Since his 5Y the corner is no longer skipped with the exact masks: the UI pixels are the nearer frame's
 * after these rules anyway. Two poles: one in that corner (render column 50), one right of it (column 200). */
static void scene_corner(Frame &A, Frame &B)
{
    scene_band(A, B);
    for (int y = 0; y < RH; y++)
        for (int x : { 50, 200 })
            A.depth[y * RW + x] = vec4(0.05f / 4.0f, 0, 0, 0);
}

/* debug view 1 at p (resolve.comp: red = a hole, blue = neither sample visible: half the farther sample or a blend,
 * full the nearer game frame as it is) */
static bool kept_at(const Run &r, int x, int y)
{
    const uint8_t *o = &r.out[4 * (y * W + x)];
    return o[0] == 255 && o[1] == 0 && o[2] == 255;
}
static bool blended_at(const Run &r, int x, int y)
{
    const uint8_t *o = &r.out[4 * (y * W + x)];
    return o[0] == 255 && o[1] == 0 && o[2] >= 126 && o[2] <= 129;
}

/* the exit band at the top: the road runs up the screen (reversing), and B is brighter by 10 than A. The band's
 * seam work (seam_feather) matches the band's brightness to B's above it: there in the top 300 rows only since 5Y,
 * and only with the exact masks */
static void scene_top_band(Frame &A, Frame &B)
{
    const float V = 120.0f; /* up */
    for (int k = 0; k < 2; k++) {
        Frame &f = k ? B : A;
        const float shift = k ? -V : 0.0f;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                const float g = 100 + 60 * noise((float)x, (float)y - shift) + (k ? 10.0f : 0.0f);
                set_px(f, x, y, g, g, g);
            }
        set_field(f, vec2(0.0f, V / S), 8.0f);
    }
}

static void test_nearhud(void)
{
    Frame A, B;
    scene_corner(A, B);
    const uint layer = UI_HUD | UI_MASKS; /* a UI layer, both masks there, the self-check not agreeing: not exact */
    Run why; /* the scene: A not visible beside the poles for its nearer neighbour (debug view 11 green) */
    why.view = 11, why.ui_flags = layer | UI_EXACT;
    generate(A, B, why);
    const int xs[] = { 98, 99, 102, 103, 402, 403 }; /* beside the poles (shown columns 100..101 and 400..401) */
    for (int x : xs) {
        const uint8_t *o = &why.out[4 * (500 * W + x)];
        EXPECT(o[0] == 0 && o[1] == 255 && o[2] == 0, "x %d: A not thrown out by its neighbour's depth (%d %d %d)", x, o[0], o[1], o[2]);
    }
    Run exact, plain, skip;
    exact.view = plain.view = skip.view = 1;
    exact.ui_flags = layer | UI_EXACT, plain.ui_flags = layer, skip.ui_flags = layer | UI_EXACT | UI_NEARHUD_SKIP;
    generate(A, B, exact);
    generate(A, B, plain);
    generate(A, B, skip);
    int corner = 0, kept_exact = 0, kept_plain = 0, kept_skip = 0;
    for (int y = 485; y < 535; y++) /* the band's rows, in the corner (x < 212.5, y > 400.0 here) */
        for (int x : { 98, 99, 102, 103 }) {
            corner++;
            kept_exact += kept_at(exact, x, y);
            kept_plain += blended_at(plain, x, y);
            kept_skip += blended_at(skip, x, y);
        }
    EXPECT(kept_exact == corner, "5Y, the exact masks: the corner's band kept on %d of %d pixels", kept_exact, corner);
    EXPECT(kept_plain == corner, "no exact masks: the corner's band blended (as before 5Y) on %d of %d pixels", kept_plain, corner);
    EXPECT(kept_skip == corner, "hud_fix 8: the corner's band blended (as before 5Y) on %d of %d pixels", kept_skip, corner);
    /* right of the corner the rule runs either way */
    int right = 0, right_all = 0;
    for (int y = 485; y < 535; y++)
        for (int x : { 402, 403 })
            right_all += 3, right += kept_at(exact, x, y) + kept_at(plain, x, y) + kept_at(skip, x, y);
    EXPECT(right == right_all, "right of the corner: the band kept on %d of %d pixels", right, right_all);

    /* the top 300 rows (75 here): the seam's brightness matched with the exact masks, not without them or with hud_fix 8 */
    Frame A2, B2;
    scene_top_band(A2, B2);
    Run top_exact, top_plain, top_skip;
    top_exact.ui_flags = layer | UI_EXACT, top_plain.ui_flags = layer, top_skip.ui_flags = layer | UI_EXACT | UI_NEARHUD_SKIP;
    generate(A2, B2, top_exact);
    generate(A2, B2, top_plain);
    generate(A2, B2, top_skip);
    int n = 0, lifted = 0, same = 0;
    for (int y = 4; y < 40; y++) /* the band, more than 12 px from B's sample's edge (no B row mixed in) */
        for (int x = 300; x < 660; x += 3) {
            const int i = 4 * (y * W + x), d = top_exact.out[i] - top_skip.out[i];
            n++;
            lifted += d >= 8 && d <= 12;
            same += top_plain.out[i] == top_skip.out[i];
        }
    EXPECT(lifted == n, "5Y, the exact masks: the top band's brightness matched on %d of %d pixels", lifted, n);
    EXPECT(same == n, "the top band without the exact masks and with hud_fix 8 alike on %d of %d pixels", same, n);
    printf("  nearhud (5Y): corner kept %d of %d with the exact masks; top band matched %d of %d\n", kept_exact, corner, lifted, n);
}

/* ---- 8. ps5-mvfg's travel cue (his TEST 5V, #230): the hold only while the player travels over the ground ----
 * First the resolve with the cue as the HUD check leaves it, on test 3's scene (the car's shadow on the screen in both
 * frames while the road runs under it, held): no cue for the frame (as before the cue), travelling, on foot, on foot
 * with hold_fix 4 (his holdalways). Then the HUD check's half 0 itself (uihud.comp) on B's snapshot of three scenes,
 * three game frames each: a ground plane below a sky, the player at 62 % of the height on it (the depth of the ground
 * there), and the camera driving forward at 0.5 m a game frame, turning on the spot (every texel 25 render pixels
 * across, the player too), or walking forward at 0.1 m */
static uint drive_word(uint frame, uint latch) { return frame << 8 | latch; }

static void test_travel(void)
{
    Frame A, B;
    scene_box(A, B);
    Run none, drive, foot, always;
    none.view = drive.view = foot.view = always.view = 13;
    drive.drive = drive_word(2u, 45u), foot.drive = drive_word(2u, 0u), always.drive = foot.drive, always.hold_fix = 4;
    generate(A, B, none);
    generate(A, B, drive);
    generate(A, B, foot);
    generate(A, B, always);
    int all;
    const int held = count_rule(none, 615, 315, 685, 355, R_HELD, &all);
    const int held_foot = count_rule(foot, 0, 0, W, H, R_HELD, nullptr);
    EXPECT(held == all, "no cue for the frame: the shadow held on %d of %d pixels", held, all);
    EXPECT(drive.out == none.out && always.out == none.out, "travelling or hold_fix 4: not the picture of the hold as before");
    EXPECT(held_foot == 0, "on foot: %d pixels held", held_foot);
    Run none_pic, foot_pic; /* the real pictures: on foot the shadow comes from r17 or the warp, not held */
    foot_pic.drive = foot.drive;
    generate(A, B, none_pic);
    generate(A, B, foot_pic);
    int differ = 0;
    for (int i = 0; i < W * H; i++)
        differ += memcmp(&none_pic.out[4 * i], &foot_pic.out[4 * i], 4) != 0;
    EXPECT(differ > 0, "on foot: the picture the same as with the hold");

    /* the cue's count, in the HUD check's half 0 */
    const uint texels = RW * RH;
    std::vector<uint32_t> snap(texels * 2u), uibuf(UI_WORDS), uist(ST_WORDS);
    Env env = {};
    env.NgSnap = snap.data(), env.NgUiBuf = uibuf.data(), env.NgUiState = uist.data();
    env.older = sampler2D{ A.rgba.data(), W, H };
    env.newer = sampler2D{ B.rgba.data(), W, H };
    NgUi ui = {};
    ui.flags = UI_HUD, ui.render_size = ivec2(RW, RH), ui.display_size = ivec2(W, H), ui.snapB = 0u;
    env.NgUi = &ui, env.NgUi_size = sizeof ui;
    uint latch[3];
    for (int sc = 0; sc < 3; sc++) {
        const float v = sc == 0 ? 0.5f : sc == 2 ? 0.1f : 0.0f; /* forward, metres a game frame */
        for (int y = 0; y < RH; y++)
            for (int x = 0; x < RW; x++) {
                const uint i = (uint)(y * RW + x) * 2u;
                if (y <= RH * 45 / 100) { /* the sky: depth 0 and the game's no-motion vector */
                    snap[i] = packHalf2x16(vec2(-10000.0f)), snap[i + 1u] = floatBitsToUint(0.0f);
                    continue;
                }
                const float z = 3.0f * (float)RH / ((float)y - 0.45f * (float)RH); /* the ground, metres */
                const vec2 m = sc == 1 ? vec2(25.0f, 0.0f) : vec2(-((float)x - (float)(RW / 2)) * v / z, 0.0f);
                snap[i] = packHalf2x16(m), snap[i + 1u] = floatBitsToUint(0.05f / z);
            }
        uist[ST_DRIVE] = 0u;
        for (uint fr = 10u; fr < 13u; fr++) {
            ui.frame = fr;
            pass_hud0::run(env, 1, 1);
        }
        EXPECT(uist[ST_DRIVE] >> 8 == 12u, "scene %d: the cue not written for frame 12 (%08x)", sc, uist[ST_DRIVE]);
        latch[sc] = uist[ST_DRIVE] & 63u;
    }
    EXPECT(latch[0] == 45u, "driving at 0.5 m a game frame: the latch %u, not 45", latch[0]);
    EXPECT(latch[1] == 0u && latch[2] == 0u, "turning on the spot / walking: the latch %u / %u, not 0", latch[1], latch[2]);
    printf("  travel cue: shadow held %d of %d without a cue, the same picture travelling and with hold_fix 4, %d held on "
           "foot (%d pixels differ); latch driving %u, turning %u, walking %u\n", held, all, held_foot, differ, latch[0],
           latch[1], latch[2]);
}

/* ---- 0. the harness itself: a plain pan comes out as the frame at t = 1/2, exactly ---- */
static void test_plain_pan(void)
{
    Frame A, B, T;
    const float V = 40.0f; /* right, an even number of render texels: every sample lands on a texel */
    for (int k = 0; k < 3; k++) {
        Frame &f = k == 0 ? A : k == 1 ? B : T;
        const float shift = k == 0 ? 0.0f : k == 1 ? V : V / 2;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                const float u = (float)x - shift;
                set_px(f, x, y, 40 + 180 * noise(u, (float)y), 90, 60 + 120 * noise(u + 500, (float)y));
            }
        set_field(f, vec2(-V / S, 0.0f), 30.0f);
    }
    Run r;
    generate(A, B, r);
    int bad = 0;
    for (int y = 0; y < H; y++)
        for (int x = (int)V; x < W - (int)V; x++) /* the edges: what enters or leaves the screen */
            bad += r.out[4 * (y * W + x)] != (uint8_t)(T.rgba[y * W + x].x * 255.0f + 0.5f);
    EXPECT(bad == 0, "a plain pan: %d pixels unlike the frame at t = 1/2", bad);
}

/* ---- 6. a sky: holes far from anything scattered ----
 * A pan with the game's no-motion vector (-10000, -10000) over the top half of the screen, as its sky has: every sky
 * texel is thrown off the screen by the scatter, so the field there is holes more than 64 texels from any scattered
 * texel (the pyramid's level-0 rule 1 finds nothing there and the coarser levels fill them). Nothing is asserted on
 * the picture: the run is for the sums (main) of the field and the picture over such holes, with and without A's
 * snapshot's rules (pan_fix 0 and its default) and in debug view 12 (the field) */
static void scene_sky(Frame &A, Frame &B)
{
    const float V = 90.0f; /* to the right, shown pixels a game frame */
    for (int k = 0; k < 2; k++) {
        Frame &f = k ? B : A;
        const float shift = k ? V : 0.0f;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                const float u = (float)x - shift;
                if (y < H / 2)
                    set_px(f, x, y, 20 + 30 * noise(u * 0.25f, (float)y * 0.25f), 30, 70);
                else
                    set_px(f, x, y, 50 + 160 * noise(u, (float)y), 80 + 90 * noise(u + 300, (float)y), 60);
            }
        set_field(f, vec2(-V / S, 0.0f), 40.0f);
        for (int y = 0; y < RH / 2; y++)
            for (int x = 0; x < RW; x++)
                f.motion[y * RW + x] = vec4(-10000.0f, -10000.0f, 0, 0), f.depth[y * RW + x] = vec4(0.0f);
        for (int y = 100; y < 190; y++) /* a tower against the sky, nearer: 20 m */
            for (int x = 300 + (k ? (int)V / S : 0); x < 330 + (k ? (int)V / S : 0); x++)
                f.depth[y * RW + x] = vec4(0.05f / 20.0f, 0, 0, 0), f.motion[y * RW + x] = vec4(-V / S, 0.0f, 0, 0);
    }
}

static void test_sky(void)
{
    Frame A, B;
    scene_sky(A, B);
    Run plain, ps0, field;
    ps0.pan_fix = 0;
    field.view = 12;
    generate(A, B, plain);
    generate(A, B, ps0);
    generate(A, B, field);
}

/* ---- 7. a still place under a passing thing, and still UI over a pan ----
 * For the sums (main), as 6: two scenes whose pixels reach the resolve's rules that read this pixel in A and in B
 * besides the plain blend. First a still world with a thing passing over it between A and B: where the field holds the
 * thing at t = 1/2 the place is still in both frames (fill_fix's still place), except over a light that changes
 * between them. Then a pan under a still UI box by the game's mark, half of it one colour and half stripes, so close
 * to the left edge that the world behind it is off the screen in the other frame: rule 8 asks ui_edge_px there */
static void scene_still_place(Frame &A, Frame &B)
{
    for (int k = 0; k < 2; k++) {
        Frame &f = k ? B : A;
        const int x0 = k ? 320 : 200; /* the thing, shown pixels: 120 to the right from A to B, 48 x 48 */
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                const float n = noise((float)x, (float)y);
                float r = 50 + 160 * n, g = 70 + 120 * noise((float)x + 500, (float)y), b = 60 + 80 * n;
                if (k && x >= 260 && x < 290 && y >= 300 && y < 348) /* the light, brighter in B */
                    r += 40, g += 40, b += 40;
                if (x >= x0 && x < x0 + 48 && y >= 300 && y < 348)
                    r = 220, g = 60 + 40 * noise((float)x * 2, (float)y * 2), b = 40;
                set_px(f, x, y, r, g, b);
            }
        set_field(f, vec2(0.0f), 30.0f);
        for (int y = 150; y < 174; y++)
            for (int x = x0 / S; x < x0 / S + 24; x++) /* its texels: 5 m away */
                f.motion[y * RW + x] = vec4(-120.0f / S, 0.0f, 0, 0), f.depth[y * RW + x] = vec4(0.05f / 5.0f, 0, 0, 0);
    }
}

static void scene_ui_box(Frame &A, Frame &B)
{
    const float V = 120.0f; /* to the right, shown pixels a game frame */
    for (int k = 0; k < 2; k++) {
        Frame &f = k ? B : A;
        const float shift = k ? V : 0.0f;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                const float u = (float)x - shift;
                set_px(f, x, y, 40 + 170 * noise(u, (float)y), 60 + 140 * noise(u + 300, (float)y), 80);
                if (x >= 70 && x < 116 && y >= 100 && y < 160) { /* the box: one colour, then stripes from x 100 */
                    const bool light = x >= 100 && x % 6 >= 3;
                    const float r = x < 100 ? 200.0f : light ? 230.0f : 30.0f, b = x < 100 ? 60.0f : light ? 230.0f : 200.0f;
                    f.rgba[y * W + x] = vec4(q8(r), q8(x < 100 ? 200.0f : r), q8(b), 1.0f);
                }
            }
        set_field(f, vec2(-V / S, 0.0f), 80.0f);
    }
}

static void test_still_ui(void)
{
    Frame A, B;
    scene_still_place(A, B);
    Run still;
    generate(A, B, still);
    scene_ui_box(A, B);
    Run box;
    generate(A, B, box);
}

int main(int argc, char **argv)
{
    const char *only = argc > 1 ? argv[1] : nullptr;
    struct { const char *name; void (*fn)(void); } tests[] = {
        { "pan", test_plain_pan }, { "same_place", test_same_place }, { "hold_edge", test_hold_edge }, { "hold_dark", test_hold_dark },
        { "nearhud", test_nearhud }, { "sky", test_sky }, { "still_ui", test_still_ui }, { "travel", test_travel },
    };
    for (auto &t : tests)
        if (!only || !strcmp(only, t.name))
            t.fn();
    printf("  sums of %d runs: field %016llx, picture %016llx\n", sum_runs, (unsigned long long)sum_field,
           (unsigned long long)sum_picture);
    if (fails)
        printf("FAILED motion_test: %d\n", fails);
    else
        printf("ok motion_test: the MOTION shaders on the PC (a pan, same_place, hold_fix 1 and 2, nearhud, the travel cue; a sky and a "
               "still place for the sums)\n");
    return fails != 0;
}
