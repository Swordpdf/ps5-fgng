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
The row numbers of GRAPHICS_TITLES are those of the whole page, as the DEBUG switch menu_graphics_all = 1 shows it. The
tab itself shows only the rows of GRAPHICS_SHOWN (below), in the same order.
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

# --- which rows the tab shows (the owner's decision of 2026-12-09: only rows usable on a PS5, each with a sane range) ---
# tools/gen_gametab.py turns this into words of the game's own data the loader changes each time it turns the tab on
# (route NG_GT_PRUNE, common/ng_gametab.h). The generator refuses a slot that is in neither table or in both, a hidden
# row with no way to leave the page, a shown row with no title key, a shown row without a range or with more than
# RANGE_STEPS_MAX steps, and a range NG sets without NG's word for it.
#
# Proof, plainly: no code in the dump was found that reads any of these settings (the settings live on the heap), so
# for every row "the PS5 build uses it" is unproven. The rows kept are renderer settings the game ships on PS5 with a
# bound of its own; the rows hidden are PC-only, upscaler choices, rows with no title, or rows whose name is a guess.
# docs/GRAPHICS_TITLES.md lists both, and the console check that would prove or prune each row.
RANGE_STEPS_MAX = 100  # a slider of 0 to 4 in steps of 0.05 has 80; the water resolution rows had 4096

# Shown rows: {pool slot: (widget, lowest, highest, step, who bounds it)}. widget: "level" (a Stepper or slider over a
# list of levels), "list" (a Stepper over a list of its own), "toggle" (Off / On), "float" (a slider). Who bounds it:
# "game" = the game's own bound, read on the console in the row pool (+0x6C min, +0x70 max, +0x74 step) and found in
# the member's attribute getter in the dump; "ng" = NG's word below gives it (GRAPHICS_IMAX or GRAPHICS_ANSWERS).
GRAPHICS_SHOWN = {
    0: ("level", 0, 3, 1, "game"),
    1: ("list", 0, 4, 1, "ng"),       # the game's u32 row reads no bound here: NG answers the u32 bound 0 to 4 (GRAPHICS_ANSWERS)
    3: ("level", 0, 3, 1, "game"),
    5: ("level", 0, 3, 1, "game"),
    7: ("level", 0, 3, 1, "game"),
    8: ("level", 0, 3, 1, "game"),
    9: ("level", 0, 3, 1, "game"),
    10: ("level", 0, 3, 1, "game"),
    11: ("level", 0, 3, 1, "game"),
    12: ("level", 0, 3, 1, "game"),
    13: ("level", 0, 2, 1, "game"),
    14: ("level", 0, 2, 1, "game"),
    15: ("level", 0, 3, 1, "game"),
    16: ("level", 0, 3, 1, "game"),
    17: ("level", 0, 4, 1, "ng"),     # the PS5 holds level 4; the game's bound 3 would lose it after one step down
    18: ("level", 0, 4, 1, "ng"),     # the PS5 holds level 4; the game's bound 2 would lose it after one step down
    20: ("level", 0, 3, 1, "game"),
    21: ("level", 0, 3, 1, "game"),
    22: ("toggle", 0, 1, 1, "game"),
    23: ("level", 0, 3, 1, "game"),
    24: ("level", 0, 3, 1, "game"),
    27: ("level", 1, 2, 1, "game"),
    28: ("float", 0.5, 1.4, 0.1, "game"),
    30: ("level", 0, 3, 1, "game"),
    31: ("float", 0.75, 1.0, 0.05, "game"),
    34: ("toggle", 0, 1, 1, "game"),
    35: ("level", 0, 3, 1, "game"),
    38: ("level", 0, 3, 1, "game"),
    39: ("level", 0, 3, 1, "game"),
    40: ("level", 0, 3, 1, "game"),
    41: ("toggle", 0, 1, 1, "game"),
    42: ("toggle", 0, 1, 1, "game"),
    44: ("level", 0, 3, 1, "game"),
    45: ("level", 0, 2, 1, "game"),
    47: ("level", 0, 2, 1, "game"),
    48: ("toggle", 0, 1, 1, "game"),
    49: ("toggle", 0, 1, 1, "game"),
    50: ("level", 0, 3, 1, "game"),
    52: ("float", 0.0, 4.0, 0.05, "game"),
    53: ("level", 0, 3, 1, "game"),
    54: ("level", 0, 3, 1, "game"),
    55: ("level", 0, 3, 1, "game"),
    56: ("toggle", 0, 1, 1, "game"),
    58: ("float", 0.0, 1.0, 0.1, "game"),
    59: ("level", 0, 3, 1, "game"),
    60: ("level", 0, 3, 1, "game"),
    62: ("level", 0, 3, 1, "game"),
    65: ("toggle", 0, 1, 1, "game"),
    66: ("level", 0, 2, 1, "game"),
    67: ("level", 0, 2, 1, "game"),
    68: ("level", 0, 3, 1, "game"),
    69: ("level", 1, 2, 1, "game"),
    70: ("level", 0, 2, 1, "game"),
    71: ("float", 0.0, 1.0, 0.1, "game"),
    72: ("toggle", 0, 1, 1, "game"),
}

# Hidden rows: {pool slot: why}. "unproven" in the reason marks a row hidden because the proof is thin, not because it
# is known to do nothing: a console probe may bring it back (docs/GRAPHICS_TITLES.md).
GRAPHICS_HIDDEN = {
    2: "frame pacing: the PS5 holds 30, the game's own frame target; no bound, and a change would work against NG's frame pacing",
    4: "unproven: the upscaler's quality; whether the PS5 build reads it is not known",
    6: "unproven: the preset slider that sets the other rows together; whether the PS5 build reads it is not known",
    19: "frame pacing: the PS5 holds 1 (on); the GPU's work order, not a picture setting, and a change may cost frame time",
    25: "unproven: the name is a guess (a sharpness for an upscaler the PS5 does not have)",
    26: "unproven: the upscaler's sharpening; whether the PS5 build reads it is not known",
    29: "unproven: the name is a guess",
    32: "no title (title key 0)",
    33: "no title (title key 0), and the name is a guess",
    36: "no title (title key 0)",
    37: "no title (title key 0), and the name is a guess",
    43: "unproven: the upscaler's mode, 16 options with no names",
    46: "unproven: the name is a guess",
    51: "no title (title key 0)",
    61: "unproven: the name is a guess",
    63: "no title (title key 0), and 4097 steps",
    64: "no title (title key 0), and 4097 steps",
    73: "PC only: the graphics card, no bound",
    74: "PC only: the monitor, no bound",
    75: "frame pacing: triple buffering, how frames wait for the output; a change would work against NG's frame pacing",
    76: "frame pacing: V-Sync, the PS5 holds 2 (likely half rate); no bound, and a change would work against NG's frame pacing",
}

# --- how a row leaves the page or gets its range: the game's own data words (offsets from the game's base) ---
# The member add (0x52C0010) asks a member for its page attribute (word 0xE799360): when the member has one and
# neither of its two u32 equals the page being built, it returns at 0x52C00E8 -> 0x52C2F02 and takes no row. NG
# writes a page id no page has (NOBODY_PAGE_KEY, joaat) where the game has the Graphics page.
NOBODY_PAGE_KEY = "fgng_no_page"
# The page word of a whole structure of the page: [(where, slots)]. 0xAB99520 is the "video" structure's (its
# attribute getter 0x8B1923B reads it, nothing else does): adapter, output, triple buffering, V-Sync.
GRAPHICS_STRUCT_PAGE = [(0xAB99520, (73, 74, 75, 76))]
# A member's own page word (the rows of section 0x9A46CDB1, pool slots 0 to 18, each have one): {slot: where}. Each is
# read only by its member's attribute getter (0x8B1650B, 0x8B1670B, 0x8B168DB).
GRAPHICS_OWN_PAGE = {2: 0xAB98B34, 4: 0xAB98B8C, 6: 0xAB98BEC}
# The slots whose members have their own page word (only these may leave the page by GRAPHICS_OWN_PAGE)
GRAPHICS_OWN_PAGE_SLOTS = range(0, 19)
# A member record's pointer to its attribute object (8 bytes at the record, not aligned; the member add reads it
# through [visit entry] -> [+8] -> [record]): {slot: (record, the game's attribute object, or 0 for none)}. NG points it
# at an object of its own (one per row, code ovr_get in gametab_caves.S) that passes every question on to the game's
# object, except one: the member add's page question (its call returns to GRAPHICS_PAGE_ASK_RET) gets the page id no
# page has, and the row leaves the page. Every other reader (the settings visitors, the descriptor at 0x2CA3820, the
# menu's clamps) gets the game's own answers, so a hidden setting is saved, kept and reset as the game ships it. These
# rows have no page word of their own (the "advancedGraphics" structure).
GRAPHICS_ATTR = {
    19: (0xAB7620B, 0xAB75C68), 25: (0xAB7636B, 0xAB75CA0), 26: (0xAB76397, 0xAB75CA8), 29: (0xAB76426, 0xAB75CC0),
    32: (0xAB76754, 0xAB75D50), 33: (0xAB7678B, 0xAB75D58), 36: (0xAB76872, 0xAB75D80), 37: (0xAB768A9, 0xAB75D88),
    43: (0xAB769DD, 0xAB75DB8), 46: (0xAB76A82, 0xAB75DD0), 51: (0xAB76B74, 0), 61: (0xAB76E29, 0xAB75E60),
    63: (0xAB76E8C, 0xAB75E70), 64: (0xAB76EB8, 0xAB75E78),
}
# Where the member add's call for a member's page returns (call qword ptr [rax + 8] at 0x52C00BD, after mov esi, the
# page word 0xE799360): the only call that gets NG's page answer of a hidden row
GRAPHICS_PAGE_ASK_RET = 0x52C00C0
# The int bound of a level row (attribute word 0xE5606D8, read by the level row's init 0x52ED220): {slot: (where, the
# game's value, NG's value)}
GRAPHICS_IMAX = {17: (0xAB98DA0, 3, 4), 18: (0xAB98DC8, 2, 4)}
# A member that gets NG's answers ahead of its own (its record's pointer, as GRAPHICS_ATTR, to an object of NG's of the
# same kind): the game's u32 row (init 0x52EAD30) reads its bound from the u32 words 0xE5606E8 / 0xE5606F8 / 0xE560708
# and finds none for this member (its getter 0x8B163B0 answers only the int bound 4), so it steps without end. NG
# answers these three words, for every caller; every other question goes on to the game's object (0xAB754B0), so the
# row keeps its page, section, title, list, int bound and the word 0xE799354 as the game ships them.
# {slot: (record, the game's attribute object, {attribute: one u32})}
GRAPHICS_ANSWERS = {
    1: (0xAB75826, 0xAB754B0, {"umin": 0, "umax": 4, "ustep": 1}),
}
# The attribute words NG may answer, by name (the game's words that hold the attributes' names)
ATTRIBUTE_WORDS = {
    "page": 0xE799360, "section": 0xE79935C, "title": 0xE799380, "desc": 0xE799384, "kind": 0xE799350,
    "umin": 0xE5606E8, "umax": 0xE5606F8, "ustep": 0xE560708, "imin": 0xE5606C8, "imax": 0xE5606D8, "istep": 0xE560718,
}
