"""games/gta6/graphics_titles.py - titles for the rows of the tab "FGNG Graphics" in GTA VI 01.002.001
(tools/gen_gametab.py).

The tab shows the game's own Graphics page, which has no tab on PS5. On the console (2026-12-09) all 76 rows came
up with a blank title: the game's PS5 text data has no text under their title keys. NG's text hook answers those
keys with the titles below. It answers only the keys of this table that are not 0, and the generator refuses one
that equals any other key NG answers (its own, a borrowed list's, the menu block's run) or a key twice.

NG's own reading, not VI-Patch's: the row pool read on the console with the tab open (240 rows of 0x90 bytes, 77 in
use), the game's member records and attribute getters in the dump, and joaat reversal of the names
(work/reports/graphics-titles.md, with its verification). One fact comes from VI-Patch's field table
(games/gta6/gametab_vipatch.py FIELDS, derived from VI-Patch by ZiZc3): the row word at +0x1C is filled from the
attribute word 0xE799380, which that table names the title. NG's own rows use that word as their title and show it.

Columns: the row on screen (1 = the top row; None = the row the game hides), the row's slot in the game's row pool,
its title key (row +0x1C; 0 = the member has no title attribute), the English title, proven, the member's name.
- proven True: the member's name (and for most rows the title key's own string, such as "gfx_amblightingq") was
  found by its hash; the title follows from that name. proven False: a GUESS from the neighbours, type and range
  (docs/GRAPHICS_TITLES.md lists them). A guessed title is still shown: it is better than a blank one.
- A row whose key is 0 cannot be answered through a key (key 0 is every empty lookup): it stays blank. The title is
  kept here for the docs and for a later fix (docs/GRAPHICS_TITLES.md, "Rows NG cannot name").
- A row with a key and no title (none now) gets "Graphics setting N", N its row on screen.
The order on screen is the pool's order less the hidden row: a strong GUESS (the page build code was not traced).
"""

# (row on screen, pool slot, title key, title, proven, member name)
GRAPHICS_TITLES = [
    (   1,  0, 0x6896DE76, "Ambient Lighting Quality", True, "ambientLightingQuality"),
    (   2,  1, 0x19C1AD65, "Anisotropic Filtering", True, "anisotropicFiltering"),
    (   3,  2, 0x1861E5A6, "Target Frame Rate", True, "desiredFPS"),
    (   4,  3, 0x89163EB1, "Shadow Quality", True, "directionalShadowQuality"),
    (   5,  4, 0x0B25DFCF, "FSR Quality", True, "fsrQuality"),
    (   6,  5, 0x588B587F, "Global Illumination Quality", True, "globalIlluminationQuality"),
    (   7,  6, 0x727FC65C, "Quality Preset Level", True, "graphicsQualityPreset"),
    (   8,  7, 0x3E8C994E, "Hair Quality", True, "hairQuality"),
    (   9,  8, 0x3FD45547, "Lighting Quality", True, "lightingQuality"),
    (  10,  9, 0x82CBA269, "Local Shadow Quality", True, "localShadowQuality"),
    (  11, 10, 0xB96BDA6D, "Mirror Quality", True, "mirrorQuality"),
    (  12, 11, 0x544B440F, "Particle Quality", True, "particleQuality"),
    (  13, 12, 0xCD676AF6, "Reflection Quality", True, "reflectionQuality"),
    (  14, 13, 0xFA0F3DB5, "Subsurface Scattering Quality", True, "subsurfaceScatterQuality"),
    (  15, 14, 0x949A6D1E, "TAA", True, "taa"),
    (  16, 15, 0x0F986BB4, "Tessellation Quality", True, "tessellation"),
    (  17, 16, 0x78F76ACC, "Texture Quality", True, "textureQuality"),
    (  18, 17, 0x893E9ED3, "Volumetrics Quality", True, "volumetricsQuality"),
    (  19, 18, 0xC43D3B9F, "Water Quality", True, "waterQuality"),
    (  20, 19, 0xD1CCB6DE, "Asynchronous Compute", True, "asyncComputeEnabled"),
    (  21, 20, 0x21EA1218, "Alpha Transmission Quality", True, "alphaTransmission"),
    (  22, 21, 0x328DC9F4, "Ray Tracing Quality", True, "bvhQuality"),
    (  23, 22, 0x29CB2E71, "Damage Models", True, "damageModelsEnabled"),
    (  24, 23, 0xC527C1E7, "Decal Quality", True, "decalQuality"),
    (  25, 24, 0x32ACBB73, "Deep Surface Quality", True, "deepsurfaceQuality"),
    (  26, 25, 0x053F8E3B, "DLSS Sharpness", False, None),
    (  27, 26, 0x1E97CF85, "FSR Sharpening", True, "fsrSharpen"),
    (  28, 27, 0x79FB2767, "Fur Quality", True, "furDisplayQuality"),
    (  29, 28, 0x2AA5ADDA, "Grass Level of Detail", True, "grassLod"),
    (  30, 29, 0xF77D32F9, "Hair Shading Quality", False, None),
    (  31, 30, 0x8DF88222, "Hair Physics Quality", True, "hairSimulationQuality"),
    (  32, 31, 0xB95FC799, "Geometry Level of Detail", True, "lodScale"),
    (  33, 32, 0x00000000, "Texture Streaming Quality", True, "textureStreamingQuality"),
    (  34, 33, 0x00000000, "Sample Count", False, None),
    (  35, 34, 0xD6CE6581, "Motion Blur", True, "motionBlur"),
    (  36, 35, 0x4D021B51, "Particle Lighting Quality", True, "particleLightingQuality"),
    (  37, 36, 0x00000000, "Character Max Texture Quality", True, "pedMaxTextureQuality"),
    (  38, 37, 0x00000000, "Player Max Texture Quality", False, None),
    (  39, 38, 0x601B87D8, "Parallax Occlusion Mapping Quality", True, "POMQuality"),
    (  40, 39, 0x1501C237, "Ray-Traced Sun Shadows", True, "rtDirectionalShadows"),
    (  41, 40, 0x24E6FD43, "Ray-Traced Local Shadows", True, "rtLocalShadows"),
    (  42, 41, 0x7EB728DD, "Ray-Traced LOD Light Shadows", True, "rtLODLightShadows"),
    (  43, 42, 0x8EF0E277, "Ray-Traced Dynamic Shadows", True, "rtDynamicShadows"),
    (  44, 43, 0x0BF61C5C, "Resolution Scale Mode", True, "scalingMode"),
    (  45, 44, 0x75C70485, "Scattering Volume Quality", True, "scatteringVolumeQuality"),
    (  46, 45, 0xE0B5F504, "Alpha Shadow Quality", True, "shadowAlphaShadowQuality"),
    (  47, 46, 0xE79C3F8F, "Contact Shadows", False, None),
    (  48, 47, 0x2282ABF1, "Grass Shadows", True, "shadowGrassShadows"),
    (  49, 48, 0xE0FD16F8, "Long Shadows", True, "shadowLongShadows"),
    (  50, 49, 0x6834D987, "Particle Shadows", True, "shadowParticleShadows"),
    (  51, 50, 0x73C258A0, "Soft Shadows", True, "shadowSoftShadows"),
    (  52, 51, 0x00000000, "Sharpening", True, "sharpenEnabled"),
    (  53, 52, 0x9FC86F40, "TAA Sharpening", True, "sharpenIntensity"),
    (  54, 53, 0x9C47EA42, "Terrain Quality", True, "terrainQuality"),
    (  55, 54, 0x0A002F12, "Terrain Shadow Quality", True, "terrainShadowQuality"),
    (  56, 55, 0xBA2B2657, "Tree Quality", True, "treeQuality"),
    (  57, 56, 0xA1783CB0, "Tree Tessellation", True, "treeTessellationEnabled"),
    (None, 57, 0x00000000, "Imposter Quality", True, "imposterQuality"),
    (  58, 58, 0x479C9364, "Vehicle LOD Bias", True, "vehicleLodBias"),
    (  59, 59, 0xAADB87CF, "Volumetric Lighting Quality", True, "volumetricsLightingQuality"),
    (  60, 60, 0x8A446CC3, "Volumetric Raymarch Quality", True, "volumetricsRaymarchQuality"),
    (  61, 61, 0xDAF15DE8, "Unlocked Volumetric Raymarch Resolution", False, None),
    (  62, 62, 0x0BD3A384, "Water Lighting Quality", True, "waterLightingQuality"),
    (  63, 63, 0x00000000, "Water Reflection Resolution X", True, "waterReflectionResX"),
    (  64, 64, 0x00000000, "Water Reflection Resolution Y", True, "waterReflectionResY"),
    (  65, 65, 0x5E402366, "Water Screen-Space Reflections", True, "waterReflectionSSR"),
    (  66, 66, 0x24CB1F6C, "Water Reflection Quality", True, "waterReflectionQuality"),
    (  67, 67, 0x3DF56743, "Water Refraction Quality", True, "waterRefractionQuality"),
    (  68, 68, 0xD5C4A187, "Water Physics Quality", True, "waterSimulationQuality"),
    (  69, 69, 0x4B91C0F1, "Water Surface Simulation", True, "waterSurfaceWaveSimQuality"),
    (  70, 70, 0xCA83AA05, "Water Tessellation Quality", True, "waterTessellationQuality"),
    (  71, 71, 0xAC7DCA88, "World Height Shadow Quality", True, "worldHeightShadowQuality"),
    (  72, 72, 0x978155A1, "Map MSAA", True, "mapMSAA"),
    (  73, 73, 0xFF7F05DE, "Graphics Adapter", True, "adapterIndex"),
    (  74, 74, 0x51B058B3, "Output Monitor", True, "outputIndex"),
    (  75, 75, 0x43998925, "Triple Buffering", True, "tripleBuffered"),
    (  76, 76, 0xFB0E70C2, "V-Sync", True, "vSync"),
]

# Names for the options of the Graphics page's lists that are blank on PS5: {text key: name}. The lists map an option
# to a text key in heap data the game loads at run time (not in the dump), so no key is known yet. Fill this only
# from the console probe (work/reports/graphics-titles.md section 4: the registry read of the lists 0xFF1C2A78,
# 0xA24F3F28, 0x5921450D, 0x0D2A5170, 0xE5F20A40, 0xA3D5AC32, then each option's key tested against the game's text),
# only with keys the game has no text for. The generator treats them as the titles' keys.
GRAPHICS_OPTION_TEXTS = {}
