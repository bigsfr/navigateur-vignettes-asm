/* Harnais budget/garde PNG : DecodePngNative seul, buffers 64 Mio.
 * mode guard : fichier colle a une page PROT_NONE apres sa fin ;
 *              toute lecture hors fichier = SIGSEGV (preuve OOB).
 * mode pad   : fichier suivi de 512 Mio de zeros accessibles
 *              (simule le buffer VirtualAlloc arrondi/reutilise de
 *              main.asm : residu apres la fin reelle du fichier).
 * Usage : harness_guard <guard|pad> <fichier.png>
 * Sortie : rc=.. src=WxH detail=.. detail_low=.. ; exit 0 si rc=1. */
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
    uint32_t scale, fmt; uint64_t outCap, workNeeded;
    uint32_t detail; uint32_t reserved[15];
} Info;

__attribute__((ms_abi)) int DecodePngNative(const void *, uint64_t,
                                            uint32_t, Info *);

int main(int argc, char **argv) {
    if (argc < 3) return 9;
    FILE *f = fopen(argv[2], "rb");
    if (!f) return 9;
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *buf;
    if (!strcmp(argv[1], "guard")) {
        long ps = sysconf(_SC_PAGESIZE);
        long maplen = ((len + ps - 1) / ps) * ps;
        if (maplen == 0) maplen = ps;
        unsigned char *base = mmap(NULL, maplen + ps,
                                   PROT_READ | PROT_WRITE,
                                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (base == MAP_FAILED) return 9;
        mprotect(base + maplen, ps, PROT_NONE);
        buf = base + maplen - len; /* fin fichier = page garde */
    } else {
        buf = mmap(NULL, (size_t)len + (512ULL << 20),
                   PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (buf == MAP_FAILED) return 9;
    }
    if (len && fread(buf, 1, len, f) != (size_t)len) return 9;
    fclose(f);

    uint64_t pixCap = 64ULL << 20, workCap = 64ULL << 20;
    Info info;
    memset(&info, 0, sizeof info);
    info.outPtr = malloc(pixCap);
    info.workPtr = malloc(workCap);
    info.workSize = workCap;
    info.outCap = pixCap;
    int rc = DecodePngNative(buf, len, 160, &info);
    printf("rc=%d src=%ux%u detail=%u detail_low=%u\n",
           rc, info.srcW, info.srcH, info.detail, info.detail & 0xFF);
    return rc == 1 ? 0 : 1;
}
