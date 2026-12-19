// test_pack.js <kit data folder> <.ngs folder> [Lossless.dll] - the builder's pack writer and DLL reader against the kit's own
// check sums: the three packs from the .ngs files of a kit run, and the 32 shaders out of the DLL. Local check only:
// the .ngs files and the DLL are Lossless Scaling's (they stay on this PC).
"use strict";
const fs = require("fs");
const path = require("path");
const NG = require("../../docs/builder/ngbuilder.js");
(async () => {
    const [dataDir, ngsDir, dll] = process.argv.slice(2);
    let bad = 0;
    const want = {};
    for (const line of fs.readFileSync(path.join(dataDir, "packs.sha256"), "utf8").trim().split("\n")) {
        const [sum, flow] = line.trim().split(/\s+/);
        want[flow] = sum;
    }
    for (const flow of ["f50", "f33", "f25"]) {
        const name = "pack_3840x2160_" + flow + ".txt";
        const g = NG.parsePackText(fs.readFileSync(path.join(dataDir, name), "utf8"), name);
        const out = NG.buildPack(g, (f) => new Uint8Array(fs.readFileSync(path.join(ngsDir, f))));
        const got = await NG.sha256hex(out);
        const ok = got === want[flow];
        bad += !ok;
        console.log(`${flow}: ${out.length} bytes ${got} ${ok ? "= the checked pack" : "DIFFERENT (want " + want[flow] + ")"}`);
    }
    if (dll) {
        const resources = {};
        for (const line of fs.readFileSync(path.join(dataDir, "resources.sha256"), "utf8").trim().split("\n")) {
            const [sum, file] = line.trim().split(/\s+/);
            resources[Number(/RCDATA_(\d+)\.bin/.exec(file)[1])] = sum;
        }
        const shaders = await NG.shadersOfDll(new Uint8Array(fs.readFileSync(dll)), { resources, dllBuild: "test" });
        console.log(`DLL: ${shaders.size} shaders, every one the kit's`);
        bad += shaders.size !== 32;
        // a damaged copy is refused
        const broken = new Uint8Array(fs.readFileSync(dll));
        const s = shaders.get(410);
        broken[s.byteOffset + 100] ^= 1;
        try {
            await NG.shadersOfDll(broken, { resources, dllBuild: "test" });
            console.log("DAMAGED DLL ACCEPTED");
            bad++;
        } catch (e) {
            console.log("damaged DLL refused: " + e.code + ": " + e.message.slice(0, 90) + "...");
        }
        try {
            await NG.shadersOfDll(new Uint8Array(fs.readFileSync(process.execPath)), { resources, dllBuild: "test" });
            console.log("OTHER EXE ACCEPTED");
            bad++;
        } catch (e) {
            console.log("another program refused: " + e.code);
        }
        try {
            await NG.shadersOfDll(new TextEncoder().encode("hello"), { resources, dllBuild: "test" });
            bad++;
        } catch (e) {
            console.log("a text file refused: " + e.code);
        }
    }
    console.log(bad ? `FAILED (${bad})` : "all good");
    process.exit(bad ? 1 : 0);
})();
