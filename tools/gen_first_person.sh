#!/bin/sh
# gen_first_person.sh - assembles games/gta6/first_person.S at its place in the game's code padding and prints its bytes
# (needs clang, ld.lld, llvm-objcopy). SPDX-License-Identifier: GPL-3.0-or-later
set -e
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
X=$((0xe7c7f40))
clang --target=x86_64-unknown-none-elf -c "$(dirname "$0")/../games/gta6/first_person.S" -o "$T/o"
ld.lld -Ttext=0x8f6a600 -e _start -o "$T/e" "$T/o" --defsym=x_req=$X --defsym=x_beat=$((X+4)) --defsym=x_fp=$((X+8)) \
  --defsym=x_enter=$((X+12)) --defsym=x_cam=$((X+16)) --defsym=g_pad_now=0xe063660 --defsym=g_pad_before=0xe063664 \
  --defsym=g_d4=0x4bbed4e --defsym=g_on=0x4bbe058 --defsym=g_enter=0x4bbeeee
llvm-objcopy -O binary -j .text "$T/e" "$T/b"
[ -n "$1" ] && llvm-objdump -d --no-show-raw-insn "$T/e"
xxd -p "$T/b" | tr -d '\n'; echo
