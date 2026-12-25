#!/usr/bin/env python3
"""Tests v56 : wrapper DecodeJxlNative integre (jxl.inc + conteneur +
Modular, ABI projet info128). Corpus Modular pixel-exact via le wrapper,
conteneur jxlc/jxlp synthetique autour d'un codestream Modular prouve,
refus propres VarDCT/animation/16 bits (retour 4, detail 71|ctx<<8),
sample.jxl reel si present, capacites outCap/work, fuzz guard-pages,
controles statiques main.asm (v56, cache 52, entropy/vardct non lies).

Usage : python3 tests/jxl/test_v56.py [--fuzz N]
"""
import json
import os
import random
import struct
import subprocess
import sys
import tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
CORPUS_MOD = os.path.join(ROOT, "tests", "jxl", "corpus_modular")
CORPUS = os.path.join(ROOT, "tests", "jxl", "corpus")
FUZZ_N = 600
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
%define INF_SRCW 0
%define INF_SRCH 4
%define INF_OUTW 8
%define INF_OUTH 12
%define INF_OUTPTR 16
%define INF_WORKPTR 24
%define INF_WORKSIZE 32
%define INF_SCALE 40
%define INF_FMT 44
%define INF_OUTCAP 48
%define INF_WORKNEED 56
%define INF_DETAIL 64
%define INF_BUDGET 72
%define INF_DEADLINE 80
%define INF_DIAG0 88
%define INF_DIAG1 96
%define BUDGET_UNITS 300000000
%define BUDGET_TICKS 10000000000
section .text
global DecodeJxlNative
; BudgetInit/BudgetCharge : copies conformes decoders.inc
BudgetInit:
    cmp qword [rcx+INF_BUDGET],0
    jne .done
    push rcx
    push rdx
    mov qword [rcx+INF_BUDGET],BUDGET_UNITS
    rdtsc
    shl rdx,32
    or rax,rdx
    mov rdx,BUDGET_TICKS
    add rax,rdx
    mov rcx,[rsp+8]
    mov [rcx+INF_DEADLINE],rax
    pop rdx
    pop rcx
.done:
    ret
BudgetCharge:
    push rcx
    push rdx
    push r8
    push r9
    mov rax,[rcx+INF_BUDGET]
    mov r8,rax
    sub rax,rdx
    mov [rcx+INF_BUDGET],rax
    test rax,rax
    js .over
    mov r9,rax
    shr r8,20
    shr r9,20
    cmp r8,r9
    je .ok
    cmp qword [rcx+INF_DEADLINE],0
    je .ok
    mov r8,rcx
    rdtsc
    shl rdx,32
    or rax,rdx
    cmp rax,[r8+INF_DEADLINE]
    jae .over2
.ok:
    mov eax,1
    pop r9
    pop r8
    pop rdx
    pop rcx
    ret
.over2:
    mov rcx,r8
.over:
    mov byte [rcx+INF_DETAIL],33
    xor eax,eax
    pop r9
    pop r8
    pop rdx
    pop rcx
    ret
%include "jxl_container.inc"
%include "jxl_modular.inc"
%include "jxl.inc"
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
extern MS int DecodeJxlNative(const uint8_t*, uint64_t, uint32_t, uint8_t*);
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
   OUT = int64 ret + info128 projet + BGRA si ret==1 */
int main(int argc, char **argv) {
    if (argc < 3) return 2;
    size_t len; uint8_t *buf = read_file(argv[1], &len);
    uint64_t outcap = argc > 3 ? strtoull(argv[3], 0, 10) : (64ull<<20);
    uint64_t worksize = argc > 4 ? strtoull(argv[4], 0, 10) : (256ull<<20);
    uint8_t *out = guard_alloc(outcap ? outcap : 1, outcap);
    uint8_t *work = guard_alloc(worksize ? worksize : 1, worksize);
    static uint8_t info[128];
    memset(info, 0, sizeof info);
    memcpy(info + 16, &out, 8);
    memcpy(info + 24, &work, 8);
    memcpy(info + 32, &worksize, 8);
    memcpy(info + 48, &outcap, 8);
    int ret = DecodeJxlNative(buf, len, 256, info);
    FILE *f = fopen(argv[2], "wb");
    if (!f) { perror(argv[2]); return 2; }
    int64_t r = ret; fwrite(&r, 8, 1, f); fwrite(info, 128, 1, f);
    if (ret == 1) {
        uint32_t w, h; memcpy(&w, info + 8, 4); memcpy(&h, info + 12, 4);
        uint64_t n = (uint64_t)w * h * 4;
        if (n > outcap) n = outcap;
        fwrite(out, 1, n, f);
    }
    fclose(f);
    return 0;
}
"""


def build_harness(tmp):
    asm = os.path.join(tmp, "harness_v56.asm")
    c = os.path.join(tmp, "harness_v56.c")
    obj = os.path.join(tmp, "harness_v56.o")
    exe = os.path.join(tmp, "harness_v56")
    open(asm, "w").write(HARNESS_ASM)
    open(c, "w").write(HARNESS_C)
    subprocess.run(["nasm", "-f", "elf64", "-I", ROOT + os.sep,
                    "-o", obj, asm], check=True)
    subprocess.run(["gcc", "-O2", "-o", exe, c, obj], check=True)
    # assemblage win64 du meme harnais (wrapper + modules lies)
    wobj = os.path.join(tmp, "harness_v56_win64.obj")
    r = subprocess.run(["nasm", "-f", "win64", "-I", ROOT + os.sep,
                        "-o", wobj, asm], capture_output=True, text=True)
    check("win64-assembly-wrapper", r.returncode == 0
          and os.path.getsize(wobj) > 0, r.stderr.strip()[:200])
    return exe


def run_decode(exe, tmp, data, outcap=None, worksize=None, timeout=10):
    inp = os.path.join(tmp, "in.jxl")
    outp = os.path.join(tmp, "out.bin")
    open(inp, "wb").write(data)
    cmd = [exe, inp, outp]
    if outcap is not None:
        cmd += [str(outcap), str(worksize)]
    try:
        r = subprocess.run(cmd, timeout=timeout,
                           stdout=subprocess.DEVNULL,
                           stderr=subprocess.DEVNULL)
    except subprocess.TimeoutExpired:
        return None, "timeout"
    if r.returncode != 0 or not os.path.exists(outp):
        return None, r.returncode
    d = open(outp, "rb").read()
    if len(d) < 136:
        return None, r.returncode
    info = d[8:136]
    u32 = lambda o: struct.unpack("<I", info[o:o + 4])[0]
    u64 = lambda o: struct.unpack("<Q", info[o:o + 8])[0]
    return {
        "ret": struct.unpack("<q", d[:8])[0],
        "srcw": u32(0), "srch": u32(4), "outw": u32(8), "outh": u32(12),
        "scale": u32(40), "fmt": u32(44), "workneed": u64(56),
        "detail": u32(64), "diag0": u32(88), "diag1": u32(96),
        "bgra": d[136:],
    }, 0


def box(typ, payload):
    return struct.pack(">I", 8 + len(payload)) + typ + payload


def wrap_container(cs, mode):
    sig = b"\x00\x00\x00\x0cJXL \r\n\x87\n"
    ftyp = box(b"ftyp", b"jxl \x00\x00\x00\x00jxl ")
    if mode == "jxlc":
        return sig + ftyp + box(b"jxlc", cs)
    if mode == "jxlp2":
        half = len(cs) // 2
        return (sig + ftyp
                + box(b"jxlp", struct.pack(">I", 0) + cs[:half])
                + box(b"Exif", b"\x00\x00\x00\x00")  # meta entre pieces
                + box(b"jxlp", struct.pack(">I", 0x80000001) + cs[half:]))
    if mode == "jxlp1byte":
        # en-tete decoupe a 1 octet, puis le reste
        return (sig + ftyp
                + box(b"jxlp", struct.pack(">I", 0) + cs[:1])
                + box(b"jxlp", struct.pack(">I", 0x80000001) + cs[1:]))
    raise ValueError(mode)


def main():
    # --- controles statiques integration
    main_asm = open(os.path.join(ROOT, "main.asm")).read()
    check("static-v56", '%define APP_VERSION "v56"' in main_asm
          and "%define RENDER_VERSION 52" in main_asm
          and "cmp dword [rax+16],52" in main_asm)
    check("static-includes-lies",
          '%include "jxl_container.inc"' in main_asm
          and '%include "jxl_modular.inc"' in main_asm
          and '%include "jxl.inc"' in main_asm
          and '%include "jxl_entropy.inc"' not in main_asm
          and '%include "jxl_vardct.inc"' not in main_asm)
    check("static-dispatch-L",
          "DecodeJxlNative" in main_asm
          and "cmp qword [rbp-32],'L'" in main_asm
          and "JxlContainerIsJxl" in main_asm
          and ".jxlnodecoder" not in main_asm)

    manifest = json.load(open(os.path.join(CORPUS_MOD, "manifest.json")))
    with tempfile.TemporaryDirectory(prefix="jxlv56-test-") as tmp:
        exe = build_harness(tmp)
        check("elf64-harness-build", os.path.exists(exe))

        # --- corpus Modular via wrapper integre
        decoded = refused = 0
        for case in manifest:
            data = open(os.path.join(CORPUS_MOD, case["file"]), "rb").read()
            got, rc = run_decode(exe, tmp, data)
            if got is None:
                check("modular-" + case["name"], False, f"harness rc={rc}")
                continue
            exp_detail = (71 if case["expected_ret"] == 1 else
                          71 | ((16 + case["expected_detail"]) << 8))
            ok = (got["ret"] == case["expected_ret"]
                  and got["detail"] == exp_detail
                  and got["srcw"] == case["width"]
                  and got["srch"] == case["height"]
                  and got["fmt"] == ord("L") and got["scale"] == 1)
            detail = (f"ret={got['ret']} detail={got['detail']} "
                      f"src={got['srcw']}x{got['srch']} fmt={got['fmt']}")
            if case["expected_ret"] == 1:
                oracle = open(os.path.join(CORPUS_MOD, case["oracle"]),
                              "rb").read()
                mae = (sum(abs(a - b) for a, b in zip(got["bgra"], oracle))
                       / len(oracle)) if len(got["bgra"]) == len(oracle) else -1
                detail += f" MAE={mae}"
                ok = ok and got["bgra"] == oracle and mae == 0.0 \
                    and got["outw"] == case["width"] \
                    and got["outh"] == case["height"]
                decoded += 1
            else:
                refused += 1
            check("modular-" + case["name"], ok, detail)
        print(f"corpus modular via wrapper: {decoded} pixel-exacts, "
              f"{refused} refus propres connus")

        # --- conteneur Modular pixel-exact (jxlc / jxlp reassemble)
        cs = open(os.path.join(CORPUS_MOD, "rgb64_e7.jxl"), "rb").read()
        oracle = open(os.path.join(CORPUS_MOD, "rgb64_e7.bgra"), "rb").read()
        for mode in ("jxlc", "jxlp2", "jxlp1byte"):
            got, rc = run_decode(exe, tmp, wrap_container(cs, mode))
            check("conteneur-" + mode,
                  got is not None and got["ret"] == 1
                  and got["bgra"] == oracle and got["detail"] == 71
                  and got["srcw"] == 64 and got["srch"] == 48,
                  f"rc={rc} ret={got and got['ret']} "
                  f"detail={got and got['detail']}")

        # --- refus propres retour 4 (raison 7 cote main, voie L)
        for name in ("vardct_xyb_rgb_64x48", "vardct_xyb_gray_64x48",
                     "vardct_xyb_rgba_64x48", "anim_rgb_32x32_4f",
                     "anim_vardct_rgb_64x48_3f", "cont_anim_jxlp",
                     "ll_gray16_17x13", "ll_rgb48_17x13",
                     "ll_rgba64_17x13"):
            data = open(os.path.join(CORPUS, name + ".jxl"), "rb").read()
            got, rc = run_decode(exe, tmp, data)
            check("refus4-" + name,
                  got is not None and got["ret"] == 4
                  and (got["detail"] & 0xFF) == 71
                  and (got["detail"] >> 8) >= 16,
                  f"rc={rc} ret={got and got['ret']} "
                  f"detail={got and got['detail']}")

        # sample.jxl reel de Jerome (VarDCT XYB 320x200) si present
        sample = os.path.expanduser("~/workspace/user/files/sample.jxl")
        if os.path.exists(sample):
            got, rc = run_decode(exe, tmp, open(sample, "rb").read())
            check("sample-jxl-vardct-refus4",
                  got is not None and got["ret"] == 4
                  and got["srcw"] == 320 and got["srch"] == 200
                  and (got["detail"] & 0xFF) == 71,
                  f"rc={rc} ret={got and got['ret']} "
                  f"detail={got and got['detail']} "
                  f"src={got and got['srcw']}x{got and got['srch']}")
        else:
            print("sample.jxl absent : controle reel saute")

        # --- capacites
        got, _ = run_decode(exe, tmp, cs, outcap=16, worksize=256 << 20)
        check("outcap-ret2", got is not None and got["ret"] == 2
              and got["outw"] == 64 and got["outh"] == 48
              and got["detail"] == 71 | ((16 + 18) << 8),
              f"ret={got and got['ret']} detail={got and got['detail']}")
        got, _ = run_decode(exe, tmp, cs, outcap=len(oracle), worksize=65536)
        need = got["workneed"] if got else 0
        check("work-ret3", got is not None and got["ret"] == 3
              and need > 65536
              and got["detail"] == 71 | ((16 + 17) << 8),
              f"ret={got and got['ret']} need={need}")
        got2, tries = None, 0
        while tries < 8:
            tries += 1
            got2, _ = run_decode(exe, tmp, cs, outcap=len(oracle),
                                 worksize=need)
            if got2 is None or got2["ret"] != 3:
                break
            if got2["workneed"] <= need:
                break
            need = got2["workneed"]
        check("work-relance-pixel-exact",
              got2 is not None and got2["ret"] == 1
              and got2["bgra"] == oracle,
              f"ret={got2 and got2['ret']} tries={tries} need={need}")
        # jxlp : le besoin inclut le reassemblage, relance pixel-exacte
        wrapped = wrap_container(cs, "jxlp2")
        got, _ = run_decode(exe, tmp, wrapped, outcap=len(oracle),
                            worksize=65536)
        need = got["workneed"] if got else 0
        got2 = None
        for _ in range(8):
            got2, _ = run_decode(exe, tmp, wrapped, outcap=len(oracle),
                                 worksize=need)
            if got2 is None or got2["ret"] != 3 or got2["workneed"] <= need:
                break
            need = got2["workneed"]
        check("work-jxlp-relance-pixel-exact",
              got2 is not None and got2["ret"] == 1
              and got2["bgra"] == oracle,
              f"ret={got2 and got2['ret']} need={need}")

        # entrees degeneres
        for name, data in [("vide", b""), ("signature-seule", b"\xff\x0a"),
                           ("zeros", bytes(256)), ("ff", b"\xff" * 256),
                           ("conteneur-tronque",
                            b"\x00\x00\x00\x0cJXL \r\n\x87\n")]:
            got, rc = run_decode(exe, tmp, data)
            check("degenere-" + name,
                  got is not None and got["ret"] in (0, 4)
                  and (got["detail"] & 0xFF) in (71, 33),
                  f"rc={rc} ret={got and got['ret']} "
                  f"detail={got and got['detail']}")

        # --- fuzz mutations/troncatures, guard-pages
        rng = random.Random(20261225)
        seeds = [open(os.path.join(CORPUS_MOD, c["file"]), "rb").read()
                 for c in manifest if c["expected_ret"] == 1
                 and os.path.getsize(os.path.join(CORPUS_MOD, c["file"]))
                 < 20000]
        seeds.append(wrap_container(cs, "jxlp2"))
        bad = 0
        rets = {}
        for i in range(FUZZ_N):
            data = bytearray(seeds[rng.randrange(len(seeds))])
            mode = rng.randrange(3)
            if mode == 0 and len(data) > 4:
                data = data[:rng.randrange(2, len(data))]
            elif mode == 1:
                for _ in range(rng.randrange(1, 9)):
                    data[rng.randrange(len(data))] = rng.randrange(256)
            else:
                for _ in range(rng.randrange(1, 33)):
                    p = rng.randrange(len(data) * 8)
                    data[p // 8] ^= 1 << (p % 8)
            got, rc = run_decode(exe, tmp, bytes(data), timeout=5)
            if got is None or got["ret"] not in (0, 1, 2, 3, 4) \
                    or (got["detail"] & 0xFF) not in (71, 33):
                bad += 1
                print(f"FAIL fuzz-{i} rc={rc} "
                      f"ret={got and got['ret']} detail={got and got['detail']}")
            else:
                rets[got["ret"]] = rets.get(got["ret"], 0) + 1
        check(f"fuzz-{FUZZ_N}-mutations", bad == 0,
              f"{bad} mauvais, rets={rets}")
        print(f"fuzz: {FUZZ_N} cas, rets={rets}")

    print(f"{PASSES} PASS, {len(FAILURES)} FAIL")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
