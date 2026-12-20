# The builder's shader compilers (WebAssembly)

The pack kit's three compilers, built with emscripten, so that the page makes the kit's pack byte for byte:

| file | program | from |
| --- | --- | --- |
| `glslang.js`, `glslang.wasm` | glslang 16.2.0 (`glslang -V --target-env vulkan1.1`) | KhronosGroup/glslang, tag 16.2.0 |
| `spirv-opt.js`, `spirv-opt.wasm` | spirv-opt 2026.1 (`-Os --strip-debug --target-env=vulkan1.1`) | KhronosGroup/SPIRV-Tools, tag v2026.1 |
| `ngsc.js`, `ngsc.wasm` | FGNG's `tools/ngsc.c` on opengnm-psbc (Mesa 26.2.0 NIR and ACO) | the PSBC tree of the kit's `ngsc` (docs/TOOLCHAIN.md) |
| `ngcompilers.js` | runs them on files in memory for the page, a fresh instance for every shader | FGNG |

Build: `tools/builder/wasm/build.sh` (emcc 7.0.5); it lists the three things a 32-bit WebAssembly build of the PSBC
tree needs, none of which changes what the compiler does. Check: `tools/builder/test_compilers.js` runs the three on
the kit's GLSL of all 32 shaders and compares each stage with the kit's own files.

Licences: glslang (BSD-3-Clause and others, see its LICENSE.txt), SPIRV-Tools (Apache-2.0), opengnm-psbc and Mesa
(MIT, with the PS5 patch of the ps5-opengl SDK, GPL-3.0-or-later), ngsc (GPL-3.0-or-later).
