#!/usr/bin/env python3
"""Fuzz PNG agressif, deterministe (graine fixe), timeout par cas.
Bases : petite RGBA ancillary multiples, capture 1920x1050 RGBA,
palette, gris 16, entrelace. Mutations : octets de longueur/type/
CRC de chunks (ancillary, IHDR, IDAT, IEND), longueurs ancillary
surestimees/hors fichier, faux candidats IDAT inseres, octets zlib
(en-tete, en-tetes de blocs, Huffman dynamique, donnees IDAT),
tronctions a offsets varies, repetitions de chunks vides/blocs
vides. Chaque cas tourne dans harness_guard mode guard (fichier
colle a une page PROT_NONE : lecture hors fichier = crash compte
comme echec) avec timeout 2 s par cas. Objectif : 0 blocage,
0 crash, rc/detail toujours poses.
Usage : python3 fuzz_png.py [nb_cas]"""
import collections, os, random, re, struct, subprocess, sys, tempfile
import time, zlib

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
HERE = os.path.dirname(os.path.abspath(__file__))
NASM = os.path.expanduser("~/workspace/tools/nasm/nasm")
if not os.path.exists(NASM):
    NASM = "nasm"
SIG = b"\x89PNG\r\n\x1a\n"

def chunk(t, d):
    return (struct.pack(">I", len(d)) + t + d +
            struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF))

def build():
    subprocess.run([NASM, "-f", "elf64", "tests/png/harness_lib.asm",
                    "-o", "tests/png/harness_lib.o"], cwd=ROOT, check=True)
    subprocess.run(["gcc", "-O2", "tests/png/harness_guard.c",
                    "tests/png/harness_lib.o",
                    "-o", "tests/png/harness_guard"], cwd=ROOT, check=True)

def bases():
    rng = random.Random(7)
    out = []
    # petite RGBA + ancillary varies, IDAT multiples
    w, h = 64, 48
    raw = b"".join(b"\x00" + bytes(rng.randrange(256) for _ in range(w * 4))
                   for _ in range(h))
    z = zlib.compress(raw, 6)
    ihdr = chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
    anc = (chunk(b"gAMA", struct.pack(">I", 45455)) +
           chunk(b"tEXt", b"Comment\x00" + b"x" * 200) +
           chunk(b"pHYs", struct.pack(">IIB", 3780, 3780, 1)) +
           chunk(b"iTXt", b"XML\x00\x00\x00\x00\x00<x/>"))
    idats = b"".join(chunk(b"IDAT", z[i:i + 97]) for i in range(0, len(z), 97))
    out.append(("petite_rgba", SIG + ihdr + anc + idats + chunk(b"IEND", b"")))
    # capture 1920x1050 RGBA, ancillary type Snipping, IDAT 64 Kio
    W, H = 1920, 1050
    row = b"\x00" + b"".join(bytes((x & 255, (x >> 3) & 255, 128, 255))
                             for x in range(W))
    raw = row * H
    z = zlib.compress(raw, 6)
    ihdr = chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 6, 0, 0, 0))
    anc = (chunk(b"pHYs", struct.pack(">IIB", 3780, 3780, 1)) +
           chunk(b"tEXt", b"Software\x00Snipping Tool"))
    idats = b"".join(chunk(b"IDAT", z[i:i + 65536])
                     for i in range(0, len(z), 65536))
    out.append(("capture_1920x1050",
                SIG + ihdr + anc + idats + chunk(b"IEND", b"")))
    # palette + tRNS
    w, h = 37, 23
    raw = b"".join(b"\x00" + bytes(rng.randrange(16) for _ in range(w))
                   for _ in range(h))
    ihdr = chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 3, 0, 0, 0))
    plte = chunk(b"PLTE", bytes(rng.randrange(256) for _ in range(48)))
    trns = chunk(b"tRNS", bytes(range(16)))
    out.append(("palette", SIG + ihdr + plte + trns +
                chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b"")))
    # gris 16 entrelace (donnees brutes Adam7 approx : flux valide
    # seulement si Pillow le produit ; ici brut non entrelace declare
    # entrelace = cas de robustesse, rc quelconque mais termine)
    w, h = 31, 17
    raw = b"".join(b"\x00" + bytes(rng.randrange(256) for _ in range(w * 2))
                   for _ in range(h))
    ihdr = chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 16, 0, 0, 0, 1))
    out.append(("gris16_entrelace_declare", SIG + ihdr +
                chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b"")))
    # stored (niveau 0) + sync-flush sans bloc final
    comp = zlib.compressobj(0, zlib.DEFLATED, 15)
    z = comp.compress(raw) + comp.flush(zlib.Z_SYNC_FLUSH)
    ihdr = chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 16, 0, 0, 0, 0))
    out.append(("stored_sync", SIG + ihdr + chunk(b"IDAT", z)))
    return out

def chunk_offsets(data):
    offs = []
    pos = 8
    while pos + 8 <= len(data):
        ln = int.from_bytes(data[pos:pos + 4], "big")
        offs.append((pos, data[pos + 4:pos + 8], ln))
        if ln > len(data):
            break
        pos += 12 + ln
    return offs

def mutate(rng, name, data):
    data = bytearray(data)
    kind = rng.randrange(12)
    offs = chunk_offsets(bytes(data))
    if kind == 0:  # tronction
        cut = rng.randrange(len(data) + 1)
        return bytes(data[:cut]), f"tronction@{cut}"
    if kind == 1 and offs:  # longueur de chunk mutee
        pos, typ, ln = rng.choice(offs)
        val = rng.choice([0, 1, 7, 12, 13, ln - 1 if ln else 0, ln + 1,
                          ln + rng.randrange(1, 5000), 999999,
                          0x7FFFFFFF, 0xFFFFFFF0, rng.randrange(1 << 32)])
        data[pos:pos + 4] = struct.pack(">I", val & 0xFFFFFFFF)
        return bytes(data), f"longueur {typ}={val}"
    if kind == 2 and offs:  # type de chunk mute
        pos, typ, ln = rng.choice(offs)
        new = rng.choice([b"IDAT", b"IHDR", b"IEND", b"tEXt", b"PLTE",
                          b"tRNS", b"zzzz", b"\x00\x00\x00\x00"])
        data[pos + 4:pos + 8] = new
        return bytes(data), f"type {typ}->{new}"
    if kind == 3 and offs:  # CRC mute
        pos, typ, ln = rng.choice(offs)
        crcpos = pos + 8 + ln
        if crcpos + 4 <= len(data):
            data[crcpos:crcpos + 4] = rng.randbytes(4)
        return bytes(data), f"crc {typ}"
    if kind == 4:  # octets aleatoires (zone quelconque)
        for _ in range(rng.randrange(1, 24)):
            data[rng.randrange(len(data))] = rng.randrange(256)
        return bytes(data), "octets aleatoires"
    if kind == 5:  # faux candidats IDAT inseres apres IHDR, longueurs
        # tenant dans le fichier (CRC paye par candidat avant rejet)
        count = rng.randrange(1, 4000)
        pat_len = count * 16
        final_len = 33 + 8 + pat_len + (len(data) - 33)
        pat = bytearray()
        while len(pat) + 16 <= pat_len:
            cand = 33 + 8 + len(pat)
            ln = rng.choice([final_len - cand - 12, 0, 16, 1000, 999999])
            pat += struct.pack(">I", max(ln, 0)) + b"IDAT" + b"ABCDEFGH"
        anc = struct.pack(">I", 99999999) + b"tEXt" + bytes(pat)
        return bytes(data[:33]) + anc + bytes(data[33:]), "faux IDAT inseres"
    if kind == 6 and offs:  # donnees IDAT mutees (zlib/Huffman)
        idats = [o for o in offs if o[1] == b"IDAT"]
        if idats:
            pos, typ, ln = rng.choice(idats)
            for _ in range(rng.randrange(1, 40)):
                if ln:
                    data[pos + 8 + rng.randrange(ln)] = rng.randrange(256)
            return bytes(data), "donnees IDAT/zlib mutees"
        return bytes(data), "sans IDAT"
    if kind == 7:  # chunks vides / blocs vides repetes en queue
        tail = rng.choice([chunk(b"tEXt", b""), chunk(b"IDAT", b""),
                           b"\x00\x00\x00\xff\xff"]) * rng.randrange(1, 3000)
        return bytes(data) + tail, "repetitions en queue"
    if kind == 8 and offs:  # dimensions IHDR mutees
        pos = offs[0][0]
        w = rng.choice([0, 1, 16, 1920, 65535, 65536, 1 << 24])
        h = rng.choice([0, 1, 16, 1050, 65535, 65536, 1 << 24])
        data[pos + 8:pos + 12] = struct.pack(">I", w)
        data[pos + 12:pos + 16] = struct.pack(">I", h)
        if rng.random() < 0.5:
            data[pos + 16] = rng.choice([1, 2, 4, 8, 16, 3, 255])
            data[pos + 17] = rng.choice([0, 2, 3, 4, 6, 1, 5, 255])
            data[pos + 20] = rng.choice([0, 1, 2, 255])
        return bytes(data), f"IHDR {w}x{h}"
    if kind == 9:  # flux de blocs fixes vides a la place des IDAT
        nbytes = rng.choice([1000, 20000, 200000])
        # blocs fixes vides : BFINAL=0 BTYPE=01 EOB(7 bits a 0), 10 bits/bloc
        bits = []
        for _ in range(nbytes * 8 // 10):
            bits += [0, 1, 0] + [0] * 7
        body = bytearray()
        for i in range(0, len(bits), 8):
            b = 0
            for j, bit in enumerate(bits[i:i + 8]):
                b |= bit << j
            body.append(b)
        stream = b"\x78\x01" + bytes(body)
        head = bytes(data[:33])
        return head + chunk(b"IDAT", stream) + chunk(b"IEND", b""), "blocs vides"
    if kind == 10:  # ancillary atterrissant sur faux IDAT enorme
        fake = (struct.pack(">I", rng.choice([0x7FFFFFFF, 99999999, 1 << 24]))
                + b"IDAT" + b"\x78\x01" + b"\x00\x00\x00\xff\xff" * 50)
        anc_data = b"Comment\x00" + b"x" * rng.randrange(0, 200) + fake
        off = len(anc_data) - len(fake)
        anc = struct.pack(">I", max(off - 4, 0)) + b"tEXt" + anc_data
        return bytes(data[:33]) + anc + bytes(data[33:]), "faux IDAT enorme"
    # kind 11 : double mutation longueur + tronction
    d1, _ = mutate(rng, name, bytes(data)) if rng.random() < 0.3 else (bytes(data), "")
    cut = rng.randrange(len(d1) + 1)
    return d1[:cut], f"compose tronction@{cut}"

def main():
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 1200
    build()
    rng = random.Random(20261224)
    bases_ = bases()
    rc_count = collections.Counter()
    detail_count = collections.Counter()
    kind_count = collections.Counter()
    failures = []
    max_dt = 0.0
    t0 = time.time()
    with tempfile.TemporaryDirectory() as td:
        path = os.path.join(td, "fuzz.png")
        for i in range(n):
            name, data = bases_[rng.randrange(len(bases_))]
            mutated, kind = mutate(rng, name, data)
            kind_count[kind.split("@")[0].split("=")[0]] += 1
            open(path, "wb").write(mutated)
            t = time.time()
            try:
                r = subprocess.run([os.path.join(HERE, "harness_guard"),
                                    "guard", path],
                                   capture_output=True, text=True, timeout=2)
                dt = time.time() - t
                max_dt = max(max_dt, dt)
                m = dict(re.findall(r"(\w+)=([0-9x]+)", r.stdout))
                if r.returncode < 0:
                    failures.append((i, name, kind, len(mutated),
                                     f"crash signal {-r.returncode}"))
                    continue
                if "rc" not in m:
                    failures.append((i, name, kind, len(mutated),
                                     f"sortie illisible {r.stdout!r}"))
                    continue
                rc_count[int(m["rc"])] += 1
                detail_count[int(m["detail_low"])] += 1
            except subprocess.TimeoutExpired:
                failures.append((i, name, kind, len(mutated),
                                 "TIMEOUT 2s (blocage)"))
    print(f"fuzz PNG : {n} cas, {time.time() - t0:.1f}s total, "
          f"max {max_dt:.3f}s/cas, {len(failures)} echecs "
          f"(blocage/crash)")
    print("rc :", dict(sorted(rc_count.items())))
    print("detail_low :", dict(sorted(detail_count.items())))
    for f in failures[:20]:
        print("ECHEC", f)
    return 1 if failures else 0

if __name__ == "__main__":
    sys.exit(main())
