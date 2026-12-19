# LSFG 4 pack builder (web page)

`index.html` makes `lsfg4.ngp`, the pack of FGNG's LSFG 4 build, from the user's own `Lossless.dll`, in the browser:
nothing is uploaded. It does what the pack kit (`fgng-lsfg4-kit-2.tar.xz`, FGNG 1.0.0 release) does, and more sizes:
packs for an output of 3840 x 2160 (the kit's), 2560 x 1440 and 1920 x 1080, each at flow scale 50, 33 and 25 %. Every
pack must be the checked one, byte for byte: its check sum is compared before it can be saved. A pack runs only at its
own size (FGNG refuses another: `lsfg4=` why 6). The 1440p and 1080p packs have not run on a console yet; the page
says so.

| file | what |
| --- | --- |
| `index.html` | the page: choose the DLL, flow scale, save, where the file goes on the console |
| `ngbuilder.js` | reads the DLL as data (PE resources), checks its 32 frame generation shaders against the kit's check sums, refuses any other build; writes the pack as `tools/ngpack.py` does |
| `dxbc2glsl.js` | the kit's `tools/dxbc2glsl.py` in JavaScript, and the disassembly it reads (the kit takes Windows' D3DDisassemble; a browser has none, so the D3D bytecode is read here and printed as Windows prints it) |
| `lsfg4-data.js` | the kit's `data/` folder (which shader goes where, check sums, FGNG's pass graph texts) and the same texts and check sums for 2560 x 1440 and 1920 x 1080, made by `tools/builder/make_data.js` |
| `compilers/` | glslang, spirv-opt and ngsc (opengnm-psbc and Mesa) as WebAssembly, the kit's own compilers (`compilers/README.md`) |

Nothing of Lossless Scaling is in these files.

## How it was checked (on a PC, with the owner's Lossless.dll 3.3.0.0)

- `tools/builder/test_glsl.js`: the GLSL of all 32 shaders, from the DLL, is the kit's, byte for byte (the port on the
  kit's own disassembly, and the disassembly here = Windows' code lines). The same 32 files in Chromium: the same
  check sums.
- `tools/builder/test_pack.js`: the pack writer on the kit's compiled shaders gives all nine checked packs (three sizes,
  flow scale 50, 33, 25); the DLL reader takes the 32 shaders and refuses a changed one, another program and a text
  file.
- The 1440p and 1080p packs: made as the 4K ones were, and checked the same way on a PC: on real frames, every added
  frame of the pack (as FGNG's GPU layer runs it) is the reference's, byte for byte, at each size and flow scale, with
  one and with two added frames.
- `tools/builder/dump_glsl.js` + `tools/builder/e2e_native.sh`: the page's GLSL through the kit's own compilers, then
  the page's pack writer: the three checked packs.
- `tools/builder/test_compilers.js`: the WebAssembly compilers on the kit's GLSL: raw SPIR-V, SPIR-V and `.ngs` of all
  32 shaders byte for byte the kit's.
- The page in Chromium with the DLL: all 32 shaders compiled in about 6 s, and the packs it saves for flow scale 50,
  33 and 25 are the three checked packs.

Without `compilers/` the page checks a DLL and translates its shaders, and says it cannot make the pack.
