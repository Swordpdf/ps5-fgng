#!/usr/bin/env python3
# lsfg_import.py - make lsfg.ngp (LSFG's shaders for NG) from the user's own Lossless.dll. A PC tool.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   python3 -I tools/lsfg_import.py <Lossless.dll> [-o lsfg.ngp] [--ngsc build/host/ngsc] [--sets performance,quality]
#                                   [--allow-unknown]
#   python3 -I tools/lsfg_import.py --check lsfg.ngp
#
# Lossless Scaling is a paid program. NG carries nothing of it: not in the tree, not in the ELF, not in a test. Each
# user makes this file from their own copy, on their own PC, and copies it to /data/ps5-fg-ng/lsfg.ngp (docs/LSFG.md).
# The file stays theirs: do not share it. This tool reads the DLL and writes one file; it sends and logs nothing of
# the shaders (only counts, sizes and hashes).
#
# What it does, as ps5-mvfg does on the console (Sword's third_party/lsfg-vk/lossless_dll.cpp and lsfg_translate.cpp,
# from lsfg-vk and Eden, GPL-3.0-or-later):
#   1. the DLL's resources of type RCDATA: LSFG's compute shaders as SPIR-V, lsfg-vk's ids + 49 (the native FP16 set)
#   2. the version: known by size and FNV-1a 64 (KNOWN); any other DLL only with --allow-unknown, and then only when
#      every module is there and binds what ps5-mvfg's chain binds (LAYOUTS)
#   3. each module's bindings numbered 0, 1, 2 ... in (set, binding) order, all in set 0; the entry point named main
#   4. each module through NG's shader compiler (tools/ngsc: SPIR-V to PS5 GPU code through PSBC)
#   5. one file: a header, an entry per module (with the hash of the module as it was in the DLL), the .ngs files
# The console cannot do step 4: NG has no shader compiler there (docs/LSFG.md says why).
import argparse
import os
import struct
import subprocess
import sys
import tempfile

TOOL_VERSION = 1
NGP_MAGIC = 0x31504647534C474E  # "NGLSFGP1", common/ng_lsfg_file.h
NGP_VERSION = 1
NGS_MAGIC = 0x3153474E  # "NGS1", common/ng_shader_file.h
NATIVE_FP16_OFFSET = 49
SPIRV_MAGIC = 0x07230203

# Lossless.dll versions ps5-mvfg was run with (native/one/checks.inc: DLL_SIZE, DLL_FNV): only 3.2.2.0. The modules'
# own hashes are not known here (no DLL may be in this tree); the first real import prints them.
KNOWN = {
    (7521280, 0xF472BFAC9B8E3813): ("3.2.2.0", 0x03020200),
}

SETS = {"performance": 0, "quality": 1}
# lsfg-vk's ids per role (Sword's lossless_dll.h PerformanceShader; patch_lsfg_quality.py QualityShader); the same
# order as core/lsfg.c's roles: mipmaps, generate, alpha 0..3, beta 0..4, gamma 0..4, delta 0..9
IDS = {
    0: [255, 256, 290, 291, 292, 293, 298, 299, 300, 301, 302, 280, 282, 283, 284, 285,
        280, 286, 287, 288, 289, 281, 294, 295, 296, 297],
    1: [255, 256, 267, 268, 269, 270, 275, 276, 277, 278, 279, 257, 259, 260, 261, 262,
        257, 263, 264, 265, 266, 258, 271, 272, 273, 274],
}
ROLES = ["mipmaps", "generate"] + ["alpha %d" % i for i in range(4)] + ["beta %d" % i for i in range(5)] + \
        ["gamma %d" % i for i in range(5)] + ["delta %d" % i for i in range(10)]


def layout(role, c):
    """The kinds a role binds, in order (U uniform buffer, S sampler, T texture, W storage image), as Sword's passes
    declare them (lsfg_*.cpp LsfgPass); c = channels: 2 performance, 4 quality. core/lsfg.c layout() is the same."""
    h = c // 2
    n = ROLES[role]
    table = {
        "mipmaps": (1, 1, 1, 7), "generate": (1, 2, 5, 1),
        "alpha 0": (0, 1, 1, h), "alpha 1": (0, 1, h, h), "alpha 2": (0, 1, h, c), "alpha 3": (0, 1, c, c),
        "beta 0": (0, 1, 3 * c, 2), "beta 1": (0, 1, 2, 2), "beta 2": (0, 1, 2, 2), "beta 3": (0, 1, 2, 2),
        "beta 4": (1, 1, 2, 6),
        "gamma 0": (1, 2, 2 * c + 1, 3), "gamma 1": (0, 1, 3, c), "gamma 2": (0, 1, c, c), "gamma 3": (0, 1, c, c),
        "gamma 4": (1, 2, c + 2, 1),
        "delta 0": (1, 2, 2 * c + 1, 3), "delta 1": (0, 1, 3, c), "delta 2": (0, 1, c, c), "delta 3": (0, 1, c, c),
        "delta 4": (1, 2, c + 2, 1), "delta 5": (1, 2, 2 * c + 2, h), "delta 6": (0, 1, h, h),
        "delta 7": (0, 1, h, h), "delta 8": (0, 1, h, h), "delta 9": (1, 2, h + 1, 1),
    }[n]
    return "U" * table[0] + "S" * table[1] + "T" * table[2] + "W" * table[3]


def channels(s):
    return 2 if s == 0 else 4


class Refused(Exception):
    pass


def fnv64(b, h=0xCBF29CE484222325):
    for x in b:
        h = ((h ^ x) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def fnv32(b, h=0x811C9DC5):
    for x in b:
        h = ((h ^ x) * 0x01000193) & 0xFFFFFFFF
    return h


# --- the DLL: its RCDATA resources (Sword's lossless_dll.cpp, native/tools/lsfg_dll_ids.py) ---

def rcdata(data):
    def u16(o):
        if o + 2 > len(data):
            raise Refused("not a Windows DLL (it ends inside its headers)")
        return struct.unpack_from("<H", data, o)[0]

    def u32(o):
        if o + 4 > len(data):
            raise Refused("not a Windows DLL (it ends inside its headers)")
        return struct.unpack_from("<I", data, o)[0]

    if len(data) < 0x40 or u16(0) != 0x5A4D:
        raise Refused("not a Windows DLL (no MZ header)")
    pe = u32(0x3C)
    if u32(pe) != 0x00004550:
        raise Refused("not a Windows DLL (no PE header)")
    nsec, opt_size = u16(pe + 6), u16(pe + 20)
    opt = pe + 24
    magic = u16(opt)
    if magic not in (0x10B, 0x20B):
        raise Refused("not a Windows DLL (unknown optional header)")
    ddir = opt + (96 if magic == 0x10B else 112)
    rsrc_rva = u32(ddir + 2 * 8)
    if not rsrc_rva:
        raise Refused("the DLL has no resources: not Lossless Scaling's")
    secs = []
    for i in range(nsec):
        s = pe + 24 + opt_size + i * 40
        secs.append((u32(s + 12), u32(s + 8), u32(s + 20), u32(s + 16)))

    def rva2off(rva):
        for va, vs, ra, rs in secs:
            span = max(vs, rs)
            if span and va <= rva < va + span:
                return ra + rva - va
        raise Refused("the DLL's resource table points outside its sections")

    base = rva2off(rsrc_rva)

    def entries(d):
        n = u16(d + 12) + u16(d + 14)
        if n > 65536:
            raise Refused("the DLL's resource table is damaged")
        for i in range(n):
            e = d + 16 + i * 8
            yield u32(e), u32(e + 4)

    res = {}
    for tname, tdata in entries(base):
        if tname & 0x80000000 or tname != 10 or not tdata & 0x80000000:
            continue
        for nname, ndata in entries(base + (tdata & 0x7FFFFFFF)):
            if nname & 0x80000000 or not ndata & 0x80000000:
                continue
            for lname, ldata in entries(base + (ndata & 0x7FFFFFFF)):
                if ldata & 0x80000000:
                    continue
                leaf = base + ldata
                size = u32(leaf + 4)
                off = rva2off(u32(leaf))
                if size and off + size <= len(data):
                    res[nname] = data[off:off + size]
                    break
    return res


# --- SPIR-V ---

def words_of(blob):
    if len(blob) < 20 or len(blob) % 4 or struct.unpack_from("<I", blob, 0)[0] != SPIRV_MAGIC:
        return None
    return list(struct.unpack("<%dI" % (len(blob) // 4), blob))


def instructions(w):
    i = 5
    while i < len(w):
        n = w[i] >> 16
        if n == 0 or i + n > len(w):
            raise Refused("broken SPIR-V")
        yield i, w[i] & 0xFFFF, n
        i += n


def reflect(w):
    """(set, binding, kind) of every resource, in (set, binding) order; kind U S T W, or B (storage buffer), ?"""
    binding, dset, types, ptrs, vars_ = {}, {}, {}, {}, []
    compute = False
    for i, op, n in instructions(w):
        a = w[i + 1:i + n]
        if op == 15 and a and a[0] == 5:  # OpEntryPoint GLCompute
            compute = True
        elif op == 71 and len(a) >= 3:  # OpDecorate
            if a[1] == 33:
                binding[a[0]] = a[2]
            elif a[1] == 34:
                dset[a[0]] = a[2]
        elif op == 26:
            types[a[0]] = ("sampler",)
        elif op == 25 and len(a) >= 8:  # OpTypeImage: id, sampled type, Dim, Depth, Arrayed, MS, Sampled
            types[a[0]] = ("image", a[6], a[2] == 1 and a[4] == 0 and a[5] == 0)
        elif op == 27:
            types[a[0]] = ("sampledimage",)
        elif op == 30:
            types[a[0]] = ("struct",)
        elif op in (28, 29):
            types[a[0]] = ("array",)
        elif op == 32 and len(a) >= 3:
            ptrs[a[0]] = (a[1], a[2])
        elif op == 59 and len(a) >= 3:
            vars_.append((a[1], a[0], a[2]))
    out = []
    for vid, tid, sc in vars_:
        if vid not in binding:
            continue
        t = types.get(ptrs.get(tid, (0, 0))[1], ("?",))
        if t[0] == "sampler":
            k = "S"
        elif t[0] == "image":  # a texture only as a plain 2D image, as tools/ngsc takes it: no texel buffer, 3D, cube, array
            k = "W" if t[1] == 2 else "T" if t[2] else "?"
        elif t[0] == "struct":
            k = "B" if sc == 12 else "U"
        else:
            k = "?"
        out.append((dset.get(vid, 0), binding[vid], k))
    out.sort()
    return compute, out


def adopt(w):
    """Sword's AdoptSpirvModule: bindings 0, 1, 2 ... in (set, binding) order; then every set 0 (NG binds one set)
    and the compute entry point named main (tools/ngsc compiles "main")"""
    w = list(w)
    slots, sets, set_at = [], {}, []
    for i, op, n in instructions(w):
        if op == 54:  # OpFunction: the decorations are before it
            break
        if op == 71 and n >= 4:
            if w[i + 2] == 34:
                sets[w[i + 1]] = w[i + 3]
                set_at.append(i + 3)
            elif w[i + 2] == 33:
                slots.append([0, w[i + 3], i + 3, w[i + 1]])
    for s in slots:
        s[0] = sets.get(s[3], 0)
    slots.sort(key=lambda s: (s[0], s[1]))  # stable, as std::ranges::stable_sort
    for k, s in enumerate(slots):
        w[s[2]] = k
    for at in set_at:
        w[at] = 0
    out = w[:5]
    for i, op, n in instructions(w):
        ins = w[i:i + n]
        if op == 15 and ins[1] == 5:  # OpEntryPoint GLCompute <id> "name" <interface...>
            raw = struct.pack("<%dI" % (n - 3), *ins[3:])
            end = raw.index(b"\0")
            name_words = (end + 4) // 4
            if raw[:end] != b"main":
                rest = ins[3 + name_words:]
                ins = [0, 5, ins[2], struct.unpack("<I", b"main")[0], 0] + rest
                ins[0] = (len(ins) << 16) | 15
        out += ins
    return out


# --- the import ---

def compile_module(ngsc, words, tmp, stem, name):
    spv, ngs = os.path.join(tmp, stem + ".spv"), os.path.join(tmp, stem + ".ngs")
    with open(spv, "wb") as f:
        f.write(struct.pack("<%dI" % len(words), *words))
    r = subprocess.run([ngsc, spv, ngs], capture_output=True, text=True)
    if r.returncode != 0:
        msg = (r.stderr or r.stdout).strip().splitlines()
        raise Refused("NG's shader compiler refused %s: %s" % (name, msg[-1].split(": ", 2)[-1] if msg else "?"))
    with open(ngs, "rb") as f:
        return f.read()


def check_ngs_bindings(ngs, kinds, name):
    """the compiled bindings are the layout's (ngsc keeps the numbers; it may drop ones the code does not use)"""
    magic, header_bytes, code_bytes = struct.unpack_from("<III", ngs, 0)
    count = struct.unpack_from("<I", ngs, 56)[0]
    want = {"U": 1, "T": 6, "S": 5, "W": 4}
    for i in range(count):
        b, t, stride, off = struct.unpack_from("<BBHI", ngs, 64 + 8 * i)
        if b >= len(kinds) or want[kinds[b]] != t:
            raise Refused("%s: binding %d compiled as kind %d, the chain binds it as %s" % (name, b, t, kinds[b] if b < len(kinds) else "-"))
    return code_bytes


def import_dll(dll_path, out_path, ngsc, sets_wanted, allow_unknown, say=print):
    with open(dll_path, "rb") as f:
        data = f.read()
    key = (len(data), fnv64(data))
    version = KNOWN.get(key)
    if version:
        say("Lossless.dll: Lossless Scaling %s (%d bytes, id %016x)" % (version[0], key[0], key[1]))
    elif not allow_unknown:
        raise Refused("this Lossless.dll (%d bytes, id %016x) is not a version this tool knows (known: %s). "
                      "--allow-unknown imports it anyway if its shaders are where and what LSFG 3.1 has them; "
                      "NG's LSFG was never run with it" % (key[0], key[1], ", ".join(v[0] for v in KNOWN.values())))
    else:
        say("Lossless.dll: not a known version (%d bytes, id %016x); its structure decides (--allow-unknown)" % key)
    res = rcdata(data)
    modules, sets_done = [], 0
    with tempfile.TemporaryDirectory(prefix="lsfg-import-") as tmp:
        for set_name in sets_wanted:
            s = SETS[set_name]
            c = channels(s)
            done = {}
            for role, sid in enumerate(IDS[s]):
                rid = sid + NATIVE_FP16_OFFSET
                name = "%s %s (id %d, resource %d)" % (set_name, ROLES[role], sid, rid)
                blob = res.get(rid)
                if blob is None:
                    raise Refused("%s is not in the DLL: not a version with LSFG 3.1's shaders" % name)
                w = words_of(blob)
                if w is None:
                    raise Refused("%s is not SPIR-V" % name)
                compute, found = reflect(w)
                kinds = layout(role, c)
                got = "".join(k for _, _, k in found)
                if not compute or got != kinds:
                    raise Refused("%s binds %s where ps5-mvfg's chain binds %s%s" %
                                  (name, got or "nothing", kinds,
                                   " (? = a texel buffer, or a texture that is not plain 2D: NG binds neither)"
                                   if "?" in got else ""))
                if sid in done:
                    continue  # one module, two roles (gamma 0 and delta 0)
                ngs = compile_module(ngsc, adopt(w), tmp, "%s-%d" % (set_name, sid), name)
                check_ngs_bindings(ngs, kinds, name)
                done[sid] = (blob, ngs)
            for sid in sorted(done):
                blob, ngs = done[sid]
                modules.append((s, sid, fnv32(blob), len(blob), ngs))
            sets_done |= 1 << s
            say("%s set: %d modules compiled" % (set_name, len(done)))
    if version:
        say("module hashes (for KNOWN):", " ".join("%d:%08x" % (m[1], m[2]) for m in modules))
    # the file
    entries_at = 64
    at = entries_at + 32 * len(modules)
    body_entries, blobs = b"", b""
    for s, sid, ssum, sbytes, ngs in modules:
        at = (at + 15) & ~15
        pad = at - (entries_at + 32 * len(modules) + len(blobs))
        blobs += b"\0" * pad + ngs
        body_entries += struct.pack("<8I", s, sid, at, len(ngs), ssum, sbytes, fnv32(ngs), 0)
        at += len(ngs)
    body = body_entries + blobs
    header = struct.pack("<QIIIIQQIIIIQ", NGP_MAGIC, NGP_VERSION, 64, TOOL_VERSION, version[1] if version else 0,
                         key[0], key[1], len(modules), sets_done, NGS_MAGIC, 0, fnv64(body))
    with open(out_path, "wb") as f:
        f.write(header + body)
    say("wrote %s: %d bytes, %d modules. Copy it to /data/ps5-fg-ng/lsfg.ngp on the console. It is made from your "
        "own Lossless.dll: do not share it." % (out_path, len(header) + len(body), len(modules)))


def check_file(path, say=print):
    """the same checks as common/ng_lsfg_file.h ngp_check, and each .ngs's head"""
    with open(path, "rb") as f:
        d = f.read()
    if len(d) < 64:
        raise Refused("not an lsfg.ngp file")
    (magic, ver, hb, tool, dllv, dllb, dlls, count, sets, ngsm, _, bsum) = struct.unpack_from("<QIIIIQQIIIIQ", d, 0)
    if magic != NGP_MAGIC:
        raise Refused("not an lsfg.ngp file")
    if ver != NGP_VERSION or hb != 64 or ngsm != NGS_MAGIC:
        raise Refused("lsfg.ngp is from another version of the tool: make it again")
    if not 0 < count <= 64 or 64 + 32 * count > len(d) or fnv64(d[64:]) != bsum:
        raise Refused("lsfg.ngp is damaged: make it again")
    prev = None
    for i in range(count):
        s, sid, off, n, ssum, sbytes, nsum, _ = struct.unpack_from("<8I", d, 64 + 32 * i)
        if s > 1 or not sets >> s & 1 or off % 16 or off + n > len(d) or n < 64 or (prev and (s, sid) <= prev):
            raise Refused("lsfg.ngp is damaged: make it again")
        if struct.unpack_from("<I", d, off)[0] != NGS_MAGIC or fnv32(d[off:off + n]) != nsum:
            raise Refused("lsfg.ngp is damaged: make it again")
        prev = (s, sid)
    names = [k for k, v in SETS.items() if sets >> v & 1]
    say("%s: ok, %d modules, sets %s, from Lossless.dll %s (%d bytes), tool version %d" %
        (path, count, " ".join(names), "%d.%d.%d.%d" % (dllv >> 24, dllv >> 16 & 255, dllv >> 8 & 255, dllv & 255)
         if dllv else "not known", dllb, tool))


def main(argv):
    here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    p = argparse.ArgumentParser(description="Make lsfg.ngp for NG from your own Lossless.dll (docs/LSFG.md).")
    p.add_argument("dll", nargs="?", help="your Lossless.dll (Lossless Scaling's folder)")
    p.add_argument("-o", "--out", default="lsfg.ngp")
    p.add_argument("--ngsc", default=os.path.join(here, "build", "host", "ngsc"), help="NG's shader compiler (make ngsc)")
    p.add_argument("--sets", default="performance,quality", help="performance, quality, or both (the default)")
    p.add_argument("--allow-unknown", action="store_true", help="a DLL of another version, if its shaders fit")
    p.add_argument("--check", metavar="NGP", help="check an lsfg.ngp and say what is in it")
    a = p.parse_args(argv)
    try:
        if a.check:
            check_file(a.check)
            return 0
        if not a.dll:
            p.error("the path of your Lossless.dll is needed")
        sets = [s.strip() for s in a.sets.split(",") if s.strip()]
        if not sets or any(s not in SETS for s in sets):
            p.error("--sets takes performance, quality or both")
        if not os.access(a.ngsc, os.X_OK):
            raise Refused("NG's shader compiler is not at %s: build it with make ngsc (docs/TOOLCHAIN.md)" % a.ngsc)
        import_dll(a.dll, a.out, a.ngsc, sets, a.allow_unknown)
        return 0
    except (Refused, OSError) as e:
        print("lsfg_import: %s" % e, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
