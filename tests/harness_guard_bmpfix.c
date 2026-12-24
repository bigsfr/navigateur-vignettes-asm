// Harnais guard BMP (bmpfix.inc) : fichier, pixels et work colles a des
// pages PROT_NONE. Tout acces hors bornes = SIGSEGV visible.
// Usage : harness_guard_bmpfix <fichier> [outCap] [workCap]
// Sortie : rc=.. src=WxH out=WxH detail=.. ; rc processus 0 si rc
// decodeur dans {0,1,2,3}, 1 sinon.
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

extern __attribute__((ms_abi)) int DecodeBmpRleNative(
    const uint8_t *, uint64_t, uint32_t, Info *);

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
    if (argc < 2) { fprintf(stderr, "usage fichier [outCap] [workCap]\n"); return 2; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror("fopen"); return 2; }
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (len < 0) len = 0;
    uint8_t *buf = guard_alloc(len > 0 ? len : 1, len > 0 ? len : 0);
    if (len > 0 && fread(buf, 1, len, f) != (size_t)len) return 2;
    fclose(f);

    size_t pixCap = argc > 2 ? strtoull(argv[2], NULL, 10) : (64u << 20);
    size_t workCap = argc > 3 ? strtoull(argv[3], NULL, 10) : (1u << 20);
    uint8_t *pix = guard_alloc(pixCap ? pixCap : 1, pixCap);
    uint8_t *work = guard_alloc(workCap ? workCap : 1, workCap);
    Info info;
    memset(&info, 0, sizeof(info));
    info.outPtr = pix;
    info.outCap = pixCap;
    info.workPtr = work;
    info.workSize = workCap;
    int rc = DecodeBmpRleNative(buf, len, 160, &info);
    printf("rc=%d src=%ux%u out=%ux%u detail=%u fmt=%c workNeeded=%llu\n",
           rc, info.srcW, info.srcH, info.outW, info.outH,
           info.detail, info.fmt ? (char)info.fmt : '-',
           (unsigned long long)info.workNeeded);
    return (rc >= 0 && rc <= 3) ? 0 : 1;
}
