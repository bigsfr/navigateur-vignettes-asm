#!/usr/bin/env python3
"""Tests chantier JXL B : decodeur Modular (jxl_modular.inc).

Construit un harnais Linux ELF64 qui inclut le meme NASM Win64
(convention ms_abi cote C), decode le corpus
tests/jxl/corpus_modular/ (genere par ffmpeg/libjxl, -distance 0
-modular 1 ; oracle .bgra = ffmpeg -pix_fmt bgra -f rawvideo),
compare MAE/max, verifie l'assemblage win64, les capacites
outCap/work, puis fuzz mutations/troncatures deterministes avec
buffers colles a des pages PROT_NONE (tout acces hors bornes =
signal, donc echec du test).

Usage : python3 tests/jxl/test_modular.py [--quick] [--fuzz N]
Sortie : lignes PASS/FAIL, code retour non nul si echec.
Les cas *_refus du manifeste sont des limites connues : le test
exige un refus propre (code/detail exacts), pas un decodage.
"""
import json
import os
import random
import struct
import subprocess
import sys
import tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
INC = os.path.join(ROOT, "jxl_modular.inc")
CORPUS = os.path.join(ROOT, "tests", "jxl", "corpus_modular")
QUICK = "--quick" in sys.argv
FUZZ_N = 120 if QUICK else 600
if "--fuzz" in sys.argv:
    FUZZ_N = int(sys.argv[sys.argv.index("--fuzz") + 1])

FAILURES = []
PASSES = 0


def check(name, cond, detail=""):
    global PASSES
    if cond:
        PASSES += 1
        print(f"PASS {name}")
    else:
        FAILURES.append(name)
        print(f"FAIL {name} {detail}")


HARNESS_ASM = """BITS 64
default rel
section .text
global JxlModularDecode
%include "jxl_modular.inc"
section .note.GNU-stack noalloc noexec nowrite progbits
"""

HARNESS_C = r"""
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/mman.h>
#include <unistd.h>
#define MS __attribute__((ms_abi))
extern MS int JxlModularDecode(const uint8_t*, uint64_t, uint8_t*, uint8_t*);

/* buffer dont la fin est collee a une page PROT_NONE */
static uint8_t *guard_alloc(size_t cap, size_t used) {
    long ps = sysconf(_SC_PAGESIZE);
    size_t total = ((cap + ps - 1) / ps) * ps;
    if (!total) total = ps;
    uint8_t *base = mmap(NULL, total + ps, PROT_READ|PROT_WRITE,
                         MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
    if (base == MAP_FAILED) { perror("mmap"); exit(2); }
    mprotect(base + total, ps, PROT_NONE);
    return base + total - used;
}
static uint8_t *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(2); }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *buf = guard_alloc(n ? n : 1, n);
    if (n && fread(buf, 1, n, f) != (size_t)n) { perror("fread"); exit(2); }
    fclose(f); *len = n; return buf;
}
/* usage: harness IN OUT [OUTCAP WORKSIZE]
   OUT = int64 ret + info[128] + BGRA si ret==1 */
int main(int argc, char **argv) {
    if (argc < 3) return 2;
    size_t len; uint8_t *buf = read_file(argv[1], &len);
    uint64_t outcap = argc > 3 ? strtoull(argv[3], 0, 10) : (64ull<<20);
    uint64_t worksize = argc > 4 ? strtoull(argv[4], 0, 10) : (256ull<<20);
    uint8_t *out = guard_alloc(outcap ? outcap : 1, outcap);
    uint8_t *work = guard_alloc(worksize ? worksize : 1, worksize);
    static uint8_t info[128];
    memset(info, 0, sizeof info);
    memcpy(info + 16, &outcap, 8);
    memcpy(info + 24, &work, 8);
    memcpy(info + 32, &worksize, 8);
    int ret = JxlModularDecode(buf, len, out, info);
    FILE *f = fopen(argv[2], "wb");
    if (!f) { perror(argv[2]); return 2; }
    int64_t r = ret; fwrite(&r, 8, 1, f); fwrite(info, 128, 1, f);
    if (ret == 1) {
        uint32_t w, h; memcpy(&w, info, 4); memcpy(&h, info + 4, 4);
        uint64_t n = (uint64_t)w * h * 4;
        if (n > outcap) n = outcap;
        fwrite(out, 1, n, f);
    }
    fclose(f);
    return 0;
}
"""


def build_harness(tmp):
    asm = os.path.join(tmp, "harness_modular.asm")
    c = os.path.join(tmp, "harness_modular.c")
    obj = os.path.join(tmp, "harness_modular.o")
    exe = os.path.join(tmp, "harness_modular")
    with open(asm, "w") as f:
        f.write(HARNESS_ASM)
    with open(c, "w") as f:
        f.write(HARNESS_C)
    subprocess.run(["nasm", "-f", "elf64", "-I", ROOT + os.sep,
                    "-o", obj, asm], check=True)
    subprocess.run(["gcc", "-O2", "-o", exe, c, obj], check=True)
    return exe


def run_decode(exe, tmp, data, outcap=None, worksize=None, timeout=10):
    inp = os.path.join(tmp, "in.jxl")
    outp = os.path.join(tmp, "out.bin")
    with open(inp, "wb") as f:
        f.write(data)
    cmd = [exe, inp, outp]
    if outcap is not None:
        cmd += [str(outcap), str(worksize)]
    r = subprocess.run(cmd, timeout=timeout,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if r.returncode != 0 or not os.path.exists(outp):
        return None, r.returncode
    d = open(outp, "rb").read()
    if len(d) < 136:
        return None, r.returncode
    ret = struct.unpack("<q", d[:8])[0]
    info = d[8:136]
    fields = {
        "ret": ret,
        "width": struct.unpack("<I", info[0:4])[0],
        "height": struct.unpack("<I", info[4:8])[0],
        "work_needed": struct.unpack("<Q", info[40:48])[0],
        "detail": struct.unpack("<I", info[48:52])[0],
        "channels": struct.unpack("<I", info[52:56])[0],
        "bit_depth": struct.unpack("<I", info[56:60])[0],
        "extra": struct.unpack("<I", info[60:64])[0],
        "groups_x": struct.unpack("<I", info[64:68])[0],
        "groups_y": struct.unpack("<I", info[68:72])[0],
        "flags": struct.unpack("<I", info[72:76])[0],
        "leaves": struct.unpack("<I", info[76:80])[0],
        "coded_channels": struct.unpack("<I", info[80:84])[0],
        "transforms": struct.unpack("<I", info[84:88])[0],
        "group_dim": struct.unpack("<I", info[88:92])[0],
        "colour_space": struct.unpack("<I", info[92:96])[0],
        "alpha": struct.unpack("<I", info[96:100])[0],
        "bgra": d[136:],
    }
    return fields, 0


def main():
    manifest = json.load(open(os.path.join(CORPUS, "manifest.json")))
    with tempfile.TemporaryDirectory(prefix="jxlmod-test-") as tmp:
        # assemblage win64 du fichier livre, tel quel
        obj = os.path.join(tmp, "jxl_modular_win64.obj")
        r = subprocess.run(["nasm", "-f", "win64", "-o", obj, INC],
                           capture_output=True, text=True)
        check("win64-assembly", r.returncode == 0 and os.path.getsize(obj) > 0,
              r.stderr.strip()[:200])

        exe = build_harness(tmp)
        check("elf64-harness-build", os.path.exists(exe))

        decoded = refused = 0
        for case in manifest:
            data = open(os.path.join(CORPUS, case["file"]), "rb").read()
            got, rc = run_decode(exe, tmp, data)
            if got is None:
                check(case["name"], False, f"harness rc={rc}")
                continue
            ok = (got["ret"] == case["expected_ret"]
                  and got["detail"] == case["expected_detail"]
                  and got["width"] == case["width"]
                  and got["height"] == case["height"])
            detail = (f"ret={got['ret']} detail={got['detail']} "
                      f"{got['width']}x{got['height']} "
                      f"flags={got['flags']} leaves={got['leaves']} "
                      f"groups={got['groups_x']}x{got['groups_y']}")
            if case["expected_ret"] == 1:
                oracle = open(os.path.join(CORPUS, case["oracle"]),
                              "rb").read()
                if len(got["bgra"]) != len(oracle):
                    ok = False
                    detail += f" bgra {len(got['bgra'])}!={len(oracle)}"
                else:
                    mae = (sum(abs(a - b) for a, b
                               in zip(got["bgra"], oracle)) / len(oracle))
                    maxe = max(abs(a - b) for a, b
                               in zip(got["bgra"], oracle))
                    detail += f" MAE={mae} max={maxe}"
                    ok = ok and mae == 0.0 and maxe == 0
                decoded += 1
            else:
                refused += 1
            check(case["name"], ok, detail)
        print(f"corpus: {decoded} decodes pixel-exacts attendus, "
              f"{refused} refus propres connus")

        # capacites : outCap trop petit -> 2 ; work trop petit -> 3
        # puis relance avec workNeeded -> 1 pixel-exact
        case = next(c for c in manifest if c["name"] == "rgb64_e6")
        data = open(os.path.join(CORPUS, case["file"]), "rb").read()
        oracle = open(os.path.join(CORPUS, case["oracle"]), "rb").read()
        got, _ = run_decode(exe, tmp, data, outcap=16,
                            worksize=256 << 20)
        check("outcap-insuffisant-ret2",
              got is not None and got["ret"] == 2
              and got["width"] == case["width"], str(got and got["ret"]))
        got, _ = run_decode(exe, tmp, data, outcap=len(oracle),
                            worksize=65536)
        need = got["work_needed"] if got else 0
        check("work-insuffisant-ret3",
              got is not None and got["ret"] == 3 and need > 65536,
              f"ret={got and got['ret']} need={need}")
        got2 = None
        for _ in range(16):  # workNeeded croissant a chaque relance
            got2, _ = run_decode(exe, tmp, data, outcap=len(oracle),
                                 worksize=need)
            if got2 is None or got2["ret"] != 3:
                break
            if got2["work_needed"] <= need:
                break
            need = got2["work_needed"]
        check("work-relance-pixel-exact",
              got2 is not None and got2["ret"] == 1
              and got2["bgra"] == oracle,
              f"ret={got2 and got2['ret']} need={need}")

        # entrees degeneres : refus propre, jamais de signal
        for name, data in [("vide", b""), ("signature-seule", b"\xff\x0a"),
                           ("conteneur-isobmff",
                            b"\x00\x00\x00\x0cJXL \r\n\x87\n"),
                           ("zeros", bytes(256)),
                           ("ff", b"\xff" * 256)]:
            got, rc = run_decode(exe, tmp, data)
            check(f"degenere-{name}",
                  got is not None and got["ret"] in (0, 4),
                  f"rc={rc} ret={got and got['ret']}")

        # fuzz mutations/troncatures deterministes, guard-pages
        rng = random.Random(20261225)
        seeds = [c for c in manifest if c["expected_ret"] == 1
                 and os.path.getsize(os.path.join(CORPUS, c["file"])) < 20000]
        bad = 0
        rets = {}
        for i in range(FUZZ_N):
            case = seeds[rng.randrange(len(seeds))]
            data = bytearray(open(os.path.join(CORPUS, case["file"]),
                                  "rb").read())
            mode = rng.randrange(3)
            if mode == 0 and len(data) > 4:      # troncature
                data = data[:rng.randrange(2, len(data))]
            elif mode == 1:                       # mutations octets
                for _ in range(rng.randrange(1, 9)):
                    data[rng.randrange(len(data))] = rng.randrange(256)
            else:                                 # mutations bits
                for _ in range(rng.randrange(1, 33)):
                    p = rng.randrange(len(data) * 8)
                    data[p // 8] ^= 1 << (p % 8)
            try:
                got, rc = run_decode(exe, tmp, bytes(data), timeout=5)
            except subprocess.TimeoutExpired:
                bad += 1
                print(f"FAIL fuzz-{i} timeout {case['name']}")
                continue
            if got is None or got["ret"] not in (0, 1, 2, 3, 4):
                bad += 1
                print(f"FAIL fuzz-{i} rc={rc} {case['name']} mode={mode}")
            else:
                rets[got["ret"]] = rets.get(got["ret"], 0) + 1
        check(f"fuzz-{FUZZ_N}-mutations", bad == 0,
              f"{bad} mauvais, rets={rets}")
        print(f"fuzz: {FUZZ_N} cas, rets={rets}")

    print(f"{PASSES} PASS, {len(FAILURES)} FAIL")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
