# Titles of the tab "FGNG Graphics"

The tab "FGNG Graphics" shows the game's own Graphics page, which has no tab on PS5. On the console (2026-12-09) all
76 rows came up with a blank title: the game's PS5 text data has no text under their title keys. NG's text hook
answers those keys with English titles, from `games/gta6/graphics_titles.py`.

## How NG answers them

- Each row of the page holds its title key (row +0x1C, filled from the member's title attribute). The keys were read
  from the game's row pool on the console with the tab open; the names behind them were found by reversing their
  hashes against the game's own names (NG's own reading, not VI-Patch's; that +0x1C is the title follows VI-Patch's
  field table in `games/gta6/gametab_vipatch.py`, and NG's own rows show their titles through it).
- `tools/gen_gametab.py` puts these titles into the same text data as FGNG's own texts, in the game's free image
  data. The text piece checks every key the game asks for before the game's own lookup, so NG answers only the
  keys of the table and passes every other key on, unchanged.
- The generator refuses a title key twice, a key 0, and a key equal to any other key NG answers (FGNG's own, a
  borrowed list's, the menu block's run). It does not answer the rows' description keys: they were not seen blank.
- The cost per text lookup of the game: the image's keys (FGNG's and these, 119) are one list, lowest key first,
  padded to 128; the text piece finds a key by bisection in 7 steps. A key that is not NG's takes at most 34
  instructions before the game's own lookup, one of NG's at most 30. Before this change the piece scanned FGNG's 50
  keys one at a time (5 instructions a key, about 264 for a key that is not NG's); a scan of all 119 would take
  about 610. The test `tests/host/gametab_gen_test.py` runs the piece on its own bytes and counts them.
- Room: the image places keep 1524 bytes free after this change (4, 224 and 1296 in the three places). More texts
  (option names) go into NG's menu block if they do not fit.

## Guessed titles

Six rows have no name proven by a hash. Their titles are guesses from the neighbouring members (which are nearly in
alphabetical order), the type, the range and the RDR2 PC settings of the same family. NG shows them anyway (a guess
is better than a blank row), except where the key is 0:

| Row | Slot | Title | Basis |
|---|---|---|---|
| 26 | 25 | DLSS Sharpness | a float 0..1 between deepsurfaceQuality and fsrSharpen; weak: PS5 has no DLSS |
| 30 | 29 | Hair Shading Quality | a level 0..3 between grassLod and hairSimulationQuality |
| 34 | 33 | Sample Count | an int 0..8 (2 on PS5) beside textureStreamingQuality; key 0, not shown |
| 38 | 37 | Player Max Texture Quality | a level 0..3 after pedMaxTextureQuality; key 0, not shown |
| 47 | 46 | Contact Shadows | an on/off among the shadow members, before shadowGrassShadows |
| 61 | 61 | Unlocked Volumetric Raymarch Resolution | an on/off after volumetricsRaymarchQuality (the RDR2 name there) |

Row 26's title is the weakest. The way to prove any of them on the console: step the row and watch what changes on
screen.

## Rows NG cannot name

Seven rows on screen have title key 0 (their members have no title attribute): rows 33, 34, 37, 38, 52, 63 and 64
(slots 32, 33, 36, 37, 51, 63, 64). Key 0 is what the game asks for every empty text, so NG cannot answer it: these
rows stay blank. Not built (nothing proves it shows, and it writes the game's heap while the page is on screen):
writing a key of NG's into row +0x1C after each build of the Graphics page. The console probe that would decide it:
with the tab open, write a known key (for example the key of row 1's title) into one blank row's +0x1C and see whether
the title appears, at once or after the page is built again.

## Option names

Some options on the page show no name. The option lists map an option to a text key in heap data the game loads at
run time, so the keys are not known yet, and nothing is answered for them. `GRAPHICS_OPTION_TEXTS` in
`games/gta6/graphics_titles.py` takes {text key: name} once the console probe has read the lists 0xFF1C2A78 (the
level list: Low, Medium, High, Ultra, and a fifth level two rows use), 0xA24F3F28 (anisotropic filtering),
0x5921450D (FSR quality), 0x0D2A5170, 0xE5F20A40 (resolution scale) and 0xA3D5AC32 (V-Sync), and has tested each
key against the game's text. Only keys with no text of the game's go in.

## Every row

On-screen order is the pool's order less the hidden row (a strong guess: the page build was not traced). "proven" is
a name found by its hash; the title key's own string was found too for most of them (for example
`gfx_amblightingq`).

| Row | Slot | Title | Basis | Member | Title key | NG shows it |
|---|---|---|---|---|---|---|
| 1 | 0 | Ambient Lighting Quality | proven | ambientLightingQuality | 0x6896de76 | yes |
| 2 | 1 | Anisotropic Filtering | proven | anisotropicFiltering | 0x19c1ad65 | yes |
| 3 | 2 | Target Frame Rate | proven | desiredFPS | 0x1861e5a6 | yes |
| 4 | 3 | Shadow Quality | proven | directionalShadowQuality | 0x89163eb1 | yes |
| 5 | 4 | FSR Quality | proven | fsrQuality | 0x0b25dfcf | yes |
| 6 | 5 | Global Illumination Quality | proven | globalIlluminationQuality | 0x588b587f | yes |
| 7 | 6 | Quality Preset Level | proven | graphicsQualityPreset | 0x727fc65c | yes |
| 8 | 7 | Hair Quality | proven | hairQuality | 0x3e8c994e | yes |
| 9 | 8 | Lighting Quality | proven | lightingQuality | 0x3fd45547 | yes |
| 10 | 9 | Local Shadow Quality | proven | localShadowQuality | 0x82cba269 | yes |
| 11 | 10 | Mirror Quality | proven | mirrorQuality | 0xb96bda6d | yes |
| 12 | 11 | Particle Quality | proven | particleQuality | 0x544b440f | yes |
| 13 | 12 | Reflection Quality | proven | reflectionQuality | 0xcd676af6 | yes |
| 14 | 13 | Subsurface Scattering Quality | proven | subsurfaceScatterQuality | 0xfa0f3db5 | yes |
| 15 | 14 | TAA | proven | taa | 0x949a6d1e | yes |
| 16 | 15 | Tessellation Quality | proven | tessellation | 0x0f986bb4 | yes |
| 17 | 16 | Texture Quality | proven | textureQuality | 0x78f76acc | yes |
| 18 | 17 | Volumetrics Quality | proven | volumetricsQuality | 0x893e9ed3 | yes |
| 19 | 18 | Water Quality | proven | waterQuality | 0xc43d3b9f | yes |
| 20 | 19 | Asynchronous Compute | proven | asyncComputeEnabled | 0xd1ccb6de | yes |
| 21 | 20 | Alpha Transmission Quality | proven | alphaTransmission | 0x21ea1218 | yes |
| 22 | 21 | Ray Tracing Quality | proven | bvhQuality | 0x328dc9f4 | yes |
| 23 | 22 | Damage Models | proven | damageModelsEnabled | 0x29cb2e71 | yes |
| 24 | 23 | Decal Quality | proven | decalQuality | 0xc527c1e7 | yes |
| 25 | 24 | Deep Surface Quality | proven | deepsurfaceQuality | 0x32acbb73 | yes |
| 26 | 25 | DLSS Sharpness | GUESS | ? | 0x053f8e3b | yes |
| 27 | 26 | FSR Sharpening | proven | fsrSharpen | 0x1e97cf85 | yes |
| 28 | 27 | Fur Quality | proven | furDisplayQuality | 0x79fb2767 | yes |
| 29 | 28 | Grass Level of Detail | proven | grassLod | 0x2aa5adda | yes |
| 30 | 29 | Hair Shading Quality | GUESS | ? | 0xf77d32f9 | yes |
| 31 | 30 | Hair Physics Quality | proven | hairSimulationQuality | 0x8df88222 | yes |
| 32 | 31 | Geometry Level of Detail | proven | lodScale | 0xb95fc799 | yes |
| 33 | 32 | Texture Streaming Quality | proven | textureStreamingQuality | 0x00000000 | no (key 0) |
| 34 | 33 | Sample Count | GUESS | ? | 0x00000000 | no (key 0) |
| 35 | 34 | Motion Blur | proven | motionBlur | 0xd6ce6581 | yes |
| 36 | 35 | Particle Lighting Quality | proven | particleLightingQuality | 0x4d021b51 | yes |
| 37 | 36 | Character Max Texture Quality | proven | pedMaxTextureQuality | 0x00000000 | no (key 0) |
| 38 | 37 | Player Max Texture Quality | GUESS | ? | 0x00000000 | no (key 0) |
| 39 | 38 | Parallax Occlusion Mapping Quality | proven | POMQuality | 0x601b87d8 | yes |
| 40 | 39 | Ray-Traced Sun Shadows | proven | rtDirectionalShadows | 0x1501c237 | yes |
| 41 | 40 | Ray-Traced Local Shadows | proven | rtLocalShadows | 0x24e6fd43 | yes |
| 42 | 41 | Ray-Traced LOD Light Shadows | proven | rtLODLightShadows | 0x7eb728dd | yes |
| 43 | 42 | Ray-Traced Dynamic Shadows | proven | rtDynamicShadows | 0x8ef0e277 | yes |
| 44 | 43 | Resolution Scale Mode | proven | scalingMode | 0x0bf61c5c | yes |
| 45 | 44 | Scattering Volume Quality | proven | scatteringVolumeQuality | 0x75c70485 | yes |
| 46 | 45 | Alpha Shadow Quality | proven | shadowAlphaShadowQuality | 0xe0b5f504 | yes |
| 47 | 46 | Contact Shadows | GUESS | ? | 0xe79c3f8f | yes |
| 48 | 47 | Grass Shadows | proven | shadowGrassShadows | 0x2282abf1 | yes |
| 49 | 48 | Long Shadows | proven | shadowLongShadows | 0xe0fd16f8 | yes |
| 50 | 49 | Particle Shadows | proven | shadowParticleShadows | 0x6834d987 | yes |
| 51 | 50 | Soft Shadows | proven | shadowSoftShadows | 0x73c258a0 | yes |
| 52 | 51 | Sharpening | proven | sharpenEnabled | 0x00000000 | no (key 0) |
| 53 | 52 | TAA Sharpening | proven | sharpenIntensity | 0x9fc86f40 | yes |
| 54 | 53 | Terrain Quality | proven | terrainQuality | 0x9c47ea42 | yes |
| 55 | 54 | Terrain Shadow Quality | proven | terrainShadowQuality | 0x0a002f12 | yes |
| 56 | 55 | Tree Quality | proven | treeQuality | 0xba2b2657 | yes |
| 57 | 56 | Tree Tessellation | proven | treeTessellationEnabled | 0xa1783cb0 | yes |
| hidden | 57 | Imposter Quality | proven | imposterQuality | 0x00000000 | hidden by the game |
| 58 | 58 | Vehicle LOD Bias | proven | vehicleLodBias | 0x479c9364 | yes |
| 59 | 59 | Volumetric Lighting Quality | proven | volumetricsLightingQuality | 0xaadb87cf | yes |
| 60 | 60 | Volumetric Raymarch Quality | proven | volumetricsRaymarchQuality | 0x8a446cc3 | yes |
| 61 | 61 | Unlocked Volumetric Raymarch Resolution | GUESS | ? | 0xdaf15de8 | yes |
| 62 | 62 | Water Lighting Quality | proven | waterLightingQuality | 0x0bd3a384 | yes |
| 63 | 63 | Water Reflection Resolution X | proven | waterReflectionResX | 0x00000000 | no (key 0) |
| 64 | 64 | Water Reflection Resolution Y | proven | waterReflectionResY | 0x00000000 | no (key 0) |
| 65 | 65 | Water Screen-Space Reflections | proven | waterReflectionSSR | 0x5e402366 | yes |
| 66 | 66 | Water Reflection Quality | proven | waterReflectionQuality | 0x24cb1f6c | yes |
| 67 | 67 | Water Refraction Quality | proven | waterRefractionQuality | 0x3df56743 | yes |
| 68 | 68 | Water Physics Quality | proven | waterSimulationQuality | 0xd5c4a187 | yes |
| 69 | 69 | Water Surface Simulation | proven | waterSurfaceWaveSimQuality | 0x4b91c0f1 | yes |
| 70 | 70 | Water Tessellation Quality | proven | waterTessellationQuality | 0xca83aa05 | yes |
| 71 | 71 | World Height Shadow Quality | proven | worldHeightShadowQuality | 0xac7dca88 | yes |
| 72 | 72 | Map MSAA | proven | mapMSAA | 0x978155a1 | yes |
| 73 | 73 | Graphics Adapter | proven | adapterIndex | 0xff7f05de | yes |
| 74 | 74 | Output Monitor | proven | outputIndex | 0x51b058b3 | yes |
| 75 | 75 | Triple Buffering | proven | tripleBuffered | 0x43998925 | yes |
| 76 | 76 | V-Sync | proven | vSync | 0xfb0e70c2 | yes |
