#!/usr/bin/env python3
"""check_blob.py - the rules a piece of injected code must keep, checked on its linked ELF.

  check_blob.py stub <stub.elf> <stub.bin> <max bytes> [placeholder]
      no data, no relocations, nothing addressed through the instruction pointer, the placeholder exactly once
  check_blob.py core <core.elf> <core.bin>
      only relative relocations, a sane head
  check_blob.py cut <whole.bin> <core.img>
      cut the flat copy of the core ELF at the end of the image (its head says where)

Needs llvm-readelf and llvm-objdump on PATH.
"""
import struct
import subprocess
import sys

PLACEHOLDER = struct.pack("<Q", 0x5A5A474E31465A5A)
CORE_MAGIC = 0x3145524F43474E35


def run(*cmd):
    return subprocess.run(cmd, check=True, capture_output=True, text=True).stdout


def sections(elf):
    out = {}
    for line in run("llvm-readelf", "-S", "-W", elf).splitlines():
        parts = line.replace("[", " ").replace("]", " ").split()
        if len(parts) >= 6 and parts[0].isdigit() and parts[1].startswith("."):
            out[parts[1]] = int(parts[5], 16)
    return out


def stub(elf, binary, limit, placeholder=PLACEHOLDER):
    sec = sections(elf)
    if sec.get(".data", 0):
        sys.exit(f"{elf}: the stub has {sec['.data']} bytes of data; its code pages cannot be read")
    if any(name.startswith(".rela") and size for name, size in sec.items()):
        sys.exit(f"{elf}: the stub has relocations")
    asm = run("llvm-objdump", "-d", "--no-show-raw-insn", elf)
    for line in asm.splitlines():
        if "(%rip)" in line:
            sys.exit(f"{elf}: the stub addresses something through the instruction pointer:\n  {line.strip()}")
        text = line.split("\t")[-1] if "\t" in line else ""
        if text.startswith("call") and "*" not in text:
            sys.exit(f"{elf}: the stub calls a function directly (compiler helper?):\n  {line.strip()}")
    data = open(binary, "rb").read()
    if len(data) > int(limit, 0):
        sys.exit(f"{binary}: {len(data)} bytes, more than the {limit} allowed")
    if data.count(placeholder) != 1:
        sys.exit(f"{binary}: the placeholder is there {data.count(placeholder)} times, not once")
    print(f"check_blob: stub ok, {len(data)} bytes")


def core(elf, binary):
    for line in run("llvm-readelf", "-r", "-W", elf).splitlines():
        if "R_X86_64_" in line and "R_X86_64_RELATIVE" not in line:
            sys.exit(f"{elf}: the core has a relocation that is not relative (an import?):\n  {line.strip()}")
    data = open(binary, "rb").read()
    magic, entry, image, memory = struct.unpack_from("<4Q", data)
    if magic != CORE_MAGIC or image != len(data) or memory < image or not 32 <= entry < image:
        sys.exit(f"{binary}: bad head: magic {magic:#x} entry {entry:#x} image {image:#x} file {len(data):#x} memory {memory:#x}")
    print(f"check_blob: core ok, file {len(data)} bytes, memory {memory} bytes, entry {entry:#x}")


def cut(whole, out):
    data = open(whole, "rb").read()
    magic, _, image, _ = struct.unpack_from("<4Q", data)
    if magic != CORE_MAGIC or not 32 < image <= len(data):
        sys.exit(f"{whole}: bad head")
    open(out, "wb").write(data[:image])


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "cut":
        cut(sys.argv[2], sys.argv[3])
    elif len(sys.argv) >= 5 and sys.argv[1] == "stub":
        stub(sys.argv[2], sys.argv[3], sys.argv[4],
             struct.pack("<Q", int(sys.argv[5], 0)) if len(sys.argv) > 5 else PLACEHOLDER)
    elif len(sys.argv) >= 4 and sys.argv[1] == "core":
        core(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)
