#!/usr/bin/env python3
"""gametab_gen_test.py - the generated rows (games/<game>/gametab_gen.c) read back as the game reads them.

  gametab_gen_test.py <switches.def> <game dir> <gametab_gen.c>

  - the file is current: its rows and texts are what tools/gen_gametab.py makes of switches.def now (and, when the
    generator's tools are on PATH, the whole file is made again and must be the same)
  - every data piece is inside NG's places, clear of NG's shared block, of ps5-mvfg's and of every built-in patch line
    (the optional ones of games/<game>/patches_vipatch.c too)
  - laid out at base 0x400000 with the code moved to another place of the padding, each hook, the text piece, the
    text objects (8 entries each, all into the code), the row blocks, the row records, the attribute table, the
    tab definition and the register piece's page word decode to the rows and texts of the table; every place that
    holds the page id is listed for the Display layout; the context's stacks are clear of everything else
  - named rows on borrowed game lists (games/<game>/gametab.py BORROWED_LISTS, filled from the console's probe): with
    made-up lists, which row takes which list, descriptions without the names, the option texts under the lists' keys,
    what the generator refuses, and the whole build read back (kind 2, the list id, the int range)
  - with VIPATCH_DIR=<VI-Patch tree>: the same reader decodes VI-Patch's own tab from its src/patches.h (array
    g_names) - the layouts NG writes are the ones VI-Patch's working tab has (that part is marked as derived from it)

Only the PC: nothing is sent anywhere. Disassembly is checked when GNU objdump is found.
"""
import os
import re
import runpy
import shutil
import struct
import subprocess
import sys
import tempfile

fails = 0
BASE = 0x400000


def expect(cond, what):
    global fails
    if not cond:
        print("FAIL:", what)
        fails += 1


def parse_c(path):
    s = open(path).read()
    arrays = {}
    for m in re.finditer(r"static const (uint8_t|uint16_t|int32_t|uint32_t) (\w+)\[\d*\] = \{(.*?)\};", s, re.S):
        nums = [int(x, 0) for x in re.findall(r"-?0x[0-9a-f]+|-?\d+", m.group(3))]
        arrays[m.group(2)] = bytes(nums) if m.group(1) == "uint8_t" else nums
    chunks = []
    body = s[s.index("chunks[] = {"):]
    body = body[:body.index("};")]
    for m in re.finditer(r"\{ (0x[0-9a-f]+), (\d+), NG_GT_(\w+), NG_GT_(\w+), (\d+), (\d+), (\d+), (\w+), (\w+), (\w+), (\w+), (\w+), (\w+) \}", body):
        at, n, kind, route, _, _, _, was, now, ptrs, cptrs, rels, other = m.groups()
        chunks.append(dict(at=int(at, 16), bytes=int(n), kind=kind, route=route, was=arrays.get(was), now=arrays[now],
                           ptrs=arrays.get(ptrs, []), cptrs=arrays.get(cptrs, []), rels=arrays.get(rels, []),
                           other=arrays.get(other)))
    rows = []
    body = s[s.index("ng_gametab_row rows[] = {"):]
    body = body[:body.index("};")]
    for m in re.finditer(r'\{ "(\w+)", offsetof\(struct ng_cfg, \w+\), (0x[0-9a-f]+), (\d), (\d), (-?\d+), (-?\d+), (\w+), (0x[0-9a-f]+) \}', body):
        name, word, nb, restart, lo, hi, values, lid = m.groups()
        rows.append(dict(name=name, word=int(word, 16), bytes=int(nb), restart=int(restart), min=int(lo), max=int(hi),
                         values=arrays.get(values), list=int(lid, 16)))
    consts = {k: int(v, 0) for k, v in re.findall(r"^    \.(\w+) = (0x[0-9a-f]+|\d+),", s, re.M)}
    strs = dict(re.findall(r'^    \.(\w+) = "([^"]*)",', s, re.M))
    return chunks, rows, consts, strs, arrays.get("page_at", [])


class Mem:
    def __init__(self):
        self.m = {}

    def put(self, at, b):
        for i, x in enumerate(b):
            self.m[at + i] = x

    def rd(self, at, n):
        return bytes(self.m.get(at + i, 0) for i in range(n))

    def u32(self, at):
        return struct.unpack("<I", self.rd(at, 4))[0]

    def u16(self, at):
        return struct.unpack("<H", self.rd(at, 2))[0]

    def q(self, at):
        return struct.unpack("<Q", self.rd(at, 8))[0]

    def cstr(self, at):
        b = bytearray()
        while self.m.get(at, 0) and len(b) < 4096:
            b.append(self.m[at])
            at += 1
        return b.decode("utf-8")


def read_tab(mem, base, blocks, fields_at, vi, game):
    """rows as the game reads them: each row block, its attribute object and, through the field table, its record"""
    A = lambda x: base + x
    out = []
    by_off = {}
    for j in range(len(vi["FIELDS"]) + 1):
        p, off = mem.q(fields_at + 16 * j), mem.q(fields_at + 16 * j + 8)
        if not p:
            break
        by_off[off] = p - base
    expect([(w, o) for o, w in sorted(by_off.items())] == [(w, o) for w, o in vi["FIELDS"]], "field table words and offsets")
    B, R = vi["BLOCK"], vi["ROWREC"]
    for b in blocks:
        expect(mem.q(b + B["self18"]) == A(b + 0x18), f"block {b:#x} +0x00")
        expect(mem.q(b + B["self28"]) == A(b + 0x28), f"block {b:#x} +0x20")
        expect(mem.q(b + B["attr"]) == A(b + B["attr_vtable"]), f"block {b:#x} +0x28")
        expect(mem.q(b + B["vtable"]) == A(vi["GAME"]["member_vtable"]), f"block {b:#x} member table")
        expect(mem.u16(b + B["flag46"]) == 1 and mem.u16(b + B["flag48"]) == 0xFFFF, f"block {b:#x} flags")
        expect(mem.q(b + 0x08) == 0 and mem.q(b + 0x30) == 0 and mem.q(b + 0x38) == 0, f"block {b:#x} zero words")
        typ = mem.rd(b + B["type"], 1)[0]
        attr_vt = mem.q(b + B["attr_vtable"]) - base
        rec = mem.q(b + B["rowrec"]) - base
        get = lambda off: mem.u32(rec + off)
        # the Stepper's words (games/<game>/gametab.py): the kind attribute's id (the list) and the int range
        S = dict(list=game["STEPPER_LIST"], imin=game["STEPPER_IMIN"], imax=game["STEPPER_IMAX"])
        r = dict(block=b, rec=rec, value=mem.q(b + B["value"]) - base, name=mem.u32(b + B["name"]), type=typ,
                 attr_vt=attr_vt, **{f: get(o) for f, o in R.items()}, **{f: get(o) for f, o in S.items()})
        expect(r["page"] == r["page2"] and r["page"] != 0, f"block {b:#x} page copies")
        for o in range(0, vi["ROWREC_BYTES"], 4):  # every other word of the record is zero
            if o not in R.values() and o not in S.values():
                expect(get(o) == 0, f"record {rec:#x}+{o:#x} not zero")
        if typ == vi["TYPE_BOOL"]:
            expect(r["kind"] == vi["KIND_TOGGLE"] and r["min"] == r["max"] == r["step"] == 0, f"block {b:#x}: ON/OFF row")
        elif r["kind"] == game["KIND_STEPPER"]:
            expect(typ == vi["TYPE_U32"] and r["list"] != 0 and r["step"] == 1 and r["max"] > r["min"] and
                   (r["imin"], r["imax"]) == (r["min"], r["max"]), f"block {b:#x}: Stepper row: a list, the int range")
        else:
            expect(typ == vi["TYPE_U32"] and r["kind"] == vi["KIND_SLIDER"] and r["step"] == 1 and r["max"] > r["min"],
                   f"block {b:#x}: number row")
        if r["kind"] != game["KIND_STEPPER"]:
            expect(r["list"] == r["imin"] == r["imax"] == 0, f"block {b:#x}: a list and an int range only on a Stepper")
        out.append(r)
    return out


def disasm(code, at):
    tool = shutil.which("objdump")  # GNU: it reads a raw binary
    if not tool:
        return None
    with tempfile.NamedTemporaryFile(suffix=".bin", delete=False) as f:
        f.write(code)
    try:
        args = [tool, "-D", "-b", "binary", "-m", "i386:x86-64", f"--adjust-vma={at:#x}", f.name]
        r = subprocess.run(args, capture_output=True, text=True)
        return r.stdout if r.returncode == 0 else None
    finally:
        os.unlink(f.name)


def rip(mem, at, length):
    """the address a rip-relative operand of the instruction at `at` (its disp32 at at+length-4) names"""
    return at + length + struct.unpack("<i", mem.rd(at + length - 4, 4))[0]


def main():
    table, gamedir, gen = sys.argv[1:4]
    toolpath = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../tools/gen_gametab.py")
    tool = runpy.run_path(toolpath)
    game = runpy.run_path(os.path.join(gamedir, "gametab.py"))
    vi = runpy.run_path(os.path.join(gamedir, "gametab_vipatch.py"))
    joaat, text_key = tool["joaat"], tool["text_key"]

    chunks, rows, consts, strs, page_at = parse_c(gen)
    sw, menus = tool["read_table"](table)
    want_rows = tool["rows_of"](sw, menus, game)
    want_texts = tool["texts_of"](want_rows, game)
    expect([r["name"] for r in rows] == [r["name"] for r in want_rows], "rows as switches.def has them (make gen-gametab)")
    for r, w in zip(rows, want_rows):
        expect((r["min"], r["max"], r["values"], bool(r["restart"]), r["list"]) ==
               (w["min"], w["max"], w["values"], w["restart"], w["list"]), f"row {r['name']}")
        expect(r["bytes"] == (1 if w["kind"] == "toggle" else 4), f"row {r['name']} width")
        expect(not w["restart"] or w["desc"].endswith(tool["START_NOTE"]), f"row {r['name']} says it waits for the start")
        expect("Press X" not in w["desc"], f"row {r['name']}: no apply hint (the game applies a step at once)")
    # a plain on/off row named "Off|On" is a toggle (the game's own Off and On names), as one with no names
    plain = dict(name="t", cls="USER", default=0, min=0, max=1)
    for values, kind in (("Off|On", "toggle"), ("off|on", "toggle"), ("", "toggle"), ("On|Off", "slider"), ("No|Yes", "slider")):
        got_rows = tool["rows_of"]([plain], {"t": dict(label="T", text="A row.", values=values, when="LIVE")}, game)
        expect(len(got_rows) == 1 and got_rows[0]["kind"] == kind and (got_rows[0]["min"], got_rows[0]["max"]) == (0, 1),
               f"values {values!r}: a {kind} row")
        expect(kind == "slider" or got_rows[0]["desc"] == "A row.", f"values {values!r}: no names said")
    expect(strs.get("tab_title") == "FGNG" and strs.get("section_title") == "FGNG Settings", "the names the owner chose")
    n, k = len(rows), len(want_texts)
    if all(shutil.which(t) for t in ("clang", "ld.lld", "llvm-objcopy", "llvm-nm")):
        with tempfile.TemporaryDirectory() as d:
            subprocess.run([sys.executable, "-I", toolpath, table, gamedir, os.path.join(d, "g.c")], check=True,
                           capture_output=True)
            expect(open(os.path.join(d, "g.c")).read() == open(gen).read(), "the file is what the generator makes now")

    # places: NG's, proven free; clear of NG's shared blocks and of every built-in patch line
    lines = []
    pg = os.path.join(gamedir, "patches_gen.c")
    if os.path.exists(pg):
        lines = [(int(a, 16), int(b)) for a, b in re.findall(r"\{ ?(0x[0-9a-f]+), (\d+), b\d+, b\d+", open(pg).read())]
        expect(any(a == 0x9EC9F08 for a, _ in lines), "the built-in lines are read")
    # and the optional ones (VI-Patch's, tools/gen_vipatch.py): on by a line in settings.txt, so their places too
    pv = os.path.join(gamedir, "patches_vipatch.c")
    if os.path.exists(pv):
        opt = [(int(a, 16), int(b)) for a, b in re.findall(r"\{ ?(0x[0-9a-f]+), (\d+), v\d+, v\d+", open(pv).read())]
        expect(any(a == 0x8F6BF00 for a, _ in opt), "the optional lines are read")
        lines += opt
    places = list(game["DATA"]) + list(game["BSS"])
    for c in chunks:
        lo, hi = c["at"], c["at"] + c["bytes"]
        expect(len(c["now"]) == c["bytes"] and c["bytes"] <= tool["CHUNK_MAX"], f"chunk {lo:#x} size")
        if c["kind"] in ("HOOK", "CODE", "GAME"):
            continue
        expect(any(a <= lo and hi <= b for a, b in places), f"chunk {lo:#x} inside NG's places")
        expect(hi <= 0xE7C6000 or lo >= 0xE7C8000, f"chunk {lo:#x} clear of NG's and ps5-mvfg's blocks")
        for a, b in lines:
            expect(hi <= a or lo >= a + b, f"chunk {lo:#x} clear of the built-in line at {a:#x}")
        expect(c["was"] is None, f"chunk {lo:#x}: a free place is all zero")

    # the second tab (menu_graphics = 1): the game's words, each written only where the game's bytes are read: one data
    # word while the game runs (the first Graphics structure off the page), one code patch at the launch stop (the pool)
    game_words = [c for c in chunks if c["kind"] == "GAME"]
    expect([(c["at"], c["was"], c["now"], c["route"]) for c in game_words] ==
           [(a, was, now, "GRAPHICS") for a, was, now in game["GRAPHICS_OFF"]] +
           [(a, was, now, "CAPACITY") for a, was, now in game["POOL_GROW"]], "the game's words as gametab.py has them")
    expect([(c["at"], c["was"], c["now"], c["route"]) for c in game_words] ==
           [(0xAB99510, bytes.fromhex("2dca627a"), bytes(4), "GRAPHICS"),
            (0x2BAF356, bytes.fromhex("0f45d8"), bytes.fromhex("8d1c5b"), "CAPACITY")],
           "the first Graphics structure's page word, Graphics to 0; the pool maker's cmovne ebx,eax to lea ebx,[rbx+rbx*2]")
    expect(all(c["route"] not in ("GRAPHICS", "CAPACITY") or c["kind"] == "GAME" for c in chunks),
           "only the game's words wait for the second tab")
    for c in game_words:
        lo, hi = c["at"], c["at"] + c["bytes"]
        expect(not any(a < hi and lo < b for a, b in places), f"game word {lo:#x} outside NG's places")
        expect((c["route"] == "CAPACITY") == (hi <= 0x8F69300), f"game word {lo:#x}: the pool's patch is in the code")
        for a, b in lines:
            expect(hi <= a or lo >= a + b, f"game word {lo:#x} clear of the built-in line at {a:#x}")
    grow = [c for c in game_words if c["route"] == "CAPACITY"]
    if grow:  # the same length, one instruction each: the lea reads rbx only, the cmovne it replaces wrote only ebx
        dw, dn = disasm(grow[0]["was"], grow[0]["at"]), disasm(grow[0]["now"], grow[0]["at"])
        if dw and dn:
            expect(re.search(r"cmovne\s+%eax,%ebx", dw) is not None, "the game's instruction: cmovne eax -> ebx")
            expect(re.search(r"lea\s+\(%rbx,%rbx,2\),%ebx", dn) is not None, "NG's: lea ebx,[rbx+rbx*2]")
    expect(consts["page_graphics"] == game["GRAPHICS_PAGE"] == joaat("Graphics") and consts["page_graphics"] in game["GAME_PAGES"]
           and consts["page_graphics"] not in (consts["page_own"], consts["page_display"]), "the Graphics page id")
    expect((consts["graphics_rows"], consts["graphics_rows_full"], consts["graphics_margin"]) ==
           (game["GRAPHICS_ROWS"], game["GRAPHICS_ROWS_FULL"], game["GRAPHICS_MARGIN"]), "the Graphics rows counted")
    # the console's pool holds 80 rows (menu-probes-1.txt P2): the page without the first structure fits it, the whole
    # page (19 + 82 + 14 counted by probe P4) does not, and fits the pool made 3 times larger
    expect(19 <= consts["graphics_rows"] and consts["graphics_rows"] + consts["graphics_margin"] <= 80 <
           consts["graphics_rows_full"] + consts["graphics_margin"] <= 80 * consts["pool_grow_times"] and
           consts["graphics_rows_full"] - consts["graphics_rows"] >= 80 and consts["pool_grow_times"] == 3, "pool arithmetic")
    expect((consts["pool_at"], consts["pool_row_bytes"], consts["pool_mark"]) == (0xAFAC7B0, 0x90, 0x1FFFF), "the row pool")
    expect(strs.get("graphics_tab_title") == "FGNG Graphics", "the second tab's name the owner chose")
    gw_chunk = [c for c in chunks if c["at"] == consts["gwords_at"]]
    expect(len(gw_chunk) == 1 and gw_chunk[0]["kind"] == "DATA" and gw_chunk[0]["now"] == bytes(16) and
           any(a <= consts["gwords_at"] and consts["gwords_at"] + 16 <= b for a, b in game["BSS"]),
           "the second tab's four words: their own zero piece in NG's writable place")

    # the image at base 0x400000, the code moved to `at`
    code = [c for c in chunks if c["kind"] == "CODE"][0]
    origin = code["at"]
    expect(consts["code_origin"] == origin and consts["code_bytes"] == code["bytes"], "code origin and size")
    at = 0x8F6BAC0
    moved = at - origin
    mem = Mem()
    for c in chunks:
        if c["kind"] == "GAME":
            continue
        b = bytearray(c["now"])
        for p in c["ptrs"]:
            struct.pack_into("<Q", b, p, struct.unpack_from("<Q", b, p)[0] + BASE)
        for p in c["cptrs"]:
            struct.pack_into("<Q", b, p, struct.unpack_from("<Q", b, p)[0] + BASE + moved)
        for p in c["rels"]:
            struct.pack_into("<i", b, p, struct.unpack_from("<i", b, p)[0] + (-moved if c["kind"] == "CODE" else moved))
        mem.put(at if c["kind"] == "CODE" else c["at"], bytes(b))
    cave = (at, at + code["bytes"])
    for r in code["rels"]:  # each moved rel32 reaches outside the code
        to = at + r + 4 + struct.unpack("<i", mem.rd(at + r, 4))[0]
        expect(not cave[0] <= to < cave[1], f"code rel32 at +{r:#x} reaches outside the code")

    # the hooks land in the code: text (jmp), tab (call, only with the own tab), register (call, last)
    hook = {}
    hooks = [c for c in chunks if c["kind"] == "HOOK"]
    expect([c["at"] for c in hooks] == [vi["SITES"][s][0] for s in ("text", "tab", "register")], "hooks: text, tab, register last")
    for c in hooks:
        name = [s for s, (a, _) in vi["SITES"].items() if a == c["at"]][0]
        expect(c["was"] == vi["SITES"][name][1] and c["rels"] == [1], f"hook {name}: the game's bytes")
        expect(c["route"] == ("OWN_TAB" if name == "tab" else "ALWAYS"), f"hook {name}: layout")
        op, pad = vi["HOOK_FORMS"][name]
        expect(c["now"][0] == op and c["now"][5:] == pad, f"hook {name}: form")
        hook[name] = c["at"] + 5 + struct.unpack("<i", mem.rd(c["at"] + 1, 4))[0]
        expect(cave[0] <= hook[name] < cave[1], f"hook {name} into NG's code")
    th = hook["text"]
    expect(th - at == consts["text_hook"], "text piece offset")
    expect(mem.rd(th, 3) == bytes.fromhex("4c8d15"), "text piece: lea r10, [rip + keys]")
    keys_at = rip(mem, th, 7)
    expect(keys_at == consts["keys_at"], "key list")
    keys = [mem.u32(keys_at + 4 * i) for i in range(k)]
    expect(keys == [text_key(s) for s, _ in want_texts], "text keys: joaat of NG's key names (a borrowed list's own), in text order")
    lea = mem.rd(th, 0x40).find(bytes.fromhex("488d05"))  # lea rax, [rip + objects]
    objects_at = rip(mem, th + lea, 7) if lea > 0 else 0
    expect(objects_at == consts["objects_at"], "text objects")
    text_of = {}
    vt_seen = set()
    for i in range(k):
        o = objects_at + 16 * i
        vt = mem.q(o) - BASE
        vt_seen.add(vt)
        entries = [mem.q(vt + 8 * s) - BASE for s in range(vi["TEXT_VTABLE_SLOTS"])]
        expect(all(cave[0] <= e < cave[1] for e in entries), f"text object {i}: all {vi['TEXT_VTABLE_SLOTS']} entries are code")
        get = entries[vi["TEXT_GET_SLOT"]]
        expect(mem.rd(get, 8) == bytes.fromhex("488b470848894218"), f"text object {i}: entry {vi['TEXT_GET_SLOT']} hands the text over")
        expect(all(mem.rd(e, 3) == bytes.fromhex("31c0c3") for s, e in enumerate(entries) if s != vi["TEXT_GET_SLOT"]),
               f"text object {i}: the other entries answer 0")
        text_of[keys[i]] = mem.cstr(mem.q(o + 8) - BASE)
    expect(len(vt_seen) == 1, "one text table")
    expect([text_of.get(text_key(s)) for s, _ in want_texts] == [t for _, t in want_texts], "texts in the data")
    expect(text_of.get(joaat("ng_tab")) == "FGNG" and text_of.get(joaat("ng_sec_fgng")) == "FGNG Settings", "tab and section")
    expect(text_of.get(joaat("ng_tab_graphics")) == "FGNG Graphics", "the second tab's title")

    # the row blocks: one run, each pointing at its value word
    block_runs = [c for c in chunks if c["kind"] == "DATA" and c["bytes"] == n * vi["BLOCK_BYTES"]]
    expect(len(block_runs) == 1, "one run of row blocks")
    blocks = [block_runs[0]["at"] + vi["BLOCK_BYTES"] * i for i in range(n)] if block_runs else []
    fields_at = None
    for a in sorted(mem.m):
        if mem.q(a) == BASE + vi["FIELDS"][0][0] and mem.q(a + 16) == BASE + vi["FIELDS"][1][0]:
            fields_at = a
            break
    expect(fields_at is not None, "field table found")
    got = read_tab(mem, BASE, blocks, fields_at, vi, game)
    page = consts["page_own"]
    expect(page == joaat(game["PAGE_KEY"]) and page not in game["GAME_PAGES"] and page != vi["VIPATCH_PAGE"], "FGNG's page id")
    expect(consts["page_display"] == game["DISPLAY_PAGE"], "the Display page id")
    rec_pages = set()
    for r, row, w in zip(got, rows, want_rows):
        expect(r["value"] == row["word"], f"{row['name']}: block points at its value word")
        expect(r["name"] == joaat(f"ng_row_{row['name']}"), f"{row['name']}: member name")
        expect(text_of.get(r["title"]) == w["label"] and text_of.get(r["desc"]) == w["desc"], f"{row['name']}: texts")
        expect(r["section"] == joaat("ng_sec_fgng") and r["section_order"] == game["SECTION_ORDER"], f"{row['name']}: section")
        expect(r["page"] == page, f"{row['name']}: page")
        if w["kind"] != "toggle":
            expect((r["min"], r["max"]) == (row["min"], row["max"]), f"{row['name']}: range")
        # a row on a borrowed list: the game's Stepper on it, and each option's text under the list's key
        expect((r["kind"] == game["KIND_STEPPER"]) == (w["kind"] == "stepper") and r["list"] == row["list"] == w["list"],
               f"{row['name']}: a Stepper exactly when it borrows a list")
        if w["kind"] == "stepper":
            expect(len(w["options"]) == row["max"] - row["min"] + 1 and
                   all(text_of.get(k) == name for k, name in w["options"]), f"{row['name']}: its options' names")
        attr = r["attr_vt"]
        expect(cave[0] <= mem.q(attr) - BASE < cave[1] and cave[0] <= mem.q(attr + 8) - BASE < cave[1] and
               mem.q(attr + 16) == BASE + vi["GAME"]["attr_slot2"], f"{row['name']}: attribute table")
        rec_pages |= {r["rec"] + vi["ROWREC"]["page"], r["rec"] + vi["ROWREC"]["page2"]}
    orders = [r["order"] for r in got]
    expect(orders == sorted(orders, reverse=True) and len(set(orders)) == n, "row orders count down in table order")
    expect(not any(o in vi["VIPATCH_ORDERS"] for o in orders), "row orders clear of VI-Patch's")

    # the tab definition, found by its page word
    tab = [a for a in sorted(mem.m) if a % 4 == 0 and mem.u32(a) == page and mem.q(a - vi["TABDEF"]["page"]) == BASE + vi["GAME"]["tab_def_ptr"]]
    expect(len(tab) == 1, "one tab definition")
    td = tab[0] - vi["TABDEF"]["page"] if tab else 0
    if tab:
        expect(text_of.get(mem.u32(td + vi["TABDEF"]["title"])) == "FGNG", "tab title")
        expect(mem.u32(td + vi["TABDEF"]["name"]) == joaat(game["TAB_NAME"]), "tab name")
        expect(mem.u32(td + vi["TABDEF"]["unknown"]) == vi["TABDEF_UNKNOWN"], "tab word +0x24")
    # the second tab's definition: the game's Graphics page, its own name and title, the same rest
    gp = game["GRAPHICS_PAGE"]
    tab2 = [a for a in sorted(mem.m) if a % 4 == 0 and mem.u32(a) == gp and mem.q(a - vi["TABDEF"]["page"]) == BASE + vi["GAME"]["tab_def_ptr"]]
    expect(len(tab2) == 1, "one second tab definition")
    td2 = tab2[0] - vi["TABDEF"]["page"] if tab2 else 0
    if tab2:
        expect(text_of.get(mem.u32(td2 + vi["TABDEF"]["title"])) == "FGNG Graphics", "second tab title")
        expect(mem.u32(td2 + vi["TABDEF"]["name"]) == joaat(game["GRAPHICS_TAB_NAME"]) != joaat(game["TAB_NAME"]), "second tab name")
        expect(mem.u32(td2 + vi["TABDEF"]["unknown"]) == vi["TABDEF_UNKNOWN"], "second tab word +0x24")
        expect(td2 + vi["TABDEF"]["page"] not in page_at, "the second tab's page word is not FGNG's")
    # the tab piece adds it only while the first of the four words is 1: cmp dword ptr [rip + GTAB], 1
    tb = mem.rd(hook["tab"], 0x80)
    cmp1 = [i for i in range(len(tb) - 7) if tb[i:i + 2] == bytes.fromhex("833d") and tb[i + 6] == 1]
    expect(len(cmp1) == 1 and hook["tab"] + cmp1[0] + 7 + struct.unpack_from("<i", tb, cmp1[0] + 2)[0] == consts["gwords_at"],
           "tab piece: the second tab only while GTAB is 1")
    lea2 = [i for i in range(len(tb) - 7) if tb[i:i + 3] == bytes.fromhex("4c8d35")]  # lea r14, [rip + definition]
    expect(sorted(rip(mem, hook["tab"] + i, 7) for i in lea2) == sorted([td, td2]), "tab piece: both definitions")

    # the register piece: compares the page being built with a page word, then the context and the rows
    rh = hook["register"]
    body = mem.rd(rh, 0x60)
    cmp_ = body.find(bytes.fromhex("3b05"))  # cmp eax, [rip + page]
    page_word = rip(mem, rh + cmp_, 6) if cmp_ > 0 else 0
    expect(cmp_ > 0 and mem.u32(page_word) == page, "register piece: the page word")
    expect(body.find(bytes.fromhex("418b8424") + struct.pack("<I", vi["CTX_R12_WORD"])) > 0, "register piece: [r12 + 0x22c]")
    expect(sorted(page_at) == sorted(rec_pages | {td + vi["TABDEF"]["page"], page_word}), "every page word is listed")
    # every page built goes to LAST_PAGE, a build of the Graphics page counts in GCALLS
    mv = body.find(bytes.fromhex("8905"))  # mov [rip + LAST_PAGE], eax
    expect(mv > 0 and rip(mem, rh + mv, 6) == consts["gwords_at"] + 8, "register piece: the page built last")
    expect(body.find(bytes.fromhex("3d") + struct.pack("<I", game["GRAPHICS_PAGE"])) > 0, "register piece: cmp eax, Graphics")
    inc = body.find(bytes.fromhex("ff05"))  # inc [rip + GCALLS], the first inc
    expect(inc > 0 and rip(mem, rh + inc, 6) == consts["gwords_at"] + 4, "register piece: builds of the Graphics page")
    ctx_lea = body.find(bytes.fromhex("488d3d"))  # lea rdi, [rip + ctx]
    ctx = rip(mem, rh + ctx_lea, 7) if ctx_lea > 0 else 0
    expect(mem.q(ctx) == mem.q(ctx + 8) == BASE + ctx + vi["CTX_USED"], "context: both stacks at +0x20")
    stack = max(tool["STACK_KEEP"], game["STACK_MIN"], 8 * n)
    ng_bytes = set()
    for c in chunks:
        if c["kind"] in ("DATA", "VALUES") and not (c["at"] <= ctx < c["at"] + c["bytes"]):
            ng_bytes |= set(range(c["at"], c["at"] + c["bytes"]))
    expect(not ng_bytes & set(range(ctx, ctx + vi["CTX_USED"] + stack)), "the context's stacks are clear of every other piece")
    expect(consts["calls_at"] + 8 <= ctx or consts["calls_at"] >= ctx + vi["CTX_USED"] + stack, "the counters are clear of the context")
    expect(consts["tabs_at"] == consts["calls_at"] + 4, "the two counters")
    expect(mem.rd(ctx + vi["CTX_USED"], stack) == bytes(stack), "the stacks start zero")

    dis = disasm(mem.rd(at, code["bytes"]), at)
    if dis:
        targets = set(int(x, 16) for x in re.findall(r"(?:call|jmp)q?\s+(?:0x)?([0-9a-f]+)", dis))
        for f in ("alloc", "tab_ctor", "tab_append", "member_add", "settings_init", "text_back"):
            expect(vi["GAME"][f] in targets, f"code calls the game's {f}")
        expect(re.search(r"mov\s+\$0x%x,%%r14d" % n, dis) is not None, "register piece: one call per row")
        expect(not re.search(r"mov\s+\$0x\w+,%esi", dis), "no second argument is made up for the game's allocator")
    else:
        print("note: no objdump: the code is not disassembled")

    check_borrowed(tool, toolpath, table, gamedir, game, vi)

    vdir = os.environ.get("VIPATCH_DIR")
    if vdir:
        check_vipatch(vdir, vi, game, joaat)
    print(("FAILED" if fails else "ok") + f" gametab_gen_test ({n} rows, {k} texts{', VI-Patch decoded' if vdir else ''})")
    sys.exit(1 if fails else 0)


# made-up game lists (BORROWED_LISTS is filled only from the console's probe): ids and keys no game has
FAKE3, FAKE4, FAKE5A, FAKE5B = 0x0BADC0D3, 0x0BADC0D4, 0x0BADC0D5, 0x0BADC0D6
FAKE_LISTS = {FAKE5B: [0xC0DE5B00 + i for i in range(5)], FAKE3: [0xC0DE0300 + i for i in range(3)],
              FAKE4: [0xC0DE0400 + i for i in range(4)], FAKE5A: [0xC0DE5A00 + i for i in range(5)]}


def refused(f):
    """True when the generator stops (sys.exit) on it"""
    try:
        f()
    except SystemExit:
        return True
    return False


def check_borrowed(tool, toolpath, table, gamedir, game, vi):
    """named rows on borrowed lists: which row takes which list, the descriptions, the texts, the record words"""
    joaat = tool["joaat"]
    sw, menus = tool["read_table"](table)
    plain = tool["rows_of"](sw, menus, game)
    expect(any(r["list"] or r["options"] for r in plain) == bool(game["BORROWED_LISTS"]),
           "rows borrow lists only when BORROWED_LISTS holds some (it is filled from the console's probe)")
    # the first console build: Generator alone takes a list, whatever BORROWED_LISTS holds (lists-design.md 4.2 step 8)
    expect(game["BORROW_ROWS"] == ["generator"], "BORROW_ROWS: Generator alone until its screen check on the console")
    first = {r["name"]: r for r in tool["rows_of"](sw, menus, dict(game, BORROWED_LISTS=FAKE_LISTS))}
    expect([n for n, r in first.items() if r["list"]] == ["generator"] and first["generator"]["list"] == FAKE3,
           "made-up lists with BORROW_ROWS as shipped: Generator alone on a list")
    # every list id the game's own row attributes name is refused (runs/listprobe.py STATIC: 59 with on/off)
    expect(len(set(game["LISTS_TAKEN"])) == len(game["LISTS_TAKEN"]) == 59 and
           {0x471B54F1, 0x0D2A5170, 0xC5D95202, 0x74E0EBE7, 0xA24F3F28, 0x5921450D} <= set(game["LISTS_TAKEN"]),
           "LISTS_TAKEN: every list id the game's rows name, the toggle, slider and Graphics lists among them")
    every = [s["name"] for s in sw if s["name"] in menus and menus[s["name"]]["values"]]
    game = dict(game, BORROW_ROWS=every)  # from here on every named row may take a list
    g = dict(game, BORROWED_LISTS=FAKE_LISTS)
    rows = tool["rows_of"](sw, menus, g)
    by = {r["name"]: r for r in rows}
    was = {r["name"]: r for r in tool["rows_of"](sw, menus, dict(game, BORROWED_LISTS={}))}
    # each named row takes the lowest list of its exact count that no row before it took; USER rows first
    want = {"generator": FAKE3, "mode": FAKE4, "upscaler": FAKE5A, "fov": FAKE5B}
    for name, r in by.items():
        lid = want.get(name, 0)
        expect(r["list"] == lid and (r["kind"] == "stepper") == bool(lid), f"made-up lists: {name} on {lid:#x}")
        if lid:
            expect([k for k, _ in r["options"]] == FAKE_LISTS[lid] and (r["min"], r["max"]) == (0, len(FAKE_LISTS[lid]) - 1),
                   f"made-up lists: {name}: option i is the list's key i, the row counts 0 to {len(FAKE_LISTS[lid]) - 1}")
            bare = " ".join(x for x in (menus[name]["text"], tool["APPLY_NOTE"], tool["START_NOTE"] if r["restart"] else "") if x)
            expect(r["desc"] == bare and was[name]["desc"] != bare and "0 = " in was[name]["desc"],
                   f"made-up lists: {name}: the description no longer names the options, the rest stays")
        else:
            expect(r == was[name], f"made-up lists: {name} as without lists")
    expect(by["generator"]["options"] == list(zip(FAKE_LISTS[FAKE3], ["MOTION", "FSR3", "LSFG"])), "made-up lists: generator's names")
    expect(by["fov"]["values"] == was["fov"]["values"] and by["fov"]["values"][0] == 0, "made-up lists: fov keeps its values")
    expect(by["fps_counter"]["kind"] == "slider" and by["scenes"]["kind"] == "slider", "made-up lists: one row per list")
    texts = tool["texts_of"](rows, g)
    for name in want:
        i = [k for k, _ in texts].index(f"ng_{name}_desc")
        expect(texts[i + 1:i + 1 + len(by[name]["options"])] == by[name]["options"], f"made-up lists: {name}'s option texts")
    expect(len(texts) == len(tool["texts_of"](plain, game)) + 3 + 4 + 5 + 5, "made-up lists: one text per option")

    # what the generator refuses
    one = lambda lists: lambda: tool["texts_of"](tool["rows_of"](sw, menus, dict(game, BORROWED_LISTS=lists)), game)
    expect(not refused(one(FAKE_LISTS)), "made-up lists: taken")
    expect(refused(one({game["LISTS_TAKEN"][0]: [1, 2, 3]})), "refused: a list the game's rows show")
    expect(refused(one({0xC5D95202: [1, 2, 3]})), "refused: a list a game row's attribute names (not seen in a census)")
    expect(refused(one({FAKE3: [5, 6, 7], FAKE4: [7, 8, 9, 10]})), "refused: a key in two lists")
    expect(refused(one({FAKE3: [5, 0, 7]})), "refused: key 0")
    expect(refused(one({FAKE3: [5]})), "refused: a list of one option")
    expect(refused(one({FAKE3: [5, 6, 1 << 32]})), "refused: a key above u32")
    expect(refused(one({0: [5, 6, 7]})), "refused: list id 0")
    expect(refused(one({FAKE3: [joaat("ng_generator"), 6, 7]})), "refused: a key that is one of NG's own")
    expect(refused(one({FAKE4: [joaat("ng_mode_desc"), 6, 7, 8]})), "refused: a key that is NG's own description key")
    # a named row that does not count from 0 keeps its number
    odd = dict(name="o", cls="USER", default=1, min=1, max=3)
    r = tool["rows_of"]([odd], {"o": dict(label="O", text="Odd.", values="A|B|C", when="LIVE")}, g)
    expect(r[0]["kind"] == "slider" and r[0]["list"] == 0 and "1 = A" in r[0]["desc"], "made-up lists: a row from 1 stays a number")

    # the whole build with the made-up lists: records, key list and texts as the game reads them
    if not all(shutil.which(t) for t in ("clang", "ld.lld", "llvm-objcopy", "llvm-nm")):
        print("note: the generator's tools are not on PATH: the build with made-up lists is not made")
        return
    with tempfile.TemporaryDirectory() as d:
        for f in ("gametab.py", "gametab_vipatch.py", "gametab_caves.S"):
            shutil.copy(os.path.join(gamedir, f), d)
        with open(os.path.join(d, "gametab.py"), "a") as f:
            f.write(f"\nBORROWED_LISTS = {FAKE_LISTS!r}\nBORROW_ROWS = {every!r}\n")
        m = tool["build"](table, d)
        tool["emit"](m, os.path.join(d, "g.c"), d)
        _, crows, consts, _, _ = parse_c(os.path.join(d, "g.c"))
        with open(os.path.join(d, "gametab.py"), "a") as f:
            f.write("\nBORROW_ROWS = ['generator', 'enabled']\n")
        expect(refused(lambda: tool["build"](table, d)), "refused: BORROW_ROWS naming a row without named values")
    mem = Mem()
    for c in m["chunks"]:
        if c["kind"] in ("DATA", "VALUES"):
            mem.put(c["at"], c["now"])
    # the game's reading of the rows (pointers here are offsets: base 0)
    got = read_tab(mem, 0, [m["blocks"] + vi["BLOCK_BYTES"] * i for i in range(len(m["rows"]))], m["at"]["fields"], vi, game)
    expect([r["list"] for r in got] == [want.get(r["name"], 0) for r in m["rows"]], "build with made-up lists: read as the game")
    R = vi["ROWREC"]
    keys = [mem.u32(m["at"]["keys"] + 4 * i) for i in range(len(m["texts"]))]
    text = {k: mem.cstr(mem.q(m["at"]["objects"] + 16 * i + 8)) for i, k in enumerate(keys)}
    for i, r in enumerate(m["rows"]):
        rec = m["at"][f"rec{i}"]
        lid = want.get(r["name"], 0)
        words = [mem.u32(rec + o) for o in (R["kind"], game["STEPPER_LIST"], R["min"], R["max"], R["step"],
                                            game["STEPPER_IMIN"], game["STEPPER_IMAX"])]
        if lid:
            n = len(FAKE_LISTS[lid])
            expect(words == [game["KIND_STEPPER"], lid, 0, n - 1, 1, 0, n - 1],
                   f"build with made-up lists: {r['name']}: kind 2, the list at +0x1C, 0..{n - 1} at +0x28/+0x2C and +0x34/+0x38")
            expect([text.get(k) for k in FAKE_LISTS[lid]] == [n_ for _, n_ in by[r["name"]]["options"]],
                   f"build with made-up lists: {r['name']}: the text hook answers the list's keys with FGNG's names")
            expect(crows[i]["list"] == lid, f"build with made-up lists: {r['name']}: the loader's row names the list")
        else:
            expect(words[1] == words[5] == words[6] == 0 and words[0] != game["KIND_STEPPER"] and crows[i]["list"] == 0,
                   f"build with made-up lists: {r['name']}: no list")
        expect(mem.u32(rec + R["desc"]) == joaat(f"ng_{r['name']}_desc") and text.get(joaat(f"ng_{r['name']}_desc")) == r["desc"],
               f"build with made-up lists: {r['name']}: its description")
    expect(consts["list_texts"] == 17 and consts["texts"] == len(m["texts"]), "build with made-up lists: the option texts counted")


# DERIVED FROM VI-Patch by ZiZc3 (src/patches.h, array g_names; no licence file): the check below reads VI-Patch's own
# tab with NG's reader. Its addresses and keys are in games/<game>/gametab_vipatch.py (VIPATCH_TAB); this function
# is replaced together with that file.
def check_vipatch(vdir, vi, game, joaat):
    """VI-Patch's own tab (src/patches.h g_names) through the same reader: NG's layouts are the ones it uses"""
    src = open(os.path.join(vdir, "src/patches.h")).read()
    i = src.index("static const struct pline g_names[]")
    mem, orig = Mem(), {}
    for m in re.finditer(r'\{0x([0-9a-f]+),\s*(\d+),\s*"([0-9a-f]*)",\s*"([0-9a-f]*)"\}', src[i:src.index("};", i)]):
        mem.put(int(m.group(1), 16), bytes.fromhex(m.group(4)))
        orig[int(m.group(1), 16)] = bytes.fromhex(m.group(3))
    V = vi["VIPATCH_TAB"]
    for name, (site, stock) in vi["SITES"].items():
        expect(orig.get(site) == stock, f"VI-Patch: the game's bytes at {name}")
        expect(mem.rd(site, len(stock)) == vi["VIPATCH_SITES"][name], f"VI-Patch: its bytes at {name}")
        op, pad = vi["HOOK_FORMS"][name]
        expect(mem.rd(site, 1)[0] == op and mem.rd(site + 5, len(pad)) == pad, f"VI-Patch: hook form at {name}")
    blocks = []
    for j in range(32):
        p = mem.q(V["rowtab"] + 8 * j)
        if not p:
            break
        blocks.append(p - BASE)
    expect(len(blocks) == V["rows"], f"VI-Patch: {V['rows']} rows")
    rows = read_tab(mem, BASE, blocks, V["fields"], vi, game)
    expect(all(r["page"] == vi["VIPATCH_PAGE"] for r in rows), "VI-Patch: page")
    expect(mem.u32(V["tabdef"] + vi["TABDEF"]["page"]) == vi["VIPATCH_PAGE"], "VI-Patch: tab definition page")
    expect(mem.u32(V["tabdef"] + vi["TABDEF"]["title"]) == joaat(V["tab_key"]), "VI-Patch: tab title key")
    expect(mem.u32(V["tabdef"] + vi["TABDEF"]["unknown"]) == vi["TABDEF_UNKNOWN"], "VI-Patch: tab word +0x24")
    expect(mem.q(V["tabdef"]) == BASE + vi["GAME"]["tab_def_ptr"], "VI-Patch: tab definition pointer")
    expect(mem.q(V["attr_vtable"] + 16) == BASE + vi["GAME"]["attr_slot2"], "VI-Patch: attribute table entry 2")
    expect(rows[0]["title"] == joaat(V["first_title_key"]), "VI-Patch: first row's title")
    expect(mem.q(V["ctx"]) == mem.q(V["ctx"] + 8) == BASE + V["ctx"] + vi["CTX_USED"], "VI-Patch: registration context")
    # its text objects' table: every entry up to its first string is code, and that is as many as NG's
    slots = (V["first_string"] - V["text_vtable"]) // 8
    entries = [mem.q(V["text_vtable"] + 8 * s) for s in range(slots)]
    expect(slots == vi["TEXT_VTABLE_SLOTS"], f"VI-Patch: text table of {slots} entries, NG's has {vi['TEXT_VTABLE_SLOTS']}")
    expect(all(0x8F69300 + BASE <= e < 0x8F6C000 + BASE for e in entries), "VI-Patch: every text table entry is code")
    expect(len(set(entries[:2] + entries[3:])) == 1 and entries[vi["TEXT_GET_SLOT"]] != entries[0], "VI-Patch: entry 2 differs")
    objs = [mem.q(a) for a in range(V["text_vtable"] - 0x4D0, V["text_vtable"], 16)]
    expect(BASE + V["text_vtable"] in objs, "VI-Patch: its text objects use that table")


if __name__ == "__main__":
    main()
