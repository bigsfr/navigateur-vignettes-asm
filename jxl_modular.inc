; ============================================================================
; jxl_modular.inc - decodeur JPEG XL Modular lossless maison, 100% NASM
; x86-64 Haswell (scalaire), aucune librairie, aucun appel systeme.
; Chantier JXL B (v55), integre en v56 via jxl.inc (RAPPORT-JXL-V56.md).
; Primitives bit/ANS/prefix locales prefixees JxlM (jxl_entropy.inc est
; developpe en parallele, API inconnue : aucune dependance).
;
; API Win64 :
;   JxlModularDecode(rcx=buf codestream nu, rdx=len, r8=out BGRA,
;                    r9=info) -> eax
;   1 ok : BGRA width*height*4 octets dans out.
;   0 entree invalide / refus propre (detail pose).
;   2 outCap insuffisant (width/height poses).
;   3 work insuffisant (workNeeded pose, croissant a chaque relance :
;     relancer avec workSize >= workNeeded jusqu'a autre code).
;   4 variante valide mais hors sous-ensemble prouve (detail pose).
;
; info : 128 octets, champs d'entree preserves, autres ecrases.
;   +0   u32 width          (sortie)
;   +4   u32 height         (sortie)
;   +8   u32 src_width      (sortie, = width : pas de crop/upsampling)
;   +12  u32 src_height     (sortie)
;   +16  u64 outCap         (ENTREE : capacite de out en octets)
;   +24  u64 workPtr        (ENTREE : buffer de travail, aligne 16)
;   +32  u64 workSize       (ENTREE : taille de workPtr)
;   +40  u64 workNeeded     (sortie)
;   +48  u32 detail         (sortie, codes JXLM_D_* ci-dessous)
;   +52  u32 channels       (sortie : canaux couleur + extra)
;   +56  u32 bit_depth      (sortie)
;   +60  u32 extra_channels (sortie)
;   +64  u32 groups_x       (sortie)
;   +68  u32 groups_y       (sortie)
;   +72  u32 flags          (sortie : 1 palette, 2 RCT, 4 squeeze,
;                            8 prefix, 16 ANS, 32 weighted, 64 groupes,
;                            128 alpha)
;   +76  u32 tree_leaves    (sortie, arbre global ou dernier local)
;   +80  u32 coded_channels (sortie)
;   +84  u32 transforms     (sortie, flux global)
;   +88  u32 group_dim      (sortie)
;   +92  u32 colour_space   (sortie : 0 RGB, 1 gris)
;   +96  u32 alpha_present  (sortie)
;   +100 .. +127 reserves (mis a zero)
;
; Sous-ensemble vise (voir RAPPORT-JXL-MODULAR.md pour le prouve exact) :
; codestream nu FF 0A, Modular lossless, 8 bits, gris/RGB + alpha extra
; channel non premultiplie, arbre MA (proprietes 0..15 + canaux de
; reference), predicteurs 0..13 (gradient, weighted...), RCT 0..41,
; palette (explicite, implicite, delta), squeeze, groupes 128..1024,
; entropie ANS + prefix codes, context maps simples/complexes.
; Refus propre (retour 4) : conteneur ISOBMFF, XYB/YCbCr/ICC, VarDCT,
; animation/preview, profondeur != 8, extra channel non-alpha ou
; dim_shift != 0 ou alpha premultiplie, upsampling/crop/blending,
; passes multiples, flags patches/splines/noise/LF, restauration
; gab/EPF active, TOC permute, LZ77 entropique, LfGroup non vide,
; orientation != 1.
; Bornes : len <= 256 Mio, dimensions 1..8192 par axe, <= 16 Mpx,
; canaux codes <= 96, transforms <= 64/flux, noeuds d'arbre <= 8192,
; clusters <= 256, alphabet prefix <= 32768. Toute lecture bornee par
; la section/le fichier, toute ecriture bornee par outCap/workSize
; verifies. Etat ANS final verifie (0x130000) : un flux incoherent
; est refuse, jamais rendu partiellement comme valide.
; Registres callee-saved preserves (rbx, rbp, rdi, rsi, r12-r15).
; Convention interne : rbx = contexte (work+0), preserve par toutes
; les fonctions JxlM_* ; eax = 0 ok / 1 echec (detail+ret dans ctx)
; sauf mention contraire.
; ============================================================================

%define JXLM_D_OK        0
%define JXLM_D_HEADER    1
%define JXLM_D_DIMS      2
%define JXLM_D_META      3
%define JXLM_D_FRAME     4
%define JXLM_D_TOC       5
%define JXLM_D_ENTROPY   6
%define JXLM_D_ANS       7
%define JXLM_D_PREFIX    8
%define JXLM_D_CTXMAP    9
%define JXLM_D_TREE      10
%define JXLM_D_TRANSFORM 11
%define JXLM_D_CHANNEL   12
%define JXLM_D_FINAL     13
%define JXLM_D_PALETTE   14
%define JXLM_D_SQUEEZE   15
%define JXLM_D_GROUP     16
%define JXLM_D_WORK      17
%define JXLM_D_OUTCAP    18
%define JXLM_D_LZ77      19
%define JXLM_D_COLOUR    20

; ---- contexte (work+0, 64 Kio fixes, bump ensuite) ----
%define JM_BUF        0
%define JM_LEN        8
%define JM_OUT        16
%define JM_INFO       24
%define JM_WORK       32
%define JM_WORKSIZE   40
%define JM_BUMP       48
%define JM_BITPOS     56
%define JM_BITEND     64
%define JM_DETAIL     72
%define JM_RET        76
%define JM_W          80
%define JM_H          84
%define JM_BPS        88
%define JM_EXTRA      92
%define JM_SPACE      96
%define JM_XYB        100
%define JM_ORIENT     104
%define JM_NCOLOR     108
%define JM_GROUPDIM   112
%define JM_NGX        116
%define JM_NGY        120
%define JM_NPASS      124
%define JM_NLF        128
%define JM_TOCCNT     132
%define JM_FLAGS      136
%define JM_LEAVES     140
%define JM_MAXPROP    144
%define JM_ALPHAIDX   148
%define JM_GTREE      152
%define JM_GRESID     160
%define JM_TOCPTR     168
%define JM_DATASTART  176
%define JM_CODEDCNT   184
%define JM_CODEDNBM   188
%define JM_CURCNT     192
%define JM_CURNBM     196
%define JM_INITCNT    200
%define JM_TRANSSCNT  204
%define JM_TRANSGCNT  208
%define JM_DSLAST     212
%define JM_DSMAX      216
%define JM_DSSID      220
%define JM_UNDOCNT    224
%define JM_WPG        232          ; 11 dwords
%define JM_WPCUR      276          ; 11 dwords
%define JM_WPUNDO     320          ; qword ptr
%define JM_UNDOBASE   328          ; qword ptr
%define JM_DSTREE     336
%define JM_DSRESID    344
%define JM_CHPTR      352
%define JM_CHIDX      360
%define JM_REFSCNT    364
%define JM_RX         368
%define JM_RY         372
%define JM_RW         376
%define JM_RH         380
%define JM_GRADIENT   384
%define JM_NBW        388
%define JM_NBN        392
%define JM_NBNW       396
%define JM_NBNE       400
%define JM_NBNN       404
%define JM_NBWW       408
%define JM_NBNEE      412
%define JM_MAXERR     416
%define JM_WPRAW      420
%define JM_SUB        424          ; 4 dwords
%define JM_PREVTRUE   440
%define JM_CURTRUE    448
%define JM_PREVPE     456
%define JM_CURPE      464
%define JM_MARK       472
%define JM_TMPQ       480
%define JM_TMPQ2      488
%define JM_TMPD       496
%define JM_TMPD2      500
%define JM_EHDEPTH    504
%define JM_SINGLE     508          ; groupe unique bool
%define JM_GLOBALLAST 524          ; prefixe global decode (canaux)

%define JM_INIT       0x1000       ; 96 descripteurs canal de 64 o
%define JM_CUR        0x2800
%define JM_CODED      0x4000
%define JM_TMPCH      0x5800
%define JM_TRANSS     0x7000       ; 64 transforms de 32 o
%define JM_TRANSG     0x7800
%define JM_PROPS      0x8000       ; 80 dwords
%define JM_REFS       0x8200       ; 16 qwords
%define JM_EXINFO     0x8400       ; 8 * 32 o
%define JM_COUNTS     0x8800       ; 256 dwords scratch
%define JM_LOGCNT     0x8C00       ; 256 dwords scratch
%define JM_STACK      0x9000       ; 512 dwords scratch alias
%define JM_CTXSIZE    0x10000
%define JM_MAXCH      96
%define JM_MAXTRANS   64
%define JM_MAXNODES   8192

; descripteur canal (64 o) : +0 data q, +8 w, +12 h, +16 hshift,
; +20 vshift, +24 meta, +28 orig, +32 rect_x0, +36 rect_y0
; transform (32 o) : +0 kind, +4 begin, +8 a, +12 b, +16 c, +20 d,
; +24 steps q (squeeze)
; en-tete entropie (512 o) : +0 nctx, +4 nclusters, +8 use_prefix,
; +12 log_alpha, +16 state, +20 lz, +24 clusters q, +32 ctxmap[256]
; cluster (64 o) : +0 split b, +1 msb b, +2 lsb b, +3 type b,
; +4 alphabet, +8 data q, +16 counts/symbols q, +24 prefix counts
; 16*u16, +56 single i32, +60 maxlen
; arbre (64 o) : +0 nodes q, +8 count, +12 leaves, +16 max_prop
; noeud (32 o) : +0 prop, +4 split, +8 left, +12 pred, +16 off,
; +20 mult, +24 leaf

section .rdata
align 8
; distributions U32 : 4 entrees (dd nbits|-1, dd valeur/offset)
JxlM_DistEnum:    dd -1,0, -1,1, 4,2, 6,18
JxlM_DistSize:    dd 9,1, 13,1, 18,1, 30,1
JxlM_DistBpsI:    dd -1,8, -1,10, -1,12, 6,1
JxlM_DistBpsF:    dd -1,32, -1,16, -1,24, 6,1
JxlM_DistExp:     dd -1,8, -1,8, -1,8, 4,1
JxlM_DistExtra:   dd -1,0, -1,1, 4,2, 12,1
JxlM_DistDimSh:   dd -1,0, -1,3, -1,4, 3,1
JxlM_DistCfa:     dd -1,1, 2,0, 4,3, 8,19
JxlM_DistXY:      dd 19,0, 19,524288, 20,1048576, 21,2097152
JxlM_DistName:    dd -1,0, 4,0, 5,16, 10,48
JxlM_DistUp:      dd -1,1, -1,2, -1,4, -1,8
JxlM_DistPass:    dd -1,1, -1,2, -1,3, 3,4
JxlM_DistBlend:   dd -1,0, -1,1, -1,2, 2,3
JxlM_DistBlendA:  dd -1,0, -1,1, -1,2, 3,3
JxlM_DistSource:  dd -1,0, -1,1, -1,2, -1,3
JxlM_DistTransNb: dd -1,0, -1,1, 4,2, 8,18
JxlM_DistKind:    dd -1,0, -1,1, -1,2, -1,3
JxlM_DistChan:    dd 3,0, 6,8, 10,72, 13,1096
JxlM_DistRct:     dd -1,6, 2,0, 4,2, 6,10
JxlM_DistPalNum:  dd -1,1, -1,3, -1,4, 13,1
JxlM_DistPalNbc:  dd 8,0, 10,256, 12,1280, 16,5376
JxlM_DistPalNbd:  dd -1,0, 8,1, 10,257, 16,1281
JxlM_DistSqzNs:   dd -1,0, 4,1, 6,9, 8,41
JxlM_DistSqzNum:  dd -1,1, -1,2, -1,3, 4,4
JxlM_DistToc:     dd 10,0, 14,1024, 22,17408, 30,4211712
JxlM_Ratios:      db 0,0, 1,1, 12,10, 4,3, 3,2, 16,9, 5,4, 2,1
JxlM_CLOrder:     db 1,2,3,4,0,5,17,6,16,7,8,9,10,11,12,13,14,15
JxlM_CLLen:       db 2,2,2,3,2,2,2,4,2,2,2,3,2,2,2,4
JxlM_CLVal:       db 0,4,3,2,0,4,3,1,0,4,3,2,0,4,3,5
JxlM_LogCntLen:   db 5,4,4,4,4,4,3,3,3,3,3,6,7,7
JxlM_LogCntCode:  db 17,11,15,3,9,7,4,2,5,6,0,33,1,65
align 4
JxlM_DivLookup:
%assign JXLM_I 0
%rep 64
    dd 16777216/(JXLM_I+1)
%assign JXLM_I JXLM_I+1
%endrep
; palette delta implicite (72 entrees RGB signees, constante du format)
JxlM_DeltaPal:
    db 0,0,0, 4,4,4, 11,0,0, 0,0,-13, 0,-12,0, -10,-10,-10
    db -18,-18,-18, -27,-27,-27, -18,-18,0, 0,0,-32, -32,0,0
    db -37,-37,-37, 0,-32,-32, 24,24,45, 50,50,50, -45,-24,-24
    db -24,-45,-45, 0,-24,-24, -34,-34,0, -24,0,-24, -45,-45,-24
    db 64,64,64, -32,0,-32, 0,-32,0, -32,0,32, -24,-45,-24
    db 45,24,45, 24,-24,-45, -45,-24,24, 80,80,80, 64,0,0
    db 0,0,-64, 0,-64,-64, -24,-24,45, 96,96,96, 64,64,0
    db 45,-24,-24, 34,-34,0, 112,112,112, 24,-45,-45, 45,45,-24
    db 0,-32,32, 24,-24,45, 0,96,96, 45,-24,24, 24,-45,-24
    db -24,-45,24, 0,-64,0, 96,0,0, 128,128,128, 64,0,64
    db -112,-112,-112, 96,96,0, -36,-36,36, 45,-24,-45, 45,-45,-24
    db 0,0,-96, 0,128,128, 0,96,0, 45,24,-45, -128,0,0
    db 24,-45,24, -45,24,-45, 64,0,-64, 64,-64,-64, 96,0,96
    db 45,-45,24, 24,45,-45, 64,64,-64, 128,128,0, 0,0,-128
    db -24,45,-45
section .text

; ---- helpers -------------------------------------------------------------
; JxlM_Fail(ecx=detail, edx=ret) -> eax=1
JxlM_Fail:
    mov [rbx+JM_DETAIL], ecx
    mov [rbx+JM_RET], edx
    mov eax, 1
    ret

; JxlM_CheckErr -> eax = detail ? 1 : 0
JxlM_CheckErr:
    xor eax, eax
    cmp dword [rbx+JM_DETAIL], 0
    je .ok
    inc eax
.ok:
    ret

; JxlM_Bits(ecx=n 0..32) -> eax valeur LSB-first, borne par JM_BITEND.
; EOF : detail pose (si libre), retour 0, bitpos colle a bitend.
JxlM_Bits:
    test ecx, ecx
    jz .zero
    cmp ecx, 32
    ja .eof
    mov rax, [rbx+JM_BITPOS]
    mov rdx, rax
    add rdx, rcx
    cmp rdx, [rbx+JM_BITEND]
    ja .eof
    mov [rbx+JM_BITPOS], rdx
    ; rax=pos, ecx=n ; resultat r8d, decalage r9d
    xor r8d, r8d
    xor r9d, r9d
    mov r10, [rbx+JM_BUF]
.loop:
    test ecx, ecx
    jz .done
    mov rdx, rax
    shr rdx, 3
    movzx edx, byte [r10+rdx]
    mov r11d, eax
    and r11d, 7
    ; prendre k = min(n, 8-offset)
    mov esi, 8
    sub esi, r11d
    cmp esi, ecx
    cmova esi, ecx
    mov ecx, ecx            ; n restant dans ecx (sauve ci-dessous)
    push rcx
    mov ecx, r11d
    shr edx, cl
    mov ecx, esi
    mov edi, 1
    shl edi, cl
    dec edi
    and edx, edi
    mov ecx, r9d
    shl edx, cl
    or r8d, edx
    pop rcx
    sub ecx, esi
    add r9d, esi
    mov eax, eax
    add rax, rsi
    jmp .loop
.done:
    mov eax, r8d
    ret
.zero:
    xor eax, eax
    ret
.eof:
    mov rax, [rbx+JM_BITEND]
    mov [rbx+JM_BITPOS], rax
    cmp dword [rbx+JM_DETAIL], 0
    jne .zero
    mov dword [rbx+JM_DETAIL], JXLM_D_HEADER
    mov dword [rbx+JM_RET], 0
    xor eax, eax
    ret

JxlM_Bool:
    mov ecx, 1
    jmp JxlM_Bits

; JxlM_U32Dist(rcx=table 4*(nbits|-1, valeur)) -> eax
JxlM_U32Dist:
    push rcx
    mov ecx, 2
    call JxlM_Bits
    pop rcx
    lea rcx, [rcx+rax*8]
    mov edx, [rcx]
    cmp edx, -1
    je .val
    push qword [rcx+4]      ; offset (dword haut ignore)
    mov ecx, edx
    call JxlM_Bits
    pop rcx
    add eax, ecx
    ret
.val:
    mov eax, [rcx+4]
    ret

JxlM_Enum:
    lea rcx, [JxlM_DistEnum]
    jmp JxlM_U32Dist

; JxlM_U64 -> rax
JxlM_U64:
    push r12
    push r13
    mov ecx, 2
    call JxlM_Bits
    test eax, eax
    jz .zero
    cmp eax, 1
    je .s1
    cmp eax, 2
    je .s2
    mov ecx, 12
    call JxlM_Bits
    mov r12, rax
    mov r13d, 12
.loop:
    mov ecx, 1
    call JxlM_Bits
    test eax, eax
    jz .done
    cmp r13d, 60
    je .last
    mov ecx, 8
    call JxlM_Bits
    mov ecx, r13d
    shl rax, cl
    or r12, rax
    add r13d, 8
    jmp .loop
.last:
    mov ecx, 4
    call JxlM_Bits
    shl rax, 60
    or r12, rax
.done:
    mov rax, r12
    pop r13
    pop r12
    ret
.s1:
    mov ecx, 4
    call JxlM_Bits
    lea rax, [rax+1]
    pop r13
    pop r12
    ret
.s2:
    mov ecx, 8
    call JxlM_Bits
    lea rax, [rax+17]
    pop r13
    pop r12
    ret
.zero:
    xor eax, eax
    pop r13
    pop r12
    ret

JxlM_Align:
    mov rax, [rbx+JM_BITPOS]
    add rax, 7
    and rax, -8
    cmp rax, [rbx+JM_BITEND]
    ja .eof
    mov [rbx+JM_BITPOS], rax
    xor eax, eax
    ret
.eof:
    mov ecx, JXLM_D_HEADER
    xor edx, edx
    jmp JxlM_Fail

; sauter ecx octets (bits), borne
JxlM_SkipBytes:
    mov rax, [rbx+JM_BITPOS]
    mov edx, ecx
    shl rdx, 3
    add rax, rdx
    cmp rax, [rbx+JM_BITEND]
    ja .eof
    mov [rbx+JM_BITPOS], rax
    xor eax, eax
    ret
.eof:
    mov ecx, JXLM_D_HEADER
    xor edx, edx
    jmp JxlM_Fail

JxlM_NameSkip:
    lea rcx, [JxlM_DistName]
    call JxlM_U32Dist
    mov ecx, eax
    jmp JxlM_SkipBytes

; extensions : masque U64, longueurs U64, sauts bornes
JxlM_Extensions:
    push r12
    push r13
    call JxlM_U64
    mov r12, rax
    xor r13d, r13d
.loop:
    cmp r13d, 64
    jae .done
    bt r12, r13
    jnc .next
    call JxlM_U64           ; longueur en octets
    mov rcx, [rbx+JM_BITEND]
    sub rcx, [rbx+JM_BITPOS]
    shr rcx, 3
    cmp rax, rcx
    ja .eof
    shl rax, 3
    add [rbx+JM_BITPOS], rax
.next:
    inc r13d
    jmp .loop
.done:
    call JxlM_CheckErr
    pop r13
    pop r12
    ret
.eof:
    mov ecx, JXLM_D_HEADER
    xor edx, edx
    call JxlM_Fail
    pop r13
    pop r12
    ret

; JxlM_Alloc(rcx=taille) -> rax ptr zero, ou 0 (detail WORK, ret 3)
JxlM_Alloc:
    test rcx, rcx
    jnz .nz
    mov ecx, 16
.nz:
    add rcx, 15
    and rcx, -16
    mov rax, [rbx+JM_BUMP]
    lea rdx, [rax+rcx]
    cmp rdx, [rbx+JM_WORKSIZE]
    ja .need
    cmp rdx, rax
    jb .need
    mov [rbx+JM_BUMP], rdx
    add rax, [rbx+JM_WORK]
    push rax
    push rcx
    mov rdi, rax
    xor eax, eax
    rep stosb
    pop rcx
    pop rax
    ret
.need:
    lea rax, [rdx+0x100000]
    mov rcx, [rbx+JM_INFO]
    mov [rcx+40], rax
    mov dword [rbx+JM_DETAIL], JXLM_D_WORK
    mov dword [rbx+JM_RET], 3
    xor eax, eax
    ret

; JxlM_Unpack(eax=v) -> eax signe (pair v/2, impair -(v+1)/2)
JxlM_Unpack:
    test eax, 1
    jnz .odd
    shr eax, 1
    ret
.odd:
    inc eax
    shr eax, 1
    neg eax
    ret

; copie descripteur canal 64 o : rsi=src, rdi=dst (clobber rcx,rsi,rdi)
JxlM_CopyCh:
    mov ecx, 8
    rep movsq
    ret

; deplacer descripteurs : rsi=src, rdi=dst, rcx=nombre (memmove)
JxlM_MoveCh:
    test rcx, rcx
    jz .done
    shl rcx, 6
    cmp rdi, rsi
    ja .back
    rep movsb
    ret
.back:
    lea rsi, [rsi+rcx-1]
    lea rdi, [rdi+rcx-1]
    std
    rep movsb
    cld
.done:
    ret

; ---- en-tetes ------------------------------------------------------------
; SizeHeader -> JM_TMPD=x, JM_TMPD2=y ; eax 0/1
JxlM_SizeHeader:
    push r12
    push r13
    push r14
    call JxlM_Bool
    mov r14d, eax           ; small
    test eax, eax
    jz .big
    mov ecx, 5
    call JxlM_Bits
    lea r12d, [rax*8+8]     ; y
    jmp .ratio
.big:
    lea rcx, [JxlM_DistSize]
    call JxlM_U32Dist
    mov r12d, eax
.ratio:
    mov ecx, 3
    call JxlM_Bits
    mov r13d, eax
    test eax, eax
    jnz .derive
    test r14d, r14d
    jz .bigx
    mov ecx, 5
    call JxlM_Bits
    lea eax, [rax*8+8]      ; x explicite petit : div8 aussi
    mov [rbx+JM_TMPD], eax
    jmp .storey
.bigx:
    lea rcx, [JxlM_DistSize]
    call JxlM_U32Dist
    mov [rbx+JM_TMPD], eax
    jmp .storey
.derive:
    lea rcx, [JxlM_Ratios]
    movzx eax, byte [rcx+r13*2]
    movzx ecx, byte [rcx+r13*2+1]
    imul rax, r12
    lea rax, [rax+rcx-1]
    xor edx, edx
    div rcx
    mov [rbx+JM_TMPD], eax
.storey:
    mov [rbx+JM_TMPD2], r12d
    call JxlM_CheckErr
    pop r14
    pop r13
    pop r12
    ret

; BitDepth -> JM_TMPD=bps, JM_TMPD2=float ; eax 0/1
JxlM_BitDepth:
    call JxlM_Bool
    mov [rbx+JM_TMPD2], eax
    test eax, eax
    jnz .float
    lea rcx, [JxlM_DistBpsI]
    call JxlM_U32Dist
    mov [rbx+JM_TMPD], eax
    jmp JxlM_CheckErr
.float:
    lea rcx, [JxlM_DistBpsF]
    call JxlM_U32Dist
    mov [rbx+JM_TMPD], eax
    lea rcx, [JxlM_DistExp]
    call JxlM_U32Dist
    jmp JxlM_CheckErr

; ColourEncoding -> JM_SPACE ; eax 0/1 (ICC refuse retour 4)
JxlM_Colour:
    push r12
    call JxlM_Bool
    test eax, eax
    jz .parse
    mov dword [rbx+JM_SPACE], 0
    xor eax, eax
    pop r12
    ret
.parse:
    call JxlM_Bool          ; want_icc
    test eax, eax
    jnz .icc
    call JxlM_Enum
    mov [rbx+JM_SPACE], eax
    cmp eax, 2
    je .done                ; XYB : rien d'autre (refuse plus haut)
    call JxlM_Enum          ; white point
    cmp eax, 2
    jne .prim
    mov r12d, 2
.wxy:
    lea rcx, [JxlM_DistXY]
    call JxlM_U32Dist
    dec r12d
    jnz .wxy
.prim:
    cmp dword [rbx+JM_SPACE], 0
    jne .gamma
    call JxlM_Enum          ; primaries
    cmp eax, 2
    jne .gamma
    mov r12d, 6
.pxy:
    lea rcx, [JxlM_DistXY]
    call JxlM_U32Dist
    dec r12d
    jnz .pxy
.gamma:
    call JxlM_Bool          ; have_gamma
    test eax, eax
    jz .tf
    mov ecx, 24
    call JxlM_Bits
    jmp .intent
.tf:
    call JxlM_Enum
.intent:
    call JxlM_Enum
.done:
    call JxlM_CheckErr
    pop r12
    ret
.icc:
    mov ecx, JXLM_D_COLOUR
    mov edx, 4
    call JxlM_Fail
    pop r12
    ret

; ImageHeader (signature deja verifiee, bitpos=16) ; eax 0/1
JxlM_ImageHeader:
    push r12
    push r13
    push r14
    call JxlM_SizeHeader
    test eax, eax
    jnz .fail
    mov eax, [rbx+JM_TMPD]
    mov [rbx+JM_W], eax
    mov eax, [rbx+JM_TMPD2]
    mov [rbx+JM_H], eax
    ; bornes dimensions
    mov eax, [rbx+JM_W]
    test eax, eax
    jz .dims
    cmp eax, 8192
    ja .dims
    mov eax, [rbx+JM_H]
    test eax, eax
    jz .dims
    cmp eax, 8192
    ja .dims
    mov eax, [rbx+JM_W]
    mov edx, [rbx+JM_H]
    imul rax, rdx
    cmp rax, 16777216
    ja .dims
    mov dword [rbx+JM_ORIENT], 1
    mov dword [rbx+JM_ALPHAIDX], -1
    call JxlM_Bool          ; all_default metadata
    test eax, eax
    jnz .unsupported        ; XYB par defaut
    call JxlM_Bool          ; extra_fields
    mov r14d, eax
    test eax, eax
    jz .bitdepth
    mov ecx, 3
    call JxlM_Bits
    inc eax
    mov [rbx+JM_ORIENT], eax
    call JxlM_Bool          ; intrinsic size
    test eax, eax
    jz .preview
    call JxlM_SizeHeader
    test eax, eax
    jnz .fail
.preview:
    call JxlM_Bool          ; preview present
    test eax, eax
    jnz .unsupported
    call JxlM_Bool          ; animation present
    test eax, eax
    jnz .unsupported
.bitdepth:
    call JxlM_BitDepth
    test eax, eax
    jnz .fail
    cmp dword [rbx+JM_TMPD2], 0
    jne .unsupported
    mov eax, [rbx+JM_TMPD]
    mov [rbx+JM_BPS], eax
    cmp eax, 8
    jne .unsupported
    call JxlM_Bool          ; modular_16bit_buffers
    lea rcx, [JxlM_DistExtra]
    call JxlM_U32Dist
    mov [rbx+JM_EXTRA], eax
    cmp eax, 2
    ja .unsupported
    xor r12d, r12d          ; index extra
.extraloop:
    cmp r12d, [rbx+JM_EXTRA]
    jae .xyb
    lea r13, [rbx+JM_EXINFO]
    lea r13, [r13+r12*4]
    shl r12, 3              ; temporaire, restaure ci-dessous
    lea r13, [rbx+JM_EXINFO]
    add r13, r12
    shr r12, 3
    call JxlM_Bool          ; all_default extra (alpha 8b)
    test eax, eax
    jz .extraparse
    mov dword [r13], 0      ; type alpha
    mov dword [r13+4], 8
    mov dword [r13+8], 0    ; dim_shift
    mov dword [r13+12], 0   ; assoc
    jmp .extranext
.extraparse:
    call JxlM_Enum
    mov [r13], eax
    call JxlM_BitDepth
    test eax, eax
    jnz .fail
    cmp dword [rbx+JM_TMPD2], 0
    jne .unsupported
    mov eax, [rbx+JM_TMPD]
    mov [r13+4], eax
    lea rcx, [JxlM_DistDimSh]
    call JxlM_U32Dist
    mov [r13+8], eax
    call JxlM_NameSkip
    test eax, eax
    jnz .fail
    mov dword [r13+12], 0
    cmp dword [r13], 0
    jne .spot
    call JxlM_Bool          ; alpha_associated
    mov [r13+12], eax
.spot:
    cmp dword [r13], 2
    jne .cfa
    mov ecx, 64
    call JxlM_Bits
    mov ecx, 64
    call JxlM_Bits
    ; 4*F16 = 64 bits en deux lectures de 32
.cfa:
    cmp dword [r13], 3
    jne .extranext
    lea rcx, [JxlM_DistCfa]
    call JxlM_U32Dist
.extranext:
    ; validation extra : alpha 8 bits, dim_shift 0, non premultiplie
    cmp dword [r13], 0
    jne .unsupported
    cmp dword [r13+4], 8
    jne .unsupported
    cmp dword [r13+8], 0
    jne .unsupported
    cmp dword [r13+12], 0
    jne .unsupported
    cmp dword [rbx+JM_ALPHAIDX], -1
    jne .extra2
    mov [rbx+JM_ALPHAIDX], r12d
.extra2:
    inc r12d
    jmp .extraloop
.xyb:
    call JxlM_Bool
    mov [rbx+JM_XYB], eax
    test eax, eax
    jnz .unsupported
    call JxlM_Colour
    test eax, eax
    jnz .fail
    cmp dword [rbx+JM_SPACE], 1
    ja .unsupported
    mov eax, 3
    cmp dword [rbx+JM_SPACE], 1
    jne .ncolor
    mov eax, 1
.ncolor:
    mov [rbx+JM_NCOLOR], eax
    test r14d, r14d
    jz .extensions
    call JxlM_Bool          ; tone mapping all_default
    test eax, eax
    jnz .extensions
    mov ecx, 16
    call JxlM_Bits
    mov ecx, 16
    call JxlM_Bits
    call JxlM_Bool
    mov ecx, 16
    call JxlM_Bits
.extensions:
    call JxlM_Extensions
    test eax, eax
    jnz .fail
    ; CustomTransformData (xyb=0 : pas d'opsin)
    call JxlM_Bool
    test eax, eax
    jnz .align
    mov ecx, 3
    call JxlM_Bits
    mov r12d, eax           ; mask
    test eax, 1
    jz .w2
    mov ecx, 15*2
    call JxlM_SkipBytes
    test eax, eax
    jnz .fail
.w2:
    test r12d, 2
    jz .w4
    mov ecx, 55*2
    call JxlM_SkipBytes
    test eax, eax
    jnz .fail
.w4:
    test r12d, 4
    jz .align
    mov ecx, 210*2
    call JxlM_SkipBytes
    test eax, eax
    jnz .fail
.align:
    cmp dword [rbx+JM_ORIENT], 1
    jne .unsupported
    call JxlM_Align
    test eax, eax
    jnz .fail
    xor eax, eax
    jmp .out
.dims:
    mov ecx, JXLM_D_DIMS
    xor edx, edx
    call JxlM_Fail
    jmp .out
.unsupported:
    mov ecx, JXLM_D_META
    mov edx, 4
    call JxlM_Fail
    jmp .out
.fail:
    mov eax, 1
.out:
    pop r14
    pop r13
    pop r12
    ret

; FrameHeader ; eax 0/1
JxlM_FrameHeader:
    push r12
    call JxlM_Bool          ; all_default (VarDCT)
    test eax, eax
    jnz .unsupported
    mov ecx, 2
    call JxlM_Bits          ; frame_type
    test eax, eax
    jnz .unsupported
    call JxlM_Bool          ; encoding modular
    test eax, eax
    jz .unsupported
    call JxlM_U64           ; flags
    test rax, rax
    jnz .unsupported        ; noise/patches/splines/LF frame
    call JxlM_Bool          ; do_YCbCr (xyb=0)
    test eax, eax
    jnz .unsupported
    lea rcx, [JxlM_DistUp]
    call JxlM_U32Dist       ; upsampling
    cmp eax, 1
    jne .unsupported
    xor r12d, r12d
.ecup:
    cmp r12d, [rbx+JM_EXTRA]
    jae .gshift
    lea rcx, [JxlM_DistUp]
    call JxlM_U32Dist
    cmp eax, 1
    jne .unsupported
    inc r12d
    jmp .ecup
.gshift:
    mov ecx, 2
    call JxlM_Bits          ; group_size_shift
    mov ecx, eax
    mov eax, 128
    shl eax, cl
    mov [rbx+JM_GROUPDIM], eax
    lea rcx, [JxlM_DistPass]
    call JxlM_U32Dist       ; num_passes
    mov [rbx+JM_NPASS], eax
    cmp eax, 1
    jne .unsupported
    call JxlM_Bool          ; have_crop
    test eax, eax
    jnz .unsupported
    lea rcx, [JxlM_DistBlend]
    call JxlM_U32Dist       ; blending mode
    test eax, eax
    jnz .unsupported
    xor r12d, r12d
.ecblend:
    cmp r12d, [rbx+JM_EXTRA]
    jae .islast
    lea rcx, [JxlM_DistBlend]
    call JxlM_U32Dist
    test eax, eax
    jnz .unsupported
    inc r12d
    jmp .ecblend
.islast:
    call JxlM_Bool          ; is_last
    test eax, eax
    jz .unsupported
    call JxlM_NameSkip
    test eax, eax
    jnz .fail
    call JxlM_Bool          ; restoration all_default
    test eax, eax
    jnz .unsupported        ; gab/EPF par defaut : hors sous-ensemble
    call JxlM_Bool          ; gab
    test eax, eax
    jnz .unsupported
    mov ecx, 2
    call JxlM_Bits          ; epf_iters
    test eax, eax
    jnz .unsupported
    call JxlM_Extensions
    test eax, eax
    jnz .fail
    xor eax, eax
    jmp .out
.unsupported:
    mov ecx, JXLM_D_FRAME
    mov edx, 4
    call JxlM_Fail
    jmp .out
.fail:
    mov eax, 1
.out:
    pop r12
    ret

; TOC : alloue JM_TOCPTR (paires offset,size qwords), JM_TOCCNT,
; JM_NGX/NGY/NLF/SINGLE ; eax 0/1
JxlM_TOC:
    push r12
    push r13
    push r14
    ; groupes
    mov eax, [rbx+JM_W]
    add eax, [rbx+JM_GROUPDIM]
    dec eax
    xor edx, edx
    div dword [rbx+JM_GROUPDIM]
    mov [rbx+JM_NGX], eax
    mov eax, [rbx+JM_H]
    add eax, [rbx+JM_GROUPDIM]
    dec eax
    xor edx, edx
    div dword [rbx+JM_GROUPDIM]
    mov [rbx+JM_NGY], eax
    mov eax, [rbx+JM_GROUPDIM]
    shl eax, 3              ; lf_dim
    mov r12d, eax
    mov eax, [rbx+JM_W]
    add eax, r12d
    dec eax
    xor edx, edx
    div r12d
    mov r13d, eax
    mov eax, [rbx+JM_H]
    add eax, r12d
    dec eax
    xor edx, edx
    div r12d
    imul eax, r13d
    mov [rbx+JM_NLF], eax
    mov eax, [rbx+JM_NGX]
    imul eax, [rbx+JM_NGY]
    cmp eax, 2048
    ja .unsupported
    mov dword [rbx+JM_SINGLE], 0
    cmp eax, 1
    jne .multi
    mov dword [rbx+JM_SINGLE], 1
    mov dword [rbx+JM_TOCCNT], 1
    jmp .permuted
.multi:
    add eax, [rbx+JM_NLF]
    add eax, 2
    mov [rbx+JM_TOCCNT], eax
.permuted:
    call JxlM_Bool
    test eax, eax
    jnz .unsupported
    call JxlM_Align
    test eax, eax
    jnz .fail
    mov ecx, [rbx+JM_TOCCNT]
    shl rcx, 4
    call JxlM_Alloc
    test rax, rax
    jz .fail
    mov [rbx+JM_TOCPTR], rax
    xor r12d, r12d
.sizes:
    cmp r12d, [rbx+JM_TOCCNT]
    jae .align2
    lea rcx, [JxlM_DistToc]
    call JxlM_U32Dist
    mov rcx, [rbx+JM_TOCPTR]
    mov [rcx+r12*8+8], rax  ; size (offset rempli apres)
    ; entree i a +i*16 : corriger l'indexation ci-dessous
    inc r12d
    jmp .sizes
.align2:
    call JxlM_CheckErr
    test eax, eax
    jnz .fail
    call JxlM_Align
    test eax, eax
    jnz .fail
    mov rax, [rbx+JM_BITPOS]
    shr rax, 3
    mov [rbx+JM_DATASTART], rax
    ; offsets cumules + bornes ; les tailles ont ete ecrites a
    ; toc + i*8 + 8, on les relit puis on reecrit proprement.
    xor r12d, r12d
    mov r13, rax            ; offset courant
.fix:
    cmp r12d, [rbx+JM_TOCCNT]
    jae .done
    mov rcx, [rbx+JM_TOCPTR]
    mov rax, [rcx+r12*8+8]  ; taille relue (zone temporaire)
    ; deplacer vers toc+i*16+8 en partant de la fin serait sur ;
    ; ici i croissant : la source i*8+8 est <= destination i*16+8,
    ; et les sources suivantes (>= (i+1)*8+8) ne sont ecrasees que
    ; si i*16+16 > (i+1)*8+8, i.e. toujours pour i>=1 : on passe
    ; donc par une seconde passe descendante (voir .fix2).
    inc r12d
    jmp .fix
.done:
    ; passe descendante : taille[i] de toc+i*8+8 vers toc+i*16+8
    mov r12d, [rbx+JM_TOCCNT]
.fix2:
    test r12d, r12d
    jz .offsets
    dec r12d
    mov rcx, [rbx+JM_TOCPTR]
    mov rax, [rcx+r12*8+8]
    lea rdx, [r12*2]
    mov [rcx+rdx*8+8], rax
    jmp .fix2
.offsets:
    xor r12d, r12d
    mov r13, [rbx+JM_DATASTART]
.offloop:
    cmp r12d, [rbx+JM_TOCCNT]
    jae .checkend
    mov rcx, [rbx+JM_TOCPTR]
    lea rdx, [r12*2]
    mov [rcx+rdx*8], r13
    add r13, [rcx+rdx*8+8]
    cmp r13, [rbx+JM_LEN]
    ja .invalid
    inc r12d
    jmp .offloop
.checkend:
    xor eax, eax
    jmp .out
.invalid:
    mov ecx, JXLM_D_TOC
    xor edx, edx
    call JxlM_Fail
    jmp .out
.unsupported:
    mov ecx, JXLM_D_TOC
    mov edx, 4
    call JxlM_Fail
    jmp .out
.fail:
    mov eax, 1
.out:
    pop r14
    pop r13
    pop r12
    ret

; ---- entropie locale JxlM ----------------------------------------------
; bits_len(eax) -> eax (0->0)
JxlM_BitsLen:
    test eax, eax
    jz .zero
    bsr eax, eax
    inc eax
    ret
.zero:
    xor eax, eax
    ret

; ReadHybrid(rcx=cluster, edx=log_alpha) ; eax 0/1
JxlM_ReadHybrid:
    push r12
    push r13
    mov r12, rcx
    mov r13d, edx
    mov eax, edx
    call JxlM_BitsLen
    mov ecx, eax
    call JxlM_Bits          ; split
    cmp eax, r13d
    ja .invalid
    mov [r12], al
    cmp eax, r13d
    jae .zero_msb
    mov r13d, eax           ; split
    call JxlM_BitsLen
    mov ecx, eax
    call JxlM_Bits          ; msb
    cmp eax, r13d
    ja .invalid
    mov [r12+1], al
    mov eax, r13d
    movzx ecx, byte [r12+1]
    sub eax, ecx
    call JxlM_BitsLen
    mov ecx, eax
    call JxlM_Bits          ; lsb
    mov [r12+2], al
    movzx eax, byte [r12+1]
    movzx ecx, byte [r12+2]
    add eax, ecx
    cmp eax, r13d
    ja .invalid
    jmp .done
.zero_msb:
    mov byte [r12+1], 0
    mov byte [r12+2], 0
.done:
    call JxlM_CheckErr
    pop r13
    pop r12
    ret
.invalid:
    mov ecx, JXLM_D_ENTROPY
    xor edx, edx
    call JxlM_Fail
    pop r13
    pop r12
    ret

; HybridValue(rcx=cluster, edx=token) -> eax valeur u32
JxlM_HybridValue:
    push r12
    push r13
    push r14
    mov r12, rcx
    mov r13d, edx
    movzx ecx, byte [r12]   ; split
    mov eax, 1
    shl eax, cl
    cmp r13d, eax
    jb .direct
    mov r14d, eax           ; split_token
    movzx eax, byte [r12+1]
    movzx ecx, byte [r12+2]
    add eax, ecx            ; msb+lsb
    mov ecx, eax
    mov eax, r13d
    sub eax, r14d
    shr eax, cl
    movzx ecx, byte [r12]
    add eax, ecx            ; n
    cmp eax, 31
    ja .invalid
    mov r14d, eax           ; n
    movzx eax, byte [r12+1]
    movzx ecx, byte [r12+2]
    add eax, ecx
    mov ecx, r14d
    sub ecx, eax            ; raw_bits
    push rcx
    call JxlM_Bits          ; raw
    pop rcx
    ; mantissa = high << (raw_bits+lsb) | raw << lsb | low
    movzx edx, byte [r12+2] ; lsb
    mov r8d, eax
    mov ecx, edx
    shl r8d, cl
    ; low
    test edx, edx
    jz .nolow
    mov ecx, edx
    mov eax, 1
    shl eax, cl
    dec eax
    and eax, r13d
    or r8d, eax
.nolow:
    movzx eax, byte [r12+1] ; msb
    test eax, eax
    jz .nohigh
    mov ecx, edx
    mov eax, r13d
    shr eax, cl
    movzx ecx, byte [r12+1]
    mov edx, 1
    shl edx, cl
    dec edx
    and eax, edx            ; high
    movzx ecx, byte [r12+1]
    mov edx, r14d
    sub edx, ecx
    ; decalage = n-msb = raw_bits+lsb
    mov ecx, edx
    shl eax, cl
    or r8d, eax
.nohigh:
    mov ecx, r14d
    mov eax, 1
    shl eax, cl
    add eax, r8d
    jmp .out
.direct:
    mov eax, r13d
    jmp .out
.invalid:
    mov ecx, JXLM_D_ENTROPY
    xor edx, edx
    call JxlM_Fail
    xor eax, eax
.out:
    pop r14
    pop r13
    pop r12
    ret

JxlM_VarlenU8:
    push r12
    call JxlM_Bool
    test eax, eax
    jz .zero
    mov ecx, 3
    call JxlM_Bits
    test eax, eax
    jz .one
    mov r12d, eax
    mov ecx, eax
    call JxlM_Bits
    mov ecx, r12d
    mov edx, 1
    shl edx, cl
    add eax, edx
    pop r12
    ret
.one:
    mov eax, 1
    pop r12
    ret
.zero:
    xor eax, eax
    pop r12
    ret

; BuildAlias(rcx=cluster, edx=log_alpha) ; counts dans JM_COUNTS (dwords)
JxlM_BuildAlias:
    push r12
    push r13
    push r14
    push r15
    mov r12, rcx
    mov r13d, edx           ; log_alpha
    mov ecx, 1
    mov eax, edx
    mov ecx, eax
    mov eax, 1
    shl eax, cl
    mov r14d, eax           ; table_size
    mov eax, 4096
    xor edx, edx
    div r14d
    mov r15d, eax           ; entry_size
    lea rcx, [r14*4]
    shl rcx, 3              ; table_size*32
    call JxlM_Alloc
    test rax, rax
    jz .fail
    mov [r12+8], rax
    ; cutoffs = counts copies dans JM_LOGCNT
    lea rsi, [rbx+JM_COUNTS]
    lea rdi, [rbx+JM_LOGCNT]
    mov ecx, 256
    rep movsd
    ; init entries right=i, piles over/under (JM_STACK, +1024)
    xor ecx, ecx            ; i
    xor r8d, r8d            ; over count
    xor r9d, r9d            ; under count
.init:
    cmp ecx, r14d
    jae .loop
    mov rax, [r12+8]
    mov edx, ecx
    shl rdx, 5
    add rax, rdx
    mov [rax+4], ecx        ; right=i
    lea rdx, [rbx+JM_LOGCNT]
    mov edx, [rdx+rcx*4]    ; cutoff
    cmp edx, r15d
    ja .over
    jb .under
    jmp .next
.over:
    lea rdx, [rbx+JM_STACK]
    mov [rdx+r8*4], ecx
    inc r8d
    jmp .next
.under:
    lea rdx, [rbx+JM_STACK+1024]
    mov [rdx+r9*4], ecx
    inc r9d
.next:
    inc ecx
    jmp .init
.loop:
    test r8d, r8d
    jz .final
    test r9d, r9d
    jz .invalid
    dec r8d
    lea rdx, [rbx+JM_STACK]
    mov r10d, [rdx+r8*4]    ; o
    dec r9d
    lea rdx, [rbx+JM_STACK+1024]
    mov r11d, [rdx+r9*4]    ; u
    lea rdx, [rbx+JM_LOGCNT]
    mov eax, r15d
    sub eax, [rdx+r11*4]    ; need
    sub [rdx+r10*4], eax    ; cutoff[o] -= need
    mov rax, [r12+8]
    mov ecx, r11d
    shl rcx, 5
    add rax, rcx            ; entry u
    mov [rax+4], r10d       ; right[u]=o
    mov ecx, [rdx+r10*4]
    sub ecx, [rdx+r11*4]
    mov [rax+8], ecx        ; offsets1[u]
    mov eax, [rdx+r10*4]
    cmp eax, r15d
    ja .push_over
    jb .push_under
    jmp .loop
.push_over:
    lea rdx, [rbx+JM_STACK]
    mov [rdx+r8*4], r10d
    inc r8d
    jmp .loop
.push_under:
    lea rdx, [rbx+JM_STACK+1024]
    mov [rdx+r9*4], r10d
    inc r9d
    jmp .loop
.final:
    xor ecx, ecx
.finloop:
    cmp ecx, r14d
    jae .done
    mov rax, [r12+8]
    mov edx, ecx
    shl rdx, 5
    add rax, rdx            ; entry
    lea rdx, [rbx+JM_LOGCNT]
    mov edx, [rdx+rcx*4]
    cmp edx, r15d
    je .full
    mov [rax], edx          ; cutoff
    jmp .freq
.full:
    mov dword [rax], 0
    mov [rax+4], ecx
    mov dword [rax+8], 0
.freq:
    lea rdx, [rbx+JM_COUNTS]
    mov esi, [rdx+rcx*4]
    mov [rax+12], esi       ; freq0
    mov esi, [rax+4]
    mov esi, [rdx+rsi*4]
    mov [rax+16], esi       ; freq1
    inc ecx
    jmp .finloop
.done:
    xor eax, eax
    jmp .out
.invalid:
    mov ecx, JXLM_D_ANS
    xor edx, edx
    call JxlM_Fail
    jmp .out
.fail:
    mov eax, 1
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    ret

; ReadAnsDist(rcx=cluster, edx=log_alpha) ; eax 0/1
JxlM_ReadAnsDist:
    push r12
    push r13
    push r14
    push r15
    mov r12, rcx
    mov r13d, edx
    lea rdi, [rbx+JM_COUNTS]
    xor eax, eax
    mov ecx, 256
    rep stosd
    call JxlM_Bool          ; simple
    test eax, eax
    jnz .simple
    call JxlM_Bool          ; flat
    test eax, eax
    jnz .flat
    jmp .complex
.simple:
    call JxlM_Bool
    lea r14d, [rax+1]       ; n symboles
    xor r15d, r15d
    mov dword [rbx+JM_TMPD], 0
    mov dword [rbx+JM_TMPD2], 0
.symloop:
    cmp r15d, r14d
    jae .symdone
    call JxlM_VarlenU8
    mov ecx, 1
    mov edx, r13d
    mov ecx, edx
    mov edx, 1
    shl edx, cl
    cmp eax, edx
    jae .invalid
    test r15d, r15d
    jnz .sym2
    mov [rbx+JM_TMPD], eax
    jmp .symnext
.sym2:
    mov [rbx+JM_TMPD2], eax
    cmp eax, [rbx+JM_TMPD]
    je .invalid
.symnext:
    inc r15d
    jmp .symloop
.symdone:
    cmp r14d, 1
    je .single
    mov ecx, 12
    call JxlM_Bits
    test eax, eax
    jz .invalid
    cmp eax, 4096
    jae .invalid
    lea rdx, [rbx+JM_COUNTS]
    mov ecx, [rbx+JM_TMPD]
    mov [rdx+rcx*4], eax
    mov ecx, 4096
    sub ecx, eax
    mov eax, [rbx+JM_TMPD2]
    mov [rdx+rax*4], ecx
    jmp .alpha
.single:
    lea rdx, [rbx+JM_COUNTS]
    mov ecx, [rbx+JM_TMPD]
    mov dword [rdx+rcx*4], 4096
.alpha:
    mov eax, [rbx+JM_TMPD]
    cmp eax, [rbx+JM_TMPD2]
    jae .alphaset
    mov eax, [rbx+JM_TMPD2]
.alphaset:
    inc eax
    mov [r12+4], eax
    jmp .build
.flat:
    call JxlM_VarlenU8
    lea r14d, [rax+1]       ; alphabet
    mov ecx, r13d
    mov eax, 1
    shl eax, cl
    cmp r14d, eax
    ja .invalid
    mov eax, 4096
    xor edx, edx
    div r14d                ; base, rem edx
    lea rsi, [rbx+JM_COUNTS]
    xor ecx, ecx
.flatloop:
    cmp ecx, r14d
    jae .flatdone
    mov [rsi+rcx*4], eax
    cmp ecx, edx
    jae .flatnext
    inc dword [rsi+rcx*4]
.flatnext:
    inc ecx
    jmp .flatloop
.flatdone:
    mov [r12+4], r14d
    jmp .build
.complex:
    ; shift : log croissant tant que bit=1 (max 3)
    xor r14d, r14d          ; log
.shiftloop:
    cmp r14d, 3
    jae .shiftdone
    call JxlM_Bool
    test eax, eax
    jz .shiftdone
    inc r14d
    jmp .shiftloop
.shiftdone:
    mov ecx, r14d
    call JxlM_Bits
    mov ecx, r14d
    mov edx, 1
    shl edx, cl
    or eax, edx
    dec eax                 ; shift
    cmp eax, 13
    ja .invalid
    mov r14d, eax           ; shift
    call JxlM_VarlenU8
    lea r15d, [rax+3]       ; alphabet
    mov ecx, r13d
    mov eax, 1
    shl eax, cl
    cmp r15d, eax
    ja .invalid
    ; logcounts + flags (JM_LOGCNT, JM_STACK dwords)
    lea rdi, [rbx+JM_LOGCNT]
    xor eax, eax
    mov ecx, 256
    rep stosd
    lea rdi, [rbx+JM_STACK]
    mov ecx, 256
    rep stosd
    xor r8d, r8d            ; i
.lcloop:
    cmp r8d, r15d
    jae .omit
    ; symbole logcount via code statique
    xor r9d, r9d            ; code LSB
    xor r10d, r10d          ; len
.lcdecode:
    inc r10d
    cmp r10d, 7
    ja .invalid
    push r8
    push r9
    push r10
    call JxlM_Bool
    pop r10
    pop r9
    pop r8
    mov ecx, r10d
    dec ecx
    shl eax, cl
    or r9d, eax
    xor ecx, ecx
.lcsearch:
    cmp ecx, 14
    jae .lcdecode
    lea rdx, [JxlM_LogCntLen]
    movzx eax, byte [rdx+rcx]
    cmp eax, r10d
    jne .lcnext
    lea rdx, [JxlM_LogCntCode]
    movzx eax, byte [rdx+rcx]
    cmp eax, r9d
    je .lcfound
.lcnext:
    inc ecx
    jmp .lcsearch
.lcfound:
    cmp ecx, 13
    je .rle
    lea rdx, [rbx+JM_LOGCNT]
    mov [rdx+r8*4], ecx
    lea rdx, [rbx+JM_STACK]
    mov dword [rdx+r8*4], 1 ; non-RLE
    inc r8d
    jmp .lcloop
.rle:
    test r8d, r8d
    jz .invalid
    push r8
    call JxlM_VarlenU8
    pop r8
    lea eax, [rax+4]        ; run
    lea ecx, [r8+rax]
    cmp ecx, r15d
    ja .invalid
    lea rdx, [rbx+JM_LOGCNT]
    mov esi, [rdx+r8*4-4]   ; prev logcount
    xor ecx, ecx
.rlefill:
    cmp ecx, eax
    jae .rledone
    lea edx, [r8+rcx]
    lea rdi, [rbx+JM_LOGCNT]
    mov [rdi+rdx*4], esi
    lea rdi, [rbx+JM_STACK]
    mov dword [rdi+rdx*4], 3
    test ecx, ecx
    jnz .rlenext
    mov dword [rdi+rdx*4], 2 ; debut RLE
.rlenext:
    inc ecx
    jmp .rlefill
.rledone:
    add r8d, eax
    jmp .lcloop
.omit:
    ; premier max parmi non-RLE
    mov r8d, -1             ; omit
    mov r9d, -1             ; max
    xor ecx, ecx
.omitloop:
    cmp ecx, r15d
    jae .omitdone
    lea rdx, [rbx+JM_STACK]
    cmp dword [rdx+rcx*4], 1
    jne .omitnext
    lea rdx, [rbx+JM_LOGCNT]
    mov eax, [rdx+rcx*4]
    cmp eax, r9d
    jle .omitnext
    mov r9d, eax
    mov r8d, ecx
.omitnext:
    inc ecx
    jmp .omitloop
.omitdone:
    cmp r8d, -1
    je .invalid
    lea eax, [r8+1]
    cmp eax, r15d
    jae .counts
    lea rdx, [rbx+JM_STACK]
    cmp dword [rdx+rax*4], 2
    je .invalid             ; RLE juste apres l'omise
.counts:
    xor ecx, ecx            ; i
    xor r9d, r9d            ; total
.countloop:
    cmp ecx, r15d
    jae .countdone
    cmp ecx, r8d
    je .countnext
    lea rdx, [rbx+JM_LOGCNT]
    mov eax, [rdx+rcx*4]    ; lc
    test eax, eax
    jz .countnext
    cmp eax, 1
    je .count1
    dec eax                 ; n = lc-1
    ; extra = clamp(min(n, shift-((12-n)>>1)),0,n)
    mov edx, 12
    sub edx, eax
    shr edx, 1
    mov esi, r14d
    sub esi, edx
    cmp esi, eax
    cmovg esi, eax
    test esi, esi
    jns .extraok
    xor esi, esi
.extraok:
    push rcx
    push r8
    push r9
    push rax                ; n
    push rsi                ; extra
    mov ecx, esi
    call JxlM_Bits
    pop rsi
    pop rcx                 ; n dans rcx
    mov edx, ecx
    sub edx, esi            ; n-extra
    push rcx
    mov ecx, edx
    shl eax, cl
    pop rcx
    mov edx, 1
    shl edx, cl
    add eax, edx            ; count
    pop r9
    pop r8
    pop rcx
    lea rdx, [rbx+JM_COUNTS]
    mov [rdx+rcx*4], eax
    add r9d, eax
    jmp .countnext
.count1:
    lea rdx, [rbx+JM_COUNTS]
    mov dword [rdx+rcx*4], 1
    inc r9d
.countnext:
    inc ecx
    jmp .countloop
.countdone:
    mov eax, 4096
    sub eax, r9d
    test eax, eax
    jle .invalid
    lea rdx, [rbx+JM_COUNTS]
    mov [rdx+r8*4], eax
    mov [r12+4], r15d
.build:
    call JxlM_CheckErr
    test eax, eax
    jnz .fail
    mov rcx, r12
    mov edx, r13d
    call JxlM_BuildAlias
    jmp .out
.invalid:
    mov ecx, JXLM_D_ANS
    xor edx, edx
    call JxlM_Fail
    jmp .out
.fail:
    mov eax, 1
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    ret

; BuildCanonical(rcx=lengths bytes, edx=alphabet, r8=counts u16[16],
;                r9=symbols u16 out) -> eax used, ou -1 invalide ;
;                edx retour = dernier symbole utilise
JxlM_BuildCanonical:
    push r12
    push r13
    push r14
    push r15
    mov r12, rcx
    mov r13d, edx
    mov r14, r8
    mov r15, r9
    mov rdi, r14
    xor eax, eax
    mov ecx, 8
    rep stosd               ; 16 u16
    xor ecx, ecx
    xor r8d, r8d            ; used
    xor r9d, r9d            ; last
.count:
    cmp ecx, r13d
    jae .kraft
    movzx eax, byte [r12+rcx]
    cmp eax, 15
    ja .invalid
    test eax, eax
    jz .countnext
    inc word [r14+rax*2]
    inc r8d
    mov r9d, ecx
.countnext:
    inc ecx
    jmp .count
.kraft:
    test r8d, r8d
    jz .invalid
    cmp r8d, 1
    je .single
    mov eax, 1              ; left
    mov ecx, 1
.kraftloop:
    cmp ecx, 15
    ja .offsets
    shl eax, 1
    movzx edx, word [r14+rcx*2]
    sub eax, edx
    test eax, eax
    js .invalid
    inc ecx
    jmp .kraftloop
.offsets:
    test eax, eax
    jnz .invalid
    ; offsets[17] sur pile
    sub rsp, 72
    mov dword [rsp], 0
    mov dword [rsp+4], 0
    mov ecx, 1
.offloop:
    cmp ecx, 15
    ja .fill
    mov eax, [rsp+rcx*4]
    movzx edx, word [r14+rcx*2]
    add eax, edx
    mov [rsp+rcx*4+4], eax
    inc ecx
    jmp .offloop
.fill:
    xor ecx, ecx
.fillloop:
    cmp ecx, r13d
    jae .filled
    movzx eax, byte [r12+rcx]
    test eax, eax
    jz .fillnext
    mov edx, [rsp+rax*4]
    mov [r15+rdx*2], cx
    inc dword [rsp+rax*4]
.fillnext:
    inc ecx
    jmp .fillloop
.filled:
    add rsp, 72
    mov eax, r8d
    mov edx, r9d
    jmp .out
.single:
    mov eax, 1
    mov edx, r9d
    jmp .out
.invalid:
    mov eax, -1
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    ret

; PrefixDecodeRaw(rcx=counts u16[16], rdx=symbols u16) -> eax sym/-1
JxlM_PrefixDecodeRaw:
    push r12
    push r13
    push r14
    push r15
    mov r12, rcx
    mov r13, rdx
    xor r14d, r14d          ; code
    xor r15d, r15d          ; first
    xor r8d, r8d            ; index
    mov r9d, 1              ; len
.loop:
    cmp r9d, 15
    ja .invalid
    push r8
    push r9
    call JxlM_Bool
    pop r9
    pop r8
    or r14d, eax
    movzx ecx, word [r12+r9*2]
    mov eax, r14d
    sub eax, r15d
    cmp eax, ecx
    jb .found
    add r8d, ecx
    add r15d, ecx
    shl r15d, 1
    shl r14d, 1
    inc r9d
    jmp .loop
.found:
    add eax, r8d
    movzx eax, word [r13+rax*2]
    jmp .out
.invalid:
    mov eax, -1
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    ret

; ReadPrefixCode(rcx=cluster, edx=alphabet) ; eax 0/1
JxlM_ReadPrefixCode:
    push r12
    push r13
    push r14
    push r15
    sub rsp, 128            ; cl_lengths[18], cl_counts[16]u16, cl_syms
    mov r12, rcx
    mov r13d, edx
    mov [r12+4], edx
    mov dword [r12+56], -1
    cmp edx, 1
    jne .kind
    mov dword [r12+56], 0
    xor eax, eax
    jmp .out
.kind:
    mov ecx, r13d
    call JxlM_Alloc         ; lengths bytes
    test rax, rax
    jz .fail
    mov r14, rax            ; lengths
    mov ecx, 2
    call JxlM_Bits
    cmp eax, 1
    je .simple
    mov r15d, eax           ; kind = skip
    ; cl_lengths zero
    lea rdi, [rsp]
    xor eax, eax
    mov ecx, 16
    rep stosd
    mov r8d, 32             ; space
    xor r9d, r9d            ; codes
    mov ecx, r15d           ; i
.clloop:
    cmp ecx, 18
    jae .cldone
    test r8d, r8d
    jle .cldone
    push rcx
    push r8
    push r9
    mov rax, [rbx+JM_BITPOS]
    push rax
    mov ecx, 4
    call JxlM_Bits          ; peek
    pop rcx
    mov [rbx+JM_BITPOS], rcx
    mov r10d, eax           ; index
    lea rdx, [JxlM_CLVal]
    movzx r11d, byte [rdx+r10]
    lea rdx, [JxlM_CLLen]
    movzx ecx, byte [rdx+r10]
    push r11
    call JxlM_Bits          ; consommer ln bits
    pop r11
    pop r9
    pop r8
    pop rcx
    lea rdx, [JxlM_CLOrder]
    movzx edx, byte [rdx+rcx]
    lea rax, [rsp]
    mov [rax+rdx], r11b
    test r11d, r11d
    jz .clnext
    mov eax, 32
    push rcx
    mov ecx, r11d
    shr eax, cl
    pop rcx
    sub r8d, eax
    inc r9d
.clnext:
    inc ecx
    jmp .clloop
.cldone:
    test r8d, r8d
    jz .clbuild
    cmp r9d, 1
    jne .invalid
.clbuild:
    ; cl single ?
    mov dword [rsp+96], -1
    cmp r9d, 1
    jne .clcanon
    xor ecx, ecx
.findsingle:
    cmp ecx, 18
    jae .clcanon
    lea rax, [rsp]
    cmp byte [rax+rcx], 0
    jne .foundsingle
    inc ecx
    jmp .findsingle
.foundsingle:
    mov [rsp+96], ecx
.clcanon:
    lea rcx, [rsp]
    mov edx, 18
    lea r8, [rsp+32]
    lea r9, [rsp+64]
    call JxlM_BuildCanonical
    cmp eax, -1
    je .invalid
    ; longueurs symboles
    xor r15d, r15d          ; symbol
    mov r8d, 8              ; previous
    xor r9d, r9d            ; repeat
    xor r10d, r10d          ; repeat_length
    mov r11d, 32768         ; space
.lenloop:
    cmp r15d, r13d
    jae .lendone
    test r11d, r11d
    jle .lendone
    cmp dword [rsp+96], -1
    jne .clsingle
    push r8
    push r9
    push r10
    push r11
    lea rcx, [rsp+32+32]
    lea rdx, [rsp+64+32]
    call JxlM_PrefixDecodeRaw
    pop r11
    pop r10
    pop r9
    pop r8
    cmp eax, -1
    je .invalid
    jmp .lenhave
.clsingle:
    mov eax, [rsp+96]
.lenhave:
    cmp eax, 16
    jae .repeat
    xor r9d, r9d
    mov [r14+r15], al
    inc r15d
    test eax, eax
    jz .lenloop
    mov r8d, eax
    mov ecx, eax
    mov eax, 32768
    shr eax, cl
    sub r11d, eax
    jmp .lenloop
.repeat:
    ; extra/next
    mov ecx, 2
    mov edx, r8d
    cmp eax, 17
    jne .repnext
    mov ecx, 3
    xor edx, edx
.repnext:
    cmp r10d, edx
    je .repsame
    xor r9d, r9d
    mov r10d, edx
.repsame:
    push rcx                ; extra
    push r8
    push r9                 ; old repeat
    push r10
    push r11
    call JxlM_Bits          ; ecx=extra
    pop r11
    pop r10
    pop r9
    pop r8
    pop rcx
    ; new repeat
    mov edx, r9d            ; old
    test r9d, r9d
    jz .repcalc
    lea r9d, [r9-2]
    shl r9d, cl
.repcalc:
    lea r9d, [r9+rax+3]
    mov eax, r9d
    sub eax, edx            ; delta
    lea ecx, [r15+rax]
    cmp ecx, r13d
    ja .invalid
    xor ecx, ecx
.repfill:
    cmp ecx, eax
    jae .repdone
    mov edx, r10d
    mov [r14+r15], dl
    inc r15d
    inc ecx
    jmp .repfill
.repdone:
    test r10d, r10d
    jz .lenloop
    mov ecx, 15
    sub ecx, r10d
    shl eax, cl
    sub r11d, eax
    jmp .lenloop
.lendone:
    test r11d, r11d
    jz .build
    ; exception symbole unique longueur 1
    xor ecx, ecx
    xor r8d, r8d
    xor r9d, r9d
.chk:
    cmp ecx, r13d
    jae .chkdone
    movzx eax, byte [r14+rcx]
    test eax, eax
    jz .chknext
    inc r8d
    mov r9d, eax
.chknext:
    inc ecx
    jmp .chk
.chkdone:
    cmp r8d, 1
    jne .invalid
    cmp r9d, 1
    jne .invalid
    jmp .build
.simple:
    mov ecx, 2
    call JxlM_Bits
    lea r15d, [rax+1]       ; count
    lea eax, [r13-1]
    call JxlM_BitsLen
    mov [rsp+96], eax       ; width
    xor ecx, ecx
.symloop:
    cmp ecx, r15d
    jae .symdone
    push rcx
    mov ecx, [rsp+96+8]
    call JxlM_Bits
    pop rcx
    cmp eax, r13d
    jae .invalid
    lea rdx, [rsp+64]
    ; doublon ?
    xor esi, esi
.dup:
    cmp esi, ecx
    jae .nodup
    cmp [rdx+rsi*4], eax
    je .invalid
    inc esi
    jmp .dup
.nodup:
    mov [rdx+rcx*4], eax
    inc ecx
    jmp .symloop
.symdone:
    lea rdx, [rsp+64]
    cmp r15d, 1
    je .simple1
    cmp r15d, 2
    je .simple2
    cmp r15d, 3
    je .simple3
    call JxlM_Bool
    lea rdx, [rsp+64]
    test eax, eax
    jz .simple4flat
    mov eax, [rdx]
    mov byte [r14+rax], 1
    mov eax, [rdx+4]
    mov byte [r14+rax], 2
    mov eax, [rdx+8]
    mov byte [r14+rax], 3
    mov eax, [rdx+12]
    mov byte [r14+rax], 3
    jmp .build
.simple4flat:
    xor ecx, ecx
.s4loop:
    cmp ecx, 4
    jae .build
    mov eax, [rdx+rcx*4]
    mov byte [r14+rax], 2
    inc ecx
    jmp .s4loop
.simple1:
    mov eax, [rdx]
    mov [r12+56], eax
    xor eax, eax
    jmp .out
.simple2:
    mov eax, [rdx]
    mov byte [r14+rax], 1
    mov eax, [rdx+4]
    mov byte [r14+rax], 1
    jmp .build
.simple3:
    mov eax, [rdx]
    mov byte [r14+rax], 1
    mov eax, [rdx+4]
    mov byte [r14+rax], 2
    mov eax, [rdx+8]
    mov byte [r14+rax], 2
.build:
    call JxlM_CheckErr
    test eax, eax
    jnz .fail
    lea rcx, [r13*2]
    call JxlM_Alloc         ; symbols u16
    test rax, rax
    jz .fail
    mov [r12+8], rax
    mov rcx, r14
    mov edx, r13d
    lea r8, [r12+24]
    mov r9, rax
    call JxlM_BuildCanonical
    cmp eax, -1
    je .invalid
    cmp eax, 1
    jne .done
    mov [r12+56], edx       ; single
.done:
    xor eax, eax
    jmp .out
.invalid:
    mov ecx, JXLM_D_PREFIX
    xor edx, edx
    call JxlM_Fail
    jmp .out
.fail:
    mov eax, 1
.out:
    add rsp, 128
    pop r15
    pop r14
    pop r13
    pop r12
    ret

; ReadEntropyHeader(edx=nctx, r8d=depth) -> rax header ou 0
JxlM_ReadEntropyHeader:
    push r12
    push r13
    push r14
    push r15
    mov r13d, edx
    mov r14d, r8d
    mov ecx, 512
    call JxlM_Alloc
    test rax, rax
    jz .fail0
    mov r12, rax
    mov [r12], r13d
    call JxlM_Bool          ; lz77
    test eax, eax
    jnz .lz
    cmp r13d, 1
    je .ctx1
    ; context map
    call JxlM_Bool          ; simple
    test eax, eax
    jz .ctxcomplex
    mov ecx, 2
    call JxlM_Bits          ; bits_per_entry
    test eax, eax
    jz .ctxzero
    mov r15d, eax
    xor ecx, ecx
.ctxloop:
    cmp ecx, r13d
    jae .clusters
    push rcx
    mov ecx, r15d
    call JxlM_Bits
    pop rcx
    mov [r12+32+rcx], al
    inc ecx
    jmp .ctxloop
.ctxzero:
    xor ecx, ecx
.ctxzloop:
    cmp ecx, r13d
    jae .clusters
    mov byte [r12+32+rcx], 0
    inc ecx
    jmp .ctxzloop
.ctx1:
    mov byte [r12+32], 0
    jmp .clusters
.ctxcomplex:
    cmp r14d, 1
    jae .invalid
    call JxlM_Bool          ; use_mtf
    mov r15d, eax
    mov rax, [rbx+JM_BUMP]
    push rax                ; mark
    push r15
    mov edx, 1
    lea r8d, [r14+1]
    call JxlM_ReadEntropyHeader
    pop r15
    test rax, rax
    jz .failpop
    mov rcx, rax
    push rcx
    call JxlM_EntropyInit
    pop rcx
    xor esi, esi
.ctxread:
    cmp esi, r13d
    jae .ctxreaddone
    push rcx
    push rsi
    xor edx, edx
    call JxlM_ReadValue
    pop rsi
    pop rcx
    cmp eax, 255
    ja .invalidpop
    mov [r12+32+rsi], al
    inc esi
    jmp .ctxread
.ctxreaddone:
    push rcx
    call JxlM_CheckFinal
    pop rcx
    test eax, eax
    jnz .failpop
    test r15d, r15d
    jz .ctxfree
    ; inverse MTF : liste 0..255 dans JM_STACK (bytes), sortie JM_LOGCNT
    lea rdi, [rbx+JM_STACK]
    xor ecx, ecx
.mtfinit:
    cmp ecx, 256
    jae .mtfgo
    mov [rdi+rcx], cl
    inc ecx
    jmp .mtfinit
.mtfgo:
    xor esi, esi
.mtfloop:
    cmp esi, r13d
    jae .mtfdone
    movzx eax, byte [r12+32+rsi] ; index
    lea rdx, [rbx+JM_STACK]
    movzx ecx, byte [rdx+rax]    ; valeur
    lea rdi, [rbx+JM_LOGCNT]
    mov [rdi+rsi], cl
    ; deplacer en tete : memmove liste[1..index] = liste[0..index-1]
    test eax, eax
    jz .mtfnext
    push rcx
    push rsi
    lea rsi, [rdx+rax-1]
    lea rdi, [rdx+rax]
    mov rcx, rax
    std
    rep movsb
    cld
    pop rsi
    pop rcx
    lea rdx, [rbx+JM_STACK]
    mov [rdx], cl
.mtfnext:
    inc esi
    jmp .mtfloop
.mtfdone:
    lea rsi, [rbx+JM_LOGCNT]
    lea rdi, [r12+32]
    mov ecx, r13d
    rep movsb
.ctxfree:
    pop rax                 ; mark
    mov [rbx+JM_BUMP], rax
.clusters:
    call JxlM_CheckErr
    test eax, eax
    jnz .fail0
    ; nclusters = max+1, tous presents
    lea rdi, [rbx+JM_COUNTS]
    xor eax, eax
    mov ecx, 256
    rep stosd
    xor ecx, ecx
    xor r15d, r15d
.maxloop:
    cmp ecx, r13d
    jae .maxdone
    movzx eax, byte [r12+32+rcx]
    lea rdx, [rbx+JM_COUNTS]
    inc dword [rdx+rax*4]
    cmp eax, r15d
    cmova r15d, eax
    inc ecx
    jmp .maxloop
.maxdone:
    lea r15d, [r15+1]
    mov [r12+4], r15d
    xor ecx, ecx
.present:
    cmp ecx, r15d
    jae .prefixflag
    lea rdx, [rbx+JM_COUNTS]
    cmp dword [rdx+rcx*4], 0
    je .invalid
    inc ecx
    jmp .present
.prefixflag:
    call JxlM_Bool          ; use_prefix
    mov [r12+8], eax
    test eax, eax
    jz .ansalpha
    mov dword [r12+12], 15
    or dword [rbx+JM_FLAGS], 8
    jmp .allocclusters
.ansalpha:
    mov ecx, 2
    call JxlM_Bits
    add eax, 5
    mov [r12+12], eax
    or dword [rbx+JM_FLAGS], 16
.allocclusters:
    mov ecx, r15d
    shl rcx, 6
    call JxlM_Alloc
    test rax, rax
    jz .fail0
    mov [r12+24], rax
    ; hybrides de tous les clusters d'abord
    xor esi, esi
.hybloop:
    cmp esi, r15d
    jae .dists
    mov rcx, [r12+24]
    mov eax, esi
    shl rax, 6
    add rcx, rax
    push rsi
    mov edx, [r12+12]
    call JxlM_ReadHybrid
    pop rsi
    test eax, eax
    jnz .fail0
    inc esi
    jmp .hybloop
.dists:
    cmp dword [r12+8], 0
    jne .prefixdists
    xor esi, esi
.ansloop:
    cmp esi, r15d
    jae .done
    mov rcx, [r12+24]
    mov eax, esi
    shl rax, 6
    add rcx, rax
    push rsi
    mov edx, [r12+12]
    call JxlM_ReadAnsDist
    pop rsi
    test eax, eax
    jnz .fail0
    inc esi
    jmp .ansloop
.prefixdists:
    ; comptes d'alphabet d'abord (JM_LOGCNT)
    xor esi, esi
.alphaloop:
    cmp esi, r15d
    jae .prefixloop0
    push rsi
    call JxlM_Bool
    pop rsi
    test eax, eax
    jnz .alpharead
    lea rdx, [rbx+JM_LOGCNT]
    mov dword [rdx+rsi*4], 1
    inc esi
    jmp .alphaloop
.alpharead:
    push rsi
    mov ecx, 4
    call JxlM_Bits
    pop rsi
    mov r8d, eax            ; n
    push rsi
    push r8
    mov ecx, eax
    call JxlM_Bits
    pop r8
    pop rsi
    mov ecx, r8d
    mov edx, 1
    shl edx, cl
    lea eax, [rax+rdx+1]
    cmp eax, 32768
    ja .invalid
    lea rdx, [rbx+JM_LOGCNT]
    mov [rdx+rsi*4], eax
    inc esi
    jmp .alphaloop
.prefixloop0:
    xor esi, esi
.prefixloop:
    cmp esi, r15d
    jae .done
    mov rcx, [r12+24]
    mov eax, esi
    shl rax, 6
    add rcx, rax
    lea rdx, [rbx+JM_LOGCNT]
    mov edx, [rdx+rsi*4]
    push rsi
    call JxlM_ReadPrefixCode
    pop rsi
    test eax, eax
    jnz .fail0
    inc esi
    jmp .prefixloop
.done:
    call JxlM_CheckErr
    test eax, eax
    jnz .fail0
    mov rax, r12
    jmp .out
.lz:
    mov ecx, JXLM_D_LZ77
    mov edx, 4
    call JxlM_Fail
    xor eax, eax
    jmp .out
.invalidpop:
    pop rax
.invalid:
    mov ecx, JXLM_D_CTXMAP
    xor edx, edx
    call JxlM_Fail
    xor eax, eax
    jmp .out
.failpop:
    pop rax
.fail0:
    xor eax, eax
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    ret

; EntropyInit(rcx=header)
JxlM_EntropyInit:
    cmp dword [rcx+8], 0
    jne .prefix
    push rcx
    mov ecx, 32
    call JxlM_Bits
    pop rcx
    mov [rcx+16], eax
    ret
.prefix:
    mov dword [rcx+16], 0
    ret

; CheckFinal(rcx=header) ; eax 0/1
JxlM_CheckFinal:
    call JxlM_CheckErr
    test eax, eax
    jnz .fail
    cmp dword [rcx+8], 0
    jne .ok
    cmp dword [rcx+16], 0x130000
    jne .bad
.ok:
    xor eax, eax
    ret
.bad:
    mov ecx, JXLM_D_FINAL
    xor edx, edx
    jmp JxlM_Fail
.fail:
    mov eax, 1
    ret

; ReadValue(rcx=header, edx=ctx) -> eax valeur u32
JxlM_ReadValue:
    push r12
    push r13
    mov r12, rcx
    cmp edx, [r12]
    jae .invalid
    movzx eax, byte [r12+32+rdx]
    mov rcx, [r12+24]
    shl rax, 6
    add rcx, rax
    mov r13, rcx            ; cluster
    cmp dword [r12+8], 0
    jne .prefix
    ; ANS
    mov eax, [r12+16]       ; state
    mov ecx, eax
    and ecx, 0xFFF          ; idx
    mov edx, 12
    sub edx, [r12+12]       ; log_bucket
    push rdx
    mov eax, ecx
    mov ecx, edx
    shr eax, cl             ; bucket
    pop rdx
    mov r8d, 1
    mov ecx, edx
    shl r8d, cl
    dec r8d
    and r8d, [r12+16]       ; pos = idx & mask (idx bas 12 bits)
    mov rcx, [r13+8]
    mov edx, eax
    shl rdx, 5
    add rcx, rdx            ; entry
    cmp r8d, [rcx]
    jb .left
    mov edx, [rcx+4]        ; right
    mov eax, [rcx+8]
    add eax, r8d            ; offset
    mov ecx, [rcx+16]       ; freq1
    jmp .next
.left:
    mov edx, eax            ; bucket
    mov eax, r8d            ; offset=pos
    mov ecx, [rcx+12]       ; freq0
.next:
    test ecx, ecx
    jz .invalid
    mov r8d, edx            ; token
    mov edx, [r12+16]
    shr edx, 12
    imul rcx, rdx
    add rcx, rax            ; next_state 64 bits
    mov rax, 0xFFFFFFFF
    cmp rcx, rax
    ja .invalid
    cmp rcx, 65536
    jae .store
    push rcx
    push r8
    mov ecx, 16
    call JxlM_Bits
    pop r8
    pop rcx
    shl rcx, 16
    or rcx, rax
.store:
    mov [r12+16], ecx
    mov edx, r8d
    jmp .hybrid
.prefix:
    cmp dword [r13+56], -1
    je .prefixdecode
    mov edx, [r13+56]
    jmp .hybrid
.prefixdecode:
    lea rcx, [r13+24]
    mov rdx, [r13+8]
    call JxlM_PrefixDecodeRaw
    cmp eax, -1
    je .invalid
    mov edx, eax
.hybrid:
    mov rcx, r13
    call JxlM_HybridValue
    jmp .out
.invalid:
    mov ecx, JXLM_D_ENTROPY
    xor edx, edx
    call JxlM_Fail
    xor eax, eax
.out:
    pop r13
    pop r12
    ret

; ---- arbre MA ------------------------------------------------------------
; ReadTree -> rax tree ou 0
JxlM_ReadTree:
    push r12
    push r13
    push r14
    push r15
    mov ecx, 64
    call JxlM_Alloc
    test rax, rax
    jz .fail0
    mov r12, rax            ; tree
    mov ecx, JM_MAXNODES*32
    call JxlM_Alloc
    test rax, rax
    jz .fail0
    mov [r12], rax
    mov edx, 6
    xor r8d, r8d
    call JxlM_ReadEntropyHeader
    test rax, rax
    jz .fail0
    mov r13, rax            ; header arbre
    mov rcx, rax
    call JxlM_EntropyInit
    xor r14d, r14d          ; count
    xor r15d, r15d          ; leaves
    mov dword [r12+16], 0   ; max_prop
    push qword 1            ; pending
.loop:
    cmp qword [rsp], 0
    je .done
    cmp r14d, JM_MAXNODES
    jae .invalidpop
    dec qword [rsp]
    mov rcx, r13
    mov edx, 1
    call JxlM_ReadValue     ; prop+1
    cmp dword [rbx+JM_DETAIL], 0
    jne .failpop
    mov rcx, [r12]
    mov edx, r14d
    shl rdx, 5
    add rcx, rdx            ; node
    test eax, eax
    jz .leaf
    dec eax                 ; prop
    cmp eax, 79
    ja .invalidpop
    mov [rcx], eax
    cmp eax, [r12+16]
    jbe .split
    mov [r12+16], eax
.split:
    push rcx
    mov rcx, r13
    xor edx, edx
    call JxlM_ReadValue     ; split value code
    pop rcx
    cmp dword [rbx+JM_DETAIL], 0
    jne .failpop
    call JxlM_Unpack
    mov [rcx+4], eax
    mov eax, r14d
    add eax, [rsp]          ; pending (dword bas)
    inc eax
    mov [rcx+8], eax        ; left
    add qword [rsp], 2
    inc r14d
    jmp .loop
.leaf:
    mov dword [rcx], -1
    push rcx
    mov rcx, r13
    mov edx, 2
    call JxlM_ReadValue     ; predictor
    pop rcx
    cmp eax, 13
    ja .invalidpop
    mov [rcx+12], eax
    cmp eax, 6
    jne .off
    or dword [rbx+JM_FLAGS], 32
.off:
    push rcx
    mov rcx, r13
    mov edx, 3
    call JxlM_ReadValue
    pop rcx
    call JxlM_Unpack
    mov [rcx+16], eax
    push rcx
    mov rcx, r13
    mov edx, 4
    call JxlM_ReadValue     ; multiplier shift
    pop rcx
    cmp eax, 30
    ja .invalidpop
    push rax
    push rcx
    mov rcx, r13
    mov edx, 5
    call JxlM_ReadValue     ; mantissa
    pop rcx
    pop rdx
    lea eax, [rax+1]
    mov ecx, edx
    shl rax, cl
    mov rcx, [r12]
    mov edx, r14d
    shl rdx, 5
    mov [rcx+rdx+20], eax   ; mult (wrap 32)
    mov [rcx+rdx+24], r15d  ; leaf index
    inc r15d
    inc r14d
    jmp .loop
.done:
    pop rax
    mov rcx, r13
    call JxlM_CheckFinal
    test eax, eax
    jnz .fail0
    mov [r12+8], r14d
    mov [r12+12], r15d
    mov eax, r15d
    mov [rbx+JM_LEAVES], eax
    mov eax, [r12+16]
    mov [rbx+JM_MAXPROP], eax
    mov rax, r12
    jmp .out
.invalidpop:
    pop rax
    mov ecx, JXLM_D_TREE
    xor edx, edx
    call JxlM_Fail
    xor eax, eax
    jmp .out
.failpop:
    pop rax
.fail0:
    xor eax, eax
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    ret

; ---- transforms : lecture + meta-apply -----------------------------------
; ReadTransforms -> TRANS_S / JM_TRANSSCNT ; eax 0/1
JxlM_ReadTransforms:
    push r12
    push r13
    lea rcx, [JxlM_DistTransNb]
    call JxlM_U32Dist
    cmp eax, JM_MAXTRANS
    ja .invalid
    mov [rbx+JM_TRANSSCNT], eax
    xor r12d, r12d
.loop:
    cmp r12d, [rbx+JM_TRANSSCNT]
    jae .done
    lea r13, [rbx+JM_TRANSS]
    mov eax, r12d
    shl rax, 5
    add r13, rax
    lea rdi, [r13]
    xor eax, eax
    mov ecx, 4
    rep stosq
    lea rcx, [JxlM_DistKind]
    call JxlM_U32Dist
    mov [r13], eax
    cmp eax, 0
    je .rct
    cmp eax, 1
    je .pal
    cmp eax, 2
    je .sqz
    jmp .invalid
.rct:
    or dword [rbx+JM_FLAGS], 2
    lea rcx, [JxlM_DistChan]
    call JxlM_U32Dist
    mov [r13+4], eax
    lea rcx, [JxlM_DistRct]
    call JxlM_U32Dist
    mov [r13+8], eax
    jmp .next
.pal:
    or dword [rbx+JM_FLAGS], 1
    lea rcx, [JxlM_DistChan]
    call JxlM_U32Dist
    mov [r13+4], eax
    lea rcx, [JxlM_DistPalNum]
    call JxlM_U32Dist
    mov [r13+8], eax
    lea rcx, [JxlM_DistPalNbc]
    call JxlM_U32Dist
    mov [r13+12], eax
    lea rcx, [JxlM_DistPalNbd]
    call JxlM_U32Dist
    mov [r13+16], eax
    mov ecx, 4
    call JxlM_Bits
    mov [r13+20], eax
    jmp .next
.sqz:
    or dword [rbx+JM_FLAGS], 4
    lea rcx, [JxlM_DistSqzNs]
    call JxlM_U32Dist
    mov [r13+8], eax
    cmp eax, 256
    ja .invalid
    test eax, eax
    jz .next
    mov ecx, eax
    shl rcx, 4
    call JxlM_Alloc
    test rax, rax
    jz .fail
    mov [r13+24], rax
    xor ecx, ecx
.steploop:
    cmp ecx, [r13+8]
    jae .next
    mov rdx, [r13+24]
    mov eax, ecx
    shl rax, 4
    add rdx, rax
    push rcx
    push rdx
    call JxlM_Bool
    pop rdx
    mov [rdx], eax
    push rdx
    call JxlM_Bool
    pop rdx
    mov [rdx+4], eax
    push rdx
    lea rcx, [JxlM_DistChan]
    call JxlM_U32Dist
    pop rdx
    mov [rdx+8], eax
    push rdx
    lea rcx, [JxlM_DistSqzNum]
    call JxlM_U32Dist
    pop rdx
    mov [rdx+12], eax
    pop rcx
    inc ecx
    jmp .steploop
.next:
    call JxlM_CheckErr
    test eax, eax
    jnz .fail
    inc r12d
    jmp .loop
.done:
    xor eax, eax
    jmp .out
.invalid:
    mov ecx, JXLM_D_TRANSFORM
    xor edx, edx
    call JxlM_Fail
    jmp .out
.fail:
    mov eax, 1
.out:
    pop r13
    pop r12
    ret

; MetaApply : INIT -> CUR, transforms TRANS_S ; eax 0/1
JxlM_MetaApply:
    push r12
    push r13
    push r14
    push r15
    lea rsi, [rbx+JM_INIT]
    lea rdi, [rbx+JM_CUR]
    mov ecx, [rbx+JM_INITCNT]
    call JxlM_MoveCh
    mov eax, [rbx+JM_INITCNT]
    mov [rbx+JM_CURCNT], eax
    mov dword [rbx+JM_CURNBM], 0
    xor r12d, r12d          ; transform index
.tloop:
    cmp r12d, [rbx+JM_TRANSSCNT]
    jae .done
    lea r13, [rbx+JM_TRANSS]
    mov eax, r12d
    shl rax, 5
    add r13, rax
    mov eax, [r13]
    test eax, eax
    jz .rct
    cmp eax, 1
    je .pal
    cmp eax, 2
    je .sqz
    jmp .invalid
.rct:
    mov eax, [r13+4]
    add eax, 3
    cmp eax, [rbx+JM_CURCNT]
    ja .invalid
    cmp dword [r13+8], 41
    ja .invalid
    jmp .tnext
.pal:
    mov eax, [r13+4]
    add eax, [r13+8]
    cmp eax, [rbx+JM_CURCNT]
    ja .invalid
    cmp dword [r13+8], 1
    jb .invalid
    cmp dword [r13+8], 16
    ja .invalid
    cmp dword [r13+20], 13
    ja .invalid
    mov eax, [r13+12]
    add eax, [r13+16]
    cmp eax, 100000
    ja .invalid
    mov eax, [r13+4]        ; begin
    cmp eax, [rbx+JM_CURNBM]
    jae .palmeta
    add eax, [r13+8]
    cmp eax, [rbx+JM_CURNBM]
    ja .invalid
    mov eax, 2
    sub eax, [r13+8]
    add [rbx+JM_CURNBM], eax
    cmp dword [rbx+JM_CURNBM], 0
    jl .invalid
    jmp .palinsert
.palmeta:
    inc dword [rbx+JM_CURNBM]
.palinsert:
    mov eax, [rbx+JM_CURCNT]
    inc eax
    cmp eax, JM_MAXCH
    ja .invalid
    ; inserer meta en 0 : decaler CUR a droite de 1
    lea rsi, [rbx+JM_CUR]
    lea rdi, [rbx+JM_CUR+64]
    mov ecx, [rbx+JM_CURCNT]
    call JxlM_MoveCh
    inc dword [rbx+JM_CURCNT]
    lea rdi, [rbx+JM_CUR]
    xor eax, eax
    mov ecx, 8
    rep stosq
    lea rdi, [rbx+JM_CUR]
    mov eax, [r13+12]
    add eax, [r13+16]
    mov [rdi+8], eax        ; w = nb_colors+nb_deltas
    mov eax, [r13+8]
    mov [rdi+12], eax       ; h = num_c
    mov dword [rdi+16], -1
    mov dword [rdi+20], -1
    mov dword [rdi+24], 1
    ; supprimer num-1 canaux a begin+2
    mov ecx, [r13+8]
    dec ecx
    jz .tnext
    mov eax, [r13+4]
    lea eax, [rax+2]        ; position suppression
    lea rdi, [rbx+JM_CUR]
    mov edx, eax
    shl rdx, 6
    add rdi, rdx
    lea rsi, [rdi+rcx*8]
    ; rsi = rdi + (num-1)*64
    mov eax, ecx
    shl rax, 6
    lea rsi, [rdi+rax]
    mov eax, [rbx+JM_CURCNT]
    mov edx, [r13+4]
    sub eax, edx
    sub eax, 2
    sub eax, ecx            ; nombre a deplacer
    mov ecx, eax
    call JxlM_MoveCh
    mov eax, [r13+8]
    dec eax
    sub [rbx+JM_CURCNT], eax
    jmp .tnext
.sqz:
    cmp dword [r13+8], 0
    jne .sqzsteps
    ; squeeze par defaut : generer les steps
    mov ecx, 64*16
    call JxlM_Alloc
    test rax, rax
    jz .fail
    mov [r13+24], rax
    mov r14, rax            ; steps out
    xor r15d, r15d          ; nb steps
    mov eax, [rbx+JM_CURNBM]
    cmp eax, [rbx+JM_CURCNT]
    jae .sqzgen_done
    ; first=r8d, count=r9d, w=r10d, h=r11d
    mov r8d, eax
    mov r9d, [rbx+JM_CURCNT]
    sub r9d, eax
    lea rcx, [rbx+JM_CUR]
    mov eax, r8d
    shl rax, 6
    mov r10d, [rcx+rax+8]
    mov r11d, [rcx+rax+12]
    cmp r9d, 2
    jbe .sqzgen_main
    lea eax, [r8+1]
    shl rax, 6
    cmp [rcx+rax+8], r10d
    jne .sqzgen_main
    cmp [rcx+rax+12], r11d
    jne .sqzgen_main
    ; steps (1,0,first+1,2),(0,0,first+1,2)
    mov dword [r14], 1
    mov dword [r14+4], 0
    lea eax, [r8+1]
    mov [r14+8], eax
    mov dword [r14+12], 2
    add r14, 16
    inc r15d
    mov dword [r14], 0
    mov dword [r14+4], 0
    lea eax, [r8+1]
    mov [r14+8], eax
    mov dword [r14+12], 2
    add r14, 16
    inc r15d
.sqzgen_main:
    cmp r10d, r11d
    ja .sqzgen_loop
    cmp r11d, 8
    jbe .sqzgen_loop
    mov dword [r14], 0
    mov dword [r14+4], 1
    mov [r14+8], r8d
    mov [r14+12], r9d
    add r14, 16
    inc r15d
    lea r11d, [r11+1]
    shr r11d, 1
.sqzgen_loop:
    cmp r10d, 8
    ja .sqzgen_h
    cmp r11d, 8
    jbe .sqzgen_done
.sqzgen_h:
    cmp r10d, 8
    jbe .sqzgen_v
    mov dword [r14], 1
    mov dword [r14+4], 1
    mov [r14+8], r8d
    mov [r14+12], r9d
    add r14, 16
    inc r15d
    lea r10d, [r10+1]
    shr r10d, 1
.sqzgen_v:
    cmp r11d, 8
    jbe .sqzgen_loop
    mov dword [r14], 0
    mov dword [r14+4], 1
    mov [r14+8], r8d
    mov [r14+12], r9d
    add r14, 16
    inc r15d
    lea r11d, [r11+1]
    shr r11d, 1
    jmp .sqzgen_loop
.sqzgen_done:
    mov [r13+8], r15d
.sqzsteps:
    xor r14d, r14d          ; step index
.steploop:
    cmp r14d, [r13+8]
    jae .tnext
    mov r15, [r13+24]
    mov eax, r14d
    shl rax, 4
    add r15, rax            ; step
    mov eax, [r15+8]
    add eax, [r15+12]
    cmp eax, [rbx+JM_CURCNT]
    ja .invalid
    cmp dword [r15+12], 1
    jb .invalid
    mov eax, [r15+8]
    cmp eax, [rbx+JM_CURNBM]
    jae .sqzapply
    add eax, [r15+12]
    cmp eax, [rbx+JM_CURNBM]
    ja .invalid
    cmp dword [r15+4], 0
    je .invalid
    mov eax, [r15+12]
    add [rbx+JM_CURNBM], eax
.sqzapply:
    mov eax, [rbx+JM_CURCNT]
    add eax, [r15+12]
    cmp eax, JM_MAXCH
    ja .invalid
    ; at = in_place ? begin+num : cnt
    mov eax, [rbx+JM_CURCNT]
    cmp dword [r15+4], 0
    je .sqzat
    mov eax, [r15+8]
    add eax, [r15+12]
.sqzat:
    push rax                ; at
    ; decaler a droite de num a partir de at
    lea rsi, [rbx+JM_CUR]
    mov edx, eax
    shl rdx, 6
    add rsi, rdx
    mov eax, [r15+12]
    shl rax, 6
    lea rdi, [rsi+rax]
    mov ecx, [rbx+JM_CURCNT]
    pop rax
    push rax
    sub ecx, eax
    call JxlM_MoveCh
    mov eax, [r15+12]
    add [rbx+JM_CURCNT], eax
    pop rax                 ; at
    ; pour c in begin..begin+num-1 : modifier + residu a at+(c-begin)
    xor ecx, ecx
.sqzchan:
    cmp ecx, [r15+12]
    jae .stepnext
    push rax
    push rcx
    lea rsi, [rbx+JM_CUR]
    mov edx, [r15+8]
    add edx, ecx
    shl rdx, 6
    add rsi, rdx            ; canal
    lea rdi, [rbx+JM_CUR]
    lea edx, [rax+rcx]
    shl rdx, 6
    add rdi, rdx            ; residu
    push rsi
    push rdi
    xor eax, eax
    mov ecx, 8
    rep stosq               ; residu zero (rdi avance, restaure apres)
    pop rdi
    pop rsi
    cmp dword [r15], 0
    je .sqzvert
    mov eax, [rsi+8]        ; w
    lea edx, [rax+1]
    shr edx, 1              ; new w
    mov [rsi+8], edx
    sub eax, edx
    mov [rdi+8], eax        ; res w
    mov eax, [rsi+12]
    mov [rdi+12], eax
    cmp dword [rsi+16], 0
    jl .sqzshifts
    inc dword [rsi+16]
    jmp .sqzshifts
.sqzvert:
    mov eax, [rsi+12]
    lea edx, [rax+1]
    shr edx, 1
    mov [rsi+12], edx
    sub eax, edx
    mov [rdi+12], eax
    mov eax, [rsi+8]
    mov [rdi+8], eax
    cmp dword [rsi+20], 0
    jl .sqzshifts
    inc dword [rsi+20]
.sqzshifts:
    mov eax, [rsi+16]
    mov [rdi+16], eax
    mov eax, [rsi+20]
    mov [rdi+20], eax
    pop rcx
    pop rax
    inc ecx
    jmp .sqzchan
.stepnext:
    inc r14d
    jmp .steploop
.tnext:
    inc r12d
    jmp .tloop
.done:
    xor eax, eax
    jmp .out
.invalid:
    mov ecx, JXLM_D_TRANSFORM
    xor edx, edx
    call JxlM_Fail
    jmp .out
.fail:
    mov eax, 1
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    ret

; ---- predicteurs ---------------------------------------------------------
; ErrorWeight(ecx=sum, edx=w) -> eax
JxlM_ErrorWeight:
    push r12
    mov r12d, edx
    lea eax, [rcx+1]
    call JxlM_BitsLen
    sub eax, 6              ; bitlen(sum+1)-1-5
    jns .shiftok
    xor eax, eax
.shiftok:
    mov edx, ecx
    mov ecx, eax
    shr edx, cl
    cmp edx, 63
    jbe .idxok
    mov edx, 63
.idxok:
    lea rax, [JxlM_DivLookup]
    mov eax, [rax+rdx*4]
    imul rax, r12
    shr rax, cl
    lea eax, [rax+4]
    pop r12
    ret

; Weighted : voisins/erreurs dans ctx, WP ptr dans JM_TMPQ.
; -> eax guess, JM_WPRAW, JM_MAXERR, JM_SUB[4]
JxlM_Weighted:
    push r12
    push r13
    push r14
    push r15
    sub rsp, 64             ; eW,eN,eNW,eNE, weights[4], pe sums
    mov r12, [rbx+JM_TMPQ]  ; wp
    mov ecx, [rbx+JM_RX]
    ; eW
    xor eax, eax
    test ecx, ecx
    jz .ew
    mov rax, [rbx+JM_CURTRUE]
    mov eax, [rax+rcx*4]    ; cur_true[rx] = erreur pixel gauche
.ew:
    mov [rsp], eax
    mov rax, [rbx+JM_PREVTRUE]
    mov edx, [rax+rcx*4+4]  ; eN = prev_true[rx+1]
    mov [rsp+4], edx
    test ecx, ecx
    jz .enw0
    mov edx, [rax+rcx*4]    ; eNW = prev_true[rx]
    jmp .enw
.enw0:
    mov edx, [rsp+4]
.enw:
    mov [rsp+8], edx
    lea edx, [rcx+1]
    cmp edx, [rbx+JM_RW]
    jae .ene0
    mov edx, [rax+rcx*4+8]  ; eNE = prev_true[rx+2]
    jmp .ene
.ene0:
    mov edx, [rsp+4]
.ene:
    mov [rsp+12], edx
    ; max_err signe de plus grande valeur absolue (eW,eN,eNW,eNE)
    mov eax, [rsp]
    mov ecx, 1
.maxloop:
    cmp ecx, 4
    jae .maxdone
    mov edx, [rsp+rcx*4]
    mov esi, edx
    test esi, esi
    jns .abs1
    neg esi
.abs1:
    mov edi, eax
    test edi, edi
    jns .abs2
    neg edi
.abs2:
    cmp esi, edi
    cmova eax, edx
    inc ecx
    jmp .maxloop
.maxdone:
    mov [rbx+JM_MAXERR], eax
    ; sous-predicteurs (x8)
    mov eax, [rbx+JM_NBW]
    shl eax, 3
    mov r13d, eax           ; W3
    mov eax, [rbx+JM_NBN]
    shl eax, 3
    mov r14d, eax           ; N3
    mov eax, [rbx+JM_NBNW]
    shl eax, 3
    mov r15d, eax           ; NW3
    mov eax, [rbx+JM_NBNE]
    shl eax, 3              ; NE3 dans eax
    lea edx, [r13+rax]
    sub edx, r14d
    mov [rbx+JM_SUB], edx   ; sub0
    mov edx, [rsp+4]
    add edx, [rsp]
    add edx, [rsp+12]
    imul edx, [r12]         ; p1
    sar edx, 5
    mov esi, r14d
    sub esi, edx
    mov [rbx+JM_SUB+4], esi ; sub1
    mov edx, [rsp+4]
    add edx, [rsp]
    add edx, [rsp+8]
    imul edx, [r12+4]       ; p2
    sar edx, 5
    mov esi, r13d
    sub esi, edx
    mov [rbx+JM_SUB+8], esi ; sub2
    mov eax, [rbx+JM_NBNN]
    shl eax, 3
    sub eax, r14d           ; NN3-N3
    imul eax, [r12+20]      ; p3d
    mov edx, r15d
    sub edx, r13d           ; NW3-W3
    imul edx, [r12+24]      ; p3e
    add eax, edx
    mov edx, [rsp+8]
    imul edx, [r12+8]       ; p3a
    add eax, edx
    mov edx, [rsp+4]
    imul edx, [r12+12]      ; p3b
    add eax, edx
    mov edx, [rsp+12]
    imul edx, [r12+16]      ; p3c
    add eax, edx
    sar eax, 5
    mov edx, r14d
    sub edx, eax
    mov [rbx+JM_SUB+12], edx ; sub3
    ; sommes pe par sous-predicteur
    xor r13d, r13d          ; i
.peloop:
    cmp r13d, 4
    jae .weights
    mov eax, [rbx+JM_RW]
    lea r14d, [rax+2]       ; stride
    mov rax, [rbx+JM_PREVPE]
    mov edx, r13d
    imul edx, r14d
    lea rax, [rax+rdx*4]    ; prev_pe[i]
    mov ecx, [rbx+JM_RX]
    ; pe_at(-1)+pe_at(0)+pe_at(1) bornes clampees
    xor r15d, r15d
    mov edx, ecx
    dec edx
    jns .pe1
    xor edx, edx
.pe1:
    add r15d, [rax+rdx*4+4]
    add r15d, [rax+rcx*4+4]
    lea edx, [rcx+1]
    cmp edx, [rbx+JM_RW]
    jb .pe2
    mov edx, [rbx+JM_RW]
    dec edx
.pe2:
    add r15d, [rax+rdx*4+4]
    ; + cur_pe[i][rx] si rx>=1, + cur_pe[i][rx-1] si rx>=2,
    ; + cur_pe[i][rx] si rx==rw-1 et rx>=1
    mov rax, [rbx+JM_CURPE]
    mov edx, r13d
    imul edx, r14d
    lea rax, [rax+rdx*4]
    cmp ecx, 1
    jb .pedone
    add r15d, [rax+rcx*4]
    cmp ecx, 2
    jb .pe3
    add r15d, [rax+rcx*4-4]
.pe3:
    lea edx, [rcx+1]
    cmp edx, [rbx+JM_RW]
    jne .pedone
    add r15d, [rax+rcx*4]
.pedone:
    test r15d, r15d
    jns .pepos
    xor r15d, r15d
.pepos:
    mov ecx, r15d
    mov edx, [r12+28+r13*4] ; w[i]
    call JxlM_ErrorWeight
    mov [rsp+16+r13*4], eax
    inc r13d
    jmp .peloop
.weights:
    mov eax, [rsp+16]
    add eax, [rsp+20]
    add eax, [rsp+24]
    add eax, [rsp+28]       ; total
    call JxlM_BitsLen
    sub eax, 5              ; bitlen(total)-1-4
    jns .wshiftok
    xor eax, eax
.wshiftok:
    mov ecx, eax
    xor edx, edx            ; nouveau total
    xor esi, esi
.wloop:
    cmp esi, 4
    jae .wdone
    mov eax, [rsp+16+rsi*4]
    shr eax, cl
    mov [rsp+16+rsi*4], eax
    add edx, eax
    inc esi
    jmp .wloop
.wdone:
    mov r13d, edx           ; total
    mov eax, edx
    shr eax, 1
    dec eax
    movsxd rax, eax         ; acc
    xor ecx, ecx
.accloop:
    cmp ecx, 4
    jae .accdone
    mov edx, [rbx+JM_SUB+rcx*4]
    movsxd rdx, edx
    mov esi, [rsp+16+rcx*4]
    imul rdx, rsi
    add rax, rdx
    inc ecx
    jmp .accloop
.accdone:
    lea ecx, [r13-1]
    cmp ecx, 63
    jbe .divok
    mov ecx, 63
.divok:
    lea rdx, [JxlM_DivLookup]
    mov edx, [rdx+rcx*4]
    imul rax, rdx
    sar rax, 24
    mov r14d, eax           ; pred
    ; clamp conditionnel
    mov eax, [rsp+4]        ; eN
    xor eax, [rsp]          ; ^eW
    mov edx, [rsp+4]
    xor edx, [rsp+8]        ; eN^eNW
    or eax, edx
    test eax, eax
    jg .noclamp
    mov eax, [rbx+JM_NBW]
    shl eax, 3
    mov edx, [rbx+JM_NBNE]
    shl edx, 3
    mov ecx, [rbx+JM_NBN]
    shl ecx, 3
    ; min dans esi, max dans edi
    mov esi, eax
    cmp esi, edx
    cmovg esi, edx
    cmp esi, ecx
    cmovg esi, ecx
    mov edi, eax
    cmp edi, edx
    cmovl edi, edx
    cmp edi, ecx
    cmovl edi, ecx
    cmp r14d, esi
    cmovl r14d, esi
    cmp r14d, edi
    cmovg r14d, edi
.noclamp:
    mov [rbx+JM_WPRAW], r14d
    lea eax, [r14+3]
    sar eax, 3
    add rsp, 64
    pop r15
    pop r14
    pop r13
    pop r12
    ret

; PredictSimple(ecx=pred) -> eax
JxlM_PredictSimple:
    cmp ecx, 0
    je .zero
    cmp ecx, 1
    je .w
    cmp ecx, 2
    je .n
    cmp ecx, 3
    je .avgwn
    cmp ecx, 4
    je .select
    cmp ecx, 5
    je .gradient
    cmp ecx, 7
    je .ne
    cmp ecx, 8
    je .nw
    cmp ecx, 9
    je .ww
    cmp ecx, 10
    je .avgwnw
    cmp ecx, 11
    je .avgnnw
    cmp ecx, 12
    je .avgnne
    ; 13 AvgAll
    mov eax, [rbx+JM_NBN]
    imul eax, 6
    mov edx, [rbx+JM_NBNN]
    lea edx, [rdx*2]
    sub eax, edx
    mov edx, [rbx+JM_NBW]
    imul edx, 7
    add eax, edx
    add eax, [rbx+JM_NBWW]
    add eax, [rbx+JM_NBNEE]
    mov edx, [rbx+JM_NBNE]
    lea edx, [rdx+rdx*2]
    add eax, edx
    add eax, 8
    mov ecx, 16
    cdq
    idiv ecx
    ret
.zero:
    xor eax, eax
    ret
.w:
    mov eax, [rbx+JM_NBW]
    ret
.n:
    mov eax, [rbx+JM_NBN]
    ret
.ne:
    mov eax, [rbx+JM_NBNE]
    ret
.nw:
    mov eax, [rbx+JM_NBNW]
    ret
.ww:
    mov eax, [rbx+JM_NBWW]
    ret
.avgwn:
    mov eax, [rbx+JM_NBW]
    add eax, [rbx+JM_NBN]
    mov ecx, 2
    cdq
    idiv ecx
    ret
.avgwnw:
    mov eax, [rbx+JM_NBW]
    add eax, [rbx+JM_NBNW]
    mov ecx, 2
    cdq
    idiv ecx
    ret
.avgnnw:
    mov eax, [rbx+JM_NBN]
    add eax, [rbx+JM_NBNW]
    mov ecx, 2
    cdq
    idiv ecx
    ret
.avgnne:
    mov eax, [rbx+JM_NBN]
    add eax, [rbx+JM_NBNE]
    mov ecx, 2
    cdq
    idiv ecx
    ret
.select:
    mov eax, [rbx+JM_NBN]
    sub eax, [rbx+JM_NBNW]
    test eax, eax
    jns .sel1
    neg eax
.sel1:
    mov edx, [rbx+JM_NBW]
    sub edx, [rbx+JM_NBNW]
    test edx, edx
    jns .sel2
    neg edx
.sel2:
    cmp eax, edx
    jb .w
    jmp .n
.gradient:
    mov eax, [rbx+JM_NBW]
    add eax, [rbx+JM_NBN]
    sub eax, [rbx+JM_NBNW]
    mov edx, [rbx+JM_NBW]
    mov ecx, [rbx+JM_NBN]
    mov esi, edx
    cmp esi, ecx
    cmovg esi, ecx
    mov edi, edx
    cmp edi, ecx
    cmovl edi, ecx
    cmp eax, esi
    cmovl eax, esi
    cmp eax, edi
    cmovg eax, edi
    ret

; ---- decodage canal / flux -----------------------------------------------
; AllocChannelData(rcx=desc) ; eax 0/1
JxlM_AllocChannelData:
    push r12
    mov r12, rcx
    cmp qword [r12], 0
    jne .done
    mov eax, [r12+8]
    test eax, eax
    jz .invalid
    cmp eax, 100000
    ja .invalid
    mov eax, [r12+12]
    test eax, eax
    jz .invalid
    cmp eax, 100000
    ja .invalid
    mov eax, [r12+8]
    mov edx, [r12+12]
    imul rax, rdx
    cmp rax, 33554432
    ja .invalid
    lea rcx, [rax*4]
    call JxlM_Alloc
    test rax, rax
    jz .fail
    mov [r12], rax
.done:
    xor eax, eax
    jmp .out
.invalid:
    mov ecx, JXLM_D_CHANNEL
    xor edx, edx
    call JxlM_Fail
    jmp .out
.fail:
    mov eax, 1
.out:
    pop r12
    ret

; DecodeChannel : JM_CHPTR, JM_CHIDX, JM_DSSID, JM_DSTREE, JM_DSRESID,
; WP dans JM_WPCUR ; eax 0/1
JxlM_DecodeChannel:
    push r12
    push r13
    push r14
    push r15
    mov r12, [rbx+JM_CHPTR]
    mov rcx, r12
    call JxlM_AllocChannelData
    test eax, eax
    jnz .fail
    mov eax, [r12+8]
    mov [rbx+JM_RW], eax
    mov eax, [r12+12]
    mov [rbx+JM_RH], eax
    ; references : canaux precedents meme forme, plus proche d'abord
    mov dword [rbx+JM_REFSCNT], 0
    mov rax, [rbx+JM_DSTREE]
    mov eax, [rax+16]       ; max_prop
    cmp eax, 16
    jb .refs_done
    sub eax, 16
    add eax, 4
    shr eax, 2              ; want = ceil((max_prop+1-16)/4)
    cmp eax, 16
    jbe .wantok
    mov eax, 16
.wantok:
    mov r13d, eax           ; want
    mov ecx, [rbx+JM_CHIDX]
.refloop:
    test ecx, ecx
    jz .refs_done
    cmp dword [rbx+JM_REFSCNT], r13d
    jae .refs_done
    dec ecx
    lea rdx, [rbx+JM_CUR]
    mov eax, ecx
    shl rax, 6
    add rdx, rax
    mov eax, [rdx+8]
    cmp eax, [r12+8]
    jne .refloop
    mov eax, [rdx+12]
    cmp eax, [r12+12]
    jne .refloop
    cmp qword [rdx], 0
    je .refloop
    lea rax, [rbx+JM_REFS]
    mov esi, [rbx+JM_REFSCNT]
    mov [rax+rsi*8], rdx
    inc dword [rbx+JM_REFSCNT]
    jmp .refloop
.refs_done:
    ; tableaux d'erreurs weighted (bump temporaire)
    mov rax, [rbx+JM_BUMP]
    push rax
    mov eax, [rbx+JM_RW]
    lea rcx, [rax+2]
    shl rcx, 2
    push rcx
    call JxlM_Alloc
    test rax, rax
    jz .failpop2
    mov [rbx+JM_PREVTRUE], rax
    mov rcx, [rsp]
    call JxlM_Alloc
    test rax, rax
    jz .failpop2
    mov [rbx+JM_CURTRUE], rax
    mov rcx, [rsp]
    shl rcx, 2
    call JxlM_Alloc
    test rax, rax
    jz .failpop2
    mov [rbx+JM_PREVPE], rax
    mov rcx, [rsp]
    shl rcx, 2
    call JxlM_Alloc
    test rax, rax
    jz .failpop2
    mov [rbx+JM_CURPE], rax
    pop rcx
    lea rax, [rbx+JM_WPCUR]
    mov [rbx+JM_TMPQ], rax
    xor r13d, r13d          ; ry
.yloop:
    cmp r13d, [rbx+JM_RH]
    jae .ydone
    mov [rbx+JM_RY], r13d
    mov dword [rbx+JM_GRADIENT], 0
    xor r14d, r14d          ; rx
.xloop:
    cmp r14d, [rbx+JM_RW]
    jae .xdone
    mov [rbx+JM_RX], r14d
    ; voisins
    mov r15, [r12]          ; data
    mov eax, r13d
    imul eax, [rbx+JM_RW]
    add eax, r14d
    mov r8d, eax            ; index pixel
    ; W
    test r14d, r14d
    jz .w_top
    mov eax, [r15+r8*4-4]
    jmp .w_done
.w_top:
    test r13d, r13d
    jz .w_zero
    mov eax, r8d
    sub eax, [rbx+JM_RW]
    mov eax, [r15+rax*4]
    jmp .w_done
.w_zero:
    xor eax, eax
.w_done:
    mov [rbx+JM_NBW], eax
    test r13d, r13d
    jz .top0
    mov eax, r8d
    sub eax, [rbx+JM_RW]
    mov edx, [r15+rax*4]
    mov [rbx+JM_NBN], edx   ; N
    test r14d, r14d
    jz .nw_w
    mov edx, [r15+rax*4-4]
    jmp .nw_done
.nw_w:
    mov edx, [rbx+JM_NBW]
.nw_done:
    mov [rbx+JM_NBNW], edx
    lea edx, [r14+1]
    cmp edx, [rbx+JM_RW]
    jae .ne_n
    mov edx, [r15+rax*4+4]
    jmp .ne_done
.ne_n:
    mov edx, [rbx+JM_NBN]
.ne_done:
    mov [rbx+JM_NBNE], edx
    lea edx, [r14+2]
    cmp edx, [rbx+JM_RW]
    jae .nee_ne
    mov edx, [r15+rax*4+8]
    jmp .nee_done
.nee_ne:
    mov edx, [rbx+JM_NBNE]
.nee_done:
    mov [rbx+JM_NBNEE], edx
    jmp .nn
.top0:
    mov eax, [rbx+JM_NBW]
    mov [rbx+JM_NBN], eax
    mov [rbx+JM_NBNW], eax
    mov [rbx+JM_NBNE], eax
    mov [rbx+JM_NBNEE], eax
.nn:
    cmp r13d, 2
    jb .nn_n
    mov eax, r8d
    mov edx, [rbx+JM_RW]
    lea edx, [rdx*2]
    sub eax, edx
    mov eax, [r15+rax*4]
    mov [rbx+JM_NBNN], eax
    jmp .ww
.nn_n:
    mov eax, [rbx+JM_NBN]
    mov [rbx+JM_NBNN], eax
.ww:
    cmp r14d, 2
    jb .ww_w
    mov eax, [r15+r8*4-8]
    mov [rbx+JM_NBWW], eax
    jmp .weighted
.ww_w:
    mov eax, [rbx+JM_NBW]
    mov [rbx+JM_NBWW], eax
.weighted:
    push r8
    call JxlM_Weighted
    pop r8
    mov r15d, eax           ; wp guess (data ptr recharge plus tard)
    ; proprietes
    lea rdi, [rbx+JM_PROPS]
    xor eax, eax
    mov ecx, 80
    rep stosd
    lea rdi, [rbx+JM_PROPS]
    mov eax, [rbx+JM_CHIDX]
    mov [rdi], eax
    mov eax, [rbx+JM_DSSID]
    mov [rdi+4], eax
    mov [rdi+8], r13d
    mov [rdi+12], r14d
    mov eax, [rbx+JM_NBN]
    test eax, eax
    jns .p4
    neg eax
.p4:
    mov [rdi+16], eax
    mov eax, [rbx+JM_NBW]
    test eax, eax
    jns .p5
    neg eax
.p5:
    mov [rdi+20], eax
    mov eax, [rbx+JM_NBN]
    mov [rdi+24], eax
    mov eax, [rbx+JM_NBW]
    mov [rdi+28], eax
    sub eax, [rbx+JM_GRADIENT]
    mov [rdi+32], eax       ; prop8
    mov eax, [rbx+JM_NBW]
    add eax, [rbx+JM_NBN]
    sub eax, [rbx+JM_NBNW]
    mov [rbx+JM_GRADIENT], eax
    mov [rdi+36], eax       ; prop9
    mov eax, [rbx+JM_NBW]
    sub eax, [rbx+JM_NBNW]
    mov [rdi+40], eax
    mov eax, [rbx+JM_NBNW]
    sub eax, [rbx+JM_NBN]
    mov [rdi+44], eax
    mov eax, [rbx+JM_NBN]
    sub eax, [rbx+JM_NBNE]
    mov [rdi+48], eax
    mov eax, [rbx+JM_NBN]
    sub eax, [rbx+JM_NBNN]
    mov [rdi+52], eax
    mov eax, [rbx+JM_NBW]
    sub eax, [rbx+JM_NBWW]
    mov [rdi+56], eax
    mov eax, [rbx+JM_MAXERR]
    mov [rdi+60], eax
    ; references
    xor ecx, ecx
.refprops:
    cmp ecx, [rbx+JM_REFSCNT]
    jae .tree
    lea rax, [rbx+JM_REFS]
    mov rax, [rax+rcx*8]
    mov rax, [rax]          ; data ref
    mov edx, r13d
    imul edx, [rbx+JM_RW]
    add edx, r14d
    mov esi, [rax+rdx*4]    ; v
    push rcx
    push rsi
    ; left
    xor edi, edi
    test r14d, r14d
    jz .refleft
    mov edi, [rax+rdx*4-4]
.refleft:
    mov r8d, edi            ; top=left par defaut
    mov r9d, edi            ; topleft=left
    test r13d, r13d
    jz .refgrad
    mov eax, edx
    sub eax, [rbx+JM_RW]
    ; rax data recharge
    lea rdx, [rbx+JM_REFS]
    pop rsi
    pop rcx
    push rcx
    push rsi
    mov rdx, [rdx+rcx*8]
    mov rdx, [rdx]
    mov r8d, [rdx+rax*4]    ; top
    test r14d, r14d
    jz .refgrad
    mov r9d, [rdx+rax*4-4]  ; topleft
.refgrad:
    mov eax, r8d
    add eax, edi
    sub eax, r9d            ; gradient ref
    mov edx, edi
    cmp edx, r8d
    cmovg edx, r8d          ; min(top,left)
    mov esi, edi
    cmp esi, r8d
    cmovl esi, r8d          ; max
    cmp eax, edx
    cmovl eax, edx
    cmp eax, esi
    cmovg eax, esi          ; gradient clampe
    pop rsi                 ; v
    pop rcx
    mov edx, esi
    sub edx, eax            ; miss
    lea rdi, [rbx+JM_PROPS]
    lea eax, [rcx*4+16]
    mov r8d, esi
    test r8d, r8d
    jns .rp1
    neg r8d
.rp1:
    mov [rdi+rax*4], r8d
    mov [rdi+rax*4+4], esi
    mov r8d, edx
    test r8d, r8d
    jns .rp2
    neg r8d
.rp2:
    mov [rdi+rax*4+8], r8d
    mov [rdi+rax*4+12], edx
    inc ecx
    jmp .refprops
.tree:
    mov rax, [rbx+JM_DSTREE]
    mov r8, [rax]           ; nodes
    xor ecx, ecx            ; idx
    mov edx, [rax+8]        ; count (borne anti-cycle)
.treeloop:
    test edx, edx
    jz .invalidpop
    dec edx
    mov eax, ecx
    shl rax, 5
    lea rax, [r8+rax]       ; node
    cmp dword [rax], 0
    jl .leaf
    mov esi, [rax]
    lea rdi, [rbx+JM_PROPS]
    mov esi, [rdi+rsi*4]
    cmp esi, [rax+4]
    jg .left
    mov ecx, [rax+8]
    inc ecx
    jmp .treeloop
.left:
    mov ecx, [rax+8]
    jmp .treeloop
.leaf:
    push rax
    mov rcx, [rbx+JM_DSRESID]
    mov edx, [rax+24]
    call JxlM_ReadValue
    pop rcx                 ; node
    cmp dword [rbx+JM_DETAIL], 0
    jne .failpop
    call JxlM_Unpack        ; residu
    push rcx
    push rax
    cmp dword [rcx+12], 6
    je .guesswp
    mov ecx, [rcx+12]
    call JxlM_PredictSimple
    jmp .guessdone
.guesswp:
    mov eax, r15d
.guessdone:
    pop rdx                 ; residu
    pop rcx                 ; node
    add eax, [rcx+16]       ; + offset
    mov esi, [rcx+20]
    imul esi, edx
    add eax, esi            ; valeur
    mov rdx, [r12]
    mov esi, r13d
    imul esi, [rbx+JM_RW]
    add esi, r14d
    mov [rdx+rsi*4], eax
    ; mise a jour erreurs weighted
    mov edx, eax
    shl edx, 3
    mov esi, [rbx+JM_WPRAW]
    sub esi, edx
    mov rax, [rbx+JM_CURTRUE]
    lea ecx, [r14+1]
    mov [rax+rcx*4], esi
    xor ecx, ecx
.pestore:
    cmp ecx, 4
    jae .xnext
    mov eax, [rbx+JM_SUB+rcx*4]
    sub eax, edx
    test eax, eax
    jns .peabs
    neg eax
.peabs:
    add eax, 3
    shr eax, 3
    mov esi, [rbx+JM_RW]
    lea esi, [rsi+2]
    imul esi, ecx
    lea esi, [rsi+r14+1]
    mov rdi, [rbx+JM_CURPE]
    mov [rdi+rsi*4], eax
    inc ecx
    jmp .pestore
.xnext:
    inc r14d
    jmp .xloop
.xdone:
    ; prev = cur, cur = zero (echanger pointeurs, zeroer nouveau cur)
    mov rax, [rbx+JM_PREVTRUE]
    mov rcx, [rbx+JM_CURTRUE]
    mov [rbx+JM_PREVTRUE], rcx
    mov [rbx+JM_CURTRUE], rax
    mov rdi, rax
    xor eax, eax
    mov ecx, [rbx+JM_RW]
    lea ecx, [rcx+2]
    rep stosd
    mov rax, [rbx+JM_PREVPE]
    mov rcx, [rbx+JM_CURPE]
    mov [rbx+JM_PREVPE], rcx
    mov [rbx+JM_CURPE], rax
    mov rdi, rax
    xor eax, eax
    mov ecx, [rbx+JM_RW]
    lea ecx, [rcx+2]
    shl ecx, 2
    rep stosd
    inc r13d
    jmp .yloop
.ydone:
    pop rax
    mov [rbx+JM_BUMP], rax
    xor eax, eax
    jmp .out
.invalidpop:
    pop rax
    mov ecx, JXLM_D_CHANNEL
    xor edx, edx
    call JxlM_Fail
    jmp .out
.failpop:
    pop rax
    mov eax, 1
    jmp .out
.failpop2:
    pop rcx
    pop rax
.fail:
    mov eax, 1
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    ret

; DecodeStream : INITCNT, DSMAX (0=tout), DSSID ; eax 0/1
; sortie CUR/CURCNT/CURNBM, DS_LAST, TRANS_S, WP_CUR
JxlM_DecodeStream:
    push r12
    push r13
    push r14
    call JxlM_Bool          ; use_global
    mov r12d, eax
    call JxlM_Bool          ; wp all_default
    test eax, eax
    jz .wpread
    lea rdi, [rbx+JM_WPCUR]
    mov dword [rdi], 16
    mov dword [rdi+4], 10
    mov dword [rdi+8], 7
    mov dword [rdi+12], 7
    mov dword [rdi+16], 7
    mov dword [rdi+20], 0
    mov dword [rdi+24], 0
    mov dword [rdi+28], 13
    mov dword [rdi+32], 12
    mov dword [rdi+36], 12
    mov dword [rdi+40], 12
    jmp .transforms
.wpread:
    xor ecx, ecx
.wploop:
    cmp ecx, 7
    jae .wpw
    push rcx
    mov ecx, 5
    call JxlM_Bits
    pop rcx
    lea rdi, [rbx+JM_WPCUR]
    mov [rdi+rcx*4], eax
    inc ecx
    jmp .wploop
.wpw:
    xor ecx, ecx
.wpwl:
    cmp ecx, 4
    jae .transforms
    push rcx
    mov ecx, 4
    call JxlM_Bits
    pop rcx
    lea rdi, [rbx+JM_WPCUR]
    mov [rdi+28+rcx*4], eax
    inc ecx
    jmp .wpwl
.transforms:
    call JxlM_ReadTransforms
    test eax, eax
    jnz .fail
    call JxlM_MetaApply
    test eax, eax
    jnz .fail
    ; prefixe a decoder
    mov eax, [rbx+JM_CURCNT]
    mov [rbx+JM_DSLAST], eax
    cmp dword [rbx+JM_DSMAX], 0
    je .allocdata
    xor ecx, ecx
.prefix:
    cmp ecx, [rbx+JM_CURCNT]
    jae .allocdata
    cmp ecx, [rbx+JM_CURNBM]
    jb .prefixnext
    lea rdx, [rbx+JM_CUR]
    mov eax, ecx
    shl rax, 6
    mov eax, [rdx+rax+8]
    cmp eax, [rbx+JM_DSMAX]
    ja .prefixstop
    lea rdx, [rbx+JM_CUR]
    mov eax, ecx
    shl rax, 6
    mov eax, [rdx+rax+12]
    cmp eax, [rbx+JM_DSMAX]
    ja .prefixstop
.prefixnext:
    inc ecx
    jmp .prefix
.prefixstop:
    mov [rbx+JM_DSLAST], ecx
.allocdata:
    cmp dword [rbx+JM_DSLAST], 0
    je .done
    xor ecx, ecx
.allocloop:
    cmp ecx, [rbx+JM_DSLAST]
    jae .tree
    lea rdx, [rbx+JM_CUR]
    mov eax, ecx
    shl rax, 6
    lea rcx, [rdx+rax]
    push qword [rsp]        ; placeholder equilibre ci-dessous
    pop rax
    ; rcx=desc, index sauve dans r13d
    jmp .allocone
.allocone:
    ; retrouver index depuis rcx
    lea rax, [rbx+JM_CUR]
    mov r13, rcx
    sub r13, rax
    shr r13, 6
    call JxlM_AllocChannelData
    test eax, eax
    jnz .fail
    lea ecx, [r13+1]
    jmp .allocloop
.tree:
    mov rax, [rbx+JM_BUMP]
    push rax                ; mark local
    test r12d, r12d
    jz .localtree
    mov rax, [rbx+JM_GTREE]
    test rax, rax
    jz .invalidpop
    mov [rbx+JM_DSTREE], rax
    mov rax, [rbx+JM_GRESID]
    mov [rbx+JM_DSRESID], rax
    jmp .init
.localtree:
    call JxlM_ReadTree
    test rax, rax
    jz .failpop
    mov [rbx+JM_DSTREE], rax
    mov edx, [rax+12]
    xor r8d, r8d
    call JxlM_ReadEntropyHeader
    test rax, rax
    jz .failpop
    mov [rbx+JM_DSRESID], rax
.init:
    mov rcx, [rbx+JM_DSRESID]
    call JxlM_EntropyInit
    xor r13d, r13d
.chanloop:
    cmp r13d, [rbx+JM_DSLAST]
    jae .final
    lea rax, [rbx+JM_CUR]
    mov edx, r13d
    shl rdx, 6
    add rax, rdx
    mov [rbx+JM_CHPTR], rax
    mov [rbx+JM_CHIDX], r13d
    push r13
    call JxlM_DecodeChannel
    pop r13
    test eax, eax
    jnz .failpop
    inc r13d
    jmp .chanloop
.final:
    mov rcx, [rbx+JM_DSRESID]
    call JxlM_CheckFinal
    test eax, eax
    jnz .failpop
    pop rax
    test r12d, r12d
    jnz .done
    mov [rbx+JM_BUMP], rax  ; liberer arbre/entropie locaux
.done:
    xor eax, eax
    jmp .out
.invalidpop:
    pop rax
    mov ecx, JXLM_D_CHANNEL
    xor edx, edx
    call JxlM_Fail
    jmp .out
.failpop:
    pop rax
.fail:
    mov eax, 1
.out:
    pop r14
    pop r13
    pop r12
    ret

; ---- inverse transforms --------------------------------------------------
%define JM_UNDOTRANS 512
%define JM_UNDOTRCNT 520

; Neighbors(rcx=data, edx=w, r8d=x, r9d=y) -> JM_NB*
JxlM_Neighbors:
    mov eax, r9d
    imul eax, edx
    add eax, r8d            ; index
    test r8d, r8d
    jz .wtop
    mov esi, [rcx+rax*4-4]
    jmp .wdone
.wtop:
    test r9d, r9d
    jz .wzero
    mov esi, eax
    sub esi, edx
    mov esi, [rcx+rsi*4]
    jmp .wdone
.wzero:
    xor esi, esi
.wdone:
    mov [rbx+JM_NBW], esi
    test r9d, r9d
    jz .top0
    mov esi, eax
    sub esi, edx
    mov edi, [rcx+rsi*4]
    mov [rbx+JM_NBN], edi
    test r8d, r8d
    jz .nww
    mov edi, [rcx+rsi*4-4]
    jmp .nwdone
.nww:
    mov edi, [rbx+JM_NBW]
.nwdone:
    mov [rbx+JM_NBNW], edi
    lea edi, [r8+1]
    cmp edi, edx
    jae .nen
    mov edi, [rcx+rsi*4+4]
    jmp .nedone
.nen:
    mov edi, [rbx+JM_NBN]
.nedone:
    mov [rbx+JM_NBNE], edi
    lea edi, [r8+2]
    cmp edi, edx
    jae .neene
    mov edi, [rcx+rsi*4+8]
    jmp .needone
.neene:
    mov edi, [rbx+JM_NBNE]
.needone:
    mov [rbx+JM_NBNEE], edi
    jmp .nn
.top0:
    mov eax, [rbx+JM_NBW]
    mov [rbx+JM_NBN], eax
    mov [rbx+JM_NBNW], eax
    mov [rbx+JM_NBNE], eax
    mov [rbx+JM_NBNEE], eax
    mov eax, r9d
    imul eax, edx
    add eax, r8d
.nn:
    cmp r9d, 2
    jb .nnn
    mov esi, eax
    lea edi, [rdx*2]
    sub esi, edi
    mov esi, [rcx+rsi*4]
    mov [rbx+JM_NBNN], esi
    jmp .ww
.nnn:
    mov esi, [rbx+JM_NBN]
    mov [rbx+JM_NBNN], esi
.ww:
    cmp r8d, 2
    jb .www
    mov esi, [rcx+rax*4-8]
    mov [rbx+JM_NBWW], esi
    ret
.www:
    mov esi, [rbx+JM_NBW]
    mov [rbx+JM_NBWW], esi
    ret

; InvRCT(rcx=transform) ; eax 0/1
JxlM_InvRCT:
    push r12
    push r13
    push r14
    push r15
    mov r12, rcx
    cmp dword [r12+8], 0
    je .done
    mov eax, [r12+4]
    add eax, 3
    cmp eax, [rbx+JM_UNDOCNT]
    ja .invalid
    mov rax, [rbx+JM_UNDOBASE]
    mov edx, [r12+4]
    shl rdx, 6
    lea r13, [rax+rdx]      ; c0
    mov eax, [r13+8]
    cmp eax, [r13+64+8]
    jne .invalid
    cmp eax, [r13+128+8]
    jne .invalid
    mov eax, [r13+12]
    cmp eax, [r13+64+12]
    jne .invalid
    cmp eax, [r13+128+12]
    jne .invalid
    ; perm/custom
    mov eax, [r12+8]
    xor edx, edx
    mov ecx, 7
    div ecx                 ; eax=perm, edx=custom
    push rax
    push rdx
    ; positions dest a,b,c dans pile +16,+20,+24 (apres pushes)
    sub rsp, 24
    mov eax, [rsp+32]       ; perm
    xor edx, edx
    mov ecx, 3
    div ecx                 ; eax=perm/3 edx=perm%3
    mov [rsp], edx          ; pos0
    lea ecx, [rdx+rax+1]
    cmp ecx, 3
    jb .pos1
    sub ecx, 3
.pos1:
    mov [rsp+4], ecx        ; pos1 = (perm+1+perm/3)%3 approx via pos0
    ; recalcul exact : pos1=(perm+1+perm/3)%3, pos2=(perm+2-perm/3)%3
    mov eax, [rsp+32]
    lea ecx, [rax+1]
    mov edx, eax
    shr edx, 1              ; perm/3 pour perm 0..5 : 0,0,0,1,1,1 via /3 ci-dessous
    ; division propre
    push rax
    xor edx, edx
    mov ecx, 3
    div ecx                 ; eax=perm/3
    mov edx, eax
    pop rax
    lea ecx, [rax+rdx+1]
    cmp ecx, 3
    jb .pos1b
    sub ecx, 3
    cmp ecx, 3
    jb .pos1b
    sub ecx, 3
.pos1b:
    mov [rsp+4], ecx
    lea ecx, [rax+2]
    sub ecx, edx
    cmp ecx, 3
    jb .pos2
    sub ecx, 3
.pos2:
    mov [rsp+8], ecx
    mov eax, [r13+8]
    imul eax, [r13+12]
    mov r14d, eax           ; npixels
    xor r15d, r15d
.pixloop:
    cmp r15d, r14d
    jae .pixdone
    mov rax, [r13]
    mov r8d, [rax+r15*4]    ; in0
    mov rax, [r13+64]
    mov r9d, [rax+r15*4]    ; in1
    mov rax, [r13+128]
    mov r10d, [rax+r15*4]   ; in2
    mov eax, [rsp+24]       ; custom
    cmp eax, 0
    je .custom0
    cmp eax, 1
    je .custom1
    cmp eax, 2
    je .custom2
    cmp eax, 3
    je .custom3
    cmp eax, 4
    je .custom4
    cmp eax, 5
    je .custom5
    ; custom6 YCoCg
    mov eax, r10d
    sar eax, 1
    mov ecx, r8d
    sub ecx, eax            ; tmp
    mov edx, r10d
    add edx, ecx            ; g -> b
    mov eax, r9d
    sar eax, 1
    mov esi, ecx
    sub esi, eax            ; btmp -> c
    mov eax, esi
    add eax, r9d            ; r -> a
    mov r8d, eax
    mov r9d, edx
    mov r10d, esi
    jmp .store
.custom0:
    jmp .store
.custom1:
    add r10d, r8d
    jmp .store
.custom2:
    add r9d, r8d
    jmp .store
.custom3:
    add r9d, r8d
    add r10d, r8d
    jmp .store
.custom4:
    lea eax, [r8+r10]
    sar eax, 1
    add r9d, eax
    jmp .store
.custom5:
    add r10d, r8d
    lea eax, [r8+r10]
    sar eax, 1
    add r9d, eax
.store:
    ; a->pos0, b->pos1, c->pos2 (descripteurs c0+pos*64)
    mov eax, [rsp]
    shl rax, 6
    mov rax, [r13+rax]
    mov [rax+r15*4], r8d
    mov eax, [rsp+4]
    shl rax, 6
    mov rax, [r13+rax]
    mov [rax+r15*4], r9d
    mov eax, [rsp+8]
    shl rax, 6
    mov rax, [r13+rax]
    mov [rax+r15*4], r10d
    inc r15d
    jmp .pixloop
.pixdone:
    add rsp, 24
    pop rax
    pop rax
.done:
    xor eax, eax
    jmp .out
.invalid:
    mov ecx, JXLM_D_TRANSFORM
    xor edx, edx
    call JxlM_Fail
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    ret

; PaletteValue : eax=index, ecx=c, rdx=palette desc -> eax
JxlM_PaletteValue:
    push r12
    push r13
    mov r12d, ecx
    mov r13, rdx
    test eax, eax
    js .delta
    cmp eax, [r13+8]
    jae .implicit
    cmp r12d, [r13+12]
    jae .zero
    mov edx, r12d
    imul edx, [r13+8]
    add edx, eax
    mov rax, [r13]
    mov eax, [rax+rdx*4]
    jmp .out
.zero:
    xor eax, eax
    jmp .out
.delta:
    cmp r12d, 3
    jae .zero
    neg eax
    dec eax                 ; j=-(i+1)
    xor edx, edx
    mov ecx, 143            ; 1+2*(72-1)
    div ecx
    mov eax, edx            ; j%143
    mov ecx, eax
    inc eax
    shr eax, 1              ; (j+1)/2
    lea edx, [rax*2+rax]
    add edx, r12d
    lea rax, [JxlM_DeltaPal]
    movsx eax, byte [rax+rdx]
    test ecx, 1
    jnz .out
    neg eax
    jmp .out
.implicit:
    sub eax, [r13+8]
    cmp eax, 64
    jae .cube125
    mov ecx, r12d
    shl ecx, 1
    shr eax, cl
    and eax, 3
    imul eax, 255
    shr eax, 2              ; *255/4 (positif)
    add eax, 32
    jmp .out
.cube125:
    sub eax, 64
    mov ecx, r12d
.div5:
    test ecx, ecx
    jz .mod5
    xor edx, edx
    push rcx
    mov ecx, 5
    div ecx
    pop rcx
    dec ecx
    jmp .div5
.mod5:
    xor edx, edx
    mov ecx, 5
    div ecx
    mov eax, edx
    imul eax, 255
    shr eax, 2
.out:
    pop r13
    pop r12
    ret

; InvPalette(rcx=transform) ; eax 0/1
JxlM_InvPalette:
    push r12
    push r13
    push r14
    push r15
    mov r12, rcx
    mov eax, [r12+4]
    inc eax
    cmp eax, [rbx+JM_UNDOCNT]
    jae .invalid
    mov rax, [rbx+JM_UNDOBASE]
    mov r13, rax            ; palette desc (canal 0)
    mov edx, [r12+4]
    inc edx
    shl rdx, 6
    lea r14, [rax+rdx]      ; index desc
    cmp qword [r13], 0
    je .invalid
    cmp qword [r14], 0
    je .invalid
    ; descripteurs sortie dans JM_TMPCH
    xor ecx, ecx
.outdesc:
    cmp ecx, [r12+8]
    jae .allocerr
    lea rdi, [rbx+JM_TMPCH]
    mov eax, ecx
    shl rax, 6
    add rdi, rax
    push rcx
    push rdi
    xor eax, eax
    mov ecx, 8
    rep stosq
    pop rdi
    mov eax, [r14+8]
    mov [rdi+8], eax
    mov eax, [r14+12]
    mov [rdi+12], eax
    mov eax, [r14+16]
    mov [rdi+16], eax
    mov eax, [r14+20]
    mov [rdi+20], eax
    mov rcx, rdi
    call JxlM_AllocChannelData
    pop rcx
    test eax, eax
    jnz .fail
    inc ecx
    jmp .outdesc
.allocerr:
    mov rax, [rbx+JM_BUMP]
    push rax                ; mark erreurs
    mov eax, [r14+8]
    lea rcx, [rax+2]
    shl rcx, 2
    push rcx
    call JxlM_Alloc
    test rax, rax
    jz .failpop2
    mov [rbx+JM_PREVTRUE], rax
    mov rcx, [rsp]
    call JxlM_Alloc
    test rax, rax
    jz .failpop2
    mov [rbx+JM_CURTRUE], rax
    mov rcx, [rsp]
    shl rcx, 2
    call JxlM_Alloc
    test rax, rax
    jz .failpop2
    mov [rbx+JM_PREVPE], rax
    mov rcx, [rsp]
    shl rcx, 2
    call JxlM_Alloc
    test rax, rax
    jz .failpop2
    mov [rbx+JM_CURPE], rax
    pop rcx
    mov rax, [rbx+JM_WPUNDO]
    mov [rbx+JM_TMPQ], rax
    mov eax, [r14+8]
    mov [rbx+JM_RW], eax
    mov eax, [r14+12]
    mov [rbx+JM_RH], eax
    xor r15d, r15d          ; c
.cloop:
    cmp r15d, [r12+8]
    jae .cdone
    ; zero erreurs
    mov rdi, [rbx+JM_PREVTRUE]
    xor eax, eax
    mov ecx, [rbx+JM_RW]
    lea ecx, [rcx+2]
    rep stosd
    mov rdi, [rbx+JM_CURTRUE]
    mov ecx, [rbx+JM_RW]
    lea ecx, [rcx+2]
    rep stosd
    mov rdi, [rbx+JM_PREVPE]
    mov ecx, [rbx+JM_RW]
    lea ecx, [rcx+2]
    shl ecx, 2
    rep stosd
    mov rdi, [rbx+JM_CURPE]
    mov ecx, [rbx+JM_RW]
    lea ecx, [rcx+2]
    shl ecx, 2
    rep stosd
    xor r8d, r8d            ; y (sauve pile dans boucle)
.yloop:
    cmp r8d, [rbx+JM_RH]
    jae .ydone
    xor r9d, r9d            ; x
.xloop:
    cmp r9d, [rbx+JM_RW]
    jae .xdone
    mov [rbx+JM_RX], r9d
    mov [rbx+JM_RY], r8d
    mov eax, r8d
    imul eax, [rbx+JM_RW]
    add eax, r9d
    mov rdx, [r14]
    mov eax, [rdx+rax*4]    ; index
    push r8
    push r9
    push rax
    mov ecx, r15d
    mov rdx, r13
    call JxlM_PaletteValue
    pop rcx                 ; index
    pop r9
    pop r8
    push rax                ; valeur palette/delta
    cmp ecx, [r12+16]       ; index < nb_deltas ?
    jge .store
    ; prediction sur canal sortie c
    lea rax, [rbx+JM_TMPCH]
    mov edx, r15d
    shl rdx, 6
    mov rcx, [rax+rdx]      ; data sortie
    push r8
    push r9
    mov edx, [rbx+JM_RW]
    mov r8d, r9d
    mov r9d, [rsp+8]        ; y
    call JxlM_Neighbors
    pop r9
    pop r8
    cmp dword [r12+20], 6
    je .wpred
    push r8
    push r9
    mov ecx, [r12+20]
    call JxlM_PredictSimple
    pop r9
    pop r8
    jmp .addpred
.wpred:
    push r8
    push r9
    call JxlM_Weighted
    pop r9
    pop r8
.addpred:
    add [rsp], eax
.store:
    pop rax
    lea rdx, [rbx+JM_TMPCH]
    mov ecx, r15d
    shl rcx, 6
    mov rdx, [rdx+rcx]
    mov ecx, r8d
    imul ecx, [rbx+JM_RW]
    add ecx, r9d
    mov [rdx+rcx*4], eax
    ; maj erreurs weighted si pred=6 et deltas
    cmp dword [r12+20], 6
    jne .xnext
    cmp dword [r12+16], 0
    je .xnext
    mov edx, eax
    shl edx, 3
    mov esi, [rbx+JM_WPRAW]
    sub esi, edx
    mov rax, [rbx+JM_CURTRUE]
    lea ecx, [r9+1]
    mov [rax+rcx*4], esi
    xor ecx, ecx
.pestore:
    cmp ecx, 4
    jae .xnext
    mov eax, [rbx+JM_SUB+rcx*4]
    sub eax, edx
    test eax, eax
    jns .peabs
    neg eax
.peabs:
    add eax, 3
    shr eax, 3
    mov esi, [rbx+JM_RW]
    lea esi, [rsi+2]
    imul esi, ecx
    lea esi, [rsi+r9+1]
    mov rdi, [rbx+JM_CURPE]
    mov [rdi+rsi*4], eax
    inc ecx
    jmp .pestore
.xnext:
    inc r9d
    jmp .xloop
.xdone:
    mov rax, [rbx+JM_PREVTRUE]
    mov rcx, [rbx+JM_CURTRUE]
    mov [rbx+JM_PREVTRUE], rcx
    mov [rbx+JM_CURTRUE], rax
    mov rdi, rax
    xor eax, eax
    mov ecx, [rbx+JM_RW]
    lea ecx, [rcx+2]
    rep stosd
    mov rax, [rbx+JM_PREVPE]
    mov rcx, [rbx+JM_CURPE]
    mov [rbx+JM_PREVPE], rcx
    mov [rbx+JM_CURPE], rax
    mov rdi, rax
    xor eax, eax
    mov ecx, [rbx+JM_RW]
    lea ecx, [rcx+2]
    shl ecx, 2
    rep stosd
    inc r8d
    jmp .yloop
.ydone:
    inc r15d
    jmp .cloop
.cdone:
    pop rax
    mov [rbx+JM_BUMP], rax
    ; reconstruire liste dans JM_INIT puis recopier
    lea rdi, [rbx+JM_INIT]
    mov rsi, [rbx+JM_UNDOBASE]
    add rsi, 64
    mov ecx, [r12+4]        ; begin canaux [1..begin]
    call JxlM_MoveCh
    lea rdi, [rbx+JM_INIT]
    mov eax, [r12+4]
    shl rax, 6
    add rdi, rax
    lea rsi, [rbx+JM_TMPCH]
    mov ecx, [r12+8]
    call JxlM_MoveCh
    lea rdi, [rbx+JM_INIT]
    mov eax, [r12+4]
    add eax, [r12+8]
    shl rax, 6
    add rdi, rax
    mov rsi, [rbx+JM_UNDOBASE]
    mov eax, [r12+4]
    add eax, 2
    shl rax, 6
    add rsi, rax
    mov ecx, [rbx+JM_UNDOCNT]
    sub ecx, [r12+4]
    sub ecx, 2
    call JxlM_MoveCh
    mov eax, [rbx+JM_UNDOCNT]
    add eax, [r12+8]
    sub eax, 2
    cmp eax, JM_MAXCH
    ja .invalid
    mov [rbx+JM_UNDOCNT], eax
    lea rsi, [rbx+JM_INIT]
    mov rdi, [rbx+JM_UNDOBASE]
    mov ecx, eax
    call JxlM_MoveCh
    xor eax, eax
    jmp .out
.invalid:
    mov ecx, JXLM_D_PALETTE
    xor edx, edx
    call JxlM_Fail
    jmp .out
.failpop2:
    pop rcx
    pop rax
.fail:
    mov eax, 1
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    ret

; Tendency(eax=a, edx=b, ecx=c) -> eax
JxlM_Tendency:
    push r12
    push r13
    push r14
    mov r12d, eax
    mov r13d, edx
    mov r14d, ecx
    cmp eax, edx
    jl .asc
    cmp edx, ecx
    jl .zero
    ; a>=b>=c
    lea eax, [r12*4]
    lea edx, [r14*2+r14]
    sub eax, edx
    sub eax, r13d
    add eax, 6
    mov ecx, 12
    cdq
    idiv ecx                ; d
    mov edx, eax
    and edx, 1
    mov ecx, eax
    sub ecx, edx
    mov esi, r12d
    sub esi, r13d
    lea esi, [rsi*2]
    cmp ecx, esi
    jle .d1
    lea eax, [rsi+1]
.d1:
    mov edx, eax
    and edx, 1
    lea ecx, [rax+rdx]
    mov esi, r13d
    sub esi, r14d
    lea esi, [rsi*2]
    cmp ecx, esi
    jle .out
    mov eax, esi
    jmp .out
.asc:
    cmp edx, ecx
    jg .zero
    ; a<=b<=c
    lea eax, [r12*4]
    lea edx, [r14*2+r14]
    sub eax, edx
    sub eax, r13d
    sub eax, 6
    mov ecx, 12
    cdq
    idiv ecx
    mov edx, eax
    and edx, 1
    lea ecx, [rax+rdx]
    mov esi, r12d
    sub esi, r13d
    lea esi, [rsi*2]
    cmp ecx, esi
    jge .d2
    lea eax, [rsi-1]
.d2:
    mov edx, eax
    and edx, 1
    mov ecx, eax
    sub ecx, edx
    mov esi, r13d
    sub esi, r14d
    lea esi, [rsi*2]
    cmp ecx, esi
    jge .out
    mov eax, esi
    jmp .out
.zero:
    xor eax, eax
.out:
    pop r14
    pop r13
    pop r12
    ret

; SqueezePair(eax=avg, edx=diff) -> eax=first, edx=second
JxlM_SqueezePair:
    mov ecx, edx
    and ecx, 1
    test edx, edx
    jle .adj
    neg ecx
.adj:
    lea eax, [rax*2]
    add eax, edx
    add eax, ecx
    sar eax, 1
    mov ecx, eax
    sub ecx, edx
    mov edx, ecx
    ret

; InvSqueezeStep(rcx=step) ; eax 0/1
JxlM_InvSqueezeStep:
    push r12
    push r13
    push r14
    push r15
    mov r12, rcx
    mov eax, [r12+8]
    add eax, [r12+12]
    cmp eax, [rbx+JM_UNDOCNT]
    ja .invalid
    ; at
    mov eax, [rbx+JM_UNDOCNT]
    sub eax, [r12+12]
    cmp dword [r12+4], 0
    je .at
    mov eax, [r12+8]
    add eax, [r12+12]
.at:
    push rax                ; at
    xor r13d, r13d          ; c offset
.chanloop:
    cmp r13d, [r12+12]
    jae .delete
    mov rax, [rbx+JM_UNDOBASE]
    mov edx, [r12+8]
    add edx, r13d
    shl rdx, 6
    lea r14, [rax+rdx]      ; avg desc
    mov edx, [rsp]
    add edx, r13d
    shl rdx, 6
    lea r15, [rax+rdx]      ; res desc
    cmp qword [r14], 0
    je .invalidpop
    cmp qword [r15], 0
    je .invalidpop
    ; descripteur sortie temporaire JM_TMPCH
    lea rdi, [rbx+JM_TMPCH]
    xor eax, eax
    mov ecx, 8
    rep stosq
    lea rdi, [rbx+JM_TMPCH]
    cmp dword [r12], 0
    je .vertshape
    mov eax, [r14+8]
    add eax, [r15+8]
    mov [rdi+8], eax
    mov eax, [r14+12]
    mov [rdi+12], eax
    cmp eax, [r15+12]
    jne .invalidpop
    jmp .allocout
.vertshape:
    mov eax, [r14+8]
    mov [rdi+8], eax
    cmp eax, [r15+8]
    jne .invalidpop
    mov eax, [r14+12]
    add eax, [r15+12]
    mov [rdi+12], eax
.allocout:
    lea rcx, [rbx+JM_TMPCH]
    call JxlM_AllocChannelData
    test eax, eax
    jnz .failpop
    cmp dword [r12], 0
    je .vert
    ; horizontal
    xor r8d, r8d            ; y
.hy:
    cmp r8d, [r14+12]
    jae .replace
    xor r9d, r9d            ; x res
.hx:
    cmp r9d, [r15+8]
    jae .hxdone
    mov eax, r8d
    imul eax, [r14+8]
    add eax, r9d
    mov rdx, [r14]
    mov r10d, [rdx+rax*4]   ; b=avg[y][x]
    lea ecx, [r9+1]
    cmp ecx, [r14+8]
    jae .hnxtb
    mov r11d, [rdx+rax*4+4]
    jmp .hleft
.hnxtb:
    mov r11d, r10d
.hleft:
    test r9d, r9d
    jz .hleftb
    lea rax, [rbx+JM_TMPCH]
    mov rax, [rax]
    mov ecx, r8d
    lea rdx, [rbx+JM_TMPCH]
    imul ecx, [rdx+8]
    lea ecx, [rcx+r9*2-1]
    mov ecx, [rax+rcx*4]    ; left
    jmp .htend
.hleftb:
    mov ecx, r10d
.htend:
    push r8
    push r9
    push r10
    mov eax, ecx
    mov edx, r10d
    mov ecx, r11d
    call JxlM_Tendency
    pop r10
    pop r9
    pop r8
    mov ecx, r8d
    imul ecx, [r15+8]
    add ecx, r9d
    mov rdx, [r15]
    add eax, [rdx+rcx*4]    ; diff
    push r8
    push r9
    mov edx, eax
    mov eax, r10d
    call JxlM_SqueezePair
    pop r9
    pop r8
    lea rcx, [rbx+JM_TMPCH]
    mov esi, [rcx+8]
    mov rcx, [rcx]
    mov edi, r8d
    imul edi, esi
    lea edi, [rdi+r9*2]
    mov [rcx+rdi*4], eax
    mov [rcx+rdi*4+4], edx
    inc r9d
    jmp .hx
.hxdone:
    lea rax, [rbx+JM_TMPCH]
    test dword [rax+8], 1
    jz .hynext
    mov ecx, r8d
    imul ecx, [rax+8]
    add ecx, [rax+8]
    dec ecx
    mov rdx, [rax]
    mov eax, r8d
    imul eax, [r14+8]
    add eax, [r14+8]
    dec eax
    mov rsi, [r14]
    mov eax, [rsi+rax*4]
    mov [rdx+rcx*4], eax
.hynext:
    inc r8d
    jmp .hy
.vert:
    xor r8d, r8d            ; y res
.vy:
    cmp r8d, [r15+12]
    jae .vlast
    xor r9d, r9d            ; x
.vx:
    cmp r9d, [r14+8]
    jae .vxdone
    mov eax, r8d
    imul eax, [r14+8]
    add eax, r9d
    mov rdx, [r14]
    mov r10d, [rdx+rax*4]   ; b
    lea ecx, [r8+1]
    cmp ecx, [r14+12]
    jae .vnxtb
    mov ecx, [r14+8]
    lea eax, [rax+rcx]
    mov r11d, [rdx+rax*4]
    jmp .vtop
.vnxtb:
    mov r11d, r10d
.vtop:
    test r8d, r8d
    jz .vtopb
    lea rax, [rbx+JM_TMPCH]
    mov ecx, [rax+8]
    lea ecx, [rcx*2]
    mov edx, r8d
    imul edx, ecx
    sub edx, [rax+8]
    add edx, r9d
    mov rax, [rax]
    mov ecx, [rax+rdx*4]    ; top
    jmp .vtend
.vtopb:
    mov ecx, r10d
.vtend:
    push r8
    push r9
    push r10
    mov eax, ecx
    mov edx, r10d
    mov ecx, r11d
    call JxlM_Tendency
    pop r10
    pop r9
    pop r8
    mov ecx, r8d
    imul ecx, [r15+8]
    add ecx, r9d
    mov rdx, [r15]
    add eax, [rdx+rcx*4]
    push r8
    push r9
    mov edx, eax
    mov eax, r10d
    call JxlM_SqueezePair
    pop r9
    pop r8
    lea rcx, [rbx+JM_TMPCH]
    mov esi, [rcx+8]
    mov rcx, [rcx]
    mov edi, r8d
    lea edi, [rdi*2]
    imul edi, esi
    add edi, r9d
    mov [rcx+rdi*4], eax
    lea edi, [rdi+rsi]
    mov [rcx+rdi*4], edx
    inc r9d
    jmp .vx
.vxdone:
    inc r8d
    jmp .vy
.vlast:
    lea rax, [rbx+JM_TMPCH]
    test dword [rax+12], 1
    jz .replace
    mov ecx, [rax+12]
    dec ecx
    imul ecx, [rax+8]
    mov rdi, [rax]
    lea rdi, [rdi+rcx*4]
    mov ecx, [r14+12]
    dec ecx
    imul ecx, [r14+8]
    mov rsi, [r14]
    lea rsi, [rsi+rcx*4]
    mov ecx, [r14+8]
    rep movsd
.replace:
    lea rax, [rbx+JM_TMPCH]
    mov rcx, [rax]
    mov [r14], rcx
    mov ecx, [rax+8]
    mov [r14+8], ecx
    mov ecx, [rax+12]
    mov [r14+12], ecx
    cmp dword [r12], 0
    je .vshift
    cmp dword [r14+16], 0
    jl .channext
    dec dword [r14+16]
    jmp .channext
.vshift:
    cmp dword [r14+20], 0
    jl .channext
    dec dword [r14+20]
.channext:
    inc r13d
    jmp .chanloop
.delete:
    pop rax                 ; at
    mov rdi, [rbx+JM_UNDOBASE]
    mov edx, eax
    shl rdx, 6
    add rdi, rdx
    mov ecx, [r12+12]
    shl rcx, 6
    lea rsi, [rdi+rcx]
    mov ecx, [rbx+JM_UNDOCNT]
    sub ecx, eax
    sub ecx, [r12+12]
    call JxlM_MoveCh
    mov eax, [r12+12]
    sub [rbx+JM_UNDOCNT], eax
    xor eax, eax
    jmp .out
.invalidpop:
    pop rax
.invalid:
    mov ecx, JXLM_D_SQUEEZE
    xor edx, edx
    call JxlM_Fail
    jmp .out
.failpop:
    pop rax
    mov eax, 1
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    ret

; UndoTransforms : UNDOBASE/UNDOCNT, UNDOTRANS/UNDOTRCNT, WPUNDO
JxlM_UndoTransforms:
    push r12
    push r13
    mov r12d, [rbx+JM_UNDOTRCNT]
.loop:
    test r12d, r12d
    jz .done
    dec r12d
    mov rax, [rbx+JM_UNDOTRANS]
    mov edx, r12d
    shl rdx, 5
    lea r13, [rax+rdx]
    mov eax, [r13]
    test eax, eax
    jz .rct
    cmp eax, 1
    je .pal
    cmp eax, 2
    je .sqz
    jmp .invalid
.rct:
    mov rcx, r13
    call JxlM_InvRCT
    test eax, eax
    jnz .fail
    jmp .loop
.pal:
    mov rcx, r13
    call JxlM_InvPalette
    test eax, eax
    jnz .fail
    jmp .loop
.sqz:
    mov eax, [r13+8]
    push rax
.steploop:
    cmp qword [rsp], 0
    je .stepdone
    dec qword [rsp]
    mov rcx, [r13+24]
    mov rax, [rsp]
    shl rax, 4
    add rcx, rax
    call JxlM_InvSqueezeStep
    test eax, eax
    jnz .failpop
    jmp .steploop
.stepdone:
    pop rax
    jmp .loop
.done:
    xor eax, eax
    jmp .out
.invalid:
    mov ecx, JXLM_D_TRANSFORM
    xor edx, edx
    call JxlM_Fail
    jmp .out
.failpop:
    pop rax
.fail:
    mov eax, 1
.out:
    pop r13
    pop r12
    ret

; ---- decodage complet ----------------------------------------------------
; SetSection(ecx=index TOC)
JxlM_SetSection:
    mov rax, [rbx+JM_TOCPTR]
    mov edx, ecx
    shl rdx, 4
    mov rcx, [rax+rdx]
    shl rcx, 3
    mov [rbx+JM_BITPOS], rcx
    mov rcx, [rax+rdx+8]
    shl rcx, 3
    add rcx, [rbx+JM_BITPOS]
    mov [rbx+JM_BITEND], rcx
    ret

JxlM_Decode:
    push r12
    push r13
    push r14
    push r15
    mov rax, [rbx+JM_BUF]
    cmp byte [rax], 0xFF
    jne .unsupported
    cmp byte [rax+1], 0x0A
    jne .unsupported
    mov qword [rbx+JM_BITPOS], 16
    mov rax, [rbx+JM_LEN]
    shl rax, 3
    mov [rbx+JM_BITEND], rax
    call JxlM_ImageHeader
    test eax, eax
    jnz .fail
    call JxlM_FrameHeader
    test eax, eax
    jnz .fail
    call JxlM_TOC
    test eax, eax
    jnz .fail
    ; besoins work / outCap
    mov eax, [rbx+JM_W]
    mov edx, [rbx+JM_H]
    imul rax, rdx
    mov r12, rax            ; pixels
    lea rax, [rax*8]
    shl rax, 3              ; pixels*64
    lea rax, [rax+r12*4]    ; + pixels*4... total ~68/pixel
    add rax, 0x200000
    mov rcx, [rbx+JM_INFO]
    cmp rax, [rcx+40]
    jbe .needok
    mov [rcx+40], rax
.needok:
    cmp rax, [rbx+JM_WORKSIZE]
    ja .workneed
    lea rax, [r12*4]
    cmp qword [rbx+JM_OUT], 0
    je .outcap
    mov rcx, [rbx+JM_INFO]
    cmp rax, [rcx+16]
    ja .outcap
    ; LfGlobal
    xor ecx, ecx
    call JxlM_SetSection
    call JxlM_Bool          ; LF dequant all_default
    test eax, eax
    jnz .gtreeflag
    mov ecx, 48
    call JxlM_SkipBytes
    ; SkipBytes compte des octets : 48 bits = 6 octets, corriger
    ; (bitpos avance de 48*8, on recule de 48*8-48)
    sub qword [rbx+JM_BITPOS], 48*8-48
.gtreeflag:
    call JxlM_Bool          ; arbre global present
    test eax, eax
    jz .init
    call JxlM_ReadTree
    test rax, rax
    jz .fail
    mov [rbx+JM_GTREE], rax
    mov edx, [rax+12]
    xor r8d, r8d
    call JxlM_ReadEntropyHeader
    test rax, rax
    jz .fail
    mov [rbx+JM_GRESID], rax
.init:
    mov eax, [rbx+JM_NCOLOR]
    add eax, [rbx+JM_EXTRA]
    mov [rbx+JM_INITCNT], eax
    xor ecx, ecx
.initloop:
    cmp ecx, [rbx+JM_INITCNT]
    jae .globalstream
    lea rdi, [rbx+JM_INIT]
    mov eax, ecx
    shl rax, 6
    add rdi, rax
    push rcx
    push rdi
    xor eax, eax
    mov ecx, 8
    rep stosq
    pop rdi
    mov eax, [rbx+JM_W]
    mov [rdi+8], eax
    mov eax, [rbx+JM_H]
    mov [rdi+12], eax
    pop rcx
    inc ecx
    jmp .initloop
.globalstream:
    mov dword [rbx+JM_DSSID], 0
    mov dword [rbx+JM_DSMAX], 0
    cmp dword [rbx+JM_SINGLE], 0
    jne .gsdecode
    mov eax, [rbx+JM_GROUPDIM]
    mov [rbx+JM_DSMAX], eax
    or dword [rbx+JM_FLAGS], 64
.gsdecode:
    call JxlM_DecodeStream
    test eax, eax
    jnz .fail
    mov eax, [rbx+JM_DSLAST]
    mov [rbx+JM_GLOBALLAST], eax
    ; CUR -> CODED, TRANS_S -> TRANS_G, WP_CUR -> WP_G
    lea rsi, [rbx+JM_CUR]
    lea rdi, [rbx+JM_CODED]
    mov ecx, [rbx+JM_CURCNT]
    call JxlM_MoveCh
    mov eax, [rbx+JM_CURCNT]
    mov [rbx+JM_CODEDCNT], eax
    mov eax, [rbx+JM_CURNBM]
    mov [rbx+JM_CODEDNBM], eax
    lea rsi, [rbx+JM_TRANSS]
    lea rdi, [rbx+JM_TRANSG]
    mov ecx, [rbx+JM_TRANSSCNT]
    shl rcx, 5
    rep movsb
    mov eax, [rbx+JM_TRANSSCNT]
    mov [rbx+JM_TRANSGCNT], eax
    lea rsi, [rbx+JM_WPCUR]
    lea rdi, [rbx+JM_WPG]
    mov ecx, 11
    rep movsd
    cmp dword [rbx+JM_SINGLE], 0
    jne .undo
    ; allouer les canaux codes restants
    xor ecx, ecx
.alloccoded:
    cmp ecx, [rbx+JM_CODEDCNT]
    jae .lfgroups
    lea rax, [rbx+JM_CODED]
    mov edx, ecx
    shl rdx, 6
    lea rcx, [rax+rdx]
    push qword [rsp]
    pop rax
    lea rax, [rbx+JM_CODED]
    mov r13, rcx
    sub r13, rax
    shr r13, 6
    call JxlM_AllocChannelData
    test eax, eax
    jnz .fail
    lea ecx, [r13+1]
    jmp .alloccoded
.lfgroups:
    xor ecx, ecx
.lfloop:
    cmp ecx, [rbx+JM_NLF]
    jae .hfglobal
    mov rax, [rbx+JM_TOCPTR]
    lea edx, [rcx+1]
    shl rdx, 4
    cmp qword [rax+rdx+8], 0
    jne .unsupported_group
    inc ecx
    jmp .lfloop
.hfglobal:
    mov rax, [rbx+JM_TOCPTR]
    mov edx, [rbx+JM_NLF]
    inc edx
    shl rdx, 4
    cmp qword [rax+rdx+8], 0
    jne .unsupported_group
    ; groupes
    xor r12d, r12d          ; gy
.gyloop:
    cmp r12d, [rbx+JM_NGY]
    jae .undo
    xor r13d, r13d          ; gx
.gxloop:
    cmp r13d, [rbx+JM_NGX]
    jae .gynext
    mov rax, [rbx+JM_BUMP]
    push rax                ; mark groupe
    ; construire INIT rects
    mov dword [rbx+JM_INITCNT], 0
    mov ecx, [rbx+JM_GLOBALLAST]
.rectloop:
    cmp ecx, [rbx+JM_CODEDCNT]
    jae .rectdone
    lea rdx, [rbx+JM_CODED]
    mov eax, ecx
    shl rax, 6
    add rdx, rax            ; canal code
    mov eax, [rdx+16]
    cmp eax, [rdx+20]
    cmovg eax, [rdx+20]     ; min shift
    cmp eax, 3
    jge .rectnext
    push rcx
    push rdx
    ; hs = max(hshift,0), vs = max(vshift,0)
    mov r8d, [rdx+16]
    test r8d, r8d
    jns .hsok
    xor r8d, r8d
.hsok:
    mov r9d, [rdx+20]
    test r9d, r9d
    jns .vsok
    xor r9d, r9d
.vsok:
    mov eax, r13d
    imul eax, [rbx+JM_GROUPDIM]
    mov ecx, r8d
    shr eax, cl
    mov r10d, eax           ; x0
    lea eax, [r13+1]
    imul eax, [rbx+JM_GROUPDIM]
    mov ecx, r8d
    shr eax, cl
    cmp eax, [rdx+8]
    cmova eax, [rdx+8]
    mov r11d, eax           ; x1
    mov eax, r12d
    imul eax, [rbx+JM_GROUPDIM]
    mov ecx, r9d
    shr eax, cl
    push rax                ; y0
    lea eax, [r12+1]
    imul eax, [rbx+JM_GROUPDIM]
    mov ecx, r9d
    shr eax, cl
    cmp eax, [rdx+12]
    cmova eax, [rdx+12]     ; y1
    pop rcx                 ; y0 dans rcx
    cmp r11d, r10d
    jbe .rectskip
    cmp eax, ecx
    jbe .rectskip
    ; descripteur INIT
    lea rdi, [rbx+JM_INIT]
    mov esi, [rbx+JM_INITCNT]
    shl rsi, 6
    add rdi, rsi
    push rax
    push rcx
    push rdi
    xor eax, eax
    push rcx
    mov ecx, 8
    rep stosq
    pop rcx
    pop rdi
    pop rcx
    pop rax
    mov esi, r11d
    sub esi, r10d
    mov [rdi+8], esi
    mov esi, eax
    sub esi, ecx
    mov [rdi+12], esi
    mov esi, [rdx+16]
    mov [rdi+16], esi
    mov esi, [rdx+20]
    mov [rdi+20], esi
    pop rdx
    pop rcx
    mov [rdi+28], ecx       ; orig
    mov [rdi+32], r10d
    ; y0 perdu (rcx restaure = index) : recalculer
    push rcx
    mov eax, r12d
    imul eax, [rbx+JM_GROUPDIM]
    mov ecx, r9d
    shr eax, cl
    mov [rdi+36], eax
    pop rcx
    inc dword [rbx+JM_INITCNT]
    jmp .rectnext
.rectskip:
    pop rdx
    pop rcx
.rectnext:
    inc ecx
    jmp .rectloop
.rectdone:
    cmp dword [rbx+JM_INITCNT], 0
    je .groupdone
    mov eax, r12d
    imul eax, [rbx+JM_NGX]
    add eax, r13d           ; gi
    mov ecx, [rbx+JM_NLF]
    lea ecx, [rcx+rax+2]
    push rax
    call JxlM_SetSection
    pop rax
    mov ecx, [rbx+JM_NLF]
    lea ecx, [rcx*2+rcx]
    lea ecx, [rcx+rax+18]   ; 1+3*nlf+17+gi
    mov [rbx+JM_DSSID], ecx
    mov dword [rbx+JM_DSMAX], 0
    call JxlM_DecodeStream
    test eax, eax
    jnz .failpop
    ; undo transforms du groupe
    lea rax, [rbx+JM_CUR]
    mov [rbx+JM_UNDOBASE], rax
    mov eax, [rbx+JM_CURCNT]
    mov [rbx+JM_UNDOCNT], eax
    lea rax, [rbx+JM_TRANSS]
    mov [rbx+JM_UNDOTRANS], rax
    mov eax, [rbx+JM_TRANSSCNT]
    mov [rbx+JM_UNDOTRCNT], eax
    lea rax, [rbx+JM_WPCUR]
    mov [rbx+JM_WPUNDO], rax
    call JxlM_UndoTransforms
    test eax, eax
    jnz .failpop
    mov eax, [rbx+JM_UNDOCNT]
    cmp eax, [rbx+JM_INITCNT]
    jne .invalidpop
    mov [rbx+JM_CURCNT], eax
    ; copier rects dans CODED
    xor ecx, ecx
.copyloop:
    cmp ecx, [rbx+JM_INITCNT]
    jae .groupdone
    lea rdx, [rbx+JM_INIT]
    mov eax, ecx
    shl rax, 6
    add rdx, rax            ; rect desc
    lea rsi, [rbx+JM_CUR]
    add rsi, rax            ; canal groupe
    mov eax, [rsi+8]
    cmp eax, [rdx+8]
    jne .invalidpop
    mov eax, [rsi+12]
    cmp eax, [rdx+12]
    jne .invalidpop
    lea rdi, [rbx+JM_CODED]
    mov eax, [rdx+28]
    shl rax, 6
    add rdi, rax            ; canal code dest
    push rcx
    push rdx
    push rsi
    push rdi
    xor r8d, r8d            ; y
.copyy:
    cmp r8d, [rdx+12]
    jae .copydone
    mov rax, [rsi]
    mov ecx, r8d
    imul ecx, [rdx+8]
    lea rsi, [rax+rcx*4]
    mov rax, [rdi]
    mov ecx, [rdx+36]
    add ecx, r8d
    imul ecx, [rdi+8]
    add ecx, [rdx+32]
    lea rdi, [rax+rcx*4]
    mov ecx, [rdx+8]
    rep movsd
    mov rdx, [rsp+16]
    mov rsi, [rsp+8]
    mov rdi, [rsp]
    inc r8d
    jmp .copyy
.copydone:
    pop rdi
    pop rsi
    pop rdx
    pop rcx
    inc ecx
    jmp .copyloop
.groupdone:
    pop rax
    mov [rbx+JM_BUMP], rax
    inc r13d
    jmp .gxloop
.gynext:
    inc r12d
    jmp .gyloop
.undo:
    lea rax, [rbx+JM_CODED]
    mov [rbx+JM_UNDOBASE], rax
    mov eax, [rbx+JM_CODEDCNT]
    mov [rbx+JM_UNDOCNT], eax
    lea rax, [rbx+JM_TRANSG]
    mov [rbx+JM_UNDOTRANS], rax
    mov eax, [rbx+JM_TRANSGCNT]
    mov [rbx+JM_UNDOTRCNT], eax
    lea rax, [rbx+JM_WPG]
    mov [rbx+JM_WPUNDO], rax
    call JxlM_UndoTransforms
    test eax, eax
    jnz .fail
    mov eax, [rbx+JM_UNDOCNT]
    mov [rbx+JM_CODEDCNT], eax
    mov eax, [rbx+JM_NCOLOR]
    add eax, [rbx+JM_EXTRA]
    cmp [rbx+JM_CODEDCNT], eax
    jb .invalid
    ; formes finales
    xor ecx, ecx
.shapec:
    cmp ecx, eax
    jae .convert
    lea rdx, [rbx+JM_CODED]
    mov esi, ecx
    shl rsi, 6
    mov esi, [rdx+rsi+8]
    cmp esi, [rbx+JM_W]
    jne .invalid
    lea rdx, [rbx+JM_CODED]
    mov esi, ecx
    shl rsi, 6
    mov esi, [rdx+rsi+12]
    cmp esi, [rbx+JM_H]
    jne .invalid
    inc ecx
    jmp .shapec
.convert:
    cmp dword [rbx+JM_ALPHAIDX], 0
    jl .noalphaflag
    or dword [rbx+JM_FLAGS], 128
.noalphaflag:
    mov rdi, [rbx+JM_OUT]
    mov eax, [rbx+JM_W]
    imul eax, [rbx+JM_H]
    mov r12d, eax           ; pixels
    xor r13d, r13d
.pixloop:
    cmp r13d, r12d
    jae .done
    lea rdx, [rbx+JM_CODED]
    cmp dword [rbx+JM_NCOLOR], 1
    je .gray
    mov rax, [rdx]
    mov r8d, [rax+r13*4]    ; R
    mov rax, [rdx+64]
    mov r9d, [rax+r13*4]    ; G
    mov rax, [rdx+128]
    mov r10d, [rax+r13*4]   ; B
    jmp .alpha
.gray:
    mov rax, [rdx]
    mov r8d, [rax+r13*4]
    mov r9d, r8d
    mov r10d, r8d
.alpha:
    mov r11d, 255
    cmp dword [rbx+JM_ALPHAIDX], 0
    jl .clamp
    mov eax, [rbx+JM_NCOLOR]
    add eax, [rbx+JM_ALPHAIDX]
    shl rax, 6
    mov rax, [rdx+rax]
    mov r11d, [rax+r13*4]
.clamp:
    ; B,G,R,A clampes 0..255
    mov eax, r10d
    call JxlM_Clamp8
    mov [rdi], al
    mov eax, r9d
    call JxlM_Clamp8
    mov [rdi+1], al
    mov eax, r8d
    call JxlM_Clamp8
    mov [rdi+2], al
    mov eax, r11d
    call JxlM_Clamp8
    mov [rdi+3], al
    add rdi, 4
    inc r13d
    jmp .pixloop
.done:
    xor eax, eax
    jmp .out
.workneed:
    mov ecx, JXLM_D_WORK
    mov edx, 3
    call JxlM_Fail
    jmp .out
.outcap:
    mov ecx, JXLM_D_OUTCAP
    mov edx, 2
    call JxlM_Fail
    jmp .out
.unsupported:
    mov ecx, JXLM_D_HEADER
    mov edx, 4
    call JxlM_Fail
    jmp .out
.unsupported_group:
    mov ecx, JXLM_D_GROUP
    mov edx, 4
    call JxlM_Fail
    jmp .out
.invalidpop:
    pop rax
.invalid:
    mov ecx, JXLM_D_GROUP
    xor edx, edx
    call JxlM_Fail
    jmp .out
.failpop:
    pop rax
.fail:
    mov eax, 1
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    ret

JxlM_Clamp8:
    test eax, eax
    jns .hi
    xor eax, eax
    ret
.hi:
    cmp eax, 255
    jbe .ok
    mov eax, 255
.ok:
    ret

; ---- API publique ----------------------------------------------------------
JxlModularDecode:
    push rbx
    push rbp
    push rdi
    push rsi
    push r12
    push r13
    push r14
    push r15
    test r9, r9
    jz .badinfo
    mov r12, rcx            ; buf
    mov r13, rdx            ; len
    mov r14, r8             ; out
    mov r15, r9             ; info
    ; zero champs sortie, preserver +16..+39
    xor eax, eax
    mov [r15], rax
    mov [r15+8], rax
    mov [r15+40], rax
    mov [r15+48], rax
    mov [r15+56], rax
    mov [r15+64], rax
    mov [r15+72], rax
    mov [r15+80], rax
    mov [r15+88], rax
    mov [r15+96], rax
    mov [r15+104], rax
    mov [r15+112], rax
    mov [r15+120], rax
    test r12, r12
    jz .badbuf
    cmp r13, 2
    jb .badbuf
    cmp r13, 268435456
    ja .badbuf
    mov rax, [r15+24]       ; workPtr
    test rax, rax
    jz .needwork
    mov rcx, [r15+32]       ; workSize
    ; aligner workPtr a 16
    lea rdx, [rax+15]
    and rdx, -16
    sub rdx, rax
    add rax, rdx
    sub rcx, rdx
    cmp rcx, JM_CTXSIZE+4096
    jb .needwork
    mov rbx, rax
    push rcx
    mov rdi, rax
    xor eax, eax
    mov ecx, JM_CTXSIZE
    rep stosb
    pop rcx
    mov [rbx+JM_BUF], r12
    mov [rbx+JM_LEN], r13
    mov [rbx+JM_OUT], r14
    mov [rbx+JM_INFO], r15
    mov [rbx+JM_WORK], rbx
    mov [rbx+JM_WORKSIZE], rcx
    mov qword [rbx+JM_BUMP], JM_CTXSIZE
    call JxlM_Decode
    ; remplir info depuis ctx
    mov ecx, [rbx+JM_W]
    mov [r15], ecx
    mov [r15+8], ecx
    mov ecx, [rbx+JM_H]
    mov [r15+4], ecx
    mov [r15+12], ecx
    mov ecx, [rbx+JM_DETAIL]
    mov [r15+48], ecx
    mov ecx, [rbx+JM_NCOLOR]
    add ecx, [rbx+JM_EXTRA]
    mov [r15+52], ecx
    mov ecx, [rbx+JM_BPS]
    mov [r15+56], ecx
    mov ecx, [rbx+JM_EXTRA]
    mov [r15+60], ecx
    mov ecx, [rbx+JM_NGX]
    mov [r15+64], ecx
    mov ecx, [rbx+JM_NGY]
    mov [r15+68], ecx
    mov ecx, [rbx+JM_FLAGS]
    mov [r15+72], ecx
    mov ecx, [rbx+JM_LEAVES]
    mov [r15+76], ecx
    mov ecx, [rbx+JM_CODEDCNT]
    mov [r15+80], ecx
    mov ecx, [rbx+JM_TRANSGCNT]
    mov [r15+84], ecx
    mov ecx, [rbx+JM_GROUPDIM]
    mov [r15+88], ecx
    mov ecx, [rbx+JM_SPACE]
    mov [r15+92], ecx
    xor ecx, ecx
    cmp dword [rbx+JM_ALPHAIDX], 0
    jl .alphainfo
    mov ecx, 1
.alphainfo:
    mov [r15+96], ecx
    test eax, eax
    jz .success
    mov eax, [rbx+JM_RET]
    jmp .out
.success:
    mov eax, 1
    jmp .out
.needwork:
    mov qword [r15+40], 1048576
    mov dword [r15+48], JXLM_D_WORK
    mov eax, 3
    jmp .out
.badbuf:
    mov dword [r15+48], JXLM_D_HEADER
    xor eax, eax
    jmp .out
.badinfo:
    xor eax, eax
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rsi
    pop rdi
    pop rbp
    pop rbx
    ret
