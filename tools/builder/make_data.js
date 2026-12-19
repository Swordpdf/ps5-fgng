// make_data.js <kit data folder> <out.js> - docs/builder/lsfg4-data.js from the LSFG 4 pack kit's data/ folder
// (fgng-lsfg4-kit-2.tar.xz on the v1.0.0 release): which shader goes where, the check sums of the DLL's 32 shaders and of
// the three packs, and FGNG's pass graph descriptions. Nothing of Lossless Scaling is in it.
"use strict";
const fs = require("fs");
const path = require("path");
const [dataDir, out] = process.argv.slice(2);
const read = (f) => fs.readFileSync(path.join(dataDir, f), "utf8");
const resources = {};
for (const line of read("resources.sha256").trim().split("\n")) {
    const [sum, file] = line.trim().split(/\s+/);
    resources[Number(/^RCDATA_(\d+)\.bin$/.exec(file)[1])] = sum;
}
const shaders = read("shaders.txt").split("\n").map((l) => l.trim()).filter((l) => l && !l.startsWith("#")).map((l) => l.split(/\s+/));
const packs = {};
for (const line of read("packs.sha256").trim().split("\n")) {
    const [sum, flow] = line.trim().split(/\s+/);
    packs[flow.slice(1)] = { sha256: sum, text: read(`pack_3840x2160_${flow}.txt`) };
}
if (Object.keys(resources).length !== 32 || shaders.length !== 32 || Object.keys(packs).length !== 3)
    throw new Error("the kit's data is not what this tool knows");
const data = {
    kit: "fgng-lsfg4-kit-2 (FGNG 1.0.0 release)",
    dllBuild: "Lossless Scaling with LSFG 4.0 from Steam, December 2026: Lossless.dll file version 3.3.0.0",
    dllSha256: "91bf76c28891de37b93ebf34c21b4f195da518a0a6f69e9f5dd642e04bb0d540",
    frame: [3840, 2160],
    resources, shaders, packs,
    memoryMiB: { 50: 62, 33: 34, 25: 26 },
};
const text = "/* lsfg4-data.js - made by tools/builder/make_data.js from the LSFG 4 pack kit's data/ folder. Do not edit.\n" +
    " * SPDX-License-Identifier: GPL-3.0-or-later\n" +
    " * FGNG's own description of the LSFG 4 pass graph and check sums; nothing of Lossless Scaling. */\n" +
    "(function (root) {\n    \"use strict\";\n    const data = " + JSON.stringify(data, null, 1) + ";\n" +
    "    if (typeof module === \"object\" && module.exports)\n        module.exports = data;\n    else\n        root.NGLsfg4Data = data;\n" +
    "})(typeof self !== \"undefined\" ? self : this);\n";
fs.writeFileSync(out, text);
console.log(`${out}: ${text.length} bytes`);
