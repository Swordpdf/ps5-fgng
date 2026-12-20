# psbc-wasm.mak: opengnm-psbc for WebAssembly: the host configuration's flags (toolchain/opengnm-psbc-host.mak), emscripten's compilers
DESTDIR=/usr/local
BINDIR=/bin
OPENGNM_INCLUDE?=../opengnm/include
SHARED_FLAGS=-I../compat -Iinclude/ -Ilibpsbc/ -I$(OPENGNM_INCLUDE) -I../Vulkan-Headers/include -Isrc/ -Isrc/amd -Isrc/amd/common \
	-Isrc/amd/common/nir -Isrc/amd/compiler -Isrc/amd/vulkan -Isrc/amd/vulkan/nir -Isrc/vulkan/runtime \
	-Isrc/vulkan/runtime/bvh -Isrc/vulkan/util -Isrc/compiler -Isrc/compiler/nir -Isrc/compiler/spirv \
	-Isrc/gallium/include -Isrc/mesa -Isrc/mesa/main -Isrc/util -Icmd/psbc -Iinclude/mesa \
	-D_GNU_SOURCE -D_XOPEN_SOURCE=700 -DUTIL_ARCH_LITTLE_ENDIAN=1 -DUTIL_ARCH_BIG_ENDIAN=0 -DHAVE_STRUCT_TIMESPEC=1 \
	-DHAVE_PTHREAD=1 -DHAVE_SYSCONF=1 -DHAVE_FUNC_ATTRIBUTE_PACKED=1 \
	-DBLAKE3_NO_SSE2 -DBLAKE3_NO_SSE41 -DBLAKE3_NO_AVX2 -DBLAKE3_NO_AVX512 -DBLAKE3_USE_NEON=0 -DDETECT_OS_LINUX=1 -DDETECT_OS_POSIX=1
CC=emcc
CXX=em++
LD=em++
AR=emar
PYTHON=python3
CFLAGS=-std=gnu11 -O2 -Wall $(SHARED_FLAGS) -Wno-unused-function -Wno-unused-variable -Wno-macro-redefined
CXXFLAGS=-std=c++17 -O2 -Wall -include algorithm $(SHARED_FLAGS) -Wno-unused-function -Wno-unused-variable -Wno-macro-redefined
LDFLAGS=-lm
