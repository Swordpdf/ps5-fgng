#!/bin/bash
# build.sh: the builder page's three shader compilers as WebAssembly, into docs/builder/compilers/
#
#   PSBC_TREE  the third_party folder of the PSBC tree the pack kit's ngsc is built with (opengnm-psbc with its
#              generated files, opengnm, Vulkan-Headers, SPIRV-Headers; docs/TOOLCHAIN.md)
#   SRC        a folder with glslang (tag 16.2.0) and SPIRV-Tools (tag v2026.1, with the SPIRV-Headers revision of
#              its DEPS file in external/spirv-headers)
#   WORK       an empty folder for the build
#
# Needs emscripten (emsdk; built with emcc 7.0.5), cmake, make and rsync. Run from the repository's root.
# Check: node tools/builder/test_compilers.js docs/builder/compilers <the kit's work folder>  (32 of 32, three stages)
set -eu
: "${PSBC_TREE:?}" "${SRC:?}" "${WORK:?}"
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(pwd)
OUT=$ROOT/docs/builder/compilers
LINK="-sMODULARIZE=1 -sINVOKE_RUN=0 -sEXIT_RUNTIME=0 -sALLOW_MEMORY_GROWTH=1 -sENVIRONMENT=web,worker,node \
 -sEXPORTED_RUNTIME_METHODS=FS,callMain -sSTACK_SIZE=4MB -sFILESYSTEM=1"

# glslang and spirv-opt: the programs themselves (each its own main()); glslang without the optimizer, which
# glslang -V without -O does not use
emcmake cmake -S "$SRC/SPIRV-Tools" -B "$WORK/spirv-tools" -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release \
  -DSPIRV_SKIP_TESTS=ON -DSPIRV_WERROR=OFF -DSPIRV_TOOLS_BUILD_STATIC=ON -DBUILD_SHARED_LIBS=OFF \
  -DCMAKE_EXE_LINKER_FLAGS="$LINK -sEXPORT_NAME=NGSpirvOpt"
emmake make -C "$WORK/spirv-tools" -j8 spirv-opt
emcmake cmake -S "$SRC/glslang" -B "$WORK/glslang" -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release \
  -DENABLE_OPT=OFF -DGLSLANG_TESTS=OFF -DENABLE_HLSL=ON -DBUILD_SHARED_LIBS=OFF -DGLSLANG_ENABLE_INSTALL=OFF \
  -DCMAKE_EXE_LINKER_FLAGS="$LINK -sEXPORT_NAME=NGGlslang"
emmake make -C "$WORK/glslang" -j8 glslang-standalone

# libpsbc: a copy of the tree (sources and generated files, no objects), the host configuration's flags with
# emscripten's compilers (psbc-wasm.mak), and three things a 32-bit WebAssembly build needs, none of which changes
# what the compiler does:
#  - psbc_compile.c checks the NIR layout of a 64-bit build (for linking with a Mesa built apart); here the check is
#    for the pointer size of this build, where both are built together
#  - Mesa's ACO header uses std::move_backward without <algorithm> (gcc's library brings it in, emscripten's not):
#    -include algorithm
#  - Mesa does not know emscripten's system: -DDETECT_OS_LINUX=1 -DDETECT_OS_POSIX=1, and compat/sys/auxv.h (no CPU
#    feature bits)
mkdir -p "$WORK/psbc"
for x in opengnm-psbc opengnm Vulkan-Headers SPIRV-Headers; do
  rsync -a --exclude '*.o' --exclude '*.a' --exclude '.git' --exclude 'opengnm-psbc/opengnm-psbc' "$PSBC_TREE/$x" "$WORK/psbc/"
done
cp "$HERE/psbc-wasm.mak" "$WORK/psbc/"
rm -rf "$WORK/psbc/compat" && cp -r "$HERE/compat" "$WORK/psbc/compat"
F=$WORK/psbc/opengnm-psbc/libpsbc/psbc_compile.c
sed -i 's/_Static_assert(offsetof(nir_intrinsic_instr, intrinsic) == 56,/_Static_assert(offsetof(nir_intrinsic_instr, intrinsic) == (sizeof(void *) == 8 ? 56 : 36),/' "$F"
make -C "$WORK/psbc/opengnm-psbc" CONFIG=../psbc-wasm.mak -j16 libpsbc.a

# ngsc: FGNG's tools/ngsc.c with that library
P=$WORK/psbc/opengnm-psbc
emcc -O1 -Wall -Wextra -I"$P/libpsbc" -c tools/ngsc.c -o "$WORK/ngsc.o"
em++ -O2 -o "$WORK/ngsc.js" "$WORK/ngsc.o" "$P/libpsbc.a" -lm $LINK -sEXPORT_NAME=NGNgsc

mkdir -p "$OUT"
cp "$WORK/glslang/StandAlone/glslang.js" "$WORK/glslang/StandAlone/glslang.wasm" "$OUT/"
cp "$WORK/spirv-tools/tools/spirv-opt.js" "$WORK/spirv-tools/tools/spirv-opt.wasm" "$OUT/"
cp "$WORK/ngsc.js" "$WORK/ngsc.wasm" "$OUT/"
ls -la "$OUT"
