#!/usr/bin/env python3
"""v33 regression: crash v32 offset 0x5682 (DecodeNativeAll.svgscan).

Cause: ReadFile/WriteFile write a DWORD byte count. Six sites read the
stack slot back as a qword without zeroing it first; a dirty high dword
left by earlier calls made the head length astronomical and the SVG
signature scan read past the file buffer allocation (rcx=0x3E00000,
fault at buffer+62MiB on a .webp file, before any WebP decoding).

Checks:
1. Static: every ReadFile/WriteFile byte-count slot in main.asm whose
   value is read back is zeroed (qword) before the call.
2. Simulation with a guard page: old logic (qword read, dirty high
   dword) segfaults; new logic (zero + dword read + clamp 32) scans
   at most 32 bytes.
3. WebP fuzz: truncations + bit flips of corpus_classif, decoder run
   with input/pix/work buffers flush against PROT_NONE guard pages,
   timeout per case, no crash allowed.
"""
import os, random, re, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)

def static_check():
    src = open(os.path.join(ROOT, "main.asm")).read().splitlines()
    bad = []
    for i, line in enumerate(src):
        m = re.search(r"lea r9,\[rbp-(\d+)\]", line)
        if not m:
            continue
        window = "\n".join(src[i:i + 6])
        if "call ReadFile" not in window and "call WriteFile" not in window:
            continue
        slot = m.group(1)
        before = "\n".join(src[max(0, i - 3):i])
        after = "\n".join(src[i:i + 14])
        read_back = re.search(rf"\[rbp-{slot}\]", after.split("call", 1)[-1])
        if read_back and f"mov qword [rbp-{slot}],0" not in before:
            bad.append((i + 1, slot))
    assert not bad, f"byte-count slots not zeroed before Read/WriteFile: {bad}"
    print("static: all ReadFile/WriteFile byte-count slots zeroed")

SIM_C = r"""
#include <sys/mman.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
int main(int argc, char **argv) {
    /* 64KiB buffer flush against a guard page, like the file buffer */
    char *base = mmap(0, 65536 + 4096, PROT_READ|PROT_WRITE,
                      MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
    mprotect(base + 65536, 4096, PROT_NONE);
    memcpy(base, "RIFF\x24\x00\x00\x00WEBPVP8L", 16);
    uint64_t slot;
    if (argv[1][0] == 'o') {           /* old v32 logic */
        slot = 0xDEADBEEF00000000ULL;  /* dirty stack high dword */
        *(uint32_t *)&slot = 32;       /* ReadFile writes DWORD only */
        uint64_t head = slot;          /* qword read back */
        for (uint64_t i = 0; i < head; i++)
            if (base[i] == '<') return 2;
        return 3;
    } else {                            /* new v33 logic */
        slot = 0;                       /* zeroed before the call */
        *(uint32_t *)&slot = 32;
        uint64_t head = (uint32_t)slot; /* dword read, zero-extended */
        if (head > 32) head = 32;       /* defensive clamp */
        for (uint64_t i = 0; i < head; i++)
            if (base[i] == '<') return 2;
        printf("scanned %llu bytes, no '<', clean\n",
               (unsigned long long)head);
        return 0;
    }
}
"""

def sim_check(tmp):
    c = os.path.join(tmp, "sim.c"); exe = os.path.join(tmp, "sim")
    open(c, "w").write(SIM_C)
    subprocess.run(["gcc", "-O2", c, "-o", exe], check=True)
    old = subprocess.run([exe, "old"], capture_output=True)
    assert old.returncode == -11, f"old logic should segfault, got {old.returncode}"
    new = subprocess.run([exe, "new"], capture_output=True, text=True)
    assert new.returncode == 0, new
    print("simulation: old logic SIGSEGV on guard page, new logic clean")

GUARD_C = r"""
#include <sys/mman.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct { uint32_t srcW,srcH,outW,outH; void*outPtr; void*workPtr;
  uint64_t workSize; uint32_t scale,fmt; uint64_t outCap,workNeeded;
  uint32_t detail; uint32_t reserved[15]; } Info;
__attribute__((ms_abi)) int DecodeWebpNative(const void*,uint64_t,uint32_t,Info*);
static void *guard_alloc(size_t n) {
    size_t page = 4096, total = ((n + page - 1) / page) * page;
    char *b = mmap(0, total + page, PROT_READ|PROT_WRITE,
                   MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
    if (b == MAP_FAILED) exit(9);
    mprotect(b + total, page, PROT_NONE);
    return b + total - n;               /* flush against guard */
}
int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "rb"); if (!f) return 9;
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *buf = guard_alloc(len > 0 ? len : 1);
    if (len > 0 && fread(buf, 1, len, f) != (size_t)len) return 9;
    fclose(f);
    uint64_t pixCap = 1 << 20, workCap = 1 << 20;
    for (int i = 0; i < 8; i++) {
        Info info; memset(&info, 0, sizeof info);
        info.outPtr = guard_alloc(pixCap);
        info.workPtr = guard_alloc(workCap);
        info.workSize = workCap; info.outCap = pixCap;
        int rc = DecodeWebpNative(buf, len, 160, &info);
        if (rc == 2) { pixCap = (uint64_t)info.outW * info.outH * 4;
                       if (!pixCap || pixCap > (64ull<<20)) return 0; continue; }
        if (rc == 3) { workCap = info.workNeeded;
                       if (!workCap || workCap > (64ull<<20)) return 0; continue; }
        printf("rc=%d detail=%u\n", rc, info.detail);
        return 0;
    }
    return 0;
}
"""

def webp_fuzz(tmp):
    wdir = os.path.join(HERE, "webp")
    subprocess.run(["nasm", "-f", "elf64", "harness.asm", "-o",
                    os.path.join(tmp, "harness.o")], cwd=wdir, check=True)
    c = os.path.join(tmp, "guard.c"); exe = os.path.join(tmp, "guard")
    open(c, "w").write(GUARD_C)
    subprocess.run(["gcc", "-O2", c, os.path.join(tmp, "harness.o"),
                    "-o", exe], check=True)
    corpus = []
    cdir = os.path.join(wdir, "corpus_classif")
    for name in sorted(os.listdir(cdir)):
        if name.endswith(".webp"):
            corpus.append(open(os.path.join(cdir, name), "rb").read())
    assert corpus
    rng = random.Random(33)
    cases = []
    for data in corpus:                     # every truncation step
        for cut in range(0, len(data), max(1, len(data) // 40)):
            cases.append(data[:cut])
        cases.append(data)
    for _ in range(600):                    # bit flips / byte sets
        data = bytearray(rng.choice(corpus))
        for _ in range(rng.randint(1, 8)):
            if data:
                data[rng.randrange(len(data))] = rng.randrange(256)
        cases.append(bytes(data))
    path = os.path.join(tmp, "case.webp")
    for idx, data in enumerate(cases):
        open(path, "wb").write(data)
        r = subprocess.run([exe, path], capture_output=True, timeout=10)
        assert r.returncode == 0, \
            f"case {idx} len={len(data)} rc={r.returncode} {r.stdout!r}"
    print(f"webp fuzz guard: {len(cases)} cases, 0 crash, 0 timeout")

if __name__ == "__main__":
    static_check()
    with tempfile.TemporaryDirectory() as tmp:
        sim_check(tmp)
        webp_fuzz(tmp)
    print("OK v33 dword out-param regression")
