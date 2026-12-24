#!/usr/bin/env python3
"""JPEG turbo : exactitude bit-identique, crafted debordement, cache.

Construit le decodeur du depot (decoders.inc + jpeg-perf-v42.inc +
jpeg-perf-v43.inc) en bibliotheque Linux x86-64 (NASM elf64, ABI
ms_abi comme les autres harnais), genere un corpus Pillow
(baseline/progressif, qualites, sous-echantillonnages, gris, CMYK,
image plate, degrade), des JPEG crafted a quant enorme (16 bits,
coefficients taille 15, accumulation DC, frontiere dequantise
2047/2048/2049) et verifie :
  - rc=1 et hash stable en repetitions (cache builder multi) ;
  - alternance tables Huffman standard/optimisees, hash stable ;
  - avec --base-dir DIR (les trois .inc de la base, ex. extraits de
    main) : sortie bit-identique base/nouveau (rc, dimensions,
    detail, hash BGRA) sur corpus + crafted a 4 tailles de vignette,
    fuzz par mutations, et ratios de temps median A/B entrelaces.

Usage : python3 tests/test_jpeg_turbo.py [--base-dir DIR] [--fuzz N]
Sans --base-dir, seuls les controles de stabilite sont executes.
"""
import argparse, glob, hashlib, os, random, shutil, struct, subprocess
import sys, tempfile
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NASM = os.path.expanduser("~/workspace/tools/nasm/nasm")
if not os.path.exists(NASM):
    NASM = "nasm"

ONE_C = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
typedef struct { uint32_t srcW,srcH,outW,outH; void*outPtr; void*workPtr; uint64_t workSize;
  uint32_t scale,fmt; uint64_t outCap,workNeeded; uint32_t detail; uint32_t reserved[15]; } Info;
__attribute__((ms_abi)) int DecodeJpegNative(const void*,uint64_t,uint32_t,Info*);
int main(int argc,char**argv){
  if(argc<4)return 9;
  FILE*f=fopen(argv[1],"rb"); if(!f)return 9; fseek(f,0,SEEK_END); long len=ftell(f); fseek(f,0,SEEK_SET);
  unsigned char*buf=malloc(len?len:1); if(len&&fread(buf,1,len,f)!=(size_t)len)return 9; fclose(f);
  uint64_t pixCap=8192ULL*8192*4, workCap=512ULL*1024*1024;
  unsigned char*pix=malloc(pixCap),*work=malloc(workCap);
  memset(work,0xA5,64ULL<<20); memset(pix,0x5A,64ULL<<20);
  Info info; memset(&info,0,sizeof info); info.outPtr=pix; info.workPtr=work;
  info.workSize=workCap; info.outCap=pixCap;
  int rc=DecodeJpegNative(buf,len,strtoul(argv[2],0,10),&info);
  printf("rc=%d src=%ux%u out=%ux%u scale=%u detail=%u\n",rc,info.srcW,info.srcH,
         info.outW,info.outH,info.scale,info.detail);
  if(rc==1){FILE*o=fopen(argv[3],"wb"); fwrite(pix,1,(size_t)info.outW*info.outH*4,o); fclose(o);}
  return 0;
}
"""

BENCH_C = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
typedef struct { uint32_t srcW,srcH,outW,outH; void*outPtr; void*workPtr; uint64_t workSize;
  uint32_t scale,fmt; uint64_t outCap,workNeeded; uint32_t detail; uint32_t reserved[15]; } Info;
__attribute__((ms_abi)) int Decode_base(const void*,uint64_t,uint32_t,Info*);
__attribute__((ms_abi)) int Decode_new(const void*,uint64_t,uint32_t,Info*);
typedef __attribute__((ms_abi)) int (*Fn)(const void*,uint64_t,uint32_t,Info*);
static int cmpd(const void*a,const void*b){double x=*(double*)a,y=*(double*)b;return x<y?-1:x>y;}
static unsigned char *pix,*work;
static double run(Fn fn,const unsigned char*buf,long len,uint32_t thumb,uint64_t*hash){
  Info info; memset(&info,0,sizeof info); info.outPtr=pix; info.workPtr=work;
  info.workSize=512ULL*1024*1024; info.outCap=8192ULL*8192*4;
  struct timespec a,b; clock_gettime(CLOCK_MONOTONIC,&a);
  int rc=fn(buf,len,thumb,&info); clock_gettime(CLOCK_MONOTONIC,&b);
  *hash=1469598103934665603ULL;
  if(rc==1){size_t n=(size_t)info.outW*info.outH*4;
    for(size_t i=0;i<n;i++){*hash^=pix[i];*hash*=1099511628211ULL;}}
  return (b.tv_sec-a.tv_sec)*1e3+(b.tv_nsec-a.tv_nsec)/1e6;
}
int main(int argc,char**argv){
  if(argc<4)return 9;
  FILE*f=fopen(argv[1],"rb"); if(!f)return 9; fseek(f,0,SEEK_END); long len=ftell(f); fseek(f,0,SEEK_SET);
  unsigned char*buf=malloc(len?len:1); if(len&&fread(buf,1,len,f)!=(size_t)len)return 9; fclose(f);
  uint32_t thumb=strtoul(argv[2],0,10); int reps=atoi(argv[3]);
  Fn fns[2]={Decode_base,Decode_new}; const char*names[2]={"base","new"};
  pix=malloc(8192ULL*8192*4); work=malloc(512ULL*1024*1024);
  double *t[2]; uint64_t h[2];
  for(int i=0;i<2;i++)t[i]=malloc(sizeof(double)*reps);
  for(int r=-3;r<reps;r++) for(int k=0;k<2;k++){int i=(k+((r+3)%2))%2;
    double ms=run(fns[i],buf,len,thumb,&h[i]); if(r>=0)t[i][r]=ms;}
  for(int i=0;i<2;i++){qsort(t[i],reps,sizeof(double),cmpd);
    printf(" %s_med=%.3f %s_min=%.3f %s_hash=%016lx",names[i],t[i][reps/2],names[i],t[i][0],names[i],(unsigned long)h[i]);}
  printf("\n"); return h[0]==h[1]?0:1;
}
"""

LIB_ASM = ('BITS 64\ndefault rel\nglobal DecodeJpegNative\n'
           '%include "decoders.inc"\n%include "jpeg-perf-v42.inc"\n'
           '%include "jpeg-perf-v43.inc"\n'
           'section .note.GNU-stack noalloc noexec nowrite progbits\n')


def build(srcdir, workdir, name):
    d = os.path.join(workdir, name)
    os.makedirs(d)
    for f in ("decoders.inc", "jpeg-perf-v42.inc", "jpeg-perf-v43.inc"):
        shutil.copy(os.path.join(srcdir, f), d)
    open(os.path.join(d, "lib.asm"), "w").write(LIB_ASM)
    subprocess.run([NASM, "-f", "elf64", "lib.asm", "-o", "lib.o"],
                   cwd=d, check=True)
    subprocess.run(["objcopy", "--redefine-sym",
                    f"DecodeJpegNative=Decode_{name}", "lib.o", "lib_r.o"],
                   cwd=d, check=True)
    return d


def gen_corpus(out):
    import numpy as np
    from PIL import Image, ImageDraw, ImageFilter

    def photo(w, h, seed):
        r = np.random.default_rng(seed)
        img = np.zeros((h, w, 3), dtype=np.float32)
        for octv, amp in [(4, 55), (8, 45), (16, 35), (32, 25),
                          (64, 16), (128, 10), (256, 6)]:
            small = r.normal(0, 1, (max(2, h // octv), max(2, w // octv), 3))
            small = ((small - small.min()) / (np.ptp(small) + 1e-6) * 255)
            up = np.array(Image.fromarray(small.astype(np.uint8))
                          .resize((w, h), Image.BICUBIC), dtype=np.float32)
            img += (up / 255 - 0.5) * amp * 2
        yy, xx = np.mgrid[0:h, 0:w]
        img[:, :, 0] += 90 + 70 * xx / w
        img[:, :, 1] += 85 + 60 * yy / h
        img[:, :, 2] += 110 - 50 * xx / w + 30 * np.sin(xx / w * 6)
        im = Image.fromarray(np.clip(img, 0, 255).astype(np.uint8))
        d = ImageDraw.Draw(im)
        for i in range(60):
            x, y = r.integers(0, w), r.integers(0, h)
            rad = r.integers(10, max(20, w // 8))
            col = tuple(int(v) for v in r.integers(0, 255, 3))
            (d.ellipse if i % 2 else d.rectangle)(
                [x - rad, y - rad // 2, x + rad, y + rad // 2], fill=col)
        for _ in range(200):
            x, y = r.integers(0, w), r.integers(0, h)
            d.line([x, y, x + r.integers(-60, 60), y + r.integers(-60, 60)],
                   fill=tuple(int(v) for v in r.integers(0, 255, 3)), width=2)
        return im.filter(ImageFilter.GaussianBlur(0.6))

    specs = [
        ("base_640x480_q90_420", 640, 480, dict(quality=90, subsampling=2)),
        ("prog_640x480_q90_420", 640, 480, dict(quality=90, subsampling=2, progressive=True)),
        ("base_1024x768_q90_420", 1024, 768, dict(quality=90, subsampling=2)),
        ("prog_1024x768_q90_420", 1024, 768, dict(quality=90, subsampling=2, progressive=True)),
        ("base_1024x768_q75_420", 1024, 768, dict(quality=75, subsampling=2)),
        ("base_1024x768_q98_444", 1024, 768, dict(quality=98, subsampling=0)),
        ("base_2048x1536_q90_420", 2048, 1536, dict(quality=90, subsampling=2)),
        ("prog_2048x1536_q90_420", 2048, 1536, dict(quality=90, subsampling=2, progressive=True)),
        ("base_2048x1536_q90_422", 2048, 1536, dict(quality=90, subsampling=1)),
        ("base_2048x1536_q90_444", 2048, 1536, dict(quality=90, subsampling=0)),
        ("prog_2048x1536_q98_444", 2048, 1536, dict(quality=98, subsampling=0, progressive=True)),
        ("base_2048x1536_q90_411", 2048, 1536, dict(quality=90, subsampling=3)),
        ("gray_2048x1536_q90", 2048, 1536, dict(quality=90, gray=True)),
        ("prog_gray_2048x1536_q90", 2048, 1536, dict(quality=90, gray=True, progressive=True)),
        ("base_4032x3024_q95_420", 4032, 3024, dict(quality=95, subsampling=2)),
        ("prog_4032x3024_q95_420", 4032, 3024, dict(quality=95, subsampling=2, progressive=True)),
        ("flat_1024x768_q95_420", 1024, 768, dict(quality=95, subsampling=2, flat=True)),
        ("cmyk_1024x768_q90", 1024, 768, dict(quality=90, cmyk=True)),
        ("opt_2048_q90", 2048, 1536, dict(quality=90, subsampling=2, optimize=True)),
    ]
    cache, files = {}, []
    for name, w, h, kw in specs:
        gray, flat, cmyk = kw.pop("gray", False), kw.pop("flat", False), kw.pop("cmyk", False)
        if flat:
            x = np.linspace(0, 255, w)[None, :]
            y = np.linspace(0, 255, h)[:, None]
            im = Image.fromarray(np.stack(
                [np.broadcast_to(x, (h, w)), np.broadcast_to(y, (h, w)),
                 (x + y) / 2], -1).astype("uint8"))
        else:
            if (w, h) not in cache:
                cache[(w, h)] = photo(w, h, 1000 + w)
            im = cache[(w, h)]
        if gray:
            im = im.convert("L")
        if cmyk:
            im = im.convert("CMYK")
        p = os.path.join(out, name + ".jpg")
        im.save(p, **kw)
        files.append(p)
    Image.new("RGB", (2048, 1536), (120, 80, 200)).save(
        os.path.join(out, "solid_2048_q90.jpg"), quality=90, subsampling=2)
    files.append(os.path.join(out, "solid_2048_q90.jpg"))
    Image.new("RGB", (2048, 1536), (120, 80, 200)).save(
        os.path.join(out, "solid_prog.jpg"), quality=90, subsampling=2,
        progressive=True)
    files.append(os.path.join(out, "solid_prog.jpg"))
    return files


def gen_crafted(out):
    """JPEG gris crafted : quant enorme, taille 15, frontiere 2048."""
    def seg(m, p):
        return b"\xff" + bytes([m]) + struct.pack(">H", len(p) + 2) + p

    class BW:
        def __init__(self):
            self.out, self.acc, self.n = bytearray(), 0, 0

        def put(self, v, ln):
            if ln == 0:
                return
            self.acc = (self.acc << ln) | (v & ((1 << ln) - 1))
            self.n += ln
            while self.n >= 8:
                b = (self.acc >> (self.n - 8)) & 255
                self.out.append(b)
                if b == 255:
                    self.out.append(0)
                self.n -= 8
            self.acc &= (1 << self.n) - 1 if self.n else 0

        def align(self):
            if self.n:
                self.put((1 << (8 - self.n)) - 1, 8 - self.n)

    DC_SYMS = list(range(16))
    AC_SYMS = [0x00] + list(range(1, 16)) + [0xF0]

    def dht(cls, syms):
        counts = [0] * 16
        counts[7] = len(syms)
        return seg(0xC4, bytes([cls << 4]) + bytes(counts) + bytes(syms))

    def cat(v):
        n, v = 0, abs(v)
        while v:
            v >>= 1
            n += 1
        return n

    def encv(v, n):
        return v if v >= 0 else v + (1 << n) - 1

    def header(w, h, quant, prog):
        o = bytearray(b"\xff\xd8")
        if quant > 255:
            o += seg(0xDB, bytes([0x10]) + b"".join(
                struct.pack(">H", quant) for _ in range(64)))
        else:
            o += seg(0xDB, bytes([0]) + bytes([quant] * 64))
        o += seg(0xC2 if prog else 0xC0,
                 bytes([8]) + struct.pack(">HH", h, w) + bytes([1, 1, 0x11, 0]))
        o += dht(0, DC_SYMS)
        o += dht(1, AC_SYMS)
        return o

    def ac_block(bw, coeffs, eobrun):
        run = 0
        for k in range(1, 64):
            v = coeffs[k]
            if v == 0:
                run += 1
                if run == 16:
                    bw.put(AC_SYMS.index(0xF0), 8)
                    run = 0
                continue
            n = cat(v)
            bw.put(AC_SYMS.index((run << 4) | n), 8)
            bw.put(encv(v, n), n)
            run = 0
        if run:
            bw.put(AC_SYMS.index(0x00), 8)

    def baseline(w, h, quant, blocks):
        o = header(w, h, quant, False)
        o += seg(0xDA, bytes([1, 1, 0, 0, 63, 0]))
        bw, pred = BW(), 0
        for coeffs in blocks:
            d = coeffs[0] - pred
            pred = coeffs[0]
            n = cat(d)
            bw.put(n, 8)
            bw.put(encv(d, n), n)
            ac_block(bw, coeffs, False)
        bw.align()
        return bytes(o + bw.out + b"\xff\xd9")

    def progressive(w, h, quant, blocks):
        o = header(w, h, quant, True)
        o += seg(0xDA, bytes([1, 1, 0, 0, 0, 0]))
        bw, pred = BW(), 0
        for coeffs in blocks:
            d = coeffs[0] - pred
            pred = coeffs[0]
            n = cat(d)
            bw.put(n, 8)
            bw.put(encv(d, n), n)
        bw.align()
        o += bw.out
        o += seg(0xDA, bytes([1, 1, 0, 1, 63, 0]))
        bw = BW()
        for coeffs in blocks:
            ac_block(bw, coeffs, True)
        bw.align()
        return bytes(o + bw.out + b"\xff\xd9")

    rng = random.Random(42)

    def pattern(nb, dc_amp, ac_amp):
        bl = []
        for _ in range(nb):
            coeffs = [0] * 64
            coeffs[0] = rng.choice([-1, 1]) * rng.randrange(dc_amp // 2, dc_amp)
            for k in range(1, 64):
                coeffs[k] = rng.choice([-1, 1]) * rng.randrange(
                    max(1, ac_amp // 2), ac_amp)
            bl.append(coeffs)
        return bl

    cases = {
        "huge_q65535": baseline(64, 64, 65535, pattern(64, 15000, 30000)),
        "huge_q1000": baseline(64, 64, 1000, pattern(64, 2000, 500)),
        "huge_q300": baseline(64, 64, 300, pattern(64, 500, 200)),
        "prog_huge_q65535": progressive(64, 64, 65535, pattern(64, 15000, 30000)),
        "prog_huge_q1000": progressive(64, 64, 1000, pattern(64, 2000, 500)),
        "dc_accum": baseline(64, 64, 100,
                             [[15000 * (b + 1)] + [0] * 63 for b in range(64)]),
    }
    for q in (2047, 2048, 2049):
        bl = []
        for b in range(64):
            coeffs = [0] * 64
            coeffs[0] = 1 if b % 2 else -1
            for k in range(1, 64):
                coeffs[k] = 1 if (k + b) % 3 else -1
            bl.append(coeffs)
        cases[f"bound_q{q}"] = baseline(64, 64, q, bl)
        cases[f"prog_bound_q{q}"] = progressive(64, 64, q, bl)
    files = []
    for name, data in cases.items():
        p = os.path.join(out, name + ".jpg")
        open(p, "wb").write(data)
        files.append(p)
    return files


def run_one(exe, f, thumb, tag, workdir):
    out = os.path.join(workdir, f"out_{tag}.bgra")
    if os.path.exists(out):
        os.unlink(out)
    r = subprocess.run([exe, f, str(thumb), out],
                       capture_output=True, text=True, timeout=30)
    h = hashlib.md5(open(out, "rb").read()).hexdigest() if os.path.exists(out) else ""
    if os.path.exists(out):
        os.unlink(out)
    return r.stdout.strip(), h


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base-dir")
    ap.add_argument("--fuzz", type=int, default=480)
    args = ap.parse_args()
    workdir = tempfile.mkdtemp(prefix="jpeg-turbo-")
    corpus_dir = os.path.join(workdir, "corpus")
    os.makedirs(corpus_dir)
    files = gen_corpus(corpus_dir) + gen_crafted(corpus_dir)
    newdir = build(ROOT, workdir, "new")
    open(os.path.join(workdir, "one.c"), "w").write(ONE_C)
    one_new = os.path.join(workdir, "one_new")
    subprocess.run(["gcc", "-O2", "-o", one_new,
                    os.path.join(workdir, "one.c"),
                    os.path.join(newdir, "lib.o")], check=True)
    bad = 0
    # stabilite : repetitions (cache builder) + alternance de tables
    for f in files:
        ref = run_one(one_new, f, 256, "s", workdir)
        if not ref[0].startswith("rc=1"):
            bad += 1
            print("RC", os.path.basename(f), ref)
        for _ in range(3):
            if run_one(one_new, f, 256, "s", workdir) != ref:
                bad += 1
                print("INSTABLE", os.path.basename(f))
    print(f"stabilite {len(files)} fichiers, erreurs={bad}")
    if not args.base_dir:
        print("sans --base-dir : pas de comparaison A/B")
        return 1 if bad else 0
    basedir = build(args.base_dir, workdir, "base")
    one_base = os.path.join(workdir, "one_base")
    subprocess.run(["gcc", "-O2", "-o", one_base,
                    os.path.join(workdir, "one.c"),
                    os.path.join(basedir, "lib.o")], check=True)

    def check(case):
        idx, f, thumb = case
        a = run_one(one_base, f, thumb, f"{idx}a", workdir)
        b = run_one(one_new, f, thumb, f"{idx}b", workdir)
        return f, thumb, a, b

    cases = [(i, f, t) for i, (f, t) in enumerate(
        [(f, t) for t in (160, 256, 640, 4096) for f in files])]
    with ThreadPoolExecutor(4) as ex:
        for f, t, a, b in ex.map(check, cases):
            if a != b:
                bad += 1
                print("DIFF", t, os.path.basename(f), a, b)
    print(f"corpus+crafted {len(cases)} cas, erreurs cumulees={bad}")
    rng = random.Random(987654)
    seeds = [f for f in files if "1024" in f or "prog" in f]
    fcases = []
    for i in range(args.fuzz):
        data = bytearray(open(rng.choice(seeds), "rb").read())
        mode = rng.randrange(4)
        if mode == 0:
            for _ in range(rng.randrange(1, 20)):
                data[rng.randrange(len(data))] = rng.randrange(256)
        elif mode == 1:
            data = data[:rng.randrange(10, len(data))]
        elif mode == 2:
            for _ in range(rng.randrange(1, 50)):
                data[rng.randrange(len(data))] ^= 1 << rng.randrange(8)
        else:
            a = rng.randrange(len(data))
            data = data[:a] + data[a:a + rng.randrange(1, 200)] + data[a:]
        p = os.path.join(workdir, f"fuzz{i}.jpg")
        open(p, "wb").write(data)
        fcases.append((100000 + i, p, rng.choice([160, 256, 640, 4096])))
    with ThreadPoolExecutor(4) as ex:
        for f, t, a, b in ex.map(check, fcases):
            if a != b:
                bad += 1
                print("DIFF fuzz", f, t, a, b)
    print(f"fuzz {len(fcases)} cas, erreurs cumulees={bad}")
    # bench A/B entrelace
    open(os.path.join(workdir, "bench.c"), "w").write(BENCH_C)
    bench = os.path.join(workdir, "bench")
    subprocess.run(["gcc", "-O2", "-o", bench, os.path.join(workdir, "bench.c"),
                    os.path.join(basedir, "lib_r.o"),
                    os.path.join(newdir, "lib_r.o")], check=True)
    import re
    bench_cases = [
        ("base1024_t640_d1", "base_1024x768_q90_420.jpg", 640, 31),
        ("base1024_t512_d2", "base_1024x768_q90_420.jpg", 512, 31),
        ("base1024_t256_d4", "base_1024x768_q90_420.jpg", 256, 31),
        ("base1024_t128_d8", "base_1024x768_q90_420.jpg", 128, 31),
        ("prog1024_t256_d4", "prog_1024x768_q90_420.jpg", 256, 21),
        ("prog1024_t128_d8", "prog_1024x768_q90_420.jpg", 128, 31),
        ("solid_t2048_d1", "solid_2048_q90.jpg", 2048, 21),
        ("solid_t1024_d2", "solid_2048_q90.jpg", 1024, 21),
    ]
    for label, name, thumb, reps in bench_cases:
        r = subprocess.run([bench, os.path.join(corpus_dir, name),
                            str(thumb), str(reps)],
                           capture_output=True, text=True)
        d = {}
        for nm, kind, val in re.findall(r"(\w+)_(med|min)=([\d.]+)", r.stdout):
            d[(nm, kind)] = float(val)
        print(f"{label:20s} base={d[('base','med')]:7.2f} "
              f"new={d[('new','med')]:7.2f} "
              f"ratio={d[('new','med')]/d[('base','med')]:.3f} "
              f"hash_eq={r.returncode == 0}")
        if r.returncode != 0:
            bad += 1
    print("TOTAL erreurs", bad)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
