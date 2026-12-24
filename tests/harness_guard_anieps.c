// Harnais guard ANI/EPS/IAF-RLE : fichier, pixels et work colles a des
// pages PROT_NONE. Tout acces hors bornes = SIGSEGV visible.
// Usage : harness_guard_anieps <a|r> <fichier> [outCap] [workCap]
// Sortie : rc=.. src=WxH out=WxH detail=.. ; rc processus 0 si rc decodeur
// dans {0,1,2,3}, 1 sinon. outCap/workCap petits testent les retours 2/3.
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/mman.h>
#include <unistd.h>

typedef struct {
    uint32_t srcW, srcH, outW, outH;
    void *outPtr;
    void *workPtr;
    uint64_t workSize;
    uint32_t scaleDenom, fmt;
    uint64_t outCap;
    uint64_t workNeeded;
    uint32_t detail;
    uint32_t pad;
    int64_t budget;
    uint64_t deadline;
    uint64_t diag0;
    uint64_t diag1;
    uint8_t reserved[24];
} Info;

extern __attribute__((ms_abi)) int DecodeAniEpsNative(const uint8_t*, uint64_t, uint32_t, Info*);
extern __attribute__((ms_abi)) int IafRleExpand(const uint8_t*, uint64_t, uint8_t*, uint64_t);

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
    if (argc < 3) { fprintf(stderr, "usage a|r fichier [outCap] [workCap]\n"); return 2; }
    FILE *f = fopen(argv[2], "rb");
    if (!f) { perror("fopen"); return 2; }
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (len < 0) len = 0;
    uint8_t *buf = guard_alloc(len > 0 ? len : 1, len > 0 ? len : 0);
    if (len > 0 && fread(buf, 1, len, f) != (size_t)len) return 2;
    fclose(f);

    if (argv[1][0] == 'r') {
        // IAF complet : sortie collee a la page garde, taille declaree
        if (len < 12) { printf("rc=0 court\n"); return 0; }
        uint32_t outSize;
        memcpy(&outSize, buf + 8, 4);
        outSize &= 0x7FFFFFFF;
        if (outSize > (64u << 20)) { printf("rc=0 taille\n"); return 0; }
        uint8_t *out = guard_alloc(outSize ? outSize : 1, outSize);
        int rc = IafRleExpand(buf + 12, len - 12, out, outSize);
        printf("rc=%d out=%u\n", rc, outSize);
        return (rc == 0 || rc == 1) ? 0 : 1;
    }

    size_t pixCap = argc > 3 ? strtoull(argv[3], NULL, 10) : (64u << 20);
    size_t workCap = argc > 4 ? strtoull(argv[4], NULL, 10) : (64u << 20);
    uint8_t *pix = guard_alloc(pixCap ? pixCap : 1, pixCap);
    uint8_t *work = guard_alloc(workCap ? workCap : 1, workCap);
    Info info;
    memset(&info, 0, sizeof(info));
    info.outPtr = pix;
    info.outCap = pixCap;
    info.workPtr = work;
    info.workSize = workCap;
    int rc = DecodeAniEpsNative(buf, len, 160, &info);
    printf("rc=%d src=%ux%u out=%ux%u detail=%u fmt=%c workNeeded=%llu\n",
           rc, info.srcW, info.srcH, info.outW, info.outH,
           info.detail, info.fmt ? (char)info.fmt : '-',
           (unsigned long long)info.workNeeded);
    return (rc >= 0 && rc <= 3) ? 0 : 1;
}
