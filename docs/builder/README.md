# LSFG 4 pack builder (web page)

`index.html` makes `lsfg4.ngp`, the pack of FGNG's LSFG 4 build, from the user's own `Lossless.dll`, in the browser:
nothing is uploaded. It does what the pack kit (`fgng-lsfg4-kit-2.tar.xz`, FGNG 1.0.0 release) does, and its pack must
be the kit's, byte for byte: each of the three packs is checked against the kit's check sum before it can be saved.

| file | what |
| --- | --- |
| `index.html` | the page: choose the DLL, flow scale, save, where the file goes on the console |
| `ngbuilder.js` | reads the DLL as data (PE resources), checks its 32 frame generation shaders against the kit's check sums, refuses any other build; writes the pack as `tools/ngpack.py` does |
| `dxbc2glsl.js` | the kit's `tools/dxbc2glsl.py` in JavaScript, and the disassembly it reads (the kit takes Windows' D3DDisassemble; a browser has none, so the D3D bytecode is read here and printed as Windows prints it) |
| `lsfg4-data.js` | the kit's `data/` folder (which shader goes where, check sums, FGNG's pass graph texts), made by `tools/builder/make_data.js` |
| `compilers/` | glslang, spirv-opt and ngsc (opengnm-psbc and Mesa) as WebAssembly, the kit's own compilers (`compilers/README.md`) |

Nothing of Lossless Scaling is in these files.

## How it was checked (on a PC, with the owner's Lossless.dll 3.3.0.0)

- `tools/builder/test_glsl.js`: the GLSL of all 32 shaders, from the DLL, is the kit's, byte for byte (the port on the
  kit's own disassembly, and the disassembly here = Windows' code lines). The same 32 files in Chromium: the same
  check sums.
- `tools/builder/test_pack.js`: the pack writer on the kit's compiled shaders gives the three checked packs (flow scale
  50, 33, 25); the DLL reader takes the 32 shaders and refuses a changed one, another program and a text file.
- `tools/builder/dump_glsl.js` + `tools/builder/e2e_native.sh`: the page's GLSL through the kit's own compilers, then
  the page's pack writer: the three checked packs.
- `tools/builder/test_compilers.js`: the WebAssembly compilers on the kit's GLSL: raw SPIR-V, SPIR-V and `.ngs` of all
  32 shaders byte for byte the kit's.
- The page in Chromium with the DLL: all 32 shaders compiled in about 6 s, and the packs it saves for flow scale 50,
  33 and 25 are the three checked packs.

Without `compilers/` the page checks a DLL and translates its shaders, and says it cannot make the pack.
