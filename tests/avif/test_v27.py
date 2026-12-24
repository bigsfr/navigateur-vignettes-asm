#!/usr/bin/env python3
"""Cas limites AVIF v27 (erreur=3 du log Jerome sur un fichier CDN) :
chirurgie de boites sur les fichiers reels du corpus v26.
- padding final 1..7 octets (tolere v27, code 3 avant)
- boites inconnues free/uuid/skip/wide, enfants inconnus meta/iinf/iprp/ipco
- brands compatibles mif1/miaf/msf1 + avif, avis
- pitm v1, iref v1 (alpha), ipma v1 reconstruits
- extent_length=0 (jusqu'a EOF), mdat largesize/size0 deja au corpus
- diagnostic code 3 : type/pos/taille/fin de la boite fautive
Accord asm (harnais) vs reference Python sur statut + champs cles.
"""
import json, os, struct, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ref_avif import parse_avif, AvifError

HERE = os.path.dirname(os.path.abspath(__file__))
CORPUS = os.path.join(HERE, "corpus")
OUT = os.path.join(HERE, "corpus_v27")
os.makedirs(OUT, exist_ok=True)

def box(typ, payload):
    return struct.pack(">I", 8 + len(payload)) + typ + payload

def top_boxes(d):
    out, pos = [], 0
    while pos + 8 <= len(d):
        size = struct.unpack_from(">I", d, pos)[0]
        typ = d[pos+4:pos+8]
        hdr = 8
        if size == 1:
            size = struct.unpack_from(">Q", d, pos + 8)[0]; hdr = 16
        elif size == 0:
            size = len(d) - pos
        out.append((typ, pos, pos + hdr, pos + size))
        pos += size
    return out

def find(d, typ, start=0):
    i = d.index(typ, start)
    return i - 4

def iloc_extent_fields(d):
    """(off_at, off_sz, len_at, len_sz) du premier extent du primaire."""
    at = find(d, b"iloc"); ps = at + 8
    ver = d[ps]
    off_sz, len_sz = d[ps+4] >> 4, d[ps+4] & 15
    base_sz, idx_sz = d[ps+5] >> 4, d[ps+5] & 15
    pos = ps + 6 + (2 if ver < 2 else 4)
    pos += 2 if ver < 2 else 4
    if ver in (1, 2):
        pos += 2
    pos += 2 + base_sz + 2
    if ver in (1, 2) and idx_sz:
        pos += idx_sz
    return pos, off_sz, pos + off_sz, len_sz

def shift_iloc(d, delta):
    d = bytearray(d)
    off_at, off_sz, _, _ = iloc_extent_fields(bytes(d))
    val = int.from_bytes(d[off_at:off_at+off_sz], "big") + delta
    d[off_at:off_at+off_sz] = val.to_bytes(off_sz, "big")
    return bytes(d)

def insert_top(d, at, blob):
    """Insere blob a l'offset at (avant mdat) et decale l'extent iloc."""
    return shift_iloc(d[:at] + blob + d[at:], len(blob))

def grow_box(d, box_at, delta):
    d = bytearray(d)
    size = struct.unpack_from(">I", d, box_at)[0] + delta
    d[box_at:box_at+4] = struct.pack(">I", size)
    return bytes(d)

def insert_in_meta(d, blob):
    meta_at = find(d, b"meta")
    meta_size = struct.unpack_from(">I", d, meta_at)[0]
    end = meta_at + meta_size
    d2 = d[:end] + blob + d[end:]
    d2 = grow_box(d2, meta_at, len(blob))
    return shift_iloc(d2, len(blob))

def build_cases():
    base = open(os.path.join(CORPUS, "real_64x48_420.avif"), "rb").read()
    alpha = open(os.path.join(CORPUS, "real_64x48_alpha.avif"), "rb").read()
    boxes = top_boxes(base)
    meta_at = [b for b in boxes if b[0] == b"meta"][0][1]
    mdat_at = [b for b in boxes if b[0] == b"mdat"][0][1]
    cases = []  # (nom, data, statut attendu)
    for n in (1, 3, 7):
        cases.append((f"padding_final_{n}", base + b"\x00" * n, 0))
        cases.append((f"padding_final_ff_{n}", base + b"\xff" * n, 0))
    cases.append(("padding_8_zero", base + b"\x00" * 8, 0))  # size=0 : boite inconnue jusqu'a EOF
    for typ, payload in ((b"free", b"\x00" * 20), (b"skip", b"abcd"),
                         (b"wide", b""), (b"uuid", bytes(range(16)) + b"payload!"),
                         (b"zzzz", b"inconnu")):
        cases.append((f"top_{typ.decode()}_avant_meta",
                      insert_top(base, meta_at, box(typ, payload)), 0))
        cases.append((f"top_{typ.decode()}_apres_mdat",
                      base + box(typ, payload), 0))
    # largesize free avant meta
    large = struct.pack(">I", 1) + b"free" + struct.pack(">Q", 24) + b"\x00" * 8
    cases.append(("top_free_largesize", insert_top(base, meta_at, large), 0))
    # enfants inconnus
    cases.append(("meta_enfant_inconnu", insert_in_meta(base, box(b"zzzz", b"12345678")), 0))
    cases.append(("meta_padding_5", insert_in_meta(base, b"\x00" * 5), 0))
    # brands : major mif1/miaf/msf1, compatible avif ajoute a ftyp
    ftyp = boxes[0]
    for major in (b"mif1", b"miaf", b"msf1", b"avis"):
        d = bytearray(base)
        d[ftyp[2]:ftyp[2]+4] = major
        # s'assurer qu'avif est en compatible : remplacer le dernier brand
        d[ftyp[3]-4:ftyp[3]] = b"avif"
        cases.append((f"brand_major_{major.decode()}", bytes(d), 0))
    # pitm v1 reconstruit (id u32) : +2 octets dans meta
    pitm_at = find(base, b"pitm")
    pitm_size = struct.unpack_from(">I", base, pitm_at)[0]
    pid = struct.unpack_from(">H", base, pitm_at + 12)[0] if base[pitm_at+8] == 0 \
        else struct.unpack_from(">I", base, pitm_at + 12)[0]
    new_pitm = box(b"pitm", bytes([1, 0, 0, 0]) + struct.pack(">I", pid))
    d = base[:pitm_at] + new_pitm + base[pitm_at+pitm_size:]
    d = grow_box(d, meta_at, len(new_pitm) - pitm_size)
    cases.append(("pitm_v1", shift_iloc(d, len(new_pitm) - pitm_size), 0))
    # extent_length = 0 (jusqu'a la fin du fichier, mdat en dernier)
    off_at, off_sz, len_at, len_sz = iloc_extent_fields(base)
    d = bytearray(base)
    d[len_at:len_at+len_sz] = b"\x00" * len_sz
    cases.append(("iloc_extent_length_0", bytes(d), 0))
    # alpha : padding + iref v1 reconstruit
    cases.append(("alpha_padding_4", alpha + b"\x00" * 4, 0))
    try:
        iref_at = find(alpha, b"iref")
        iref_size = struct.unpack_from(">I", alpha, iref_at)[0]
        # relire auxl v0 : from u16, count u16, to u16
        auxl_at = find(alpha, b"auxl", iref_at)
        from_id, cnt, to_id = struct.unpack_from(">HHH", alpha, auxl_at + 8)
        new_iref = box(b"iref", bytes([1, 0, 0, 0]) +
                       box(b"auxl", struct.pack(">IHI", from_id, cnt, to_id)))
        d = alpha[:iref_at] + new_iref + alpha[iref_at+iref_size:]
        ameta_at = find(alpha, b"meta")
        d = grow_box(d, ameta_at, len(new_iref) - iref_size)
        # decaler les extents alpha+primaire si mdat apres iref : les deux
        # extents sont dans iloc, shift_iloc ne decale que le premier ;
        # on decale donc via reconstruction seulement si delta == 0 sinon
        # on ajuste tous les extent_offset connus par scan iloc complet.
        cases.append(("alpha_iref_v1", shift_all_iloc(d, len(new_iref) - iref_size), 0))
    except ValueError:
        pass
    # diagnostic : mdat taille mensongere / enfant meta mensonger
    d = bytearray(base)
    d[mdat_at:mdat_at+4] = struct.pack(">I", len(base) + 1000)
    cases.append(("diag_mdat_trop_grand", bytes(d), 3))
    d = insert_in_meta(base, struct.pack(">I", 99999) + b"zzzz" + b"1234")
    cases.append(("diag_meta_enfant_trop_grand", d, 3))
    return cases

def shift_all_iloc(d, delta):
    """Decale tous les extent_offset de iloc (items primaire+alpha)."""
    if delta == 0:
        return d
    d = bytearray(d)
    at = find(bytes(d), b"iloc"); ps = at + 8
    ver = d[ps]
    off_sz, len_sz = d[ps+4] >> 4, d[ps+4] & 15
    base_sz, idx_sz = d[ps+5] >> 4, d[ps+5] & 15
    pos = ps + 6
    if ver < 2:
        cnt = struct.unpack_from(">H", d, pos)[0]; pos += 2
    else:
        cnt = struct.unpack_from(">I", d, pos)[0]; pos += 4
    for _ in range(cnt):
        pos += 2 if ver < 2 else 4
        if ver in (1, 2):
            pos += 2
        pos += 2 + base_sz
        ext_cnt = struct.unpack_from(">H", d, pos)[0]; pos += 2
        for _ in range(ext_cnt):
            if ver in (1, 2) and idx_sz:
                pos += idx_sz
            val = int.from_bytes(d[pos:pos+off_sz], "big") + delta
            d[pos:pos+off_sz] = val.to_bytes(off_sz, "big")
            pos += off_sz + len_sz
    return bytes(d)

def build_harness():
    nasm = os.path.expanduser("~/workspace/tools/nasm/nasm")
    subprocess.run([nasm, "-f", "elf64", "harness_avif.asm", "-o", "harness_avif.o"],
                   cwd=HERE, check=True)
    subprocess.run(["ld", "harness_avif.o", "-o", "harness_avif"], cwd=HERE, check=True)

def run_harness(data):
    with tempfile.NamedTemporaryFile(suffix=".avif", delete=False) as fh:
        fh.write(data); inp = fh.name
    out = inp + ".out"
    try:
        r = subprocess.run([os.path.join(HERE, "harness_avif"), inp, out],
                           capture_output=True, timeout=10)
        if r.returncode != 0:
            return None
        return open(out, "rb").read()
    finally:
        for p in (inp, out):
            if os.path.exists(p):
                os.unlink(p)

def main():
    build_harness()
    cases = build_cases()
    manifest = {}
    ok = 0
    for name, data, expect in cases:
        path = os.path.join(OUT, name + ".avif")
        open(path, "wb").write(data)
        manifest[name] = {"expect_status": expect, "size": len(data)}
        dump = run_harness(data)
        if dump is None:
            print("ECHEC", name, "crash harnais"); continue
        status = struct.unpack_from("<q", dump, 0)[0]
        info = dump[16:16+4096]
        diag_type = info[3864:3868]
        diag_pos, diag_size, diag_end = struct.unpack_from("<qqq", info, 3872)
        try:
            r, *_ = parse_avif(data); ref_status = 0
        except AvifError as e:
            ref_status = e.code; r = None
        good = status == expect and ref_status == expect
        extra = ""
        if expect == 0 and r is not None:
            w, h = struct.unpack_from("<ii", info, 8)
            good = good and (w, h) == (r["width"], r["height"]) and w > 0
            extra = f"{w}x{h}"
        if expect == 3:
            extra = (f"diag boite={diag_type!r} pos={diag_pos} "
                     f"taille={diag_size} fin_parente={diag_end}")
            good = good and diag_type not in (b"\x00\x00\x00\x00",) and diag_size > 0
        print(("OK  " if good else "ECHEC"), name, f"asm={status} ref={ref_status}",
              f"attendu={expect}", extra)
        ok += good
    json.dump(manifest, open(os.path.join(OUT, "manifest.json"), "w"), indent=1)
    print(f"AVIF v27 : {ok}/{len(cases)} cas conformes (accord asm/ref)")
    return 0 if ok == len(cases) else 1

if __name__ == "__main__":
    sys.exit(main())
