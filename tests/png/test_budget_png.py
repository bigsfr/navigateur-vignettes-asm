#!/usr/bin/env python3
"""Budget dur PNG par fichier (log v30 : workers bloques 46 s+ sur
captures 1920x1050). Reproductions des trois mecanismes prouves au
harnais avant correctif, puis bornes attendues apres :
 1. recuperation quadratique : faux candidats IDAT repetes dans les
    donnees d'un ancillary fautif, chaque candidat declare une
    longueur tenant dans le fichier -> CRC32 sur ~tout le fichier,
    rejet, candidat suivant (32 Kio de motif = 3,4 s, 64 Kio =
    11,4 s, 128 Kio > 30 s, un seul essai, CRC bit a bit d'alors) ;
 2. blocs inflate vides fixes/dynamiques repetes : HuffBuild par
    bloc (~14 us le bloc fixe vide), 1,6 M blocs dans 2 Mio = 22,5 s
    sans produire un octet ;
 3. longueur IDAT surdeclaree (ancillary atterrissant sur un faux
    en-tete IDAT, ou IDAT tronque) : les refills rapides lisaient
    hors fichier (SIGSEGV en mode guard), blocs stored vides sur le
    residu du buffer, borne = longueur declaree (jusqu'a 2^31).
Apres correctif : budget blocs/symboles inflate + budget
recuperation (positions/CRC/transitions) decrements, longueur IDAT
bornee au fichier, CRC32 par table. Depassement = rc 0, detail
sous-code 32. Chaque cas tourne en mode guard (lecture hors
fichier = crash) avec timeout 5 s.
Usage : python3 test_budget_png.py"""
import os, re, struct, subprocess, sys, tempfile, time, zlib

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

def cases():
    W, H = 1920, 1050
    IHDR = chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 6, 0, 0, 0))
    raw = b"".join(b"\x00" + bytes(W * 4) for _ in range(H))
    z = zlib.compress(raw, 6)
    IDAT = chunk(b"IDAT", z)
    IEND = chunk(b"IEND", b"")
    out = []

    def add(name, data, rc, detail_low, note):
        out.append((name, data, rc, detail_low, note))

    # recuperation nominale v30 : ancillary hors fichier, IDAT intact
    over = (struct.pack(">I", 9999999) + b"tEXt" + b"Comment\x00" +
            b"x" * 1000 + struct.pack(">I", 0))
    add("recovery_ok", SIG + IHDR + over + IDAT + IEND, 1, None,
        "ancillary hors fichier + IDAT intact derriere")
    # ancillary longueur absurde (proche 2^32) + IDAT derriere
    over2 = (struct.pack(">I", 0xFFFFFFF0) + b"tEXt" + b"Comment\x00" +
             b"x" * 100 + struct.pack(">I", 0))
    add("recovery_len_absurde", SIG + IHDR + over2 + IDAT + IEND, 1, None,
        "longueur ancillary 0xFFFFFFF0, IDAT retrouve")
    # 1. faux candidats IDAT repetes (CRC quadratique avant budget)
    for kb in (32, 128):
        pat_len = kb * 1024
        final_len = len(SIG + IHDR) + 8 + pat_len + 4 + len(IDAT) + len(IEND)
        pat = bytearray()
        base = len(SIG + IHDR) + 8
        while len(pat) + 16 <= pat_len:
            cand = base + len(pat)
            pat += struct.pack(">I", final_len - cand - 12) + b"IDAT" + b"ABCDEFGH"
        pat += b"y" * (pat_len - len(pat))
        anc = struct.pack(">I", 99999999) + b"tEXt" + bytes(pat) + struct.pack(">I", 0)
        add(f"faux_idat_{kb}k", SIG + IHDR + anc + IDAT + IEND, 0, 32,
            f"faux candidats IDAT tous les 16 o sur {kb} Kio -> budget")
    # candidat IDAT a CRC valide mais donnees poubelle (collision
    # fabriquee) avant le vrai IDAT : accepte par la recuperation,
    # inflate refuse proprement, pas de boucle
    fake = chunk(b"IDAT", b"\x78\x01\x07")  # BFINAL=1 BTYPE=11 reserve
    anc_data = b"Comment\x00" + b"x" * 50 + fake
    anc = struct.pack(">I", 99999999) + b"tEXt" + anc_data + struct.pack(">I", 0)
    add("candidat_crc_valide_poubelle", SIG + IHDR + anc + IDAT + IEND,
        0, 12, "IDAT CRC-valide poubelle accepte, inflate refuse")
    # IDAT vide CRC-valide dans l'ancillary, vrai IDAT derriere :
    # la traversee de chunks doit progresser jusqu'au vrai flux
    anc_data = b"Comment\x00" + b"x" * 50 + chunk(b"IDAT", b"")
    anc = struct.pack(">I", 99999999) + b"tEXt" + anc_data
    add("idat_vide_recupere", SIG + IHDR + anc + IDAT + IEND, 1, None,
        "IDAT vide recupere puis vrai IDAT (progression offsets)")
    # ancillary longueur 0 repetes + IDAT valide
    add("ancillary_vides_10000",
        SIG + IHDR + chunk(b"tEXt", b"") * 10000 + IDAT + IEND, 1, None,
        "10000 chunks ancillary vides (transitions bornees, legitime)")
    # IDAT 1 octet repetes, petite image legitime
    small_raw = b"".join(b"\x00" + bytes(64 * 4) for _ in range(48))
    zs = zlib.compress(small_raw, 6)
    ihdr_s = chunk(b"IHDR", struct.pack(">IIBBBBB", 64, 48, 8, 6, 0, 0, 0))
    add("idat_1_octet",
        SIG + ihdr_s + b"".join(chunk(b"IDAT", zs[i:i + 1])
                                for i in range(len(zs))) + IEND,
        1, None, "IDAT de 1 octet legitimes")
    # sync-flush par ligne legitime : ~1050 blocs
    comp = zlib.compressobj(6, zlib.DEFLATED, 15)
    parts = []
    stride = W * 4 + 1
    for y in range(H):
        parts.append(comp.compress(raw[y * stride:(y + 1) * stride]))
        parts.append(comp.flush(zlib.Z_SYNC_FLUSH))
    parts.append(comp.flush())
    add("sync_flush_par_ligne",
        SIG + IHDR + chunk(b"IDAT", b"".join(parts)) + IEND, 1, None,
        "sync-flush par ligne, ~1050 blocs legitimes")
    # 2. blocs fixes vides repetes (10 bits/bloc, aucun octet produit)
    class BW:
        def __init__(self):
            self.bits = []
        def put(self, v, n):
            for i in range(n):
                self.bits.append((v >> i) & 1)
        def putcode(self, code, n):
            for i in range(n - 1, -1, -1):
                self.bits.append((code >> i) & 1)
        def bytes(self):
            o = bytearray()
            for i in range(0, len(self.bits), 8):
                b = 0
                for j, bit in enumerate(self.bits[i:i + 8]):
                    b |= bit << j
                o.append(b)
            return bytes(o)
    bw = BW()
    for _ in range(1600000):
        bw.put(0, 1); bw.put(1, 2); bw.put(0, 7)
    add("blocs_fixes_vides_2mio",
        SIG + IHDR + chunk(b"IDAT", b"\x78\x01" + bw.bytes()) + IEND,
        0, 32, "1,6 M blocs fixes vides -> budget blocs")
    # blocs dynamiques vides repetes
    bw = BW()
    order = [16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1]
    for _ in range(400000):
        bw.put(0, 1); bw.put(2, 2)
        bw.put(0, 5); bw.put(0, 5); bw.put(14, 4)
        for sym in order:
            bw.put(1 if sym in (18, 1) else 0, 3)
        bw.putcode(1, 1); bw.put(138 - 11, 7)
        bw.putcode(1, 1); bw.put(118 - 11, 7)
        bw.putcode(0, 1); bw.putcode(0, 1)
        bw.putcode(0, 1)
    add("blocs_dynamiques_vides",
        SIG + IHDR + chunk(b"IDAT", b"\x78\x01" + bw.bytes()) + IEND,
        0, 32, "400 k blocs dynamiques vides -> budget blocs")
    # 3. IDAT longueur surdeclaree + blocs stored vides, fichier tronque
    empty_stored = b"\x00\x00\x00\xff\xff"
    for decl in (1 << 20, 0x7FFFFFFF):
        fake = struct.pack(">I", decl) + b"IDAT" + b"\x78\x01" + empty_stored * 200
        add(f"idat_surdeclare_{decl}", SIG + IHDR + fake, 0, 14,
            "IDAT surdeclare tronque : EOF fichier, aucune lecture OOB")
    # ancillary surestime atterrissant sur un faux IDAT enorme
    fake_idat = (struct.pack(">I", 0x7FFFFFFF) + b"IDAT" + b"\x78\x01" +
                 empty_stored * 200)
    anc_data = b"Comment\x00" + b"x" * 100 + fake_idat
    off = len(anc_data) - len(fake_idat)
    anc = struct.pack(">I", off - 4) + b"tEXt" + anc_data + struct.pack(">I", 0)
    add("ancillary_sur_faux_idat", SIG + IHDR + anc + IDAT + IEND, 0, 14,
        "ancillary fautif -> faux IDAT 2^31 : EOF, aucune lecture OOB")
    # donnees brutes completes sans bloc final/Adler (tolerance v30)
    comp = zlib.compressobj(6, zlib.DEFLATED, 15)
    z_sync = comp.compress(raw) + comp.flush(zlib.Z_SYNC_FLUSH)
    add("sync_sans_bloc_final",
        SIG + IHDR + chunk(b"IDAT", z_sync) + chunk(b"tEXt", b"x")[:9],
        1, None, "brut complet sans Adler/IEND, ancillary tronque apres")
    return out

def main():
    build()
    ok = fail = 0
    with tempfile.TemporaryDirectory() as td:
        for name, data, rc_exp, detail_exp, note in cases():
            path = os.path.join(td, name + ".png")
            open(path, "wb").write(data)
            t = time.time()
            try:
                r = subprocess.run([os.path.join(HERE, "harness_guard"),
                                    "guard", path],
                                   capture_output=True, text=True, timeout=5)
                dt = time.time() - t
                m = dict(re.findall(r"(\w+)=([0-9x]+)", r.stdout))
                rc = int(m.get("rc", -1))
                detail_low = int(m.get("detail_low", -1))
                problems = []
                if r.returncode < 0:
                    problems.append(f"crash signal {-r.returncode}")
                if rc != rc_exp:
                    problems.append(f"rc={rc} attendu {rc_exp}")
                if detail_exp is not None and detail_low != detail_exp:
                    problems.append(f"detail_low={detail_low} attendu {detail_exp}")
                if dt > 2.0:
                    problems.append(f"duree {dt:.2f}s > 2s")
            except subprocess.TimeoutExpired:
                dt = time.time() - t
                problems = ["TIMEOUT 5s (blocage)"]
                rc = detail_low = -1
            if problems:
                fail += 1
            else:
                ok += 1
            print(f"{'OK ' if not problems else 'ECHEC'} {name} "
                  f"taille={len(data)} rc={rc} detail_low={detail_low} "
                  f"{dt:.3f}s {note} {'; '.join(problems)}")
    print(f"\nbudget PNG : {ok}/{ok + fail} OK, {fail} echecs")
    return 1 if fail else 0

if __name__ == "__main__":
    sys.exit(main())
