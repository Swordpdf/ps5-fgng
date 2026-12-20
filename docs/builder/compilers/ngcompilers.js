/* ngcompilers.js - the pack kit's three shader compilers as WebAssembly, for the LSFG 4 pack builder page.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 *   glslang 16.2.0 (Khronos)           GLSL -> SPIR-V           glslang -V --target-env vulkan1.1
 *   spirv-opt 2026.1 (SPIRV-Tools)     SPIR-V -> smaller SPIR-V spirv-opt -Os --strip-debug --target-env=vulkan1.1
 *   ngsc (FGNG, opengnm-psbc + Mesa)   SPIR-V -> PS5 GPU code   ngsc in.spv out.ngs
 *
 * The same programs as the kit's, built with emscripten (compilers/README.md says how). Each is the program's own
 * main(), run on files in memory; every shader gets a fresh instance of the compiled module, as every run of the
 * kit's programs is a fresh process.
 *
 *   NGCompilers.load(progress) -> { glslang(text), spirvOpt(bytes), ngsc(bytes), credits }   each run: Uint8Array
 */
(function (root) {
    "use strict";

    const TOOLS = [
        { key: "glslang", script: "glslang.js", wasm: "glslang.wasm", factory: "NGGlslang" },
        { key: "spirvOpt", script: "spirv-opt.js", wasm: "spirv-opt.wasm", factory: "NGSpirvOpt" },
        { key: "ngsc", script: "ngsc.js", wasm: "ngsc.wasm", factory: "NGNgsc" },
    ];
    const CREDITS = "glslang and SPIRV-Tools (Khronos, BSD and Apache-2.0), opengnm-psbc and Mesa (MIT) with " +
                    "FGNG's ngsc (GPL-3.0-or-later), compiled to WebAssembly";

    const isNode = typeof process === "object" && process.versions && process.versions.node && typeof window === "undefined";
    const here = (function () {
        if (isNode) return __dirname + "/";
        const s = typeof document !== "undefined" && document.currentScript;
        return s && s.src ? new URL(".", s.src).href : "compilers/";
    })();

    function loadScript(url) {
        return new Promise((ok, fail) => {
            const s = document.createElement("script");
            s.src = url;
            s.onload = ok;
            s.onerror = () => fail(new Error("could not load " + url));
            document.head.appendChild(s);
        });
    }

    async function wasmBytes(name) {
        if (isNode) return require("fs").readFileSync(here + name);
        const r = await fetch(here + name);
        if (!r.ok) throw new Error("could not load " + name + " (" + r.status + ")");
        return r.arrayBuffer();
    }

    /* one program: run(files {name: bytes}, args, out name) -> the bytes of out; throws with the program's own words */
    async function prepare(t) {
        let factory;
        if (isNode) factory = require(here + t.script);
        else {
            if (!root[t.factory]) await loadScript(here + t.script);
            factory = root[t.factory];
        }
        if (typeof factory !== "function") throw new Error(t.script + " did not load");
        const module = await WebAssembly.compile(await wasmBytes(t.wasm));
        return async function run(files, args, out) {
            let log = "";
            const m = await factory({
                print: s => (log += s + "\n"),
                printErr: s => (log += s + "\n"),
                instantiateWasm(imports, done) {
                    WebAssembly.instantiate(module, imports).then(inst => done(inst, module));
                    return {};
                },
            });
            for (const name of Object.keys(files)) m.FS.writeFile(name, files[name]);
            let rc;
            try {
                rc = m.callMain(args);
            } catch (e) {
                rc = e && typeof e.status === "number" ? e.status : -1;
                if (rc === -1) log += String(e && e.message || e) + "\n";
            }
            let bytes = null;
            try {
                bytes = m.FS.readFile(out);
            } catch (e) {
                bytes = null;
            }
            if (rc !== 0 || !bytes || !bytes.length)
                throw new Error((log.trim() || "it stopped") + " (exit " + rc + ")");
            return new Uint8Array(bytes);
        };
    }

    async function load(progress) {
        const runs = {};
        let k = 0;
        for (const t of TOOLS) {
            if (progress) progress(k++, TOOLS.length, t.key);
            runs[t.key] = await prepare(t);
        }
        const enc = new TextEncoder();
        return {
            credits: CREDITS,
            glslang: text => runs.glslang({ "/s.comp": typeof text === "string" ? enc.encode(text) : text },
                                          ["-V", "--target-env", "vulkan1.1", "-o", "/s.raw.spv", "/s.comp"], "/s.raw.spv"),
            spirvOpt: spv => runs.spirvOpt({ "/s.raw.spv": spv },
                                           ["-Os", "--strip-debug", "--target-env=vulkan1.1", "/s.raw.spv", "-o", "/s.spv"], "/s.spv"),
            ngsc: spv => runs.ngsc({ "/s.spv": spv }, ["/s.spv", "/s.ngs"], "/s.ngs"),
        };
    }

    const api = { load, TOOLS, CREDITS };
    if (typeof module === "object" && module.exports) module.exports = api;
    else root.NGCompilers = api;
})(typeof self !== "undefined" ? self : this);
