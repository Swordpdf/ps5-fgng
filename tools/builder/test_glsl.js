// test_glsl.js <kit data folder> <kit work folder> <Lossless.dll> - the builder's shader translation against a kit run:
//   1. docs/builder/dxbc2glsl.js on the kit's own disassembly (Windows' D3DDisassemble) = the kit's GLSL, byte for byte
//   2. its disassembly of the DLL's shaders = Windows' code lines (as dxbc2glsl.py reads them), and its GLSL from it =
//      the kit's GLSL, byte for byte
// Local check only: the DLL, the disassembly and the GLSL are Lossless Scaling's (they stay on this PC).
"use strict";
const fs = require("fs");
const path = require("path");
const NG = require("../../docs/builder/ngbuilder.js");
const DX = require("../../docs/builder/dxbc2glsl.js");

const ANNOT = /\{\s*(?:min16f|min16i|min16u|min12i|min10f|def32|def64)(?:\s+as\s+\w+)?\s*\}/g;
function codeLines(text) {
    const raw = text.replace(/\r/g, "").split("\n");
    const out = [];
    for (let i = 0; i < raw.length; i++) {
        let line = raw[i];
        if (line.startsWith("//") || !line.trim())
            continue;
        if (line.trim().startsWith("dcl_immediateConstantBuffer"))
            while (line.split("{").length !== line.split("}").length)
                line += " " + raw[++i];
        out.push(line.replace(ANNOT, "").trim().replace(/\s+,/g, ",").replace(/\s+/g, " "));
    }
    return out;
}

(async () => {
    const [dataDir, work, dll] = process.argv.slice(2);
    const resources = {};
    for (const line of fs.readFileSync(path.join(dataDir, "resources.sha256"), "utf8").trim().split("\n")) {
        const [sum, file] = line.trim().split(/\s+/);
        resources[Number(/RCDATA_(\d+)\.bin/.exec(file)[1])] = sum;
    }
    const shaders = await NG.shadersOfDll(new Uint8Array(fs.readFileSync(dll)), { resources, dllBuild: "test" });
    let bad = 0, n = 0;
    for (const line of fs.readFileSync(path.join(dataDir, "shaders.txt"), "utf8").split("\n")) {
        const [name, id, formats] = line.trim().split(/\s+/);
        if (!name || name.startsWith("#"))
            continue;
        n++;
        const asmPath = path.join(work, "asm", `RCDATA_${id}.dxbc.asm`);
        const outPath = path.join(work, "glsl", `${name}.comp`);
        const refAsm = fs.readFileSync(asmPath, "latin1");
        const refGlsl = fs.readFileSync(outPath, "utf8");
        const opts = { input: `RCDATA_${id}.dxbc.asm`, output: `${name}.comp`, uavFormat: formats };
        const notes = [];
        try {
            const g1 = DX.translate(refAsm, opts);
            notes.push(g1 === refGlsl ? "port ok" : "PORT DIFFERS");
            if (g1 !== refGlsl) {
                bad++;
                const a = g1.split("\n"), b = refGlsl.split("\n");
                const k = a.findIndex((l, i) => l !== b[i]);
                notes.push(`  line ${k + 1}:\n    got  ${a[k]}\n    want ${b[k]}`);
            }
        } catch (e) {
            bad++;
            notes.push("PORT FAILED: " + e.message);
        }
        try {
            const mine = DX.asmOfDxbc(shaders.get(Number(id)));
            const a = codeLines(mine), b = codeLines(refAsm);
            const k = a.findIndex((l, i) => l !== b[i]);
            if (k >= 0 || a.length !== b.length) {
                bad++;
                const at = k >= 0 ? k : Math.min(a.length, b.length);
                notes.push(`DISASSEMBLY DIFFERS at code line ${at + 1} (${a.length} vs ${b.length} lines):\n    got  ${a[at]}\n    want ${b[at]}`);
            } else {
                notes.push(`disassembly ok (${a.length} lines)`);
            }
            const g2 = DX.translate(mine, opts);
            if (g2 === refGlsl) {
                notes.push("GLSL from the DLL ok");
            } else {
                bad++;
                const x = g2.split("\n"), y = refGlsl.split("\n");
                const j = x.findIndex((l, i) => l !== y[i]);
                notes.push(`GLSL FROM THE DLL DIFFERS line ${j + 1}:\n    got  ${x[j]}\n    want ${y[j]}`);
            }
        } catch (e) {
            bad++;
            notes.push("FROM THE DLL FAILED: " + e.message);
        }
        console.log(`${name}: ${notes.join("; ")}`);
    }
    console.log(bad ? `FAILED: ${bad} problems in ${n} shaders` : `all ${n} shaders: GLSL byte for byte the kit's`);
    process.exit(bad ? 1 : 0);
})();
