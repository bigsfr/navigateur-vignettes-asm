#!/usr/bin/env python3
"""JPEG Facebook progressifs du log v29 : detail 0xC2030812 (sous-code
18, 2048x1536 et 1536x2048) et 0xC2030818 (sous-code 24, 1511x2015).
Reproductions Pillow/libjpeg progressif (scans spectraux/approximation
successive, tables optimisees, restart, APP0 JFIF, APP1 EXIF, APP2 ICC,
APP13 Photoshop/FBMD, COM) + encodeur maison jpeg_enc_v30.py (scripts
arbitraires, echantillonnages 420/422/444/411/440, restart).
Cas v30 : segment/garbage/EOF apres le dernier scan sans EOI et scan
progressif ulterieur tronque -> finition partielle rc=1 ; premier scan
tronque, baseline tronque, EOI sans scan -> refus detail 24/18.
Sortie : corpus_v30/ + manifest.json (ref = fichier Pillow de
reference pixels pour les cas partiels)."""
import io, json, os, random, struct, sys
from PIL import Image, ImageDraw, ImageFilter
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from jpeg_enc_v30 import encode

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "corpus_v30")
os.makedirs(OUT, exist_ok=True)
rng = random.Random(30)

def photo(w, h, seed=1):
    r = random.Random(seed)
    im = Image.new("RGB", (w, h))
    d = ImageDraw.Draw(im)
    for y in range(h):
        d.line([(0, y), (w, y)], fill=(int(80 + 120 * y / h), 140,
                                       int(220 - 100 * y / h)))
    for _ in range(160):
        x, y = r.randrange(w), r.randrange(h)
        ww, hh = r.randrange(40, 420), r.randrange(30, 300)
        col = tuple(r.randrange(256) for _ in range(3))
        if r.random() < 0.5:
            d.ellipse([x, y, x + ww, y + hh], fill=col)
        else:
            d.rectangle([x, y, x + ww, y + hh], fill=col)
    noise = Image.effect_noise((w, h), 14).convert("RGB")
    im = Image.blend(im, noise, 0.18).filter(ImageFilter.GaussianBlur(1.2))
    return im

def seg(marker, payload):
    return b"\xff" + bytes([marker]) + struct.pack(">H", len(payload) + 2) + payload

APP1 = seg(0xE1, b"Exif\x00\x00" + b"MM\x00*\x00\x00\x00\x08\x00\x00" + b"\x00" * 200)
APP2 = seg(0xE2, b"ICC_PROFILE\x00\x01\x01" + bytes(range(256)) * 4)
APP13 = seg(0xED, b"Photoshop 3.0\x00" + b"8BIM\x04\x04" + b"FBMD" + b"\x00" * 300)
COM = seg(0xFE, b"FBMD01000a0c0000")
EXTRA = APP1 + APP2 + APP13 + COM

def pillow_jpeg(im, **kw):
    buf = io.BytesIO(); im.save(buf, "JPEG", **kw); return buf.getvalue()

def insert_after_soi(data, extra):
    assert data[:2] == b"\xff\xd8"
    return data[:2] + extra + data[2:]

def sos_offsets(data):
    """Positions des marqueurs SOS et debuts/fins d'entropie."""
    out = []; i = 2
    while i + 3 < len(data):
        if data[i] != 0xFF:
            i += 1; continue
        m = data[i + 1]
        if m == 0xD9:
            break
        if m == 0xDA:
            ln = struct.unpack(">H", data[i + 2:i + 4])[0]
            start = i + 2 + ln
            j = start
            while j + 1 < len(data):
                if data[j] == 0xFF and data[j + 1] not in (0x00,) and \
                        not (0xD0 <= data[j + 1] <= 0xD7):
                    break
                j += 2 if data[j] == 0xFF else 1
            out.append((i, start, j)); i = j; continue
        if m in (0xD8,) or 0xD0 <= m <= 0xD7 or m == 0x01:
            i += 2; continue
        ln = struct.unpack(">H", data[i + 2:i + 4])[0]
        i += 2 + ln
    return out

cases = []
def save(name, data, rc, note, detail_low=None, ref=None, mae_max=None):
    open(os.path.join(OUT, name), "wb").write(data)
    im = None
    cases.append({"file": name, "expected_rc": rc, "note": note,
                  "size": len(data), "detail_low": detail_low,
                  "ref": ref or name, "mae_max": mae_max})
    print(name, len(data), "rc", rc, note)

# --- type Facebook Pillow/libjpeg ---
im2048 = photo(2048, 1536, 1)
fb = insert_after_soi(pillow_jpeg(im2048, quality=85, progressive=True,
                                  optimize=True, subsampling=2), EXTRA)
save("fb_2048x1536_prog.jpg", fb, 1, "progressif q85 420 optimize EXIF ICC APP13 COM", mae_max=4.0)
assert fb[-2:] == b"\xff\xd9"
save("fb_2048_app13_apres_sans_eoi.jpg", fb[:-2] + APP13, 1,
     "APP13 apres dernier scan, EOF sans EOI (detail 18 avant v30)",
     ref="fb_2048x1536_prog.jpg", mae_max=4.0)
save("fb_2048_garbage_sans_eoi.jpg", fb[:-2] + b"garbage-sans-marqueur" * 10, 1,
     "garbage apres scans, sans EOI (detail 18 avant v30)",
     ref="fb_2048x1536_prog.jpg", mae_max=4.0)
save("fb_2048_app13_tronque_sans_eoi.jpg",
     fb[:-2] + b"\xff\xed" + struct.pack(">H", 500) + b"Photoshop 3.0\x00FBMD", 1,
     "APP13 tronque apres dernier scan, sans EOI",
     ref="fb_2048x1536_prog.jpg", mae_max=4.0)
scans = sos_offsets(fb)
print("scans fb 2048 :", len(scans))
sos, start, end = scans[-1]
cut = start + (end - start) // 2
save("fb_2048_dernier_scan_tronque.jpg", fb[:cut], 1,
     "dernier scan progressif tronque a 50% (detail 24 avant v30)",
     ref="fb_2048x1536_prog.jpg", mae_max=12.0)
sos, start, end = scans[4]
cut = start + (end - start) // 2
save("fb_2048_scan_milieu_tronque.jpg", fb[:cut], 1,
     "scan progressif 5 tronque, finition partielle",
     ref="fb_2048x1536_prog.jpg", mae_max=25.0)
sos, start, end = scans[0]
save("fb_2048_premier_scan_tronque.jpg", fb[:start + (end - start) // 2], 0,
     "premier scan tronque : refus conserve", detail_low=24)
save("fb_2048_eoi_sans_scan.jpg", fb[:scans[0][0]] + b"\xff\xd9", 0,
     "EOI avant tout scan : refus conserve", detail_low=18)
base = pillow_jpeg(im2048, quality=85, subsampling=2)
bscans = sos_offsets(base)
save("fb_2048_baseline_scan_tronque.jpg",
     base[:bscans[0][1] + (bscans[0][2] - bscans[0][1]) * 3 // 4], 0,
     "baseline scan tronque : refus conserve", detail_low=24)

im1511 = photo(1511, 2015, 2)
fb2 = insert_after_soi(pillow_jpeg(im1511, quality=85, progressive=True,
                                   optimize=True, subsampling=2), EXTRA)
save("fb_1511x2015_prog.jpg", fb2, 1, "progressif 1511x2015 q85 420 optimize",
     mae_max=4.0)
scans2 = sos_offsets(fb2)
print("scans fb 1511 :", len(scans2))
sos, start, end = scans2[-1]
save("fb_1511_dernier_scan_tronque.jpg", fb2[:start + (end - start) // 2], 1,
     "1511x2015 dernier scan tronque (detail 24 log v29)",
     ref="fb_1511x2015_prog.jpg", mae_max=12.0)
save("fb_1511_app13_apres_sans_eoi.jpg", fb2[:-2] + APP13, 1,
     "1511x2015 APP13 apres scans sans EOI", ref="fb_1511x2015_prog.jpg",
     mae_max=4.0)
save("fb_2048_restart_prog.jpg",
     insert_after_soi(pillow_jpeg(im2048, quality=85, progressive=True,
                                  optimize=True, subsampling=2,
                                  restart_marker_blocks=8), EXTRA), 1,
     "progressif restart 8", mae_max=4.0)

# --- scripts maison 640x480 ---
im = photo(640, 480, 3)
S420 = [(2, 2), (1, 1), (1, 1)]
libjpeg = [([0, 1, 2], 0, 0, 0, 1), ([0], 1, 5, 0, 2), ([2], 1, 63, 0, 1),
           ([1], 1, 63, 0, 1), ([0], 6, 63, 0, 2), ([0], 1, 63, 2, 1),
           ([0, 1, 2], 0, 0, 1, 0), ([2], 1, 63, 1, 0), ([1], 1, 63, 1, 0),
           ([0], 1, 63, 1, 0)]
scripts = {
    "libjpeg": libjpeg,
    "dc_single": [([0], 0, 0, 0, 0), ([1], 0, 0, 0, 0), ([2], 0, 0, 0, 0),
                  ([0], 1, 63, 0, 0), ([1], 1, 63, 0, 0), ([2], 1, 63, 0, 0)],
    "multi_refine": [([0, 1, 2], 0, 0, 0, 2), ([0], 1, 63, 0, 3),
                     ([1], 1, 63, 0, 2), ([2], 1, 63, 0, 2),
                     ([0, 1, 2], 0, 0, 2, 1), ([0], 1, 63, 3, 2),
                     ([1], 1, 63, 2, 1), ([2], 1, 63, 2, 1),
                     ([0, 1, 2], 0, 0, 1, 0), ([0], 1, 63, 2, 1),
                     ([1], 1, 63, 1, 0), ([2], 1, 63, 1, 0), ([0], 1, 63, 1, 0)],
    "spectral_split": [([0, 1, 2], 0, 0, 0, 0)] +
                      [([0], s, e, 0, 0) for s, e in
                       [(1, 2), (3, 5), (6, 10), (11, 20), (21, 63)]] +
                      [([1], 1, 63, 0, 0), ([2], 1, 63, 0, 0)],
    "ac_before_dc": [([0], 1, 63, 0, 0), ([1], 1, 63, 0, 0),
                     ([2], 1, 63, 0, 0), ([0, 1, 2], 0, 0, 0, 0)],
    "moz_like": [([0, 1, 2], 0, 0, 0, 1), ([0], 1, 3, 0, 2),
                 ([2], 1, 63, 0, 1), ([1], 1, 63, 0, 1), ([0], 4, 63, 0, 2),
                 ([0], 1, 63, 2, 1), ([0, 1, 2], 0, 0, 1, 0),
                 ([2], 1, 63, 1, 0), ([1], 1, 63, 1, 0), ([0], 1, 63, 1, 0)],
}
for name, script in scripts.items():
    save(f"script_{name}.jpg", encode(im, S420, script), 1,
         f"script {name} 420", mae_max=6.0)
    save(f"script_{name}_rst4.jpg", encode(im, S420, script, restart=4), 1,
         f"script {name} 420 restart 4", mae_max=6.0)
for sname, samp in [("422", [(2, 1), (1, 1), (1, 1)]),
                    ("444", [(1, 1)] * 3),
                    ("411", [(4, 1), (1, 1), (1, 1)]),
                    ("440", [(1, 2), (1, 1), (1, 1)])]:
    save(f"samp_{sname}.jpg", encode(im, samp, libjpeg), 1,
         f"echantillonnage {sname} script libjpeg", mae_max=8.0)
    save(f"samp_{sname}_rst.jpg",
         encode(im, samp, scripts["multi_refine"], restart=3), 1,
         f"echantillonnage {sname} multi_refine restart 3", mae_max=8.0)
im_odd = photo(751, 1007, 4)
save("odd_751x1007_libjpeg.jpg", encode(im_odd, S420, libjpeg, quality=80), 1,
     "dimensions impaires 751x1007 script libjpeg", mae_max=6.0)
save("odd_751x1007_rst.jpg", encode(im_odd, S420, libjpeg, quality=80,
                                    restart=8), 1,
     "dimensions impaires restart 8", mae_max=6.0)
json.dump(cases, open(os.path.join(OUT, "manifest.json"), "w"), indent=1)
print(len(cases), "cas")
