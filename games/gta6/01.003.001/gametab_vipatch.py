"""games/gta6/01.003.001/gametab_vipatch.py - how GTA VI 01.003.001 (PPSA01547, PPSA38500) takes rows into its Settings menu and
adds a tab, as tools/gen_gametab.py needs it.

PORTED from games/gta6/01.002.001/gametab_vipatch.py (01.002.001), 2026-12-20: every game address found again in 01.003.001
(functions by their callers or tables, data by the code that reads it, the sites by their instructions); the layouts
and the hook forms are the same. VI-Patch has no version for 01.003.001: VIPATCH_SITES and VIPATCH_TAB are 01.002.001's
(VI-Patch's bytes are never seen at these sites, and its tab is kept only for the checks of its page and orders).

DERIVED FROM VI-Patch by ZiZc3 (public on GitHub, no licence file): the game addresses, the hook sites with their
original bytes and hook forms, the record layouts and the field table below were read out of VI-Patch's
src/patches.h, array g_names (its "Unlock hidden settings" group), and its src/vipatch.c. Nothing here may be
published before its author agrees. This file, games/gta6/01.002.001/gametab_caves.S, the generated games/gta6/01.002.001/gametab_gen.c
and the part of tests/host/gametab_gen_test.py marked so are the only NG files that carry it; they can be replaced
as a set.

All addresses are offsets from the game's base, as everywhere in NG (VI-Patch's absolute pointers less 0x400000).
"""

# --- the game's code the pieces call or jump back into (patches.h g_names, the caves at 0x8F6B880..0x8F6B992) ---
GAME = {
    "alloc": 0x15666C0,        # the game's allocator: rax = alloc(edi bytes); the tab piece asks it for 0x40, as the game
    "tab_ctor": 0x0AF1FD0,     # a tab object's base constructor (rdi = object)
    "tab_vtable": 0xA0392A0,   # a tab object's table of functions
    "tab_append": 0x1F8E580,   # adds a tab (rsi) to the tab list (rdi)
    "member_add": 0x519F100,   # adds a member (rsi = visit entry) to the page being built (rdi = context)
    "member_vtable": 0xA1ED290,  # a plain member's table of functions (row block +0x18)
    "attr_slot2": 0x14437D0,   # third entry of the attribute objects' table of functions (the game's own)
    "settings_init": 0x8BADD50,  # what the call at the register site calls (the member visitor)
    "text_back": 0x1E19C48,    # the text lookup after its first 8 bytes
    "tab_def_ptr": 0xA0288E0,  # tab definition +0x00 (the game's own tabs have it too)
}

# --- the three places NG hooks: the bytes the game ships there (g_names' original bytes) ---
SITES = {
    # the game's text lookup by key (esi), at its entry: push rbp; mov rbp,rsp; push r15; push r14
    "text": (0x1E19C40, bytes.fromhex("554889e541574156")),
    # where the Settings tab list is built: mov rax,[r13]; mov rdi,r13 (only with FGNG's own tab)
    "tab": (0x50B18CD, bytes.fromhex("498b45004c89ef")),
    # where a settings page takes its members: call settings_init
    "register": (0x519E170, bytes.fromhex("e8dbfba003")),
}
# how each site is turned into NG's: the opcode before the rel32 to NG's piece, and what fills the rest
HOOK_FORMS = {
    "text": (0xE9, bytes.fromhex("909090")),   # jmp, the rest nop
    "tab": (0xE8, bytes.fromhex("6690")),      # call, the rest a 2-byte nop
    "register": (0xE8, b""),                   # call in place of the call
}

# VI-Patch's own bytes at the same places (patches.h g_names new bytes): seen there, NG adds no rows and says why
VIPATCH_SITES = {
    "text": bytes.fromhex("e93b050007909090"),
    "tab": bytes.fromhex("e84d98d9036690"),
    "register": bytes.fromhex("e8dfc8ca03"),
}

# --- row record (80 bytes; the game reads it only through the attribute object's lookup by name) ---
ROWREC_BYTES = 80
ROWREC = {          # field: offset (u32 each)
    "page": 0x00, "page2": 0x04, "section": 0x08, "section_order": 0x0C, "title": 0x10, "desc": 0x14,
    "kind": 0x18, "order": 0x24, "min": 0x28, "max": 0x2C, "step": 0x30,
}
KIND_TOGGLE, KIND_SLIDER = 0, 1

# --- the attribute lookup: the game's attribute names are runtime hashes in these words; each maps to a field
# offset of the row record (patches.h g_names, the 288-byte table at 0x9ECA090) ---
FIELDS = [
    (0xE6B5A80, 0x00), (0xE6B5A7C, 0x08), (0xE6B5AA0, 0x10), (0xE6B5AA4, 0x14), (0xE6B5A70, 0x18),
    (0xE472F20, 0x20), (0xE6B5A78, 0x24), (0xE47CDE0, 0x28), (0xE47CDF0, 0x2C), (0xE47CE00, 0x30),
    (0xE47CDC0, 0x34), (0xE47CDD0, 0x38), (0xE47CE10, 0x3C), (0xE676EF8, 0x40), (0xE676F08, 0x44),
    (0xE6E0F28, 0x48), (0xE6B5AAC, 0x4C),
]
PAGE_WORD = 0xE6B5A80  # the field the page is (FIELDS); the game compares the page with both words at +0 and +4

# --- row block (104 bytes, writable: visit entry, member object, member data, attribute object) ---
BLOCK_BYTES = 104
BLOCK = {
    "self18": 0x00,      # u64 -> block + 0x18
    "value": 0x10,       # u64 -> the value word
    "vtable": 0x18,      # u64 -> GAME member_vtable
    "self28": 0x20,      # u64 -> block + 0x28
    "attr": 0x28,        # u64 -> block + 0x58 (the attribute object)
    "name": 0x40,        # u32 member name hash
    "type": 0x44,        # u8: 0 = bool (one byte), 6 = u32
    "flag46": 0x46,      # u16 = 1
    "flag48": 0x48,      # u16 = 0xffff
    "default": 0x4C,     # f64: the member's default (record + 0x24), what the game's reset writes (NG's, not VI-Patch's)
    "attr_vtable": 0x58,  # u64 -> attribute table of functions
    "rowrec": 0x60,      # u64 -> the row record
}
TYPE_BOOL, TYPE_U32 = 0, 6
# the words tools/gen_gametab.py checks the Stepper's fields against (01.002.001: 0xE799350, 0xE5606C8, 0xE5606D8)
KIND_WORD, IMIN_WORD, IMAX_WORD = 0xE6B5A70, 0xE47CDC0, 0xE47CDD0

# --- the registration context: +0 and +8 point at +0x20; the register piece writes +0x10 (u32 [r12 + 0x22c], the
# page being built) and +0x18 (r12) ---
CTX_USED = 0x20
CTX_R12_WORD = 0x22C

# --- the tab definition (48 bytes, copied into the new tab object at +0x10) ---
TABDEF_BYTES = 48
TABDEF = {"ptr": 0x00, "page": 0x18, "name": 0x1C, "title": 0x20, "unknown": 0x24}
TABDEF_UNKNOWN = 0xE4DF46D5   # as six of the game's own tabs have it
TAB_OBJECT_BYTES = 0x40
TAB_LIST_CURRENT = 0x1C       # [r13 + 0x1c] at the tab site
TAB_FRAME_REMEMBERED = -0x58  # [[rbp - 0x58]] at the tab site

# --- text objects: {u64 table of functions, u64 char*}; entry 2 of the table hands the text over, the other seven
# answer 0 (VI-Patch's table at 0x9ECADA8 has 8 entries, all code, up to its first string at 0x9ECADE8) ---
TEXT_VTABLE_SLOTS = 8
TEXT_GET_SLOT = 2

# --- VI-Patch's own tab, for the PC test that reads it with NG's reader and for keeping clear of it ---
VIPATCH_PAGE = 0xF2C8EDFE
VIPATCH_ORDERS = range(0x3CB, 0x3F4)
VIPATCH_TAB = {
    "tabdef": 0x9ECA040, "attr_vtable": 0x9ECA070, "fields": 0x9ECA090, "text_vtable": 0x9ECADA8,
    "first_string": 0x9ECADE8, "rowtab": 0xE7C72C0, "ctx": 0xE7C7200, "rows": 23,
    "tab_key": "vip_tab", "first_title_key": "vip_no_vignette",
}
