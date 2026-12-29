"""The texture dump test: builds testprog/guest/textures.c and prints the names its uploads must have in a texture pack.

    uv run --no-project --with xxhash python tools/testprog/texture_names.py build/textures

Run the printed EXE in an emulator with texture dumping on: a dumped name that holds the hash printed here shows that
the hash function, and the bytes it reads, are the ones runtime/psx/mods/texture_pack.cpp uses. Plan 0319.
"""

from __future__ import annotations

import argparse
import struct
import sys
import zlib
from pathlib import Path

import xxhash

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_testprog  # noqa: E402

SOURCE = Path(__file__).resolve().parents[2] / "testprog/guest/textures.c"

# As textures.c uploads them: width and height in halfwords and rows, bits, seed, first value, count, rows left out.
UPLOADS = {
    "4-bit, every index": (16, 64, 4, 1, 0, 16, 0),
    "4-bit, indices 1 to 9": (16, 64, 4, 2, 1, 9, 0),
    "4-bit, a whole page": (64, 256, 4, 3, 0, 16, 0),
    "8-bit, every index": (32, 64, 8, 4, 0, 256, 0),
    "8-bit, indices 10 to 100": (32, 64, 8, 5, 10, 91, 0),
    "direct": (64, 64, 16, 6, 0x1000, 0x5001, 0),
    "upper half": (16, 32, 4, 7, 0, 16, 0),
    "lower half": (16, 32, 4, 7, 0, 16, 32),
}
# Palette size, seed, first and last entry the picture uses.
PALETTES = {
    "16 entries": (16, 0x421, 0, 15),
    "16 entries, 1 to 9": (16, 0x421, 1, 9),
    "16 entries, the second palette": (16, 0x1234, 0, 15),
    "256 entries": (256, 0x421, 0, 255),
    "256 entries, 10 to 100": (256, 0x421, 10, 100),
}


def texel(seed: int, x: int, y: int, first: int, count: int) -> int:
    return first + (x * 7 + y * 13 + ((x * y) >> 3) + seed) % count


def upload(width: int, height: int, bits: int, seed: int, first: int, count: int, skip: int) -> bytes:
    per = 16 // bits
    return b"".join(
        struct.pack("<H", sum(texel(seed, x * per + n, y + skip, first, count) << (n * bits) for n in range(per)))
        for y in range(height)
        for x in range(width)
    )


def palette(count: int, seed: int) -> bytes:
    return b"".join(struct.pack("<H", 0 if i == 0 else ((i * 0x123 + seed) & 0x7FFF) | 1) for i in range(count))


def build(out: Path) -> Path:
    out.mkdir(parents=True, exist_ok=True)
    built = out / "textures.o"
    build_testprog.compile_object("clang", SOURCE, built)
    elf = built.read_bytes()
    sections = build_testprog.read_sections(elf)
    placed, size = build_testprog.layout(sections)
    image = bytearray(size)
    for section in placed:
        if section.kind != build_testprog.SHT_NOBITS:
            at = section.address - build_testprog.LOAD_ADDRESS
            image[at : at + section.size] = elf[section.offset : section.offset + section.size]
    build_testprog.relocate(elf, sections, image, build_testprog.symbols(elf, sections))
    executable = out / "textures.exe"
    executable.write_bytes(build_testprog.psx_exe(bytes(image)))
    return executable


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("out", type=Path)
    print(build(parser.parse_args().out))
    print(f"{'':32} DuckStation (XXH3-64)  Beetle PSX HW (CRC-32)")
    for name, case in UPLOADS.items():
        pixels = upload(*case)
        print(f"{name:32} {xxhash.xxh3_64_intdigest(pixels):016X}       {zlib.crc32(pixels):x}")
    for name, (count, seed, first, last) in PALETTES.items():
        entries = palette(count, seed)
        print(f"{name:32} {xxhash.xxh3_64_intdigest(entries[2 * first : 2 * last + 2]):016X}       {zlib.crc32(entries):x}")


if __name__ == "__main__":
    main()
