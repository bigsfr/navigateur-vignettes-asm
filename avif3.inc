; ============================================================================
; avif3.inc - Decodeur de tuile AV1 intra (v48 + filter-intra/edge v49
; + deblocking 7.14 et CDEF 7.15 v50 + v51 fusion des 3 copies
; prouvees : chroma 4:2:2/4:4:4 et profondeurs 10/12 bits (plans
; internes et sorties en uint16 natif, strides en echantillons),
; loop restoration 7.17 + delta_q/delta_lf, multi-tuiles/SB128/
; lossless ; alpha compose par le wrapper main.asm).
; 100% assembleur x64 NASM, aucune librairie. A inclure APRES avif.inc,
; avif2.inc et av1_tables.inc (tables normatives spec AV1 generees).
;
; Sous-ensemble vise v51 (refus propre code 1 hors sous-ensemble,
; jamais de faux pixel) : profils 0/1/2, 8/10/12 bits, mono/4:2:0/
; 4:2:2/4:4:4 selon combinaisons de profil valides (4:4:0 et matrice
; identite GBR refuses), superbloc 64 ou 128, multi-tuiles <= 32
; (CDF/contextes/disponibilites reinitialises par tuile, deblock/
; CDEF/restoration frame-wide comme en mono-tuile),
; keyframe intra primary_ref=7, deblocking loop filter, CDEF ET
; loop restoration acceptes (ordre spec deblock 7.14 puis CDEF 7.15
; puis restoration 7.17 : niveaux[4]/sharpness/delta_enabled/ref+mode
; deltas frame header, bords tx, filterSize 4/8/16, lvl adaptatif
; ref intra + DeltaLF par MI (delta_lf v51, multi ou non), mode
; deltas parses/stockes sans effet en intra 7.14.5 ;
; read_cdef L(cdef_bits) par bloc 64x64 apres skip, filtre 7.15
; direction/damping/pri/sec/chroma ; read_lr par superbloc avant
; partition (CDF use_wiener/use_sgrproj/restoration_type, subexp
; booleen Wiener/SGR, references par plan reinitialisees par tuile),
; filtre 7.17 Wiener + self-guided par rectangle (unite x stripe),
; source CurrFrame hors stripe / CdefFrame dedans, generalise
; subx/suby et profondeur (spec 7.17.2/3/4), voir fin de fichier),
; delta_q_present accepte (read_delta_qindex par superbloc,
; CurrentQIndex applique a la dequantification, reinitialise par
; tuile ; requis par delta_lf_present, lu seulement si
; delta_q_present),
; filter-intra ET intra-edge-filter acceptes (v49 :
; enable_filter_intra 0/1 syntaxe par bloc 5.11.24 + prediction
; recursive 7.11.2.3 ; enable_intra_edge_filter 0/1, voir ci-dessous),
; pas de segmentation/qmatrix/SCT/intrabc/palette/superres/grain,
; lossless accepte (coded_lossless, tx only-4x4, WHT 4x4 clamp
; Max(BitDepth+6,16), pas de read_cdef ni tx-type, CfL seulement si
; get_plane_residual_size(MiSize,1)==BLOCK_4X4 spec 8.3.2),
; tx mode only4x4(lossless)/largest/select,
; reduced tx set 0/1, disable_cdf_update 0/1. Alpha : item mono
; decode par ce meme decodeur via AvifParseAlpha + composition
; wrapper (main.asm), jamais ignore.
; Modes intra complets (directionnels AVEC intra edge filter +
; edge upsample si enable_intra_edge_filter=1 en sequence, spec
; 7.11.2.4/7/8/9/10/11/12 : aucun bit par bloc, filterType derive
; des modes smooth voisins (7.11.2.8), force/upsample derives de
; w+h et de l'angle ; smooth, PAETH spec, CfL), transformees
; DCT/ADST/identite, coefficients complets.
; Trace type 6 (bloc use_filter_intra=1) : [6,row,col,MiSize,mode].
; Trace type 10 (cdef_idx lu, par bloc 64x64) :
; [10, sb_r_mi, sb_c_mi, idx, cdef_bits, damping,
;  y_pri|y_sec<<8|uv_pri<<16|uv_sec<<24, 0].
; Trace type 11 (bloc CDEF 8x8, idx != -1) :
; [11, r_mi, c_mi, idx, yDir (-1 si 4 MI skip), var,
;  pri_y_ajuste|sec_y<<16, pri_uv|sec_uv<<16].
; Trace type 12 (bord deblock filtre, v50 fusion : type 10 de la copie
; deblock renumerote, 10/11 pris par CDEF) : [12, plane|pass<<8|
;  filterSize<<16|lvl<<24, row, col, xP, yP,
;  txSz|prevTxSz<<8|isBlockEdge<<16|skip<<24,
;  limit|blimit<<8|thresh<<16].
; Trace type 13 (unite LR lue, v51) : [13, plane, unitRow, unitCol,
;  rtype (0 none/1 wiener/2 sgrproj), sgr_set ou -1,
;  wiener v0|v1<<8|v2<<16|h0<<24 (octets signes),
;  h1|h2<<8|xqd0<<16|xqd1<<24 (octets signes)].
; Trace type 16 (deltas lus, v51, 1er bloc du superbloc) :
;  [16, sb_r_mi, sb_c_mi, CurrentQIndex, DeltaLF[0..3]].
; Trace type 17 (rectangle LR filtre, v51) : [17, plane, x, y, w, h,
;  rtype, unitRow<<16|unitCol].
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
;   (plans crops contigus uint16 natifs, strides en echantillons
;   w / (subx?ceil(w/2):w)), +64 trace q ou 0,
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
%define ST_CDEF_EN   452        ; enable_cdef sequence (v50)
%define ST_CDEF_BITS 456        ; cdef_bits 0..3
%define ST_CDEF_DAMP 460        ; CdefDamping 3..6
%define ST_CDEF_IDX  464        ; q grille cdef_idx (octets signes, -1 = aucun)
%define ST_CDEF_NCOL 472        ; cellules 64x64 en x = ceil(mi_cols/16)
%define ST_CDEF_NROW 476        ; cellules 64x64 en y
%define ST_CDEF_SRC0 480        ; q copie CurrFrame plan Y (meme layout padde)
%define ST_CDEF_SRC1 488        ; q copie plan U
%define ST_CDEF_SRC2 496        ; q copie plan V
%define ST_CDEF_FPLANE 504      ; parametres A3CdefFilterPlane (etat, pas global)
%define ST_CDEF_FR   508
%define ST_CDEF_FC   512
%define ST_CDEF_FPRI 516
%define ST_CDEF_FSEC 520
%define ST_CDEF_FDAMP 524
%define ST_CDEF_FDIR 528
; v50 fusion : etat loop filter deplace (452..528 pris par CDEF,
; 532..548 par ST_CDEF_FX0..FSUB en fin de fichier) -> 552+.
%define ST_LF_LEVEL  552        ; loop_filter_level[4] (v50)
%define ST_LF_SHARP  568
%define ST_LF_DELTA_EN 572
%define ST_LF_REFDELTA 576      ; 8 dwords signes
%define ST_LF_MODEDELTA 608     ; 2 dwords signes
%define ST_LF_STRUCT 616        ; q ptr params deblock (192 o, workspace)
%define ST_LF_EDGES  624        ; bords filtres (diagnostic)
; v51 fusion : offsets d'etat sans chevauchement (les 3 copies
; utilisaient 628+). Chroma/profondeur 632..691 (inchange copie A),
; tuiles/SB/lossless deplaces 628..671 -> 692..735 (+64),
; restoration/delta deplaces 632..935 -> 736..1039 (+104).
; ST_STATE_SIZE 1024 -> 1152.
; v51 chroma/profondeur
%define ST_DEPTH     632        ; 8, 10 ou 12
%define ST_SUBX      636        ; subsampling_x chroma (0 mono/luma)
%define ST_SUBY      640        ; subsampling_y chroma
%define ST_CLIPMAX   644        ; (1<<BitDepth)-1
%define ST_COEFFSHIFT 648       ; BitDepth-8 (0, 2, 4)
%define ST_MID       652        ; 1<<(BitDepth-1)
%define ST_PHEIGHT1  656        ; hauteur paddee plan chroma (echantillons)
%define ST_TXCLAMP   660        ; borne haute clamp H courant transformee
%define ST_CDEF_FSUBY 664       ; subsampling_y du plan CDEF courant
%define ST_DCQTAB    672        ; q table Dc_Qlookup profondeur
%define ST_ACQTAB    680        ; q table Ac_Qlookup profondeur
%define ST_DQCLIPHI  688        ; (1<<(7+BitDepth))-1, clip dequant
; v51 tuiles/SB128/lossless (+64 vs copie C)
%define ST_TILE_R0   692        ; bornes MI tuile courante [R0,R1)x[C0,C1)
%define ST_TILE_C0   696
%define ST_TILE_R1   700
%define ST_TILE_C1   704
%define ST_SB_MI     708        ; superbloc en MI : 16 (64) ou 32 (128)
%define ST_LOSSLESS  712        ; coded_lossless
%define ST_TILE_COLS 716
%define ST_TILE_ROWS 720
%define ST_TILE_IDX  724        ; tuile courante (raster)
%define ST_TILE_TR   728
%define ST_TILE_TC   732
; v51 loop restoration + delta_q/delta_lf (+104 vs copie B)
%define ST_LR_FTYPE  736        ; FrameRestorationType[3] (0/1/2/3)
%define ST_LR_USIZE  748        ; LoopRestorationSize[3]
%define ST_LR_UCOLS  760        ; unitCols[3]
%define ST_LR_UROWS  772        ; unitRows[3]
%define ST_LR_UOFF   784        ; offset unites[3] dans le tableau unites
%define ST_LR_UNITS  796        ; q tableau unites (32 o/unite)
%define ST_LR_CDEF0  804        ; q copie CdefFrame plan Y (layout padde)
%define ST_LR_CDEF1  812        ; q copie plan U
%define ST_LR_CDEF2  820        ; q copie plan V
%define ST_LR_TMP    828        ; q scratch LR (fenetre/A/B/F/intermediaire)
%define ST_LR_REFW   836        ; RefLrWiener[3][2][3] dwords (72 o)
%define ST_LR_REFSGR 908        ; RefSgrXqd[3][2] dwords (24 o)
%define ST_DQ_PRESENT 932       ; delta_q_present
%define ST_DQ_RES    936        ; delta_q_res
%define ST_DLF_PRESENT 940      ; delta_lf_present
%define ST_DLF_RES   944        ; delta_lf_res
%define ST_DLF_MULTI 948        ; delta_lf_multi
%define ST_READDELTAS 952       ; ReadDeltas (par superbloc)
%define ST_CURQ      956        ; CurrentQIndex
%define ST_DELTA_LF  960        ; DeltaLF[4] dwords signes (960..975)
%define ST_DLF_ARR   976        ; q DeltaLFs par MI (4 octets signes/MI)
%define ST_LR_PLANE  984        ; contexte filtre LR courant
%define ST_LR_X      988
%define ST_LR_Y      992
%define ST_LR_W      996
%define ST_LR_H      1000
%define ST_LR_UROW   1004
%define ST_LR_UCOL   1008
%define ST_LR_SSTART 1012       ; StripeStartY (signe)
%define ST_LR_SEND   1016       ; StripeEndY
%define ST_LR_ENDX   1020       ; PlaneEndX
%define ST_LR_ENDY   1024       ; PlaneEndY
%define ST_LR_RTYPE  1028
%define ST_LR_UNITPTR 1032      ; q unite courante (32 o)
%define ST_STATE_SIZE 1152        ; v51 fusion (etat jusqu'a 1039)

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

; A3CopyCdfs : CDF par defaut spec 9.4 dans l'etat (primary_ref=7).
; Appele a chaque tuile (v51 : CDF reinitialisees par tuile).
; Preserve rbx/rbp/r12-r15, ecrase rax/rcx/rsi/rdi.
A3CopyCdfs:
    cld
    A3COPYCDF YMODE,0
    A3COPYCDF UVCFL,0
    A3COPYCDF UVNOCFL,0
    A3COPYCDF ANGLE,0
    A3COPYCDF PART8,0
    A3COPYCDF PART16,0
    A3COPYCDF PART32,0
    A3COPYCDF PART64,0
    A3COPYCDF PART128,0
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
    A3COPYCDF DELTAQ,0          ; v51 fusion : delta_q/delta_lf + LR
    A3COPYCDF DELTALF,0
    A3COPYCDF DELTALFM,0
    A3COPYCDF USEWIENER,0
    A3COPYCDF USESGR,0
    A3COPYCDF RESTYPE,0
    ret

; A3ClearTileContexts : clear_above/left_context de la tuile courante
; (spec decode_tile) : contextes coeff lvl/dc au-dessus des colonnes
; de la tuile et a gauche de ses lignes, 3 plans (chroma : indices
; >>subx au-dessus, >>suby a gauche, v51 fusion ; layout tableau
; plane*mi_cols/mi_rows comme A3Coeffs).
; Preserve rbx/rbp/r12-r15.
A3ClearTileContexts:
    push rbx
    push r13
    push r14
    xor ebx,ebx                 ; plane
.plane:
    cmp ebx,3
    jae .done
    mov r13d,[r12+ST_TILE_C0]
    mov r14d,[r12+ST_TILE_C1]
    test ebx,ebx
    jz .above
    mov ecx,[r12+ST_SUBX]
    shr r13d,cl
    shr r14d,cl
.above:
    cmp r13d,r14d
    jae .left_init
    mov eax,ebx
    imul eax,[r12+ST_MI_COLS]
    add eax,r13d
    mov rcx,[r12+ST_ABOVE_LVL]
    mov byte [rcx+rax],0
    mov rcx,[r12+ST_ABOVE_DC]
    mov byte [rcx+rax],0
    inc r13d
    jmp .above
.left_init:
    mov r13d,[r12+ST_TILE_R0]
    mov r14d,[r12+ST_TILE_R1]
    test ebx,ebx
    jz .left
    mov ecx,[r12+ST_SUBY]
    shr r13d,cl
    shr r14d,cl
.left:
    cmp r13d,r14d
    jae .nextplane
    mov eax,ebx
    imul eax,[r12+ST_MI_ROWS]
    add eax,r13d
    mov rcx,[r12+ST_LEFT_LVL]
    mov byte [rcx+rax],0
    mov rcx,[r12+ST_LEFT_DC]
    mov byte [rcx+rax],0
    inc r13d
    jmp .left
.nextplane:
    inc ebx
    jmp .plane
.done:
    pop r14
    pop r13
    pop rbx
    ret

; A3IsTileColStart(edi=col MI) -> eax 1 si debut interieur de tuile
; (frontiere verticale entre tuiles, col > 0). Preserve tout sauf rax/rcx/rdx.
A3IsTileColStart:
    xor eax,eax
    test edi,edi
    jz .done
    mov rcx,[r12+ST_INFO]
    lea rcx,[rcx+AV_MI_COL_STARTS]
    mov edx,1
.loop:
    cmp edx,[r12+ST_TILE_COLS]
    jae .done
    cmp edi,[rcx+rdx*4]
    je .yes
    inc edx
    jmp .loop
.yes:
    mov eax,1
.done:
    ret

; A3IsTileRowStart(edi=row MI) -> eax 1 si debut interieur de tuile.
A3IsTileRowStart:
    xor eax,eax
    test edi,edi
    jz .done
    mov rcx,[r12+ST_INFO]
    lea rcx,[rcx+AV_MI_ROW_STARTS]
    mov edx,1
.loop:
    cmp edx,[r12+ST_TILE_ROWS]
    jae .done
    cmp edi,[rcx+rdx*4]
    je .yes
    inc edx
    jmp .loop
.yes:
    mov eax,1
.done:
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
    jnz .unsupported            ; v51 fusion : tout le sous-ensemble accepte
.covok:
    mov rbp,[r12+ST_INFO]
    mov eax,[rbp+AV_FILTER_INTRA_BITS]
    shr eax,1
    and eax,1
    mov [r12+ST_EDGE_EN],eax    ; enable_intra_edge_filter accepte
    cmp dword [rbp+AV_PROFILE],2
    ja .unsupported             ; profils 0/1/2 (v51)
    mov eax,[rbp+AV_DEPTH]
    cmp eax,8
    je .depthok
    cmp eax,10
    je .depthok
    cmp eax,12
    jne .unsupported            ; profondeurs 8/10/12 (v51)
.depthok:
    mov [r12+ST_DEPTH],eax
    cmp dword [rbp+AV_MONO],0
    jne .mcok                   ; mono (dont alpha) : mc sans objet
    cmp dword [rbp+AV_MC],0
    je .unsupported             ; matrice identite GBR : refuse (v51)
.mcok:
    ; combinaison profil/profondeur/chroma valide (spec annexe A) :
    ; p0 : 8/10 mono/420 ; p1 : 8/10 444 ; p2 : mono, 422 8/10/12,
    ; 420/444 12 bits. Le parseur ne produit que ces cas ; garde dure.
    cmp dword [rbp+AV_MONO],0
    jne .combo_mono
    cmp dword [rbp+AV_SUBSX],1
    ja .unsupported
    cmp dword [rbp+AV_SUBSY],1
    ja .unsupported
    cmp dword [rbp+AV_SUBSX],0
    jne .combo_sub
    cmp dword [rbp+AV_SUBSY],0
    jne .unsupported            ; 4:4:0 refuse
.combo_sub:
    cmp dword [rbp+AV_PROFILE],0
    je .combo_p0
    cmp dword [rbp+AV_PROFILE],1
    je .combo_p1
    ; profil 2 non mono
    cmp dword [rbp+AV_SUBSX],1
    jne .combo_p2_444
    cmp dword [rbp+AV_SUBSY],0
    je .combo_ok                ; 422, 8/10/12
    cmp dword [r12+ST_DEPTH],12
    je .combo_ok                ; 420 12 bits
    jmp .unsupported
.combo_p2_444:
    cmp dword [r12+ST_DEPTH],12
    je .combo_ok                ; 444 12 bits
    jmp .unsupported
.combo_p0:
    cmp dword [r12+ST_DEPTH],12
    je .unsupported
    cmp dword [rbp+AV_SUBSX],1
    jne .unsupported
    cmp dword [rbp+AV_SUBSY],1
    jne .unsupported            ; profil 0 : 420 seulement
    jmp .combo_ok
.combo_p1:
    cmp dword [r12+ST_DEPTH],12
    je .unsupported
    cmp dword [rbp+AV_SUBSX],0
    jne .unsupported
    cmp dword [rbp+AV_SUBSY],0
    jne .unsupported            ; profil 1 : 444 seulement
    jmp .combo_ok
.combo_mono:
    cmp dword [rbp+AV_PROFILE],1
    je .unsupported             ; pas de mono en profil 1
.combo_ok:
    ; v51 : SB128 accepte (superbloc 32 MI, partition 128x128)
    mov dword [r12+ST_SB_MI],16
    cmp dword [rbp+AV_USE128],0
    je .sbok
    mov dword [r12+ST_SB_MI],32
.sbok:
    ; v51 : delta_q_present accepte (read_delta_qindex, voir
    ; A3ReadDeltas) ; champs relus + bornes defensives plus bas.
    ; v51 : lossless accepte (coded_lossless : base_q=0, deltas nuls,
    ; tx only-4x4/WHT ; verifie ci-dessous avec tx_mode/base_q)
    mov eax,[rbp+AV_CODED_LOSSLESS]
    mov [r12+ST_LOSSLESS],eax
    cmp dword [rbp+AV_PRIMARY_REF],7
    jne .unsupported
    ; CDEF accepte v50 : parametres relus + bornes defensives
    mov eax,[rbp+AV_ENABLE_CDEF]
    mov [r12+ST_CDEF_EN],eax
    mov eax,[rbp+AV_CDEF_BITS]
    cmp eax,3
    ja .unsupported
    mov [r12+ST_CDEF_BITS],eax
    mov eax,[rbp+AV_CDEF_DAMPING]
    cmp eax,3
    jb .unsupported
    cmp eax,6
    ja .unsupported
    mov [r12+ST_CDEF_DAMP],eax
    xor ecx,ecx                 ; forces : pri <= 15, sec dans {0,1,2,4}
.cdefchk:
    cmp ecx,8
    jae .cdefchkdone
    lea rax,[rcx*4]
    cmp dword [rbp+AV_CDEF_STRENGTHS+rax*4],15
    ja .unsupported
    cmp dword [rbp+AV_CDEF_STRENGTHS+rax*4+8],15
    ja .unsupported
    mov eax,[rbp+AV_CDEF_STRENGTHS+rax*4+4]
    cmp eax,4
    ja .unsupported
    cmp eax,3
    je .unsupported             ; 3 brut deja remappe en 4 par avif.inc
    lea rax,[rcx*4]
    mov eax,[rbp+AV_CDEF_STRENGTHS+rax*4+12]
    cmp eax,4
    ja .unsupported
    cmp eax,3
    je .unsupported
    inc ecx
    jmp .cdefchk
.cdefchkdone:
    ; deblocking accepte v50 (niveaux relus plus bas) ; v51 :
    ; delta_q/delta_lf et loop restoration acceptes, champs relus
    ; depuis l'info phase 1 (lr_params deja parse par avif.inc :
    ; lr_type remappe, lr_unit_shift, lr_uv_shift, uses_lr) avec
    ; bornes defensives. Si enable_restoration=0, types forces a
    ; NONE (spec lr_params) quoi que contienne l'info.
    mov eax,[rbp+AV_DELTA_Q_PRESENT]
    mov [r12+ST_DQ_PRESENT],eax
    mov eax,[rbp+AV_DELTA_Q_RES]
    cmp eax,3
    ja .unsupported
    mov [r12+ST_DQ_RES],eax
    mov eax,[rbp+AV_DELTA_LF_PRESENT]
    mov [r12+ST_DLF_PRESENT],eax
    mov eax,[rbp+AV_DELTA_LF_RES]
    cmp eax,3
    ja .unsupported
    mov [r12+ST_DLF_RES],eax
    mov eax,[rbp+AV_DELTA_LF_MULTI]
    cmp eax,1
    ja .unsupported
    mov [r12+ST_DLF_MULTI],eax
    xor ecx,ecx                 ; FrameRestorationType[3] <= 3
.lrchk:
    cmp ecx,3
    jae .lrchkdone
    mov eax,[rbp+AV_LR_TYPE+rcx*4]
    cmp dword [rbp+AV_ENABLE_RESTORATION],0
    jne .lrchkstore
    xor eax,eax                 ; restoration off : NONE partout
.lrchkstore:
    cmp eax,3
    ja .unsupported
    mov [r12+ST_LR_FTYPE+rcx*4],eax
    inc ecx
    jmp .lrchk
.lrchkdone:
    mov eax,[rbp+AV_LR_UNIT_SHIFT]
    cmp eax,2
    ja .unsupported
    mov ecx,2
    sub ecx,eax                 ; 2 - lr_unit_shift
    mov eax,256
    shr eax,cl                  ; LoopRestorationSize[0] = 64/128/256
    mov [r12+ST_LR_USIZE],eax
    mov ecx,[rbp+AV_LR_UV_SHIFT]
    cmp ecx,1
    ja .unsupported
    shr eax,cl                  ; taille chroma (>> lr_uv_shift)
    mov [r12+ST_LR_USIZE+4],eax
    mov [r12+ST_LR_USIZE+8],eax
    mov eax,[rbp+AV_FILTER_INTRA_BITS]
    and eax,1                   ; enable_filter_intra : accepte
    mov [r12+ST_ENABLEFI],eax
    cmp dword [r12+ST_LOSSLESS],0
    je .txlossy
    cmp dword [rbp+AV_TX_MODE],0    ; lossless : TX_MODE_ONLY_4X4 force spec
    jne .unsupported
    cmp dword [rbp+AV_BASE_Q],0
    jne .unsupported
    jmp .txok
.txlossy:
    cmp dword [rbp+AV_TX_MODE],1
    je .txok
    cmp dword [rbp+AV_TX_MODE],2
    jne .unsupported
.txok:
    mov eax,[rbp+AV_BASE_Q]
    cmp eax,255
    ja .unsupported
    test eax,eax
    jnz .baseqok
    cmp dword [r12+ST_LOSSLESS],0
    je .unsupported             ; base_q=0 sans coded_lossless : refuse
.baseqok:
    mov [r12+ST_BASEQ],eax
    mov [r12+ST_CURQ],eax       ; CurrentQIndex = base_q_idx (v51)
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
    mov eax,[rbp+AV_SUBSX]
    mov [r12+ST_SUBX],eax
    mov eax,[rbp+AV_SUBSY]
    mov [r12+ST_SUBY],eax
    jmp .depthstate
.mono:
    mov dword [r12+ST_SUBX],0
    mov dword [r12+ST_SUBY],0
.depthstate:
    mov eax,[r12+ST_DEPTH]
    sub eax,8
    mov [r12+ST_COEFFSHIFT],eax
    mov ecx,[r12+ST_DEPTH]
    mov eax,1
    shl eax,cl
    dec eax
    mov [r12+ST_CLIPMAX],eax
    mov ecx,[r12+ST_DEPTH]
    dec ecx
    mov eax,1
    shl eax,cl
    mov [r12+ST_MID],eax
    mov ecx,[r12+ST_DEPTH]
    add ecx,7
    mov eax,1
    shl eax,cl
    dec eax
    mov [r12+ST_DQCLIPHI],eax
    lea rax,[A3_DC_Q]           ; tables quant selon profondeur
    lea rcx,[A3_AC_Q]
    cmp dword [r12+ST_DEPTH],10
    je .q10
    cmp dword [r12+ST_DEPTH],12
    jne .qset2
    lea rax,[A3_DC_Q12]
    lea rcx,[A3_AC_Q12]
    jmp .qset2
.q10:
    lea rax,[A3_DC_Q10]
    lea rcx,[A3_AC_Q10]
.qset2:
    mov [r12+ST_DCQTAB],rax
    mov [r12+ST_ACQTAB],rcx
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
    ; v51 : unitCols/unitRows par plan (count_units_in_frame spec
    ; 7.17.1 : Max((frameSize + (unitSize>>1)) / unitSize, 1),
    ; frameSize = Round2(W,subX) / Round2(H,subY), v51 fusion)
    xor ecx,ecx                 ; plan
.lrunits:
    cmp ecx,3
    jae .lrunitsdone
    mov eax,[r12+ST_W]
    test ecx,ecx
    jz .lrw
    cmp dword [r12+ST_SUBX],0
    je .lrw
    inc eax
    shr eax,1                   ; Round2(W,subX)
.lrw:
    mov edx,[r12+ST_LR_USIZE+rcx*4]
    mov r8d,edx
    shr r8d,1
    add eax,r8d
    xor edx,edx
    div dword [r12+ST_LR_USIZE+rcx*4]
    test eax,eax
    jnz .lrcols
    mov eax,1
.lrcols:
    mov [r12+ST_LR_UCOLS+rcx*4],eax
    mov eax,[r12+ST_H]
    test ecx,ecx
    jz .lrh
    cmp dword [r12+ST_SUBY],0
    je .lrh
    inc eax
    shr eax,1                   ; Round2(H,subY)
.lrh:
    mov edx,[r12+ST_LR_USIZE+rcx*4]
    mov r8d,edx
    shr r8d,1
    add eax,r8d
    xor edx,edx
    div dword [r12+ST_LR_USIZE+rcx*4]
    test eax,eax
    jnz .lrrows
    mov eax,1
.lrrows:
    mov [r12+ST_LR_UROWS+rcx*4],eax
    inc ecx
    jmp .lrunits
.lrunitsdone:
    ; offsets unites par plan (cumul urows*ucols)
    mov dword [r12+ST_LR_UOFF],0
    mov eax,[r12+ST_LR_UROWS]
    imul eax,[r12+ST_LR_UCOLS]
    mov [r12+ST_LR_UOFF+4],eax
    mov eax,[r12+ST_LR_UROWS+4]
    imul eax,[r12+ST_LR_UCOLS+4]
    add eax,[r12+ST_LR_UOFF+4]
    mov [r12+ST_LR_UOFF+8],eax
    ; ---- v51 : validation tuiles (defensive, fuzz) ----
    mov eax,[rbp+AV_TILE_COLS]
    mov [r12+ST_TILE_COLS],eax
    cmp eax,1
    jb .unsupported
    cmp eax,64
    ja .unsupported
    mov eax,[rbp+AV_TILE_ROWS]
    mov [r12+ST_TILE_ROWS],eax
    cmp eax,1
    jb .unsupported
    cmp eax,64
    ja .unsupported
    mov eax,[r12+ST_TILE_COLS]
    imul eax,[r12+ST_TILE_ROWS]
    cmp eax,32
    ja .unsupported             ; table info 32 tuiles
    cmp [rbp+AV_TILES_LOCATED],eax
    jne .unsupported
    cmp dword [rbp+AV_MI_COL_STARTS],0
    jne .unsupported
    cmp dword [rbp+AV_MI_ROW_STARTS],0
    jne .unsupported
    xor ecx,ecx                 ; starts colonnes monotones, SB-alignes
.tcolchk:
    cmp ecx,[r12+ST_TILE_COLS]
    jae .tcoldone
    mov eax,[rbp+AV_MI_COL_STARTS+rcx*4+4]
    cmp eax,[rbp+AV_MI_COL_STARTS+rcx*4]
    jbe .unsupported
    cmp eax,[r12+ST_MI_COLS]
    ja .unsupported
    inc ecx
    cmp ecx,[r12+ST_TILE_COLS]
    jae .tcolchk                ; dernier start = mi_cols, pas d'alignement
    mov eax,[rbp+AV_MI_COL_STARTS+rcx*4]
    xor edx,edx
    div dword [r12+ST_SB_MI]
    test edx,edx
    jnz .unsupported
    jmp .tcolchk
.tcoldone:
    mov ecx,[r12+ST_TILE_COLS]
    mov eax,[rbp+AV_MI_COL_STARTS+rcx*4]
    cmp eax,[r12+ST_MI_COLS]
    jne .unsupported
    xor ecx,ecx                 ; starts lignes
.trowchk:
    cmp ecx,[r12+ST_TILE_ROWS]
    jae .trowdone
    mov eax,[rbp+AV_MI_ROW_STARTS+rcx*4+4]
    cmp eax,[rbp+AV_MI_ROW_STARTS+rcx*4]
    jbe .unsupported
    cmp eax,[r12+ST_MI_ROWS]
    ja .unsupported
    inc ecx
    cmp ecx,[r12+ST_TILE_ROWS]
    jae .trowchk
    mov eax,[rbp+AV_MI_ROW_STARTS+rcx*4]
    xor edx,edx
    div dword [r12+ST_SB_MI]
    test edx,edx
    jnz .unsupported
    jmp .trowchk
.trowdone:
    mov ecx,[r12+ST_TILE_ROWS]
    mov eax,[rbp+AV_MI_ROW_STARTS+rcx*4]
    cmp eax,[r12+ST_MI_ROWS]
    jne .unsupported
    xor ecx,ecx                 ; bornes de chaque tuile dans l'item
.ttilechk:
    mov eax,[r12+ST_TILE_COLS]
    imul eax,[r12+ST_TILE_ROWS]
    cmp ecx,eax
    jae .ttiledone
    lea rax,[rcx*2]
    mov rdx,[rbp+AV_TILES+rax*8+8]  ; len
    test rdx,rdx
    jz .unsupported
    mov rax,[rbp+AV_TILES+rax*8]    ; off relatif item
    add rax,rdx
    jc .unsupported
    cmp rax,[rbp+AV_ITEM_LEN]
    ja .unsupported
    inc ecx
    jmp .ttilechk
.ttiledone:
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
    ; ---- etat loop filter (v50, depuis info frame header) ----
    xor ecx,ecx
.lflev:
    cmp ecx,4
    jae .lflevdone
    mov eax,[rbp+AV_LF_LEVEL+rcx*4]
    mov [r12+ST_LF_LEVEL+rcx*4],eax
    inc ecx
    jmp .lflev
.lflevdone:
    mov eax,[rbp+AV_LF_SHARPNESS]
    mov [r12+ST_LF_SHARP],eax
    mov eax,[rbp+AV_LF_DELTA_ENABLED]
    mov [r12+ST_LF_DELTA_EN],eax
    xor ecx,ecx
.lfref:
    cmp ecx,8
    jae .lfrefdone
    mov eax,[rbp+AV_LF_REF_DELTAS+rcx*4]
    mov [r12+ST_LF_REFDELTA+rcx*4],eax
    inc ecx
    jmp .lfref
.lfrefdone:
    mov eax,[rbp+AV_LF_MODE_DELTAS]
    mov [r12+ST_LF_MODEDELTA],eax
    mov eax,[rbp+AV_LF_MODE_DELTAS+4]
    mov [r12+ST_LF_MODEDELTA+4],eax
    ; ---- layout workspace ----
    lea r13,[r12+ST_STATE_SIZE] ; curseur allocation
    mov [r12+ST_CDF],r13
    add r13,A3_CDF_TOTAL_BYTES
    ; plan Y padde uint16 : stride = mi_cols*4+64 echantillons,
    ; hauteur mi_rows*4+64, octets = stride*hauteur*2 (v51)
    mov eax,[r12+ST_MI_COLS]
    lea eax,[rax*4+64]
    mov [r12+ST_STRIDE0],eax
    mov [r12+ST_PLANE0],r13
    mov ecx,[r12+ST_MI_ROWS]
    lea ecx,[rcx*4+64]
    imul rax,rcx
    lea rax,[rax*2]
    add r13,rax
    ; plans chroma uint16 : stride = (mi_cols*4>>subx)+64,
    ; hauteur = (mi_rows*4>>suby)+64 (mono : 64x64, inutilises)
    cmp dword [r12+ST_MONO],0
    jne .monoplane
    mov eax,[r12+ST_MI_COLS]
    lea eax,[rax*4]
    mov ecx,[r12+ST_SUBX]
    shr eax,cl
    add eax,64
    mov [r12+ST_STRIDE1],eax
    mov eax,[r12+ST_MI_ROWS]
    lea eax,[rax*4]
    mov ecx,[r12+ST_SUBY]
    shr eax,cl
    add eax,64
    mov [r12+ST_PHEIGHT1],eax
    jmp .chromaalloc
.monoplane:
    mov dword [r12+ST_STRIDE1],64
    mov dword [r12+ST_PHEIGHT1],64
.chromaalloc:
    mov eax,[r12+ST_STRIDE1]
    mov [r12+ST_PLANE1],r13
    mov ecx,[r12+ST_PHEIGHT1]
    imul rax,rcx
    lea rax,[rax*2]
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
    add r13,3*34*34             ; v51 : BlockDecoded SB128 (stride 34)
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
    ; bords uint16 : buf[i] a ptr+(i+1)*2 ; ptr decale de +4 dans
    ; l'allocation pour que buf[-2] (edge upsample, 7.11.2.11) soit
    ; a ptr-2, dans l'allocation, jamais sur le tampon precedent.
    lea rax,[r13+4]
    mov [r12+ST_EDGEA],rax
    add r13,528
    lea rax,[r13+4]
    mov [r12+ST_EDGEL],rax
    add r13,528
    ; CDEF v50 : copies CurrFrame (memes tailles paddees que les plans)
    ; + grille cdef_idx par cellule 64x64. Alloue toujours (layout
    ; simple, workneed wrapper majore d'autant) meme si CDEF off.
    mov eax,[r12+ST_MI_COLS]
    add eax,15
    shr eax,4
    mov [r12+ST_CDEF_NCOL],eax
    mov eax,[r12+ST_MI_ROWS]
    add eax,15
    shr eax,4
    mov [r12+ST_CDEF_NROW],eax
    mov [r12+ST_CDEF_SRC0],r13
    mov eax,[r12+ST_STRIDE0]
    mov ecx,[r12+ST_MI_ROWS]
    lea ecx,[rcx*4+64]
    imul rax,rcx
    lea rax,[rax*2]             ; uint16 (v51)
    add r13,rax
    mov [r12+ST_CDEF_SRC1],r13
    mov eax,[r12+ST_STRIDE1]
    mov ecx,[r12+ST_PHEIGHT1]
    imul rax,rcx
    lea rax,[rax*2]
    add r13,rax
    mov [r12+ST_CDEF_SRC2],r13
    add r13,rax
    mov [r12+ST_CDEF_IDX],r13
    mov eax,[r12+ST_CDEF_NCOL]
    imul eax,[r12+ST_CDEF_NROW]
    add r13,rax
    add r13,15
    and r13,-16
    mov [r12+ST_LF_STRUCT],r13  ; params deblock 192 o (v50)
    add r13,192
    ; v51 LR : copies CdefFrame (memes tailles paddees que les plans,
    ; la copie CurrFrame pre-CDEF est deja ST_CDEF_SRC*), tableau
    ; unites (32 o/unite, zero = RESTORE_NONE), DeltaLFs par MI
    ; (4 octets signes), scratch filtre 128 Kio (fenetre + A/B/F +
    ; intermediaire Wiener, rectangles <= 64x64). Alloue toujours.
    mov [r12+ST_LR_CDEF0],r13
    mov eax,[r12+ST_STRIDE0]
    mov ecx,[r12+ST_MI_ROWS]
    lea ecx,[rcx*4+64]
    imul rax,rcx
    lea rax,[rax*2]             ; uint16 (v51 fusion)
    add r13,rax
    mov [r12+ST_LR_CDEF1],r13
    mov eax,[r12+ST_STRIDE1]
    mov ecx,[r12+ST_PHEIGHT1]   ; hauteur chroma reelle (suby, v51 fusion)
    imul rax,rcx
    lea rax,[rax*2]
    add r13,rax
    mov [r12+ST_LR_CDEF2],r13
    add r13,rax
    mov [r12+ST_LR_UNITS],r13
    mov eax,[r12+ST_LR_UOFF+8]
    mov ecx,[r12+ST_LR_UROWS+8]
    imul ecx,[r12+ST_LR_UCOLS+8]
    add eax,ecx                 ; total unites 3 plans
    shl rax,5                   ; * 32 o
    add r13,rax
    mov [r12+ST_DLF_ARR],r13
    mov eax,[r12+ST_MI_COLS]
    imul eax,[r12+ST_MI_ROWS]
    lea rax,[rax*4]             ; 4 octets/MI
    add r13,rax
    add r13,15
    and r13,-16
    mov [r12+ST_LR_TMP],r13
    add r13,131072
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
    mov rdi,[r12+ST_CDEF_IDX]   ; clear_cdef : idx = -1 partout
    mov ecx,[r12+ST_CDEF_NCOL]
    imul ecx,[r12+ST_CDEF_NROW]
    mov al,0xFF
    rep stosb
    ; ---- v51 : boucle tuiles (raster), CDF copiees par tuile
    ; via A3CopyCdfs (dont DELTAQ/DELTALF/LR/PART128, v51 fusion)
    ; bornes item dans le fichier
    mov rax,[rbp+AV_ITEM_OFF]
    mov rcx,[rbp+AV_ITEM_LEN]
    add rcx,rax
    jc .corrupt
    cmp rcx,[rbx+P_FILELEN]
    ja .corrupt
    mov dword [r12+ST_TILE_IDX],0
    mov dword [r12+ST_TILE_TR],0
.tilerow:
    mov eax,[r12+ST_TILE_TR]
    cmp eax,[r12+ST_TILE_ROWS]
    jae .tilesdone
    mov dword [r12+ST_TILE_TC],0
.tilecol:
    mov eax,[r12+ST_TILE_TC]
    cmp eax,[r12+ST_TILE_COLS]
    jae .tilenextrow
    ; bornes MI de la tuile
    mov ecx,[r12+ST_TILE_TR]
    mov eax,[rbp+AV_MI_ROW_STARTS+rcx*4]
    mov [r12+ST_TILE_R0],eax
    mov eax,[rbp+AV_MI_ROW_STARTS+rcx*4+4]
    mov [r12+ST_TILE_R1],eax
    mov ecx,[r12+ST_TILE_TC]
    mov eax,[rbp+AV_MI_COL_STARTS+rcx*4]
    mov [r12+ST_TILE_C0],eax
    mov eax,[rbp+AV_MI_COL_STARTS+rcx*4+4]
    mov [r12+ST_TILE_C1],eax
    ; CDF + contextes reinitialises par tuile (spec decode_tile)
    call A3CopyCdfs
    call A3ClearTileContexts
    ; entropie de la tuile idx (off/len relatifs item, valides)
    mov eax,[r12+ST_TILE_IDX]
    lea rcx,[rax*2]
    mov rdx,[rbp+AV_TILES+rcx*8]
    mov r8,[rbp+AV_TILES+rcx*8+8]
    mov rax,[rbp+AV_ITEM_OFF]
    add rax,rdx
    add rax,[r12+ST_FILE]       ; ptr tuile
    mov rdx,rax
    mov rcx,r12
    mov r9d,[rbp+AV_DISABLE_CDF]
    call Av1EcInit
    test eax,eax
    jnz .corrupt
    ; v51 fusion : decode_tile spec 5.11.4 par tuile : DeltaLF[i]=0,
    ; CurrentQIndex=base_q_idx (reinitialises a chaque tuile),
    ; RefLrWiener = Wiener_Taps_Mid {3,-7,15} par plan/pass,
    ; RefSgrXqd = Sgrproj_Xqd_Mid {-32,31} par plan.
    xor ecx,ecx                 ; index plan*2+pass (0..5)
.lrref:
    cmp ecx,6
    jae .lrrefdone
    lea rax,[rcx*2+rcx]         ; *3 coefficients
    mov dword [r12+ST_LR_REFW+rax*4],3
    mov dword [r12+ST_LR_REFW+rax*4+4],-7
    mov dword [r12+ST_LR_REFW+rax*4+8],15
    inc ecx
    jmp .lrref
.lrrefdone:
    xor ecx,ecx                 ; plan
.lrsgrref:
    cmp ecx,3
    jae .lrsgrrefdone
    mov dword [r12+ST_LR_REFSGR+rcx*8],-32
    mov dword [r12+ST_LR_REFSGR+rcx*8+4],31
    inc ecx
    jmp .lrsgrref
.lrsgrrefdone:
    mov dword [r12+ST_DELTA_LF],0
    mov dword [r12+ST_DELTA_LF+4],0
    mov dword [r12+ST_DELTA_LF+8],0
    mov dword [r12+ST_DELTA_LF+12],0
    mov eax,[r12+ST_BASEQ]
    mov [r12+ST_CURQ],eax       ; CurrentQIndex par tuile (v51 fusion)
    ; ---- boucle superblocs de la tuile ----
    mov r13d,[r12+ST_TILE_R0]   ; r
.sbrow:
    cmp r13d,[r12+ST_TILE_R1]
    jae .sbdone
    ; clear_left_context (comportement v50 conserve, par ligne de SB)
    mov rdi,[r12+ST_LEFT_LVL]
    mov eax,[r12+ST_MI_ROWS]
    lea rcx,[rax+rax*2]
    call A3Zero
    mov rdi,[r12+ST_LEFT_DC]
    mov eax,[r12+ST_MI_ROWS]
    lea rcx,[rax+rax*2]
    call A3Zero
    mov r14d,[r12+ST_TILE_C0]   ; c
.sbcol:
    cmp r14d,[r12+ST_TILE_C1]
    jae .sbnextrow
    mov [r12+ST_SB_R],r13d
    mov [r12+ST_SB_C],r14d
    mov eax,[r12+ST_DQ_PRESENT]
    mov [r12+ST_READDELTAS],eax ; ReadDeltas = delta_q_present (5.11.4)
    mov edi,r13d
    mov esi,r14d
    call A3ClearBlockDecoded
    mov edi,r13d
    mov esi,r14d
    call A3ReadLr               ; read_lr(r,c,sbSize) avant partition (v51)
    mov edi,r13d
    mov esi,r14d
    mov edx,12                  ; BLOCK_64X64
    cmp dword [r12+ST_SB_MI],32
    jne .sbpart
    mov edx,15                  ; BLOCK_128X128
.sbpart:
    call A3DecodePartition
    cmp dword [r12+ST_ERR],0
    jne .corrupt
    add r14d,[r12+ST_SB_MI]
    jmp .sbcol
.sbnextrow:
    add r13d,[r12+ST_SB_MI]
    jmp .sbrow
.sbdone:
    mov rcx,r12
    call Av1EcExitCheck
    test eax,eax
    jnz .corrupt
    cmp dword [r12+EC_ERR],0
    jne .corrupt
    inc dword [r12+ST_TILE_IDX]
    inc dword [r12+ST_TILE_TC]
    jmp .tilecol
.tilenextrow:
    inc dword [r12+ST_TILE_TR]
    jmp .tilerow
.tilesdone:
    ; ---- ordre spec : deblocking 7.14, puis CDEF 7.15, puis
    ; loop restoration 7.17 (v51 ; no-op si UsesLr=0) ----
    call A3LoopFilter
    cmp dword [r12+ST_ERR],0
    jne .corrupt
    call A3CdefProcess          ; v50 : no-op si enable_cdef=0
    call A3LrProcess            ; v51 : no-op si aucun plan restaure
    ; ---- crop sortie uint16 natif (v51) ----
    mov rsi,[r12+ST_PLANE0]
    mov rdi,[r12+ST_OUTY]
    xor r13d,r13d
.cropy:
    cmp r13d,[r12+ST_H]
    jae .cropydone
    mov ecx,[r12+ST_W]
    push rsi
    push rdi
    rep movsw
    pop rdi
    pop rsi
    mov eax,[r12+ST_STRIDE0]
    lea rax,[rax*2]
    add rsi,rax
    mov eax,[r12+ST_W]
    lea rax,[rax*2]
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
    mov eax,[r12+ST_W]          ; cw = subx ? ceil(w/2) : w
    cmp dword [r12+ST_SUBX],0
    je .cwok
    inc eax
    shr eax,1
.cwok:
    mov r14d,eax                ; cw
    mov eax,[r12+ST_H]          ; ch = suby ? ceil(h/2) : h
    cmp dword [r12+ST_SUBY],0
    je .chok
    inc eax
    shr eax,1
.chok:
    mov r13d,eax                ; ch lignes restantes
.cropcline:
    test r13d,r13d
    jz .cropcnext
    mov ecx,r14d
    push rsi
    push rdi
    rep movsw
    pop rdi
    pop rsi
    mov eax,[r12+ST_STRIDE1]
    lea rax,[rax*2]
    add rsi,rax
    lea rax,[r14*2]
    add rdi,rax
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
    mov ebx,[r12+ST_SUBX]       ; v51 (0 en mono)
    mov ebp,[r12+ST_SUBY]
.subs:
    ; sbw=(MiColEnd-c)>>subx, sbh=(MiRowEnd-r)>>suby (spec decode_tile,
    ; bornes de tuile v51 : voisin hors tuile = non decode)
    mov r8d,[r12+ST_TILE_C1]
    sub r8d,r14d
    mov ecx,ebx
    shr r8d,cl
    mov r9d,[r12+ST_TILE_R1]
    sub r9d,r13d
    mov ecx,ebp
    shr r9d,cl
    mov r10d,[r12+ST_SB_MI]
    mov ecx,ebp
    shr r10d,cl                 ; ymax = 16>>suby
    mov r11d,[r12+ST_SB_MI]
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
    imul edx,1156
    add rcx,rdx
    lea edx,[rdi+1]
    imul edx,34
    lea edx,[rdx+rsi+1]
    mov [rcx+rdx],al
    inc esi
    jmp .xloop
.xdone:
    inc edi
    jmp .yloop
.ydone:
    ; BlockDecoded[plane][sb_mi>>suby][-1] = 0
    mov rcx,[r12+ST_BLOCKDEC]
    mov edx,r15d
    imul edx,1156
    add rcx,rdx
    lea edx,[r10+1]
    imul edx,34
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
    cmp r13d,[r12+ST_TILE_R0]   ; v51 : voisin hors tuile = absent
    jbe .noabove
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
    cmp r14d,[r12+ST_TILE_C0]
    jbe .noleft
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
    cmp ebx,4
    je .ptr
    mov eax,A3_CDFOFF_PART128   ; bsl 5 (128) : CDF W128, 9 entrees (v51)
    mov ecx,9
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
    cmp dword [rbp-12],15       ; BLOCK_128X128 : pas de VERT_4 (spec 8.3.2)
    je .soh_done
    movzx ecx,word [rax+9*2]
    movzx esi,word [rax+8*2]
    sub ecx,esi
    add edx,ecx
.soh_done:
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
    cmp dword [rbp-12],15       ; BLOCK_128X128 : pas de HORZ_4 (spec 8.3.2)
    je .sov_done
    movzx ecx,word [rax+8*2]
    movzx esi,word [rax+7*2]
    sub ecx,esi
    add edx,ecx
.sov_done:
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
    ; has_chroma (spec decode_block : bh4==1 && subsampling_y &&
    ; MiRow pair, ou bw4==1 && subsampling_x && MiCol pair => 0)
    mov dword [r12+ST_HASCHROMA],0
    cmp dword [r12+ST_MONO],0
    jne .hc_done
    cmp r14d,1
    jne .hc2
    cmp dword [r12+ST_SUBY],0
    je .hc2
    test dword [r12+ST_MI_ROW],1
    jz .hc_done
.hc2:
    cmp r13d,1
    jne .hc_yes
    cmp dword [r12+ST_SUBX],0
    je .hc_yes
    test dword [r12+ST_MI_COL],1
    jz .hc_done
.hc_yes:
    mov dword [r12+ST_HASCHROMA],1
.hc_done:
    ; v51 : disponibilites bornees a la tuile (spec AvailU/AvailL)
    xor eax,eax
    mov ecx,[r12+ST_MI_ROW]
    cmp ecx,[r12+ST_TILE_R0]
    seta al
    mov [r12+ST_AVAILU],eax
    xor eax,eax
    mov ecx,[r12+ST_MI_COL]
    cmp ecx,[r12+ST_TILE_C0]
    seta al
    mov [r12+ST_AVAILL],eax
    mov eax,[r12+ST_AVAILU]
    mov [r12+ST_AVAILUC],eax
    mov eax,[r12+ST_AVAILL]
    mov [r12+ST_AVAILLC],eax
    cmp dword [r12+ST_HASCHROMA],0
    je .avc_none
    cmp r14d,1
    jne .avc2
    cmp dword [r12+ST_SUBY],0
    je .avc2
    xor eax,eax
    mov ecx,[r12+ST_MI_ROW]
    sub ecx,[r12+ST_TILE_R0]
    cmp ecx,2
    setae al
    mov [r12+ST_AVAILUC],eax
.avc2:
    cmp r13d,1
    jne .avc_done
    cmp dword [r12+ST_SUBX],0
    je .avc_done
    xor eax,eax
    mov ecx,[r12+ST_MI_COL]
    sub ecx,[r12+ST_TILE_C0]
    cmp ecx,2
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
    ; v51 : DeltaLFs[r][c][i] = DeltaLF[i] (spec decode_block,
    ; 4 octets signes par MI, pour le deblocking 7.14.4)
    mov eax,[r12+ST_MI_ROW]
    add eax,r15d
    imul eax,[r12+ST_MI_COLS]
    mov ecx,[r12+ST_MI_COL]
    add ecx,ebx
    add eax,ecx
    shl rax,2
    add rax,[r12+ST_DLF_ARR]
    mov ecx,[r12+ST_DELTA_LF]
    mov [rax],cl
    mov ecx,[r12+ST_DELTA_LF+4]
    mov [rax+1],cl
    mov ecx,[r12+ST_DELTA_LF+8]
    mov [rax+2],cl
    mov ecx,[r12+ST_DELTA_LF+12]
    mov [rax+3],cl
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

; A3ModeInfo : skip, read_cdef, y_mode, angle, uv_mode, cfl, angle uv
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
    call A3ReadCdef             ; read_cdef (spec 5.11.55) apres skip
    call A3ReadDeltas           ; v51 : read_delta_qindex + read_delta_lf
                                ; (spec 5.11.10 ordre : cdef, delta_q,
                                ; delta_lf, puis ReadDeltas=0)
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
    ; uv : CDF CfL selon spec 8.3.2 : en lossless, CfL autorise
    ; seulement si get_plane_residual_size(MiSize,1)==BLOCK_4X4 ;
    ; sinon (lossy) si max(bw,bh)<=32. (v51 : cause desync lossless 420)
    cmp dword [r12+ST_LOSSLESS],0
    je .uv_lossy
    lea rax,[A3_SUBSAMPLED]
    mov ecx,[r12+ST_MI_SIZE]
    lea ecx,[rcx*4]
    mov edx,[r12+ST_SUBX]
    lea edx,[rdx*2]
    add edx,[r12+ST_SUBY]       ; index subx*2+suby (v51 fusion)
    add ecx,edx
    movzx eax,byte [rax+rcx]
    test eax,eax                ; BLOCK_4X4 ?
    jnz .uvnocfl
    A3SYM A3_CDFOFF_UVCFL,dword [r12+ST_YMODE],15
    jmp .uvdone
.uv_lossy:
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
    cmp dword [r12+ST_LOSSLESS],0
    je .notlossless
    xor r13d,r13d               ; v51 lossless : TX_4X4, aucune syntaxe
    jmp .store
.notlossless:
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
    mov r8d,[r12+ST_SUBX]       ; v51
    mov r9d,[r12+ST_SUBY]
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

; A3Plane(edi=plane) -> rax ptr, ecx stride en echantillons uint16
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
    cmp dword [r12+ST_LOSSLESS],0
    je .notlossless
    xor eax,eax                 ; v51 lossless : TX_4X4 tous plans
    ret
.notlossless:
    test edi,edi
    jnz .chroma
    mov eax,[r12+ST_TXSIZE]
    ret
.chroma:
    lea rax,[A3_SUBSAMPLED]
    mov ecx,[r12+ST_MI_SIZE]
    lea ecx,[rcx*4]
    mov edx,[r12+ST_SUBX]
    lea edx,[rdx*2]
    add edx,[r12+ST_SUBY]       ; index subx*2+suby (v51)
    add ecx,edx
    movzx ecx,byte [rax+rcx]
    cmp ecx,21
    ja .invalid                 ; BLOCK_INVALID : partition interdite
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
.invalid:
    mov dword [r12+ST_ERR],1    ; jamais de faux pixel
    xor eax,eax
    ret

; A3Residual
; locaux: -4 plane, -8 txsz, -12 stepx, -16 stepy, -20 numw, -24 numh,
;         -28 basex, -32 basey, -36 y, -40 x
; A3Residual : spec 5.11.34, chunks 64x64 (v51 SB128 : blocs
; 128x128/128x64/64x128, ordre chunkY/chunkX/plane/y/x).
; locaux -4 plane -8 txsz -12 stepx -16 stepy -20 num4w -24 num4h
; -28 basex -32 basey -36 y -40 x -44 chunkx -48 chunky
; -52 widthchunks -56 heightchunks -60 chunksize -64 nplanes
A3Residual:
    push rbp
    mov rbp,rsp
    sub rsp,80
    lea rax,[A3_NUM4_W]
    mov ecx,[r12+ST_MI_SIZE]
    movzx eax,byte [rax+rcx]
    shr eax,4                   ; Block_Width>>6
    cmp eax,1
    jae .wc
    mov eax,1
.wc:
    mov [rbp-52],eax
    lea rax,[A3_NUM4_H]
    mov ecx,[r12+ST_MI_SIZE]
    movzx eax,byte [rax+rcx]
    shr eax,4
    cmp eax,1
    jae .hc
    mov eax,1
.hc:
    mov [rbp-56],eax
    mov eax,[r12+ST_MI_SIZE]
    cmp dword [rbp-52],1
    ja .chunk64
    cmp dword [rbp-56],1
    jbe .chunksz
.chunk64:
    mov eax,12                  ; BLOCK_64X64
.chunksz:
    mov [rbp-60],eax
    mov eax,1
    cmp dword [r12+ST_HASCHROMA],0
    je .np
    mov eax,3
.np:
    mov [rbp-64],eax
    mov dword [rbp-48],0        ; chunkY
.chunky:
    mov eax,[rbp-48]
    cmp eax,[rbp-56]
    jae .done
    mov dword [rbp-44],0        ; chunkX
.chunkx:
    mov eax,[rbp-44]
    cmp eax,[rbp-52]
    jae .nextchunky
    mov dword [rbp-4],0         ; plane
.plane:
    mov eax,[rbp-4]
    cmp eax,[rbp-64]
    jae .nextchunkx
    mov edi,[rbp-4]
    call A3GetTxSize            ; get_tx_size(plane,TxSize) MiSize reel
    mov [rbp-8],eax
    lea rcx,[A3_TX_W]
    movzx eax,byte [rcx+rax]
    shr eax,2
    mov [rbp-12],eax            ; stepX
    mov eax,[rbp-8]
    lea rcx,[A3_TX_H]
    movzx eax,byte [rcx+rax]
    shr eax,2
    mov [rbp-16],eax            ; stepY
    cmp dword [rbp-4],0
    je .psz0
    lea rax,[A3_SUBSAMPLED]
    mov ecx,[rbp-60]            ; chunkSize (SB128, v51)
    lea ecx,[rcx*4]
    mov edx,[r12+ST_SUBX]
    lea edx,[rdx*2]
    add edx,[r12+ST_SUBY]       ; index subx*2+suby (v51 fusion)
    add ecx,edx
    movzx ecx,byte [rax+rcx]
    cmp ecx,21
    ja .invalid                 ; BLOCK_INVALID (v51)
    jmp .psz
.psz0:
    mov ecx,[rbp-60]
.psz:
    lea rax,[A3_NUM4_W]
    movzx eax,byte [rax+rcx]
    mov [rbp-20],eax            ; num4x4W du chunk
    lea rax,[A3_NUM4_H]
    movzx eax,byte [rax+rcx]
    mov [rbp-24],eax
    mov eax,[r12+ST_MI_COL]
    cmp dword [rbp-4],0
    je .bx
    mov ecx,[r12+ST_SUBX]
    shr eax,cl
.bx:
    lea eax,[rax*4]
    mov [rbp-28],eax            ; baseXBlock
    mov eax,[r12+ST_MI_ROW]
    cmp dword [rbp-4],0
    je .by
    mov ecx,[r12+ST_SUBY]
    shr eax,cl
.by:
    lea eax,[rax*4]
    mov [rbp-32],eax            ; baseYBlock
    mov dword [rbp-36],0        ; y
.yloop:
    mov eax,[rbp-36]
    cmp eax,[rbp-24]
    jae .nextplane
    mov dword [rbp-40],0        ; x
.xloop:
    mov eax,[rbp-40]
    cmp eax,[rbp-20]
    jae .nexty
    mov edi,[rbp-4]
    mov esi,[rbp-28]
    mov edx,[rbp-32]
    mov ecx,[rbp-8]
    mov r8d,[rbp-44]
    shl r8d,4
    cmp dword [rbp-4],0
    je .xarg
    mov ecx,[r12+ST_SUBX]       ; chunkX en MI chroma (v51 fusion)
    shr r8d,cl
.xarg:
    add r8d,[rbp-40]
    mov r9d,[rbp-48]
    shl r9d,4
    cmp dword [rbp-4],0
    je .yarg
    mov ecx,[r12+ST_SUBY]       ; chunkY en MI chroma (v51 fusion)
    shr r9d,cl
.yarg:
    add r9d,[rbp-36]
    mov ecx,[rbp-8]             ; txSz (ecx ecrase par les shifts)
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
.nextchunkx:
    inc dword [rbp-44]
    jmp .chunkx
.nextchunky:
    inc dword [rbp-48]
    jmp .chunky
.invalid:
    mov dword [r12+ST_ERR],1    ; BLOCK_INVALID : jamais de faux pixel
.done:
    add rsp,80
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
    je .subs0
    mov eax,[r12+ST_SUBX]       ; v51
.subs0:
    mov [rbp-28],eax
    xor eax,eax
    cmp dword [rbp-4],0
    je .subs1
    mov eax,[r12+ST_SUBY]
.subs1:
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
    ; blockdec : index ((v)+1)*34+(u+1), stride 34 (SB128)
    mov rcx,[r12+ST_BLOCKDEC]
    mov eax,[rbp-4]
    imul eax,1156
    add rcx,rax
    mov eax,[rbp-36]
    mov ecx,[r12+ST_SB_MI]
    dec ecx
    and eax,ecx                 ; row & (sb_mi-1)
    mov edx,[rbp-32]
    mov ecx,edx
    shr eax,cl
    dec eax
    inc eax                     ; (sub_row>>suby)-1+1
    imul eax,34
    mov edx,[rbp-40]
    mov ecx,[r12+ST_SB_MI]
    dec ecx
    and edx,ecx                 ; col & (sb_mi-1)
    mov ecx,[rbp-28]
    shr edx,cl
    add edx,[rbp-44]
    inc edx
    add eax,edx
    mov rdx,[r12+ST_BLOCKDEC]
    mov ecx,[rbp-4]
    imul ecx,1156
    add rdx,rcx
    movzx eax,byte [rdx+rax]
    mov [rbp-64],eax
    mov eax,[rbp-36]
    mov ecx,[r12+ST_SB_MI]
    dec ecx
    and eax,ecx                 ; row & (sb_mi-1)
    mov ecx,[rbp-32]
    shr eax,cl
    add eax,[rbp-48]
    inc eax
    imul eax,34
    mov edx,[rbp-40]
    mov ecx,[r12+ST_SB_MI]
    dec ecx
    and edx,ecx                 ; col & (sb_mi-1)
    mov ecx,[rbp-28]
    shr edx,cl                     ; (sub_col>>subx)-1+1
    add eax,edx
    mov rdx,[r12+ST_BLOCKDEC]
    mov ecx,[rbp-4]
    imul ecx,1156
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
    imul ecx,1156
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
    mov ecx,[r12+ST_SB_MI]
    dec ecx
    and eax,ecx                 ; row & (sb_mi-1)
    mov ecx,[rbp-32]
    shr eax,cl
    add eax,r8d
    inc eax
    imul eax,34
    mov ecx,[rbp-40]
    mov r10d,[r12+ST_SB_MI]
    dec r10d
    and ecx,r10d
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

; A3EdgeFilter(rdi=buf uint16, esi=sz, edx=strength) : spec 7.11.2.12.
; buf[i] a ptr+(i+1)*2. sz <= 129 par construction ; garde a 160.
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
    sub rsp,384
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
    mov ax,[rbx+rcx*2]
    mov [rsp+rcx*2],ax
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
    movzx eax,word [rsp+rdx*2]  ; edge[k]
    movzx ecx,byte [r15+r8]     ; noyau[j]
    imul eax,ecx
    add r9d,eax
    inc r8d
    jmp .jloop
.store:
    lea eax,[r9+8]
    shr eax,4                   ; (s+8)>>4
    mov [rbx+r14*2],ax          ; buf[i-1] a ptr+i*2
    inc r14d
    jmp .iloop
.done:
    add rsp,384
    pop r15
    pop r14
    pop r13
    pop rbx
.ret:
    ret

; A3EdgeUpsample(rdi=buf uint16, esi=numPx) : spec 7.11.2.11.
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
    sub rsp,192
    mov rbx,rdi                 ; buf
    mov r13d,esi                ; numPx
    mov ax,[rbx]                ; dup[0] = dup[1] = buf[-1]
    mov [rsp],ax
    mov [rsp+2],ax
    xor ecx,ecx                 ; dup[i+2] = buf[i], i=0..numPx-1
.copy:
    cmp ecx,r13d
    jae .copied
    mov ax,[rbx+rcx*2+2]
    mov [rsp+rcx*2+4],ax
    inc ecx
    jmp .copy
.copied:
    mov eax,r13d
    mov cx,[rbx+rax*2]          ; dup[numPx+2] = buf[numPx-1]
    mov [rsp+rax*2+4],cx
    mov ax,[rsp]
    mov [rbx-2],ax              ; buf[-2] = dup[0]
    xor r14d,r14d               ; i
.iloop:
    cmp r14d,r13d
    jae .done
    movzx eax,word [rsp+r14*2]  ; s = -dup[i] + 9*dup[i+1]
    neg eax                     ;     + 9*dup[i+2] - dup[i+3]
    movzx ecx,word [rsp+r14*2+2]
    lea ecx,[rcx+rcx*8]
    add eax,ecx
    movzx ecx,word [rsp+r14*2+4]
    lea ecx,[rcx+rcx*8]
    add eax,ecx
    movzx ecx,word [rsp+r14*2+6]
    sub eax,ecx
    add eax,8
    sar eax,4                   ; Round2(s,4)
    test eax,eax                ; Clip1 profondeur native (v51)
    jns .clip1
    xor eax,eax
.clip1:
    cmp eax,[r12+ST_CLIPMAX]
    jbe .clip2
    mov eax,[r12+ST_CLIPMAX]
.clip2:
    lea edx,[r14*2]
    mov [rbx+rdx*2],ax          ; buf[2*i-1] a ptr+4*i
    movzx eax,word [rsp+r14*2+4]
    mov [rbx+rdx*2+2],ax        ; buf[2*i] a ptr+(4*i+2)
    inc r14d
    jmp .iloop
.done:
    add rsp,192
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
; des blocs au-dessus / a gauche, ajustements chroma selon
; subsampling_x/subsampling_y (v51).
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
    cmp dword [r12+ST_SUBX],0
    je .above_r
    test dword [r12+ST_MI_COL],1
    jnz .above_r
    inc edx                     ; subsx && !(MiCol&1) : c++
.above_r:
    cmp dword [r12+ST_SUBY],0
    je .above_call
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
    cmp dword [r12+ST_SUBX],0
    je .left_r
    test dword [r12+ST_MI_COL],1
    jz .left_r
    dec edx                     ; subsx && (MiCol&1) : c--
.left_r:
    cmp dword [r12+ST_SUBY],0
    je .left_call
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
; tx_sz dans ST_TB_TXSZ. Bords uint16 ST_EDGEA/ST_EDGEL :
; buf[i] a ptr+(i+1)*2, buf[-1] a ptr, buf[-2] a ptr-2 (v51).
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
    movzx ebx,word [rax+rcx*2-2]
    jmp .above_fill
.above_127:
    mov ebx,[r12+ST_MID]
    dec ebx                     ; (1<<(BitDepth-1))-1, spec 7.11.2.1
.above_fill:
    mov rdi,[r12+ST_EDGEA]
    mov ecx,[rbp-36]
    add ecx,[rbp-40]
    lea rdi,[rdi+2]
    mov eax,ebx
    rep stosw
    jmp .left_edge
.above_real:
    ; limit = min(max_x, x + (har?2w:w) - 1)
    mov eax,[r12+ST_MI_COLS]
    lea eax,[rax*4]
    cmp dword [rbp-4],0
    je .ar1
    mov ecx,[r12+ST_SUBX]
    shr eax,cl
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
    movzx eax,word [rdx+rsi*2]
    mov rdx,[r12+ST_EDGEA]
    mov [rdx+r13*2+2],ax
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
    movzx ebx,word [rax+rcx*2]
    jmp .left_fill
.left_129:
    mov ebx,[r12+ST_MID]
    inc ebx                     ; (1<<(BitDepth-1))+1
.left_fill:
    mov rdi,[r12+ST_EDGEL]
    mov ecx,[rbp-36]
    add ecx,[rbp-40]
    lea rdi,[rdi+2]
    mov eax,ebx
    rep stosw
    jmp .corner
.left_real:
    mov eax,[r12+ST_MI_ROWS]
    lea eax,[rax*4]
    cmp dword [rbp-4],0
    je .lr1
    mov ecx,[r12+ST_SUBY]
    shr eax,cl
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
    movzx eax,word [rdx+rax*2]
    mov rdx,[r12+ST_EDGEL]
    mov [rdx+r13*2+2],ax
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
    movzx eax,word [rax+rcx*2-2]
    jmp .c_store
.c_above:
    mov rax,[rbp-80]
    mov ecx,[rbp-12]
    dec ecx
    imul rcx,[rbp-88]
    add ecx,[rbp-8]
    movzx eax,word [rax+rcx*2]
    jmp .c_store
.c_noabove:
    cmp dword [rbp-20],0
    je .c_128
    mov rax,[rbp-80]
    mov ecx,[rbp-12]
    imul rcx,[rbp-88]
    add ecx,[rbp-8]
    movzx eax,word [rax+rcx*2-2]
    jmp .c_store
.c_128:
    mov eax,[r12+ST_MID]        ; 1<<(BitDepth-1)
.c_store:
    mov [rbp-52],eax
    mov rcx,[r12+ST_EDGEA]
    mov [rcx],ax
    mov rcx,[r12+ST_EDGEL]
    mov [rcx],ax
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
    movzx eax,word [rdx+2]      ; LeftCol[0]*5
    imul eax,5
    mov rdx,[r12+ST_EDGEA]
    movzx ecx,word [rdx]        ; AboveRow[-1]*6
    imul ecx,6
    add eax,ecx
    movzx ecx,word [rdx+2]      ; AboveRow[0]*5
    imul ecx,5
    add eax,ecx
    mov ecx,4
    call A3Round2               ; Round2(s,4)
    mov [rbp-52],eax
    mov rdx,[r12+ST_EDGEA]
    mov [rdx],ax                ; AboveRow[-1]
    mov rdx,[r12+ST_EDGEL]
    mov [rdx],ax                ; LeftCol[-1]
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
    mov ecx,[r12+ST_SUBX]
    shr eax,cl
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
    mov ecx,[r12+ST_SUBY]
    shr eax,cl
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
    movzx ebx,word [rdx+rax*2+2]
    jmp .d_store
.d_eq90:
    mov rdx,[r12+ST_EDGEA]
    mov eax,[rbp-72]
    movzx ebx,word [rdx+rax*2+2]
    jmp .d_store
.d_eq180:
    mov rdx,[r12+ST_EDGEL]
    mov eax,[rbp-68]
    movzx ebx,word [rdx+rax*2+2]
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
    movzx ebx,word [rdx+rax*2+2]
    mov esi,32
    sub esi,ecx
    imul ebx,esi
    movzx esi,word [rdx+rax*2+4]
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
    mov [rax+rcx*2],bx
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
    movzx eax,word [rdx+rax*2+2]
    imul eax,ebx
    mov ecx,256
    sub ecx,ebx
    mov rdx,[r12+ST_EDGEA]
    mov esi,[rbp-36]
    dec esi
    movzx esi,word [rdx+rsi*2+2]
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
    movzx eax,word [rdx+rax*2+2]
    imul eax,ebx
    mov ecx,256
    sub ecx,ebx
    mov rdx,[r12+ST_EDGEL]
    mov esi,[rbp-40]
    dec esi
    movzx esi,word [rdx+rsi*2+2]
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
    movzx eax,word [rdx+rax*2+2]
    imul eax,r13d
    mov ebx,eax
    mov ecx,256
    sub ecx,r13d
    mov rdx,[r12+ST_EDGEL]
    mov esi,[rbp-40]
    dec esi
    movzx esi,word [rdx+rsi*2+2]
    imul esi,ecx
    add ebx,esi
    mov eax,[rbp-68]
    movzx eax,word [rdx+rax*2+2]
    imul eax,r14d
    add ebx,eax
    mov ecx,256
    sub ecx,r14d
    mov rdx,[r12+ST_EDGEA]
    mov esi,[rbp-36]
    dec esi
    movzx esi,word [rdx+rsi*2+2]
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
    mov [rax+rcx*2],bx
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
    movzx eax,word [rdx+r13*2+2]
    add ebx,eax
    inc r13d
    jmp .dcsum_l
.dcsum_a_init:
    xor r13d,r13d
.dcsum_a:
    cmp r13d,[rbp-36]
    jae .dc_avg
    mov rdx,[r12+ST_EDGEA]
    movzx eax,word [rdx+r13*2+2]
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
    movzx eax,word [rdx+r13*2+2]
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
    movzx eax,word [rdx+r13*2+2]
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
    mov ebx,[r12+ST_MID]        ; 1<<(BitDepth-1)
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
    lea rdi,[rax+rcx*2]
    mov ecx,[rbp-36]
    mov eax,ebx
    rep stosw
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
    movzx r13d,word [rdx+rax*2+2] ; top
    mov rdx,[r12+ST_EDGEL]
    mov eax,[rbp-68]
    movzx r14d,word [rdx+rax*2+2] ; left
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
    mov [rax+rcx*2],bx
    inc dword [rbp-72]
    jmp .pj
.pnexti:
    inc dword [rbp-68]
    jmp .pi
    ; ---------- filter-intra recursif 7.11.2.3 (patches 4x2) ----------
    ; AboveRow[i]=EDGEA+(i+1)*2, LeftCol[i]=EDGEL+(i+1)*2, coin a ptr.
    ; r13d=i2, r14d=j4, r15d=out, p[7] uint16 a rbp-112 (v51).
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
    movzx eax,word [rdx+rax*2]
    jmp .fi_p_store
.fi_p_notfirst:
    test r14d,r14d
    jnz .fi_p_top
    test esi,esi
    jnz .fi_p_top
    mov eax,r13d                ; LeftCol[(i2<<1)-1]
    shl eax,1
    mov rdx,[r12+ST_EDGEL]
    movzx eax,word [rdx+rax*2]
    jmp .fi_p_store
.fi_p_top:                      ; pred[(i2<<1)-1][(j4<<2)+k-1]
    mov rax,[rbp-80]
    mov edx,r13d
    shl edx,1
    dec edx
    add edx,[rbp-12]            ; + y du bloc tx
    imul rdx,[rbp-88]
    lea rax,[rax+rdx*2]         ; ligne en octets uint16 (v51)
    mov edx,r14d
    shl edx,2
    add edx,esi
    dec edx
    add edx,[rbp-8]             ; + x du bloc tx
    movsxd rdx,edx
    movzx eax,word [rax+rdx*2]
    jmp .fi_p_store
.fi_p_left:
    test r14d,r14d
    jnz .fi_p_predleft
    mov eax,r13d                ; LeftCol[(i2<<1)+k-5]
    shl eax,1
    add eax,esi
    sub eax,4
    mov rdx,[r12+ST_EDGEL]
    movzx eax,word [rdx+rax*2]
    jmp .fi_p_store
.fi_p_predleft:                 ; pred[(i2<<1)+k-5][(j4<<2)-1]
    mov rax,[rbp-80]
    mov edx,r13d
    shl edx,1
    add edx,esi
    sub edx,5
    add edx,[rbp-12]
    imul rdx,[rbp-88]
    lea rax,[rax+rdx*2]         ; ligne en octets uint16 (v51)
    mov edx,r14d
    shl edx,2
    dec edx
    add edx,[rbp-8]
    movzx eax,word [rax+rdx*2]
.fi_p_store:
    mov [rbp+rsi*2-112],ax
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
    movzx ecx,word [rbp+rsi*2-112]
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
    cmp eax,[r12+ST_CLIPMAX]    ; Clip1 natif (v51)
    jbe .fi_store
    mov eax,[r12+ST_CLIPMAX]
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
    lea rax,[rax+rdx*2]         ; ligne en octets uint16 (v51)
    mov edx,r14d
    shl edx,2
    mov ecx,r15d
    and ecx,3
    add edx,ecx
    add edx,[rbp-8]
    mov [rax+rdx*2],bx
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

; A3PredictCfl(edi=plane, esi=x, edx=y, ecx=tx_sz) spec
; predict_chroma_from_luma, subX/subY generaux (v51 : CfL autorise
; en 420/422/444, CDF selon taille seule) :
; lumaY=Min((y+i)<<subY, MaxLumaH-(1<<subY)), idem X,
; t=somme (subY+1)x(subX+1) echantillons luma natifs,
; v=t<<(3-subX-subY), lumaAvg=Round2(somme v, log2w+log2h),
; sortie Clip1(dc + Round2Signed(alpha*(v-lumaAvg),6)).
; L stocke dans ST_RESID (i32 w*h), alpha selon plan.
; Locaux supplementaires : -36 ly, -40 lx, -44 dy, -48 dx reutilise
; apres (ptr plan a -48 pose plus tard, voir .avg).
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
    ; ly=Min((y+i)<<subY, MaxLumaH-(1<<subY))
    mov eax,[rbp-12]
    add eax,r13d
    mov ecx,[r12+ST_SUBY]
    shl eax,cl
    mov ecx,[r12+ST_SUBY]
    mov edx,1
    shl edx,cl
    mov ecx,[r12+ST_MAXLUMAH]
    sub ecx,edx
    cmp eax,ecx
    jle .ly
    mov eax,ecx
.ly:
    mov [rbp-36],eax            ; ly
    mov eax,[rbp-8]
    add eax,r14d
    mov ecx,[r12+ST_SUBX]
    shl eax,cl
    mov ecx,[r12+ST_SUBX]
    mov edx,1
    shl edx,cl
    mov ecx,[r12+ST_MAXLUMAW]
    sub ecx,edx
    cmp eax,ecx
    jle .lx
    mov eax,ecx
.lx:
    mov [rbp-40],eax            ; lx
    xor ebx,ebx                 ; t
    mov dword [rbp-44],0        ; dy
.cdy:
    mov eax,[rbp-44]
    cmp eax,[r12+ST_SUBY]
    ja .cdydone
    mov dword [rbp-48],0        ; dx (local libre avant .avg)
.cdx:
    mov eax,[rbp-48]
    cmp eax,[r12+ST_SUBX]
    ja .cdxdone
    mov eax,[rbp-36]
    add eax,[rbp-44]
    imul eax,[r12+ST_STRIDE0]
    add eax,[rbp-40]
    add eax,[rbp-48]
    mov rdx,[r12+ST_PLANE0]
    movzx eax,word [rdx+rax*2]
    add ebx,eax
    inc dword [rbp-48]
    jmp .cdx
.cdxdone:
    inc dword [rbp-44]
    jmp .cdy
.cdydone:
    mov eax,ebx
    mov ecx,3
    sub ecx,[r12+ST_SUBX]
    sub ecx,[r12+ST_SUBY]
    shl eax,cl                  ; v = t << (3-subX-subY)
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
    movzx esi,word [rdx+rcx*2]
    add eax,esi
    cmp eax,0
    jge .cliphi
    xor eax,eax
.cliphi:
    cmp eax,[r12+ST_CLIPMAX]    ; Clip1 natif (v51)
    jle .store
    mov eax,[r12+ST_CLIPMAX]
.store:
    mov [rdx+rcx*2],ax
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
    mov edx,[r12+ST_MI_COLS]
    test r13d,r13d
    jz .amax2
    mov ecx,[r12+ST_SUBX]
    shr edx,cl
.amax2:
    mov ecx,edx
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
    mov edx,[r12+ST_MI_ROWS]
    test r13d,r13d
    jz .lmax2
    mov ecx,[r12+ST_SUBY]
    shr edx,cl
.lmax2:
    mov ecx,edx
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
    mov edx,[r12+ST_MI_COLS]
    mov ecx,[r12+ST_SUBX]
    shr edx,cl                  ; maxX4 = MiCols>>subX (v51)
    cmp eax,edx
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
    mov edx,[r12+ST_MI_ROWS]
    mov ecx,[r12+ST_SUBY]
    shr edx,cl                  ; maxY4 = MiRows>>subY (v51)
    cmp eax,edx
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
    lea ecx,[rcx*4]
    mov edx,[r12+ST_SUBX]
    lea edx,[rdx*2]
    add edx,[r12+ST_SUBY]
    add ecx,edx
    movzx ecx,byte [rax+rcx]    ; plane_sz (<=21 si HasChroma valide)
    cmp ecx,21
    ja .corrupt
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
    cmp dword [r12+ST_LOSSLESS],0
    je .nz_lossy
    ; v51 lossless : aucune syntaxe tx-type, WHT 4x4 tous plans
    ; (marqueur interne 16, scan diagonal par defaut, classe 2D)
    mov dword [r12+ST_PLANETX],16
    mov eax,16
    jmp .nz_scan
.nz_lossy:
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
.nz_scan:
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

; A3TxB(edi=a, esi=b, edx=angle, ecx=flip) sur ST_TBUF.
; Arithmetique 64 bits (v51 : T jusqu'a 2^19 en 12 bits, cos jusqu'a
; 4096, difference de produits jusqu'a ~2^32, deborde i32).
; Round2(x,12) = (x+2048)>>12 arithmetique.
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
    movsxd r8,eax               ; cos(angle)
    lea edi,[r15-64]
    call A3Cos128
    movsxd r9,eax               ; cos(angle-64)
    mov rcx,[r12+ST_TBUF]
    movsxd rax,dword [rcx+r13*4]
    imul rax,r8
    movsxd rdx,dword [rcx+r14*4]
    imul rdx,r9
    sub rax,rdx
    add rax,2048
    sar rax,12
    mov r10d,eax                ; nouveau a
    mov rcx,[r12+ST_TBUF]
    movsxd rax,dword [rcx+r13*4]
    imul rax,r9
    movsxd rdx,dword [rcx+r14*4]
    imul rdx,r8
    add rax,rdx
    add rax,2048
    sar rax,12                  ; nouveau b dans eax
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

; A3TxH(edi=a, esi=b, edx=flip) clamp [-(hi+1),hi], hi=ST_TXCLAMP
; pose par A3InvTransform2D : lignes r=BitDepth+8, colonnes
; r=Max(BitDepth+6,16), hi=(1<<(r-1))-1 (spec 7.13.3, v51).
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
    mov r9d,[r12+ST_TXCLAMP]    ; hi
    cmp r8d,r9d
    jle .c1
    mov r8d,r9d
.c1:
    mov r10d,r9d
    neg r10d
    dec r10d                    ; lo = -(hi+1)
    cmp r8d,r10d
    jge .c2
    mov r8d,r10d
.c2:
    cmp eax,r9d
    jle .c3
    mov eax,r9d
.c3:
    cmp eax,r10d
    jge .c4
    mov eax,r10d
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
    ; 64 bits (v51 : t jusqu'a 2^19, sommes multi-termes > i32)
    movsxd rax,r13d
    imul rax,1321
    movsxd rdx,r15d
    imul rdx,3803
    add rax,rdx
    movsxd rdx,ebx
    imul rdx,2482
    add rax,rdx
    push rax                    ; s0
    movsxd rax,r13d
    imul rax,2482
    movsxd rdx,r15d
    imul rdx,1321
    sub rax,rdx
    movsxd rdx,ebx
    imul rdx,3803
    sub rax,rdx
    push rax                    ; s1
    movsxd rax,r14d
    imul rax,3344
    push rax                    ; s3 (=3344 t1)
    mov eax,r13d
    sub eax,r15d
    add eax,ebx                 ; b7
    movsxd rax,eax
    imul rax,3344
    push rax                    ; s2
    ; x0=s0+s3, x1=s1+s3, x2=s2, x3=s0+s1-s3 ; pile: [rsp]=s2,[rsp+8]=s3,[rsp+16]=s1,[rsp+24]=s0
    ; Round2(x,12) = (x+2048)>>12
    mov rax,[rsp+24]
    add rax,[rsp+8]
    add rax,2048
    sar rax,12
    mov rcx,[r12+ST_TBUF]
    mov [rcx],eax
    mov rax,[rsp+16]
    add rax,[rsp+8]
    add rax,2048
    sar rax,12
    mov rcx,[r12+ST_TBUF]
    mov [rcx+4],eax
    mov rax,[rsp]
    add rax,2048
    sar rax,12
    mov rcx,[r12+ST_TBUF]
    mov [rcx+8],eax
    mov rax,[rsp+24]
    add rax,[rsp+16]
    sub rax,[rsp+8]
    add rax,2048
    sar rax,12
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
.n2:                            ; 64 bits (v51, T jusqu'a 2^19)
    movsxd rax,eax
    imul rax,5793
    add rax,2048
    sar rax,12                  ; Round2(x,12)
    jmp .store
.n3:
    lea eax,[rax*2]
    jmp .store
.n4:
    movsxd rax,eax
    imul rax,11586
    add rax,2048
    sar rax,12
    jmp .store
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
    ; clamp lignes : rowClampRange = BitDepth+8 (spec 7.13.3)
    mov ecx,[r12+ST_DEPTH]
    add ecx,7
    mov eax,1
    shl eax,cl
    dec eax
    mov [r12+ST_TXCLAMP],eax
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
    movsxd rax,eax              ; 64 bits (v51)
    imul rax,2896
    add rax,2048
    sar rax,12                  ; Round2(x,12)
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
    ; bornes clip inter-lignes/colonnes (v51) : [rbp-40]=hi,[rbp-44]=lo
    mov r8d,[r12+ST_DEPTH]
    add r8d,6
    cmp r8d,16
    jae .rscb0
    mov r8d,16
.rscb0:
    dec r8d
    mov r9d,1
    mov ecx,r8d
    shl r9d,cl
    dec r9d
    mov [rbp-40],r9d           ; hi = (1<<(r-1))-1
    neg r9d
    dec r9d
    mov [rbp-44],r9d           ; lo = -(hi+1)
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
    ; clip inter-lignes/colonnes (bornes posees en .rowstore, v51)
    cmp eax,[rbp-40]
    jle .rsc1
    mov eax,[rbp-40]
.rsc1:
    cmp eax,[rbp-44]
    jge .rsc2
    mov eax,[rbp-44]
.rsc2:
    mov [rcx+r13*4],eax
    inc r13d
    jmp .rs
.rownext:
    inc dword [rbp-28]
    jmp .row
.cols:
    ; clamp colonnes : colClampRange = Max(BitDepth+6,16)
    mov ecx,[r12+ST_DEPTH]
    add ecx,6
    cmp ecx,16
    jae .colclamp
    mov ecx,16
.colclamp:
    dec ecx
    mov eax,1
    shl eax,cl
    dec eax
    mov [r12+ST_TXCLAMP],eax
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
    mov eax,[r12+ST_CURQ] ; v51 CurrentQIndex
    add eax,[r12+ST_DQ+12]
    call A3Clip255
    mov rcx,[r12+ST_DCQTAB]
    movzx eax,word [rcx+rax*2]
    mov [rbp-40],eax
    mov eax,[r12+ST_CURQ] ; v51 CurrentQIndex
    add eax,[r12+ST_DQ+16]
    call A3Clip255
    mov rcx,[r12+ST_ACQTAB]
    movzx eax,word [rcx+rax*2]
    mov [rbp-44],eax
    jmp .deq
.q0:
    mov eax,[r12+ST_CURQ] ; v51 CurrentQIndex
    add eax,[r12+ST_DQ]
    call A3Clip255
    mov rcx,[r12+ST_DCQTAB]
    movzx eax,word [rcx+rax*2]
    mov [rbp-40],eax
    mov eax,[r12+ST_CURQ] ; v51 CurrentQIndex
    call A3Clip255
    mov rcx,[r12+ST_ACQTAB]
    movzx eax,word [rcx+rax*2]
    mov [rbp-44],eax
    jmp .deq
.q1:
    mov eax,[r12+ST_CURQ] ; v51 CurrentQIndex
    add eax,[r12+ST_DQ+4]
    call A3Clip255
    mov rcx,[r12+ST_DCQTAB]
    movzx eax,word [rcx+rax*2]
    mov [rbp-40],eax
    mov eax,[r12+ST_CURQ] ; v51 CurrentQIndex
    add eax,[r12+ST_DQ+8]
    call A3Clip255
    mov rcx,[r12+ST_ACQTAB]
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
    ; dq = Quant*q en 64 bits (v51 : niveau fuzz x q12 deborde i32),
    ; dq2 = sign*((Abs(dq)&0xFFFFFF)/dqDenom), clip
    ; [-(1<<(7+BitDepth)), (1<<(7+BitDepth))-1] (spec 7.12.3)
    movsxd rax,eax
    movsxd rcx,ecx
    imul rax,rcx
    mov rbx,rax
    test rax,rax
    jns .dqabs
    neg rax
.dqabs:
    and rax,0xFFFFFF
    xor edx,edx
    mov ecx,[rbp-36]
    div rcx
    test rbx,rbx
    jns .dqclip
    neg rax
.dqclip:
    mov edx,[r12+ST_DQCLIPHI]
    cmp eax,edx
    jle .dqc1
    mov eax,edx
.dqc1:
    neg edx
    dec edx                     ; lo = -(hi+1)
    cmp eax,edx
    jge .dqc2
    mov eax,edx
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
    cmp dword [r12+ST_LOSSLESS],0
    je .tx_lossy
    ; v51 lossless : WHT 4x4 (avif2 Av1InvWht4) sur coefficients
    ; dequantises (q=4 a base_q=0), shift total spec, resultat en
    ; RESID stride 64 comme InvTransform2D. Pas de flip (type 16).
    xor r13d,r13d               ; i ligne
.wht_in:
    cmp r13d,4
    jae .wht_go
    xor ebx,ebx                 ; j
.wht_inj:
    cmp ebx,4
    jae .wht_innext
    mov eax,r13d
    lea rax,[rax*8]
    lea rax,[rax*8]
    add eax,ebx
    mov rcx,[r12+ST_DEQUANT]
    mov eax,[rcx+rax*4]
    mov rcx,[r12+ST_TBUF]
    mov edx,r13d
    lea edx,[rdx*4]
    add edx,ebx
    mov [rcx+rdx*4],eax
    inc ebx
    jmp .wht_inj
.wht_innext:
    inc r13d
    jmp .wht_in
.wht_go:
    mov rcx,[r12+ST_TBUF]
    mov edx,2                   ; shift WHT ligne spec 7.13.3 (lossless)
    mov ecx,[r12+ST_DEPTH]      ; clamp hi = (1<<(Max(bd+6,16)-1))-1
    add ecx,6
    cmp ecx,16
    jae .whtclamp
    mov ecx,16
.whtclamp:
    dec ecx
    mov r8d,1
    shl r8d,cl
    dec r8d                     ; 32767 (8/10b) ou 131071 (12b)
    mov rcx,[r12+ST_TBUF]
    call Av1InvWht4
    xor r13d,r13d
.wht_out:
    cmp r13d,4
    jae .tx_done
    xor ebx,ebx
.wht_outj:
    cmp ebx,4
    jae .wht_outnext
    mov edx,r13d
    lea edx,[rdx*4]
    add edx,ebx
    mov rcx,[r12+ST_TBUF]
    mov eax,[rcx+rdx*4]
    mov edx,r13d
    lea rdx,[rdx*8]
    lea rdx,[rdx*8]
    add edx,ebx
    mov rcx,[r12+ST_RESID]
    mov [rcx+rdx*4],eax
    inc ebx
    jmp .wht_outj
.wht_outnext:
    inc r13d
    jmp .wht_out
.tx_lossy:
    mov edi,[rbp-16]
    call A3InvTransform2D
.tx_done:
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
    movzx edx,word [r13+rcx*2]
    add eax,edx
    cmp eax,0
    jge .cliphi
    xor eax,eax
.cliphi:
    cmp eax,[r12+ST_CLIPMAX]    ; Clip1 natif (v51)
    jle .store
    mov eax,[r12+ST_CLIPMAX]
.store:
    mov [r13+rcx*2],ax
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

section .rdata
; Dc_Qlookup/Ac_Qlookup 10 et 12 bits (spec AV1 7.12.2, indices
; 1 et 2 ; 8 bits dans av1_tables.inc). Genere par
; tests/avif/gen_quant_tables.py (transcription spec, 256 valeurs,
; monotonie verifiee ; preuve MAE=0 corpus 10/12 bits qindex varies).
A3_DC_Q10:
    dw 4,9,10,13,15,17,20,22,25,28,31,34,37,40,43,47
    dw 50,53,57,60,64,68,71,75,78,82,86,90,93,97,101,105
    dw 109,113,116,120,124,128,132,136,140,143,147,151,155,159,163,166
    dw 170,174,178,182,185,189,193,197,200,204,208,212,215,219,223,226
    dw 230,233,237,241,244,248,251,255,259,262,266,269,273,276,280,283
    dw 287,290,293,297,300,304,307,310,314,317,321,324,327,331,334,337
    dw 343,350,356,362,369,375,381,387,394,400,406,412,418,424,430,436
    dw 442,448,454,460,466,472,478,484,490,499,507,516,525,533,542,550
    dw 559,567,576,584,592,601,609,617,625,634,644,655,666,676,687,698
    dw 708,718,729,739,749,759,770,782,795,807,819,831,844,856,868,880
    dw 891,906,920,933,947,961,975,988,1001,1015,1030,1045,1061,1076,1090,1105
    dw 1120,1137,1153,1170,1186,1202,1218,1236,1253,1271,1288,1306,1323,1342,1361,1379
    dw 1398,1416,1436,1456,1476,1496,1516,1537,1559,1580,1601,1624,1647,1670,1692,1717
    dw 1741,1766,1791,1817,1844,1871,1900,1929,1958,1990,2021,2054,2088,2123,2159,2197
    dw 2236,2276,2319,2363,2410,2458,2508,2561,2616,2675,2737,2802,2871,2944,3020,3102
    dw 3188,3280,3375,3478,3586,3702,3823,3953,4089,4236,4394,4559,4737,4929,5130,5347
A3_DC_Q12:
    dw 4,12,18,25,33,41,50,60,70,80,91,103,115,127,140,153
    dw 166,180,194,208,222,237,251,266,281,296,312,327,343,358,374,390
    dw 405,421,437,453,469,484,500,516,532,548,564,580,596,611,627,643
    dw 659,674,690,706,721,737,752,768,783,798,814,829,844,859,874,889
    dw 904,919,934,949,964,978,993,1008,1022,1037,1051,1065,1080,1094,1108,1122
    dw 1136,1151,1165,1179,1192,1206,1220,1234,1248,1261,1275,1288,1302,1315,1329,1342
    dw 1368,1393,1419,1444,1469,1494,1519,1544,1569,1594,1618,1643,1668,1692,1717,1741
    dw 1765,1789,1814,1838,1862,1885,1909,1933,1957,1992,2027,2061,2096,2130,2165,2199
    dw 2233,2267,2300,2334,2367,2400,2434,2467,2499,2532,2575,2618,2661,2704,2746,2788
    dw 2830,2872,2913,2954,2995,3036,3076,3127,3177,3226,3275,3324,3373,3421,3469,3517
    dw 3565,3621,3677,3733,3788,3843,3897,3951,4005,4058,4119,4181,4241,4301,4361,4420
    dw 4479,4546,4612,4677,4742,4807,4871,4942,5013,5083,5153,5222,5291,5367,5442,5517
    dw 5591,5665,5745,5825,5905,5984,6063,6149,6234,6319,6404,6495,6587,6678,6769,6867
    dw 6966,7064,7163,7269,7376,7483,7599,7715,7832,7958,8085,8214,8352,8492,8635,8788
    dw 8945,9104,9275,9450,9639,9832,10031,10245,10465,10702,10946,11210,11482,11776,12081,12409
    dw 12750,13118,13501,13913,14343,14807,15290,15812,16356,16943,17575,18237,18949,19718,20521,21387
A3_AC_Q10:
    dw 4,9,11,13,16,18,21,24,27,30,33,37,40,44,48,51
    dw 55,59,63,67,71,75,79,83,88,92,96,100,105,109,114,118
    dw 122,127,131,136,140,145,149,154,158,163,168,172,177,181,186,190
    dw 195,199,204,208,213,217,222,226,231,235,240,244,249,253,258,262
    dw 267,271,275,280,284,289,293,297,302,306,311,315,319,324,328,332
    dw 337,341,345,349,354,358,362,367,371,375,379,384,388,392,396,401
    dw 409,417,425,433,441,449,458,466,474,482,490,498,506,514,523,531
    dw 539,547,555,563,571,579,588,596,604,616,628,640,652,664,676,688
    dw 700,713,725,737,749,761,773,785,797,809,825,841,857,873,889,905
    dw 922,938,954,970,986,1002,1018,1038,1058,1078,1098,1118,1138,1158,1178,1198
    dw 1218,1242,1266,1290,1314,1338,1362,1386,1411,1435,1463,1491,1519,1547,1575,1603
    dw 1631,1663,1695,1727,1759,1791,1823,1859,1895,1931,1967,2003,2039,2079,2119,2159
    dw 2199,2239,2283,2327,2371,2415,2459,2507,2555,2603,2651,2703,2755,2807,2859,2915
    dw 2971,3027,3083,3143,3203,3263,3327,3391,3455,3523,3591,3659,3731,3803,3876,3952
    dw 4028,4104,4184,4264,4348,4432,4516,4604,4692,4784,4876,4972,5068,5168,5268,5372
    dw 5476,5584,5692,5804,5916,6032,6148,6268,6388,6512,6640,6768,6900,7036,7172,7312
A3_AC_Q12:
    dw 4,13,19,27,35,44,54,64,75,87,99,112,126,139,154,168
    dw 183,199,214,230,247,263,280,297,314,331,349,366,384,402,420,438
    dw 456,475,493,511,530,548,567,586,604,623,642,660,679,698,716,735
    dw 753,772,791,809,828,846,865,884,902,920,939,957,976,994,1012,1030
    dw 1049,1067,1085,1103,1121,1139,1157,1175,1193,1211,1229,1246,1264,1282,1299,1317
    dw 1335,1352,1370,1387,1405,1422,1440,1457,1474,1491,1509,1526,1543,1560,1577,1595
    dw 1627,1660,1693,1725,1758,1791,1824,1856,1889,1922,1954,1987,2020,2052,2085,2118
    dw 2150,2183,2216,2248,2281,2313,2346,2378,2411,2459,2508,2556,2605,2653,2701,2750
    dw 2798,2847,2895,2943,2992,3040,3088,3137,3185,3234,3298,3362,3426,3491,3555,3619
    dw 3684,3748,3812,3876,3941,4005,4069,4149,4230,4310,4390,4470,4550,4631,4711,4791
    dw 4871,4967,5064,5160,5256,5352,5448,5544,5641,5737,5849,5961,6073,6185,6297,6410
    dw 6522,6650,6778,6906,7034,7162,7290,7435,7579,7723,7867,8011,8155,8315,8475,8635
    dw 8795,8956,9132,9308,9484,9660,9836,10028,10220,10412,10604,10812,11020,11228,11437,11661
    dw 11885,12109,12333,12573,12813,13053,13309,13565,13821,14093,14365,14637,14925,15213,15502,15806
    dw 16110,16414,16734,17054,17390,17726,18062,18414,18766,19134,19502,19886,20270,20670,21070,21486
    dw 21902,22334,22766,23214,23662,24126,24590,25070,25551,26047,26559,27071,27599,28143,28687,29247
section .text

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

; ============================================================================
; CDEF v50 (copie isolee avif-v50-cdef) : syntaxe tuile + filtre spec 7.15.
; 100% assembleur scalaire, aucune librairie, aucun etat global (tout dans
; l'etat r12 / le workspace). Appele apres le deblocking 7.14
; (ordre spec), restoration refusee en porte.
;
; Syntaxe : read_cdef (spec 5.11.55) appele par A3ModeInfo juste apres
; read_skip, avant y_mode (ordre intra_frame_mode_info 5.11.10 ;
; delta_q/delta_lf absents du sous-ensemble). Si skip, CodedLossless
; (refuse), !enable_cdef ou allow_intrabc (refuse) : rien n'est lu.
; Sinon, une seule fois par cellule 64x64 (premier bloc non-skip de la
; cellule), cdef_idx est lu en L(cdef_bits) : litteral du decodeur
; entropique (read_literal 8.2.5, read_bool equiprobable), PAS un
; symbole CDF dedie (il n'existe pas de CDF CDEF dans la spec).
; cdef_bits=0 => L(0), aucun bit consomme, idx=0. Une cellule dont tous
; les blocs sont skip garde idx=-1 : aucun filtrage (spec 7.15.1).
; Le superbloc etant 64x64 (128 refuse), une cellule = un superbloc et
; aucun bloc ne traverse de frontiere de cellule : la propagation
; spec (boucles i/j par pas de 16 MI) se reduit a la cellule courante.
;
; Filtre : apres decodage complet de la tuile (exit_symbol verifie)
; et apres le deblocking 7.14 (ordre spec deblock -> CDEF),
; avant crop. Les plans paddes sont copies (CurrFrame), le filtre lit
; la copie et ecrit les plans, par bloc 8x8 luma (4x4 chroma 4:2:0),
; donc les voisins sont toujours les echantillons reconstruits
; pre-CDEF, y compris dans le padding MI au-dela de w/h (disponibilite
; is_inside_filter_region : candidat MI dans [0,MiCols)x[0,MiRows),
; tuile unique donc region = frame entiere). Direction/variance
; 7.15.2, ajustement pri par var, damping luma CdefDamping et chroma
; CdefDamping-1, taps pri/sec selon parite du priStr transmis au
; filtre (pri ajuste en luma, pri brut en chroma), constrain 7.15.3,
; clip [min,max] des voisins disponibles. v51 : bloc chroma
; (8>>subX)x(8>>subY) (4x4 420, 4x8 422, 8x8 444), direction
; Cdef_Uv_Dir[subX][subY][yDir] table complete, coeffShift=
; BitDepth-8 : pri/sec <<coeffShift, damping luma +coeffShift,
; chroma +coeffShift-1, direction x=(sample>>coeffShift)-128,
; taps selon (priStr>>coeffShift)&1 (spec 7.15).
; ============================================================================

%define ST_CDEF_FX0  532        ; x0 plan courant (A3CdefGetAt)
%define ST_CDEF_FY0  536
%define ST_CDEF_FI   540
%define ST_CDEF_FJ   544
%define ST_CDEF_FSUB 548        ; subsampling_x du plan courant (v51)

section .text

; A3ReadCdef : read_cdef() spec 5.11.55. Preserve rbx/rbp/r12-r15.
A3ReadCdef:
    cmp dword [r12+ST_CDEF_EN],0
    je .done
    cmp dword [r12+ST_LOSSLESS],0
    jne .done                   ; v51 : read_cdef absent en lossless
    cmp dword [r12+ST_SKIP],0
    jne .done                   ; skip : rien lu, idx reste -1 si 1er bloc
    push rbx
    push r13
    push r14
    push r15
    sub rsp,16                  ; [rsp]=cellules y, +4 x, +8 i, +12 j
    mov r13d,[r12+ST_MI_ROW]
    shr r13d,4                  ; cellule 64x64 en MI (16 MI = 64 px)
    mov r14d,[r12+ST_MI_COL]
    shr r14d,4
    mov eax,r13d
    imul eax,[r12+ST_CDEF_NCOL]
    add eax,r14d
    mov rcx,[r12+ST_CDEF_IDX]
    cmp byte [rcx+rax],-1
    jne .out                    ; deja lu pour cette cellule
    mov ecx,[r12+ST_CDEF_BITS]
    call A3Lit                  ; L(cdef_bits), 0 si cdef_bits=0
    mov ebx,eax                 ; idx 0..(1<<cdef_bits)-1, <= 7
    mov eax,r13d
    imul eax,[r12+ST_CDEF_NCOL]
    add eax,r14d
    mov rcx,[r12+ST_CDEF_IDX]
    mov [rcx+rax],bl
    ; v51 SB128 : propagation spec aux cellules 64x64 couvertes par
    ; le bloc (128x128 -> 2x2, 128x64 -> 1x2, etc.), bornees grille.
    lea rax,[A3_NUM4_H]
    mov ecx,[r12+ST_MI_SIZE]
    movzx eax,byte [rax+rcx]
    shr eax,4
    test eax,eax
    jnz .prows
    mov eax,1
.prows:
    mov [rsp],eax
    lea rax,[A3_NUM4_W]
    mov ecx,[r12+ST_MI_SIZE]
    movzx eax,byte [rax+rcx]
    shr eax,4
    test eax,eax
    jnz .pcols
    mov eax,1
.pcols:
    mov [rsp+4],eax
    mov dword [rsp+8],0
.prop_i:
    mov eax,[rsp+8]
    cmp eax,[rsp]
    jae .prop_done
    mov dword [rsp+12],0
.prop_j:
    mov eax,[rsp+12]
    cmp eax,[rsp+4]
    jae .prop_nexti
    mov eax,r13d
    add eax,[rsp+8]
    cmp eax,[r12+ST_CDEF_NROW]
    jae .prop_nextj
    imul eax,[r12+ST_CDEF_NCOL]
    mov ecx,r14d
    add ecx,[rsp+12]
    cmp ecx,[r12+ST_CDEF_NCOL]
    jae .prop_nextj
    add eax,ecx
    mov rcx,[r12+ST_CDEF_IDX]
    mov [rcx+rax],bl
.prop_nextj:
    inc dword [rsp+12]
    jmp .prop_j
.prop_nexti:
    inc dword [rsp+8]
    jmp .prop_i
.prop_done:
    ; trace type10 : forces packees y_pri|y_sec<<8|uv_pri<<16|uv_sec<<24
    mov rax,[r12+ST_INFO]
    lea rax,[rax+AV_CDEF_STRENGTHS]
    mov ecx,ebx
    shl ecx,4                   ; idx * 16 octets (4 dwords)
    add rax,rcx
    mov r10d,[rax]
    mov ecx,[rax+4]
    shl ecx,8
    or r10d,ecx
    mov ecx,[rax+8]
    shl ecx,16
    or r10d,ecx
    mov ecx,[rax+12]
    shl ecx,24
    or r10d,ecx
    mov edi,10
    mov esi,r13d
    shl esi,4                   ; sb_r en MI
    mov edx,r14d
    shl edx,4                   ; sb_c en MI
    mov ecx,ebx
    mov r8d,[r12+ST_CDEF_BITS]
    mov r9d,[r12+ST_CDEF_DAMP]
    xor r11d,r11d
    call A3Trace8
.out:
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop rbx
.done:
    ret

; A3Constrain(eax=diff, ecx=threshold, edx=damping) -> eax (spec 7.15.3).
; Preserve rbx/rbp/rsi/rdi/r12-r15.
A3Constrain:
    test ecx,ecx
    jz .zero
    mov r8d,eax                 ; diff
    mov r10d,ecx                ; threshold
    bsr eax,ecx                 ; FloorLog2(threshold), threshold >= 1
    mov r9d,edx
    sub r9d,eax                 ; dampingAdj = damping - FloorLog2(thr)
    jns .adjok
    xor r9d,r9d                 ; Max(0, ...)
.adjok:
    mov eax,r8d
    test eax,eax
    jns .absok
    neg eax
.absok:                         ; eax = Abs(diff)
    mov edx,eax
    mov ecx,r9d
    shr edx,cl                  ; Abs(diff) >> dampingAdj
    mov ecx,r10d
    sub ecx,edx                 ; threshold - (Abs(diff) >> dampingAdj)
    cmp ecx,0
    jle .zero                   ; Clip3(0, Abs, v) = 0 si v <= 0
    cmp ecx,eax
    jle .magok
    mov ecx,eax                 ; Clip3(0, Abs, v) = Abs si v > Abs
.magok:
    mov eax,ecx
    test r8d,r8d
    jns .done
    neg eax
.done:
    ret
.zero:
    xor eax,eax
    ret

; A3CdefDirection(edi=r_mi, esi=c_mi) -> eax=yDir 0..7, edx=var (spec
; 7.15.2, sur la copie CurrFrame luma). Preserve rbx/rbp/r12-r15.
; Pile : partial[8][15] dwords a rbp-480, cost[8] qwords a rbp-544.
A3CdefDirection:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,576
    mov [rbp-548],edi           ; r
    mov [rbp-552],esi           ; c
    lea rdi,[rbp-544]
    mov ecx,544
    call A3Zero                 ; partial + cost = 0
    xor r13d,r13d               ; i
.iloop:
    cmp r13d,8
    jae .costs
    xor r14d,r14d               ; j
.jloop:
    cmp r14d,8
    jae .inext
    mov eax,[rbp-548]
    lea eax,[rax*4]             ; y0 = r*4
    add eax,r13d
    imul eax,[r12+ST_STRIDE0]
    mov ecx,[rbp-552]
    lea ecx,[rcx*4]             ; x0 = c*4
    add eax,ecx
    add eax,r14d
    mov rcx,[r12+ST_CDEF_SRC0]
    movzx r15d,word [rcx+rax*2]
    mov ecx,[r12+ST_COEFFSHIFT]
    shr r15d,cl
    sub r15d,128                ; x = (sample>>coeffShift) - 128
    lea rax,[rbp-480]           ; base partial
    ; partial[0][i+j]
    lea ecx,[r13+r14]
    add [rax+rcx*4],r15d
    ; partial[1][15 + i + j/2]
    mov ecx,r14d
    shr ecx,1
    add ecx,r13d
    add ecx,15
    add [rax+rcx*4],r15d
    ; partial[2][30 + i]
    lea ecx,[r13+30]
    add [rax+rcx*4],r15d
    ; partial[3][45 + 3 + i - j/2]
    mov ecx,r14d
    shr ecx,1
    neg ecx
    add ecx,r13d
    add ecx,48
    add [rax+rcx*4],r15d
    ; partial[4][60 + 7 + i - j]
    mov ecx,r13d
    sub ecx,r14d
    add ecx,67
    add [rax+rcx*4],r15d
    ; partial[5][75 + 3 - i/2 + j]
    mov ecx,r13d
    shr ecx,1
    neg ecx
    add ecx,r14d
    add ecx,78
    add [rax+rcx*4],r15d
    ; partial[6][90 + j]
    lea ecx,[r14+90]
    add [rax+rcx*4],r15d
    ; partial[7][105 + i/2 + j]
    mov ecx,r13d
    shr ecx,1
    add ecx,r14d
    add ecx,105
    add [rax+rcx*4],r15d
    inc r14d
    jmp .jloop
.inext:
    inc r13d
    jmp .iloop
.costs:
    ; cost[2] et cost[6] : somme des carres * Div_Table[8]=105
    mov ebx,30*4                ; dir 2 puis 6 (ebx = offset partial)
    mov r13d,2
.c26:
    xor r14,r14                 ; somme 64 bits
    xor ecx,ecx                 ; i
.c26loop:
    cmp ecx,8
    jae .c26done
    lea rax,[rbp-480]
    add rax,rbx
    movsxd rax,dword [rax+rcx*4]
    imul rax,rax
    add r14,rax
    inc ecx
    jmp .c26loop
.c26done:
    imul r14,105
    lea rax,[rbp-544]
    mov [rax+r13*8],r14
    cmp r13d,6
    je .c04init
    mov ebx,90*4                ; partial[6] (90*4)
    mov r13d,6
    jmp .c26
.c04init:
    ; cost[0] et cost[4]
    xor ebx,ebx                 ; offset partial[0]
    mov r13d,0
.c04:
    xor r14,r14
    xor ecx,ecx                 ; i 0..6
.c04loop:
    cmp ecx,7
    jae .c04mid
    lea rax,[rbp-480]
    add rax,rbx
    movsxd rdx,dword [rax+rcx*4]
    imul rdx,rdx
    mov eax,14
    sub eax,ecx
    lea rsi,[rbp-480]
    add rsi,rbx
    movsxd rax,dword [rsi+rax*4]
    imul rax,rax
    add rax,rdx
    lea rdx,[A3_CDEF_DIV]
    movzx edx,word [rdx+rcx*2+2] ; Div_Table[i+1]
    imul rax,rdx
    add r14,rax
    inc ecx
    jmp .c04loop
.c04mid:
    lea rax,[rbp-480]
    add rax,rbx
    movsxd rax,dword [rax+7*4]
    imul rax,rax
    imul rax,105                ; Div_Table[8]
    add r14,rax
    lea rax,[rbp-544]
    mov [rax+r13*8],r14
    cmp r13d,4
    je .coddinit
    mov ebx,60*4                ; partial[4]
    mov r13d,4
    jmp .c04
.coddinit:
    ; cost[1,3,5,7]
    mov r13d,1
.codd:
    cmp r13d,8
    jae .best
    mov ebx,r13d
    imul ebx,15*4               ; offset partial[dir]
    xor r14,r14
    xor ecx,ecx                 ; j 0..4 : partial[3+j]^2
.coddloop1:
    cmp ecx,5
    jae .codd2
    lea rax,[rbp-480]
    add rax,rbx
    lea edx,[rcx+3]
    movsxd rax,dword [rax+rdx*4]
    imul rax,rax
    add r14,rax
    inc ecx
    jmp .coddloop1
.codd2:
    imul r14,105
    xor ecx,ecx                 ; j 0..2
.coddloop2:
    cmp ecx,3
    jae .codddone
    lea rax,[rbp-480]
    add rax,rbx
    movsxd rdx,dword [rax+rcx*4]
    imul rdx,rdx
    mov eax,10
    sub eax,ecx
    lea rsi,[rbp-480]
    add rsi,rbx
    movsxd rax,dword [rsi+rax*4]
    imul rax,rax
    add rax,rdx
    lea edx,[rcx*2+2]
    lea rsi,[A3_CDEF_DIV]
    movzx edx,word [rsi+rdx*2]  ; Div_Table[2j+2]
    imul rax,rdx
    add r14,rax
    inc ecx
    jmp .coddloop2
.codddone:
    lea rax,[rbp-544]
    mov [rax+r13*8],r14
    add r13d,2
    jmp .codd
.best:
    xor r14,r14                 ; bestCost = 0
    xor r13d,r13d               ; yDir = 0
    xor ecx,ecx                 ; i
.bestloop:
    cmp ecx,8
    jae .var
    lea rax,[rbp-544]
    mov rax,[rax+rcx*8]
    cmp rax,r14
    jle .bestnext               ; strictement superieur seulement
    mov r14,rax
    mov r13d,ecx
.bestnext:
    inc ecx
    jmp .bestloop
.var:
    lea eax,[r13+4]
    and eax,7
    lea rcx,[rbp-544]
    mov rax,[rcx+rax*8]
    sub r14,rax                 ; bestCost - cost[(yDir+4)&7] >= 0
    shr r14,10                  ; var
    mov eax,r13d
    mov edx,r14d
    add rsp,576
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

; A3CdefGetAt(edi=dir, esi=k, edx=sign) -> eax=echantillon CurrFrame,
; edx=1 si disponible (is_inside_filter_region), sinon eax=0 edx=0.
; Contexte plan/pixel dans l'etat ST_CDEF_F*. Preserve rbx/rbp/r12-r15.
A3CdefGetAt:
    lea rax,[A3_CDEF_DIRS]
    mov ecx,edi
    shl ecx,2                   ; dir*4 octets (2 k * dy,dx)
    lea ecx,[rcx+rsi*2]
    movsx r8d,byte [rax+rcx]    ; dy
    movsx r9d,byte [rax+rcx+1]  ; dx
    imul r8d,edx                ; sign*dy
    imul r9d,edx                ; sign*dx
    mov eax,[r12+ST_CDEF_FY0]
    add eax,[r12+ST_CDEF_FI]
    add eax,r8d                 ; y
    mov r10d,eax
    mov eax,[r12+ST_CDEF_FX0]
    add eax,[r12+ST_CDEF_FJ]
    add eax,r9d                 ; x
    mov r11d,eax
    mov ecx,[r12+ST_CDEF_FSUBY]
    mov eax,r10d
    shl eax,cl
    sar eax,2                   ; candidateR = (y<<subY)>>2
    cmp eax,0
    jl .unavail
    cmp eax,[r12+ST_MI_ROWS]
    jae .unavail
    mov ecx,[r12+ST_CDEF_FSUB]
    mov eax,r11d
    shl eax,cl
    sar eax,2                   ; candidateC = (x<<subX)>>2
    cmp eax,0
    jl .unavail
    cmp eax,[r12+ST_MI_COLS]
    jae .unavail
    ; disponible : 0<=y<mi_rows*4>>sub, 0<=x<mi_cols*4>>sub, dans le padde
    cmp dword [r12+ST_CDEF_FPLANE],0
    jne .chroma
    mov rax,[r12+ST_CDEF_SRC0]
    mov ecx,[r12+ST_STRIDE0]
    jmp .fetch
.chroma:
    mov rax,[r12+ST_CDEF_SRC1]
    cmp dword [r12+ST_CDEF_FPLANE],1
    je .cstride
    mov rax,[r12+ST_CDEF_SRC2]
.cstride:
    mov ecx,[r12+ST_STRIDE1]
.fetch:
    imul ecx,r10d
    add ecx,r11d
    movzx eax,word [rax+rcx*2]
    mov edx,1
    ret
.unavail:
    xor eax,eax
    xor edx,edx
    ret

; Un tap du filtre : edi=dir pose par l'appelant, %1 offset force dans
; l'etat, %2 table de taps. Locaux A3CdefFilterPlane : [rbp-12]=k,
; [rbp-16]=sign, [rbp-20]=sum, [rbp-24]=min, [rbp-28]=max, [rbp-32]=x.
%macro A3CDEF_TAP 2
    mov esi,[rbp-12]
    mov edx,[rbp-16]
    call A3CdefGetAt
    test edx,edx
    jz %%skip
    cmp eax,[rbp-28]
    jle %%nmax
    mov [rbp-28],eax
%%nmax:
    cmp eax,[rbp-24]
    jge %%nmin
    mov [rbp-24],eax
%%nmin:
    sub eax,[rbp-32]            ; diff = p - x
    mov ecx,[r12+%1]
    mov edx,[r12+ST_CDEF_FDAMP]
    call A3Constrain
    mov r8d,[r12+ST_CDEF_FPRI]
    mov ecx,[r12+ST_COEFFSHIFT]
    shr r8d,cl
    and r8d,1                   ; (priStr>>coeffShift)&1 (v51)
    lea ecx,[r8*2]
    add ecx,[rbp-12]            ; [parite][k]
    lea rdx,[%2]
    movzx ecx,byte [rdx+rcx]
    imul eax,ecx
    add [rbp-20],eax
%%skip:
%endmacro

; A3CdefFilterPlane : filtre spec 7.15.3, parametres ST_CDEF_F*.
; Lit la copie CurrFrame, ecrit le plan. Preserve rbx/rbp/r12-r15.
; Locaux : -4 i, -8 j, -12 k, -16 sign, -20 sum, -24 min, -28 max,
; -32 x, -36 w, -40 h, -56 stride, -64 src q, -72 dst q.
A3CdefFilterPlane:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,80
    ; subX/subY/x0/y0/w/h selon plan (v51 : 420 4x4, 422 4x8, 444 8x8)
    xor eax,eax
    xor edx,edx
    cmp dword [r12+ST_CDEF_FPLANE],0
    je .subok
    mov eax,[r12+ST_SUBX]
    mov edx,[r12+ST_SUBY]
.subok:
    mov [r12+ST_CDEF_FSUB],eax
    mov [r12+ST_CDEF_FSUBY],edx
    mov ecx,eax
    mov eax,[r12+ST_CDEF_FC]
    shl eax,2
    shr eax,cl
    mov [r12+ST_CDEF_FX0],eax   ; x0 = (c*MI_SIZE)>>subX
    mov ecx,[r12+ST_CDEF_FSUBY]
    mov eax,[r12+ST_CDEF_FR]
    shl eax,2
    shr eax,cl
    mov [r12+ST_CDEF_FY0],eax   ; y0 = (r*MI_SIZE)>>subY
    mov ecx,[r12+ST_CDEF_FSUB]
    mov eax,8
    shr eax,cl
    mov [rbp-36],eax            ; w = 8>>subX
    mov ecx,[r12+ST_CDEF_FSUBY]
    mov eax,8
    shr eax,cl
    mov [rbp-40],eax            ; h = 8>>subY
    cmp dword [r12+ST_CDEF_FPLANE],0
    jne .chroma
    mov rax,[r12+ST_CDEF_SRC0]
    mov [rbp-64],rax
    mov rax,[r12+ST_PLANE0]
    mov [rbp-72],rax
    mov eax,[r12+ST_STRIDE0]
    mov [rbp-56],eax
    jmp .iloop_init
.chroma:
    mov rax,[r12+ST_CDEF_SRC1]
    mov rcx,[r12+ST_PLANE1]
    cmp dword [r12+ST_CDEF_FPLANE],1
    je .cset
    mov rax,[r12+ST_CDEF_SRC2]
    mov rcx,[r12+ST_PLANE2]
.cset:
    mov [rbp-64],rax
    mov [rbp-72],rcx
    mov eax,[r12+ST_STRIDE1]
    mov [rbp-56],eax
.iloop_init:
    mov dword [rbp-4],0         ; i
.iloop:
    mov eax,[rbp-4]
    cmp eax,[rbp-40]
    jae .done
    mov [r12+ST_CDEF_FI],eax
    mov dword [rbp-8],0         ; j
.jloop:
    mov eax,[rbp-8]
    cmp eax,[rbp-36]
    jae .inext
    mov [r12+ST_CDEF_FJ],eax
    mov eax,[r12+ST_CDEF_FY0]
    add eax,[rbp-4]
    imul eax,[rbp-56]
    add eax,[r12+ST_CDEF_FX0]
    add eax,[rbp-8]
    mov rcx,[rbp-64]
    movzx eax,word [rcx+rax*2]  ; x = CurrFrame[y0+i][x0+j]
    mov [rbp-32],eax
    mov [rbp-24],eax            ; min = x
    mov [rbp-28],eax            ; max = x
    mov dword [rbp-20],0        ; sum = 0
    mov dword [rbp-12],0        ; k
.kloop:
    cmp dword [rbp-12],2
    jae .pixel
    mov dword [rbp-16],-1       ; sign
.signloop:
    cmp dword [rbp-16],1
    jg .knext
    mov edi,[r12+ST_CDEF_FDIR]  ; tap primaire, direction dir
    A3CDEF_TAP ST_CDEF_FPRI, A3_CDEF_PRI_TAPS
    mov edi,[r12+ST_CDEF_FDIR]  ; tap secondaire dir-2
    sub edi,2
    and edi,7
    A3CDEF_TAP ST_CDEF_FSEC, A3_CDEF_SEC_TAPS
    mov edi,[r12+ST_CDEF_FDIR]  ; tap secondaire dir+2
    add edi,2
    and edi,7
    A3CDEF_TAP ST_CDEF_FSEC, A3_CDEF_SEC_TAPS
    add dword [rbp-16],2
    jmp .signloop
.knext:
    inc dword [rbp-12]
    jmp .kloop
.pixel:
    mov eax,[rbp-20]            ; sum
    mov ecx,eax
    sar ecx,31                  ; -1 si sum<0, sinon 0 : -(sum<0)
    lea eax,[rax+8]
    add eax,ecx                 ; 8 + sum - (sum<0)
    sar eax,4
    add eax,[rbp-32]            ; x + ((8+sum-(sum<0))>>4)
    cmp eax,[rbp-24]
    jge .cliphi
    mov eax,[rbp-24]            ; Clip3(min,max,...)
.cliphi:
    cmp eax,[rbp-28]
    jle .store
    mov eax,[rbp-28]
.store:
    mov ecx,[r12+ST_CDEF_FY0]
    add ecx,[rbp-4]
    imul ecx,[rbp-56]
    add ecx,[r12+ST_CDEF_FX0]
    add ecx,[rbp-8]
    mov rdx,[rbp-72]
    mov [rdx+rcx*2],ax
    inc dword [rbp-8]
    jmp .jloop
.inext:
    inc dword [rbp-4]
    jmp .iloop
.done:
    add rsp,80
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

; A3CdefProcess : processus CDEF spec 7.15 complet, no-op si
; enable_cdef=0. Preserve rbx/rbp/r12-r15.
; Locaux : -4 idx, -8 y_pri, -12 y_sec, -16 uv_pri, -20 uv_sec,
; -24 yDir, -28 var, -32 pri_y_ajuste.
A3CdefProcess:
    cmp dword [r12+ST_CDEF_EN],0
    je .done0
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,64
    cld
    ; copie CurrFrame : plans paddes entiers (padding MI inclus)
    mov rsi,[r12+ST_PLANE0]
    mov rdi,[r12+ST_CDEF_SRC0]
    mov eax,[r12+ST_STRIDE0]
    mov ecx,[r12+ST_MI_ROWS]
    lea ecx,[rcx*4+64]
    imul rax,rcx
    lea rcx,[rax*2]             ; uint16 (v51)
    rep movsb
    mov rsi,[r12+ST_PLANE1]
    mov rdi,[r12+ST_CDEF_SRC1]
    mov eax,[r12+ST_STRIDE1]
    mov ecx,[r12+ST_PHEIGHT1]
    imul rax,rcx
    lea rcx,[rax*2]
    rep movsb
    mov rsi,[r12+ST_PLANE2]
    mov rdi,[r12+ST_CDEF_SRC2]
    mov eax,[r12+ST_STRIDE1]
    mov ecx,[r12+ST_PHEIGHT1]
    imul rax,rcx
    lea rcx,[rax*2]
    rep movsb
    xor r13d,r13d               ; r (MI, pas 2 = bloc 8x8)
.rloop:
    cmp r13d,[r12+ST_MI_ROWS]
    jae .done
    xor r14d,r14d               ; c
.cloop:
    cmp r14d,[r12+ST_MI_COLS]
    jae .rnext
    mov eax,r13d
    shr eax,4
    imul eax,[r12+ST_CDEF_NCOL]
    mov ecx,r14d
    shr ecx,4
    add eax,ecx
    mov rcx,[r12+ST_CDEF_IDX]
    movsx eax,byte [rcx+rax]
    mov [rbp-4],eax             ; idx
    cmp eax,-1
    je .cnext                   ; copie deja en place, aucun filtrage
    mov rax,[r12+ST_INFO]
    lea rax,[rax+AV_CDEF_STRENGTHS]
    mov ecx,[rbp-4]
    shl ecx,4
    add rax,rcx
    mov ecx,[rax]
    mov [rbp-8],ecx             ; cdef_y_pri_strength[idx]
    mov ecx,[rax+4]
    mov [rbp-12],ecx            ; cdef_y_sec_strength[idx]
    mov ecx,[rax+8]
    mov [rbp-16],ecx            ; cdef_uv_pri_strength[idx]
    mov ecx,[rax+12]
    mov [rbp-20],ecx            ; cdef_uv_sec_strength[idx]
    ; skip = Skips[r][c] && Skips[r+1][c] && Skips[r][c+1] && Skips[r+1][c+1]
    ; (r+1 < MiRows et c+1 < MiCols car MiRows/MiCols pairs, pas 2)
    mov ecx,3
    mov edx,r13d
    mov r8d,r14d
    call A3MiPtr
    cmp byte [rax],0
    je .notskip
    mov ecx,3
    lea edx,[r13+1]
    mov r8d,r14d
    call A3MiPtr
    cmp byte [rax],0
    je .notskip
    mov ecx,3
    mov edx,r13d
    lea r8d,[r14+1]
    call A3MiPtr
    cmp byte [rax],0
    je .notskip
    mov ecx,3
    lea edx,[r13+1]
    lea r8d,[r14+1]
    call A3MiPtr
    cmp byte [rax],0
    jne .skipblock
.notskip:
    ; forces toutes nulles : pri_ajuste=0 et constrain(.,0,.)=0, donc
    ; sum=0 et Clip3(min,max,x)=x, pixels inchanges (raccourci exact).
    mov eax,[rbp-8]
    or eax,[rbp-12]
    or eax,[rbp-16]
    or eax,[rbp-20]
    jnz .filter
    mov dword [rbp-24],-2       ; trace : direction non calculee
    mov dword [rbp-28],0
    mov dword [rbp-32],0
    call .trace11
    jmp .cnext
.skipblock:
    mov dword [rbp-24],-1       ; trace : 4 MI skip
    mov dword [rbp-28],0
    mov dword [rbp-32],0
    call .trace11
    jmp .cnext
.filter:
    mov edi,r13d
    mov esi,r14d
    call A3CdefDirection
    mov [rbp-24],eax            ; yDir
    mov [rbp-28],edx            ; var
    ; pri_y ajuste par var (spec 7.15.1 : priStr=cdef_y_pri<<coeffShift
    ; puis (priStr*(4+varStr)+8)>>4 ; local -32 = valeur transmise)
    cmp dword [rbp-28],0
    je .prizero
    mov eax,[rbp-28]
    shr eax,6                   ; var>>6
    jz .varstr0
    bsr eax,eax                 ; FloorLog2(var>>6)
    cmp eax,12
    jbe .varstr
    mov eax,12                  ; Min(...,12)
    jmp .varstr
.varstr0:
    xor eax,eax
.varstr:                        ; eax = varStr
    add eax,4
    mov ecx,[rbp-8]
    push rax
    mov eax,ecx
    mov ecx,[r12+ST_COEFFSHIFT]
    shl eax,cl                  ; pri << coeffShift
    mov ecx,eax
    pop rax
    imul eax,ecx
    add eax,8
    shr eax,4                   ; ((pri<<shift)*(4+varStr)+8)>>4
    mov [rbp-32],eax
    jmp .tracego
.prizero:
    mov dword [rbp-32],0        ; var=0 => priStr = 0
.tracego:
    call .trace11
    ; plan Y : damping = CdefDamping, dir = pri_brut==0 ? 0 : yDir
    mov dword [r12+ST_CDEF_FPLANE],0
    mov [r12+ST_CDEF_FR],r13d
    mov [r12+ST_CDEF_FC],r14d
    mov eax,[rbp-32]
    mov [r12+ST_CDEF_FPRI],eax
    mov eax,[rbp-12]
    mov ecx,[r12+ST_COEFFSHIFT]
    shl eax,cl                  ; sec_y << coeffShift
    mov [r12+ST_CDEF_FSEC],eax
    mov eax,[r12+ST_CDEF_DAMP]
    add eax,[r12+ST_COEFFSHIFT] ; damping luma + coeffShift
    mov [r12+ST_CDEF_FDAMP],eax
    xor eax,eax
    cmp dword [rbp-8],0
    je .ydirset
    mov eax,[rbp-24]
.ydirset:
    mov [r12+ST_CDEF_FDIR],eax
    call A3CdefFilterPlane
    cmp dword [r12+ST_MONO],0
    jne .cnext
    ; plans U/V : damping = CdefDamping+coeffShift-1, pri/sec uv
    ; <<coeffShift, dir = uv_pri==0 ? 0 :
    ; Cdef_Uv_Dir[subX][subY][yDir] (v51, table complete)
    mov [r12+ST_CDEF_FR],r13d
    mov [r12+ST_CDEF_FC],r14d
    mov eax,[rbp-16]
    mov ecx,[r12+ST_COEFFSHIFT]
    shl eax,cl
    mov [r12+ST_CDEF_FPRI],eax
    mov eax,[rbp-20]
    mov ecx,[r12+ST_COEFFSHIFT]
    shl eax,cl
    mov [r12+ST_CDEF_FSEC],eax
    mov eax,[r12+ST_CDEF_DAMP]
    add eax,[r12+ST_COEFFSHIFT]
    dec eax
    mov [r12+ST_CDEF_FDAMP],eax
    xor eax,eax
    cmp dword [rbp-16],0
    je .uvdirset
    mov eax,[r12+ST_SUBX]
    lea eax,[rax*2]
    add eax,[r12+ST_SUBY]
    lea eax,[rax*8]
    add eax,[rbp-24]            ; ((subX*2+subY)*8)+yDir
    lea rcx,[A3_CDEF_UV_DIR]
    movzx eax,byte [rcx+rax]
.uvdirset:
    mov [r12+ST_CDEF_FDIR],eax
    mov dword [r12+ST_CDEF_FPLANE],1
    call A3CdefFilterPlane
    mov dword [r12+ST_CDEF_FPLANE],2
    call A3CdefFilterPlane
.cnext:
    add r14d,2
    jmp .cloop
.rnext:
    add r13d,2
    jmp .rloop
.done:
    add rsp,64
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
.done0:
    ret
; trace type11 du bloc courant (r13/r14, locaux -4/-12/-16/-20/-24/-28/-32)
.trace11:
    mov edi,11
    mov esi,r13d
    mov edx,r14d
    mov ecx,[rbp-4]
    mov r8d,[rbp-24]
    mov r9d,[rbp-28]
    mov r10d,[rbp-32]
    mov eax,[rbp-12]
    mov ecx,[r12+ST_COEFFSHIFT]
    shl eax,cl
    shl eax,16
    or r10d,eax                 ; pri_y_ajuste | (sec_y<<shift)<<16
    mov eax,[rbp-16]
    mov ecx,[r12+ST_COEFFSHIFT]
    shl eax,cl
    mov r11d,eax
    mov eax,[rbp-20]
    mov ecx,[r12+ST_COEFFSHIFT]
    shl eax,cl
    shl eax,16
    or r11d,eax                 ; (pri_uv<<shift) | (sec_uv<<shift)<<16
    jmp A3Trace8

section .rdata
; Cdef_Directions[8][2][2] (dy,dx), spec 7.15.3
A3_CDEF_DIRS: db -1,1, -2,2,  0,1, -1,2,  0,1, 0,2,  0,1, 1,2
              db  1,1,  2,2,  1,0,  2,1,  1,0, 2,0,  1,0, 2,-1
; Cdef_Pri_Taps[2][2] / Cdef_Sec_Taps[2][2], spec 7.15.3
A3_CDEF_PRI_TAPS: db 4,2, 3,3
A3_CDEF_SEC_TAPS: db 2,1, 2,1
; Div_Table[9], spec 7.15.2
A3_CDEF_DIV: dw 0, 840, 420, 280, 210, 168, 140, 120, 105
; Cdef_Uv_Dir[2][2][8] indexe [subX][subY][yDir], spec 7.15.1 (v51)
A3_CDEF_UV_DIR: db 0,1,2,3,4,5,6,7, 1,2,2,2,3,4,6,0
                db 7,0,2,4,5,6,6,6, 0,1,2,3,4,5,6,7
section .text

; ============================================================================
; Deblocking loop filter AV1 (v50, spec 7.14) : iteration des bords
; 7.14.1/7.14.2 + taille 7.14.3 + force adaptive 7.14.4/5 + filtrage
; d'echantillons 7.14.6 (A3LfParams/A3LfFilterEdge ci-dessous, extraits
; de la primitive prouvee avif-v48-c/avif_loop.inc, renommes A3Lf* ;
; partie CDEF de ce fichier NON incluse ; CDEF 7.15 ci-dessus,
; appele apres ce filtre, ordre spec deblock -> CDEF).
; Perimetre : intra keyframe (isIntra=1, ref=INTRA), pas de segmentation
; (seg ALT_LF absent), delta_lf par MI accepte v51 (DeltaLFs stockes
; au decodage, repli bloc precedent si lvl==0), mono/420/422/444,
; 8/10/12 bits (v51 : rowStep=1<<subY, colStep=1<<subX,
; seuils limit/blimit/thresh <<(BitDepth-8), flat 1<<(BitDepth-8),
; narrow centre 0x80<<(BitDepth-8), clamp [-(1<<(bd-1)),...-1],
; constantes +4/+3 et >>3 non decalees, spec 7.14.6).
; Les mode deltas sont parses/stockes mais la spec 7.14.5 ne les ajoute
; que pour les refs inter : sans effet ici, documente.
; Ordre spec : plan par plan (chroma saute si niveau[1+plan]==0),
; passe verticale (0) puis horizontale (1), row/col par pas 1 (luma)
; ou 1<<sub (chroma). Segment de bord = MI_SIZE=4 echantillons du plan.
; ============================================================================

%define LFQ_SRC        0
%define LFQ_STRIDE     16
%define LFQ_X          24
%define LFQ_Y          28
%define LFQ_PASS       32
%define LFQ_PLANE      36
%define LFQ_FILTERSIZE 40
%define LFQ_LIMIT      44
%define LFQ_BLIMIT     48
%define LFQ_THRESH     52
%define LFQ_COUNT      56
%define LFQ_LVL        60
%define LFQ_SHARPNESS  64
%define LFQ_DELTALF    68
%define LFQ_BASELEVEL  72
%define LFQ_SEGACTIVE  76
%define LFQ_SEGDATA    80
%define LFQ_DELTAEN    84
%define LFQ_REFINTRA   88
%define LFQ_REFDELTA   92
%define LFQ_MODEDELTA  96
%define LFQ_MODETYPE   100
%define LFQ_TXDIM      104
%define LFQ_PREVTXDIM  108
%define LFQ_HEIGHT     168
%define LFQ_DEPTH      112        ; BitDepth 8/10/12 (v51)

; A3LoopFilter : 7.14.1. Aucun argument, etat r12.
A3LoopFilter:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    ; si niveaux luma tous nuls : rien. Spec decode_frame_wrapup :
    ; le loop filter n'est invoque que si level[0] ou level[1] != 0,
    ; delta_lf_present ne le ressuscite pas (v51 verifie MAE dav1d :
    ; niveaux [0,0,0,0] + DeltaLF=-10 => aucun deblock).
    mov eax,[r12+ST_LF_LEVEL]
    or eax,[r12+ST_LF_LEVEL+4]
    jz .done
    xor r13d,r13d               ; plane
.plane:
    mov eax,1
    cmp dword [r12+ST_MONO],0
    jne .nplanes
    mov eax,3
.nplanes:
    cmp r13d,eax
    jae .done
    test r13d,r13d
    jz .passes
    ; plan chroma saute si level[1+plane]==0 (spec 7.14.1), meme
    ; avec delta_lf_present (v51, meme regle que le wrapup luma).
    lea eax,[r13+1]             ; niveau[1+plane]
    cmp dword [r12+ST_LF_LEVEL+rax*4],0
    je .nextplane
.passes:
    xor r14d,r14d               ; pass 0 vertical, 1 horizontal
.pass:
    cmp r14d,2
    jae .nextplane
    xor r15d,r15d               ; row
.row:
    cmp r15d,[r12+ST_MI_ROWS]
    jae .nextpass
    xor ebx,ebx                 ; col
.col:
    cmp ebx,[r12+ST_MI_COLS]
    jae .nextrow
    mov edi,r13d
    mov esi,r14d
    mov edx,r15d
    mov ecx,ebx
    call A3LfApplyEdge
    cmp dword [r12+ST_ERR],0
    jne .done
    inc ebx
    test r13d,r13d
    jz .col
    cmp dword [r12+ST_SUBX],0
    je .col
    inc ebx                     ; chroma : colStep=1<<subX (v51)
    jmp .col
.nextrow:
    inc r15d
    test r13d,r13d
    jz .row
    cmp dword [r12+ST_SUBY],0
    je .row
    inc r15d                    ; chroma : rowStep=1<<subY (v51)
    jmp .row
.nextpass:
    inc r14d
    jmp .pass
.nextplane:
    inc r13d
    jmp .plane
.done:
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

; A3LfTxSz(edi=plane, esi=MiSize, edx=row, ecx=col) -> eax txSz du plan
; (LoopfilterTxSizes 7.14.2 : luma = tx du bloc, chroma = get_tx_size
; derive de la taille residuelle du plan, comme A3GetTxSize.)
A3LfTxSz:
    test edi,edi
    jnz .chroma
    mov r8d,ecx
    mov ecx,4                   ; tableau MI 4 = TxSize luma
    call A3MiPtr
    movzx eax,byte [rax]
    cmp eax,18
    jbe .ok
    xor eax,eax
.ok:
    ret
.chroma:
    cmp esi,21
    ja .tx0
    lea rax,[A3_SUBSAMPLED]
    lea ecx,[rsi*4]
    mov edx,[r12+ST_SUBX]
    lea edx,[rdx*2]
    add edx,[r12+ST_SUBY]
    add ecx,edx                 ; index subx*2+suby (v51)
    movzx ecx,byte [rax+rcx]    ; planeSize
    cmp ecx,21
    ja .tx0
    lea rax,[A3_MAX_TX_RECT]
    movzx eax,byte [rax+rcx]    ; uvTx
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
    mov eax,3                   ; TX_32X32
    ret
.tx16x32:
    mov eax,9
    ret
.tx32x16:
    mov eax,10
    ret
.tx0:
    xor eax,eax
    ret

; A3LfApplyEdge(edi=plane, esi=pass, edx=row, ecx=col) : 7.14.2.
; Locaux : -4 plane -8 pass -12 row -16 col -20 subX -24 xP -28 yP
; -32 rowA -36 colA -40 prevRow -44 prevCol -48 MiSize -52 prevMiSize
; -56 txSz -60 prevTxSz -64 planeSize -68 isBlock -72 isTx -76 skip
; -80 subY (v51)
A3LfApplyEdge:
    push rbx
    push rbp
    mov rbp,rsp
    sub rsp,96
    push r13
    push r14
    push r15
    mov [rbp-4],edi
    mov [rbp-8],esi
    mov [rbp-12],edx
    mov [rbp-16],ecx
    xor eax,eax
    test edi,edi
    je .subx0
    mov eax,[r12+ST_SUBX]
.subx0:
    mov [rbp-20],eax            ; subX (v51)
    xor eax,eax
    test edi,edi
    je .suby0
    mov eax,[r12+ST_SUBY]
.suby0:
    mov [rbp-80],eax            ; subY
    ; onScreen : x=col*4 < W, y=row*4 < H, bord non nul selon pass
    mov eax,ecx
    lea eax,[rax*4]
    cmp eax,[r12+ST_W]
    jae .done
    mov eax,edx
    lea eax,[rax*4]
    cmp eax,[r12+ST_H]
    jae .done
    cmp dword [rbp-8],0
    jne .chk_h
    cmp dword [rbp-16],0
    je .done
    jmp .onscreen
.chk_h:
    cmp dword [rbp-12],0
    je .done
.onscreen:
    mov eax,[rbp-12]
    or eax,[rbp-80]
    mov [rbp-32],eax            ; rowA = row|subY
    mov eax,[rbp-16]
    or eax,[rbp-20]
    mov [rbp-36],eax            ; colA = col|subX
    mov eax,[rbp-16]
    lea eax,[rax*4]
    mov ecx,[rbp-20]
    shr eax,cl
    mov [rbp-24],eax            ; xP = (col*4)>>subX
    mov eax,[rbp-12]
    lea eax,[rax*4]
    mov ecx,[rbp-80]
    shr eax,cl
    mov [rbp-28],eax            ; yP = (row*4)>>subY
    mov eax,[rbp-32]
    mov [rbp-40],eax            ; prevRow
    mov eax,[rbp-36]
    mov [rbp-44],eax            ; prevCol
    cmp dword [rbp-8],0
    jne .prev_h
    mov ecx,[rbp-20]
    mov eax,1
    shl eax,cl
    sub [rbp-44],eax            ; prevCol -= dx<<subX
    jmp .prev_done
.prev_h:
    mov ecx,[rbp-80]
    mov eax,1
    shl eax,cl
    sub [rbp-40],eax            ; prevRow -= dy<<subY
.prev_done:
    ; MiSize / prevMiSize (tableau MI 2)
    mov ecx,2
    mov edx,[rbp-32]
    mov r8d,[rbp-36]
    call A3MiPtr
    movzx eax,byte [rax]
    mov [rbp-48],eax
    mov ecx,2
    mov edx,[rbp-40]
    mov r8d,[rbp-44]
    call A3MiPtr
    movzx eax,byte [rax]
    mov [rbp-52],eax
    ; txSz / prevTxSz du plan
    mov edi,[rbp-4]
    mov esi,[rbp-48]
    mov edx,[rbp-32]
    mov ecx,[rbp-36]
    call A3LfTxSz
    mov [rbp-56],eax
    mov edi,[rbp-4]
    mov esi,[rbp-52]
    mov edx,[rbp-40]
    mov ecx,[rbp-44]
    call A3LfTxSz
    mov [rbp-60],eax
    ; planeSize
    cmp dword [rbp-4],0
    je .psz_luma
    mov eax,[rbp-48]
    cmp eax,21
    ja .done                    ; defensif, jamais en flux valide
    lea rcx,[A3_SUBSAMPLED]
    lea eax,[rax*4]
    mov edx,[r12+ST_SUBX]
    lea edx,[rdx*2]
    add edx,[r12+ST_SUBY]
    add eax,edx
    movzx eax,byte [rcx+rax]
    mov [rbp-64],eax
    jmp .psz_done
.psz_luma:
    mov eax,[rbp-48]
    mov [rbp-64],eax
.psz_done:
    cmp dword [rbp-64],21
    ja .done
    ; isBlockEdge : xP multiple de Block_Width[planeSize] (pass 0)
    ;               yP multiple de Block_Height[planeSize] (pass 1)
    cmp dword [rbp-8],0
    jne .blk_h
    lea rcx,[A3_NUM4_W]
    mov eax,[rbp-64]
    movzx eax,byte [rcx+rax]
    lea eax,[rax*4]
    dec eax                     ; masque (puissance de 2)
    and eax,[rbp-24]
    jmp .blk_set
.blk_h:
    lea rcx,[A3_NUM4_H]
    mov eax,[rbp-64]
    movzx eax,byte [rcx+rax]
    lea eax,[rax*4]
    dec eax
    and eax,[rbp-28]
.blk_set:
    xor ecx,ecx
    test eax,eax
    setz cl
    mov [rbp-68],ecx
    ; isTxEdge : xP multiple de Tx_Width[txSz] / yP de Tx_Height[txSz]
    cmp dword [rbp-8],0
    jne .tx_h
    lea rcx,[A3_TX_W]
    mov eax,[rbp-56]
    movzx eax,byte [rcx+rax]
    dec eax
    and eax,[rbp-24]
    jmp .tx_set
.tx_h:
    lea rcx,[A3_TX_H]
    mov eax,[rbp-56]
    movzx eax,byte [rcx+rax]
    dec eax
    and eax,[rbp-28]
.tx_set:
    xor ecx,ecx
    test eax,eax
    setz cl
    mov [rbp-72],ecx
    ; skip (tableau MI 3)
    mov ecx,3
    mov edx,[rbp-32]
    mov r8d,[rbp-36]
    call A3MiPtr
    movzx eax,byte [rax]
    mov [rbp-76],eax
    ; applyFilter = isTxEdge && (isBlockEdge || !skip || isIntra)
    ; isIntra=1 dans tout le sous-ensemble (keyframe intra) : le
    ; terme vaut donc isTxEdge, formule conservee telle quelle.
    cmp dword [rbp-72],0
    je .done
    ; ---- parametres force/taille (7.14.3/4/5) ----
    mov rbx,[r12+ST_LF_STRUCT]
    mov eax,[rbp-4]
    mov [rbx+LFQ_PLANE],eax
    mov eax,[rbp-8]
    mov [rbx+LFQ_PASS],eax
    mov eax,[r12+ST_LF_SHARP]
    mov [rbx+LFQ_SHARPNESS],eax
    ; v51 : deltaLF = DeltaLFs[rowA][colA][i], i = 0 si
    ; !delta_lf_multi, sinon (plane==0 ? pass : plane+1) (7.14.4)
    mov edi,[rbp-32]            ; rowA
    mov esi,[rbp-36]            ; colA
    mov edx,[rbp-4]             ; plane
    mov ecx,[rbp-8]             ; pass
    call A3DeltaLfAt
    mov [rbx+LFQ_DELTALF],eax
    ; baseLevel : niveau[pass] luma, niveau[plane+1] chroma
    cmp dword [rbp-4],0
    je .base_luma
    mov eax,[rbp-4]
    inc eax
    jmp .base_idx
.base_luma:
    mov eax,[rbp-8]
.base_idx:
    mov eax,[r12+ST_LF_LEVEL+rax*4]
    mov [rbx+LFQ_BASELEVEL],eax
    mov dword [rbx+LFQ_SEGACTIVE],0     ; segmentation refusee
    mov dword [rbx+LFQ_SEGDATA],0
    mov eax,[r12+ST_LF_DELTA_EN]
    mov [rbx+LFQ_DELTAEN],eax
    mov dword [rbx+LFQ_REFINTRA],1
    mov eax,[r12+ST_LF_REFDELTA]        ; ref deltas[INTRA_FRAME]
    mov [rbx+LFQ_REFDELTA],eax
    mov eax,[r12+ST_LF_MODEDELTA]       ; sans effet en intra (7.14.5)
    mov [rbx+LFQ_MODEDELTA],eax
    mov dword [rbx+LFQ_MODETYPE],0
    ; txDim / prevTxDim le long de la perpendiculaire au bord
    cmp dword [rbp-8],0
    jne .dim_h
    lea rcx,[A3_TX_W]
    jmp .dim_set
.dim_h:
    lea rcx,[A3_TX_H]
.dim_set:
    mov eax,[rbp-56]
    movzx eax,byte [rcx+rax]
    mov [rbx+LFQ_TXDIM],eax
    mov eax,[rbp-60]
    movzx eax,byte [rcx+rax]
    mov [rbx+LFQ_PREVTXDIM],eax
    mov rcx,rbx
    call A3LfParams
    test eax,eax
    jnz .err
    cmp dword [rbx+LFQ_LVL],0
    jne .lvl_ok
    ; spec : lvl==0 -> reessayer avec le bloc precedent (7.14.2) :
    ; v51, DeltaLF du MI precedent (prevRow/prevCol) ; sans delta_lf
    ; le second calcul est identique a l'ancien comportement.
    mov edi,[rbp-40]            ; prevRow
    mov esi,[rbp-44]            ; prevCol
    mov edx,[rbp-4]             ; plane
    mov ecx,[rbp-8]             ; pass
    call A3DeltaLfAt
    mov [rbx+LFQ_DELTALF],eax
    mov rcx,rbx
    call A3LfParams
    test eax,eax
    jnz .err
    cmp dword [rbx+LFQ_LVL],0
    je .done
.lvl_ok:
    ; ---- filtrage du segment (4 echantillons du plan) ----
    mov edi,[rbp-4]
    call A3Plane                ; rax ptr, ecx stride
    mov [rbx+LFQ_SRC],rax
    mov [rbx+LFQ_STRIDE],ecx
    cmp dword [rbp-4],0
    je .height_luma
    mov eax,[r12+ST_PHEIGHT1]   ; hauteur plan chroma padde (v51)
    jmp .height_set
.height_luma:
    mov eax,[r12+ST_MI_ROWS]
    lea eax,[rax*4+64]          ; hauteur plan luma padde
.height_set:
    mov [rbx+LFQ_HEIGHT],eax
    mov eax,[rbp-24]
    mov [rbx+LFQ_X],eax
    mov eax,[rbp-28]
    mov [rbx+LFQ_Y],eax
    mov dword [rbx+LFQ_COUNT],4
    mov eax,[r12+ST_DEPTH]
    mov [rbx+LFQ_DEPTH],eax     ; v51
    mov rcx,rbx
    call A3LfFilterEdge
    test eax,eax
    jnz .err
    inc dword [r12+ST_LF_EDGES]
    ; trace type 12 (type 10 copie deblock, renumerote v50 fusion)
    mov edi,12
    mov esi,[rbp-4]
    mov eax,[rbp-8]
    shl eax,8
    or esi,eax
    mov eax,[rbx+LFQ_FILTERSIZE]
    shl eax,16
    or esi,eax
    mov eax,[rbx+LFQ_LVL]
    shl eax,24
    or esi,eax
    mov edx,[rbp-12]
    mov ecx,[rbp-16]
    mov r8d,[rbp-24]
    mov r9d,[rbp-28]
    mov r10d,[rbp-56]
    mov eax,[rbp-60]
    shl eax,8
    or r10d,eax
    mov eax,[rbp-68]
    shl eax,16
    or r10d,eax
    mov eax,[rbp-76]
    shl eax,24
    or r10d,eax
    mov r11d,[rbx+LFQ_LIMIT]
    mov eax,[rbx+LFQ_BLIMIT]
    shl eax,8
    or r11d,eax
    mov eax,[rbx+LFQ_THRESH]
    shl eax,16
    or r11d,eax
    call A3Trace8
    jmp .done
.err:
    mov dword [r12+ST_ERR],1
.done:
    pop r15
    pop r14
    pop r13
    add rsp,96
    pop rbp
    pop rbx
    ret

; --- Primitives 7.14.3/4/5/6 extraites de avif-v48-c/avif_loop.inc
; (preuve MAE=0 contre transcription spec, test_avif_loop.py du
; chantier C), renommees A3Lf*, CDEF non inclus. Seule modification :
; bornes ref/mode deltas elargies a -64 (su(1+6) spec) au lieu de -63.
; A3LfParams(rcx=params) ecrit lvl/limit/blimit/thresh/filterSize.
; A3LfFilterEdge(rcx=params) filtre count lignes en place.
; Retour 0 ok / 1 hors perimetre / 2 argument invalide, aucune
; ecriture si refus. Registres preserves selon en-tetes d'origine.
A3LfClip3:
    cmp eax,edx
    cmovl eax,edx
    cmp eax,ecx
    cmovg eax,ecx
    ret

; A3LfAbsDiff : rcx=vals uint16 (index (offset+7)*2), edx=offA,
; r8d=offB -> eax = |vals[offA]-vals[offB]| (v51)
A3LfAbsDiff:
    movsxd rdx,edx
    movsxd r8,r8d
    movzx eax,word [rcx+rdx*2+14]
    movzx edx,word [rcx+r8*2+14]
    sub eax,edx
    test eax,eax
    jns .done
    neg eax
.done:
    ret

; A3LfFilter4Clamp : eax -> clip3(edx,-edx-1,eax), edx=-(1<<(bd-1))
; (spec filter4_clamp, v51 ; edx=-128 en 8 bits comme avant)
A3LfFilter4Clamp:
    cmp eax,edx
    cmovl eax,edx
    mov ecx,edx
    neg ecx
    dec ecx                     ; hi = -lo-1
    cmp eax,ecx
    cmovg eax,ecx
    ret

; ============================================================================
; A3LfParams(rcx=params) : 7.14.3 + 7.14.5 + 7.14.4.
; Ecrit lvl, limit, blimit, thresh, filterSize.
; ============================================================================
A3LfParams:
    push rbx
    mov rbx,rcx
    test rbx,rbx
    jz .badarg
    cmp dword [rbx+LFQ_SHARPNESS],7
    ja .unsup
    cmp dword [rbx+LFQ_BASELEVEL],63
    ja .unsup
    mov eax,[rbx+LFQ_DELTALF]
    cmp eax,-63
    jl .unsup
    cmp eax,63
    jg .unsup
    cmp dword [rbx+LFQ_SEGACTIVE],1
    ja .badarg
    mov eax,[rbx+LFQ_SEGDATA]
    cmp eax,-63
    jl .unsup
    cmp eax,63
    jg .unsup
    cmp dword [rbx+LFQ_DELTAEN],1
    ja .badarg
    cmp dword [rbx+LFQ_REFINTRA],1
    ja .badarg
    mov eax,[rbx+LFQ_REFDELTA]
    cmp eax,-64
    jl .unsup
    cmp eax,63
    jg .unsup
    mov eax,[rbx+LFQ_MODEDELTA]
    cmp eax,-64
    jl .unsup
    cmp eax,63
    jg .unsup
    cmp dword [rbx+LFQ_MODETYPE],1
    ja .badarg
    cmp dword [rbx+LFQ_PLANE],2
    ja .unsup
    ; txDim/prevTxDim dans {4,8,16,32,64}
    mov eax,[rbx+LFQ_TXDIM]
    call .is_txdim
    test eax,eax
    jz .unsup
    mov eax,[rbx+LFQ_PREVTXDIM]
    call .is_txdim
    test eax,eax
    jz .unsup
    ; lvl = clip3(0,63,deltaLF+baseLevel)
    mov eax,[rbx+LFQ_DELTALF]
    add eax,[rbx+LFQ_BASELEVEL]
    xor edx,edx
    mov ecx,63
    call A3LfClip3
    cmp dword [rbx+LFQ_SEGACTIVE],0
    je .no_seg
    add eax,[rbx+LFQ_SEGDATA]
    xor edx,edx
    mov ecx,63
    call A3LfClip3
.no_seg:
    cmp dword [rbx+LFQ_DELTAEN],0
    je .lvl_done
    mov ecx,eax
    shr ecx,5                   ; nShift
    cmp dword [rbx+LFQ_REFINTRA],0
    je .delta_inter
    mov edx,[rbx+LFQ_REFDELTA]
    shl edx,cl
    add eax,edx
    jmp .delta_clip
.delta_inter:
    mov edx,[rbx+LFQ_REFDELTA]
    shl edx,cl
    add eax,edx
    mov edx,[rbx+LFQ_MODEDELTA]
    shl edx,cl
    add eax,edx
.delta_clip:
    xor edx,edx
    mov ecx,63
    call A3LfClip3
.lvl_done:
    mov [rbx+LFQ_LVL],eax
    ; limit
    mov edx,[rbx+LFQ_SHARPNESS]
    test edx,edx
    jz .limit_nosharp
    mov ecx,1                   ; shift
    cmp edx,4
    jbe .shift_ok
    mov ecx,2
.shift_ok:
    mov eax,[rbx+LFQ_LVL]
    shr eax,cl
    mov ecx,9
    sub ecx,edx                 ; hi = 9-sharpness
    mov edx,1                   ; lo
    call A3LfClip3
    jmp .limit_done
.limit_nosharp:
    mov eax,[rbx+LFQ_LVL]
    cmp eax,1
    jae .limit_done
    mov eax,1
.limit_done:
    mov [rbx+LFQ_LIMIT],eax
    mov edx,[rbx+LFQ_LVL]
    lea edx,[rdx+rdx+4]         ; 2*(lvl+2)
    add edx,eax
    mov [rbx+LFQ_BLIMIT],edx
    mov eax,[rbx+LFQ_LVL]
    shr eax,4
    mov [rbx+LFQ_THRESH],eax
    ; filterSize = min(plane?8:16, txDim, prevTxDim)
    mov eax,[rbx+LFQ_TXDIM]
    cmp eax,[rbx+LFQ_PREVTXDIM]
    cmova eax,[rbx+LFQ_PREVTXDIM]
    mov edx,16
    cmp dword [rbx+LFQ_PLANE],0
    je .fs_cap
    mov edx,8
.fs_cap:
    cmp eax,edx
    cmova eax,edx
    mov [rbx+LFQ_FILTERSIZE],eax
    xor eax,eax
    pop rbx
    ret
.is_txdim:                      ; eax -> eax 0/1 (local, apres ret principal)
    cmp eax,4
    je .tx_yes
    cmp eax,8
    je .tx_yes
    cmp eax,16
    je .tx_yes
    cmp eax,32
    je .tx_yes
    cmp eax,64
    je .tx_yes
    xor eax,eax
    ret
.tx_yes:
    mov eax,1
    ret
.badarg:
    mov eax,2
    pop rbx
    ret
.unsup:
    mov eax,1
    pop rbx
    ret

; ============================================================================
; A3LfFilterEdge(rcx=params) : 7.14.6 sur count lignes, en place,
; plan uint16, stride/hauteur en echantillons (v51).
; Locaux pile : +0 lo, +4 hi, +8 filterLen, +12 hev, +16 ligne,
; +20 log2Size/n, +24 n2, +28 avance ligne (octets), vals uint16
; +32..59, F uint16 +64..89, +100 n, +104 limitBd, +108 blimitBd,
; +112 threshBd, +116 flatBd, +120 mid, +124 -mid
; ============================================================================
A3LfFilterEdge:
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp,128
    mov rbx,rcx
    test rbx,rbx
    jz .badarg
    cmp qword [rbx+LFQ_SRC],0
    je .badarg
    cmp dword [rbx+LFQ_PASS],1
    ja .badarg
    cmp dword [rbx+LFQ_PLANE],2
    ja .unsup
    mov eax,[rbx+LFQ_FILTERSIZE]
    cmp eax,4
    je .fs_ok
    cmp eax,8
    je .fs_ok
    cmp eax,16
    jne .unsup
    cmp dword [rbx+LFQ_PLANE],0
    jne .unsup                  ; chroma : filterSize <= 8 (7.14.3)
.fs_ok:
    cmp dword [rbx+LFQ_LIMIT],1
    jb .unsup
    cmp dword [rbx+LFQ_LIMIT],63
    ja .unsup
    cmp dword [rbx+LFQ_BLIMIT],255
    ja .unsup
    cmp dword [rbx+LFQ_THRESH],3
    ja .unsup
    cmp dword [rbx+LFQ_DEPTH],8
    je .depth_ok
    cmp dword [rbx+LFQ_DEPTH],10
    je .depth_ok
    cmp dword [rbx+LFQ_DEPTH],12
    jne .unsup
.depth_ok:
    ; seuils decales profondeur (spec 7.14.6.2) + milieu narrow
    mov ecx,[rbx+LFQ_DEPTH]
    sub ecx,8                   ; coeffShift
    mov eax,[rbx+LFQ_LIMIT]
    shl eax,cl
    mov [rsp+104],eax           ; limitBd
    mov eax,[rbx+LFQ_BLIMIT]
    shl eax,cl
    mov [rsp+108],eax           ; blimitBd
    mov eax,[rbx+LFQ_THRESH]
    shl eax,cl
    mov [rsp+112],eax           ; threshBd
    mov eax,1
    shl eax,cl
    mov [rsp+116],eax           ; flatBd = 1<<coeffShift
    mov ecx,[rbx+LFQ_DEPTH]
    dec ecx
    mov eax,1
    shl eax,cl
    mov [rsp+120],eax           ; mid = 1<<(BitDepth-1)
    neg eax
    mov [rsp+124],eax           ; -mid
    cmp dword [rbx+LFQ_COUNT],1
    jb .badarg
    cmp dword [rbx+LFQ_COUNT],256
    ja .badarg
    cmp dword [rbx+LFQ_STRIDE],1
    jb .badarg
    cmp dword [rbx+LFQ_STRIDE],65536
    ja .badarg
    cmp dword [rbx+LFQ_HEIGHT],1
    jb .badarg
    cmp dword [rbx+LFQ_X],0
    jl .badarg
    cmp dword [rbx+LFQ_Y],0
    jl .badarg
    ; portee reelle [lo,hi]
    mov eax,[rbx+LFQ_FILTERSIZE]
    cmp eax,4
    je .reach4
    cmp eax,16
    je .reach16
    cmp dword [rbx+LFQ_PLANE],0
    je .reach8y
    mov dword [rsp+0],-3        ; 8 chroma
    mov dword [rsp+4],2
    jmp .reach_done
.reach4:
    mov dword [rsp+0],-2
    mov dword [rsp+4],1
    jmp .reach_done
.reach8y:
    mov dword [rsp+0],-4
    mov dword [rsp+4],3
    jmp .reach_done
.reach16:
    mov dword [rsp+0],-7
    mov dword [rsp+4],6
.reach_done:
    ; filterLen
    mov eax,[rbx+LFQ_FILTERSIZE]
    cmp eax,4
    je .flen4
    cmp dword [rbx+LFQ_PLANE],0
    jne .flen6
    cmp eax,8
    je .flen8
    mov dword [rsp+8],16
    jmp .flen_done
.flen4:
    mov dword [rsp+8],4
    jmp .flen_done
.flen6:
    mov dword [rsp+8],6
    jmp .flen_done
.flen8:
    mov dword [rsp+8],8
.flen_done:
    ; bornes selon pass
    cmp dword [rbx+LFQ_PASS],0
    jne .bounds_h
    ; vertical : x+lo>=0, x+hi<stride, y+count<=height
    mov eax,[rbx+LFQ_X]
    add eax,[rsp+0]
    jl .badarg
    mov eax,[rbx+LFQ_X]
    add eax,[rsp+4]
    cmp eax,[rbx+LFQ_STRIDE]
    jae .badarg
    mov eax,[rbx+LFQ_Y]
    add eax,[rbx+LFQ_COUNT]
    cmp eax,[rbx+LFQ_HEIGHT]
    ja .badarg
    mov r13d,2                  ; step perpendiculaire (octets, u16)
    mov eax,[rbx+LFQ_STRIDE]
    lea eax,[rax*2]
    mov [rsp+28],eax            ; avance ligne (octets)
    jmp .init_ptr
.bounds_h:
    ; horizontal : y+lo>=0, y+hi<height, x+count<=stride
    mov eax,[rbx+LFQ_Y]
    add eax,[rsp+0]
    jl .badarg
    mov eax,[rbx+LFQ_Y]
    add eax,[rsp+4]
    cmp eax,[rbx+LFQ_HEIGHT]
    jae .badarg
    mov eax,[rbx+LFQ_X]
    add eax,[rbx+LFQ_COUNT]
    cmp eax,[rbx+LFQ_STRIDE]
    ja .badarg
    mov r13d,[rbx+LFQ_STRIDE]
    lea r13d,[r13*2]            ; step = stride*2 octets
    mov dword [rsp+28],2
.init_ptr:
    mov rax,[rbx+LFQ_SRC]
    mov edx,[rbx+LFQ_Y]
    imul edx,[rbx+LFQ_STRIDE]
    add edx,[rbx+LFQ_X]
    lea rdx,[rdx*2]             ; offset octets uint16
    add rax,rdx
    mov r12,rax                 ; ptr q0 ligne courante
    mov dword [rsp+16],0        ; ligne
.line_loop:
    mov eax,[rsp+16]
    cmp eax,[rbx+LFQ_COUNT]
    jae .ok
    ; charger vals[lo..hi]
    movsxd rsi,dword [rsp+0]
.load:
    cmp esi,[rsp+4]
    jg .masks
    mov eax,esi
    imul eax,r13d
    movsxd rax,eax
    movzx eax,word [r12+rax]
    mov [rsp+32+rsi*2+14],ax
    inc rsi
    jmp .load
.masks:
    ; hev
    lea rcx,[rsp+32]
    mov edx,-2
    mov r8d,-1
    call A3LfAbsDiff
    cmp eax,[rsp+112]
    ja .hev1
    lea rcx,[rsp+32]
    mov edx,1
    xor r8d,r8d
    call A3LfAbsDiff
    cmp eax,[rsp+112]
    ja .hev1
    mov dword [rsp+12],0
    jmp .filter_mask
.hev1:
    mov dword [rsp+12],1
.filter_mask:
    xor r14d,r14d               ; mask
    lea rcx,[rsp+32]
    mov edx,-2
    mov r8d,-1
    call A3LfAbsDiff
    cmp eax,[rsp+104]
    jbe .fm1
    mov r14d,1
.fm1:
    lea rcx,[rsp+32]
    mov edx,1
    xor r8d,r8d
    call A3LfAbsDiff
    cmp eax,[rsp+104]
    jbe .fm2
    mov r14d,1
.fm2:
    lea rcx,[rsp+32]
    mov edx,-1
    xor r8d,r8d
    call A3LfAbsDiff
    lea r15d,[rax+rax]
    lea rcx,[rsp+32]
    mov edx,-2
    mov r8d,1
    call A3LfAbsDiff
    shr eax,1
    add eax,r15d
    cmp eax,[rsp+108]
    jbe .fm3
    mov r14d,1
.fm3:
    cmp dword [rsp+8],6
    jb .fm_done
    lea rcx,[rsp+32]
    mov edx,-3
    mov r8d,-2
    call A3LfAbsDiff
    cmp eax,[rsp+104]
    jbe .fm4
    mov r14d,1
.fm4:
    lea rcx,[rsp+32]
    mov edx,2
    mov r8d,1
    call A3LfAbsDiff
    cmp eax,[rsp+104]
    jbe .fm5
    mov r14d,1
.fm5:
    cmp dword [rsp+8],8
    jb .fm_done
    lea rcx,[rsp+32]
    mov edx,-4
    mov r8d,-3
    call A3LfAbsDiff
    cmp eax,[rsp+104]
    jbe .fm6
    mov r14d,1
.fm6:
    lea rcx,[rsp+32]
    mov edx,3
    mov r8d,2
    call A3LfAbsDiff
    cmp eax,[rsp+104]
    jbe .fm_done
    mov r14d,1
.fm_done:
    test r14d,r14d
    jnz .next_line              ; filterMask=0 : rien
    ; flatMask (filterSize>=8) dans r14d, flatMask2 dans r15d
    xor r14d,r14d
    xor r15d,r15d
    cmp dword [rbx+LFQ_FILTERSIZE],8
    jb .decide
    mov r14d,1
    ; paires (p1,p0)(q1,q0)(p2,p0)(q2,q0) seuil 1
    lea rcx,[rsp+32]
    mov edx,-2
    mov r8d,-1
    call A3LfAbsDiff
    cmp eax,[rsp+116]
    ja .flat0
    lea rcx,[rsp+32]
    mov edx,1
    xor r8d,r8d
    call A3LfAbsDiff
    cmp eax,[rsp+116]
    ja .flat0
    lea rcx,[rsp+32]
    mov edx,-3
    mov r8d,-1
    call A3LfAbsDiff
    cmp eax,[rsp+116]
    ja .flat0
    lea rcx,[rsp+32]
    mov edx,2
    xor r8d,r8d
    call A3LfAbsDiff
    cmp eax,[rsp+116]
    ja .flat0
    cmp dword [rsp+8],8
    jb .flat_done
    lea rcx,[rsp+32]
    mov edx,-4
    mov r8d,-1
    call A3LfAbsDiff
    cmp eax,[rsp+116]
    ja .flat0
    lea rcx,[rsp+32]
    mov edx,3
    xor r8d,r8d
    call A3LfAbsDiff
    cmp eax,[rsp+116]
    jbe .flat_done
.flat0:
    xor r14d,r14d
.flat_done:
    cmp dword [rbx+LFQ_FILTERSIZE],16
    jb .decide
    mov r15d,1
    mov esi,4                   ; k=4,5,6 : |p_k-p0|,|q_k-q0| <=1
.flat2_loop:
    cmp esi,6
    ja .decide
    lea rcx,[rsp+32]
    lea edx,[rsi+1]
    neg edx                     ; offset p_k = -(k+1)
    mov r8d,-1
    call A3LfAbsDiff
    cmp eax,[rsp+116]
    ja .flat2_0
    lea rcx,[rsp+32]
    mov edx,esi                 ; offset q_k = k
    xor r8d,r8d
    call A3LfAbsDiff
    cmp eax,[rsp+116]
    ja .flat2_0
    inc esi
    jmp .flat2_loop
.flat2_0:
    xor r15d,r15d
.decide:
    cmp dword [rbx+LFQ_FILTERSIZE],4
    je .narrow
    test r14d,r14d
    jz .narrow
    cmp dword [rbx+LFQ_FILTERSIZE],8
    je .wide3
    test r15d,r15d
    jz .wide3
    mov dword [rsp+20],4        ; log2Size
    jmp .wide
.wide3:
    mov dword [rsp+20],3
    jmp .wide
    ; ---- filtre etroit ----
.narrow:
    movzx r8d,word [rsp+32+10]  ; p1 (offset -2)
    sub r8d,[rsp+120]           ; ps1 = p1-mid
    movzx r9d,word [rsp+32+12]  ; p0
    sub r9d,[rsp+120]           ; ps0
    movzx r10d,word [rsp+32+14] ; q0
    sub r10d,[rsp+120]          ; qs0
    movzx r11d,word [rsp+32+16] ; q1
    sub r11d,[rsp+120]          ; qs1
    xor eax,eax
    cmp dword [rsp+12],0
    je .n_filt
    mov eax,r8d
    sub eax,r11d
    mov edx,[rsp+124]
    call A3LfFilter4Clamp
.n_filt:
    mov edx,r10d
    sub edx,r9d
    lea edx,[rdx+rdx*2]         ; 3*(qs0-ps0)
    add eax,edx
    mov edx,[rsp+124]
    call A3LfFilter4Clamp
    mov esi,eax                 ; filter
    lea eax,[rsi+4]             ; +4 non decale (spec)
    mov edx,[rsp+124]
    call A3LfFilter4Clamp
    sar eax,3
    mov edi,eax                 ; filter1
    lea eax,[rsi+3]             ; +3 non decale (spec)
    mov edx,[rsp+124]
    call A3LfFilter4Clamp
    sar eax,3                   ; filter2
    mov esi,eax
    mov eax,r10d
    sub eax,edi
    mov edx,[rsp+124]
    call A3LfFilter4Clamp
    add eax,[rsp+120]
    mov [rsp+32+14],ax          ; oq0
    mov eax,r9d
    add eax,esi
    mov edx,[rsp+124]
    call A3LfFilter4Clamp
    add eax,[rsp+120]
    mov [rsp+32+12],ax          ; op0
    mov dword [rsp+20],-1       ; plage ecriture lo
    mov dword [rsp+24],0        ; hi
    cmp dword [rsp+12],0
    jne .write_back
    lea eax,[rdi+1]
    sar eax,1                   ; Round2(filter1,1)
    mov esi,eax
    mov eax,r11d
    sub eax,esi
    mov edx,[rsp+124]
    call A3LfFilter4Clamp
    add eax,[rsp+120]
    mov [rsp+32+16],ax          ; oq1
    mov eax,r8d
    add eax,esi
    mov edx,[rsp+124]
    call A3LfFilter4Clamp
    add eax,[rsp+120]
    mov [rsp+32+10],ax          ; op1
    mov dword [rsp+20],-2
    mov dword [rsp+24],1
    jmp .write_back
    ; ---- filtre large ----
.wide:
    ; n dans esi, n2 dans [rsp+24]
    cmp dword [rsp+20],4
    je .wide_n6
    cmp dword [rbx+LFQ_PLANE],0
    je .wide_n3
    mov esi,2
    mov dword [rsp+24],1
    jmp .wide_go
.wide_n6:
    mov esi,6
    mov dword [rsp+24],1
    jmp .wide_go
.wide_n3:
    mov esi,3
    mov dword [rsp+24],0
.wide_go:
    mov [rsp+100],esi           ; n (rsp+28 = avance ligne, preserve)
    mov edi,esi
    neg edi
    movsxd rdi,edi              ; i=-n (signe etendu)
.wide_i:
    cmp edi,[rsp+100]
    jge .wide_copy
    xor r14d,r14d               ; t
    mov esi,[rsp+100]
    neg esi
    movsxd rsi,esi              ; j=-n
.wide_j:
    cmp esi,[rsp+100]
    jg .wide_f
    lea eax,[rdi+rsi]           ; p = clip3(-(n+1),n,i+j)
    mov edx,[rsp+100]
    inc edx
    neg edx
    mov ecx,[rsp+100]
    call A3LfClip3
    movsxd rax,eax
    movzx eax,word [rsp+32+rax*2+14]
    mov edx,esi
    test edx,edx
    jns .wide_absj
    neg edx
.wide_absj:
    cmp edx,[rsp+24]
    ja .wide_tap1
    add eax,eax                 ; tap=2
.wide_tap1:
    add r14d,eax
    inc rsi
    jmp .wide_j
.wide_f:
    mov eax,r14d
    mov ecx,[rsp+20]
    dec ecx
    mov edx,1
    shl edx,cl
    add eax,edx                 ; + (1<<(log2Size-1))
    mov ecx,[rsp+20]
    shr eax,cl                  ; Round2(t,log2Size), t>=0
    mov [rsp+64+rdi*2+12],ax    ; F[i+6] uint16
    inc rdi
    jmp .wide_i
.wide_copy:
    mov esi,[rsp+100]
    neg esi
    movsxd rsi,esi
.wide_cp:
    cmp esi,[rsp+100]
    jge .wide_range
    movzx eax,word [rsp+64+rsi*2+12]
    mov [rsp+32+rsi*2+14],ax
    inc rsi
    jmp .wide_cp
.wide_range:
    mov eax,[rsp+100]
    neg eax
    mov [rsp+20],eax            ; lo ecriture = -n
    mov eax,[rsp+100]
    dec eax
    mov [rsp+24],eax            ; hi = n-1
.write_back:
    movsxd rsi,dword [rsp+20]
.wb_loop:
    cmp esi,[rsp+24]
    jg .next_line
    mov eax,esi
    imul eax,r13d
    movsxd rax,eax
    movzx edx,word [rsp+32+rsi*2+14]
    mov [r12+rax],dx
    inc rsi
    jmp .wb_loop
.next_line:
    mov eax,[rsp+28]
    movsxd rax,eax
    add r12,rax
    inc dword [rsp+16]
    jmp .line_loop
.badarg:
    mov eax,2
    jmp .out
.unsup:
    mov eax,1
    jmp .out
.ok:
    xor eax,eax
.out:
    add rsp,128
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret


; ============================================================================
; Loop restoration AV1 (v51, spec 5.11.57/58 syntaxe + 7.17 filtre) et
; delta_q/delta_lf par superbloc (spec 5.11.10/13/14). 100% assembleur
; scalaire, aucun etat global (etat r12 / workspace).
;
; Syntaxe : read_lr(r,c,sbSize) appele par la boucle superblocs avant
; decode_partition (spec 5.11.4), pour chaque plan dont
; FrameRestorationType != RESTORE_NONE, sur les unites couvertes par le
; superbloc (unitRowStart/End, unitColStart/End en ceil, bornes
; count_units_in_frame). read_lr_unit : use_wiener/use_sgrproj (CDF
; binaire) si le type frame est WIENER/SGRPROJ, restoration_type
; (CDF 3 symboles 0=NONE/1=WIENER/2=SGRPROJ) si SWITCHABLE. Wiener :
; coefficients subexp booleen signe avec reference par plan/pass
; (premier coefficient chroma force a 0, non lu). SGRPROJ : lr_sgr_set
; L(4), puis xqd[0..1] subexp si radius != 0, sinon 0 (i=1 :
; Clip3(min,max,128-RefSgrXqd[plane][0])). References initialisees par
; tuile (Wiener_Taps_Mid {3,-7,15}, Sgrproj_Xqd_Mid {-32,31}).
; Unite stockee 32 o : +0 rtype, +4 sgr_set, +8 xqd0, +12 xqd1,
; +16 wiener[2][3] octets signes (pass 0 = vertical, pass 1 =
; horizontal, ordre d'envoi spec).
;
; delta_q/delta_lf : ReadDeltas = delta_q_present par superbloc,
; consomme au premier bloc (sauf bloc superbloc skip : retour sans
; lecture, spec 5.11.13/14), ordre read_cdef -> read_delta_qindex ->
; read_delta_lf -> ReadDeltas=0. delta_lf_present n'existe dans la
; syntaxe que si delta_q_present (delta_lf_params 5.9.19) : accepter
; delta_lf exige donc delta_q, implemente ici (CurrentQIndex applique
; dans A3Reconstruct). DeltaLF[4] cumule par superbloc, stocke par MI
; (DeltaLFs) pour le deblocking 7.14.4 (repli bloc precedent inclus).
;
; Filtre 7.17 : apres deblock + CDEF. Source = CdefFrame (copie
; ST_LR_CDEF*) dans la stripe, CurrFrame deblocked (copie pre-CDEF
; ST_CDEF_SRC*, remplie par A3CdefProcess ; si CDEF desactive,
; CurrFrame = CdefFrame = plans copies dans les deux) hors stripe,
; avec clamp PlaneEnd puis StripeStart-2/StripeEnd+2 (get_source_sample
; 7.17.6). Traitement par rectangle (segment stripe x unite, decoupe
; en chunks <= 64 de large) : equivalent exact au bloc 4x4 spec car
; tous les echantillons du rectangle partagent unite et stripe, le
; debut de segment est pair (parite des lignes A/B SGR pass 0
; preservee) et get_source_sample borne au plan, pas au rectangle.
; Segments verticaux : [0,56) puis 64 lignes luma (frontieres stripe
; et unite, l'unite etant assignee avec le decalage +8 spec 7.17.1).
; Wiener 7.17.4 : horizontal Round2(.,3) clip [-2048,6143], vertical
; Round2(.,11) clip 8 bits (InterRound0=3, InterRound1=11, 8 bits).
; Self-guided 7.17.2/3 : box filter A/B (r/eps Sgr_Params), poids
; pass0 lignes impaires seulement, projection w0/w1/w2=128-w0-w1,
; Round2(.,11). Fenetre source (w+6)x(h+6) construite une fois par
; rectangle via get_source_sample.
; ============================================================================

%define LR_TMP_WIN   0          ; fenetre source 70x70 uint16 (v51 fusion)
%define LR_TMP_INTER 16384      ; intermediaire Wiener 70x64 dwords
%define LR_TMP_A     36864      ; A SGR 66x66 dwords
%define LR_TMP_B     57344      ; B SGR 66x66 dwords
%define LR_TMP_F0    77824      ; flt0 64x64 dwords
%define LR_TMP_F1    98304      ; flt1 64x64 dwords (fin 114688 < 131072)

section .text

; A3DeltaLfAt(edi=row, esi=col, edx=plane, ecx=pass) -> eax DeltaLF
; signe du MI (spec 7.14.4). Preserve tout sauf rax/rcx/rdx/r8/r9.
A3DeltaLfAt:
    xor r8d,r8d                 ; i = 0 si !delta_lf_multi
    cmp dword [r12+ST_DLF_MULTI],0
    je .idx
    test edx,edx
    jnz .chroma
    mov r8d,ecx                 ; i = pass (luma)
    jmp .idx
.chroma:
    lea r8d,[rdx+1]             ; i = plane + 1
.idx:
    mov eax,edi
    imul eax,[r12+ST_MI_COLS]
    add eax,esi
    shl rax,2
    add rax,r8
    add rax,[r12+ST_DLF_ARR]
    movsx eax,byte [rax]
    ret

; A3ReadDeltas : read_delta_qindex + read_delta_lf (spec 5.11.13/14),
; appele par A3ModeInfo apres read_cdef. Preserve rbx/rbp/r12-r15.
; Locaux : -4 abs, -8 i, -12 count
A3ReadDeltas:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,32
    mov eax,12                  ; sbSize BLOCK_64X64, ou 128 (v51 fusion)
    cmp dword [r12+ST_SB_MI],32
    jne .sbsz
    mov eax,15                  ; BLOCK_128X128
.sbsz:
    cmp [r12+ST_MI_SIZE],eax
    jne .go
    cmp dword [r12+ST_SKIP],0
    jne .clear                  ; sb skip : retour sans lecture (x2)
.go:
    cmp dword [r12+ST_READDELTAS],0
    je .clear
    ; ---- read_delta_qindex ----
    A3SYM A3_CDFOFF_DELTAQ,0,5
    mov [rbp-4],eax             ; delta_q_abs
    cmp eax,3                   ; DELTA_Q_SMALL
    jne .dqabs
    mov ecx,3
    call A3Lit                  ; delta_q_rem_bits L(3)
    inc eax                     ; rem_bits++
    mov ebx,eax
    mov ecx,eax
    call A3Lit                  ; delta_q_abs_bits L(rem_bits)
    mov ecx,ebx
    mov edx,1
    shl edx,cl
    add eax,edx
    inc eax                     ; abs = bits + (1<<rem) + 1
    mov [rbp-4],eax
.dqabs:
    cmp dword [rbp-4],0
    je .dlf
    mov ecx,1
    call A3Lit                  ; delta_q_sign_bit L(1)
    mov ecx,[rbp-4]
    test eax,eax
    jz .dqpos
    neg ecx
.dqpos:                         ; ecx = reducedDeltaQIndex
    mov eax,[r12+ST_DQ_RES]
    xchg eax,ecx
    shl eax,cl                  ; reduced << delta_q_res
    add eax,[r12+ST_CURQ]
    cmp eax,1
    jge .dqhi
    mov eax,1                   ; Clip3(1,255,...)
.dqhi:
    cmp eax,255
    jle .dqstore
    mov eax,255
.dqstore:
    mov [r12+ST_CURQ],eax
.dlf:
    ; ---- read_delta_lf ----
    cmp dword [r12+ST_DLF_PRESENT],0
    je .trace
    mov dword [rbp-12],1        ; frameLfCount
    cmp dword [r12+ST_DLF_MULTI],0
    je .dlfloop_init
    mov dword [rbp-12],4        ; FRAME_LF_COUNT
    cmp dword [r12+ST_MONO],0
    je .dlfloop_init
    mov dword [rbp-12],2        ; mono : FRAME_LF_COUNT - 2
.dlfloop_init:
    mov dword [rbp-8],0         ; i
.dlfloop:
    mov eax,[rbp-8]
    cmp eax,[rbp-12]
    jae .trace
    cmp dword [r12+ST_DLF_MULTI],0
    jne .dlfmulti
    A3SYM A3_CDFOFF_DELTALF,0,5
    jmp .dlfsym
.dlfmulti:
    mov ebx,[rbp-8]
    A3SYM A3_CDFOFF_DELTALFM,ebx,5  ; DeltaLFMultiCdf[i]
.dlfsym:
    mov [rbp-4],eax             ; delta_lf_abs
    cmp eax,3                   ; DELTA_LF_SMALL
    jne .dlfabs
    mov ecx,3
    call A3Lit                  ; delta_lf_rem_bits L(3)
    inc eax                     ; n = rem + 1
    mov ebx,eax
    mov ecx,eax
    call A3Lit                  ; delta_lf_abs_bits L(n)
    mov ecx,ebx
    mov edx,1
    shl edx,cl
    add eax,edx
    inc eax
    mov [rbp-4],eax
.dlfabs:
    cmp dword [rbp-4],0
    je .dlfnext
    mov ecx,1
    call A3Lit                  ; delta_lf_sign_bit L(1)
    mov ecx,[rbp-4]
    test eax,eax
    jz .dlfpos
    neg ecx
.dlfpos:                        ; ecx = reducedDeltaLfLevel
    mov eax,[r12+ST_DLF_RES]
    xchg eax,ecx
    shl eax,cl                  ; reduced << delta_lf_res
    mov ecx,[rbp-8]
    add eax,[r12+ST_DELTA_LF+rcx*4]
    cmp eax,-63
    jge .dlfhi
    mov eax,-63                 ; Clip3(-MAX_LOOP_FILTER, +MAX, ...)
.dlfhi:
    cmp eax,63
    jle .dlfstore
    mov eax,63
.dlfstore:
    mov ecx,[rbp-8]
    mov [r12+ST_DELTA_LF+rcx*4],eax
.dlfnext:
    inc dword [rbp-8]
    jmp .dlfloop
.trace:
    mov edi,16                  ; trace type16 : deltas du superbloc
    mov esi,[r12+ST_SB_R]
    mov edx,[r12+ST_SB_C]
    mov ecx,[r12+ST_CURQ]
    mov r8d,[r12+ST_DELTA_LF]
    mov r9d,[r12+ST_DELTA_LF+4]
    mov r10d,[r12+ST_DELTA_LF+8]
    mov r11d,[r12+ST_DELTA_LF+12]
    call A3Trace8
.clear:
    mov dword [r12+ST_READDELTAS],0
    add rsp,32
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

; A3Ns(edi=n) -> eax NS(n) arithmetique (spec 4.10.6 : w=FloorLog2(n)+1,
; m=(1<<w)-n, v=L(w-1), v<m ? v : (v<<1)-m+L(1)). Preserve rbx/rbp/r12-r15.
A3Ns:
    push rbx
    push r13
    mov ebx,edi                 ; n
    bsr eax,edi                 ; FloorLog2(n), n >= 1
    lea r13d,[rax+1]            ; w
    mov ecx,r13d
    mov eax,1
    shl eax,cl
    sub eax,ebx                 ; m
    mov ebx,eax                 ; m
    lea ecx,[r13-1]
    call A3Lit                  ; v = L(w-1)
    cmp eax,ebx
    jb .done                    ; v < m
    lea r13d,[rax*2]
    sub r13d,ebx                ; (v<<1) - m
    mov ecx,1
    call A3Lit                  ; extra_bit L(1)
    add eax,r13d
.done:
    pop r13
    pop rbx
    ret

; A3SubexpBool(edi=numSyms, esi=k) -> eax decode_subexp_bool (5.11.58).
; Preserve rbx/rbp/r12-r15. Locaux : -4 numSyms, -8 k, -12 i, -16 mk
A3SubexpBool:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,32
    mov [rbp-4],edi
    mov [rbp-8],esi
    mov dword [rbp-12],0        ; i
    mov dword [rbp-16],0        ; mk
.loop:
    mov eax,[rbp-8]             ; b2 = k si i=0
    cmp dword [rbp-12],0
    je .b2
    add eax,[rbp-12]
    dec eax                     ; b2 = k + i - 1
.b2:
    mov ebx,eax                 ; b2
    mov ecx,eax
    mov eax,1
    shl eax,cl                  ; a = 1 << b2
    mov r13d,eax                ; a
    lea eax,[rax*2+rax]         ; 3*a
    add eax,[rbp-16]            ; mk + 3*a
    cmp [rbp-4],eax
    ja .more                    ; numSyms > mk+3a : branche more
    mov edi,[rbp-4]
    sub edi,[rbp-16]            ; NS(numSyms - mk)
    call A3Ns
    add eax,[rbp-16]
    jmp .done
.more:
    mov ecx,1
    call A3Lit                  ; subexp_more_bools L(1)
    test eax,eax
    jz .bits
    inc dword [rbp-12]          ; i++
    add [rbp-16],r13d          ; mk += a
    jmp .loop
.bits:
    mov ecx,ebx
    call A3Lit                  ; subexp_bools L(b2)
    add eax,[rbp-16]
.done:
    add rsp,32
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

; A3InvRecenter(edi=r, esi=v) -> eax inverse_recenter (spec 5.9.29).
; Preserve tout sauf rax/rcx.
A3InvRecenter:
    lea eax,[rdi*2]
    cmp esi,eax
    ja .v                       ; v > 2*r : retour v
    test esi,1
    jz .even
    lea eax,[rsi+1]
    shr eax,1
    mov ecx,eax
    mov eax,edi
    sub eax,ecx                 ; r - ((v+1)>>1)
    ret
.even:
    mov eax,esi
    shr eax,1
    add eax,edi                 ; r + (v>>1)
    ret
.v:
    mov eax,esi
    ret

; A3SignedSubexpRef(edi=low, esi=high, edx=k, ecx=ref) -> eax
; decode_signed_subexp_with_ref_bool (spec 5.11.58).
; Preserve rbx/rbp/r12-r15. Locaux : -4 low, -8 mx, -12 r
A3SignedSubexpRef:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,32
    mov [rbp-4],edi             ; low
    mov eax,esi
    sub eax,edi
    mov [rbp-8],eax             ; mx = high - low
    mov eax,ecx
    sub eax,edi
    mov [rbp-12],eax            ; r = ref - low
    mov edi,[rbp-8]
    mov esi,edx                 ; k
    call A3SubexpBool           ; v
    mov ebx,eax                 ; v
    mov eax,[rbp-12]
    lea eax,[rax*2]
    cmp eax,[rbp-8]
    ja .flip                    ; (r<<1) > mx
    mov edi,[rbp-12]
    mov esi,ebx
    call A3InvRecenter
    add eax,[rbp-4]
    jmp .done
.flip:
    mov edi,[rbp-8]
    dec edi
    sub edi,[rbp-12]            ; mx - 1 - r
    mov esi,ebx
    call A3InvRecenter
    mov ecx,eax
    mov eax,[rbp-8]
    dec eax
    sub eax,ecx                 ; mx - 1 - inverse_recenter(...)
    add eax,[rbp-4]
.done:
    add rsp,32
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

; A3ReadLrUnit(edi=plane, esi=unitRow, edx=unitCol) : read_lr_unit
; (spec 5.11.58). Preserve rbx/rbp/r12-r15.
; Locaux : -4 plane, -8 ur, -12 uc, -16 rtype, -20 pass/i, -24 j,
;          -32 unit q, -36 set
A3ReadLrUnit:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,48
    mov [rbp-4],edi
    mov [rbp-8],esi
    mov [rbp-12],edx
    mov eax,[r12+ST_LR_UOFF+rdi*4]
    mov ecx,esi
    imul ecx,[r12+ST_LR_UCOLS+rdi*4]
    add eax,ecx
    add eax,edx
    shl rax,5                   ; * 32 o
    add rax,[r12+ST_LR_UNITS]
    mov [rbp-32],rax            ; unit
    mov rdi,rax                 ; zero unite (defaut NONE)
    mov ecx,32
    call A3Zero
    mov rax,[rbp-32]
    mov dword [rax+4],-1        ; sgr_set = -1 sauf SGRPROJ
    mov eax,[rbp-4]
    mov eax,[r12+ST_LR_FTYPE+rax*4]
    cmp eax,1
    je .wiener_frame
    cmp eax,2
    je .sgr_frame
    ; SWITCHABLE (3) : restoration_type S() 0/1/2
    A3SYM A3_CDFOFF_RESTYPE,0,4
    mov [rbp-16],eax
    jmp .rtype
.wiener_frame:
    A3SYM A3_CDFOFF_USEWIENER,0,3
    mov [rbp-16],eax            ; use_wiener ? WIENER(1) : NONE(0)
    jmp .rtype
.sgr_frame:
    A3SYM A3_CDFOFF_USESGR,0,3
    lea eax,[rax*2]
    mov [rbp-16],eax            ; use_sgrproj ? SGRPROJ(2) : NONE(0)
.rtype:
    mov rax,[rbp-32]
    mov ecx,[rbp-16]
    mov [rax],ecx               ; LrType[plane][ur][uc]
    cmp ecx,1
    je .wiener
    cmp ecx,2
    je .sgr
    jmp .trace
.wiener:
    mov dword [rbp-20],0        ; pass
.wpass:
    cmp dword [rbp-20],2
    jae .trace
    xor ebx,ebx                 ; firstCoeff = 0 (luma)
    cmp dword [rbp-4],0
    je .wj_init
    mov ebx,1                   ; chroma : coeff[0]=0 non lu
.wj_init:
    mov [rbp-24],ebx            ; j
.wj:
    cmp dword [rbp-24],3
    jae .wpass_next
    mov ecx,[rbp-24]
    lea rax,[A3_LR_WMIN]
    movsx edi,byte [rax+rcx]    ; low = Wiener_Taps_Min[j]
    lea rax,[A3_LR_WMAX]
    movsx esi,byte [rax+rcx]
    inc esi                     ; high = Wiener_Taps_Max[j] + 1
    lea rax,[A3_LR_WK]
    movzx edx,byte [rax+rcx]    ; k = Wiener_Taps_K[j]
    mov eax,[rbp-4]
    lea eax,[rax*2]
    add eax,[rbp-20]
    lea eax,[rax*2+rax]
    add eax,[rbp-24]            ; (plane*2+pass)*3+j
    mov ecx,[r12+ST_LR_REFW+rax*4]  ; RefLrWiener[plane][pass][j]
    mov r13d,eax                ; index ref
    call A3SignedSubexpRef
    mov [r12+ST_LR_REFW+r13*4],eax  ; reference mise a jour
    mov rcx,[rbp-32]
    mov edx,[rbp-20]
    lea edx,[rdx*2+rdx]
    add edx,[rbp-24]
    mov [rcx+rdx+16],al         ; LrWiener octet signe
    inc dword [rbp-24]
    jmp .wj
.wpass_next:
    inc dword [rbp-20]
    jmp .wpass
.sgr:
    mov ecx,4
    call A3Lit                  ; lr_sgr_set L(SGRPROJ_PARAMS_BITS=4)
    mov [rbp-36],eax
    mov rcx,[rbp-32]
    mov [rcx+4],eax
    mov dword [rbp-20],0        ; i
.sgr_i:
    cmp dword [rbp-20],2
    jae .trace
    mov eax,[rbp-36]
    shl eax,2
    mov ecx,[rbp-20]
    lea ecx,[rcx*2]
    add eax,ecx
    lea rcx,[A3_LR_SGRPARAMS]
    movzx eax,byte [rcx+rax]    ; radius = Sgr_Params[set][i*2]
    test eax,eax
    jz .sgr_zero
    mov ecx,[rbp-20]
    lea rax,[A3_LR_XQDMIN]
    movsx edi,byte [rax+rcx]    ; min
    lea rax,[A3_LR_XQDMAX]
    movsx esi,byte [rax+rcx]
    inc esi                     ; max + 1
    mov edx,4                   ; SGRPROJ_PRJ_SUBEXP_K
    mov eax,[rbp-4]
    lea eax,[rax*2]
    add eax,[rbp-20]
    mov ecx,[r12+ST_LR_REFSGR+rax*4] ; RefSgrXqd[plane][i]
    mov r13d,eax
    call A3SignedSubexpRef
    jmp .sgr_store
.sgr_zero:
    xor eax,eax                 ; v = 0 si radius == 0
    cmp dword [rbp-20],1
    jne .sgr_store
    mov ecx,[rbp-4]
    lea ecx,[rcx*2]
    mov eax,128                 ; (1 << SGRPROJ_PRJ_BITS)
    sub eax,[r12+ST_LR_REFSGR+rcx*4] ; - RefSgrXqd[plane][0] (a jour)
    cmp eax,-32                 ; Clip3(Sgrproj_Xqd_Min[1], Max[1], .)
    jge .sgr_zhi
    mov eax,-32
.sgr_zhi:
    cmp eax,95
    jle .sgr_store
    mov eax,95
.sgr_store:
    mov ecx,[rbp-4]
    lea ecx,[rcx*2]
    add ecx,[rbp-20]
    mov [r12+ST_LR_REFSGR+rcx*4],eax ; RefSgrXqd[plane][i] = v
    mov rcx,[rbp-32]
    mov edx,[rbp-20]
    mov [rcx+rdx*4+8],eax       ; LrSgrXqd[plane][ur][uc][i]
    inc dword [rbp-20]
    jmp .sgr_i
.trace:
    mov rax,[rbp-32]
    mov r10d,[rax+16]           ; wiener v0|v1|v2|h0 octets
    mov r11d,[rax+20]           ; h1|h2 + padding (remplace xqd ci-dessous)
    and r11d,0xFFFF
    mov ecx,[rax+8]             ; xqd0
    and ecx,0xFF
    shl ecx,16
    or r11d,ecx
    mov ecx,[rax+12]            ; xqd1
    and ecx,0xFF
    shl ecx,24
    or r11d,ecx
    mov edi,13                  ; trace type13 unite LR
    mov esi,[rbp-4]
    mov edx,[rbp-8]
    mov ecx,[rbp-12]
    mov r8d,[rbp-16]
    mov rax,[rbp-32]
    mov r9d,[rax+4]             ; sgr_set ou -1
    call A3Trace8
    add rsp,48
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

; A3ReadLr(edi=r, esi=c) : read_lr(r,c,sbSize) spec 5.11.57,
; sans superres (refuse) ni intrabc (refuse). Preserve rbx/rbp/r12-r15.
; v51 fusion : subX/subY separes (422/444), sbSize 64 ou 128.
; Locaux : -4 r, -8 c, -12 plane, -16 subX, -20 unitSize,
;          -24 urStart, -28 urEnd, -32 ucStart, -36 ucEnd, -40 ur, -44 uc,
;          -48 subY
A3ReadLr:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,64
    mov [rbp-4],edi
    mov [rbp-8],esi
    mov dword [rbp-12],0        ; plane
.plane:
    mov eax,1
    cmp dword [r12+ST_MONO],0
    jne .nplanes
    mov eax,3
.nplanes:
    cmp [rbp-12],eax
    jae .done
    mov eax,[rbp-12]
    cmp dword [r12+ST_LR_FTYPE+rax*4],0
    je .nextplane               ; RESTORE_NONE : rien lu pour ce plan
    xor eax,eax
    xor edx,edx
    cmp dword [rbp-12],0
    je .sub
    mov eax,[r12+ST_SUBX]       ; subX chroma (v51 fusion)
    mov edx,[r12+ST_SUBY]       ; subY chroma
.sub:
    mov [rbp-16],eax
    mov [rbp-48],edx
    mov eax,[rbp-12]
    mov eax,[r12+ST_LR_USIZE+rax*4]
    mov [rbp-20],eax            ; unitSize
    ; unitRowStart = ceil(r * (4>>subY) / unitSize)
    mov eax,[rbp-4]
    mov ecx,2
    sub ecx,[rbp-48]
    shl eax,cl                  ; r * (MI_SIZE>>subY)
    add eax,[rbp-20]
    dec eax
    xor edx,edx
    div dword [rbp-20]
    mov [rbp-24],eax
    ; unitRowEnd = Min(unitRows, ceil((r+sbMi) * (4>>subY) / unitSize))
    mov eax,[rbp-4]
    add eax,[r12+ST_SB_MI]      ; sbSize en MI (v51 fusion SB128)
    mov ecx,2
    sub ecx,[rbp-48]
    shl eax,cl
    add eax,[rbp-20]
    dec eax
    xor edx,edx
    div dword [rbp-20]
    mov ecx,[rbp-12]
    cmp eax,[r12+ST_LR_UROWS+rcx*4]
    jbe .urend
    mov eax,[r12+ST_LR_UROWS+rcx*4]
.urend:
    mov [rbp-28],eax
    ; unitColStart/End idem avec c (pas de superres)
    mov eax,[rbp-8]
    mov ecx,2
    sub ecx,[rbp-16]
    shl eax,cl
    add eax,[rbp-20]
    dec eax
    xor edx,edx
    div dword [rbp-20]
    mov [rbp-32],eax
    mov eax,[rbp-8]
    add eax,[r12+ST_SB_MI]
    mov ecx,2
    sub ecx,[rbp-16]
    shl eax,cl
    add eax,[rbp-20]
    dec eax
    xor edx,edx
    div dword [rbp-20]
    mov ecx,[rbp-12]
    cmp eax,[r12+ST_LR_UCOLS+rcx*4]
    jbe .ucend
    mov eax,[r12+ST_LR_UCOLS+rcx*4]
.ucend:
    mov [rbp-36],eax
    mov eax,[rbp-24]
    mov [rbp-40],eax            ; ur
.urloop:
    mov eax,[rbp-40]
    cmp eax,[rbp-28]
    jae .nextplane
    mov eax,[rbp-32]
    mov [rbp-44],eax            ; uc
.ucloop:
    mov eax,[rbp-44]
    cmp eax,[rbp-36]
    jae .urnext
    mov edi,[rbp-12]
    mov esi,[rbp-40]
    mov edx,[rbp-44]
    call A3ReadLrUnit
    inc dword [rbp-44]
    jmp .ucloop
.urnext:
    inc dword [rbp-40]
    jmp .urloop
.nextplane:
    inc dword [rbp-12]
    jmp .plane
.done:
    add rsp,64
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

section .rdata
; Wiener_Taps_Min/Max/K (spec 5.11.58), Sgrproj_Xqd_Min/Max
A3_LR_WMIN: db -5,-23,-17
A3_LR_WMAX: db 10,8,46
A3_LR_WK:   db 1,2,3
A3_LR_XQDMIN: db -96,-32
A3_LR_XQDMAX: db 31,95
; Sgr_Params[16][4] (spec 7.17.3) : {r0,eps0,r1,eps1}
A3_LR_SGRPARAMS:
    db 2,12,1,4,  2,15,1,6,  2,18,1,8,  2,21,1,9
    db 2,24,1,10, 2,29,1,11, 2,36,1,12, 2,45,1,13
    db 2,56,1,14, 2,68,1,15, 0,0,1,5,   0,0,1,8
    db 0,0,1,11,  0,0,1,14,  2,30,0,0,  2,75,0,0
section .text

; A3LrPtrs(edi=plane) -> rax=plan destination (LrFrame), rcx=CurrFrame
; (copie pre-CDEF), rdx=CdefFrame (copie post-CDEF), r8d=stride.
; Preserve tout sauf rax/rcx/rdx/r8.
A3LrPtrs:
    test edi,edi
    jnz .chroma
    mov rax,[r12+ST_PLANE0]
    mov rcx,[r12+ST_CDEF_SRC0]
    mov rdx,[r12+ST_LR_CDEF0]
    mov r8d,[r12+ST_STRIDE0]
    ret
.chroma:
    cmp edi,1
    jne .v
    mov rax,[r12+ST_PLANE1]
    mov rcx,[r12+ST_CDEF_SRC1]
    mov rdx,[r12+ST_LR_CDEF1]
    mov r8d,[r12+ST_STRIDE1]
    ret
.v:
    mov rax,[r12+ST_PLANE2]
    mov rcx,[r12+ST_CDEF_SRC2]
    mov rdx,[r12+ST_LR_CDEF2]
    mov r8d,[r12+ST_STRIDE1]
    ret

; A3LrGetSrc(edi=x, esi=y) -> eax echantillon source du rectangle
; courant (get_source_sample spec 7.17.6). Preserve rbx/rbp/r12-r15
; et r13/r14/r15 ; clobber rax/rcx/rdx/r8-r11.
A3LrGetSrc:
    cmp edi,0
    jge .xhi
    xor edi,edi                 ; x = Clip3(0, PlaneEndX, x)
.xhi:
    cmp edi,[r12+ST_LR_ENDX]
    jle .ylo
    mov edi,[r12+ST_LR_ENDX]
.ylo:
    cmp esi,0
    jge .yhi
    xor esi,esi                 ; y = Clip3(0, PlaneEndY, y)
.yhi:
    cmp esi,[r12+ST_LR_ENDY]
    jle .stripe
    mov esi,[r12+ST_LR_ENDY]
.stripe:
    push rdi
    push rsi
    mov edi,[r12+ST_LR_PLANE]
    call A3LrPtrs               ; rcx=curr, rdx=cdef, r8d=stride
    pop rsi
    pop rdi
    cmp esi,[r12+ST_LR_SSTART]
    jl .above
    cmp esi,[r12+ST_LR_SEND]
    jg .below
    mov rax,rdx                 ; dans la stripe : CdefFrame
    jmp .load
.above:
    mov eax,[r12+ST_LR_SSTART]
    sub eax,2
    cmp esi,eax
    jge .curr
    mov esi,eax                 ; y = Max(StripeStartY-2, y)
    jmp .curr
.below:
    mov eax,[r12+ST_LR_SEND]
    add eax,2
    cmp esi,eax
    jle .curr
    mov esi,eax                 ; y = Min(StripeEndY+2, y)
.curr:
    mov rax,rcx                 ; hors stripe : CurrFrame
.load:
    mov ecx,esi
    imul ecx,r8d
    add ecx,edi
    movzx eax,word [rax+rcx*2]  ; echantillon uint16 natif (v51 fusion)
    ret

; A3LrRect : filtre le rectangle courant (ST_LR_*) selon le type de
; l'unite (ST_LR_UNITPTR). Fenetre source construite via
; get_source_sample. Preserve rbx/rbp/r12-r15.
; Locaux : -4 winW, -8 wy, -12 wx, -16 r/i, -20 c/j, -24 t,
;          -32 dst q, -40 stride, -96 hfilter[7], -68 vfilter[7],
;          -100 offset, -104 limit-offset, -108 InterRound0,
;          -112 InterRound1 (v51 fusion profondeur)
A3LrRect:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,128
    mov edi,17                  ; trace type17 rectangle filtre
    mov esi,[r12+ST_LR_PLANE]
    mov edx,[r12+ST_LR_X]
    mov ecx,[r12+ST_LR_Y]
    mov r8d,[r12+ST_LR_W]
    mov r9d,[r12+ST_LR_H]
    mov r10d,[r12+ST_LR_RTYPE]
    mov r11d,[r12+ST_LR_UROW]
    shl r11d,16
    or r11d,[r12+ST_LR_UCOL]
    call A3Trace8
    mov eax,[r12+ST_LR_W]
    add eax,6
    mov [rbp-4],eax             ; winW = w + 6
    mov edi,[r12+ST_LR_PLANE]
    call A3LrPtrs
    mov [rbp-32],rax            ; dst
    mov [rbp-40],r8d            ; stride
    ; ---- fenetre source (h+6) x (w+6), offset (-3,-3) ----
    mov dword [rbp-8],0         ; wy
.win_y:
    mov eax,[r12+ST_LR_H]
    add eax,6
    cmp [rbp-8],eax
    jae .win_done
    mov dword [rbp-12],0        ; wx
.win_x:
    mov eax,[r12+ST_LR_W]
    add eax,6
    cmp [rbp-12],eax
    jae .win_ynext
    mov edi,[r12+ST_LR_X]
    add edi,[rbp-12]
    sub edi,3
    mov esi,[r12+ST_LR_Y]
    add esi,[rbp-8]
    sub esi,3
    call A3LrGetSrc
    mov rcx,[r12+ST_LR_TMP]
    mov edx,[rbp-8]
    imul edx,[rbp-4]
    add edx,[rbp-12]
    mov [rcx+rdx*2+LR_TMP_WIN],ax ; fenetre uint16 (v51 fusion)
    inc dword [rbp-12]
    jmp .win_x
.win_ynext:
    inc dword [rbp-8]
    jmp .win_y
.win_done:
    cmp dword [r12+ST_LR_RTYPE],1
    je .wiener
    call A3LrSgr                ; SGRPROJ (2)
    jmp .done
.wiener:
    ; arrondis/clip spec 7.17.4 + 7.11.3.2 (v51 fusion) :
    ; InterRound0=3, InterRound1=11 ; 12 bits : 5 et 9.
    ; offset=1<<(BitDepth+FILTER_BITS-InterRound0-1),
    ; limit=(1<<(BitDepth+1+FILTER_BITS-InterRound0))-1.
    mov dword [rbp-108],3
    mov dword [rbp-112],11
    cmp dword [r12+ST_DEPTH],12
    jne .wround
    mov dword [rbp-108],5
    mov dword [rbp-112],9
.wround:
    mov ecx,[r12+ST_DEPTH]
    add ecx,6
    sub ecx,[rbp-108]           ; BitDepth+7-InterRound0-1
    mov eax,1
    shl eax,cl
    mov [rbp-100],eax           ; offset
    add ecx,2                   ; exposant limit = offset+2
    mov eax,1
    shl eax,cl
    dec eax                     ; limit
    sub eax,[rbp-100]
    mov [rbp-104],eax           ; limit-offset
    ; filtres : pass 0 = vertical, pass 1 = horizontal (7.17.4 :
    ; hfilter = LrWiener[1], vfilter = LrWiener[0], centre 128)
    mov rax,[r12+ST_LR_UNITPTR]
    mov dword [rbp-96+12],128   ; hfilter[3]
    mov dword [rbp-68+12],128   ; vfilter[3]
    xor ecx,ecx                 ; i = 0..2
.wfilt:
    cmp ecx,3
    jae .wfilt_done
    movsx edx,byte [rax+rcx+19] ; hcoeff[i] = wiener[1][i]
    mov [rbp-96+rcx*4],edx
    mov r8d,6
    sub r8d,ecx
    mov [rbp-96+r8*4],edx
    lea edx,[rdx*2]
    sub [rbp-96+12],edx
    movsx edx,byte [rax+rcx+16] ; vcoeff[i] = wiener[0][i]
    mov [rbp-68+rcx*4],edx
    mov [rbp-68+r8*4],edx
    lea edx,[rdx*2]
    sub [rbp-68+12],edx
    inc ecx
    jmp .wfilt
.wfilt_done:
    ; ---- passe horizontale : intermediate[r][c], r < h+6 ----
    mov dword [rbp-16],0        ; r
.wh_r:
    mov eax,[r12+ST_LR_H]
    add eax,6
    cmp [rbp-16],eax
    jae .wh_done
    mov dword [rbp-20],0        ; c
.wh_c:
    mov eax,[r12+ST_LR_W]
    cmp [rbp-20],eax
    jae .wh_rnext
    xor ebx,ebx                 ; s (64 bits)
    mov dword [rbp-24],0        ; t
.wh_t:
    cmp dword [rbp-24],7
    jae .wh_store
    mov rcx,[r12+ST_LR_TMP]
    mov eax,[rbp-16]
    imul eax,[rbp-4]
    add eax,[rbp-20]
    add eax,[rbp-24]            ; win[r][c+t]
    movzx eax,word [rcx+rax*2+LR_TMP_WIN]
    mov ecx,[rbp-24]
    imul eax,[rbp-96+rcx*4]     ; hfilter[t] * sample
    movsxd rax,eax
    add rbx,rax
    inc dword [rbp-24]
    jmp .wh_t
.wh_store:
    mov ecx,[rbp-108]
    dec ecx
    mov edx,1
    shl edx,cl                  ; 1 << (InterRound0-1)
    lea rax,[rbx+rdx]
    mov ecx,[rbp-108]
    sar rax,cl                  ; Round2(s, InterRound0)
    mov edx,[rbp-100]
    neg edx                     ; -offset
    movsxd rdx,edx
    cmp rax,rdx
    jge .wh_hi
    mov rax,rdx                 ; Clip3(-offset, limit-offset, .)
.wh_hi:
    movsxd rdx,dword [rbp-104]  ; limit-offset (signe, 64 bits)
    cmp rax,rdx
    jle .wh_put
    mov rax,rdx
.wh_put:
    mov rcx,[r12+ST_LR_TMP]
    mov edx,[rbp-16]
    imul edx,[r12+ST_LR_W]
    add edx,[rbp-20]
    mov [rcx+rdx*4+LR_TMP_INTER],eax
    inc dword [rbp-20]
    jmp .wh_c
.wh_rnext:
    inc dword [rbp-16]
    jmp .wh_r
.wh_done:
    ; ---- passe verticale : sortie ----
    mov dword [rbp-16],0        ; r
.wv_r:
    mov eax,[r12+ST_LR_H]
    cmp [rbp-16],eax
    jae .done
    mov dword [rbp-20],0        ; c
.wv_c:
    mov eax,[r12+ST_LR_W]
    cmp [rbp-20],eax
    jae .wv_rnext
    xor ebx,ebx                 ; s
    mov dword [rbp-24],0        ; t
.wv_t:
    cmp dword [rbp-24],7
    jae .wv_store
    mov rcx,[r12+ST_LR_TMP]
    mov eax,[rbp-16]
    add eax,[rbp-24]
    imul eax,[r12+ST_LR_W]
    add eax,[rbp-20]            ; intermediate[r+t][c]
    mov eax,[rcx+rax*4+LR_TMP_INTER]
    mov ecx,[rbp-24]
    imul eax,[rbp-68+rcx*4]     ; vfilter[t] * intermediate
    movsxd rax,eax
    add rbx,rax
    inc dword [rbp-24]
    jmp .wv_t
.wv_store:
    mov ecx,[rbp-112]
    dec ecx
    mov edx,1
    shl edx,cl                  ; 1 << (InterRound1-1)
    lea rax,[rbx+rdx]
    mov ecx,[rbp-112]
    sar rax,cl                  ; Round2(s, InterRound1)
    cmp rax,0
    jge .wv_hi
    xor eax,eax                 ; Clip1
.wv_hi:
    cmp eax,[r12+ST_CLIPMAX]
    jle .wv_put
    mov eax,[r12+ST_CLIPMAX]
.wv_put:
    mov rcx,[rbp-32]            ; dst
    mov edx,[r12+ST_LR_Y]
    add edx,[rbp-16]
    imul edx,[rbp-40]
    add edx,[r12+ST_LR_X]
    add edx,[rbp-20]
    mov [rcx+rdx*2],ax          ; uint16 natif (v51 fusion)
    inc dword [rbp-20]
    jmp .wv_c
.wv_rnext:
    inc dword [rbp-16]
    jmp .wv_r
.done:
    add rsp,128
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

; A3LrBox(edi=pass, rsi=Fptr) : box filter self-guided (spec 7.17.2)
; du rectangle courant, F[i*w+j] en sortie. A/B centres i=-1..h,
; j=-1..w via la fenetre source ; F utilise CdefFrame direct.
; Preserve rbx/rbp/r12-r15.
; Locaux : -4 pass, -8 r, -12 eps, -16 n, -20 s_param, -24 oneOverN,
;          -28 i, -32 j, -36 dy, -40 dx, -48 F q, -56 cdef q,
;          -60 stride, -64 asum, -68 bsum, -72 a2, -76 shift
A3LrBox:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,96
    mov [rbp-4],edi
    mov [rbp-48],rsi
    mov rax,[r12+ST_LR_UNITPTR]
    mov eax,[rax+4]             ; sgr_set
    shl eax,2
    mov ecx,edi
    lea ecx,[rcx*2]
    add eax,ecx
    lea rcx,[A3_LR_SGRPARAMS]
    movzx edx,byte [rcx+rax]    ; r = Sgr_Params[set][pass*2]
    mov [rbp-8],edx
    movzx edx,byte [rcx+rax+1]  ; eps
    mov [rbp-12],edx
    mov eax,[rbp-8]
    lea eax,[rax*2+1]
    imul eax,eax
    mov [rbp-16],eax            ; n = (2r+1)^2
    imul eax,[rbp-16]
    imul eax,[rbp-12]           ; n2e = n*n*eps
    mov ecx,eax
    mov eax,1
    shl eax,20                  ; 1 << SGRPROJ_MTABLE_BITS
    mov edx,ecx
    shr edx,1
    add eax,edx
    xor edx,edx
    div ecx
    mov [rbp-20],eax            ; s = ((1<<20) + n2e/2) / n2e
    mov eax,1
    shl eax,12                  ; 1 << SGRPROJ_RECIP_BITS
    mov ecx,[rbp-16]
    mov edx,ecx
    shr edx,1
    add eax,edx
    xor edx,edx
    div ecx
    mov [rbp-24],eax            ; oneOverN
    mov edi,[r12+ST_LR_PLANE]
    call A3LrPtrs
    mov [rbp-56],rdx            ; CdefFrame
    mov [rbp-60],r8d            ; stride
    ; ---- A/B ----
    mov dword [rbp-28],-1       ; i
.ab_i:
    mov eax,[r12+ST_LR_H]
    cmp [rbp-28],eax
    jg .ab_done
    mov dword [rbp-32],-1       ; j
.ab_j:
    mov eax,[r12+ST_LR_W]
    cmp [rbp-32],eax
    jg .ab_inext
    mov dword [rbp-64],0        ; a = somme c*c
    mov dword [rbp-68],0        ; b = somme c
    mov eax,[rbp-8]
    neg eax
    mov [rbp-36],eax            ; dy = -r
.ab_dy:
    mov eax,[rbp-8]
    cmp [rbp-36],eax
    jg .ab_calc
    mov eax,[rbp-8]
    neg eax
    mov [rbp-40],eax            ; dx = -r
.ab_dx:
    mov eax,[rbp-8]
    cmp [rbp-40],eax
    jg .ab_dynext
    ; c = win[i+dy+3][j+dx+3] (get_source_sample via fenetre)
    mov eax,[r12+ST_LR_W]
    add eax,6                   ; winW
    mov ecx,[rbp-28]
    add ecx,[rbp-36]
    add ecx,3
    imul ecx,eax
    add ecx,[rbp-32]
    add ecx,[rbp-40]
    add ecx,3
    mov rdx,[r12+ST_LR_TMP]
    movzx eax,word [rdx+rcx*2+LR_TMP_WIN]
    add [rbp-68],eax            ; b += c
    imul eax,eax
    add [rbp-64],eax            ; a += c*c
    inc dword [rbp-40]
    jmp .ab_dx
.ab_dynext:
    inc dword [rbp-36]
    jmp .ab_dy
.ab_calc:
    ; p = Max(0, a*n - d*d) spec 7.17.3 (v51 fusion) :
    ; a = Round2(a, 2*(BitDepth-8)), d = Round2(b, BitDepth-8)
    ; (identite en 8 bits) ; z = Round2(p*s, 20)
    mov eax,[rbp-64]
    mov ecx,[r12+ST_COEFFSHIFT]
    lea ecx,[rcx*2]             ; 2*(BitDepth-8)
    test ecx,ecx
    jz .ab_aok
    mov edx,1
    shl edx,cl
    shr edx,1                   ; 1 << (2*shift-1)
    add eax,edx
    sar eax,cl
.ab_aok:
    imul eax,[rbp-16]           ; a*n
    mov ecx,[rbp-68]
    mov edx,[r12+ST_COEFFSHIFT]
    test edx,edx
    jz .ab_dok
    push rax
    mov eax,1
    mov ecx,edx
    dec ecx
    shl eax,cl                  ; 1 << (shift-1)
    add eax,[rbp-68]
    mov ecx,edx
    sar eax,cl                  ; d = Round2(b, BitDepth-8)
    mov ecx,eax
    pop rax
.ab_dok:
    imul ecx,ecx                ; d*d
    sub eax,ecx
    cmp eax,0
    jge .ab_p
    xor eax,eax
.ab_p:
    movsxd rax,eax
    mov ecx,[rbp-20]
    imul rax,rcx                ; p * s (64 bits)
    add rax,1<<19
    sar rax,20                  ; z
    cmp rax,255
    jae .ab_a256
    test rax,rax
    jz .ab_a1
    mov rcx,rax                 ; z
    shl rax,8
    mov rdx,rcx
    shr rdx,1
    add rax,rdx                 ; (z<<8) + z/2
    lea rcx,[rcx+1]
    xor edx,edx
    div rcx
    mov [rbp-72],eax            ; a2 = ((z<<8)+z/2)/(z+1)
    jmp .ab_b
.ab_a256:
    mov dword [rbp-72],256
    jmp .ab_b
.ab_a1:
    mov dword [rbp-72],1
.ab_b:
    ; B = Round2((256-a2)*b*oneOverN, RECIP_BITS=12), 64 bits
    ; (v51 fusion : deborde 32 bits en 12 bits)
    mov eax,256
    sub eax,[rbp-72]
    movsxd rax,eax
    mov ecx,[rbp-68]
    imul rax,rcx                ; (256-a2)*b
    mov ecx,[rbp-24]
    imul rax,rcx                ; * oneOverN
    add rax,1<<11
    sar rax,12
    mov ecx,[rbp-28]
    inc ecx
    mov edx,[r12+ST_LR_W]
    add edx,2
    imul ecx,edx
    add ecx,[rbp-32]
    inc ecx                     ; index (i+1)*(w+2)+(j+1)
    mov rdx,[r12+ST_LR_TMP]
    mov [rdx+rcx*4+LR_TMP_B],eax
    mov eax,[rbp-72]
    mov [rdx+rcx*4+LR_TMP_A],eax
    inc dword [rbp-32]
    jmp .ab_j
.ab_inext:
    inc dword [rbp-28]
    jmp .ab_i
.ab_done:
    ; ---- F ----
    mov dword [rbp-28],0        ; i
.f_i:
    mov eax,[r12+ST_LR_H]
    cmp [rbp-28],eax
    jae .done
    mov dword [rbp-76],5        ; shift = 5
    cmp dword [rbp-4],0
    jne .f_j_init
    test dword [rbp-28],1       ; pass 0, i impair (y0 pair : parite
    jz .f_j_init                ;  identique a l'echantillon spec)
    mov dword [rbp-76],4        ; shift = 4
.f_j_init:
    mov dword [rbp-32],0        ; j
.f_j:
    mov eax,[r12+ST_LR_W]
    cmp [rbp-32],eax
    jae .f_inext
    mov dword [rbp-64],0        ; a pondere
    mov dword [rbp-68],0        ; b pondere
    mov dword [rbp-36],-1       ; dy
.f_dy:
    cmp dword [rbp-36],1
    jg .f_calc
    mov dword [rbp-40],-1       ; dx
.f_dx:
    cmp dword [rbp-40],1
    jg .f_dynext
    cmp dword [rbp-4],0
    jne .f_w1
    mov eax,[rbp-28]
    add eax,[rbp-36]
    test eax,1                  ; (i+dy) impair ?
    jz .f_dxnext                ; poids 0
    mov eax,5
    cmp dword [rbp-40],0
    jne .f_w
    mov eax,6
    jmp .f_w
.f_w1:
    mov eax,4
    cmp dword [rbp-40],0
    je .f_w
    cmp dword [rbp-36],0
    je .f_w
    mov eax,3
.f_w:
    mov ebx,eax                 ; weight
    mov ecx,[rbp-28]
    add ecx,[rbp-36]
    inc ecx
    mov edx,[r12+ST_LR_W]
    add edx,2
    imul ecx,edx
    add ecx,[rbp-32]
    add ecx,[rbp-40]
    inc ecx                     ; index A/B
    mov rdx,[r12+ST_LR_TMP]
    mov eax,[rdx+rcx*4+LR_TMP_A]
    imul eax,ebx
    add [rbp-64],eax
    mov eax,[rdx+rcx*4+LR_TMP_B]
    imul eax,ebx
    add [rbp-68],eax
.f_dxnext:
    inc dword [rbp-40]
    jmp .f_dx
.f_dynext:
    inc dword [rbp-36]
    jmp .f_dy
.f_calc:
    ; v = a * CdefFrame[y+i][x+j] + b ; F = Round2(v, 8+shift-4)
    mov eax,[r12+ST_LR_Y]
    add eax,[rbp-28]
    imul eax,[rbp-60]
    add eax,[r12+ST_LR_X]
    add eax,[rbp-32]
    mov rcx,[rbp-56]
    movzx eax,word [rcx+rax*2]  ; CdefFrame uint16 (v51 fusion)
    imul eax,[rbp-64]
    add eax,[rbp-68]            ; v
    mov ecx,[rbp-76]
    add ecx,4                   ; 8 + shift - 4 = shift + 4
    mov edx,1
    shl edx,cl
    shr edx,1                   ; 1 << (n-1)
    add eax,edx
    sar eax,cl                  ; Round2(v, shift+4)
    mov rcx,[rbp-48]            ; Fptr
    mov edx,[rbp-28]
    imul edx,[r12+ST_LR_W]
    add edx,[rbp-32]
    mov [rcx+rdx*4],eax
    inc dword [rbp-32]
    jmp .f_j
.f_inext:
    inc dword [rbp-28]
    jmp .f_i
.done:
    add rsp,96
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

; A3LrSgr : projection self-guided (spec 7.17.3) du rectangle courant.
; Preserve rbx/rbp/r12-r15.
; Locaux : -4 r0, -8 r1, -12 i, -16 j, -24 dst q, -32 cdef q,
;          -36 stride, -40 w0, -44 w1, -48 w2
A3LrSgr:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,64
    mov rax,[r12+ST_LR_UNITPTR]
    mov eax,[rax+4]             ; sgr_set
    shl eax,2
    lea rcx,[A3_LR_SGRPARAMS]
    movzx edx,byte [rcx+rax]
    mov [rbp-4],edx             ; r0
    movzx edx,byte [rcx+rax+2]
    mov [rbp-8],edx             ; r1
    cmp dword [rbp-4],0
    je .box1
    xor edi,edi                 ; pass 0
    mov rsi,[r12+ST_LR_TMP]
    add rsi,LR_TMP_F0
    call A3LrBox
.box1:
    cmp dword [rbp-8],0
    je .proj
    mov edi,1                   ; pass 1
    mov rsi,[r12+ST_LR_TMP]
    add rsi,LR_TMP_F1
    call A3LrBox
.proj:
    mov edi,[r12+ST_LR_PLANE]
    call A3LrPtrs
    mov [rbp-24],rax            ; dst
    mov [rbp-32],rdx            ; CdefFrame
    mov [rbp-36],r8d            ; stride
    mov rax,[r12+ST_LR_UNITPTR]
    mov eax,[rax+8]
    mov [rbp-40],eax            ; w0 = xqd[0]
    mov rax,[r12+ST_LR_UNITPTR]
    mov eax,[rax+12]
    mov [rbp-44],eax            ; w1 = xqd[1]
    mov eax,128
    sub eax,[rbp-40]
    sub eax,[rbp-44]
    mov [rbp-48],eax            ; w2 = 128 - w0 - w1
    mov dword [rbp-12],0        ; i
.i:
    mov eax,[r12+ST_LR_H]
    cmp [rbp-12],eax
    jae .done
    mov dword [rbp-16],0        ; j
.j:
    mov eax,[r12+ST_LR_W]
    cmp [rbp-16],eax
    jae .inext
    mov eax,[r12+ST_LR_Y]
    add eax,[rbp-12]
    imul eax,[rbp-36]
    add eax,[r12+ST_LR_X]
    add eax,[rbp-16]
    mov rcx,[rbp-32]
    movzx eax,word [rcx+rax*2]  ; CdefFrame uint16 (v51 fusion)
    shl eax,4                   ; u = CdefFrame << RST_BITS
    mov ebx,eax                 ; u
    imul eax,[rbp-44]
    mov r13d,eax                ; v = w1 * u
    cmp dword [rbp-4],0
    je .u0
    mov rcx,[r12+ST_LR_TMP]
    mov eax,[rbp-12]
    imul eax,[r12+ST_LR_W]
    add eax,[rbp-16]
    mov eax,[rcx+rax*4+LR_TMP_F0]
    jmp .w0
.u0:
    mov eax,ebx
.w0:
    imul eax,[rbp-40]
    add r13d,eax                ; v += w0 * (r0 ? flt0 : u)
    cmp dword [rbp-8],0
    je .u1
    mov rcx,[r12+ST_LR_TMP]
    mov eax,[rbp-12]
    imul eax,[r12+ST_LR_W]
    add eax,[rbp-16]
    mov eax,[rcx+rax*4+LR_TMP_F1]
    jmp .w2
.u1:
    mov eax,ebx
.w2:
    imul eax,[rbp-48]
    add r13d,eax                ; v += w2 * (r1 ? flt1 : u)
    lea eax,[r13+1024]
    sar eax,11                  ; Round2(v, RST_BITS + PRJ_BITS)
    cmp eax,0
    jge .hi
    xor eax,eax                 ; Clip1
.hi:
    cmp eax,[r12+ST_CLIPMAX]
    jle .put
    mov eax,[r12+ST_CLIPMAX]
.put:
    mov rcx,[rbp-24]
    mov edx,[r12+ST_LR_Y]
    add edx,[rbp-12]
    imul edx,[rbp-36]
    add edx,[r12+ST_LR_X]
    add edx,[rbp-16]
    mov [rcx+rdx*2],ax          ; uint16 natif (v51 fusion)
    inc dword [rbp-16]
    jmp .j
.inext:
    inc dword [rbp-12]
    jmp .i
.done:
    add rsp,64
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

; A3LrCopyPlane(edi=plane, esi=kind) : copie pleine paddee plan ->
; kind 0 = ST_LR_CDEF*, kind 1 = ST_CDEF_SRC*. Preserve rbx/rbp/r12-r15.
A3LrCopyPlane:
    push rbx
    push r13
    push r14
    push r15
    push rdi
    push rsi
    mov ebx,esi
    call A3LrPtrs               ; rax=plan, rcx=curr, rdx=cdef, r8d=stride
    mov rsi,rax
    mov rdi,rdx
    test ebx,ebx
    jz .dst
    mov rdi,rcx
.dst:
    pop rcx                     ; kind (ignore)
    pop rcx                     ; plane
    test ecx,ecx
    jnz .chroma
    mov eax,[r12+ST_MI_ROWS]
    lea eax,[rax*4+64]
    jmp .size
.chroma:
    mov eax,[r12+ST_PHEIGHT1]   ; hauteur chroma reelle (v51 fusion)
.size:
    imul rax,r8
    lea rcx,[rax*2]             ; octets uint16 (v51 fusion)
    cld
    rep movsb
    pop r15
    pop r14
    pop r13
    pop rbx
    ret

; A3LrProcess : loop restoration 7.17 apres deblocking + CDEF.
; No-op si aucun plan restaure (UsesLr=0). Preserve rbx/rbp/r12-r15.
; Locaux : -4 plane, -8 subX, -12 planeW, -16 planeH, -20 unitSize,
;          -24 lumaY0, -28 segEnd, -32 y0, -36 y1, -40 ucol,
;          -44 x0, -48 x1, -52 cx, -56 unitRow, -60 subY (v51 fusion)
A3LrProcess:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,80
    mov eax,[r12+ST_LR_FTYPE]
    cmp dword [r12+ST_MONO],0
    jne .uses
    or eax,[r12+ST_LR_FTYPE+4]
    or eax,[r12+ST_LR_FTYPE+8]
.uses:
    test eax,eax
    jz .done                    ; UsesLr = 0 : LrFrame = CdefFrame
    ; copies : CdefFrame = plans post-CDEF ; si CDEF desactive,
    ; CurrFrame = CdefFrame (plans post-deblock) aussi.
    xor ebx,ebx                 ; plane
.copy:
    cmp ebx,3
    jae .copy_done
    mov edi,ebx
    xor esi,esi
    call A3LrCopyPlane          ; plan -> LR_CDEF
    cmp dword [r12+ST_CDEF_EN],0
    jne .copy_next
    mov edi,ebx
    mov esi,1
    call A3LrCopyPlane          ; plan -> CDEF_SRC (CurrFrame)
.copy_next:
    inc ebx
    jmp .copy
.copy_done:
    mov dword [rbp-4],0         ; plane
.plane:
    mov eax,1
    cmp dword [r12+ST_MONO],0
    jne .nplanes
    mov eax,3
.nplanes:
    cmp [rbp-4],eax
    jae .done
    mov eax,[rbp-4]
    cmp dword [r12+ST_LR_FTYPE+rax*4],0
    je .nextplane               ; plan NONE : deja CdefFrame
    xor eax,eax
    xor edx,edx
    cmp dword [rbp-4],0
    je .sub
    mov eax,[r12+ST_SUBX]       ; subX chroma (v51 fusion)
    mov edx,[r12+ST_SUBY]       ; subY chroma
.sub:
    mov [rbp-8],eax
    mov [rbp-60],edx
    mov eax,[r12+ST_W]
    cmp dword [rbp-8],0
    je .pw
    inc eax
    shr eax,1                   ; Round2(W, subX)
.pw:
    mov [rbp-12],eax            ; planeW
    mov eax,[r12+ST_H]
    cmp dword [rbp-60],0
    je .ph
    inc eax
    shr eax,1                   ; Round2(H, subY)
.ph:
    mov [rbp-16],eax            ; planeH
    mov eax,[rbp-4]
    mov eax,[r12+ST_LR_USIZE+rax*4]
    mov [rbp-20],eax            ; unitSize
    mov dword [rbp-24],0        ; lumaY0
.seg:
    mov eax,[rbp-24]
    cmp eax,[r12+ST_H]
    jae .nextplane
    mov eax,[rbp-24]
    test eax,eax
    jnz .seg64
    mov eax,56                  ; premier segment [0,56)
    jmp .segend
.seg64:
    add eax,64                  ; segments stripe de 64 lignes luma
.segend:
    mov [rbp-28],eax            ; segEnd luma
    mov eax,[rbp-24]
    mov ecx,[rbp-60]
    shr eax,cl
    mov [rbp-32],eax            ; y0 (pair)
    mov eax,[rbp-28]
    shr eax,cl
    cmp eax,[rbp-16]
    jbe .y1
    mov eax,[rbp-16]
.y1:
    mov [rbp-36],eax            ; y1 = Min(planeH, segEnd>>subYY)
    ; stripe : stripeNum = (lumaY0+8)/64,
    ; StripeStartY = (-8 + stripeNum*64) >> sub (arithmetique)
    mov eax,[rbp-24]
    add eax,8
    shr eax,6
    shl eax,6
    sub eax,8
    mov ecx,[rbp-60]
    sar eax,cl
    mov [r12+ST_LR_SSTART],eax
    mov eax,64
    mov ecx,[rbp-60]
    shr eax,cl
    add eax,[r12+ST_LR_SSTART]
    dec eax
    mov [r12+ST_LR_SEND],eax    ; StripeEndY
    ; unitRow = Min(unitRows-1, ((lumaY0+8)>>subY) / unitSize)
    mov eax,[rbp-24]
    add eax,8
    mov ecx,[rbp-60]
    shr eax,cl
    xor edx,edx
    div dword [rbp-20]
    mov ecx,[rbp-4]
    mov ecx,[r12+ST_LR_UROWS+rcx*4]
    dec ecx
    cmp eax,ecx
    jbe .urow
    mov eax,ecx
.urow:
    mov [rbp-56],eax
    mov dword [rbp-40],0        ; ucol
.ucol:
    mov eax,[rbp-4]
    mov eax,[r12+ST_LR_UCOLS+rax*4]
    cmp [rbp-40],eax
    jae .segnext
    mov eax,[rbp-40]
    imul eax,[rbp-20]
    mov [rbp-44],eax            ; x0 = ucol * unitSize
    cmp eax,[rbp-12]
    jae .segnext                ; defensif (ne doit pas arriver)
    mov eax,[rbp-4]
    mov eax,[r12+ST_LR_UCOLS+rax*4]
    dec eax
    cmp [rbp-40],eax
    je .xlast
    mov eax,[rbp-44]
    add eax,[rbp-20]
    cmp eax,[rbp-12]
    jbe .x1
    mov eax,[rbp-12]
    jmp .x1
.xlast:
    mov eax,[rbp-12]            ; derniere unite : jusqu'a planeW
.x1:
    mov [rbp-48],eax            ; x1
    mov eax,[rbp-44]
    mov [rbp-52],eax            ; cx
.chunk:
    mov eax,[rbp-52]
    cmp eax,[rbp-48]
    jae .ucolnext
    ; etat rectangle
    mov eax,[rbp-4]
    mov [r12+ST_LR_PLANE],eax
    mov eax,[rbp-52]
    mov [r12+ST_LR_X],eax
    mov eax,[rbp-32]
    mov [r12+ST_LR_Y],eax
    mov eax,[rbp-48]
    sub eax,[rbp-52]
    cmp eax,64
    jbe .cw
    mov eax,64                  ; chunk <= 64 de large
.cw:
    mov [r12+ST_LR_W],eax
    mov eax,[rbp-36]
    sub eax,[rbp-32]
    mov [r12+ST_LR_H],eax
    mov eax,[rbp-56]
    mov [r12+ST_LR_UROW],eax
    mov eax,[rbp-40]
    mov [r12+ST_LR_UCOL],eax
    mov eax,[rbp-12]
    dec eax
    mov [r12+ST_LR_ENDX],eax
    mov eax,[rbp-16]
    dec eax
    mov [r12+ST_LR_ENDY],eax
    ; unite + type
    mov eax,[rbp-4]
    mov eax,[r12+ST_LR_UOFF+rax*4]
    mov ecx,[rbp-56]
    mov edx,[rbp-4]
    imul ecx,[r12+ST_LR_UCOLS+rdx*4]
    add eax,ecx
    add eax,[rbp-40]
    shl rax,5
    add rax,[r12+ST_LR_UNITS]
    mov [r12+ST_LR_UNITPTR],rax
    mov eax,[rax]
    mov [r12+ST_LR_RTYPE],eax
    test eax,eax
    jz .chunknext               ; unite NONE : CdefFrame tel quel
    call A3LrRect
.chunknext:
    add dword [rbp-52],64
    jmp .chunk
.ucolnext:
    inc dword [rbp-40]
    jmp .ucol
.segnext:
    mov eax,[rbp-28]
    mov [rbp-24],eax            ; lumaY0 = segEnd
    jmp .seg
.nextplane:
    inc dword [rbp-4]
    jmp .plane
.done:
    add rsp,80
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret
