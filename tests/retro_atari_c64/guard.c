/* Harnais guard retro_atari_c64 : pages PROT_NONE juste apres le
 * fichier, les pixels et le work (toute lecture/ecriture hors bornes
 * = SIGSEGV), sentinelles dans les registres callee-saved Win64
 * (rbx, rdi, rsi, r12-r15 ; -99 si ecrase).
 *
 *   nasm -f elf64 -DGUARD_LIB -i . tests/retro_atari_c64/harness.asm -o /tmp/hr.o
 *   gcc tests/retro_atari_c64/guard.c /tmp/hr.o -o /tmp/guard_retro
 *   guard_retro <mode> <fichier> [outCap] [workCap] [budget] [ext]
 * mode : 0 dispatch, 1 ext, 2 pi1, 3 pi2, 4 pi3, 5 pc1, 6 pc2,
 * 7 pc3, 8 neo, 9 spc, 10 sps, 11 spu, 12 koala, 13 doodle,
 * 14 artstudio, 15 fli, 16 macpaint, 17 gemimg, 18 degas.
 * Affiche rc/src/out/detail/fmt/workNeeded/budget, retourne 0 si
 * rc dans 0..4, 1 sinon.
 */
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
    uint32_t scaleDenom, fmt;
    uint64_t outCap; uint64_t workNeeded;
    uint32_t detail; uint32_t pad;
    int64_t budget; uint64_t deadline; uint64_t diag0; uint64_t diag1;
    uint8_t reserved[24];
} Info;

typedef int (__attribute__((ms_abi)) *DecodeFn)(
    const uint8_t *, uint64_t, uint32_t, Info *, const char *);

extern __attribute__((ms_abi)) int DecodeRetroAtariC64Native(const uint8_t *, uint64_t, uint32_t, Info *);
extern __attribute__((ms_abi)) int DecodeRetroExtNative(const uint8_t *, uint64_t, uint32_t, Info *, const char *);
extern __attribute__((ms_abi)) int DecodeRetroPi1Native(const uint8_t *, uint64_t, uint32_t, Info *);
extern __attribute__((ms_abi)) int DecodeRetroPi2Native(const uint8_t *, uint64_t, uint32_t, Info *);
extern __attribute__((ms_abi)) int DecodeRetroPi3Native(const uint8_t *, uint64_t, uint32_t, Info *);
extern __attribute__((ms_abi)) int DecodeRetroPc1Native(const uint8_t *, uint64_t, uint32_t, Info *);
extern __attribute__((ms_abi)) int DecodeRetroPc2Native(const uint8_t *, uint64_t, uint32_t, Info *);
extern __attribute__((ms_abi)) int DecodeRetroPc3Native(const uint8_t *, uint64_t, uint32_t, Info *);
extern __attribute__((ms_abi)) int DecodeRetroNeoNative(const uint8_t *, uint64_t, uint32_t, Info *);
extern __attribute__((ms_abi)) int DecodeRetroSpcNative(const uint8_t *, uint64_t, uint32_t, Info *);
extern __attribute__((ms_abi)) int DecodeRetroSpsNative(const uint8_t *, uint64_t, uint32_t, Info *);
extern __attribute__((ms_abi)) int DecodeRetroSpuNative(const uint8_t *, uint64_t, uint32_t, Info *);
extern __attribute__((ms_abi)) int DecodeRetroKoalaNative(const uint8_t *, uint64_t, uint32_t, Info *);
extern __attribute__((ms_abi)) int DecodeRetroDoodleNative(const uint8_t *, uint64_t, uint32_t, Info *);
extern __attribute__((ms_abi)) int DecodeRetroArtStudioNative(const uint8_t *, uint64_t, uint32_t, Info *);
extern __attribute__((ms_abi)) int DecodeRetroFliNative(const uint8_t *, uint64_t, uint32_t, Info *);
extern __attribute__((ms_abi)) int DecodeRetroMacPaintNative(const uint8_t *, uint64_t, uint32_t, Info *);
extern __attribute__((ms_abi)) int DecodeRetroGemImgNative(const uint8_t *, uint64_t, uint32_t, Info *);
extern __attribute__((ms_abi)) int DecodeRetroDegasNative(const uint8_t *, uint64_t, uint32_t, Info *);

static DecodeFn const functab[] = {
    (DecodeFn)DecodeRetroAtariC64Native, DecodeRetroExtNative,
    (DecodeFn)DecodeRetroPi1Native, (DecodeFn)DecodeRetroPi2Native,
    (DecodeFn)DecodeRetroPi3Native, (DecodeFn)DecodeRetroPc1Native,
    (DecodeFn)DecodeRetroPc2Native, (DecodeFn)DecodeRetroPc3Native,
    (DecodeFn)DecodeRetroNeoNative, (DecodeFn)DecodeRetroSpcNative,
    (DecodeFn)DecodeRetroSpsNative, (DecodeFn)DecodeRetroSpuNative,
    (DecodeFn)DecodeRetroKoalaNative, (DecodeFn)DecodeRetroDoodleNative,
    (DecodeFn)DecodeRetroArtStudioNative, (DecodeFn)DecodeRetroFliNative,
    (DecodeFn)DecodeRetroMacPaintNative, (DecodeFn)DecodeRetroGemImgNative,
    (DecodeFn)DecodeRetroDegasNative,
};

/* f_check(fn, buf, len, thumb, info, ext) en SysV ; appelle fn en
 * Win64 avec sentinelles callee-saved ; -99 si un registre est ecrase. */
extern int f_check(DecodeFn, const uint8_t *, uint64_t, uint32_t, Info *,
                   const char *);
__asm__(
".text\n"
".globl f_check\n"
"f_check:\n"
" push %rbx\n push %r12\n push %r13\n push %r14\n push %r15\n"
" push %rdi\n push %rsi\n"
" mov %rdi, %r10\n"          /* fn */
" mov %r9, %r11\n"           /* ext */
" mov %r8, %r9\n"            /* info */
" mov %ecx, %r8d\n"          /* thumb */
" mov %rdx, %rax\n"          /* len temporaire */
" mov %rsi, %rcx\n"          /* buf */
" mov %rax, %rdx\n"          /* len */
" movabs $0x1122334455667788, %rbx\n"
" movabs $0x2233445566778899, %r12\n"
" movabs $0x33445566778899aa, %r13\n"
" movabs $0x445566778899aabb, %r14\n"
" movabs $0x5566778899aabbcc, %r15\n"
" movabs $0x66778899aabbccdd, %rdi\n"
" movabs $0x778899aabbccddee, %rsi\n"
" sub $40, %rsp\n"
" mov %r11, 32(%rsp)\n"      /* 5e arg Win64 */
" call *%r10\n"
" add $40, %rsp\n"
" mov %eax, %r10d\n"
" movabs $0x1122334455667788, %rax\n cmp %rax, %rbx\n jne .Lbad\n"
" movabs $0x2233445566778899, %rax\n cmp %rax, %r12\n jne .Lbad\n"
" movabs $0x33445566778899aa, %rax\n cmp %rax, %r13\n jne .Lbad\n"
" movabs $0x445566778899aabb, %rax\n cmp %rax, %r14\n jne .Lbad\n"
" movabs $0x5566778899aabbcc, %rax\n cmp %rax, %r15\n jne .Lbad\n"
" movabs $0x66778899aabbccdd, %rax\n cmp %rax, %rdi\n jne .Lbad\n"
" movabs $0x778899aabbccddee, %rax\n cmp %rax, %rsi\n jne .Lbad\n"
" mov %r10d, %eax\n jmp .Ldone\n"
".Lbad:\n mov $-99, %eax\n"
".Ldone:\n"
" pop %rsi\n pop %rdi\n pop %r15\n pop %r14\n pop %r13\n"
" pop %r12\n pop %rbx\n"
" ret\n");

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
    if (argc < 3) {
        fprintf(stderr, "usage mode fichier [outCap] [workCap] [budget] [ext]\n");
        return 2;
    }
    int mode = atoi(argv[1]);
    if (mode < 0 || mode > 18) return 2;
    FILE *f = fopen(argv[2], "rb");
    if (!f) { perror("fopen"); return 2; }
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    if (len < 0) len = 0;
    uint8_t *buf = guard_alloc(len > 0 ? len : 1, len > 0 ? len : 0);
    if (len > 0 && fread(buf, 1, len, f) != (size_t)len) return 2;
    fclose(f);
    size_t pixCap = argc > 3 ? strtoull(argv[3], NULL, 10) : (16u << 20);
    size_t workCap = argc > 4 ? strtoull(argv[4], NULL, 10) : (16u << 20);
    uint8_t *pix = guard_alloc(pixCap ? pixCap : 1, pixCap);
    uint8_t *work = guard_alloc(workCap ? workCap : 1, workCap);
    Info info; memset(&info, 0, sizeof(info));
    info.outPtr = pix; info.outCap = pixCap;
    info.workPtr = work; info.workSize = workCap;
    if (argc > 5) info.budget = strtoll(argv[5], NULL, 10);
    const char *ext = argc > 6 ? argv[6] : NULL;
    int rc = f_check(functab[mode], buf, len, 160, &info, ext);
    printf("rc=%d src=%ux%u out=%ux%u detail=%u fmt=%c workNeeded=%llu budget=%lld\n",
           rc, info.srcW, info.srcH, info.outW, info.outH, info.detail,
           info.fmt ? (char)info.fmt : '-',
           (unsigned long long)info.workNeeded, (long long)info.budget);
    return (rc >= 0 && rc <= 4) ? 0 : 1;
}
