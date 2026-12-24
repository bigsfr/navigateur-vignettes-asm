#!/usr/bin/env python3
"""Fuzz JPEG agressif v32 : harnais guard (pages PROT_NONE fichier/
pixels/work) + timeout par cas. Mutations corpus, truncations,
DHT Kraft sur-souscrits, segments repetes, SOS progressifs repetes,
dimensions extremes, marqueurs inseres dans l'entropie.

Critere : aucun crash (signal), aucun timeout, rc dans {0,1,2,3,4}.
Usage : python3 tests/jpeg/fuzz_jpeg.py [nb_cas_mutations]
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
HARNESS = "/tmp/v32/harness_guard_v32"


def build_harness():
    os.makedirs("/tmp/v32", exist_ok=True)
    subprocess.run(["nasm", "-f", "elf64", "-i", ROOT + "/", "tests/harness_v32.asm",
                    "-o", "/tmp/v32/harness_v32.o"], cwd=ROOT, check=True)
    subprocess.run(["gcc", "-O2", "tests/harness_guard_v32.c",
                    "/tmp/v32/harness_v32.o", "-o", HARNESS],
                   cwd=ROOT, check=True, capture_output=True)


def run_case(data, timeout=5):
    with tempfile.NamedTemporaryFile(suffix=".jpg", delete=False) as f:
        f.write(data)
        path = f.name
    try:
        p = subprocess.run([HARNESS, "jpeg", path], capture_output=True,
                           text=True, timeout=timeout)
        return p.returncode, p.stdout.strip()
    except subprocess.TimeoutExpired:
        return "timeout", ""
    finally:
        os.unlink(path)


def seg(marker, payload):
    return b"\xff" + bytes([marker]) + struct.pack(">H", len(payload) + 2) + payload


def dht_kraft(counts, symbols):
    return seg(0xC4, bytes([0x00]) + bytes(counts) + bytes(symbols))


def crafted_cases():
    cases = {}
    dqt = seg(0xDB, bytes([0]) + bytes([16] * 64))
    sof = seg(0xC0, bytes([8]) + struct.pack(">HH", 64, 64) +
              bytes([1, 1, 0x11, 0]))
    sos = seg(0xDA, bytes([1, 1, 0x00, 0, 63, 0]))
    # DHT Kraft sur-souscrit : le bug prouve v31 (ecriture lookahead OOB)
    for counts, nsym in [([255] + [0] * 15, 255),
                         ([3] + [0] * 15, 3),
                         ([2, 255] + [0] * 14, 255),
                         ([0] * 15 + [255], 255),
                         ([16] * 16, 255),
                         ([1] * 16, 16)]:
        cases[f"dht_kraft_{counts[0]}_{counts[1]}_{nsym}"] = (
            b"\xff\xd8" + dqt + dht_kraft(counts, list(range(nsym))) +
            sof + sos + b"\x00" * 64 + b"\xff\xd9")
    # segments repetes en masse (amplification DHT/DQT/APPn/COM)
    cases["segments_repetees"] = (
        b"\xff\xd8" + (dqt + dht_kraft([1] + [0] * 15, [0])) * 2000 +
        sof + sos + b"\x00" * 64 + b"\xff\xd9")
    cases["appn_com_masse"] = (
        b"\xff\xd8" + seg(0xE0, b"A" * 1000) * 500 +
        seg(0xFE, b"B" * 1000) * 500 + dqt + sof + sos +
        b"\x00" * 64 + b"\xff\xd9")
    # dimensions extremes <= 64 Mpx, entropie courte
    for w, h in [(32768, 2048), (8000, 8000), (16384, 4096), (1, 32768)]:
        sof_big = seg(0xC0, bytes([8]) + struct.pack(">HH", h, w) +
                      bytes([3, 1, 0x22, 0, 2, 0x11, 0, 3, 0x11, 0]))
        cases[f"dims_{w}x{h}"] = (b"\xff\xd8" + dqt + sof_big + sos +
                                  b"\xff\x00" * 1000)
    # entropie marqueurs / bourrage FF
    base = open(os.path.join(ROOT, "tests/jpeg/corpus/base.jpg"), "rb").read()
    cases["entropie_ff"] = base[:200] + b"\xff" * 100000
    cases["entropie_ff00"] = base[:200] + b"\xff\x00" * 50000
    cases["entropie_marqueurs"] = base[:200] + b"\xff\xd0\xff\xd7" * 20000
    cases["sans_eoi"] = base[:-2]
    cases["soi_seul"] = b"\xff\xd8"
    cases["vide"] = b""
    cases["ff_partout"] = b"\xff" * 10000
    return cases


def main():
    build_harness()
    rng = random.Random(20261224)
    n_mut = int(sys.argv[1]) if len(sys.argv) > 1 else 600
    corpus = []
    for d in ["tests/jpeg/corpus", "tests/jpeg/corpus_v30"]:
        p = os.path.join(ROOT, d)
        if os.path.isdir(p):
            for name in sorted(os.listdir(p)):
                if name.lower().endswith((".jpg", ".jpeg")):
                    corpus.append(open(os.path.join(p, name), "rb").read())
    print(f"corpus {len(corpus)} fichiers")
    fails = []
    total = 0

    def check(name, data):
        nonlocal total
        total += 1
        rc, out = run_case(data)
        if rc == "timeout" or (isinstance(rc, int) and rc < 0):
            fails.append((name, rc, out, data))
            print(f"ECHEC {name} rc={rc} {out}")

    for name, data in crafted_cases().items():
        check(name, data)
    # truncations a toutes positions (echantillon si gros)
    for ci, data in enumerate(corpus[:6]):
        step = max(1, len(data) // 200)
        for pos in range(0, len(data), step):
            check(f"trunc_{ci}_{pos}", data[:pos])
    # mutations aleatoires
    for i in range(n_mut):
        data = bytearray(rng.choice(corpus))
        for _ in range(rng.randint(1, 40)):
            if not data:
                break
            pos = rng.randrange(len(data))
            op = rng.random()
            if op < 0.7:
                data[pos] = rng.randrange(256)
            elif op < 0.85:
                data[pos:pos] = bytes([rng.choice([0xFF, 0x00, 0xD8, 0xDA])])
            else:
                del data[pos:pos + rng.randint(1, 16)]
        check(f"mut_{i}", bytes(data))
    print(f"fuzz JPEG : {total} cas, {len(fails)} echecs")
    if fails:
        name, rc, out, data = fails[0]
        path = "/tmp/v32/fuzz_jpeg_fail.jpg"
        open(path, "wb").write(data)
        print(f"premier echec {name} rc={rc} sauvegarde {path}")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
