#!/usr/bin/env python3
"""Corpus classification WebP v27 : le dispatch ne testait que le premier
chunk ("VP8 " immediat -> raison 7) ; un VP8X+VP8 lossy (ajimg-141922.webp
du log Jerome, raison=3 au lieu de 7) partait au decodeur VP8L qui refusait
-> raison 3. Attendu v27 : DecodeWebpNative retourne 4 (sans decodeur)
pour lossy/anime, mappe raison=7 par DecodeViaDecoder ; 1 pour VP8L.
Pillow cote test uniquement.
"""
import json, os, random, struct

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "corpus_classif")
os.makedirs(OUT, exist_ok=True)
from PIL import Image

rng = random.Random(7)
def img(w, h, alpha=False):
    im = Image.new("RGBA" if alpha else "RGB", (w, h))
    px = []
    for y in range(h):
        for x in range(w):
            p = ((x * 4 + rng.randint(0, 30)) & 0xFF, (y * 4) & 0xFF, (x + y) & 0xFF)
            px.append(p + (200,) if alpha else p)
    im.putdata(px)
    return im

def chunks(data):
    out, pos = [], 12
    while pos + 8 <= len(data):
        typ = data[pos:pos+4].decode("latin1")
        size = struct.unpack_from("<I", data, pos + 4)[0]
        out.append(typ)
        pos += 8 + size + (size & 1)
    return out

cases = []
def save(name, im, expected, **kw):
    path = os.path.join(OUT, name)
    if isinstance(im, list):
        im[0].save(path, save_all=True, append_images=im[1:], **kw)
    else:
        im.save(path, **kw)
    data = open(path, "rb").read()
    cases.append({"file": name, "expected_rc": expected, "chunks": chunks(data),
                  "size": len(data)})
    print(name, chunks(data), "attendu rc", expected)

save("lossy.webp", img(64, 48), 4, quality=80)                    # VP8
save("lossy_alpha.webp", img(64, 48, True), 4, quality=80)        # VP8X+ALPH+VP8
save("lossless.webp", img(64, 48), 1, lossless=True)              # VP8L
save("lossless_alpha.webp", img(64, 48, True), 1, lossless=True)  # VP8L (alpha interne)
save("lossy_exif.webp", img(64, 48), 4, quality=80, exif=b"Exif\x00\x00" + b"\x00" * 32)  # VP8X+VP8+EXIF
save("lossless_exif.webp", img(64, 48), 1, lossless=True, exif=b"Exif\x00\x00" + b"\x00" * 32)
save("anim_lossy.webp", [img(64, 48), img(64, 48)], 4, quality=80, duration=100, loop=0)
save("anim_lossless.webp", [img(64, 48), img(64, 48)], 4, lossless=True, duration=100, loop=0)
# VP8X synthetique : VP8X + VP8L (extended lossless, doit decoder)
data = open(os.path.join(OUT, "lossless.webp"), "rb").read()
vp8l = data[12:]
vp8x = b"VP8X" + struct.pack("<I", 10) + bytes([0, 0, 0, 0]) + \
       struct.pack("<I", 63)[:3] + struct.pack("<I", 47)[:3]
body = b"WEBP" + vp8x + vp8l
open(os.path.join(OUT, "vp8x_vp8l.webp"), "wb").write(b"RIFF" + struct.pack("<I", len(body)) + body)
cases.append({"file": "vp8x_vp8l.webp", "expected_rc": 1,
              "chunks": chunks(open(os.path.join(OUT, "vp8x_vp8l.webp"), "rb").read()),
              "size": 8 + len(body)})
print("vp8x_vp8l.webp", cases[-1]["chunks"], "attendu rc 1")
json.dump(cases, open(os.path.join(OUT, "manifest.json"), "w"), indent=1)
print(len(cases), "cas")

# --- variantes tronquees/garbage post-v28 (ajimg raison=3) ---
# Avant correctif : ALPH tronque, EXIF tronque apres VP8, garbage apres
# RIFF retournaient rc=0 (raison=3) au lieu de rc=4 (raison=7) ;
# EXIF tronque apres VP8L et garbage apres VP8L retournaient rc=0 au
# lieu de decoder. ICCP tronque avant image : v30 rc=4 (sans
# decodeur, raison=7) detail 29 conserve (ajimg log v29, VP8X flags
# 0x38 canvas 2048x2048 detail 0x0838031D) ; autre chunk inconnu
# tronque avant image : rc=0 detail 29 (borne de la regle).
def raw_save(name, data, expected, detail_low, src="64x48"):
    open(os.path.join(OUT, name), "wb").write(data)
    cases.append({"file": name, "expected_rc": expected,
                  "chunks": chunks(data), "size": len(data),
                  "detail_low": detail_low, "src": src})
    print(name, chunks(data), "attendu rc", expected, "detail", detail_low)

def chunk_positions(data):
    out, pos = [], 12
    while pos + 8 <= len(data):
        size = struct.unpack_from("<I", data, pos + 4)[0]
        out.append((data[pos:pos+4], pos, size))
        pos += 8 + size + (size & 1)
    return out

alpha = open(os.path.join(OUT, "lossy_alpha.webp"), "rb").read()  # VP8X+ALPH+VP8
b = bytearray(alpha)
struct.pack_into("<I", b, chunk_positions(alpha)[1][1] + 4, 999999)
raw_save("lossy_alph_trunc.webp", bytes(b), 4, 27)          # ALPH tronque
raw_save("lossy_exif_trunc.webp",
         alpha + b"EXIF" + struct.pack("<I", 999999) + b"Exif\x00\x00" + b"\x00" * 20,
         4, 27)                                             # EXIF tronque apres VP8
raw_save("lossy_trailing_garbage.webp",
         alpha + b"GARBAGEGARBAGE" + struct.pack("<I", 999999) + b"xyz",
         4, 27)                                             # garbage apres RIFF
vp8pos = chunk_positions(alpha)[2][1]
raw_save("lossy_vp8_trunc.webp", alpha[:vp8pos + 20], 4, 27)  # VP8 tronque
vp8x_end = 12 + 8 + 10
iccp = b"ICCP" + struct.pack("<I", 999999) + b"\x00" * 30
d = alpha[:vp8x_end] + iccp + alpha[vp8x_end:]
d = b"RIFF" + struct.pack("<I", len(d) - 8) + d[8:]
raw_save("lossy_iccp_trunc.webp", d, 4, 29)                 # ICCP tronque avant image -> rc4
# ajimg log v29 : VP8X flags 0x38 (ICCP+alpha+EXIF), canvas
# 2048x2048, ICCP declare hors fichier avant le chunk image.
vp8x = b"VP8X" + struct.pack("<I", 10) + bytes([0x38, 0, 0, 0]) + \
       struct.pack("<I", 2047)[:3] + struct.pack("<I", 2047)[:3]
body = b"WEBP" + vp8x + b"ICCP" + struct.pack("<I", 999999) + b"\x00" * 64
raw_save("ajimg_iccp_trunc_2048.webp",
         b"RIFF" + struct.pack("<I", len(body)) + body, 4, 29, "2048x2048")
# borne : chunk inconnu tronque avant image = refus detail 29 rc0
body = b"WEBP" + vp8x + b"zzzz" + struct.pack("<I", 999999) + b"\x00" * 64
raw_save("unknown_trunc_2048.webp",
         b"RIFF" + struct.pack("<I", len(body)) + body, 0, 29, "2048x2048")
anim = open(os.path.join(OUT, "anim_lossy.webp"), "rb").read()
raw_save("anim_trunc.webp", anim[:-10], 4, 27)              # ANMF tronque
ll = open(os.path.join(OUT, "lossless_exif.webp"), "rb").read()  # VP8X+VP8L+EXIF
b = bytearray(ll)
struct.pack_into("<I", b, chunk_positions(ll)[2][1] + 4, 999999)
raw_save("lossless_exif_trunc.webp", bytes(b), 1, 31)       # EXIF tronque apres VP8L
raw_save("lossless_trailing_garbage.webp",
         ll + b"JUNKJUNK" + struct.pack("<I", 999999), 1, 31)
json.dump(cases, open(os.path.join(OUT, "manifest.json"), "w"), indent=1)
print(len(cases), "cas au total")
