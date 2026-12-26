; ============================================================================
; xcf.inc - decodeur GIMP XCF 100% assembleur maison, Haswell x86-64
; Aucun appel Windows, aucune librairie : fonction pure memoire -> BGRA.
; ABI commune : rcx=buf, rdx=len, r8d=thumb ignore, r9=info.
; Retour 1 ok, 0 echec (detail 76|etape<<8), 2 outCap, 3 workCap,
; 4 variante non supportee (raison 7, voie G).
;
; Couverture :
; - versions "file" (v0) a v012+ ; pointeurs 32 bits avant v11,
;   64 bits a partir de v11 ; precision lue a partir de v4
;   (table moderne >=v7, variantes v4/v5-6).
; - calques RGB/RGBA/gris/gris+alpha/indexe/indexe+alpha, palette
;   PROP_COLORMAP, offsets, visibilite, opacite entiere et flottante,
;   masque de calque si PROP_APPLY_MASK, hierarchie niveau 0,
;   tuiles 64x64, pointeur tuile nul = tuile vide.
; - compression tuiles : 0 aucune (pixels entrelaces), 1 RLE GIMP
;   (plans d'octets separes, canal par canal, octets BE dans le
;   canal) ; 2 zlib RFC1950 par tuile, 3 fractal refuse (retour 4).
; - precisions : u8/u16/u32 (octet de poids fort), half/float/double
;   (clamp 0..1, *255+0,5, NaN=0). Valeurs stockees converties
;   telles quelles (pas de re-encodage gamma pour les precisions
;   lineaires).
; - composite : calques visibles de bas en haut (liste fichier =
;   haut vers bas, parcourue a l'envers), alpha-over normal en
;   premultiplie entier 8 bits, de-premultiplication finale.
;   Modes de fusion autres que normal approximes en normal,
;   opacite/visibilite de groupe ignorees (calques feuilles
;   composes dans l'ordre), effets de calque v12 ignores.
; - bornes : canvas <= 64 Mpx, <= 512 calques, toute lecture bornee
;   par len, budget dur commun (detail 33 si depasse).
; work : table calques 4096 o + tuile 64*64*32 + masque 64*64*8.
; ============================================================================

%define XCF_WORKNEED 176128
%define XCF_TILEOFF 8192
%define XCF_MASKOFF 139264
%define XCF_ZRAW 176128
%define XCF_ZHUFF 307200
%define XCF_ZWORK 311296

; Macros locales (prefixe XCFM pour ne pas polluer)
; XCFM_U32BE dest32, posReg : dest = u32 BE a buf+posReg (pos verifie avant)
%macro XCFM_U32BE 2
    mov r10,[rbp-8]
    mov %1,[r10+%2]
    bswap %1
%endmacro

; XcfReadPtr : rsi=pos -> rax=pointeur lu, rsi avance ; CF=1 si hors bornes
; Utilise rbp cadre appelant. Preserve rbx,r12-r15.
XcfReadPtr:
    cmp qword [rbp-64],0
    jne .p64
    lea rax,[rsi+4]
    cmp rax,[rbp-16]
    ja .bad
    mov rax,[rbp-8]
    mov eax,[rax+rsi]
    bswap eax
    add rsi,4
    clc
    ret
.p64:
    lea rax,[rsi+8]
    cmp rax,[rbp-16]
    ja .bad
    mov rax,[rbp-8]
    mov rax,[rax+rsi]
    bswap rax
    add rsi,8
    clc
    ret
.bad:
    stc
    ret

; XcfSampleU8 : ecx=canal, edx=index pixel dans tuile, r8=base plans,
; r9d=bytesPerChan, [rbp-400]=pixels tuile, [rbp-408]=precisionKind
; kind 0 int, 1 half, 2 float, 3 double. -> eax 0..255.
; Preserve rbx,rsi,rdi,r12-r15.
XcfSampleU8:
    push rbx
    mov eax,ecx
    imul eax,r9d            ; premier plan du canal
    imul rax,[rbp-400]
    lea rbx,[r8+rax]
    add rbx,rdx             ; octet de poids fort
    cmp qword [rbp-408],0
    jne .fp
    movzx eax,byte [rbx]
    pop rbx
    ret
.fp:
    cmp qword [rbp-408],1
    je .half
    cmp qword [rbp-408],2
    je .float
    ; double : 8 octets BE depuis plans successifs
    xor eax,eax
    mov ecx,8
.dloop:
    shl rax,8
    movzx edx,byte [rbx]
    or rax,rdx
    add rbx,[rbp-400]
    dec ecx
    jnz .dloop
    movq xmm0,rax
    cvtsd2ss xmm0,xmm0
    jmp .conv
.float:
    xor eax,eax
    mov ecx,4
.floop:
    shl eax,8
    movzx edx,byte [rbx]
    or eax,edx
    add rbx,[rbp-400]
    dec ecx
    jnz .floop
    movd xmm0,eax
    jmp .conv
.half:
    movzx eax,byte [rbx]
    shl eax,8
    add rbx,[rbp-400]
    movzx edx,byte [rbx]
    or eax,edx
    movd xmm0,eax
    vcvtph2ps xmm0,xmm0
.conv:
    pxor xmm1,xmm1
    maxss xmm0,xmm1         ; NaN -> 0 (2e operande)
    movss xmm1,[XcfOne]
    minss xmm0,xmm1
    mulss xmm0,[Xcf255]
    addss xmm0,[XcfHalf]
    cvttss2si eax,xmm0
    pop rbx
    ret

section .rdata
align 4
XcfOne: dd 1.0
Xcf255: dd 255.0
XcfHalf: dd 0.5
section .text

; XcfDecodeTile : [rbp-272]=ptr tuile (0=vide), [rbp-256]=tw,
; [rbp-264]=th, [rbp-416]=bpp tuile, rdi=dest plans.
; -> eax 1 ok / 0 echec. Preserve rbx,r12-r15 (rsi/rdi modifies).
XcfDecodeTile:
    push rbx
    push r12
    push r13
    push r14
    push r15
    mov rax,[rbp-256]
    imul rax,[rbp-264]
    mov [rbp-400],rax       ; pixels tuile
    cmp qword [rbp-72],2
    je .zlib
    cmp qword [rbp-272],0
    je .zero
    cmp qword [rbp-72],1
    je .rle
    cmp qword [rbp-72],0
    jne .fail
    ; brut entrelace : src = buf+ptr, besoin pixels*bpp octets
    mov rax,[rbp-400]
    imul rax,[rbp-416]
    add rax,[rbp-272]
    cmp rax,[rbp-16]
    ja .fail
    mov rsi,[rbp-8]
    add rsi,[rbp-272]       ; src
    jmp .deinterleave
.zlib:
    ; rsi still points to following tile pointer. Exact length when
    ; a next tile exists; otherwise decode one bounded zlib member.
    cmp qword [rbp-272],0
    je .fail
    call XcfReadPtr
    jc .fail
    mov r14,rax
    mov rcx,[rbp-320]
    imul rcx,[rbp-328]
    dec rcx
    cmp [rbp-296],rcx
    je .zlast
    cmp r14,[rbp-272]
    jbe .fail
    cmp r14,[rbp-16]
    ja .fail
    jmp .zbound
.zlast:
    test r14,r14
    jnz .fail
.zbound:
    mov r15,[rbp-400]
    imul r15,[rbp-416]
    test r15,r15
    jz .fail
    cmp r15,131072
    ja .fail
    ; source bound 1.5 x raw bytes + 64, at most file/next pointer.
    mov rdx,r15
    shr rdx,1
    lea rdx,[rdx+r15+64]
    mov rax,[rbp-16]
    test r14,r14
    cmovnz rax,r14
    sub rax,[rbp-272]
    cmp rax,rdx
    jbe .zlen
    test r14,r14
    jnz .fail
    mov rax,rdx
.zlen:
    mov r14,rax
    cmp r14,6
    jb .fail
    mov rcx,[rbp-24]
    lea rdx,[r14+r15]
    call BudgetCharge
    test eax,eax
    jz .fail
    ; Work ranges disjoint from tile/mask plans and layer table.
    mov rbx,[rbp-24]
    mov rax,[rbp-104]
    lea r8,[rax+XCF_ZRAW]
    lea rax,[rax+XCF_ZHUFF]
    mov [rbx+INF_WORKPTR],rax
    mov rcx,[rbp-8]
    add rcx,[rbp-272]
    mov rdx,r14
    mov r9,r15
    push rdi
    sub rsp,40
    mov [rsp+32],rbx
    call PspInflateStrictZlibMember
    add rsp,40
    pop rdi
    mov rcx,[rbp-104]
    mov [rbx+INF_WORKPTR],rcx
    test eax,eax
    jz .fail
    mov rax,[rbp-320]
    imul rax,[rbp-328]
    dec rax
    cmp rax,[rbp-296]
    je .zdecoded
    cmp rdx,r14 ; non-final tiles contiguous
    jne .fail
.zdecoded:
    lea rsi,[rcx+XCF_ZRAW]
.deinterleave:
    xor r12,r12             ; pixel i
.rawpix:
    cmp r12,[rbp-400]
    jae .ok
    xor r13,r13             ; plan p
.rawplane:
    cmp r13,[rbp-416]
    jae .rawnext
    mov rax,r13
    imul rax,[rbp-400]
    lea rax,[rdi+rax]
    movzx edx,byte [rsi]
    mov [rax+r12],dl
    inc rsi
    inc r13
    jmp .rawplane
.rawnext:
    inc r12
    jmp .rawpix
.zero:
    mov rax,[rbp-400]
    imul rax,[rbp-416]
    mov rcx,rax
    xor eax,eax
    push rdi
    rep stosb
    pop rdi
    jmp .ok
.rle:
    mov rsi,[rbp-8]
    add rsi,[rbp-272]       ; src courant (pointeur absolu)
    mov r15,[rbp-8]
    add r15,[rbp-16]        ; fin fichier
    xor r12,r12             ; plan
.rleplane:
    cmp r12,[rbp-416]
    jae .ok
    mov rax,r12
    imul rax,[rbp-400]
    lea r13,[rdi+rax]       ; dest plan
    xor r14,r14             ; produits dans le plan
.rleloop:
    cmp r14,[rbp-400]
    jae .rlenext
    cmp rsi,r15
    jae .fail
    movzx eax,byte [rsi]
    inc rsi
    cmp eax,127
    jb .shortrun
    je .longrun
    cmp eax,128
    je .longlit
    ; 129..255 : litteral court 256-op
    mov ecx,256
    sub ecx,eax
    jmp .lit
.shortrun:
    lea ecx,[rax+1]
    jmp .run
.longrun:
    lea rax,[rsi+2]
    cmp rax,r15
    ja .fail
    movzx ecx,byte [rsi]
    shl ecx,8
    movzx eax,byte [rsi+1]
    or ecx,eax
    add rsi,2
.run:
    cmp rsi,r15
    jae .fail
    movzx eax,byte [rsi]
    inc rsi
    ; ecx copies de al, borne au reste du plan
    mov rdx,[rbp-400]
    sub rdx,r14
    cmp rcx,rdx
    ja .fail
    add r14,rcx
    push rdi
    lea rdi,[r13+r14]
    sub rdi,rcx
    rep stosb
    pop rdi
    jmp .rleloop
.longlit:
    lea rax,[rsi+2]
    cmp rax,r15
    ja .fail
    movzx ecx,byte [rsi]
    shl ecx,8
    movzx eax,byte [rsi+1]
    or ecx,eax
    add rsi,2
.lit:
    mov rdx,[rbp-400]
    sub rdx,r14
    cmp rcx,rdx
    ja .fail
    lea rax,[rsi+rcx]
    cmp rax,r15
    ja .fail
    add r14,rcx
    push rdi
    lea rdi,[r13+r14]
    sub rdi,rcx
    push rcx
    rep movsb
    pop rcx
    pop rdi
    jmp .rleloop
.rlenext:
    inc r12
    jmp .rleplane
.ok:
    mov eax,1
    jmp .out
.fail:
    xor eax,eax
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    ret

; DecodeXcfNative(rcx=buf, rdx=len, r8d=thumb, r9=info) -> eax
; Locaux : -8 buf -16 len -24 info -32 W -40 H -48 typeImage
; -56 precision -64 ptr64 -72 compression -80 paletteOff -88 paletteN
; -96 nbCalques -104 work -112 out -120 idxCalque -128 ptrCalque
; -136 lW -144 lH -152 typeCalque -160 canaux -168 bpp -176 bytesChan
; -184 opacite -192 visible -200 offX -208 offY -216 hierarchie
; -224 masque -232 applyMask -240 tuileX -248 tuileY -256 tw -264 th
; -272 ptrTuile -280 pos -288 etape -296 tmp -304 tmp2 -312 niveauPtr
; -320 tuilesX -328 tuilesY -336 masqueBpp -344 masqueHier -352 r
; -360 g -368 b -376 a -384 sa -392 invSa -400 pixelsTuile
; -408 precisionKind -416 bppTuile -424 ptrTuileMasque -432 iterProps
DecodeXcfNative:
    push rbp
    mov rbp,rsp
    sub rsp,512
    push rbx
    push rdi
    push rsi
    push r12
    push r13
    push r14
    push r15
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r9
    mov qword [rbp-288],1
    mov rcx,r9
    call BudgetInit
    mov rax,[rbp-24]
    mov dword [rax+INF_DETAIL],76
    mov dword [rax+INF_FMT],'G'
    mov dword [rax+INF_SCALE],1
    cmp qword [rbp-16],26
    jb .fail
    mov rax,[rbp-8]
    cmp dword [rax],'gimp'
    jne .fail
    cmp dword [rax+4],' xcf'
    jne .fail
    cmp byte [rax+8],' '
    jne .fail
    ; version : "file\0" ou "vNNN\0" a +9
    xor r12,r12             ; version numerique
    cmp dword [rax+9],'file'
    je .verok
    cmp byte [rax+9],'v'
    jne .fail
    movzx eax,byte [rax+10]
    sub eax,'0'
    cmp eax,9
    ja .fail
    imul eax,eax,100
    mov r12d,eax
    mov rax,[rbp-8]
    movzx eax,byte [rax+11]
    sub eax,'0'
    cmp eax,9
    ja .fail
    imul eax,eax,10
    add r12d,eax
    mov rax,[rbp-8]
    movzx eax,byte [rax+12]
    sub eax,'0'
    cmp eax,9
    ja .fail
    add r12d,eax
.verok:
    mov rax,[rbp-8]
    cmp byte [rax+13],0
    jne .fail
    mov qword [rbp-64],0
    cmp r12,11
    jb .ptr32
    mov qword [rbp-64],1
.ptr32:
    mov rsi,14
    XCFM_U32BE eax,rsi
    mov [rbp-32],rax
    add rsi,4
    XCFM_U32BE eax,rsi
    mov [rbp-40],rax
    add rsi,4
    XCFM_U32BE eax,rsi
    mov [rbp-48],rax
    add rsi,4
    mov qword [rbp-56],150  ; u8 gamma par defaut avant v4
    mov [rbp-440],r12       ; version XCF
    cmp r12,4
    jb .noprec
    cmp qword [rbp-16],30
    jb .fail
    XCFM_U32BE eax,rsi
    mov [rbp-56],rax
    add rsi,4
.noprec:
    cmp qword [rbp-32],0
    je .fail
    cmp qword [rbp-40],0
    je .fail
    cmp qword [rbp-32],65536
    ja .fail
    cmp qword [rbp-40],65536
    ja .fail
    mov rax,[rbp-32]
    imul rax,[rbp-40]
    cmp rax,67108864
    ja .fail
    mov rcx,[rbp-24]
    mov eax,[rbp-32]
    mov [rcx+INF_SRCW],eax
    mov [rcx+INF_OUTW],eax
    mov eax,[rbp-40]
    mov [rcx+INF_SRCH],eax
    mov [rcx+INF_OUTH],eax
    ; precision -> bytesChan/kind (table GIMP >=7 ; variantes v4/v5-6)
    mov rax,[rbp-56]
    cmp qword [rbp-440],7
    jae .prec_modern
    cmp qword [rbp-440],4
    je .prec_v4
    ; v5/6 : entiers comme moderne, float 400/450 half, 500/550 float32
    cmp rax,400
    je .prec_half
    cmp rax,450
    je .prec_half
    cmp rax,500
    je .prec_float
    cmp rax,550
    je .prec_float
    jmp .prec_int
.prec_v4:
    cmp rax,0
    je .prec_u8
    cmp rax,1
    je .prec_u16
    cmp rax,2
    je .prec_u32
    cmp rax,3
    je .prec_half
    cmp rax,4
    je .prec_float
    jmp .unsupported
.prec_modern:
    cmp rax,500
    je .prec_half
    cmp rax,550
    je .prec_half
    cmp rax,600
    je .prec_float
    cmp rax,650
    je .prec_float
    cmp rax,700
    je .prec_double
    cmp rax,750
    je .prec_double
.prec_int:
    cmp rax,100
    je .prec_u8
    cmp rax,150
    je .prec_u8
    cmp rax,200
    je .prec_u16
    cmp rax,250
    je .prec_u16
    cmp rax,300
    je .prec_u32
    cmp rax,350
    je .prec_u32
    jmp .unsupported
.prec_u8:
    mov qword [rbp-176],1
    mov qword [rbp-408],0
    jmp .precdone
.prec_u16:
    mov qword [rbp-176],2
    mov qword [rbp-408],0
    jmp .precdone
.prec_u32:
    mov qword [rbp-176],4
    mov qword [rbp-408],0
    jmp .precdone
.prec_half:
    mov qword [rbp-176],2
    mov qword [rbp-408],1
    jmp .precdone
.prec_float:
    mov qword [rbp-176],4
    mov qword [rbp-408],2
    jmp .precdone
.prec_double:
    mov qword [rbp-176],8
    mov qword [rbp-408],3
.precdone:
    ; outCap / workCap
    mov rax,[rbp-32]
    imul rax,[rbp-40]
    shl rax,2
    mov rcx,[rbp-24]
    cmp rax,[rcx+INF_OUTCAP]
    ja .outcap
    cmp qword [rcx+INF_WORKSIZE],XCF_WORKNEED
    jb .workcap
    mov rax,[rcx+INF_OUTPTR]
    mov [rbp-112],rax
    mov rax,[rcx+INF_WORKPTR]
    mov [rbp-104],rax
    ; defauts
    mov qword [rbp-72],1    ; RLE par defaut historique
    mov qword [rbp-80],0
    mov qword [rbp-88],0
    mov qword [rbp-288],2
    ; proprietes image a rsi
    mov qword [rbp-432],0
.imgprops:
    inc qword [rbp-432]
    cmp qword [rbp-432],4096
    ja .fail
    lea rax,[rsi+8]
    cmp rax,[rbp-16]
    ja .fail
    XCFM_U32BE r12d,rsi     ; type prop
    XCFM_U32BE r13d,rsi+4   ; longueur (rsi+4 via macro: pos reg+4 ok)
    lea rax,[rsi+8]
    add rax,r13
    cmp rax,[rbp-16]
    ja .fail
    cmp r12,0
    je .imgpropsdone
    cmp r12,17              ; PROP_COMPRESSION
    je .propcomp
    cmp r12,1               ; PROP_COLORMAP
    je .propmap
    jmp .imgpropnext
.propcomp:
    cmp r13,1
    jb .imgpropnext
    mov rax,[rbp-8]
    movzx eax,byte [rax+rsi+8]
    mov [rbp-72],rax
    jmp .imgpropnext
.propmap:
    cmp r13,4
    jb .imgpropnext
    lea rax,[rsi+8]
    XCFM_U32BE eax,rax
    mov [rbp-88],rax        ; nombre couleurs
    lea rax,[rsi+12]
    mov [rbp-80],rax        ; offset palette RGB
    ; borne palette
    mov rax,[rbp-88]
    lea rax,[rax+rax*2]
    add rax,[rbp-80]
    cmp rax,[rbp-16]
    ja .fail
.imgpropnext:
    lea rsi,[rsi+8]
    add rsi,r13
    jmp .imgprops
.imgpropsdone:
    add rsi,8
    cmp qword [rbp-72],2
    ja .unsupported         ; fractal
    jne .listlayers
    mov rcx,[rbp-24]
    cmp qword [rcx+INF_WORKSIZE],XCF_ZWORK
    jb .zworkcap
.listlayers:
    ; liste calques
    mov qword [rbp-288],3
    mov qword [rbp-96],0
.layerptrs:
    call XcfReadPtr
    jc .fail
    test rax,rax
    jz .layerptrsdone
    cmp rax,[rbp-16]
    jae .fail
    cmp qword [rbp-96],512
    jae .fail
    mov rcx,[rbp-104]
    mov rdx,[rbp-96]
    mov [rcx+rdx*8],rax
    inc qword [rbp-96]
    jmp .layerptrs
.layerptrsdone:
    ; canaux : sauter jusqu'a 0 (borne)
    mov qword [rbp-432],0
.chanptrs:
    inc qword [rbp-432]
    cmp qword [rbp-432],1024
    ja .fail
    call XcfReadPtr
    jc .fail
    test rax,rax
    jnz .chanptrs
    cmp qword [rbp-440],18
    jb .pathsdone
    mov qword [rbp-432],0
.pathptrs:
    inc qword [rbp-432]
    cmp qword [rbp-432],1024
    ja .fail
    call XcfReadPtr
    jc .fail
    test rax,rax
    jnz .pathptrs
.pathsdone:
    ; zero sortie (premultiplie transparent)
    mov rdi,[rbp-112]
    mov rax,[rbp-32]
    imul rax,[rbp-40]
    lea rcx,[rax*4]
    xor eax,eax
    rep stosb
    ; budget : pixels canvas * (calques+1)
    mov rcx,[rbp-24]
    mov rdx,[rbp-32]
    imul rdx,[rbp-40]
    mov rax,[rbp-96]
    inc rax
    imul rdx,rax
    call BudgetCharge
    test eax,eax
    jz .budgetfail
    ; calques bas -> haut : index decroissant
    mov rax,[rbp-96]
    mov [rbp-120],rax
.layerloop:
    cmp qword [rbp-120],0
    je .finish
    dec qword [rbp-120]
    mov rcx,[rbp-104]
    mov rdx,[rbp-120]
    mov rax,[rcx+rdx*8]
    mov [rbp-128],rax
    mov qword [rbp-288],4
    ; en-tete calque : w,h,type,longueur nom, nom
    mov rsi,[rbp-128]
    lea rax,[rsi+16]
    cmp rax,[rbp-16]
    ja .fail
    XCFM_U32BE eax,rsi
    mov [rbp-136],rax
    lea rax,[rsi+4]
    XCFM_U32BE eax,rax
    mov [rbp-144],rax
    lea rax,[rsi+8]
    XCFM_U32BE eax,rax
    mov [rbp-152],rax
    lea rax,[rsi+12]
    XCFM_U32BE eax,rax      ; longueur nom
    lea rsi,[rsi+16]
    add rsi,rax
    cmp rsi,[rbp-16]
    ja .fail
    cmp qword [rbp-136],65536
    ja .fail
    cmp qword [rbp-144],65536
    ja .fail
    mov rax,[rbp-136]
    imul rax,[rbp-144]
    cmp rax,67108864
    ja .fail
    ; canaux selon type
    mov rax,[rbp-152]
    cmp rax,0
    je .ch3
    cmp rax,1
    je .ch4
    cmp rax,2
    je .ch1
    cmp rax,3
    je .ch2
    cmp rax,4
    je .ch1
    cmp rax,5
    je .ch2
    jmp .unsupported
.ch3:
    mov qword [rbp-160],3
    jmp .chdone
.ch4:
    mov qword [rbp-160],4
    jmp .chdone
.ch1:
    mov qword [rbp-160],1
    jmp .chdone
.ch2:
    mov qword [rbp-160],2
.chdone:
    mov rax,[rbp-160]
    imul rax,[rbp-176]
    mov [rbp-168],rax       ; bpp attendu
    ; defauts calque
    mov qword [rbp-184],255
    mov qword [rbp-192],1
    mov qword [rbp-200],0
    mov qword [rbp-208],0
    mov qword [rbp-232],1
    mov qword [rbp-432],0
.layerprops:
    inc qword [rbp-432]
    cmp qword [rbp-432],4096
    ja .fail
    lea rax,[rsi+8]
    cmp rax,[rbp-16]
    ja .fail
    XCFM_U32BE r12d,rsi
    lea rax,[rsi+4]
    XCFM_U32BE r13d,rax
    lea rax,[rsi+8]
    add rax,r13
    cmp rax,[rbp-16]
    ja .fail
    cmp r12,0
    je .layerpropsdone
    cmp r12,6               ; PROP_OPACITY u32
    je .lp_opacity
    cmp r12,33              ; PROP_FLOAT_OPACITY f32 BE
    je .lp_fopacity
    cmp r12,8               ; PROP_VISIBLE u32
    je .lp_visible
    cmp r12,15              ; PROP_OFFSETS 2 x i32
    je .lp_offsets
    cmp r12,11              ; PROP_APPLY_MASK u32
    je .lp_applymask
    jmp .lpnext
.lp_opacity:
    cmp r13,4
    jb .lpnext
    lea rax,[rsi+8]
    XCFM_U32BE eax,rax
    cmp eax,255
    jbe .lp_opok
    mov eax,255
.lp_opok:
    mov [rbp-184],rax
    jmp .lpnext
.lp_fopacity:
    cmp r13,4
    jb .lpnext
    lea rax,[rsi+8]
    XCFM_U32BE eax,rax
    movd xmm0,eax
    pxor xmm1,xmm1
    maxss xmm0,xmm1
    movss xmm1,[XcfOne]
    minss xmm0,xmm1
    mulss xmm0,[Xcf255]
    addss xmm0,[XcfHalf]
    cvttss2si eax,xmm0
    mov [rbp-184],rax
    jmp .lpnext
.lp_visible:
    cmp r13,4
    jb .lpnext
    lea rax,[rsi+8]
    XCFM_U32BE eax,rax
    mov [rbp-192],rax
    jmp .lpnext
.lp_offsets:
    cmp r13,8
    jb .lpnext
    lea rax,[rsi+8]
    XCFM_U32BE eax,rax
    movsxd rax,eax
    mov [rbp-200],rax
    lea rax,[rsi+12]
    XCFM_U32BE eax,rax
    movsxd rax,eax
    mov [rbp-208],rax
    jmp .lpnext
.lp_applymask:
    cmp r13,4
    jb .lpnext
    lea rax,[rsi+8]
    XCFM_U32BE eax,rax
    mov [rbp-232],rax
.lpnext:
    lea rsi,[rsi+8]
    add rsi,r13
    jmp .layerprops
.layerpropsdone:
    add rsi,8
    call XcfReadPtr
    jc .fail
    mov [rbp-216],rax       ; hierarchie
    call XcfReadPtr
    jc .fail
    mov [rbp-224],rax       ; masque
    cmp qword [rbp-192],0
    je .layerloop           ; invisible
    cmp qword [rbp-184],0
    je .layerloop
    cmp qword [rbp-216],0
    je .layerloop           ; groupe sans pixels
    cmp qword [rbp-136],0
    je .layerloop
    cmp qword [rbp-144],0
    je .layerloop
    ; hierarchie calque
    mov qword [rbp-288],5
    mov rsi,[rbp-216]
    lea rax,[rsi+12]
    cmp rax,[rbp-16]
    ja .fail
    lea rax,[rsi+8]
    XCFM_U32BE eax,rax      ; bpp hierarchie
    cmp rax,[rbp-168]
    jne .fail
    lea rsi,[rsi+12]
    call XcfReadPtr         ; niveau 0
    jc .fail
    test rax,rax
    jz .layerloop
    cmp rax,[rbp-16]
    jae .fail
    mov [rbp-312],rax
    ; masque hierarchie (si apply et present)
    mov qword [rbp-344],0
    mov qword [rbp-336],0
    cmp qword [rbp-224],0
    je .maskdone
    cmp qword [rbp-232],0
    je .maskdone
    mov rsi,[rbp-224]
    lea rax,[rsi+16]
    cmp rax,[rbp-16]
    ja .maskdone
    ; en-tete canal masque : w,h,nom... proprietes puis hierarchie
    lea rax,[rsi+8]
    XCFM_U32BE eax,rax      ; longueur nom
    lea rsi,[rsi+12]
    add rsi,rax
    cmp rsi,[rbp-16]
    ja .maskdone
    mov qword [rbp-432],0
.maskprops:
    inc qword [rbp-432]
    cmp qword [rbp-432],4096
    ja .maskdone
    lea rax,[rsi+8]
    cmp rax,[rbp-16]
    ja .maskdone
    XCFM_U32BE r12d,rsi
    lea rax,[rsi+4]
    XCFM_U32BE r13d,rax
    lea rax,[rsi+8]
    add rax,r13
    cmp rax,[rbp-16]
    ja .maskdone
    lea rsi,[rsi+8]
    add rsi,r13
    cmp r12,0
    jne .maskprops
    call XcfReadPtr
    jc .maskdone
    test rax,rax
    jz .maskdone
    cmp rax,[rbp-16]
    jae .maskdone
    mov rsi,rax
    lea rax,[rsi+12]
    cmp rax,[rbp-16]
    ja .maskdone
    lea rax,[rsi+8]
    XCFM_U32BE eax,rax
    mov [rbp-336],rax       ; bpp masque (= bytesChan attendu)
    cmp rax,[rbp-176]
    jne .maskbad
    lea rsi,[rsi+12]
    call XcfReadPtr
    jc .maskdone
    test rax,rax
    jz .maskdone
    cmp rax,[rbp-16]
    jae .maskdone
    mov [rbp-344],rax       ; niveau masque
    jmp .maskdone
.maskbad:
    mov qword [rbp-344],0
.maskdone:
    ; tuiles
    mov rax,[rbp-136]
    add rax,63
    shr rax,6
    mov [rbp-320],rax
    mov rax,[rbp-144]
    add rax,63
    shr rax,6
    mov [rbp-328],rax
    mov qword [rbp-248],0
.tileY:
    mov rax,[rbp-248]
    cmp rax,[rbp-328]
    jae .layerloop
    mov qword [rbp-240],0
.tileX:
    mov rax,[rbp-240]
    cmp rax,[rbp-320]
    jae .tileYnext
    ; dimensions tuile
    mov rax,[rbp-240]
    shl rax,6
    mov rcx,[rbp-136]
    sub rcx,rax
    cmp rcx,64
    jbe .twok
    mov rcx,64
.twok:
    mov [rbp-256],rcx
    mov rax,[rbp-248]
    shl rax,6
    mov rcx,[rbp-144]
    sub rcx,rax
    cmp rcx,64
    jbe .thok
    mov rcx,64
.thok:
    mov [rbp-264],rcx
    ; pointeur tuile niveau : +8 (w,h) + index*ptrsize
    mov rax,[rbp-248]
    imul rax,[rbp-320]
    add rax,[rbp-240]       ; index tuile
    mov [rbp-296],rax
    mov rsi,[rbp-312]
    add rsi,8
    cmp qword [rbp-64],0
    je .tptr32
    lea rsi,[rsi+rax*8]
    jmp .tptrread
.tptr32:
    lea rsi,[rsi+rax*4]
.tptrread:
    call XcfReadPtr
    jc .fail
    cmp rax,[rbp-16]
    jae .tileemptychk
    mov [rbp-272],rax
    jmp .tiledecode
.tileemptychk:
    test rax,rax
    jnz .fail
    mov qword [rbp-272],0
.tiledecode:
    mov rax,[rbp-168]
    mov [rbp-416],rax
    mov rdi,[rbp-104]
    add rdi,XCF_TILEOFF
    call XcfDecodeTile
    test eax,eax
    jz .fail
    ; masque tuile
    cmp qword [rbp-344],0
    je .composite
    mov rax,[rbp-296]
    mov rsi,[rbp-344]
    add rsi,8
    cmp qword [rbp-64],0
    je .mptr32
    lea rsi,[rsi+rax*8]
    jmp .mptrread
.mptr32:
    lea rsi,[rsi+rax*4]
.mptrread:
    call XcfReadPtr
    jc .fail
    cmp rax,[rbp-16]
    jae .maskemptychk
    mov [rbp-272],rax
    jmp .maskdecode
.maskemptychk:
    test rax,rax
    jnz .fail
    mov qword [rbp-272],0
.maskdecode:
    mov rax,[rbp-336]
    mov [rbp-416],rax
    mov rdi,[rbp-104]
    add rdi,XCF_MASKOFF
    call XcfDecodeTile
    test eax,eax
    jz .fail
    ; restaurer pixelsTuile (meme tw/th)
.composite:
    mov qword [rbp-288],6
    xor r14,r14             ; ty dans tuile
.compy:
    cmp r14,[rbp-264]
    jae .tileXnext
    mov rax,[rbp-248]
    shl rax,6
    add rax,r14
    add rax,[rbp-208]       ; y canvas
    cmp rax,0
    jl .compynext
    cmp rax,[rbp-40]
    jae .compynext
    mov [rbp-304],rax       ; y canvas
    xor r15,r15             ; tx
.compx:
    cmp r15,[rbp-256]
    jae .compynext
    mov rax,[rbp-240]
    shl rax,6
    add rax,r15
    add rax,[rbp-200]       ; x canvas
    cmp rax,0
    jl .compxnext
    cmp rax,[rbp-32]
    jae .compxnext
    ; index pixel tuile edx = ty*tw+tx ; garder x canvas en rbx
    mov rbx,rax
    mov rax,r14
    imul rax,[rbp-256]
    add rax,r15
    mov [rbp-296],rax       ; index (reutilise)
    ; couleurs selon type
    mov rax,[rbp-152]
    cmp rax,2
    je .gray
    cmp rax,3
    je .gray
    cmp rax,4
    je .indexed
    cmp rax,5
    je .indexed
    ; RGB(A)
    mov ecx,0
    call .sample
    mov [rbp-352],rax
    mov ecx,1
    call .sample
    mov [rbp-360],rax
    mov ecx,2
    call .sample
    mov [rbp-368],rax
    cmp qword [rbp-152],1
    je .alpha3
    mov qword [rbp-376],255
    jmp .havecolor
.alpha3:
    mov ecx,3
    call .sample
    mov [rbp-376],rax
    jmp .havecolor
.gray:
    mov ecx,0
    call .sample
    mov [rbp-352],rax
    mov [rbp-360],rax
    mov [rbp-368],rax
    cmp qword [rbp-152],3
    je .alpha1
    mov qword [rbp-376],255
    jmp .havecolor
.alpha1:
    mov ecx,1
    call .sample
    mov [rbp-376],rax
    jmp .havecolor
.indexed:
    mov ecx,0
    call .sample            ; index u8 (precision u8 attendue)
    cmp rax,[rbp-88]
    jae .idxblack
    lea rax,[rax+rax*2]
    add rax,[rbp-80]
    mov rcx,[rbp-8]
    movzx edx,byte [rcx+rax]
    mov [rbp-352],rdx
    movzx edx,byte [rcx+rax+1]
    mov [rbp-360],rdx
    movzx edx,byte [rcx+rax+2]
    mov [rbp-368],rdx
    jmp .idxalpha
.idxblack:
    mov qword [rbp-352],0
    mov qword [rbp-360],0
    mov qword [rbp-368],0
.idxalpha:
    cmp qword [rbp-152],5
    je .alpha1
    mov qword [rbp-376],255
.havecolor:
    ; sa = (a*opacite+127)/255
    mov rax,[rbp-376]
    imul rax,[rbp-184]
    add rax,127
    xor edx,edx
    mov ecx,255
    div rcx
    mov [rbp-384],rax
    cmp qword [rbp-344],0
    je .nomask
    ; masque : canal 0 dans plans masque
    mov ecx,0
    mov rdx,[rbp-296]
    mov r8,[rbp-104]
    add r8,XCF_MASKOFF
    mov r9,[rbp-176]
    call XcfSampleU8
    imul rax,[rbp-384]
    add rax,127
    xor edx,edx
    mov ecx,255
    div rcx
    mov [rbp-384],rax
.nomask:
    cmp qword [rbp-384],0
    je .compxnext
    mov rax,255
    sub rax,[rbp-384]
    mov [rbp-392],rax       ; invSa
    ; dest = out + (y*W+x)*4, BGRA premultiplie
    mov rax,[rbp-304]
    imul rax,[rbp-32]
    add rax,rbx
    lea rdi,[rax*4]
    add rdi,[rbp-112]
    ; B
    mov rax,[rbp-368]
    call .blend
    mov [rdi],al
    ; G
    mov rax,[rbp-360]
    lea rdi,[rdi+1]
    call .blend
    mov [rdi],al
    ; R
    mov rax,[rbp-352]
    lea rdi,[rdi+1]
    call .blend
    mov [rdi],al
    ; A
    movzx eax,byte [rdi+1]
    imul rax,[rbp-392]
    add rax,127
    xor edx,edx
    mov ecx,255
    div rcx
    add rax,[rbp-384]
    cmp rax,255
    jbe .aok
    mov eax,255
.aok:
    mov [rdi+1],al
.compxnext:
    inc r15
    jmp .compx
.compynext:
    inc r14
    jmp .compy
.tileXnext:
    inc qword [rbp-240]
    jmp .tileX
.tileYnext:
    inc qword [rbp-248]
    jmp .tileY
    ; .sample : ecx=canal -> rax ; preserve rbx,r14,r15
.sample:
    mov rdx,[rbp-296]
    mov r8,[rbp-104]
    add r8,XCF_TILEOFF
    mov r9,[rbp-176]
    jmp XcfSampleU8
    ; .blend : rax=couleur src, rdi=octet dest -> eax premultiplie
.blend:
    imul rax,[rbp-384]
    add rax,127
    xor edx,edx
    mov ecx,255
    div rcx
    mov r8,rax
    movzx eax,byte [rdi]
    imul rax,[rbp-392]
    add rax,127
    xor edx,edx
    mov ecx,255
    div rcx
    add rax,r8
    cmp rax,255
    jbe .blendok
    mov eax,255
.blendok:
    ret
.finish:
    ; de-premultiplier
    mov rdi,[rbp-112]
    mov rax,[rbp-32]
    imul rax,[rbp-40]
    mov r14,rax
    xor r15,r15
.unpre:
    cmp r15,r14
    jae .done
    movzx eax,byte [rdi+3]
    test eax,eax
    jz .unprezero
    cmp eax,255
    je .unprenext
    mov [rbp-384],rax
    xor r13,r13
.unprech:
    cmp r13,3
    jae .unprenext
    movzx eax,byte [rdi+r13]
    imul eax,eax,255
    mov rcx,[rbp-384]
    shr rcx,1
    add rax,rcx
    xor edx,edx
    div qword [rbp-384]
    cmp rax,255
    jbe .unpreok
    mov eax,255
.unpreok:
    mov [rdi+r13],al
    inc r13
    jmp .unprech
.unprezero:
    mov dword [rdi],0
.unprenext:
    add rdi,4
    inc r15
    jmp .unpre
.done:
    mov eax,1
    jmp .out
.outcap:
    mov rcx,[rbp-24]
    mov byte [rcx+INF_DETAIL],16
    mov eax,2
    jmp .out
.zworkcap:
    mov rcx,[rbp-24]
    mov byte [rcx+INF_DETAIL],17
    mov qword [rcx+INF_WORKNEED],XCF_ZWORK
    mov eax,3
    jmp .out
.workcap:
    mov rcx,[rbp-24]
    mov byte [rcx+INF_DETAIL],17
    mov qword [rcx+INF_WORKNEED],XCF_WORKNEED
    mov eax,3
    jmp .out
.unsupported:
    mov rax,[rbp-288]
    shl rax,8
    or rax,76
    mov rcx,[rbp-24]
    mov [rcx+INF_DETAIL],eax
    mov eax,4
    jmp .out
.budgetfail:
    mov eax,0
    jmp .out
.fail:
    mov rcx,[rbp-24]
    cmp byte [rcx+INF_DETAIL],33
    je .budgetfail
    mov rax,[rbp-288]
    shl rax,8
    or rax,76
    mov rcx,[rbp-24]
    mov [rcx+INF_DETAIL],eax
    xor eax,eax
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    leave
    ret
