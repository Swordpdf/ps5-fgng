// test_pack.js <lsfg4-data.js> <.ngs folder> [Lossless.dll] - the builder's pack writer and DLL reader against the check
// sums in the page's data: every pack (each size, each flow scale) from the .ngs files of a kit run, and the 32 shaders
// out of the DLL. Local check only: the .ngs files and the DLL are Lossless Scaling's (they stay on this PC).
"use strict";
const fs = require("fs");
const path = require("path");
const NG = require("../../docs/builder/ngbuilder.js");
(async () => {
    const [dataFile, ngsDir, dll] = process.argv.slice(2);
    const data = require(path.resolve(dataFile));
    let bad = 0;
    for (const size of Object.keys(data.packs))
        for (const flow of Object.keys(data.packs[size]).sort((x, y) => y - x)) {
            const p = data.packs[size][flow], name = `pack_${size}_f${flow}.txt`;
            const out = NG.buildPack(NG.parsePackText(await NG.packText(p), name), (f) => new Uint8Array(fs.readFileSync(path.join(ngsDir, f))));
            const got = await NG.sha256hex(out);
            const ok = got === p.sha256;
            bad += !ok;
            console.log(`${size} f${flow}: ${out.length} bytes ${got} ${ok ? "= the checked pack" : "DIFFERENT (want " + p.sha256 + ")"}`);
        }
    if (dll) {
        const resources = data.resources;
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
