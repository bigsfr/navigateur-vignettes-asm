#!/usr/bin/env python3
"""Genere la table de glyphes texte embarquee dans svg.inc.

Source : Noto Sans Regular/Bold (Google, SIL Open Font License 1.1 ;
Copyright 2022 The Noto Project Authors). Contours TrueType aplatis
(quadratiques subdivisees, tolerance 5/1000 em), quantifies sur une
grille 256/em, deltas int8 (segments longs coupes). Aucune librairie
a l'execution : table lecture seule interpretee par l'assembleur.
Usage : python3 gen_font_table.py > /tmp/font_table.inc  (puis coller
dans svg.inc entre les marqueurs FONT TABLE). Polices cherchees dans
/usr/share/fonts/truetype/noto/.
"""
import math
import os
import sys

from fontTools.pens.recordingPen import DecomposingRecordingPen
from fontTools.ttLib import TTFont

EXTRAS = [0x152, 0x153, 0x178, 0x2013, 0x2014, 0x2018, 0x2019, 0x201A,
          0x201C, 0x201D, 0x2022, 0x2026, 0x20AC,
          ]
CODEPOINTS = list(range(32, 127)) + list(range(160, 256)) + EXTRAS
TOL = 5.0  # unites de police (em=1000)


def flatten_segments(segments):
    contours = []
    poly = None
    cur = None
    for op, args in segments:
        if op == 'moveTo':
            if poly:
                contours.append(poly)
            cur = args[0]
            poly = [cur]
        elif op == 'lineTo':
            cur = args[0]
            poly.append(cur)
        elif op == 'qCurveTo':
            pts = list(args)
            if pts[-1] is None:
                pts[-1] = poly[0]
            # chaine quadratique : off,off,...,on (on implicites entre off)
            chain = []
            for i, q in enumerate(pts[:-1]):
                chain.append(q)
                nxt = pts[i + 1]
                if i + 1 < len(pts) - 1:
                    chain.append(((q[0] + nxt[0]) / 2, (q[1] + nxt[1]) / 2))
            chain.append(pts[-1])
            for j in range(0, len(chain) - 1, 2):
                ctrl, end = chain[j], chain[j + 1]
                p0 = cur
                d = abs((end[0] - p0[0]) * (ctrl[1] - p0[1])
                        - (end[1] - p0[1]) * (ctrl[0] - p0[0])) / max(
                            1.0, math.hypot(end[0] - p0[0], end[1] - p0[1]))
                seg = max(1, min(16, int(math.ceil(
                    math.sqrt(d / (2 * TOL)))))) if d > TOL else 1
                for k in range(1, seg + 1):
                    tt = k / seg
                    mt = 1 - tt
                    poly.append((mt * mt * p0[0] + 2 * mt * tt * ctrl[0]
                                 + tt * tt * end[0],
                                 mt * mt * p0[1] + 2 * mt * tt * ctrl[1]
                                 + tt * tt * end[1]))
                cur = end
        elif op == 'closePath':
            if poly:
                if len(poly) > 1 and poly[-1] == poly[0]:
                    poly.pop()
                contours.append(poly)
            poly = None
    if poly:
        contours.append(poly)
    return contours


def quantize(poly):
    out = []
    for x, y in poly:
        q = (round(x * 256 / 1000), round(y * 256 / 1000))
        if not out or out[-1] != q:
            out.append(q)
    if len(out) > 1 and out[-1] == out[0]:
        out.pop()
    # couper les deltas > 127 (points colineaires intermediaires)
    res = []
    for i, q in enumerate(out):
        if res:
            px, py = res[-1]
            dx, dy = q[0] - px, q[1] - py
            steps = max(1, math.ceil(max(abs(dx), abs(dy)) / 127))
            for k in range(1, steps):
                res.append((px + round(dx * k / steps),
                            py + round(dy * k / steps)))
        res.append(q)
    # delta de fermeture aussi borne (dernier -> premier non encode,
    # mais le rasteriseur ferme le contour : aucun encodage requis)
    return res if len(res) >= 3 else []


def glyph_data(font, cp):
    cmap = font.getBestCmap()
    name = cmap.get(cp)
    if name is None:
        return 600, []
    adv = font['hmtx'][name][0]
    pen = DecomposingRecordingPen(font.getGlyphSet())
    font.getGlyphSet()[name].draw(pen)
    contours = []
    for c in flatten_segments(pen.value):
        q = quantize(c)
        if q:
            contours.append(q)
    return adv, contours


def emit(font, label, out):
    blobs = []
    for cp in CODEPOINTS:
        adv, contours = glyph_data(font, cp)
        blob = bytearray()
        blob += adv.to_bytes(2, 'little')
        blob.append(len(contours))
        for c in contours:
            assert len(c) <= 255
            blob.append(len(c))
            blob += c[0][0].to_bytes(2, 'little', signed=True)
            blob += c[0][1].to_bytes(2, 'little', signed=True)
            for (x0, y0), (x1, y1) in zip(c, c[1:]):
                assert -127 <= x1 - x0 <= 127 and -127 <= y1 - y0 <= 127
                blob.append((x1 - x0) & 0xFF)
                blob.append((y1 - y0) & 0xFF)
        blobs.append(bytes(blob))
    total = sum(len(b) for b in blobs)
    assert total < 65536, total
    out.append(f'; {label} : {len(blobs)} glyphes, {total} octets')
    out.append(f'svg_font_{label}_off:')
    off = 0
    offs = []
    for b in blobs:
        offs.append(off)
        off += len(b)
    for i in range(0, len(offs), 16):
        out.append('    dw ' + ','.join(str(v) for v in offs[i:i + 16]))
    out.append(f'svg_font_{label}_data:')
    data = b''.join(blobs)
    for i in range(0, len(data), 24):
        out.append('    db ' + ','.join(str(v) for v in data[i:i + 24]))
    return total


def main():
    base = '/usr/share/fonts/truetype/noto'
    out = ['; ---- FONT TABLE (genere par tests/svg/gen_font_table.py) ----',
           '; Noto Sans (c) The Noto Project Authors, SIL OFL 1.1.',
           '; Index glyphe : 0..94 ASCII 32..126, 95..190 Latin-1',
           '; 160..255, 191.. extras (voir SvgTextGlyphIndex).',
           '; Format : dw avance/1000em, db ncontours, par contour',
           '; db npts, dw x0,y0 (grille 256/em, y haut), deltas int8.']
    for label, fn in [('reg', 'NotoSans-Regular.ttf'),
                      ('bold', 'NotoSans-Bold.ttf')]:
        font = TTFont(os.path.join(base, fn))
        assert font['head'].unitsPerEm == 1000
        emit(font, label, out)
    out.append('; ---- FIN FONT TABLE ----')
    sys.stdout.write('\n'.join(out) + '\n')


if __name__ == '__main__':
    main()
