// Harnais guard v32 : fichier, pixels et work colles a des pages
// PROT_NONE. Tout acces hors bornes = SIGSEGV visible, pas corruption
// silencieuse. Usage : harness_guard_v32 FORMAT FICHIER [budget] [past]
// FORMAT jpeg|png|gif|webp|svg|avif ; budget = unites preset info+72
// (0 = defaut decodeur) ; past=1 deadline rdtsc deja depassee.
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
    int64_t budget;      // +72
    uint64_t deadline;   // +80
    uint64_t diag0;      // +88
    uint64_t diag1;      // +96
    uint8_t reserved[24];
} Info;

extern __attribute__((ms_abi)) int DecodeJpegNative(const uint8_t*, uint64_t, uint32_t, Info*);
extern __attribute__((ms_abi)) int DecodePngNative(const uint8_t*, uint64_t, uint32_t, Info*);
extern __attribute__((ms_abi)) int DecodeGifNative(const uint8_t*, uint64_t, uint32_t, Info*);
extern __attribute__((ms_abi)) int DecodeWebpNative(const uint8_t*, uint64_t, uint32_t, Info*);
extern __attribute__((ms_abi)) int DecodeSvgNative(const uint8_t*, uint64_t, uint32_t, Info*);
extern __attribute__((ms_abi)) int AvifParse(const uint8_t*, uint64_t, void*);

static uint8_t *guard_alloc(size_t cap, size_t used) {
    long ps = sysconf(_SC_PAGESIZE);
    size_t total = ((cap + ps - 1) / ps) * ps;
    uint8_t *base = mmap(NULL, total + ps, PROT_NONE,
                         MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (base == MAP_FAILED) { perror("mmap"); exit(2); }
    if (mprotect(base, total, PROT_READ | PROT_WRITE)) {
        perror("mprotect"); exit(2);
    }
    // fin des donnees utiles collee a la page garde
    return base + total - used;
}

static uint64_t rdtsc_now(void) {
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage format fichier [budget] [past]\n"); return 2; }
    FILE *f = fopen(argv[2], "rb");
    if (!f) { perror("fopen"); return 2; }
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (len < 0) len = 0;
    uint8_t *buf = guard_alloc(len > 0 ? len : 1, len > 0 ? len : 0);
    if (len > 0 && fread(buf, 1, len, f) != (size_t)len) return 2;
    fclose(f);

    const size_t pixCap = 64u << 20;
    const size_t workCap = 64u << 20;
    uint8_t *pix = guard_alloc(pixCap, pixCap);
    uint8_t *work = guard_alloc(workCap, workCap);

    Info info;
    memset(&info, 0, sizeof(info));
    info.outPtr = pix;
    info.outCap = pixCap;
    info.workPtr = work;
    info.workSize = workCap;
    if (argc > 3) info.budget = atoll(argv[3]);
    if (argc > 4 && atoi(argv[4])) info.deadline = rdtsc_now() - 1;
    else if (info.budget) info.deadline = rdtsc_now() + 10000000000ULL;

    int rc;
    const char *fmt = argv[1];
    if (!strcmp(fmt, "jpeg")) rc = DecodeJpegNative(buf, len, 160, &info);
    else if (!strcmp(fmt, "png")) rc = DecodePngNative(buf, len, 160, &info);
    else if (!strcmp(fmt, "gif")) rc = DecodeGifNative(buf, len, 160, &info);
    else if (!strcmp(fmt, "webp")) rc = DecodeWebpNative(buf, len, 160, &info);
    else if (!strcmp(fmt, "svg")) rc = DecodeSvgNative(buf, len, 160, &info);
    else if (!strcmp(fmt, "avif")) {
        static uint8_t avinfo[4096];
        rc = AvifParse(buf, len, avinfo);
        printf("rc=%d code=%d budget=%lld\n", rc, rc,
               (long long)*(int64_t*)(avinfo + 3896));
        return rc == 0 ? 0 : 1;
    } else { fprintf(stderr, "format inconnu\n"); return 2; }

    printf("rc=%d src=%ux%u out=%ux%u detail=%u detail_low=%u "
           "budget=%lld diag=%llu/%llu\n",
           rc, info.srcW, info.srcH, info.outW, info.outH,
           info.detail, info.detail & 0xFF,
           (long long)info.budget,
           (unsigned long long)info.diag0,
           (unsigned long long)info.diag1);
    return rc == 1 ? 0 : 1;
}
