; ============================================================================
; jxl_vardct.inc - JPEG XL VarDCT (chantier C) : reconstruction XYB -> BGRA
; 100% assembleur maison, Haswell x86-64 (SSE2 + FMA scalaire), aucune
; librairie, aucun appel Windows, aucun code tiers copie. Formules d'apres
; la specification JPEG XL (ISO/IEC 18181) et la documentation publique du
; format ; ffmpeg/libjxl ne sert que d'oracle de test (tests/jxl/).
;
; PERIMETRE EXACT (lire RAPPORT-JXL-VARDCT.md avant integration) :
; ce fichier ne parse PAS le codestream. L'entropie (ANS/Huffman), les
; en-tetes, le Modular (DC, metadonnees AC, alpha) et la generation des
; matrices de quantification par defaut sont les chantiers paralleles.
; Ici : a partir des coefficients quantifies + metadonnees deja decodees,
; on fait dequantification, chroma-from-luma (CfL), insertion DC/LLF,
; IDCT adaptatives, Gaborish, EPF, XYB -> lineaire -> sRGB, alpha.
; Toutes les primitives locales sont prefixees JxlV pour eviter toute
; collision avec les chantiers entropie/modular en parallele.
;
; API PRINCIPALE
;   JxlVarDctDecode(rcx = ptr JxlVarDctParams) -> eax
;     1 ok (BGRA ecrit), 0 parametres/coefficients invalides,
;     2 outStride trop petit, 3 work trop petit (workNeeded pose),
;     4 type de transformee non supporte (AFV0-3, DCT64/128/256).
;     Refus propre : aucun ecriture hors bornes, detail pose dans params.
;   JxlVWorkNeeded(rcx = largeur, rdx = hauteur) -> rax octets (0 invalide)
;   JxlVBlockDims(rcx = type 0..26, rdx = ptr 10 u32) -> eax 1/4/0
;     sortie : W,H, cellulesX, cellulesY, subW, subH, subCntX, subCntY,
;              coeffParCanal, genre (0 DCT plein, 1 sous-blocs 8x8,
;              2 identite, 4 non supporte)
;   JxlVDequantBlock(rcx = ptr {i32* q, f32* w ou 0, f32* out,
;              u32 count, f32 scale}) -> eax 1/0
;   JxlVXybToBgraPixel(rcx = ptr {f32 x,y,b,alpha, u32 outBGRA,
;              f32 intensityScale}) -> eax 1/0
;
; JxlVarDctParams (160 octets, tous les champs lus, workNeeded/detail
; ecrits) :
;   +0   u32 magic 'JXVD' (0x4456584A)     +4   u32 version = 1
;   +8   u32 width (1..16384)              +12  u32 height (1..16384)
;   +16  ptr out BGRA                      +24  u32 outStride (octets)
;   +28  u32 flags : bit0 Gaborish, bit1 EPF, bit2 alpha u8 (sinon f32),
;                    bits8-9 iterations EPF (0..3, defaut spec 2)
;   +32  ptr work                          +40  u64 workSize
;   +48  ptr blocks (descripteurs 48 o)    +56  u32 blockCount
;   +64  ptr coeffs i32                    +72  u64 coeffCount (elements)
;   +80  ptr dc f32[3][bw*bh] (bw=ceil(w/8), bh=ceil(h/8), ordre X,Y,B)
;   +88  ptr cfl i8[2] par tuile 64x64 ou 0 (x,b ; facteur = base+v/84,
;                    base X = 0, base B = 1, comme la spec)
;   +96  ptr alpha (f32[w*h] dans [0,1] ou u8[w*h]) ou 0 -> opaque
;   +104 ptr sigma f32[bw*bh] (EPF, par bloc 8x8) ou 0
;   +112 ptr gabWeights f32[6] (w1,w2 par canal X,Y,B) ou 0 = defauts
;   +120 ptr epfParams f32[8] ou 0 = defauts spec :
;          [0..2] echelles canal (40, 5, 3.5), [3] zeroflush passes 0/1
;          (0.45), [4] zeroflush passe 2 (0.6), [5] echelle sigma passe 0
;          (0.9), [6] echelle sigma passe 2 (6.5), [7] multiplicateur
;          SAD de bord (2/3)
;   +128 f32 dcCflX (facteur DC X depuis Y, deja divise, 0 si aucun)
;   +132 f32 dcCflB (idem B ; 1.0 si correlation DC spec par defaut)
;   +136 f32 intensityScale (0 -> 1 ; lineaire multiplie par ce facteur,
;          = 255/intensity_target pour du SDR ordinaire)
;   +140 u32 workNeeded (sortie)           +144 u32 detail (sortie)
;   +148 .. +159 reserve (doit etre ignore par l'appelant)
;
; Descripteur de varbloc (48 octets) :
;   +0 u8 type (0..26, enumeration AcStrategyType de la spec)
;   +1 u8 sharpness EPF (informatif ici : sigma est fourni par l'appelant)
;   +2 u16 bx, +4 u16 by : origine en blocs 8x8, alignee sur l'empreinte
;   +8 u32 coeffOff : offset (elements i32) dans coeffs ; disposition
;        canal-major : X (coeffParCanal), puis Y, puis B, row-major
;        frequence (v,u) dans chaque sous-bloc, sous-blocs row-major
;   +16 ptr weights f32[3*coeffParCanal] ou 0 (=1) : pas de
;        dequantification par coefficient et par canal (matrice inverse
;        deja evaluee par le chantier en-tetes/quantification)
;   +24 f32 scaleX, +28 scaleY, +32 scaleB : echelle de dequantification
;        du bloc par canal (combine global_scale, quant du bloc et
;        xqm/bqm_scale cote appelant) ; dequant = q * weight * scale
;
; CONVENTIONS DE COEFFICIENTS (interface entre chantiers, a verifier
; contre le codestream lors de l'integration, cf. rapport) :
; - DCT plein W x H (W,H dans {8,16,32} et rectangles) : convention
;   "DC = moyenne" : pixel(y,x) = somme_{v,u} C[v][u] cos(pi v(2y+1)/2H)
;   cos(pi u(2x+1)/2W), avec cos_0 = 1. Les coefficients LLF (coin
;   superieur gauche (H/8) x (W/8)) du tableau sont IGNORES et remplaces
;   par la DCT directe (meme convention) de la grille DC pseudo-DC
;   fournie dans dc[] (apres CfL DC). Le CfL AC s'applique a tous les
;   coefficients hors LLF : X += fx*Y, B += fb*Y.
; - Sous-blocs dans une empreinte 8x8 (DCT2x2, DCT4x4, DCT4x8 = 8 large
;   x 4 haut empile 2x, DCT8x4 = 4 large x 8 haut cote a cote 2x) :
;   chaque sous-bloc porte son propre DC dans coeffs (dc[] ignore pour
;   ces blocs) ; CfL AC hors DC de sous-bloc. L'appelant doit donc
;   reconstruire les DC de sous-bloc depuis le LLF du codestream.
; - IDENTITY : les 64 coefficients dequantifies sont les pixels XYB
;   (CfL applique a tous), dc[] ignore.
; - AFV0-3 et DCT64/128/256 : retour 4, detail = 100+type. Jamais de
;   rendu approximatif silencieux.
;
; BORNES : w,h <= 16384, w*h <= 64 Mpx, blocs couvrant exactement la
; grille bw x bh sans recouvrement, |q| <= 2^21, poids/echelles finis
; bornes, sigma fini >= 0, alpha borne par clamp. Tout depassement =
; retour 0/2/3/4 sans ecriture hors des tampons declares.
; ============================================================================

%define JVP_MAGIC      0
%define JVP_VERSION    4
%define JVP_W          8
%define JVP_H          12
%define JVP_OUT        16
%define JVP_OUTSTRIDE  24
%define JVP_FLAGS      28
%define JVP_WORK       32
%define JVP_WORKSIZE   40
%define JVP_BLOCKS     48
%define JVP_BLOCKCNT   56
%define JVP_COEFFS     64
%define JVP_COEFFCNT   72
%define JVP_DC         80
%define JVP_CFL        88
%define JVP_ALPHA      96
%define JVP_SIGMA      104
%define JVP_GABW       112
%define JVP_EPFP       120
%define JVP_DCCFLX     128
%define JVP_DCCFLB     132
%define JVP_INTENSITY  136
%define JVP_WORKNEED   140
%define JVP_DETAIL     144

; --- cadre JxlVarDctDecode (rbp) ---
%define JV_PARAMS   -8
%define JV_W        -16
%define JV_H        -24
%define JV_BW       -32
%define JV_BH       -40
%define JV_PW       -48
%define JV_PH       -56
%define JV_PLANEB   -64
%define JV_WORK     -72
%define JV_PLANES   -80
%define JV_TMP      -88
%define JV_BITMAP   -96
%define JV_SCRATCH  -104
%define JV_BIDX     -112
%define JV_BPTR     -120
%define JV_TYPE     -128
%define JV_BWID     -136
%define JV_BHEI     -144
%define JV_FOOTX    -152
%define JV_FOOTY    -160
%define JV_CPC      -168
%define JV_BX       -176
%define JV_BY       -184
%define JV_CFLX     -192
%define JV_CFLB     -200
%define JV_CHAN     -208
%define JV_SUBW     -216
%define JV_SUBH     -224
%define JV_SUBCX    -232
%define JV_SUBCY    -240
%define JV_KIND     -248
%define JV_I        -256
%define JV_J        -264
%define JV_K        -272
%define JV_L        -280
%define JV_X        -288
%define JV_Y        -296
%define JV_TMPQ     -304
%define JV_TMPQ2    -312
%define JV_EPFPASS  -320
%define JV_GABCHAN  -328
%define JV_W0       -336
%define JV_W1       -344
%define JV_W2       -352
; slots IDCT (partages avec JxlVIDCT, meme rbp)
%define JV_ID_COEFF -400
%define JV_ID_PLANE -408
%define JV_ID_X     -416
%define JV_ID_Y     -424
%define JV_ID_W     -432
%define JV_ID_H     -440
%define JV_ID_TMP   -448

section .text

; JxlVFiniteF : xmm0 -> eax 1 si fini (exposant != 0xFF), preserve xmm0.
JxlVFiniteF:
    movd eax,xmm0
    shr eax,23
    and eax,255
    cmp eax,255
    sete al
    movzx eax,al
    xor eax,1
    ret

; JxlVCosPtr : eax = N (2,4,8,16,32) -> rax ptr table cos ou 0.
JxlVCosPtr:
    cmp eax,2
    je .c2
    cmp eax,4
    je .c4
    cmp eax,8
    je .c8
    cmp eax,16
    je .c16
    cmp eax,32
    je .c32
    xor eax,eax
    ret
.c2: lea rax,[JxlVCos2]
    ret
.c4: lea rax,[JxlVCos4]
    ret
.c8: lea rax,[JxlVCos8]
    ret
.c16: lea rax,[JxlVCos16]
    ret
.c32: lea rax,[JxlVCos32]
    ret

; JxlVBlockDims : rcx=type, rdx=out 10 u32 -> eax 1 supporte, 4 non
; supporte (dims quand meme remplies), 0 type invalide / ptr nul.
JxlVBlockDims:
    test rdx,rdx
    jz .bad
    cmp rcx,26
    ja .bad
    lea rax,[JxlVTypeTable]
    imul rcx,rcx,40
    add rax,rcx
    mov ecx,10
.copy:
    mov r8d,[rax]
    mov [rdx],r8d
    add rax,4
    add rdx,4
    dec ecx
    jnz .copy
    cmp dword [rdx-4],4
    je .unsup
    mov eax,1
    ret
.unsup:
    mov eax,4
    ret
.bad:
    xor eax,eax
    ret

; JxlVWorkNeeded : rcx=w, rdx=h -> rax octets ou 0 si invalide.
; Layout work : 6 plans f32 (pw*ph) + bitmap bw*bh + scratch coeff
; 3*1024 f32 + tmp IDCT 1024 f32 + marge alignement.
JxlVWorkNeeded:
    test rcx,rcx
    jz .bad
    test rdx,rdx
    jz .bad
    cmp rcx,16384
    ja .bad
    cmp rdx,16384
    ja .bad
    mov rax,rcx
    imul rax,rdx
    cmp rax,67108864
    ja .bad
    lea rax,[rcx+7]
    shr rax,3
    lea r8,[rdx+7]
    shr r8,3
    mov r9,rax
    imul r9,r8                  ; bw*bh
    shl rax,3                   ; pw
    shl r8,3                    ; ph
    imul rax,r8                 ; pw*ph
    lea rax,[rax*4]             ; plan octets
    lea rax,[rax+rax*2]         ; 3 plans
    add rax,rax                ; 6 plans
    add rax,r9
    add rax,12288+4096+256
    ret
.bad:
    xor eax,eax
    ret

; JxlVDequantBlock : rcx = {i32* q @0, f32* w @8 (ou 0), f32* out @16,
; u32 count @24, f32 scale @28} -> eax 1/0. Bornes : count <= 2^20,
; |q| <= 2^21, poids/scale finis, |poids| <= 1e6, 0 < scale <= 1e6.
JxlVDequantBlock:
    push rbx
    push r12
    push r13
    push r14
    test rcx,rcx
    jz .bad
    mov rbx,rcx
    cmp qword [rbx],0
    je .bad
    cmp qword [rbx+16],0
    je .bad
    mov r12d,[rbx+24]
    test r12d,r12d
    jz .bad
    cmp r12d,1048576
    ja .bad
    movss xmm2,[rbx+28]
    movss xmm0,xmm2
    call JxlVFiniteF
    test eax,eax
    jz .bad
    xorps xmm1,xmm1
    comiss xmm2,xmm1
    jbe .bad
    movss xmm1,[JxlVF1e6]
    comiss xmm2,xmm1
    ja .bad
    xor r13d,r13d
.loop:
    cmp r13,r12
    jae .ok
    mov rax,[rbx]
    mov eax,[rax+r13*4]
    cmp eax,2097152
    jg .bad
    cmp eax,-2097152
    jl .bad
    cvtsi2ss xmm0,eax
    cmp qword [rbx+8],0
    je .now
    mov rax,[rbx+8]
    movss xmm1,[rax+r13*4]
    movss xmm3,xmm1
    andps xmm3,[JxlVAbsMask]
    movss xmm4,[JxlVF1e6]
    comiss xmm3,xmm4
    ja .bad
    movss xmm3,xmm1
    movss xmm0,xmm1
    push r13
    call JxlVFiniteF
    pop r13
    test eax,eax
    jz .bad
    mov rax,[rbx]
    mov eax,[rax+r13*4]
    cvtsi2ss xmm0,eax
    mulss xmm0,xmm3
.now:
    mulss xmm0,xmm2
    mov rax,[rbx+16]
    movss [rax+r13*4],xmm0
    inc r13
    jmp .loop
.ok:
    mov eax,1
    jmp .out
.bad:
    xor eax,eax
.out:
    pop r14
    pop r13
    pop r12
    pop rbx
    ret

; JxlVSrgbByte : xmm0 = lineaire f32 -> eax octet sRGB (clamp [0,1],
; OETF sRGB exacte, pow via x87). Preserve rbx,r12-r15,rbp.
JxlVSrgbByte:
    push rbp
    mov rbp,rsp
    sub rsp,32
    xorps xmm1,xmm1
    comiss xmm0,xmm1
    jbe .zero
    movss xmm1,[JxlVF1]
    comiss xmm0,xmm1
    jae .full
    movss xmm1,[JxlVSrgbLin]
    comiss xmm0,xmm1
    ja .pow
    mulss xmm0,[JxlVF12_92]
    jmp .scale
.pow:
    movss [rbp-4],xmm0
    fld dword [JxlVInv24]       ; 1/2.4
    fld dword [rbp-4]           ; c
    fyl2x                       ; t = (1/2.4)*log2(c)
    fld st0
    frndint                     ; entier
    fsub st1,st0                ; st1 = fraction
    fxch st1
    f2xm1
    fld1
    faddp st1,st0               ; 2^fraction
    fscale                      ; * 2^entier
    fstp st1
    fstp dword [rbp-4]
    movss xmm0,[rbp-4]
    mulss xmm0,[JxlVF1_055]
    subss xmm0,[JxlVF0_055]
.scale:
    mulss xmm0,[JxlVF255]
    addss xmm0,[JxlVF0_5]
    cvttss2si eax,xmm0
    cmp eax,0
    jge .hi
    xor eax,eax
.hi:
    cmp eax,255
    jle .done
    mov eax,255
.done:
    leave
    ret
.zero:
    xor eax,eax
    leave
    ret
.full:
    mov eax,255
    leave
    ret

; JxlVXybToBgra : xmm0=X, xmm1=Y, xmm2=B, xmm3=alpha [0,1],
; xmm4=intensityScale -> eax BGRA. Preserve rbx,r12-r15,rbp.
; l = Y+X+bias_cbrt, m = Y-X+bias_cbrt, s = B+Y-X+bias_cbrt ;
; absorbance = cube - bias ; lineaire = M_inv * absorbance.
JxlVXybToBgra:
    push rbx
    push r12
    sub rsp,40
    movss xmm5,[JxlVBiasCbrt]
    movss xmm6,xmm1
    addss xmm6,xmm0
    addss xmm6,xmm5             ; l
    movss xmm7,xmm1
    subss xmm7,xmm0
    addss xmm7,xmm5             ; m
    movss xmm8,xmm2
    addss xmm8,xmm1
    subss xmm8,xmm0
    addss xmm8,xmm5             ; s
    movss xmm9,xmm6
    mulss xmm9,xmm6
    mulss xmm9,xmm6
    subss xmm9,[JxlVBias]       ; L
    movss xmm10,xmm7
    mulss xmm10,xmm7
    mulss xmm10,xmm7
    subss xmm10,[JxlVBias]      ; M
    movss xmm11,xmm8
    mulss xmm11,xmm8
    mulss xmm11,xmm8
    subss xmm11,[JxlVBias]      ; S
    ; R = 11.0315669 L - 9.8669439 M - 0.1646230 S
    movss xmm0,[JxlVM00]
    mulss xmm0,xmm9
    movss xmm1,[JxlVM01]
    vfmadd231ss xmm0,xmm1,xmm10
    movss xmm1,[JxlVM02]
    vfmadd231ss xmm0,xmm1,xmm11
    mulss xmm0,xmm4
    movss [rsp],xmm0
    ; G = -3.2541474 L + 4.4187704 M - 0.1646230 S
    movss xmm0,[JxlVM10]
    mulss xmm0,xmm9
    movss xmm1,[JxlVM11]
    vfmadd231ss xmm0,xmm1,xmm10
    movss xmm1,[JxlVM12]
    vfmadd231ss xmm0,xmm1,xmm11
    mulss xmm0,xmm4
    movss [rsp+4],xmm0
    ; B = -3.6588513 L + 2.7129230 M + 1.9459282 S
    movss xmm0,[JxlVM20]
    mulss xmm0,xmm9
    movss xmm1,[JxlVM21]
    vfmadd231ss xmm0,xmm1,xmm10
    movss xmm1,[JxlVM22]
    vfmadd231ss xmm0,xmm1,xmm11
    mulss xmm0,xmm4
    movss [rsp+8],xmm0
    movss [rsp+12],xmm3
    movss xmm0,[rsp]
    call JxlVSrgbByte
    mov ebx,eax                 ; R
    movss xmm0,[rsp+4]
    call JxlVSrgbByte
    mov r12d,eax                ; G
    movss xmm0,[rsp+8]
    call JxlVSrgbByte           ; B dans eax
    movss xmm0,[rsp+12]
    xorps xmm1,xmm1
    maxss xmm0,xmm1
    movss xmm1,[JxlVF1]
    minss xmm0,xmm1
    mulss xmm0,[JxlVF255]
    addss xmm0,[JxlVF0_5]
    cvttss2si edx,xmm0          ; A
    shl edx,24
    shl ebx,16
    shl r12d,8
    or eax,edx
    or eax,ebx
    or eax,r12d
    add rsp,40
    pop r12
    pop rbx
    ret

; JxlVXybToBgraPixel : rcx = {f32 x,y,b,alpha, u32 out, f32 intensity}
JxlVXybToBgraPixel:
    test rcx,rcx
    jz .bad
    push rbx
    mov rbx,rcx
    movss xmm0,[rbx]
    call JxlVFiniteF
    test eax,eax
    jz .badp
    movss xmm0,[rbx+4]
    call JxlVFiniteF
    test eax,eax
    jz .badp
    movss xmm0,[rbx+8]
    call JxlVFiniteF
    test eax,eax
    jz .badp
    movss xmm0,[rbx+12]
    call JxlVFiniteF
    test eax,eax
    jz .badp
    movss xmm4,[rbx+20]
    movss xmm0,xmm4
    call JxlVFiniteF
    test eax,eax
    jz .badp
    xorps xmm1,xmm1
    comiss xmm4,xmm1
    ja .scaleok
    movss xmm4,[JxlVF1]
.scaleok:
    movss xmm0,[rbx]
    movss xmm1,[rbx+4]
    movss xmm2,[rbx+8]
    movss xmm3,[rbx+12]
    call JxlVXybToBgra
    mov [rbx+16],eax
    mov eax,1
    pop rbx
    ret
.badp:
    pop rbx
.bad:
    xor eax,eax
    ret

; JxlVIDCT : cadre appelant (rbp) slots JV_ID_* + JV_PW (stride plan),
; JV_SCRATCH+12288 = tmp. Ecrit subH lignes x subW dans le plan.
; Preserve rbx,r12-r15,rbp.
JxlVIDCT:
    push rbx
    push r12
    push r13
    push r14
    push r15
    mov eax,[rbp+JV_ID_W]
    call JxlVCosPtr
    mov r12,rax                 ; cosW
    mov eax,[rbp+JV_ID_H]
    call JxlVCosPtr
    mov r13,rax                 ; cosH
    mov r14,[rbp+JV_ID_TMP]
    ; horizontal : tmp[v][x] = somme_u C[v][u] cosW[u][x]
    xor ebx,ebx                 ; v
.hrow:
    cmp rbx,[rbp+JV_ID_H]
    jae .vert
    xor r15d,r15d               ; x
.hcol:
    cmp r15,[rbp+JV_ID_W]
    jae .hnext
    xorps xmm0,xmm0
    xor ecx,ecx                 ; u
.hsum:
    cmp rcx,[rbp+JV_ID_W]
    jae .hstore
    mov rax,rbx
    imul rax,[rbp+JV_ID_W]
    add rax,rcx
    mov rdx,[rbp+JV_ID_COEFF]
    movss xmm1,[rdx+rax*4]
    mov rax,rcx
    imul rax,[rbp+JV_ID_W]
    add rax,r15
    movss xmm2,[r12+rax*4]
    vfmadd231ss xmm0,xmm1,xmm2
    inc rcx
    jmp .hsum
.hstore:
    mov rax,rbx
    imul rax,[rbp+JV_ID_W]
    add rax,r15
    movss [r14+rax*4],xmm0
    inc r15
    jmp .hcol
.hnext:
    inc rbx
    jmp .hrow
.vert:
    xor ebx,ebx                 ; y
.vrow:
    cmp rbx,[rbp+JV_ID_H]
    jae .done
    xor r15d,r15d               ; x
.vcol:
    cmp r15,[rbp+JV_ID_W]
    jae .vnext
    xorps xmm0,xmm0
    xor ecx,ecx                 ; v
.vsum:
    cmp rcx,[rbp+JV_ID_H]
    jae .vstore
    mov rax,rcx
    imul rax,[rbp+JV_ID_W]
    add rax,r15
    movss xmm1,[r14+rax*4]
    mov rax,rcx
    imul rax,[rbp+JV_ID_H]
    add rax,rbx
    movss xmm2,[r13+rax*4]
    vfmadd231ss xmm0,xmm1,xmm2
    inc rcx
    jmp .vsum
.vstore:
    mov rax,[rbp+JV_ID_Y]
    add rax,rbx
    imul rax,[rbp+JV_PW]
    add rax,[rbp+JV_ID_X]
    add rax,r15
    mov rdx,[rbp+JV_ID_PLANE]
    movss [rdx+rax*4],xmm0
    inc r15
    jmp .vcol
.vnext:
    inc rbx
    jmp .vrow
.done:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    ret

; ============================================================================
; JxlVarDctDecode(rcx=params) -> eax 1/0/2/3/4
; ============================================================================
JxlVarDctDecode:
    push rbp
    mov rbp,rsp
    push rbx
    push r12
    push r13
    push r14
    push r15
    sub rsp,512
    test rcx,rcx
    jz .invalid0
    mov [rbp+JV_PARAMS],rcx
    cmp dword [rcx+JVP_MAGIC],0x4456584A
    jne .invalid
    cmp dword [rcx+JVP_VERSION],1
    jne .invalid
    mov eax,[rcx+JVP_W]
    mov [rbp+JV_W],rax
    mov eax,[rcx+JVP_H]
    mov [rbp+JV_H],rax
    mov rcx,[rbp+JV_W]
    mov rdx,[rbp+JV_H]
    call JxlVWorkNeeded
    test rax,rax
    jz .invalid
    mov rcx,[rbp+JV_PARAMS]
    mov [rcx+JVP_WORKNEED],eax
    mov dword [rcx+JVP_DETAIL],0
    cmp qword [rcx+JVP_OUT],0
    je .invalid
    cmp qword [rcx+JVP_BLOCKS],0
    je .invalid
    cmp qword [rcx+JVP_COEFFS],0
    je .invalid
    cmp qword [rcx+JVP_DC],0
    je .invalid
    mov eax,[rcx+JVP_BLOCKCNT]
    test eax,eax
    jz .invalid
    cmp eax,1048576
    ja .invalid
    ; outStride >= w*4
    mov rax,[rbp+JV_W]
    shl rax,2
    mov edx,[rcx+JVP_OUTSTRIDE]
    cmp rdx,rax
    jb .outcap
    cmp edx,268435456
    ja .invalid
    ; work
    cmp qword [rcx+JVP_WORK],0
    je .workcap
    mov rax,[rcx+JVP_WORKSIZE]
    mov edx,[rcx+JVP_WORKNEED]
    cmp rax,rdx
    jb .workcap
    mov rax,[rcx+JVP_WORK]
    mov [rbp+JV_WORK],rax
    ; dimensions grille
    mov rax,[rbp+JV_W]
    add rax,7
    shr rax,3
    mov [rbp+JV_BW],rax
    mov rax,[rbp+JV_H]
    add rax,7
    shr rax,3
    mov [rbp+JV_BH],rax
    mov rax,[rbp+JV_BW]
    shl rax,3
    mov [rbp+JV_PW],rax
    mov rax,[rbp+JV_BH]
    shl rax,3
    mov [rbp+JV_PH],rax
    mov rax,[rbp+JV_PW]
    imul rax,[rbp+JV_PH]
    shl rax,2
    mov [rbp+JV_PLANEB],rax
    ; layout : planes(3) tmp(3) bitmap scratch(12288) idcttmp(4096)
    mov rax,[rbp+JV_WORK]
    mov [rbp+JV_PLANES],rax
    mov rcx,[rbp+JV_PLANEB]
    lea rax,[rax+rcx*2]
    add rax,rcx
    mov [rbp+JV_TMP],rax
    lea rax,[rax+rcx*2]
    add rax,rcx
    mov [rbp+JV_BITMAP],rax
    mov rcx,[rbp+JV_BW]
    imul rcx,[rbp+JV_BH]
    add rax,rcx
    add rax,63
    and rax,-64
    mov [rbp+JV_SCRATCH],rax
    lea rax,[rax+12288]
    mov [rbp+JV_ID_TMP],rax
    ; zero bitmap
    mov rdi,[rbp+JV_BITMAP]
    mov rcx,[rbp+JV_BW]
    imul rcx,[rbp+JV_BH]
    xor eax,eax
    rep stosb
    ; valider sigma si EPF
    mov rcx,[rbp+JV_PARAMS]
    test dword [rcx+JVP_FLAGS],2
    jz .sigmaok
    cmp qword [rcx+JVP_SIGMA],0
    je .invalid
    mov r12,[rcx+JVP_SIGMA]
    mov r13,[rbp+JV_BW]
    imul r13,[rbp+JV_BH]
    xor ebx,ebx
.sigloop:
    cmp rbx,r13
    jae .sigmaok
    movss xmm0,[r12+rbx*4]
    call JxlVFiniteF
    test eax,eax
    jz .invalid
    movss xmm0,[r12+rbx*4]
    xorps xmm1,xmm1
    comiss xmm0,xmm1
    jb .invalid
    movss xmm1,[JxlVF1e6]
    comiss xmm0,xmm1
    ja .invalid
    inc rbx
    jmp .sigloop
.sigmaok:
    ; valider dc fini borne
    mov rcx,[rbp+JV_PARAMS]
    mov r12,[rcx+JVP_DC]
    mov r13,[rbp+JV_BW]
    imul r13,[rbp+JV_BH]
    lea r13,[r13+r13*2]
    xor ebx,ebx
.dcloop:
    cmp rbx,r13
    jae .dcok
    movss xmm0,[r12+rbx*4]
    call JxlVFiniteF
    test eax,eax
    jz .invalid
    movss xmm0,[r12+rbx*4]
    andps xmm0,[JxlVAbsMask]
    movss xmm1,[JxlVF64]
    comiss xmm0,xmm1
    ja .invalid
    inc rbx
    jmp .dcloop
.dcok:
    ; facteurs DC CfL finis bornes
    mov rcx,[rbp+JV_PARAMS]
    movss xmm0,[rcx+JVP_DCCFLX]
    call JxlVFiniteF
    test eax,eax
    jz .invalid
    mov rcx,[rbp+JV_PARAMS]
    movss xmm0,[rcx+JVP_DCCFLB]
    call JxlVFiniteF
    test eax,eax
    jz .invalid
    mov rcx,[rbp+JV_PARAMS]
    movss xmm0,[rcx+JVP_INTENSITY]
    call JxlVFiniteF
    test eax,eax
    jz .invalid

    ; ---------------- boucle blocs ----------------
    mov qword [rbp+JV_BIDX],0
.blockloop:
    mov rcx,[rbp+JV_PARAMS]
    mov eax,[rcx+JVP_BLOCKCNT]
    cmp [rbp+JV_BIDX],rax
    jae .blocks_done
    mov rax,[rcx+JVP_BLOCKS]
    mov rcx,[rbp+JV_BIDX]
    imul rcx,rcx,48
    add rax,rcx
    mov [rbp+JV_BPTR],rax
    movzx eax,byte [rax]
    mov [rbp+JV_TYPE],rax
    cmp rax,26
    ja .invalid
    ; dims depuis table
    lea rsi,[JxlVTypeTable]
    imul rax,rax,40
    add rsi,rax
    mov eax,[rsi]
    mov [rbp+JV_BWID],rax
    mov eax,[rsi+4]
    mov [rbp+JV_BHEI],rax
    mov eax,[rsi+8]
    mov [rbp+JV_FOOTX],rax
    mov eax,[rsi+12]
    mov [rbp+JV_FOOTY],rax
    mov eax,[rsi+16]
    mov [rbp+JV_SUBW],rax
    mov eax,[rsi+20]
    mov [rbp+JV_SUBH],rax
    mov eax,[rsi+24]
    mov [rbp+JV_SUBCX],rax
    mov eax,[rsi+28]
    mov [rbp+JV_SUBCY],rax
    mov eax,[rsi+32]
    mov [rbp+JV_CPC],rax
    mov eax,[rsi+36]
    mov [rbp+JV_KIND],rax
    cmp rax,4
    je .unsupported
    mov rax,[rbp+JV_BPTR]
    movzx eax,word [rax+2]
    mov [rbp+JV_BX],rax
    mov rax,[rbp+JV_BPTR]
    movzx eax,word [rax+4]
    mov [rbp+JV_BY],rax
    ; alignement + bornes grille
    mov rax,[rbp+JV_BX]
    xor edx,edx
    div qword [rbp+JV_FOOTX]
    test rdx,rdx
    jnz .invalid
    mov rax,[rbp+JV_BY]
    xor edx,edx
    div qword [rbp+JV_FOOTY]
    test rdx,rdx
    jnz .invalid
    mov rax,[rbp+JV_BX]
    add rax,[rbp+JV_FOOTX]
    cmp rax,[rbp+JV_BW]
    ja .invalid
    mov rax,[rbp+JV_BY]
    add rax,[rbp+JV_FOOTY]
    cmp rax,[rbp+JV_BH]
    ja .invalid
    ; couverture bitmap
    mov qword [rbp+JV_J],0
.cov_y:
    mov rax,[rbp+JV_J]
    cmp rax,[rbp+JV_FOOTY]
    jae .cov_done
    mov qword [rbp+JV_I],0
.cov_x:
    mov rax,[rbp+JV_I]
    cmp rax,[rbp+JV_FOOTX]
    jae .cov_next
    mov rax,[rbp+JV_BY]
    add rax,[rbp+JV_J]
    imul rax,[rbp+JV_BW]
    add rax,[rbp+JV_BX]
    add rax,[rbp+JV_I]
    mov rcx,[rbp+JV_BITMAP]
    cmp byte [rcx+rax],0
    jne .invalid
    mov byte [rcx+rax],1
    inc qword [rbp+JV_I]
    jmp .cov_x
.cov_next:
    inc qword [rbp+JV_J]
    jmp .cov_y
.cov_done:
    ; bornes coeffs : coeffOff + 3*cpc <= coeffCount
    mov rax,[rbp+JV_BPTR]
    mov eax,[rax+8]
    mov rcx,[rbp+JV_CPC]
    lea rcx,[rcx+rcx*2]
    add rax,rcx
    mov rcx,[rbp+JV_PARAMS]
    cmp rax,[rcx+JVP_COEFFCNT]
    ja .invalid
    ; echelles finies 0< s <=1e6
    xor ebx,ebx
.scaleloop:
    cmp ebx,3
    jae .scaleok
    mov rax,[rbp+JV_BPTR]
    movss xmm0,[rax+24+rbx*4]
    call JxlVFiniteF
    test eax,eax
    jz .invalid
    mov rax,[rbp+JV_BPTR]
    movss xmm0,[rax+24+rbx*4]
    xorps xmm1,xmm1
    comiss xmm0,xmm1
    jbe .invalid
    movss xmm1,[JxlVF1e6]
    comiss xmm0,xmm1
    ja .invalid
    inc ebx
    jmp .scaleloop
.scaleok:
    ; facteurs CfL tuile 64x64
    movss xmm0,[JxlVF0]
    movss [rbp+JV_CFLX],xmm0
    movss xmm0,[JxlVF1]
    movss [rbp+JV_CFLB],xmm0
    mov rcx,[rbp+JV_PARAMS]
    cmp qword [rcx+JVP_CFL],0
    je .cflok
    mov rax,[rbp+JV_BW]
    add rax,7
    shr rax,3                   ; tuiles X
    mov rcx,[rbp+JV_BY]
    shr rcx,3
    imul rax,rcx
    mov rcx,[rbp+JV_BX]
    shr rcx,3
    add rax,rcx
    mov rcx,[rbp+JV_PARAMS]
    mov rcx,[rcx+JVP_CFL]
    movsx eax,byte [rcx+rax*2]
    cvtsi2ss xmm0,eax
    divss xmm0,[JxlVF84]
    movss [rbp+JV_CFLX],xmm0
    mov rax,[rbp+JV_BW]
    add rax,7
    shr rax,3
    mov rcx,[rbp+JV_BY]
    shr rcx,3
    imul rax,rcx
    mov rcx,[rbp+JV_BX]
    shr rcx,3
    add rax,rcx
    mov rcx,[rbp+JV_PARAMS]
    mov rcx,[rcx+JVP_CFL]
    movsx eax,byte [rcx+rax*2+1]
    cvtsi2ss xmm0,eax
    divss xmm0,[JxlVF84]
    addss xmm0,[JxlVF1]
    movss [rbp+JV_CFLB],xmm0
.cflok:
    ; dequantification 3 canaux -> scratch
    mov qword [rbp+JV_CHAN],0
.dq_chan:
    cmp qword [rbp+JV_CHAN],3
    jae .dq_done
    mov qword [rbp+JV_I],0
.dq_i:
    mov rax,[rbp+JV_I]
    cmp rax,[rbp+JV_CPC]
    jae .dq_next
    mov rax,[rbp+JV_BPTR]
    mov eax,[rax+8]
    mov rcx,[rbp+JV_CHAN]
    imul rcx,[rbp+JV_CPC]
    add rax,rcx
    add rax,[rbp+JV_I]
    mov rcx,[rbp+JV_PARAMS]
    mov rcx,[rcx+JVP_COEFFS]
    mov eax,[rcx+rax*4]
    cmp eax,2097152
    jg .invalid
    cmp eax,-2097152
    jl .invalid
    cvtsi2ss xmm0,eax
    mov rax,[rbp+JV_BPTR]
    cmp qword [rax+16],0
    je .dq_now
    mov rcx,[rax+16]
    mov rax,[rbp+JV_CHAN]
    imul rax,[rbp+JV_CPC]
    add rax,[rbp+JV_I]
    movss xmm1,[rcx+rax*4]
    movss xmm2,xmm1
    andps xmm2,[JxlVAbsMask]
    movss xmm3,[JxlVF1e6]
    comiss xmm2,xmm3
    ja .invalid
    push rax
    movss xmm2,xmm0
    movss xmm0,xmm1
    call JxlVFiniteF
    test eax,eax
    jz .invalid_pop
    movss xmm0,xmm2
    pop rax
    mulss xmm0,xmm1
.dq_now:
    mov rax,[rbp+JV_BPTR]
    mov rcx,[rbp+JV_CHAN]
    mulss xmm0,[rax+24+rcx*4]
    mov rax,[rbp+JV_CHAN]
    imul rax,rax,1024
    add rax,[rbp+JV_I]
    mov rcx,[rbp+JV_SCRATCH]
    movss [rcx+rax*4],xmm0
    inc qword [rbp+JV_I]
    jmp .dq_i
.dq_next:
    inc qword [rbp+JV_CHAN]
    jmp .dq_chan
.dq_done:
    ; CfL AC : X += fx*Y ; B += fb*Y hors positions DC/LLF
    mov qword [rbp+JV_I],0
.cfl_i:
    mov rax,[rbp+JV_I]
    cmp rax,[rbp+JV_CPC]
    jae .cfl_done
    cmp qword [rbp+JV_KIND],2
    je .cfl_apply               ; identite : partout
    cmp qword [rbp+JV_KIND],1
    je .cfl_sub
    ; plein : v = i / W, u = i % W ; LLF si v<footY et u<footX
    mov rax,[rbp+JV_I]
    xor edx,edx
    div qword [rbp+JV_BWID]
    cmp rax,[rbp+JV_FOOTY]
    jae .cfl_apply
    cmp rdx,[rbp+JV_FOOTX]
    jb .cfl_skip
    jmp .cfl_apply
.cfl_sub:
    mov rax,[rbp+JV_SUBW]
    imul rax,[rbp+JV_SUBH]
    mov rcx,rax
    mov rax,[rbp+JV_I]
    xor edx,edx
    div rcx
    test rdx,rdx
    jz .cfl_skip
.cfl_apply:
    mov rcx,[rbp+JV_SCRATCH]
    mov rax,[rbp+JV_I]
    movss xmm1,[rcx+1024*4+rax*4]   ; Y
    movss xmm0,[rcx+rax*4]
    movss xmm2,[rbp+JV_CFLX]
    vfmadd231ss xmm0,xmm2,xmm1
    movss [rcx+rax*4],xmm0
    movss xmm0,[rcx+2048*4+rax*4]
    movss xmm2,[rbp+JV_CFLB]
    vfmadd231ss xmm0,xmm2,xmm1
    movss [rcx+2048*4+rax*4],xmm0
.cfl_skip:
    inc qword [rbp+JV_I]
    jmp .cfl_i
.cfl_done:
    ; insertion DC/LLF pour DCT plein
    cmp qword [rbp+JV_KIND],0
    jne .idct_all
    mov qword [rbp+JV_CHAN],0
.llf_chan:
    cmp qword [rbp+JV_CHAN],3
    jae .idct_all
    mov qword [rbp+JV_J],0      ; v
.llf_v:
    mov rax,[rbp+JV_J]
    cmp rax,[rbp+JV_FOOTY]
    jae .llf_next
    mov qword [rbp+JV_I],0      ; u
.llf_u:
    mov rax,[rbp+JV_I]
    cmp rax,[rbp+JV_FOOTX]
    jae .llf_vnext
    xorps xmm0,xmm0             ; somme
    mov qword [rbp+JV_L],0      ; cy
.llf_cy:
    mov rax,[rbp+JV_L]
    cmp rax,[rbp+JV_FOOTY]
    jae .llf_store
    mov qword [rbp+JV_K],0      ; cx
.llf_cx:
    mov rax,[rbp+JV_K]
    cmp rax,[rbp+JV_FOOTX]
    jae .llf_cynext
    ; dc valeur canal (avec CfL DC pour X/B)
    mov rax,[rbp+JV_BW]
    imul rax,[rbp+JV_BH]        ; taille plan DC
    mov r12,rax
    mov rax,[rbp+JV_BY]
    add rax,[rbp+JV_L]
    imul rax,[rbp+JV_BW]
    add rax,[rbp+JV_BX]
    add rax,[rbp+JV_K]
    mov r13,rax                 ; index DC
    mov rcx,[rbp+JV_PARAMS]
    mov rcx,[rcx+JVP_DC]
    mov rax,[rbp+JV_CHAN]
    imul rax,r12
    add rax,r13
    movss xmm1,[rcx+rax*4]
    cmp qword [rbp+JV_CHAN],1
    je .llf_nocfl
    mov rax,r12
    add rax,r13
    movss xmm2,[rcx+rax*4]      ; DC Y
    mov rdx,[rbp+JV_PARAMS]
    cmp qword [rbp+JV_CHAN],0
    jne .llf_cflb
    movss xmm3,[rdx+JVP_DCCFLX]
    jmp .llf_cflapply
.llf_cflb:
    movss xmm3,[rdx+JVP_DCCFLB]
.llf_cflapply:
    vfmadd231ss xmm1,xmm3,xmm2
.llf_nocfl:
    ; cosY = cos(pi v (2cy+1)/(2 footY)) via table footY si footY>1
    cmp qword [rbp+JV_FOOTY],1
    je .llf_cosy1
    mov eax,[rbp+JV_FOOTY]
    call JxlVCosPtr
    mov rcx,[rbp+JV_J]
    imul rcx,[rbp+JV_FOOTY]
    add rcx,[rbp+JV_L]
    movss xmm2,[rax+rcx*4]
    jmp .llf_cosx
.llf_cosy1:
    movss xmm2,[JxlVF1]
.llf_cosx:
    mulss xmm1,xmm2
    cmp qword [rbp+JV_FOOTX],1
    je .llf_add
    mov eax,[rbp+JV_FOOTX]
    call JxlVCosPtr
    mov rcx,[rbp+JV_I]
    imul rcx,[rbp+JV_FOOTX]
    add rcx,[rbp+JV_K]
    movss xmm2,[rax+rcx*4]
    mulss xmm1,xmm2
.llf_add:
    addss xmm0,xmm1
    inc qword [rbp+JV_K]
    jmp .llf_cx
.llf_cynext:
    inc qword [rbp+JV_L]
    jmp .llf_cy
.llf_store:
    ; facteur (2/footX)(2/footY) * (1/2 si u=0) * (1/2 si v=0)
    cvtsi2ss xmm1,[rbp+JV_FOOTX]
    movss xmm2,[JxlVF2]
    divss xmm2,xmm1
    mulss xmm0,xmm2
    cvtsi2ss xmm1,[rbp+JV_FOOTY]
    movss xmm2,[JxlVF2]
    divss xmm2,xmm1
    mulss xmm0,xmm2
    cmp qword [rbp+JV_I],0
    jne .llf_f1
    mulss xmm0,[JxlVF0_5]
.llf_f1:
    cmp qword [rbp+JV_J],0
    jne .llf_f2
    mulss xmm0,[JxlVF0_5]
.llf_f2:
    mov rax,[rbp+JV_CHAN]
    imul rax,rax,1024
    mov rcx,[rbp+JV_J]
    imul rcx,[rbp+JV_BWID]
    add rax,rcx
    add rax,[rbp+JV_I]
    mov rcx,[rbp+JV_SCRATCH]
    movss [rcx+rax*4],xmm0
    inc qword [rbp+JV_I]
    jmp .llf_u
.llf_vnext:
    inc qword [rbp+JV_J]
    jmp .llf_v
.llf_next:
    inc qword [rbp+JV_CHAN]
    jmp .llf_chan

.idct_all:
    mov qword [rbp+JV_CHAN],0
.id_chan:
    cmp qword [rbp+JV_CHAN],3
    jae .block_next
    cmp qword [rbp+JV_KIND],2
    je .identity
    mov qword [rbp+JV_J],0      ; sub y
.id_sy:
    mov rax,[rbp+JV_J]
    cmp rax,[rbp+JV_SUBCY]
    jae .id_next
    mov qword [rbp+JV_I],0      ; sub x
.id_sx:
    mov rax,[rbp+JV_I]
    cmp rax,[rbp+JV_SUBCX]
    jae .id_synext
    mov rax,[rbp+JV_CHAN]
    imul rax,rax,1024
    mov rcx,[rbp+JV_J]
    imul rcx,[rbp+JV_SUBCX]
    add rcx,[rbp+JV_I]
    mov rdx,[rbp+JV_SUBW]
    imul rdx,[rbp+JV_SUBH]
    imul rcx,rdx
    add rax,rcx
    mov rcx,[rbp+JV_SCRATCH]
    lea rax,[rcx+rax*4]
    mov [rbp+JV_ID_COEFF],rax
    mov rax,[rbp+JV_CHAN]
    imul rax,[rbp+JV_PLANEB]
    add rax,[rbp+JV_PLANES]
    mov [rbp+JV_ID_PLANE],rax
    mov rax,[rbp+JV_BX]
    shl rax,3
    mov rcx,[rbp+JV_I]
    imul rcx,[rbp+JV_SUBW]
    add rax,rcx
    mov [rbp+JV_ID_X],rax
    mov rax,[rbp+JV_BY]
    shl rax,3
    mov rcx,[rbp+JV_J]
    imul rcx,[rbp+JV_SUBH]
    add rax,rcx
    mov [rbp+JV_ID_Y],rax
    mov rax,[rbp+JV_SUBW]
    mov [rbp+JV_ID_W],rax
    mov rax,[rbp+JV_SUBH]
    mov [rbp+JV_ID_H],rax
    call JxlVIDCT
    inc qword [rbp+JV_I]
    jmp .id_sx
.id_synext:
    inc qword [rbp+JV_J]
    jmp .id_sy
.identity:
    mov qword [rbp+JV_J],0
.idn_y:
    cmp qword [rbp+JV_J],8
    jae .id_next
    mov qword [rbp+JV_I],0
.idn_x:
    cmp qword [rbp+JV_I],8
    jae .idn_ynext
    mov rax,[rbp+JV_CHAN]
    imul rax,rax,1024
    mov rcx,[rbp+JV_J]
    shl rcx,3
    add rax,rcx
    add rax,[rbp+JV_I]
    mov rcx,[rbp+JV_SCRATCH]
    movss xmm0,[rcx+rax*4]
    mov rax,[rbp+JV_BY]
    shl rax,3
    add rax,[rbp+JV_J]
    imul rax,[rbp+JV_PW]
    mov rcx,[rbp+JV_BX]
    shl rcx,3
    add rax,rcx
    add rax,[rbp+JV_I]
    mov rcx,[rbp+JV_CHAN]
    imul rcx,[rbp+JV_PLANEB]
    add rcx,[rbp+JV_PLANES]
    movss [rcx+rax*4],xmm0
    inc qword [rbp+JV_I]
    jmp .idn_x
.idn_ynext:
    inc qword [rbp+JV_J]
    jmp .idn_y
.id_next:
    inc qword [rbp+JV_CHAN]
    jmp .id_chan
.block_next:
    inc qword [rbp+JV_BIDX]
    jmp .blockloop
.blocks_done:
    ; couverture complete ?
    mov rcx,[rbp+JV_BITMAP]
    mov rdx,[rbp+JV_BW]
    imul rdx,[rbp+JV_BH]
    xor eax,eax
.covcheck:
    cmp rax,rdx
    jae .covfull
    cmp byte [rcx+rax],0
    je .invalid
    inc rax
    jmp .covcheck
.covfull:
    ; ---------------- Gaborish ----------------
    mov rcx,[rbp+JV_PARAMS]
    test dword [rcx+JVP_FLAGS],1
    jz .gab_done
    call JxlVGaborish
    test eax,eax
    jz .invalid
.gab_done:
    ; ---------------- EPF ----------------
    mov rcx,[rbp+JV_PARAMS]
    test dword [rcx+JVP_FLAGS],2
    jz .epf_done
    mov eax,[rcx+JVP_FLAGS]
    shr eax,8
    and eax,3
    test eax,eax
    jz .epf_done
    cmp eax,3
    jne .epf_no0
    mov qword [rbp+JV_EPFPASS],0
    call JxlVEpfPass
    test eax,eax
    jz .invalid
.epf_no0:
    mov rcx,[rbp+JV_PARAMS]
    mov eax,[rcx+JVP_FLAGS]
    shr eax,8
    and eax,3
    cmp eax,2
    jb .epf_no1
    mov qword [rbp+JV_EPFPASS],1
    call JxlVEpfPass
    test eax,eax
    jz .invalid
.epf_no1:
    mov qword [rbp+JV_EPFPASS],2
    call JxlVEpfPass
    test eax,eax
    jz .invalid
.epf_done:
    ; ---------------- XYB -> BGRA ----------------
    mov qword [rbp+JV_Y],0
.out_y:
    mov rax,[rbp+JV_Y]
    cmp rax,[rbp+JV_H]
    jae .ok
    mov qword [rbp+JV_X],0
.out_x:
    mov rax,[rbp+JV_X]
    cmp rax,[rbp+JV_W]
    jae .out_ynext
    mov rax,[rbp+JV_Y]
    imul rax,[rbp+JV_PW]
    add rax,[rbp+JV_X]
    mov r12,rax
    mov rcx,[rbp+JV_PLANES]
    movss xmm0,[rcx+r12*4]
    mov rax,[rbp+JV_PLANEB]
    lea rcx,[rcx+rax]
    movss xmm1,[rcx+r12*4]
    lea rcx,[rcx+rax]
    movss xmm2,[rcx+r12*4]
    ; alpha
    movss xmm3,[JxlVF1]
    mov rcx,[rbp+JV_PARAMS]
    cmp qword [rcx+JVP_ALPHA],0
    je .alphaok
    mov rax,[rbp+JV_Y]
    imul rax,[rbp+JV_W]
    add rax,[rbp+JV_X]
    test dword [rcx+JVP_FLAGS],4
    jnz .alphau8
    mov rcx,[rcx+JVP_ALPHA]
    movss xmm3,[rcx+rax*4]
    push rax
    movss xmm5,xmm0
    movss xmm0,xmm3
    call JxlVFiniteF
    test eax,eax
    jz .invalid_pop
    movss xmm0,xmm5
    pop rax
    jmp .alphaok
.alphau8:
    mov rcx,[rcx+JVP_ALPHA]
    movzx eax,byte [rcx+rax]
    cvtsi2ss xmm3,eax
    divss xmm3,[JxlVF255]
.alphaok:
    mov rcx,[rbp+JV_PARAMS]
    movss xmm4,[rcx+JVP_INTENSITY]
    xorps xmm5,xmm5
    comiss xmm4,xmm5
    ja .intok
    movss xmm4,[JxlVF1]
.intok:
    movss xmm5,[JxlVF1000]
    comiss xmm4,xmm5
    ja .invalid
    call JxlVXybToBgra
    mov rcx,[rbp+JV_PARAMS]
    mov rdx,[rcx+JVP_OUT]
    mov ecx,[rcx+JVP_OUTSTRIDE]
    mov r8,[rbp+JV_Y]
    imul r8,rcx
    add rdx,r8
    mov rcx,[rbp+JV_X]
    mov [rdx+rcx*4],eax
    inc qword [rbp+JV_X]
    jmp .out_x
.out_ynext:
    inc qword [rbp+JV_Y]
    jmp .out_y
.ok:
    mov eax,1
    jmp .ret
.unsupported:
    mov rcx,[rbp+JV_PARAMS]
    mov rax,[rbp+JV_TYPE]
    add eax,100
    mov [rcx+JVP_DETAIL],eax
    mov eax,4
    jmp .ret
.outcap:
    mov rcx,[rbp+JV_PARAMS]
    mov dword [rcx+JVP_DETAIL],2
    mov eax,2
    jmp .ret
.workcap:
    mov rcx,[rbp+JV_PARAMS]
    mov dword [rcx+JVP_DETAIL],3
    mov eax,3
    jmp .ret
.invalid_pop:
    pop rax
.invalid:
    mov rcx,[rbp+JV_PARAMS]
    test rcx,rcx
    jz .invalid0
    mov dword [rcx+JVP_DETAIL],1
.invalid0:
    xor eax,eax
.ret:
    add rsp,512
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    ret

; JxlVFetch : ecx=canal, r8d=x (signe), r9d=y (signe), cadre appelant
; -> xmm0 plan[canal][clamp(y)][clamp(x)] (replication de bord).
; Preserve rbx,r12-r15,rbp ; ecrase rax,rcx,rdx,r8,r9.
JxlVFetch:
    test r8d,r8d
    jns .x1
    xor r8d,r8d
.x1:
    mov rax,[rbp+JV_PW]
    dec rax
    cmp r8,rax
    jbe .x2
    mov r8,rax
.x2:
    test r9d,r9d
    jns .y1
    xor r9d,r9d
.y1:
    mov rax,[rbp+JV_PH]
    dec rax
    cmp r9,rax
    jbe .y2
    mov r9,rax
.y2:
    mov rax,r9
    imul rax,[rbp+JV_PW]
    add rax,r8
    mov rdx,rcx
    imul rdx,[rbp+JV_PLANEB]
    add rdx,[rbp+JV_PLANES]
    movss xmm0,[rdx+rax*4]
    ret

; JxlVGaborish : cadre appelant. 3x3 par canal, poids normalises
; (centre 1, orthogonaux w1, diagonaux w2), bords repliques.
; -> eax 1 ok / 0 poids invalides. Echange planes <-> tmp.
JxlVGaborish:
    push rbx
    push r12
    push r13
    mov qword [rbp+JV_GABCHAN],0
.chan:
    cmp qword [rbp+JV_GABCHAN],3
    jae .swap
    mov rcx,[rbp+JV_PARAMS]
    cmp qword [rcx+JVP_GABW],0
    je .defw
    mov rcx,[rcx+JVP_GABW]
    mov rax,[rbp+JV_GABCHAN]
    movss xmm1,[rcx+rax*8]
    movss xmm2,[rcx+rax*8+4]
    jmp .wok
.defw:
    movss xmm1,[JxlVGabW1]
    movss xmm2,[JxlVGabW2]
.wok:
    movss [rbp+JV_W1],xmm1
    movss [rbp+JV_W2],xmm2
    movss xmm0,xmm1
    call JxlVFiniteF
    test eax,eax
    jz .bad
    movss xmm0,[rbp+JV_W2]
    call JxlVFiniteF
    test eax,eax
    jz .bad
    ; div = 1 + 4(w1+w2)
    movss xmm0,[rbp+JV_W1]
    addss xmm0,[rbp+JV_W2]
    mulss xmm0,[JxlVF4]
    addss xmm0,[JxlVF1]
    movss xmm1,xmm0
    andps xmm1,[JxlVAbsMask]
    movss xmm2,[JxlVF1e_6]
    comiss xmm1,xmm2
    jb .bad
    movss xmm1,[JxlVF1]
    divss xmm1,xmm0
    movss [rbp+JV_W0],xmm1
    movss xmm2,[rbp+JV_W1]
    mulss xmm2,xmm1
    movss [rbp+JV_W1],xmm2
    movss xmm2,[rbp+JV_W2]
    mulss xmm2,xmm1
    movss [rbp+JV_W2],xmm2
    mov qword [rbp+JV_Y],0
.y:
    mov rax,[rbp+JV_Y]
    cmp rax,[rbp+JV_PH]
    jae .next
    mov qword [rbp+JV_X],0
.x:
    mov rax,[rbp+JV_X]
    cmp rax,[rbp+JV_PW]
    jae .ynext
    xorps xmm6,xmm6             ; somme orthogonale
    xorps xmm7,xmm7             ; somme diagonale
    ; centre
    mov ecx,[rbp+JV_GABCHAN]
    mov r8d,[rbp+JV_X]
    mov r9d,[rbp+JV_Y]
    call JxlVFetch
    movss xmm5,xmm0
    ; orthogonaux (-1,0)(1,0)(0,-1)(0,1)
    lea r12,[JxlVNeigh4]
    xor ebx,ebx
.orth:
    cmp ebx,4
    jae .diag0
    mov ecx,[rbp+JV_GABCHAN]
    movsx r8,byte [r12+rbx*2]
    add r8,[rbp+JV_X]
    movsx r9,byte [r12+rbx*2+1]
    add r9,[rbp+JV_Y]
    call JxlVFetch
    addss xmm6,xmm0
    inc ebx
    jmp .orth
.diag0:
    lea r12,[JxlVNeighDiag]
    xor ebx,ebx
.diag:
    cmp ebx,4
    jae .store
    mov ecx,[rbp+JV_GABCHAN]
    movsx r8,byte [r12+rbx*2]
    add r8,[rbp+JV_X]
    movsx r9,byte [r12+rbx*2+1]
    add r9,[rbp+JV_Y]
    call JxlVFetch
    addss xmm7,xmm0
    inc ebx
    jmp .diag
.store:
    mulss xmm5,[rbp+JV_W0]
    movss xmm0,[rbp+JV_W1]
    vfmadd231ss xmm5,xmm0,xmm6
    movss xmm0,[rbp+JV_W2]
    vfmadd231ss xmm5,xmm0,xmm7
    mov rax,[rbp+JV_Y]
    imul rax,[rbp+JV_PW]
    add rax,[rbp+JV_X]
    mov rcx,[rbp+JV_GABCHAN]
    imul rcx,[rbp+JV_PLANEB]
    add rcx,[rbp+JV_TMP]
    movss [rcx+rax*4],xmm5
    inc qword [rbp+JV_X]
    jmp .x
.ynext:
    inc qword [rbp+JV_Y]
    jmp .y
.next:
    inc qword [rbp+JV_GABCHAN]
    jmp .chan
.swap:
    mov rax,[rbp+JV_PLANES]
    mov rcx,[rbp+JV_TMP]
    mov [rbp+JV_PLANES],rcx
    mov [rbp+JV_TMP],rax
    mov eax,1
    jmp .out
.bad:
    xor eax,eax
.out:
    pop r13
    pop r12
    pop rbx
    ret

; JxlVEpfPass : cadre appelant, JV_EPFPASS = 0,1,2.
; Passe 0 : 12 voisins (Manhattan <= 2), SAD plus-sign 5 points.
; Passe 1 : 4 voisins orthogonaux, SAD plus-sign.
; Passe 2 : 4 voisins, SAD pixel seul.
; poids = max(0, 1 + SAD * invSigma)^2, zero-flush selon passe,
; invSigma = -1.1715728752538099 * echellePasse / sigma(bloc 8x8),
; SAD multiplie par le multiplicateur de bord sur le pourtour 8x8,
; sigma < 0.3 : bloc non filtre. -> eax 1/0. Echange planes <-> tmp.
; Locaux supplementaires : -360 wsum, -368 acc0, -376 acc1, -384 acc2,
; -392 invSigma (f32 dans qword), -352 reutilise sadMul via JV_W2.
JxlVEpfPass:
    push rbx
    push r12
    push r13
    push r14
    push r15
    ; parametres EPF -> r15 (table defaut ou fournie), validation finie
    mov rcx,[rbp+JV_PARAMS]
    mov r15,[rcx+JVP_EPFP]
    test r15,r15
    jnz .havep
    lea r15,[JxlVEpfDefault]
.havep:
    xor ebx,ebx
.valp:
    cmp ebx,8
    jae .valok
    movss xmm0,[r15+rbx*4]
    call JxlVFiniteF
    test eax,eax
    jz .bad
    inc ebx
    jmp .valp
.valok:
    mov qword [rbp+JV_Y],0
.y:
    mov rax,[rbp+JV_Y]
    cmp rax,[rbp+JV_PH]
    jae .swap
    mov qword [rbp+JV_X],0
.x:
    mov rax,[rbp+JV_X]
    cmp rax,[rbp+JV_PW]
    jae .ynext
    ; sigma du bloc
    mov rax,[rbp+JV_Y]
    shr rax,3
    imul rax,[rbp+JV_BW]
    mov rcx,[rbp+JV_X]
    shr rcx,3
    add rax,rcx
    mov rcx,[rbp+JV_PARAMS]
    mov rcx,[rcx+JVP_SIGMA]
    movss xmm0,[rcx+rax*4]
    movss xmm1,[JxlVF0_3]
    comiss xmm0,xmm1
    jb .copy
    ; invSigma
    cmp qword [rbp+JV_EPFPASS],0
    je .scale0
    cmp qword [rbp+JV_EPFPASS],2
    je .scale2
    movss xmm1,[JxlVF1]
    jmp .scaled
.scale0:
    movss xmm1,[r15+20]
    jmp .scaled
.scale2:
    movss xmm1,[r15+24]
.scaled:
    mulss xmm1,[JxlVInvSigmaNum]
    divss xmm1,xmm0
    movss [rbp-392],xmm1
    ; multiplicateur bord
    movss xmm1,[JxlVF1]
    mov rax,[rbp+JV_X]
    and eax,7
    cmp eax,0
    je .border
    cmp eax,7
    je .border
    mov rax,[rbp+JV_Y]
    and eax,7
    cmp eax,0
    je .border
    cmp eax,7
    jne .bordok
.border:
    movss xmm1,[r15+28]
.bordok:
    movss [rbp+JV_W0],xmm1
    ; acc = centre, wsum = 1
    xor ebx,ebx
.accinit:
    cmp ebx,3
    jae .accdone
    mov ecx,ebx
    mov r8d,[rbp+JV_X]
    mov r9d,[rbp+JV_Y]
    call JxlVFetch
    lea rax,[rbp-368]
    movss [rax+rbx*8],xmm0
    inc ebx
    jmp .accinit
.accdone:
    movss xmm0,[JxlVF1]
    movss [rbp-344],xmm0
    ; voisins
    cmp qword [rbp+JV_EPFPASS],0
    je .n12
    lea r12,[JxlVNeigh4]
    mov r13d,4
    jmp .nloop0
.n12:
    lea r12,[JxlVNeigh12]
    mov r13d,12
.nloop0:
    xor r14d,r14d               ; indice voisin
.nloop:
    cmp r14,r13
    jae .store
    movsx rax,byte [r12+r14*2]
    add rax,[rbp+JV_X]
    mov [rbp+JV_I],rax          ; nx
    movsx rax,byte [r12+r14*2+1]
    add rax,[rbp+JV_Y]
    mov [rbp+JV_J],rax          ; ny
    xorps xmm6,xmm6             ; SAD
    cmp qword [rbp+JV_EPFPASS],2
    je .sad1
    ; SAD plus-sign : 5 decalages
    lea rbx,[JxlVPlus5]
    xor r10d,r10d
.plus:
    cmp r10d,5
    jae .sad_done
    movsx rax,byte [rbx+r10*2]
    mov [rbp+JV_K],rax
    movsx rax,byte [rbx+r10*2+1]
    mov [rbp+JV_L],rax
    xor r11d,r11d               ; canal
.plusc:
    cmp r11d,3
    jae .plusnext
    mov ecx,r11d
    mov r8,[rbp+JV_I]
    add r8,[rbp+JV_K]
    mov r9,[rbp+JV_J]
    add r9,[rbp+JV_L]
    call JxlVFetch
    movss xmm7,xmm0
    mov ecx,r11d
    mov r8,[rbp+JV_X]
    add r8,[rbp+JV_K]
    mov r9,[rbp+JV_Y]
    add r9,[rbp+JV_L]
    call JxlVFetch
    subss xmm7,xmm0
    andps xmm7,[JxlVAbsMask]
    mulss xmm7,[r15+r11*4]
    addss xmm6,xmm7
    inc r11d
    jmp .plusc
.plusnext:
    inc r10d
    jmp .plus
.sad1:
    xor r11d,r11d
.sad1c:
    cmp r11d,3
    jae .sad_done
    mov ecx,r11d
    mov r8,[rbp+JV_I]
    mov r9,[rbp+JV_J]
    call JxlVFetch
    movss xmm7,xmm0
    mov ecx,r11d
    mov r8,[rbp+JV_X]
    mov r9,[rbp+JV_Y]
    call JxlVFetch
    subss xmm7,xmm0
    andps xmm7,[JxlVAbsMask]
    mulss xmm7,[r15+r11*4]
    addss xmm6,xmm7
    inc r11d
    jmp .sad1c
.sad_done:
    mulss xmm6,[rbp+JV_W0]
    mulss xmm6,[rbp-392]
    addss xmm6,[JxlVF1]         ; v
    cmp qword [rbp+JV_EPFPASS],2
    je .zf2
    movss xmm7,[r15+12]
    jmp .zfcmp
.zf2:
    movss xmm7,[r15+16]
.zfcmp:
    comiss xmm6,xmm7
    jbe .nnext
    mulss xmm6,xmm6             ; poids
    movss xmm7,[rbp-344]
    addss xmm7,xmm6
    movss [rbp-344],xmm7
    xor r11d,r11d
.accc:
    cmp r11d,3
    jae .nnext
    mov ecx,r11d
    mov r8,[rbp+JV_I]
    mov r9,[rbp+JV_J]
    call JxlVFetch
    lea rax,[rbp-368]
    movss xmm7,[rax+r11*8]
    vfmadd231ss xmm7,xmm6,xmm0
    movss [rax+r11*8],xmm7
    inc r11d
    jmp .accc
.nnext:
    inc r14
    jmp .nloop
.store:
    xor ebx,ebx
.storec:
    cmp ebx,3
    jae .xnext
    lea rax,[rbp-368]
    movss xmm0,[rax+rbx*8]
    divss xmm0,[rbp-344]
    mov rax,[rbp+JV_Y]
    imul rax,[rbp+JV_PW]
    add rax,[rbp+JV_X]
    mov rcx,rbx
    imul rcx,[rbp+JV_PLANEB]
    add rcx,[rbp+JV_TMP]
    movss [rcx+rax*4],xmm0
    inc ebx
    jmp .storec
.copy:
    xor ebx,ebx
.copyc:
    cmp ebx,3
    jae .xnext
    mov ecx,ebx
    mov r8d,[rbp+JV_X]
    mov r9d,[rbp+JV_Y]
    call JxlVFetch
    mov rax,[rbp+JV_Y]
    imul rax,[rbp+JV_PW]
    add rax,[rbp+JV_X]
    mov rcx,rbx
    imul rcx,[rbp+JV_PLANEB]
    add rcx,[rbp+JV_TMP]
    movss [rcx+rax*4],xmm0
    inc ebx
    jmp .copyc
.xnext:
    inc qword [rbp+JV_X]
    jmp .x
.ynext:
    inc qword [rbp+JV_Y]
    jmp .y
.swap:
    mov rax,[rbp+JV_PLANES]
    mov rcx,[rbp+JV_TMP]
    mov [rbp+JV_PLANES],rcx
    mov [rbp+JV_TMP],rax
    mov eax,1
    jmp .out
.bad:
    xor eax,eax
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    ret

section .rdata
align 16
JxlVAbsMask: dd 0x7FFFFFFF,0x7FFFFFFF,0x7FFFFFFF,0x7FFFFFFF
JxlVF0: dd 0x00000000  ; 0.0
JxlVF1: dd 0x3F800000  ; 1.0
JxlVF2: dd 0x40000000  ; 2.0
JxlVF4: dd 0x40800000  ; 4.0
JxlVF0_5: dd 0x3F000000  ; 0.5
JxlVF0_3: dd 0x3E99999A  ; 0.3
JxlVF64: dd 0x42800000  ; 64.0
JxlVF84: dd 0x42A80000  ; 84.0
JxlVF255: dd 0x437F0000  ; 255.0
JxlVF1000: dd 0x447A0000  ; 1000.0
JxlVF1e6: dd 0x49742400  ; 1000000.0
JxlVF1e_6: dd 0x358637BD  ; 1e-06
JxlVSrgbLin: dd 0x3B4D2E1C  ; 0.0031308
JxlVF12_92: dd 0x414EB852  ; 12.92
JxlVF1_055: dd 0x3F870A3D  ; 1.055
JxlVF0_055: dd 0x3D6147AE  ; 0.055
JxlVInv24: dd 0x3ED55555  ; 0.4166666666666667
JxlVBias: dd 0x3B789536  ; 0.0037930732552754493
JxlVBiasCbrt: dd 0x3E1FB275  ; 0.15595420054924863
JxlVM00: dd 0x4130814C  ; 11.031566901960783
JxlVM01: dd 0xC11DDF01  ; -9.866943921568629
JxlVM02: dd 0xBE2892EE  ; -0.16462299647058826
JxlVM10: dd 0xC05043F3  ; -3.254147380392157
JxlVM11: dd 0x408D6691  ; 4.418770392156863
JxlVM12: dd 0xBE2892EE  ; -0.16462299647058826
JxlVM20: dd 0xC06A2A9F  ; -3.6588512862745097
JxlVM21: dd 0x402DA088  ; 2.7129230470588235
JxlVM22: dd 0x3FF9142D  ; 1.9459282392156863
JxlVGabW1: dd 0x3DEBDE00  ; 0.115169525
JxlVGabW2: dd 0x3D7ADFCE  ; 0.061248592
JxlVInvSigmaNum: dd 0xBF95F61A  ; -1.17157287525381
JxlVEpfDefault: ; echelles canal, zeroflush 0/1, zeroflush 2,
                ; echelle sigma passe0, passe2, mult bord
    dd 0x42200000,0x40A00000,0x40600000,0x3EE66666,0x3F19999A,0x3F666666,0x40D00000,0x3F2AAAAB
JxlVTypeTable: ; W,H,cellX,cellY,subW,subH,subCX,subCY,coeff/canal,genre
    dd 8,8,1,1,8,8,1,1,64,0  ; type 0
    dd 8,8,1,1,8,8,1,1,64,2  ; type 1
    dd 8,8,1,1,2,2,4,4,64,1  ; type 2
    dd 8,8,1,1,4,4,2,2,64,1  ; type 3
    dd 16,16,2,2,16,16,1,1,256,0  ; type 4
    dd 32,32,4,4,32,32,1,1,1024,0  ; type 5
    dd 8,16,1,2,8,16,1,1,128,0  ; type 6
    dd 16,8,2,1,16,8,1,1,128,0  ; type 7
    dd 8,32,1,4,8,32,1,1,256,0  ; type 8
    dd 32,8,4,1,32,8,1,1,256,0  ; type 9
    dd 16,32,2,4,16,32,1,1,512,0  ; type 10
    dd 32,16,4,2,32,16,1,1,512,0  ; type 11
    dd 8,4,1,1,8,4,1,2,64,1  ; type 12
    dd 4,8,1,1,4,8,2,1,64,1  ; type 13
    dd 8,8,1,1,8,8,1,1,64,4  ; type 14
    dd 8,8,1,1,8,8,1,1,64,4  ; type 15
    dd 8,8,1,1,8,8,1,1,64,4  ; type 16
    dd 8,8,1,1,8,8,1,1,64,4  ; type 17
    dd 64,64,8,8,64,64,1,1,4096,4  ; type 18
    dd 32,64,4,8,32,64,1,1,2048,4  ; type 19
    dd 64,32,8,4,64,32,1,1,2048,4  ; type 20
    dd 128,128,16,16,128,128,1,1,16384,4  ; type 21
    dd 64,128,8,16,64,128,1,1,8192,4  ; type 22
    dd 128,64,16,8,128,64,1,1,8192,4  ; type 23
    dd 256,256,32,32,256,256,1,1,65536,4  ; type 24
    dd 128,256,16,32,128,256,1,1,32768,4  ; type 25
    dd 256,128,32,16,256,128,1,1,32768,4  ; type 26
JxlVNeigh4: db -1,0, 1,0, 0,-1, 0,1
JxlVNeighDiag: db -1,-1, 1,-1, -1,1, 1,1
JxlVPlus5: db 0,0, -1,0, 1,0, 0,-1, 0,1
JxlVNeigh12: db -1,0, 1,0, 0,-1, 0,1, -2,0, 2,0, 0,-2, 0,2, -1,-1, 1,-1, -1,1, 1,1
align 16
JxlVCos2: ; cos(pi k (2n+1)/(2*2)), ligne k, colonne n
    dd 0x3F800000,0x3F800000,0x3F3504F3,0xBF3504F3
align 16
JxlVCos4: ; cos(pi k (2n+1)/(2*4)), ligne k, colonne n
    dd 0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F6C835E,0x3EC3EF15,0xBEC3EF15,0xBF6C835E
    dd 0x3F3504F3,0xBF3504F3,0xBF3504F3,0x3F3504F3,0x3EC3EF15,0xBF6C835E,0x3F6C835E,0xBEC3EF15
align 16
JxlVCos8: ; cos(pi k (2n+1)/(2*8)), ligne k, colonne n
    dd 0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000
    dd 0x3F7B14BE,0x3F54DB31,0x3F0E39DA,0x3E47C5C2,0xBE47C5C2,0xBF0E39DA,0xBF54DB31,0xBF7B14BE
    dd 0x3F6C835E,0x3EC3EF15,0xBEC3EF15,0xBF6C835E,0xBF6C835E,0xBEC3EF15,0x3EC3EF15,0x3F6C835E
    dd 0x3F54DB31,0xBE47C5C2,0xBF7B14BE,0xBF0E39DA,0x3F0E39DA,0x3F7B14BE,0x3E47C5C2,0xBF54DB31
    dd 0x3F3504F3,0xBF3504F3,0xBF3504F3,0x3F3504F3,0x3F3504F3,0xBF3504F3,0xBF3504F3,0x3F3504F3
    dd 0x3F0E39DA,0xBF7B14BE,0x3E47C5C2,0x3F54DB31,0xBF54DB31,0xBE47C5C2,0x3F7B14BE,0xBF0E39DA
    dd 0x3EC3EF15,0xBF6C835E,0x3F6C835E,0xBEC3EF15,0xBEC3EF15,0x3F6C835E,0xBF6C835E,0x3EC3EF15
    dd 0x3E47C5C2,0xBF0E39DA,0x3F54DB31,0xBF7B14BE,0x3F7B14BE,0xBF54DB31,0x3F0E39DA,0xBE47C5C2
align 16
JxlVCos16: ; cos(pi k (2n+1)/(2*16)), ligne k, colonne n
    dd 0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000
    dd 0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000
    dd 0x3F7EC46D,0x3F74FA0B,0x3F61C598,0x3F45E403,0x3F226799,0x3EF15AEA,0x3E94A031,0x3DC8BD36
    dd 0xBDC8BD36,0xBE94A031,0xBEF15AEA,0xBF226799,0xBF45E403,0xBF61C598,0xBF74FA0B,0xBF7EC46D
    dd 0x3F7B14BE,0x3F54DB31,0x3F0E39DA,0x3E47C5C2,0xBE47C5C2,0xBF0E39DA,0xBF54DB31,0xBF7B14BE
    dd 0xBF7B14BE,0xBF54DB31,0xBF0E39DA,0xBE47C5C2,0x3E47C5C2,0x3F0E39DA,0x3F54DB31,0x3F7B14BE
    dd 0x3F74FA0B,0x3F226799,0x3DC8BD36,0xBEF15AEA,0xBF61C598,0xBF7EC46D,0xBF45E403,0xBE94A031
    dd 0x3E94A031,0x3F45E403,0x3F7EC46D,0x3F61C598,0x3EF15AEA,0xBDC8BD36,0xBF226799,0xBF74FA0B
    dd 0x3F6C835E,0x3EC3EF15,0xBEC3EF15,0xBF6C835E,0xBF6C835E,0xBEC3EF15,0x3EC3EF15,0x3F6C835E
    dd 0x3F6C835E,0x3EC3EF15,0xBEC3EF15,0xBF6C835E,0xBF6C835E,0xBEC3EF15,0x3EC3EF15,0x3F6C835E
    dd 0x3F61C598,0x3DC8BD36,0xBF45E403,0xBF74FA0B,0xBE94A031,0x3F226799,0x3F7EC46D,0x3EF15AEA
    dd 0xBEF15AEA,0xBF7EC46D,0xBF226799,0x3E94A031,0x3F74FA0B,0x3F45E403,0xBDC8BD36,0xBF61C598
    dd 0x3F54DB31,0xBE47C5C2,0xBF7B14BE,0xBF0E39DA,0x3F0E39DA,0x3F7B14BE,0x3E47C5C2,0xBF54DB31
    dd 0xBF54DB31,0x3E47C5C2,0x3F7B14BE,0x3F0E39DA,0xBF0E39DA,0xBF7B14BE,0xBE47C5C2,0x3F54DB31
    dd 0x3F45E403,0xBEF15AEA,0xBF74FA0B,0x3DC8BD36,0x3F7EC46D,0x3E94A031,0xBF61C598,0xBF226799
    dd 0x3F226799,0x3F61C598,0xBE94A031,0xBF7EC46D,0xBDC8BD36,0x3F74FA0B,0x3EF15AEA,0xBF45E403
    dd 0x3F3504F3,0xBF3504F3,0xBF3504F3,0x3F3504F3,0x3F3504F3,0xBF3504F3,0xBF3504F3,0x3F3504F3
    dd 0x3F3504F3,0xBF3504F3,0xBF3504F3,0x3F3504F3,0x3F3504F3,0xBF3504F3,0xBF3504F3,0x3F3504F3
    dd 0x3F226799,0xBF61C598,0xBE94A031,0x3F7EC46D,0xBDC8BD36,0xBF74FA0B,0x3EF15AEA,0x3F45E403
    dd 0xBF45E403,0xBEF15AEA,0x3F74FA0B,0x3DC8BD36,0xBF7EC46D,0x3E94A031,0x3F61C598,0xBF226799
    dd 0x3F0E39DA,0xBF7B14BE,0x3E47C5C2,0x3F54DB31,0xBF54DB31,0xBE47C5C2,0x3F7B14BE,0xBF0E39DA
    dd 0xBF0E39DA,0x3F7B14BE,0xBE47C5C2,0xBF54DB31,0x3F54DB31,0x3E47C5C2,0xBF7B14BE,0x3F0E39DA
    dd 0x3EF15AEA,0xBF7EC46D,0x3F226799,0x3E94A031,0xBF74FA0B,0x3F45E403,0x3DC8BD36,0xBF61C598
    dd 0x3F61C598,0xBDC8BD36,0xBF45E403,0x3F74FA0B,0xBE94A031,0xBF226799,0x3F7EC46D,0xBEF15AEA
    dd 0x3EC3EF15,0xBF6C835E,0x3F6C835E,0xBEC3EF15,0xBEC3EF15,0x3F6C835E,0xBF6C835E,0x3EC3EF15
    dd 0x3EC3EF15,0xBF6C835E,0x3F6C835E,0xBEC3EF15,0xBEC3EF15,0x3F6C835E,0xBF6C835E,0x3EC3EF15
    dd 0x3E94A031,0xBF45E403,0x3F7EC46D,0xBF61C598,0x3EF15AEA,0x3DC8BD36,0xBF226799,0x3F74FA0B
    dd 0xBF74FA0B,0x3F226799,0xBDC8BD36,0xBEF15AEA,0x3F61C598,0xBF7EC46D,0x3F45E403,0xBE94A031
    dd 0x3E47C5C2,0xBF0E39DA,0x3F54DB31,0xBF7B14BE,0x3F7B14BE,0xBF54DB31,0x3F0E39DA,0xBE47C5C2
    dd 0xBE47C5C2,0x3F0E39DA,0xBF54DB31,0x3F7B14BE,0xBF7B14BE,0x3F54DB31,0xBF0E39DA,0x3E47C5C2
    dd 0x3DC8BD36,0xBE94A031,0x3EF15AEA,0xBF226799,0x3F45E403,0xBF61C598,0x3F74FA0B,0xBF7EC46D
    dd 0x3F7EC46D,0xBF74FA0B,0x3F61C598,0xBF45E403,0x3F226799,0xBEF15AEA,0x3E94A031,0xBDC8BD36
align 16
JxlVCos32: ; cos(pi k (2n+1)/(2*32)), ligne k, colonne n
    dd 0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000
    dd 0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000
    dd 0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000
    dd 0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000,0x3F800000
    dd 0x3F7FB10F,0x3F7D3AAC,0x3F7853F8,0x3F710908,0x3F676BD8,0x3F5B941A,0x3F4D9F02,0x3F3DAEF9
    dd 0x3F2BEB4A,0x3F187FC0,0x3F039C3D,0x3EDAE880,0x3EAC7CD4,0x3E78CFCC,0x3E164083,0x3D48FB30
    dd 0xBD48FB30,0xBE164083,0xBE78CFCC,0xBEAC7CD4,0xBEDAE880,0xBF039C3D,0xBF187FC0,0xBF2BEB4A
    dd 0xBF3DAEF9,0xBF4D9F02,0xBF5B941A,0xBF676BD8,0xBF710908,0xBF7853F8,0xBF7D3AAC,0xBF7FB10F
    dd 0x3F7EC46D,0x3F74FA0B,0x3F61C598,0x3F45E403,0x3F226799,0x3EF15AEA,0x3E94A031,0x3DC8BD36
    dd 0xBDC8BD36,0xBE94A031,0xBEF15AEA,0xBF226799,0xBF45E403,0xBF61C598,0xBF74FA0B,0xBF7EC46D
    dd 0xBF7EC46D,0xBF74FA0B,0xBF61C598,0xBF45E403,0xBF226799,0xBEF15AEA,0xBE94A031,0xBDC8BD36
    dd 0x3DC8BD36,0x3E94A031,0x3EF15AEA,0x3F226799,0x3F45E403,0x3F61C598,0x3F74FA0B,0x3F7EC46D
    dd 0x3F7D3AAC,0x3F676BD8,0x3F3DAEF9,0x3F039C3D,0x3E78CFCC,0xBD48FB30,0xBEAC7CD4,0xBF187FC0
    dd 0xBF4D9F02,0xBF710908,0xBF7FB10F,0xBF7853F8,0xBF5B941A,0xBF2BEB4A,0xBEDAE880,0xBE164083
    dd 0x3E164083,0x3EDAE880,0x3F2BEB4A,0x3F5B941A,0x3F7853F8,0x3F7FB10F,0x3F710908,0x3F4D9F02
    dd 0x3F187FC0,0x3EAC7CD4,0x3D48FB30,0xBE78CFCC,0xBF039C3D,0xBF3DAEF9,0xBF676BD8,0xBF7D3AAC
    dd 0x3F7B14BE,0x3F54DB31,0x3F0E39DA,0x3E47C5C2,0xBE47C5C2,0xBF0E39DA,0xBF54DB31,0xBF7B14BE
    dd 0xBF7B14BE,0xBF54DB31,0xBF0E39DA,0xBE47C5C2,0x3E47C5C2,0x3F0E39DA,0x3F54DB31,0x3F7B14BE
    dd 0x3F7B14BE,0x3F54DB31,0x3F0E39DA,0x3E47C5C2,0xBE47C5C2,0xBF0E39DA,0xBF54DB31,0xBF7B14BE
    dd 0xBF7B14BE,0xBF54DB31,0xBF0E39DA,0xBE47C5C2,0x3E47C5C2,0x3F0E39DA,0x3F54DB31,0x3F7B14BE
    dd 0x3F7853F8,0x3F3DAEF9,0x3EAC7CD4,0xBE164083,0xBF187FC0,0xBF676BD8,0xBF7FB10F,0xBF5B941A
    dd 0xBF039C3D,0xBD48FB30,0x3EDAE880,0x3F4D9F02,0x3F7D3AAC,0x3F710908,0x3F2BEB4A,0x3E78CFCC
    dd 0xBE78CFCC,0xBF2BEB4A,0xBF710908,0xBF7D3AAC,0xBF4D9F02,0xBEDAE880,0x3D48FB30,0x3F039C3D
    dd 0x3F5B941A,0x3F7FB10F,0x3F676BD8,0x3F187FC0,0x3E164083,0xBEAC7CD4,0xBF3DAEF9,0xBF7853F8
    dd 0x3F74FA0B,0x3F226799,0x3DC8BD36,0xBEF15AEA,0xBF61C598,0xBF7EC46D,0xBF45E403,0xBE94A031
    dd 0x3E94A031,0x3F45E403,0x3F7EC46D,0x3F61C598,0x3EF15AEA,0xBDC8BD36,0xBF226799,0xBF74FA0B
    dd 0xBF74FA0B,0xBF226799,0xBDC8BD36,0x3EF15AEA,0x3F61C598,0x3F7EC46D,0x3F45E403,0x3E94A031
    dd 0xBE94A031,0xBF45E403,0xBF7EC46D,0xBF61C598,0xBEF15AEA,0x3DC8BD36,0x3F226799,0x3F74FA0B
    dd 0x3F710908,0x3F039C3D,0xBE164083,0xBF3DAEF9,0xBF7FB10F,0xBF4D9F02,0xBE78CFCC,0x3EDAE880
    dd 0x3F676BD8,0x3F7853F8,0x3F187FC0,0xBD48FB30,0xBF2BEB4A,0xBF7D3AAC,0xBF5B941A,0xBEAC7CD4
    dd 0x3EAC7CD4,0x3F5B941A,0x3F7D3AAC,0x3F2BEB4A,0x3D48FB30,0xBF187FC0,0xBF7853F8,0xBF676BD8
    dd 0xBEDAE880,0x3E78CFCC,0x3F4D9F02,0x3F7FB10F,0x3F3DAEF9,0x3E164083,0xBF039C3D,0xBF710908
    dd 0x3F6C835E,0x3EC3EF15,0xBEC3EF15,0xBF6C835E,0xBF6C835E,0xBEC3EF15,0x3EC3EF15,0x3F6C835E
    dd 0x3F6C835E,0x3EC3EF15,0xBEC3EF15,0xBF6C835E,0xBF6C835E,0xBEC3EF15,0x3EC3EF15,0x3F6C835E
    dd 0x3F6C835E,0x3EC3EF15,0xBEC3EF15,0xBF6C835E,0xBF6C835E,0xBEC3EF15,0x3EC3EF15,0x3F6C835E
    dd 0x3F6C835E,0x3EC3EF15,0xBEC3EF15,0xBF6C835E,0xBF6C835E,0xBEC3EF15,0x3EC3EF15,0x3F6C835E
    dd 0x3F676BD8,0x3E78CFCC,0xBF187FC0,0xBF7FB10F,0xBF2BEB4A,0x3E164083,0x3F5B941A,0x3F710908
    dd 0x3EAC7CD4,0xBF039C3D,0xBF7D3AAC,0xBF3DAEF9,0x3D48FB30,0x3F4D9F02,0x3F7853F8,0x3EDAE880
    dd 0xBEDAE880,0xBF7853F8,0xBF4D9F02,0xBD48FB30,0x3F3DAEF9,0x3F7D3AAC,0x3F039C3D,0xBEAC7CD4
    dd 0xBF710908,0xBF5B941A,0xBE164083,0x3F2BEB4A,0x3F7FB10F,0x3F187FC0,0xBE78CFCC,0xBF676BD8
    dd 0x3F61C598,0x3DC8BD36,0xBF45E403,0xBF74FA0B,0xBE94A031,0x3F226799,0x3F7EC46D,0x3EF15AEA
    dd 0xBEF15AEA,0xBF7EC46D,0xBF226799,0x3E94A031,0x3F74FA0B,0x3F45E403,0xBDC8BD36,0xBF61C598
    dd 0xBF61C598,0xBDC8BD36,0x3F45E403,0x3F74FA0B,0x3E94A031,0xBF226799,0xBF7EC46D,0xBEF15AEA
    dd 0x3EF15AEA,0x3F7EC46D,0x3F226799,0xBE94A031,0xBF74FA0B,0xBF45E403,0x3DC8BD36,0x3F61C598
    dd 0x3F5B941A,0xBD48FB30,0xBF676BD8,0xBF4D9F02,0x3E164083,0x3F710908,0x3F3DAEF9,0xBE78CFCC
    dd 0xBF7853F8,0xBF2BEB4A,0x3EAC7CD4,0x3F7D3AAC,0x3F187FC0,0xBEDAE880,0xBF7FB10F,0xBF039C3D
    dd 0x3F039C3D,0x3F7FB10F,0x3EDAE880,0xBF187FC0,0xBF7D3AAC,0xBEAC7CD4,0x3F2BEB4A,0x3F7853F8
    dd 0x3E78CFCC,0xBF3DAEF9,0xBF710908,0xBE164083,0x3F4D9F02,0x3F676BD8,0x3D48FB30,0xBF5B941A
    dd 0x3F54DB31,0xBE47C5C2,0xBF7B14BE,0xBF0E39DA,0x3F0E39DA,0x3F7B14BE,0x3E47C5C2,0xBF54DB31
    dd 0xBF54DB31,0x3E47C5C2,0x3F7B14BE,0x3F0E39DA,0xBF0E39DA,0xBF7B14BE,0xBE47C5C2,0x3F54DB31
    dd 0x3F54DB31,0xBE47C5C2,0xBF7B14BE,0xBF0E39DA,0x3F0E39DA,0x3F7B14BE,0x3E47C5C2,0xBF54DB31
    dd 0xBF54DB31,0x3E47C5C2,0x3F7B14BE,0x3F0E39DA,0xBF0E39DA,0xBF7B14BE,0xBE47C5C2,0x3F54DB31
    dd 0x3F4D9F02,0xBEAC7CD4,0xBF7FB10F,0xBE78CFCC,0x3F5B941A,0x3F3DAEF9,0xBEDAE880,0xBF7D3AAC
    dd 0xBE164083,0x3F676BD8,0x3F2BEB4A,0xBF039C3D,0xBF7853F8,0xBD48FB30,0x3F710908,0x3F187FC0
    dd 0xBF187FC0,0xBF710908,0x3D48FB30,0x3F7853F8,0x3F039C3D,0xBF2BEB4A,0xBF676BD8,0x3E164083
    dd 0x3F7D3AAC,0x3EDAE880,0xBF3DAEF9,0xBF5B941A,0x3E78CFCC,0x3F7FB10F,0x3EAC7CD4,0xBF4D9F02
    dd 0x3F45E403,0xBEF15AEA,0xBF74FA0B,0x3DC8BD36,0x3F7EC46D,0x3E94A031,0xBF61C598,0xBF226799
    dd 0x3F226799,0x3F61C598,0xBE94A031,0xBF7EC46D,0xBDC8BD36,0x3F74FA0B,0x3EF15AEA,0xBF45E403
    dd 0xBF45E403,0x3EF15AEA,0x3F74FA0B,0xBDC8BD36,0xBF7EC46D,0xBE94A031,0x3F61C598,0x3F226799
    dd 0xBF226799,0xBF61C598,0x3E94A031,0x3F7EC46D,0x3DC8BD36,0xBF74FA0B,0xBEF15AEA,0x3F45E403
    dd 0x3F3DAEF9,0xBF187FC0,0xBF5B941A,0x3EDAE880,0x3F710908,0xBE78CFCC,0xBF7D3AAC,0x3D48FB30
    dd 0x3F7FB10F,0x3E164083,0xBF7853F8,0xBEAC7CD4,0x3F676BD8,0x3F039C3D,0xBF4D9F02,0xBF2BEB4A
    dd 0x3F2BEB4A,0x3F4D9F02,0xBF039C3D,0xBF676BD8,0x3EAC7CD4,0x3F7853F8,0xBE164083,0xBF7FB10F
    dd 0xBD48FB30,0x3F7D3AAC,0x3E78CFCC,0xBF710908,0xBEDAE880,0x3F5B941A,0x3F187FC0,0xBF3DAEF9
    dd 0x3F3504F3,0xBF3504F3,0xBF3504F3,0x3F3504F3,0x3F3504F3,0xBF3504F3,0xBF3504F3,0x3F3504F3
    dd 0x3F3504F3,0xBF3504F3,0xBF3504F3,0x3F3504F3,0x3F3504F3,0xBF3504F3,0xBF3504F3,0x3F3504F3
    dd 0x3F3504F3,0xBF3504F3,0xBF3504F3,0x3F3504F3,0x3F3504F3,0xBF3504F3,0xBF3504F3,0x3F3504F3
    dd 0x3F3504F3,0xBF3504F3,0xBF3504F3,0x3F3504F3,0x3F3504F3,0xBF3504F3,0xBF3504F3,0x3F3504F3
    dd 0x3F2BEB4A,0xBF4D9F02,0xBF039C3D,0x3F676BD8,0x3EAC7CD4,0xBF7853F8,0xBE164083,0x3F7FB10F
    dd 0xBD48FB30,0xBF7D3AAC,0x3E78CFCC,0x3F710908,0xBEDAE880,0xBF5B941A,0x3F187FC0,0x3F3DAEF9
    dd 0xBF3DAEF9,0xBF187FC0,0x3F5B941A,0x3EDAE880,0xBF710908,0xBE78CFCC,0x3F7D3AAC,0x3D48FB30
    dd 0xBF7FB10F,0x3E164083,0x3F7853F8,0xBEAC7CD4,0xBF676BD8,0x3F039C3D,0x3F4D9F02,0xBF2BEB4A
    dd 0x3F226799,0xBF61C598,0xBE94A031,0x3F7EC46D,0xBDC8BD36,0xBF74FA0B,0x3EF15AEA,0x3F45E403
    dd 0xBF45E403,0xBEF15AEA,0x3F74FA0B,0x3DC8BD36,0xBF7EC46D,0x3E94A031,0x3F61C598,0xBF226799
    dd 0xBF226799,0x3F61C598,0x3E94A031,0xBF7EC46D,0x3DC8BD36,0x3F74FA0B,0xBEF15AEA,0xBF45E403
    dd 0x3F45E403,0x3EF15AEA,0xBF74FA0B,0xBDC8BD36,0x3F7EC46D,0xBE94A031,0xBF61C598,0x3F226799
    dd 0x3F187FC0,0xBF710908,0xBD48FB30,0x3F7853F8,0xBF039C3D,0xBF2BEB4A,0x3F676BD8,0x3E164083
    dd 0xBF7D3AAC,0x3EDAE880,0x3F3DAEF9,0xBF5B941A,0xBE78CFCC,0x3F7FB10F,0xBEAC7CD4,0xBF4D9F02
    dd 0x3F4D9F02,0x3EAC7CD4,0xBF7FB10F,0x3E78CFCC,0x3F5B941A,0xBF3DAEF9,0xBEDAE880,0x3F7D3AAC
    dd 0xBE164083,0xBF676BD8,0x3F2BEB4A,0x3F039C3D,0xBF7853F8,0x3D48FB30,0x3F710908,0xBF187FC0
    dd 0x3F0E39DA,0xBF7B14BE,0x3E47C5C2,0x3F54DB31,0xBF54DB31,0xBE47C5C2,0x3F7B14BE,0xBF0E39DA
    dd 0xBF0E39DA,0x3F7B14BE,0xBE47C5C2,0xBF54DB31,0x3F54DB31,0x3E47C5C2,0xBF7B14BE,0x3F0E39DA
    dd 0x3F0E39DA,0xBF7B14BE,0x3E47C5C2,0x3F54DB31,0xBF54DB31,0xBE47C5C2,0x3F7B14BE,0xBF0E39DA
    dd 0xBF0E39DA,0x3F7B14BE,0xBE47C5C2,0xBF54DB31,0x3F54DB31,0x3E47C5C2,0xBF7B14BE,0x3F0E39DA
    dd 0x3F039C3D,0xBF7FB10F,0x3EDAE880,0x3F187FC0,0xBF7D3AAC,0x3EAC7CD4,0x3F2BEB4A,0xBF7853F8
    dd 0x3E78CFCC,0x3F3DAEF9,0xBF710908,0x3E164083,0x3F4D9F02,0xBF676BD8,0x3D48FB30,0x3F5B941A
    dd 0xBF5B941A,0xBD48FB30,0x3F676BD8,0xBF4D9F02,0xBE164083,0x3F710908,0xBF3DAEF9,0xBE78CFCC
    dd 0x3F7853F8,0xBF2BEB4A,0xBEAC7CD4,0x3F7D3AAC,0xBF187FC0,0xBEDAE880,0x3F7FB10F,0xBF039C3D
    dd 0x3EF15AEA,0xBF7EC46D,0x3F226799,0x3E94A031,0xBF74FA0B,0x3F45E403,0x3DC8BD36,0xBF61C598
    dd 0x3F61C598,0xBDC8BD36,0xBF45E403,0x3F74FA0B,0xBE94A031,0xBF226799,0x3F7EC46D,0xBEF15AEA
    dd 0xBEF15AEA,0x3F7EC46D,0xBF226799,0xBE94A031,0x3F74FA0B,0xBF45E403,0xBDC8BD36,0x3F61C598
    dd 0xBF61C598,0x3DC8BD36,0x3F45E403,0xBF74FA0B,0x3E94A031,0x3F226799,0xBF7EC46D,0x3EF15AEA
    dd 0x3EDAE880,0xBF7853F8,0x3F4D9F02,0xBD48FB30,0xBF3DAEF9,0x3F7D3AAC,0xBF039C3D,0xBEAC7CD4
    dd 0x3F710908,0xBF5B941A,0x3E164083,0x3F2BEB4A,0xBF7FB10F,0x3F187FC0,0x3E78CFCC,0xBF676BD8
    dd 0x3F676BD8,0xBE78CFCC,0xBF187FC0,0x3F7FB10F,0xBF2BEB4A,0xBE164083,0x3F5B941A,0xBF710908
    dd 0x3EAC7CD4,0x3F039C3D,0xBF7D3AAC,0x3F3DAEF9,0x3D48FB30,0xBF4D9F02,0x3F7853F8,0xBEDAE880
    dd 0x3EC3EF15,0xBF6C835E,0x3F6C835E,0xBEC3EF15,0xBEC3EF15,0x3F6C835E,0xBF6C835E,0x3EC3EF15
    dd 0x3EC3EF15,0xBF6C835E,0x3F6C835E,0xBEC3EF15,0xBEC3EF15,0x3F6C835E,0xBF6C835E,0x3EC3EF15
    dd 0x3EC3EF15,0xBF6C835E,0x3F6C835E,0xBEC3EF15,0xBEC3EF15,0x3F6C835E,0xBF6C835E,0x3EC3EF15
    dd 0x3EC3EF15,0xBF6C835E,0x3F6C835E,0xBEC3EF15,0xBEC3EF15,0x3F6C835E,0xBF6C835E,0x3EC3EF15
    dd 0x3EAC7CD4,0xBF5B941A,0x3F7D3AAC,0xBF2BEB4A,0x3D48FB30,0x3F187FC0,0xBF7853F8,0x3F676BD8
    dd 0xBEDAE880,0xBE78CFCC,0x3F4D9F02,0xBF7FB10F,0x3F3DAEF9,0xBE164083,0xBF039C3D,0x3F710908
    dd 0xBF710908,0x3F039C3D,0x3E164083,0xBF3DAEF9,0x3F7FB10F,0xBF4D9F02,0x3E78CFCC,0x3EDAE880
    dd 0xBF676BD8,0x3F7853F8,0xBF187FC0,0xBD48FB30,0x3F2BEB4A,0xBF7D3AAC,0x3F5B941A,0xBEAC7CD4
    dd 0x3E94A031,0xBF45E403,0x3F7EC46D,0xBF61C598,0x3EF15AEA,0x3DC8BD36,0xBF226799,0x3F74FA0B
    dd 0xBF74FA0B,0x3F226799,0xBDC8BD36,0xBEF15AEA,0x3F61C598,0xBF7EC46D,0x3F45E403,0xBE94A031
    dd 0xBE94A031,0x3F45E403,0xBF7EC46D,0x3F61C598,0xBEF15AEA,0xBDC8BD36,0x3F226799,0xBF74FA0B
    dd 0x3F74FA0B,0xBF226799,0x3DC8BD36,0x3EF15AEA,0xBF61C598,0x3F7EC46D,0xBF45E403,0x3E94A031
    dd 0x3E78CFCC,0xBF2BEB4A,0x3F710908,0xBF7D3AAC,0x3F4D9F02,0xBEDAE880,0xBD48FB30,0x3F039C3D
    dd 0xBF5B941A,0x3F7FB10F,0xBF676BD8,0x3F187FC0,0xBE164083,0xBEAC7CD4,0x3F3DAEF9,0xBF7853F8
    dd 0x3F7853F8,0xBF3DAEF9,0x3EAC7CD4,0x3E164083,0xBF187FC0,0x3F676BD8,0xBF7FB10F,0x3F5B941A
    dd 0xBF039C3D,0x3D48FB30,0x3EDAE880,0xBF4D9F02,0x3F7D3AAC,0xBF710908,0x3F2BEB4A,0xBE78CFCC
    dd 0x3E47C5C2,0xBF0E39DA,0x3F54DB31,0xBF7B14BE,0x3F7B14BE,0xBF54DB31,0x3F0E39DA,0xBE47C5C2
    dd 0xBE47C5C2,0x3F0E39DA,0xBF54DB31,0x3F7B14BE,0xBF7B14BE,0x3F54DB31,0xBF0E39DA,0x3E47C5C2
    dd 0x3E47C5C2,0xBF0E39DA,0x3F54DB31,0xBF7B14BE,0x3F7B14BE,0xBF54DB31,0x3F0E39DA,0xBE47C5C2
    dd 0xBE47C5C2,0x3F0E39DA,0xBF54DB31,0x3F7B14BE,0xBF7B14BE,0x3F54DB31,0xBF0E39DA,0x3E47C5C2
    dd 0x3E164083,0xBEDAE880,0x3F2BEB4A,0xBF5B941A,0x3F7853F8,0xBF7FB10F,0x3F710908,0xBF4D9F02
    dd 0x3F187FC0,0xBEAC7CD4,0x3D48FB30,0x3E78CFCC,0xBF039C3D,0x3F3DAEF9,0xBF676BD8,0x3F7D3AAC
    dd 0xBF7D3AAC,0x3F676BD8,0xBF3DAEF9,0x3F039C3D,0xBE78CFCC,0xBD48FB30,0x3EAC7CD4,0xBF187FC0
    dd 0x3F4D9F02,0xBF710908,0x3F7FB10F,0xBF7853F8,0x3F5B941A,0xBF2BEB4A,0x3EDAE880,0xBE164083
    dd 0x3DC8BD36,0xBE94A031,0x3EF15AEA,0xBF226799,0x3F45E403,0xBF61C598,0x3F74FA0B,0xBF7EC46D
    dd 0x3F7EC46D,0xBF74FA0B,0x3F61C598,0xBF45E403,0x3F226799,0xBEF15AEA,0x3E94A031,0xBDC8BD36
    dd 0xBDC8BD36,0x3E94A031,0xBEF15AEA,0x3F226799,0xBF45E403,0x3F61C598,0xBF74FA0B,0x3F7EC46D
    dd 0xBF7EC46D,0x3F74FA0B,0xBF61C598,0x3F45E403,0xBF226799,0x3EF15AEA,0xBE94A031,0x3DC8BD36
    dd 0x3D48FB30,0xBE164083,0x3E78CFCC,0xBEAC7CD4,0x3EDAE880,0xBF039C3D,0x3F187FC0,0xBF2BEB4A
    dd 0x3F3DAEF9,0xBF4D9F02,0x3F5B941A,0xBF676BD8,0x3F710908,0xBF7853F8,0x3F7D3AAC,0xBF7FB10F
    dd 0x3F7FB10F,0xBF7D3AAC,0x3F7853F8,0xBF710908,0x3F676BD8,0xBF5B941A,0x3F4D9F02,0xBF3DAEF9
    dd 0x3F2BEB4A,0xBF187FC0,0x3F039C3D,0xBEDAE880,0x3EAC7CD4,0xBE78CFCC,0x3E164083,0xBD48FB30
section .text
