// motion/hdr.glsl - the resolve's rules for the game's UI with 10-bit display buffers (resolve.comp, NG_HDR=1).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// A 10-bit pixel has two bits of alpha, and the game leaves 3 everywhere: there is no UI mark (ui.glsl). ps5-mvfg
// then tells its HUD by place: the minimap's panel and the blips on its rim, with the HUD taken as always up (his
// AUTO preset sets "HUD ALWAYS" with HDR output, as NG's: loader/preset.c; NG's HUD check reads the 8-bit mark, so it
// does not run with 10-bit buffers, and his 10-bit one, the rim tests, is not ported). Its boxes for the money, the
// bars and the pop-ups need that check (mvfg.comp pass 7): not here yet. Not with the exact UI masks on, nor with the
// setting hud 2 (resolve.comp: hudRules). The numbers are his (mvfg.comp, the minimap rules
// with map_up), in positions of a 3840 x 2160 picture scaled by k.
// Needs: older / newer, on_minimap() (hold.glsl), mx3(), ad3().

const float HDR_WHITE = 166.0; // the UI's paper white in 10-bit units of 255 (ps5-mvfg), not 10000 nits

// a warped sample that lands on the minimap's panel (2 px grown for the filtered read) carries the panel: not the
// world. Both: the nearer game frame (resolve.comp's rule for two samples thrown out as UI)
void hdr_panel(vec2 qA, vec2 qB, bool inA, bool inB, float k, inout bool uiA, inout bool uiB)
{
    uiA = inA && on_minimap(qA, 2.0, k);
    uiB = inB && on_minimap(qB, 2.0, k);
}

// The panel from the nearer game frame: its map moves, no rule per pixel tells it from the world. Around it (34 px:
// the blips on its rim slide along it as the map turns) a pixel the world's motion does not explain - unlike the
// place the motion gives it in the other frame, or whose two warped samples disagree - is a blip: the nearer game
// frame too. True when o was replaced.
bool hdr_hold(vec2 c, vec2 m, float t, vec2 size, float k, vec4 nr, vec4 cA, vec4 cB, inout vec4 o)
{
    if (on_minimap(c, 0.0, k)) {
        o = nr;
        return true;
    }
    if (!on_minimap(c, 34.0, k))
        return false;
    const vec2 qo = t < 0.5 ? c - m : c + m;
    const vec4 other = (t < 0.5 ? textureLod(newer, qo / size, 0.0) : textureLod(older, qo / size, 0.0)) * 255.0;
    if (mx3(ad3(nr, other)) > 40.0 || mx3(ad3(cA, cB)) > 40.0) {
        o = nr;
        return true;
    }
    return false;
}
