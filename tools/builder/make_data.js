// make_data.js <kit data folder> <sizes folder> <out.js> - docs/builder/lsfg4-data.js from the LSFG 4 pack kit's data/
// folder (fgng-lsfg4-kit-2.tar.xz on the v1.0.0 release: which shader goes where, the check sums of the DLL's 32 shaders,
// the 4K packs) and the sizes folder (the same pass graph descriptions and pack check sums for 2560x1440 and 1920x1080:
// pack_<W>x<H>_f<flow>.txt, packs.sha256 with lines "<sum>  <W>x<H>_f<flow>", memory.txt with lines
// "<W>x<H> <flow> <MiB>": the 4K figures are docs/LSFG4.md's, the others the graph's image memory scaled by the same
// flow scale's ratio at 4K). Nothing of Lossless Scaling is in it.
"use strict";
const fs = require("fs");
const path = require("path");
const [dataDir, sizesDir, out] = process.argv.slice(2);
const read = (f) => fs.readFileSync(path.join(dataDir, f), "utf8");
const resources = {};
for (const line of read("resources.sha256").trim().split("\n")) {
    const [sum, file] = line.trim().split(/\s+/);
    resources[Number(/^RCDATA_(\d+)\.bin$/.exec(file)[1])] = sum;
}
const shaders = read("shaders.txt").split("\n").map((l) => l.trim()).filter((l) => l && !l.startsWith("#")).map((l) => l.split(/\s+/));
// the sizes from the biggest down; every one with flow scale 50, 33, 25
const packs = { "3840x2160": {} };
for (const line of read("packs.sha256").trim().split("\n")) {
    const [sum, flow] = line.trim().split(/\s+/);
    packs["3840x2160"][flow.slice(1)] = { sha256: sum, text: read(`pack_3840x2160_${flow}.txt`) };
}
const readSize = (f) => fs.readFileSync(path.join(sizesDir, f), "utf8");
for (const line of readSize("packs.sha256").trim().split("\n")) {
    const [sum, name] = line.trim().split(/\s+/);
    const [, size, flow] = /^(\d+x\d+)_f(\d+)$/.exec(name);
    (packs[size] = packs[size] || {})[flow] = { sha256: sum, text: readSize(`pack_${size}_f${flow}.txt`) };
}
const memoryMiB = {};
for (const line of readSize("memory.txt").trim().split("\n")) {
    const [size, flow, mib] = line.trim().split(/\s+/);
    (memoryMiB[size] = memoryMiB[size] || {})[flow] = Number(mib);
}
for (const size of Object.keys(packs)) {
    const frame = /^(\d+)x(\d+)$/.exec(size);
    for (const flow of ["50", "33", "25"])
        if (!packs[size][flow] || !memoryMiB[size] || !memoryMiB[size][flow] ||
            !packs[size][flow].text.includes(`\nframe ${frame[1]} ${frame[2]}\n`))
            throw new Error(`no pack, memory figure or right frame line for ${size} flow ${flow}`);
}
if (Object.keys(resources).length !== 32 || shaders.length !== 32 || Object.keys(packs).length !== 3)
    throw new Error("the kit's data is not what this tool knows");
const data = {
    kit: "fgng-lsfg4-kit-2 (FGNG 1.0.0 release), with 2560x1440 and 1920x1080 added",
    dllBuild: "Lossless Scaling with LSFG 4.0 from Steam, December 2026: Lossless.dll file version 3.3.0.0",
    dllSha256: "91bf76c28891de37b93ebf34c21b4f195da518a0a6f69e9f5dd642e04bb0d540",
    resources, shaders, packs, memoryMiB,
    // the sizes whose packs have run on consoles
    consoleRun: { "3840x2160": true, "2560x1440": false, "1920x1080": false },
};
const text = "/* lsfg4-data.js - made by tools/builder/make_data.js from the LSFG 4 pack kit's data/ folder. Do not edit.\n" +
    " * SPDX-License-Identifier: GPL-3.0-or-later\n" +
    " * FGNG's own description of the LSFG 4 pass graph and check sums; nothing of Lossless Scaling. */\n" +
    "(function (root) {\n    \"use strict\";\n    const data = " + JSON.stringify(data, null, 1) + ";\n" +
    "    if (typeof module === \"object\" && module.exports)\n        module.exports = data;\n    else\n        root.NGLsfg4Data = data;\n" +
    "})(typeof self !== \"undefined\" ? self : this);\n";
fs.writeFileSync(out, text);
console.log(`${out}: ${text.length} bytes`);
