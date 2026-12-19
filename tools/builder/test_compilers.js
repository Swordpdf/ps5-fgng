// test_compilers.js <compilers dir> <kit work dir>: ngcompilers.js (the three WASM tools) on the kit's GLSL; each stage
// against the kit's own files (raw SPIR-V, SPIR-V, .ngs)
const fs = require("fs"), path = require("path"), crypto = require("crypto");
const [dir, work] = process.argv.slice(2);
const sha = b => crypto.createHash("sha256").update(b).digest("hex");
(async () => {
  const t0 = Date.now();
  const C = await require(path.resolve(dir, "ngcompilers.js")).load();
  console.log("loaded in", ((Date.now() - t0) / 1000).toFixed(1), "s");
  const names = fs.readdirSync(path.join(work, "glsl")).filter(n => n.endsWith(".comp")).map(n => n.slice(0, -5)).sort();
  let same = 0; const t1 = Date.now();
  for (const n of names) {
    const ref = k => fs.readFileSync(path.join(work, k));
    let raw, spv, ngs, err = "";
    try {
      raw = await C.glslang(fs.readFileSync(path.join(work, "glsl", n + ".comp"), "utf8"));
      spv = await C.spirvOpt(raw);
      ngs = await C.ngsc(spv);
    } catch (e) { err = e.message.slice(0, 400); }
    const a = raw && sha(raw) === sha(ref("spv/" + n + ".raw.spv")), b = spv && sha(spv) === sha(ref("spv/" + n + ".spv")),
          c = ngs && sha(ngs) === sha(ref("ngs/" + n + ".ngs"));
    if (a && b && c) same++;
    else console.log(n, "glslang", a ? "same" : "DIFF", "spirv-opt", b ? "same" : "DIFF", "ngsc", c ? "same" : "DIFF " + (ngs ? ngs.length + " vs " + ref("ngs/" + n + ".ngs").length : ""), err);
  }
  console.log(`${same} of ${names.length}: all three stages byte for byte the kit's (${((Date.now() - t1) / 1000).toFixed(1)} s)`);
})().catch(e => { console.log("FAILED", e); process.exit(1); });
