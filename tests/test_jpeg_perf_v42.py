#!/usr/bin/env python3
"""JPEG perf v42 : profilage + avant/apres sur corpus photo, exactitude.

Construit deux decodeurs dans un repertoire temporaire :
  avant = decoders.inc actuel
  apres = copie + jpeg-perf-v42.patch applique + jpeg-perf-v42.inc
(ne modifie jamais decoders.inc/main.asm du projet).
Mesures A/B entrelacees dans le meme processus (medianes), corpus
photo genere via Pillow (baseline/progressif, qualites, sous-
echantillonnages, tailles), exactitude rc/detail/hash sur le corpus
genere + tests/jpeg/corpus{,_v30}, fuzz par mutations, qualite du
denominateur agressif (documentaire, non active).

Usage : python3 tests/test_jpeg_perf_v42.py [--fuzz N] [--reps N]
"""
import argparse, glob, math, os, random, re, shutil, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NASM = os.path.expanduser("~/workspace/tools/nasm/nasm")
if not os.path.exists(NASM):
    NASM = "nasm"

BENCH_C = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
typedef struct { uint32_t srcW,srcH,outW,outH; void*outPtr; void*workPtr; uint64_t workSize;
  uint32_t scale,fmt; uint64_t outCap,workNeeded; uint32_t detail; uint32_t reserved[15]; } Info;
__attribute__((ms_abi)) int DecodeJpegNative(const void*,uint64_t,uint32_t,Info*);
__attribute__((ms_abi)) int DecodeJpegV42(const void*,uint64_t,uint32_t,Info*);
static int cmpd(const void*a,const void*b){double x=*(double*)a,y=*(double*)b;return x<y?-1:x>y;}
static unsigned char *pix,*work; static uint64_t pixCap,workCap;
static double run(int which,const unsigned char*buf,long len,uint32_t thumb,Info*info,uint64_t*hash){
  memset(info,0,sizeof *info); info->outPtr=pix; info->workPtr=work;
  info->workSize=workCap; info->outCap=pixCap;
  struct timespec a,b; clock_gettime(CLOCK_MONOTONIC,&a);
  int rc = which? DecodeJpegV42(buf,len,thumb,info) : DecodeJpegNative(buf,len,thumb,info);
  clock_gettime(CLOCK_MONOTONIC,&b);
  *hash=1469598103934665603ULL;
  if(rc==1){ size_t n=(size_t)info->outW*info->outH*4;
    for(size_t i=0;i<n;i++){*hash^=pix[i];*hash*=1099511628211ULL;} }
  (void)rc;
  return (b.tv_sec-a.tv_sec)*1e3+(b.tv_nsec-a.tv_nsec)/1e6;
}
int main(int argc,char**argv){ /* bench2 <file> <thumb> <reps> */
  if(argc<4) return 9;
  FILE*f=fopen(argv[1],"rb"); if(!f) return 9;
  fseek(f,0,SEEK_END); long len=ftell(f); fseek(f,0,SEEK_SET);
  unsigned char*buf=malloc(len?len:1);
  if(len&&fread(buf,1,len,f)!=(size_t)len) return 9; fclose(f);
  uint32_t thumb=strtoul(argv[2],0,10); int reps=atoi(argv[3]);
  pixCap=8192ULL*8192*4; workCap=512ULL*1024*1024;
  pix=malloc(pixCap); work=malloc(workCap);
  double*ta=malloc(sizeof(double)*reps),*tb=malloc(sizeof(double)*reps);
  Info ia,ib; uint64_t ha=0,hb=0;
  for(int i=-3;i<reps;i++){
    double a=run(0,buf,len,thumb,&ia,&ha);
    double b=run(1,buf,len,thumb,&ib,&hb);
    if(i>=0){ta[i]=a;tb[i]=b;}
  }
  qsort(ta,reps,sizeof(double),cmpd); qsort(tb,reps,sizeof(double),cmpd);
  printf("avant_med=%.3f avant_min=%.3f apres_med=%.3f apres_min=%.3f ratio_med=%.3f "
         "out=%ux%u scale=%u hash_eq=%d\n",
    ta[reps/2],ta[0],tb[reps/2],tb[0],tb[reps/2]/ta[reps/2],
    ia.outW,ia.outH,ia.scale,ha==hb);
  return ha==hb?0:1;
}
"""

ONE_C = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
typedef struct { uint32_t srcW,srcH,outW,outH; void*outPtr; void*workPtr; uint64_t workSize;
  uint32_t scale,fmt; uint64_t outCap,workNeeded; uint32_t detail; uint32_t reserved[15]; } Info;
__attribute__((ms_abi)) int DecodeJpegNative(const void*,uint64_t,uint32_t,Info*);
int main(int argc,char**argv){ /* one <file> <thumb> [out.bgra] */
  if(argc<3) return 9;
  FILE*f=fopen(argv[1],"rb"); if(!f) return 9;
  fseek(f,0,SEEK_END); long len=ftell(f); fseek(f,0,SEEK_SET);
  unsigned char*buf=malloc(len?len:1);
  if(len&&fread(buf,1,len,f)!=(size_t)len) return 9; fclose(f);
  uint64_t pixCap=8192ULL*8192*4, workCap=512ULL*1024*1024;
  unsigned char*pix=malloc(pixCap),*work=malloc(workCap);
  Info info; memset(&info,0,sizeof info);
  info.outPtr=pix; info.workPtr=work; info.workSize=workCap; info.outCap=pixCap;
  int rc=DecodeJpegNative(buf,len,strtoul(argv[2],0,10),&info);
  uint64_t hash=1469598103934665603ULL;
  if(rc==1){ size_t n=(size_t)info.outW*info.outH*4;
    for(size_t i=0;i<n;i++){hash^=pix[i];hash*=1099511628211ULL;}
    if(argc>3){FILE*o=fopen(argv[3],"wb");fwrite(pix,1,n,o);fclose(o);} }
  printf("rc=%d src=%ux%u out=%ux%u scale=%u detail=0x%08x hash=%016lx\n",
    rc,info.srcW,info.srcH,info.outW,info.outH,info.scale,info.detail,
    (unsigned long)hash);
  return rc==1?0:1;
}
"""

LIB_ASM = ('BITS 64\ndefault rel\nglobal DecodeJpegNative\n'
           '%include "decoders.inc"\n{extra}'
           'section .note.GNU-stack noalloc noexec nowrite progbits\n')


def build(tmp):
    """avant/ et apres/ dans tmp ; retourne (bench2, one_avant, one_apres)."""
    for name, patched in (("avant", False), ("apres", True)):
        d = os.path.join(tmp, name); os.makedirs(d)
        # v42 integree : avant = sauvegarde v41, apres = etat courant
        if patched:
            shutil.copy(os.path.join(ROOT, "decoders.inc"), d)
            shutil.copy(os.path.join(ROOT, "main.asm"), d)
            shutil.copy(os.path.join(ROOT, "jpeg-perf-v42.inc"), d)
        else:
            shutil.copy(os.path.join(ROOT, "decoders-v41.inc.bak"),
                        os.path.join(d, "decoders.inc"))
            shutil.copy(os.path.join(ROOT, "main-v41.asm.bak"),
                        os.path.join(d, "main.asm"))
        extra = '%include "jpeg-perf-v42.inc"\n' if patched else ""
        open(os.path.join(d, "lib.asm"), "w").write(LIB_ASM.format(extra=extra))
        # cwd=d indispensable : NASM cherche les %include dans le cwd d'abord
        subprocess.run([NASM, "-f", "elf64", "lib.asm", "-o", "lib.o"],
                       cwd=d, check=True)
    subprocess.run(["objcopy", "--redefine-sym",
                    "DecodeJpegNative=DecodeJpegV42",
                    os.path.join(tmp, "apres", "lib.o"),
                    os.path.join(tmp, "apres", "lib_renamed.o")], check=True)
    open(os.path.join(tmp, "bench2.c"), "w").write(BENCH_C)
    open(os.path.join(tmp, "one.c"), "w").write(ONE_C)
    subprocess.run(["gcc", "-O2", os.path.join(tmp, "bench2.c"),
                    os.path.join(tmp, "avant", "lib.o"),
                    os.path.join(tmp, "apres", "lib_renamed.o"),
                    "-o", os.path.join(tmp, "bench2")], check=True)
    for name in ("avant", "apres"):
        subprocess.run(["gcc", "-O2", os.path.join(tmp, "one.c"),
                        os.path.join(tmp, name, "lib.o"),
                        "-o", os.path.join(tmp, f"one_{name}")], check=True)
    return (os.path.join(tmp, "bench2"), os.path.join(tmp, "one_avant"),
            os.path.join(tmp, "one_apres"))


def gen_corpus(tmp):
    import numpy as np
    from PIL import Image, ImageDraw, ImageFilter
    out = os.path.join(tmp, "corpus"); os.makedirs(out)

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
        ("base_1024x768_q90_420", 1024, 768, dict(quality=90, subsampling=2)),
        ("base_1280x960_q85_420", 1280, 960, dict(quality=85, subsampling=2)),
        ("base_2048x1536_q75_420", 2048, 1536, dict(quality=75, subsampling=2)),
        ("base_2048x1536_q90_420", 2048, 1536, dict(quality=90, subsampling=2)),
        ("base_2048x1536_q90_422", 2048, 1536, dict(quality=90, subsampling=1)),
        ("base_2048x1536_q90_444", 2048, 1536, dict(quality=90, subsampling=0)),
        ("base_2048x1536_q98_444", 2048, 1536, dict(quality=98, subsampling=0)),
        ("base_3000x2000_q92_420", 3000, 2000, dict(quality=92, subsampling=2)),
        ("base_4032x3024_q95_420", 4032, 3024, dict(quality=95, subsampling=2)),
        ("base_2048x1536_q90_420_rst", 2048, 1536,
         dict(quality=90, subsampling=2, restart_marker_blocks=8)),
        ("prog_1024x768_q90_420", 1024, 768,
         dict(quality=90, subsampling=2, progressive=True)),
        ("prog_2048x1536_q90_420", 2048, 1536,
         dict(quality=90, subsampling=2, progressive=True)),
        ("prog_3000x2000_q92_420", 3000, 2000,
         dict(quality=92, subsampling=2, progressive=True)),
        ("prog_2048x1536_q98_444", 2048, 1536,
         dict(quality=98, subsampling=0, progressive=True)),
        ("gray_2048x1536_q90", 2048, 1536, dict(quality=90, gray=True)),
    ]
    cache, cases = {}, []
    for name, w, h, kw in specs:
        gray = kw.pop("gray", False)
        if (w, h) not in cache:
            cache[(w, h)] = photo(w, h, 1000 + w)
        im = cache[(w, h)].convert("L") if gray else cache[(w, h)]
        p = os.path.join(out, name + ".jpg"); im.save(p, **kw)
        cases.append((name, p, os.path.getsize(p)))
    return cases


def one(exe, path, thumb):
    try:
        r = subprocess.run([exe, path, str(thumb)],
                           capture_output=True, text=True, timeout=20)
        m = re.search(r"rc=(-?\d+).*detail=(0x[0-9a-f]+).*hash=([0-9a-f]+)",
                      r.stdout)
        return (r.returncode, m.groups() if m else r.stdout.strip()[:80])
    except subprocess.TimeoutExpired:
        return ("timeout",)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--fuzz", type=int, default=400)
    ap.add_argument("--reps", type=int, default=21)
    args = ap.parse_args()
    failures = []
    with tempfile.TemporaryDirectory(prefix="jpeg-v42-") as tmp:
        bench2, one_avant, one_apres = build(tmp)
        cases = gen_corpus(tmp)
        print("== Corpus photo, A/B entrelace, medianes (ms) ==")
        for thumb in (160, 320):
            print(f"-- thumb {thumb}")
            for name, path, size in cases:
                reps = args.reps if size < 900_000 else max(7, args.reps // 2)
                r = subprocess.run([bench2, path, str(thumb), str(reps)],
                                   capture_output=True, text=True, timeout=300)
                print(f"{name:28s} {size:8d} o  {r.stdout.strip()}")
                if "hash_eq=1" not in r.stdout:
                    failures.append(f"hash {name} thumb{thumb}")
        print("== Exactitude corpus existant (rc/detail/hash) ==")
        files = sorted(glob.glob(os.path.join(ROOT, "tests/jpeg/corpus/*.jpg")) +
                       glob.glob(os.path.join(ROOT, "tests/jpeg/corpus_v30/*.jpg")))
        bad = total = 0
        for thumb in (160, 4096):
            for f in files:
                total += 1
                if one(one_avant, f, thumb) != one(one_apres, f, thumb):
                    bad += 1; print("DIFF", thumb, os.path.basename(f))
        print(f"{total-bad}/{total} identiques, {len(files)} fichiers, thumb 160+4096")
        if bad:
            failures.append("corpus existant")
        print(f"== Fuzz mutations ({args.fuzz} cas) ==")
        rng = random.Random(4242)
        seeds = [p for n, p, _ in cases if "1024" in n or "rst" in n]
        fuzzdir = os.path.join(tmp, "fuzz"); os.makedirs(fuzzdir)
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
                for _ in range(rng.randrange(1, 8)):
                    data[rng.randrange(min(len(data), 2000))] = rng.choice(
                        [0xFF, 0x00, 0xD8, 0xDA, 0xC0, 0xC2, 0xC4, 0xDB, 0xDD])
            else:
                for _ in range(rng.randrange(1, 50)):
                    data[rng.randrange(len(data))] ^= 1 << rng.randrange(8)
            p = os.path.join(fuzzdir, f"case{i}.jpg")
            open(p, "wb").write(data); fcases.append(p)

        def check(p):
            return p, one(one_avant, p, 160), one(one_apres, p, 160)
        bad = 0
        with ThreadPoolExecutor(8) as ex:
            for p, a, b in ex.map(check, fcases):
                if a != b:
                    bad += 1; print("DIFF fuzz", p, a, b)
        print(f"fuzz {len(fcases)-bad}/{len(fcases)} identiques")
        if bad:
            failures.append("fuzz")
        print("== Denominateur agressif (documentaire, NON active) ==")
        print("1024x768 thumb160 : denom4 out256 (actuel) vs denom8 out128")
        print("(agressif, upscale x1,25) ; MAE/PSNR vs Pillow pleine res. 160x120")
        from PIL import Image
        import numpy as np
        for name, path, _ in cases:
            if name not in ("prog_1024x768_q90_420", "base_1024x768_q90_420"):
                continue
            ref = np.array(Image.open(path).convert("RGB")
                           .resize((160, 120), Image.BILINEAR), dtype=float)
            for label, thumb in (("denom4", 160), ("denom8-agressif", 80)):
                bgra = os.path.join(tmp, "out.bgra")
                r = subprocess.run([one_apres, path, str(thumb), bgra],
                                   capture_output=True, text=True)
                m = re.search(r"out=(\d+)x(\d+)", r.stdout)
                w, h = int(m.group(1)), int(m.group(2))
                raw = np.frombuffer(open(bgra, "rb").read(), dtype=np.uint8)
                img = raw.reshape(h, w, 4)[:, :, [2, 1, 0]]
                got = np.array(Image.fromarray(img)
                               .resize((160, 120), Image.BILINEAR), dtype=float)
                mae = np.abs(got - ref).mean()
                psnr = 20 * math.log10(255 / math.sqrt(((got - ref) ** 2).mean()))
                print(f"{name} {label}: out={w}x{h} MAE={mae:.2f} PSNR={psnr:.1f} dB")
    if failures:
        print("ECHECS :", failures); return 1
    print("OK : exactitude partout, mesures ci-dessus")
    return 0


if __name__ == "__main__":
    sys.exit(main())
