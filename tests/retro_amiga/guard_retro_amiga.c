/* Harnais guard retro_amiga : pages PROT_NONE immediatement apres
 * fichier/pixels/work (toute lecture/ecriture hors bornes = SIGSEGV),
 * sentinelles dans les registres callee-saved Win64.
 * Usage : guard_retro_amiga a fichier [outCap] [workCap] [budget]
 * Affiche rc/src/out/detail/fmt/workNeeded/budget, retour 0 si
 * rc dans 0..4 et registres preserves. */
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
extern __attribute__((ms_abi)) int DecodeRetroAmigaNative(
    const uint8_t*, uint64_t, uint32_t, Info*);
extern int ra_check_regs(const uint8_t*, uint64_t, uint32_t, Info*);
__asm__(
".text\n"
".globl ra_check_regs\n"
"ra_check_regs:\n"
" push %rbx\n push %r12\n push %r13\n push %r14\n push %r15\n"
" push %rdi\n push %rsi\n"
" mov %rcx, %r9\n mov %rdx, %r8\n mov %rsi, %rdx\n mov %rdi, %rcx\n"
" movabs $0x1122334455667788, %rbx\n"
" movabs $0x2233445566778899, %r12\n"
" movabs $0x33445566778899aa, %r13\n"
" movabs $0x445566778899aabb, %r14\n"
" movabs $0x5566778899aabbcc, %r15\n"
" movabs $0x66778899aabbccdd, %rdi\n"
" movabs $0x778899aabbccddee, %rsi\n"
" sub $32, %rsp\n"
" call DecodeRetroAmigaNative\n"
" add $32, %rsp\n"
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
    if (argc < 3) { fprintf(stderr, "usage a fichier [outCap] [workCap] [budget]\n"); return 2; }
    FILE *f = fopen(argv[2], "rb");
    if (!f) { perror("fopen"); return 2; }
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    if (len < 0) len = 0;
    uint8_t *buf = guard_alloc(len > 0 ? len : 1, len > 0 ? len : 0);
    if (len > 0 && fread(buf, 1, len, f) != (size_t)len) return 2;
    fclose(f);
    size_t pixCap = argc > 3 ? strtoull(argv[3], NULL, 10) : (8u << 20);
    size_t workCap = argc > 4 ? strtoull(argv[4], NULL, 10) : (8u << 20);
    uint8_t *pix = guard_alloc(pixCap ? pixCap : 1, pixCap);
    uint8_t *work = guard_alloc(workCap ? workCap : 1, workCap);
    Info info; memset(&info, 0, sizeof(info));
    info.outPtr = pix; info.outCap = pixCap;
    info.workPtr = work; info.workSize = workCap;
    if (argc > 5) info.budget = strtoll(argv[5], NULL, 10);
    int rc = ra_check_regs(buf, len, 160, &info);
    printf("rc=%d src=%ux%u out=%ux%u detail=%u fmt=%c workNeeded=%llu budget=%lld\n",
           rc, info.srcW, info.srcH, info.outW, info.outH, info.detail,
           info.fmt ? (char)info.fmt : '-',
           (unsigned long long)info.workNeeded, (long long)info.budget);
    return (rc >= 0 && rc <= 4) ? 0 : 1;
}
