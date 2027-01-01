# Toolchain

Everything here is public. Nothing is needed from a private tree.

| Tool | For | From |
|---|---|---|
| `cc`, `make`, `python3` | host tests, generated files | the PC |
| `glslangValidator`, `spirv-opt`, `spirv-val` | GLSL to SPIR-V | glslang 16.2, SPIRV-Tools 2026.1 (Ubuntu packages `glslang-tools`, `spirv-tools`) |
| the PSBC compiler library (`PSBC_DIR`) | SPIR-V to PS5 GPU code, on the PC, through `tools/ngsc` | see below |
| `clang`, `ld.lld`, `llvm-objcopy`, `llvm-readelf`, `llvm-objdump` | the in-game stub and core | LLVM 21 |
| `prospero-clang` (`PS5_PAYLOAD_SDK`) | the loader | ps5-payload-dev SDK v0.50 |
| Mbed TLS 3.6.7 (`MBEDTLS_DIR`) | the loader's HTTPS (`loader/send_tls.c`), linked into it | its release archive, by `tools/get_mbedtls.sh`, checked by its sha256 (used here under GPL-2.0-or-later) |
| `openssl` | certificates for `make test-send` | the PC |

Two firmware caveats with `crt1` in `ps5-payload-dev/sdk`:

- Builds linked against an SDK older than v0.50 exit in `__kernel_init` before `main()` on 14.20 and newer (the v1.0.0 release ELF is one of these).
- The SDK **v0.50** release zip covers 14.20 and 14.22, but not 14.23. `14.23` support (`6dfb63e`) is on SDK `master` and not in a tagged release yet. `make loader` runs `tools/check_sdk_fw.py` after linking to print what the linked `crt1` covers.


## The shader compiler

The compiler is `opengnm-psbc` (Mesa NIR and ACO, MIT) with the PS5 patch of the ps5-opengl SDK 1.0.2
(GPL-3.0-or-later). The SDK pins every source by revision and hash:

| Source | Revision |
|---|---|
| `PS4-OpenGNM/opengnm-psbc` | `a92a1228ea3a64e4be9f0e61c2a65a5aa7ffed92`, then `toolchain/opengnm-psbc-ps5.patch` (sha256 `790d9e2e...`), giving tree `440507d2689bcd6f4e398ed66380edd43ddad0f3` |
| `PS4-OpenGNM/opengnm` | `4b295ca54c82c83acf308d1c646a2dfa9ae57350` |
| `KhronosGroup/SPIRV-Headers` | `0d25db97cb9b8f725e4c95e4553001710e7fc39d` |
| `KhronosGroup/Vulkan-Headers` | `b51f6b865c18fc5b33990d12f75e8dfd672cede6` |

Build, inside a checkout of the SDK (its first home is gone; mirrors exist, for example `darkxex/ps5-opengl`):

```sh
# the four sources above go into third_party/, the patch is applied with `git apply --index`
python3 tools/fetch-sources.py --verify-psbc     # must print: PSBC: exact pinned source tree verified
bash toolchain/build-opengnm-psbc.sh             # needs gcc, g++, python3 with mako
export PSBC_DIR=$PWD/third_party/opengnm-psbc     # holds libpsbc.a and libpsbc/psbc_compile.h
```

The compiler runs on the PC only. No release file of NG contains it.

**Not yet proven:** that code from this PC build runs on a console. Sword's build uses an older state of the same
patch (his `psbc_compile.c` differs from this one in about 300 lines). The first console test of the GPU layer
settles it.
