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
    (   1,  0, 0x6896DE76, "环境光质量", True, "ambientLightingQuality"),
    (   2,  1, 0x19C1AD65, "各向异性过滤", True, "anisotropicFiltering"),
    (   3,  2, 0x1861E5A6, "目标帧率", True, "desiredFPS"),
    (   4,  3, 0x89163EB1, "阴影质量", True, "directionalShadowQuality"),
    (   5,  4, 0x0B25DFCF, "FSR 质量", True, "fsrQuality"),
    (   6,  5, 0x588B587F, "全局光照质量", True, "globalIlluminationQuality"),
    (   7,  6, 0x727FC65C, "画质预设", True, "graphicsQualityPreset"),
    (   8,  7, 0x3E8C994E, "头发质量", True, "hairQuality"),
    (   9,  8, 0x3FD45547, "光照质量", True, "lightingQuality"),
    (  10,  9, 0x82CBA269, "局部阴影质量", True, "localShadowQuality"),
    (  11, 10, 0xB96BDA6D, "镜面质量", True, "mirrorQuality"),
    (  12, 11, 0x544B440F, "粒子质量", True, "particleQuality"),
    (  13, 12, 0xCD676AF6, "反射质量", True, "reflectionQuality"),
    (  14, 13, 0xFA0F3DB5, "次表面散射质量", True, "subsurfaceScatterQuality"),
    (  15, 14, 0x949A6D1E, "TAA", True, "taa"),
    (  16, 15, 0x0F986BB4, "曲面细分质量", True, "tessellation"),
    (  17, 16, 0x78F76ACC, "纹理质量", True, "textureQuality"),
    (  18, 17, 0x893E9ED3, "体积效果质量", True, "volumetricsQuality"),
    (  19, 18, 0xC43D3B9F, "水面质量", True, "waterQuality"),
    (  20, 19, 0xD1CCB6DE, "异步计算", True, "asyncComputeEnabled"),
    (  21, 20, 0x21EA1218, "透明透射质量", True, "alphaTransmission"),
    (  22, 21, 0x328DC9F4, "光线追踪质量", True, "bvhQuality"),
    (  23, 22, 0x29CB2E71, "损伤模型", True, "damageModelsEnabled"),
    (  24, 23, 0xC527C1E7, "贴花质量", True, "decalQuality"),
    (  25, 24, 0x32ACBB73, "深层表面质量", True, "deepsurfaceQuality"),
    (  26, 25, 0x053F8E3B, "DLSS 锐度", False, None),
    (  27, 26, 0x1E97CF85, "FSR 锐化", True, "fsrSharpen"),
    (  28, 27, 0x79FB2767, "毛皮质量", True, "furDisplayQuality"),
    (  29, 28, 0x2AA5ADDA, "草地细节", True, "grassLod"),
    (  30, 29, 0xF77D32F9, "头发着色质量", False, None),
    (  31, 30, 0x8DF88222, "头发物理质量", True, "hairSimulationQuality"),
    (  32, 31, 0xB95FC799, "几何细节", True, "lodScale"),
    (  33, 32, 0x00000000, "纹理流送质量", True, "textureStreamingQuality"),
    (  34, 33, 0x00000000, "采样数", False, None),
    (  35, 34, 0xD6CE6581, "动态模糊", True, "motionBlur"),
    (  36, 35, 0x4D021B51, "粒子光照质量", True, "particleLightingQuality"),
    (  37, 36, 0x00000000, "角色纹理质量上限", True, "pedMaxTextureQuality"),
    (  38, 37, 0x00000000, "玩家纹理质量上限", False, None),
    (  39, 38, 0x601B87D8, "视差遮蔽贴图质量", True, "POMQuality"),
    (  40, 39, 0x1501C237, "光追日照阴影", True, "rtDirectionalShadows"),
    (  41, 40, 0x24E6FD43, "光追局部阴影", True, "rtLocalShadows"),
    (  42, 41, 0x7EB728DD, "光追远景灯光阴影", True, "rtLODLightShadows"),
    (  43, 42, 0x8EF0E277, "光追动态阴影", True, "rtDynamicShadows"),
    (  44, 43, 0x0BF61C5C, "分辨率缩放模式", True, "scalingMode"),
    (  45, 44, 0x75C70485, "体积散射质量", True, "scatteringVolumeQuality"),
    (  46, 45, 0xE0B5F504, "透明阴影质量", True, "shadowAlphaShadowQuality"),
    (  47, 46, 0xE79C3F8F, "接触阴影", False, None),
    (  48, 47, 0x2282ABF1, "草地阴影", True, "shadowGrassShadows"),
    (  49, 48, 0xE0FD16F8, "长阴影", True, "shadowLongShadows"),
    (  50, 49, 0x6834D987, "粒子阴影", True, "shadowParticleShadows"),
    (  51, 50, 0x73C258A0, "柔和阴影", True, "shadowSoftShadows"),
    (  52, 51, 0x00000000, "锐化", True, "sharpenEnabled"),
    (  53, 52, 0x9FC86F40, "TAA 锐化", True, "sharpenIntensity"),
    (  54, 53, 0x9C47EA42, "地形质量", True, "terrainQuality"),
    (  55, 54, 0x0A002F12, "地形阴影质量", True, "terrainShadowQuality"),
    (  56, 55, 0xBA2B2657, "树木质量", True, "treeQuality"),
    (  57, 56, 0xA1783CB0, "树木曲面细分", True, "treeTessellationEnabled"),
    (None, 57, 0x00000000, "远景替身质量", True, "imposterQuality"),
    (  58, 58, 0x479C9364, "载具细节偏移", True, "vehicleLodBias"),
    (  59, 59, 0xAADB87CF, "体积光质量", True, "volumetricsLightingQuality"),
    (  60, 60, 0x8A446CC3, "体积光线步进质量", True, "volumetricsRaymarchQuality"),
    (  61, 61, 0xDAF15DE8, "解锁体积光线步进分辨率", False, None),
    (  62, 62, 0x0BD3A384, "水面光照质量", True, "waterLightingQuality"),
    (  63, 63, 0x00000000, "水面反射水平分辨率", True, "waterReflectionResX"),
    (  64, 64, 0x00000000, "水面反射垂直分辨率", True, "waterReflectionResY"),
    (  65, 65, 0x5E402366, "水面屏幕空间反射", True, "waterReflectionSSR"),
    (  66, 66, 0x24CB1F6C, "水面反射质量", True, "waterReflectionQuality"),
    (  67, 67, 0x3DF56743, "水面折射质量", True, "waterRefractionQuality"),
    (  68, 68, 0xD5C4A187, "水体物理质量", True, "waterSimulationQuality"),
    (  69, 69, 0x4B91C0F1, "水面模拟", True, "waterSurfaceWaveSimQuality"),
    (  70, 70, 0xCA83AA05, "水面曲面细分质量", True, "waterTessellationQuality"),
    (  71, 71, 0xAC7DCA88, "世界高度阴影质量", True, "worldHeightShadowQuality"),
    (  72, 72, 0x978155A1, "地图 MSAA", True, "mapMSAA"),
    (  73, 73, 0xFF7F05DE, "显卡", True, "adapterIndex"),
    (  74, 74, 0x51B058B3, "输出显示器", True, "outputIndex"),
    (  75, 75, 0x43998925, "三重缓冲", True, "tripleBuffered"),
    (  76, 76, 0xFB0E70C2, "垂直同步", True, "vSync"),
]

# Names for the options of the Graphics page's lists that are blank on PS5: {text key: name}. The lists map an option
# to a text key in heap data the game loads at run time (not in the dump). Fill this only from the console probe
# (work/reports/graphics-titles.md section 4: the registry read of the lists 0xFF1C2A78, 0xA24F3F28, 0x5921450D,
# 0x0D2A5170, 0xE5F20A40, 0xA3D5AC32), only with keys the game has no text for. The generator treats them as the
# titles' keys.
# - 0x50A5E9C8, option 3 of the level list 0xFF1C2A78 (the console's registry read, work/reports/listprobe.json): its
#   key is joaat("mo_gfx_ultra"), the game's own name for it. Options 0 to 2 are joaat("mo_cs_low"), "mo_cs_med" and
#   "mo_cs_high", which the console shows as Low, Medium and High. Option 3 has no text on PS5: the console showed
#   Alpha Transmission Quality and Decal Quality at 3 as "4 / 4" with no name (2026-12-10). Options 4 and 5 are
#   joaat("mo_cs_cust") and "mo_cs_spec": keys the game shares with its other menus, so NG leaves them alone.
GRAPHICS_OPTION_TEXTS = {0x50A5E9C8: "极高"}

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
# menu's clamps) gets the game's own answers, so a hidden setting keeps the game's own value and reset. These rows have
# no page word of their own (the "advancedGraphics" structure).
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

# --- FGNG Graphics over a restart (graphics_keep; work/reports/engine/02.md) ---
# The game does not keep these rows' values over a restart on the PS5; NG keeps a changed row in settings.txt as
# gfx_<member name in lower case>=<raw word> and sets it again at each start (loader/gametab.c gfx_*).
# Each shown slot: (offset in the settings root, its member record, the record's type, the record's default: 8 bytes at
# record + 0x24 as the dump has them). Root offsets: the root records 0xAB77B83 (graphics +0x10), 0xAB77BDF
# (advancedGraphics +0x90); member records: the name hash with the field offset 8 bytes before it (graphics-titles.md
# section 2). Type at record + 0x1C: 0 bool (one byte), 6 u32, 7 float, 14 an enum of 4 bytes (subtype 1 at +0x1D).
# The record's default is what the game's own reset of the row writes (0x8C42830 -> 0x19EA20, jump table 0x9D49860):
# type 0 / 6 / 7 read a double at +0x24 (0x84448D0 `c5 fb 10 40 24`, 0x8444FC0 `c4 e1 fb 2c 40 24`), type 14 subtype 1
# the raw u32 at +0x24 (0x84464DE `8b 40 24`, through visitor slot +0x120 0x84464C0). The same value decides whether
# Restore Default is lit (0x8C426B0, the compare visitor 0xA3C0150).
GRAPHICS_KEEP = {
    0: (0x40, 0xAB757EF, 14, "0100000000000000"), 1: (0x44, 0xAB75826, 6, "0000000000000000"),
    3: (0x4C, 0xAB7587E, 14, "0000000000000000"), 5: (0x54, 0xAB758E1, 14, "0000000000000000"),
    7: (0x5C, 0xAB75944, 14, "0000000000000000"), 8: (0x60, 0xAB7597B, 14, "0000000000000000"),
    9: (0x64, 0xAB759B2, 14, "0000000000000000"), 10: (0x68, 0xAB759E9, 14, "0000000000000000"),
    11: (0x6C, 0xAB75A20, 14, "0000000000000000"), 12: (0x70, 0xAB75A57, 14, "0000000000000000"),
    13: (0x74, 0xAB75A8E, 14, "0100000000000000"), 14: (0x78, 0xAB75AC5, 14, "0100000000000000"),
    15: (0x7C, 0xAB75AFC, 14, "0000000000000000"), 16: (0x80, 0xAB75B33, 14, "0000000000000000"),
    17: (0x84, 0xAB75B6A, 14, "0000000000000000"), 18: (0x88, 0xAB75BA1, 14, "0000000000000000"),
    20: (0xA0, 0xAB76237, 14, "0200000000000000"), 21: (0xA4, 0xAB7626E, 14, "0000000000000000"),
    22: (0xA8, 0xAB762A5, 0, "000000000000f03f"), 23: (0xAC, 0xAB762D1, 14, "0200000000000000"),
    24: (0xB4, 0xAB76334, 14, "0200000000000000"), 27: (0xC0, 0xAB763C3, 14, "0100000000000000"),
    28: (0xC4, 0xAB763FA, 7, "000000000000f03f"), 30: (0xCC, 0xAB7645D, 14, "0000000000000000"),
    31: (0xD0, 0xAB76494, 7, "000000000000f03f"), 34: (0x118, 0xAB767B7, 0, "000000000000f03f"),
    35: (0x124, 0xAB7683B, 14, "0000000000000000"), 38: (0x130, 0xAB768E0, 14, "0100000000000000"),
    39: (0x134, 0xAB76917, 14, "0000000000000000"), 40: (0x138, 0xAB7694E, 14, "0000000000000000"),
    41: (0x13C, 0xAB76985, 0, "0000000000000000"), 42: (0x13D, 0xAB769B1, 0, "000000000000f03f"),
    44: (0x144, 0xAB76A14, 14, "0100000000000000"), 45: (0x148, 0xAB76A4B, 14, "0000000000000000"),
    47: (0x150, 0xAB76AAE, 14, "0100000000000000"), 48: (0x154, 0xAB76AE5, 0, "0000000000000000"),
    49: (0x155, 0xAB76B11, 0, "0000000000000000"), 50: (0x158, 0xAB76B3D, 14, "0000000000000000"),
    52: (0x160, 0xAB76BA0, 7, "000000000000f03f"), 53: (0x168, 0xAB76BF8, 14, "0000000000000000"),
    54: (0x16C, 0xAB76C2F, 14, "0100000000000000"), 55: (0x174, 0xAB76C92, 14, "0000000000000000"),
    56: (0x178, 0xAB76CC9, 0, "0000000000000000"), 58: (0x180, 0xAB76D2C, 7, "0000000000000000"),
    59: (0x18C, 0xAB76DBB, 14, "0100000000000000"), 60: (0x190, 0xAB76DF2, 14, "0100000000000000"),
    62: (0x198, 0xAB76E55, 14, "0000000000000000"), 65: (0x1A4, 0xAB76EE4, 0, "000000000000f03f"),
    66: (0x1A8, 0xAB76F10, 14, "0100000000000000"), 67: (0x1AC, 0xAB76F47, 14, "0100000000000000"),
    68: (0x1B0, 0xAB76F7E, 14, "0200000000000000"), 69: (0x1B4, 0xAB76FB5, 14, "0200000000000000"),
    70: (0x1B8, 0xAB76FEC, 14, "0200000000000000"), 71: (0x1C0, 0xAB7705A, 7, "0000000000000000"),
    72: (0x1C4, 0xAB77086, 0, "0000000000000000"),
}
# The rows the game never resets and whose Restore Default stays grey: their member's attribute getter answers the
# word 0xE79938C (the row fill asks it at 0x52CA0DD and lights Restore Default only on no answer; the reset 0x8D4B090
# asks it, return 0x8D4B0BB, and writes nothing on an answer). {slot: the getter, its compare of 0xE79938C}. The other
# shown rows' getters (0x8B17100 and on, the "advancedGraphics" structure) have no such compare.
GRAPHICS_NO_RESET = {
    0: 0x8B162B0, 1: 0x8B163B0, 3: 0x8B165D0, 5: 0x8B16790, 7: 0x8B16940, 8: 0x8B169D0, 9: 0x8B16A60,
    10: 0x8B16AF0, 11: 0x8B16B80, 12: 0x8B16C10, 13: 0x8B16CA0, 14: 0x8B16D30, 15: 0x8B16DC0, 16: 0x8B16E50,
    17: 0x8B16EE0, 18: 0x8B16F70, 20: 0x8B17070,
}
# Root offsets the game applies only inside its device reset (SetSettings 0x6F771C0 -> 0x6F71E00 compares exactly
# these; a change of one goes to the third container and the reset request 0xE3BDD40)
ENGINE_DEFERRED = (
    0x1C, 0x40, 0x44, 0x4C, 0x50, 0x54, 0x5C, 0x64, 0x68, 0x70, 0x74, 0x78, 0xB0, 0xB4, 0x118, 0x124, 0x140, 0x144,
    0x158, 0x168, 0x16C, 0x18C, 0x190, 0x194, 0x198, 0x1A8, 0x1AC, 0x1B0, 0x1EC, 0x1F0, 0x1F4, 0x1F8, 0x1FC, 0x200,
    0x208,
)
# The settings manager M (0x22F8 bytes, constructor 0x3E51A50): the holder W = q[base + holder] (stored at 0x41EC17C),
# M = q[W + 8]. Four containers of 0x6A0 bytes, each with its root at +0x410: C1 the applied one (E1), C2 the pending
# one (E2: the update 0x17519B0 applies it when the request byte is 1 and the deferred byte 0), C3 the deferred one.
# state: d[M + 0x800] == 2 and b[M + 0x804] & 8 = loaded (slot 18, 0x6F79060). Console facts 14 to 17 and 21
# (work/reports/persist/console-facts.md) read all of it on the console.
ENGINE = dict(
    holder=0xE76F510, holder_vt=0xA3D84B8, mgr_vt=0xA3D8378, container_vt=0xA3B20E8, root_vt=0xA3B2128,
    c1=0x808, c2=0xEA8, c3=0x1548, root=0x410, container_bytes=0x6A0, compare_from=0x10,
    state=0x800, bits=0x804, apply=0x22F0, deferred=0x22F3,
    header=0x1C,             # a container word C1 and C2 may differ in after the menu's own apply (console fact 15)
    text_from=0x210, text_to=0x220,  # the root's string (assigned through 0x3B67E0, not copied)
)
# (the device reset's bytes 0xE3BDD40 / 0xE3BDD41 / 0xE38418C are games/gta6/game.c's live places: one owner)
# The game's bytes these rest on, checked before NG writes anything into the manager
ENGINE_PROOFS = [
    (0x17519DE, "80bbf022000001"),   # cmp byte [rbx + 0x22F0], 1: the update reads the request byte
    (0x1751A1A, "488db3a80e0000"),   # lea rsi, [rbx + 0xEA8]: and applies C2
    (0x6F772D5, "c683f022000001"),   # mov byte [rbx + 0x22F0], 1: SetSettings' immediate path
    (0x41EC17C, "4889058d33580a"),   # mov [rip -> 0xE76F510], rax: the holder
]
# Which values the game starts with: its defaults fill 0x3F71D00 reads the console's Pro flag at 0x3F71EDE
# (`8a 05 <rel32>`: mov al, [rip -> 0xE0E7650]), and the PS5 preset (VI-Patch's, built in as ps5-preset and
# ps5-preset-taa, games/gta6/patches_gen.c) moves that read to the byte 0x9C96BD8. (where, the game's rel32, the
# preset's). The lines kept carry the one their last start had (gfx__ps5preset): a start with the other keeps them and
# applies them (a line is the player's value, which the game's apply takes the same either way)
ENGINE_PRESET = (0x3F71EE0, "6c57170a", "f44cd205")

# --- descriptions for the shown rows (docs/GRAPHICS_TITLES.md "Descriptions") ---
# {slot: (the row's description key, 0 = the member has none, its text)}. Keys: the attribute word 0xE799384 of each
# member (row + 0x20, 0x52C9FAF..0x52C9FC2: the row fill asks the member's attribute object for it and reads a u32;
# work/reports/graphics-titles.md; every key checked against its getter in the dump). The game's PS5 text data has no
# text under these keys, so the description panel was empty: NG's text hook answers them from a second key list in
# NG's menu block (docs/ARCHITECTURE.md). A member without a key (GRAPHICS_DESC_ATTR) gets NG's key
# joaat("fgng_gdesc_" + its member name in lower case). The panel shows about 3 lines of 45 characters: each text,
# then GRAPHICS_DESC_KEPT, then GRAPHICS_DESC_RESTORE on the rows the game resets or GRAPHICS_DESC_BY_HAND on the rows
# it never resets (GRAPHICS_NO_RESET: Restore Default stays grey there, the owner's decision of 2026-12-10; the way back
# there is FGNG Settings' row Forget Graphics Changes, which forgets every kept row, or the row stepped by hand).
# Plain sentences of what each row changes, and on the quality levels of shadows, global illumination, hair, ray
# tracing, volumetrics and reflections that a higher one costs more GPU time, where the panel has room (by their nature,
# not measured on the PS5; a tester's game kept crashing after Global Illumination and Hair were raised, beta5 B5-31,
# cause not known). A row whose effect NG does not know from the game says only that it is the game's own.
GRAPHICS_DESCS = {
    0: (0x0651dd7e, '阴影区域的间接光照质量。'),
    1: (0xbc823ad0, '斜视表面时的纹理清晰度。'),
    3: (0x713dc7eb, '阳光投射的阴影细节。调高会增加 GPU 负担。'),
    5: (0x1c34418e, '物体间的反弹光照质量。调高会增加 GPU 负担。'),
    7: (0x5c7bb3e9, '头发细节。调高会增加 GPU 负担。'),
    8: (0x4c716b1d, "场景光照质量。"),
    9: (0x2fe9195e, '灯具投射的阴影细节。调高会增加 GPU 负担。'),
    10: (0x104ac344, '镜中的反射细节。'),
    11: (0x965f44b5, '烟雾、火花等粒子细节。'),
    12: (0xe8f5471e, '物体表面的反射细节。'),
    13: (0x4e4c6a04, '光线在皮肤等材质内的散射效果。'),
    14: (0x9016bdb5, '时间抗锯齿可平滑画面边缘。'),
    15: (0x9e79b35c, '增加近处物体表面细节。'),
    16: (0xf3ad0f6f, '纹理精细程度。'),
    17: (0x3591e44e, '雾气与光束质量。调高会增加 GPU 负担。'),
    18: (0x0026e7f8, '水面细节。'),
    20: (0x00000000, "光线穿透薄物体的效果。"),
    21: (0xcb87dff1, '光追场景细节。'),
    22: (0xa16c8c72, '车辆与物体的损伤模型。'),
    23: (0xdbb50da8, '表面贴花的细节。'),
    24: (0x0406ae28, "游戏原生选项，具体效果待确认。"),
    27: (0xbed60833, '动物毛皮细节。'),
    28: (0xee794b6c, '草地保持完整细节的距离。'),
    30: (0x4cad0abe, '头发运动的真实程度。'),
    31: (0x3a79f82a, '物体保持完整细节的距离。'),
    34: (0xbe0d49f4, "游戏自带的动态模糊效果。"),
    35: (0x17ff61df, '烟雾等粒子的光照质量。'),
    38: (0x58c6a7b7, '为平坦表面添加凹凸深度感。'),
    39: (0x00000000, '阳光产生的光追阴影质量。'),
    40: (0x00000000, '局部光源产生的光追阴影质量。'),
    41: (0x00000000, '远处光源的光追阴影。'),
    42: (0x00000000, '移动物体的光追阴影。'),
    44: (0xd1968c6c, '光线在雾中的散射质量。'),
    45: (0xaa793d00, '半透明物体的阴影。'),
    47: (0xaf06fc15, '草地投射的阴影。'),
    48: (0x29c39892, '太阳较低时延长阴影。'),
    49: (0x41f72f8c, '烟雾等粒子投射的阴影。'),
    50: (0xb5203db4, '阴影边缘的柔和程度。'),
    52: (0xd8227d6b, '时间抗锯齿后的锐化强度。'),
    53: (0x6abac474, '地面细节。'),
    54: (0xdb358169, '地面阴影细节。'),
    55: (0xffeb863e, '树木细节。'),
    56: (0x24682e0b, '增加树木几何细节。'),
    58: (0x4cc0bc67, '车辆保持完整细节的距离。'),
    59: (0x06127053, '雾中的光照质量。'),
    60: (0xd68324f2, '雾和光束的计算精度。'),
    62: (0x70a9f115, '水面光照质量。'),
    65: (0xd51762c0, '水面上对屏幕可见物体的反射。'),
    66: (0x4d14a412, '水面反射细节。调高会增加 GPU 负担。'),
    67: (0xcf769761, '透过水体观察时的折射效果。'),
    68: (0xa7f09a54, '水体运动的真实程度。'),
    69: (0x0e57fd01, '水面波浪细节。'),
    70: (0x8956da84, '增加水面几何细节。'),
    71: (0x7444526c, '大范围场景阴影的质量。'),
    72: (0x8d01bf56, "游戏原生选项，具体效果待确认。"),
}
GRAPHICS_DESC_KEPT = "重启后保留。"
GRAPHICS_DESC_RESTORE = "恢复默认值可还原到启动时的设置。"
GRAPHICS_DESC_BY_HAND = "可用重置画质设置撤销。"
# The shown rows whose member has no description key: {slot: (its member record, the game's attribute object)}. Their
# getters answer no word 0xE799384 (alphaTransmission 0x8B17070: the int bounds, the reset question, the title;
# rtDirectionalShadows 0x8B17CB0 and rtLocalShadows 0x8B17CF0: the int bounds, the title; rtLODLightShadows 0x8B17D40
# and rtDynamicShadows 0x8B17D60: the title), so the row's description key stays 0 and no text can be answered. NG
# points the record at an attribute object of its own (as GRAPHICS_ANSWERS) that answers that word, for every caller,
# with NG's key; every other question goes on to the game's object. Record and object: the 8 bytes at the record in
# the dump, less the dump's base 0x400000
GRAPHICS_DESC_ATTR = {
    20: (0xAB76237, 0xAB75C70), 39: (0xAB76917, 0xAB75D98), 40: (0xAB7694E, 0xAB75DA0), 41: (0xAB76985, 0xAB75DA8),
    42: (0xAB769B1, 0xAB75DB0),
}
GRAPHICS_DESC_KEY_SEED = "fgng_gdesc_"
