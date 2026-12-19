#!/bin/bash
# e2e_native.sh <kit folder> <glsl folder> <out folder>: the kit's own compilers (bin/glslang, bin/spirv-opt, bin/ngsc
# with the kit's libraries, as make-pack.sh runs them) on GLSL files; writes <out>/<name>.ngs. Run in WSL.
set -eu
kit="$1"; glsl="$2"; out="$3"
mkdir -p "$out"
tool() { local name="$1"; shift; env -u LD_LIBRARY_PATH -u LD_PRELOAD "$kit/lib/ld-linux-x86-64.so.2" --inhibit-cache --library-path "$kit/lib" "$kit/bin/$name" "$@"; }
n=0
while read -r name id formats; do
    case "$name" in ''|'#'*) continue ;; esac
    tool glslang -V --target-env vulkan1.1 -o "$out/$name.raw.spv" "$glsl/$name.comp" > "$out/$name.glslang.log" 2>&1
    tool spirv-opt -Os --strip-debug --target-env=vulkan1.1 "$out/$name.raw.spv" -o "$out/$name.spv" > "$out/$name.opt.log" 2>&1
    tool ngsc "$out/$name.spv" "$out/$name.ngs" > "$out/$name.log" 2>&1
    n=$((n + 1))
done < "$kit/data/shaders.txt"
echo "$n shaders compiled into $out"
