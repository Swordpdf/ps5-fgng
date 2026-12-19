// dump_glsl.js <kit data folder> <Lossless.dll> <out folder> - the builder's GLSL of the 32 shaders as files, for a run
// of the kit's compilers on them (tools/builder/e2e_native.sh). The files are Lossless Scaling's: keep them on this PC.
"use strict";
const fs = require("fs");
const path = require("path");
const NG = require("../../docs/builder/ngbuilder.js");
const DX = require("../../docs/builder/dxbc2glsl.js");
(async () => {
    const [dataDir, dll, out] = process.argv.slice(2);
    const resources = {};
    for (const line of fs.readFileSync(path.join(dataDir, "resources.sha256"), "utf8").trim().split("\n")) {
        const [sum, file] = line.trim().split(/\s+/);
        resources[Number(/RCDATA_(\d+)\.bin/.exec(file)[1])] = sum;
    }
    const shaders = await NG.shadersOfDll(new Uint8Array(fs.readFileSync(dll)), { resources, dllBuild: "test" });
    fs.mkdirSync(out, { recursive: true });
    let n = 0;
    for (const line of fs.readFileSync(path.join(dataDir, "shaders.txt"), "utf8").split("\n")) {
        const [name, id, formats] = line.trim().split(/\s+/);
        if (!name || name.startsWith("#"))
            continue;
        const glsl = DX.translate(DX.asmOfDxbc(shaders.get(Number(id))), { input: `RCDATA_${id}.dxbc.asm`, output: `${name}.comp`, uavFormat: formats });
        fs.writeFileSync(path.join(out, `${name}.comp`), glsl);
        n++;
    }
    console.log(`${n} GLSL files in ${out}`);
})();
