#!/usr/bin/env python3
"""Budget dur v32 tous decodeurs : fichier valide + budget minuscule
preset -> rc=0 detail sous-code 33 (placeholder raison=3), jamais
crash/timeout. Deadline rdtsc depassee -> idem. AVIF parse code 33
(budget interne, fichier a boites repetees). GIF palette tronquee
guard. Usage : python3 tests/test_budget_v32.py
"""
import os
import struct
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HARNESS = "/tmp/v32/harness_guard_v32"
FAILS = []


def build():
    os.makedirs("/tmp/v32", exist_ok=True)
    subprocess.run(["nasm", "-f", "elf64", "-i", ROOT + "/",
                    "tests/harness_v32.asm", "-o", "/tmp/v32/harness_v32.o"],
                   cwd=ROOT, check=True)
    subprocess.run(["gcc", "-O2", "tests/harness_guard_v32.c",
                    "/tmp/v32/harness_v32.o", "-o", HARNESS],
                   cwd=ROOT, check=True, capture_output=True)


def run(fmt, path, budget=None, past=False, timeout=10):
    cmd = [HARNESS, fmt, path]
    if budget is not None:
        cmd.append(str(budget))
        if past:
            cmd.append("1")
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)
        return p.returncode, p.stdout.strip()
    except subprocess.TimeoutExpired:
        return "timeout", ""


def check(name, cond, detail=""):
    print(("OK  " if cond else "ECHEC ") + name + (" " + detail if detail else ""))
    if not cond:
        FAILS.append(name)


def tmp(data, suffix):
    f = tempfile.NamedTemporaryFile(suffix=suffix, delete=False)
    f.write(data)
    f.close()
    return f.name


def main():
    build()
    valid = [
        ("jpeg", "tests/jpeg/corpus/base.jpg"),
        ("png", "tests/png/corpus/capture_rgb_1080x1920.png"),
        ("gif", "tests/work/big.gif"),
        ("webp", "tests/webp/corpus_classif/lossless.webp"),
        ("svg", "tests/svg/corpus/colors.svg"),
    ]
    for fmt, rel in valid:
        path = os.path.join(ROOT, rel)
        rc, out = run(fmt, path)
        check(f"{fmt} valide rc=1", rc == 0 and "rc=1" in out, out)
        rc, out = run(fmt, path, budget=1000)
        check(f"{fmt} budget minuscule detail33",
              "rc=0" in out and "detail_low=33" in out, out)
        rc, out = run(fmt, path, budget=1100000, past=True)
        check(f"{fmt} deadline depassee detail33",
              "rc=0" in out and "detail_low=33" in out, out)

    # AVIF : boites free repetees -> budget parse code 33
    def box(typ, payload):
        return struct.pack(">I", len(payload) + 8) + typ + payload
    ftyp = box(b"ftyp", b"avif" + struct.pack(">I", 0) + b"avif")
    infe = box(b"infe", bytes([2, 0, 0, 0]) + struct.pack(">HH", 1, 0) + b"av01")
    iinf = box(b"iinf", b"\x00" * 6 + infe * 30000)
    pitm = box(b"pitm", b"\x00" * 4 + struct.pack(">H", 1))
    meta = box(b"meta", b"\x00" * 4 + pitm + iinf)
    avif = ftyp + meta
    path = tmp(avif, ".avif")
    rc, out = run("avif", path)
    check("avif boites repetees code33", "code=33" in out, out)
    os.unlink(path)
    rc, out = run("avif", os.path.join(ROOT, "tests/avif/corpus/real_127x63_420.avif"))
    check("avif valide code0", "code=0" in out, out)

    # GIF palette globale tronquee : lecture hors fichier avant v32
    gif = b"GIF89a" + struct.pack("<HH", 64, 64) + bytes([0xF7, 0, 0]) + b"\x00" * 30
    path = tmp(gif, ".gif")
    rc, out = run("gif", path)
    check("gif palette tronquee sans crash", isinstance(rc, int) and rc >= 0, out)
    os.unlink(path)

    # JPEG DHT Kraft sur-souscrit : detail 22, pas de crash guard
    def seg(m, payload):
        return b"\xff" + bytes([m]) + struct.pack(">H", len(payload) + 2) + payload
    jpg = (b"\xff\xd8" + seg(0xDB, bytes([0]) + bytes([16] * 64)) +
           seg(0xC4, bytes([0, 255] + [0] * 15) + bytes(range(255))) +
           seg(0xC0, bytes([8]) + struct.pack(">HH", 64, 64) +
               bytes([1, 1, 0x11, 0])) +
           seg(0xDA, bytes([1, 1, 0, 0, 63, 0])) + b"\x00" * 64 + b"\xff\xd9")
    path = tmp(jpg, ".jpg")
    rc, out = run("jpeg", path)
    check("jpeg DHT Kraft detail22 sans crash",
          "rc=0" in out and "detail_low=22" in out, out)
    os.unlink(path)

    print(f"budget v32 : {len(FAILS)} echecs")
    return 1 if FAILS else 0


if __name__ == "__main__":
    sys.exit(main())
