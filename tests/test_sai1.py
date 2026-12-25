#!/usr/bin/env python3
# Tests decodeur SAI1 maison (sai1.inc, DecodeSai1Native, detail 77).
# Reference format : libsai (Wunkolo, MIT) - pages 4096 chiffrees,
# table tous les 512 pages, FAT racine page 2, entrees "canvas" et
# "thumbnail" (BM32 + BGRA). Le generateur synthetique ci-dessous
# chiffre en inverse (cle relue dans sai1.inc : les fichiers reels de
# Jerome prouvent la cle, les synthetiques prouvent la logique).
# Fuzz guard : pages PROT_NONE apres entree/pixels/work.
import hashlib, os, random, re, struct, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TMP = tempfile.mkdtemp(prefix="sai1-test-")
HARNESS = os.path.join(TMP, "harness_sai1")
GUARD = os.path.join(TMP, "guard_sai1")

# --- cle du format, relue dans sai1.inc
_inc = open(os.path.join(ROOT, "sai1.inc")).read()
_m = re.search(r"Sai1UserKey:(.*?)section \.text", _inc, re.S)
KEY = [int(x, 16) for x in re.findall(r"0x[0-9A-Fa-f]+", _m.group(1))]
assert len(KEY) == 256, len(KEY)

def keysum(p):
    return (KEY[p & 255] + KEY[(p >> 8) & 255] + KEY[(p >> 16) & 255]
            + KEY[(p >> 24) & 255]) & 0xFFFFFFFF

def rol(x, n):
    return ((x << n) | (x >> (32 - n))) & 0xFFFFFFFF

def ror(x, n):
    return ((x >> n) | (x << (32 - n))) & 0xFFFFFFFF

class SaiBuilder:
    """Fichier SAI1 synthetique : pages plain + chaines nextPage."""
    def __init__(self):
        self.plain = {}          # page -> bytes 4096
        self.next = {}           # page -> nextPage
        self.next_alloc = 3      # 0=table, 1=dummy, 2=FAT racine
        self.plain[1] = bytes(4096)
    def alloc(self):
        while self.next_alloc % 512 == 0:
            self.next_alloc += 1
        p = self.next_alloc
        self.next_alloc += 1
        return p
    def add_file(self, data, gap=0):
        """Chaine de pages pour data ; retourne la premiere page."""
        pages = []
        for off in range(0, max(len(data), 1), 4096):
            p = self.alloc()
            chunk = data[off:off + 4096]
            self.plain[p] = chunk + bytes(4096 - len(chunk))
            pages.append(p)
            for _ in range(gap):
                self.plain[self.alloc()] = bytes(4096)
        for a, b in zip(pages, pages[1:]):
            self.next[a] = b
        return pages[0], pages
    def fat_page(self, entries):
        out = bytearray(4096)
        for i, (name, typ, page, size) in enumerate(entries[:64]):
            e = struct.pack("<I32sBBB", 0x80000000,
                            name.encode().ljust(32, b"\0"), 0, 0, typ)
            e += struct.pack("<BIIQQ", 0, page, size, 0, 0)
            assert len(e) == 64
            out[i * 64:(i + 1) * 64] = e
        return bytes(out)
    def build(self, root_entries, fat_next_page=None, fat_next_entries=None):
        self.plain[2] = self.fat_page(root_entries)
        if fat_next_page is not None:
            self.next[2] = fat_next_page
            self.plain[fat_next_page] = self.fat_page(fat_next_entries)
        total = max(self.plain) + 1
        # tables necessaires
        tables = sorted({p & ~511 for p in self.plain})
        total = max(total, max(tables) + 1)
        out = bytearray(total * 4096)
        # pages de donnees + entrees de table
        table_plain = {t: [0] * 1024 for t in tables}
        for p, data in self.plain.items():
            words = struct.unpack("<1024I", data)
            csum = 0
            for w in words:
                csum = rol(csum, 1) ^ w
            csum |= 1
            table_plain[p & ~511][(p % 512) * 2] = csum
            table_plain[p & ~511][(p % 512) * 2 + 1] = self.next.get(p, 0)
            prev = csum
            enc = []
            for w in words:
                cur = (w + (prev ^ keysum(prev))) & 0xFFFFFFFF
                enc.append(cur)
                prev = cur
            out[p * 4096:(p + 1) * 4096] = struct.pack("<1024I", *enc)
        for t, words in table_plain.items():
            prev = t
            enc = []
            for w in words:
                cur = (prev ^ ror(w, 16) ^ keysum(prev)) & 0xFFFFFFFF
                enc.append(cur)
                prev = cur
            out[t * 4096:(t + 1) * 4096] = struct.pack("<1024I", *enc)
        return bytes(out)

def thumb_data(w, h, pixels, magic=b"BM32"):
    return struct.pack("<II", w, h) + magic + pixels

def canvas_data(w, h):
    return struct.pack("<III", 16, w, h) + bytes(44)

GUARD_C = r"""
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/mman.h>
#include <unistd.h>
typedef struct {
    uint32_t srcW, srcH, outW, outH;
    void *outPtr; void *workPtr; uint64_t workSize;
    uint32_t scaleDenom, fmt; uint64_t outCap; uint64_t workNeeded;
    uint32_t detail; uint32_t pad; int64_t budget; uint64_t deadline;
    uint64_t diag0; uint64_t diag1; uint8_t reserved[24];
} Info;
extern __attribute__((ms_abi)) int DecodeSai1Native(
    const uint8_t*, uint64_t, uint32_t, Info*);
static uint8_t *guard_alloc(size_t cap, size_t used) {
    long ps = sysconf(_SC_PAGESIZE);
    size_t total = ((cap + ps - 1) / ps) * ps;
    if (total == 0) total = ps;
    uint8_t *base = mmap(NULL, total + ps, PROT_NONE,
                         MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (base == MAP_FAILED) { perror("mmap"); exit(2); }
    if (mprotect(base, total, PROT_READ | PROT_WRITE)) {
        perror("mprotect"); exit(2);
    }
    return base + total - used;
}
int main(int argc, char **argv) {
    if (argc < 2) return 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror("fopen"); return 2; }
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    if (len < 0) len = 0;
    uint8_t *buf = guard_alloc(len > 0 ? len : 1, len > 0 ? len : 0);
    if (len > 0 && fread(buf, 1, len, f) != (size_t)len) return 2;
    fclose(f);
    size_t pixCap = argc > 2 ? strtoull(argv[2], NULL, 10) : (8u << 20);
    size_t workCap = argc > 3 ? strtoull(argv[3], NULL, 10) : (8u << 20);
    uint8_t *pix = guard_alloc(pixCap ? pixCap : 1, pixCap);
    uint8_t *work = guard_alloc(workCap ? workCap : 1, workCap);
    Info info; memset(&info, 0, sizeof(info));
    info.outPtr = pix; info.outCap = pixCap;
    info.workPtr = work; info.workSize = workCap;
    if (argc > 4) info.budget = strtoll(argv[4], NULL, 10);
    int rc = DecodeSai1Native(buf, len, 256, &info);
    printf("rc=%d src=%ux%u out=%ux%u detail=%u fmt=%c workNeeded=%llu\n",
           rc, info.srcW, info.srcH, info.outW, info.outH, info.detail,
           info.fmt ? (char)info.fmt : '-',
           (unsigned long long)info.workNeeded);
    return (rc >= 0 && rc <= 4) ? 0 : 1;
}
"""

def build():
    subprocess.run(["nasm", "-f", "elf64", "-i", ROOT + "/",
                    os.path.join(ROOT, "tests", "harness_sai1.asm"),
                    "-o", os.path.join(TMP, "h.o")], check=True)
    subprocess.run(["ld", os.path.join(TMP, "h.o"), "-o", HARNESS],
                   check=True)
    subprocess.run(["nasm", "-f", "elf64", "-DGUARD_LIB", "-i", ROOT + "/",
                    os.path.join(ROOT, "tests", "harness_sai1.asm"),
                    "-o", os.path.join(TMP, "g.o")], check=True)
    open(os.path.join(TMP, "guard.c"), "w").write(GUARD_C)
    subprocess.run(["gcc", "-O2", os.path.join(TMP, "guard.c"),
                    os.path.join(TMP, "g.o"), "-o", GUARD], check=True)

def run(data, mode="c"):
    fin = os.path.join(TMP, "in.sai"); fout = os.path.join(TMP, "out.bin")
    open(fin, "wb").write(data)
    subprocess.run([HARNESS, mode, fin, fout, "256"], check=True, timeout=10)
    d = open(fout, "rb").read()
    return struct.unpack("<10Q", d[:80]), d[80:]

def run_guard(data, *args):
    fin = os.path.join(TMP, "in.sai")
    open(fin, "wb").write(data)
    r = subprocess.run([GUARD, fin] + [str(a) for a in args],
                       capture_output=True, text=True, timeout=10)
    assert r.returncode == 0, (r.returncode, r.stdout, r.stderr)
    m = re.search(r"rc=(\d+) src=(\d+)x(\d+) out=(\d+)x(\d+) "
                  r"detail=(\d+) fmt=(.) workNeeded=(\d+)", r.stdout)
    assert m, r.stdout
    return tuple(int(m.group(i)) for i in (1, 2, 3, 4, 5, 6, 8))

def check(name, data, exp_pixels, exp_src, exp_out):
    hdr, pixels = run(data)
    assert hdr[0] == 1, (name, hdr)
    assert (hdr[1], hdr[2]) == exp_src, (name, hdr)
    assert (hdr[3], hdr[4]) == exp_out, (name, hdr)
    assert hdr[5] == 77 and hdr[6] == ord('1'), (name, hdr)
    assert pixels == exp_pixels, (name, hashlib.sha256(pixels).hexdigest())
    print("OK", name)

def main():
    build()
    # 1. basique canvas + thumbnail 3x2
    pix = bytes(range(24))
    b = SaiBuilder()
    cp, _ = b.add_file(canvas_data(800, 600))
    tp, _ = b.add_file(thumb_data(3, 2, pix))
    data = b.build([("canvas", 0x80, cp, 56),
                    ("thumbnail", 0x80, tp, 12 + len(pix))])
    check("basique canvas 800x600 thumb 3x2", data, pix, (800, 600), (3, 2))
    # 2. thumbnail multi-pages non contigues (gap) 100x40
    pix = bytes((i * 7 + 3) & 255 for i in range(100 * 40 * 4))
    b = SaiBuilder()
    cp, _ = b.add_file(canvas_data(4000, 1600))
    tp, tpages2 = b.add_file(thumb_data(100, 40, pix), gap=2)
    data2 = b.build([("layers", 0x10, cp, 64),
                     ("canvas", 0x80, cp, 56),
                     ("thumbnail", 0x80, tp, 12 + len(pix))])
    check("multi-pages non contigues 100x40", data2, pix,
          (4000, 1600), (100, 40))
    # 3. FAT continuation : 64 entrees racine puis page suivante
    b = SaiBuilder()
    cp, _ = b.add_file(canvas_data(640, 480))
    tp, _ = b.add_file(thumb_data(2, 1, b"\x01\x02\x03\xff\x04\x05\x06\xff"))
    cont = b.alloc()
    root = [("f%02d" % i, 0x80, 1, 0) for i in range(64)]
    data3 = b.build(root, fat_next_page=cont,
                    fat_next_entries=[("canvas", 0x80, cp, 56),
                                      ("thumbnail", 0x80, tp, 20)])
    check("FAT continuation >64 entrees", data3,
          b"\x01\x02\x03\xff\x04\x05\x06\xff", (640, 480), (2, 1))
    # 4. sans canvas : src = thumbnail
    b = SaiBuilder()
    tp, _ = b.add_file(thumb_data(4, 4, bytes(64)))
    data4 = b.build([("thumbnail", 0x80, tp, 76)])
    check("sans canvas", data4, bytes(64), (4, 4), (4, 4))
    # 5. sans thumbnail -> retour 4 etape 2
    b = SaiBuilder()
    cp, _ = b.add_file(canvas_data(10, 10))
    hdr, _ = run(b.build([("canvas", 0x80, cp, 56)]))
    assert hdr[0] == 4 and hdr[5] == 77 | (2 << 8), hdr
    print("OK sans thumbnail retour 4")
    # 6. SAI2 -> retour 4 etape 1
    hdr, _ = run(b"SAI-CANVAS-TYPE0" + bytes(4096 * 3 - 16))
    assert hdr[0] == 4 and hdr[5] == 77 | (1 << 8), hdr
    print("OK SAI2 retour 4")
    # 7. magic BM32 faux -> retour 0 etape 4
    b = SaiBuilder()
    tp, _ = b.add_file(thumb_data(2, 2, bytes(16), magic=b"XXXX"))
    hdr, _ = run(b.build([("thumbnail", 0x80, tp, 28)]))
    assert hdr[0] == 0 and hdr[5] == 77 | (4 << 8), hdr
    print("OK magic faux retour 0 etape 4")
    # 8. entree declaree trop courte -> retour 0 etape 4
    b = SaiBuilder()
    tp, _ = b.add_file(thumb_data(100, 40, bytes(100 * 40 * 4)))
    hdr, _ = run(b.build([("thumbnail", 0x80, tp, 100)]))
    assert hdr[0] == 0 and hdr[5] == 77 | (4 << 8), hdr
    print("OK entree trop courte retour 0 etape 4")
    # 9. cycle dans la chaine thumbnail -> retour 0 etape 6
    b = SaiBuilder()
    pix = bytes(100 * 40 * 4)
    tp, tpages = b.add_file(thumb_data(100, 40, pix))
    b.next[tpages[1]] = tpages[0]
    hdr, _ = run(b.build([("thumbnail", 0x80, tp, 12 + len(pix))]))
    assert hdr[0] == 0 and hdr[5] == 77 | (6 << 8), hdr
    print("OK cycle chaine retour 0 etape 6")
    # 10. checksum page thumbnail corrompu -> retour 0
    d = bytearray(data2)
    d[tpages2[0] * 4096 + 100] ^= 0xFF
    hdr, _ = run(bytes(d))
    assert hdr[0] == 0, hdr
    print("OK checksum corrompu retour 0 detail", hdr[5])
    # 11. outCap / workCap (modes harnais) + bornes exactes (guard)
    hdr, _ = run(data2, mode="o")
    assert hdr[0] == 2 and hdr[5] == 16 and (hdr[3], hdr[4]) == (100, 40), hdr
    hdr, _ = run(data2, mode="w")
    assert hdr[0] == 3 and hdr[5] == 17 and hdr[7] > 1024, hdr
    need = hdr[7]
    pixbytes = 100 * 40 * 4
    assert run_guard(data2, pixbytes, need)[0] == 1
    assert run_guard(data2, pixbytes - 1, need)[0] == 2
    assert run_guard(data2, pixbytes, need - 1)[0] == 3
    print("OK outCap/workCap bornes exactes, workNeed", need)
    # 12. budget minuscule -> retour 0 detail 33
    rc, _, _, _, _, detail, _ = run_guard(data2, pixbytes, need, 1)
    assert rc == 0 and (detail & 255) == 33, (rc, detail)  # contexte etape conserve
    print("OK budget detail 33")
    # 13. fichiers reels de Jerome
    reals = [
        ("case-5.sai", (2071, 1056), (129, 66),
         "c774c25a9d3257c0d528600bd8c76165487ec6f0930dfd6d48bfb2573369fef5"),
        ("aaa.sai", (6000, 4500), (375, 281),
         "7d33bc627347178fdceffbefcf2b855c123e3eb11ac5a8fc2984427b12efe81a"),
    ]
    fuzz_data = data2
    for name, src, out, sha in reals:
        path = os.path.expanduser("~/workspace/user/files/" + name)
        if not os.path.exists(path):
            print("SKIP fichier reel absent", name)
            continue
        raw = open(path, "rb").read()
        hdr, pixels = run(raw)
        assert hdr[0] == 1 and (hdr[1], hdr[2]) == src, (name, hdr)
        assert (hdr[3], hdr[4]) == out, (name, hdr)
        got = hashlib.sha256(pixels).hexdigest()
        assert got == sha, (name, got)
        print("OK fichier reel", name, "src", src, "thumb", out,
              "sha256 BGRA", got)
        if name == "aaa.sai":
            fuzz_data = raw
    # 14. fuzz guard : troncatures + mutations, aucun crash
    rnd = random.Random(20261225)
    for i in range(160):
        if i % 3 == 0:
            d = fuzz_data[:rnd.randrange(len(fuzz_data))]
        elif i % 3 == 1:
            d = bytearray(fuzz_data)
            for _ in range(rnd.randrange(1, 40)):
                d[rnd.randrange(len(d))] = rnd.randrange(256)
            d = bytes(d)
        else:
            # mutations ciblees : FAT/table/en-tete (pages 0..6)
            d = bytearray(fuzz_data)
            for _ in range(rnd.randrange(1, 40)):
                d[rnd.randrange(min(len(d), 7 * 4096))] = rnd.randrange(256)
            d = bytes(d)
        rc = run_guard(d)[0]
        assert rc in (0, 1, 2, 3, 4), rc
    print("OK fuzz guard 160 sans crash")
    print("TOUS OK")

if __name__ == "__main__":
    main()
