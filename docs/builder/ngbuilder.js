/* ngbuilder.js - FGNG's LSFG 4 pack builder, the parts that need no compiler.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Runs in a browser (window.NGBuilder) and in node (require). Nothing here is Lossless Scaling's: it reads the
 * user's own Lossless.dll as data, checks its frame generation shaders against the check sums the kit knows
 * (lsfg4-data.js), and writes the pack (common/ng_pack.h) the way tools/ngpack.py does, byte for byte.
 */
(function (root, factory) {
    if (typeof module === "object" && module.exports)
        module.exports = factory();
    else
        root.NGBuilder = factory();
})(typeof self !== "undefined" ? self : this, function () {
    "use strict";

    class BuildError extends Error {
        constructor(message, code) {
            super(message);
            this.name = "BuildError";
            this.code = code || "error";
        }
    }

    // ------------------------------------------------------------------------------------------ check sums

    async function sha256hex(bytes) {
        const digest = await globalThis.crypto.subtle.digest("SHA-256", bytes);
        return Array.from(new Uint8Array(digest), (b) => b.toString(16).padStart(2, "0")).join("");
    }

    // ------------------------------------------------------------------------------------------ the DLL

    /* The resources of one type (10 RCDATA, 16 version) of a PE file, read as data: Map id -> [Uint8Array, ...] (one
     * per language). Nothing of the file is run. Throws BuildError("not-pe") for a file that is no PE image. */
    function readResources(bytes, wantType) {
        const u8 = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes);
        const dv = new DataView(u8.buffer, u8.byteOffset, u8.byteLength);
        const len = u8.byteLength;
        const notPe = (why) => new BuildError("This is not a Windows DLL (" + why + ").", "not-pe");
        const u16 = (at) => {
            if (at < 0 || at + 2 > len)
                throw notPe("it ends too early");
            return dv.getUint16(at, true);
        };
        const u32 = (at) => {
            if (at < 0 || at + 4 > len)
                throw notPe("it ends too early");
            return dv.getUint32(at, true);
        };
        if (len < 64 || u16(0) !== 0x5a4d)
            throw notPe("no MZ header");
        const pe = u32(0x3c);
        if (u32(pe) !== 0x00004550)
            throw notPe("no PE header");
        const coff = pe + 4;
        const sections = u16(coff + 2);
        const optSize = u16(coff + 16);
        const opt = coff + 20;
        const magic = u16(opt);
        let dirs, ndirs;
        if (magic === 0x20b) {
            ndirs = u32(opt + 108);
            dirs = opt + 112;
        } else if (magic === 0x10b) {
            ndirs = u32(opt + 92);
            dirs = opt + 96;
        } else {
            throw notPe("unknown optional header");
        }
        if (ndirs < 3)
            return new Map();
        const resRva = u32(dirs + 2 * 8);
        if (resRva === 0)
            return new Map();
        const table = opt + optSize;
        const secs = [];
        for (let i = 0; i < sections; i++) {
            const s = table + i * 40;
            secs.push({ va: u32(s + 12), vsize: u32(s + 8), raw: u32(s + 20), rawSize: u32(s + 16) });
        }
        const fileAt = (rva, size) => {
            for (const s of secs) {
                const span = Math.max(s.vsize, s.rawSize);
                if (rva >= s.va && rva + size <= s.va + span) {
                    const at = s.raw + (rva - s.va);
                    if (rva - s.va + size > s.rawSize || at + size > len)
                        throw notPe("a resource lies outside the file");
                    return at;
                }
            }
            throw notPe("a resource lies in no section");
        };
        const base = fileAt(resRva, 16);
        const entries = (dirAt) => {
            const named = u16(dirAt + 12), ids = u16(dirAt + 14);
            const out = [];
            for (let i = 0; i < named + ids; i++) {
                const e = dirAt + 16 + i * 8;
                const name = u32(e), off = u32(e + 4);
                out.push({ named: (name & 0x80000000) !== 0, id: name & 0x7fffffff,
                           dir: (off & 0x80000000) !== 0, at: base + (off & 0x7fffffff) });
            }
            return out;
        };
        const found = new Map();
        for (const type of entries(base)) {
            if (type.named || type.id !== wantType || !type.dir)
                continue;
            for (const name of entries(type.at)) {
                if (name.named || !name.dir)
                    continue;
                const list = [];
                for (const lang of entries(name.at)) {
                    if (lang.dir)
                        continue;
                    const rva = u32(lang.at), size = u32(lang.at + 4);
                    const at = fileAt(rva, size);
                    list.push(u8.subarray(at, at + size));
                }
                if (list.length)
                    found.set(name.id, list);
            }
        }
        return found;
    }

    function readRcdata(bytes) {
        return readResources(bytes, 10);
    }

    /* The file version of a PE file ("3.3.0.0"), or null: VS_FIXEDFILEINFO of its version resource. */
    function fileVersion(bytes) {
        let list;
        try {
            list = readResources(bytes, 16);
        } catch (e) {
            return null;
        }
        for (const [, langs] of list) {
            for (const v of langs) {
                const dv = new DataView(v.buffer, v.byteOffset, v.byteLength);
                for (let at = 0; at + 52 <= v.byteLength; at += 4) {
                    if (dv.getUint32(at, true) === 0xfeef04bd) {
                        const ms = dv.getUint32(at + 8, true), ls = dv.getUint32(at + 12, true);
                        return [ms >>> 16, ms & 0xffff, ls >>> 16, ls & 0xffff].join(".");
                    }
                }
            }
        }
        return null;
    }

    /* The frame generation shaders out of Lossless.dll, each the one the kit knows (data.resources: id -> sha256).
     * Returns Map id -> Uint8Array; refuses a DLL that is not the build the kit was made for. */
    async function shadersOfDll(bytes, data) {
        const rc = readRcdata(bytes);
        const ids = Object.keys(data.resources).map(Number).sort((a, b) => a - b);
        const out = new Map();
        const missing = [], differ = [];
        for (const id of ids) {
            const list = rc.get(id);
            if (!list) {
                missing.push(id);
                continue;
            }
            let hit = null;
            for (const res of list) {
                if (await sha256hex(res) === data.resources[id]) {
                    hit = res;
                    break;
                }
            }
            if (hit)
                out.set(id, hit);
            else
                differ.push(id);
        }
        const version = fileVersion(bytes);
        const yours = version ? " (yours is file version " + version + ")" : "";
        if (missing.length === ids.length)
            throw new BuildError("This file has none of the frame generation shaders of Lossless Scaling 4.0" + yours +
                                 ". Is it Lossless.dll from Lossless Scaling (Steam), updated to the version with LSFG 4.0?", "no-shaders");
        if (missing.length || differ.length) {
            const n = ids.length;
            const parts = [];
            if (missing.length)
                parts.push(missing.length + " of its " + n + " frame generation shaders " + (missing.length === 1 ? "is" : "are") + " missing");
            if (differ.length) {
                const are = differ.length === 1 ? " is" : " are";
                parts.push(missing.length ? differ.length + are + " different"
                                          : differ.length + " of its " + n + " frame generation shaders" + are + " different");
            }
            throw new BuildError("This Lossless.dll is not the build the builder was made for" + yours + ": " + parts.join(", ") +
                                 ". The builder needs " + data.dllBuild + ". No pack is made from it. Update Lossless Scaling " +
                                 "in Steam and try again; if yours is newer than the builder, tell us in the testers' channel.", "other-build");
        }
        return out;
    }

    // ------------------------------------------------------------------------------------------ the pack (tools/ngpack.py)

    const NGP_MAGIC = 0x3150474e;
    const NGP_NONE = 0xffffffff;
    const FORMATS = { rgba8: 0, r8: 1, rgba16f: 2, rg16f: 3, r16f: 4 };
    const ROLES = { work: 0, newer: 1, added: 2, older: 3, scratch: 4 };
    const KINDS = { real: 0, added: 1 };

    function int(s) {
        if (typeof s !== "string" || !/^[+-]?\d+$/.test(s))
            throw new TypeError("not a number: " + s);
        return parseInt(s, 10);
    }

    function lookup(table, key) {
        if (!Object.prototype.hasOwnProperty.call(table, key))
            throw new TypeError("unknown " + key);
        return table[key];
    }

    function fromHex(s) {
        if (s.length % 2 || !/^[0-9a-fA-F]*$/.test(s))
            throw new TypeError("not hexadecimal bytes: " + s);
        const out = new Uint8Array(s.length / 2);
        for (let i = 0; i < out.length; i++)
            out[i] = parseInt(s.substr(i * 2, 2), 16);
        return out;
    }

    function parsePackText(text, path) {
        const die = (what) => {
            throw new BuildError("ngpack: " + what, "pack-text");
        };
        const g = { frame: null, states: null, block: new Uint8Array(0), phase: NGP_NONE, images: [], shaders: [], lists: [] };
        const imageAt = new Map(), shaderAt = new Map();
        let ended = false;
        const lines = text.split(/\r\n|\r|\n/);
        if (lines.length && lines[lines.length - 1] === "")
            lines.pop();
        lines.forEach((raw, i) => {
            const words = raw.split("#", 1)[0].split(/\s+/).filter(Boolean);
            if (!words.length)
                return;
            const here = path + ":" + (i + 1) + ": ";
            if (ended)
                die(here + "text after end");
            const key = words[0], args = words.slice(1);
            try {
                if (key === "ngpack") {
                    if (args.length !== 1 || args[0] !== "1")
                        die(here + "not a version 1 text");
                } else if (key === "frame") {
                    g.frame = [int(args[0]), int(args[1])];
                } else if (key === "states") {
                    g.states = int(args[0]);
                } else if (key === "block") {
                    g.block = fromHex(args[0]);
                    if (args.length === 3 && args[1] === "phase")
                        g.phase = int(args[2]);
                    else if (args.length !== 1)
                        die(here + "block <hex> [phase <offset>]");
                } else if (key === "image") {
                    if (args.length !== 5)
                        throw new TypeError("image takes 5 words");
                    const [name, fmt, w, h, role] = args;
                    if (imageAt.has(name))
                        die(here + "image " + name + " twice");
                    imageAt.set(name, g.images.length);
                    g.images.push([int(w), int(h), lookup(FORMATS, fmt), lookup(ROLES, role)]);
                } else if (key === "shader") {
                    if (args.length !== 2)
                        throw new TypeError("shader takes 2 words");
                    const [name, file] = args;
                    if (shaderAt.has(name))
                        die(here + "shader " + name + " twice");
                    shaderAt.set(name, g.shaders.length);
                    g.shaders.push(file);
                } else if (key === "list") {
                    g.lists.push({ kind: lookup(KINDS, args[0]), state: int(args[1]), passes: [] });
                } else if (key === "pass") {
                    if (!shaderAt.has(args[0]))
                        throw new TypeError("unknown shader " + args[0]);
                    g.lists[g.lists.length - 1].passes.push({ shader: shaderAt.get(args[0]), gx: int(args[1]), gy: int(args[2]), binds: [] });
                } else if (key === "bind") {
                    const l = g.lists[g.lists.length - 1];
                    const binds = l.passes[l.passes.length - 1].binds;
                    const n = int(args[0]);
                    const img = (name) => {
                        if (!imageAt.has(name))
                            throw new TypeError("unknown image " + name);
                        return imageAt.get(name);
                    };
                    if (args[1] === "block" && args.length === 2)
                        binds.push([n, 0, 0, 0, 0]);
                    else if (args[1] === "read" && args.length === 5)
                        binds.push([n, 1, lookup({ clamp: 0, zero: 1 }, args[3]), lookup({ linear: 0, nearest: 1 }, args[4]), img(args[2])]);
                    else if (args[1] === "write" && args.length === 3)
                        binds.push([n, 2, 0, 0, img(args[2])]);
                    else
                        die(here + "bind <number> block | read <image> clamp|zero linear|nearest | write <image>");
                } else if (key === "end") {
                    ended = true;
                } else {
                    die(here + "unknown statement " + key);
                }
            } catch (e) {
                if (e instanceof BuildError)
                    throw e;
                die(here + "cannot read this line (" + e.message + ")");
            }
        });
        if (!ended)
            die(path + ": no end line (a cut file?)");
        if (g.frame === null || g.states === null)
            die(path + ": frame and states are needed");
        const cmp = (a, b) => {
            for (let i = 0; i < a.length; i++)
                if (a[i] !== b[i])
                    return a[i] - b[i];
            return 0;
        };
        for (const l of g.lists)
            for (const p of l.passes)
                p.binds.sort(cmp);
        return g;
    }

    class Bytes {
        constructor() {
            this.buf = new Uint8Array(1 << 16);
            this.length = 0;
        }
        room(n) {
            if (this.length + n <= this.buf.length)
                return;
            let size = this.buf.length;
            while (size < this.length + n)
                size *= 2;
            const b = new Uint8Array(size);
            b.set(this.buf.subarray(0, this.length));
            this.buf = b;
        }
        push(data) {
            this.room(data.length);
            this.buf.set(data, this.length);
            this.length += data.length;
        }
        zeros(n) {
            this.room(n);
            this.buf.fill(0, this.length, this.length + n);
            this.length += n;
        }
        bytes() {
            return this.buf.slice(0, this.length);
        }
    }

    // little-endian struct.pack for the codes ngpack.py uses: B H I
    function pack(fmt, ...values) {
        const sizes = { B: 1, H: 2, I: 4 };
        let n = 0;
        for (const c of fmt)
            n += sizes[c];
        const out = new Uint8Array(n);
        const dv = new DataView(out.buffer);
        let at = 0;
        [...fmt].forEach((c, i) => {
            const v = values[i];
            const max = c === "B" ? 0xff : c === "H" ? 0xffff : 0xffffffff;
            if (!Number.isInteger(v) || v < 0 || v > max)
                throw new BuildError("ngpack: a value does not fit its field (" + v + ")", "pack-range");
            if (c === "B")
                dv.setUint8(at, v);
            else if (c === "H")
                dv.setUint16(at, v, true);
            else
                dv.setUint32(at, v, true);
            at += sizes[c];
        });
        return out;
    }

    function concat(parts) {
        const b = new Bytes();
        for (const p of parts)
            b.push(p);
        return b.bytes();
    }

    function sum32(data) {
        let s = 2166136261;
        for (let i = 0; i < data.length; i++)
            s = Math.imul(s ^ (i >= 12 && i < 16 ? 0 : data[i]), 16777619) >>> 0;
        return s >>> 0;
    }

    /* The pack of graph g; shaderFile(name) gives the bytes of a .ngs file named in the text. */
    function buildPack(g, shaderFile) {
        const out = new Bytes();
        out.zeros(96);
        const append = (data, align) => {
            while (out.length % align)
                out.zeros(1);
            const at = out.length;
            out.push(data);
            return at;
        };
        const imagesAt = append(concat(g.images.map(([w, h, f, r]) => pack("HHBBH", w, h, f, r, 0))), 4);
        const places = [];
        for (const file of g.shaders) {
            const data = shaderFile(file);
            if (!data)
                throw new BuildError("ngpack: no shader file " + file, "pack-shader");
            places.push([append(data, 16), data.length]);
        }
        const shadersAt = append(concat(places.map(([at, n]) => pack("II", at, n))), 4);
        const lists = [], passes = [], binds = [];
        let passCount = 0, bindCount = 0;
        for (const l of g.lists) {
            lists.push(pack("BBHII", l.kind, l.state, 0, passCount, l.passes.length));
            for (const p of l.passes) {
                passes.push(pack("HHHHI", p.shader, p.gx, p.gy, p.binds.length, bindCount));
                for (const [n, kind, edge, nearest, image] of p.binds)
                    binds.push(pack("BBBBHH", n, kind, edge, nearest, image, 0));
                bindCount += p.binds.length;
            }
            passCount += l.passes.length;
        }
        const listsAt = append(concat(lists), 4);
        const passesAt = append(concat(passes), 4);
        const bindsAt = append(concat(binds), 4);
        const blockAt = g.block.length ? append(g.block, 4) : 0;
        const file = out.bytes();
        const header = pack("IIIIIIIIIIIIIIIIIIIIIIII", NGP_MAGIC, 96, file.length, 0, g.frame[0], g.frame[1], g.states,
                            g.images.length, imagesAt, g.shaders.length, shadersAt, g.lists.length, listsAt,
                            passCount, passesAt, bindCount, bindsAt, g.block.length, blockAt, g.phase, 0, 0, 0, 0);
        file.set(header, 0);
        new DataView(file.buffer).setUint32(12, sum32(file), true);
        return file;
    }

    // ------------------------------------------------------------------------------------------ the whole build

    const tick = () => new Promise((r) => setTimeout(r, 0));

    /* The 32 shaders compiled for the PS5's GPU: Map "401.ngs" -> bytes. The kit's step 3 (make-pack.sh): the shader's
     * disassembly translated to GLSL (dxbc2glsl.js), then glslang -V --target-env vulkan1.1, spirv-opt -Os
     * --strip-debug --target-env=vulkan1.1 and ngsc, here as the WebAssembly builds in `compilers`. */
    async function compileShaders(shaders, data, dx, compilers, progress) {
        const out = new Map();
        let k = 0;
        for (const [name, id, formats] of data.shaders) {
            progress && progress("compile", k, data.shaders.length, name);
            await tick();
            const what = (step, e) => new BuildError("Shader " + name + ": " + step + " failed (" + (e && e.message || e) + ").", "compile");
            let glsl, spv, opt, ngs;
            try {
                glsl = dx.translate(dx.asmOfDxbc(shaders.get(Number(id))), { input: "RCDATA_" + id + ".dxbc.asm", output: name + ".comp", uavFormat: formats });
            } catch (e) {
                throw what("the translation", e);
            }
            try {
                spv = await compilers.glslang(glsl);
            } catch (e) {
                throw what("glslang", e);
            }
            try {
                opt = await compilers.spirvOpt(spv);
            } catch (e) {
                throw what("spirv-opt", e);
            }
            try {
                ngs = await compilers.ngsc(opt);
            } catch (e) {
                throw what("the PS5 compiler", e);
            }
            out.set(name + ".ngs", ngs);
            k++;
        }
        progress && progress("compile", k, data.shaders.length, "");
        return out;
    }

    /* The kit's step 4: the pack for flow scale `flow` (50, 33, 25), checked against the pack that was checked. */
    // a pack's pass graph text: as it is (text), or gzipped in base64 (gz), unpacked only when that pack is made
    async function packText(p) {
        if (typeof p.text === "string")
            return p.text;
        const bin = Uint8Array.from(atob(p.gz), (c) => c.charCodeAt(0));
        return await new Response(new Blob([bin]).stream().pipeThrough(new DecompressionStream("gzip"))).text();
    }

    async function packFor(ngs, data, size, flow) {
        const p = data.packs[size] && data.packs[size][flow];
        if (!p)
            throw new BuildError("No pack for " + size + " at flow scale " + flow + ".", "flow");
        const pack = buildPack(parsePackText(await packText(p), "pack_" + size + "_f" + flow + ".txt"), (f) => ngs.get(f));
        const sum = await sha256hex(pack);
        if (sum !== p.sha256)
            throw new BuildError("The pack came out DIFFERENT from the one that was checked (sha256 " + sum + "). Do not put " +
                                 "it on a console; tell us in the testers' channel which browser you used.", "different");
        return { pack, sha256: sum };
    }

    return { BuildError, sha256hex, readRcdata, fileVersion, shadersOfDll, parsePackText, buildPack, sum32, compileShaders, packText, packFor };
});
