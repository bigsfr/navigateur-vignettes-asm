#!/usr/bin/env python3
"""Captures RGBA type 6 realistes facon Windows (Snipping Tool / WIC) :
1920x1080, 2560x1440, 3840x2160, chunks ancillary sRGB/gAMA/pHYs/iTXt/
iCCP volumineux/PLTE suggere, IDAT multiples (64 Kio, 8 Kio, impairs,
vide intercale). Plus cas limites pre-IDAT (dims >16384, >64 Mpx,
ancillary tronque, IEND avant IDAT) pour l'instrumentation detail.
Sortie : corpus_captures/ + manifest_captures.json (attendu rc/detail/src).
Pillow cote test uniquement."""
import io, json, os, random, struct, zlib
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "corpus_captures")
os.makedirs(OUT, exist_ok=True)
rng = random.Random(28)

def screenshot(w, h):
    im = Image.new("RGBA", (w, h))
    d = ImageDraw.Draw(im, "RGBA")
    for y in range(0, h, 8):  # fond degrade par bandes
        d.rectangle([0, y, w, y + 8], fill=(30 + y * 60 // h, 60, 120, 255))
    for i in range(60):  # fenetres / icones
        x, y = rng.randrange(w - 320), rng.randrange(h - 200)
        ww, hh = rng.randrange(80, 320), rng.randrange(40, 200)
        d.rectangle([x, y, x + ww, y + hh],
                    fill=(rng.randrange(256), rng.randrange(256), rng.randrange(256), 255))
        for ty in range(y + 6, y + hh - 6, 14):  # lignes de texte simulees
            d.rectangle([x + 8, ty, x + rng.randrange(40, ww - 8), ty + 6],
                        fill=(240, 240, 240, 255))
    d.rectangle([0, h - 48, w, h], fill=(20, 20, 30, 255))  # barre des taches
    return im

def chunk(typ, data):
    c = struct.pack(">I", len(data)) + typ + data
    return c + struct.pack(">I", zlib.crc32(typ + data) & 0xFFFFFFFF)

def split_idat(data, sizes):
    """Re-chunke les IDAT d'un PNG Pillow selon sizes (cycle), 0 = IDAT vide."""
    out, pos, idat = [data[:8]], 8, b""
    while pos + 8 <= len(data):
        ln = int.from_bytes(data[pos:pos + 4], "big")
        typ = data[pos + 4:pos + 8]
        if typ == b"IDAT":
            idat += data[pos + 8:pos + 8 + ln]
        elif typ != b"IEND":
            out.append(data[pos:pos + 12 + ln])
        pos += 12 + ln
    i, k = 0, 0
    while i < len(idat):
        n = sizes[k % len(sizes)]; k += 1
        if n == 0:
            out.append(chunk(b"IDAT", b"")); continue
        out.append(chunk(b"IDAT", idat[i:i + n])); i += n
    out.append(chunk(b"IEND", b""))
    return b"".join(out)

def insert_after_ihdr(data, chunks):
    # IHDR = 8 (signature) + 25 octets
    return data[:33] + b"".join(chunks) + data[33:]

SRGB = chunk(b"sRGB", b"\x00")
GAMA = chunk(b"gAMA", struct.pack(">I", 45455))
PHYS = chunk(b"pHYs", struct.pack(">IIB", 3780, 3780, 1))
ITXT = chunk(b"iTXt", b"XML:com.adobe.xmp\x00\x00\x00\x00\x00<x:xmpmeta/>")
TEXT = chunk(b"tEXt", b"Software\x00Capture d'ecran")
PLTE = chunk(b"PLTE", bytes(range(48)))  # palette suggeree type 6
# iCCP volumineux : profil ~600 Kio compresse (bruit peu compressible)
icc_raw = bytes(rng.randrange(256) for _ in range(600000))
ICCP = chunk(b"iCCP", b"Profil ecran\x00\x00" + zlib.compress(icc_raw, 1))

cases = []
def save(name, data, expected_rc, note, src=None, detail_low=None):
    open(os.path.join(OUT, name), "wb").write(data)
    cases.append({"file": name, "expected_rc": expected_rc, "note": note,
                  "size": len(data), "src": src, "detail_low": detail_low})
    print(name, len(data), "rc attendu", expected_rc, note)

for (w, h) in [(1920, 1080), (2560, 1440), (3840, 2160)]:
    im = screenshot(w, h)
    buf = io.BytesIO(); im.save(buf, "PNG"); base = buf.getvalue()
    save(f"capture_{w}x{h}_wic.png",
         insert_after_ihdr(base, [GAMA, PHYS]), 1, "WIC gAMA+pHYs", [w, h])
    save(f"capture_{w}x{h}_snipping.png",
         insert_after_ihdr(split_idat(base, [65536]), [SRGB, GAMA, PHYS]),
         1, "sRGB+gAMA+pHYs IDAT 64K", [w, h])
    save(f"capture_{w}x{h}_idat8k.png",
         split_idat(base, [8192]), 1, "IDAT 8K", [w, h])
    save(f"capture_{w}x{h}_idat_impair.png",
         insert_after_ihdr(split_idat(base, [65535, 1, 0, 8191]),
                           [SRGB, GAMA, PHYS, ITXT, TEXT]),
         1, "IDAT impairs+vide iTXt/tEXt", [w, h])

im = screenshot(1920, 1080)
buf = io.BytesIO(); im.save(buf, "PNG"); base = buf.getvalue()
save("capture_1920x1080_iccp.png",
     insert_after_ihdr(base, [ICCP, SRGB, GAMA, PHYS]), 1,
     "iCCP ~600K avant IDAT", [1920, 1080])
save("capture_1920x1080_plte.png",
     insert_after_ihdr(base, [PLTE, SRGB, GAMA, PHYS]), 1,
     "PLTE suggere type6", [1920, 1080])
# captures scroll/panoramique : dimension >16384 (ancienne limite),
# produit <64 Mpx, doivent decoder (limite dimension 65535)
for (w, h) in [(800, 20000), (20000, 800)]:
    buf = io.BytesIO(); screenshot(w, h).save(buf, "PNG")
    save(f"capture_{w}x{h}_scroll.png",
         insert_after_ihdr(buf.getvalue(), [SRGB, GAMA, PHYS]), 1,
         "dimension >16384, <64Mpx", [w, h], detail_low=13)
# region capture petite (passe sans grow)
buf = io.BytesIO(); screenshot(800, 600).save(buf, "PNG")
save("capture_800x600.png", insert_after_ihdr(buf.getvalue(), [SRGB, GAMA, PHYS]),
     1, "region 800x600", [800, 600])

# --- cas limites pre-IDAT : detail/src doivent designer le point exact ---
def ihdr(w, h, depth=8, ctype=6, inter=0):
    return chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, depth, ctype, 0, 0, inter))
SIG = b"\x89PNG\r\n\x1a\n"
save("limite_largeur_16385.png", SIG + ihdr(16385, 10) + chunk(b"IDAT", b"x") +
     chunk(b"IEND", b""), 0, "largeur 16385 acceptee, EOF IDAT", [16385, 10], detail_low=14)
save("limite_hauteur_20000.png", SIG + ihdr(1920, 20000) + chunk(b"IDAT", b"x") +
     chunk(b"IEND", b""), 0, "hauteur 20000 acceptee, EOF IDAT", [1920, 20000], detail_low=14)
save("limite_dim_65536.png", SIG + ihdr(65536, 10) + chunk(b"IDAT", b"x") +
     chunk(b"IEND", b""), 0, "dimension >65535", [65536, 10], detail_low=6)
save("limite_64mpx.png", SIG + ihdr(8192, 8193) + chunk(b"IDAT", b"x") +
     chunk(b"IEND", b""), 0, ">64 Mpx", [8192, 8193], detail_low=7)
save("limite_dims_zero.png", SIG + ihdr(0, 1080) + chunk(b"IDAT", b"x") +
     chunk(b"IEND", b""), 0, "largeur 0", [0, 1080], detail_low=5)
# ancillary dont la longueur declaree depasse la fin de fichier (tronque
# avant IDAT, facon synchro cloud incomplete) : IHDR 1920x1080 type6
trunc = SIG + ihdr(1920, 1080) + struct.pack(">I", 900000) + b"iCCP" + b"A" * 200000
save("limite_ancillary_tronque.png", trunc, 0, "iCCP tronque avant IDAT", [1920, 1080], detail_low=2)
save("limite_iend_sans_idat.png", SIG + ihdr(1920, 1080) + SRGB + GAMA +
     chunk(b"IEND", b""), 0, "IEND avant IDAT", [1920, 1080], detail_low=3)
save("limite_ihdr_court.png", SIG + chunk(b"IHDR", b"\x00" * 8) +
     chunk(b"IEND", b""), 0, "IHDR <13 octets", None, detail_low=4)
# IDAT present mais zlib invalide : detail doit passer en sous-code zlib/inflate
save("limite_idat_zlib_invalide.png",
     SIG + ihdr(1920, 1080) + SRGB + chunk(b"IDAT", b"\xff" * 100) +
     chunk(b"IEND", b""), 0, "zlib invalide apres IDAT", [1920, 1080], detail_low=11)

json.dump(cases, open(os.path.join(OUT, "manifest.json"), "w"), indent=1)
print(len(cases), "cas")
