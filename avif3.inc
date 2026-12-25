; ============================================================================
; avif3.inc - Decodeur de tuile AV1 intra (chantier A v48 + filter-intra + edge v49).
; 100% assembleur x64 NASM, aucune librairie. A inclure APRES avif.inc,
; avif2.inc et av1_tables.inc (tables normatives spec AV1 generees).
;
; Sous-ensemble prouve (refus propre code 1 hors sous-ensemble, jamais de
; faux pixel) : profil 0, 8 bits, mono/4:2:0, superbloc 64, 1 tuile,
; keyframe intra primary_ref=7, CDEF/restoration desactives en
; sequence, filter-intra ET intra-edge-filter acceptes (v49 :
; enable_filter_intra 0/1 syntaxe par bloc 5.11.24 + prediction
; recursive 7.11.2.3 ; enable_intra_edge_filter 0/1, voir ci-dessous),
; loop filter 0, pas de segmentation/delta-q/
; delta-lf/qmatrix/SCT/intrabc/palette/superres/grain, pas lossless,
; tx mode largest/select, reduced tx set 0/1, disable_cdf_update 0/1.
; Modes intra complets (directionnels AVEC intra edge filter +
; edge upsample si enable_intra_edge_filter=1 en sequence, spec
; 7.11.2.4/7/8/9/10/11/12 : aucun bit par bloc, filterType derive
; des modes smooth voisins (7.11.2.8), force/upsample derives de
; w+h et de l'angle ; smooth, PAETH spec, CfL), transformees
; DCT/ADST/identite, coefficients complets.
; Trace type 6 (bloc use_filter_intra=1) : [6,row,col,MiSize,mode].
; Trace type 9 (edge actif, angle != 90/180, par tx directionnel) :
; [9, plane|w<<8|h<<16|mode<<24, pAngle, filterType, strengthAbove
;  (-1 si pas de bord above), strengthLeft (-1 si pas de bord left),
;  upsampleAbove, upsampleLeft].
; Dimensions <= 4096x4096. Code scalaire entier (Haswell et au-dela).
;
; Av1TileDecode(rcx=params) -> eax 0 ok, 1 non supporte, 2 corrompu,
;                               3 arguments/workspace insuffisant
; params : +0 info q (AvifParse, 4096 o), +8 fichier q, +16 fichier_len q,
;   +24 work q, +32 work_len q, +40 out_y q, +48 out_u q, +56 out_v q
;   (plans crops contigus, strides = w / ceil(w/2)), +64 trace q ou 0,
;   +72 trace_cap d (evenements de 8 dwords), +76 trace_len d (sortie)
; Workspace requis : ~1 Mo + plans paddes + tableaux MI (voir init) ;
;   64 Mio suffisent pour 4096x4096. Aucun etat global (tout dans work).
; Convention interne : r12 = etat (dans work), preserve partout.
; ============================================================================

%define P_INFO     0
%define P_FILE     8
%define P_FILELEN  16
%define P_WORK     24
%define P_WORKLEN  32
%define P_OUTY     40
%define P_OUTU     48
%define P_OUTV     56
%define P_TRACE    64
%define P_TRACECAP 72
%define P_TRACELEN 76

%define ST_EC        0          ; etat entropie avif2 (64 o)
%define ST_INFO      64
%define ST_FILE      72
%define ST_OUTY      80
%define ST_OUTU      88
%define ST_OUTV      96
%define ST_TRACE     104
%define ST_TRACECAP  112
%define ST_TRACELEN  116
%define ST_ERR       120
%define ST_W         124
%define ST_H         128
%define ST_MI_COLS   132
%define ST_MI_ROWS   136
%define ST_MONO      140
%define ST_BASEQ     144
%define ST_TXMODE    148
%define ST_REDUCEDTX 152
%define ST_QIDX      156
%define ST_MI_ROW    160
%define ST_MI_COL    164
%define ST_MI_SIZE   168
%define ST_HASCHROMA 172
%define ST_AVAILU    176
%define ST_AVAILL    180
%define ST_AVAILUC   184
%define ST_AVAILLC   188
%define ST_SKIP      192
%define ST_YMODE     196
%define ST_UVMODE    200
%define ST_ANGLEY    204
%define ST_ANGLEUV   208
%define ST_CFLU      212
%define ST_CFLV      216
%define ST_TXSIZE    220
%define ST_PLANETX   224
%define ST_MAXLUMAW  228
%define ST_MAXLUMAH  232
%define ST_DQ        236        ; 5 dwords
%define ST_CDF       256
%define ST_PLANE0    264
%define ST_PLANE1    272
%define ST_PLANE2    280
%define ST_STRIDE0   288
%define ST_STRIDE1   292
%define ST_MIARR     296
%define ST_ABOVE_LVL 304
%define ST_ABOVE_DC  312
%define ST_LEFT_LVL  320
%define ST_LEFT_DC   328
%define ST_BLOCKDEC  336
%define ST_QUANT     344
%define ST_DEQUANT   352
%define ST_RESID     360
%define ST_TBUF      368
%define ST_EDGEA     376
%define ST_EDGEL     384
%define ST_SCAN      392
%define ST_EOB       400
%define ST_TB_PLANE  404
%define ST_TB_X      408
%define ST_TB_Y      412
%define ST_TB_TXSZ   416
%define ST_SB_R      420
%define ST_SB_C      424
%define ST_ENABLEFI  436        ; enable_filter_intra sequence (bit0)
%define ST_USEFI     440        ; use_filter_intra bloc courant
%define ST_FIMODE    444        ; filter_intra_mode 0..4
%define ST_EDGE_EN   448        ; enable_intra_edge_filter (seq, bit1) ; v49 fusion : 436 pris par FI
%define ST_STATE_SIZE 1024

; lire un symbole : %1 offset CDF copie, %2 index ligne (reg), %3 longueur ligne
%macro A3SYM 3
    mov ecx,%1
    mov edx,%2
    mov r8d,%3
    call A3SymAt
%endmacro

; copie une CDF par defaut vers l'etat : %1 nom court, %2 1 si tranche q
%macro A3COPYCDF 2
    lea rsi,[A3_CDF_%1]
%if %2
    mov eax,[r12+ST_QIDX]
    imul eax,A3_CDFLEN_%1*2
    add rsi,rax
%endif
    mov rdi,[r12+ST_CDF]
    add rdi,A3_CDFOFF_%1
    mov ecx,A3_CDFLEN_%1
    rep movsw
%endmacro

section .text

; A3SymAt(ecx=offset cdf, edx=index ligne, r8d=longueur ligne) -> eax
A3SymAt:
    mov rax,[r12+ST_CDF]
    add rax,rcx
    mov ecx,edx
    imul ecx,r8d
    lea rdx,[rax+rcx*2]
    dec r8d                     ; N = longueur-1
    mov rcx,r12                 ; etat EC a ST_EC=0
    jmp Av1EcReadSymbol

A3Bool:
    mov rcx,r12
    jmp Av1EcReadBool

; A3Lit(ecx=n) -> eax
A3Lit:
    mov edx,ecx
    mov rcx,r12
    jmp Av1EcReadLiteral

; A3Trace8(edi,esi,edx,ecx,r8d,r9d,r10d,r11d) : evenement 8 dwords.
; Preserve tout sauf rax.
A3Trace8:
    cmp qword [r12+ST_TRACE],0
    je .done
    push rcx
    push rdx
    mov eax,[r12+ST_TRACELEN]
    cmp eax,[r12+ST_TRACECAP]
    jae .full
    inc dword [r12+ST_TRACELEN]
    mov eax,[r12+ST_TRACELEN]
    dec eax
    shl rax,5
    add rax,[r12+ST_TRACE]
    mov [rax],edi
    mov [rax+4],esi
    pop rdx
    pop rcx
    mov [rax+8],edx
    mov [rax+12],ecx
    mov [rax+16],r8d
    mov [rax+20],r9d
    mov [rax+24],r10d
    mov [rax+28],r11d
    ret
.full:
    pop rdx
    pop rcx
.done:
    ret

; A3Round2(eax=x, ecx=n) -> eax (spec Round2, n>=0)
A3Round2:
    test ecx,ecx
    jz .done
    push rcx
    dec ecx
    mov edx,1
    shl edx,cl
    add eax,edx
    pop rcx
    sar eax,cl
.done:
    ret

; A3Round2S(eax=x, ecx=n) -> eax signe
A3Round2S:
    test eax,eax
    jns A3Round2
    neg eax
    call A3Round2
    neg eax
    ret

; A3Zero(rdi=ptr, rcx=len) : preserve r12/rbx/rbp/r13-r15
A3Zero:
    xor eax,eax
    rep stosb
    ret

; ============================================================================
; Entree principale
; ============================================================================
Av1TileDecode:
    push rbx
    push rbp
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    test rcx,rcx
    jz .argerr
    mov rbx,rcx                 ; params
    cmp qword [rbx+P_INFO],0
    je .argerr
    cmp qword [rbx+P_FILE],0
    je .argerr
    cmp qword [rbx+P_WORK],0
    je .argerr
    cmp qword [rbx+P_OUTY],0
    je .argerr
    cmp qword [rbx+P_WORKLEN],ST_STATE_SIZE+A3_CDF_TOTAL_BYTES+65536
    jb .argerr
    cmp qword [rbx+P_FILELEN],0x7fffffff
    ja .argerr
    mov r12,[rbx+P_WORK]        ; etat
    mov rdi,r12
    mov ecx,ST_STATE_SIZE
    call A3Zero
    mov rax,[rbx+P_INFO]
    mov [r12+ST_INFO],rax
    mov rax,[rbx+P_FILE]
    mov [r12+ST_FILE],rax
    mov rax,[rbx+P_OUTY]
    mov [r12+ST_OUTY],rax
    mov rax,[rbx+P_OUTU]
    mov [r12+ST_OUTU],rax
    mov rax,[rbx+P_OUTV]
    mov [r12+ST_OUTV],rax
    mov rax,[rbx+P_TRACE]
    mov [r12+ST_TRACE],rax
    mov eax,[rbx+P_TRACECAP]
    mov [r12+ST_TRACECAP],eax
    mov dword [rbx+P_TRACELEN],0
    ; ---- porte de sous-ensemble ----
    mov rcx,[r12+ST_INFO]
    call Avif2Coverage
    test eax,eax
    jnz .unsupported            ; v49 : FI+edge acceptes, CDEF/deblock/etc refuses
.covok:
    mov rbp,[r12+ST_INFO]
    mov eax,[rbp+AV_FILTER_INTRA_BITS]
    shr eax,1
    and eax,1
    mov [r12+ST_EDGE_EN],eax    ; enable_intra_edge_filter accepte
    cmp dword [rbp+AV_PROFILE],0
    jne .unsupported
    cmp dword [rbp+AV_DEPTH],8
    jne .unsupported
    cmp dword [rbp+AV_USE128],0
    jne .unsupported
    cmp dword [rbp+AV_DELTA_Q_PRESENT],0
    jne .unsupported
    cmp dword [rbp+AV_CODED_LOSSLESS],0
    jne .unsupported
    cmp dword [rbp+AV_PRIMARY_REF],7
    jne .unsupported
    cmp dword [rbp+AV_ENABLE_CDEF],0
    jne .unsupported
    cmp dword [rbp+AV_ENABLE_RESTORATION],0
    jne .unsupported
    mov eax,[rbp+AV_FILTER_INTRA_BITS]
    and eax,1                   ; enable_filter_intra : accepte
    mov [r12+ST_ENABLEFI],eax
    cmp dword [rbp+AV_TX_MODE],1
    je .txok
    cmp dword [rbp+AV_TX_MODE],2
    jne .unsupported
.txok:
    mov eax,[rbp+AV_BASE_Q]
    test eax,eax
    jz .unsupported
    cmp eax,255
    ja .unsupported
    mov [r12+ST_BASEQ],eax
    mov eax,[rbp+AV_FRAME_W]
    mov [r12+ST_W],eax
    mov eax,[rbp+AV_FRAME_H]
    mov [r12+ST_H],eax
    cmp dword [r12+ST_W],1
    jb .unsupported
    cmp dword [r12+ST_W],4096
    ja .unsupported
    cmp dword [r12+ST_H],1
    jb .unsupported
    cmp dword [r12+ST_H],4096
    ja .unsupported
    mov eax,[rbp+AV_MONO]
    mov [r12+ST_MONO],eax
    test eax,eax
    jnz .mono
    cmp qword [r12+ST_OUTU],0
    je .argerr
    cmp qword [r12+ST_OUTV],0
    je .argerr
    cmp dword [rbp+AV_SUBSX],1
    jne .unsupported
    cmp dword [rbp+AV_SUBSY],1
    jne .unsupported
.mono:
    mov eax,[rbp+AV_TX_MODE]
    mov [r12+ST_TXMODE],eax
    mov eax,[rbp+AV_REDUCED_TX_SET]
    mov [r12+ST_REDUCEDTX],eax
    ; mi_cols = 2*((w+7)>>3), mi_rows idem
    mov eax,[r12+ST_W]
    add eax,7
    shr eax,3
    lea eax,[rax*2]
    mov [r12+ST_MI_COLS],eax
    mov eax,[r12+ST_H]
    add eax,7
    shr eax,3
    lea eax,[rax*2]
    mov [r12+ST_MI_ROWS],eax
    ; q_idx coeff
    mov eax,[r12+ST_BASEQ]
    xor edx,edx
    cmp eax,20
    jbe .qset
    inc edx
    cmp eax,60
    jbe .qset
    inc edx
    cmp eax,120
    jbe .qset
    inc edx
.qset:
    mov [r12+ST_QIDX],edx
    ; deltas quant
    xor ecx,ecx
.dqloop:
    cmp ecx,5
    jae .dqdone
    mov eax,[rbp+AV_DELTA_Q+rcx*4]
    mov [r12+ST_DQ+rcx*4],eax
    inc ecx
    jmp .dqloop
.dqdone:
    ; ---- layout workspace ----
    lea r13,[r12+ST_STATE_SIZE] ; curseur allocation
    mov [r12+ST_CDF],r13
    add r13,A3_CDF_TOTAL_BYTES
    ; plan Y padde : stride = mi_cols*4+64, hauteur mi_rows*4+64
    mov eax,[r12+ST_MI_COLS]
    lea eax,[rax*4+64]
    mov [r12+ST_STRIDE0],eax
    mov [r12+ST_PLANE0],r13
    mov ecx,[r12+ST_MI_ROWS]
    lea ecx,[rcx*4+64]
    imul rax,rcx
    add r13,rax
    ; plans chroma : stride = mi_cols*2+32
    mov eax,[r12+ST_MI_COLS]
    lea eax,[rax*2+32]
    mov [r12+ST_STRIDE1],eax
    mov [r12+ST_PLANE1],r13
    mov ecx,[r12+ST_MI_ROWS]
    lea ecx,[rcx*2+32]
    imul rax,rcx
    add r13,rax
    mov [r12+ST_PLANE2],r13
    add r13,rax
    ; tableaux MI : 7 * mi_cols*mi_rows
    mov eax,[r12+ST_MI_COLS]
    imul eax,[r12+ST_MI_ROWS]
    mov r14d,eax                ; mi_n
    mov [r12+ST_MIARR],r13
    lea rax,[rax*8]
    sub rax,r14
    add r13,rax                 ; 7*mi_n
    ; contextes above (lvl+dc) : 3*mi_cols chacun
    mov [r12+ST_ABOVE_LVL],r13
    mov eax,[r12+ST_MI_COLS]
    lea rax,[rax+rax*2]
    add r13,rax
    mov [r12+ST_ABOVE_DC],r13
    add r13,rax
    mov [r12+ST_LEFT_LVL],r13
    mov eax,[r12+ST_MI_ROWS]
    lea rax,[rax+rax*2]
    add r13,rax
    mov [r12+ST_LEFT_DC],r13
    add r13,rax
    mov [r12+ST_BLOCKDEC],r13
    add r13,3*18*18
    add r13,15
    and r13,-16
    mov [r12+ST_QUANT],r13
    add r13,1024*4
    mov [r12+ST_DEQUANT],r13
    add r13,4096*4
    mov [r12+ST_RESID],r13
    add r13,4096*4
    mov [r12+ST_TBUF],r13
    add r13,128*4
    ; bords : index i a ptr+i+1 ; ptr decale de +2 dans l'allocation
    ; pour que buf[-2] (edge upsample, 7.11.2.11) soit a ptr-1, dans
    ; l'allocation, et jamais sur le tampon precedent.
    lea rax,[r13+2]
    mov [r12+ST_EDGEA],rax
    add r13,260
    lea rax,[r13+2]
    mov [r12+ST_EDGEL],rax
    add r13,260
    ; controle taille workspace
    mov rax,r13
    sub rax,r12
    cmp rax,[rbx+P_WORKLEN]
    ja .argerr
    ; zero plans + MI + contextes (de ST_CDF a fin, sauf CDF copiees apres)
    mov rdi,[r12+ST_PLANE0]
    mov rcx,r13
    sub rcx,rdi
    call A3Zero
    ; ---- copie CDF par defaut ----
    cld
    A3COPYCDF YMODE,0
    A3COPYCDF UVCFL,0
    A3COPYCDF UVNOCFL,0
    A3COPYCDF ANGLE,0
    A3COPYCDF PART8,0
    A3COPYCDF PART16,0
    A3COPYCDF PART32,0
    A3COPYCDF PART64,0
    A3COPYCDF SKIP,0
    A3COPYCDF TX8,0
    A3COPYCDF TX16,0
    A3COPYCDF TX32,0
    A3COPYCDF TX64,0
    A3COPYCDF TXT1,0
    A3COPYCDF TXT2,0
    A3COPYCDF CFLSIGN,0
    A3COPYCDF CFLALPHA,0
    A3COPYCDF TXBSKIP,1
    A3COPYCDF EOB16,1
    A3COPYCDF EOB32,1
    A3COPYCDF EOB64,1
    A3COPYCDF EOB128,1
    A3COPYCDF EOB256,1
    A3COPYCDF EOB512,1
    A3COPYCDF EOB1024,1
    A3COPYCDF EOBEXTRA,1
    A3COPYCDF DCSIGN,1
    A3COPYCDF BASEEOB,1
    A3COPYCDF BASE,1
    A3COPYCDF BR,1
    A3COPYCDF FINTRA,0
    A3COPYCDF FIMODE,0
    ; ---- tuile : bornes ----
    mov rax,[rbp+AV_ITEM_OFF]
    mov rcx,[rbp+AV_ITEM_LEN]
    add rcx,rax
    cmp rcx,[rbx+P_FILELEN]
    ja .corrupt
    mov rdx,[rbp+AV_TILES]      ; offset tuile relatif item
    mov r8,[rbp+AV_TILES+8]     ; longueur tuile
    test r8,r8
    jz .corrupt
    lea rcx,[rdx+r8]
    cmp rcx,[rbp+AV_ITEM_LEN]
    ja .corrupt
    add rax,rdx
    add rax,[r12+ST_FILE]       ; ptr tuile
    mov rdx,rax
    mov rcx,r12
    mov r9d,[rbp+AV_DISABLE_CDF]
    call Av1EcInit
    test eax,eax
    jnz .corrupt
    ; ---- boucle superblocs ----
    xor r13d,r13d               ; r
.sbrow:
    cmp r13d,[r12+ST_MI_ROWS]
    jae .sbdone
    ; clear_left_context
    mov rdi,[r12+ST_LEFT_LVL]
    mov eax,[r12+ST_MI_ROWS]
    lea rcx,[rax+rax*2]
    call A3Zero
    mov rdi,[r12+ST_LEFT_DC]
    mov eax,[r12+ST_MI_ROWS]
    lea rcx,[rax+rax*2]
    call A3Zero
    xor r14d,r14d               ; c
.sbcol:
    cmp r14d,[r12+ST_MI_COLS]
    jae .sbnextrow
    mov [r12+ST_SB_R],r13d
    mov [r12+ST_SB_C],r14d
    mov edi,r13d
    mov esi,r14d
    call A3ClearBlockDecoded
    mov edi,r13d
    mov esi,r14d
    mov edx,12                  ; BLOCK_64X64
    call A3DecodePartition
    cmp dword [r12+ST_ERR],0
    jne .corrupt
    add r14d,16
    jmp .sbcol
.sbnextrow:
    add r13d,16
    jmp .sbrow
.sbdone:
    mov rcx,r12
    call Av1EcExitCheck
    test eax,eax
    jnz .corrupt
    cmp dword [r12+EC_ERR],0
    jne .corrupt
    ; ---- crop sortie ----
    mov rsi,[r12+ST_PLANE0]
    mov rdi,[r12+ST_OUTY]
    xor r13d,r13d
.cropy:
    cmp r13d,[r12+ST_H]
    jae .cropydone
    mov ecx,[r12+ST_W]
    push rsi
    push rdi
    rep movsb
    pop rdi
    pop rsi
    mov eax,[r12+ST_STRIDE0]
    add rsi,rax
    mov eax,[r12+ST_W]
    add rdi,rax
    inc r13d
    jmp .cropy
.cropydone:
    cmp dword [r12+ST_MONO],0
    jne .ok
    mov r15d,1                  ; plan 1 puis 2
.cropc:
    cmp r15d,3
    jae .ok
    mov rsi,[r12+ST_PLANE1]
    mov rdi,[r12+ST_OUTU]
    cmp r15d,1
    je .cropcgo
    mov rsi,[r12+ST_PLANE2]
    mov rdi,[r12+ST_OUTV]
.cropcgo:
    mov eax,[r12+ST_W]
    inc eax
    shr eax,1
    mov r14d,eax                ; cw
    mov eax,[r12+ST_H]
    inc eax
    shr eax,1
    mov r13d,eax                ; ch lignes restantes
.cropcline:
    test r13d,r13d
    jz .cropcnext
    mov ecx,r14d
    push rsi
    push rdi
    rep movsb
    pop rdi
    pop rsi
    mov eax,[r12+ST_STRIDE1]
    add rsi,rax
    add rdi,r14
    dec r13d
    jmp .cropcline
.cropcnext:
    inc r15d
    jmp .cropc
.ok:
    mov eax,[r12+ST_TRACELEN]
    mov [rbx+P_TRACELEN],eax
    xor eax,eax
    jmp .out
.unsupported:
    mov eax,1
    jmp .out
.corrupt:
    mov eax,[r12+ST_TRACELEN]
    mov [rbx+P_TRACELEN],eax
    mov eax,2
    jmp .out
.argerr:
    mov eax,3
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbp
    pop rbx
    ret

; A3MiPtr(ecx=tableau 0..6, edx=r, r8d=c) -> rax pointeur octet MI
A3MiPtr:
    mov eax,[r12+ST_MI_COLS]
    imul eax,[r12+ST_MI_ROWS]
    imul eax,ecx
    add rax,[r12+ST_MIARR]
    mov ecx,edx
    imul ecx,[r12+ST_MI_COLS]
    add ecx,r8d
    add rax,rcx
    ret

; A3ClearBlockDecoded(edi=r, esi=c) superbloc 64
A3ClearBlockDecoded:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov r13d,edi                ; r
    mov r14d,esi                ; c
    xor r15d,r15d               ; plane
.plane:
    cmp r15d,3
    jae .done
    xor ebx,ebx                 ; subx
    xor ebp,ebp                 ; suby
    test r15d,r15d
    jz .subs
    cmp dword [r12+ST_MONO],0
    jne .subs
    mov ebx,1
    mov ebp,1
.subs:
    ; sbw=(mi_cols-c)>>subx dans r8d, sbh dans r9d
    mov r8d,[r12+ST_MI_COLS]
    sub r8d,r14d
    mov ecx,ebx
    shr r8d,cl
    mov r9d,[r12+ST_MI_ROWS]
    sub r9d,r13d
    mov ecx,ebp
    shr r9d,cl
    mov r10d,16
    mov ecx,ebp
    shr r10d,cl                 ; ymax = 16>>suby
    mov r11d,16
    mov ecx,ebx
    shr r11d,cl                 ; xmax
    mov edi,-1                  ; y
.yloop:
    cmp edi,r10d
    jg .ydone
    mov esi,-1                  ; x
.xloop:
    cmp esi,r11d
    jg .xdone
    xor eax,eax
    cmp edi,0
    jge .chkleft
    cmp esi,r8d
    jge .store
    mov eax,1
    jmp .store
.chkleft:
    cmp esi,0
    jge .store
    cmp edi,r9d
    jge .store
    mov eax,1
.store:
    mov rcx,[r12+ST_BLOCKDEC]
    mov edx,r15d
    imul edx,324
    add rcx,rdx
    lea edx,[rdi+1]
    imul edx,18
    lea edx,[rdx+rsi+1]
    mov [rcx+rdx],al
    inc esi
    jmp .xloop
.xdone:
    inc edi
    jmp .yloop
.ydone:
    ; BlockDecoded[plane][16>>suby][-1] = 0
    mov rcx,[r12+ST_BLOCKDEC]
    mov edx,r15d
    imul edx,324
    add rcx,rdx
    lea edx,[r10+1]
    imul edx,18
    mov byte [rcx+rdx],0
    inc r15d
    jmp .plane
.done:
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

; A3PartitionCdf(edi=r, esi=c, edx=bsize) -> rax ptr cdf, ecx longueur ligne
A3PartitionCdf:
    push rbx
    push r13
    push r14
    push r15
    mov r13d,edi
    mov r14d,esi
    lea rax,[A3_MI_W_LOG2]
    movzx ebx,byte [rax+rdx]    ; bsl
    xor r15d,r15d               ; ctx
    test r13d,r13d
    jz .noabove
    mov ecx,2                   ; misize
    lea edx,[r13-1]
    mov r8d,r14d
    push rbx
    call A3MiPtr
    pop rbx
    movzx eax,byte [rax]
    lea rcx,[A3_MI_W_LOG2]
    movzx eax,byte [rcx+rax]
    cmp eax,ebx
    jae .noabove
    mov r15d,1
.noabove:
    test r14d,r14d
    jz .noleft
    mov ecx,2
    mov edx,r13d
    lea r8d,[r14-1]
    call A3MiPtr
    movzx eax,byte [rax]
    lea rcx,[A3_MI_H_LOG2]
    movzx eax,byte [rcx+rax]
    cmp eax,ebx
    jae .noleft
    add r15d,2
.noleft:
    ; offset/longueur selon bsl
    mov eax,A3_CDFOFF_PART8
    mov ecx,5
    cmp ebx,1
    je .ptr
    mov eax,A3_CDFOFF_PART16
    mov ecx,11
    cmp ebx,2
    je .ptr
    mov eax,A3_CDFOFF_PART32
    cmp ebx,3
    je .ptr
    mov eax,A3_CDFOFF_PART64
.ptr:
    add rax,[r12+ST_CDF]
    mov edx,r15d
    imul edx,ecx
    lea rax,[rax+rdx*2]
    pop r15
    pop r14
    pop r13
    pop rbx
    ret

; A3DecodePartition(edi=r, esi=c, edx=bsize)
; locaux rbp-4 r, -8 c, -12 bsize, -16 half, -20 quarter,
;        -24 has_rows, -28 has_cols, -32 partition, -36 sub, -40 split
A3DecodePartition:
    push rbp
    mov rbp,rsp
    sub rsp,72
    cmp dword [r12+ST_ERR],0
    jne .ret
    cmp edi,[r12+ST_MI_ROWS]
    jae .ret
    cmp esi,[r12+ST_MI_COLS]
    jae .ret
    mov [rbp-4],edi
    mov [rbp-8],esi
    mov [rbp-12],edx
    lea rax,[A3_NUM4_W]
    movzx eax,byte [rax+rdx]
    shr eax,1
    mov [rbp-16],eax            ; half
    shr eax,1
    mov [rbp-20],eax            ; quarter
    mov eax,[rbp-4]
    add eax,[rbp-16]
    cmp eax,[r12+ST_MI_ROWS]
    setb al
    movzx eax,al
    mov [rbp-24],eax
    mov eax,[rbp-8]
    add eax,[rbp-16]
    cmp eax,[r12+ST_MI_COLS]
    setb al
    movzx eax,al
    mov [rbp-28],eax
    cmp dword [rbp-12],3        ; BLOCK_8X8
    jb .pnone
    cmp dword [rbp-24],0
    je .chkcols
    cmp dword [rbp-28],0
    je .chkrows
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    mov edx,[rbp-12]
    call A3PartitionCdf         ; rax ptr, ecx len
    mov rdx,rax
    lea r8d,[rcx-1]
    mov rcx,r12
    call Av1EcReadSymbol
    mov [rbp-32],eax
    jmp .dispatch
.chkcols:
    cmp dword [rbp-28],0
    je .psplitonly
    ; split_or_horz
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    mov edx,[rbp-12]
    call A3PartitionCdf
    xor edx,edx                 ; psum
    %assign _i 0
    %rep 6
        ; indices VERT,SPLIT,HORZ_A,VERT_A,VERT_B,VERT_4 = 2,3,4,6,7,9
    %endrep
    movzx ecx,word [rax+2*2]
    movzx esi,word [rax+1*2]
    sub ecx,esi
    add edx,ecx
    movzx ecx,word [rax+3*2]
    movzx esi,word [rax+2*2]
    sub ecx,esi
    add edx,ecx
    movzx ecx,word [rax+4*2]
    movzx esi,word [rax+3*2]
    sub ecx,esi
    add edx,ecx
    movzx ecx,word [rax+6*2]
    movzx esi,word [rax+5*2]
    sub ecx,esi
    add edx,ecx
    movzx ecx,word [rax+7*2]
    movzx esi,word [rax+6*2]
    sub ecx,esi
    add edx,ecx
    movzx ecx,word [rax+9*2]
    movzx esi,word [rax+8*2]
    sub ecx,esi
    add edx,ecx
    mov eax,32768
    sub eax,edx
    mov [rbp-48],ax
    mov word [rbp-46],32768
    mov word [rbp-44],0
    lea rdx,[rbp-48]
    mov r8d,2
    mov rcx,r12
    call Av1EcReadSymbol
    test eax,eax
    jz .phorz
    mov dword [rbp-32],3
    jmp .dispatch
.phorz:
    mov dword [rbp-32],1
    jmp .dispatch
.chkrows:
    ; split_or_vert : HORZ,SPLIT,HORZ_A,HORZ_B,VERT_A,HORZ_4 = 1,3,4,5,6,8
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    mov edx,[rbp-12]
    call A3PartitionCdf
    xor edx,edx
    movzx ecx,word [rax+1*2]
    movzx esi,word [rax]
    sub ecx,esi
    add edx,ecx
    movzx ecx,word [rax+3*2]
    movzx esi,word [rax+2*2]
    sub ecx,esi
    add edx,ecx
    movzx ecx,word [rax+4*2]
    movzx esi,word [rax+3*2]
    sub ecx,esi
    add edx,ecx
    movzx ecx,word [rax+5*2]
    movzx esi,word [rax+4*2]
    sub ecx,esi
    add edx,ecx
    movzx ecx,word [rax+6*2]
    movzx esi,word [rax+5*2]
    sub ecx,esi
    add edx,ecx
    movzx ecx,word [rax+8*2]
    movzx esi,word [rax+7*2]
    sub ecx,esi
    add edx,ecx
    mov eax,32768
    sub eax,edx
    mov [rbp-48],ax
    mov word [rbp-46],32768
    mov word [rbp-44],0
    lea rdx,[rbp-48]
    mov r8d,2
    mov rcx,r12
    call Av1EcReadSymbol
    test eax,eax
    jz .pvert
    mov dword [rbp-32],3
    jmp .dispatch
.pvert:
    mov dword [rbp-32],2
    jmp .dispatch
.pnone:
    mov dword [rbp-32],0
    jmp .dispatch
.psplitonly:
    mov dword [rbp-32],3
.dispatch:
    ; trace type1
    mov edi,1
    mov esi,[rbp-4]
    mov edx,[rbp-8]
    mov ecx,[rbp-12]
    mov r8d,[rbp-32]
    xor r9d,r9d
    xor r10d,r10d
    xor r11d,r11d
    call A3Trace8
    lea rax,[A3_PART_SUBSIZE]
    mov ecx,[rbp-32]
    imul ecx,22
    add ecx,[rbp-12]
    movzx eax,byte [rax+rcx]
    mov [rbp-36],eax            ; sub
    lea rax,[A3_PART_SUBSIZE]
    mov ecx,3*22
    add ecx,[rbp-12]
    movzx eax,byte [rax+rcx]
    mov [rbp-40],eax            ; split
    mov eax,[rbp-32]
    cmp eax,0
    je .d_none
    cmp eax,1
    je .d_horz
    cmp eax,2
    je .d_vert
    cmp eax,3
    je .d_split
    cmp eax,4
    je .d_horza
    cmp eax,5
    je .d_horzb
    cmp eax,6
    je .d_verta
    cmp eax,7
    je .d_vertb
    cmp eax,8
    je .d_horz4
    ; VERT_4
    xor r8d,r8d
.v4loop:
    cmp r8d,4
    jae .ret
    cmp r8d,3
    jb .v4go
    mov eax,[rbp-8]
    mov ecx,[rbp-20]
    lea eax,[rax+rcx*2]
    add eax,ecx
    cmp eax,[r12+ST_MI_COLS]
    jae .ret
.v4go:
    push r8
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    mov eax,[rbp-20]
    imul eax,r8d
    add esi,eax
    mov edx,[rbp-36]
    call A3DecodeBlock
    pop r8
    inc r8d
    jmp .v4loop
.d_none:
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    mov edx,[rbp-36]
    call A3DecodeBlock
    jmp .ret
.d_horz:
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    mov edx,[rbp-36]
    call A3DecodeBlock
    cmp dword [rbp-24],0
    je .ret
    mov edi,[rbp-4]
    add edi,[rbp-16]
    mov esi,[rbp-8]
    mov edx,[rbp-36]
    call A3DecodeBlock
    jmp .ret
.d_vert:
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    mov edx,[rbp-36]
    call A3DecodeBlock
    cmp dword [rbp-28],0
    je .ret
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    add esi,[rbp-16]
    mov edx,[rbp-36]
    call A3DecodeBlock
    jmp .ret
.d_split:
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    mov edx,[rbp-36]
    call A3DecodePartition
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    add esi,[rbp-16]
    mov edx,[rbp-36]
    call A3DecodePartition
    mov edi,[rbp-4]
    add edi,[rbp-16]
    mov esi,[rbp-8]
    mov edx,[rbp-36]
    call A3DecodePartition
    mov edi,[rbp-4]
    add edi,[rbp-16]
    mov esi,[rbp-8]
    add esi,[rbp-16]
    mov edx,[rbp-36]
    call A3DecodePartition
    jmp .ret
.d_horza:
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    mov edx,[rbp-40]
    call A3DecodeBlock
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    add esi,[rbp-16]
    mov edx,[rbp-40]
    call A3DecodeBlock
    mov edi,[rbp-4]
    add edi,[rbp-16]
    mov esi,[rbp-8]
    mov edx,[rbp-36]
    call A3DecodeBlock
    jmp .ret
.d_horzb:
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    mov edx,[rbp-36]
    call A3DecodeBlock
    mov edi,[rbp-4]
    add edi,[rbp-16]
    mov esi,[rbp-8]
    mov edx,[rbp-40]
    call A3DecodeBlock
    mov edi,[rbp-4]
    add edi,[rbp-16]
    mov esi,[rbp-8]
    add esi,[rbp-16]
    mov edx,[rbp-40]
    call A3DecodeBlock
    jmp .ret
.d_verta:
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    mov edx,[rbp-40]
    call A3DecodeBlock
    mov edi,[rbp-4]
    add edi,[rbp-16]
    mov esi,[rbp-8]
    mov edx,[rbp-40]
    call A3DecodeBlock
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    add esi,[rbp-16]
    mov edx,[rbp-36]
    call A3DecodeBlock
    jmp .ret
.d_vertb:
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    mov edx,[rbp-36]
    call A3DecodeBlock
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    add esi,[rbp-16]
    mov edx,[rbp-40]
    call A3DecodeBlock
    mov edi,[rbp-4]
    add edi,[rbp-16]
    mov esi,[rbp-8]
    add esi,[rbp-16]
    mov edx,[rbp-40]
    call A3DecodeBlock
    jmp .ret
.d_horz4:
    xor r8d,r8d
.h4loop:
    cmp r8d,4
    jae .ret
    cmp r8d,3
    jb .h4go
    mov eax,[rbp-4]
    mov ecx,[rbp-20]
    lea eax,[rax+rcx*2]
    add eax,ecx
    cmp eax,[r12+ST_MI_ROWS]
    jae .ret
.h4go:
    push r8
    mov edi,[rbp-4]
    mov eax,[rbp-20]
    imul eax,r8d
    add edi,eax
    mov esi,[rbp-8]
    mov edx,[rbp-36]
    call A3DecodeBlock
    pop r8
    inc r8d
    jmp .h4loop
.ret:
    add rsp,72
    pop rbp
    ret

; A3DecodeBlock(edi=r, esi=c, edx=subsize)
A3DecodeBlock:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov [r12+ST_MI_ROW],edi
    mov [r12+ST_MI_COL],esi
    mov [r12+ST_MI_SIZE],edx
    lea rax,[A3_NUM4_W]
    movzx r13d,byte [rax+rdx]   ; bw4
    lea rax,[A3_NUM4_H]
    movzx r14d,byte [rax+rdx]   ; bh4
    ; has_chroma
    mov dword [r12+ST_HASCHROMA],0
    cmp dword [r12+ST_MONO],0
    jne .hc_done
    cmp r14d,1
    jne .hc2
    test dword [r12+ST_MI_ROW],1
    jz .hc_done
.hc2:
    cmp r13d,1
    jne .hc_yes
    test dword [r12+ST_MI_COL],1
    jz .hc_done
.hc_yes:
    mov dword [r12+ST_HASCHROMA],1
.hc_done:
    xor eax,eax
    cmp dword [r12+ST_MI_ROW],0
    setne al
    mov [r12+ST_AVAILU],eax
    xor eax,eax
    cmp dword [r12+ST_MI_COL],0
    setne al
    mov [r12+ST_AVAILL],eax
    mov eax,[r12+ST_AVAILU]
    mov [r12+ST_AVAILUC],eax
    mov eax,[r12+ST_AVAILL]
    mov [r12+ST_AVAILLC],eax
    cmp dword [r12+ST_HASCHROMA],0
    je .avc_none
    cmp r14d,1
    jne .avc2
    xor eax,eax
    cmp dword [r12+ST_MI_ROW],2
    setae al
    mov [r12+ST_AVAILUC],eax
.avc2:
    cmp r13d,1
    jne .avc_done
    xor eax,eax
    cmp dword [r12+ST_MI_COL],2
    setae al
    mov [r12+ST_AVAILLC],eax
    jmp .avc_done
.avc_none:
    mov dword [r12+ST_AVAILUC],0
    mov dword [r12+ST_AVAILLC],0
.avc_done:
    call A3ModeInfo
    call A3ReadBlockTxSize
    cmp dword [r12+ST_SKIP],0
    je .noskip
    mov edi,r13d
    mov esi,r14d
    call A3ResetBlockContext
.noskip:
    ; stocker y/uv modes par MI
    xor r15d,r15d               ; y
.ym_y:
    cmp r15d,r14d
    jae .ym_done
    xor ebx,ebx                 ; x
.ym_x:
    cmp ebx,r13d
    jae .ym_next
    mov eax,[r12+ST_MI_ROW]
    add eax,r15d
    cmp eax,[r12+ST_MI_ROWS]
    jae .ym_skip
    mov eax,[r12+ST_MI_COL]
    add eax,ebx
    cmp eax,[r12+ST_MI_COLS]
    jae .ym_skip
    mov ecx,0
    mov edx,[r12+ST_MI_ROW]
    add edx,r15d
    mov r8d,[r12+ST_MI_COL]
    add r8d,ebx
    call A3MiPtr
    mov ecx,[r12+ST_YMODE]
    mov [rax],cl
    cmp dword [r12+ST_HASCHROMA],0
    je .ym_skip
    mov ecx,1
    mov edx,[r12+ST_MI_ROW]
    add edx,r15d
    mov r8d,[r12+ST_MI_COL]
    add r8d,ebx
    call A3MiPtr
    mov ecx,[r12+ST_UVMODE]
    mov [rax],cl
.ym_skip:
    inc ebx
    jmp .ym_x
.ym_next:
    inc r15d
    jmp .ym_y
.ym_done:
    ; trace type2 bloc
    mov edi,2
    mov esi,[r12+ST_MI_ROW]
    mov edx,[r12+ST_MI_COL]
    mov ecx,[r12+ST_MI_SIZE]
    mov r8d,[r12+ST_YMODE]
    mov r9d,-1
    cmp dword [r12+ST_HASCHROMA],0
    je .tr1
    mov r9d,[r12+ST_UVMODE]
.tr1:
    mov r10d,[r12+ST_SKIP]
    mov r11d,[r12+ST_TXSIZE]
    call A3Trace8
    cmp dword [r12+ST_ANGLEY],0
    jne .trangle
    cmp dword [r12+ST_ANGLEUV],0
    je .trdone
.trangle:
    mov edi,5
    mov esi,[r12+ST_MI_ROW]
    mov edx,[r12+ST_MI_COL]
    mov ecx,[r12+ST_ANGLEY]
    mov r8d,[r12+ST_ANGLEUV]
    xor r9d,r9d
    xor r10d,r10d
    xor r11d,r11d
    call A3Trace8
.trdone:
    call A3Residual
    ; stocker skip/txsize/misize par MI
    xor r15d,r15d
.st_y:
    cmp r15d,r14d
    jae .st_done
    xor ebx,ebx
.st_x:
    cmp ebx,r13d
    jae .st_next
    mov eax,[r12+ST_MI_ROW]
    add eax,r15d
    cmp eax,[r12+ST_MI_ROWS]
    jae .st_skip
    mov eax,[r12+ST_MI_COL]
    add eax,ebx
    cmp eax,[r12+ST_MI_COLS]
    jae .st_skip
    mov ecx,3
    mov edx,[r12+ST_MI_ROW]
    add edx,r15d
    mov r8d,[r12+ST_MI_COL]
    add r8d,ebx
    call A3MiPtr
    mov ecx,[r12+ST_SKIP]
    mov [rax],cl
    mov ecx,4
    mov edx,[r12+ST_MI_ROW]
    add edx,r15d
    mov r8d,[r12+ST_MI_COL]
    add r8d,ebx
    call A3MiPtr
    mov ecx,[r12+ST_TXSIZE]
    mov [rax],cl
    mov ecx,2
    mov edx,[r12+ST_MI_ROW]
    add edx,r15d
    mov r8d,[r12+ST_MI_COL]
    add r8d,ebx
    call A3MiPtr
    mov ecx,[r12+ST_MI_SIZE]
    mov [rax],cl
.st_skip:
    inc ebx
    jmp .st_x
.st_next:
    inc r15d
    jmp .st_y
.st_done:
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

; A3ModeInfo : skip, y_mode, angle, uv_mode, cfl, angle uv
A3ModeInfo:
    push rbx
    push r13
    push r14
    ; skip ctx
    xor ebx,ebx
    cmp dword [r12+ST_AVAILU],0
    je .sk1
    mov ecx,3
    mov edx,[r12+ST_MI_ROW]
    dec edx
    mov r8d,[r12+ST_MI_COL]
    call A3MiPtr
    movzx eax,byte [rax]
    add ebx,eax
.sk1:
    cmp dword [r12+ST_AVAILL],0
    je .sk2
    mov ecx,3
    mov edx,[r12+ST_MI_ROW]
    mov r8d,[r12+ST_MI_COL]
    dec r8d
    call A3MiPtr
    movzx eax,byte [rax]
    add ebx,eax
.sk2:
    A3SYM A3_CDFOFF_SKIP,ebx,3
    mov [r12+ST_SKIP],eax
    ; y_mode ctx above/left (Intra_Mode_Context en dur)
    xor r13d,r13d               ; above ctx (DC=0)
    cmp dword [r12+ST_AVAILU],0
    je .ym1
    mov ecx,0
    mov edx,[r12+ST_MI_ROW]
    dec edx
    mov r8d,[r12+ST_MI_COL]
    call A3MiPtr
    movzx eax,byte [rax]
    lea rcx,[A3_INTRA_MODE_CTX]
    movzx r13d,byte [rcx+rax]
.ym1:
    xor r14d,r14d
    cmp dword [r12+ST_AVAILL],0
    je .ym2
    mov ecx,0
    mov edx,[r12+ST_MI_ROW]
    mov r8d,[r12+ST_MI_COL]
    dec r8d
    call A3MiPtr
    movzx eax,byte [rax]
    lea rcx,[A3_INTRA_MODE_CTX]
    movzx r14d,byte [rcx+rax]
.ym2:
    lea eax,[r13*4+r13]
    add eax,r14d                ; above*5+left
    A3SYM A3_CDFOFF_YMODE,eax,14
    mov [r12+ST_YMODE],eax
    mov edi,eax
    call A3AngleDelta
    mov [r12+ST_ANGLEY],eax
    mov dword [r12+ST_UVMODE],0
    mov dword [r12+ST_ANGLEUV],0
    mov dword [r12+ST_CFLU],0
    mov dword [r12+ST_CFLV],0
    cmp dword [r12+ST_HASCHROMA],0
    je .filterintra
    ; uv : CfL autorise si max(bw,bh)<=32
    lea rax,[A3_NUM4_W]
    mov ecx,[r12+ST_MI_SIZE]
    movzx eax,byte [rax+rcx]
    lea eax,[rax*4]
    lea rcx,[A3_NUM4_H]
    mov edx,[r12+ST_MI_SIZE]
    movzx ecx,byte [rcx+rdx]
    lea ecx,[rcx*4]
    cmp eax,ecx
    jae .uvmax
    mov eax,ecx
.uvmax:
    cmp eax,32
    ja .uvnocfl
    A3SYM A3_CDFOFF_UVCFL,dword [r12+ST_YMODE],15
    jmp .uvdone
.uvnocfl:
    A3SYM A3_CDFOFF_UVNOCFL,dword [r12+ST_YMODE],14
.uvdone:
    mov [r12+ST_UVMODE],eax
    cmp eax,13                  ; UV_CFL_PRED
    jne .uvangle
    call A3CflAlphas
.uvangle:
    mov edi,[r12+ST_UVMODE]
    call A3AngleDelta
    mov [r12+ST_ANGLEUV],eax
.filterintra:                   ; filter_intra_mode_info (spec 5.11.24)
    mov dword [r12+ST_USEFI],0
    mov dword [r12+ST_FIMODE],0
    cmp dword [r12+ST_ENABLEFI],0
    je .done
    cmp dword [r12+ST_YMODE],0  ; DC_PRED uniquement (PaletteSizeY=0: SCT refuse)
    jne .done
    lea rax,[A3_NUM4_W]         ; Max(Block_Width,Block_Height) <= 32
    mov ecx,[r12+ST_MI_SIZE]
    movzx eax,byte [rax+rcx]
    cmp eax,8
    ja .done
    lea rax,[A3_NUM4_H]
    mov ecx,[r12+ST_MI_SIZE]
    movzx eax,byte [rax+rcx]
    cmp eax,8
    ja .done
    A3SYM A3_CDFOFF_FINTRA,dword [r12+ST_MI_SIZE],3
    mov [r12+ST_USEFI],eax
    test eax,eax
    jz .done
    A3SYM A3_CDFOFF_FIMODE,0,6
    mov [r12+ST_FIMODE],eax
    mov edi,6                   ; trace type6 : bloc filter-intra utilise
    mov esi,[r12+ST_MI_ROW]
    mov edx,[r12+ST_MI_COL]
    mov ecx,[r12+ST_MI_SIZE]
    mov r8d,eax
    xor r9d,r9d
    xor r10d,r10d
    xor r11d,r11d
    call A3Trace8
.done:
    pop r14
    pop r13
    pop rbx
    ret

; A3AngleDelta(edi=mode) -> eax
A3AngleDelta:
    cmp dword [r12+ST_MI_SIZE],3
    jb .zero
    cmp edi,1
    jb .zero
    cmp edi,8
    ja .zero
    lea eax,[rdi-1]
    A3SYM A3_CDFOFF_ANGLE,eax,8
    sub eax,3
    ret
.zero:
    xor eax,eax
    ret

; A3CflAlphas
A3CflAlphas:
    push rbx
    push r13
    push r14
    A3SYM A3_CDFOFF_CFLSIGN,0,9
    mov ebx,eax                 ; signs
    lea eax,[rbx+1]
    xor edx,edx
    mov ecx,3
    div ecx
    mov r13d,eax                ; signU
    mov r14d,edx                ; signV
    test r13d,r13d
    jz .v
    lea eax,[r13-1]
    lea eax,[rax+rax*2]
    add eax,r14d                ; ctx U
    A3SYM A3_CDFOFF_CFLALPHA,eax,17
    inc eax
    cmp r13d,1
    jne .ustore
    neg eax
.ustore:
    mov [r12+ST_CFLU],eax
.v:
    test r14d,r14d
    jz .done
    lea eax,[r14-1]
    lea eax,[rax+rax*2]
    add eax,r13d
    A3SYM A3_CDFOFF_CFLALPHA,eax,17
    inc eax
    cmp r14d,1
    jne .vstore
    neg eax
.vstore:
    mov [r12+ST_CFLV],eax
.done:
    pop r14
    pop r13
    pop rbx
    ret

; A3ReadBlockTxSize
A3ReadBlockTxSize:
    push rbx
    push r13
    push r14
    push r15
    lea rax,[A3_MAX_TX_RECT]
    mov ecx,[r12+ST_MI_SIZE]
    movzx r13d,byte [rax+rcx]   ; max_rect / tx courant
    cmp dword [r12+ST_MI_SIZE],0
    je .store
    cmp dword [r12+ST_TXMODE],2
    jne .store
    ; ctx above/left
    xor ebx,ebx                 ; ctx
    cmp dword [r12+ST_AVAILU],0
    je .ctxl
    mov ecx,5                   ; intertx
    mov edx,[r12+ST_MI_ROW]
    dec edx
    mov r8d,[r12+ST_MI_COL]
    call A3MiPtr
    movzx eax,byte [rax]
    lea rcx,[A3_TX_W]
    movzx r14d,byte [rcx+rax]   ; aboveW
    lea rcx,[A3_TX_W]
    movzx eax,byte [rcx+r13]
    cmp r14d,eax
    jb .ctxl
    inc ebx
.ctxl:
    cmp dword [r12+ST_AVAILL],0
    je .ctxdone
    mov ecx,5
    mov edx,[r12+ST_MI_ROW]
    mov r8d,[r12+ST_MI_COL]
    dec r8d
    call A3MiPtr
    movzx eax,byte [rax]
    lea rcx,[A3_TX_H]
    movzx r14d,byte [rcx+rax]
    lea rcx,[A3_TX_H]
    movzx eax,byte [rcx+r13]
    cmp r14d,eax
    jb .ctxdone
    inc ebx
.ctxdone:
    lea rax,[A3_MAX_TX_DEPTH]
    mov ecx,[r12+ST_MI_SIZE]
    movzx eax,byte [rax+rcx]    ; max_depth
    cmp eax,4
    je .tx64
    cmp eax,3
    je .tx32
    cmp eax,2
    je .tx16
    A3SYM A3_CDFOFF_TX8,ebx,3
    jmp .depth
.tx64:
    A3SYM A3_CDFOFF_TX64,ebx,4
    jmp .depth
.tx32:
    A3SYM A3_CDFOFF_TX32,ebx,4
    jmp .depth
.tx16:
    A3SYM A3_CDFOFF_TX16,ebx,4
.depth:
    mov r15d,eax
.splitloop:
    test r15d,r15d
    jz .store
    lea rax,[A3_SPLIT_TX]
    movzx r13d,byte [rax+r13]
    dec r15d
    jmp .splitloop
.store:
    mov [r12+ST_TXSIZE],r13d
    ; intertx par MI
    lea rax,[A3_NUM4_W]
    mov ecx,[r12+ST_MI_SIZE]
    movzx r14d,byte [rax+rcx]
    lea rax,[A3_NUM4_H]
    movzx r15d,byte [rax+rcx]
    xor ebx,ebx
.y:
    cmp ebx,r15d
    jae .done
    xor r13d,r13d
.x:
    cmp r13d,r14d
    jae .next
    mov eax,[r12+ST_MI_ROW]
    add eax,ebx
    cmp eax,[r12+ST_MI_ROWS]
    jae .skip
    mov eax,[r12+ST_MI_COL]
    add eax,r13d
    cmp eax,[r12+ST_MI_COLS]
    jae .skip
    mov ecx,5
    mov edx,[r12+ST_MI_ROW]
    add edx,ebx
    mov r8d,[r12+ST_MI_COL]
    add r8d,r13d
    call A3MiPtr
    mov ecx,[r12+ST_TXSIZE]
    mov [rax],cl
.skip:
    inc r13d
    jmp .x
.next:
    inc ebx
    jmp .y
.done:
    pop r15
    pop r14
    pop r13
    pop rbx
    ret

; A3ResetBlockContext(edi=bw4, esi=bh4)
A3ResetBlockContext:
    push rbx
    push r13
    push r14
    push r15
    mov r13d,edi
    mov r14d,esi
    xor r15d,r15d               ; plane
    mov ebx,1
    cmp dword [r12+ST_HASCHROMA],0
    je .planes
    mov ebx,3
.planes:
    cmp r15d,ebx
    jae .done
    xor r8d,r8d                 ; subx
    xor r9d,r9d                 ; suby
    test r15d,r15d
    jz .subs
    mov r8d,1
    mov r9d,1
.subs:
    mov eax,[r12+ST_MI_COL]
    mov ecx,r8d
    shr eax,cl
    mov edx,[r12+ST_MI_COL]
    add edx,r13d
    mov ecx,r8d
    shr edx,cl                  ; fin exclue
    mov esi,eax
.aloop:
    cmp esi,edx
    jae .adone
    cmp esi,[r12+ST_MI_COLS]
    jae .anext
    mov rax,[r12+ST_ABOVE_LVL]
    mov ecx,r15d
    imul ecx,[r12+ST_MI_COLS]
    add rcx,rsi
    mov byte [rax+rcx],0
    mov rax,[r12+ST_ABOVE_DC]
    mov byte [rax+rcx],0
.anext:
    inc esi
    jmp .aloop
.adone:
    mov eax,[r12+ST_MI_ROW]
    mov ecx,r9d
    shr eax,cl
    mov edx,[r12+ST_MI_ROW]
    add edx,r14d
    mov ecx,r9d
    shr edx,cl
    mov esi,eax
.lloop:
    cmp esi,edx
    jae .ldone
    cmp esi,[r12+ST_MI_ROWS]
    jae .lnext
    mov rax,[r12+ST_LEFT_LVL]
    mov ecx,r15d
    imul ecx,[r12+ST_MI_ROWS]
    add rcx,rsi
    mov byte [rax+rcx],0
    mov rax,[r12+ST_LEFT_DC]
    mov byte [rax+rcx],0
.lnext:
    inc esi
    jmp .lloop
.ldone:
    inc r15d
    jmp .planes
.done:
    pop r15
    pop r14
    pop r13
    pop rbx
    ret

section .rdata
A3_INTRA_MODE_CTX: db 0,1,2,3,4,4,4,4,3,0,1,2,0
A3_FI_TO_DIR: db 0,1,2,6,0     ; Filter_Intra_Mode_To_Intra_Dir (DC,V,H,D157,DC)
A3_FI_TAPS:                     ; Intra_Filter_Taps[5][8][7] (spec 7.11.2.3, ex avif-v48-c prouve)
    db -6,10,0,0,0,12,0,  -5,2,10,0,0,9,0,  -3,1,1,10,0,7,0
    db -3,1,1,2,10,5,0,   -4,6,0,0,0,2,12,  -3,2,6,0,0,2,9
    db -3,2,2,6,0,2,7,    -3,1,2,2,6,3,5
    db -10,16,0,0,0,10,0, -6,0,16,0,0,6,0,  -4,0,0,16,0,4,0
    db -2,0,0,0,16,2,0,   -10,16,0,0,0,0,10,-6,0,16,0,0,0,6
    db -4,0,0,16,0,0,4,   -2,0,0,0,16,0,2
    db -8,8,0,0,0,16,0,   -8,0,8,0,0,16,0,  -8,0,0,8,0,16,0
    db -8,0,0,0,8,16,0,   -4,4,0,0,0,0,16,  -4,0,4,0,0,0,16
    db -4,0,0,4,0,0,16,   -4,0,0,0,4,0,16
    db -2,8,0,0,0,10,0,   -1,3,8,0,0,6,0,   -1,2,3,8,0,4,0
    db 0,1,2,3,8,2,0,     -1,4,0,0,0,3,10,  -1,3,4,0,0,4,6
    db -1,2,3,4,0,4,4,    -1,2,2,3,4,3,3
    db -12,14,0,0,0,14,0, -10,0,14,0,0,12,0,-9,0,0,14,0,11,0
    db -8,0,0,0,14,10,0,  -10,12,0,0,0,0,14,-9,1,12,0,0,0,12
    db -8,0,0,12,0,1,11,  -7,0,0,1,12,1,9
section .text

%define ST_CUL   428
%define ST_DCCAT 432

; A3Plane(edi=plane) -> rax ptr, ecx stride
A3Plane:
    test edi,edi
    jnz .chroma
    mov rax,[r12+ST_PLANE0]
    mov ecx,[r12+ST_STRIDE0]
    ret
.chroma:
    mov rax,[r12+ST_PLANE1]
    cmp edi,1
    je .s
    mov rax,[r12+ST_PLANE2]
.s:
    mov ecx,[r12+ST_STRIDE1]
    ret

; A3GetTxSize(edi=plane) -> eax tx_sz
A3GetTxSize:
    test edi,edi
    jnz .chroma
    mov eax,[r12+ST_TXSIZE]
    ret
.chroma:
    lea rax,[A3_SUBSAMPLED]
    mov ecx,[r12+ST_MI_SIZE]
    lea ecx,[rcx*4+3]           ; subx=1,suby=1 -> +1*2+1
    movzx ecx,byte [rax+rcx]
    lea rax,[A3_MAX_TX_RECT]
    movzx eax,byte [rax+rcx]    ; uv_tx
    lea rcx,[A3_TX_W]
    movzx ecx,byte [rcx+rax]
    cmp ecx,64
    je .big
    lea rcx,[A3_TX_H]
    movzx ecx,byte [rcx+rax]
    cmp ecx,64
    je .big
    ret
.big:
    lea rcx,[A3_TX_W]
    movzx ecx,byte [rcx+rax]
    cmp ecx,16
    je .tx16x32
    lea rcx,[A3_TX_H]
    movzx ecx,byte [rcx+rax]
    cmp ecx,16
    je .tx32x16
    mov eax,3                   ; TX32
    ret
.tx16x32:
    mov eax,9
    ret
.tx32x16:
    mov eax,10
    ret

; A3Residual
; locaux: -4 plane, -8 txsz, -12 stepx, -16 stepy, -20 numw, -24 numh,
;         -28 basex, -32 basey, -36 y, -40 x
A3Residual:
    push rbp
    mov rbp,rsp
    sub rsp,56
    mov dword [rbp-4],0
.plane:
    mov eax,1
    cmp dword [r12+ST_HASCHROMA],0
    je .nplanes
    mov eax,3
.nplanes:
    cmp [rbp-4],eax
    jae .done
    mov edi,[rbp-4]
    call A3GetTxSize
    mov [rbp-8],eax
    lea rcx,[A3_TX_W]
    movzx eax,byte [rcx+rax]
    shr eax,2
    mov [rbp-12],eax
    mov eax,[rbp-8]
    lea rcx,[A3_TX_H]
    movzx eax,byte [rcx+rax]
    shr eax,2
    mov [rbp-16],eax
    ; plane_sz
    cmp dword [rbp-4],0
    je .psz0
    lea rax,[A3_SUBSAMPLED]
    mov ecx,[r12+ST_MI_SIZE]
    lea ecx,[rcx*4+3]
    movzx ecx,byte [rax+rcx]
    jmp .psz
.psz0:
    mov ecx,[r12+ST_MI_SIZE]
.psz:
    lea rax,[A3_NUM4_W]
    movzx eax,byte [rax+rcx]
    mov [rbp-20],eax
    lea rax,[A3_NUM4_H]
    movzx eax,byte [rax+rcx]
    mov [rbp-24],eax
    mov eax,[r12+ST_MI_COL]
    cmp dword [rbp-4],0
    je .bx
    shr eax,1
.bx:
    lea eax,[rax*4]
    mov [rbp-28],eax
    mov eax,[r12+ST_MI_ROW]
    cmp dword [rbp-4],0
    je .by
    shr eax,1
.by:
    lea eax,[rax*4]
    mov [rbp-32],eax
    mov dword [rbp-36],0
.yloop:
    mov eax,[rbp-36]
    cmp eax,[rbp-24]
    jae .nextplane
    mov dword [rbp-40],0
.xloop:
    mov eax,[rbp-40]
    cmp eax,[rbp-20]
    jae .nexty
    mov edi,[rbp-4]
    mov esi,[rbp-28]
    mov edx,[rbp-32]
    mov ecx,[rbp-8]
    mov r8d,[rbp-40]
    mov r9d,[rbp-36]
    call A3TransformBlock
    mov eax,[rbp-12]
    add [rbp-40],eax
    jmp .xloop
.nexty:
    mov eax,[rbp-16]
    add [rbp-36],eax
    jmp .yloop
.nextplane:
    inc dword [rbp-4]
    jmp .plane
.done:
    add rsp,56
    pop rbp
    ret

; A3TransformBlock(edi=plane, esi=base_x, edx=base_y, ecx=tx_sz,
;                  r8d=x, r9d=y)
; locaux: -4 plane,-8 sx,-12 sy,-16 txsz,-20 x,-24 y,-28 subx,-32 suby,
; -36 row,-40 col,-44 stepx,-48 stepy,-52 mode,-56 have_l,-60 have_a,
; -64 have_ar,-68 have_bl
A3TransformBlock:
    push rbp
    mov rbp,rsp
    sub rsp,88
    mov [rbp-4],edi
    mov [rbp-16],ecx
    mov [rbp-20],r8d
    mov [rbp-24],r9d
    lea eax,[r8*4]
    add eax,esi
    mov [rbp-8],eax
    lea eax,[r9*4]
    add eax,edx
    mov [rbp-12],eax
    xor eax,eax
    cmp dword [rbp-4],0
    setne al
    mov [rbp-28],eax
    mov [rbp-32],eax
    mov eax,[rbp-12]
    mov ecx,[rbp-32]
    shl eax,cl
    shr eax,2
    mov [rbp-36],eax            ; row
    mov eax,[rbp-8]
    mov ecx,[rbp-28]
    shl eax,cl
    shr eax,2
    mov [rbp-40],eax            ; col
    lea rax,[A3_TX_W]
    mov ecx,[rbp-16]
    movzx eax,byte [rax+rcx]
    shr eax,2
    mov [rbp-44],eax
    lea rax,[A3_TX_H]
    movzx eax,byte [rax+rcx]
    shr eax,2
    mov [rbp-48],eax
    ; bornes start
    mov eax,[r12+ST_MI_COLS]
    lea eax,[rax*4]
    mov ecx,[rbp-28]
    shr eax,cl
    cmp [rbp-8],eax
    jae .ret
    mov eax,[r12+ST_MI_ROWS]
    lea eax,[rax*4]
    mov ecx,[rbp-32]
    shr eax,cl
    cmp [rbp-12],eax
    jae .ret
    ; mode
    cmp dword [rbp-4],0
    je .modey
    cmp dword [r12+ST_UVMODE],13
    je .modecfl
    mov eax,[r12+ST_UVMODE]
    jmp .mode
.modecfl:
    xor eax,eax
    jmp .mode
.modey:
    mov eax,[r12+ST_YMODE]
.mode:
    mov [rbp-52],eax
    ; have_left / have_above
    cmp dword [rbp-4],0
    je .hl0
    mov eax,[r12+ST_AVAILLC]
    jmp .hl
.hl0:
    mov eax,[r12+ST_AVAILL]
.hl:
    cmp dword [rbp-20],0
    je .hl2
    mov eax,1
.hl2:
    mov [rbp-56],eax
    cmp dword [rbp-4],0
    je .ha0
    mov eax,[r12+ST_AVAILUC]
    jmp .ha
.ha0:
    mov eax,[r12+ST_AVAILU]
.ha:
    cmp dword [rbp-24],0
    je .ha2
    mov eax,1
.ha2:
    mov [rbp-60],eax
    ; blockdec : index ((v)+1)*18+(u+1)
    mov rcx,[r12+ST_BLOCKDEC]
    mov eax,[rbp-4]
    imul eax,324
    add rcx,rax
    mov eax,[rbp-36]
    and eax,15
    mov edx,[rbp-32]
    mov ecx,edx
    shr eax,cl
    dec eax
    inc eax                     ; (sub_row>>suby)-1+1
    imul eax,18
    mov edx,[rbp-40]
    and edx,15
    mov ecx,[rbp-28]
    shr edx,cl
    add edx,[rbp-44]
    inc edx
    add eax,edx
    mov rdx,[r12+ST_BLOCKDEC]
    mov ecx,[rbp-4]
    imul ecx,324
    add rdx,rcx
    movzx eax,byte [rdx+rax]
    mov [rbp-64],eax
    mov eax,[rbp-36]
    and eax,15
    mov ecx,[rbp-32]
    shr eax,cl
    add eax,[rbp-48]
    inc eax
    imul eax,18
    mov edx,[rbp-40]
    and edx,15
    mov ecx,[rbp-28]
    shr edx,cl                     ; (sub_col>>subx)-1+1
    add eax,edx
    mov rdx,[r12+ST_BLOCKDEC]
    mov ecx,[rbp-4]
    imul ecx,324
    add rdx,rcx
    movzx eax,byte [rdx+rax]
    mov [rbp-68],eax
    ; predict
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    mov edx,[rbp-12]
    mov ecx,[rbp-52]
    mov r8d,[rbp-56]
    mov r9d,[rbp-60]
    mov r10d,[rbp-64]
    mov r11d,[rbp-68]
    mov eax,[rbp-16]
    mov [r12+ST_TB_TXSZ],eax
    call A3PredictIntra
    cmp dword [rbp-4],0
    je .nocfl
    cmp dword [r12+ST_UVMODE],13
    jne .nocfl
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    mov edx,[rbp-12]
    mov ecx,[rbp-16]
    call A3PredictCfl
.nocfl:
    cmp dword [rbp-4],0
    jne .noluma
    mov eax,[rbp-44]
    lea eax,[rax*4]
    add eax,[rbp-8]
    mov [r12+ST_MAXLUMAW],eax
    mov eax,[rbp-48]
    lea eax,[rax*4]
    add eax,[rbp-12]
    mov [r12+ST_MAXLUMAH],eax
.noluma:
    cmp dword [r12+ST_SKIP],0
    jne .mark
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    mov edx,[rbp-12]
    mov ecx,[rbp-16]
    call A3Coeffs
    test eax,eax
    jz .mark
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    mov edx,[rbp-12]
    mov ecx,[rbp-16]
    call A3Reconstruct
.mark:
    ; marquer blockdec
    mov rdx,[r12+ST_BLOCKDEC]
    mov ecx,[rbp-4]
    imul ecx,324
    add rdx,rcx
    xor r8d,r8d                 ; i
.marky:
    cmp r8d,[rbp-48]
    jae .ret
    xor r9d,r9d                 ; j
.markx:
    cmp r9d,[rbp-44]
    jae .marknext
    mov eax,[rbp-36]
    and eax,15
    mov ecx,[rbp-32]
    shr eax,cl
    add eax,r8d
    inc eax
    imul eax,18
    mov ecx,[rbp-40]
    and ecx,15
    push rcx
    mov ecx,[rbp-28]
    mov r10d,[rsp]
    shr r10d,cl
    pop rcx
    add r10d,r9d
    inc r10d
    add eax,r10d
    mov byte [rdx+rax],1
    inc r9d
    jmp .markx
.marknext:
    inc r8d
    jmp .marky
.ret:
    add rsp,88
    pop rbp
    ret

; ============================================================================
; Intra edge filter / upsample (spec 7.11.2.7 a 7.11.2.12, v49 edge).
; Aucune syntaxe par bloc : enable_intra_edge_filter est un bit de
; sequence ; par tx directionnel, filterType (7.11.2.8) derive des
; modes des blocs voisins, la force (7.11.2.9) et l'upsample
; (7.11.2.10) de w+h, filterType et pAngle-90 / pAngle-180.
; Bords : buf[i] a [ptr+i+1], buf[-1] a [ptr], buf[-2] a [ptr-1].
; Helpers : preservent rbx/rbp/r13-r15/r12, ecrasent le reste.
; ============================================================================

; A3EdgeStrength(edi=w, esi=h, edx=filterType, ecx=delta) -> eax 0..3
; Spec 7.11.2.9.
A3EdgeStrength:
    mov r8d,ecx                 ; d = Abs(delta)
    test r8d,r8d
    jns .d
    neg r8d
.d:
    lea r9d,[rdi+rsi]           ; blkWh = w+h
    xor eax,eax
    test edx,edx
    jnz .ft1
    cmp r9d,8
    ja .f0_12
    cmp r8d,56
    jb .done
    mov eax,1
    ret
.f0_12:
    cmp r9d,12
    ja .f0_16
    cmp r8d,40
    jb .done
    mov eax,1
    ret
.f0_16:
    cmp r9d,16
    ja .f0_24
    cmp r8d,40
    jb .done
    mov eax,1
    ret
.f0_24:
    cmp r9d,24
    ja .f0_32
    cmp r8d,8
    jb .done
    mov eax,1
    cmp r8d,16
    jb .done
    mov eax,2
    cmp r8d,32
    jb .done
    mov eax,3
    ret
.f0_32:
    cmp r9d,32
    ja .s3
    mov eax,1
    cmp r8d,4
    jb .done
    mov eax,2
    cmp r8d,32
    jb .done
    mov eax,3
    ret
.s3:
    mov eax,3
    ret
.ft1:
    cmp r9d,8
    ja .f1_16
    cmp r8d,40
    jb .done
    mov eax,1
    cmp r8d,64
    jb .done
    mov eax,2
    ret
.f1_16:
    cmp r9d,16
    ja .f1_24
    cmp r8d,20
    jb .done
    mov eax,1
    cmp r8d,48
    jb .done
    mov eax,2
    ret
.f1_24:
    cmp r9d,24
    ja .s3
    cmp r8d,4
    jb .done
    mov eax,3
.done:
    ret

; A3EdgeUpsampleSel(edi=w, esi=h, edx=filterType, ecx=delta) -> eax 0/1
; Spec 7.11.2.10.
A3EdgeUpsampleSel:
    mov eax,ecx                 ; d = Abs(delta)
    test eax,eax
    jns .d
    neg eax
.d:
    test eax,eax
    jz .no
    cmp eax,40
    jae .no
    lea eax,[rdi+rsi]           ; blkWh
    test edx,edx
    jnz .ft1
    cmp eax,16
    jbe .yes
    jmp .no
.ft1:
    cmp eax,8
    ja .no
.yes:
    mov eax,1
    ret
.no:
    xor eax,eax
    ret

; A3EdgeFilter(rdi=buf, esi=sz, edx=strength) : spec 7.11.2.12.
; sz <= 129 par construction (w,h <= 64) ; garde dure a 160.
A3EdgeFilter:
    test edx,edx
    jz .ret
    cmp esi,1
    jbe .ret
    cmp esi,160
    ja .ret                     ; impossible, jamais d'acces hors bornes
    push rbx
    push r13
    push r14
    push r15
    sub rsp,192
    mov rbx,rdi                 ; buf
    mov r13d,esi                ; sz
    lea r15,[A3_EDGE_KERNEL]
    lea eax,[rdx-1]
    lea r15,[r15+rax*4]
    add r15,rax                 ; noyau[strength-1] (5 octets)
    xor ecx,ecx                 ; copie edge[k]=buf[k-1], k=0..sz-1
.copy:
    cmp ecx,r13d
    jae .copied
    mov al,[rbx+rcx]
    mov [rsp+rcx],al
    inc ecx
    jmp .copy
.copied:
    mov r14d,1                  ; i
.iloop:
    cmp r14d,r13d
    jae .done
    xor r9d,r9d                 ; s
    xor r8d,r8d                 ; j
.jloop:
    cmp r8d,5
    jae .store
    lea edx,[r14+r8-2]          ; k = Clip3(0, sz-1, i-2+j)
    test edx,edx
    jns .k1
    xor edx,edx
.k1:
    cmp edx,r13d
    jb .k2
    lea edx,[r13-1]
.k2:
    movzx eax,byte [rsp+rdx]    ; edge[k]
    movzx ecx,byte [r15+r8]     ; noyau[j]
    imul eax,ecx
    add r9d,eax
    inc r8d
    jmp .jloop
.store:
    lea eax,[r9+8]
    shr eax,4                   ; (s+8)>>4
    mov [rbx+r14],al            ; buf[i-1] a ptr+i
    inc r14d
    jmp .iloop
.done:
    add rsp,192
    pop r15
    pop r14
    pop r13
    pop rbx
.ret:
    ret

; A3EdgeUpsample(rdi=buf, esi=numPx) : spec 7.11.2.11.
; numPx <= 16 quand la selection (7.11.2.10) l'autorise (w+h <= 16) ;
; garde dure a 64. Ecrit buf[-2..2*numPx-2].
A3EdgeUpsample:
    cmp esi,0
    jle .ret
    cmp esi,64
    ja .ret                     ; impossible, jamais d'acces hors bornes
    push rbx
    push r13
    push r14
    sub rsp,96
    mov rbx,rdi                 ; buf
    mov r13d,esi                ; numPx
    mov al,[rbx]                ; dup[0] = dup[1] = buf[-1]
    mov [rsp],al
    mov [rsp+1],al
    xor ecx,ecx                 ; dup[i+2] = buf[i], i=0..numPx-1
.copy:
    cmp ecx,r13d
    jae .copied
    mov al,[rbx+rcx+1]
    mov [rsp+rcx+2],al
    inc ecx
    jmp .copy
.copied:
    mov eax,r13d
    mov cl,[rbx+rax]            ; dup[numPx+2] = buf[numPx-1]
    mov [rsp+rax+2],cl
    mov al,[rsp]
    mov [rbx-1],al              ; buf[-2] = dup[0]
    xor r14d,r14d               ; i
.iloop:
    cmp r14d,r13d
    jae .done
    movzx eax,byte [rsp+r14]    ; s = -dup[i] + 9*dup[i+1]
    neg eax                     ;     + 9*dup[i+2] - dup[i+3]
    movzx ecx,byte [rsp+r14+1]
    lea ecx,[rcx+rcx*8]
    add eax,ecx
    movzx ecx,byte [rsp+r14+2]
    lea ecx,[rcx+rcx*8]
    add eax,ecx
    movzx ecx,byte [rsp+r14+3]
    sub eax,ecx
    add eax,8
    sar eax,4                   ; Round2(s,4)
    test eax,eax                ; Clip1
    jns .clip1
    xor eax,eax
.clip1:
    cmp eax,255
    jbe .clip2
    mov eax,255
.clip2:
    lea edx,[r14*2]
    mov [rbx+rdx],al            ; buf[2*i-1] a ptr+2*i
    movzx eax,byte [rsp+r14+2]
    mov [rbx+rdx+1],al          ; buf[2*i] a ptr+2*i+1
    inc r14d
    jmp .iloop
.done:
    add rsp,96
    pop r14
    pop r13
    pop rbx
.ret:
    ret

; A3IsSmooth(edi=plane, esi=r, edx=c) -> eax 1 si mode voisin smooth.
; Spec 7.11.2.8 is_smooth (intra seulement : pas de RefFrames a tester).
; Bornes defensives : hors grille = 0 (impossible en partition valide).
A3IsSmooth:
    test esi,esi
    js .no
    cmp esi,[r12+ST_MI_ROWS]
    jae .no
    test edx,edx
    js .no
    cmp edx,[r12+ST_MI_COLS]
    jae .no
    xor ecx,ecx                 ; tableau MI 0 = YModes
    test edi,edi
    jz .tab
    mov ecx,1                   ; tableau MI 1 = UVModes
.tab:
    mov r8d,edx                 ; c
    mov edx,esi                 ; r
    call A3MiPtr
    movzx eax,byte [rax]
    cmp eax,9                   ; SMOOTH / SMOOTH_V / SMOOTH_H
    jb .no
    cmp eax,11
    ja .no
    mov eax,1
    ret
.no:
    xor eax,eax
    ret

; A3FilterType(edi=plane) -> eax filterType 0/1. Spec 7.11.2.8
; get_filter_type : MiRow/MiCol et Avail* du BLOC (pas du tx), modes
; des blocs au-dessus / a gauche, ajustements chroma 4:2:0
; (subsampling_x = subsampling_y = 1 dans le sous-ensemble).
A3FilterType:
    push rbx
    push r13
    mov ebx,edi                 ; plane
    xor r13d,r13d               ; aboveSmooth | leftSmooth
    test ebx,ebx
    jnz .au_chroma
    cmp dword [r12+ST_AVAILU],0
    je .left
    jmp .above
.au_chroma:
    cmp dword [r12+ST_AVAILUC],0
    je .left
.above:
    mov esi,[r12+ST_MI_ROW]
    dec esi                     ; r = MiRow-1
    mov edx,[r12+ST_MI_COL]     ; c = MiCol
    test ebx,ebx
    jz .above_call
    test dword [r12+ST_MI_COL],1
    jnz .above_r
    inc edx                     ; subsx && !(MiCol&1) : c++
.above_r:
    test dword [r12+ST_MI_ROW],1
    jz .above_call
    dec esi                     ; subsy && (MiRow&1) : r--
.above_call:
    mov edi,ebx
    call A3IsSmooth
    or r13d,eax
.left:
    test ebx,ebx
    jnz .al_chroma
    cmp dword [r12+ST_AVAILL],0
    je .done
    jmp .left_go
.al_chroma:
    cmp dword [r12+ST_AVAILLC],0
    je .done
.left_go:
    mov esi,[r12+ST_MI_ROW]     ; r = MiRow
    mov edx,[r12+ST_MI_COL]
    dec edx                     ; c = MiCol-1
    test ebx,ebx
    jz .left_call
    test dword [r12+ST_MI_COL],1
    jz .left_r
    dec edx                     ; subsx && (MiCol&1) : c--
.left_r:
    test dword [r12+ST_MI_ROW],1
    jnz .left_call
    inc esi                     ; subsy && !(MiRow&1) : r++
.left_call:
    mov edi,ebx
    call A3IsSmooth
    or r13d,eax
.done:
    mov eax,r13d
    pop r13
    pop rbx
    ret

section .rdata
A3_EDGE_KERNEL: db 0,4,8,4,0, 0,5,6,5,0, 2,4,4,4,2 ; Intra_Edge_Kernel
section .text

; A3PredictIntra(edi=plane, esi=x, edx=y, ecx=mode, r8d=have_left,
;   r9d=have_above, r10d=have_above_right, r11d=have_below_left)
; tx_sz dans ST_TB_TXSZ. Bords dans ST_EDGEA/ST_EDGEL (index+1).
; locaux: -4 plane,-8 x,-12 y,-16 mode,-20 hl,-24 ha,-28 har,-32 hbl,
; -36 w,-40 h,-44 log2w,-48 log2h,-52 corner,-56 p_angle,-60 dx,-64 dy,
; -68 i,-72 j ; -80 ptr plan q, -88 stride q ;
; -92 upsampleAbove,-96 upsampleLeft,-100 filterType,
; -104 strengthAbove,-108 strengthLeft (v49 edge)
A3PredictIntra:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,128
    mov [rbp-4],edi
    mov [rbp-8],esi
    mov [rbp-12],edx
    mov [rbp-16],ecx
    mov [rbp-20],r8d
    mov [rbp-24],r9d
    mov [rbp-28],r10d
    mov [rbp-32],r11d
    mov ecx,[r12+ST_TB_TXSZ]
    lea rax,[A3_TX_W]
    movzx eax,byte [rax+rcx]
    mov [rbp-36],eax
    lea rax,[A3_TX_H]
    movzx eax,byte [rax+rcx]
    mov [rbp-40],eax
    lea rax,[A3_TX_W_LOG2]
    movzx eax,byte [rax+rcx]
    mov [rbp-44],eax
    lea rax,[A3_TX_H_LOG2]
    movzx eax,byte [rax+rcx]
    mov [rbp-48],eax
    call A3Plane                ; edi=plane encore
    mov [rbp-80],rax
    mov [rbp-88],rcx
    ; ---- bord above ----
    cmp dword [rbp-24],0
    jne .above_real
    cmp dword [rbp-20],0
    je .above_127
    ; v = px(x-1,y)
    mov rax,[rbp-80]
    mov ecx,[rbp-12]
    imul rcx,[rbp-88]
    add ecx,[rbp-8]
    movzx ebx,byte [rax+rcx-1]
    jmp .above_fill
.above_127:
    mov ebx,127
.above_fill:
    mov rdi,[r12+ST_EDGEA]
    mov ecx,[rbp-36]
    add ecx,[rbp-40]
    lea rdi,[rdi+1]
    mov eax,ebx
    rep stosb
    jmp .left_edge
.above_real:
    ; limit = min(max_x, x + (har?2w:w) - 1)
    mov eax,[r12+ST_MI_COLS]
    lea eax,[rax*4]
    cmp dword [rbp-4],0
    je .ar1
    shr eax,1
.ar1:
    dec eax                     ; max_x
    mov ecx,[rbp-36]
    cmp dword [rbp-28],0
    je .ar2
    lea ecx,[rcx*2]
.ar2:
    add ecx,[rbp-8]
    dec ecx
    cmp ecx,eax
    jle .ar3
    mov ecx,eax
.ar3:                           ; ecx=limit
    xor r13d,r13d               ; i
.arloop:
    mov eax,[rbp-36]
    add eax,[rbp-40]
    cmp r13d,eax
    jae .left_edge
    mov eax,[rbp-8]
    add eax,r13d
    cmp eax,ecx
    jle .ar4
    mov eax,ecx
.ar4:
    mov rdx,[rbp-80]
    mov esi,[rbp-12]
    dec esi
    imul rsi,[rbp-88]
    add rsi,rax
    movzx eax,byte [rdx+rsi]
    mov rdx,[r12+ST_EDGEA]
    mov [rdx+r13+1],al
    inc r13d
    jmp .arloop
.left_edge:
    cmp dword [rbp-20],0
    jne .left_real
    cmp dword [rbp-24],0
    je .left_129
    mov rax,[rbp-80]
    mov ecx,[rbp-12]
    dec ecx
    imul rcx,[rbp-88]
    add ecx,[rbp-8]
    movzx ebx,byte [rax+rcx]
    jmp .left_fill
.left_129:
    mov ebx,129
.left_fill:
    mov rdi,[r12+ST_EDGEL]
    mov ecx,[rbp-36]
    add ecx,[rbp-40]
    lea rdi,[rdi+1]
    mov eax,ebx
    rep stosb
    jmp .corner
.left_real:
    mov eax,[r12+ST_MI_ROWS]
    lea eax,[rax*4]
    cmp dword [rbp-4],0
    je .lr1
    shr eax,1
.lr1:
    dec eax                     ; max_y
    mov ecx,[rbp-40]
    cmp dword [rbp-32],0
    je .lr2
    lea ecx,[rcx*2]
.lr2:
    add ecx,[rbp-12]
    dec ecx
    cmp ecx,eax
    jle .lr3
    mov ecx,eax
.lr3:
    xor r13d,r13d
.lrloop:
    mov eax,[rbp-36]
    add eax,[rbp-40]
    cmp r13d,eax
    jae .corner
    mov eax,[rbp-12]
    add eax,r13d
    cmp eax,ecx
    jle .lr4
    mov eax,ecx
.lr4:
    imul rax,[rbp-88]
    mov esi,[rbp-8]
    dec esi
    add rax,rsi
    mov rdx,[rbp-80]
    movzx eax,byte [rdx+rax]
    mov rdx,[r12+ST_EDGEL]
    mov [rdx+r13+1],al
    inc r13d
    jmp .lrloop
.corner:
    cmp dword [rbp-24],0
    je .c_noabove
    cmp dword [rbp-20],0
    je .c_above
    mov rax,[rbp-80]
    mov ecx,[rbp-12]
    dec ecx
    imul rcx,[rbp-88]
    add ecx,[rbp-8]
    movzx eax,byte [rax+rcx-1]
    jmp .c_store
.c_above:
    mov rax,[rbp-80]
    mov ecx,[rbp-12]
    dec ecx
    imul rcx,[rbp-88]
    add ecx,[rbp-8]
    movzx eax,byte [rax+rcx]
    jmp .c_store
.c_noabove:
    cmp dword [rbp-20],0
    je .c_128
    mov rax,[rbp-80]
    mov ecx,[rbp-12]
    imul rcx,[rbp-88]
    add ecx,[rbp-8]
    movzx eax,byte [rax+rcx-1]
    jmp .c_store
.c_128:
    mov eax,128
.c_store:
    mov [rbp-52],eax
    mov rcx,[r12+ST_EDGEA]
    mov [rcx],al
    mov rcx,[r12+ST_EDGEL]
    mov [rcx],al
    ; ---- modes ----
    cmp dword [rbp-4],0         ; filter-intra : plan luma uniquement
    jne .modes
    cmp dword [r12+ST_USEFI],0
    jne .filterintra
.modes:
    mov eax,[rbp-16]
    cmp eax,1
    jb .dc
    cmp eax,8
    jbe .directional
    cmp eax,11
    jbe .smooth
    jmp .paeth
    ; ---------- directionnel ----------
.directional:
    lea rax,[A3_MODE_TO_ANGLE]
    mov ecx,[rbp-16]
    movzx eax,byte [rax+rcx]
    cmp dword [rbp-4],0
    je .angy
    mov ecx,[r12+ST_ANGLEUV]
    jmp .ang
.angy:
    mov ecx,[r12+ST_ANGLEY]
.ang:
    lea ecx,[rcx+rcx*2]
    add eax,ecx
    mov [rbp-56],eax            ; p_angle
    mov dword [rbp-60],0
    mov dword [rbp-64],0
    mov dword [rbp-92],0        ; upsampleAbove
    mov dword [rbp-96],0        ; upsampleLeft
    mov dword [rbp-100],0       ; filterType
    mov dword [rbp-104],0       ; strengthAbove
    mov dword [rbp-108],0       ; strengthLeft
    ; ---- intra edge filter + upsample (7.11.2.4) ----
    cmp dword [r12+ST_EDGE_EN],0
    je .d_dx
    cmp eax,90
    je .d_dx
    cmp eax,180
    je .d_dx
    ; filter corner (7.11.2.7) si 90<pAngle<180 et w+h>=24
    cmp eax,90
    jbe .d_ft
    cmp eax,180
    jae .d_ft
    mov ecx,[rbp-36]
    add ecx,[rbp-40]
    cmp ecx,24
    jb .d_ft
    mov rdx,[r12+ST_EDGEL]
    movzx eax,byte [rdx+1]      ; LeftCol[0]*5
    imul eax,5
    mov rdx,[r12+ST_EDGEA]
    movzx ecx,byte [rdx]        ; AboveRow[-1]*6
    imul ecx,6
    add eax,ecx
    movzx ecx,byte [rdx+1]      ; AboveRow[0]*5
    imul ecx,5
    add eax,ecx
    mov ecx,4
    call A3Round2               ; Round2(s,4)
    mov [rbp-52],eax
    mov rdx,[r12+ST_EDGEA]
    mov [rdx],al                ; AboveRow[-1]
    mov rdx,[r12+ST_EDGEL]
    mov [rdx],al                ; LeftCol[-1]
.d_ft:
    mov edi,[rbp-4]             ; plane
    call A3FilterType
    mov [rbp-100],eax
    ; bord above : force puis filtre si haveAbove
    cmp dword [rbp-24],0
    je .d_left_f
    mov edi,[rbp-36]
    mov esi,[rbp-40]
    mov edx,[rbp-100]
    mov ecx,[rbp-56]
    sub ecx,90
    call A3EdgeStrength
    mov [rbp-104],eax
    mov eax,[r12+ST_MI_COLS]    ; maxX = (MiCols*4>>subx)-1
    lea eax,[rax*4]
    cmp dword [rbp-4],0
    je .d_maxx
    shr eax,1
.d_maxx:
    dec eax
    sub eax,[rbp-8]
    inc eax                     ; maxX-x+1
    cmp eax,[rbp-36]
    jle .d_npa
    mov eax,[rbp-36]            ; numPx = Min(w, maxX-x+1)
.d_npa:
    cmp dword [rbp-56],90
    jae .d_npa2
    add eax,[rbp-40]            ; + (pAngle<90 ? h : 0)
.d_npa2:
    inc eax                     ; + 1
    mov esi,eax
    mov rdi,[r12+ST_EDGEA]
    mov edx,[rbp-104]
    call A3EdgeFilter
.d_left_f:
    cmp dword [rbp-20],0
    je .d_up_a
    mov edi,[rbp-36]
    mov esi,[rbp-40]
    mov edx,[rbp-100]
    mov ecx,[rbp-56]
    sub ecx,180
    call A3EdgeStrength
    mov [rbp-108],eax
    mov eax,[r12+ST_MI_ROWS]    ; maxY = (MiRows*4>>suby)-1
    lea eax,[rax*4]
    cmp dword [rbp-4],0
    je .d_maxy
    shr eax,1
.d_maxy:
    dec eax
    sub eax,[rbp-12]
    inc eax                     ; maxY-y+1
    cmp eax,[rbp-40]
    jle .d_npl
    mov eax,[rbp-40]            ; numPx = Min(h, maxY-y+1)
.d_npl:
    cmp dword [rbp-56],180
    jbe .d_npl2
    add eax,[rbp-36]            ; + (pAngle>180 ? w : 0)
.d_npl2:
    inc eax                     ; + 1
    mov esi,eax
    mov rdi,[r12+ST_EDGEL]
    mov edx,[rbp-108]
    call A3EdgeFilter
.d_up_a:
    mov edi,[rbp-36]
    mov esi,[rbp-40]
    mov edx,[rbp-100]
    mov ecx,[rbp-56]
    sub ecx,90
    call A3EdgeUpsampleSel
    mov [rbp-92],eax
    test eax,eax
    jz .d_up_l
    mov esi,[rbp-36]            ; numPx = w + (pAngle<90 ? h : 0)
    cmp dword [rbp-56],90
    jae .d_up_a2
    add esi,[rbp-40]
.d_up_a2:
    mov rdi,[r12+ST_EDGEA]
    call A3EdgeUpsample
.d_up_l:
    mov edi,[rbp-36]
    mov esi,[rbp-40]
    mov edx,[rbp-100]
    mov ecx,[rbp-56]
    sub ecx,180
    call A3EdgeUpsampleSel
    mov [rbp-96],eax
    test eax,eax
    jz .d_trace
    mov esi,[rbp-40]            ; numPx = h + (pAngle>180 ? w : 0)
    cmp dword [rbp-56],180
    jbe .d_up_l2
    add esi,[rbp-36]
.d_up_l2:
    mov rdi,[r12+ST_EDGEL]
    call A3EdgeUpsample
.d_trace:
    mov edi,9
    mov esi,[rbp-36]
    shl esi,8
    mov eax,[rbp-40]
    shl eax,16
    or esi,eax
    mov eax,[rbp-16]
    shl eax,24
    or esi,eax
    or esi,[rbp-4]              ; plane|w<<8|h<<16|mode<<24
    mov edx,[rbp-56]            ; pAngle
    mov ecx,[rbp-100]           ; filterType
    mov r8d,[rbp-104]           ; strengthAbove
    cmp dword [rbp-24],0
    jne .d_tr_a
    mov r8d,-1                  ; pas de bord above
.d_tr_a:
    mov r9d,[rbp-108]           ; strengthLeft
    cmp dword [rbp-20],0
    jne .d_tr_l
    mov r9d,-1                  ; pas de bord left
.d_tr_l:
    mov r10d,[rbp-92]           ; upsampleAbove
    mov r11d,[rbp-96]           ; upsampleLeft
    call A3Trace8
.d_dx:
    mov eax,[rbp-56]
    cmp eax,90
    jae .d1
    lea rcx,[A3_DR_DERIV]
    movzx eax,word [rcx+rax*2]
    mov [rbp-60],eax
    jmp .dpix
.d1:
    cmp eax,90
    je .dpix
    cmp eax,180
    jae .d2
    mov ecx,180
    sub ecx,eax
    lea rdx,[A3_DR_DERIV]
    movzx ecx,word [rdx+rcx*2]
    mov [rbp-60],ecx
    mov ecx,eax
    sub ecx,90
    movzx ecx,word [rdx+rcx*2]
    mov [rbp-64],ecx
    jmp .dpix
.d2:
    cmp eax,180
    je .dpix
    mov ecx,270
    sub ecx,eax
    lea rdx,[A3_DR_DERIV]
    movzx ecx,word [rdx+rcx*2]
    mov [rbp-64],ecx
.dpix:
    mov dword [rbp-68],0        ; i
.di:
    mov eax,[rbp-68]
    cmp eax,[rbp-40]
    jae .done
    mov dword [rbp-72],0        ; j
.dj:
    mov eax,[rbp-72]
    cmp eax,[rbp-36]
    jae .dnexti
    mov eax,[rbp-56]
    cmp eax,90
    jb .d_lt90
    je .d_eq90
    cmp eax,180
    jb .d_mid
    je .d_eq180
    ; >180 : idx=(j+1)*dy, base=(idx>>(6-upL))+(i<<upL),
    ; shift=((idx<<upL)>>1)&0x1F
    mov eax,[rbp-72]
    inc eax
    imul eax,[rbp-64]           ; idx
    mov ecx,eax
    cmp dword [rbp-96],0
    je .d_gt_sh
    shl ecx,1
.d_gt_sh:
    sar ecx,1
    and ecx,0x1F                ; shift
    cmp dword [rbp-96],0
    je .d_gt_b0
    sar eax,5
    mov edx,[rbp-68]
    lea edx,[rdx*2]
    add eax,edx                 ; base, upsampleLeft=1
    jmp .d_gt_done
.d_gt_b0:
    sar eax,6
    add eax,[rbp-68]            ; base, upsampleLeft=0
.d_gt_done:
    mov rdx,[r12+ST_EDGEL]
    jmp .d_interp
.d_lt90:
    mov eax,[rbp-68]
    inc eax
    imul eax,[rbp-60]           ; idx=(i+1)*dx
    mov ecx,eax
    cmp dword [rbp-92],0
    je .d_lt_sh
    shl ecx,1
.d_lt_sh:
    sar ecx,1
    and ecx,0x1F                ; shift=((idx<<upA)>>1)&0x1F
    cmp dword [rbp-92],0
    je .d_lt_b0
    sar eax,5
    mov edx,[rbp-72]
    lea edx,[rdx*2]
    add eax,edx                 ; base=(idx>>5)+(j<<1)
    jmp .d_lt_max
.d_lt_b0:
    sar eax,6
    add eax,[rbp-72]            ; base=(idx>>6)+j
.d_lt_max:
    mov edx,[rbp-36]
    add edx,[rbp-40]
    dec edx                     ; w+h-1
    cmp dword [rbp-92],0
    je .d_lt_cmp
    lea edx,[rdx*2]             ; maxBase=(w+h-1)<<upA
.d_lt_cmp:
    cmp eax,edx
    jae .d_maxbase
    mov rdx,[r12+ST_EDGEA]
    jmp .d_interp
.d_maxbase:
    mov eax,edx
    mov rdx,[r12+ST_EDGEA]
    movzx ebx,byte [rdx+rax+1]
    jmp .d_store
.d_eq90:
    mov rdx,[r12+ST_EDGEA]
    mov eax,[rbp-72]
    movzx ebx,byte [rdx+rax+1]
    jmp .d_store
.d_eq180:
    mov rdx,[r12+ST_EDGEL]
    mov eax,[rbp-68]
    movzx ebx,byte [rdx+rax+1]
    jmp .d_store
.d_mid:
    mov eax,[rbp-72]
    shl eax,6
    mov ecx,[rbp-68]
    inc ecx
    imul ecx,[rbp-60]
    sub eax,ecx                 ; idx=(j<<6)-(i+1)*dx
    mov ecx,eax
    cmp dword [rbp-92],0
    je .d_mid_b0
    sar ecx,5                   ; base=idx>>(6-upA), upA=1
    jmp .d_mid_cmp
.d_mid_b0:
    sar ecx,6                   ; base, upA=0
.d_mid_cmp:
    mov edx,-1                  ; seuil -(1<<upA)
    cmp dword [rbp-92],0
    je .d_mid_thr
    mov edx,-2
.d_mid_thr:
    cmp ecx,edx
    jl .d_mid_left
    mov edx,eax
    cmp dword [rbp-92],0
    je .d_mid_sh
    shl edx,1
.d_mid_sh:
    sar edx,1
    and edx,0x1F                ; shift=((idx<<upA)>>1)&0x1F
    mov eax,ecx
    mov ecx,edx
    mov rdx,[r12+ST_EDGEA]
    jmp .d_interp
.d_mid_left:
    mov eax,[rbp-68]
    shl eax,6
    mov ecx,[rbp-72]
    inc ecx
    imul ecx,[rbp-64]
    sub eax,ecx                 ; idx=(i<<6)-(j+1)*dy
    mov ecx,eax
    cmp dword [rbp-96],0
    je .d_ml_sh
    shl ecx,1
.d_ml_sh:
    sar ecx,1
    and ecx,0x1F                ; shift=((idx<<upL)>>1)&0x1F
    cmp dword [rbp-96],0
    je .d_ml_b0
    sar eax,5                   ; base=idx>>(6-upL), upL=1
    jmp .d_ml_done
.d_ml_b0:
    sar eax,6                   ; base, upL=0
.d_ml_done:
    mov rdx,[r12+ST_EDGEL]
    jmp .d_interp
.d_interp:                      ; eax=base, ecx=shift, rdx=bord
    movsxd rax,eax
    movzx ebx,byte [rdx+rax+1]
    mov esi,32
    sub esi,ecx
    imul ebx,esi
    movzx esi,byte [rdx+rax+2]
    imul esi,ecx
    add ebx,esi
    mov eax,ebx
    mov ecx,5
    call A3Round2
    mov ebx,eax
.d_store:
    mov rax,[rbp-80]
    mov ecx,[rbp-12]
    add ecx,[rbp-68]
    imul rcx,[rbp-88]
    add ecx,[rbp-8]
    add ecx,[rbp-72]
    mov [rax+rcx],bl
    inc dword [rbp-72]
    jmp .dj
.dnexti:
    inc dword [rbp-68]
    jmp .di
    ; ---------- smooth ----------
.smooth:
    mov dword [rbp-68],0
.si:
    mov eax,[rbp-68]
    cmp eax,[rbp-40]
    jae .done
    mov dword [rbp-72],0
.sj:
    mov eax,[rbp-72]
    cmp eax,[rbp-36]
    jae .snexti
    mov eax,[rbp-16]
    cmp eax,9
    je .s_both
    cmp eax,10
    je .s_v
    ; smooth_h : sw=weights[log2w][j]
    mov edi,[rbp-44]
    mov esi,[rbp-72]
    call A3SmWeight
    mov ebx,eax                 ; sw
    mov rdx,[r12+ST_EDGEL]
    mov eax,[rbp-68]
    movzx eax,byte [rdx+rax+1]
    imul eax,ebx
    mov ecx,256
    sub ecx,ebx
    mov rdx,[r12+ST_EDGEA]
    mov esi,[rbp-36]
    dec esi
    movzx esi,byte [rdx+rsi+1]
    imul esi,ecx
    add eax,esi
    mov ecx,8
    call A3Round2
    mov ebx,eax
    jmp .s_store
.s_v:
    mov edi,[rbp-48]
    mov esi,[rbp-68]
    call A3SmWeight
    mov ebx,eax
    mov rdx,[r12+ST_EDGEA]
    mov eax,[rbp-72]
    movzx eax,byte [rdx+rax+1]
    imul eax,ebx
    mov ecx,256
    sub ecx,ebx
    mov rdx,[r12+ST_EDGEL]
    mov esi,[rbp-40]
    dec esi
    movzx esi,byte [rdx+rsi+1]
    imul esi,ecx
    add eax,esi
    mov ecx,8
    call A3Round2
    mov ebx,eax
    jmp .s_store
.s_both:
    mov edi,[rbp-48]
    mov esi,[rbp-68]
    call A3SmWeight
    mov r13d,eax                ; swy
    mov edi,[rbp-44]
    mov esi,[rbp-72]
    call A3SmWeight
    mov r14d,eax                ; swx
    mov rdx,[r12+ST_EDGEA]
    mov eax,[rbp-72]
    movzx eax,byte [rdx+rax+1]
    imul eax,r13d
    mov ebx,eax
    mov ecx,256
    sub ecx,r13d
    mov rdx,[r12+ST_EDGEL]
    mov esi,[rbp-40]
    dec esi
    movzx esi,byte [rdx+rsi+1]
    imul esi,ecx
    add ebx,esi
    mov eax,[rbp-68]
    movzx eax,byte [rdx+rax+1]
    imul eax,r14d
    add ebx,eax
    mov ecx,256
    sub ecx,r14d
    mov rdx,[r12+ST_EDGEA]
    mov esi,[rbp-36]
    dec esi
    movzx esi,byte [rdx+rsi+1]
    imul esi,ecx
    add ebx,esi
    mov eax,ebx
    mov ecx,9
    call A3Round2
    mov ebx,eax
.s_store:
    mov rax,[rbp-80]
    mov ecx,[rbp-12]
    add ecx,[rbp-68]
    imul rcx,[rbp-88]
    add ecx,[rbp-8]
    add ecx,[rbp-72]
    mov [rax+rcx],bl
    inc dword [rbp-72]
    jmp .sj
.snexti:
    inc dword [rbp-68]
    jmp .si
    ; ---------- DC ----------
.dc:
    cmp dword [rbp-20],0
    je .dc_no_left
    cmp dword [rbp-24],0
    je .dc_left_only
    xor ebx,ebx
    xor r13d,r13d
.dcsum_l:
    cmp r13d,[rbp-40]
    jae .dcsum_a_init
    mov rdx,[r12+ST_EDGEL]
    movzx eax,byte [rdx+r13+1]
    add ebx,eax
    inc r13d
    jmp .dcsum_l
.dcsum_a_init:
    xor r13d,r13d
.dcsum_a:
    cmp r13d,[rbp-36]
    jae .dc_avg
    mov rdx,[r12+ST_EDGEA]
    movzx eax,byte [rdx+r13+1]
    add ebx,eax
    inc r13d
    jmp .dcsum_a
.dc_avg:
    mov eax,[rbp-36]
    add eax,[rbp-40]
    shr eax,1
    add ebx,eax
    mov eax,ebx
    xor edx,edx
    mov ecx,[rbp-36]
    add ecx,[rbp-40]
    div ecx
    mov ebx,eax
    jmp .dc_fill
.dc_left_only:
    xor ebx,ebx
    xor r13d,r13d
.dcl:
    cmp r13d,[rbp-40]
    jae .dcl_avg
    mov rdx,[r12+ST_EDGEL]
    movzx eax,byte [rdx+r13+1]
    add ebx,eax
    inc r13d
    jmp .dcl
.dcl_avg:
    mov eax,[rbp-40]
    shr eax,1
    add ebx,eax
    mov eax,ebx
    mov ecx,[rbp-48]
    shr eax,cl
    mov ebx,eax
    jmp .dc_fill
.dc_no_left:
    cmp dword [rbp-24],0
    je .dc_128
    xor ebx,ebx
    xor r13d,r13d
.dca:
    cmp r13d,[rbp-36]
    jae .dca_avg
    mov rdx,[r12+ST_EDGEA]
    movzx eax,byte [rdx+r13+1]
    add ebx,eax
    inc r13d
    jmp .dca
.dca_avg:
    mov eax,[rbp-36]
    shr eax,1
    add ebx,eax
    mov eax,ebx
    mov ecx,[rbp-44]
    shr eax,cl
    mov ebx,eax
    jmp .dc_fill
.dc_128:
    mov ebx,128
.dc_fill:
    mov dword [rbp-68],0
.dci:
    mov eax,[rbp-68]
    cmp eax,[rbp-40]
    jae .done
    mov rax,[rbp-80]
    mov ecx,[rbp-12]
    add ecx,[rbp-68]
    imul rcx,[rbp-88]
    add ecx,[rbp-8]
    lea rdi,[rax+rcx]
    mov ecx,[rbp-36]
    mov eax,ebx
    rep stosb
    inc dword [rbp-68]
    jmp .dci
    ; ---------- PAETH (spec : egalites -> Left puis Top) ----------
.paeth:
    mov dword [rbp-68],0
.pi:
    mov eax,[rbp-68]
    cmp eax,[rbp-40]
    jae .done
    mov dword [rbp-72],0
.pj:
    mov eax,[rbp-72]
    cmp eax,[rbp-36]
    jae .pnexti
    mov rdx,[r12+ST_EDGEA]
    mov eax,[rbp-72]
    movzx r13d,byte [rdx+rax+1] ; top
    mov rdx,[r12+ST_EDGEL]
    mov eax,[rbp-68]
    movzx r14d,byte [rdx+rax+1] ; left
    mov eax,r13d
    add eax,r14d
    sub eax,[rbp-52]            ; base
    mov ecx,eax
    sub ecx,r14d
    jns .p1
    neg ecx
.p1:                            ; p_left
    mov edx,eax
    sub edx,r13d
    jns .p2
    neg edx
.p2:                            ; p_top
    sub eax,[rbp-52]
    jns .p3
    neg eax
.p3:                            ; p_tl
    cmp ecx,edx
    ja .p_notleft
    cmp ecx,eax
    ja .p_notleft
    mov ebx,r14d
    jmp .p_store
.p_notleft:
    cmp edx,eax
    ja .p_tl
    mov ebx,r13d
    jmp .p_store
.p_tl:
    mov ebx,[rbp-52]
.p_store:
    mov rax,[rbp-80]
    mov ecx,[rbp-12]
    add ecx,[rbp-68]
    imul rcx,[rbp-88]
    add ecx,[rbp-8]
    add ecx,[rbp-72]
    mov [rax+rcx],bl
    inc dword [rbp-72]
    jmp .pj
.pnexti:
    inc dword [rbp-68]
    jmp .pi
    ; ---------- filter-intra recursif 7.11.2.3 (patches 4x2) ----------
    ; AboveRow[i]=EDGEA[i+1], LeftCol[i]=EDGEL[i+1], coin index 0.
    ; r13d=i2, r14d=j4, r15d=out, p[7] a rbp-104.
.filterintra:
    cmp dword [rbp-36],32       ; garde defensive (bloc <=32 => tx <=32)
    ja .fierr
    cmp dword [rbp-40],32
    ja .fierr
    xor r13d,r13d
.fi_y:
    mov eax,[rbp-40]
    shr eax,1
    cmp r13d,eax
    jae .done
    xor r14d,r14d
.fi_x:
    mov eax,[rbp-36]
    shr eax,2
    cmp r14d,eax
    jae .fi_nexty
    xor esi,esi                 ; k
.fi_p:
    cmp esi,7
    jae .fi_patch
    cmp esi,5
    jae .fi_p_left
    test r13d,r13d
    jnz .fi_p_notfirst
    mov eax,r14d                ; AboveRow[(j4<<2)+k-1]
    shl eax,2
    add eax,esi
    mov rdx,[r12+ST_EDGEA]
    movzx eax,byte [rdx+rax]
    jmp .fi_p_store
.fi_p_notfirst:
    test r14d,r14d
    jnz .fi_p_top
    test esi,esi
    jnz .fi_p_top
    mov eax,r13d                ; LeftCol[(i2<<1)-1]
    shl eax,1
    mov rdx,[r12+ST_EDGEL]
    movzx eax,byte [rdx+rax]
    jmp .fi_p_store
.fi_p_top:                      ; pred[(i2<<1)-1][(j4<<2)+k-1]
    mov rax,[rbp-80]
    mov edx,r13d
    shl edx,1
    dec edx
    add edx,[rbp-12]            ; + y du bloc tx
    imul rdx,[rbp-88]
    add rax,rdx
    mov edx,r14d
    shl edx,2
    add edx,esi
    dec edx
    add edx,[rbp-8]             ; + x du bloc tx
    movsxd rdx,edx
    movzx eax,byte [rax+rdx]
    jmp .fi_p_store
.fi_p_left:
    test r14d,r14d
    jnz .fi_p_predleft
    mov eax,r13d                ; LeftCol[(i2<<1)+k-5]
    shl eax,1
    add eax,esi
    sub eax,4
    mov rdx,[r12+ST_EDGEL]
    movzx eax,byte [rdx+rax]
    jmp .fi_p_store
.fi_p_predleft:                 ; pred[(i2<<1)+k-5][(j4<<2)-1]
    mov rax,[rbp-80]
    mov edx,r13d
    shl edx,1
    add edx,esi
    sub edx,5
    add edx,[rbp-12]
    imul rdx,[rbp-88]
    add rax,rdx
    mov edx,r14d
    shl edx,2
    dec edx
    add edx,[rbp-8]
    movzx eax,byte [rax+rdx]
.fi_p_store:
    mov [rbp+rsi-104],al
    inc esi
    jmp .fi_p
.fi_patch:
    xor r15d,r15d               ; out = i1*4+j1
.fi_out:
    cmp r15d,8
    jae .fi_patch_done
    lea rax,[A3_FI_TAPS]
    mov ecx,[r12+ST_FIMODE]
    imul ecx,56
    add rax,rcx
    mov ecx,r15d
    shl ecx,3
    sub ecx,r15d
    add rax,rcx
    xor ebx,ebx                 ; pr
    xor esi,esi
.fi_tap:
    cmp esi,7
    jae .fi_round
    movsx edx,byte [rax+rsi]
    movzx ecx,byte [rbp+rsi-104]
    imul edx,ecx
    add ebx,edx
    inc esi
    jmp .fi_tap
.fi_round:                      ; Clip1(Round2Signed(pr,4))
    mov eax,ebx
    mov ecx,4
    call A3Round2S
    test eax,eax
    jns .fi_clip_hi
    xor eax,eax
.fi_clip_hi:
    cmp eax,255
    jbe .fi_store
    mov eax,255
.fi_store:
    mov ebx,eax
    mov rax,[rbp-80]
    mov edx,r13d
    shl edx,1
    mov ecx,r15d
    shr ecx,2
    add edx,ecx
    add edx,[rbp-12]
    imul rdx,[rbp-88]
    add rax,rdx
    mov edx,r14d
    shl edx,2
    mov ecx,r15d
    and ecx,3
    add edx,ecx
    add edx,[rbp-8]
    mov [rax+rdx],bl
    inc r15d
    jmp .fi_out
.fi_patch_done:
    inc r14d
    jmp .fi_x
.fi_nexty:
    inc r13d
    jmp .fi_y
.fierr:
    mov dword [r12+ST_ERR],1    ; jamais de faux pixel
    jmp .done
.done:
    add rsp,128
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

; A3SmWeight(edi=log2, esi=index) -> eax
A3SmWeight:
    lea rax,[A3_SM_W4]
    cmp edi,2
    je .go
    lea rax,[A3_SM_W8]
    cmp edi,3
    je .go
    lea rax,[A3_SM_W16]
    cmp edi,4
    je .go
    lea rax,[A3_SM_W32]
    cmp edi,5
    je .go
    lea rax,[A3_SM_W64]
.go:
    movzx eax,byte [rax+rsi]
    ret

; A3PredictCfl(edi=plane, esi=x, edx=y, ecx=tx_sz)
; L stocke dans ST_RESID (i32 w*h), alpha selon plan.
A3PredictCfl:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,72
    mov [rbp-4],edi
    mov [rbp-8],esi
    mov [rbp-12],edx
    mov [rbp-16],ecx
    lea rax,[A3_TX_W]
    movzx eax,byte [rax+rcx]
    mov [rbp-20],eax            ; w
    lea rax,[A3_TX_H]
    movzx eax,byte [rax+rcx]
    mov [rbp-24],eax            ; h
    mov eax,[r12+ST_CFLU]
    cmp dword [rbp-4],1
    je .alpha
    mov eax,[r12+ST_CFLV]
.alpha:
    mov [rbp-28],eax
    xor r15d,r15d               ; somme (64 bits r15)
    xor r13d,r13d               ; i
.ci:
    cmp r13d,[rbp-24]
    jae .avg
    xor r14d,r14d               ; j
.cj:
    cmp r14d,[rbp-20]
    jae .cnexti
    ; ly=min((y+i)*2, max_luma_h-2), lx=min((x+j)*2, max_luma_w-2)
    mov eax,[rbp-12]
    add eax,r13d
    lea eax,[rax*2]
    mov ecx,[r12+ST_MAXLUMAH]
    sub ecx,2
    cmp eax,ecx
    jle .ly
    mov eax,ecx
.ly:
    mov ebx,eax                 ; ly
    mov eax,[rbp-8]
    add eax,r14d
    lea eax,[rax*2]
    mov ecx,[r12+ST_MAXLUMAW]
    sub ecx,2
    cmp eax,ecx
    jle .lx
    mov eax,ecx
.lx:                            ; eax=lx, ebx=ly
    mov rdx,[r12+ST_PLANE0]
    mov ecx,[r12+ST_STRIDE0]
    imul rbx,rcx
    add rbx,rax
    movzx eax,byte [rdx+rbx]
    movzx ecx,byte [rdx+rbx+1]
    add eax,ecx
    mov ecx,[r12+ST_STRIDE0]
    add rbx,rcx
    movzx ecx,byte [rdx+rbx]
    add eax,ecx
    movzx ecx,byte [rdx+rbx+1]
    add eax,ecx
    lea eax,[rax*2]             ; t << (3-1-1)
    mov rcx,[r12+ST_RESID]
    mov edx,r13d
    imul edx,[rbp-20]
    add edx,r14d
    mov [rcx+rdx*4],eax
    add r15,rax
    inc r14d
    jmp .cj
.cnexti:
    inc r13d
    jmp .ci
.avg:
    mov ecx,[rbp-16]
    lea rax,[A3_TX_W_LOG2]
    movzx eax,byte [rax+rcx]
    lea rcx,[A3_TX_H_LOG2]
    mov edx,[rbp-16]
    movzx ecx,byte [rcx+rdx]
    add ecx,eax                 ; shift
    mov rax,r15
    ; round2 64 bits
    test ecx,ecx
    jz .avgdone
    mov edx,1
    dec ecx
    shl rdx,cl
    add rax,rdx
    inc ecx
    sar rax,cl
.avgdone:
    mov [rbp-32],eax            ; luma_avg
    mov edi,[rbp-4]
    call A3Plane
    mov [rbp-48],rax
    mov [rbp-56],rcx
    xor r13d,r13d
.ai:
    cmp r13d,[rbp-24]
    jae .done
    xor r14d,r14d
.aj:
    cmp r14d,[rbp-20]
    jae .anexti
    mov rcx,[r12+ST_RESID]
    mov edx,r13d
    imul edx,[rbp-20]
    add edx,r14d
    mov eax,[rcx+rdx*4]
    sub eax,[rbp-32]
    imul eax,[rbp-28]
    mov ecx,6
    call A3Round2S
    mov rdx,[rbp-48]
    mov ecx,[rbp-12]
    add ecx,r13d
    imul rcx,[rbp-56]
    add ecx,[rbp-8]
    add rcx,r14
    movzx esi,byte [rdx+rcx]
    add eax,esi
    cmp eax,0
    jge .cliphi
    xor eax,eax
.cliphi:
    cmp eax,255
    jle .store
    mov eax,255
.store:
    mov [rdx+rcx],al
    inc r14d
    jmp .aj
.anexti:
    inc r13d
    jmp .ai
.done:
    add rsp,72
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

section .rdata
A3_TX_INV_SET1: db 9,0,10,11,3,1,2
A3_TX_INV_SET2: db 9,0,3,1,2
A3_TX_IN_SET:   db 1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
                db 1,1,1,1,0,0,0,0,0,1,1,1,0,0,0,0
                db 1,1,1,1,0,0,0,0,0,1,0,0,0,0,0,0
A3_BASE_POS_OFF: db 26,31,36
section .text

; A3GetTxSet(edi=tx_sz) -> eax 0/1/2
A3GetTxSet:
    lea rax,[A3_TX_SQR_UP]
    movzx eax,byte [rax+rdi]
    cmp eax,3
    jae .zero                   ; sqr_up >= TX32
    cmp dword [r12+ST_REDUCEDTX],0
    jne .two
    lea rax,[A3_TX_SQR]
    movzx eax,byte [rax+rdi]
    cmp eax,2
    je .two
    mov eax,1
    ret
.two:
    mov eax,2
    ret
.zero:
    xor eax,eax
    ret

; A3TxClass(edi=tx_type) -> eax 0 2D, 1 HORIZ, 2 VERT
A3TxClass:
    cmp edi,11
    je .h
    cmp edi,13
    je .h
    cmp edi,15
    je .h
    cmp edi,10
    je .v
    cmp edi,12
    je .v
    cmp edi,14
    je .v
    xor eax,eax
    ret
.h:
    mov eax,1
    ret
.v:
    mov eax,2
    ret

; A3ComputeTxType(edi=plane, esi=tx_sz, edx=x4, ecx=y4) -> eax
A3ComputeTxType:
    push rbx
    push r13
    mov ebx,edi
    mov r13d,esi
    lea rax,[A3_TX_SQR_UP]
    movzx eax,byte [rax+rsi]
    cmp eax,3
    ja .dct
    mov edi,r13d
    push rdx
    push rcx
    call A3GetTxSet
    pop rcx
    pop rdx
    test ebx,ebx
    jnz .chroma
    ; tx_types[y4][x4]
    push rax
    mov r8d,edx
    mov edx,ecx
    mov ecx,6
    call A3MiPtr
    movzx eax,byte [rax]
    pop rcx
    pop r13
    pop rbx
    ret
.chroma:
    mov ecx,eax                 ; set
    lea rax,[A3_MODE_TO_TXFM]
    mov edx,[r12+ST_UVMODE]
    movzx eax,byte [rax+rdx]
    lea rdx,[A3_TX_IN_SET]
    lea ecx,[rcx*8]
    lea ecx,[rcx*2]
    add ecx,eax
    cmp byte [rdx+rcx],0
    je .dct
    pop r13
    pop rbx
    ret
.dct:
    xor eax,eax
    pop r13
    pop rbx
    ret

; A3TransformTypeRead(esi=tx_sz, edx=x4, ecx=y4) -> eax (plan 0)
A3TransformTypeRead:
    push rbx
    push r13
    push r14
    push r15
    mov r13d,esi
    mov r14d,edx
    mov r15d,ecx
    mov edi,esi
    call A3GetTxSet
    test eax,eax
    jz .dct
    mov ebx,eax
    lea rax,[A3_TX_SQR]
    movzx eax,byte [rax+r13]
    imul eax,13
    mov edx,[r12+ST_YMODE]      ; intraDir (spec 9.3 intra_tx_type)
    cmp dword [r12+ST_USEFI],0
    je .dir
    lea rcx,[A3_FI_TO_DIR]
    mov edx,[r12+ST_FIMODE]
    movzx edx,byte [rcx+rdx]
.dir:
    add eax,edx
    cmp ebx,1
    je .set1
    A3SYM A3_CDFOFF_TXT2,eax,6
    lea rcx,[A3_TX_INV_SET2]
    movzx ebx,byte [rcx+rax]
    jmp .store
.set1:
    A3SYM A3_CDFOFF_TXT1,eax,8
    lea rcx,[A3_TX_INV_SET1]
    movzx ebx,byte [rcx+rax]
    jmp .store
.dct:
    xor ebx,ebx
.store:
    lea rax,[A3_TX_W]
    movzx r13d,byte [rax+r13]
    shr r13d,2                  ; w4 (tx_sz ecrase, plus besoin)
    ; h4 depuis ST_TB_TXSZ
    mov ecx,[r12+ST_TB_TXSZ]
    lea rax,[A3_TX_H]
    movzx ecx,byte [rax+rcx]
    shr ecx,2
    xor r8d,r8d                 ; i
.x:
    cmp r8d,r13d
    jae .done
    xor r9d,r9d                 ; j
.y:
    cmp r9d,ecx
    jae .nextx
    mov eax,r15d
    add eax,r9d
    cmp eax,[r12+ST_MI_ROWS]
    jae .skip
    mov eax,r14d
    add eax,r8d
    cmp eax,[r12+ST_MI_COLS]
    jae .skip
    push rcx
    push r8
    push r9
    mov ecx,6
    mov edx,r15d
    add edx,r9d
    mov r8d,r14d
    add r8d,r8d
    sub r8d,r14d
    add r8d,[rsp+8]
    call A3MiPtr
    mov [rax],bl
    pop r9
    pop r8
    pop rcx
.skip:
    inc r9d
    jmp .y
.nextx:
    inc r8d
    jmp .x
.done:
    mov eax,ebx
    pop r15
    pop r14
    pop r13
    pop rbx
    ret

; A3GetScan(edi=tx_sz, esi=tx_type) -> rax ptr dw
A3GetScan:
    cmp edi,17
    je .d16x32
    cmp edi,18
    je .d32x16
    lea rax,[A3_TX_SQR_UP]
    movzx eax,byte [rax+rdi]
    cmp eax,4
    je .d32x32
    cmp esi,9
    je .default
    cmp esi,10
    je .mrow
    cmp esi,12
    je .mrow
    cmp esi,14
    je .mrow
    cmp esi,11
    je .mcol
    cmp esi,13
    je .mcol
    cmp esi,15
    je .mcol
.default:
    cmp edi,0
    je .d4x4
    cmp edi,1
    je .d8x8
    cmp edi,2
    je .d16x16
    cmp edi,3
    je .d32x32
    cmp edi,5
    je .d4x8
    cmp edi,6
    je .d8x4
    cmp edi,7
    je .d8x16
    cmp edi,8
    je .d16x8
    cmp edi,9
    je .d16x32
    cmp edi,10
    je .d32x16
    cmp edi,13
    je .d4x16
    cmp edi,14
    je .d16x4
    cmp edi,15
    je .d8x32
    cmp edi,16
    je .d32x8
.d32x32:
    lea rax,[A3_SCAN_D_32X32]
    ret
.d4x4:
    lea rax,[A3_SCAN_D_4X4]
    ret
.d8x8:
    lea rax,[A3_SCAN_D_8X8]
    ret
.d16x16:
    lea rax,[A3_SCAN_D_16X16]
    ret
.d4x8:
    lea rax,[A3_SCAN_D_4X8]
    ret
.d8x4:
    lea rax,[A3_SCAN_D_8X4]
    ret
.d8x16:
    lea rax,[A3_SCAN_D_8X16]
    ret
.d16x8:
    lea rax,[A3_SCAN_D_16X8]
    ret
.d16x32:
    lea rax,[A3_SCAN_D_16X32]
    ret
.d32x16:
    lea rax,[A3_SCAN_D_32X16]
    ret
.d4x16:
    lea rax,[A3_SCAN_D_4X16]
    ret
.d16x4:
    lea rax,[A3_SCAN_D_16X4]
    ret
.d8x32:
    lea rax,[A3_SCAN_D_8X32]
    ret
.d32x8:
    lea rax,[A3_SCAN_D_32X8]
    ret
.mrow:
    cmp edi,0
    je .r4x4
    cmp edi,1
    je .r8x8
    cmp edi,2
    je .r16x16
    cmp edi,5
    je .r4x8
    cmp edi,6
    je .r8x4
    cmp edi,7
    je .r8x16
    cmp edi,8
    je .r16x8
    cmp edi,13
    je .r4x16
    lea rax,[A3_SCAN_R_16X4]
    ret
.r4x4:
    lea rax,[A3_SCAN_R_4X4]
    ret
.r8x8:
    lea rax,[A3_SCAN_R_8X8]
    ret
.r16x16:
    lea rax,[A3_SCAN_R_16X16]
    ret
.r4x8:
    lea rax,[A3_SCAN_R_4X8]
    ret
.r8x4:
    lea rax,[A3_SCAN_R_8X4]
    ret
.r8x16:
    lea rax,[A3_SCAN_R_8X16]
    ret
.r16x8:
    lea rax,[A3_SCAN_R_16X8]
    ret
.r4x16:
    lea rax,[A3_SCAN_R_4X16]
    ret
.mcol:
    cmp edi,0
    je .c4x4
    cmp edi,1
    je .c8x8
    cmp edi,2
    je .c16x16
    cmp edi,5
    je .c4x8
    cmp edi,6
    je .c8x4
    cmp edi,7
    je .c8x16
    cmp edi,8
    je .c16x8
    cmp edi,13
    je .c4x16
    lea rax,[A3_SCAN_C_16X4]
    ret
.c4x4:
    lea rax,[A3_SCAN_C_4X4]
    ret
.c8x8:
    lea rax,[A3_SCAN_C_8X8]
    ret
.c16x16:
    lea rax,[A3_SCAN_C_16X16]
    ret
.c4x8:
    lea rax,[A3_SCAN_C_4X8]
    ret
.c8x4:
    lea rax,[A3_SCAN_C_8X4]
    ret
.c8x16:
    lea rax,[A3_SCAN_C_8X16]
    ret
.c16x8:
    lea rax,[A3_SCAN_C_16X8]
    ret
.c4x16:
    lea rax,[A3_SCAN_C_4X16]
    ret

; A3CoeffBaseCtx(edi=tx_sz, esi=pos, edx=c, ecx=is_eob) -> eax
A3CoeffBaseCtx:
    push rbx
    push r13
    push r14
    push r15
    mov r13d,edi
    mov r14d,esi
    mov r15d,edx
    test ecx,ecx
    jz .not_eob
    test edx,edx
    jz .eob0
    lea rax,[A3_ADJ_TX]
    movzx eax,byte [rax+rdi]
    lea rcx,[A3_TX_W_LOG2]
    movzx ecx,byte [rcx+rax]
    lea rdx,[A3_TX_H]
    movzx eax,byte [rdx+rax]
    shl eax,cl                  ; height<<bwl
    mov ecx,eax
    shr ecx,3
    cmp r15d,ecx
    jbe .eob1
    shr eax,2
    cmp r15d,eax
    jbe .eob2
    mov eax,41
    jmp .done
.eob0:
    mov eax,38
    jmp .done
.eob1:
    mov eax,39
    jmp .done
.eob2:
    mov eax,40
    jmp .done
.not_eob:
    lea rax,[A3_ADJ_TX]
    movzx eax,byte [rax+r13]
    mov ebx,eax                 ; adj
    lea rcx,[A3_TX_W_LOG2]
    movzx ecx,byte [rcx+rax]
    mov r8d,ecx                 ; bwl
    mov eax,1
    shl eax,cl
    mov r9d,eax                 ; width
    lea rcx,[A3_TX_H]
    movzx r10d,byte [rcx+rbx]   ; height
    mov edi,[r12+ST_PLANETX]
    call A3TxClass
    mov r11d,eax                ; tx_class
    mov eax,r14d
    mov ecx,r8d
    shr eax,cl
    mov ebx,eax                 ; row
    mov ecx,r8d
    shl eax,cl
    mov edx,r14d
    sub edx,eax                 ; col
    ; mag sur 5 offsets
    xor r15d,r15d               ; mag
    xor esi,esi                 ; idx
.magloop:
    cmp esi,5
    jae .magdone
    lea rax,[A3_SIG_OFFSET]
    mov ecx,r11d
    imul ecx,10
    lea ecx,[rcx+rsi*2]
    movsx eax,byte [rax+rcx]
    add eax,ebx                 ; rr
    lea rcx,[A3_SIG_OFFSET]
    mov edi,r11d
    imul edi,10
    lea edi,[rdi+rsi*2+1]
    movsx ecx,byte [rcx+rdi]
    add ecx,edx                 ; cc
    cmp eax,0
    jl .magnext
    cmp eax,r10d
    jae .magnext
    cmp ecx,0
    jl .magnext
    cmp ecx,r9d
    jae .magnext
    mov edi,eax
    mov eax,r8d
    mov ecx,eax
    mov eax,edi
    shl eax,cl
    ; cc recalcule : edx + offset[1]
    push rax
    lea rax,[A3_SIG_OFFSET]
    mov ecx,r11d
    imul ecx,10
    lea ecx,[rcx+rsi*2+1]
    movsx ecx,byte [rax+rcx]
    add ecx,edx
    pop rax
    add eax,ecx                 ; pos voisin
    mov rcx,[r12+ST_QUANT]
    mov eax,[rcx+rax*4]
    test eax,eax
    jns .magabs
    neg eax
.magabs:
    cmp eax,3
    jbe .magadd
    mov eax,3
.magadd:
    add r15d,eax
.magnext:
    inc esi
    jmp .magloop
.magdone:
    lea eax,[r15+1]
    shr eax,1
    cmp eax,4
    jbe .ctx
    mov eax,4
.ctx:                           ; eax=ctx partiel, ebx=row, edx=col
    test r11d,r11d
    jnz .class12
    test ebx,ebx
    jnz .off
    test edx,edx
    jnz .off
    xor eax,eax
    jmp .done
.off:
    push rax
    mov eax,ebx
    cmp eax,4
    jbe .r4
    mov eax,4
.r4:
    imul eax,5
    mov ecx,edx
    cmp ecx,4
    jbe .c4
    mov ecx,4
.c4:
    add eax,ecx
    mov ecx,r13d
    imul ecx,25
    add eax,ecx
    lea rcx,[A3_BASE_CTX_OFF]
    movzx eax,byte [rcx+rax]
    pop rcx
    add eax,ecx
    jmp .done
.class12:
    mov ecx,edx
    cmp r11d,2
    jne .idx
    mov ecx,ebx
.idx:
    cmp ecx,2
    jbe .idx2
    mov ecx,2
.idx2:
    lea rdx,[A3_BASE_POS_OFF]
    movzx ecx,byte [rdx+rcx]
    add eax,ecx
.done:
    pop r15
    pop r14
    pop r13
    pop rbx
    ret

; A3CoeffBrCtx(edi=tx_sz, esi=pos) -> eax
A3CoeffBrCtx:
    push rbx
    push r13
    push r14
    mov r13d,esi
    lea rax,[A3_ADJ_TX]
    movzx eax,byte [rax+rdi]
    mov ebx,eax
    lea rcx,[A3_TX_W_LOG2]
    movzx ecx,byte [rcx+rax]
    mov r8d,ecx                 ; bwl
    lea rcx,[A3_TX_W]
    movzx r9d,byte [rcx+rbx]    ; txw
    lea rcx,[A3_TX_H]
    movzx r10d,byte [rcx+rbx]   ; txh
    mov edi,[r12+ST_PLANETX]
    call A3TxClass
    mov r11d,eax
    mov eax,r13d
    mov ecx,r8d
    shr eax,cl
    mov r14d,eax                ; row
    shl eax,cl
    mov edx,r13d
    sub edx,eax                 ; col
    xor ebx,ebx                 ; mag
    xor esi,esi                 ; k 0..2
.loop:
    cmp esi,3
    jae .done_mag
    ; offsets selon classe : table en dur
    lea rax,[A3_BR_OFFSETS]
    mov ecx,r11d
    imul ecx,6
    lea ecx,[rcx+rsi*2]
    movsx eax,byte [rax+rcx]
    add eax,r14d                ; rr
    lea rcx,[A3_BR_OFFSETS]
    mov edi,r11d
    imul edi,6
    lea edi,[rdi+rsi*2+1]
    movsx ecx,byte [rcx+rdi]
    add ecx,edx                 ; cc
    cmp eax,0
    jl .next
    cmp eax,r10d
    jae .next
    cmp ecx,0
    jl .next
    mov edi,1
    push rcx
    mov ecx,r8d
    shl edi,cl
    pop rcx
    cmp ecx,edi
    jae .next
    imul eax,r9d
    add eax,ecx
    mov rcx,[r12+ST_QUANT]
    mov eax,[rcx+rax*4]
    cmp eax,15
    jbe .add
    mov eax,15
.add:
    add ebx,eax
.next:
    inc esi
    jmp .loop
.done_mag:
    lea eax,[rbx+1]
    shr eax,1
    cmp eax,6
    jbe .mag
    mov eax,6
.mag:
    test r13d,r13d
    jz .done
    test r11d,r11d
    jnz .class12
    cmp r14d,2
    jae .plus14
    cmp edx,2
    jae .plus14
    add eax,7
    jmp .done
.class12:
    cmp r11d,1
    je .horiz
    test r14d,r14d
    jz .plus7
    jmp .plus14
.horiz:
    test edx,edx
    jz .plus7
.plus14:
    add eax,14
    jmp .done
.plus7:
    add eax,7
.done:
    pop r14
    pop r13
    pop rbx
    ret

section .rdata
A3_BR_OFFSETS: db 0,1, 1,0, 1,1,  0,1, 1,0, 0,2,  0,1, 1,0, 2,0
section .text

; A3DcSignCtx(edi=plane, esi=x4, edx=y4, ecx=w4, r8d=h4) -> eax
A3DcSignCtx:
    push rbx
    push r13
    push r14
    push r15
    mov r13d,edi
    mov r14d,esi
    mov r15d,edx
    mov ebx,ecx
    xor r9d,r9d                 ; dc_sign
    xor r10d,r10d               ; k
.aloop:
    cmp r10d,ebx
    jae .adone
    mov eax,r14d
    add eax,r10d
    mov ecx,[r12+ST_MI_COLS]
    test r13d,r13d
    jz .amax
    shr ecx,1
.amax:
    cmp eax,ecx
    jae .anext
    mov rcx,[r12+ST_ABOVE_DC]
    mov edx,r13d
    imul edx,[r12+ST_MI_COLS]
    add edx,eax
    movzx eax,byte [rcx+rdx]
    cmp eax,1
    je .adec
    cmp eax,2
    jne .anext
    inc r9d
    jmp .anext
.adec:
    dec r9d
.anext:
    inc r10d
    jmp .aloop
.adone:
    xor r10d,r10d
.lloop:
    cmp r10d,r8d
    jae .ldone
    mov eax,r15d
    add eax,r10d
    mov ecx,[r12+ST_MI_ROWS]
    test r13d,r13d
    jz .lmax
    shr ecx,1
.lmax:
    cmp eax,ecx
    jae .lnext
    mov rcx,[r12+ST_LEFT_DC]
    mov edx,r13d
    imul edx,[r12+ST_MI_ROWS]
    add edx,eax
    movzx eax,byte [rcx+rdx]
    cmp eax,1
    je .ldec
    cmp eax,2
    jne .lnext
    inc r9d
    jmp .lnext
.ldec:
    dec r9d
.lnext:
    inc r10d
    jmp .lloop
.ldone:
    xor eax,eax
    test r9d,r9d
    jz .done
    mov eax,1
    js .done
    mov eax,2
.done:
    pop r15
    pop r14
    pop r13
    pop rbx
    ret

; A3Coeffs(edi=plane, esi=x, edx=y, ecx=tx_sz) -> eax eob
; locaux: -4 plane,-8 x,-12 y,-16 txsz,-20 x4,-24 y4,-28 w4,-32 h4,
; -36 txctx,-40 ptype,-44 seg_eob,-48 eob,-52 cul,-56 dccat,-60 ctx,
; -64 eob_pt,-68 c,-72 pos,-76 level,-80 sign ; -88 scan q
A3Coeffs:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,104
    mov [rbp-4],edi
    mov [rbp-8],esi
    mov [rbp-12],edx
    mov [rbp-16],ecx
    mov eax,esi
    shr eax,2
    mov [rbp-20],eax
    mov eax,edx
    shr eax,2
    mov [rbp-24],eax
    lea rax,[A3_TX_W]
    movzx eax,byte [rax+rcx]
    shr eax,2
    mov [rbp-28],eax
    lea rax,[A3_TX_H]
    movzx eax,byte [rax+rcx]
    shr eax,2
    mov [rbp-32],eax
    lea rax,[A3_TX_SQR]
    movzx eax,byte [rax+rcx]
    lea rcx,[A3_TX_SQR_UP]
    mov edx,[rbp-16]
    movzx ecx,byte [rcx+rdx]
    add eax,ecx
    inc eax
    shr eax,1
    mov [rbp-36],eax            ; tx_sz_ctx
    xor eax,eax
    cmp dword [rbp-4],0
    setne al
    mov [rbp-40],eax
    cmp dword [rbp-16],17
    je .seg512
    cmp dword [rbp-16],18
    je .seg512
    lea rax,[A3_TX_W]
    mov ecx,[rbp-16]
    movzx eax,byte [rax+rcx]
    lea rcx,[A3_TX_H]
    mov edx,[rbp-16]
    movzx ecx,byte [rcx+rdx]
    imul eax,ecx
    cmp eax,1024
    jbe .seg
    mov eax,1024
    jmp .seg
.seg512:
    mov eax,512
.seg:
    mov [rbp-44],eax
    mov dword [rbp-48],0
    mov dword [rbp-52],0
    mov dword [rbp-56],0
    mov rdi,[r12+ST_QUANT]
    mov ecx,1024
    xor eax,eax
    rep stosd
    ; ---- contexte all_zero ----
    cmp dword [rbp-4],0
    jne .ctx_chroma
    xor r13d,r13d               ; top
    xor r14d,r14d               ; k
.top:
    cmp r14d,[rbp-28]
    jae .topdone
    mov eax,[rbp-20]
    add eax,r14d
    cmp eax,[r12+ST_MI_COLS]
    jae .topnext
    mov rcx,[r12+ST_ABOVE_LVL]
    movzx eax,byte [rcx+rax]
    cmp eax,r13d
    jbe .topnext
    mov r13d,eax
.topnext:
    inc r14d
    jmp .top
.topdone:
    xor r14d,r14d
    xor r15d,r15d               ; left
.left:
    cmp r14d,[rbp-32]
    jae .leftdone
    mov eax,[rbp-24]
    add eax,r14d
    cmp eax,[r12+ST_MI_ROWS]
    jae .leftnext
    mov rcx,[r12+ST_LEFT_LVL]
    movzx eax,byte [rcx+rax]
    cmp eax,r15d
    jbe .leftnext
    mov r15d,eax
.leftnext:
    inc r14d
    jmp .left
.leftdone:
    ; bsize = mi_size ; bw/bh == tx w/h ?
    lea rax,[A3_NUM4_W]
    mov ecx,[r12+ST_MI_SIZE]
    movzx eax,byte [rax+rcx]
    lea eax,[rax*4]
    lea rcx,[A3_TX_W]
    mov edx,[rbp-16]
    movzx ecx,byte [rcx+rdx]
    cmp eax,ecx
    jne .ctx_notfull
    lea rax,[A3_NUM4_H]
    mov ecx,[r12+ST_MI_SIZE]
    movzx eax,byte [rax+rcx]
    lea eax,[rax*4]
    lea rcx,[A3_TX_H]
    mov edx,[rbp-16]
    movzx ecx,byte [rcx+rdx]
    cmp eax,ecx
    jne .ctx_notfull
    mov dword [rbp-60],0
    jmp .read_az
.ctx_notfull:
    test r13d,r13d
    jnz .ctx_nz
    test r15d,r15d
    jnz .ctx_one_zero
    mov dword [rbp-60],1
    jmp .read_az
.ctx_nz:
    test r15d,r15d
    jz .ctx_one_zero
    mov eax,r13d
    cmp eax,r15d
    jae .ctx_max
    mov eax,r15d
.ctx_max:
    cmp eax,3
    ja .ctx_big
    mov dword [rbp-60],4
    jmp .read_az
.ctx_big:
    mov eax,r13d
    cmp eax,r15d
    jbe .ctx_min
    mov eax,r15d
.ctx_min:
    cmp eax,3
    ja .ctx6
    mov dword [rbp-60],5
    jmp .read_az
.ctx6:
    mov dword [rbp-60],6
    jmp .read_az
.ctx_one_zero:
    mov eax,r13d
    cmp eax,r15d
    jae .ctx_oz_max
    mov eax,r15d
.ctx_oz_max:
    mov dword [rbp-60],2
    cmp eax,3
    jbe .read_az
    mov dword [rbp-60],3
    jmp .read_az
.ctx_chroma:
    xor r13d,r13d               ; above (or)
    xor r14d,r14d
.ca:
    cmp r14d,[rbp-28]
    jae .cadone
    mov eax,[rbp-20]
    add eax,r14d
    mov ecx,[r12+ST_MI_COLS]
    shr ecx,1
    cmp eax,ecx
    jae .canext
    mov rcx,[r12+ST_ABOVE_LVL]
    mov edx,[rbp-4]
    imul edx,[r12+ST_MI_COLS]
    add edx,eax
    movzx eax,byte [rcx+rdx]
    or r13d,eax
    mov rcx,[r12+ST_ABOVE_DC]
    movzx eax,byte [rcx+rdx]
    or r13d,eax
.canext:
    inc r14d
    jmp .ca
.cadone:
    xor r15d,r15d
    xor r14d,r14d
.cl:
    cmp r14d,[rbp-32]
    jae .cldone
    mov eax,[rbp-24]
    add eax,r14d
    mov ecx,[r12+ST_MI_ROWS]
    shr ecx,1
    cmp eax,ecx
    jae .clnext
    mov rcx,[r12+ST_LEFT_LVL]
    mov edx,[rbp-4]
    imul edx,[r12+ST_MI_ROWS]
    add edx,eax
    movzx eax,byte [rcx+rdx]
    or r15d,eax
    mov rcx,[r12+ST_LEFT_DC]
    movzx eax,byte [rcx+rdx]
    or r15d,eax
.clnext:
    inc r14d
    jmp .cl
.cldone:
    mov dword [rbp-60],7
    test r13d,r13d
    jz .cc1
    inc dword [rbp-60]
.cc1:
    test r15d,r15d
    jz .cc2
    inc dword [rbp-60]
.cc2:
    lea rax,[A3_SUBSAMPLED]
    mov ecx,[r12+ST_MI_SIZE]
    lea ecx,[rcx*4+3]
    movzx ecx,byte [rax+rcx]    ; plane_sz
    lea rax,[A3_NUM4_W]
    movzx eax,byte [rax+rcx]
    lea eax,[rax*4]
    lea rdx,[A3_NUM4_H]
    movzx ecx,byte [rdx+rcx]
    lea ecx,[rcx*4]
    imul eax,ecx
    lea rcx,[A3_TX_W]
    mov edx,[rbp-16]
    movzx ecx,byte [rcx+rdx]
    lea rdx,[A3_TX_H]
    mov esi,[rbp-16]
    movzx edx,byte [rdx+rsi]
    imul ecx,edx
    cmp eax,ecx
    jbe .read_az
    add dword [rbp-60],3
.read_az:
    mov eax,[rbp-36]
    imul eax,13
    add eax,[rbp-60]
    A3SYM A3_CDFOFF_TXBSKIP,eax,3
    test eax,eax
    jz .not_zero
    ; all_zero
    cmp dword [rbp-4],0
    jne .az_chroma
    xor r13d,r13d
.azx:
    cmp r13d,[rbp-28]
    jae .azdone
    xor r14d,r14d
.azy:
    cmp r14d,[rbp-32]
    jae .aznextx
    mov eax,[rbp-24]
    add eax,r14d
    cmp eax,[r12+ST_MI_ROWS]
    jae .azskip
    mov eax,[rbp-20]
    add eax,r13d
    cmp eax,[r12+ST_MI_COLS]
    jae .azskip
    mov ecx,6
    mov edx,[rbp-24]
    add edx,r14d
    mov r8d,[rbp-20]
    add r8d,r13d
    call A3MiPtr
    mov byte [rax],0
.azskip:
    inc r14d
    jmp .azy
.aznextx:
    inc r13d
    jmp .azx
.azdone:
.az_chroma:
    mov dword [r12+ST_PLANETX],0
    jmp .update_ctx
.not_zero:
    cmp dword [rbp-4],0
    jne .nz_chroma
    mov esi,[rbp-16]
    mov edx,[rbp-20]
    mov ecx,[rbp-24]
    call A3TransformTypeRead
.nz_chroma:
    mov edi,[rbp-4]
    mov esi,[rbp-16]
    mov edx,[rbp-20]
    mov ecx,[rbp-24]
    call A3ComputeTxType
    mov [r12+ST_PLANETX],eax
    mov edi,[rbp-16]
    mov esi,eax
    call A3GetScan
    mov [rbp-88],rax
    mov [r12+ST_SCAN],rax
    ; eob_multi / eob_ctx
    lea rax,[A3_TX_W_LOG2]
    mov ecx,[rbp-16]
    movzx eax,byte [rax+rcx]
    cmp eax,5
    jbe .em1
    mov eax,5
.em1:
    lea rcx,[A3_TX_H_LOG2]
    mov edx,[rbp-16]
    movzx ecx,byte [rcx+rdx]
    cmp ecx,5
    jbe .em2
    mov ecx,5
.em2:
    add eax,ecx
    sub eax,4
    mov r13d,eax                ; eob_multi
    mov edi,[r12+ST_PLANETX]
    call A3TxClass
    xor r14d,r14d
    test eax,eax
    jz .ectx
    mov r14d,1
.ectx:
    mov eax,[rbp-40]
    lea eax,[rax*2]
    add eax,r14d                ; row ptype*2+eob_ctx
    cmp r13d,0
    je .eob16
    cmp r13d,1
    je .eob32
    cmp r13d,2
    je .eob64
    cmp r13d,3
    je .eob128
    cmp r13d,4
    je .eob256
    cmp r13d,5
    je .eob512
    mov eax,[rbp-40]
    A3SYM A3_CDFOFF_EOB1024,eax,12
    jmp .eobpt
.eob16:
    A3SYM A3_CDFOFF_EOB16,eax,6
    jmp .eobpt
.eob32:
    A3SYM A3_CDFOFF_EOB32,eax,7
    jmp .eobpt
.eob64:
    A3SYM A3_CDFOFF_EOB64,eax,8
    jmp .eobpt
.eob128:
    A3SYM A3_CDFOFF_EOB128,eax,9
    jmp .eobpt
.eob256:
    A3SYM A3_CDFOFF_EOB256,eax,10
    jmp .eobpt
.eob512:
    mov eax,[rbp-40]
    A3SYM A3_CDFOFF_EOB512,eax,11
.eobpt:
    inc eax
    mov [rbp-64],eax            ; eob_pt
    cmp eax,2
    jb .eob_small
    mov ecx,eax
    sub ecx,2
    mov eax,1
    shl eax,cl
    inc eax
    jmp .eob_set
.eob_small:
    mov eax,[rbp-64]
.eob_set:
    mov [rbp-48],eax            ; eob
    mov eax,[rbp-64]
    sub eax,3
    js .eob_done                ; eob_shift < 0
    mov r13d,eax                ; eob_shift
    mov eax,[rbp-36]
    lea eax,[rax*2]
    add eax,[rbp-40]
    imul eax,9
    add eax,[rbp-64]
    sub eax,3
    A3SYM A3_CDFOFF_EOBEXTRA,eax,3
    test eax,eax
    jz .eob_extra_lit
    mov ecx,r13d
    mov eax,1
    shl eax,cl
    add [rbp-48],eax
.eob_extra_lit:
    mov r14d,1                  ; i
.eob_lit_loop:
    mov eax,[rbp-64]
    sub eax,2
    cmp r14d,eax
    jae .eob_done
    mov ecx,1
    call A3Lit
    test eax,eax
    jz .eob_lit_next
    mov ecx,[rbp-64]
    sub ecx,2
    dec ecx
    sub ecx,r14d                ; shift
    mov eax,1
    shl eax,cl
    add [rbp-48],eax
.eob_lit_next:
    inc r14d
    jmp .eob_lit_loop
.eob_done:
    mov eax,[rbp-48]
    cmp eax,[rbp-44]
    ja .corrupt
    ; ---- niveaux, c = eob-1 .. 0 ----
    mov eax,[rbp-48]
    dec eax
    mov [rbp-68],eax
.level_loop:
    cmp dword [rbp-68],0
    jl .levels_done
    mov rcx,[rbp-88]
    mov eax,[rbp-68]
    movzx eax,word [rcx+rax*2]
    mov [rbp-72],eax            ; pos
    mov eax,[rbp-48]
    dec eax
    cmp [rbp-68],eax
    je .level_eob
    mov edi,[rbp-16]
    mov esi,[rbp-72]
    mov edx,[rbp-68]
    xor ecx,ecx
    call A3CoeffBaseCtx
    mov ecx,eax
    mov eax,[rbp-36]
    lea eax,[rax*2]
    add eax,[rbp-40]
    imul eax,42
    add eax,ecx
    A3SYM A3_CDFOFF_BASE,eax,5
    mov [rbp-76],eax
    jmp .level_br
.level_eob:
    mov edi,[rbp-16]
    mov esi,[rbp-72]
    mov edx,[rbp-68]
    mov ecx,1
    call A3CoeffBaseCtx
    sub eax,38
    mov ecx,eax
    mov eax,[rbp-36]
    lea eax,[rax*2]
    add eax,[rbp-40]
    lea eax,[rax*4]
    add eax,ecx
    A3SYM A3_CDFOFF_BASEEOB,eax,4
    inc eax
    mov [rbp-76],eax
.level_br:
    cmp dword [rbp-76],2
    jbe .level_store
    mov r13d,4
.br_loop:
    test r13d,r13d
    jz .level_store
    mov edi,[rbp-16]
    mov esi,[rbp-72]
    call A3CoeffBrCtx
    mov ecx,eax
    mov eax,[rbp-36]
    cmp eax,3
    jbe .brctx
    mov eax,3
.brctx:
    lea eax,[rax*2]
    add eax,[rbp-40]
    imul eax,21
    add eax,ecx
    A3SYM A3_CDFOFF_BR,eax,5
    add [rbp-76],eax
    cmp eax,3
    jb .level_store
    dec r13d
    jmp .br_loop
.level_store:
    mov rcx,[r12+ST_QUANT]
    mov eax,[rbp-72]
    mov edx,[rbp-76]
    mov [rcx+rax*4],edx
    dec dword [rbp-68]
    jmp .level_loop
.levels_done:
    ; ---- signes / golomb, c = 0 .. eob-1 ----
    mov dword [rbp-68],0
.sign_loop:
    mov eax,[rbp-68]
    cmp eax,[rbp-48]
    jae .signs_done
    mov rcx,[rbp-88]
    movzx eax,word [rcx+rax*2]
    mov [rbp-72],eax
    mov rcx,[r12+ST_QUANT]
    cmp dword [rcx+rax*4],0
    je .sign_zero
    cmp dword [rbp-68],0
    jne .sign_lit
    mov edi,[rbp-4]
    mov esi,[rbp-20]
    mov edx,[rbp-24]
    mov ecx,[rbp-28]
    mov r8d,[rbp-32]
    call A3DcSignCtx
    mov ecx,eax
    mov eax,[rbp-40]
    lea eax,[rax+rax*2]
    add eax,ecx
    A3SYM A3_CDFOFF_DCSIGN,eax,3
    mov [rbp-80],eax
    jmp .golomb
.sign_lit:
    mov ecx,1
    call A3Lit
    mov [rbp-80],eax
    jmp .golomb
.sign_zero:
    mov dword [rbp-80],0
.golomb:
    mov rcx,[r12+ST_QUANT]
    mov eax,[rbp-72]
    cmp dword [rcx+rax*4],14
    jbe .sign_apply
    xor r13d,r13d               ; length
.gol_len:
    inc r13d
    mov ecx,1
    call A3Lit
    test eax,eax
    jnz .gol_val
    cmp r13d,32
    ja .corrupt
    jmp .gol_len
.gol_val:
    mov r14d,1                  ; xv
    lea r15d,[r13-2]            ; i
.gol_loop:
    cmp r15d,0
    jl .gol_done
    mov ecx,1
    call A3Lit
    lea r14d,[r14*2]
    or r14d,eax
    dec r15d
    jmp .gol_loop
.gol_done:
    lea eax,[r14+14]
    mov rcx,[r12+ST_QUANT]
    mov edx,[rbp-72]
    mov [rcx+rdx*4],eax
.sign_apply:
    mov rcx,[r12+ST_QUANT]
    mov eax,[rbp-72]
    mov edx,[rcx+rax*4]
    test eax,eax
    jnz .not_dc
    test edx,edx
    jle .not_dc
    mov dword [rbp-56],2
    cmp dword [rbp-80],0
    je .not_dc
    mov dword [rbp-56],1
.not_dc:
    and edx,0xFFFFF
    add [rbp-52],edx            ; cul
    cmp dword [rbp-80],0
    je .sign_store
    neg edx
.sign_store:
    mov [rcx+rax*4],edx
    inc dword [rbp-68]
    jmp .sign_loop
.signs_done:
    cmp dword [rbp-52],63
    jbe .cul_ok
    mov dword [rbp-52],63
.cul_ok:
    ; trace coeff type3 + niveaux type4
    mov edi,3
    mov esi,[rbp-4]
    mov edx,[rbp-8]
    mov ecx,[rbp-12]
    mov r8d,[rbp-16]
    mov r9d,[r12+ST_PLANETX]
    mov r10d,[rbp-48]
    xor r11d,r11d
    call A3Trace8
    mov dword [rbp-68],0
.trace_lvl:
    mov eax,[rbp-68]
    cmp eax,[rbp-48]
    jae .update_ctx
    mov rcx,[rbp-88]
    movzx eax,word [rcx+rax*2]
    mov rcx,[r12+ST_QUANT]
    mov edx,[rcx+rax*4]
    mov edi,4
    mov esi,[rbp-68]
    xor ecx,ecx
    xor r8d,r8d
    xor r9d,r9d
    xor r10d,r10d
    xor r11d,r11d
    call A3Trace8
    inc dword [rbp-68]
    jmp .trace_lvl
.update_ctx:
    xor r13d,r13d
.ua:
    cmp r13d,[rbp-28]
    jae .uadone
    mov eax,[rbp-20]
    add eax,r13d
    cmp eax,[r12+ST_MI_COLS]
    jae .uanext
    mov rcx,[r12+ST_ABOVE_LVL]
    mov edx,[rbp-4]
    imul edx,[r12+ST_MI_COLS]
    add edx,eax
    mov eax,[rbp-52]
    mov [rcx+rdx],al
    mov rcx,[r12+ST_ABOVE_DC]
    mov eax,[rbp-56]
    mov [rcx+rdx],al
.uanext:
    inc r13d
    jmp .ua
.uadone:
    xor r13d,r13d
.ul:
    cmp r13d,[rbp-32]
    jae .uldone
    mov eax,[rbp-24]
    add eax,r13d
    cmp eax,[r12+ST_MI_ROWS]
    jae .ulnext
    mov rcx,[r12+ST_LEFT_LVL]
    mov edx,[rbp-4]
    imul edx,[r12+ST_MI_ROWS]
    add edx,eax
    mov eax,[rbp-52]
    mov [rcx+rdx],al
    mov rcx,[r12+ST_LEFT_DC]
    mov eax,[rbp-56]
    mov [rcx+rdx],al
.ulnext:
    inc r13d
    jmp .ul
.uldone:
    mov eax,[rbp-48]
    mov [r12+ST_EOB],eax
    jmp .ret
.corrupt:
    mov dword [r12+ST_ERR],2
    xor eax,eax
.ret:
    add rsp,104
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

; A3Cos128(edi=angle) -> eax
A3Cos128:
    and edi,255
    lea rax,[A3_COS128]
    cmp edi,64
    ja .a1
    movsx eax,word [rax+rdi*2]
    ret
.a1:
    cmp edi,128
    ja .a2
    mov ecx,128
    sub ecx,edi
    movsx eax,word [rax+rcx*2]
    neg eax
    ret
.a2:
    cmp edi,192
    ja .a3
    lea ecx,[rdi-128]
    movsx eax,word [rax+rcx*2]
    neg eax
    ret
.a3:
    mov ecx,256
    sub ecx,edi
    movsx eax,word [rax+rcx*2]
    ret

; A3TxB(edi=a, esi=b, edx=angle, ecx=flip) sur ST_TBUF, clamp 16
A3TxB:
    push rbx
    push r13
    push r14
    push r15
    mov r13d,edi
    mov r14d,esi
    mov r15d,edx
    mov ebx,ecx
    mov edi,edx
    call A3Cos128
    mov r8d,eax                 ; cos(angle)
    lea edi,[r15-64]
    call A3Cos128
    mov r9d,eax                 ; cos(angle-64)
    mov rcx,[r12+ST_TBUF]
    mov eax,[rcx+r13*4]
    imul eax,r8d
    mov edx,[rcx+r14*4]
    imul edx,r9d
    sub eax,edx
    mov ecx,12
    call A3Round2
    mov r10d,eax                ; nouveau a
    mov rcx,[r12+ST_TBUF]
    mov eax,[rcx+r13*4]
    imul eax,r9d
    mov edx,[rcx+r14*4]
    imul edx,r8d
    add eax,edx
    mov ecx,12
    call A3Round2               ; nouveau b dans eax
    mov rcx,[r12+ST_TBUF]
    test ebx,ebx
    jnz .flip
    mov [rcx+r13*4],r10d
    mov [rcx+r14*4],eax
    jmp .done
.flip:
    mov [rcx+r13*4],eax
    mov [rcx+r14*4],r10d
.done:
    pop r15
    pop r14
    pop r13
    pop rbx
    ret

; A3TxH(edi=a, esi=b, edx=flip) clamp [-32768,32767]
A3TxH:
    test edx,edx
    jz .go
    xchg edi,esi
.go:
    mov rcx,[r12+ST_TBUF]
    mov eax,[rcx+rdi*4]
    mov edx,[rcx+rsi*4]
    lea r8d,[rax+rdx]
    sub eax,edx
    cmp r8d,32767
    jle .c1
    mov r8d,32767
.c1:
    cmp r8d,-32768
    jge .c2
    mov r8d,-32768
.c2:
    cmp eax,32767
    jle .c3
    mov eax,32767
.c3:
    cmp eax,-32768
    jge .c4
    mov eax,-32768
.c4:
    mov [rcx+rdi*4],r8d
    mov [rcx+rsi*4],eax
    ret

; A3Brev(edi=n, esi=x) -> eax
A3Brev:
    xor eax,eax
    xor ecx,ecx
.loop:
    cmp ecx,edi
    jae .done
    mov edx,esi
    shr edx,cl
    and edx,1
    push rcx
    mov ecx,edi
    dec ecx
    sub ecx,[rsp]
    shl edx,cl
    pop rcx
    add eax,edx
    inc ecx
    jmp .loop
.done:
    ret

; macros boucles transformee : r13=i, r14=j preserves par B/H
%macro A3B 4
    mov edi,%1
    mov esi,%2
    mov edx,%3
    mov ecx,%4
    call A3TxB
%endmacro
%macro A3H 3
    mov edi,%1
    mov esi,%2
    mov edx,%3
    call A3TxH
%endmacro

; A3InvDct(edi=n) : ST_TBUF entree/sortie (1<<n valeurs)
; entree copiee dans ST_TBUF+64*4 avant permutation brev
A3InvDct:
    push rbx
    push r13
    push r14
    push r15
    mov ebx,edi                 ; n
    mov rcx,[r12+ST_TBUF]
    xor r13d,r13d
.copy:
    mov eax,1
    mov ecx,ebx
    shl eax,cl
    cmp r13d,eax
    jae .perm
    mov rcx,[r12+ST_TBUF]
    mov eax,[rcx+r13*4]
    mov [rcx+r13*4+256],eax
    inc r13d
    jmp .copy
.perm:
    xor r13d,r13d
.permloop:
    mov eax,1
    mov ecx,ebx
    shl eax,cl
    cmp r13d,eax
    jae .stages
    mov edi,ebx
    mov esi,r13d
    call A3Brev
    mov rcx,[r12+ST_TBUF]
    mov eax,[rcx+rax*4+256]
    mov [rcx+r13*4],eax
    inc r13d
    jmp .permloop
.stages:
    cmp ebx,6
    jne .s1
    xor r13d,r13d
.l1:
    cmp r13d,16
    jae .s1
    mov edi,4
    mov esi,r13d
    call A3Brev
    lea edx,[rax*4]
    mov ecx,63
    sub ecx,edx
    lea edi,[r13+32]
    mov esi,63
    sub esi,r13d
    mov edx,ecx
    xor ecx,ecx
    call A3TxB
    inc r13d
    jmp .l1
.s1:
    cmp ebx,5
    jb .s2
    xor r13d,r13d
.l2:
    cmp r13d,8
    jae .s2
    mov edi,3
    mov esi,7
    sub esi,r13d
    call A3Brev
    lea edx,[rax*8+6]
    lea edi,[r13+16]
    mov esi,31
    sub esi,r13d
    xor ecx,ecx
    call A3TxB
    inc r13d
    jmp .l2
.s2:
    cmp ebx,6
    jne .s3
    xor r13d,r13d
.l3:
    cmp r13d,16
    jae .s3
    lea edi,[r13*2+32]
    lea esi,[r13*2+33]
    mov edx,r13d
    and edx,1
    call A3TxH
    inc r13d
    jmp .l3
.s3:
    cmp ebx,4
    jb .s4
    xor r13d,r13d
.l4:
    cmp r13d,4
    jae .s4
    mov edi,2
    mov esi,3
    sub esi,r13d
    call A3Brev
    lea edx,[rax*8]
    lea edx,[rdx*2+12]
    lea edi,[r13+8]
    mov esi,15
    sub esi,r13d
    xor ecx,ecx
    call A3TxB
    inc r13d
    jmp .l4
.s4:
    cmp ebx,5
    jb .s5
    xor r13d,r13d
.l5:
    cmp r13d,8
    jae .s5
    lea edi,[r13*2+16]
    lea esi,[r13*2+17]
    mov edx,r13d
    and edx,1
    call A3TxH
    inc r13d
    jmp .l5
.s5:
    cmp ebx,6
    jne .s6
    xor r13d,r13d
.l6i:
    cmp r13d,4
    jae .s6
    xor r14d,r14d
.l6j:
    cmp r14d,2
    jae .l6next
    mov edi,2
    mov esi,r13d
    call A3Brev
    lea edx,[rax*8]
    lea edx,[rdx*2]
    mov ecx,60
    sub ecx,edx
    mov edx,r14d
    lea edx,[rdx*8]
    lea edx,[rdx*8]
    add edx,ecx                 ; angle
    mov edi,62
    lea eax,[r13*4]
    sub edi,eax
    sub edi,r14d
    mov esi,33
    add esi,eax
    add esi,r14d
    mov ecx,1
    call A3TxB
    inc r14d
    jmp .l6j
.l6next:
    inc r13d
    jmp .l6i
.s6:
    cmp ebx,3
    jb .s7
    xor r13d,r13d
.l7:
    cmp r13d,2
    jae .s7
    lea edi,[r13+4]
    mov esi,7
    sub esi,r13d
    mov edx,56
    mov eax,r13d
    lea eax,[rax*8]
    lea eax,[rax*4]
    sub edx,eax
    xor ecx,ecx
    call A3TxB
    inc r13d
    jmp .l7
.s7:
    cmp ebx,4
    jb .s8
    xor r13d,r13d
.l8:
    cmp r13d,4
    jae .s8
    lea edi,[r13*2+8]
    lea esi,[r13*2+9]
    mov edx,r13d
    and edx,1
    call A3TxH
    inc r13d
    jmp .l8
.s8:
    cmp ebx,5
    jb .s9
    xor r13d,r13d
.l9i:
    cmp r13d,2
    jae .s9
    xor r14d,r14d
.l9j:
    cmp r14d,2
    jae .l9next
    mov edx,24
    mov eax,r14d
    lea eax,[rax*8]
    lea eax,[rax*8]
    add edx,eax
    mov eax,1
    sub eax,r13d
    lea eax,[rax*8]
    lea eax,[rax*4]
    add edx,eax
    mov edi,30
    lea eax,[r13*4]
    sub edi,eax
    sub edi,r14d
    mov esi,17
    add esi,eax
    add esi,r14d
    mov ecx,1
    call A3TxB
    inc r14d
    jmp .l9j
.l9next:
    inc r13d
    jmp .l9i
.s9:
    cmp ebx,6
    jne .s10
    xor r13d,r13d
.l10i:
    cmp r13d,8
    jae .s10
    xor r14d,r14d
.l10j:
    cmp r14d,2
    jae .l10next
    lea edi,[r13*4+32]
    add edi,r14d
    lea esi,[r13*4+35]
    sub esi,r14d
    mov edx,r13d
    and edx,1
    call A3TxH
    inc r14d
    jmp .l10j
.l10next:
    inc r13d
    jmp .l10i
.s10:
    xor r13d,r13d
.l11:
    cmp r13d,2
    jae .s11
    lea edi,[r13*2]
    lea esi,[r13*2+1]
    lea edx,[r13*8]
    lea edx,[rdx*2+32]
    mov ecx,1
    sub ecx,r13d
    call A3TxB
    inc r13d
    jmp .l11
.s11:
    cmp ebx,3
    jb .s12
    xor r13d,r13d
.l12:
    cmp r13d,2
    jae .s12
    lea edi,[r13*2+4]
    lea esi,[r13*2+5]
    mov edx,r13d
    call A3TxH
    inc r13d
    jmp .l12
.s12:
    cmp ebx,4
    jb .s13
    xor r13d,r13d
.l13:
    cmp r13d,2
    jae .s13
    mov edi,14
    sub edi,r13d
    lea esi,[r13+9]
    lea edx,[r13*8]
    lea edx,[rdx*8+48]
    mov ecx,1
    call A3TxB
    inc r13d
    jmp .l13
.s13:
    cmp ebx,5
    jb .s14
    xor r13d,r13d
.l14i:
    cmp r13d,4
    jae .s14
    xor r14d,r14d
.l14j:
    cmp r14d,2
    jae .l14next
    lea edi,[r13*4+16]
    add edi,r14d
    lea esi,[r13*4+19]
    sub esi,r14d
    mov edx,r13d
    and edx,1
    call A3TxH
    inc r14d
    jmp .l14j
.l14next:
    inc r13d
    jmp .l14i
.s14:
    cmp ebx,6
    jne .s15
    xor r13d,r13d
.l15i:
    cmp r13d,2
    jae .s15
    xor r14d,r14d
.l15j:
    cmp r14d,4
    jae .l15next
    mov edx,56
    lea eax,[r13*8]
    lea eax,[rax*4]
    sub edx,eax
    mov eax,r14d
    shr eax,1
    lea eax,[rax*8]
    lea eax,[rax*8]
    add edx,eax
    mov edi,61
    lea eax,[r13*8]
    sub edi,eax
    sub edi,r14d
    mov esi,34
    add esi,eax
    add esi,r14d
    mov ecx,1
    call A3TxB
    inc r14d
    jmp .l15j
.l15next:
    inc r13d
    jmp .l15i
.s15:
    xor r13d,r13d
.l16:
    cmp r13d,2
    jae .s16
    mov edi,r13d
    mov esi,3
    sub esi,r13d
    xor edx,edx
    call A3TxH
    inc r13d
    jmp .l16
.s16:
    cmp ebx,3
    jb .s17
    A3B 6,5,32,1
.s17:
    cmp ebx,4
    jb .s18
    xor r13d,r13d
.l17i:
    cmp r13d,2
    jae .s18
    xor r14d,r14d
.l17j:
    cmp r14d,2
    jae .l17next
    lea edi,[r13*4+8]
    add edi,r14d
    lea esi,[r13*4+11]
    sub esi,r14d
    mov edx,r13d
    call A3TxH
    inc r14d
    jmp .l17j
.l17next:
    inc r13d
    jmp .l17i
.s18:
    cmp ebx,5
    jb .s19
    xor r13d,r13d
.l18:
    cmp r13d,4
    jae .s19
    mov edi,29
    sub edi,r13d
    lea esi,[r13+18]
    mov edx,r13d
    shr edx,1
    lea edx,[rdx*8]
    lea edx,[rdx*8+48]
    mov ecx,1
    call A3TxB
    inc r13d
    jmp .l18
.s19:
    cmp ebx,6
    jne .s20
    xor r13d,r13d
.l19i:
    cmp r13d,4
    jae .s20
    xor r14d,r14d
.l19j:
    cmp r14d,4
    jae .l19next
    lea edi,[r13*8+32]
    add edi,r14d
    lea esi,[r13*8+39]
    sub esi,r14d
    mov edx,r13d
    and edx,1
    call A3TxH
    inc r14d
    jmp .l19j
.l19next:
    inc r13d
    jmp .l19i
.s20:
    cmp ebx,3
    jb .s21
    xor r13d,r13d
.l20:
    cmp r13d,4
    jae .s21
    mov edi,r13d
    mov esi,7
    sub esi,r13d
    xor edx,edx
    call A3TxH
    inc r13d
    jmp .l20
.s21:
    cmp ebx,4
    jb .s22
    xor r13d,r13d
.l21:
    cmp r13d,2
    jae .s22
    mov edi,13
    sub edi,r13d
    lea esi,[r13+10]
    mov edx,32
    mov ecx,1
    call A3TxB
    inc r13d
    jmp .l21
.s22:
    cmp ebx,5
    jb .s23
    xor r13d,r13d
.l22i:
    cmp r13d,2
    jae .s23
    xor r14d,r14d
.l22j:
    cmp r14d,4
    jae .l22next
    lea edi,[r13*8+16]
    add edi,r14d
    lea esi,[r13*8+23]
    sub esi,r14d
    mov edx,r13d
    and edx,1
    call A3TxH
    inc r14d
    jmp .l22j
.l22next:
    inc r13d
    jmp .l22i
.s23:
    cmp ebx,6
    jne .s24
    xor r13d,r13d
.l23:
    cmp r13d,8
    jae .s24
    mov edi,59
    sub edi,r13d
    lea esi,[r13+36]
    mov edx,48
    cmp r13d,4
    jb .l23a
    mov edx,112
.l23a:
    mov ecx,1
    call A3TxB
    inc r13d
    jmp .l23
.s24:
    cmp ebx,4
    jb .s25
    xor r13d,r13d
.l24:
    cmp r13d,8
    jae .s25
    mov edi,r13d
    mov esi,15
    sub esi,r13d
    xor edx,edx
    call A3TxH
    inc r13d
    jmp .l24
.s25:
    cmp ebx,5
    jb .s26
    xor r13d,r13d
.l25:
    cmp r13d,4
    jae .s26
    mov edi,27
    sub edi,r13d
    lea esi,[r13+20]
    mov edx,32
    mov ecx,1
    call A3TxB
    inc r13d
    jmp .l25
.s26:
    cmp ebx,6
    jne .s27
    xor r13d,r13d
.l26:
    cmp r13d,8
    jae .s27
    lea edi,[r13+32]
    mov esi,47
    sub esi,r13d
    xor edx,edx
    call A3TxH
    lea edi,[r13+48]
    mov esi,63
    sub esi,r13d
    mov edx,1
    call A3TxH
    inc r13d
    jmp .l26
.s27:
    cmp ebx,5
    jb .s28
    xor r13d,r13d
.l27:
    cmp r13d,16
    jae .s28
    mov edi,r13d
    mov esi,31
    sub esi,r13d
    xor edx,edx
    call A3TxH
    inc r13d
    jmp .l27
.s28:
    cmp ebx,6
    jne .done
    xor r13d,r13d
.l28:
    cmp r13d,8
    jae .l29init
    mov edi,55
    sub edi,r13d
    lea esi,[r13+40]
    mov edx,32
    mov ecx,1
    call A3TxB
    inc r13d
    jmp .l28
.l29init:
    xor r13d,r13d
.l29:
    cmp r13d,32
    jae .done
    mov edi,r13d
    mov esi,63
    sub esi,r13d
    xor edx,edx
    call A3TxH
    inc r13d
    jmp .l29
.done:
    pop r15
    pop r14
    pop r13
    pop rbx
    ret

; A3InvAdst(edi=n 2..4)
A3InvAdst:
    push rbx
    push r13
    push r14
    push r15
    mov ebx,edi
    cmp edi,2
    je .adst4
    ; copie entree vers +256, permutation
    mov rcx,[r12+ST_TBUF]
    mov eax,1
    mov ecx,ebx
    shl eax,cl
    mov r15d,eax                ; n0
    xor r13d,r13d
.copy:
    cmp r13d,r15d
    jae .perm
    mov rcx,[r12+ST_TBUF]
    mov eax,[rcx+r13*4]
    mov [rcx+r13*4+256],eax
    inc r13d
    jmp .copy
.perm:
    xor r13d,r13d
.permloop:
    cmp r13d,r15d
    jae .stages
    test r13d,1
    jz .even
    lea eax,[r13-1]
    jmp .pgo
.even:
    mov eax,r15d
    sub eax,r13d
    dec eax
.pgo:
    mov rcx,[r12+ST_TBUF]
    mov eax,[rcx+rax*4+256]
    mov [rcx+r13*4],eax
    inc r13d
    jmp .permloop
.stages:
    cmp ebx,3
    jne .adst16
    xor r13d,r13d
.a8l1:
    cmp r13d,4
    jae .a8s2
    lea edi,[r13*2]
    lea esi,[r13*2+1]
    mov edx,60
    lea eax,[r13*8]
    lea eax,[rax*2]
    sub edx,eax
    mov ecx,1
    call A3TxB
    inc r13d
    jmp .a8l1
.a8s2:
    xor r13d,r13d
.a8l2:
    cmp r13d,4
    jae .a8s3
    mov edi,r13d
    lea esi,[r13+4]
    xor edx,edx
    call A3TxH
    inc r13d
    jmp .a8l2
.a8s3:
    xor r13d,r13d
.a8l3:
    cmp r13d,2
    jae .a8s4
    lea edi,[r13*2]
    add edi,r13d
    add edi,4
    lea esi,[r13+5]
    mov edx,48
    lea eax,[r13*8]
    lea eax,[rax*4]
    sub edx,eax
    mov ecx,1
    call A3TxB
    inc r13d
    jmp .a8l3
.a8s4:
    xor r13d,r13d               ; j
.a8l4j:
    cmp r13d,2
    jae .a8s5
    xor r14d,r14d               ; i
.a8l4i:
    cmp r14d,2
    jae .a8l4next
    lea edi,[r13*4]
    add edi,r14d
    lea esi,[r13*4+2]
    add esi,r14d
    xor edx,edx
    call A3TxH
    inc r14d
    jmp .a8l4i
.a8l4next:
    inc r13d
    jmp .a8l4j
.a8s5:
    xor r13d,r13d
.a8l5:
    cmp r13d,2
    jae .outperm
    lea edi,[r13*4+2]
    lea esi,[r13*4+3]
    mov edx,32
    mov ecx,1
    call A3TxB
    inc r13d
    jmp .a8l5
.adst16:
    xor r13d,r13d
.a16l1:
    cmp r13d,8
    jae .a16s2
    lea edi,[r13*2]
    lea esi,[r13*2+1]
    mov edx,62
    lea eax,[r13*8]
    sub edx,eax
    mov ecx,1
    call A3TxB
    inc r13d
    jmp .a16l1
.a16s2:
    xor r13d,r13d
.a16l2:
    cmp r13d,8
    jae .a16s3
    mov edi,r13d
    lea esi,[r13+8]
    xor edx,edx
    call A3TxH
    inc r13d
    jmp .a16l2
.a16s3:
    xor r13d,r13d
.a16l3:
    cmp r13d,2
    jae .a16s4
    lea edi,[r13*2+8]
    lea esi,[r13*2+9]
    mov edx,56
    lea eax,[r13*8]
    lea eax,[rax*4]
    sub edx,eax
    mov ecx,1
    call A3TxB
    lea edi,[r13*2+13]
    lea esi,[r13*2+12]
    lea eax,[r13*8]
    lea eax,[rax*4]
    lea edx,[rax+8]
    mov ecx,1
    call A3TxB
    inc r13d
    jmp .a16l3
.a16s4:
    xor r13d,r13d
.a16l4j:
    cmp r13d,2
    jae .a16s5
    xor r14d,r14d
.a16l4i:
    cmp r14d,4
    jae .a16l4next
    lea edi,[r13*8]
    add edi,r14d
    lea esi,[r13*8+4]
    add esi,r14d
    xor edx,edx
    call A3TxH
    inc r14d
    jmp .a16l4i
.a16l4next:
    inc r13d
    jmp .a16l4j
.a16s5:
    xor r13d,r13d
.a16l5j:
    cmp r13d,2
    jae .a16s6
    xor r14d,r14d
.a16l5i:
    cmp r14d,2
    jae .a16l5next
    lea edi,[r13*8+4]
    lea eax,[r14*2]
    add edi,eax
    add edi,r14d
    lea esi,[r13*8+5]
    add esi,r14d
    mov edx,48
    lea eax,[r14*8]
    lea eax,[rax*4]
    sub edx,eax
    mov ecx,1
    call A3TxB
    inc r14d
    jmp .a16l5i
.a16l5next:
    inc r13d
    jmp .a16l5j
.a16s6:
    xor r13d,r13d
.a16l6j:
    cmp r13d,4
    jae .a16s7
    xor r14d,r14d
.a16l6i:
    cmp r14d,2
    jae .a16l6next
    lea edi,[r13*4]
    add edi,r14d
    lea esi,[r13*4+2]
    add esi,r14d
    xor edx,edx
    call A3TxH
    inc r14d
    jmp .a16l6i
.a16l6next:
    inc r13d
    jmp .a16l6j
.a16s7:
    xor r13d,r13d
.a16l7:
    cmp r13d,4
    jae .outperm
    lea edi,[r13*4+2]
    lea esi,[r13*4+3]
    mov edx,32
    mov ecx,1
    call A3TxB
    inc r13d
    jmp .a16l7
.outperm:
    mov rcx,[r12+ST_TBUF]
    xor r13d,r13d
.opcopy:
    cmp r13d,r15d
    jae .op
    mov eax,[rcx+r13*4]
    mov [rcx+r13*4+256],eax
    inc r13d
    jmp .opcopy
.op:
    xor r13d,r13d
.oploop:
    cmp r13d,r15d
    jae .done
    mov eax,r13d
    shr eax,3
    and eax,1                   ; a
    mov ecx,r13d
    shr ecx,2
    and ecx,1
    xor ecx,eax                 ; b
    mov edx,r13d
    shr edx,1
    and edx,1
    mov esi,r13d
    shr esi,2
    and esi,1
    xor edx,esi                 ; c
    mov esi,r13d
    and esi,1
    mov edi,r13d
    shr edi,1
    and edi,1
    xor esi,edi                 ; d
    lea esi,[rsi*8]
    lea edx,[rdx*4]
    add esi,edx
    lea ecx,[rcx*2]
    add esi,ecx
    add esi,eax                 ; idx brut
    mov ecx,4
    sub ecx,ebx
    shr esi,cl                  ; idx
    mov rcx,[r12+ST_TBUF]
    mov eax,[rcx+rsi*4+256]
    test r13d,1
    jz .opstore
    neg eax
.opstore:
    mov [rcx+r13*4],eax
    inc r13d
    jmp .oploop
.adst4:
    ; s[0..6] sur pile via registres : t dans tbuf
    mov rcx,[r12+ST_TBUF]
    mov r13d,[rcx]              ; t0
    mov r14d,[rcx+4]            ; t1
    mov r15d,[rcx+8]            ; t2
    mov ebx,[rcx+12]            ; t3 (ebx ecrase n, ok)
    ; s0=1321t0+3803t2+2482t3 ; s1=2482t0-1321t2-3803t3
    mov eax,r13d
    imul eax,1321
    mov edx,r15d
    imul edx,3803
    add eax,edx
    mov edx,ebx
    imul edx,2482
    add eax,edx
    push rax                    ; s0
    mov eax,r13d
    imul eax,2482
    mov edx,r15d
    imul edx,1321
    sub eax,edx
    mov edx,ebx
    imul edx,3803
    sub eax,edx
    push rax                    ; s1
    mov eax,r14d
    imul eax,3344
    push rax                    ; s3 (=3344 t1)
    mov eax,r13d
    sub eax,r15d
    add eax,ebx                 ; b7
    imul eax,3344
    push rax                    ; s2
    ; x0=s0+s3, x1=s1+s3, x2=s2, x3=s0+s1-s3 ; pile: [rsp]=s2,[rsp+8]=s3,[rsp+16]=s1,[rsp+24]=s0
    mov rcx,[r12+ST_TBUF]
    mov eax,[rsp+24]
    add eax,[rsp+8]
    mov ecx,12
    push rcx
    call A3Round2
    pop rcx
    mov rcx,[r12+ST_TBUF]
    mov [rcx],eax
    mov eax,[rsp+16]
    add eax,[rsp+8]
    mov ecx,12
    call A3Round2
    mov rcx,[r12+ST_TBUF]
    mov [rcx+4],eax
    mov eax,[rsp]
    mov ecx,12
    call A3Round2
    mov rcx,[r12+ST_TBUF]
    mov [rcx+8],eax
    mov eax,[rsp+24]
    add eax,[rsp+16]
    sub eax,[rsp+8]
    mov ecx,12
    call A3Round2
    mov rcx,[r12+ST_TBUF]
    mov [rcx+12],eax
    add rsp,32
.done:
    pop r15
    pop r14
    pop r13
    pop rbx
    ret

; A3InvIdentity(edi=n)
A3InvIdentity:
    mov eax,1
    mov ecx,edi
    shl eax,cl
    mov r8d,eax                 ; count
    mov rcx,[r12+ST_TBUF]
    xor edx,edx
.loop:
    cmp edx,r8d
    jae .done
    mov eax,[rcx+rdx*4]
    cmp edi,2
    je .n2
    cmp edi,3
    je .n3
    cmp edi,4
    je .n4
    lea eax,[rax*4]
    jmp .store
.n2:
    imul eax,5793
    push rcx
    push rdx
    push r8
    push rdi
    mov ecx,12
    call A3Round2
    pop rdi
    pop r8
    pop rdx
    pop rcx
    jmp .store
.n3:
    lea eax,[rax*2]
    jmp .store
.n4:
    imul eax,11586
    push rcx
    push rdx
    push r8
    push rdi
    mov ecx,12
    call A3Round2
    pop rdi
    pop r8
    pop rdx
    pop rcx
.store:
    mov [rcx+rdx*4],eax
    inc edx
    jmp .loop
.done:
    ret

; A3InvTransform2D(edi=tx_sz) : ST_DEQUANT (stride 64) -> ST_RESID
; locaux -4 txsz,-8 log2w,-12 log2h,-16 w,-20 h,-24 row_shift,-28 i,-32 j,-36 scale
A3InvTransform2D:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,56
    mov [rbp-4],edi
    lea rax,[A3_TX_W_LOG2]
    movzx eax,byte [rax+rdi]
    mov [rbp-8],eax
    lea rax,[A3_TX_H_LOG2]
    movzx eax,byte [rax+rdi]
    mov [rbp-12],eax
    mov eax,1
    mov ecx,[rbp-8]
    shl eax,cl
    mov [rbp-16],eax
    mov eax,1
    mov ecx,[rbp-12]
    shl eax,cl
    mov [rbp-20],eax
    lea rax,[A3_ROW_SHIFT]
    mov ecx,[rbp-4]
    movzx eax,byte [rax+rcx]
    mov [rbp-24],eax
    mov eax,[rbp-8]
    sub eax,[rbp-12]
    jns .abs
    neg eax
.abs:
    cmp eax,1
    sete al
    movzx eax,al
    mov [rbp-36],eax
    ; lignes
    mov dword [rbp-28],0
.row:
    mov eax,[rbp-28]
    cmp eax,[rbp-20]
    jae .cols
    mov rcx,[r12+ST_DEQUANT]
    mov eax,[rbp-28]
    lea rax,[rax*8]
    lea rax,[rax*8]
    lea rcx,[rcx+rax*4]
    mov rdx,[r12+ST_TBUF]
    xor r13d,r13d
.gather:
    cmp r13d,[rbp-16]
    jae .rowtx
    mov eax,[rcx+r13*4]
    cmp dword [rbp-36],0
    je .gstore
    imul eax,2896
    push rcx
    push rdx
    mov ecx,12
    call A3Round2
    pop rdx
    pop rcx
.gstore:
    mov [rdx+r13*4],eax
    inc r13d
    jmp .gather
.rowtx:
    mov eax,[r12+ST_PLANETX]
    ; ROW_DCT {0,1,4,11} ROW_ADST {2,3,5,6,7,8,13,15} sinon identite
    cmp eax,0
    je .rowdct
    cmp eax,1
    je .rowdct
    cmp eax,4
    je .rowdct
    cmp eax,11
    je .rowdct
    cmp eax,9
    je .rowid
    cmp eax,10
    je .rowid
    cmp eax,12
    je .rowid
    cmp eax,14
    je .rowid
    mov edi,[rbp-8]
    call A3InvAdst
    jmp .rowstore
.rowdct:
    mov edi,[rbp-8]
    call A3InvDct
    jmp .rowstore
.rowid:
    mov edi,[rbp-8]
    call A3InvIdentity
.rowstore:
    mov rcx,[r12+ST_RESID]
    mov eax,[rbp-28]
    lea rax,[rax*8]
    lea rax,[rax*8]
    lea rcx,[rcx+rax*4]
    mov rdx,[r12+ST_TBUF]
    xor r13d,r13d
.rs:
    cmp r13d,[rbp-16]
    jae .rownext
    mov eax,[rdx+r13*4]
    push rcx
    push rdx
    mov ecx,[rbp-24]
    call A3Round2
    pop rdx
    pop rcx
    cmp eax,32767
    jle .rsc1
    mov eax,32767
.rsc1:
    cmp eax,-32768
    jge .rsc2
    mov eax,-32768
.rsc2:
    mov [rcx+r13*4],eax
    inc r13d
    jmp .rs
.rownext:
    inc dword [rbp-28]
    jmp .row
.cols:
    mov dword [rbp-32],0
.col:
    mov eax,[rbp-32]
    cmp eax,[rbp-16]
    jae .done
    mov rcx,[r12+ST_RESID]
    mov eax,[rbp-32]
    lea rcx,[rcx+rax*4]
    mov rdx,[r12+ST_TBUF]
    xor r13d,r13d
.cgather:
    cmp r13d,[rbp-20]
    jae .coltx
    mov eax,r13d
    lea rax,[rax*8]
    lea rax,[rax*8]
    mov eax,[rcx+rax*4]
    mov [rdx+r13*4],eax
    inc r13d
    jmp .cgather
.coltx:
    mov eax,[r12+ST_PLANETX]
    ; COL_DCT {0,2,5,10} COL_ADST {1,3,4,6,7,8,12,14} sinon identite
    cmp eax,0
    je .coldct
    cmp eax,2
    je .coldct
    cmp eax,5
    je .coldct
    cmp eax,10
    je .coldct
    cmp eax,9
    je .colid
    cmp eax,11
    je .colid
    cmp eax,13
    je .colid
    cmp eax,15
    je .colid
    mov edi,[rbp-12]
    call A3InvAdst
    jmp .colstore
.coldct:
    mov edi,[rbp-12]
    call A3InvDct
    jmp .colstore
.colid:
    mov edi,[rbp-12]
    call A3InvIdentity
.colstore:
    mov rcx,[r12+ST_RESID]
    mov eax,[rbp-32]
    lea rcx,[rcx+rax*4]
    mov rdx,[r12+ST_TBUF]
    xor r13d,r13d
.cs:
    cmp r13d,[rbp-20]
    jae .colnext
    mov eax,[rdx+r13*4]
    push rcx
    push rdx
    mov ecx,4
    call A3Round2
    pop rdx
    pop rcx
    mov esi,r13d
    lea rsi,[rsi*8]
    lea rsi,[rsi*8]
    mov [rcx+rsi*4],eax
    inc r13d
    jmp .cs
.colnext:
    inc dword [rbp-32]
    jmp .col
.done:
    add rsp,56
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

; A3Reconstruct(edi=plane, esi=x, edx=y, ecx=tx_sz)
; locaux -4 plane,-8 x,-12 y,-16 txsz,-20 w,-24 h,-28 tw,-32 th,
; -36 dq_denom,-40 dc_q,-44 ac_q,-48 i,-52 j
A3Reconstruct:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,72
    mov [rbp-4],edi
    mov [rbp-8],esi
    mov [rbp-12],edx
    mov [rbp-16],ecx
    lea rax,[A3_TX_W]
    movzx eax,byte [rax+rcx]
    mov [rbp-20],eax
    cmp eax,32
    jbe .tw
    mov eax,32
.tw:
    mov [rbp-28],eax
    lea rax,[A3_TX_H]
    movzx eax,byte [rax+rcx]
    mov [rbp-24],eax
    cmp eax,32
    jbe .th
    mov eax,32
.th:
    mov [rbp-32],eax
    mov dword [rbp-36],1
    cmp ecx,3
    je .den2
    cmp ecx,9
    je .den2
    cmp ecx,10
    je .den2
    cmp ecx,17
    je .den2
    cmp ecx,18
    je .den2
    cmp ecx,4
    je .den4
    cmp ecx,11
    je .den4
    cmp ecx,12
    je .den4
    jmp .quant
.den2:
    mov dword [rbp-36],2
    jmp .quant
.den4:
    mov dword [rbp-36],4
.quant:
    ; dc_q / ac_q selon plan
    cmp dword [rbp-4],0
    je .q0
    cmp dword [rbp-4],1
    je .q1
    mov eax,[r12+ST_BASEQ]
    add eax,[r12+ST_DQ+12]
    call A3Clip255
    lea rcx,[A3_DC_Q]
    movzx eax,word [rcx+rax*2]
    mov [rbp-40],eax
    mov eax,[r12+ST_BASEQ]
    add eax,[r12+ST_DQ+16]
    call A3Clip255
    lea rcx,[A3_AC_Q]
    movzx eax,word [rcx+rax*2]
    mov [rbp-44],eax
    jmp .deq
.q0:
    mov eax,[r12+ST_BASEQ]
    add eax,[r12+ST_DQ]
    call A3Clip255
    lea rcx,[A3_DC_Q]
    movzx eax,word [rcx+rax*2]
    mov [rbp-40],eax
    mov eax,[r12+ST_BASEQ]
    call A3Clip255
    lea rcx,[A3_AC_Q]
    movzx eax,word [rcx+rax*2]
    mov [rbp-44],eax
    jmp .deq
.q1:
    mov eax,[r12+ST_BASEQ]
    add eax,[r12+ST_DQ+4]
    call A3Clip255
    lea rcx,[A3_DC_Q]
    movzx eax,word [rcx+rax*2]
    mov [rbp-40],eax
    mov eax,[r12+ST_BASEQ]
    add eax,[r12+ST_DQ+8]
    call A3Clip255
    lea rcx,[A3_AC_Q]
    movzx eax,word [rcx+rax*2]
    mov [rbp-44],eax
.deq:
    mov rdi,[r12+ST_DEQUANT]
    mov ecx,4096
    xor eax,eax
    rep stosd
    mov dword [rbp-48],0
.di:
    mov eax,[rbp-48]
    cmp eax,[rbp-32]
    jae .tx
    mov dword [rbp-52],0
.dj:
    mov eax,[rbp-52]
    cmp eax,[rbp-28]
    jae .dnexti
    mov eax,[rbp-48]
    imul eax,[rbp-28]
    add eax,[rbp-52]
    mov rcx,[r12+ST_QUANT]
    mov eax,[rcx+rax*4]
    mov ecx,[rbp-44]
    cmp dword [rbp-48],0
    jne .dqmul
    cmp dword [rbp-52],0
    jne .dqmul
    mov ecx,[rbp-40]
.dqmul:
    imul eax,ecx
    ; sign * ((abs & 0xFFFFFF) / denom)
    mov ebx,eax
    test eax,eax
    jns .dqabs
    neg eax
.dqabs:
    and eax,0xFFFFFF
    xor edx,edx
    div dword [rbp-36]
    test ebx,ebx
    jns .dqclip
    neg eax
.dqclip:
    cmp eax,32767
    jle .dqc1
    mov eax,32767
.dqc1:
    cmp eax,-32768
    jge .dqc2
    mov eax,-32768
.dqc2:
    mov rcx,[r12+ST_DEQUANT]
    mov edx,[rbp-48]
    lea rdx,[rdx*8]
    lea rdx,[rdx*8]
    add edx,[rbp-52]
    mov [rcx+rdx*4],eax
    inc dword [rbp-52]
    jmp .dj
.dnexti:
    inc dword [rbp-48]
    jmp .di
.tx:
    mov edi,[rbp-16]
    call A3InvTransform2D
    ; ajout residual avec flips
    mov edi,[rbp-4]
    call A3Plane
    mov r13,rax                 ; ptr
    mov r14d,ecx                ; stride
    mov eax,[r12+ST_PLANETX]
    xor r15d,r15d               ; flip_ud
    cmp eax,4
    je .fud
    cmp eax,7
    je .fud
    cmp eax,14
    je .fud
    cmp eax,6
    jne .flip_lr
.fud:
    mov r15d,1
.flip_lr:
    xor ebx,ebx                 ; flip_lr
    cmp eax,5
    je .flr
    cmp eax,8
    je .flr
    cmp eax,15
    je .flr
    cmp eax,6
    jne .add
.flr:
    mov ebx,1
.add:
    mov dword [rbp-48],0
.ai:
    mov eax,[rbp-48]
    cmp eax,[rbp-24]
    jae .done
    mov dword [rbp-52],0
.aj:
    mov eax,[rbp-52]
    cmp eax,[rbp-20]
    jae .anexti
    mov eax,[rbp-52]
    test ebx,ebx
    jz .xx
    mov eax,[rbp-20]
    dec eax
    sub eax,[rbp-52]
.xx:
    add eax,[rbp-8]             ; x+xx
    mov ecx,[rbp-48]
    test r15d,r15d
    jz .yy
    mov ecx,[rbp-24]
    dec ecx
    sub ecx,[rbp-48]
.yy:
    add ecx,[rbp-12]            ; y+yy
    imul ecx,r14d
    add ecx,eax
    mov rdx,[r12+ST_RESID]
    mov eax,[rbp-48]
    lea rax,[rax*8]
    lea rax,[rax*8]
    add eax,[rbp-52]
    mov eax,[rdx+rax*4]
    movzx edx,byte [r13+rcx]
    add eax,edx
    cmp eax,0
    jge .cliphi
    xor eax,eax
.cliphi:
    cmp eax,255
    jle .store
    mov eax,255
.store:
    mov [r13+rcx],al
    inc dword [rbp-52]
    jmp .aj
.anexti:
    inc dword [rbp-48]
    jmp .ai
.done:
    add rsp,72
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

; A3Clip255(eax) -> eax 0..255
A3Clip255:
    cmp eax,0
    jge .hi
    xor eax,eax
    ret
.hi:
    cmp eax,255
    jle .done
    mov eax,255
.done:
    ret
