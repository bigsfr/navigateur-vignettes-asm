#!/usr/bin/env python3
"""Pixel-exact GIF decoding checks using the repository's native harness."""
import os
import pathlib
import shutil
import struct
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent


def _lzw_data(indices):
    codes = []
    for index in indices:
        codes.extend((4, index))
    codes.append(5)
    bits = 0
    nbits = 0
    packed = bytearray()
    for code in codes:
        bits |= code << nbits
        nbits += 3
        while nbits >= 8:
            packed.append(bits & 0xFF)
            bits >>= 8
            nbits -= 8
    if nbits:
        packed.append(bits & 0xFF)
    return b"\x02" + bytes([len(packed)]) + packed + b"\x00"


def _frame(width, height, pixels, interlaced=False, palette=None):
    packed = 0x40 if interlaced else 0
    parts = [b"\x2c", struct.pack("<HHHHB", 0, 0, width, height, packed)]
    if palette is not None:
        packed |= 0x80 | (len(palette).bit_length() - 2)
        parts[1] = struct.pack("<HHHHB", 0, 0, width, height, packed)
        parts.append(b"".join(bytes(color) for color in palette))
    rows = range(height)
    if interlaced:
        rows = [y for start, step in ((0, 8), (4, 8), (2, 4), (1, 2))
                for y in range(start, height, step)]
    stream = [pixels[y * width + x] for y in rows for x in range(width)]
    parts.append(_lzw_data(stream))
    return b"".join(parts)


def make_gif(width, height, pixels, global_palette, transparent=None,
             interlaced=False, later_frame=None, local_palette=None):
    table_size_code = len(global_palette).bit_length() - 2
    packed = 0x80 | 0x70 | table_size_code
    data = [b"GIF89a", struct.pack("<HHBBB", width, height, packed, 0, 0),
            b"".join(bytes(color) for color in global_palette)]
    if transparent is not None:
        data.append(b"\x21\xf9\x04\x01\x00\x00" +
                    bytes([transparent, 0]))
    data.append(_frame(width, height, pixels, interlaced, local_palette))
    if later_frame is not None:
        data.append(_frame(width, height, later_frame))
    data.append(b"\x3b")
    return b"".join(data)


def expected_bgra(pixels, palette, transparent=None):
    out = bytearray()
    for index in pixels:
        red, green, blue = palette[index]
        out.extend((blue, green, red, 0 if index == transparent else 255))
    return bytes(out)


def run_case(harness, directory, name, gif, width, height, expected):
    source = directory / (name + ".gif")
    output = directory / (name + ".bin")
    source.write_bytes(gif)
    subprocess.run([str(harness), "g", str(source), str(output), "160"],
                   check=True, capture_output=True, timeout=30)
    result = output.read_bytes()
    rc, src_w, src_h, out_w = struct.unpack_from("<4Q", result, 0)
    out_h = struct.unpack_from("<Q", result, 40)[0]
    assert rc == 1, f"{name}: decoder returned {rc}"
    assert (src_w, src_h, out_w, out_h) == (width, height, width, height), (
        f"{name}: dimensions {(src_w, src_h, out_w, out_h)}")
    actual = result[64:64 + width * height * 4]
    assert actual == expected, f"{name}: decoded BGRA pixels differ"


def main():
    nasm = os.environ.get("NASM") or shutil.which("nasm")
    if not nasm:
        raise RuntimeError("NASM is required to build tests/harness.asm")

    with tempfile.TemporaryDirectory(prefix="gif-decode-") as temp:
        directory = pathlib.Path(temp)
        obj = directory / "harness.o"
        harness = directory / "harness"
        subprocess.run([nasm, "-f", "elf64", "-I", str(ROOT) + "/",
                        str(ROOT / "tests/harness.asm"), "-o", str(obj)],
                       cwd=ROOT, check=True)
        subprocess.run(["ld", "-o", str(harness), str(obj)],
                       cwd=ROOT, check=True)

        palette = [(0, 0, 0), (255, 0, 0), (0, 255, 0), (0, 0, 255)]
        pixels = [0, 1, 2, 3, 1,
                  3, 2, 1, 0, 2,
                  1, 3, 0, 2, 3,
                  2, 0, 3, 1, 0]
        changed_frame = [3 - index for index in pixels]
        gif = make_gif(5, 4, pixels, palette, transparent=0,
                       interlaced=True, later_frame=changed_frame)
        run_case(harness, directory, "interlaced-transparent-first-frame",
                 gif, 5, 4, expected_bgra(pixels, palette, transparent=0))

        local_palette = [(8, 24, 40), (90, 110, 130),
                         (160, 180, 200), (220, 230, 240)]
        local_pixels = [3, 2, 1, 0, 2, 0]
        gif = make_gif(3, 2, local_pixels, palette,
                       local_palette=local_palette)
        run_case(harness, directory, "local-palette-opaque", gif, 3, 2,
                 expected_bgra(local_pixels, local_palette))

    print("GIF decoder: 2 pixel-exact cases")


if __name__ == "__main__":
    main()
