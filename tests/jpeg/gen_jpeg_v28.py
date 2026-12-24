#!/usr/bin/env python3
"""Hypotheses pour le .jpg raison=3 non journalise du log v28 :
progressif, CMYK, gris, restart, sans EOI (doivent decoder) ;
arithmetique SOF9, lossless SOF3, precision 12 bits, scan tronque,
segment tronque (refus designes par detail 18-25 + src).
Sortie : corpus/ + manifest.json. Pillow cote test uniquement."""
import json, os
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "corpus")
os.makedirs(OUT, exist_ok=True)

im = Image.new("RGB", (320, 240))
d = ImageDraw.Draw(im)
for y in range(240):
    d.line([(0, y), (320, y)], fill=(y, 128, 255 - y))
d.rectangle([40, 40, 200, 160], fill=(200, 60, 60))

cases = []
def save(name, data, rc, detail_low, src="320x240", note=""):
    if isinstance(data, Image.Image):
        data.save(os.path.join(OUT, name), **note_kw)
        data = open(os.path.join(OUT, name), "rb").read()
    else:
        open(os.path.join(OUT, name), "wb").write(data)
    cases.append({"file": name, "expected_rc": rc, "detail_low": detail_low,
                  "src": src, "size": len(data), "note": note})
    print(name, len(data), "rc", rc, "detail", detail_low, note)

note_kw = {}
save("base.jpg", im, 1, None, note="baseline")
note_kw = {"progressive": True}
save("progressif.jpg", im, 1, None, note="progressif SOF2")
note_kw = {"restart_marker_blocks": 2}
save("restart.jpg", im, 1, None, note="restart markers")
note_kw = {}
save("cmyk.jpg", Image.new("CMYK", (320, 240), (0, 100, 100, 50)), 1, None,
     note="CMYK 4 composants")
save("gris.jpg", Image.new("L", (320, 240), 128), 1, None, note="gris 1 composant")
base = open(os.path.join(OUT, "base.jpg"), "rb").read()
save("sans_eoi.jpg", base[:-2], 1, None, note="EOI absent")
save("scan_tronque.jpg", base[:-20], 0, 24, note="scan tronque")
save("moitie.jpg", base[:len(base) // 2], 0, 24, note="fichier tronque moitie scan")
i = base.find(b"\xff\xc0")
assert i > 0
for name, marker, note in [("arithmetique_sof9.jpg", 0xC9, "SOF9 arithmetique"),
                           ("lossless_sof3.jpg", 0xC3, "SOF3 lossless"),
                           ("hierarchique_sof5.jpg", 0xC5, "SOF5 hierarchique")]:
    b = bytearray(base); b[i + 1] = marker
    save(name, bytes(b), 0, 20, note=note)
b = bytearray(base); b[i + 4] = 12
save("precision12.jpg", bytes(b), 0, 20, note="precision 12 bits")
b = bytearray(base); b[i + 4] = 16
save("precision16.jpg", bytes(b), 0, 20, note="precision 16 bits")
# segment APP0 longueur declaree hors fichier
j = base.find(b"\xff\xe0")
b = bytearray(base); b[j + 2] = 0xFF; b[j + 3] = 0xFF
save("segment_tronque.jpg", bytes(b), 0, 19, src="0x0",
     note="segment declare hors fichier")
save("pas_jpeg.jpg", b"GIF89a" + b"\x00" * 100, 0, 18, src="0x0",
     note="signature non JPEG (dispatch navigateur : raison 2/voie GIF)")
json.dump(cases, open(os.path.join(OUT, "manifest.json"), "w"), indent=1)
print(len(cases), "cas")
