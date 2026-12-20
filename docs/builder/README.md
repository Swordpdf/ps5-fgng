# LSFG 4 pack builder (web page)

`index.html` makes `lsfg4.ngp`, the pack of FGNG's LSFG 4 build, from the user's own `Lossless.dll`, in the browser:
nothing is uploaded. It does what the pack kit (`fgng-lsfg4-kit-2.tar.xz`, FGNG 1.0.0 release) does, and more sizes:
packs for an output of 3840 x 2160 (the kit's), 2560 x 1440 and 1920 x 1080, with a flow scale slider: every whole
percent from 25 to 100, 228 packs. Every pack must be the checked one, byte for byte: its check sum is compared before
it can be saved. A pack runs only at its own size (FGNG refuses another: `lsfg4=` why 6). Only the kit's three 4K
packs (flow scale 50, 33, 25) have run on a console; the page marks the others as not run yet, and those whose flow
images are bigger than 4K's at 50 % (past 50 % at 4K, past 75 % at 1440p) as beyond any console run: they need more
of the game's memory (FGNG runs MOTION where it is not free: `lsfg4=` why 9) and GPU time.

| file | what |
| --- | --- |
| `index.html` | the page: choose the DLL, flow scale, save, where the file goes on the console |
| `ngbuilder.js` | reads the DLL as data (PE resources), checks its 32 frame generation shaders against the kit's check sums, refuses any other build; writes the pack as `tools/ngpack.py` does |
| `dxbc2glsl.js` | the kit's `tools/dxbc2glsl.py` in JavaScript, and the disassembly it reads (the kit takes Windows' D3DDisassemble; a browser has none, so the D3D bytecode is read here and printed as Windows prints it) |
| `lsfg4-data.js` | the kit's `data/` folder (which shader goes where, check sums, FGNG's pass graph texts) and the same texts and check sums for 2560 x 1440 and 1920 x 1080 and the slider's other flow scales, each text gzipped, made by `tools/builder/make_data.js` |
| `compilers/` | glslang, spirv-opt and ngsc (opengnm-psbc and Mesa) as WebAssembly, the kit's own compilers (`compilers/README.md`) |

Nothing of Lossless Scaling is in these files.

## How it was checked (on a PC, with the owner's Lossless.dll 3.3.0.0)

- `tools/builder/test_glsl.js`: the GLSL of all 32 shaders, from the DLL, is the kit's, byte for byte (the port on the
  kit's own disassembly, and the disassembly here = Windows' code lines). The same 32 files in Chromium: the same
  check sums.
- `tools/builder/test_pack.js`: the pack writer on the kit's compiled shaders gives all 228 checked packs (three
  sizes, every flow scale of the slider); the DLL reader takes the 32 shaders and refuses a changed one, another
  program and a text file.
- The packs beyond the kit's: made as the 4K ones were, and checked the same way on a PC: on real frames, every added
  frame of the pack (as FGNG's GPU layer runs it) is the reference's, byte for byte, at each size and flow scale; with
  two added frames too at 50 %, 75 % (1440p) and 100 %. Each fits FGNG's rooms for a pack (file and tables).
- `tools/builder/dump_glsl.js` + `tools/builder/e2e_native.sh`: the page's GLSL through the kit's own compilers, then
  the page's pack writer: the three checked packs.
- `tools/builder/test_compilers.js`: the WebAssembly compilers on the kit's GLSL: raw SPIR-V, SPIR-V and `.ngs` of all
  32 shaders byte for byte the kit's.
- The page in Chromium with the DLL: all 32 shaders compiled in about 6 s, and the packs it saves at every size and
  flow scale are the checked packs.

Without `compilers/` the page checks a DLL and translates its shaders, and says it cannot make the pack.
