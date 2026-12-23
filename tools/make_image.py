#!/usr/bin/env python3
"""Repackages Cobalt's Evergreen libcobalt.so as one NRO0-shaped image.

The image is libcobalt.so laid out at its virtual addresses, so the code does
not change. Its two read-only segments (data, then code) become the NRO's
code segment, the gap up to the first writable page its read-only segment,
and the two writable segments its data segment. The NRO header replaces the
ELF header, which nothing reads at run time. NroStart.mod_offset holds the
address of the ELF dynamic section, for the loader's relocation.
"""
import struct
import sys

PAGE = 0x1000
PT_LOAD, PT_DYNAMIC = 1, 2


def up(value):
    return (value + PAGE - 1) & ~(PAGE - 1)


def convert(elf):
    assert elf[:7] == b"\x7fELF\x02\x01\x01" and struct.unpack_from("<HH", elf, 16) == (3, 183), "not an AArch64 library"
    phoff = struct.unpack_from("<Q", elf, 32)[0]
    phnum = struct.unpack_from("<H", elf, 56)[0]
    headers = [struct.unpack_from("<IIQQQQQQ", elf, phoff + i * 56) for i in range(phnum)]
    loads = [h for h in headers if h[0] == PT_LOAD]
    dynamic = next(h[3] for h in headers if h[0] == PT_DYNAMIC)
    fixed = [h for h in loads if not h[1] & 2]
    writable = [h for h in loads if h[1] & 2]
    assert loads == fixed + writable and fixed[0][3] == 0

    text_size = up(fixed[-1][3] + fixed[-1][6])
    data = writable[0][3] & ~(PAGE - 1)
    assert data > text_size, "no gap for the read-only segment"
    file_end = up(max(h[3] + h[5] for h in writable))
    memory_end = up(max(h[3] + h[6] for h in writable))

    image = bytearray(file_end)
    for _, _, offset, address, _, file_size, _, _ in loads:
        image[address:address + file_size] = elf[offset:offset + file_size]

    note = elf.find(b"\x03\0\0\0GNU\0", 0, 0x1000)  # NT_GNU_BUILD_ID
    size = struct.unpack_from("<I", elf, note - 4)[0] if note > 0 else 0
    build_id = elf[note + 8:note + 8 + min(size, 32)]
    image[0:0x80] = struct.pack("<II8x4sIIIIIIIIIII32s32x", 0, dynamic, b"NRO0", 0, file_end, 0,
                                0, text_size, text_size, data - text_size, data, file_end - data,
                                memory_end - file_end, 0, build_id)
    print(f"text {text_size:#x}, ro {data - text_size:#x}, data {file_end - data:#x}, "
          f"bss {memory_end - file_end:#x}, dynamic {dynamic:#x}")
    return image


if __name__ == "__main__":
    with open(sys.argv[1], "rb") as source:
        result = convert(source.read())
    with open(sys.argv[2], "wb") as target:
        target.write(result)
