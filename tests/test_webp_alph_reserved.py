#!/usr/bin/env python3
"""WebP ALPH : les bits reserves de l'en-tete doivent etre ignores.

En-tete ALPH (1 octet) : bits 0-1 compression, 2-3 filtre,
4-5 pretraitement, 6-7 reserves. La RFC 9649 (conteneur WebP) impose
aux lecteurs d'ignorer les bits reserves ; libwebp a retire en
decembre 2026 le controle qui rejetait un ALPH dont les deux bits
reserves n'etaient pas a zero. Notre Vp8Alpha (vp8.inc) ne lit que
compression et filtre : ce test le prouve sur le corpus alpha reel.

Pour chaque fichier de tests/vp8/corpus_alpha/, on decode l'original
puis des variantes dont l'octet d'en-tete ALPH a les bits reserves
(6-7) forces a 1, et aussi les bits 4-7 forces a 1 : la sortie BGRA
doit etre strictement identique, octet pour octet.

Usage : python3 tests/test_webp_alph_reserved.py
"""
import base64
import glob
import os
import struct
import subprocess
import sys
import tempfile

BASE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CORPUS = sorted(glob.glob(os.path.join(BASE, "tests", "vp8", "corpus_alpha", "*.webp")))

# Echantillon ALPH+VP8 64x64 (alpha3 du corpus, en-tete ALPH 0x01)
# integre pour qu'un clone neuf sans corpus binaire teste quand meme.
EMBEDDED = base64.b64decode(
    "UklGRrABAABXRUJQVlA4WAoAAAAQAAAAPwAAPwAAQUxQSHsAAAABCYBIan/zBSL6nzoYt5Gk6GAx"
    "/5yH8RcxAQrctlG0Y2xHj3gegFwQAkkwAyDTwBVJhJNRMkRa/F4F4SAKJk6wE/9P97qI+U/3+/Z7"
    "tqi7vP10l9GnA9hbSsHZB09F8vYg2YsGfB1dPjyfa13eHtTBTtmljpL4XBfyzQQAVlA4IA4BAACQ"
    "CQCdASpAAEAAPjEWiUMiISEgrAgAQAYJYgC7M6sIR83+I3RPQlwzXGAcAEm8utayrQSyIfYOAQXd"
    "mK3lqq1759OAF0LEJWZsEf//aGxft/+WQAQAAP7//ph8Fc5Rzfb4aRpqZgCYrW+DAfMBrpK+yhz/"
    "8ma2UMaTFw/pXiC/61Mst8VQLS2296XqhD5T+kx6CdTjmN/Fg7/7EoX/+J/DJly4q3FnWsAGwnpL"
    "tv4lUCB0wKXNNXFQu570krb+13wz2w1nWIB3m7jXCEHHwD6G58BWyT/DlW/cFQwEQDfQJTRmJUAE"
    "ehTiuSrhBeX83BBVk9kGHKxZhodz55xPfaOBm1XQS/2YzDCD+VSAAAA=")


def alph_header_offset(data):
    """Offset de l'octet d'en-tete du chunk ALPH, ou None."""
    if data[:4] != b"RIFF" or data[8:12] != b"WEBP":
        return None
    i = 12
    while i + 8 <= len(data):
        tag = data[i:i + 4]
        size = struct.unpack("<I", data[i + 4:i + 8])[0]
        if tag == b"ALPH" and size >= 1:
            return i + 8
        i += 8 + size + (size & 1)
    return None


def build_harness(tmp):
    obj = os.path.join(tmp, "harness_vp8.o")
    exe = os.path.join(tmp, "harness_vp8")
    subprocess.run(
        ["nasm", "-f", "elf64", "-i", BASE + os.sep,
         os.path.join(BASE, "tests", "webp", "harness_vp8.asm"),
         "-o", obj], check=True, cwd=os.path.join(BASE, "tests", "webp"))
    subprocess.run(
        ["gcc", "-O2", "-no-pie", os.path.join(BASE, "tests", "webp", "harness.c"), obj,
         "-o", exe], check=True)
    return exe


def decode(exe, tmp, name, data):
    src = os.path.join(tmp, name + ".webp")
    out = os.path.join(tmp, name + ".bgra")
    with open(src, "wb") as f:
        f.write(data)
    r = subprocess.run([exe, src, out], capture_output=True, text=True)
    if r.returncode != 0:
        raise AssertionError(f"{name}: harnais rc={r.returncode} {r.stdout} {r.stderr}")
    with open(out, "rb") as f:
        return r.stdout.strip(), f.read()


def main():
    samples = [(os.path.splitext(os.path.basename(p))[0], open(p, "rb").read())
               for p in CORPUS] or [("alpha_embedded", EMBEDDED)]
    checks = 0
    with tempfile.TemporaryDirectory() as tmp:
        exe = build_harness(tmp)
        for name, data in samples:
            off = alph_header_offset(data)
            assert off is not None, f"{name}: pas de chunk ALPH"
            header = data[off]
            assert header & 0xC0 == 0, f"{name}: bits reserves deja a 1 ({header:#04x})"
            line0, bgra0 = decode(exe, tmp, name + "_orig", data)
            assert bgra0, f"{name}: sortie vide"
            # Bits reserves 6-7 a 1 (cas RFC 9649 / libwebp), puis 4-7 a 1.
            for mask in (0xC0, 0xF0):
                mutated = bytearray(data)
                mutated[off] = header | mask
                line, bgra = decode(exe, tmp, f"{name}_mask{mask:02x}", bytes(mutated))
                assert bgra == bgra0, (
                    f"{name}: masque {mask:#04x} sur en-tete ALPH "
                    f"({header:#04x} -> {header | mask:#04x}) change les pixels")
                checks += 1
            print(f"{name}: en-tete ALPH {header:#04x}, {line0}, "
                  f"bits reserves ignores, BGRA identique ({len(bgra0)} octets)")
    print(f"OK test_webp_alph_reserved : {checks} variantes, "
          f"{len(samples)} fichiers, decodage identique")
    return 0


if __name__ == "__main__":
    sys.exit(main())
