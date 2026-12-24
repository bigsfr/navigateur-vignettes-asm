#!/usr/bin/env python3
"""Rasteriseur SVG de reference, independant de svg.inc.

Meme contrat que le decodeur assembleur pour le sous-ensemble couvert :
fit exact dans la boite, fond transparent, supersampling 4x4 (centres
(i+0.5)/4), accumulation premultipliee source-over, sortie RGBA alpha
droit. Differences volontaires d'implementation : parse via
xml.etree, stroke par union geometrique (rectangles de segments +
caps/jointures) evaluee par distance, courbes aplanies par subdivision
Python. Sert a comparer le decodeur avec une tolerance AA documentee.
"""
import math
import re
import xml.etree.ElementTree as ET

import numpy as np

NAMED = {
    "black": (0, 0, 0), "silver": (192, 192, 192), "gray": (128, 128, 128),
    "grey": (128, 128, 128), "white": (255, 255, 255), "maroon": (128, 0, 0),
    "red": (255, 0, 0), "purple": (128, 0, 128), "fuchsia": (255, 0, 255),
    "magenta": (255, 0, 255), "green": (0, 128, 0), "lime": (0, 255, 0),
    "olive": (128, 128, 0), "yellow": (255, 255, 0), "navy": (0, 0, 128),
    "blue": (0, 0, 255), "teal": (0, 128, 128), "aqua": (0, 255, 255),
    "cyan": (0, 255, 255), "orange": (255, 165, 0), "pink": (255, 192, 203),
    "brown": (165, 42, 42), "gold": (255, 215, 0), "beige": (245, 245, 220),
    "ivory": (255, 255, 240), "coral": (255, 127, 80),
    "salmon": (250, 128, 114), "khaki": (240, 230, 140),
    "lavender": (230, 230, 250), "violet": (238, 130, 238),
    "indigo": (75, 0, 130), "crimson": (220, 20, 60),
    "tomato": (255, 99, 71), "turquoise": (64, 224, 208),
    "skyblue": (135, 206, 235), "steelblue": (70, 130, 180),
    "seagreen": (46, 139, 87), "forestgreen": (34, 139, 34),
    "darkblue": (0, 0, 139), "darkgreen": (0, 100, 0),
    "darkred": (139, 0, 0), "darkgray": (169, 169, 169),
    "darkgrey": (169, 169, 169), "lightgray": (211, 211, 211),
    "lightgrey": (211, 211, 211), "lightblue": (173, 216, 230),
    "lightgreen": (144, 238, 144), "hotpink": (255, 105, 180),
    "deeppink": (255, 20, 147), "royalblue": (65, 105, 225),
    "midnightblue": (25, 25, 112), "slategray": (112, 128, 144),
    "slategrey": (112, 128, 144), "dimgray": (105, 105, 105),
    "dimgrey": (105, 105, 105), "whitesmoke": (245, 245, 245),
    "snow": (255, 250, 250), "rebeccapurple": (102, 51, 153),
    "limegreen": (50, 205, 50), "springgreen": (0, 255, 127),
    "goldenrod": (218, 165, 32), "chocolate": (210, 105, 30),
    "firebrick": (178, 34, 34), "orchid": (218, 112, 214),
    "plum": (221, 160, 221), "tan": (210, 180, 140), "darkgoldenrod": (184, 134, 11),
}
UNITS = {"px": 1.0, "pt": 96 / 72, "pc": 16.0, "mm": 96 / 25.4,
         "cm": 96 / 2.54, "in": 96.0, "em": 16.0, "rem": 16.0,
         "ex": 8.0, "q": 96 / 101.6}
NUM_RE = re.compile(r"[+-]?(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?")


def parse_length(s, pct_ref=0.0, default=None):
    if s is None:
        return default
    m = NUM_RE.match(s.strip())
    if not m:
        return default
    v = float(m.group(0))
    rest = s.strip()[m.end():].strip().lower()
    if rest == "%":
        return v / 100.0 * pct_ref
    if rest == "":
        return v
    if rest in UNITS:
        return v * UNITS[rest]
    return default


def parse_opacity(s):
    if s is None:
        return None
    s = s.strip()
    try:
        if s.endswith("%"):
            v = float(s[:-1]) / 100.0
        else:
            v = float(s)
    except ValueError:
        return None
    return max(0.0, min(1.0, v))


def parse_color(s):
    """-> None (none), 'current', 'inherit', (r,g,b,a) 0..1, ou 'invalid'"""
    if s is None:
        return "invalid"
    t = s.strip().lower()
    if t == "none":
        return None
    if t == "inherit":
        return "inherit"
    if t == "currentcolor":
        return "current"
    if t == "transparent":
        return (0.0, 0.0, 0.0, 0.0)
    if t.startswith("#"):
        h = t[1:]
        try:
            if len(h) in (3, 4):
                vals = [int(c, 16) * 17 for c in h]
            elif len(h) in (6, 8):
                vals = [int(h[i:i + 2], 16) for i in range(0, len(h), 2)]
            else:
                return "invalid"
        except ValueError:
            return "invalid"
        while len(vals) < 4:
            vals.append(255)
        return tuple(v / 255.0 for v in vals)
    m = re.match(r"(rgba?|hsla?)\((.*)\)$", t)
    if m:
        parts = [p for p in re.split(r"[\s,/]+", m.group(2).strip()) if p]
        if len(parts) < 3:
            return "invalid"
        try:
            nums = []
            for p in parts[:4]:
                if p.endswith("%"):
                    nums.append((float(p[:-1]), True))
                else:
                    nums.append((float(re.sub(r"(deg|rad|turn)$", "", p)), False))
        except ValueError:
            return "invalid"
        alpha = 1.0
        if len(nums) > 3:
            v, pct = nums[3]
            alpha = v / 100.0 if pct else v
            alpha = max(0.0, min(1.0, alpha))
        if m.group(1).startswith("rgb"):
            rgb = []
            for v, pct in nums[:3]:
                if pct:
                    v = v * 255.0 / 100.0
                rgb.append(max(0.0, min(1.0, v / 255.0)))
            return (*rgb, alpha)
        h = nums[0][0] % 360.0
        sat = nums[1][0] / 100.0 if nums[1][1] else nums[1][0]
        lig = nums[2][0] / 100.0 if nums[2][1] else nums[2][0]
        sat = max(0.0, min(1.0, sat))
        lig = max(0.0, min(1.0, lig))
        c = (1 - abs(2 * lig - 1)) * sat
        x = c * (1 - abs((h / 60.0) % 2 - 1))
        mm = lig - c / 2
        sector = int(h // 60) % 6
        trip = [(c, x, 0), (x, c, 0), (0, c, x),
                (0, x, c), (x, 0, c), (c, 0, x)][sector]
        return (trip[0] + mm, trip[1] + mm, trip[2] + mm, alpha)
    if t.startswith("url("):
        end = t.find(")")
        rest = t[end + 1:].strip() if end >= 0 else ""
        if rest:
            return parse_color(rest)
        return "invalid"
    if t in NAMED:
        r, g, b = NAMED[t]
        return (r / 255.0, g / 255.0, b / 255.0, 1.0)
    return "invalid"


def mat_mul(A, B):
    a, b, c, d, e, f = A
    g, h, i, j, k, l = B
    return (a * g + c * h, b * g + d * h, a * i + c * j,
            b * i + d * j, a * k + c * l + e, b * k + d * l + f)


def mat_apply(M, x, y):
    a, b, c, d, e, f = M
    return (a * x + c * y + e, b * x + d * y + f)


def parse_transform(s):
    M = (1, 0, 0, 1, 0, 0)
    if not s:
        return M
    for name, args in re.findall(r"([a-zA-Z]+)\s*\(([^)]*)\)", s):
        nums = [float(v) for v in NUM_RE.findall(args)]
        name = name.lower()
        if name == "translate":
            tx = nums[0]
            ty = nums[1] if len(nums) > 1 else 0.0
            T = (1, 0, 0, 1, tx, ty)
        elif name == "scale":
            sx = nums[0]
            sy = nums[1] if len(nums) > 1 else sx
            T = (sx, 0, 0, sy, 0, 0)
        elif name == "rotate":
            th = math.radians(nums[0])
            co, si = math.cos(th), math.sin(th)
            T = (co, si, -si, co, 0, 0)
            if len(nums) >= 3:
                cx, cy = nums[1], nums[2]
                T = mat_mul((1, 0, 0, 1, cx, cy),
                            mat_mul(T, (1, 0, 0, 1, -cx, -cy)))
        elif name == "skewx":
            T = (1, 0, math.tan(math.radians(nums[0])), 1, 0, 0)
        elif name == "skewy":
            T = (1, math.tan(math.radians(nums[0])), 0, 1, 0, 0)
        elif name == "matrix" and len(nums) >= 6:
            T = tuple(nums[:6])
        else:
            continue
        M = mat_mul(M, T)
    return M


class State:
    __slots__ = ("mat", "fill", "stroke", "fop", "sop", "op", "sw",
                 "color", "rule", "cap", "join", "miter", "vis",
                 "display", "paintord", "pctw", "pcth")

    def copy(self):
        s = State()
        for k in self.__slots__:
            setattr(s, k, getattr(self, k))
        return s


def default_state():
    s = State()
    s.mat = (1, 0, 0, 1, 0, 0)
    s.fill = (0.0, 0.0, 0.0, 1.0)
    s.stroke = None
    s.fop = s.sop = s.op = 1.0
    s.sw = 1.0
    s.color = (0.0, 0.0, 0.0, 1.0)
    s.rule = "nonzero"
    s.cap = "butt"
    s.join = "miter"
    s.miter = 4.0
    s.vis = True
    s.display = True
    s.paintord = 0
    s.pctw = s.pcth = 0.0
    return s


def local(tag):
    return tag.rsplit("}", 1)[-1].rsplit(":", 1)[-1]


def attrs(el):
    out = {}
    for k, v in el.attrib.items():
        out[local(k).lower()] = v
    return out


def apply_prop(st, name, value, parent_mat=None, style_transform_done=None):
    name = name.strip().lower()
    value = value.strip()
    if name in ("fill", "stroke", "color"):
        c = parse_color(value)
        if c in ("invalid", "inherit"):
            return
        if name == "color":
            if isinstance(c, tuple):
                st.color = c
            return
        if c is None:
            setattr(st, name, None)
        elif c == "current":
            setattr(st, name, st.color)
        else:
            setattr(st, name, c)
    elif name == "fill-opacity":
        v = parse_opacity(value)
        if v is not None:
            st.fop = v
    elif name == "stroke-opacity":
        v = parse_opacity(value)
        if v is not None:
            st.sop = v
    elif name == "opacity":
        v = parse_opacity(value)
        if v is not None:
            st.op *= v
    elif name == "stroke-width":
        diag = math.sqrt((st.pctw ** 2 + st.pcth ** 2) / 2)
        v = parse_length(value, diag)
        if v is not None and v >= 0:
            st.sw = v
    elif name == "stroke-linecap":
        if value.lower() in ("butt", "round", "square"):
            st.cap = value.lower()
    elif name == "stroke-linejoin":
        if value.lower() in ("miter", "round", "bevel"):
            st.join = value.lower()
    elif name == "stroke-miterlimit":
        try:
            v = float(value)
            if v >= 1:
                st.miter = v
        except ValueError:
            pass
    elif name == "fill-rule":
        st.rule = "evenodd" if value.lower() == "evenodd" else "nonzero"
    elif name == "display":
        st.display = value.lower() != "none"
    elif name == "visibility":
        st.vis = value.lower() not in ("hidden", "collapse")
    elif name == "paint-order":
        st.paintord = 1 if value.lower().startswith("stroke") else 0
    elif name == "transform":
        if parent_mat is not None and style_transform_done is not None \
                and not style_transform_done[0]:
            st.mat = parent_mat
            style_transform_done[0] = True
        st.mat = mat_mul(st.mat, parse_transform(value))


PRESENTATION = ["color", "fill", "stroke", "fill-opacity", "stroke-opacity",
                "opacity", "stroke-width", "stroke-linecap",
                "stroke-linejoin", "stroke-miterlimit", "fill-rule",
                "display", "visibility", "paint-order", "transform"]


def apply_attrs(st, at):
    parent_mat = st.mat
    for name in PRESENTATION:
        if name in at:
            apply_prop(st, name, at[name])
    if "style" in at:
        done = [False]
        for decl in at["style"].split(";"):
            if ":" not in decl:
                continue
            name, value = decl.split(":", 1)
            value = re.sub(r"!\s*important\s*$", "", value.strip(),
                           flags=re.I)
            apply_prop(st, name, value, parent_mat, done)


def flatten_cubic(p0, p1, p2, p3, scale, out, depth=0):
    def dist(p):
        dx, dy = p3[0] - p0[0], p3[1] - p0[1]
        ln = math.hypot(dx, dy)
        if ln < 1e-9:
            return math.hypot(p[0] - p0[0], p[1] - p0[1])
        return abs(dx * (p[1] - p0[1]) - dy * (p[0] - p0[0])) / ln
    if depth >= 12 or max(dist(p1), dist(p2)) * scale <= 0.35:
        out.append(p3)
        return
    def mid(a, b):
        return ((a[0] + b[0]) / 2, (a[1] + b[1]) / 2)
    m01, m12, m23 = mid(p0, p1), mid(p1, p2), mid(p2, p3)
    m012, m123 = mid(m01, m12), mid(m12, m23)
    m = mid(m012, m123)
    flatten_cubic(p0, m01, m012, m, scale, out, depth + 1)
    flatten_cubic(m, m123, m23, p3, scale, out, depth + 1)


def arc_points(p1, rx, ry, rot, large, sweep, p2, scale):
    if p1 == p2:
        return []
    rx, ry = abs(rx), abs(ry)
    if rx == 0 or ry == 0:
        return [p2]
    phi = math.radians(rot)
    co, si = math.cos(phi), math.sin(phi)
    dx, dy = (p1[0] - p2[0]) / 2, (p1[1] - p2[1]) / 2
    x1p = co * dx + si * dy
    y1p = -si * dx + co * dy
    lam = x1p ** 2 / rx ** 2 + y1p ** 2 / ry ** 2
    if lam > 1:
        rx *= math.sqrt(lam)
        ry *= math.sqrt(lam)
    num = rx ** 2 * ry ** 2 - rx ** 2 * y1p ** 2 - ry ** 2 * x1p ** 2
    den = rx ** 2 * y1p ** 2 + ry ** 2 * x1p ** 2
    coef = math.sqrt(max(0.0, num / den)) if den else 0.0
    if large == sweep:
        coef = -coef
    cxp = coef * rx * y1p / ry
    cyp = coef * (-ry * x1p / rx)
    cx = co * cxp - si * cyp + (p1[0] + p2[0]) / 2
    cy = si * cxp + co * cyp + (p1[1] + p2[1]) / 2
    th1 = math.atan2((y1p - cyp) / ry, (x1p - cxp) / rx)
    th2 = math.atan2((-y1p - cyp) / ry, (-x1p - cxp) / rx)
    dth = th2 - th1
    if sweep and dth < 0:
        dth += 2 * math.pi
    if not sweep and dth > 0:
        dth -= 2 * math.pi
    steps = max(2, min(512, math.ceil(
        abs(dth) * max(rx, ry) * scale / 4)))
    pts = []
    for i in range(1, steps + 1):
        if i == steps:
            pts.append(p2)
            break
        th = th1 + dth * i / steps
        ex, ey = rx * math.cos(th), ry * math.sin(th)
        pts.append((cx + co * ex - si * ey, cy + si * ex + co * ey))
    return pts


TOKEN_RE = re.compile(
    r"([MLHVCSQTAZmlhvcsqtaz])|([+-]?(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?)")


def parse_path(d, scale):
    """-> liste de (points, closed) en coordonnees utilisateur."""
    tokens = []
    pos = 0
    # tokenisation manuelle pour les flags d'arc colles
    i = 0
    raw = d
    subpaths = []
    cur = (0.0, 0.0)
    start = (0.0, 0.0)
    have_cur = False
    pts = None
    closed = False
    prev_cmd = None
    prev_ctrl = None

    def ensure():
        nonlocal pts, closed, cur, start, have_cur
        if pts is None:
            if not have_cur:
                cur = start = (0.0, 0.0)
                have_cur = True
            pts = [cur]
            closed = False

    def finish():
        nonlocal pts
        if pts is not None:
            subpaths.append((pts, closed))
            pts = None

    # curseur texte
    s = raw
    n = len(s)
    idx = [0]

    def skip():
        while idx[0] < n and s[idx[0]] in " \t\r\n,":
            idx[0] += 1

    def num():
        skip()
        m = NUM_RE.match(s, idx[0])
        if not m:
            raise ValueError("nombre path")
        idx[0] = m.end()
        return float(m.group(0))

    def flag():
        skip()
        if idx[0] < n and s[idx[0]] in "01":
            v = int(s[idx[0]])
            idx[0] += 1
            return v
        raise ValueError("flag arc")

    cmd = None
    rel = False
    while True:
        skip()
        if idx[0] >= n:
            break
        ch = s[idx[0]]
        if ch.isalpha():
            idx[0] += 1
            rel = ch.islower()
            cmd = ch.upper()
            if cmd == "Z":
                if pts is not None:
                    closed = True
                    finish()
                cur = start
                prev_cmd = "Z"
                cmd = None
                continue
            first = True
        elif cmd is None:
            raise ValueError("path sans commande")
        else:
            first = False
        # un groupe d'arguments
        base = cur
        def pt(x, y):
            return (x + base[0], y + base[1]) if rel and have_cur else (x, y)
        if cmd == "M":
            x, y = num(), num()
            p = pt(x, y)
            if first:
                finish()
                cur = start = p
                have_cur = True
                pts = [cur]
                closed = False
                prev_cmd = "M"
            else:
                ensure()
                cur = p
                pts.append(cur)
                prev_cmd = "L"
        elif cmd == "L":
            x, y = num(), num()
            ensure()
            cur = pt(x, y)
            pts.append(cur)
            prev_cmd = "L"
        elif cmd == "H":
            x = num()
            ensure()
            cur = (x + base[0] if rel else x, cur[1])
            pts.append(cur)
            prev_cmd = "L"
        elif cmd == "V":
            y = num()
            ensure()
            cur = (cur[0], y + base[1] if rel else y)
            pts.append(cur)
            prev_cmd = "L"
        elif cmd == "C":
            vals = [num() for _ in range(6)]
            ensure()
            p1 = pt(vals[0], vals[1])
            p2 = pt(vals[2], vals[3])
            p3 = pt(vals[4], vals[5])
            flatten_cubic(cur, p1, p2, p3, scale, pts)
            prev_ctrl = p2
            cur = p3
            prev_cmd = "C"
        elif cmd == "S":
            vals = [num() for _ in range(4)]
            ensure()
            p2 = pt(vals[0], vals[1])
            p3 = pt(vals[2], vals[3])
            if prev_cmd in ("C", "S"):
                p1 = (2 * cur[0] - prev_ctrl[0], 2 * cur[1] - prev_ctrl[1])
            else:
                p1 = cur
            flatten_cubic(cur, p1, p2, p3, scale, pts)
            prev_ctrl = p2
            cur = p3
            prev_cmd = "S"
        elif cmd == "Q":
            vals = [num() for _ in range(4)]
            ensure()
            q = pt(vals[0], vals[1])
            p3 = pt(vals[2], vals[3])
            c1 = (cur[0] + 2 / 3 * (q[0] - cur[0]),
                  cur[1] + 2 / 3 * (q[1] - cur[1]))
            c2 = (p3[0] + 2 / 3 * (q[0] - p3[0]),
                  p3[1] + 2 / 3 * (q[1] - p3[1]))
            flatten_cubic(cur, c1, c2, p3, scale, pts)
            prev_ctrl = q
            cur = p3
            prev_cmd = "Q"
        elif cmd == "T":
            x, y = num(), num()
            ensure()
            p3 = pt(x, y)
            if prev_cmd in ("Q", "T"):
                q = (2 * cur[0] - prev_ctrl[0], 2 * cur[1] - prev_ctrl[1])
            else:
                q = cur
            c1 = (cur[0] + 2 / 3 * (q[0] - cur[0]),
                  cur[1] + 2 / 3 * (q[1] - cur[1]))
            c2 = (p3[0] + 2 / 3 * (q[0] - p3[0]),
                  p3[1] + 2 / 3 * (q[1] - p3[1]))
            flatten_cubic(cur, c1, c2, p3, scale, pts)
            prev_ctrl = q
            cur = p3
            prev_cmd = "T"
        elif cmd == "A":
            rx, ry, rot = num(), num(), num()
            large, sweep = flag(), flag()
            x, y = num(), num()
            ensure()
            p2 = pt(x, y)
            pts.extend(arc_points(cur, rx, ry, rot, large, sweep, p2, scale))
            cur = p2
            prev_cmd = "A"
        else:
            raise ValueError("commande path " + cmd)
    finish()
    return subpaths


def seg_count(r, scale):
    return max(16, min(256, math.ceil(2 * math.pi * r * scale / 6)))


def shape_subpaths(name, at, st, scale):
    """-> liste de (points, closed) utilisateur, ou None si rien."""
    pw, ph = st.pctw, st.pcth
    diag = math.sqrt((pw ** 2 + ph ** 2) / 2)
    def L(key, default=0.0, ref=None):
        return parse_length(at.get(key), pw if ref is None else ref, default)
    if name == "rect":
        x, y = L("x"), L("y", ref=ph)
        w, h = L("width"), L("height", ref=ph)
        if w <= 0 or h <= 0:
            return []
        rx = L("rx", None)
        ry = L("ry", None, ph)
        if rx is None:
            rx = ry if ry is not None else 0.0
        if ry is None:
            ry = rx
        rx = max(0.0, min(rx, w / 2))
        ry = max(0.0, min(ry, h / 2))
        if rx <= 0 or ry <= 0:
            return [([(x, y), (x + w, y), (x + w, y + h), (x, y + h)], True)]
        seg = max(4, seg_count(max(rx, ry), scale) // 4)
        pts = []
        corners = [(x + w - rx, y + ry, -90, 0), (x + w - rx, y + h - ry, 0, 90),
                   (x + rx, y + h - ry, 90, 180), (x + rx, y + ry, 180, 270)]
        for cx, cy, a0, a1 in corners:
            for i in range(seg + 1):
                th = math.radians(a0 + (a1 - a0) * i / seg)
                pts.append((cx + rx * math.cos(th), cy + ry * math.sin(th)))
        return [(pts, True)]
    if name in ("circle", "ellipse"):
        cx, cy = L("cx"), L("cy", ref=ph)
        if name == "circle":
            rx = ry = L("r", ref=diag)
        else:
            rx, ry = L("rx"), L("ry", ref=ph)
        if rx <= 0 or ry <= 0:
            return []
        seg = seg_count(max(rx, ry), scale)
        pts = [(cx + rx * math.cos(2 * math.pi * i / seg),
                cy + ry * math.sin(2 * math.pi * i / seg))
               for i in range(seg)]
        return [(pts, True)]
    if name == "line":
        return [([(L("x1"), L("y1", ref=ph)), (L("x2"), L("y2", ref=ph))],
                 False)]
    if name in ("polyline", "polygon"):
        nums = [float(v) for v in NUM_RE.findall(at.get("points", ""))]
        pts = [(nums[i], nums[i + 1]) for i in range(0, len(nums) - 1, 2)]
        if not pts:
            return []
        return [(pts, name == "polygon")]
    if name == "path":
        if "d" not in at:
            return []
        return parse_path(at["d"], scale)
    return []


class Renderer:
    def __init__(self, outw, outh):
        self.outw, self.outh = outw, outh
        self.acc = np.zeros((outh, outw, 4), dtype=np.float64)
        self.ids = {}

    def composite(self, cover, paint):
        """cover: (h,w) 0..16 sur bbox (x0,y0) ; paint RGBA 0..1"""
        (x0, y0), cov = cover
        if cov.size == 0:
            return
        a = paint[3] * cov / 16.0
        region = self.acc[y0:y0 + cov.shape[0], x0:x0 + cov.shape[1]]
        inv = 1.0 - a
        for ch in range(3):
            region[:, :, ch] = paint[ch] * a + region[:, :, ch] * inv
        region[:, :, 3] = a + region[:, :, 3] * inv

    def fill_cover(self, subpaths_out, rule):
        pts_all = [p for pts, _ in subpaths_out for p in pts]
        if not pts_all:
            return (0, 0), np.zeros((0, 0))
        xs = [p[0] for p in pts_all]
        ys = [p[1] for p in pts_all]
        x0 = max(0, math.floor(min(xs)))
        x1 = min(self.outw, math.ceil(max(xs)))
        y0 = max(0, math.floor(min(ys)))
        y1 = min(self.outh, math.ceil(max(ys)))
        if x1 <= x0 or y1 <= y0:
            return (0, 0), np.zeros((0, 0))
        cov = np.zeros((y1 - y0, x1 - x0), dtype=np.float64)
        edges = []
        for pts, _closed in subpaths_out:
            if len(pts) < 2:
                continue
            for i in range(len(pts)):
                edges.append((pts[i], pts[(i + 1) % len(pts)]))
        for sy in range(y0 * 4, y1 * 4):
            y = (sy + 0.5) / 4
            inter = []
            for (ax, ay), (bx, by) in edges:
                if ay <= y < by:
                    inter.append((ax + (y - ay) * (bx - ax) / (by - ay), 1))
                elif by <= y < ay:
                    inter.append((ax + (y - ay) * (bx - ax) / (by - ay), -1))
            inter.sort(key=lambda t: t[0])
            winding = 0
            parity = 0
            for i in range(len(inter) - 1):
                winding += inter[i][1]
                parity ^= 1
                inside = parity if rule == "evenodd" else winding != 0
                if not inside:
                    continue
                sx0 = math.ceil(inter[i][0] * 4 - 0.5)
                sx1 = math.ceil(inter[i + 1][0] * 4 - 0.5)
                sx0 = max(sx0, x0 * 4)
                sx1 = min(sx1, x1 * 4)
                for sx in range(sx0, sx1):
                    cov[sy // 4 - y0, sx // 4 - x0] += 1
        return (x0, y0), cov

    def stroke_cover(self, subpaths_user, st):
        """Union geometrique en coordonnees utilisateur, echantillonnee
        en sortie : chaque echantillon est ramene en utilisateur par
        l'inverse de la matrice (stroke anisotrope exact)."""
        h = st.sw / 2
        if h <= 0:
            return (0, 0), np.zeros((0, 0))
        # bbox sortie via points transformes elargis
        pts_out = []
        for pts, _ in subpaths_user:
            for p in pts:
                pts_out.append(mat_apply(st.mat, *p))
        if not pts_out:
            return (0, 0), np.zeros((0, 0))
        # marge : h * plus grande norme de colonne
        a, b, c, d, e, f = st.mat
        margin = h * max(math.hypot(a, b), math.hypot(c, d)) + 1
        x0 = max(0, math.floor(min(p[0] for p in pts_out) - margin))
        x1 = min(self.outw, math.ceil(max(p[0] for p in pts_out) + margin))
        y0 = max(0, math.floor(min(p[1] for p in pts_out) - margin))
        y1 = min(self.outh, math.ceil(max(p[1] for p in pts_out) + margin))
        if x1 <= x0 or y1 <= y0:
            return (0, 0), np.zeros((0, 0))
        det = a * d - b * c
        if abs(det) < 1e-12:
            return (0, 0), np.zeros((0, 0))
        # grille d'echantillons en utilisateur
        sx = (np.arange(x0 * 4, x1 * 4) + 0.5) / 4
        sy = (np.arange(y0 * 4, y1 * 4) + 0.5) / 4
        gx, gy = np.meshgrid(sx, sy)
        ux = (d * (gx - e) - c * (gy - f)) / det
        uy = (-b * (gx - e) + a * (gy - f)) / det
        mask = np.zeros(ux.shape, dtype=bool)

        def add_disc(cx, cy, r):
            nonlocal mask
            mask |= (ux - cx) ** 2 + (uy - cy) ** 2 <= r * r

        def add_poly(poly):
            # point-dans-polygone (ray casting) sur la grille
            nonlocal mask
            inside = np.zeros(ux.shape, dtype=bool)
            n = len(poly)
            for i in range(n):
                ax, ay = poly[i]
                bx, by = poly[(i + 1) % n]
                if ay == by:
                    continue
                cond = ((ay > uy) != (by > uy)) & \
                    (ux < (bx - ax) * (uy - ay) / (by - ay) + ax)
                inside ^= cond
            mask |= inside

        for pts, closed in subpaths_user:
            # doublons consecutifs
            pts = [p for i, p in enumerate(pts)
                   if i == 0 or p != pts[i - 1]]
            if closed and len(pts) > 1 and pts[-1] == pts[0]:
                pts = pts[:-1]
            if len(pts) == 1:
                if st.cap == "round":
                    add_disc(pts[0][0], pts[0][1], h)
                elif st.cap == "square":
                    x, y = pts[0]
                    add_poly([(x - h, y - h), (x + h, y - h),
                              (x + h, y + h), (x - h, y + h)])
                continue
            n = len(pts)
            seg_idx = range(n) if closed else range(n - 1)
            dirs = []
            for i in seg_idx:
                p, q = pts[i], pts[(i + 1) % n]
                ln = math.hypot(q[0] - p[0], q[1] - p[1])
                if ln < 1e-12:
                    dirs.append(None)
                    continue
                u = ((q[0] - p[0]) / ln, (q[1] - p[1]) / ln)
                dirs.append(u)
                # rectangle du segment
                nx, ny = -u[1], u[0]
                add_poly([(p[0] + h * nx, p[1] + h * ny),
                          (q[0] + h * nx, q[1] + h * ny),
                          (q[0] - h * nx, q[1] - h * ny),
                          (p[0] - h * nx, p[1] - h * ny)])
            # jointures
            verts = range(n) if closed else range(1, n - 1)
            for i in verts:
                u_in = dirs[(i - 1) % len(dirs)] if closed else dirs[i - 1]
                u_out = dirs[i % len(dirs)] if closed else dirs[i]
                if u_in is None or u_out is None:
                    continue
                p = pts[i]
                n_in = (-u_in[1], u_in[0])
                n_out = (-u_out[1], u_out[0])
                if st.join == "round":
                    add_disc(p[0], p[1], h)
                else:
                    for side in (1, -1):
                        a_pt = (p[0] + side * h * n_in[0],
                                p[1] + side * h * n_in[1])
                        b_pt = (p[0] + side * h * n_out[0],
                                p[1] + side * h * n_out[1])
                        if st.join == "bevel":
                            add_poly([p, a_pt, b_pt])
                        else:
                            dot = n_in[0] * n_out[0] + n_in[1] * n_out[1]
                            if 1 + dot < 1e-9:
                                add_poly([p, a_pt, b_pt])
                                continue
                            mx = p[0] + side * h * (n_in[0] + n_out[0]) / (1 + dot)
                            my = p[1] + side * h * (n_in[1] + n_out[1]) / (1 + dot)
                            if math.hypot(mx - p[0], my - p[1]) / h > st.miter:
                                add_poly([p, a_pt, b_pt])
                            else:
                                add_poly([p, a_pt, (mx, my), b_pt])
            # caps
            if not closed and n >= 2:
                for p, u, outward in ((pts[0], dirs[0], -1),
                                      (pts[-1], dirs[-1], 1)):
                    if u is None:
                        continue
                    if st.cap == "round":
                        add_disc(p[0], p[1], h)
                    elif st.cap == "square":
                        nx, ny = -u[1], u[0]
                        ex, ey = outward * h * u[0], outward * h * u[1]
                        add_poly([(p[0] + h * nx, p[1] + h * ny),
                                  (p[0] + ex + h * nx, p[1] + ey + h * ny),
                                  (p[0] + ex - h * nx, p[1] + ey - h * ny),
                                  (p[0] - h * nx, p[1] - h * ny)])
        cov = mask.reshape(y1 - y0, 4, x1 - x0, 4).sum(axis=(1, 3))
        return (x0, y0), cov.astype(np.float64)

    def paint_shape(self, name, at, st):
        if not st.vis or st.op <= 0:
            return
        a, b, c, d, e, f = st.mat
        scale = max(math.hypot(a, b), math.hypot(c, d), 1e-9)
        subpaths = shape_subpaths(name, at, st, scale)
        if not subpaths:
            return

        def do_fill():
            if st.fill is None:
                return
            alpha = st.fill[3] * st.fop * st.op
            if alpha <= 0:
                return
            out = [([mat_apply(st.mat, *p) for p in pts], closed)
                   for pts, closed in subpaths]
            cover = self.fill_cover(out, st.rule)
            self.composite(cover, (*st.fill[:3], alpha))

        def do_stroke():
            if st.stroke is None:
                return
            alpha = st.stroke[3] * st.sop * st.op
            if alpha <= 0:
                return
            cover = self.stroke_cover(subpaths, st)
            self.composite(cover, (*st.stroke[:3], alpha))

        if st.paintord:
            do_stroke()
            do_fill()
        else:
            do_fill()
            do_stroke()

    def render_children(self, el, st, use_depth=0):
        for child in el:
            self.render_element(child, st, use_depth)

    def render_element(self, el, parent_st, use_depth=0, use_wh=None):
        name = local(el.tag).lower()
        at = attrs(el)
        if name in ("defs", "title", "desc", "metadata", "lineargradient",
                    "radialgradient", "pattern", "filter", "clippath",
                    "mask", "marker", "view", "font"):
            return
        if name == "symbol" and use_wh is None:
            return
        st = parent_st.copy()
        apply_attrs(st, at)
        if not st.display:
            return
        if name in ("g", "a"):
            self.render_children(el, st, use_depth)
        elif name == "svg":
            x = parse_length(at.get("x"), st.pctw, 0.0)
            y = parse_length(at.get("y"), st.pcth, 0.0)
            w = parse_length(at.get("width"), st.pctw, 0.0)
            h = parse_length(at.get("height"), st.pcth, 0.0)
            vb = parse_viewbox(at)
            st.mat = mat_mul(st.mat, (1, 0, 0, 1, x, y))
            if vb:
                tw = w if w > 0 else vb[2]
                th = h if h > 0 else vb[3]
                st.mat = mat_mul(st.mat, vb_matrix(vb, at, tw, th))
                st.pctw, st.pcth = vb[2], vb[3]
            self.render_children(el, st, use_depth)
        elif name == "symbol":
            vb = parse_viewbox(at)
            if vb:
                tw = use_wh[0] if use_wh[0] > 0 else vb[2]
                th = use_wh[1] if use_wh[1] > 0 else vb[3]
                st.mat = mat_mul(st.mat, vb_matrix(vb, at, tw, th))
                st.pctw, st.pcth = vb[2], vb[3]
            self.render_children(el, st, use_depth)
        elif name in ("rect", "circle", "ellipse", "line", "polyline",
                      "polygon", "path"):
            self.paint_shape(name, at, st)
        elif name == "use":
            href = at.get("href", "").strip()
            if not href.startswith("#") or use_depth >= 16:
                return
            target = self.ids.get(href[1:])
            if target is None:
                return
            x = parse_length(at.get("x"), st.pctw, 0.0)
            y = parse_length(at.get("y"), st.pcth, 0.0)
            w = parse_length(at.get("width"), st.pctw, 0.0)
            h = parse_length(at.get("height"), st.pcth, 0.0)
            st.mat = mat_mul(st.mat, (1, 0, 0, 1, x, y))
            self.render_element(target, st, use_depth + 1, use_wh=(w, h))
        # inconnu / non supporte : ignore dans la reference


def parse_viewbox(at):
    if "viewbox" not in at:
        return None
    nums = [float(v) for v in NUM_RE.findall(at["viewbox"])]
    if len(nums) < 4 or nums[2] <= 0 or nums[3] <= 0:
        return None
    return tuple(nums[:4])


def vb_matrix(vb, at, tw, th):
    vbx, vby, vbw, vbh = vb
    par = at.get("preserveaspectratio", "").strip().lower()
    if par.startswith("none"):
        sx, sy = tw / vbw, th / vbh
        return (sx, 0, 0, sy, -vbx * sx, -vby * sy)
    ax = 0.0 if "xmin" in par else 1.0 if "xmax" in par else 0.5
    ay = 0.0 if "ymin" in par else 1.0 if "ymax" in par else 0.5
    s = max(tw / vbw, th / vbh) if "slice" in par else min(tw / vbw, th / vbh)
    return (s, 0, 0, s, ax * (tw - vbw * s) - vbx * s,
            ay * (th - vbh * s) - vby * s)


def render_reference(data, thumb):
    """-> (srcW, srcH, outW, outH, RGBA uint8 array)"""
    if thumb <= 0:
        thumb = 256
    thumb = min(thumb, 1024)
    root = ET.fromstring(data)
    at = attrs(root)
    vb = parse_viewbox(at)
    w = parse_length(at.get("width"), 0.0, -1.0)
    h = parse_length(at.get("height"), 0.0, -1.0)
    if w > 0 and h > 0:
        vw, vh = w, h
    elif w > 0:
        vw = w
        vh = w * vb[3] / vb[2] if vb else w / 2
    elif h > 0:
        vh = h
        vw = h * vb[2] / vb[3] if vb else h * 2
    elif vb:
        vw, vh = vb[2], vb[3]
    else:
        vw, vh = 300.0, 150.0
    srcw = max(1, min(16384, math.floor(vw + 0.5)))
    srch = max(1, min(16384, math.floor(vh + 0.5)))
    if vw >= vh:
        outw = thumb
        outh = max(1, min(thumb, math.floor(thumb * vh / vw + 0.5)))
    else:
        outh = thumb
        outw = max(1, min(thumb, math.floor(thumb * vw / vh + 0.5)))
    st = default_state()
    if vb:
        st.mat = vb_matrix(vb, at, outw, outh)
        st.pctw, st.pcth = vb[2], vb[3]
    else:
        st.mat = (outw / vw, 0, 0, outh / vh, 0, 0)
        st.pctw, st.pcth = vw, vh
    apply_attrs(st, at)
    r = Renderer(outw, outh)
    for el in root.iter():
        eid = attrs(el).get("id")
        if eid and eid not in r.ids:
            r.ids[eid] = el
    if st.display:
        r.render_children(root, st)
    acc = r.acc
    out = np.zeros((outh, outw, 4), dtype=np.uint8)
    alpha = acc[:, :, 3]
    nz = alpha > 1e-9
    for ch in range(3):
        vals = np.zeros_like(alpha)
        vals[nz] = acc[:, :, ch][nz] / alpha[nz]
        out[:, :, ch] = np.clip(np.floor(vals * 255 + 0.5), 0, 255)
    out[:, :, 3] = np.clip(np.floor(alpha * 255 + 0.5), 0, 255)
    out[~nz] = 0
    return srcw, srch, outw, outh, out
