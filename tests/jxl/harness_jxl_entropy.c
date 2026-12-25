// Harnais de test chantier JXL A (headers + entropie).
// Modes :
//   headers FILE                 codestream + frames + TOC, dump cle=valeur
//   entropy FILE NCTX NVAL CTXFILE|- MULT
//                                decode NVAL valeurs, dump code/valeurs/final
//   fuzz-headers FILE            idem headers, entree/work en guard-page
//   fuzz-entropy FILE NCTX       header entropie + 4096 valeurs, guard-page
//   alias FREQFILE LOG_ALPHA     construit la table alias, dump entrees
//   perm LEHMERFILE              applique la permutation, dump
// Tout acces hors bornes = SIGSEGV (pages PROT_NONE apres les buffers).
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/mman.h>
#include <unistd.h>

#define MS __attribute__((ms_abi))
extern MS int JxlE_InitReader(void*, const uint8_t*, uint64_t);
extern MS int JxlE_SetWork(void*, void*, uint64_t);
extern MS int JxlE_SetWindow(void*, uint32_t*, uint64_t);
extern MS int JxlE_SetDistanceMultiplier(void*, uint32_t);
extern MS int JxlE_FindCodestream(const uint8_t*, uint64_t, uint64_t*, uint64_t*);
extern MS int JxlE_ParseCodestreamHeader(void*, void*);
extern MS int JxlE_ParseFrameHeader(void*, void*);
extern MS int JxlE_ParseTOC(void*, void*, uint32_t*, uint32_t, uint32_t*);
extern MS int JxlE_ReadEntropyHeader(void*, void*, uint32_t);
extern MS int JxlE_EntropyInitDecoder(void*, void*);
extern MS int JxlE_DecodeValues(void*, void*, const uint16_t*, uint32_t, uint32_t*);
extern MS int JxlE_EntropyFinish(void*, void*, uint32_t*);
extern MS int JxlE_BuildAlias(const uint16_t*, uint32_t, uint32_t, void*);
extern MS int JxlE_ApplyPermutation(const uint32_t*, uint32_t, uint32_t*);

static uint8_t *guard_alloc(size_t cap, size_t used) {
    long ps = sysconf(_SC_PAGESIZE);
    size_t total = ((cap + ps - 1) / ps) * ps;
    uint8_t *base = mmap(NULL, total + ps, PROT_READ|PROT_WRITE,
                         MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
    if (base == MAP_FAILED) { perror("mmap"); exit(2); }
    mprotect(base + total, ps, PROT_NONE);
    return base + total - used;   // fin du buffer colle a la guard page
}

static uint8_t *read_file(const char *path, size_t *len, int guard) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(2); }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf;
    if (guard) buf = guard_alloc(n ? n : 1, n);
    else buf = malloc(n ? n : 1);
    if (n && fread(buf, 1, n, f) != (size_t)n) { perror("fread"); exit(2); }
    fclose(f);
    *len = n;
    return buf;
}

static uint32_t u32at(const uint8_t *p, size_t off) {
    uint32_t v; memcpy(&v, p + off, 4); return v;
}
static uint64_t u64at(const uint8_t *p, size_t off) {
    uint64_t v; memcpy(&v, p + off, 8); return v;
}

static int mode_headers(const char *path, int guard) {
    size_t len;
    uint8_t *buf = read_file(path, &len, guard);
    uint64_t off = 0, clen = 0;
    int code = JxlE_FindCodestream(buf, len, &off, &clen);
    printf("find_code=%d\nfind_off=%llu\nfind_len=%llu\n", code,
           (unsigned long long)off, (unsigned long long)clen);
    if (code) return 0;
    static uint8_t state[256], info[1024];
    size_t work_cap = 1 << 20;
    uint8_t *work = guard ? guard_alloc(work_cap, work_cap) : malloc(work_cap);
    code = JxlE_InitReader(state, buf + off, clen);
    printf("init_code=%d\n", code);
    JxlE_SetWork(state, work, work_cap);
    code = JxlE_ParseCodestreamHeader(state, info);
    printf("header_code=%d\n", code);
    printf("width=%u\nheight=%u\norientation=%u\nbit_depth=%u\nbit_depth_float=%u\n",
           u32at(info,0), u32at(info,4), u32at(info,8), u32at(info,12), u32at(info,16));
    printf("num_extra=%u\nxyb=%u\ncolour_space=%u\nwhite_point=%u\nprimaries=%u\ntransfer=%u\n",
           u32at(info,28), u32at(info,32), u32at(info,36), u32at(info,40),
           u32at(info,44), u32at(info,48));
    printf("want_icc=%u\nextra_fields=%u\nhave_animation=%u\ntps_num=%u\ntps_den=%u\nloops=%u\n",
           u32at(info,64), u32at(info,68), u32at(info,72), u32at(info,76),
           u32at(info,80), u32at(info,84));
    printf("have_preview=%u\npreview_w=%u\npreview_h=%u\ntone_present=%u\ntone_default=%u\n",
           u32at(info,92), u32at(info,96), u32at(info,100), u32at(info,116), u32at(info,120));
    printf("colour_custom=%u\nhave_gamma=%u\ngamma=%u\n", u32at(info,148),
           u32at(info,56), u32at(info,60));
    for (uint32_t i = 0; i < u32at(info,28) && i < 16; i++) {
        const uint8_t *ec = info + 432 + i*32;
        printf("ec%u_type=%u\nec%u_bps=%u\nec%u_dim_shift=%u\nec%u_alpha_assoc=%u\n",
               i, u32at(ec,0), i, u32at(ec,4), i, u32at(ec,16), i, u32at(ec,20));
    }
    printf("bitpos=%llu\n", (unsigned long long)u64at(state,16));
    if (code) return 0;
    for (int frame = 0; frame < 16; frame++) {
        code = JxlE_ParseFrameHeader(state, info);
        printf("frame%d_code=%d\n", frame, code);
        if (code) break;
        printf("frame%d_type=%u\nframe%d_encoding=%u\nframe%d_flags=%llu\n",
               frame, u32at(info,160), frame, u32at(info,164), frame,
               (unsigned long long)u64at(info,168));
        printf("frame%d_upsampling=%u\nframe%d_group_shift=%u\nframe%d_passes=%u\n",
               frame, u32at(info,184), frame, u32at(info,188), frame, u32at(info,200));
        printf("frame%d_crop=%u\nframe%d_x0=%d\nframe%d_y0=%d\nframe%d_w=%u\nframe%d_h=%u\n",
               frame, u32at(info,212), frame, (int)u32at(info,216),
               frame, (int)u32at(info,220), frame, u32at(info,224), frame, u32at(info,228));
        printf("frame%d_blending=%u\nframe%d_is_last=%u\nframe%d_save_ref=%u\nframe%d_duration=%u\n",
               frame, u32at(info,232), frame, u32at(info,256),
               frame, u32at(info,260), frame, u32at(info,268));
        printf("frame%d_name_len=%u\nframe%d_name=%s\n", frame, u32at(info,276),
               frame, (const char*)info + 280);
        static uint32_t sizes[65536], perm[65536];
        code = JxlE_ParseTOC(state, info, sizes, 65536, perm);
        printf("frame%d_toc_code=%d\n", frame, code);
        if (code) break;
        uint32_t entries = u32at(info,380);
        printf("frame%d_toc_entries=%u\nframe%d_toc_permuted=%u\n",
               frame, entries, frame, u32at(info,384));
        printf("frame%d_groups=%ux%u\nframe%d_lf_groups=%ux%u\nframe%d_group_dim=%u\n",
               frame, u32at(info,408), u32at(info,412),
               frame, u32at(info,416), u32at(info,420), frame, u32at(info,424));
        printf("frame%d_toc_start=%llu\nframe%d_toc_total=%llu\n",
               frame, (unsigned long long)u64at(info,392),
               frame, (unsigned long long)u64at(info,400));
        printf("frame%d_sizes=", frame);
        for (uint32_t i = 0; i < entries; i++) printf("%s%u", i?",":"", sizes[i]);
        printf("\nframe%d_perm=", frame);
        for (uint32_t i = 0; i < entries; i++) printf("%s%u", i?",":"", perm[i]);
        printf("\n");
        uint64_t next = (u64at(info,392) + u64at(info,400)) * 8;
        printf("frame%d_end_bitpos=%llu\nframe%d_file_bits=%llu\n",
               frame, (unsigned long long)next, frame,
               (unsigned long long)clen * 8);
        if (u32at(info,256)) break;          // is_last
        if (next >= clen * 8) { printf("frame%d_truncated=1\n", frame); break; }
        memcpy(state + 16, &next, 8);        // sauter les sections
    }
    return 0;
}

static int mode_entropy(const char *path, uint32_t nctx, uint32_t nval,
                        const char *ctxpath, uint32_t mult, int guard) {
    size_t len;
    uint8_t *buf = read_file(path, &len, guard);
    static uint8_t state[256], code_s[512];
    size_t work_cap = 4 << 20;
    uint8_t *work = guard ? guard_alloc(work_cap, work_cap) : malloc(work_cap);
    uint32_t *window = malloc((1<<20) * 4);
    uint32_t *out = malloc((nval ? nval : 1) * 4);
    uint16_t *ctx = NULL;
    if (ctxpath && strcmp(ctxpath, "-")) {
        size_t clen;
        ctx = (uint16_t*)read_file(ctxpath, &clen, 0);
    }
    int code = JxlE_InitReader(state, buf, len);
    JxlE_SetWork(state, work, work_cap);
    JxlE_SetWindow(state, window, 1<<20);
    JxlE_SetDistanceMultiplier(state, mult);
    code = JxlE_ReadEntropyHeader(state, code_s, nctx);
    printf("header_code=%d\n", code);
    printf("num_clusters=%u\nuse_prefix=%u\nlog_alpha=%u\nlz77=%u\nmin_symbol=%u\nmin_length=%u\ndegenerate=%u\n",
           u32at(code_s,8), u32at(code_s,12), u32at(code_s,16), u32at(code_s,20),
           u32at(code_s,24), u32at(code_s,28), u32at(code_s,36));
    printf("total_contexts=%u\n", u32at(code_s,4));
    if (code_s && u64at(code_s,48)) {
        printf("context_map=");
        const uint8_t *map = (const uint8_t*)(uintptr_t)u64at(code_s,48);
        for (uint32_t i = 0; i < u32at(code_s,4); i++)
            printf("%s%u", i?",":"", map[i]);
        printf("\n");
    }
    printf("bitpos_after_header=%llu\n", (unsigned long long)u64at(state,16));
    if (code) return 0;
    code = JxlE_EntropyInitDecoder(state, code_s);
    printf("init_code=%d\nans_state=%u\n", code, u32at(code_s,40));
    if (code) return 0;
    code = JxlE_DecodeValues(state, code_s, ctx, nval, out);
    printf("decode_code=%d\nvalues=", code);
    if (!code) for (uint32_t i = 0; i < nval; i++) printf("%s%u", i?",":"", out[i]);
    printf("\nbitpos=%llu\n", (unsigned long long)u64at(state,16));
    uint32_t final_state = 0;
    int fcode = JxlE_EntropyFinish(state, code_s, &final_state);
    printf("finish_code=%d\nfinal_state=%u\nwork_used=%llu\n", fcode, final_state,
           (unsigned long long)u64at(state,48));
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage\n"); return 2; }
    if (!strcmp(argv[1], "headers")) return mode_headers(argv[2], 0);
    if (!strcmp(argv[1], "fuzz-headers")) return mode_headers(argv[2], 1);
    if (!strcmp(argv[1], "entropy"))
        return mode_entropy(argv[2], atoi(argv[3]), atoi(argv[4]), argv[5],
                            atoi(argv[6]), 0);
    if (!strcmp(argv[1], "fuzz-entropy"))
        return mode_entropy(argv[2], atoi(argv[3]), 4096, "-", 0, 1);
    if (!strcmp(argv[1], "alias")) {
        size_t len;
        uint16_t *freq = (uint16_t*)read_file(argv[2], &len, 0);
        uint32_t log_alpha = atoi(argv[3]);
        uint32_t size = 1u << log_alpha;
        uint8_t *alias = malloc(size * 16);
        int code = JxlE_BuildAlias(freq, len/2, log_alpha, alias);
        printf("code=%d\n", code);
        for (uint32_t i = 0; i < size && !code; i++) {
            const uint8_t *e = alias + i*16;
            uint16_t cutoff, sym, f0, f1; int16_t off;
            memcpy(&cutoff, e, 2); memcpy(&sym, e+2, 2);
            memcpy(&off, e+4, 2); memcpy(&f0, e+8, 2); memcpy(&f1, e+10, 2);
            printf("entry%u=%u,%u,%d,%u,%u\n", i, cutoff, sym, off, f0, f1);
        }
        return 0;
    }
    if (!strcmp(argv[1], "perm")) {
        size_t len;
        uint32_t *lehmer = (uint32_t*)read_file(argv[2], &len, 0);
        uint32_t n = len/4;
        uint32_t *perm = malloc(n*4 ? n*4 : 4);
        int code = JxlE_ApplyPermutation(lehmer, n, perm);
        printf("code=%d\nperm=", code);
        if (!code) for (uint32_t i = 0; i < n; i++) printf("%s%u", i?",":"", perm[i]);
        printf("\n");
        return 0;
    }
    fprintf(stderr, "mode inconnu\n");
    return 2;
}
