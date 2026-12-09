"""games/gta6/gametab.py - where FGNG's rows of the game's Settings menu live in GTA VI 01.002.001 (tools/gen_gametab.py).

NG's own choices, and what NG's own reading of the game's code (a memory dump of 01.002.001, read only) showed.
Every place is checked all zero at each start before anything is written (loader/gametab.c); the code's place in
the code padding is found at each start (loader/place.c), clear of NG's own pieces and of other mods' places.
"""

TITLE_ID = "PPSA38500"
VERSION = "01.002.001"

# read only for the game: the tail of the segment that ends before 0x9EC96D0, zero to its page end 0x9ECC000 (zero
# in the dump and read zero on the console). Not NG's field of view word 0x9EC9F08 (a built-in patch line), not
# 0x9ECB800..0x9ECBAF0 (not read on the console). VI-Patch's "Unlock hidden settings" keeps its own tab here too; it
# and NG cannot run together (NG's shared block), so NG stands aside when it sees it (loader/gametab.c)
DATA = [(0x9EC96D0, 0x9EC9F00), (0x9EC9F10, 0x9ECB800), (0x9ECBAF0, 0x9ECC000)]

# writable: the tail of the game's .bss (it ends at 0xE7C54E8; the last non-zero byte seen is 0xE7C54DB), zero to
# 0xE7C6000 at the title screen and in the world with the pause menu open; no instruction of the game names it. Not
# VI-Patch's places (0xE7C5500..0xE7C5518, 0xE7C5600..0xE7C56D0), not ps5-mvfg's block (0xE7C6000..), not NG's
# shared block (0xE7C7000..)
BSS = [(0xE7C5520, 0xE7C5600), (0xE7C56D0, 0xE7C6000)]

# code: anywhere in the game's code padding (game.c pad_lo..pad_hi); this is only where the generator makes the
# bytes, the loader moves them to the place it finds
CODE_ORIGIN = 0x8F69300

# --- the layout the owner chose: the name shown is "FGNG", the rows are one section "FGNG Settings" ---
TAB_TITLE = "FGNG"
TAB_NAME = "fgng"
SECTION_TITLE = "FGNG Settings"
PAGE_KEY = "fgng_page"           # FGNG's own tab: a page id of its own (joaat), as VI-Patch's working tab has one
ROW_ORDER_FIRST = 0x3C8          # counting down: rows show in table order (a section sorts its rows largest first)

# --- what NG read in the game's code (the dump; addresses are offsets from the base) ---
# The settings pages, by the page-id-to-name switch at 0x8310280: Display is the tab that holds the picture settings
# on PS5 (the "GraphicsSetting" page 0x7A62CA2D has no tab on PS5). The DEBUG switch menu_page = 1 puts FGNG's rows
# there instead of into a tab of their own: not proven on the screen yet (the tab titles are in heap data)
DISPLAY_PAGE = 0x8CB118F1
# every page id the game has (the same switch, and the two pages without a tab): FGNG's own must be none of them
GAME_PAGES = [0x7A62CA2D, 0x8CB118F1, 0xBD09C566, 0xE1FAE40B, 0xB2A81841, 0x1B243ADF, 0xB86613FF, 0x5926D505,
              0x85556C49, 0x8AD58210, 0xEA7B6536]
# A section is born from its rows' section attribute {key, order}; the page build (0x52BEE60) sorts sections by
# order, unsigned, largest first (0x52C2F70, inferred from the sort's compares). The largest under either sign reading
SECTION_ORDER = 0x7FFFFFFF
# The member add (0x52C0010) keeps two stacks at the context's +0 and +8 (count at +0x80 of the first, at +0x10 of
# the second); it pushes only for a member without a page attribute (0x52C2ED3). Every FGNG row has one, so the game
# writes nothing there; NG still keeps this much zero behind the context
STACK_MIN = 0x90

# --- the second tab "FGNG Graphics": the game's own Graphics page (the switch menu_graphics, off by default) ---
# The game's "Graphics" settings page has no tab on PS5. With menu_graphics = 1 the tab piece adds a second tab with
# this page id after FGNG's own (loader/gametab.c turns it on while the game runs), so the game's page build puts its
# own Graphics rows there. NG's rows stay in the tab "FGNG": the register piece adds them only to FGNG's own page.
GRAPHICS_PAGE = 0x7A62CA2D       # joaat("Graphics"), one of GAME_PAGES
GRAPHICS_TAB_TITLE = "FGNG Graphics"
GRAPHICS_TAB_NAME = "fgng_graphics"
# Every page of the Settings menu is built into one page object of the Settings screen: the tab loop (0x51D280B,
# 0x51D2895) into [r14 + 0xFD0] and the selected tab's build in 0x52BE3E0 (0x52BE744) into [rdi + 0xF58], where rdi is
# r14 + 0x78 (0x51D1F5E, kept at [rbp - 0x68]). Each build frees that object's rows first (0x52BEEA3 -> 0x51BF450). So
# the row pool must hold the largest page, not all pages together.
# The page word of the root settings member 0xD662DADD (its rows are in section 0xE195934B). Only its attribute getter
# 0x8B191F0 reads it. It holds {Graphics, 0}; with the first word 0, the member add (0x52C00E8 -> 0x52C2F02) leaves
# this structure and its 80 rows off the page. The loader writes it only when the pool is too small for the whole page.
# The second structure (page word 0xAB99520, section 0x28A43C76) and the 19 rows of section 0x9A46CDB1 stay.
# Entries: (where, the game's bytes, NG's bytes); the loader writes NG's bytes only where it reads the game's.
GRAPHICS_OFF = [(0xAB99510, bytes.fromhex("2dca627a"), bytes(4))]
# How many of the game's rows the Graphics page takes, at most. Without the first structure: the 19 rows of section
# 0x9A46CDB1 and the rows of the second structure. The console probe P4 (work/reports/menu-probes-1.txt) counted 14
# there; the dump allows at most 12, because two of the 14 are members of a type the member add makes no row for.
# The whole page adds the first structure: P4 counted 82 there, the dump allows 80. The larger counts are kept.
GRAPHICS_ROWS = 19 + 14
GRAPHICS_ROWS_FULL = 19 + 82 + 14
# Rows of the pool kept free beyond the Graphics page's rows before the loader turns the tab on.
GRAPHICS_MARGIN = 16

# --- the game's row pool, which every row of a settings page is taken from (decoded from the dump, layout read on
# the console by probes P1 and P2) ---
POOL_PTR = 0xAFAC7B0             # u64: the pool. It is made at the game's start, after NG's launch stop or before it
POOL_ROW_BYTES = 0x90            # pool +0x08: the size of one row
POOL_MARK = 0x1FFFF              # pool +0x28: the word the pool's maker writes there
# pool +0x0C: how many rows it holds (the game's config, 80 on the console); +0x10: how many are in use (0 while the
# Settings menu is closed). A full pool stops the game (int 0x41) when a page is built.
# A larger pool for the whole Graphics page, asked for at NG's launch stop (menu_graphics = 1), and only while the pool
# pointer still reads 0. The pool's maker 0x2BAF2E0 is reached once: from the startup 0x41EB5B0 (call 0x524F6A0 at
# 0x41EC191), through 0x2BAF1D0 and the app object's table slot 0x110 (0xA3BCD50; no other code calls that slot, and no
# other pointer to the maker is in the image). It looks up the config key 0xB74AE5DD twice: the first walk sets ebx to
# the value, or 1 when the value is -1 (0x2BAF32F..0x2BAF33A); the second walk, which finds the same entry, ends with
# cmovne ebx,eax at 0x2BAF356. ebx is then the count: storage ebx*0x90 bytes (0x2BAF3A3..0x2BAF3BB) and the pool's
# constructor 0x3C80130(pool, storage, ebx, 0x90) at 0x2BAF3CD. NG puts lea ebx,[rbx+rbx*2] there: the same length on
# the same instruction boundary, no flags read after it (0x2BAF359 is mov rax,fs:0), and 3 times the count the first
# walk set (240 rows for the console's 80; a value of -1 gives 3, never a negative count). A thread stopped before
# 0x2BAF356 takes the new count, one stopped after it keeps 80: the loader reads the count before it uses it.
POOL_GROW = [(0x2BAF356, bytes.fromhex("0f45d8"), bytes.fromhex("8d1c5b"))]
POOL_GROW_TIMES = 3
