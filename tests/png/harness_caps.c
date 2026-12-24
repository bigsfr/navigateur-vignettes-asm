/* Harnais capacites reelles : reproduit DecodeViaDecoder de main.asm.
 * Init threadPixCap=4194304, threadWorkCap=16777216 (EnsureThreadBuffers),
 * GrowBuffer arrondit a 1 Mio superieur, plafond 512 Mio, max 4 essais.
 * Usage : harness_caps <p|j|g> <fichier> [sortie.bgra]
 * Sortie : rc=.. attempts=.. src=WxH out=WxH detail=.. pixCap=.. workCap=..
 *          raison=.. (mapping DecodeViaDecoder, voie selon le mode :
 *          p->'P' j->'J' g->'F', retour 4 + voie 'W' seulement = raison 7)
 * Code retour processus : 0 si rc=1, sinon 1. */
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

__attribute__((ms_abi)) int DecodePngNative(const void *, uint64_t, uint32_t, Info *);
__attribute__((ms_abi)) int DecodeJpegNative(const void *, uint64_t, uint32_t, Info *);
__attribute__((ms_abi)) int DecodeGifNative(const void *, uint64_t, uint32_t, Info *);

static uint64_t grow_round(uint64_t need) {
    return (need + 1048575ULL) & ~1048575ULL;
}

int main(int argc, char **argv) {
    if (argc < 3) return 9;
    char mode = argv[1][0];
    FILE *f = fopen(argv[2], "rb");
    if (!f) return 9;
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *buf = malloc(len ? len : 1);
    if (len && fread(buf, 1, len, f) != (size_t)len) return 9;
    fclose(f);

    uint64_t pixCap = 4194304ULL;    /* threadPixCap init main.asm */
    uint64_t workCap = 16777216ULL;  /* threadWorkCap init main.asm */
    unsigned char *pix = malloc(pixCap), *work = malloc(workCap);
    Info info; int rc = 0, attempts = 0, raison = 0;
    for (int i = 0; i < 4; i++) {    /* DecodeViaDecoder : max 4 essais */
        attempts++;
        memset(&info, 0, sizeof info);
        info.outPtr = pix; info.workPtr = work;
        info.workSize = workCap; info.outCap = pixCap;
        if (mode == 'p') rc = DecodePngNative(buf, len, 160, &info);
        else if (mode == 'j') rc = DecodeJpegNative(buf, len, 160, &info);
        else rc = DecodeGifNative(buf, len, 160, &info);
        if (rc == 1) { raison = 0; break; }
        if (rc == 2) {
            uint64_t need = grow_round((uint64_t)info.outW * info.outH * 4ULL);
            if (need > 536870912ULL) { raison = 4; break; }
            pixCap = need; pix = realloc(pix, pixCap);
            if (i == 3) raison = 4; /* retry epuise : raison buffer main */
            continue;
        }
        if (rc == 3) {
            uint64_t need = grow_round(info.workNeeded);
            if (need > 536870912ULL) { raison = 4; break; }
            workCap = need; work = realloc(work, workCap);
            if (i == 3) raison = 4;
            continue;
        }
        raison = 3; /* refus decodeur (retour 4 voie non-W inclus) */
        break;
    }
    printf("rc=%d attempts=%d src=%ux%u out=%ux%u detail=%u pixCap=%llu workCap=%llu raison=%d\n",
           rc, attempts, info.srcW, info.srcH, info.outW, info.outH, info.detail,
           (unsigned long long)pixCap, (unsigned long long)workCap, raison);
    if (rc == 1 && argc > 3) {
        FILE *o = fopen(argv[3], "wb");
        if (!o) return 9;
        fwrite(pix, 1, (size_t)info.outW * info.outH * 4, o);
        fclose(o);
    }
    return rc == 1 ? 0 : 1;
}
