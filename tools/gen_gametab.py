#!/usr/bin/env python3
"""gen_gametab.py - FGNG's rows in a game's own Settings menu, made from switches/switches.def.

  gen_gametab.py <switches.def> <game dir> <out.c>        (needs clang, ld.lld, llvm-objcopy, llvm-nm)
  gen_gametab.py --rows <switches.def> <game dir>         the rows and texts only, as JSON (for the tests)

Every USER switch with an NG_MENU line becomes a row of the one section "FGNG Settings", then every TUNE one. A row
with named values is a number with the names in its description, or, when the game dir's BORROWED_LISTS has a list of
the game's with as many options and BORROW_ROWS names the row, the game's Stepper on that list, which shows the names (NG's text hook answers the
list's text keys). The game dir holds gametab.py (NG's choices and NG's own reading of the game) and gametab_vipatch.py with
gametab_caves.S (how the game takes rows and adds a tab: derived from VI-Patch, see there). The output is one C file
with every piece the loader writes at the game's start (loader/gametab.c): the row records, the row blocks, the two
tab definitions (FGNG's, and "FGNG Graphics" for the game's Graphics page, added only while the loader turns it on),
the lookup tables, the texts, the code pieces and the three hooks, and the game's own words NG changes for the second
tab. Pointers in the file are offsets from the game's base (the loader adds the base); pointers into the code, the
code's rel32 fields to anything outside it and the hooks' rel32 are listed, because the loader puts the code where it
finds room. The output is kept in the tree.
"""
import json
import os
import re
import runpy
import struct
import subprocess
import sys
import tempfile

SWITCH = re.compile(r'^NG_SWITCH\(\s*(\w+)\s*,\s*(USER|TUNE|DEBUG)\s*,\s*(-?\d+)\s*,\s*(-?\d+)\s*,\s*(-?\d+)\s*,\s*[01]\s*,')
MENU = re.compile(r'^NG_MENU\(\s*(\w+)\s*,\s*"([^"]*)"\s*,\s*"([^"]*)"\s*,\s*"([^"]*)"\s*,\s*(LIVE|START)\s*\)\s*$')
START_NOTE = "Takes effect at the next game start."
# The game writes a row's value word as soon as the player steps the row, without X (seen on the console 2026-12-09:
# a number row and an on/off row; NG took each within about a second). So no row needs an apply hint: empty.
APPLY_NOTE = ""
CHUNK_MAX = 4096        # the most one patch line may write (loader/xml.h NG_XML_LINE)
STACK_KEEP = 0xA0       # zero kept behind the context's first 0x20 bytes, at the least (as VI-Patch's tab has it)


def joaat(s):
    h = 0
    for c in s.encode("utf-8"):
        h = (h + c) & 0xFFFFFFFF
        h = (h + (h << 10)) & 0xFFFFFFFF
        h ^= h >> 6
    h = (h + (h << 3)) & 0xFFFFFFFF
    h ^= h >> 11
    return (h + (h << 15)) & 0xFFFFFFFF


def read_table(path):
    switches, menus = {}, {}
    order = []
    for number, line in enumerate(open(path, encoding="utf-8"), 1):
        line = line.rstrip("\n")
        m = SWITCH.match(line)
        if m:
            name, cls, d, lo, hi = m.groups()
            switches[name] = dict(name=name, cls=cls, default=int(d), min=int(lo), max=int(hi))
            order.append(name)
        elif line.startswith("NG_MENU("):
            m = MENU.match(line)
            if not m:
                sys.exit(f"{path}:{number}: cannot read this NG_MENU line")
            name, label, text, values, when = m.groups()
            if name not in switches:
                sys.exit(f"{path}:{number}: NG_MENU for {name}: no such switch above it")
            menus[name] = dict(label=label, text=text, values=values, when=when)
    return [switches[n] for n in order], menus


def borrowed_lists(game):
    """games/<game>/gametab.py BORROWED_LISTS, checked: [(list id, [text keys])], lowest id first"""
    lists = game.get("BORROWED_LISTS", {})
    taken = set(game.get("LISTS_TAKEN", []))
    seen = set()
    out = []
    for lid in sorted(lists):
        keys = list(lists[lid])
        if not isinstance(lid, int) or not 0 < lid <= 0xFFFFFFFF:
            sys.exit(f"BORROWED_LISTS: list id {lid!r} is not a u32 above 0")
        if lid in taken:
            sys.exit(f"BORROWED_LISTS: list {lid:#010x} is one the game's rows show (LISTS_TAKEN)")
        if not 2 <= len(keys) <= 15:
            sys.exit(f"BORROWED_LISTS: list {lid:#010x} has {len(keys)} keys, 2 to 15 can be rows")
        for k in keys:
            if not isinstance(k, int) or not 0 < k <= 0xFFFFFFFF:
                sys.exit(f"BORROWED_LISTS: list {lid:#010x}: text key {k!r} is not a u32 above 0")
            if k in seen:
                sys.exit(f"BORROWED_LISTS: text key {k:#010x} is in two places: NG would answer it with one name")
            seen.add(k)
        out.append((lid, keys))
    return out


def rows_of(switches, menus, game):
    """the rows in table order: USER rows, then TUNE rows"""
    rows = []
    for s in switches:
        m = menus.get(s["name"])
        if not m or s["cls"] == "DEBUG":
            continue
        r = dict(name=s["name"], label=m["label"], restart=m["when"] == "START", values=None, tune=s["cls"] == "TUNE",
                 list=0, options=[], text=m["text"])
        names = [v for v in m["values"].split("|")] if m["values"] else []
        if names and all(":" in v for v in names):
            pairs = [(int(v.split(":", 1)[0]), v.split(":", 1)[1]) for v in names]
            for v, _ in pairs:
                if v < s["min"] or v > s["max"]:
                    sys.exit(f"NG_MENU {s['name']}: value {v} outside {s['min']}..{s['max']}")
            r.update(kind="slider", min=0, max=len(pairs) - 1, values=[v for v, _ in pairs], named=[n for _, n in pairs])
            said = ", ".join(f"{i} = {n}" for i, (_, n) in enumerate(pairs))
        elif [v.lower() for v in names] == ["off", "on"] and (s["min"], s["max"]) == (0, 1):
            # A plain on/off row is a toggle: the game shows a toggle with its own list of names, Off and On (list
            # "on_off", 0x471B54F1, which the game gives every bool row without a kind of its own), as for "".
            r.update(kind="toggle", min=0, max=1)
            said = ""
        elif names:
            if any(":" in v for v in names) or len(names) != s["max"] - s["min"] + 1:
                sys.exit(f"NG_MENU {s['name']}: {len(names)} names for {s['min']}..{s['max']}")
            r.update(kind="slider", min=s["min"], max=s["max"], named=names)
            said = ", ".join(f"{s['min'] + i} = {n}" for i, n in enumerate(names))
        elif s["min"] == 0 and s["max"] == 1:
            r.update(kind="toggle", min=0, max=1)
            said = ""
        else:
            r.update(kind="slider", min=s["min"], max=s["max"])
            said = ""
        if r["min"] < 0:
            sys.exit(f"NG_MENU {s['name']}: the game's rows count from 0")
        r["said"] = said
        rows.append(r)
    rows.sort(key=lambda r: r["tune"])  # stable: table order inside each part
    # Named rows on a borrowed game list become Steppers: the list's option i is the row's value i, its key's text is
    # NG's name i. The list must count exactly the row's options (what the Stepper counts to is not known), from 0.
    # Only the rows BORROW_ROWS names take one (Generator alone until its screen check on the console)
    lists = borrowed_lists(game)
    may = set(game.get("BORROW_ROWS", []))
    for r in rows:
        named = r.pop("named", None)
        if not named or r["kind"] != "slider" or r["min"] != 0 or r["name"] not in may:
            continue
        for j, (lid, keys) in enumerate(lists):
            if len(keys) == len(named):
                r.update(kind="stepper", list=lid, options=list(zip(keys, named)))
                del lists[j]
                break
    for r in rows:
        said = r.pop("said")
        if r["kind"] == "stepper":
            said = ""  # the Stepper shows the names
        r["desc"] = " ".join(x for x in (r.pop("text"), said + "." if said else "", APPLY_NOTE,
                                         START_NOTE if r["restart"] else "") if x)
    return rows


def text_key(key):
    """a text's u32 key: NG's own are joaat of a name, a borrowed list's are the game's raw keys"""
    return key if isinstance(key, int) else joaat(key)


def texts_of(rows, game):
    """(key, text) in the order of the key list: a key string (NG's), or a u32 (a borrowed list's option)"""
    t = [("ng_tab", game["TAB_TITLE"]), ("ng_sec_fgng", game["SECTION_TITLE"]),
         ("ng_tab_graphics", game["GRAPHICS_TAB_TITLE"])]
    for r in rows:
        t.append((f"ng_{r['name']}", r["label"]))
        t.append((f"ng_{r['name']}_desc", r["desc"]))
        t += [(k, name) for k, name in r["options"]]
    own = set(joaat(k) for k, _ in t if not isinstance(k, int))
    raw = [k for k, _ in t if isinstance(k, int)]
    if any(k in own for k in raw):
        sys.exit("a borrowed list's text key is one of NG's own (joaat of an ng_ name)")
    keys = [text_key(k) for k, _ in t]
    if len(set(keys)) != len(keys) or 0 in keys:
        sys.exit("two text keys hash alike")
    return t


class Image:
    """bytes at game offsets, and where pointers are (each holds an offset; the loader adds the base, and for a
    pointer into NG's code also how far the code moved)"""

    def __init__(self):
        self.mem = {}
        self.ptrs = set()
        self.cptrs = set()

    def put(self, at, b):
        for i, x in enumerate(b):
            if at + i in self.mem:
                sys.exit(f"internal: {at + i:#x} written twice")
            self.mem[at + i] = x

    def u32(self, at, v):
        self.put(at, struct.pack("<I", v & 0xFFFFFFFF))

    def ptr(self, at, rva):
        self.put(at, struct.pack("<Q", rva))
        self.ptrs.add(at)

    def cptr(self, at, rva):
        self.put(at, struct.pack("<Q", rva))
        self.cptrs.add(at)


def place_data(items, pieces):
    """first fit, largest first; items: (name, bytes, align). Returns name -> offset"""
    free = [list(p) for p in pieces]
    at = {}
    for name, size, align in sorted(items, key=lambda i: -i[1]):
        for p in free:
            a = (p[0] + align - 1) // align * align
            if a + size <= p[1]:
                at[name] = a
                p[0] = a + size
                break
        else:
            sys.exit(f"no room for {name} ({size} bytes) in the game's free data: {[(hex(a), hex(b)) for a, b in free]}")
    return at


def tool(name):
    for d in os.environ.get("PATH", "").split(os.pathsep):
        if os.path.exists(os.path.join(d, name)):
            return name
    sys.exit(f"{name} not found (source toolchain-local/env.sh)")


CONSTANTS = ("NKEYS", "TABDEF_BYTES", "TAB_LIST_CURRENT", "TAB_FRAME_REMEMBERED", "TAB_OBJECT_BYTES", "CTX_R12_WORD",
             "NROWS", "BLOCK_BYTES", "GRAPHICS_PAGE")
# the second tab's words (writable, zero at the start): GTAB (the loader sets it to turn the tab "FGNG Graphics" on),
# GCALLS (builds of the Graphics page), LAST_PAGE (the page built last), GTABS (second tabs added)
GWORDS = ("GTAB", "GCALLS", "LAST_PAGE", "GTABS")


def assemble(src, syms, origin, scratch):
    """numbers go in as .set lines, addresses as linker symbols (calls and rip-relative loads to them)"""
    head = "".join(f"    .set {k}, {v:#x}\n" for k, v in sorted(syms.items()) if k in CONSTANTS)
    defs = [f"--defsym={k}={v:#x}" for k, v in sorted(syms.items()) if k not in CONSTANTS]
    s = os.path.join(scratch, "caves.S")
    with open(s, "w") as f:
        f.write(head + open(src).read())
    o, e, b = (os.path.join(scratch, x) for x in ("caves.o", "caves.elf", "caves.bin"))
    subprocess.run([tool("clang"), "--target=x86_64-unknown-none-elf", "-c", s, "-o", o], check=True)
    subprocess.run([tool("ld.lld"), "-Ttext", hex(origin), "-e", "0", "-o", e, o] + defs, check=True)
    subprocess.run([tool("llvm-objcopy"), "-O", "binary", "-j", ".text", e, b], check=True)
    out = subprocess.run([tool("llvm-nm"), e], check=True, capture_output=True, text=True).stdout
    names = {}
    for line in out.splitlines():
        p = line.split()
        if len(p) == 3 and p[1] in "Tt":
            names[p[2]] = int(p[0], 16) - origin
    return open(b, "rb").read(), names


def relocate(code, rels, delta):
    """the code moved by delta: each rel32 to something outside it shrinks by delta"""
    b = bytearray(code)
    for r in rels:
        struct.pack_into("<i", b, r, struct.unpack_from("<i", b, r)[0] - delta)
    return bytes(b)


def code_with_rels(src, syms, origin):
    """the code made at origin, and its rel32 fields to anything outside it: found by making it at a second origin
    (each such field shrinks by the distance, so its first byte differs), and proven by making it at a third and
    comparing with the first moved there"""
    d2, d3 = 0x1240, 0x2380
    with tempfile.TemporaryDirectory() as scratch:
        code, sym = assemble(src, syms, origin, scratch)
        code2, sym2 = assemble(src, syms, origin + d2, scratch)
        code3, sym3 = assemble(src, syms, origin + d3, scratch)
    if len(code2) != len(code) or len(code3) != len(code) or sym2 != sym or sym3 != sym:
        sys.exit("internal: the code is not the same at another place")
    rels = []
    i = 0
    while i < len(code):
        if code[i] == code2[i]:
            i += 1
            continue
        if i + 4 > len(code) or struct.unpack_from("<i", code2, i)[0] - struct.unpack_from("<i", code, i)[0] != -d2:
            sys.exit(f"internal: code byte {i:#x} changes with the place but starts no rel32")
        rels.append(i)
        i += 4
    if relocate(code, rels, d3) != code3:
        sys.exit("internal: the code moved by its rel32 list is not the code made at that place")
    return code, sym, rels


def build(table, gamedir):
    switches, menus = read_table(table)
    game = runpy.run_path(os.path.join(gamedir, "gametab.py"))
    vi = runpy.run_path(os.path.join(gamedir, "gametab_vipatch.py"))
    rows = rows_of(switches, menus, game)
    texts = texts_of(rows, game)
    n, k = len(rows), len(texts)
    if not n:
        sys.exit("no NG_MENU rows")
    named = {s["name"] for s in switches if s["name"] in menus and menus[s["name"]]["values"]}
    if not set(game.get("BORROW_ROWS", [])) <= named:
        sys.exit(f"BORROW_ROWS: {sorted(set(game['BORROW_ROWS']) - named)} are not rows with named values")
    if n > vi["VIPATCH_TAB"]["rows"]:
        sys.exit(f"{n} rows: more than the {vi['VIPATCH_TAB']['rows']} a working tab is known to have (the game's row pool)")
    for i, r in enumerate(rows):
        r["order"] = game["ROW_ORDER_FIRST"] - i
        if r["order"] in vi["VIPATCH_ORDERS"]:
            sys.exit("row order inside VI-Patch's")
    page = joaat(game["PAGE_KEY"])
    if page == vi["VIPATCH_PAGE"] or page in game["GAME_PAGES"] or game["DISPLAY_PAGE"] not in game["GAME_PAGES"]:
        sys.exit("FGNG's page id is one the game or VI-Patch has")
    # every row carries a page: the game's member add then pushes nothing on the context's stacks
    R = vi["ROWREC"]
    if (vi["PAGE_WORD"], R["page"]) not in vi["FIELDS"] or not page:
        sys.exit("internal: the rows' page is not in the field table")

    # --- the writable places: counters, then the context with its stacks; the values; the row blocks ---
    stack = max(STACK_KEEP, game["STACK_MIN"], 8 * n)
    ctx_bytes = (vi["CTX_USED"] + stack + 15) // 16 * 16
    bss = place_data([("ctx", 16 + ctx_bytes, 16), ("values", 4 * n, 8), ("blocks", vi["BLOCK_BYTES"] * n, 8),
                      ("gwords", 4 * len(GWORDS), 8)], game["BSS"])
    calls, tabs, ctx = bss["ctx"], bss["ctx"] + 4, bss["ctx"] + 16
    values, blocks, gwords = bss["values"], bss["blocks"], bss["gwords"]
    for name, lo, hi in (("values", values, values + 4 * n), ("blocks", blocks, blocks + vi["BLOCK_BYTES"] * n)):
        if lo < ctx + ctx_bytes and ctx < hi:
            sys.exit(f"internal: {name} inside the context's {ctx_bytes:#x} bytes")
    if 8 * n > ctx_bytes - vi["CTX_USED"]:
        sys.exit("internal: less than 8 bytes of the context's stacks per row")

    # --- read-only data ---
    strings = b""
    offs = []
    for _, t in texts:
        offs.append(len(strings))
        strings += t.encode("utf-8") + b"\0"
    items = [("fields", 16 * len(vi["FIELDS"]) + 16, 8), ("tabdef", vi["TABDEF_BYTES"], 16),
             ("tabdef2", vi["TABDEF_BYTES"], 16), ("attr_vt", 24, 8),
             ("text_vt", 8 * vi["TEXT_VTABLE_SLOTS"], 8), ("keys", 4 * k, 8), ("objects", 16 * k, 8),
             ("strings", len(strings), 8), ("page", 4, 4)]
    items += [(f"rec{i}", vi["ROWREC_BYTES"], 8) for i in range(n)]
    at = place_data(items, game["DATA"])

    g = vi["GAME"]
    syms = {
        "TEXT_KEYS": at["keys"], "NKEYS": k, "TEXT_OBJECTS": at["objects"], "FIELDS": at["fields"], "CALLS": calls,
        "TABS": tabs, "TABDEF": at["tabdef"], "TABDEF_BYTES": vi["TABDEF_BYTES"], "PAGE": at["page"],
        "TAB_LIST_CURRENT": vi["TAB_LIST_CURRENT"], "TAB_FRAME_REMEMBERED": vi["TAB_FRAME_REMEMBERED"],
        "TAB_OBJECT_BYTES": vi["TAB_OBJECT_BYTES"], "CTX": ctx, "CTX_R12_WORD": vi["CTX_R12_WORD"], "BLOCKS": blocks,
        "NROWS": n, "BLOCK_BYTES": vi["BLOCK_BYTES"], "TABDEF2": at["tabdef2"], "GRAPHICS_PAGE": game["GRAPHICS_PAGE"],
        "GAME_ALLOC": g["alloc"], "GAME_TAB_CTOR": g["tab_ctor"], "GAME_TAB_VTABLE": g["tab_vtable"],
        "GAME_TAB_APPEND": g["tab_append"], "GAME_MEMBER_ADD": g["member_add"], "GAME_SETTINGS_INIT": g["settings_init"],
        "GAME_TEXT_BACK": g["text_back"],
    }
    syms.update({w: gwords + 4 * i for i, w in enumerate(GWORDS)})
    origin = game["CODE_ORIGIN"]
    code, sym, rels = code_with_rels(os.path.join(gamedir, "gametab_caves.S"), syms, origin)

    img = Image()
    pages = []
    # counters, context: +0 and +8 point at +0x20, the rest zero
    img.put(calls, bytes(16))
    img.ptr(ctx, ctx + vi["CTX_USED"])
    img.ptr(ctx + 8, ctx + vi["CTX_USED"])
    img.put(ctx + 16, bytes(ctx_bytes - 16))
    B = vi["BLOCK"]
    for i, r in enumerate(rows):
        b = blocks + vi["BLOCK_BYTES"] * i
        img.ptr(b + B["self18"], b + 0x18)
        img.put(b + 0x08, bytes(8))
        img.ptr(b + B["value"], values + 4 * i)
        img.ptr(b + B["vtable"], g["member_vtable"])
        img.ptr(b + B["self28"], b + 0x28)
        img.ptr(b + B["attr"], b + B["attr_vtable"])
        img.put(b + 0x30, bytes(16))
        img.u32(b + B["name"], joaat(f"ng_row_{r['name']}"))
        img.put(b + B["type"], bytes([vi["TYPE_BOOL"] if r["kind"] == "toggle" else vi["TYPE_U32"], 0]))
        img.put(b + B["flag46"], struct.pack("<H", 1))
        img.put(b + B["flag48"], struct.pack("<H", 0xFFFF) + bytes(B["attr_vtable"] - B["flag48"] - 2))
        img.ptr(b + B["attr_vtable"], at["attr_vt"])
        img.ptr(b + B["rowrec"], at[f"rec{i}"])
        rec = bytearray(vi["ROWREC_BYTES"])
        kind = dict(toggle=vi["KIND_TOGGLE"], slider=vi["KIND_SLIDER"], stepper=game.get("KIND_STEPPER"))[r["kind"]]
        fields = dict(page=page, page2=page, section=joaat("ng_sec_fgng"), section_order=game["SECTION_ORDER"],
                      title=joaat(f"ng_{r['name']}"), desc=joaat(f"ng_{r['name']}_desc"),
                      kind=kind, order=r["order"],
                      min=0 if r["kind"] == "toggle" else r["min"], max=0 if r["kind"] == "toggle" else r["max"],
                      step=0 if r["kind"] == "toggle" else 1)
        for f, v in fields.items():
            struct.pack_into("<I", rec, R[f], v)
        if r["kind"] == "stepper":
            # the kind attribute's id (the list), and the int range game Steppers carry
            extra = (game["STEPPER_LIST"], game["STEPPER_IMIN"], game["STEPPER_IMAX"])
            if any(o in R.values() or not 0 <= o <= vi["ROWREC_BYTES"] - 4 for o in extra) or \
                    (0xE799350, R["kind"]) not in vi["FIELDS"] or \
                    [(w, o) for w, o in vi["FIELDS"] if o in extra[1:]] != [(0xE5606C8, extra[1]), (0xE5606D8, extra[2])]:
                sys.exit("internal: the Stepper's words are not where the field table has them")
            for o, v in zip(extra, (r["list"], r["min"], r["max"])):
                struct.pack_into("<I", rec, o, v)
        img.put(at[f"rec{i}"], bytes(rec))
        pages += [at[f"rec{i}"] + R["page"], at[f"rec{i}"] + R["page2"]]
    # lookup tables, tab definition, page word, texts
    for j, (word, off) in enumerate(vi["FIELDS"]):
        img.ptr(at["fields"] + 16 * j, word)
        img.put(at["fields"] + 16 * j + 8, struct.pack("<Q", off))
    img.put(at["fields"] + 16 * len(vi["FIELDS"]), bytes(16))
    T = vi["TABDEF"]
    for td, pg, name, title in ((at["tabdef"], page, game["TAB_NAME"], "ng_tab"),
                                (at["tabdef2"], game["GRAPHICS_PAGE"], game["GRAPHICS_TAB_NAME"], "ng_tab_graphics")):
        img.ptr(td + T["ptr"], g["tab_def_ptr"])
        img.put(td + 8, bytes(T["page"] - 8))
        img.u32(td + T["page"], pg)
        img.u32(td + T["name"], joaat(name))
        img.u32(td + T["title"], joaat(title))
        img.u32(td + T["unknown"], vi["TABDEF_UNKNOWN"])
        img.put(td + T["unknown"] + 4, bytes(vi["TABDEF_BYTES"] - T["unknown"] - 4))
    pages += [at["tabdef"] + T["page"]]  # the second tab keeps the Graphics page in every layout
    img.put(gwords, bytes(4 * len(GWORDS)))
    img.u32(at["page"], page)
    pages += [at["page"]]
    img.cptr(at["attr_vt"], origin + sym["attr_has"])
    img.cptr(at["attr_vt"] + 8, origin + sym["attr_get"])
    img.ptr(at["attr_vt"] + 16, g["attr_slot2"])
    for j in range(vi["TEXT_VTABLE_SLOTS"]):
        img.cptr(at["text_vt"] + 8 * j, origin + (sym["text_get"] if j == vi["TEXT_GET_SLOT"] else sym["text_none"]))
    img.put(at["keys"], b"".join(struct.pack("<I", text_key(key)) for key, _ in texts))
    for j in range(k):
        img.ptr(at["objects"] + 16 * j, at["text_vt"])
        img.ptr(at["objects"] + 16 * j + 8, at["strings"] + offs[j])
    img.put(at["strings"], strings)

    # the hooks: a jump or call into the pieces in place of the game's bytes
    hooks = []
    for name, target in (("text", "text_hook"), ("tab", "tab_hook"), ("register", "reg_hook")):
        site, stock = vi["SITES"][name]
        op, pad = vi["HOOK_FORMS"][name]
        now = bytes([op]) + struct.pack("<i", origin + sym[target] - (site + 5)) + pad
        if len(now) != len(stock):
            sys.exit(f"internal: hook {name} size")
        hooks.append(dict(name=name, at=site, was=stock, now=now, vipatch=vi["VIPATCH_SITES"][name]))

    # the pieces in the order the loader writes them: data, code, then the hooks (the register hook last)
    def runs(lo, hi):
        used = sorted(a for a in img.mem if lo <= a < hi)
        out = []
        while used:
            a0 = used[0]
            a1 = max(a for a in used if a < a0 + CHUNK_MAX) + 1
            b = bytes(img.mem.get(a, 0) for a in range(a0, a1))
            out.append(dict(kind="DATA", at=a0, now=b, ptrs=sorted(p - a0 for p in img.ptrs if a0 <= p < a1),
                            cptrs=sorted(p - a0 for p in img.cptrs if a0 <= p < a1), rels=[], was=None, route="ALWAYS"))
            used = [a for a in used if a >= a1]
        return out

    chunks = []
    for lo, hi in game["DATA"]:
        chunks += runs(lo, hi)
    chunks += runs(calls, ctx + ctx_bytes)
    chunks.append(dict(kind="VALUES", at=values, now=bytes(4 * n), ptrs=[], cptrs=[], rels=[], was=None, route="ALWAYS"))
    chunks += runs(blocks, blocks + vi["BLOCK_BYTES"] * n)
    chunks += runs(gwords, gwords + 4 * len(GWORDS))
    chunks.append(dict(kind="CODE", at=origin, now=code, ptrs=[], cptrs=[], rels=rels, was=None, route="ALWAYS"))
    for h in hooks:
        chunks.append(dict(kind="HOOK", at=h["at"], now=h["now"], ptrs=[], cptrs=[], rels=[1], was=h["was"],
                           name=h["name"], vipatch=h["vipatch"], route="OWN_TAB" if h["name"] == "tab" else "ALWAYS"))
    # the second tab (menu_graphics = 1): the game's words NG changes for it. GRAPHICS: data, written while the game
    # runs when the pool is too small for the whole Graphics page; CAPACITY: code, written at the launch stop only
    gpage = game["GRAPHICS_PAGE"]
    if gpage not in game["GAME_PAGES"] or gpage in (page, game["DISPLAY_PAGE"]):
        sys.exit("the Graphics page id must be one of the game's pages, and neither FGNG's own nor the Display page")
    if game["GRAPHICS_TAB_NAME"] == game["TAB_NAME"] or game["GRAPHICS_TAB_TITLE"] == game["TAB_TITLE"]:
        sys.exit("the two tabs must differ in name and title")
    ours = [(c["at"], c["at"] + len(c["now"])) for c in chunks if c["kind"] != "CODE"]
    for route, words in (("GRAPHICS", game["GRAPHICS_OFF"]), ("CAPACITY", game["POOL_GROW"])):
        for a, was, now in words:
            if len(was) != len(now) or not was or was == now:
                sys.exit(f"game word {a:#x}: the game's bytes and NG's must differ and be as long")
            if any(lo < a + len(was) and a < hi for lo, hi in list(game["DATA"]) + list(game["BSS"]) + ours):
                sys.exit(f"game word {a:#x}: inside NG's own places")
            if (route == "CAPACITY") != (a < game["CODE_ORIGIN"]):
                sys.exit(f"game word {a:#x}: the pool's patch is code, the Graphics words are data")
            chunks.append(dict(kind="GAME", at=a, now=now, was=was, ptrs=[], cptrs=[], rels=[], route=route))
            ours.append((a, a + len(now)))
    if not 0 < game["GRAPHICS_ROWS"] < game["GRAPHICS_ROWS_FULL"] or game["GRAPHICS_MARGIN"] < 0:
        sys.exit("GRAPHICS_ROWS must be above 0 and below GRAPHICS_ROWS_FULL, GRAPHICS_MARGIN not below 0")
    if game["POOL_GROW_TIMES"] < 2:
        sys.exit("POOL_GROW_TIMES: the pool's patch must make it larger")
    covered = sum(len(c["now"]) for c in chunks if c["kind"] == "DATA")
    if covered < len(img.mem) or any(len(c["now"]) > CHUNK_MAX for c in chunks):
        sys.exit("internal: the pieces do not cover the image")
    return dict(rows=rows, texts=texts, chunks=chunks, game=game, page=page, values=values, calls=calls, tabs=tabs,
                gwords=gwords,
                code=code, sym=sym, rels=rels, origin=origin, at=at, blocks=blocks, ctx=ctx, ctx_bytes=ctx_bytes,
                pages=sorted(pages))


def c_str(s):
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def c_bytes(name, b):
    lines = [f"static const uint8_t {name}[{len(b)}] = {{"]
    for i in range(0, len(b), 16):
        lines.append("    " + ", ".join(f"0x{x:02x}" for x in b[i:i + 16]) + ",")
    lines.append("};")
    return lines


def emit(m, out, gamedir):
    game = m["game"]
    gid = os.path.basename(os.path.normpath(gamedir))
    L = [f"/* generated by tools/gen_gametab.py from switches/switches.def and games/{gid}/gametab*.py, gametab_caves.S",
         " * - do not edit. SPDX-License-Identifier: GPL-3.0-or-later (NG's part)",
         " *",
         " * DERIVED FROM VI-Patch by ZiZc3 (no licence file): the hook sites and their bytes, the record layouts, the",
         " * attribute table and what the code pieces do come from VI-Patch's src/patches.h, array g_names (see",
         f" * games/{gid}/gametab_vipatch.py). Not published before VI-Patch's author agrees.",
         " *",
         f" * \"{game['SECTION_TITLE']}\" in the game's Settings menu, {len(m['rows'])} rows, in the tab \"{game['TAB_TITLE']}\" (or, with the",
         f" * DEBUG switch menu_page, on the game's Display tab); with menu_graphics, a second tab \"{game['GRAPHICS_TAB_TITLE']}\"",
         " * shows the game's Graphics page. Pointers hold offsets from the game's base; `ptrs` lists",
         " * them, `cptrs` the ones into the code, `rels` the rel32 fields that change with the code's place. */",
         "#include <stddef.h>", "",
         '#include "../../common/ng_gametab.h"', '#include "../../common/ng_switch.h"', ""]
    for i, c in enumerate(m["chunks"]):
        L += c_bytes(f"now{i}", c["now"])
        if c["was"] is not None:
            L += c_bytes(f"was{i}", c["was"])
        if c.get("vipatch") is not None:
            L += c_bytes(f"vip{i}", c["vipatch"])
        for what in ("ptrs", "cptrs", "rels"):
            if c[what]:
                L.append(f"static const uint16_t {what[:-1]}{i}[{len(c[what])}] = {{ " + ", ".join(str(p) for p in c[what]) + " };")
    L.append("")
    L.append("static const struct ng_gametab_chunk chunks[] = {")
    for i, c in enumerate(m["chunks"]):
        arr = lambda what: f"{what[:-1]}{i}" if c[what] else "NULL"
        L.append(f"    {{ {c['at']:#x}, {len(c['now'])}, NG_GT_{c['kind']}, NG_GT_{c['route']}, {len(c['ptrs'])}, "
                 f"{len(c['cptrs'])}, {len(c['rels'])}, {'was%d' % i if c['was'] is not None else 'NULL'}, now{i}, "
                 f"{arr('ptrs')}, {arr('cptrs')}, {arr('rels')}, {'vip%d' % i if c.get('vipatch') is not None else 'NULL'} }},")
    L.append("};")
    L.append("")
    for i, r in enumerate(m["rows"]):
        if r["values"]:
            L.append(f"static const int32_t values{i}[] = {{ " + ", ".join(str(v) for v in r["values"]) + " };")
    L.append("static const struct ng_gametab_row rows[] = {")
    for i, r in enumerate(m["rows"]):
        L.append(f"    {{ \"{r['name']}\", offsetof(struct ng_cfg, {r['name']}), {m['values'] + 4 * i:#x}, "
                 f"{1 if r['kind'] == 'toggle' else 4}, {int(r['restart'])}, {r['min']}, {r['max']}, "
                 f"{'values%d' % i if r['values'] else 'NULL'}, {r['list']:#x} }}, /* {r['label']} */")
    L.append("};")
    L.append("")
    L.append("/* every place that holds FGNG's page id: FGNG's own, or the Display tab's with menu_page = 1 */")
    L.append("static const uint32_t page_at[] = { " + ", ".join(f"{p:#x}" for p in m["pages"]) + " };")
    L.append("")
    L.append("/* the texts, as the data holds them (for people reading this file):")
    for key, t in m["texts"]:
        name = f"{key:#010x} (a borrowed list's)" if isinstance(key, int) else key
        L.append(f" *   {name}: {t}".replace("*/", "* /"))
    L.append(" */")
    L.append(f"const struct ng_gametab ng_gametab_{gid} = {{")
    L.append(f"    .title_id = {c_str(game['TITLE_ID'])},")
    L.append(f"    .version = {c_str(game['VERSION'])},")
    L.append(f"    .tab_title = {c_str(game['TAB_TITLE'])},")
    L.append(f"    .section_title = {c_str(game['SECTION_TITLE'])},")
    L.append(f"    .graphics_tab_title = {c_str(game['GRAPHICS_TAB_TITLE'])},")
    L.append("    .chunk = chunks,")
    L.append("    .chunks = sizeof chunks / sizeof chunks[0],")
    L.append("    .row = rows,")
    L.append("    .rows = sizeof rows / sizeof rows[0],")
    L.append(f"    .code_origin = {m['origin']:#x},")
    L.append(f"    .code_bytes = {len(m['code'])},")
    L.append(f"    .text_hook = {m['sym']['text_hook']:#x},")
    L.append(f"    .page_own = {m['page']:#x},")
    L.append(f"    .page_display = {game['DISPLAY_PAGE']:#x},")
    L.append("    .page_at = page_at,")
    L.append("    .pages = sizeof page_at / sizeof page_at[0],")
    L.append(f"    .calls_at = {m['calls']:#x},")
    L.append(f"    .tabs_at = {m['tabs']:#x},")
    L.append(f"    .texts = {len(m['texts'])},")
    L.append(f"    .list_texts = {sum(len(r['options']) for r in m['rows'])},")
    L.append(f"    .keys_at = {m['at']['keys']:#x},")
    L.append(f"    .objects_at = {m['at']['objects']:#x},")
    L.append(f"    .page_graphics = {game['GRAPHICS_PAGE']:#x},")
    L.append(f"    .gwords_at = {m['gwords']:#x},")
    L.append(f"    .graphics_rows = {game['GRAPHICS_ROWS']},")
    L.append(f"    .graphics_rows_full = {game['GRAPHICS_ROWS_FULL']},")
    L.append(f"    .graphics_margin = {game['GRAPHICS_MARGIN']},")
    L.append(f"    .pool_at = {game['POOL_PTR']:#x},")
    L.append(f"    .pool_row_bytes = {game['POOL_ROW_BYTES']:#x},")
    L.append(f"    .pool_mark = {game['POOL_MARK']:#x},")
    L.append(f"    .pool_grow_times = {game['POOL_GROW_TIMES']},")
    L.append("};")
    with open(out, "w") as f:
        f.write("\n".join(L) + "\n")


def main():
    if len(sys.argv) == 4 and sys.argv[1] == "--rows":
        switches, menus = read_table(sys.argv[2])
        game = runpy.run_path(os.path.join(sys.argv[3], "gametab.py"))
        rows = rows_of(switches, menus, game)
        print(json.dumps(dict(rows=rows, texts=texts_of(rows, game))))
        return
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    m = build(sys.argv[1], sys.argv[2])
    emit(m, sys.argv[3], sys.argv[2])
    print(f"{sys.argv[3]}: {len(m['rows'])} rows ({sum(r['kind'] == 'stepper' for r in m['rows'])} on borrowed lists), "
          f"{len(m['texts'])} texts, code {len(m['code'])} bytes "
          f"({len(m['rels'])} rel32 fields move with it), context {m['ctx']:#x}")


if __name__ == "__main__":
    main()
