#!/usr/bin/env python3
# lsfg_import_test.py - tools/lsfg_import.py on a SYNTHETIC Lossless.dll. A PC test.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   python3 -I tests/host/lsfg_import_test.py <ngsc> <out dir>
#
# No real Lossless.dll is on this machine or in this tree, and none may be. This test makes a stand-in: a minimal
# Windows DLL (PE32+) whose RCDATA resources, at lsfg-vk's ids + 49, hold tiny compute shaders compiled here from
# NG's own GLSL (glslangValidator), each binding what ps5-mvfg's chain binds for that module (U uniform buffer,
# S sampler, T texture, W storage image), with sparse binding numbers, a second descriptor set, a renamed entry point
# and FP16 code, as the real modules may have. Then: the import, the container read back, and every refusal.
# It writes <out dir>/lsfg_test.ngp (both sets) and lsfg_test_perf.ngp (performance only) for inject_test, whose
# stand-in GPU checks the core's pass plan against them. What the real modules hold stays unproven: see docs/LSFG.md.
import importlib.util
import os
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
spec = importlib.util.spec_from_file_location("lsfg_import", os.path.join(HERE, "tools", "lsfg_import.py"))
li = importlib.util.module_from_spec(spec)
spec.loader.exec_module(li)

fails = 0


def expect(cond, what):
    global fails
    if not cond:
        print("FAIL:", what)
        fails += 1


# --- stand-in modules ---

def glsl(sid, kinds, fmt_out, fp16=False, set1_w=False, push=False):
    """a compute shader binding `kinds` in order, every binding used; sid makes each one's code its own"""
    lines = ["#version 450"]
    if fp16:
        lines.append("#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require")
    lines.append("layout(local_size_x = 8, local_size_y = 8) in;")
    ns = kinds.count("S")
    si = ti = wi = 0
    body = ["    ivec2 p = ivec2(gl_GlobalInvocationID.xy);", "    vec2 uv = (vec2(p) + 0.5) / 64.0;",
            "    vec4 v = vec4(%d.0 / 1024.0);" % sid]
    for i, k in enumerate(kinds):
        b = 3 * i + 2  # sparse: the import numbers them 0, 1, 2 ...
        st = 1 if (set1_w and k == "W") else 0
        if k == "U":
            lines.append("layout(set = %d, binding = %d) uniform C { uvec2 o; uint f0, f1, ack, hdr; float inv, ts, ui; } c;" % (st, b))
            body.append("    v *= c.ts + c.inv + float(c.f0 + c.f1);")
        elif k == "S":
            lines.append("layout(set = %d, binding = %d) uniform sampler s%d;" % (st, b, si))
            si += 1
        elif k == "T":
            lines.append("layout(set = %d, binding = %d) uniform texture2D t%d;" % (st, b, ti))
            body.append("    v += textureLod(sampler2D(t%d, s%d), uv, 0.0);" % (ti, ti % ns))
            ti += 1
        else:
            fmt = fmt_out(wi)
            lines.append("layout(set = %d, binding = %d%s) uniform writeonly image2D w%d;" % (st, b, ", " + fmt if fmt else "", wi))
            wi += 1
    if push:
        lines.append("layout(push_constant) uniform P { float k; } pc;")
        body.append("    v *= pc.k;")
    if fp16:
        body.append("    f16vec4 hv = f16vec4(v) * float16_t(0.5);")
        body.append("    v = vec4(hv) * 2.0;")
    for k in range(wi):
        body.append("    imageStore(w%d, p, v + vec4(%d.0));" % (k, k))
    return "\n".join(lines + ["void main()", "{"] + body + ["}"]) + "\n"


def out_formats(role_name):
    if role_name in ("mipmaps", "beta 4"):
        return lambda i: "r8"
    if role_name in ("gamma 4", "delta 4", "delta 9"):
        return lambda i: "rgba16f"
    if role_name == "generate":
        return lambda i: None  # the real one writes without a format (Sword's lsfg_hdr.inc)
    return lambda i: "rgba8"


def compile_glsl(src, tmp, name, entry=None):
    comp, spv = os.path.join(tmp, name + ".comp"), os.path.join(tmp, name + ".spv")
    with open(comp, "w") as f:
        f.write(src)
    cmd = ["glslangValidator", "-V", "--target-env", "vulkan1.1", "-o", spv, comp]
    if entry:
        cmd[1:1] = ["-e", entry, "--source-entrypoint", "main"]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        print(r.stdout, r.stderr)
        raise SystemExit("glslangValidator failed on " + name)
    with open(spv, "rb") as f:
        return f.read()


def stand_ins(tmp):
    """resource id -> SPIR-V, for both sets"""
    res = {}
    for s in (0, 1):
        for role, sid in enumerate(li.IDS[s]):
            rid = sid + li.NATIVE_FP16_OFFSET
            if rid in res:
                continue
            kinds = li.layout(role, li.channels(s))
            src = glsl(sid, kinds, out_formats(li.ROLES[role]), fp16=sid in (280, 257), set1_w=sid in (298, 275))
            res[rid] = compile_glsl(src, tmp, "m%d" % sid, entry="lsfg_cs" if sid == 256 else None)
    return res


# --- a minimal PE32+ DLL with RCDATA resources ---

def make_dll(resources):
    ids = sorted(resources)
    # the resource section: root (2 types: an icon type to skip, RCDATA), RCDATA's names (+ one named to skip),
    # a language directory per name, a data entry per name, the data
    root_n, type_n = 2, len(ids) + 1
    root = 0
    type10 = root + 16 + 8 * root_n
    type3 = type10 + 16 + 8 * type_n
    names = type3 + 16  # the icon type: an empty directory
    leaves = names + len(ids) * (16 + 8)
    data_at = leaves + len(ids) * 16
    blobs, offsets = b"", []
    for rid in ids:
        offsets.append(data_at + len(blobs))
        blobs += resources[rid] + b"\0" * (-len(resources[rid]) % 4)
    sec = bytearray(data_at + len(blobs))
    struct.pack_into("<IIHHHH", sec, root, 0, 0, 4, 0, 0, root_n)
    struct.pack_into("<II", sec, root + 16, 3, type3 | 0x80000000)
    struct.pack_into("<II", sec, root + 24, 10, type10 | 0x80000000)
    struct.pack_into("<IIHHHH", sec, type10, 0, 0, 4, 0, 1, len(ids))
    struct.pack_into("<II", sec, type10 + 16, 0x80000000 | names, names | 0x80000000)  # a named entry: skipped
    struct.pack_into("<IIHHHH", sec, type3, 0, 0, 4, 0, 0, 0)
    for i, rid in enumerate(ids):
        d = names + i * 24
        struct.pack_into("<II", sec, type10 + 24 + 8 * i, rid, d | 0x80000000)
        struct.pack_into("<IIHHHH", sec, d, 0, 0, 4, 0, 0, 1)
        struct.pack_into("<II", sec, d + 16, 0x409, leaves + 16 * i)
        struct.pack_into("<IIII", sec, leaves + 16 * i, 0x1000 + offsets[i], len(resources[rid]), 0, 0)
    sec[data_at:] = blobs
    raw = 0x200
    head = bytearray(raw)
    struct.pack_into("<H", head, 0, 0x5A4D)
    struct.pack_into("<I", head, 0x3C, 0x40)
    struct.pack_into("<I", head, 0x40, 0x00004550)
    struct.pack_into("<HHIIIHH", head, 0x44, 0x8664, 1, 0, 0, 0, 240, 0x2022)
    opt = 0x58
    struct.pack_into("<H", head, opt, 0x20B)
    struct.pack_into("<I", head, opt + 108, 16)  # NumberOfRvaAndSizes
    struct.pack_into("<II", head, opt + 112 + 2 * 8, 0x1000, len(sec))
    s = opt + 240
    head[s:s + 8] = b".rsrc\0\0\0"
    struct.pack_into("<IIII", head, s + 8, len(sec), 0x1000, len(sec), raw)
    struct.pack_into("<I", head, s + 36, 0x40000040)
    return bytes(head) + bytes(sec)


# --- the tests ---

def run(ngsc, args):
    r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "tools", "lsfg_import.py")] + args + ["--ngsc", ngsc],
                       capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def parse(path):
    with open(path, "rb") as f:
        d = f.read()
    h = struct.unpack_from("<QIIIIQQIIIIQ", d, 0)
    entries = [struct.unpack_from("<8I", d, 64 + 32 * i) for i in range(h[7])]
    return d, h, entries


def main():
    ngsc, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="lsfg-test-") as tmp:
        res = stand_ins(tmp)
        dll = os.path.join(tmp, "Lossless.dll")
        with open(dll, "wb") as f:
            f.write(make_dll(res))
        ngp = os.path.join(out, "lsfg_test.ngp")
        if os.path.exists(ngp):
            os.remove(ngp)

        # a DLL of no known version is refused, and says which versions are known
        rc, text = run(ngsc, [dll, "-o", ngp])
        expect(rc == 1 and "not a version this tool knows" in text and "3.2.2.0" in text and not os.path.exists(ngp),
               "an unknown DLL refused: " + text)

        # with --allow-unknown: both sets, every module compiled, the file reads back
        rc, text = run(ngsc, [dll, "-o", ngp, "--allow-unknown"])
        expect(rc == 0 and "performance set: 25 modules" in text and "quality set: 25 modules" in text, "import: " + text)
        rc, text = run(ngsc, ["--check", ngp])
        expect(rc == 0 and "ok, 50 modules, sets performance quality" in text and "not known" in text, "check: " + text)
        d, h, entries = parse(ngp)
        expect(h[0] == li.NGP_MAGIC and h[1] == 1 and h[4] == 0 and h[8] == 3 and h[9] == li.NGS_MAGIC, "header")
        expect(h[5] == os.path.getsize(dll) and h[6] == li.fnv64(open(dll, "rb").read()), "the DLL's size and id")
        for s, sid, off, n, ssum, sbytes, nsum, _ in entries:
            blob = res[sid + 49]
            expect(ssum == li.fnv32(blob) and sbytes == len(blob), "module %d's hash" % sid)
            role = li.IDS[s].index(sid)
            kinds = li.layout(role, li.channels(s))
            count = struct.unpack_from("<I", d, off + 56)[0]
            nums = [struct.unpack_from("<B", d, off + 64 + 8 * i)[0] for i in range(count)]
            # every binding kept, numbered 0, 1, 2 ... in order (the sparse numbers and the second set renumbered)
            expect(nums == list(range(len(kinds))), "module %d: bindings %s" % (sid, nums))
            if sid in (290, 267):  # separate samplers and textures each take a 48-byte entry
                offs = [struct.unpack_from("<I", d, off + 64 + 8 * i + 4)[0] for i in range(count)]
                expect(offs[:2] == [0, 48], "module %d: sampler and texture entries %s" % (sid, offs))

        # the renamed entry point was needed: the module as it is in the DLL does not compile
        raw = os.path.join(tmp, "raw256.spv")
        with open(raw, "wb") as f:
            f.write(res[256 + 49])
        r = subprocess.run([ngsc, raw, raw + ".ngs"], capture_output=True, text=True)
        expect(r.returncode != 0, "module 256 compiles only after its entry point is named main")

        # the same DLL as a known version: its version goes into the file
        li.KNOWN[(os.path.getsize(dll), li.fnv64(open(dll, "rb").read()))] = ("9.9.9.9", 0x09090909)
        known = os.path.join(tmp, "known.ngp")
        said = []
        li.import_dll(dll, known, ngsc, ["performance"], False, say=lambda *a: said.append(" ".join(map(str, a))))
        expect(parse(known)[1][4] == 0x09090909 and any("module hashes" in x for x in said), "a known version")

        # performance only, for inject_test (lsfg_perf = 0 must then find no quality set)
        perf = os.path.join(out, "lsfg_test_perf.ngp")
        rc, text = run(ngsc, [dll, "-o", perf, "--allow-unknown", "--sets", "performance"])
        expect(rc == 0 and parse(perf)[1][7] == 25 and parse(perf)[1][8] == 1, "performance only: " + text)

        # refusals, each with what is wrong in plain words
        def refused(blob_or_res, words, label, extra=()):
            path = os.path.join(tmp, "bad.dll")
            with open(path, "wb") as f:
                f.write(blob_or_res if isinstance(blob_or_res, bytes) else make_dll(blob_or_res))
            bad_out = os.path.join(tmp, "bad.ngp")
            rc, text = run(ngsc, [path, "-o", bad_out, "--allow-unknown"] + list(extra))
            expect(rc == 1 and words in text and not os.path.exists(bad_out), "%s: %s" % (label, text.strip()))

        refused(b"\x7fELF" + bytes(200), "not a Windows DLL", "not a PE")
        refused(make_dll(res)[:0x300], "", "cut short")
        r2 = dict(res)
        del r2[281 + 49]
        refused(r2, "performance delta 5 (id 281, resource 330) is not in the DLL", "a module missing")
        r2 = dict(res)
        r2[300 + 49] = bytes(64)
        refused(r2, "(id 300, resource 349) is not SPIR-V", "not SPIR-V")
        r2 = dict(res)
        r2[291 + 49] = compile_glsl(glsl(291, "STWW", out_formats("")), tmp, "wrong")
        refused(r2, "binds STWW where ps5-mvfg's chain binds STW", "a wrong layout")
        # review: a texture that is a texel buffer, or not plain 2D, is no T (it would be bound as a 2D T#)
        for label, decl, read in (("a texel buffer", "textureBuffer", "texelFetch(samplerBuffer(t0, s0), p.x)"),
                                  ("a 2D array texture", "texture2DArray", "textureLod(sampler2DArray(t0, s0), vec3(uv, 0.0), 0.0)"),
                                  ("a 3D texture", "texture3D", "textureLod(sampler3D(t0, s0), vec3(uv, 0.0), 0.0)")):
            src = ("#version 450\nlayout(local_size_x = 8, local_size_y = 8) in;\n"
                   "layout(binding = 0) uniform sampler s0;\nlayout(binding = 1) uniform %s t0;\n"
                   "layout(binding = 2, rgba8) uniform writeonly image2D w0;\n"
                   "void main()\n{\n    ivec2 p = ivec2(gl_GlobalInvocationID.xy);\n    vec2 uv = (vec2(p) + 0.5) / 64.0;\n"
                   "    imageStore(w0, p, %s);\n}\n" % (decl, read))
            spv = compile_glsl(src, tmp, "kind")
            r2 = dict(res)
            r2[291 + 49] = spv
            refused(r2, "binds S?W where ps5-mvfg's chain binds STW (? = a texel buffer", "%s at a T place" % label)
            raw = os.path.join(tmp, "kind.spv")
            r = subprocess.run([ngsc, raw, raw + ".ngs"], capture_output=True, text=True)
            expect(r.returncode != 0 and "a texel buffer, or a texture that is not plain 2D" in r.stdout + r.stderr,
                   "ngsc refuses %s: %s" % (label, (r.stdout + r.stderr).strip()))
        r2 = dict(res)
        r2[293 + 49] = compile_glsl(glsl(293, li.layout(5, 2), out_formats(""), push=True), tmp, "push")
        refused(r2, "NG's shader compiler refused performance alpha 3", "a module ngsc cannot take")
        r2 = {k: v for k, v in res.items() if k <= 302 + 49 and k >= 280 + 49 or k in (304, 305)}
        refused(r2, "quality alpha 0 (id 267, resource 316) is not in the DLL", "no quality set")

        # the container's own checks (the loader's and the core's are the same: common/ng_lsfg_file.h)
        with open(ngp, "rb") as f:
            good = bytearray(f.read())
        for label, at, words in (("a byte of a shader", len(good) - 9, "damaged"), ("the version", 8, "another version"),
                                 ("the magic", 0, "not an lsfg.ngp")):
            bad = bytearray(good)
            bad[at] ^= 0x10
            path = os.path.join(tmp, "bad.ngp")
            with open(path, "wb") as f:
                f.write(bad)
            rc, text = run(ngsc, ["--check", path])
            expect(rc == 1 and words in text, "--check, %s changed: %s" % (label, text.strip()))
    print("%s lsfg_import_test" % ("FAILED" if fails else "ok"))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
