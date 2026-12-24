#!/usr/bin/env python3
"""Captures Windows 1920x1050 RGBA8 du log v29 (detail 0x00060802,
sous-code 2 chunk pre-IDAT tronque/absent, 11 fichiers 200 Ko-2,1 Mo).
Reproductions : ancillary reels Snipping Tool/WIC (pHYs, gAMA, cHRM,
sRGB, iTXt, tEXt, PLTE/tRNS sur RGBA), flux zlib sans bloc final
(sync-flush seul) + tEXt tronque apres IDAT, longueur ancillary
surestimee/hors fichier avant IDAT et entre IDAT (IDAT intact
derriere, CRC exact). Attendu v30 : decodage pixel-exact (reference
= image d'origine, Pillow rejette les variantes tronquees) ;
negatifs sans IDAT recuperable : refus detail 2.
Sortie : corpus_captures_v30/ + manifest.json. Pillow cote test."""
import json, os, random, struct, zlib
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "corpus_captures_v30")
os.makedirs(OUT, exist_ok=True)
rng = random.Random(30)

def screenshot(w, h):
    im = Image.new("RGBA", (w, h), (235, 235, 240, 255))
    d = ImageDraw.Draw(im, "RGBA")
    for i in range(70):
        x, y = rng.randrange(w - 420), rng.randrange(h - 280)
        ww, hh = rng.randrange(100, 400), rng.randrange(60, 250)
        d.rectangle([x, y, x + ww, y + hh],
                    fill=tuple(rng.randrange(256) for _ in range(3)) + (255,))
        for ty in range(y + 8, y + hh - 8, 16):
            d.rectangle([x + 10, ty, x + rng.randrange(50, ww - 10), ty + 7],
                        fill=(20, 20, 20, 255))
    d.rectangle([0, h - 40, w, h], fill=(30, 30, 40, 255))
    noise = Image.effect_noise((w, h), 18).convert("RGBA")
    return Image.blend(im, noise, 0.15)

def chunk(typ, data):
    return (struct.pack(">I", len(data)) + typ + data +
            struct.pack(">I", zlib.crc32(typ + data) & 0xFFFFFFFF))

im = screenshot(1920, 1050)
im.save(os.path.join(OUT, "reference.png"))
raw = bytearray(); px = im.tobytes(); stride = 1920 * 4
for y in range(1050):
    raw.append(0); raw += px[y * stride:(y + 1) * stride]
comp = zlib.compressobj(6, zlib.DEFLATED, 15)
z_sync = comp.compress(bytes(raw)) + comp.flush(zlib.Z_SYNC_FLUSH)
z_full = z_sync + comp.flush()

IHDR = chunk(b"IHDR", struct.pack(">IIBBBBB", 1920, 1050, 8, 6, 0, 0, 0))
PHYS = chunk(b"pHYs", struct.pack(">IIB", 3780, 3780, 1))
GAMA = chunk(b"gAMA", struct.pack(">I", 45455))
CHRM = chunk(b"cHRM", struct.pack(">8I", 31270, 32900, 64000, 33000,
                                  30000, 6000, 15000, 6000))
SRGB = chunk(b"sRGB", b"\x00")
ITXT = chunk(b"iTXt", b"XML:com.adobe.xmp\x00\x00\x00\x00\x00<x:xmpmeta/>")
ITXTC = chunk(b"iTXt", b"Comment\x00\x01\x00\x00\x00" +
              zlib.compress(b"capture" * 2000))
TEXT = chunk(b"tEXt", b"Software\x00Snipping Tool")
PLTE = chunk(b"PLTE", bytes(range(48)))
TRNS = chunk(b"tRNS", struct.pack(">3H", 0, 0, 0))
SIG = b"\x89PNG\r\n\x1a\n"
def idats(z, n=65536):
    return b"".join(chunk(b"IDAT", z[i:i + n]) for i in range(0, len(z), n))
trunc_text = struct.pack(">I", 200000) + b"tEXt" + b"Comment\x00" + b"x" * 500
over_text = struct.pack(">I", 999999) + chunk(b"tEXt", b"Comment\x00" + b"x" * 1000)[4:]
over_iccp = struct.pack(">I", 999999) + chunk(
    b"iCCP", b"prof\x00\x00" + zlib.compress(b"q" * 50000))[4:]
half = len(z_full) // 2

cases = []
def save(name, data, rc, note, detail_low=None):
    open(os.path.join(OUT, name), "wb").write(data)
    cases.append({"file": name, "expected_rc": rc, "note": note,
                  "size": len(data), "src": [1920, 1050],
                  "detail_low": detail_low})
    print(name, len(data), "rc attendu", rc, note)

base = SIG + IHDR + PHYS
save("capture_1920x1050_snipping.png", base + idats(z_full) + chunk(b"IEND", b""),
     1, "WIC/Snipping pHYs IDAT 64K")
save("capture_1920x1050_ancillary.png",
     SIG + IHDR + GAMA + CHRM + SRGB + PHYS + ITXT + ITXTC + TEXT + PLTE + TRNS +
     idats(z_full) + chunk(b"IEND", b""), 1, "gAMA cHRM sRGB pHYs iTXt tEXt PLTE tRNS")
save("capture_sync_sans_bloc_final.png", base + idats(z_sync) + chunk(b"IEND", b""),
     1, "zlib sync-flush seul, pas de bloc final/Adler")
save("capture_sync_text_tronque.png", base + idats(z_sync) + trunc_text,
     1, "sync-flush + tEXt tronque apres IDAT (detail 2 avant v30)")
save("capture_sync_sans_iend.png", base + idats(z_sync),
     1, "sync-flush sans IEND")
save("capture_pre_text_surestime.png", base + over_text + idats(z_full) +
     chunk(b"IEND", b""), 1, "tEXt longueur hors fichier avant IDAT intact")
save("capture_pre_iccp_surestime.png", base + over_iccp + idats(z_full) +
     chunk(b"IEND", b""), 1, "iCCP longueur hors fichier avant IDAT intact")
save("capture_entre_text_surestime.png",
     base + chunk(b"IDAT", z_full[:half]) + over_text +
     chunk(b"IDAT", z_full[half:]) + chunk(b"IEND", b""),
     1, "tEXt longueur surestimee entre IDAT")
save("capture_entre_text_hors_fichier.png",
     base + chunk(b"IDAT", z_full[:half]) +
     struct.pack(">I", 9999999) + over_text[4:] +
     chunk(b"IDAT", z_full[half:]) + chunk(b"IEND", b""),
     1, "tEXt longueur hors fichier entre IDAT")
# negatifs : aucun IDAT recuperable, refus detail 2 conserve
save("negatif_text_surestime_sans_idat.png", base + over_text,
     0, "ancillary tronque, aucun IDAT derriere", detail_low=2)
save("negatif_iend_sans_idat.png", base + chunk(b"IEND", b""),
     0, "IEND avant IDAT", detail_low=3)
json.dump(cases, open(os.path.join(OUT, "manifest.json"), "w"), indent=1)
print(len(cases), "cas")
