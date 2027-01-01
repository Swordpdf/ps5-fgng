#!/usr/bin/env python3
"""Print the highest firmware __kernel_init covers and warn if 14.23 is missing.

Usage: python3 tools/check_sdk_fw.py <ps5-fg-ng.elf or crt1.o>

Some SDK releases exit in __kernel_init with -ENOSYS on firmwares they do not
list, before main() runs. That shows up as a loader that never starts and never
logs anything, so say so at build time. Non-fatal: always exits 0.
"""
import struct
import sys


def read_func_bytes(data, name):
    if data[:4] != b"\x7fELF" or data[4] != 2:
        return None
    e_type = struct.unpack_from("<H", data, 16)[0]
    e_shoff = struct.unpack_from("<Q", data, 0x28)[0]
    e_shentsize, e_shnum = struct.unpack_from("<HH", data, 0x3A)
    secs = [struct.unpack_from("<IIQQQQIIQQ", data, e_shoff + i * e_shentsize) for i in range(e_shnum)]
    for s in secs:
        if s[1] != 2:  # SHT_SYMTAB
            continue
        str_off = secs[s[6]][4]
        for off in range(s[4], s[4] + s[5], s[9] or 24):
            st_name, st_info, st_other, st_shndx, st_value, st_size = struct.unpack_from("<IBBHQQ", data, off)
            if not st_name or not st_size:
                continue
            end = data.find(b"\0", str_off + st_name)
            if data[str_off + st_name:end] != name:
                continue
            if e_type == 1 and st_shndx < len(secs):  # ET_REL (crt1.o)
                sec = secs[st_shndx]
                return data[sec[4] + st_value:sec[4] + st_value + st_size]
            e_phoff = struct.unpack_from("<Q", data, 0x20)[0]
            e_phentsize, e_phnum = struct.unpack_from("<HH", data, 0x36)
            for i in range(e_phnum):
                p_type, p_flags, p_off, p_va, p_pa, p_fsz, p_msz, p_al = struct.unpack_from(
                    "<IIQQQQQQ", data, e_phoff + i * e_phentsize)
                if p_type == 1 and p_va <= st_value < p_va + p_fsz:
                    fo = p_off + (st_value - p_va)
                    return data[fo:fo + st_size]
    return None


def max_fw_major_minor(code):
    prefixes = [b"\x81" + bytes([r]) for r in range(0xF8, 0x100)]
    prefixes += [b"\x41\x81" + bytes([r]) for r in range(0xF8, 0x100)]
    prefixes.append(b"\x3d")
    best = 0
    n = len(code)
    for p in prefixes:
        pos = 0
        while True:
            i = code.find(p, pos)
            if i < 0:
                break
            off = i + len(p)
            if off + 5 <= n:
                v = struct.unpack_from("<I", code, off)[0]
                maj = (v >> 24) & 0xFF
                minor = (v >> 16) & 0xFF
                if maj in (0x13, 0x14, 0x15) and minor <= 0x60 and (v & 0xFFFF) == 0 and v > best:
                    b1 = code[off + 4]
                    if (0x70 <= b1 <= 0x7F) or b1 == 0xEB or b1 == 0x0F:
                        best = v
            pos = i + 1
    return best


def fmt(v):
    return "%x.%02x" % (v >> 24, (v >> 16) & 0xFF)


def main():
    if len(sys.argv) != 2:
        print("usage: check_sdk_fw.py <elf-or-crt1.o>", file=sys.stderr)
        return 0
    code = read_func_bytes(open(sys.argv[1], "rb").read(), b"__kernel_init")
    best = max_fw_major_minor(code) if code else 0
    if not best:
        print("sdk_fw: could not find __kernel_init firmware switch in " + sys.argv[1])
    elif best >= 0x14230000:
        print("sdk_fw: linked crt1 firmware switch covers " + fmt(best) + " (includes 14.23)")
    elif best >= 0x14200000:
        print("warning: linked crt1 firmware switch stops at " + fmt(best)
              + "; on 14.23 __kernel_init exits before main(). "
              + "For 14.23 build ps5-payload-dev/sdk from commit 6dfb63e (or master) - the v0.50 zip does not have 14.23.")
    else:
        print("warning: linked crt1 firmware switch stops at " + fmt(best)
              + "; on newer firmwares __kernel_init exits before main() with no menu and no log. "
              + "Rebuild with a newer ps5-payload-dev SDK.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
