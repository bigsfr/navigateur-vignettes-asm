/* Harnais pleine resolution : DecodeJpegNative avec thumbSize large
 * (echelle 1), buffers dimensionnes pour 4096x4096, sortie BGRA.
 * Usage : harness_full <fichier.jpg> [sortie.bgra]
 * Sortie : rc=.. src=WxH out=WxH detail=.. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

typedef struct {
    uint32_t srcW, srcH, outW, outH;
    void *outPtr; void *workPtr; uint64_t workSize;
    uint32_t scale, fmt; uint64_t outCap, workNeeded;
    uint32_t detail; uint32_t reserved[15];
} Info;

__attribute__((ms_abi)) int DecodeJpegNative(const void *, uint64_t, uint32_t, Info *);

int main(int argc, char **argv) {
    if (argc < 2) return 9;
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 9;
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *buf = malloc(len ? len : 1);
    if (len && fread(buf, 1, len, f) != (size_t)len) return 9;
    fclose(f);
    uint64_t pixCap = 4096ULL * 4096ULL * 4ULL;
    uint64_t workCap = 256ULL * 1024ULL * 1024ULL;
    unsigned char *pix = malloc(pixCap), *work = malloc(workCap);
    Info info; memset(&info, 0, sizeof info);
    info.outPtr = pix; info.workPtr = work;
    info.workSize = workCap; info.outCap = pixCap;
    int rc = DecodeJpegNative(buf, len, 4096, &info);
    printf("rc=%d src=%ux%u out=%ux%u detail=%u\n", rc, info.srcW, info.srcH,
           info.outW, info.outH, info.detail);
    if (rc == 1 && argc > 2) {
        FILE *o = fopen(argv[2], "wb");
        if (!o) return 9;
        fwrite(pix, 1, (size_t)info.outW * info.outH * 4, o);
        fclose(o);
    }
    return rc == 1 ? 0 : 1;
}
