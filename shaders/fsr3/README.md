# FSR3: AMD FidelityFX Optical Flow / FSR 3.1 frame interpolation shaders

The shaders here are NG's port of ps5-mvfg's `native/m3b3/fsr3/*.comp` (Sword), which were adapted from AMD's
**FidelityFX SDK** (`GPUOpen-LibrariesAndSDKs/FidelityFX-SDK`, commit `7539ae8b6568ad29ed78a753404351daf3b5cca7`,
MIT License, `Kits/FidelityFX/framegeneration/fsr3/include/gpu/{opticalflow,frameinterpolation}`).
`up.comp` is ps5-mvfg's `mvfg.comp` PASS 5 (GPL-3.0-or-later, as NG), the pyramid pass FSR3 shares with MOTION there.
`hud.comp` is that file's PASS 7 halves 0 and 1 as his FSR3 runs them (with its `ARC_HUD` rules; GPL-3.0-or-later):
the HUD check whose answers `fi_resolve.comp` reads in its tags.

NG's changes, the same in every file: the values that were push constants are the block at binding 0
(`fsr3_block.glsl`, same fields, same order), so every other binding is one higher; separate textures are combined
samplers (NG's shader compiler takes no separate texture); the luma pyramid is R8 UNORM in place of R8_UINT.
`fi_mv_prep.comp` reads the depth at the motion texel's place (as NG's MOTION snapshot does) and has a `CLEAR_ONLY`
variant: NG runs the prep on the game's render thread and the clear at the flip (`core/fsr3.c`).

## Upstream License (MIT)

```text
Copyright (C) 2026 Advanced Micro Devices, Inc.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
```
