#!/usr/bin/env python3
"""Preuves DXF ASCII + binaire (dxf.inc, v41).

Reference Python independante : parseur DXF (paires ASCII et binaire)
+ rendu PIL 1 px, memes choix documentes que dxf.inc (fond blanc,
ACI 7 noir, bbox reelle des entites + marge 2,5 %, calques gele/
eteint/invisible/papier sautes, bulge = tan(angle/4)). Comparee au
harnais assembleur ELF reel (tests/harness_dxf.asm) : dimensions et
diag exacts, encre IoU + MAE (AA splat asm contre trait PIL 1 px,
donc approxe, pas pixel-exact), pixels de couleur temoins.
Synthetiques : toutes entites couvertes (LINE/CIRCLE/ARC enroule/
POINT/LWPOLYLINE+bulge ferme/POLYLINE+VERTEX+SEQEND/TEXT tourne/
MTEXT formate), couleurs ACI/BYLAYER/true color, DXF binaire
genere, texte seul, point/ligne degeneres, refus propres.
Harnais guard C genere en /tmp (pages PROT_NONE apres fichier/
pixels/work, meme objet asm -DGUARD_LIB) : retours 2/3, budget 33,
fuzz mutations/troncatures avec timeout, aucun crash accepte.
Corpus : AUTRET1.DXF de Jerome (ASCII ancien sans $ACADVER,
35 LINE + 5 ARC, EXTMAX hors dessin -> bbox reelle).

Usage : python3 tests/test_dxf_v41.py
"""
import hashlib
import math
import os
import random
import re
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FILES = os.environ.get("NAV_CORPUS", os.path.join(os.path.dirname(os.path.abspath(__file__)), "corpus-local"))
TMP = "/tmp/dxf-test"
FAILS = []

GUARD_C = r"""
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/mman.h>
#include <unistd.h>
typedef struct {
    uint32_t srcW, srcH, outW, outH;
    void *outPtr; void *workPtr; uint64_t workSize;
    uint32_t scaleDenom, fmt;
    uint64_t outCap; uint64_t workNeeded;
    uint32_t detail; uint32_t pad;
    int64_t budget; uint64_t deadline; uint64_t diag0; uint64_t diag1;
    uint8_t reserved[24];
} Info;
extern __attribute__((ms_abi)) int DecodeDxfNative(const uint8_t*, uint64_t, uint32_t, Info*);
static uint8_t *guard_alloc(size_t cap, size_t used) {
    long ps = sysconf(_SC_PAGESIZE);
    size_t total = ((cap + ps - 1) / ps) * ps;
    if (total == 0) total = ps;
    uint8_t *base = mmap(NULL, total + ps, PROT_NONE,
                         MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (base == MAP_FAILED) { perror("mmap"); exit(2); }
    if (mprotect(base, total, PROT_READ | PROT_WRITE)) {
        perror("mprotect"); exit(2);
    }
    return base + total - used;
}
int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage fichier [outCap] [workCap] [budget] [thumb]\n"); return 2; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror("fopen"); return 2; }
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    if (len < 0) len = 0;
    uint8_t *buf = guard_alloc(len > 0 ? len : 1, len > 0 ? len : 0);
    if (len > 0 && fread(buf, 1, len, f) != (size_t)len) return 2;
    fclose(f);
    size_t pixCap = argc > 2 ? strtoull(argv[2], NULL, 10) : (64u << 20);
    size_t workCap = argc > 3 ? strtoull(argv[3], NULL, 10) : (64u << 20);
    uint32_t thumb = argc > 5 ? (uint32_t)strtoul(argv[5], NULL, 10) : 256;
    uint8_t *pix = guard_alloc(pixCap ? pixCap : 1, pixCap);
    uint8_t *work = guard_alloc(workCap ? workCap : 1, workCap);
    Info info; memset(&info, 0, sizeof(info));
    info.outPtr = pix; info.outCap = pixCap;
    info.workPtr = work; info.workSize = workCap;
    if (argc > 4) info.budget = strtoll(argv[4], NULL, 10);
    int rc = DecodeDxfNative(buf, len, thumb, &info);
    printf("rc=%d src=%ux%u out=%ux%u detail=%u fmt=%c workNeeded=%llu budget=%lld diag=%llu/%llu\n",
           rc, info.srcW, info.srcH, info.outW, info.outH,
           info.detail, info.fmt ? (char)info.fmt : '-',
           (unsigned long long)info.workNeeded, (long long)info.budget,
           (unsigned long long)info.diag0, (unsigned long long)info.diag1);
    return (rc >= 0 && rc <= 3) ? 0 : 1;
}
"""


def check(name, cond, detail=""):
    print(("OK   " if cond else "ECHEC") + " " + name +
          (" " + detail if detail else ""))
    if not cond:
        FAILS.append(name)


def build():
    os.makedirs(TMP, exist_ok=True)
    subprocess.run(["nasm", "-f", "elf64", "-i", ROOT + "/",
                    "tests/harness_dxf.asm", "-o", TMP + "/h.o"],
                   cwd=ROOT, check=True)
    subprocess.run(["ld", TMP + "/h.o", "-o", TMP + "/harness"],
                   check=True)
    subprocess.run(["nasm", "-f", "elf64", "-DGUARD_LIB", "-i", ROOT + "/",
                    "tests/harness_dxf.asm", "-o", TMP + "/hlib.o"],
                   cwd=ROOT, check=True)
    with open(TMP + "/guard.c", "w") as f:
        f.write(GUARD_C)
    subprocess.run(["gcc", "-O2", TMP + "/guard.c", TMP + "/hlib.o",
                    "-o", TMP + "/guard"], check=True, capture_output=True)


def run_asm(data, name="x.dxf", thumb=256):
    path = os.path.join(TMP, name)
    with open(path, "wb") as f:
        f.write(data)
    out = path + ".out"
    p = subprocess.run([TMP + "/harness", "x", path, out, str(thumb)],
                       capture_output=True, timeout=20)
    if p.returncode != 0:
        return None
    d = open(out, "rb").read()
    hdr = struct.unpack("<12q", d[:96])
    return hdr, d[96:]


def run_guard(data, name="g.dxf", outcap=None, workcap=None, budget=None,
              thumb=None, timeout=5):
    path = os.path.join(TMP, name)
    with open(path, "wb") as f:
        f.write(data)
    args = [TMP + "/guard", path]
    if thumb is not None and budget is None:
        budget = 0
    if budget is not None and workcap is None:
        workcap = 64 << 20
    if workcap is not None and outcap is None:
        outcap = 64 << 20
    if outcap is not None:
        args.append(str(outcap))
    if workcap is not None:
        args.append(str(workcap))
    if budget is not None:
        args.append(str(budget))
    if thumb is not None:
        args.append(str(thumb))
    p = subprocess.run(args, capture_output=True, timeout=timeout)
    return p.returncode, p.stdout.decode(errors="replace").strip()


# ---------------------------------------------------------- construction DXF
def dxf_ascii(pairs):
    out = []
    for code, val in pairs:
        out.append(str(code))
        out.append(str(val))
    return ("\r\n".join(out) + "\r\n").encode()


def dxf_binary(pairs):
    out = bytearray(b"AutoCAD Binary DXF\r\n\x1a\x00")
    for code, val in pairs:
        if code < 255:
            out.append(code)
        else:
            out.append(255)
            out += struct.pack("<h", code)
        if code < 10 or code in (100, 102, 105) or 300 <= code < 310 \
                or 320 <= code < 370 or 390 <= code < 400 \
                or 410 <= code < 420 or 430 <= code < 440 \
                or 470 <= code < 480 or code == 999 \
                or 1000 <= code < 1010:
            out += str(val).encode() + b"\x00"
        elif 10 <= code < 60 or 110 <= code < 150 or 210 <= code < 240 \
                or 460 <= code < 470 or 1010 <= code < 1060:
            out += struct.pack("<d", float(val))
        elif 60 <= code < 80 or 170 <= code < 180 or 270 <= code < 280 \
                or 370 <= code < 390 or 400 <= code < 410 \
                or 1060 <= code < 1071:
            out += struct.pack("<h", int(val))
        elif 280 <= code < 300:
            out += struct.pack("<b", int(val))
        elif 160 <= code < 170:
            out += struct.pack("<q", int(val))
        else:
            out += struct.pack("<i", int(val))
    return bytes(out)


def wrap(entities, layers=(), header=()):
    pairs = [(0, "SECTION"), (2, "HEADER")]
    pairs += list(header)
    pairs += [(0, "ENDSEC"), (0, "SECTION"), (2, "TABLES"),
              (0, "TABLE"), (2, "LAYER"), (70, len(layers))]
    for name, color, flags in layers:
        pairs += [(0, "LAYER"), (2, name), (70, flags), (62, color),
                  (6, "CONTINUOUS")]
    pairs += [(0, "ENDTAB"), (0, "ENDSEC"),
              (0, "SECTION"), (2, "ENTITIES")]
    pairs += list(entities)
    pairs += [(0, "ENDSEC"), (0, "EOF")]
    return pairs


# ---------------------------------------------------------- reference Python
ACI19 = {1: (255, 0, 0), 2: (255, 255, 0), 3: (0, 255, 0), 4: (0, 255, 255),
         5: (0, 0, 255), 6: (255, 0, 255), 7: (0, 0, 0), 8: (128, 128, 128),
         9: (192, 192, 192)}
ACI_GRAY = {250: 51, 251: 80, 252: 105, 253: 130, 254: 191, 255: 255}
ACI_V = [255, 255, 165, 165, 127, 127, 76, 76, 38, 38]
ACI_S = [255, 128, 255, 128, 255, 128, 255, 128, 255, 128]


FONT35 = {
 'A':"010101111101101",'B':"110101110101110",'C':"011100100100011",
 'D':"110101101101110",'E':"111100110100111",'F':"111100110100100",
 'G':"011100101101011",'H':"101101111101101",'I':"111010010010111",
 'J':"001001001101010",'K':"101101110101101",'L':"100100100100111",
 'M':"101111101101101",'N':"101111111111101",'O':"010101101101010",
 'P':"110101110100100",'Q':"010101101110011",'R':"110101110101101",
 'S':"011100010001110",'T':"111010010010010",'U':"101101101101111",
 'V':"101101101101010",'W':"101101101111101",'X':"101101010101101",
 'Y':"101101010010010",'Z':"111001010100111",'0':"111101101101111",
 '1':"010110010010111",'2':"110001010100111",'3':"110001010001110",
 '4':"101101111001001",'5':"111100110001110",'6':"011100110101010",
 '7':"111001010010010",'8':"010101010101010",'9':"010101011001110",
 ' ':"0"*15,'.':"000000000000010",',':"000000000010100",
 '-':"000000111000000",'_':"000000000000111",'/':"001001010100100",
 '\\':"100100010001001",'(':"001010010010001",')':"100010010010100",
 '+':"000010111010000",'=':"000111000111000",'*':"101010101000000",
 ':':"000010000010000",';':"000010000010100","'":"010010000000000",
 '!':"010010010000010",'?':"110001010000010",'#':"101111101111101",
 '%':"101001010100101",'&':"010101010101011",'<':"001010100010001",
 '>':"100010001010100"}


def aci_rgb(aci):
    if aci in ACI19:
        return ACI19[aci]
    if aci in ACI_GRAY:
        g = ACI_GRAY[aci]
        return (g, g, g)
    if 10 <= aci <= 249:
        hue, shade = divmod(aci - 10, 10)
        h = hue * 15.0
        v = float(ACI_V[shade])
        s = ACI_S[shade] / 255.0
        sector = int(h // 60)
        f = (h - 60 * sector) / 60.0
        p = v * (1 - s)
        q = v * (1 - s * f)
        t = v * (1 - s * (1 - f))
        rgb = [(v, t, p), (q, v, p), (p, v, t),
               (p, q, v), (t, p, v), (v, p, q)][sector]
        return tuple(int(round(c)) for c in rgb)
    return (0, 0, 0)


def parse_pairs(data):
    if data.startswith(b"AutoCAD Binary DXF\r\n\x1a\x00"):
        pos = 22
        pairs = []
        while pos < len(data):
            code = data[pos]
            pos += 1
            if code == 255:
                code = struct.unpack_from("<h", data, pos)[0]
                pos += 2
            if code < 10 or code in (100, 102, 105) or 300 <= code < 310 \
                    or 320 <= code < 370 or 390 <= code < 400 \
                    or 410 <= code < 420 or 430 <= code < 440 \
                    or 470 <= code < 480 or code == 999 \
                    or 1000 <= code < 1010:
                end = data.index(b"\x00", pos)
                val = data[pos:end].decode("utf-8", "replace")
                pos = end + 1
            elif 10 <= code < 60 or 110 <= code < 150 \
                    or 210 <= code < 240 or 460 <= code < 470 \
                    or 1010 <= code < 1060:
                val = struct.unpack_from("<d", data, pos)[0]
                pos += 8
            elif 60 <= code < 80 or 170 <= code < 180 \
                    or 270 <= code < 280 or 370 <= code < 390 \
                    or 400 <= code < 410 or 1060 <= code < 1071:
                val = struct.unpack_from("<h", data, pos)[0]
                pos += 2
            elif 280 <= code < 300:
                val = struct.unpack_from("<b", data, pos)[0]
                pos += 1
            elif 160 <= code < 170:
                val = struct.unpack_from("<q", data, pos)[0]
                pos += 8
            elif 310 <= code < 320:
                n = data[pos]
                val = data[pos + 1:pos + 1 + n]
                pos += 1 + n
            else:
                val = struct.unpack_from("<i", data, pos)[0]
                pos += 4
            pairs.append((code, val))
        return pairs
    text = data.decode("utf-8", "replace").lstrip("\ufeff")
    lines = text.splitlines()
    pairs = []
    for i in range(0, len(lines) - 1, 2):
        try:
            code = int(lines[i].strip())
        except ValueError:
            break
        pairs.append((code, lines[i + 1]))
    return pairs


def num(v, default=0.0):
    try:
        return float(v)
    except (TypeError, ValueError):
        return default


def text_effective(s):
    s = re.sub(r"\\[A-Za-z][^;\\]*;", "", s)
    s = s.replace("\\P", "\n").replace("\\~", " ")
    s = re.sub(r"%%.", "X", s)
    s = s.replace("{", "").replace("}", "")
    s = re.sub(r"\\(.)", r"\1", s)
    return s


class Ref:
    """Parse + bbox + rendu PIL, memes choix que dxf.inc."""

    def __init__(self, data, thumb=256):
        self.thumb = 256 if thumb <= 0 else min(1024, max(8, thumb))
        self.layers = {}
        self.entities = []        # dicts dessinables ou ignores
        self._parse(parse_pairs(data))
        self._bbox()

    def _parse(self, pairs):
        section = None
        expect = False
        cur = None
        poly = None

        def flush():
            nonlocal cur, poly
            if cur is None:
                return
            if cur["type"] == "LAYER":
                if section == "TABLES" and cur.get("name"):
                    self.layers[cur["name"].strip().upper()] = (
                        int(num(cur.get("lcolor", 7))), int(num(cur.get("lflags", 0))))
            elif cur["type"] == "POLYLINE":
                poly = cur
                poly["points"] = []
                self.entities.append(poly)
            elif cur["type"] == "VERTEX":
                if poly is not None and not (int(num(cur.get("vflags", 0))) & 128):
                    if "vx" in cur and "vy" in cur:
                        poly["points"].append(
                            (cur["vx"], cur["vy"], num(cur.get("vbulge", 0))))
            elif cur["type"] == "SEQEND":
                poly = None
            else:
                if section == "ENTITIES":
                    if poly is not None:
                        poly = None
                    self.entities.append(cur)
            cur = None

        for code, val in pairs:
            if code == 999:
                continue
            if code == 0:
                flush()
                name = str(val).strip().upper()
                if name == "SECTION":
                    expect = True
                    cur = None
                elif name == "ENDSEC":
                    section = None
                    poly = None
                    cur = None
                elif name == "EOF":
                    break
                else:
                    cur = {"type": name, "color": 256, "true": -1,
                           "vis": 0, "paper": 0, "layer": "",
                           "flags": 0, "chunks": [], "points": [],
                           "pend": None}
                continue
            if expect:
                if code == 2:
                    section = str(val).strip().upper()
                    expect = False
                continue
            if cur is None or section == "HEADER":
                continue
            t = cur["type"]
            if t == "LAYER":
                if code == 2:
                    cur["name"] = str(val)
                elif code == 62:
                    cur["lcolor"] = val
                elif code == 70:
                    cur["lflags"] = val
                continue
            if code == 8:
                cur["layer"] = str(val).strip()
            elif code == 62:
                cur["color"] = int(num(val, 256))
            elif code == 420:
                cur["true"] = int(num(val, -1))
            elif code == 60:
                cur["vis"] = int(num(val))
            elif code == 67:
                cur["paper"] = int(num(val))
            elif t == "VERTEX":
                if code == 10:
                    cur["vx"] = num(val)
                elif code == 20:
                    cur["vy"] = num(val)
                elif code == 42:
                    cur["vbulge"] = num(val)
                elif code == 70:
                    cur["vflags"] = val
            elif t == "LWPOLYLINE":
                if code == 70:
                    cur["flags"] = int(num(val))
                elif code == 10:
                    if cur["pend"] is not None:
                        cur["points"].append(cur["pend"])
                    cur["pend"] = [num(val), None, 0.0]
                elif code == 20:
                    if cur["pend"] is not None:
                        cur["pend"][1] = num(val)
                elif code == 42:
                    if cur["pend"] is not None:
                        cur["pend"][2] = num(val)
            elif t == "POLYLINE":
                if code == 70:
                    cur["flags"] = int(num(val))
            else:
                if code == 10:
                    cur["x1"] = num(val)
                elif code == 20:
                    cur["y1"] = num(val)
                elif code == 11:
                    cur["x2"] = num(val)
                elif code == 21:
                    cur["y2"] = num(val)
                elif code == 40:
                    if t in ("TEXT", "MTEXT"):
                        cur["h"] = num(val)
                    else:
                        cur["r"] = num(val)
                elif code == 41:
                    if t == "TEXT":
                        cur["wf"] = num(val)
                    elif t == "MTEXT":
                        cur["twidth"] = num(val)
                elif code == 50:
                    if t == "ARC":
                        cur["a1"] = num(val)
                    elif t in ("TEXT", "MTEXT"):
                        cur["rot"] = num(val)
                elif code == 51:
                    cur["a2"] = num(val)
                elif code == 70:
                    cur["flags"] = int(num(val))
                elif code == 71 and t == "MTEXT":
                    cur["halign"] = int(num(val))
                elif code == 72:
                    cur["halign"] = int(num(val))
                elif code == 73:
                    cur["valign"] = int(num(val))
                elif code in (1, 3) and t in ("TEXT", "MTEXT"):
                    cur["chunks"].append(str(val))
        flush()
        for e in self.entities:
            if e["type"] == "LWPOLYLINE" and e.get("pend") is not None \
                    and e["pend"][1] is not None:
                e["points"].append(e["pend"])
                e["pend"] = None
            e["points"] = [tuple(p) for p in e.get("points", [])
                           if p[1] is not None]

    def resolve(self, e):
        """-> (rgb, skip)"""
        if e.get("vis") == 1 or e.get("paper") == 1:
            return (0, 0, 0), True
        laycolor = 7
        lay = self.layers.get(e.get("layer", "").upper())
        if lay is not None:
            if lay[1] & 1 or lay[0] < 0:
                return (0, 0, 0), True
            laycolor = lay[0]
        if e.get("true", -1) >= 0:
            tc = e["true"] & 0xFFFFFF
            return ((tc >> 16) & 255, (tc >> 8) & 255, tc & 255), False
        aci = e.get("color", 256)
        if aci == 256:
            aci = laycolor
        if aci == 0:
            aci = 7
        aci = abs(aci)
        if aci > 255:
            aci = 7
        return aci_rgb(aci), False

    @staticmethod
    def arc_points(cx, cy, r, start_deg, sweep_deg, n=None):
        if n is None:
            n = max(4, min(256, int(abs(sweep_deg) / 3) + 1))
        return [(cx + r * math.cos(math.radians(start_deg + sweep_deg * i / n)),
                 cy + r * math.sin(math.radians(start_deg + sweep_deg * i / n)))
                for i in range(n + 1)]

    @staticmethod
    def bulge_points(p1, p2, bulge):
        if abs(bulge) < 0.001:
            return [p1, p2]
        x1, y1 = p1
        x2, y2 = p2
        dx, dy = x2 - x1, y2 - y1
        length = math.hypot(dx, dy)
        if length < 1e-12:
            return [p1, p2]
        sweep = 4 * math.atan(bulge)
        offset = (length / 2) * (1 - bulge * bulge) / (2 * bulge)
        cx = (x1 + x2) / 2 - dy / length * offset
        cy = (y1 + y2) / 2 + dx / length * offset
        r = math.hypot(length / 2, offset)
        start = math.degrees(math.atan2(y1 - cy, x1 - cx))
        return Ref.arc_points(cx, cy, r, start, math.degrees(sweep))

    def entity_points(self, e):
        """Points de bbox/dessin (polylignes de segments)."""
        t = e["type"]
        if t == "LINE" and all(k in e for k in ("x1", "y1", "x2", "y2")):
            return [[(e["x1"], e["y1"]), (e["x2"], e["y2"])]]
        if t == "POINT" and "x1" in e and "y1" in e:
            return [[(e["x1"], e["y1"])]]
        if t == "CIRCLE" and "r" in e and e["r"] > 0:
            return [self.arc_points(e["x1"], e["y1"], e["r"], 0, 360)]
        if t == "ARC" and "r" in e and e["r"] > 0 \
                and "a1" in e and "a2" in e:
            sweep = (e["a2"] - e["a1"]) % 360
            if sweep == 0:
                sweep = 360
            return [self.arc_points(e["x1"], e["y1"], e["r"],
                                    e["a1"], sweep)]
        if t in ("LWPOLYLINE", "POLYLINE") and e["points"]:
            pts = e["points"]
            segs = []
            for i in range(len(pts) - 1):
                segs.append(self.bulge_points(
                    pts[i][:2], pts[i + 1][:2], pts[i][2]))
            if e.get("flags", 0) & 1 and len(pts) >= 2:
                segs.append(self.bulge_points(
                    pts[-1][:2], pts[0][:2], pts[-1][2]))
            if not segs:
                segs = [[pts[0][:2]]]
            return segs
        if t in ("TEXT", "MTEXT") and "x1" in e and e["chunks"]:
            return [self.text_corners(e)]
        return None

    def text_metrics(self, e):
        h = e.get("h", 0) or 1.0
        wf = e.get("wf", 1.0) or 1.0
        wf = min(10.0, max(0.1, wf))
        s = text_effective("".join(e["chunks"]))
        lines = s.split("\n")
        maxline = max((len(x) for x in lines), default=0)
        w = maxline * 0.72 * h * wf
        if e["type"] == "MTEXT":
            attach = min(9, max(1, e.get("halign", 1)))
            col, row = (attach - 1) % 3, (attach - 1) // 3
            wa = e.get("twidth", 0) or w
            offx = (0, -wa / 2, -wa)[col]
            offy = (-h, -h / 2, 0)[row]
        else:
            halign = e.get("halign", 0)
            offx = -w / 2 if halign in (1, 4) else (-w if halign == 2 else 0)
            valign = e.get("valign", 0)
            offy = -h / 2 if valign == 2 else (-h if valign == 3 else 0)
        if "rot" in e:
            ang = math.radians(e["rot"])
        elif e["type"] == "MTEXT" and "x2" in e and "y2" in e:
            ang = math.atan2(e["y2"], e["x2"])
        else:
            ang = 0.0
        return h, wf, s, len(lines), w, offx, offy, ang

    def text_corners(self, e):
        h, wf, s, nlines, w, offx, offy, ang = self.text_metrics(e)
        u0, u1 = offx, offx + w
        v1 = offy + h
        v0 = offy - (nlines - 1) * h * 1.2
        ca, sa = math.cos(ang), math.sin(ang)
        return [(e["x1"] + u * ca - v * sa, e["y1"] + u * sa + v * ca)
                for u, v in ((u0, v0), (u1, v0), (u1, v1), (u0, v1))]

    def _bbox(self):
        self.drawn = 0
        self.ignored = 0
        xs, ys = [], []
        for e in self.entities:
            _, skip = self.resolve(e)
            segs = None if skip else self.entity_points(e)
            if segs is None:
                self.ignored += 1
                e["segs"] = None
                continue
            e["segs"] = segs
            self.drawn += 1
            for seg in segs:
                for x, y in seg:
                    if abs(x) <= 1e12 and abs(y) <= 1e12:
                        xs.append(x)
                        ys.append(y)
        if not xs:
            self.outw = self.outh = 0
            return
        minx, maxx, miny, maxy = min(xs), max(xs), min(ys), max(ys)
        bw, bh = maxx - minx, maxy - miny
        span = max(bw, bh)
        if span <= 0:
            span = 1.0
            minx -= 0.5
            maxx += 0.5
            miny -= 0.5
            maxy += 0.5
            bw = bh = 1.0
        margin = span * 0.025
        self.minx, self.maxy = minx - margin, maxy + margin
        bw += 2 * margin
        bh += 2 * margin
        self.bw, self.bh = bw, bh
        if bw >= bh:
            self.outw = self.thumb
            self.outh = max(1, min(self.thumb, round(self.thumb * bh / bw)))
        else:
            self.outh = self.thumb
            self.outw = max(1, min(self.thumb, round(self.thumb * bw / bh)))
        self.scale = min((self.outw - 1) / bw, (self.outh - 1) / bh)
        self.ox = ((self.outw - 1) - bw * self.scale) / 2
        self.oy = ((self.outh - 1) - bh * self.scale) / 2

    def map(self, x, y):
        return (self.ox + (x - self.minx) * self.scale,
                self.oy + (self.maxy - y) * self.scale)

    def render(self):
        # Supersampling 4x puis reduction BOX : reference anti-aliasee
        # comparable au trace Wu asm (PIL 1 px aliasse penaliserait l'AA).
        from PIL import Image, ImageDraw
        ss = 4
        im = Image.new("RGB", (self.outw * ss, self.outh * ss),
                       (255, 255, 255))
        dr = ImageDraw.Draw(im)
        for e in self.entities:
            if not e.get("segs"):
                continue
            rgb, _ = self.resolve(e)
            if e["type"] in ("TEXT", "MTEXT"):
                # Meme police 3x5 documentee que dxf.inc, polygones PIL
                # par pixel de glyphe (rotation comprise).
                h, wf, s, nlines, w, offx, offy, ang = self.text_metrics(e)
                ca, sa = math.cos(ang), math.sin(ang)
                charw = 0.72 * h * wf
                pixw = 0.6 * h * wf / 3
                pixh = h / 5
                for li, line in enumerate(s.split("\n")):
                    for ci, ch in enumerate(line):
                        pat = FONT35.get(ch.upper(), "111101101101111")
                        for row in range(5):
                            for col in range(3):
                                if pat[row * 3 + col] != "1":
                                    continue
                                u = offx + ci * charw + col * pixw
                                v = offy - li * h * 1.2 + (4 - row) * pixh
                                corners = []
                                for du, dv in ((0, 0), (pixw, 0),
                                               (pixw, pixh), (0, pixh)):
                                    uu, vv = u + du, v + dv
                                    corners.append(self.map(
                                        e["x1"] + uu * ca - vv * sa,
                                        e["y1"] + uu * sa + vv * ca))
                                dr.polygon([((x + 0.5) * ss, (y + 0.5) * ss)
                                            for x, y in corners], fill=rgb)
                continue
            for seg in e["segs"]:
                # centres de pixels asm entiers -> coordonnees PIL (+0.5)
                pts = [((x + 0.5) * ss, (y + 0.5) * ss)
                       for x, y in (self.map(x, y) for x, y in seg)]
                if len(pts) == 1:
                    x, y = pts[0]
                    dr.ellipse([x - 2 * ss, y - 2 * ss,
                                x + 2 * ss, y + 2 * ss], fill=rgb)
                else:
                    dr.line(pts, fill=rgb, width=ss)
        return im.resize((self.outw, self.outh), Image.BOX)


def asm_image(hdr, pixels):
    from PIL import Image
    ow, oh = hdr[3], hdr[4]
    im = Image.frombytes("RGBA", (ow, oh), pixels[:ow * oh * 4])
    b, g, r, a = im.split()
    return Image.merge("RGB", (r, g, b))


def metrics(im1, im2):
    a = im1.tobytes()
    b = im2.tobytes()
    mae = sum(abs(x - y) for x, y in zip(a, b)) / len(a)
    ink1 = ink2 = inter = 0
    for i in range(0, len(a), 3):
        d1 = 255 - min(a[i:i + 3])
        d2 = 255 - min(b[i:i + 3])
        if d1 > 55:
            ink1 += 1
        if d2 > 55:
            ink2 += 1
        if d1 > 55 and d2 > 55:
            inter += 1
    union = ink1 + ink2 - inter
    iou = inter / union if union else 1.0
    return iou, mae, ink1, ink2


def compare(name, data, thumb=256, iou_min=0.45, mae_max=14.0):
    res = run_asm(data, name + ".dxf", thumb)
    check(name + " harnais", res is not None)
    if res is None:
        return None
    hdr, pixels = res
    ref = Ref(data, thumb)
    check(name + " rc=1", hdr[0] == 1, f"rc={hdr[0]} detail={hdr[5]}")
    check(name + " dims ref", (hdr[3], hdr[4]) == (ref.outw, ref.outh),
          f"asm={hdr[3]}x{hdr[4]} ref={ref.outw}x{ref.outh}")
    check(name + " src=out fmt X", hdr[1] == hdr[3] and hdr[2] == hdr[4]
          and hdr[6] == ord('X'), f"src={hdr[1]}x{hdr[2]} fmt={hdr[6]}")
    check(name + " diag ref", (hdr[10], hdr[11]) == (ref.drawn, ref.ignored),
          f"asm={hdr[10]}/{hdr[11]} ref={ref.drawn}/{ref.ignored}")
    if hdr[0] != 1:
        return None
    im_asm = asm_image(hdr, pixels)
    im_ref = ref.render()
    iou, mae, ink1, ink2 = metrics(im_asm, im_ref)
    check(name + " encre IoU", iou >= iou_min,
          f"IoU={iou:.3f} encre asm/ref={ink1}/{ink2}")
    check(name + " MAE", mae <= mae_max, f"MAE={mae:.2f}")
    im_asm.save(os.path.join(TMP, name + "-asm.png"))
    im_ref.save(os.path.join(TMP, name + "-ref.png"))
    print(f"     {name}: {hdr[3]}x{hdr[4]} detail={hdr[5]} "
          f"diag={hdr[10]}/{hdr[11]} IoU={iou:.3f} MAE={mae:.2f} "
          f"sha={hashlib.sha256(pixels[:hdr[3]*hdr[4]*4]).hexdigest()[:12]}")
    return hdr, im_asm, ref


def synthetic_all():
    layers = [("BYL", 5, 0), ("OFF", -2, 0), ("FROZEN", 3, 1)]
    e = []
    e += [(0, "LINE"), (8, "0"), (62, 1), (10, 0), (20, 0),
          (11, 100), (21, 0)]
    e += [(0, "LINE"), (8, "BYL"), (62, 256), (10, 0), (20, 10),
          (11, 100), (21, 10)]
    e += [(0, "LINE"), (8, "0"), (420, 0x00C800), (10, 0), (20, 20),
          (11, 60), (21, 20)]
    e += [(0, "CIRCLE"), (8, "0"), (62, 3), (10, 25), (20, 45), (40, 15)]
    e += [(0, "ARC"), (8, "0"), (62, 6), (10, 70), (20, 45), (40, 15),
          (50, 350), (51, 80)]
    e += [(0, "POINT"), (8, "0"), (62, 1), (10, 92), (20, 65)]
    e += [(0, "LWPOLYLINE"), (8, "0"), (62, 4), (90, 4), (70, 1),
          (10, 5), (20, 55), (10, 35), (20, 55), (42, 0.5),
          (10, 35), (20, 68), (10, 5), (20, 68)]
    e += [(0, "POLYLINE"), (8, "0"), (62, 2), (66, 1), (70, 1),
          (10, 0), (20, 0)]
    for x, y, b in [(50, 58, -0.3), (80, 58, 0), (80, 68, 0), (50, 68, 0)]:
        e += [(0, "VERTEX"), (8, "0"), (10, x), (20, y), (42, b)]
    e += [(0, "SEQEND"), (8, "0")]
    e += [(0, "TEXT"), (8, "0"), (62, 7), (10, 5), (20, 30), (40, 6),
          (1, "HELLO 123")]
    e += [(0, "TEXT"), (8, "0"), (62, 1), (10, 55), (20, 28), (40, 5),
          (50, 30), (1, "ROT")]
    e += [(0, "MTEXT"), (8, "0"), (62, 5), (10, 40), (20, 76), (40, 5),
          (41, 40), (71, 1), (3, "{\\fArial;MTEXT\\P"), (1, "LINE2}")]
    e += [(0, "LINE"), (8, "0"), (62, 1), (60, 1), (10, 0), (20, 75),
          (11, 100), (21, 75)]
    e += [(0, "LINE"), (8, "0"), (62, 1), (67, 1), (10, 0), (20, 74),
          (11, 100), (21, 74)]
    e += [(0, "LINE"), (8, "OFF"), (62, 1), (10, 0), (20, 73),
          (11, 100), (21, 73)]
    e += [(0, "LINE"), (8, "FROZEN"), (62, 1), (10, 0), (20, 72),
          (11, 100), (21, 72)]
    e += [(0, "INSERT"), (8, "0"), (2, "BLOC"), (10, 10), (20, 10)]
    e += [(0, "DIMENSION"), (8, "0"), (10, 10), (20, 10)]
    return dxf_ascii(wrap(e, layers))


def synthetic_binary():
    e = []
    e += [(0, "LINE"), (8, "0"), (62, 1), (10, 0), (20, 0),
          (11, 80), (21, 40)]
    e += [(0, "CIRCLE"), (8, "0"), (62, 5), (10, 40), (20, 20), (40, 18)]
    e += [(0, "ARC"), (8, "0"), (62, 3), (10, 40), (20, 20), (40, 25),
          (50, 200), (51, 340)]
    e += [(0, "LWPOLYLINE"), (8, "0"), (62, 6), (70, 0),
          (10, 5), (20, 45), (42, 1), (10, 75), (20, 45)]
    e += [(0, "TEXT"), (8, "0"), (62, 7), (10, 10), (20, 5), (40, 6),
          (1, "BINAIRE")]
    return dxf_binary(wrap(e))


def main():
    build()
    corpus_path = os.path.join(FILES, "AUTRET1.DXF")
    corpus = open(corpus_path, "rb").read()
    print(f"corpus {corpus_path} {len(corpus)} o")
    check("corpus ASCII", corpus.startswith(b"0\r\nSECTION"))
    pairs = parse_pairs(corpus)
    from collections import Counter
    sec = None
    counts = Counter()
    expect = False
    for code, val in pairs:
        if code == 0 and str(val).strip() == "SECTION":
            expect = True
        elif expect and code == 2:
            sec = str(val).strip()
            expect = False
        elif code == 0:
            counts[(sec, str(val).strip())] += 1
    print("     sections/entites corpus:", dict(counts))
    check("corpus 35 LINE + 5 ARC",
          counts[("ENTITIES", "LINE")] == 35
          and counts[("ENTITIES", "ARC")] == 5)
    check("corpus sans $ACADVER", b"$ACADVER" not in corpus)

    out = compare("autret", corpus, 256, iou_min=0.55, mae_max=10.0)
    if out:
        hdr, im, ref = out
        check("autret detail ASCII ok", hdr[5] == 40 + (0x10 << 8),
              f"detail={hdr[5]}")
        check("autret fond blanc coin", im.getpixel((0, 0)) == (255, 255, 255))
    compare("autret64", corpus, 64, iou_min=0.45, mae_max=14.0)
    compare("autret1024", corpus, 1024, iou_min=0.55, mae_max=10.0)

    out = compare("synthetique", synthetic_all(), 320,
                  iou_min=0.38, mae_max=18.0)
    if out:
        hdr, im, ref = out
        check("synthetique diag 11/6", (hdr[10], hdr[11]) == (11, 6),
              f"{hdr[10]}/{hdr[11]}")
        px = [im.getpixel((x, y)) for y in range(im.height)
              for x in range(im.width)]
        check("synthetique rouge ACI1 present",
              any(r > 200 and g < 80 and b < 80 for r, g, b in px))
        check("synthetique bleu BYLAYER present",
              any(b > 200 and r < 80 and g < 80 for r, g, b in px))
        check("synthetique vert true color present",
              any(g > 150 and r < 90 and b < 90 for r, g, b in px))

    out = compare("binaire", synthetic_binary(), 256,
                  iou_min=0.40, mae_max=16.0)
    if out:
        check("binaire detail format 2", out[0][5] == 40 + (0x20 << 8),
              f"detail={out[0][5]}")

    text_only = dxf_ascii(wrap([
        (0, "TEXT"), (8, "0"), (62, 7), (10, 0), (20, 0), (40, 10),
        (1, "ABC-123 xyz"),
        (0, "MTEXT"), (8, "0"), (62, 1), (10, 0), (20, 30), (40, 8),
        (71, 1), (1, "MTEXT\\PDEUX"),
    ]))
    compare("texte", text_only, 256, iou_min=0.25, mae_max=22.0)

    point_only = dxf_ascii(wrap([
        (0, "POINT"), (8, "0"), (62, 1), (10, 5), (20, 5)]))
    out = compare("point", point_only, 64, iou_min=0.10, mae_max=30.0)
    if out:
        check("point dims carrees", out[0][3] == out[0][4] == 64)

    vertical = dxf_ascii(wrap([
        (0, "LINE"), (8, "0"), (62, 7), (10, 3), (20, 0),
        (11, 3), (21, 50)]))
    compare("verticale", vertical, 128, iou_min=0.40, mae_max=16.0)

    # refus propres
    for name, data, reason in [
            ("vide", b"", 1),
            ("garbage", b"pas un dxf du tout\n" * 10, 1),
            ("sans-entites", dxf_ascii(wrap([])), 2),
            ("invisible-seul", dxf_ascii(wrap([
                (0, "LINE"), (60, 1), (10, 0), (20, 0),
                (11, 10), (21, 10)])), 2)]:
        res = run_asm(data, name + ".dxf", 128)
        check("refus " + name, res is not None and res[0][0] == 0
              and (res[0][5] & 255) == 40
              and ((res[0][5] >> 8) & 15) == reason,
              f"hdr={res[0][:6] if res else None}")

    # capacites + budget via guard
    rc, line = run_guard(corpus, "cap-out.dxf", outcap=100,
                         workcap=64 << 20, budget=0, thumb=256)
    check("guard outCap rc2 detail16", rc == 0 and "rc=2" in line
          and "detail=4112" in line, line)
    rc, line = run_guard(corpus, "cap-work.dxf", outcap=64 << 20,
                         workcap=100, budget=0, thumb=256)
    check("guard workCap rc3 detail17", rc == 0 and "rc=3" in line
          and "detail=4113" in line and "workNeeded=1605632" in line, line)
    rc, line = run_guard(corpus, "budget.dxf", outcap=64 << 20,
                         workcap=64 << 20, budget=1000, thumb=256)
    check("guard budget rc0 detail33", rc == 0 and "rc=0" in line
          and "detail=4129" in line, line)
    rc, line = run_guard(corpus, "guard-ok.dxf", thumb=256)
    check("guard corpus ok", rc == 0 and "rc=1" in line
          and "diag=40/0" in line, line)

    # fuzz guard : mutations + troncatures, timeout, aucun crash
    rng = random.Random(20261224)
    seeds = [corpus, synthetic_all(), synthetic_binary(), text_only]
    cases = []
    for data in seeds:
        for cut in range(0, len(data), 257):
            cases.append(data[:cut])
        cases.append(data[:len(data) - 1])
        for _ in range(90):
            b = bytearray(data)
            for _ in range(rng.randint(1, 12)):
                if b:
                    b[rng.randrange(len(b))] = rng.randrange(256)
            cases.append(bytes(b))
        for _ in range(30):
            cut = rng.randrange(len(data) + 1)
            cases.append(data[:cut])
    bad = 0
    for i, data in enumerate(cases):
        try:
            rc, line = run_guard(data, "fuzz.dxf", thumb=160, timeout=5)
        except subprocess.TimeoutExpired:
            bad += 1
            print(f"     fuzz {i} TIMEOUT")
            continue
        if rc != 0:
            bad += 1
            print(f"     fuzz {i} rc processus={rc} {line}")
    check(f"fuzz guard {len(cases)} cas", bad == 0, f"mauvais={bad}")

    print()
    if FAILS:
        print("ECHECS:", FAILS)
        return 1
    print("TOUT OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
