/* chase_scene.hpp - issue #7's scene for the host tests: the chase camera behind a car at speed, over road with
 * texture, the car's shadow fixed on the screen (tests/host/motion_test.cpp scene 9 describes it and where its
 * numbers come from; tests/host/fsr3_shadow_test.cpp runs FSR3's resolve on it).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A 3840 x 2160 screen. One copy of the scene for both generators: the frames' pixels (chase_rgb) and the game's
 * motion and depth at a point of the screen (chase_vectors). Include after glsl.hpp. */
#ifndef CHASE_SCENE_HPP
#define CHASE_SCENE_HPP

#include "glsl.hpp"

using namespace glsl;

/* a smooth noise of the world (value noise on a 16-unit grid), 0..1 */
static inline float hash(int x, int y)
{
    uint h = (uint)x * 374761393u + (uint)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float)((h ^ (h >> 16)) & 0xffffu) / 65535.0f;
}
static inline float noise(float x, float y)
{
    const int ix = (int)floor(x / 16.0f), iy = (int)floor(y / 16.0f);
    const float fx = x / 16.0f - (float)ix, fy = y / 16.0f - (float)iy;
    const float a = hash(ix, iy), b = hash(ix + 1, iy), c = hash(ix, iy + 1), d = hash(ix + 1, iy + 1);
    const float sx = fx * fx * (3 - 2 * fx), sy = fy * fy * (3 - 2 * fy);
    return mix(mix(a, b, sx), mix(c, d, sx), sy);
}

static const double K_F = 2316.0, K_CAM = 1.8, K_H0 = 980.0, K_CX = 1920.0, K_CAR_Z = 6.3;
static const double K_STEP = 55.0 * 0.0317; /* metres a game frame */
/* the car's half width in metres: 1.0 unless a scene says otherwise */
static double chase_car_half = 1.0;
static inline bool chase_car(double x, double y)
{
    return __builtin_fabs(x - K_CX) < chase_car_half * K_F / K_CAR_Z && y >= 1140.0 && y < K_H0 + K_F * K_CAM / K_CAR_Z;
}
/* the shadow on the ground: 2.2 m across, from 5.2 to 6.4 m, rounded */
static inline bool chase_shadow(double x, double y)
{
    const double z = K_F * K_CAM / (y - K_H0), X = (x - K_CX) * z / K_F;
    const double u = (X - 0.25) / 1.1, v = (z - 5.8) / 0.6;
    return u * u * u * u + v * v * v * v <= 1.0;
}
/* value noise of the world, -1..1, features of `cell` metres; seed: one lattice per octave */
static inline double world_noise(double X, double Z, double cell, int seed)
{
    const double x = X / cell, z = Z / cell;
    const double fx0 = __builtin_floor(x), fz0 = __builtin_floor(z);
    const int ix = (int)fx0 + seed * 7919, iz = (int)fz0 - seed * 104729;
    double fx = x - fx0, fz = z - fz0;
    fx = fx * fx * (3 - 2 * fx), fz = fz * fz * (3 - 2 * fz);
    const double a = hash(ix, iz), b = hash(ix + 1, iz), c = hash(ix, iz + 1), d = hash(ix + 1, iz + 1);
    return 2.0 * ((a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fz) - 1.0;
}
/* the road's luma offset at a point of the world */
static inline double road_at(double X, double Z)
{
    const double n1 = world_noise(X, Z, 0.015, 1), n2 = world_noise(X, Z, 0.04, 2), n3 = world_noise(X, Z, 0.09, 3);
    const double grain = hash((int)__builtin_floor(X / 0.003) + 5003, (int)__builtin_floor(Z / 0.003)) * 2.0 - 1.0;
    double l = 12.0 * n1 + 14.0 * n2 + 9.0 * n3 + 6.0 * grain;
    const double s = world_noise(X, Z, 0.06, 4); /* blotches: stains and oil, 30 darker */
    if (s > 0.35)
        l -= 36.0 * (s > 0.6 ? 1.0 : (s - 0.35) / 0.25);
    return l;
}
/* the road at the shown pixel, the camera n game frames on from A: four taps down the pixel's length of road (the
 * texture filter) */
static inline float chase_road(int x, int y, double n)
{
    double sum = 0.0;
    for (int k = 0; k < 4; k++) {
        const double z = K_F * K_CAM / ((double)y + 0.125 + 0.25 * k - K_H0), X = ((double)x + 0.5 - K_CX) * z / K_F;
        sum += road_at(X, z + n * K_STEP);
    }
    return (float)(sum / 4.0);
}
/* the game frame's pixel n game frames on from A, 0..255 a channel, with or without the car and its shadow */
static inline void chase_rgb(int x, int y, double n, bool car, bool shadow, float rgb[3])
{
    float r, g, b;
    if (car && chase_car(x + 0.5, y + 0.5)) {
        r = 20 + 30 * noise((float)x * 3, (float)y * 3), g = 30, b = 70;
    } else if (y <= (int)K_H0) {
        r = 150, g = 185, b = 225; /* the sky */
    } else {
        const float l = chase_road(x, y, n);
        r = 213 + l, g = 205 + l, b = 187 + l; /* sunlit concrete: luma 200 */
        if (car && shadow && chase_shadow(x + 0.5, y + 0.5))
            r *= 0.3f, g *= 0.3f, b *= 0.3f;
    }
    rgb[0] = r, rgb[1] = g, rgb[2] = b;
}
/* the game's motion (render pixels of a render s times smaller than the screen; where the point was a game frame
 * before, minus where it is) and depth at the screen point (X0, Y0); `step` metres of road a game frame */
static inline void chase_vectors(double X0, double Y0, double s, bool car, float m[2], float *d, double step = K_STEP)
{
    m[0] = m[1] = 0.0f, *d = 0.0f;
    if (car && chase_car(X0, Y0)) {
        *d = (float)(0.05 / K_CAR_Z);
    } else if (Y0 < K_H0 + 1.0) {
        m[0] = m[1] = -10000.0f; /* the sky: the game's no-motion vector, depth 0 */
    } else { /* the ground: where this point was a game frame before */
        const double z = K_F * K_CAM / (Y0 - K_H0), zA = z + step;
        m[0] = (float)((K_CX + (X0 - K_CX) * z / zA - X0) / s), m[1] = (float)((K_H0 + K_F * K_CAM / zA - Y0) / s);
        *d = (float)(0.05 / z);
    }
}

#endif
