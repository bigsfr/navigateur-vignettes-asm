; ============================================================================
; avif3.inc - Decodeur de tuile AV1 intra (v48 + filter-intra/edge v49
; + deblocking 7.14 et CDEF 7.15 v50 + v51 fusion des 3 copies
; prouvees : chroma 4:2:2/4:4:4 et profondeurs 10/12 bits (plans
; internes et sorties en uint16 natif, strides en echantillons),
; loop restoration 7.17 + delta_q/delta_lf, multi-tuiles/SB128/
; lossless ; alpha compose par le wrapper main.asm ; + v55
; fusion SCT palette/intrabc + film grain synthesis 7.18 en
; sortie apres restoration et crop + matrice identite GBR).
; 100% assembleur x64 NASM, aucune librairie. A inclure APRES avif.inc,
; avif2.inc et av1_tables.inc (tables normatives spec AV1 generees).
;
; Sous-ensemble vise v51+v55 SCT/grain/GBR (refus code 1 hors
; sous-ensemble, jamais de faux pixel) : profils 0/1/2, 8/10/12
; bits, mono/4:2:0/4:2:2/4:4:4 selon combinaisons de profil
; valides (4:4:0 refuse ; matrice identite GBR acceptee seulement
; cp=1/tc=13/mc=0/plein/4:4:4 non mono, donc profil 1 8/10 bits
; ou profil 2 12 bits ; plans decodes tels quels dans l'ordre
; AV1 G,B,R, conversion BGRA dans avif2.inc Av1YuvToBgra16),
; superbloc 64 ou 128, multi-tuiles <= 32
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
; film grain 7.18 accepte si parametres conformes (voir fin de
; fichier) ; SCT accepte (v55 : palette intra 5.11.46/49 +
; prediction 7.11.2.6, intra block copy use_intrabc + pile DV
; 7.10.2 + assign_mv/read_mv + prediction copie bilineaire
; 7.11.3 + var-tx/transform_tree + tx types inter ;
; allow_intrabc => loop filter/CDEF/LR/delta_lf inactifs spec
; frame header), pas de segmentation/superres,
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
; Trace type 18 (bloc palette, v55) : [18,row,col,MiSize,
;  PaletteSizeY, PaletteSizeUV, skip, TxSize].
; Trace type 19 (bloc intrabc, v55) : [19,row,col,MiSize,
;  DV ligne (1/8 px), DV colonne, skip, TxSize].
; Trace type 20 (film grain applique, v55 ; 18 pris par palette
; SCT a la fusion) : [20, grain_seed,
; num_y|num_cb<<8|num_cr<<16|chroma_from_luma<<24,
; lag|grain_scaling_minus_8<<8|ar_shift_minus_6<<16|
; grain_scale_shift<<24, overlap|clip<<8, w, h, 0].
; Trace type 9 (edge actif, angle != 90/180, par tx directionnel) :
; [9, plane|w<<8|h<<16|mode<<24, pAngle, filterType, strengthAbove
;  (-1 si pas de bord above), strengthLeft (-1 si pas de bord left),
;  upsampleAbove, upsampleLeft].
; Dimensions <= 4096x4096. Code scalaire entier (Haswell et au-dela).
;
; Av1TileDecode(rcx=params) -> eax 0 ok, 1 non supporte, 2 corrompu,
;                               3 arguments/workspace insuffisant
; params : +0 info q (AvifParse, 8192 o), +8 fichier q, +16 fichier_len q,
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
; v55 SCT : palette + intra block copy (etat 1040..1391)
%define ST_ALLOW_SCT 1040       ; allow_screen_content_tools
%define ST_ALLOW_IBC 1044       ; allow_intrabc
%define ST_IS_INTER  1048       ; is_inter bloc courant (use_intrabc)
%define ST_PALY      1052       ; PaletteSizeY 0/2..8
%define ST_PALUV     1056       ; PaletteSizeUV 0/2..8
%define ST_DV_R      1060       ; DV ligne signe (1/8 px, multiple 8)
%define ST_DV_C      1064       ; DV colonne signe
%define ST_PALCOL_Y  1068       ; palette_colors_y[8] dwords (triees)
%define ST_PALCOL_U  1100       ; palette_colors_u[8] (triees)
%define ST_PALCOL_V  1132       ; palette_colors_v[8] (non triees)
%define ST_PALCACHE  1164       ; PaletteCache[16] dwords
%define ST_COLORORD  1228       ; ColorOrder[8] octets
%define ST_SCORES    1236       ; scores[8] octets (contexte palette)
%define ST_MVSTACK   1244       ; RefStackMv[8][2] dwords (ligne,col)
%define ST_MVWEIGHT  1308       ; WeightStack[8] dwords
%define ST_NUMMV     1340       ; NumMvFound
%define ST_FOUNDM    1344       ; FoundMatch (pile DV)
%define ST_NUMNEAR   1348       ; numNearest
%define ST_PALMAPY   1352       ; q ColorMapY 64x64 octets (workspace)
%define ST_PALMAPUV  1360       ; q ColorMapUV 64x64
%define ST_IBCTMP    1368       ; q intermediaire IBC int32 129x128
%define ST_SCTARR    1376       ; q tableaux MI SCT (43 o/MI, voir A3SctPtr)
%define ST_SCT_MIN   1384       ; mi_cols*mi_rows (cache layout SCT)
%define ST_GRAIN_TMP 1392       ; q workspace film grain (v55, 0 si absent ; fusion SCT)
%define ST_STATE_SIZE 1408        ; v55 SCT+grain (etat jusqu'a 1399)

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
    A3COPYCDF PALYMODE,0        ; v55 SCT palette/intrabc/MV/inter-tx
    A3COPYCDF PALUVMODE,0
    A3COPYCDF PALYSIZE,0
    A3COPYCDF PALUVSIZE,0
    A3COPYCDF PALYCOL,0
    A3COPYCDF PALUVCOL,0
    A3COPYCDF INTRABC,0
    A3COPYCDF MVJOINT,0
    A3COPYCDF MVSIGN,0
    A3COPYCDF MVCLASS,0
    A3COPYCDF MVCLASS0BIT,0
    A3COPYCDF MVBIT,0
    A3COPYCDF ITXT1,0
    A3COPYCDF ITXT2,0
    A3COPYCDF ITXT3,0
    A3COPYCDF TXFMSPLIT,0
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
    ; v55 grain : revalidation defensive des parametres stockes
    ; (info fabriquee hors parseur, fuzz) avant tout pixel.
    mov rbp,[r12+ST_INFO]
    cmp dword [rbp+AV_APPLY_GRAIN],0
    je .grainok
    cmp dword [rbp+AV_GRAIN_VALID],0
    je .unsupported
    cmp dword [rbp+AV_GRAIN_NUM_Y],14
    ja .unsupported
    cmp dword [rbp+AV_GRAIN_NUM_CB],10
    ja .unsupported
    cmp dword [rbp+AV_GRAIN_NUM_CR],10
    ja .unsupported
    cmp dword [rbp+AV_GRAIN_AR_LAG],3
    ja .unsupported
    cmp dword [rbp+AV_GRAIN_SCALING_M8],3
    ja .unsupported
    cmp dword [rbp+AV_GRAIN_AR_SHIFT_M6],3
    ja .unsupported
    cmp dword [rbp+AV_GRAIN_SCALE_SHIFT],3
    ja .unsupported
    cmp dword [rbp+AV_GRAIN_CHROMA_FROM_LUMA],1
    ja .unsupported
    cmp dword [rbp+AV_GRAIN_OVERLAP],1
    ja .unsupported
    cmp dword [rbp+AV_GRAIN_CLIP],1
    ja .unsupported
.grainok:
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
    jne .mcok
    ; v55 GBR conforme seulement (defense apres Avif2Coverage) :
    ; cp=1, tc=13, plein range, subsampling 0/0. Le controle
    ; profil/profondeur/chroma ci-dessous borne les combinaisons.
    cmp dword [rbp+AV_CP],1
    jne .unsupported
    cmp dword [rbp+AV_TC],13
    jne .unsupported
    cmp dword [rbp+AV_FULL_RANGE],1
    jne .unsupported
    cmp dword [rbp+AV_SUBSX],0
    jne .unsupported
    cmp dword [rbp+AV_SUBSY],0
    jne .unsupported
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
    ; v55 SCT : flags relus + bornes defensives
    mov eax,[rbp+AV_ALLOW_SCT]
    cmp eax,1
    ja .unsupported
    mov [r12+ST_ALLOW_SCT],eax
    mov eax,[rbp+AV_ALLOW_INTRABC]
    cmp eax,1
    ja .unsupported
    mov [r12+ST_ALLOW_IBC],eax
    cmp eax,0
    je .sctok
    cmp dword [r12+ST_ALLOW_SCT],0
    je .unsupported             ; intrabc sans SCT : incoherent spec
    ; allow_intrabc : loop filter/CDEF/LR/delta_lf inactifs (spec
    ; frame header ; parseur avif.inc deja, garde dure ici)
    mov dword [r12+ST_CDEF_EN],0
    mov dword [r12+ST_LR_FTYPE],0
    mov dword [r12+ST_LR_FTYPE+4],0
    mov dword [r12+ST_LR_FTYPE+8],0
    mov dword [r12+ST_DLF_PRESENT],0
.sctok:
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
    cmp dword [r12+ST_ALLOW_IBC],0
    je .lflevok
    mov dword [r12+ST_LF_LEVEL],0   ; v55 : deblock inactif si intrabc
    mov dword [r12+ST_LF_LEVEL+4],0
    mov dword [r12+ST_LF_LEVEL+8],0
    mov dword [r12+ST_LF_LEVEL+12],0
.lflevok:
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
    ; v55 film grain : workspace alloue seulement si apply_grain.
    ; Layout (voir A3FilmGrain) : templates 3*73*82 int16 + LUT
    ; 3*256 + 2 jeux de stripes (34 lignes, stride w+96 luma,
    ; cw+96 chroma, int16) + marge. cw = subx ? ceil(w/2) : w
    ; (mono : w, buffers chroma alloues mais inutilises).
    mov qword [r12+ST_GRAIN_TMP],0
    mov rax,[r12+ST_INFO]
    cmp dword [rax+AV_APPLY_GRAIN],0
    je .nograinws
    add r13,15
    and r13,-16
    mov [r12+ST_GRAIN_TMP],r13
    mov eax,[r12+ST_W]
    add eax,96                  ; strideY echantillons
    lea rax,[rax*2]             ; octets/ligne
    imul rax,34                 ; stripe Y
    mov ecx,[r12+ST_W]          ; cw
    cmp dword [r12+ST_MONO],0
    jne .graincw
    cmp dword [r12+ST_SUBX],0
    je .graincw
    inc ecx
    shr ecx,1
.graincw:
    add ecx,96                  ; strideC
    lea rcx,[rcx*2]
    imul rcx,34                 ; stripe chroma
    lea rax,[rax+rcx*2]         ; un jeu Y+Cb+Cr
    lea rax,[rax*2]             ; prev + courant
    add rax,36688+64            ; templates + LUT + marge
    add r13,rax
.nograinws:
    ; v55 SCT : tableaux MI palette/is_inter/DV (43 o/MI, layout
    ; A3SctPtr), cartes d'indices palette 64x64, intermediaire
    ; prediction IBC int32 129 lignes x 128. Alloue toujours.
    mov eax,[r12+ST_MI_COLS]
    imul eax,[r12+ST_MI_ROWS]
    mov [r12+ST_SCT_MIN],eax
    mov [r12+ST_SCTARR],r13
    mov eax,[r12+ST_SCT_MIN]
    imul rax,43
    add r13,rax
    add r13,15
    and r13,-16
    mov [r12+ST_PALMAPY],r13
    add r13,4096
    mov [r12+ST_PALMAPUV],r13
    add r13,4096
    mov [r12+ST_IBCTMP],r13
    add r13,129*128*4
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
    jne .grain
    mov r15d,1                  ; plan 1 puis 2
.cropc:
    cmp r15d,3
    jae .grain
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
.grain:
    ; v55 : film grain synthesis 7.18 sur les plans crops (sortie,
    ; apres deblock/CDEF/restoration, avant conversion BGRA du
    ; wrapper). No-op si apply_grain=0.
    mov rax,[r12+ST_INFO]
    cmp dword [rax+AV_APPLY_GRAIN],0
    je .ok
    call A3FilmGrain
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
    call A3PaletteTokens        ; v55 : palette_tokens (5.11.49)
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
    cmp dword [r12+ST_PALY],0   ; v55 trace 18 bloc palette
    jne .trpal
    cmp dword [r12+ST_PALUV],0
    je .trpaldone
.trpal:
    mov edi,18
    mov esi,[r12+ST_MI_ROW]
    mov edx,[r12+ST_MI_COL]
    mov ecx,[r12+ST_MI_SIZE]
    mov r8d,[r12+ST_PALY]
    mov r9d,[r12+ST_PALUV]
    mov r10d,[r12+ST_SKIP]
    mov r11d,[r12+ST_TXSIZE]
    call A3Trace8
.trpaldone:
    cmp dword [r12+ST_IS_INTER],0
    je .noibc
    mov edi,19                  ; v55 trace 19 bloc intrabc
    mov esi,[r12+ST_MI_ROW]
    mov edx,[r12+ST_MI_COL]
    mov ecx,[r12+ST_MI_SIZE]
    mov r8d,[r12+ST_DV_R]
    mov r9d,[r12+ST_DV_C]
    mov r10d,[r12+ST_SKIP]
    mov r11d,[r12+ST_TXSIZE]
    call A3Trace8
    call A3IbcPredict           ; compute_prediction (7.11.3)
.noibc:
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
    ; v55 SCT : PaletteSizes/Colors, IsInters, Mvs par MI
    ; (spec decode_block, apres residual)
    mov ecx,0
    mov edx,[r12+ST_MI_ROW]
    add edx,r15d
    mov r8d,[r12+ST_MI_COL]
    add r8d,ebx
    call A3SctPtr
    mov ecx,[r12+ST_PALY]
    mov [rax],cl
    mov ecx,1
    mov edx,[r12+ST_MI_ROW]
    add edx,r15d
    mov r8d,[r12+ST_MI_COL]
    add r8d,ebx
    call A3SctPtr
    mov ecx,[r12+ST_PALUV]
    mov [rax],cl
    mov ecx,4
    mov edx,[r12+ST_MI_ROW]
    add edx,r15d
    mov r8d,[r12+ST_MI_COL]
    add r8d,ebx
    call A3SctPtr
    mov ecx,[r12+ST_IS_INTER]
    mov [rax],cl
    mov ecx,2                   ; couleurs Y (uint16 x PaletteSizeY)
    mov edx,[r12+ST_MI_ROW]
    add edx,r15d
    mov r8d,[r12+ST_MI_COL]
    add r8d,ebx
    call A3SctPtr
    xor ecx,ecx
.st_paly:
    cmp ecx,[r12+ST_PALY]
    jae .st_paly_done
    mov edx,[r12+ST_PALCOL_Y+rcx*4]
    mov [rax+rcx*2],dx
    inc ecx
    jmp .st_paly
.st_paly_done:
    mov ecx,3                   ; couleurs U (cache chroma, pas V)
    mov edx,[r12+ST_MI_ROW]
    add edx,r15d
    mov r8d,[r12+ST_MI_COL]
    add r8d,ebx
    call A3SctPtr
    xor ecx,ecx
.st_palu:
    cmp ecx,[r12+ST_PALUV]
    jae .st_palu_done
    mov edx,[r12+ST_PALCOL_U+rcx*4]
    mov [rax+rcx*2],dx
    inc ecx
    jmp .st_palu
.st_palu_done:
    mov ecx,5                   ; DV (2 int32)
    mov edx,[r12+ST_MI_ROW]
    add edx,r15d
    mov r8d,[r12+ST_MI_COL]
    add r8d,ebx
    call A3SctPtr
    mov ecx,[r12+ST_DV_R]
    mov [rax],ecx
    mov ecx,[r12+ST_DV_C]
    mov [rax+4],ecx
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
    mov dword [r12+ST_IS_INTER],0   ; v55 SCT : etat bloc courant
    mov dword [r12+ST_PALY],0
    mov dword [r12+ST_PALUV],0
    mov dword [r12+ST_DV_R],0
    mov dword [r12+ST_DV_C],0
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
    ; v55 : use_intrabc (spec intra_frame_mode_info 5.11.10)
    cmp dword [r12+ST_ALLOW_IBC],0
    je .intra
    A3SYM A3_CDFOFF_INTRABC,0,3
    test eax,eax
    jz .intra
    mov dword [r12+ST_IS_INTER],1
    mov dword [r12+ST_YMODE],0  ; DC_PRED, palette 0, pas filter-intra
    mov dword [r12+ST_UVMODE],0
    mov dword [r12+ST_ANGLEY],0
    mov dword [r12+ST_ANGLEUV],0
    mov dword [r12+ST_CFLU],0
    mov dword [r12+ST_CFLV],0
    mov dword [r12+ST_USEFI],0
    mov dword [r12+ST_FIMODE],0
    call A3FindMvStack          ; find_mv_stack(0) 7.10.2
    call A3AssignMvIbc          ; assign_mv(0) + read_mv (DV)
    jmp .done
.intra:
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
.filterintra:
    call A3PaletteModeInfo      ; v55 : palette_mode_info (5.11.46)
                                ; filter_intra_mode_info (spec 5.11.24)
    mov dword [r12+ST_USEFI],0
    mov dword [r12+ST_FIMODE],0
    cmp dword [r12+ST_ENABLEFI],0
    je .done
    cmp dword [r12+ST_YMODE],0  ; DC_PRED uniquement
    jne .done
    cmp dword [r12+ST_PALY],0   ; et PaletteSizeY == 0 (5.11.24)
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
    ; v55 read_block_tx_size (5.11.16) : inter (intrabc) non-skip
    ; en TX_MODE_SELECT => arbre var-tx luma ; inter skip =>
    ; allowSelect=0, aucun tx_depth lu, TxSize=maxRect.
    cmp dword [r12+ST_IS_INTER],0
    je .txdepth
    cmp dword [r12+ST_SKIP],0
    jne .store
    call A3ReadVarTxBlock       ; remplit InterTxSizes + ST_TXSIZE
    jmp .done
.txdepth:
    ; ctx above/left
    xor ebx,ebx                 ; ctx
    cmp dword [r12+ST_AVAILU],0
    je .ctxl
    mov ecx,4                   ; v55 : voisin inter => Block_Width
    mov edx,[r12+ST_MI_ROW]
    dec edx
    mov r8d,[r12+ST_MI_COL]
    call A3SctPtr
    cmp byte [rax],0
    je .ctxu_tx
    mov ecx,2                   ; MiSizes dessus
    mov edx,[r12+ST_MI_ROW]
    dec edx
    mov r8d,[r12+ST_MI_COL]
    call A3MiPtr
    movzx eax,byte [rax]
    lea rcx,[A3_NUM4_W]
    movzx r14d,byte [rcx+rax]
    shl r14d,2                  ; aboveW = Block_Width
    jmp .ctxu_cmp
.ctxu_tx:
    mov ecx,5                   ; intertx
    mov edx,[r12+ST_MI_ROW]
    dec edx
    mov r8d,[r12+ST_MI_COL]
    call A3MiPtr
    movzx eax,byte [rax]
    lea rcx,[A3_TX_W]
    movzx r14d,byte [rcx+rax]   ; aboveW
.ctxu_cmp:
    lea rcx,[A3_TX_W]
    movzx eax,byte [rcx+r13]
    cmp r14d,eax
    jb .ctxl
    inc ebx
.ctxl:
    cmp dword [r12+ST_AVAILL],0
    je .ctxdone
    mov ecx,4                   ; v55 : voisin inter => Block_Height
    mov edx,[r12+ST_MI_ROW]
    mov r8d,[r12+ST_MI_COL]
    dec r8d
    call A3SctPtr
    cmp byte [rax],0
    je .ctxl_tx
    mov ecx,2
    mov edx,[r12+ST_MI_ROW]
    mov r8d,[r12+ST_MI_COL]
    dec r8d
    call A3MiPtr
    movzx eax,byte [rax]
    lea rcx,[A3_NUM4_H]
    movzx r14d,byte [rcx+rax]
    shl r14d,2
    jmp .ctxl_cmp
.ctxl_tx:
    mov ecx,5
    mov edx,[r12+ST_MI_ROW]
    mov r8d,[r12+ST_MI_COL]
    dec r8d
    call A3MiPtr
    movzx eax,byte [rax]
    lea rcx,[A3_TX_H]
    movzx r14d,byte [rcx+rax]
.ctxl_cmp:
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
    ; v55 : residual inter non-lossless plan 0 => transform_tree
    cmp dword [rbp-4],0
    jne .uniform
    cmp dword [r12+ST_IS_INTER],0
    je .uniform
    cmp dword [r12+ST_LOSSLESS],0
    jne .uniform
    mov edi,[rbp-28]
    mov eax,[rbp-44]
    shl eax,6
    add edi,eax                 ; startX
    mov esi,[rbp-32]
    mov eax,[rbp-48]
    shl eax,6
    add esi,eax                 ; startY
    mov edx,[rbp-20]
    shl edx,2                   ; w = num4x4W*4
    mov ecx,[rbp-24]
    shl ecx,2                   ; h
    call A3TransformTree
    jmp .nextplane
.uniform:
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
    mov eax,[rbp-16]
    mov [r12+ST_TB_TXSZ],eax
    cmp dword [r12+ST_IS_INTER],0
    jne .noluma                 ; v55 IBC : prediction deja faite,
                                ; MaxLuma non mis a jour (inter)
    cmp dword [rbp-4],0
    jne .palchroma
    cmp dword [r12+ST_PALY],0
    jne .predpal
    jmp .predintra
.palchroma:
    cmp dword [r12+ST_PALUV],0
    je .predintra
.predpal:                       ; v55 prediction palette 7.11.2.6
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    mov edx,[rbp-12]
    mov ecx,[rbp-16]
    mov r8d,[rbp-20]
    mov r9d,[rbp-24]
    call A3PredictPalette
    jmp .nocfl
.predintra:
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    mov edx,[rbp-12]
    mov ecx,[rbp-52]
    mov r8d,[rbp-56]
    mov r9d,[rbp-60]
    mov r10d,[rbp-64]
    mov r11d,[rbp-68]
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
; v55 inter (spec 5.11.48 Tx_Type_Inter_Inv_Set{1,2,3})
A3_TX_INV_ISET1: db 9,10,11,12,13,14,15,0,1,2,4,5,3,6,8,7
A3_TX_INV_ISET2: db 9,10,11,0,1,2,4,5,3,6,8,7
A3_TX_INV_ISET3: db 9,0
; lignes 0..2 intra, 3..6 inter set0..3 (v55)
A3_TX_IN_SET:   db 1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
                db 1,1,1,1,0,0,0,0,0,1,1,1,0,0,0,0
                db 1,1,1,1,0,0,0,0,0,1,0,0,0,0,0,0
                db 1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
                db 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1
                db 1,1,1,1,1,1,1,1,1,1,1,1,0,0,0,0
                db 1,0,0,0,0,0,0,0,0,1,0,0,0,0,0,0
; v55 palette : Palette_Color_Context, hash 0..8 (spec 5.11.49)
A3_PAL_CTX:     db -1,-1,0,-1,-1,4,3,2,1
A3_BASE_POS_OFF: db 26,31,36
section .text

; A3GetTxSet(edi=tx_sz) -> eax 0/1/2
A3GetTxSet:
    cmp dword [r12+ST_IS_INTER],0
    jne .inter                  ; v55 : get_tx_set inter (5.11.48)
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
.inter:                         ; TX_SET_INTER_1/2/3 ou DCT only
    lea rax,[A3_TX_SQR_UP]
    movzx eax,byte [rax+rdi]
    cmp eax,3
    ja .zero                    ; sqr_up > TX_32X32 : DCT only
    cmp dword [r12+ST_REDUCEDTX],0
    jne .three
    cmp eax,3
    je .three                   ; sqr_up == TX_32X32
    lea rax,[A3_TX_SQR]
    movzx eax,byte [rax+rdi]
    cmp eax,2
    je .two                     ; sqr == TX_16X16 : INTER_2
    mov eax,1                   ; INTER_1
    ret
.three:
    mov eax,3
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
    cmp dword [r12+ST_IS_INTER],0
    jne .chroma_inter           ; v55 : compute_tx_type inter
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
.chroma_inter:
    ; eax=set inter, edx=x4, ecx=y4 (coords 4x4 plan chroma)
    ; x4l=Max(MiCol,x4<<subX), y4l=Max(MiRow,y4<<subY) (spec
    ; compute_tx_type) ; type luma si dans le set, sinon DCT_DCT.
    mov r9d,eax                 ; set
    mov r8d,edx
    mov edx,ecx                 ; y4
    mov ecx,[r12+ST_SUBX]
    shl r8d,cl
    cmp r8d,[r12+ST_MI_COL]
    jae .cxok
    mov r8d,[r12+ST_MI_COL]
.cxok:
    mov ecx,[r12+ST_SUBY]
    shl edx,cl
    cmp edx,[r12+ST_MI_ROW]
    jae .cyok
    mov edx,[r12+ST_MI_ROW]
.cyok:
    cmp r8d,[r12+ST_MI_COLS]    ; bornes defensives fuzz
    jb .cxb
    mov r8d,[r12+ST_MI_COLS]
    dec r8d
.cxb:
    cmp edx,[r12+ST_MI_ROWS]
    jb .cyb
    mov edx,[r12+ST_MI_ROWS]
    dec edx
.cyb:
    mov ecx,6                   ; TxTypes luma
    call A3MiPtr                ; (ecx=6, edx=y4l, r8d=x4l)
    movzx eax,byte [rax]
    cmp eax,16
    jae .dct
    lea rcx,[A3_TX_IN_SET]
    lea r9d,[r9+3]
    shl r9d,4
    add r9d,eax
    cmp byte [rcx+r9],0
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
    cmp dword [r12+ST_IS_INTER],0
    jne .inter                  ; v55 : inter_tx_type (5.11.48)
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
.inter:
    lea rax,[A3_TX_SQR]
    movzx eax,byte [rax+r13]    ; Tx_Size_Sqr
    cmp ebx,1
    je .iset1
    cmp ebx,2
    je .iset2
    A3SYM A3_CDFOFF_ITXT3,eax,3 ; set3 indexe par Tx_Size_Sqr
    lea rcx,[A3_TX_INV_ISET3]
    movzx ebx,byte [rcx+rax]
    jmp .store
.iset2:
    A3SYM A3_CDFOFF_ITXT2,0,13
    lea rcx,[A3_TX_INV_ISET2]
    movzx ebx,byte [rcx+rax]
    jmp .store
.iset1:
    A3SYM A3_CDFOFF_ITXT1,eax,17 ; set1 indexe par Tx_Size_Sqr
    lea rcx,[A3_TX_INV_ISET1]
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
    ; AV1 7.12.3. Les transformations IDTX et unidimensionnelles,
    ; ainsi que la WHT sans perte, utilisent le poids neutre 32.
    mov rax,[r12+ST_INFO]
    cmp dword [rax+AV_USING_QMATRIX],0
    je .plain_deq
    cmp dword [r12+ST_PLANETX],9
    jae .plain_deq
    mov ecx,[rbp-4]                 ; 0=Y, 1=U, 2=V
    mov edx,[rax+AV_QM_Y+rcx*4]     ; qm_y/u/v : 4 bits
    cmp edx,15
    jae .plain_deq                   ; niveau 15 : matrice plate
    xor eax,eax
    test ecx,ecx
    setnz al                        ; tables couleur U/V communes
    lea eax,[rax+rdx*2]
    imul eax,[rbp-28]
    imul eax,[rbp-32]               ; taille codée, dimensions <= 32
    lea r14,[A3_QM_OFFSETS]
    mov ecx,[rbp-16]                ; meme indice que A3_TX_W/H
    add eax,[r14+rcx*4]
    add r14,rax

    ; AVX2, garanti par CpuCheck avant la creation des workers.
    ; Pas de lecture au-dela des lignes de 4 coefficients (poids 4 ou 8 octets).
    ; q * coeff est réduit MOD 2^24 par la norme. Les 24 bits de poids
    ; faible du produit sont donc exacts avec vpmulld (meme si produit > 32 bits).
    mov r15,[r12+ST_DEQUANT]
    cmp dword [rbp-20],64
    je .vec_clear
    cmp dword [rbp-24],64
    jne .vec_prep
.vec_clear:
    mov rdi,r15
    mov ecx,4096
    xor eax,eax
    rep stosd
.vec_prep:
    mov r13,[r12+ST_QUANT]
    mov r8d,[rbp-32]               ; lignes codees
    mov r9d,[rbp-28]               ; largeur codee (4,8,16,32)
    mov eax,[r12+ST_DQCLIPHI]
    vmovd xmm4,eax
    vpbroadcastd ymm4,xmm4
    not eax
    vmovd xmm5,eax
    vpbroadcastd ymm5,xmm5
    mov ecx,[rbp-36]               ; dqDenom = 1,2 ou 4
    bsf ecx,ecx                    ; log2 pour le decalage non signe
    mov [rbp-56],ecx
    ; Première cellule : qDC. Pour toutes les autres cellules, qAC.
    vpbroadcastd ymm0,[rbp-44]
    vpinsrd xmm1,xmm0,[rbp-40],0
    vinserti128 ymm0,ymm0,xmm1,0
    cmp r9d,4
    je .vec4
.vecrow8:
    xor r10d,r10d
.vec8:
    vmovdqu ymm1,[r13+r10*4]
    vpmovzxbd ymm2,qword [r14+r10]
    vpmulld ymm2,ymm2,ymm0
    vpaddd ymm2,ymm2,[rel A3_QM_RND]
    vpsrld ymm2,ymm2,5
    vpabsd ymm3,ymm1
    vpmulld ymm2,ymm2,ymm3
    vpand ymm2,ymm2,[rel A3_QM_MASK]
    vmovd xmm3,[rbp-56]
    vpsrld ymm2,ymm2,xmm3
    vpsignd ymm2,ymm2,ymm1
    vpminsd ymm2,ymm2,ymm4
    vpmaxsd ymm2,ymm2,ymm5
    vmovdqu [r15+r10*4],ymm2
    vpbroadcastd ymm0,[rbp-44]
    add r10d,8
    cmp r10d,r9d
    jb .vec8
    lea r13,[r13+r9*4]
    add r14,r9
    add r15,64*4
    dec r8d
    jnz .vecrow8
    jmp .vecdone
.vec4:
    vmovdqu xmm1,[r13]
    vpmovzxbd xmm2,dword [r14]
    vpmulld xmm2,xmm2,xmm0
    vpaddd xmm2,xmm2,[rel A3_QM_RND]
    vpsrld xmm2,xmm2,5
    vpabsd xmm3,xmm1
    vpmulld xmm2,xmm2,xmm3
    vpand xmm2,xmm2,[rel A3_QM_MASK]
    vmovd xmm3,[rbp-56]
    vpsrld xmm2,xmm2,xmm3
    vpsignd xmm2,xmm2,xmm1
    vpminsd xmm2,xmm2,xmm4
    vpmaxsd xmm2,xmm2,xmm5
    vmovdqu [r15],xmm2
    vpbroadcastd xmm0,[rbp-44]
    add r13,16
    add r14,4
    add r15,64*4
    dec r8d
    jnz .vec4
.vecdone:
    vzeroupper
    jmp .tx
.plain_deq:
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
    cmp dword [r12+ST_ALLOW_IBC],0
    jne .done                   ; v55 : read_cdef absent si intrabc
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
; sans superres (refuse) ; intrabc => LR inactive (garde init).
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


; =====================================================================; Film grain synthesis AV1 (v55, spec 5.11.40 syntaxe stockee par
; avif.inc dans info+4096, processus 7.18.3). 100% assembleur
; scalaire entier, aucun etat global : parametres dans info,
; templates/LUT/stripes dans le workspace alloue par Av1TileDecode
; (ST_GRAIN_TMP, seulement si apply_grain), plans crops uint16
; modifies en place apres deblock 7.14 / CDEF 7.15 / restoration
; 7.17 et crop, avant conversion YUV->BGRA du wrapper. C'est le
; processus de sortie spec : le grain ne nourrit aucune reference
; (ici keyframe unique, aucun effet de bord).
;
; Etapes spec : 7.18.3.2 LFSR 16 bits (taps 0,1,3,12), 7.18.3.3
; templates LumaGrain 82x73 / Cb/CrGrain (44|82)x(38|73) depuis
; Gaussian_Sequence[2048] (table normative ci-dessous), Round2
; (12-BitDepth+grain_scale_shift), filtre auto-regressif lag 0..3
; (coefficients +128, shift ar_coeff_shift_minus_6+6, Clip3
; GrainMin/GrainMax, correlation luma au centre chroma), 7.18.3.4
; ScalingLut[3][256] piecewise-linear (deltaY*((65536+(dx>>1))/dx),
; (x*delta+32768)>>16), 7.18.3.5 stripes de 32 lignes luma
; (blocs 32, offsets pseudo-aleatoires par stripe graine
; seed^((n*37+178)&255)<<8^((n*173+105)&255), overlap horizontal
; 27/17 ou 23/22 et vertical idem, Round2(.,5) + Clip3), puis
; ajout chroma (averageLuma d'origine, merged cb/cr mult/luma/
; offset ou chroma_scaling_from_luma, scale_lut avec interpolation
; profondeur 10/12 bits) avant luma (num_y_points>0 seulement),
; Round2(.,grain_scaling_minus_8+8), clip range restreint ou plein.
; Equivalent streaming exact de la spec : 2 jeux de stripes
; (prev/courant) au lieu de noiseStripe/noiseImage complets, la
; chroma d'une stripe est appliquee avant la luma de la meme
; stripe (averageLuma = echantillons d'origine, comme la spec qui
; fait toute la chroma avant toute la luma ; les lignes luma de la
; stripe suivante ne sont pas encore grainees quand sa chroma les
; lit). Aucune division hors LUT (dx>0 garanti par grain_valid),
; tous les intermediaires tiennent en i32 (voir RAPPORT).
;
; Workspace ST_GRAIN_TMP : +0 LumaGrain 73*82 int16 (11972 o),
; +11972 CbGrain, +23944 CrGrain (meme taille, stride 82),
; +35916 ScalingLut 3*256, +36688 stripes : 2 jeux de
; (34 lignes * (w+96) int16 + 2 * 34 * (cw+96) int16).
; Convention : r12 = etat avif3 preserve, rbp = cadre A3FilmGrain
; pour les helpers A3Grain* (ils lisent les locaux [rbp-...]).
; ============================================================================

%define GT_LUMA 0
%define GT_CB 11972
%define GT_CR 23944
%define GT_LUT 35916
%define GT_STRIPE 36688

; A3GrainRand(edx=bits) -> eax ; LFSR spec 7.18.3.2, etat [rbp-160].
; Ecrase rax/rcx/r8.
A3GrainRand:
    mov eax,[rbp-160]
    mov ecx,eax
    shr ecx,1
    xor ecx,eax
    mov r8d,eax
    shr r8d,3
    xor ecx,r8d
    mov r8d,eax
    shr r8d,12
    xor ecx,r8d
    and ecx,1
    shr eax,1
    shl ecx,15
    or eax,ecx
    mov [rbp-160],eax
    mov ecx,16
    sub ecx,edx
    shr eax,cl
    mov r8d,1
    mov ecx,edx
    shl r8d,cl
    dec r8d
    and eax,r8d
    ret

; A3GrainClipG(eax=x) -> eax Clip3(GrainMin,GrainMax,x)
A3GrainClipG:
    cmp eax,[rbp-80]
    jge .hi
    mov eax,[rbp-80]
    ret
.hi:
    cmp eax,[rbp-88]
    jle .ok
    mov eax,[rbp-88]
.ok:
    ret

; A3GrainScaleLut(eax=index, edx=plane) -> eax scale_lut spec
; 7.18.3.5 (interpolation si BitDepth>8 et x<255). Ecrase rcx/r8-r10.
A3GrainScaleLut:
    mov r8d,[rbp-72]
    sub r8d,8                   ; shift = BitDepth-8
    mov ecx,r8d
    mov r9d,eax
    shr r9d,cl                  ; x = index >> shift
    test r8d,r8d
    jz .direct
    cmp r9d,255
    je .direct
    mov ecx,r8d
    mov r10d,r9d
    shl r10d,cl
    sub eax,r10d                ; rem
    mov r10,rdx
    shl r10,8
    mov rcx,[rbp-152]
    lea rcx,[rcx+GT_LUT]
    add rcx,r10
    movzx r10d,byte [rcx+r9+1]  ; end
    movzx r9d,byte [rcx+r9]     ; start
    sub r10d,r9d                ; end-start
    imul eax,r10d               ; (end-start)*rem
    mov ecx,r8d
    push r9
    call A3Round2
    pop r9
    add eax,r9d
    ret
.direct:
    mov r10,rdx
    shl r10,8
    mov rcx,[rbp-152]
    lea rcx,[rcx+GT_LUT]
    add rcx,r10
    movzx eax,byte [rcx+r9]
    ret

; A3GrainStripePtr(edx=plane, ecx=set) -> rax pointeur stripe.
; Ecrase rcx/rdx/r8.
A3GrainStripePtr:
    mov rax,[rbp-152]
    add rax,GT_STRIPE
    test ecx,ecx
    jz .plane
    add rax,[rbp-344]           ; setbytes
.plane:
    test edx,edx
    jz .done
    add rax,[rbp-328]           ; stripe Y
    dec edx
    mov r8,rdx
    imul r8,[rbp-336]           ; (plane-1)*stripe chroma
    add rax,r8
.done:
    ret

; A3GrainLutBuild(rdi=dst[256], rsi=point_value[], rdx=point_scaling[],
; ecx=num) : ScalingLut spec 7.18.3.4. Cadre propre (ne lit pas les
; locaux A3FilmGrain). num<=14 et x strictement croissants garantis
; par grain_valid (dx>0, aucune division par zero).
A3GrainLutBuild:
    push rbp
    mov rbp,rsp
    sub rsp,64                  ; locaux [rbp-8..-56], registres
    push rbx                    ; sauvegardes SOUS les locaux
    push r13
    push r14
    push r15
    mov [rbp-8],rdi
    mov [rbp-16],rsi
    mov [rbp-24],rdx
    mov [rbp-32],rcx
    cmp rcx,0
    jne .head
    xor eax,eax
    mov ecx,256
    rep stosb
    jmp .done
.head:
    mov rsi,[rbp-24]
    movzx eax,byte [rsi]        ; y0
    mov rsi,[rbp-16]
    movzx ecx,byte [rsi]        ; x0
    mov rdi,[rbp-8]
    rep stosb                   ; [0,x0) = y0
    mov qword [rbp-40],0        ; i
.seg:
    mov rax,[rbp-40]
    inc rax
    cmp rax,[rbp-32]
    jae .tail
    mov rsi,[rbp-16]
    mov rcx,[rbp-40]
    movzx eax,byte [rsi+rcx+1]
    movzx edx,byte [rsi+rcx]
    sub eax,edx                 ; dx > 0
    mov [rbp-48],rax
    mov rsi,[rbp-24]
    movzx eax,byte [rsi+rcx+1]
    movzx edx,byte [rsi+rcx]
    sub eax,edx                 ; dy signe
    mov r13d,eax
    mov rax,[rbp-48]
    shr rax,1
    add rax,65536
    xor edx,edx
    div qword [rbp-48]          ; (65536+(dx>>1))/dx
    imul eax,r13d               ; delta = dy * facteur
    mov [rbp-56],rax
    xor r14d,r14d               ; x
.xloop:
    cmp r14,[rbp-48]
    jae .segnext
    mov rax,r14
    imul rax,[rbp-56]
    add rax,32768
    sar rax,16
    mov rsi,[rbp-24]
    mov rcx,[rbp-40]
    movzx edx,byte [rsi+rcx]    ; y_i
    add eax,edx                 ; v
    mov rsi,[rbp-16]
    movzx edx,byte [rsi+rcx]    ; x_i
    add rdx,r14
    mov rdi,[rbp-8]
    mov [rdi+rdx],al
    inc r14
    jmp .xloop
.segnext:
    inc qword [rbp-40]
    jmp .seg
.tail:
    mov rcx,[rbp-32]
    dec rcx
    mov rsi,[rbp-16]
    movzx eax,byte [rsi+rcx]    ; x_last
    mov rdi,[rbp-8]
    add rdi,rax
    mov ecx,256
    sub ecx,eax
    mov rsi,[rbp-24]
    mov rax,[rbp-32]
    dec rax
    movzx eax,byte [rsi+rax]    ; y_last
    rep stosb
.done:
    pop r15
    pop r14
    pop r13
    pop rbx
    add rsp,64
    leave
    ret

; A3FilmGrain : applique le grain aux plans crops. r12=etat.
; Locaux : -8 info -16 w -24 h -32 cw -40 ch -48 subx -56 suby
; -64 mono -72 bd -80 gmin -88 gmax -96 scaling_shift
; -104 grain_shift -112 ar_shift -120 lag -128 minv -136 maxl
; -144 maxc -152 tmp -160 rng -168 strideY -176 strideC
; -184 lumaNum -192 ybase -200 set -208 chromaW -216 chromaH
; -224 i -232 j -240 plane -248 bx -256 ox -264 oy -272 s0
; -280 s1 -288 pos -296 dr -304 dc -312 cy/y -320 cx/x
; -328 stripeYbytes -336 stripeCbytes -344 setbytes
; -352 pox/avg -360 poy/orig -368 noise -376 merged
; -384 rows -392 cols -400 dstcol -408 templ q -416 stripe q
; -424 stride plane -432 psx -440 psy -448 tmp q
A3FilmGrain:
    push rbp
    mov rbp,rsp
    sub rsp,464                 ; locaux [rbp-8..-448], registres
    push rbx                    ; sauvegardes SOUS les locaux
    push r13
    push r14
    push r15
    mov rax,[r12+ST_INFO]
    mov [rbp-8],rax
    mov eax,[r12+ST_W]
    mov [rbp-16],rax
    mov eax,[r12+ST_H]
    mov [rbp-24],rax
    mov eax,[r12+ST_SUBX]
    mov [rbp-48],rax
    mov eax,[r12+ST_SUBY]
    mov [rbp-56],rax
    mov eax,[r12+ST_MONO]
    mov [rbp-64],rax
    mov eax,[r12+ST_DEPTH]
    mov [rbp-72],rax
    mov rax,[r12+ST_GRAIN_TMP]
    mov [rbp-152],rax
    ; cw/ch
    mov rax,[rbp-16]
    cmp qword [rbp-64],0
    jne .cwok
    cmp qword [rbp-48],0
    je .cwok
    inc rax
    shr rax,1
.cwok:
    mov [rbp-32],rax
    mov rax,[rbp-24]
    cmp qword [rbp-64],0
    jne .chok
    cmp qword [rbp-56],0
    je .chok
    inc rax
    shr rax,1
.chok:
    mov [rbp-40],rax
    ; GrainCenter/Min/Max, shifts, lag
    mov ecx,[rbp-72]
    sub ecx,8
    mov eax,128
    shl eax,cl                  ; GrainCenter
    mov edx,eax
    neg edx
    mov [rbp-80],rdx            ; GrainMin (signe etendu)
    mov ecx,[rbp-72]
    sub ecx,8
    mov edx,256
    shl edx,cl
    dec edx
    sub edx,eax
    mov [rbp-88],rdx            ; GrainMax
    mov rax,[rbp-8]
    mov eax,[rax+AV_GRAIN_SCALING_M8]
    add eax,8
    mov [rbp-96],rax            ; ScalingShift
    mov rax,[rbp-8]
    mov eax,[rax+AV_GRAIN_SCALE_SHIFT]
    add eax,12
    sub rax,[rbp-72]
    mov [rbp-104],rax           ; grain shift
    mov rax,[rbp-8]
    mov eax,[rax+AV_GRAIN_AR_SHIFT_M6]
    add eax,6
    mov [rbp-112],rax           ; ar shift
    mov rax,[rbp-8]
    mov eax,[rax+AV_GRAIN_AR_LAG]
    mov [rbp-120],rax
    ; clip ranges
    mov rax,[rbp-8]
    cmp dword [rax+AV_GRAIN_CLIP],0
    je .fullrange
    mov ecx,[rbp-72]
    sub ecx,8
    mov eax,16
    shl eax,cl
    mov [rbp-128],rax           ; minValue
    mov eax,235
    shl eax,cl
    mov [rbp-136],rax           ; maxLuma
    mov eax,240
    shl eax,cl
    mov [rbp-144],rax           ; maxChroma
    mov rax,[rbp-8]
    cmp dword [rax+AV_MC],0
    jne .rangesok
    mov rax,[rbp-136]
    mov [rbp-144],rax           ; MC_IDENTITY : maxChroma=maxLuma
    jmp .rangesok
.fullrange:
    mov qword [rbp-128],0
    mov ecx,[rbp-72]
    sub ecx,8
    mov eax,256
    shl eax,cl
    dec eax
    mov [rbp-136],rax
    mov [rbp-144],rax
.rangesok:
    ; strides / tailles stripes
    mov rax,[rbp-16]
    add rax,96
    mov [rbp-168],rax           ; strideY
    lea rax,[rax*2]
    imul rax,34
    mov [rbp-328],rax
    mov rax,[rbp-32]
    add rax,96
    mov [rbp-176],rax           ; strideC
    lea rax,[rax*2]
    imul rax,34
    mov [rbp-336],rax
    mov rax,[rbp-328]
    mov rcx,[rbp-336]
    lea rax,[rax+rcx*2]
    mov [rbp-344],rax           ; setbytes
    mov qword [rbp-208],82      ; chromaW
    cmp qword [rbp-48],0
    je .chwok
    mov qword [rbp-208],44
.chwok:
    mov qword [rbp-216],73      ; chromaH
    cmp qword [rbp-56],0
    je .chhok
    mov qword [rbp-216],38
.chhok:
    ; ---- template luma : bruit blanc gaussien ----
    mov rax,[rbp-8]
    mov eax,[rax+AV_GRAIN_SEED]
    mov [rbp-160],eax
    xor r13d,r13d               ; y
.lumay:
    cmp r13,73
    jae .lumadone
    xor r14d,r14d               ; x
.lumax:
    cmp r14,82
    jae .lumaxdone
    mov rax,[rbp-8]
    cmp dword [rax+AV_GRAIN_NUM_Y],0
    je .lumazero
    mov edx,11
    call A3GrainRand
    lea rcx,[A3_GAUSSIAN]
    movsx eax,word [rcx+rax*2]
    jmp .lumastore
.lumazero:
    xor eax,eax
.lumastore:
    mov ecx,[rbp-104]
    call A3Round2
    mov rcx,[rbp-152]
    mov rdx,r13
    imul rdx,164
    lea rcx,[rcx+rdx]
    mov [rcx+r14*2],ax
    inc r14
    jmp .lumax
.lumaxdone:
    inc r13
    jmp .lumay
.lumadone:
    ; ---- AR luma ----
    mov r13,3                   ; y
.arly:
    cmp r13,73
    jae .arldone
    mov r14,3                   ; x
.arlx:
    cmp r14,79
    jae .arlxdone
    mov qword [rbp-272],0       ; s
    mov qword [rbp-288],0       ; pos
    mov rax,[rbp-120]
    neg rax
    mov [rbp-296],rax           ; dr
.arldr:
    cmp qword [rbp-296],0
    jg .arlapply
    mov rax,[rbp-120]
    neg rax
    mov [rbp-304],rax           ; dc
.arldc:
    mov rax,[rbp-304]
    cmp rax,[rbp-120]
    jg .arldrnext
    cmp qword [rbp-296],0
    jne .arlterm
    cmp qword [rbp-304],0
    je .arlapply                ; centre : break spec
.arlterm:
    mov rax,[rbp-8]
    mov rcx,[rbp-288]
    movzx eax,byte [rax+AV_GRAIN_AR_Y+rcx]
    sub eax,128                 ; c
    mov r8d,eax
    mov rcx,[rbp-152]
    mov rdx,r13
    add rdx,[rbp-296]
    imul rdx,164
    lea rcx,[rcx+rdx]
    mov rdx,r14
    add rdx,[rbp-304]
    movsx eax,word [rcx+rdx*2]
    imul eax,r8d
    movsxd rax,eax
    add [rbp-272],rax
    inc qword [rbp-288]
    inc qword [rbp-304]
    jmp .arldc
.arldrnext:
    inc qword [rbp-296]
    jmp .arldr
.arlapply:
    mov eax,[rbp-272]
    mov ecx,[rbp-112]
    call A3Round2
    mov rcx,[rbp-152]
    mov rdx,r13
    imul rdx,164
    lea rcx,[rcx+rdx]
    movsx edx,word [rcx+r14*2]
    add eax,edx
    call A3GrainClipG
    mov rcx,[rbp-152]
    mov rdx,r13
    imul rdx,164
    lea rcx,[rcx+rdx]
    mov [rcx+r14*2],ax
    inc r14
    jmp .arlx
.arlxdone:
    inc r13
    jmp .arly
.arldone:
    cmp qword [rbp-64],0
    jne .luts                   ; mono : pas de chroma
    ; ---- templates chroma : bruit blanc Cb puis Cr ----
    mov qword [rbp-240],1       ; plane
.chromafill:
    cmp qword [rbp-240],3
    jae .chromafilldone
    mov rax,[rbp-8]
    mov eax,[rax+AV_GRAIN_SEED]
    cmp qword [rbp-240],1
    je .cbseed
    xor eax,0x49d8
    jmp .seedok
.cbseed:
    xor eax,0xb524
.seedok:
    mov [rbp-160],eax
    ; enabled = num points > 0 ou chroma_from_luma
    mov qword [rbp-448],0
    mov rax,[rbp-8]
    cmp dword [rax+AV_GRAIN_CHROMA_FROM_LUMA],0
    jne .chenabled
    cmp qword [rbp-240],1
    je .chcbnum
    cmp dword [rax+AV_GRAIN_NUM_CR],0
    je .chfill
    jmp .chenabled
.chcbnum:
    cmp dword [rax+AV_GRAIN_NUM_CB],0
    je .chfill
.chenabled:
    mov qword [rbp-448],1
.chfill:
    xor r13d,r13d               ; y
.chy:
    cmp r13,[rbp-216]
    jae .chydone
    xor r14d,r14d               ; x
.chx:
    cmp r14,[rbp-208]
    jae .chxdone
    cmp qword [rbp-448],0
    je .chzero
    mov edx,11
    call A3GrainRand
    lea rcx,[A3_GAUSSIAN]
    movsx eax,word [rcx+rax*2]
    jmp .chstore
.chzero:
    xor eax,eax
.chstore:
    mov ecx,[rbp-104]
    call A3Round2
    mov rcx,[rbp-152]
    add rcx,GT_CB
    cmp qword [rbp-240],1
    je .chptr
    add rcx,GT_CR-GT_CB
.chptr:
    mov rdx,r13
    imul rdx,164
    lea rcx,[rcx+rdx]
    mov [rcx+r14*2],ax
    inc r14
    jmp .chx
.chxdone:
    inc r13
    jmp .chy
.chydone:
    inc qword [rbp-240]
    jmp .chromafill
.chromafilldone:
    ; ---- AR chroma (Cb et Cr ensemble, correlation luma) ----
    mov r13,3                   ; y
.arcy:
    cmp r13,[rbp-216]
    jae .arcydone
    mov r14,3                   ; x
.arcx:
    mov rax,[rbp-208]
    sub rax,3
    cmp r14,rax
    jae .arcxdone
    mov qword [rbp-272],0       ; s0
    mov qword [rbp-280],0       ; s1
    mov qword [rbp-288],0       ; pos
    mov rax,[rbp-120]
    neg rax
    mov [rbp-296],rax           ; dr
.arcdr:
    cmp qword [rbp-296],0
    jg .arcapply
    mov rax,[rbp-120]
    neg rax
    mov [rbp-304],rax           ; dc
.arcdc:
    mov rax,[rbp-304]
    cmp rax,[rbp-120]
    jg .arcdrnext
    ; c0/c1 au pos courant (centre inclus, spec)
    mov rax,[rbp-8]
    mov rcx,[rbp-288]
    movzx eax,byte [rax+AV_GRAIN_AR_CB+rcx]
    sub eax,128
    mov [rbp-352],rax           ; c0 (signe etendu via mov eax)
    mov rax,[rbp-8]
    mov rcx,[rbp-288]
    movzx eax,byte [rax+AV_GRAIN_AR_CR+rcx]
    sub eax,128
    mov [rbp-360],rax           ; c1
    cmp qword [rbp-296],0
    jne .arcterm
    cmp qword [rbp-304],0
    jne .arcterm
    ; centre : correlation luma si num_y_points > 0
    mov rax,[rbp-8]
    cmp dword [rax+AV_GRAIN_NUM_Y],0
    je .arcapply
    mov rax,r14
    sub rax,3
    mov ecx,[rbp-48]
    shl rax,cl
    add rax,3
    mov [rbp-368],rax           ; lumaX
    mov rax,r13
    sub rax,3
    mov ecx,[rbp-56]
    shl rax,cl
    add rax,3
    mov [rbp-376],rax           ; lumaY
    mov qword [rbp-448],0       ; luma somme
    xor r15d,r15d               ; i
.arci:
    cmp r15,[rbp-56]
    ja .arcidone
    xor ebx,ebx                 ; j (rbx preserve par helpers)
.arcj:
    cmp rbx,[rbp-48]
    ja .arcjdone
    mov rcx,[rbp-152]
    mov rdx,[rbp-376]
    add rdx,r15
    imul rdx,164
    lea rcx,[rcx+rdx]
    mov rdx,[rbp-368]
    add rdx,rbx
    movsx eax,word [rcx+rdx*2]
    movsxd rax,eax
    add [rbp-448],rax
    inc rbx
    jmp .arcj
.arcjdone:
    inc r15
    jmp .arci
.arcidone:
    mov eax,[rbp-448]
    mov ecx,[rbp-48]
    add ecx,[rbp-56]
    call A3Round2               ; luma moyenne
    mov r8d,eax
    imul eax,[rbp-352]
    movsxd rax,eax
    add [rbp-272],rax
    mov eax,r8d
    imul eax,[rbp-360]
    movsxd rax,eax
    add [rbp-280],rax
    jmp .arcapply
.arcterm:
    mov rcx,[rbp-152]
    add rcx,GT_CB
    mov rdx,r13
    add rdx,[rbp-296]
    imul rdx,164
    lea rcx,[rcx+rdx]
    mov rdx,r14
    add rdx,[rbp-304]
    movsx eax,word [rcx+rdx*2]
    imul eax,[rbp-352]
    movsxd rax,eax
    add [rbp-272],rax
    mov rcx,[rbp-152]
    add rcx,GT_CR
    mov rdx,r13
    add rdx,[rbp-296]
    imul rdx,164
    lea rcx,[rcx+rdx]
    mov rdx,r14
    add rdx,[rbp-304]
    movsx eax,word [rcx+rdx*2]
    imul eax,[rbp-360]
    movsxd rax,eax
    add [rbp-280],rax
    inc qword [rbp-288]
    inc qword [rbp-304]
    jmp .arcdc
.arcdrnext:
    inc qword [rbp-296]
    jmp .arcdr
.arcapply:
    mov eax,[rbp-272]
    mov ecx,[rbp-112]
    call A3Round2
    mov rcx,[rbp-152]
    add rcx,GT_CB
    mov rdx,r13
    imul rdx,164
    lea rcx,[rcx+rdx]
    movsx edx,word [rcx+r14*2]
    add eax,edx
    call A3GrainClipG
    mov rcx,[rbp-152]
    add rcx,GT_CB
    mov rdx,r13
    imul rdx,164
    lea rcx,[rcx+rdx]
    mov [rcx+r14*2],ax
    mov eax,[rbp-280]
    mov ecx,[rbp-112]
    call A3Round2
    mov rcx,[rbp-152]
    add rcx,GT_CR
    mov rdx,r13
    imul rdx,164
    lea rcx,[rcx+rdx]
    movsx edx,word [rcx+r14*2]
    add eax,edx
    call A3GrainClipG
    mov rcx,[rbp-152]
    add rcx,GT_CR
    mov rdx,r13
    imul rdx,164
    lea rcx,[rcx+rdx]
    mov [rcx+r14*2],ax
    inc r14
    jmp .arcx
.arcxdone:
    inc r13
    jmp .arcy
.arcydone:
.luts:
    ; ---- ScalingLut[3] ----
    mov rdi,[rbp-152]
    add rdi,GT_LUT
    mov rsi,[rbp-8]
    add rsi,AV_GRAIN_Y_VAL
    mov rdx,[rbp-8]
    add rdx,AV_GRAIN_Y_SCALE
    mov rax,[rbp-8]
    mov ecx,[rax+AV_GRAIN_NUM_Y]
    call A3GrainLutBuild
    ; plane 1 : y si chroma_from_luma sinon cb
    mov rax,[rbp-8]
    cmp dword [rax+AV_GRAIN_CHROMA_FROM_LUMA],0
    jne .lut1y
    mov rdi,[rbp-152]
    add rdi,GT_LUT+256
    mov rsi,[rbp-8]
    add rsi,AV_GRAIN_CB_VAL
    mov rdx,[rbp-8]
    add rdx,AV_GRAIN_CB_SCALE
    mov rax,[rbp-8]
    mov ecx,[rax+AV_GRAIN_NUM_CB]
    call A3GrainLutBuild
    jmp .lut2
.lut1y:
    mov rdi,[rbp-152]
    add rdi,GT_LUT+256
    mov rsi,[rbp-8]
    add rsi,AV_GRAIN_Y_VAL
    mov rdx,[rbp-8]
    add rdx,AV_GRAIN_Y_SCALE
    mov rax,[rbp-8]
    mov ecx,[rax+AV_GRAIN_NUM_Y]
    call A3GrainLutBuild
.lut2:
    mov rax,[rbp-8]
    cmp dword [rax+AV_GRAIN_CHROMA_FROM_LUMA],0
    jne .lut2y
    mov rdi,[rbp-152]
    add rdi,GT_LUT+512
    mov rsi,[rbp-8]
    add rsi,AV_GRAIN_CR_VAL
    mov rdx,[rbp-8]
    add rdx,AV_GRAIN_CR_SCALE
    mov rax,[rbp-8]
    mov ecx,[rax+AV_GRAIN_NUM_CR]
    call A3GrainLutBuild
    jmp .stripes
.lut2y:
    mov rdi,[rbp-152]
    add rdi,GT_LUT+512
    mov rsi,[rbp-8]
    add rsi,AV_GRAIN_Y_VAL
    mov rdx,[rbp-8]
    add rdx,AV_GRAIN_Y_SCALE
    mov rax,[rbp-8]
    mov ecx,[rax+AV_GRAIN_NUM_Y]
    call A3GrainLutBuild
.stripes:
    mov qword [rbp-184],0       ; lumaNum
    mov qword [rbp-192],0       ; ybase
.stripe:
    mov rax,[rbp-192]
    cmp rax,[rbp-24]
    jae .stripesdone
    mov rax,[rbp-184]
    and rax,1
    mov [rbp-200],rax           ; set courant
    ; graine stripe
    mov rax,[rbp-8]
    mov eax,[rax+AV_GRAIN_SEED]
    mov rcx,[rbp-184]
    imul rcx,37
    add rcx,178
    and ecx,255
    shl ecx,8
    xor eax,ecx
    mov rcx,[rbp-184]
    imul rcx,173
    add rcx,105
    and ecx,255
    xor eax,ecx
    mov [rbp-160],eax
    mov qword [rbp-248],0       ; bx (x spec, pas 16)
.bx:
    mov rax,[rbp-16]
    inc rax
    shr rax,1                   ; (w+1)/2
    cmp [rbp-248],rax
    jae .bxdone
    mov edx,8
    call A3GrainRand
    mov ecx,eax
    shr ecx,4
    mov [rbp-256],rcx           ; offsetX
    and eax,15
    mov [rbp-264],rax           ; offsetY
    mov qword [rbp-240],0       ; plane
.blockplane:
    mov rax,3
    cmp qword [rbp-64],0
    je .bpmax
    mov rax,1
.bpmax:
    cmp [rbp-240],rax
    jae .blockplanedone
    ; psx/psy
    mov qword [rbp-432],0
    mov qword [rbp-440],0
    cmp qword [rbp-240],0
    je .bpsubs
    mov rax,[rbp-48]
    mov [rbp-432],rax
    mov rax,[rbp-56]
    mov [rbp-440],rax
.bpsubs:
    ; pox/poy
    cmp qword [rbp-432],0
    je .pox0
    mov rax,[rbp-256]
    add rax,6
    jmp .poxok
.pox0:
    mov rax,[rbp-256]
    lea rax,[rax*2+9]
.poxok:
    mov [rbp-352],rax
    cmp qword [rbp-440],0
    je .poy0
    mov rax,[rbp-264]
    add rax,6
    jmp .poyok
.poy0:
    mov rax,[rbp-264]
    lea rax,[rax*2+9]
.poyok:
    mov [rbp-360],rax
    ; rows/cols/dstcol/stride/template/stripe
    mov eax,34
    mov ecx,[rbp-440]
    shr eax,cl
    mov [rbp-384],rax           ; rows
    mov eax,34
    mov ecx,[rbp-432]
    shr eax,cl
    mov [rbp-392],rax           ; cols
    cmp qword [rbp-432],0
    je .dst0
    mov rax,[rbp-248]
    mov [rbp-400],rax
    jmp .dstok
.dst0:
    mov rax,[rbp-248]
    lea rax,[rax*2]
    mov [rbp-400],rax
.dstok:
    mov rax,[rbp-168]
    cmp qword [rbp-240],0
    je .strideok
    mov rax,[rbp-176]
.strideok:
    mov [rbp-424],rax
    mov rax,[rbp-152]
    cmp qword [rbp-240],0
    je .templok
    add rax,GT_CB
    cmp qword [rbp-240],1
    je .templok
    add rax,GT_CR-GT_CB
.templok:
    mov [rbp-408],rax
    mov edx,[rbp-240]
    mov ecx,[rbp-200]
    call A3GrainStripePtr
    mov [rbp-416],rax
    mov qword [rbp-224],0       ; i
.bpi:
    mov rax,[rbp-224]
    cmp rax,[rbp-384]
    jae .bpidone
    mov qword [rbp-232],0       ; j
.bpj:
    mov rax,[rbp-232]
    cmp rax,[rbp-392]
    jae .bpjdone
    mov rcx,[rbp-408]
    mov rdx,[rbp-360]
    add rdx,[rbp-224]
    imul rdx,164
    lea rcx,[rcx+rdx]
    mov rdx,[rbp-352]
    add rdx,[rbp-232]
    movsx eax,word [rcx+rdx*2]  ; g
    mov [rbp-368],rax           ; (signe etendu par movsx eax? non :
                                ;  eax ecrit, rax zero-etendu ; usage
                                ;  dword uniquement ci-dessous)
    ; overlap horizontal
    mov rax,[rbp-8]
    cmp dword [rax+AV_GRAIN_OVERLAP],0
    je .bpstore
    cmp qword [rbp-248],0
    je .bpstore
    cmp qword [rbp-432],0
    jne .bpsubx
    cmp qword [rbp-232],2
    jae .bpstore
    ; old = stripe[i][dstcol+j]
    mov rcx,[rbp-416]
    mov rdx,[rbp-224]
    imul rdx,[rbp-424]
    add rdx,[rbp-400]
    add rdx,[rbp-232]
    movsx eax,word [rcx+rdx*2]
    cmp qword [rbp-232],0
    je .bpw0
    imul eax,17
    mov edx,[rbp-368]
    imul edx,27
    add eax,edx
    jmp .bpblend
.bpw0:
    imul eax,27
    mov edx,[rbp-368]
    imul edx,17
    add eax,edx
    jmp .bpblend
.bpsubx:
    cmp qword [rbp-232],0
    jne .bpstore
    mov rcx,[rbp-416]
    mov rdx,[rbp-224]
    imul rdx,[rbp-424]
    add rdx,[rbp-400]
    movsx eax,word [rcx+rdx*2]
    imul eax,23
    mov edx,[rbp-368]
    imul edx,22
    add eax,edx
.bpblend:
    mov ecx,5
    call A3Round2
    call A3GrainClipG
    mov [rbp-368],rax
.bpstore:
    mov rcx,[rbp-416]
    mov rdx,[rbp-224]
    imul rdx,[rbp-424]
    add rdx,[rbp-400]
    add rdx,[rbp-232]
    mov eax,[rbp-368]
    mov [rcx+rdx*2],ax
    inc qword [rbp-232]
    jmp .bpj
.bpjdone:
    inc qword [rbp-224]
    jmp .bpi
.bpidone:
    inc qword [rbp-240]
    jmp .blockplane
.blockplanedone:
    add qword [rbp-248],16
    jmp .bx
.bxdone:
    ; ---- ajout chroma de la stripe (avant luma) ----
    cmp qword [rbp-64],0
    jne .applyluma
    mov rax,[rbp-192]
    mov ecx,[rbp-56]
    shr rax,cl
    mov [rbp-312],rax           ; cy = ybase>>suby
    mov [rbp-448],rax           ; cy0
.cy:
    ; hauteur stripe chroma = 32>>suby
    mov eax,32
    mov ecx,[rbp-56]
    shr eax,cl
    add rax,[rbp-448]
    cmp rax,[rbp-40]
    jbe .cymax
    mov rax,[rbp-40]
.cymax:
    cmp [rbp-312],rax
    jae .cydone
    mov qword [rbp-320],0       ; cx
.cx:
    mov rax,[rbp-320]
    cmp rax,[rbp-32]
    jae .cxdone
    ; averageLuma (origine)
    mov rax,[rbp-312]
    mov ecx,[rbp-56]
    shl rax,cl                  ; lumaY
    mov r13,rax
    mov rax,[rbp-320]
    mov ecx,[rbp-48]
    shl rax,cl                  ; lumaX
    mov r14,rax
    mov rcx,[r12+ST_OUTY]
    mov rdx,r13
    imul rdx,[rbp-16]
    add rdx,r14
    movzx eax,word [rcx+rdx*2]
    cmp qword [rbp-48],0
    je .avgok
    mov [rbp-352],rax
    mov rax,r14
    inc rax
    mov rcx,[rbp-16]
    dec rcx
    cmp rax,rcx
    jbe .nextx
    mov rax,rcx
.nextx:
    mov rcx,[r12+ST_OUTY]
    mov rdx,r13
    imul rdx,[rbp-16]
    add rdx,rax
    movzx eax,word [rcx+rdx*2]
    add eax,[rbp-352]
    mov ecx,1
    call A3Round2
.avgok:
    mov [rbp-352],rax           ; averageLuma
    mov qword [rbp-240],1       ; plane chroma
.cplane:
    cmp qword [rbp-240],3
    jae .cplanedone
    ; enabled ?
    mov rax,[rbp-8]
    cmp dword [rax+AV_GRAIN_CHROMA_FROM_LUMA],0
    jne .cenabled
    cmp qword [rbp-240],1
    je .ccbnum
    cmp dword [rax+AV_GRAIN_NUM_CR],0
    je .cnext
    jmp .cenabled
.ccbnum:
    cmp dword [rax+AV_GRAIN_NUM_CB],0
    je .cnext
.cenabled:
    ; noise stripe courant + overlap vertical
    mov rax,[rbp-312]
    sub rax,[rbp-448]
    mov [rbp-224],rax           ; i
    mov edx,[rbp-240]
    mov ecx,[rbp-200]
    call A3GrainStripePtr
    mov rcx,rax
    mov rdx,[rbp-224]
    imul rdx,[rbp-176]
    add rdx,[rbp-320]
    movsx eax,word [rcx+rdx*2]
    mov [rbp-368],rax           ; noise (dword)
    mov rax,[rbp-8]
    cmp dword [rax+AV_GRAIN_OVERLAP],0
    je .cnoiseok
    cmp qword [rbp-184],0
    je .cnoiseok
    cmp qword [rbp-56],0
    jne .csuby
    cmp qword [rbp-224],2
    jae .cnoiseok
    mov edx,[rbp-240]
    mov ecx,[rbp-200]
    xor ecx,1
    call A3GrainStripePtr
    mov rcx,rax
    mov rdx,[rbp-224]
    add rdx,32
    imul rdx,[rbp-176]
    add rdx,[rbp-320]
    movsx eax,word [rcx+rdx*2]  ; old
    cmp qword [rbp-224],0
    je .cvw0
    imul eax,17
    mov edx,[rbp-368]
    imul edx,27
    add eax,edx
    jmp .cvblend
.cvw0:
    imul eax,27
    mov edx,[rbp-368]
    imul edx,17
    add eax,edx
    jmp .cvblend
.csuby:
    cmp qword [rbp-224],1
    jae .cnoiseok
    mov edx,[rbp-240]
    mov ecx,[rbp-200]
    xor ecx,1
    call A3GrainStripePtr
    mov rcx,rax
    mov rdx,16
    imul rdx,[rbp-176]
    add rdx,[rbp-320]
    movsx eax,word [rcx+rdx*2]
    imul eax,23
    mov edx,[rbp-368]
    imul edx,22
    add eax,edx
.cvblend:
    mov ecx,5
    call A3Round2
    call A3GrainClipG
    mov [rbp-368],rax
.cnoiseok:
    ; orig + merged
    mov rcx,[r12+ST_OUTU]
    cmp qword [rbp-240],1
    je .cout
    mov rcx,[r12+ST_OUTV]
.cout:
    mov rdx,[rbp-312]
    imul rdx,[rbp-32]
    add rdx,[rbp-320]
    movzx eax,word [rcx+rdx*2]
    mov [rbp-360],rax           ; orig
    mov rax,[rbp-8]
    cmp dword [rax+AV_GRAIN_CHROMA_FROM_LUMA],0
    je .cmerged
    mov rax,[rbp-352]
    mov [rbp-376],rax           ; merged = averageLuma
    jmp .cscale
.cmerged:
    ; combined = avg*(luma_mult-128) + orig*(mult-128)
    mov rax,[rbp-8]
    cmp qword [rbp-240],1
    je .ccbmult
    mov eax,[rax+AV_GRAIN_CR_LUMA_MULT]
    sub eax,128
    imul eax,[rbp-352]
    mov [rbp-376],rax
    mov rax,[rbp-8]
    mov eax,[rax+AV_GRAIN_CR_MULT]
    sub eax,128
    imul eax,[rbp-360]
    add [rbp-376],eax
    mov rax,[rbp-8]
    mov eax,[rax+AV_GRAIN_CR_OFFSET]
    jmp .coffset
.ccbmult:
    mov eax,[rax+AV_GRAIN_CB_LUMA_MULT]
    sub eax,128
    imul eax,[rbp-352]
    mov [rbp-376],rax
    mov rax,[rbp-8]
    mov eax,[rax+AV_GRAIN_CB_MULT]
    sub eax,128
    imul eax,[rbp-360]
    add [rbp-376],eax
    mov rax,[rbp-8]
    mov eax,[rax+AV_GRAIN_CB_OFFSET]
.coffset:
    sub eax,256
    mov ecx,[rbp-72]
    sub ecx,8
    shl eax,cl                  ; (offset-256)<<(bd-8)
    mov edx,[rbp-376]
    sar edx,6                   ; combined>>6
    add eax,edx
    ; Clip1
    cmp eax,0
    jge .ccliphi
    xor eax,eax
.ccliphi:
    mov ecx,[rbp-72]
    mov edx,1
    shl edx,cl
    dec edx
    cmp eax,edx
    jle .cclipok
    mov eax,edx
.cclipok:
    mov [rbp-376],rax           ; merged
.cscale:
    mov eax,[rbp-376]
    mov edx,[rbp-240]
    call A3GrainScaleLut
    imul eax,[rbp-368]          ; scale * noise
    mov ecx,[rbp-96]
    call A3Round2
    add eax,[rbp-360]           ; orig + noise
    cmp eax,[rbp-128]
    jge .cstorehi
    mov eax,[rbp-128]
.cstorehi:
    cmp eax,[rbp-144]
    jle .cstore
    mov eax,[rbp-144]
.cstore:
    mov rcx,[r12+ST_OUTU]
    cmp qword [rbp-240],1
    je .cstoreptr
    mov rcx,[r12+ST_OUTV]
.cstoreptr:
    mov rdx,[rbp-312]
    imul rdx,[rbp-32]
    add rdx,[rbp-320]
    mov [rcx+rdx*2],ax
.cnext:
    inc qword [rbp-240]
    jmp .cplane
.cplanedone:
    inc qword [rbp-320]
    jmp .cx
.cxdone:
    inc qword [rbp-312]
    jmp .cy
.cydone:
.applyluma:
    mov rax,[rbp-8]
    cmp dword [rax+AV_GRAIN_NUM_Y],0
    je .stripedone
    mov rax,[rbp-192]
    mov [rbp-312],rax           ; y
.ly:
    mov rax,[rbp-192]
    add rax,32
    cmp rax,[rbp-24]
    jbe .lymax
    mov rax,[rbp-24]
.lymax:
    cmp [rbp-312],rax
    jae .lydone
    mov qword [rbp-320],0       ; x
.lx:
    mov rax,[rbp-320]
    cmp rax,[rbp-16]
    jae .lxdone
    mov rax,[rbp-312]
    sub rax,[rbp-192]
    mov [rbp-224],rax           ; i
    xor edx,edx
    mov ecx,[rbp-200]
    call A3GrainStripePtr
    mov rcx,rax
    mov rdx,[rbp-224]
    imul rdx,[rbp-168]
    add rdx,[rbp-320]
    movsx eax,word [rcx+rdx*2]
    mov [rbp-368],rax           ; noise
    mov rax,[rbp-8]
    cmp dword [rax+AV_GRAIN_OVERLAP],0
    je .lnoiseok
    cmp qword [rbp-184],0
    je .lnoiseok
    cmp qword [rbp-224],2
    jae .lnoiseok
    xor edx,edx
    mov ecx,[rbp-200]
    xor ecx,1
    call A3GrainStripePtr
    mov rcx,rax
    mov rdx,[rbp-224]
    add rdx,32
    imul rdx,[rbp-168]
    add rdx,[rbp-320]
    movsx eax,word [rcx+rdx*2]
    cmp qword [rbp-224],0
    je .lvw0
    imul eax,17
    mov edx,[rbp-368]
    imul edx,27
    add eax,edx
    jmp .lvblend
.lvw0:
    imul eax,27
    mov edx,[rbp-368]
    imul edx,17
    add eax,edx
.lvblend:
    mov ecx,5
    call A3Round2
    call A3GrainClipG
    mov [rbp-368],rax
.lnoiseok:
    mov rcx,[r12+ST_OUTY]
    mov rdx,[rbp-312]
    imul rdx,[rbp-16]
    add rdx,[rbp-320]
    movzx eax,word [rcx+rdx*2]
    mov [rbp-360],rax           ; orig
    mov edx,0
    call A3GrainScaleLut        ; eax=orig deja
    imul eax,[rbp-368]
    mov ecx,[rbp-96]
    call A3Round2
    add eax,[rbp-360]
    cmp eax,[rbp-128]
    jge .lstorehi
    mov eax,[rbp-128]
.lstorehi:
    cmp eax,[rbp-136]
    jle .lstore
    mov eax,[rbp-136]
.lstore:
    mov rcx,[r12+ST_OUTY]
    mov rdx,[rbp-312]
    imul rdx,[rbp-16]
    add rdx,[rbp-320]
    mov [rcx+rdx*2],ax
    inc qword [rbp-320]
    jmp .lx
.lxdone:
    inc qword [rbp-312]
    jmp .ly
.lydone:
.stripedone:
    add qword [rbp-192],32
    inc qword [rbp-184]
    jmp .stripe
.stripesdone:
    ; trace type 20 (fusion v55 : 18=palette SCT)
    mov edi,20
    mov rax,[rbp-8]
    mov esi,[rax+AV_GRAIN_SEED]
    mov edx,[rax+AV_GRAIN_NUM_Y]
    mov ecx,[rax+AV_GRAIN_NUM_CB]
    shl ecx,8
    or edx,ecx
    mov ecx,[rax+AV_GRAIN_NUM_CR]
    shl ecx,16
    or edx,ecx
    mov ecx,[rax+AV_GRAIN_CHROMA_FROM_LUMA]
    shl ecx,24
    or edx,ecx
    mov ecx,[rax+AV_GRAIN_AR_LAG]
    mov r8d,[rax+AV_GRAIN_SCALING_M8]
    shl r8d,8
    or ecx,r8d
    mov r8d,[rax+AV_GRAIN_AR_SHIFT_M6]
    shl r8d,16
    or ecx,r8d
    mov r8d,[rax+AV_GRAIN_SCALE_SHIFT]
    shl r8d,24
    or ecx,r8d
    mov r8d,[rax+AV_GRAIN_OVERLAP]
    mov r9d,[rax+AV_GRAIN_CLIP]
    shl r9d,8
    or r8d,r9d
    mov r9d,[rbp-16]
    mov r10d,[rbp-24]
    xor r11d,r11d
    call A3Trace8
    pop r15
    pop r14
    pop r13
    pop rbx
    add rsp,464
    leave
    ret

section .rdata
; Gaussian_Sequence[2048] normative AV1 (spec, tables
; additionnelles) : echantillons gaussiens moyenne ~0, ecart-type
; ~512, bornes [-2048,2047], multiples de 4. Transcription
; controlee : tete 56,568,-180,... queue ...,944,428,-484,
; min -1752 max 1688 moyenne 0,55 ecart-type 511,5 ; preuve
; finale MAE=0 vs dav1d (test_avif_grain.py).
A3_GAUSSIAN:
    dw 56,568,-180,172,124,-84,172,-64,-900,24,820,224,1248,996,272,-8
    dw -916,-388,-732,-104,-188,800,112,-652,-320,-376,140,-252,492,-168,44,-788
    dw 588,-584,500,-228,12,680,272,-476,972,-100,652,368,432,-196,-720,-192
    dw 1000,-332,652,-136,-552,-604,-4,192,-220,-136,1000,-52,372,-96,-624,124
    dw -24,396,540,-12,-104,640,464,244,-208,-84,368,-528,-740,248,-968,-848
    dw 608,376,-60,-292,-40,-156,252,-292,248,224,-280,400,-244,244,-60,76
    dw -80,212,532,340,128,-36,824,-352,-60,-264,-96,-612,416,-704,220,-204
    dw 640,-160,1220,-408,900,336,20,-336,-96,-792,304,48,-28,-1232,-1172,-448
    dw 104,-292,-520,244,60,-948,0,-708,268,108,356,-548,488,-344,-136,488
    dw -196,-224,656,-236,-1128,60,4,140,276,-676,-376,168,-108,464,8,564
    dw 64,240,308,-300,-400,-456,-136,56,120,-408,-116,436,504,-232,328,844
    dw -164,-84,784,-168,232,-224,348,-376,128,568,96,-1244,-288,276,848,832
    dw -360,656,464,-384,-332,-356,728,-388,160,-192,468,296,224,140,-776,-100
    dw 280,4,196,44,-36,-648,932,16,1428,28,528,808,772,20,268,88
    dw -332,-284,124,-384,-448,208,-228,-1044,-328,660,380,-148,-300,588,240,540
    dw 28,136,-88,-436,256,296,-1000,1400,0,-48,1056,-136,264,-528,-1108,632
    dw -484,-592,-344,796,124,-668,-768,388,1296,-232,-188,-200,-288,-4,308,100
    dw -168,256,-500,204,-508,648,-136,372,-272,-120,-1004,-552,-548,-384,548,-296
    dw 428,-108,-8,-912,-324,-224,-88,-112,-220,-100,996,-796,548,360,-216,180
    dw 428,-200,-212,148,96,148,284,216,-412,-320,120,-300,-384,-604,-572,-332
    dw -8,-180,-176,696,116,-88,628,76,44,-516,240,-208,-40,100,-592,344
    dw -308,-452,-228,20,916,-1752,-136,-340,-804,140,40,512,340,248,184,-492
    dw 896,-156,932,-628,328,-688,-448,-616,-752,-100,560,-1020,180,-800,-64,76
    dw 576,1068,396,660,552,-108,-28,320,-628,312,-92,-92,-472,268,16,560
    dw 516,-672,-52,492,-100,260,384,284,292,304,-148,88,-152,1012,1064,-228
    dw 164,-376,-684,592,-392,156,196,-524,-64,-884,160,-176,636,648,404,-396
    dw -436,864,424,-728,988,-604,904,-592,296,-224,536,-176,-920,436,-48,1176
    dw -884,416,-776,-824,-884,524,-548,-564,-68,-164,-96,692,364,-692,-1012,-68
    dw 260,-480,876,-1116,452,-332,-352,892,-1088,1220,-676,12,-292,244,496,372
    dw -32,280,200,112,-440,-96,24,-644,-184,56,-432,224,-980,272,-260,144
    dw -436,420,356,364,-528,76,172,-744,-368,404,-752,-416,684,-688,72,540
    dw 416,92,444,480,-72,-1416,164,-1172,-68,24,424,264,1040,128,-912,-524
    dw -356,64,876,-12,4,-88,532,272,-524,320,276,-508,940,24,-400,-120
    dw 756,60,236,-412,100,376,-484,400,-100,-740,-108,-260,328,-268,224,-200
    dw -416,184,-604,-564,-20,296,60,892,-888,60,164,68,-760,216,-296,904
    dw -336,-28,404,-356,-568,-208,-1480,-512,296,328,-360,-164,-1560,-776,1156,-428
    dw 164,-504,-112,120,-216,-148,-264,308,32,64,-72,72,116,176,-64,-272
    dw 460,-536,-784,-280,348,108,-752,-132,524,-540,-776,116,-296,-1196,-288,-560
    dw 1040,-472,116,-848,-1116,116,636,696,284,-176,1016,204,-864,-648,-248,356
    dw 972,-584,-204,264,880,528,-24,-184,116,448,-144,828,524,212,-212,52
    dw 12,200,268,-488,-404,-880,824,-672,-40,908,-248,500,716,-576,492,-576
    dw 16,720,-108,384,124,344,280,576,-500,252,104,-308,196,-188,-8,1268
    dw 296,1032,-1196,436,316,372,-432,-200,-660,704,-224,596,-132,268,32,-452
    dw 884,104,-1008,424,-1348,-280,4,-1168,368,476,696,300,-8,24,180,-592
    dw -196,388,304,500,724,-160,244,-84,272,-256,-420,320,208,-144,-156,156
    dw 364,452,28,540,316,220,-644,-248,464,72,360,32,-388,496,-680,-48
    dw 208,-116,-408,60,-604,-392,548,-840,784,-460,656,-544,-388,-264,908,-800
    dw -628,-612,-568,572,-220,164,288,-16,-308,308,-112,-636,-760,280,-668,432
    dw 364,240,-196,604,340,384,196,592,-44,-500,432,-580,-132,636,-76,392
    dw 4,-412,540,508,328,-356,-36,16,-220,-64,-248,-60,24,-192,368,1040
    dw 92,-24,-1044,-32,40,104,148,192,-136,-520,56,-816,-224,732,392,356
    dw 212,-80,-424,-1008,-324,588,-1496,576,460,-816,-848,56,-580,-92,-1372,-112
    dw -496,200,364,52,-140,48,-48,-60,84,72,40,132,-356,-268,-104,-284
    dw -404,732,-520,164,-304,-540,120,328,-76,-460,756,388,588,236,-436,-72
    dw -176,-404,-316,-148,716,-604,404,-72,-88,-888,-68,944,88,-220,-344,960
    dw 472,460,-232,704,120,832,-228,692,-508,132,-476,844,-748,-364,-44,1116
    dw -1104,-1056,76,428,552,-692,60,356,96,-384,-188,-612,-576,736,508,892
    dw 352,-1132,504,-24,-352,324,332,-600,-312,292,508,-144,-8,484,48,284
    dw -260,-240,256,-100,-292,-204,-44,472,-204,908,-188,-1000,-256,92,1164,-392
    dw 564,356,652,-28,-884,256,484,-192,760,-176,376,-524,-452,-436,860,-736
    dw 212,124,504,-476,468,76,-472,552,-692,-944,-620,740,-240,400,132,20
    dw 192,-196,264,-668,-1012,-60,296,-316,-828,76,-156,284,-768,-448,-832,148
    dw 248,652,616,1236,288,-328,-400,-124,588,220,520,-696,1032,768,-740,-92
    dw -272,296,448,-464,412,-200,392,440,-200,264,-152,-260,320,1032,216,320
    dw -8,-64,156,-1016,1084,1172,536,484,-432,132,372,-52,-256,84,116,-352
    dw 48,116,304,-384,412,924,-300,528,628,180,648,44,-980,-220,1320,48
    dw 332,748,524,-268,-720,540,-276,564,-344,-208,-196,436,896,88,-392,132
    dw 80,-964,-288,568,56,-48,-456,888,8,552,-156,-292,948,288,128,-716
    dw -292,1192,-152,876,352,-600,-260,-812,-468,-28,-120,-32,-44,1284,496,192
    dw 464,312,-76,-516,-380,-456,-1012,-48,308,-156,36,492,-156,-808,188,1652
    dw 68,-120,-116,316,160,-140,352,808,-416,592,316,-480,56,528,-204,-568
    dw 372,-232,752,-344,744,-4,324,-416,-600,768,268,-248,-88,-132,-420,-432
    dw 80,-288,404,-316,-1216,-588,520,-108,92,-320,368,-480,-216,-92,1688,-300
    dw 180,1020,-176,820,-68,-228,-260,436,-904,20,40,-508,440,-736,312,332
    dw 204,760,-372,728,96,-20,-632,-520,-560,336,1076,-64,-532,776,584,192
    dw 396,-728,-520,276,-188,80,-52,-612,-252,-48,648,212,-688,228,-52,-260
    dw 428,-412,-272,-404,180,816,-796,48,152,484,-88,-216,988,696,188,-528
    dw 648,-116,-180,316,476,12,-564,96,476,-252,-364,-376,-392,556,-256,-576
    dw 260,-352,120,-16,-136,-260,-492,72,556,660,580,616,772,436,424,-32
    dw -324,-1268,416,-324,-80,920,160,228,724,32,-516,64,384,68,-128,136
    dw 240,248,-204,-68,252,-932,-120,-480,-628,-84,192,852,-404,-288,-132,204
    dw 100,168,-68,-196,-868,460,1080,380,-80,244,0,484,-888,64,184,352
    dw 600,460,164,604,-196,320,-64,588,-184,228,12,372,48,-848,-344,224
    dw 208,-200,484,128,-20,272,-468,-840,384,256,-720,-520,-464,-580,112,-120
    dw 644,-356,-208,-608,-528,704,560,-424,392,828,40,84,200,-152,0,-144
    dw 584,280,-120,80,-556,-972,-196,-472,724,80,168,-32,88,160,-688,0
    dw 160,356,372,-776,740,-128,676,-248,-480,4,-364,96,544,232,-1032,956
    dw 236,356,20,-40,300,24,-676,-596,132,1120,-104,532,-1096,568,648,444
    dw 508,380,188,-376,-604,1488,424,24,756,-220,-192,716,120,920,688,168
    dw 44,-460,568,284,1144,1160,600,424,888,656,-356,-320,220,316,-176,-724
    dw -188,-816,-628,-348,-228,-380,1012,-452,-660,736,928,404,-696,-72,-268,-892
    dw 128,184,-344,-780,360,336,400,344,428,548,-112,136,-228,-216,-820,-516
    dw 340,92,-136,116,-300,376,-244,100,-316,-520,-284,-12,824,164,-548,-180
    dw -128,116,-924,-828,268,-368,-580,620,192,160,0,-1676,1068,424,-56,-360
    dw 468,-156,720,288,-528,556,-364,548,-148,504,316,152,-648,-620,-684,-24
    dw -376,-384,-108,-920,-1032,768,180,-264,-508,-1268,-260,-60,300,-240,988,724
    dw -376,-576,-212,-736,556,192,1092,-620,-880,376,-56,-4,-216,-32,836,268
    dw 396,1332,864,-600,100,56,-412,-92,356,180,884,-468,-436,292,-388,-804
    dw -704,-840,368,-348,140,-724,1536,940,372,112,-372,436,-480,1136,296,-32
    dw -228,132,-48,-220,868,-1016,-60,-1044,-464,328,916,244,12,-736,-296,360
    dw 468,-376,-108,-92,788,368,-56,544,400,-672,-420,728,16,320,44,-284
    dw -380,-796,488,132,204,-596,-372,88,-152,-908,-636,-572,-624,-116,-692,-200
    dw -56,276,-88,484,-324,948,864,1000,-456,-184,-276,292,-296,156,676,320
    dw 160,908,-84,-1236,-288,-116,260,-372,-644,732,-756,-96,84,344,-520,348
    dw -688,240,-84,216,-1044,-136,-676,-396,-1500,960,-40,176,168,1516,420,-504
    dw -344,-364,-360,1216,-940,-380,-212,252,-660,-708,484,-444,-152,928,-120,1112
    dw 476,-260,560,-148,-344,108,-196,228,-288,504,560,-328,-88,288,-1008,460
    dw -228,468,-836,-196,76,388,232,412,-1168,-716,-644,756,-172,-356,-504,116
    dw 432,528,48,476,-168,-608,448,160,-532,-272,28,-676,-12,828,980,456
    dw 520,104,-104,256,-344,-4,-28,-368,-52,-524,-572,-556,-200,768,1124,-208
    dw -512,176,232,248,-148,-888,604,-600,-304,804,-156,-212,488,-192,-804,-256
    dw 368,-360,-916,-328,228,-240,-448,-472,856,-556,-364,572,-12,-156,-368,-340
    dw 432,252,-752,-152,288,268,-580,-848,-592,108,-76,244,312,-716,592,-80
    dw 436,360,4,-248,160,516,584,732,44,-468,-280,-292,-156,-588,28,308
    dw 912,24,124,156,180,-252,944,-924,-772,-520,-428,-624,300,-212,-1144,32
    dw -724,800,-1128,-212,-1288,-848,180,-416,440,192,-576,-792,-76,-1080,80,-532
    dw -352,-132,380,-820,148,1112,128,164,456,700,-924,144,-668,-384,648,-832
    dw 508,552,-52,-100,-656,208,-568,748,-88,680,232,300,192,-408,-1012,-152
    dw -252,-268,272,-876,-664,-648,-332,-136,16,12,1152,-28,332,-536,320,-672
    dw -460,-316,532,-260,228,-40,1052,-816,180,88,-496,-556,-672,-368,428,92
    dw 356,404,-408,252,196,-176,-556,792,268,32,372,40,96,-332,328,120
    dw 372,-900,-40,472,-264,-592,952,128,656,112,664,-232,420,4,-344,-464
    dw 556,244,-416,-32,252,0,-412,188,-696,508,-476,324,-1096,656,-312,560
    dw 264,-136,304,160,-64,-580,248,336,-720,560,-348,-288,-276,-196,-500,852
    dw -544,-236,-1128,-992,-776,116,56,52,860,884,212,-12,168,1020,512,-552
    dw 924,-148,716,188,164,-340,-520,-184,880,-152,-680,-208,-1156,-300,-528,-472
    dw 364,100,-744,-1056,-32,540,280,144,-676,-32,-232,-280,-224,96,568,-76
    dw 172,148,148,104,32,-296,-32,788,-80,32,-16,280,288,944,428,-484
section .text

; ============================================================================
; v55 SCT : palette intra (5.11.46/5.11.49, prediction 7.11.2.6) et
; intra block copy (use_intrabc 5.11.10, find_mv_stack 7.10.2,
; assign_mv/read_mv 5.11.31/5.11.33, prediction 7.11.3, var-tx
; 5.11.16/5.11.17, transform_tree 5.11.37). 100% assembleur, aucun
; etat global : etat r12 + workspace (tableaux MI SCT 43 o/MI,
; cartes palette 64x64, intermediaire IBC). Flux incoherent :
; bornes defensives, jamais d'acces hors workspace.
; ============================================================================
section .text

; A3SctPtr(ecx=which, edx=row, r8d=col) -> rax
; which : 0 PaletteSizes Y (1 o/MI), 1 PaletteSizes UV, 2 PaletteColors
; Y (16 o/MI), 3 PaletteColors U, 4 IsInters (1 o/MI), 5 Mvs (8 o/MI).
; Layout SCTARR : [0,N) [N,2N) [2N,18N) [18N,34N) [34N,35N) [35N,43N).
; Ecrase rax/rcx/rdx/r8/r9/r10, preserve le reste.
A3SctPtr:
    mov r9d,[r12+ST_SCT_MIN]    ; N
    mov eax,[r12+ST_MI_COLS]
    imul eax,edx
    add eax,r8d                 ; index MI
    cmp ecx,2
    je .coly
    cmp ecx,3
    je .colu
    cmp ecx,5
    je .dv
    ; 1 octet/MI : offset = which*N (0,1) ou 34*N (4)
    cmp ecx,4
    je .isinter
    imul r9d,ecx
    jmp .fin1
.isinter:
    imul r9d,34
.fin1:
    add rax,r9
    add rax,[r12+ST_SCTARR]
    ret
.coly:
    lea r9,[r9*2]               ; 2N
    jmp .col
.colu:
    imul r9,18                  ; 18N
.col:
    shl rax,4                   ; index*16
    add rax,r9
    add rax,[r12+ST_SCTARR]
    ret
.dv:
    imul r9,35                  ; 35N
    shl rax,3                   ; index*8
    add rax,r9
    add rax,[r12+ST_SCTARR]
    ret

; A3Clip1(eax) -> eax Clip1 profondeur courante. Ecrase ecx.
A3Clip1:
    test eax,eax
    jns .hi
    xor eax,eax
    ret
.hi:
    mov ecx,[r12+ST_DEPTH]
    mov edx,1
    shl edx,cl
    dec edx
    cmp eax,edx
    jle .done
    mov eax,edx
.done:
    ret

; A3PaletteCache(edi=plane 0 Y / 1 U) -> eax n, ST_PALCACHE rempli
; (get_palette_cache 5.11.46). Preserve rbx/rbp/r13-r15.
A3PaletteCache:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,48                  ; -4 plane, -8 aboveN, -12 leftN,
                                ; -16 aboveIdx, -20 leftIdx, -24 n,
                                ; -32 ptr above (q), -40 ptr left (q)
    mov [rbp-4],edi
    mov dword [rbp-8],0
    mov qword [rbp-32],0
    mov eax,[r12+ST_MI_ROW]
    test eax,15                 ; (MiRow*4)%64 != 0 <=> MiRow%16
    jz .noabove
    test eax,eax
    jz .noabove                 ; defensif
    mov ecx,edi
    mov edx,eax
    dec edx
    mov r8d,[r12+ST_MI_COL]
    call A3SctPtr
    movzx eax,byte [rax]
    cmp eax,8
    jbe .anok
    mov eax,8
.anok:
    mov [rbp-8],eax
    mov ecx,[rbp-4]
    add ecx,2                   ; couleurs Y/U
    mov edx,[r12+ST_MI_ROW]
    dec edx
    mov r8d,[r12+ST_MI_COL]
    call A3SctPtr
    mov [rbp-32],rax
.noabove:
    mov dword [rbp-12],0
    mov qword [rbp-40],0
    cmp dword [r12+ST_AVAILL],0
    je .noleft
    mov ecx,[rbp-4]
    mov edx,[r12+ST_MI_ROW]
    mov r8d,[r12+ST_MI_COL]
    dec r8d
    call A3SctPtr
    movzx eax,byte [rax]
    cmp eax,8
    jbe .lnok
    mov eax,8
.lnok:
    mov [rbp-12],eax
    mov ecx,[rbp-4]
    add ecx,2
    mov edx,[r12+ST_MI_ROW]
    mov r8d,[r12+ST_MI_COL]
    dec r8d
    call A3SctPtr
    mov [rbp-40],rax
.noleft:
    mov dword [rbp-16],0
    mov dword [rbp-20],0
    mov dword [rbp-24],0
.merge:
    mov eax,[rbp-16]
    cmp eax,[rbp-8]
    jae .tailabove
    mov eax,[rbp-20]
    cmp eax,[rbp-12]
    jae .tailabove
    mov rax,[rbp-32]
    mov ecx,[rbp-16]
    movzx r13d,word [rax+rcx*2] ; aboveC
    mov rax,[rbp-40]
    mov ecx,[rbp-20]
    movzx r14d,word [rax+rcx*2] ; leftC
    cmp r14d,r13d
    jb .takeleft
    ; prendre aboveC
    mov ebx,r13d
    inc dword [rbp-16]
    cmp r14d,r13d
    jne .emit
    inc dword [rbp-20]          ; egalite : avancer les deux
    jmp .emit
.takeleft:
    mov ebx,r14d
    inc dword [rbp-20]
.emit:
    mov eax,[rbp-24]
    test eax,eax
    jz .store
    cmp ebx,[r12+ST_PALCACHE+rax*4-4]
    je .merge                   ; doublon
.store:
    cmp eax,16
    jae .merge                  ; defensif (max reel 16)
    mov [r12+ST_PALCACHE+rax*4],ebx
    inc dword [rbp-24]
    jmp .merge
.tailabove:
    mov eax,[rbp-16]
    cmp eax,[rbp-8]
    jae .tailleft
    mov rcx,[rbp-32]
    movzx ebx,word [rcx+rax*2]
    inc dword [rbp-16]
    mov eax,[rbp-24]
    test eax,eax
    jz .storea
    cmp ebx,[r12+ST_PALCACHE+rax*4-4]
    je .tailabove
.storea:
    cmp eax,16
    jae .tailabove
    mov [r12+ST_PALCACHE+rax*4],ebx
    inc dword [rbp-24]
    jmp .tailabove
.tailleft:
    mov eax,[rbp-20]
    cmp eax,[rbp-12]
    jae .done
    mov rcx,[rbp-40]
    movzx ebx,word [rcx+rax*2]
    inc dword [rbp-20]
    mov eax,[rbp-24]
    test eax,eax
    jz .storel
    cmp ebx,[r12+ST_PALCACHE+rax*4-4]
    je .tailleft
.storel:
    cmp eax,16
    jae .tailleft
    mov [r12+ST_PALCACHE+rax*4],ebx
    inc dword [rbp-24]
    jmp .tailleft
.done:
    mov eax,[rbp-24]
    add rsp,48
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

; A3PaletteColorsYU(edi=plane 0 Y / 1 U, esi=size) : couleurs triees
; dans ST_PALCOL_Y / ST_PALCOL_U (5.11.46). Preserve rbx/rbp/r13-r15.
A3PaletteColorsYU:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,32                  ; -4 plane, -8 size, -12 idx,
                                ; -16 cacheN, -20 bits, -24 i
    mov [rbp-4],edi
    mov [rbp-8],esi
    call A3PaletteCache
    mov [rbp-16],eax
    mov dword [rbp-12],0
    mov dword [rbp-24],0
.cacheloop:
    mov eax,[rbp-24]
    cmp eax,[rbp-16]
    jae .cachedone
    mov eax,[rbp-12]
    cmp eax,[rbp-8]
    jae .cachedone
    mov ecx,1
    call A3Lit                  ; use_palette_color_cache
    test eax,eax
    jz .cachenext
    mov eax,[rbp-24]
    mov eax,[r12+ST_PALCACHE+rax*4]
    mov ecx,[rbp-12]
    cmp dword [rbp-4],0
    jne .storeu1
    mov [r12+ST_PALCOL_Y+rcx*4],eax
    jmp .stored1
.storeu1:
    mov [r12+ST_PALCOL_U+rcx*4],eax
.stored1:
    inc dword [rbp-12]
.cachenext:
    inc dword [rbp-24]
    jmp .cacheloop
.cachedone:
    mov eax,[rbp-12]
    cmp eax,[rbp-8]
    jae .sort
    mov ecx,[r12+ST_DEPTH]
    call A3Lit                  ; premiere couleur non-cache
    mov ecx,[rbp-12]
    cmp dword [rbp-4],0
    jne .storeu2
    mov [r12+ST_PALCOL_Y+rcx*4],eax
    jmp .stored2
.storeu2:
    mov [r12+ST_PALCOL_U+rcx*4],eax
.stored2:
    inc dword [rbp-12]
    mov eax,[rbp-12]
    cmp eax,[rbp-8]
    jae .sort
    mov ecx,2
    call A3Lit                  ; palette_num_extra_bits
    add eax,[r12+ST_DEPTH]
    sub eax,3                   ; paletteBits = BitDepth-3+extra
    mov [rbp-20],eax
.deltaloop:
    mov eax,[rbp-12]
    cmp eax,[rbp-8]
    jae .sort
    mov ecx,[rbp-20]
    cmp ecx,0
    jge .bitsok
    xor ecx,ecx                 ; defensif fuzz : L(0)=0
.bitsok:
    cmp ecx,32
    jbe .bitsok2
    mov ecx,32
.bitsok2:
    call A3Lit                  ; palette_delta
    cmp dword [rbp-4],0
    jne .nodeltainc
    inc eax                     ; Y : delta++
.nodeltainc:
    mov ecx,[rbp-12]
    dec ecx
    cmp dword [rbp-4],0
    jne .prevu
    add eax,[r12+ST_PALCOL_Y+rcx*4]
    jmp .clip
.prevu:
    add eax,[r12+ST_PALCOL_U+rcx*4]
.clip:
    call A3Clip1
    mov ecx,[rbp-12]
    cmp dword [rbp-4],0
    jne .storeu3
    mov [r12+ST_PALCOL_Y+rcx*4],eax
    jmp .stored3
.storeu3:
    mov [r12+ST_PALCOL_U+rcx*4],eax
.stored3:
    ; range = (1<<BitDepth) - couleur - (Y ? 1 : 0)
    mov ecx,[r12+ST_DEPTH]
    mov edx,1
    shl edx,cl
    sub edx,eax
    cmp dword [rbp-4],0
    jne .rangeok
    dec edx
.rangeok:
    ; paletteBits = Min(paletteBits, CeilLog2(range)), borne >= 0
    cmp edx,1
    jle .bits0
    dec edx
    bsr edx,edx
    inc edx                     ; CeilLog2(range)
    cmp edx,[rbp-20]
    jae .bitskeep
    mov [rbp-20],edx
    jmp .bitskeep
.bits0:
    mov dword [rbp-20],0
.bitskeep:
    inc dword [rbp-12]
    jmp .deltaloop
.sort:                          ; tri insertion croissant (<= 8)
    mov dword [rbp-24],1
.sorti:
    mov eax,[rbp-24]
    cmp eax,[rbp-8]
    jae .done
    cmp dword [rbp-4],0
    jne .keyu
    mov ebx,[r12+ST_PALCOL_Y+rax*4]
    jmp .keydone
.keyu:
    mov ebx,[r12+ST_PALCOL_U+rax*4]
.keydone:
    mov r13d,eax
    dec r13d                    ; j = i-1
.sortj:
    cmp r13d,0
    jl .insert
    cmp dword [rbp-4],0
    jne .cmpu
    mov eax,[r12+ST_PALCOL_Y+r13*4]
    jmp .cmpdone
.cmpu:
    mov eax,[r12+ST_PALCOL_U+r13*4]
.cmpdone:
    cmp eax,ebx
    jle .insert
    lea ecx,[r13+1]
    cmp dword [rbp-4],0
    jne .shiftu
    mov [r12+ST_PALCOL_Y+rcx*4],eax
    jmp .shiftdone
.shiftu:
    mov [r12+ST_PALCOL_U+rcx*4],eax
.shiftdone:
    dec r13d
    jmp .sortj
.insert:
    lea ecx,[r13+1]
    cmp dword [rbp-4],0
    jne .insu
    mov [r12+ST_PALCOL_Y+rcx*4],ebx
    jmp .insdone
.insu:
    mov [r12+ST_PALCOL_U+rcx*4],ebx
.insdone:
    inc dword [rbp-24]
    jmp .sorti
.done:
    add rsp,32
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

; A3PaletteColorsV(esi=size) : ST_PALCOL_V, non triees (5.11.46).
A3PaletteColorsV:
    push rbx
    push rbp
    push r13
    mov rbp,rsp
    sub rsp,32                  ; -4 size, -8 idx, -12 bits, -16 maxVal
    mov [rbp-4],esi
    mov ecx,1
    call A3Lit                  ; delta_encode_palette_colors_v
    test eax,eax
    jz .plain
    mov ecx,2
    call A3Lit                  ; palette_num_extra_bits_v
    add eax,[r12+ST_DEPTH]
    sub eax,4                   ; paletteBits = BitDepth-4+extra
    mov [rbp-12],eax
    mov ecx,[r12+ST_DEPTH]
    mov edx,1
    shl edx,cl
    mov [rbp-16],edx            ; maxVal
    call A3Lit                  ; palette_colors_v[0] L(BitDepth), ecx=depth
    mov [r12+ST_PALCOL_V],eax
    mov dword [rbp-8],1
.dloop:
    mov eax,[rbp-8]
    cmp eax,[rbp-4]
    jae .done
    mov ecx,[rbp-12]
    call A3Lit                  ; palette_delta_v
    mov ebx,eax
    test eax,eax
    jz .nosign
    mov ecx,1
    call A3Lit                  ; signe
    test eax,eax
    jz .nosign
    neg ebx
.nosign:
    mov eax,[rbp-8]
    dec eax
    mov eax,[r12+ST_PALCOL_V+rax*4]
    add eax,ebx                 ; val
    cmp eax,0
    jge .vhi
    add eax,[rbp-16]
.vhi:
    cmp eax,[rbp-16]
    jl .vok
    sub eax,[rbp-16]
.vok:
    call A3Clip1
    mov ecx,[rbp-8]
    mov [r12+ST_PALCOL_V+rcx*4],eax
    inc dword [rbp-8]
    jmp .dloop
.plain:
    mov dword [rbp-8],0
.ploop:
    mov eax,[rbp-8]
    cmp eax,[rbp-4]
    jae .done
    mov ecx,[r12+ST_DEPTH]
    call A3Lit
    mov ecx,[rbp-8]
    mov [r12+ST_PALCOL_V+rcx*4],eax
    inc dword [rbp-8]
    jmp .ploop
.done:
    add rsp,32
    pop r13
    pop rbp
    pop rbx
    ret

; A3PaletteModeInfo : palette_mode_info (5.11.46), appele seulement
; en intra (pas intrabc). Preserve rbx/rbp/r13-r15.
A3PaletteModeInfo:
    cmp dword [r12+ST_ALLOW_SCT],0
    je .done0
    cmp dword [r12+ST_MI_SIZE],3
    jb .done0                   ; MiSize < BLOCK_8X8 : pas de palette
    push rbx
    push rbp
    push r13
    mov rbp,rsp
    sub rsp,16                  ; -4 bsizeCtx, -8 ctx
    lea rax,[A3_NUM4_W]
    mov ecx,[r12+ST_MI_SIZE]
    movzx eax,byte [rax+rcx]
    cmp eax,16
    ja .done                    ; Block_Width > 64
    lea rax,[A3_NUM4_H]
    movzx eax,byte [rax+rcx]
    cmp eax,16
    ja .done                    ; Block_Height > 64
    lea rax,[A3_MI_W_LOG2]
    movzx eax,byte [rax+rcx]
    lea rdx,[A3_MI_H_LOG2]
    movzx edx,byte [rdx+rcx]
    add eax,edx
    sub eax,2                   ; bsizeCtx 0..6
    cmp eax,6
    jbe .ctxok
    mov eax,6                   ; defensif
.ctxok:
    mov [rbp-4],eax
    cmp dword [r12+ST_YMODE],0
    jne .uv                     ; YMode != DC_PRED : pas palette Y
    mov dword [rbp-8],0
    cmp dword [r12+ST_AVAILU],0
    je .ctxl
    mov ecx,0
    mov edx,[r12+ST_MI_ROW]
    dec edx
    mov r8d,[r12+ST_MI_COL]
    call A3SctPtr
    cmp byte [rax],0
    je .ctxl
    inc dword [rbp-8]
.ctxl:
    cmp dword [r12+ST_AVAILL],0
    je .ctxdone
    mov ecx,0
    mov edx,[r12+ST_MI_ROW]
    mov r8d,[r12+ST_MI_COL]
    dec r8d
    call A3SctPtr
    cmp byte [rax],0
    je .ctxdone
    inc dword [rbp-8]
.ctxdone:
    mov eax,[rbp-4]
    lea eax,[rax+rax*2]
    add eax,[rbp-8]             ; bsizeCtx*3+ctx
    A3SYM A3_CDFOFF_PALYMODE,eax,3
    test eax,eax
    jz .uv
    mov eax,[rbp-4]
    A3SYM A3_CDFOFF_PALYSIZE,eax,8
    add eax,2
    mov [r12+ST_PALY],eax
    xor edi,edi
    mov esi,eax
    call A3PaletteColorsYU
.uv:
    cmp dword [r12+ST_HASCHROMA],0
    je .done
    cmp dword [r12+ST_UVMODE],0
    jne .done                   ; UVMode != DC_PRED
    xor eax,eax
    cmp dword [r12+ST_PALY],0
    je .uvctx
    mov eax,1
.uvctx:
    A3SYM A3_CDFOFF_PALUVMODE,eax,3
    test eax,eax
    jz .done
    mov eax,[rbp-4]
    A3SYM A3_CDFOFF_PALUVSIZE,eax,8
    add eax,2
    mov [r12+ST_PALUV],eax
    mov edi,1
    mov esi,eax
    call A3PaletteColorsYU
    mov esi,[r12+ST_PALUV]
    call A3PaletteColorsV
.done:
    add rsp,16
    pop r13
    pop rbp
    pop rbx
.done0:
    ret

; A3PaletteColorCtx(rdi=map, esi=r, edx=c, ecx=n) -> eax ctx 0..4,
; ST_COLORORD/ST_SCORES remplis (get_palette_color_context 5.11.49).
; Ecrase rax/rcx/rdx/rsi/rdi/r8-r11.
A3PaletteColorCtx:
    mov r8d,ecx                 ; n
    xor ecx,ecx
.init:
    cmp ecx,8
    jae .initdone
    mov byte [r12+ST_SCORES+rcx],0
    mov [r12+ST_COLORORD+rcx],cl
    inc ecx
    jmp .init
.initdone:
    test edx,edx
    jz .noleft
    mov eax,esi
    shl eax,6
    add eax,edx
    movzx eax,byte [rdi+rax-1]  ; gauche
    cmp eax,8
    jae .noleft
    add byte [r12+ST_SCORES+rax],2
.noleft:
    test esi,esi
    jz .noabove
    test edx,edx
    jz .noaboveleft
    mov eax,esi
    dec eax
    shl eax,6
    add eax,edx
    movzx eax,byte [rdi+rax-1]  ; haut-gauche
    cmp eax,8
    jae .noaboveleft
    inc byte [r12+ST_SCORES+rax]
.noaboveleft:
    mov eax,esi
    dec eax
    shl eax,6
    add eax,edx
    movzx eax,byte [rdi+rax]    ; haut
    cmp eax,8
    jae .noabove
    add byte [r12+ST_SCORES+rax],2
.noabove:
    ; tri partiel exact : pour i=0..2, max dans [i,n), deplacement
    xor r9d,r9d                 ; i
.sorti:
    cmp r9d,3
    jae .hash
    cmp r9d,r8d
    jae .hash
    mov r10d,r9d                ; maxIdx
    lea ecx,[r9+1]              ; j
.sortj:
    cmp ecx,r8d
    jae .sortjdone
    movzx eax,byte [r12+ST_SCORES+rcx]
    movzx edx,byte [r12+ST_SCORES+r10]
    cmp eax,edx
    jbe .sortjnext
    mov r10d,ecx
.sortjnext:
    inc ecx
    jmp .sortj
.sortjdone:
    cmp r10d,r9d
    je .sortinext
    movzx r11d,byte [r12+ST_SCORES+r10]    ; maxScore
    movzx esi,byte [r12+ST_COLORORD+r10]   ; maxColor
    mov ecx,r10d
.shift:
    cmp ecx,r9d
    jbe .shiftdone
    movzx eax,byte [r12+ST_SCORES+rcx-1]
    mov [r12+ST_SCORES+rcx],al
    movzx eax,byte [r12+ST_COLORORD+rcx-1]
    mov [r12+ST_COLORORD+rcx],al
    dec ecx
    jmp .shift
.shiftdone:
    mov [r12+ST_SCORES+r9],r11b
    mov [r12+ST_COLORORD+r9],sil
.sortinext:
    inc r9d
    jmp .sorti
.hash:
    movzx eax,byte [r12+ST_SCORES]
    movzx ecx,byte [r12+ST_SCORES+1]
    lea eax,[rax+rcx*2]
    movzx ecx,byte [r12+ST_SCORES+2]
    lea eax,[rax+rcx*2]         ; hash 0..8
    cmp eax,8
    jbe .hashok
    mov eax,8
.hashok:
    lea rcx,[A3_PAL_CTX]
    movsx eax,byte [rcx+rax]
    cmp eax,0
    jge .done
    xor eax,eax                 ; defensif (hash impossible)
.done:
    ret

; A3PaletteTokensOne(rdi=map, esi=blockW, edx=blockH, ecx=onsW,
; r8d=onsH, r9d=size, r10d=plane 0 Y / 1 UV) : diagonales + extension.
; Preserve rbx/rbp/r13-r15.
A3PaletteTokensOne:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,64                  ; -4 bw,-8 bh,-12 onsw,-16 onsh,
                                ; -20 size,-24 plane,-32 map(q),
                                ; -36 i,-40 j,-44 jmin
    mov [rbp-4],esi
    mov [rbp-8],edx
    mov [rbp-12],ecx
    mov [rbp-16],r8d
    mov [rbp-20],r9d
    mov [rbp-24],r10d
    mov [rbp-32],rdi
    mov edi,r9d
    call A3Ns                   ; NS(size) premier indice
    cmp eax,[rbp-20]
    jb .firstok
    xor eax,eax                 ; defensif
.firstok:
    mov rcx,[rbp-32]
    mov [rcx],al
    mov dword [rbp-36],1        ; i
.iloop:
    mov eax,[rbp-16]
    add eax,[rbp-12]
    dec eax
    cmp [rbp-36],eax
    jae .extend
    mov eax,[rbp-36]
    mov ecx,[rbp-12]
    dec ecx
    cmp eax,ecx
    jbe .jstart
    mov eax,ecx
.jstart:
    mov [rbp-40],eax            ; j = Min(i, onsw-1)
    mov eax,[rbp-36]
    sub eax,[rbp-16]
    inc eax
    cmp eax,0
    jge .jminok
    xor eax,eax
.jminok:
    mov [rbp-44],eax            ; jmin = Max(0, i-onsh+1)
.jloop:
    mov eax,[rbp-40]
    cmp eax,[rbp-44]
    jl .inext
    mov rdi,[rbp-32]
    mov esi,[rbp-36]
    sub esi,[rbp-40]            ; r = i-j
    mov edx,[rbp-40]            ; c = j
    mov ecx,[rbp-20]
    call A3PaletteColorCtx      ; eax ctx
    ; lignes CDF de longueurs variables (size+1) : offset octet
    ; direct, index 0. Mots avant taille s : 5*(s*(s+1)/2-3),
    ; plus ctx*(s+1).
    mov ecx,[rbp-20]
    lea edx,[rcx+1]
    imul ecx,edx
    shr ecx,1
    sub ecx,3
    imul ecx,5
    mov edx,[rbp-20]
    inc edx
    imul eax,edx                ; ctx*(size+1)
    add ecx,eax
    shl ecx,1                   ; octets
    mov eax,edx                 ; longueur ligne = size+1
    cmp dword [rbp-24],0
    jne .uvcdf
    add ecx,A3_CDFOFF_PALYCOL
    A3SYM ecx,0,eax
    jmp .symdone
.uvcdf:
    add ecx,A3_CDFOFF_PALUVCOL
    A3SYM ecx,0,eax
.symdone:
    cmp eax,[rbp-20]
    jb .idxok
    xor eax,eax                 ; defensif
.idxok:
    movzx eax,byte [r12+ST_COLORORD+rax]
    mov rcx,[rbp-32]
    mov edx,[rbp-36]
    sub edx,[rbp-40]
    shl edx,6
    add edx,[rbp-40]
    mov [rcx+rdx],al
    dec dword [rbp-40]
    jmp .jloop
.inext:
    inc dword [rbp-36]
    jmp .iloop
.extend:                        ; colonnes puis lignes hors ecran
    mov dword [rbp-36],0        ; i < onsh
.exti:
    mov eax,[rbp-36]
    cmp eax,[rbp-16]
    jae .extrows
    mov eax,[rbp-12]
    mov [rbp-40],eax            ; j = onsw
.extj:
    mov eax,[rbp-40]
    cmp eax,[rbp-4]
    jae .extinext
    mov rcx,[rbp-32]
    mov edx,[rbp-36]
    shl edx,6
    mov r8d,edx
    add edx,[rbp-12]
    dec edx
    movzx eax,byte [rcx+rdx]
    add r8d,[rbp-40]
    mov [rcx+r8],al
    inc dword [rbp-40]
    jmp .extj
.extinext:
    inc dword [rbp-36]
    jmp .exti
.extrows:
    mov eax,[rbp-16]
    mov [rbp-36],eax            ; i = onsh
.extri:
    mov eax,[rbp-36]
    cmp eax,[rbp-8]
    jae .done
    mov dword [rbp-40],0
.extrj:
    mov eax,[rbp-40]
    cmp eax,[rbp-4]
    jae .extrinext
    mov rcx,[rbp-32]
    mov edx,[rbp-16]
    dec edx
    shl edx,6
    add edx,[rbp-40]
    movzx eax,byte [rcx+rdx]
    mov edx,[rbp-36]
    shl edx,6
    add edx,[rbp-40]
    mov [rcx+rdx],al
    inc dword [rbp-40]
    jmp .extrj
.extrinext:
    inc dword [rbp-36]
    jmp .extri
.done:
    add rsp,64
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

; A3PaletteTokens : palette_tokens (5.11.49). Preserve rbx/rbp/r13-r15.
A3PaletteTokens:
    cmp dword [r12+ST_PALY],0
    jne .go
    cmp dword [r12+ST_PALUV],0
    je .done0
.go:
    push rbx
    push rbp
    mov rbp,rsp
    sub rsp,32                  ; -4 bw,-8 bh,-12 onsw,-16 onsh
    lea rax,[A3_NUM4_W]
    mov ecx,[r12+ST_MI_SIZE]
    movzx eax,byte [rax+rcx]
    shl eax,2
    mov [rbp-4],eax             ; blockWidth
    lea rax,[A3_NUM4_H]
    movzx eax,byte [rax+rcx]
    shl eax,2
    mov [rbp-8],eax             ; blockHeight
    mov eax,[r12+ST_MI_COLS]
    sub eax,[r12+ST_MI_COL]
    shl eax,2
    cmp eax,[rbp-4]
    jbe .onsw
    mov eax,[rbp-4]
.onsw:
    mov [rbp-12],eax
    mov eax,[r12+ST_MI_ROWS]
    sub eax,[r12+ST_MI_ROW]
    shl eax,2
    cmp eax,[rbp-8]
    jbe .onsh
    mov eax,[rbp-8]
.onsh:
    mov [rbp-16],eax
    cmp dword [r12+ST_PALY],0
    je .uv
    mov rdi,[r12+ST_PALMAPY]
    mov esi,[rbp-4]
    mov edx,[rbp-8]
    mov ecx,[rbp-12]
    mov r8d,[rbp-16]
    mov r9d,[r12+ST_PALY]
    xor r10d,r10d
    call A3PaletteTokensOne
.uv:
    cmp dword [r12+ST_PALUV],0
    je .done
    mov eax,[rbp-4]
    mov ecx,[r12+ST_SUBX]
    shr eax,cl
    mov [rbp-4],eax
    mov eax,[rbp-12]
    shr eax,cl
    mov [rbp-12],eax
    mov eax,[rbp-8]
    mov ecx,[r12+ST_SUBY]
    shr eax,cl
    mov [rbp-8],eax
    mov eax,[rbp-16]
    shr eax,cl
    mov [rbp-16],eax
    cmp dword [rbp-4],4
    jae .wok
    add dword [rbp-4],2
    add dword [rbp-12],2
.wok:
    cmp dword [rbp-8],4
    jae .hok
    add dword [rbp-8],2
    add dword [rbp-16],2
.hok:
    mov rdi,[r12+ST_PALMAPUV]
    mov esi,[rbp-4]
    mov edx,[rbp-8]
    mov ecx,[rbp-12]
    mov r8d,[rbp-16]
    mov r9d,[r12+ST_PALUV]
    mov r10d,1
    call A3PaletteTokensOne
.done:
    add rsp,32
    pop rbp
    pop rbx
.done0:
    ret

; A3PredictPalette(edi=plane, esi=sx, edx=sy, ecx=txsz, r8d=x, r9d=y)
; predict_palette (7.11.2.6) : echantillon = palette[map[y*4+i][x*4+j]].
; Preserve rbx/rbp/r13-r15.
A3PredictPalette:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,48                  ; -4 plane,-8 sx,-12 sy,-16 w,-20 h,
                                ; -24 x,-28 y,-32 i,-36 j
    mov [rbp-4],edi
    mov [rbp-8],esi
    mov [rbp-12],edx
    mov [rbp-24],r8d
    mov [rbp-28],r9d
    lea rax,[A3_TX_W]
    movzx eax,byte [rax+rcx]
    mov [rbp-16],eax
    lea rax,[A3_TX_H]
    movzx eax,byte [rax+rcx]
    mov [rbp-20],eax
    mov edi,[rbp-4]
    call A3Plane                ; rax ptr, ecx stride
    mov r13,rax
    mov r14d,ecx
    mov dword [rbp-32],0        ; i
.iloop:
    mov eax,[rbp-32]
    cmp eax,[rbp-20]
    jae .done
    mov dword [rbp-36],0        ; j
.jloop:
    mov eax,[rbp-36]
    cmp eax,[rbp-16]
    jae .inext
    mov eax,[rbp-28]
    shl eax,2
    add eax,[rbp-32]
    shl eax,6                   ; (y*4+i)*64
    mov ecx,[rbp-24]
    shl ecx,2
    add ecx,[rbp-36]
    add eax,ecx                 ; + x*4+j
    cmp dword [rbp-4],0
    jne .mapuv
    mov rcx,[r12+ST_PALMAPY]
    jmp .mapdone
.mapuv:
    mov rcx,[r12+ST_PALMAPUV]
.mapdone:
    movzx eax,byte [rcx+rax]    ; indice
    cmp dword [rbp-4],0
    je .coly
    cmp dword [rbp-4],1
    je .colu
    mov eax,[r12+ST_PALCOL_V+rax*4]
    jmp .coldone
.colu:
    mov eax,[r12+ST_PALCOL_U+rax*4]
    jmp .coldone
.coly:
    mov eax,[r12+ST_PALCOL_Y+rax*4]
.coldone:
    mov ecx,[rbp-12]
    add ecx,[rbp-32]
    imul ecx,r14d
    add ecx,[rbp-8]
    add ecx,[rbp-36]
    mov [r13+rcx*2],ax
    inc dword [rbp-36]
    jmp .jloop
.inext:
    inc dword [rbp-32]
    jmp .iloop
.done:
    add rsp,48
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

; A3AddCand(edi=mvRow, esi=mvCol, edx=weight) : candidat DV voisin
; intrabc (add_ref_mv_candidate simplifie frame intra : seuls les
; voisins is_inter avec RefFrame INTRA_FRAME comptent). Preserve
; rbx/rbp/r13-r15.
A3AddCand:
    cmp edi,[r12+ST_TILE_R0]
    jl .done
    cmp edi,[r12+ST_TILE_R1]
    jae .done
    cmp esi,[r12+ST_TILE_C0]
    jl .done
    cmp esi,[r12+ST_TILE_C1]
    jae .done
    push rbx
    push r13
    push r14
    mov r13d,edi
    mov r14d,esi
    mov ebx,edx
    mov ecx,4
    mov edx,edi
    mov r8d,esi
    call A3SctPtr
    cmp byte [rax],0
    je .out                     ; pas intrabc : ignore
    mov ecx,5
    mov edx,r13d
    mov r8d,r14d
    call A3SctPtr
    mov r13d,[rax]              ; dv ligne
    mov r14d,[rax+4]            ; dv colonne
    xor ecx,ecx
.search:
    cmp ecx,[r12+ST_NUMMV]
    jae .append
    lea rax,[r12+ST_MVSTACK]
    cmp r13d,[rax+rcx*8]
    jne .snext
    cmp r14d,[rax+rcx*8+4]
    jne .snext
    add [r12+ST_MVWEIGHT+rcx*4],ebx
    jmp .out
.snext:
    inc ecx
    jmp .search
.append:
    cmp dword [r12+ST_NUMMV],8
    jae .out
    mov ecx,[r12+ST_NUMMV]
    lea rax,[r12+ST_MVSTACK]
    mov [rax+rcx*8],r13d
    mov [rax+rcx*8+4],r14d
    mov [r12+ST_MVWEIGHT+rcx*4],ebx
    inc dword [r12+ST_NUMMV]
.out:
    pop r14
    pop r13
    pop rbx
.done:
    ret

; A3ScanRow(edi=deltaRow) / A3ScanCol(edi=deltaCol) : scans voisins
; find_mv_stack (7.10.2). Preserve rbx/rbp/r13-r15.
A3ScanRow:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,32                  ; -4 deltaRow,-8 deltaCol,-12 end4,
                                ; -16 useStep16,-20 i,-24 len
    mov [rbp-4],edi
    lea rax,[A3_NUM4_W]
    mov ecx,[r12+ST_MI_SIZE]
    movzx r13d,byte [rax+rcx]   ; bw4
    mov eax,[r12+ST_MI_COLS]
    sub eax,[r12+ST_MI_COL]
    cmp eax,r13d
    jbe .end1
    mov eax,r13d
.end1:
    cmp eax,16
    jbe .end2
    mov eax,16
.end2:
    mov [rbp-12],eax            ; end4
    xor eax,eax
    cmp r13d,16
    jb .step
    mov eax,1
.step:
    mov [rbp-16],eax
    mov dword [rbp-8],0
    mov eax,[rbp-4]
    cmp eax,0
    jge .abs
    neg eax
.abs:
    cmp eax,1
    jbe .loopinit
    mov eax,[r12+ST_MI_ROW]
    and eax,1
    add [rbp-4],eax
    mov eax,[r12+ST_MI_COL]
    and eax,1
    mov ecx,1
    sub ecx,eax
    mov [rbp-8],ecx
.loopinit:
    mov dword [rbp-20],0
.loop:
    mov eax,[rbp-20]
    cmp eax,[rbp-12]
    jae .done
    mov r14d,[r12+ST_MI_ROW]
    add r14d,[rbp-4]            ; mvRow
    mov r15d,[r12+ST_MI_COL]
    add r15d,[rbp-8]
    add r15d,[rbp-20]           ; mvCol
    cmp r14d,[r12+ST_TILE_R0]
    jl .done
    cmp r14d,[r12+ST_TILE_R1]
    jae .done
    cmp r15d,[r12+ST_TILE_C0]
    jl .done
    cmp r15d,[r12+ST_TILE_C1]
    jae .done
    mov ecx,2
    mov edx,r14d
    mov r8d,r15d
    call A3MiPtr
    movzx eax,byte [rax]
    cmp eax,22
    jbe .szok
    xor eax,eax
.szok:
    lea rcx,[A3_NUM4_W]
    movzx eax,byte [rcx+rax]
    cmp eax,r13d
    jbe .len1
    mov eax,r13d
.len1:
    mov [rbp-24],eax            ; len = Min(bw4, largeur voisin)
    mov eax,[rbp-4]
    cmp eax,0
    jge .abs2
    neg eax
.abs2:
    cmp eax,1
    jbe .len2
    cmp dword [rbp-24],2
    jae .len2
    mov dword [rbp-24],2
.len2:
    cmp dword [rbp-16],0
    je .len3
    cmp dword [rbp-24],4
    jae .len3
    mov dword [rbp-24],4
.len3:
    cmp dword [rbp-24],1
    jae .lenok
    mov dword [rbp-24],1        ; defensif progression
.lenok:
    mov edi,r14d
    mov esi,r15d
    mov edx,[rbp-24]
    shl edx,1                   ; poids len*2
    call A3AddCand
    mov eax,[rbp-24]
    add [rbp-20],eax
    jmp .loop
.done:
    add rsp,32
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

A3ScanCol:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,32                  ; -4 deltaCol,-8 deltaRow,-12 end4,
                                ; -16 useStep16,-20 i,-24 len
    mov [rbp-4],edi
    lea rax,[A3_NUM4_H]
    mov ecx,[r12+ST_MI_SIZE]
    movzx r13d,byte [rax+rcx]   ; bh4
    mov eax,[r12+ST_MI_ROWS]
    sub eax,[r12+ST_MI_ROW]
    cmp eax,r13d
    jbe .end1
    mov eax,r13d
.end1:
    cmp eax,16
    jbe .end2
    mov eax,16
.end2:
    mov [rbp-12],eax
    xor eax,eax
    cmp r13d,16
    jb .step
    mov eax,1
.step:
    mov [rbp-16],eax
    mov dword [rbp-8],0
    mov eax,[rbp-4]
    cmp eax,0
    jge .abs
    neg eax
.abs:
    cmp eax,1
    jbe .loopinit
    mov eax,[r12+ST_MI_COL]
    and eax,1
    add [rbp-4],eax
    mov eax,[r12+ST_MI_ROW]
    and eax,1
    mov ecx,1
    sub ecx,eax
    mov [rbp-8],ecx
.loopinit:
    mov dword [rbp-20],0
.loop:
    mov eax,[rbp-20]
    cmp eax,[rbp-12]
    jae .done
    mov r14d,[r12+ST_MI_ROW]
    add r14d,[rbp-8]
    add r14d,[rbp-20]           ; mvRow
    mov r15d,[r12+ST_MI_COL]
    add r15d,[rbp-4]            ; mvCol
    cmp r14d,[r12+ST_TILE_R0]
    jl .done
    cmp r14d,[r12+ST_TILE_R1]
    jae .done
    cmp r15d,[r12+ST_TILE_C0]
    jl .done
    cmp r15d,[r12+ST_TILE_C1]
    jae .done
    mov ecx,2
    mov edx,r14d
    mov r8d,r15d
    call A3MiPtr
    movzx eax,byte [rax]
    cmp eax,22
    jbe .szok
    xor eax,eax
.szok:
    lea rcx,[A3_NUM4_H]
    movzx eax,byte [rcx+rax]
    cmp eax,r13d
    jbe .len1
    mov eax,r13d
.len1:
    mov [rbp-24],eax
    mov eax,[rbp-4]
    cmp eax,0
    jge .abs2
    neg eax
.abs2:
    cmp eax,1
    jbe .len2
    cmp dword [rbp-24],2
    jae .len2
    mov dword [rbp-24],2
.len2:
    cmp dword [rbp-16],0
    je .len3
    cmp dword [rbp-24],4
    jae .len3
    mov dword [rbp-24],4
.len3:
    cmp dword [rbp-24],1
    jae .lenok
    mov dword [rbp-24],1
.lenok:
    mov edi,r14d
    mov esi,r15d
    mov edx,[rbp-24]
    shl edx,1
    call A3AddCand
    mov eax,[rbp-24]
    add [rbp-20],eax
    jmp .loop
.done:
    add rsp,32
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

; A3SortMvGroup(edi=start, esi=end) : tri bulle stable poids decroissant.
A3SortMvGroup:
    mov r8d,edi                 ; i
.iloop:
    lea eax,[r8+1]
    cmp eax,esi
    jae .done
    mov r9d,esi
    dec r9d                     ; j = end-1
.jloop:
    cmp r9d,r8d
    jbe .inext
    mov eax,[r12+ST_MVWEIGHT+r9*4]
    mov ecx,r9d
    dec ecx
    cmp eax,[r12+ST_MVWEIGHT+rcx*4]
    jbe .jnext                  ; stable : egalite non echangee
    ; echanger poids et MV j-1 <-> j
    mov edx,[r12+ST_MVWEIGHT+rcx*4]
    mov [r12+ST_MVWEIGHT+r9*4],edx
    mov [r12+ST_MVWEIGHT+rcx*4],eax
    lea rax,[r12+ST_MVSTACK]
    mov edx,[rax+r9*8]
    mov r10d,[rax+rcx*8]
    mov [rax+r9*8],r10d
    mov [rax+rcx*8],edx
    mov edx,[rax+r9*8+4]
    mov r10d,[rax+rcx*8+4]
    mov [rax+r9*8+4],r10d
    mov [rax+rcx*8+4],edx
.jnext:
    dec r9d
    jmp .jloop
.inext:
    inc r8d
    jmp .iloop
.done:
    ret

; A3FindMvStack : find_mv_stack(0) frame intra intrabc (7.10.2).
; Preserve rbx/rbp/r13-r15.
A3FindMvStack:
    push rbx
    push r13
    push r14
    mov dword [r12+ST_NUMMV],0
    xor ecx,ecx
.zero:
    cmp ecx,8
    jae .zerodone
    lea rax,[r12+ST_MVSTACK]
    mov qword [rax+rcx*8],0
    mov dword [r12+ST_MVWEIGHT+rcx*4],0
    inc ecx
    jmp .zero
.zerodone:
    lea rax,[A3_NUM4_W]
    mov ecx,[r12+ST_MI_SIZE]
    movzx r13d,byte [rax+rcx]   ; bw4
    lea rax,[A3_NUM4_H]
    movzx r14d,byte [rax+rcx]   ; bh4
    mov edi,-1
    call A3ScanRow
    mov edi,-1
    call A3ScanCol
    mov eax,r13d
    cmp eax,r14d
    jae .maxok
    mov eax,r14d
.maxok:
    cmp eax,16
    ja .nopoint1
    mov edi,[r12+ST_MI_ROW]
    dec edi
    mov esi,[r12+ST_MI_COL]
    add esi,r13d
    mov edx,4
    call A3AddCand              ; point (-1, bw4)
.nopoint1:
    mov eax,[r12+ST_NUMMV]
    mov [r12+ST_NUMNEAR],eax
    mov edi,[r12+ST_MI_ROW]
    dec edi
    mov esi,[r12+ST_MI_COL]
    dec esi
    mov edx,4
    call A3AddCand              ; point (-1,-1)
    mov edi,-3
    call A3ScanRow
    mov edi,-3
    call A3ScanCol
    cmp r14d,1
    jbe .noscanr5
    mov edi,-5
    call A3ScanRow
.noscanr5:
    cmp r13d,1
    jbe .noscanc5
    mov edi,-5
    call A3ScanCol
.noscanc5:
    xor edi,edi
    mov esi,[r12+ST_NUMNEAR]
    call A3SortMvGroup
    mov edi,[r12+ST_NUMNEAR]
    mov esi,[r12+ST_NUMMV]
    call A3SortMvGroup
    ; remplissage (0,0) si NumMvFound < 2 : deja zero ci-dessus
    ; clamp des candidats (clamp_mv_row/col, MV_BORDER=128)
    xor ebx,ebx
.clamp:
    cmp ebx,[r12+ST_NUMMV]
    jae .done
    lea rax,[r12+ST_MVSTACK]
    mov ecx,[rax+rbx*8]         ; mv ligne
    mov edx,r14d
    shl edx,5                   ; bh*8 = bh4*32
    add edx,128                 ; border
    mov eax,[r12+ST_MI_ROW]
    shl eax,5
    neg eax
    sub eax,edx                 ; bas = -MiRow*32-border
    cmp ecx,eax
    jge .rhi
    mov ecx,eax
.rhi:
    mov eax,[r12+ST_MI_ROWS]
    sub eax,r14d
    sub eax,[r12+ST_MI_ROW]
    shl eax,5
    add eax,edx                 ; haut
    cmp ecx,eax
    jle .rok
    mov ecx,eax
.rok:
    lea rax,[r12+ST_MVSTACK]
    mov [rax+rbx*8],ecx
    mov ecx,[rax+rbx*8+4]       ; mv colonne
    mov edx,r13d
    shl edx,5
    add edx,128
    mov eax,[r12+ST_MI_COL]
    shl eax,5
    neg eax
    sub eax,edx
    cmp ecx,eax
    jge .chi
    mov ecx,eax
.chi:
    mov eax,[r12+ST_MI_COLS]
    sub eax,r13d
    sub eax,[r12+ST_MI_COL]
    shl eax,5
    add eax,edx
    cmp ecx,eax
    jle .cok
    mov ecx,eax
.cok:
    lea rax,[r12+ST_MVSTACK]
    mov [rax+rbx*8+4],ecx
    inc ebx
    jmp .clamp
.done:
    pop r14
    pop r13
    pop rbx
    ret

; A3ReadMvComp(edi=comp 0 ligne / 1 colonne) -> eax differentiel signe
; (read_mv_component, force_integer_mv : fr=3, hp=1). Preserve rbx/r13.
A3ReadMvComp:
    push rbx
    push r13
    push r14
    mov r13d,edi                ; comp
    A3SYM A3_CDFOFF_MVSIGN,r13d,3
    mov ebx,eax                 ; signe
    A3SYM A3_CDFOFF_MVCLASS,r13d,12
    mov r14d,eax                ; classe
    test eax,eax
    jnz .classn
    A3SYM A3_CDFOFF_MVCLASS0BIT,r13d,3
    shl eax,3
    or eax,7
    inc eax                     ; mag 8 ou 16
    jmp .sign
.classn:
    xor edx,edx                 ; d
    xor ecx,ecx                 ; i
.bitloop:
    cmp ecx,r14d
    jae .bitdone
    push rcx
    push rdx
    mov eax,r13d
    imul eax,10
    add eax,ecx
    A3SYM A3_CDFOFF_MVBIT,eax,3
    pop rdx
    pop rcx
    test eax,eax
    jz .bitnext
    mov eax,1
    shl eax,cl
    or edx,eax
.bitnext:
    inc ecx
    jmp .bitloop
.bitdone:
    mov eax,2
    lea ecx,[r14+2]
    shl eax,cl                  ; CLASS0_SIZE << (classe+2)
    lea edx,[rdx*8+7]
    inc edx
    add eax,edx                 ; mag
.sign:
    test ebx,ebx
    jz .done
    neg eax
.done:
    pop r14
    pop r13
    pop rbx
    ret

; A3AssignMvIbc : assign_mv(0) intrabc + read_mv -> ST_DV_R/ST_DV_C.
A3AssignMvIbc:
    push rbx
    push r13
    push r14
    lea rax,[r12+ST_MVSTACK]
    mov r13d,[rax]              ; PredMv ligne = RefStackMv[0]
    mov r14d,[rax+4]
    mov eax,r13d
    or eax,r14d
    jnz .predok
    lea rax,[r12+ST_MVSTACK]
    mov r13d,[rax+8]            ; RefStackMv[1]
    mov r14d,[rax+12]
    mov eax,r13d
    or eax,r14d
    jnz .predok
    mov eax,[r12+ST_MI_ROW]
    sub eax,[r12+ST_SB_MI]
    cmp eax,[r12+ST_TILE_R0]
    jge .predabove
    xor r13d,r13d
    mov eax,[r12+ST_SB_MI]
    shl eax,2
    add eax,256
    shl eax,3
    neg eax
    mov r14d,eax                ; (0, -(sbSize4*4+256)*8)
    jmp .predok
.predabove:
    mov eax,[r12+ST_SB_MI]
    shl eax,5                   ; sbSize4*MI_SIZE*8
    neg eax
    mov r13d,eax
    xor r14d,r14d
.predok:
    A3SYM A3_CDFOFF_MVJOINT,0,5
    mov ebx,eax                 ; mv_joint
    cmp eax,2
    je .row
    cmp eax,3
    jne .norow
.row:
    xor edi,edi
    call A3ReadMvComp
    add r13d,eax
.norow:
    cmp ebx,1
    je .col
    cmp ebx,3
    jne .nocol
.col:
    mov edi,1
    call A3ReadMvComp
    add r14d,eax
.nocol:
    mov [r12+ST_DV_R],r13d
    mov [r12+ST_DV_C],r14d
    pop r14
    pop r13
    pop rbx
    ret

; A3IbcPredict : compute_prediction intrabc (7.11.3, filtre
; BILINEAR, echelle nulle, DV entier en pixels luma). Deux passes
; spec : horizontale vers intermediaire int32 (Round2 InterRound0),
; verticale (Round2 InterRound1), Clip1. Phases 0 (copie) ou 8
; (moyenne chroma sous-echantillonnee, DV impair). Taps clampes
; [0,lastX]x[0,lastY] (frame MI), jamais le padding.
; Preserve rbx/rbp/r13-r15.
A3IbcPredict:
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,96                  ; -4 plane,-8 nplanes,-12 subx,-16 suby,
                                ; -20 predW,-24 predH,-28 baseX,-32 baseY,
                                ; -36 col0,-40 row0,-44 fracx,-48 fracy,
                                ; -52 lastX,-56 lastY,-60 r0,-64 r1,
                                ; -68 i,-72 j,-80 ptr(q),-84 stride
    mov eax,1
    cmp dword [r12+ST_HASCHROMA],0
    je .np
    mov eax,3
.np:
    mov [rbp-8],eax
    mov dword [rbp-4],0
.plane:
    mov eax,[rbp-4]
    cmp eax,[rbp-8]
    jae .done
    xor eax,eax
    xor ecx,ecx
    cmp dword [rbp-4],0
    je .subs
    mov eax,[r12+ST_SUBX]
    mov ecx,[r12+ST_SUBY]
.subs:
    mov [rbp-12],eax
    mov [rbp-16],ecx
    ; planeSz
    cmp dword [rbp-4],0
    je .psz0
    lea rax,[A3_SUBSAMPLED]
    mov ecx,[r12+ST_MI_SIZE]
    lea ecx,[rcx*4]
    mov edx,[rbp-12]
    lea edx,[rdx*2]
    add edx,[rbp-16]
    add ecx,edx
    movzx ecx,byte [rax+rcx]
    cmp ecx,21
    ja .nextplane               ; BLOCK_INVALID : pas de chroma ici
    jmp .psz
.psz0:
    mov ecx,[r12+ST_MI_SIZE]
.psz:
    lea rax,[A3_NUM4_W]
    movzx eax,byte [rax+rcx]
    shl eax,2
    mov [rbp-20],eax            ; predW
    lea rax,[A3_NUM4_H]
    movzx eax,byte [rax+rcx]
    shl eax,2
    mov [rbp-24],eax            ; predH
    cmp dword [rbp-20],128
    ja .nextplane               ; defensif tampon
    cmp dword [rbp-24],128
    ja .nextplane
    mov eax,[r12+ST_MI_COL]
    mov ecx,[rbp-12]
    shr eax,cl
    shl eax,2
    mov [rbp-28],eax            ; baseX
    mov eax,[r12+ST_MI_ROW]
    mov ecx,[rbp-16]
    shr eax,cl
    shl eax,2
    mov [rbp-32],eax            ; baseY
    ; position source en demi-echantillons : pos2 = 2*base + (sub? d : 2d)
    mov eax,[r12+ST_DV_C]
    sar eax,3                   ; d colonne pixels luma
    cmp dword [rbp-12],0
    jne .posx
    add eax,eax
.posx:
    mov ecx,[rbp-28]
    lea ecx,[rcx*2]
    add eax,ecx                 ; pos2x
    mov ecx,eax
    and ecx,1
    mov [rbp-44],ecx            ; fracx
    sar eax,1
    mov [rbp-36],eax            ; col0
    mov eax,[r12+ST_DV_R]
    sar eax,3
    cmp dword [rbp-16],0
    jne .posy
    add eax,eax
.posy:
    mov ecx,[rbp-32]
    lea ecx,[rcx*2]
    add eax,ecx
    mov ecx,eax
    and ecx,1
    mov [rbp-48],ecx            ; fracy
    sar eax,1
    mov [rbp-40],eax            ; row0
    mov eax,[r12+ST_MI_COLS]
    shl eax,2
    add eax,[rbp-12]
    mov ecx,[rbp-12]
    shr eax,cl
    dec eax
    mov [rbp-52],eax            ; lastX
    mov eax,[r12+ST_MI_ROWS]
    shl eax,2
    add eax,[rbp-16]
    mov ecx,[rbp-16]
    shr eax,cl
    dec eax
    mov [rbp-56],eax            ; lastY
    mov dword [rbp-60],3        ; InterRound0
    mov dword [rbp-64],11       ; InterRound1
    cmp dword [r12+ST_DEPTH],12
    jne .rounds
    mov dword [rbp-60],5
    mov dword [rbp-64],9
.rounds:
    mov edi,[rbp-4]
    call A3Plane
    mov [rbp-80],rax
    mov [rbp-84],ecx
    ; passe horizontale : lignes row0..row0+predH
    mov dword [rbp-68],0        ; r
.hrow:
    mov eax,[rbp-68]
    cmp eax,[rbp-24]
    ja .hdone                   ; r <= predH
    mov eax,[rbp-40]
    add eax,[rbp-68]
    cmp eax,0
    jge .hr1
    xor eax,eax
.hr1:
    cmp eax,[rbp-56]
    jle .hr2
    mov eax,[rbp-56]
.hr2:
    mov r13d,eax                ; srcRow clampee
    mov dword [rbp-72],0        ; j
.hcol:
    mov eax,[rbp-72]
    cmp eax,[rbp-20]
    jae .hnext
    mov eax,[rbp-36]
    add eax,[rbp-72]
    cmp eax,0
    jge .hc1
    xor eax,eax
.hc1:
    cmp eax,[rbp-52]
    jle .hc2
    mov eax,[rbp-52]
.hc2:
    mov ecx,r13d
    imul ecx,[rbp-84]
    add ecx,eax
    mov rax,[rbp-80]
    movzx r14d,word [rax+rcx*2] ; v0
    cmp dword [rbp-44],0
    je .hcopy
    mov eax,[rbp-36]
    add eax,[rbp-72]
    inc eax
    cmp eax,0
    jge .hc3
    xor eax,eax
.hc3:
    cmp eax,[rbp-52]
    jle .hc4
    mov eax,[rbp-52]
.hc4:
    mov ecx,r13d
    imul ecx,[rbp-84]
    add ecx,eax
    mov rax,[rbp-80]
    movzx eax,word [rax+rcx*2]  ; v1
    add eax,r14d
    shl eax,6                   ; 64*(v0+v1)
    jmp .hround
.hcopy:
    mov eax,r14d
    shl eax,7                   ; 128*v0
.hround:
    mov ecx,[rbp-60]
    call A3Round2
    mov rcx,[r12+ST_IBCTMP]
    mov edx,[rbp-68]
    shl edx,7
    add edx,[rbp-72]
    mov [rcx+rdx*4],eax
    inc dword [rbp-72]
    jmp .hcol
.hnext:
    inc dword [rbp-68]
    jmp .hrow
.hdone:
    ; passe verticale + ecriture
    mov dword [rbp-68],0        ; i
.vrow:
    mov eax,[rbp-68]
    cmp eax,[rbp-24]
    jae .nextplane
    mov dword [rbp-72],0
.vcol:
    mov eax,[rbp-72]
    cmp eax,[rbp-20]
    jae .vnext
    mov rcx,[r12+ST_IBCTMP]
    mov edx,[rbp-68]
    shl edx,7
    add edx,[rbp-72]
    mov eax,[rcx+rdx*4]         ; inter[i][j]
    cmp dword [rbp-48],0
    je .vcopy
    add eax,[rcx+rdx*4+512]     ; + inter[i+1][j] (128*4)
    shl eax,6
    jmp .vround
.vcopy:
    shl eax,7
.vround:
    mov ecx,[rbp-64]
    call A3Round2
    call A3Clip1
    mov ecx,[rbp-32]
    add ecx,[rbp-68]
    imul ecx,[rbp-84]
    add ecx,[rbp-28]
    add ecx,[rbp-72]
    mov rdx,[rbp-80]
    mov [rdx+rcx*2],ax
    inc dword [rbp-72]
    jmp .vcol
.vnext:
    inc dword [rbp-68]
    jmp .vrow
.nextplane:
    inc dword [rbp-4]
    jmp .plane
.done:
    add rsp,96
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

; A3AboveTxWidth(edi=row, esi=col) -> eax get_above_tx_width (5.11.17)
; A3LeftTxHeight(edi=row, esi=col) -> eax get_left_tx_height.
A3AboveTxWidth:
    cmp edi,[r12+ST_MI_ROW]
    jne .tx
    cmp dword [r12+ST_AVAILU],0
    jne .chk
    mov eax,64
    ret
.chk:
    push rbx
    push r13
    mov r13d,edi
    mov ebx,esi
    mov ecx,3                   ; Skips
    lea edx,[rdi-1]
    mov r8d,esi
    call A3MiPtr
    cmp byte [rax],0
    je .txp
    mov ecx,4
    lea edx,[r13-1]
    mov r8d,ebx
    call A3SctPtr
    cmp byte [rax],0
    je .txp
    mov ecx,2                   ; MiSizes
    lea edx,[r13-1]
    mov r8d,ebx
    call A3MiPtr
    movzx eax,byte [rax]
    cmp eax,22
    jbe .szok
    xor eax,eax
.szok:
    lea rcx,[A3_NUM4_W]
    movzx eax,byte [rcx+rax]
    shl eax,2
    pop r13
    pop rbx
    ret
.txp:
    mov edi,r13d
    mov esi,ebx
    pop r13
    pop rbx
.tx:
    mov ecx,5
    lea edx,[rdi-1]
    mov r8d,esi
    call A3MiPtr
    movzx eax,byte [rax]
    cmp eax,19
    jbe .txok
    xor eax,eax
.txok:
    lea rcx,[A3_TX_W]
    movzx eax,byte [rcx+rax]
    ret

A3LeftTxHeight:
    cmp esi,[r12+ST_MI_COL]
    jne .tx
    cmp dword [r12+ST_AVAILL],0
    jne .chk
    mov eax,64
    ret
.chk:
    push rbx
    push r13
    mov r13d,edi
    mov ebx,esi
    mov ecx,3
    mov edx,edi
    lea r8d,[rsi-1]
    call A3MiPtr
    cmp byte [rax],0
    je .txp
    mov ecx,4
    mov edx,r13d
    lea r8d,[rbx-1]
    call A3SctPtr
    cmp byte [rax],0
    je .txp
    mov ecx,2
    mov edx,r13d
    lea r8d,[rbx-1]
    call A3MiPtr
    movzx eax,byte [rax]
    cmp eax,22
    jbe .szok
    xor eax,eax
.szok:
    lea rcx,[A3_NUM4_H]
    movzx eax,byte [rcx+rax]
    shl eax,2
    pop r13
    pop rbx
    ret
.txp:
    mov edi,r13d
    mov esi,ebx
    pop r13
    pop rbx
.tx:
    mov ecx,5
    mov edx,edi
    lea r8d,[rsi-1]
    call A3MiPtr
    movzx eax,byte [rax]
    cmp eax,19
    jbe .txok
    xor eax,eax
.txok:
    lea rcx,[A3_TX_H]
    movzx eax,byte [rcx+rax]
    ret

; A3ReadVarTxSize(edi=row, esi=col, edx=txSz, ecx=depth) :
; read_var_tx_size (5.11.17), MAX_VARTX_DEPTH=2. Remplit
; InterTxSizes des feuilles, ST_TXSIZE = derniere feuille.
; Preserve rbx/rbp/r13-r15.
A3ReadVarTxSize:
    cmp edi,[r12+ST_MI_ROWS]
    jae .done0
    cmp esi,[r12+ST_MI_COLS]
    jae .done0
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,48                  ; -4 row,-8 col,-12 txSz,-16 depth,
                                ; -20 subTxSz,-24 w4,-28 h4,-32 i,-36 j
    mov [rbp-4],edi
    mov [rbp-8],esi
    mov [rbp-12],edx
    mov [rbp-16],ecx
    cmp edx,0
    je .leaf                    ; TX_4X4 : pas de lecture
    cmp ecx,2
    jae .leaf                   ; MAX_VARTX_DEPTH
    ; ctx txfm_split
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    call A3AboveTxWidth
    lea rcx,[A3_TX_W]
    mov edx,[rbp-12]
    movzx ecx,byte [rcx+rdx]
    xor ebx,ebx
    cmp eax,ecx
    jae .ctx1
    mov ebx,1                   ; above
.ctx1:
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    call A3LeftTxHeight
    lea rcx,[A3_TX_H]
    mov edx,[rbp-12]
    movzx ecx,byte [rcx+rdx]
    cmp eax,ecx
    jae .ctx2
    inc ebx                     ; + left
.ctx2:
    lea rax,[A3_NUM4_W]
    mov ecx,[r12+ST_MI_SIZE]
    movzx eax,byte [rax+rcx]
    lea rcx,[A3_NUM4_H]
    mov edx,[r12+ST_MI_SIZE]
    movzx ecx,byte [rcx+rdx]
    cmp eax,ecx
    jae .sizeok
    mov eax,ecx
.sizeok:
    shl eax,2                   ; size = Max(BlockW,BlockH)
    cmp eax,64
    jbe .sizeok2
    mov eax,64
.sizeok2:
    bsr eax,eax
    sub eax,2                   ; maxTxSz = find_tx_size(size,size)
    mov r13d,eax
    lea rax,[A3_TX_SQR_UP]
    mov ecx,[rbp-12]
    movzx eax,byte [rax+rcx]
    xor edx,edx
    cmp eax,r13d
    je .ctx3
    mov edx,3
.ctx3:
    mov eax,4
    sub eax,r13d
    lea eax,[rax+rax*2]
    shl eax,1                   ; (5-1-maxTxSz)*6
    add eax,edx
    add eax,ebx                 ; ctx
    cmp eax,20
    jbe .ctxok
    mov eax,20                  ; defensif
.ctxok:
    A3SYM A3_CDFOFF_TXFMSPLIT,eax,3
    test eax,eax
    jz .leaf
    lea rax,[A3_SPLIT_TX]
    mov ecx,[rbp-12]
    movzx eax,byte [rax+rcx]
    mov [rbp-20],eax            ; subTxSz
    lea rax,[A3_TX_W]
    movzx eax,byte [rax+rcx]
    shr eax,2
    mov [rbp-24],eax            ; w4
    lea rax,[A3_TX_H]
    movzx eax,byte [rax+rcx]
    shr eax,2
    mov [rbp-28],eax            ; h4
    mov dword [rbp-32],0        ; i lignes
.iloop:
    mov eax,[rbp-32]
    cmp eax,[rbp-28]
    jae .done
    mov dword [rbp-36],0
.jloop:
    mov eax,[rbp-36]
    cmp eax,[rbp-24]
    jae .inext
    mov edi,[rbp-4]
    add edi,[rbp-32]
    mov esi,[rbp-8]
    add esi,[rbp-36]
    mov edx,[rbp-20]
    mov ecx,[rbp-16]
    inc ecx
    call A3ReadVarTxSize
    lea rax,[A3_TX_W]
    mov ecx,[rbp-20]
    movzx eax,byte [rax+rcx]
    shr eax,2
    add [rbp-36],eax
    jmp .jloop
.inext:
    lea rax,[A3_TX_H]
    mov ecx,[rbp-20]
    movzx eax,byte [rax+rcx]
    shr eax,2
    add [rbp-32],eax
    jmp .iloop
.leaf:
    mov eax,[rbp-12]
    mov [r12+ST_TXSIZE],eax
    lea rax,[A3_TX_W]
    mov ecx,[rbp-12]
    movzx eax,byte [rax+rcx]
    shr eax,2
    mov [rbp-24],eax
    lea rax,[A3_TX_H]
    movzx eax,byte [rax+rcx]
    shr eax,2
    mov [rbp-28],eax
    mov dword [rbp-32],0
.filly:
    mov eax,[rbp-32]
    cmp eax,[rbp-28]
    jae .done
    mov dword [rbp-36],0
.fillx:
    mov eax,[rbp-36]
    cmp eax,[rbp-24]
    jae .fillnext
    mov eax,[rbp-4]
    add eax,[rbp-32]
    cmp eax,[r12+ST_MI_ROWS]
    jae .fillskip
    mov eax,[rbp-8]
    add eax,[rbp-36]
    cmp eax,[r12+ST_MI_COLS]
    jae .fillskip
    mov ecx,5
    mov edx,[rbp-4]
    add edx,[rbp-32]
    mov r8d,[rbp-8]
    add r8d,[rbp-36]
    call A3MiPtr
    mov ecx,[rbp-12]
    mov [rax],cl
.fillskip:
    inc dword [rbp-36]
    jmp .fillx
.fillnext:
    inc dword [rbp-32]
    jmp .filly
.done:
    add rsp,48
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
.done0:
    ret

; A3ReadVarTxBlock : grille read_var_tx_size sur le bloc (5.11.16).
A3ReadVarTxBlock:
    push rbx
    push rbp
    push r13
    push r14
    mov rbp,rsp
    sub rsp,32                  ; -4 maxTxSz,-8 bw4,-12 bh4,-16 r,-20 c
    lea rax,[A3_MAX_TX_RECT]
    mov ecx,[r12+ST_MI_SIZE]
    movzx eax,byte [rax+rcx]
    mov [rbp-4],eax
    lea rax,[A3_NUM4_W]
    movzx eax,byte [rax+rcx]
    mov [rbp-8],eax
    lea rax,[A3_NUM4_H]
    movzx eax,byte [rax+rcx]
    mov [rbp-12],eax
    mov dword [rbp-16],0
.rloop:
    mov eax,[rbp-16]
    cmp eax,[rbp-12]
    jae .done
    mov dword [rbp-20],0
.cloop:
    mov eax,[rbp-20]
    cmp eax,[rbp-8]
    jae .rnext
    mov edi,[r12+ST_MI_ROW]
    add edi,[rbp-16]
    mov esi,[r12+ST_MI_COL]
    add esi,[rbp-20]
    mov edx,[rbp-4]
    xor ecx,ecx
    call A3ReadVarTxSize
    lea rax,[A3_TX_W]
    mov ecx,[rbp-4]
    movzx eax,byte [rax+rcx]
    shr eax,2
    add [rbp-20],eax
    jmp .cloop
.rnext:
    lea rax,[A3_TX_H]
    mov ecx,[rbp-4]
    movzx eax,byte [rax+rcx]
    shr eax,2
    add [rbp-16],eax
    jmp .rloop
.done:
    add rsp,32
    pop r14
    pop r13
    pop rbp
    pop rbx
    ret

; A3TransformTree(edi=startX, esi=startY, edx=w, ecx=h) :
; transform_tree (5.11.37) plan 0 inter. Preserve rbx/rbp/r13-r15.
A3TransformTree:
    mov eax,[r12+ST_MI_COLS]
    shl eax,2
    cmp edi,eax
    jae .done0
    mov eax,[r12+ST_MI_ROWS]
    shl eax,2
    cmp esi,eax
    jae .done0
    push rbx
    push rbp
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,32                  ; -4 startX,-8 startY,-12 w,-16 h,-20 txSz
    mov [rbp-4],edi
    mov [rbp-8],esi
    mov [rbp-12],edx
    mov [rbp-16],ecx
    mov ecx,5
    mov edx,esi
    shr edx,2
    mov r8d,edi
    shr r8d,2
    call A3MiPtr
    movzx eax,byte [rax]        ; lumaTxSz
    cmp eax,19
    jbe .txok
    xor eax,eax
.txok:
    lea rcx,[A3_TX_W]
    movzx ecx,byte [rcx+rax]
    cmp [rbp-12],ecx
    ja .split
    lea rcx,[A3_TX_H]
    movzx ecx,byte [rcx+rax]
    cmp [rbp-16],ecx
    ja .split
    ; feuille : txSz = find_tx_size(w,h)
    xor ecx,ecx
.find:
    cmp ecx,19
    jae .found0
    lea rax,[A3_TX_W]
    movzx eax,byte [rax+rcx]
    cmp eax,[rbp-12]
    jne .findnext
    lea rax,[A3_TX_H]
    movzx eax,byte [rax+rcx]
    cmp eax,[rbp-16]
    je .found
.findnext:
    inc ecx
    jmp .find
.found0:
    xor ecx,ecx                 ; defensif
.found:
    mov [rbp-20],ecx
    xor edi,edi                 ; plane 0
    mov esi,[r12+ST_MI_COL]
    shl esi,2                   ; baseX bloc
    mov edx,[r12+ST_MI_ROW]
    shl edx,2
    mov ecx,[rbp-20]
    mov r8d,[rbp-4]
    shr r8d,2
    sub r8d,[r12+ST_MI_COL]     ; x 4x4 relatif bloc
    mov r9d,[rbp-8]
    shr r9d,2
    sub r9d,[r12+ST_MI_ROW]
    call A3TransformBlock
    jmp .done
.split:
    mov eax,[rbp-12]
    cmp eax,[rbp-16]
    ja .splith
    jb .splitv
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    mov edx,[rbp-12]
    shr edx,1
    mov ecx,[rbp-16]
    shr ecx,1
    call A3TransformTree
    mov edi,[rbp-4]
    mov eax,[rbp-12]
    shr eax,1
    add edi,eax
    mov esi,[rbp-8]
    mov edx,[rbp-12]
    shr edx,1
    mov ecx,[rbp-16]
    shr ecx,1
    call A3TransformTree
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    mov eax,[rbp-16]
    shr eax,1
    add esi,eax
    mov edx,[rbp-12]
    shr edx,1
    mov ecx,[rbp-16]
    shr ecx,1
    call A3TransformTree
    mov edi,[rbp-4]
    mov eax,[rbp-12]
    shr eax,1
    add edi,eax
    mov esi,[rbp-8]
    mov eax,[rbp-16]
    shr eax,1
    add esi,eax
    mov edx,[rbp-12]
    shr edx,1
    mov ecx,[rbp-16]
    shr ecx,1
    call A3TransformTree
    jmp .done
.splith:
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    mov edx,[rbp-12]
    shr edx,1
    mov ecx,[rbp-16]
    call A3TransformTree
    mov edi,[rbp-4]
    mov eax,[rbp-12]
    shr eax,1
    add edi,eax
    mov esi,[rbp-8]
    mov edx,[rbp-12]
    shr edx,1
    mov ecx,[rbp-16]
    call A3TransformTree
    jmp .done
.splitv:
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    mov edx,[rbp-12]
    mov ecx,[rbp-16]
    shr ecx,1
    call A3TransformTree
    mov edi,[rbp-4]
    mov esi,[rbp-8]
    mov eax,[rbp-16]
    shr eax,1
    add esi,eax
    mov edx,[rbp-12]
    mov ecx,[rbp-16]
    shr ecx,1
    call A3TransformTree
.done:
    add rsp,32
    pop r15
    pop r14
    pop r13
    pop rbp
    pop rbx
.done0:
    ret

; AV1 inverse quant matrices, normative constants (row-major).
; Data from dav1d src/qm.c, SHA-256 3401e6d07323d78f5f7e0e3e43c7ba0674e5b404618562cce14ef250ddbe7c08.
; Copyright © 2018, VideoLAN and dav1d authors
; Copyright © 2018, Two Orioles, LLC
; All rights reserved.
;
; Redistribution and use in source and binary forms, with or without
; modification, are permitted provided that the following conditions are met:
;
; 1. Redistributions of source code must retain the above copyright notice, this
; list of conditions and the following disclaimer.
;
; 2. Redistributions in binary form must reproduce the above copyright notice,
; this list of conditions and the following disclaimer in the documentation
; and/or other materials provided with the distribution.
;
; THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
; ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
; WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
; DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR
; ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
; (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
; ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
; (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
; SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
section .rdata
align 16
A3_QM_RND: times 8 dd 16
A3_QM_MASK: times 8 dd 0xffffff
A3_QM_OFFSETS:
    dd A3_QM_4x4-A3_QM_OFFSETS,A3_QM_8x8-A3_QM_OFFSETS,A3_QM_16x16-A3_QM_OFFSETS,A3_QM_32x32-A3_QM_OFFSETS,A3_QM_32x32-A3_QM_OFFSETS,A3_QM_4x8-A3_QM_OFFSETS,A3_QM_8x4-A3_QM_OFFSETS,A3_QM_8x16-A3_QM_OFFSETS,A3_QM_16x8-A3_QM_OFFSETS,A3_QM_16x32-A3_QM_OFFSETS,A3_QM_32x16-A3_QM_OFFSETS,A3_QM_32x32-A3_QM_OFFSETS,A3_QM_32x32-A3_QM_OFFSETS,A3_QM_4x16-A3_QM_OFFSETS,A3_QM_16x4-A3_QM_OFFSETS,A3_QM_8x32-A3_QM_OFFSETS,A3_QM_32x8-A3_QM_OFFSETS,A3_QM_16x32-A3_QM_OFFSETS,A3_QM_32x16-A3_QM_OFFSETS
A3_QM_4x4:
    db 32,43,73,97,43,67,94,110,73,94,137,150,97,110,150,200,35,46,57,66,46,60,69,71,57,69,90,90,66,71,90,109
    db 32,41,69,92,41,63,88,103,69,88,127,140,92,103,140,184,33,45,56,64,45,58,66,69,56,66,86,87,64,69,87,105
    db 32,38,63,86,38,56,78,97,63,78,113,130,86,97,130,169,32,45,53,63,45,55,62,67,53,62,80,84,63,67,84,101
    db 32,37,58,81,37,54,72,91,58,72,102,121,81,91,121,156,32,45,51,61,45,54,59,65,51,59,75,81,61,65,81,97
    db 32,34,53,75,34,49,64,81,53,64,91,112,75,81,112,140,32,46,49,58,46,53,55,62,49,55,70,78,58,62,78,91
    db 32,34,49,72,34,48,60,79,49,60,82,104,72,79,104,134,32,46,47,57,46,53,54,60,47,54,66,75,57,60,75,89
    db 32,33,45,62,33,39,51,64,45,51,71,87,62,64,87,108,31,42,47,53,42,48,50,54,47,50,61,67,53,54,67,78
    db 32,33,42,55,33,38,46,57,42,46,63,75,55,57,75,92,31,41,46,51,41,48,48,51,46,48,58,62,51,51,62,71
    db 32,32,38,51,32,35,40,49,38,40,54,64,51,49,64,81,31,38,47,49,38,47,46,46,47,46,54,57,49,46,57,66
    db 32,32,35,43,32,34,37,43,35,37,48,54,43,43,54,65,31,37,47,47,37,44,47,45,47,47,53,53,47,45,53,59
    db 32,32,34,38,32,33,35,39,34,35,39,45,38,39,45,54,31,34,42,47,34,39,45,46,42,45,48,49,47,46,49,54
    db 32,32,32,35,32,32,33,35,32,33,35,38,35,35,38,46,31,32,38,46,32,34,41,46,38,41,47,47,46,46,47,52
    db 31,32,32,32,32,32,32,33,32,32,33,34,32,33,34,35,31,31,34,38,31,32,35,40,34,35,39,43,38,40,43,47
    db 31,31,31,32,31,32,32,32,31,32,32,32,32,32,32,33,31,31,31,34,31,31,31,35,31,31,32,35,34,35,35,39
    db 31,31,31,31,31,32,32,32,31,32,32,32,31,32,32,32,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
A3_QM_4x8:
    db 32,42,75,91,33,42,69,86,37,58,84,91,49,71,103,110,65,84,125,128,80,97,142,152,91,100,145,178,104,112,146,190
    db 31,47,60,66,40,45,54,61,46,56,64,64,48,61,75,73,54,65,85,82,61,69,92,92,64,68,90,102,68,71,87,105
    db 32,42,69,88,33,42,64,83,36,56,77,88,46,67,93,105,60,79,112,122,75,92,130,144,86,95,136,167,98,105,136,177
    db 31,47,57,65,40,45,52,61,46,55,61,63,47,60,70,72,52,64,79,81,59,68,87,90,63,66,88,99,66,69,85,102
    db 32,38,62,86,32,40,58,80,34,51,68,85,44,61,85,101,54,69,98,117,72,84,118,136,82,89,129,157,92,98,127,165
    db 31,47,54,64,38,46,50,60,46,53,57,62,46,56,66,71,50,59,74,79,57,64,82,88,61,65,85,97,65,67,82,99
    db 32,35,59,83,32,36,57,78,34,47,65,82,41,53,78,97,51,61,92,111,65,73,108,129,75,81,117,148,86,92,119,154
    db 31,47,53,63,36,47,50,59,46,52,55,61,45,53,63,70,49,55,71,77,54,58,77,86,59,61,81,94,63,65,80,95
    db 32,35,51,77,32,36,50,72,34,42,54,75,38,51,67,87,48,59,80,103,60,68,92,119,72,79,104,135,81,86,112,144
    db 31,47,50,61,36,47,47,57,43,50,50,58,45,53,58,65,47,54,66,74,52,56,70,82,57,60,75,90,61,63,77,93
    db 32,35,51,75,32,36,50,71,34,42,54,73,37,50,65,84,45,56,76,96,54,63,87,110,65,73,97,125,75,81,106,136
    db 31,47,50,60,36,47,47,56,43,50,50,57,46,53,57,64,46,54,64,71,50,55,68,78,54,58,72,85,59,61,75,90
    db 32,34,43,62,32,34,42,59,33,37,44,58,35,43,54,68,41,48,64,79,49,54,71,91,57,60,78,101,66,68,86,111
    db 31,42,47,54,33,44,45,51,40,47,46,50,47,50,54,57,45,49,59,64,48,50,61,70,51,52,63,75,55,55,66,79
    db 32,32,42,56,32,33,41,53,32,35,42,52,34,37,50,59,38,40,58,68,44,45,66,78,50,50,71,86,61,58,79,97
    db 31,38,47,52,32,40,45,49,39,47,45,48,44,47,51,53,46,47,56,58,47,46,59,64,48,47,61,68,53,50,64,73
    db 32,32,37,52,32,33,36,49,32,34,38,49,34,37,44,54,35,38,49,60,40,42,55,69,46,46,59,76,52,51,64,83
    db 31,38,47,50,31,40,46,48,36,44,47,47,42,47,50,50,47,48,53,54,46,46,54,60,48,46,55,64,50,48,56,67
    db 31,32,35,43,32,33,34,41,32,34,36,42,32,35,38,42,34,37,43,49,37,40,49,56,42,43,53,63,46,46,56,67
    db 31,38,47,48,31,40,46,45,35,43,47,46,39,47,47,45,43,47,50,50,47,47,53,55,46,46,53,58,48,46,54,59
    db 31,32,34,39,32,32,34,38,32,33,34,38,32,33,36,40,33,34,38,42,34,36,41,47,37,38,44,52,40,40,46,56
    db 31,34,42,48,31,35,42,46,33,37,44,46,36,41,46,46,40,44,48,48,45,46,49,51,47,47,50,54,47,46,49,55
    db 31,31,32,35,32,32,32,35,32,32,33,34,32,32,34,36,32,33,35,38,33,33,36,40,34,34,37,42,35,34,38,48
    db 31,31,37,48,31,31,38,47,31,32,40,46,34,36,43,47,37,39,46,47,39,41,47,48,42,43,47,50,48,46,48,53
    db 31,31,32,32,31,32,32,32,32,32,32,32,32,32,32,33,32,32,33,34,32,32,34,34,32,33,34,35,33,33,35,36
    db 31,31,35,37,31,31,36,38,31,32,37,39,31,32,37,40,34,36,40,43,35,37,42,44,38,40,45,47,41,42,45,47
    db 31,31,31,32,31,32,32,32,31,32,32,32,31,32,32,32,31,32,32,32,31,32,32,33,32,32,32,33,32,32,32,33
    db 31,31,31,34,31,31,31,35,31,31,31,35,31,32,32,36,31,32,32,36,31,33,33,37,34,36,36,40,34,36,36,40
    db 31,31,31,31,31,31,31,31,31,32,32,32,31,32,32,32,31,32,32,32,31,32,32,32,31,32,32,32,31,32,32,32
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,30,31,32,32
A3_QM_4x16:
    db 31,44,79,96,32,41,72,90,32,42,71,86,34,48,73,83,34,54,78,89,41,63,90,95,45,67,96,102,54,75,110,111
    db 60,79,118,123,72,90,133,135,75,92,136,149,83,100,142,160,88,100,140,173,94,101,144,180,101,108,141,188,108,115,151,197
    db 31,49,63,69,32,45,57,65,36,46,56,62,43,49,57,60,46,53,60,63,45,58,67,66,46,59,71,70,50,62,78,74
    db 52,64,82,80,57,67,89,85,59,68,90,91,62,71,91,96,63,69,89,101,65,68,89,103,67,70,86,105,69,72,88,107
    db 31,44,73,93,32,41,67,87,32,42,65,83,33,44,66,81,34,54,74,86,37,58,79,92,44,66,90,98,49,71,99,107
    db 56,77,107,117,65,84,119,129,72,90,127,141,78,95,133,151,84,95,132,163,89,95,136,169,95,101,132,175,101,108,141,183
    db 31,49,61,69,32,45,55,64,36,46,54,61,41,47,54,59,46,53,59,62,46,56,62,65,46,59,68,68,48,61,73,73
    db 51,63,77,78,54,65,82,84,57,67,86,89,60,69,88,93,62,67,86,98,64,66,87,100,65,68,83,102,67,70,86,103
    db 31,39,65,90,32,38,60,84,32,39,59,81,33,40,58,78,34,47,65,83,37,54,73,89,41,58,79,94,46,62,86,102
    db 53,68,97,112,60,73,105,123,65,78,111,134,74,85,120,143,79,90,125,154,84,90,128,158,89,95,124,164,94,101,131,170
    db 31,48,57,68,32,46,53,63,36,46,51,60,40,46,50,58,44,51,54,61,46,54,60,64,45,56,64,67,47,57,68,71
    db 49,58,73,77,52,60,76,82,54,62,79,87,58,64,82,91,60,66,84,95,62,64,84,97,64,66,81,99,65,68,83,100
    db 31,36,62,88,32,35,58,82,32,36,57,79,33,38,56,76,34,42,61,81,34,48,66,85,39,51,74,91,44,56,82,98
    db 49,60,90,107,54,63,95,117,60,68,102,127,68,75,110,135,75,81,117,145,79,85,120,148,84,89,116,153,88,94,123,159
    db 31,48,56,67,32,46,52,62,35,47,50,60,40,47,49,57,43,50,53,60,46,53,56,63,45,53,61,66,46,54,65,70
    db 48,54,70,75,50,55,72,80,52,56,75,85,56,59,79,89,58,61,81,93,60,63,82,94,62,64,79,96,63,66,81,97
    db 31,36,53,81,32,35,51,76,32,35,49,73,32,37,49,71,33,41,53,74,34,48,60,80,37,50,65,85,41,53,71,91
    db 45,56,76,98,49,60,82,105,54,63,87,112,61,69,93,121,68,75,100,130,74,80,105,137,78,84,109,142,83,88,114,148
    db 31,48,52,64,31,47,49,60,33,46,48,57,38,47,47,56,42,49,50,57,46,53,54,61,46,53,57,64,45,53,61,68
    db 46,54,64,71,48,54,66,75,50,55,68,78,52,57,71,83,56,59,73,87,58,61,75,90,60,62,76,92,62,64,78,94
    db 31,36,53,79,32,35,51,75,32,34,49,72,32,36,50,71,33,38,49,69,34,42,54,73,34,48,60,78,37,50,65,84
    db 41,53,71,90,45,56,76,96,49,60,82,103,54,63,87,110,60,68,92,118,65,73,97,125,72,79,104,133,75,81,106,136
    db 31,48,52,63,31,47,50,60,32,46,48,57,36,47,47,56,40,47,47,54,43,50,50,57,46,53,54,60,46,53,57,64
    db 45,53,61,67,46,54,64,71,48,54,66,75,50,55,68,78,52,56,70,82,54,58,72,85,57,60,75,89,59,61,75,90
    db 31,34,44,65,32,34,43,62,32,33,41,59,32,35,43,59,32,37,43,58,34,39,48,63,34,42,53,67,36,44,57,71
    db 39,46,60,76,42,48,64,81,45,51,67,85,50,54,72,92,54,58,76,98,60,63,80,105,66,68,85,111,73,74,91,118
    db 31,42,49,57,31,42,47,54,32,42,45,52,35,45,46,51,40,47,46,50,43,48,49,53,46,50,53,56,46,50,55,58
    db 46,49,57,61,46,49,59,64,47,50,60,67,48,50,61,71,50,52,63,73,52,53,64,76,55,55,66,79,58,58,68,82
    db 31,32,44,58,32,32,42,55,32,33,41,53,32,34,42,53,32,34,42,53,32,35,42,52,34,37,48,57,35,38,54,63
    db 37,40,57,67,39,41,60,70,41,43,63,74,45,46,67,79,50,50,71,86,54,53,74,90,57,56,77,93,61,58,79,97
    db 31,37,49,54,31,38,47,51,32,40,45,49,34,42,45,49,37,44,45,48,39,47,45,48,42,47,49,51,47,48,53,55
    db 46,47,55,58,46,46,57,60,46,46,58,62,47,46,59,65,48,47,61,68,50,48,62,70,51,49,63,71,53,50,64,73
    db 31,32,38,53,32,32,37,51,32,32,36,49,32,33,36,49,32,34,38,50,32,35,39,49,33,36,41,51,34,37,44,54
    db 35,38,49,60,37,40,51,63,38,40,52,65,42,43,56,71,45,45,58,75,47,47,60,77,51,50,63,82,55,54,67,87
    db 31,37,48,52,31,38,47,50,31,39,46,48,32,40,46,48,35,43,46,47,39,47,47,47,40,47,48,48,42,47,50,50
    db 47,48,53,54,47,47,53,56,46,47,54,57,46,46,55,61,47,46,55,63,48,47,55,64,49,47,56,66,51,49,57,68
    db 31,32,36,44,32,32,35,42,32,32,35,41,32,33,34,41,32,34,36,42,32,34,36,42,32,35,38,42,33,36,40,44
    db 34,37,42,48,35,38,47,52,35,38,48,54,38,40,50,58,40,41,51,60,42,43,53,63,45,45,56,66,46,46,56,67
    db 31,37,48,49,31,38,47,47,31,39,46,46,31,40,46,45,34,42,47,45,35,43,47,46,39,47,47,45,40,47,48,47
    db 42,47,50,49,46,48,52,53,47,48,53,53,47,47,53,56,47,46,53,57,46,46,53,58,48,46,54,59,48,46,54,59
    db 31,32,34,39,32,32,34,38,32,32,34,38,32,32,33,37,32,32,33,37,32,33,35,39,32,33,35,39,32,34,37,40
    db 32,34,37,40,34,35,39,45,34,35,39,45,35,36,43,51,35,36,43,51,38,39,45,54,38,39,45,54,42,42,48,58
    db 31,33,42,48,31,34,42,47,31,34,42,47,31,35,42,45,31,35,42,45,34,39,45,46,34,39,45,46,38,43,47,46
    db 38,43,47,46,42,45,48,50,42,45,48,50,48,47,50,53,48,47,50,53,47,46,50,54,47,46,50,54,47,45,49,56
    db 31,31,32,36,31,32,32,35,32,32,32,35,32,32,32,35,32,32,33,34,32,32,33,34,32,32,34,36,32,32,34,36
    db 32,32,34,37,32,33,35,38,32,33,35,38,33,33,36,41,34,34,37,42,34,34,37,44,35,34,38,48,35,34,38,48
    db 31,31,37,48,31,31,38,47,31,31,38,47,31,32,39,46,31,32,40,46,31,32,40,46,34,35,42,47,34,36,43,47
    db 36,37,44,47,38,40,47,47,38,40,47,47,41,42,47,49,42,43,47,50,44,44,47,51,48,46,48,53,48,46,48,53
    db 31,31,32,32,31,32,32,32,31,32,32,32,31,32,32,32,31,32,32,32,32,32,32,33,32,32,32,33,32,32,33,33
    db 32,32,33,34,32,32,33,34,32,32,33,34,32,32,34,35,32,33,34,35,32,33,34,35,33,33,35,36,34,34,36,37
    db 31,31,35,37,31,31,35,38,31,31,36,38,31,31,36,38,31,32,36,39,31,32,37,40,31,32,37,40,31,33,38,40
    db 33,35,40,42,34,36,40,43,34,36,40,43,36,38,43,45,38,40,45,47,38,40,45,47,39,41,45,47,42,43,46,47
    db 31,31,31,32,31,31,31,32,31,32,32,32,31,32,32,32,31,32,32,32,31,32,32,32,31,32,32,32,31,32,32,32
    db 31,32,32,32,31,32,32,32,31,32,32,32,32,32,32,33,32,32,32,33,32,32,32,33,32,32,32,33,32,32,32,33
    db 31,31,31,34,31,31,31,34,31,31,31,35,31,31,31,35,31,31,31,35,31,31,31,35,31,32,32,36,31,32,32,36
    db 31,32,32,36,31,32,32,36,31,32,32,36,32,33,33,37,33,35,35,39,34,36,36,40,34,36,36,40,34,36,36,40
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,31,32,32,32,31,32,32,32,31,32,32,32,31,32,32,32
    db 31,32,32,32,31,32,32,32,31,32,32,32,31,32,32,32,31,32,32,32,31,32,32,32,31,32,32,32,31,32,32,32
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,31,31,32,32,31,31,32,32,30,31,32,32
A3_QM_8x4:
    db 32,33,37,49,65,80,91,104,42,42,58,71,84,97,100,112,75,69,84,103,125,142,145,146,91,86,91,110,128,152,178,190
    db 31,40,46,48,54,61,64,68,47,45,56,61,65,69,68,71,60,54,64,75,85,92,90,87,66,61,64,73,82,92,102,105
    db 32,33,36,46,60,75,86,98,42,42,56,67,79,92,95,105,69,64,77,93,112,130,136,136,88,83,88,105,122,144,167,177
    db 31,40,46,47,52,59,63,66,47,45,55,60,64,68,66,69,57,52,61,70,79,87,88,85,65,61,63,72,81,90,99,102
    db 32,32,34,44,54,72,82,92,38,40,51,61,69,84,89,98,62,58,68,85,98,118,129,127,86,80,85,101,117,136,157,165
    db 31,38,46,46,50,57,61,65,47,46,53,56,59,64,65,67,54,50,57,66,74,82,85,82,64,60,62,71,79,88,97,99
    db 32,32,34,41,51,65,75,86,35,36,47,53,61,73,81,92,59,57,65,78,92,108,117,119,83,78,82,97,111,129,148,154
    db 31,36,46,45,49,54,59,63,47,47,52,53,55,58,61,65,53,50,55,63,71,77,81,80,63,59,61,70,77,86,94,95
    db 32,32,34,38,48,60,72,81,35,36,42,51,59,68,79,86,51,50,54,67,80,92,104,112,77,72,75,87,103,119,135,144
    db 31,36,43,45,47,52,57,61,47,47,50,53,54,56,60,63,50,47,50,58,66,70,75,77,61,57,58,65,74,82,90,93
    db 32,32,34,37,45,54,65,75,35,36,42,50,56,63,73,81,51,50,54,65,76,87,97,106,75,71,73,84,96,110,125,136
    db 31,36,43,46,46,50,54,59,47,47,50,53,54,55,58,61,50,47,50,57,64,68,72,75,60,56,57,64,71,78,85,90
    db 32,32,33,35,41,49,57,66,34,34,37,43,48,54,60,68,43,42,44,54,64,71,78,86,62,59,58,68,79,91,101,111
    db 31,33,40,47,45,48,51,55,42,44,47,50,49,50,52,55,47,45,46,54,59,61,63,66,54,51,50,57,64,70,75,79
    db 32,32,32,34,38,44,50,61,32,33,35,37,40,45,50,58,42,41,42,50,58,66,71,79,56,53,52,59,68,78,86,97
    db 31,32,39,44,46,47,48,53,38,40,47,47,47,46,47,50,47,45,45,51,56,59,61,64,52,49,48,53,58,64,68,73
    db 32,32,32,34,35,40,46,52,32,33,34,37,38,42,46,51,37,36,38,44,49,55,59,64,52,49,49,54,60,69,76,83
    db 31,31,36,42,47,46,48,50,38,40,44,47,48,46,46,48,47,46,47,50,53,54,55,56,50,48,47,50,54,60,64,67
    db 31,32,32,32,34,37,42,46,32,33,34,35,37,40,43,46,35,34,36,38,43,49,53,56,43,41,42,42,49,56,63,67
    db 31,31,35,39,43,47,46,48,38,40,43,47,47,47,46,46,47,46,47,47,50,53,53,54,48,45,46,45,50,55,58,59
    db 31,32,32,32,33,34,37,40,32,32,33,33,34,36,38,40,34,34,34,36,38,41,44,46,39,38,38,40,42,47,52,56
    db 31,31,33,36,40,45,47,47,34,35,37,41,44,46,47,46,42,42,44,46,48,49,50,49,48,46,46,46,48,51,54,55
    db 31,32,32,32,32,33,34,35,31,32,32,32,33,33,34,34,32,32,33,34,35,36,37,38,35,35,34,36,38,40,42,48
    db 31,31,31,34,37,39,42,48,31,31,32,36,39,41,43,46,37,38,40,43,46,47,47,48,48,47,46,47,47,48,50,53
    db 31,31,32,32,32,32,32,33,31,32,32,32,32,32,33,33,32,32,32,32,33,34,34,35,32,32,32,33,34,34,35,36
    db 31,31,31,31,34,35,38,41,31,31,32,32,36,37,40,42,35,36,37,37,40,42,45,45,37,38,39,40,43,44,47,47
    db 31,31,31,31,31,31,32,32,31,32,32,32,32,32,32,32,31,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33
    db 31,31,31,31,31,31,34,34,31,31,31,32,32,33,36,36,31,31,31,32,32,33,36,36,34,35,35,36,36,37,40,40
    db 31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,30,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,31,31,31,31,31,31,32,32
A3_QM_8x8:
    db 32,32,38,51,68,84,95,109,32,35,40,49,63,76,89,102,38,40,54,65,78,91,98,106,51,49,65,82,97,111,113,121
    db 68,63,78,97,117,134,138,142,84,76,91,111,134,152,159,168,95,89,98,113,138,159,183,199,109,102,106,121,142,168,199,220
    db 31,38,47,50,57,63,67,71,38,47,46,47,52,57,62,67,47,46,54,57,61,66,67,68,50,47,57,66,72,77,75,75
    db 57,52,61,72,82,88,86,84,63,57,66,77,88,96,95,95,67,62,67,75,86,95,104,107,71,67,68,75,84,95,107,113
    db 32,32,37,47,62,78,90,102,32,35,39,46,58,72,84,96,37,39,51,60,71,84,93,100,47,46,60,73,87,100,106,113
    db 62,58,71,87,105,121,129,132,78,72,84,100,121,140,148,155,90,84,93,106,129,148,169,183,102,96,100,113,132,155,183,201
    db 31,38,47,48,54,61,66,69,38,47,47,46,50,55,61,65,47,47,53,55,58,63,65,66,48,46,55,62,67,72,73,73
    db 54,50,58,67,76,83,84,82,61,55,63,72,83,91,92,92,66,61,65,73,84,92,101,103,69,65,66,73,82,92,103,109
    db 32,32,35,46,57,76,85,96,32,34,37,45,54,70,79,90,35,37,48,56,64,79,87,93,46,45,56,70,80,96,100,105
    db 57,54,64,80,93,111,121,122,76,70,79,96,111,134,138,144,85,79,87,100,121,138,156,168,96,90,93,105,122,144,168,184
    db 31,36,47,48,52,60,64,67,36,43,47,46,49,55,59,63,47,47,53,54,55,60,63,64,48,46,54,61,65,70,71,71
    db 52,49,55,65,71,78,81,79,60,55,60,70,78,89,89,89,64,59,63,71,81,89,97,99,67,63,64,71,79,89,99,104
    db 32,32,35,42,53,68,78,90,32,33,36,42,51,64,74,84,35,36,46,52,60,72,80,87,42,42,52,63,73,84,92,98
    db 53,51,60,73,86,100,109,114,68,64,72,84,100,117,128,133,78,74,80,92,109,128,140,155,90,84,87,98,114,133,155,168
    db 31,34,46,47,50,57,61,65,34,39,47,45,48,53,57,61,46,47,52,52,54,58,61,62,47,45,52,58,62,65,68,68
    db 50,48,54,62,68,73,77,76,57,53,58,65,73,82,86,86,61,57,61,68,77,86,91,95,65,61,62,68,76,86,95,100
    db 32,32,34,39,50,62,76,84,32,33,35,40,48,59,71,79,34,35,39,46,53,63,74,81,39,40,46,56,65,75,86,92
    db 50,48,53,65,78,90,101,106,62,59,63,75,90,105,118,123,76,71,74,86,101,118,134,142,84,79,81,92,106,123,142,153
    db 31,34,42,47,49,54,60,64,34,39,45,46,47,51,56,59,42,45,48,49,50,53,57,60,47,46,49,55,58,61,65,66
    db 49,47,50,58,65,69,73,74,54,51,53,61,69,76,82,83,60,56,57,65,73,82,89,92,64,59,60,66,74,83,92,96
    db 32,32,34,38,46,56,68,78,32,33,35,39,45,54,64,74,34,35,39,45,51,58,68,76,38,39,45,54,61,69,78,86
    db 46,45,51,61,71,80,90,99,56,54,58,69,80,92,103,113,68,64,68,78,90,103,117,128,78,74,76,86,99,113,128,140
    db 31,34,42,47,48,52,57,61,34,39,45,46,46,49,53,57,42,45,48,49,50,52,55,58,47,46,49,54,56,58,61,64
    db 48,46,50,56,61,65,68,71,52,49,52,58,65,71,75,79,57,53,55,61,68,75,82,86,61,57,58,64,71,79,86,91
    db 31,32,32,35,42,51,59,69,32,32,33,35,41,49,56,65,32,33,35,38,43,49,56,64,35,35,38,48,54,59,66,73
    db 42,41,43,54,63,71,77,85,51,49,49,59,71,81,89,97,59,56,56,66,77,89,98,108,69,65,64,73,85,97,108,119
    db 31,32,38,48,47,50,53,57,32,35,42,47,45,47,50,54,38,42,47,48,45,47,49,52,48,47,48,53,53,54,56,58
    db 47,45,45,53,58,61,63,65,50,47,47,54,61,66,69,72,53,50,49,56,63,69,73,77,57,54,52,58,65,72,77,82
    db 31,32,32,34,38,46,52,63,32,32,32,34,37,44,49,59,32,32,35,37,40,45,49,58,34,34,37,42,47,52,56,65
    db 38,37,40,47,54,60,65,73,46,44,45,52,60,69,75,84,52,49,49,56,65,75,82,92,63,59,58,65,73,84,92,105
    db 31,31,38,44,47,48,50,55,31,32,40,44,45,46,47,52,38,40,47,47,46,46,47,50,44,44,47,50,51,51,52,54
    db 47,45,46,51,54,56,57,60,48,46,46,51,56,61,63,66,50,47,47,52,57,63,66,70,55,52,50,54,60,66,70,76
    db 31,32,32,34,35,41,47,53,32,32,32,33,34,40,44,50,32,32,34,35,37,41,45,51,34,33,35,39,42,47,51,55
    db 35,34,37,42,48,53,57,61,41,40,41,47,53,60,65,70,47,44,45,51,57,65,71,77,53,50,51,55,61,70,77,85
    db 31,31,35,42,48,47,49,51,31,32,36,42,46,45,46,48,35,36,41,45,47,45,46,48,42,42,45,48,50,49,50,51
    db 48,46,47,50,53,53,54,54,47,45,45,49,53,57,59,60,49,46,46,50,54,59,61,64,51,48,48,51,54,60,64,68
    db 31,31,32,32,34,37,43,47,31,32,32,32,34,36,41,44,32,32,33,34,35,38,42,45,32,32,34,35,37,39,42,46
    db 34,34,35,37,41,45,49,52,37,36,38,39,45,51,56,59,43,41,42,42,49,56,63,67,47,44,45,46,52,59,67,71
    db 31,31,34,37,43,48,47,49,31,32,35,40,43,46,45,46,34,35,39,43,45,46,45,46,37,40,43,47,47,47,45,46
    db 43,43,45,47,49,50,50,50,48,46,46,47,50,53,55,55,47,45,45,45,50,55,58,60,49,46,46,46,50,55,60,61
    db 31,31,32,32,33,34,37,41,31,32,32,32,33,34,36,39,32,32,32,33,34,35,37,40,32,32,33,34,35,36,38,41
    db 33,33,34,35,37,39,41,44,34,34,35,36,39,43,46,49,37,36,37,38,41,46,51,54,41,39,40,41,44,49,54,58
    db 31,31,32,35,39,45,48,48,31,31,33,37,41,44,46,46,32,33,35,39,42,45,46,45,35,37,39,43,45,47,47,46
    db 39,41,42,45,47,48,48,47,45,44,45,47,48,50,51,51,48,46,46,47,48,51,53,54,48,46,45,46,47,51,54,56
    db 31,31,31,32,32,32,34,35,31,32,32,32,32,33,34,35,31,32,32,32,32,33,33,34,32,32,32,33,34,34,35,36
    db 32,32,32,34,35,35,36,38,32,33,33,34,35,36,38,40,34,34,33,35,36,38,39,42,35,35,34,36,38,40,42,48
    db 31,31,30,34,36,39,42,48,31,31,31,34,37,40,42,47,30,31,32,35,39,41,42,46,34,34,35,39,42,44,45,47
    db 36,37,39,42,46,47,47,47,39,40,41,44,47,47,48,49,42,42,42,45,47,48,48,50,48,47,46,47,47,49,50,53
    db 31,31,31,31,32,32,32,33,31,32,32,32,32,32,32,33,31,32,32,32,32,32,32,33,31,32,32,32,32,32,32,33
    db 32,32,32,32,33,33,34,35,32,32,32,32,33,34,34,35,32,32,32,32,34,34,35,36,33,33,33,33,35,35,36,38
    db 31,31,31,30,34,35,37,40,31,31,31,31,34,35,38,41,31,31,31,31,35,36,39,41,30,31,31,32,35,36,40,42
    db 34,34,35,35,39,40,43,44,35,35,36,36,40,41,44,45,37,38,39,40,43,44,47,47,40,41,41,42,44,45,47,48
    db 31,31,31,31,31,31,32,32,31,32,32,32,32,32,32,32,31,32,32,32,32,32,32,32,31,32,32,32,32,32,32,32
    db 31,32,32,32,32,32,32,32,31,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,32,32,32,32,32,32,33,33
    db 31,31,31,31,30,31,33,33,31,31,31,31,31,32,34,34,31,31,31,31,31,32,34,34,31,31,31,31,31,32,35,35
    db 30,31,31,31,32,32,35,35,31,32,32,32,32,33,36,36,33,34,34,35,35,36,39,39,33,34,34,35,35,36,39,39
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,31,31,32,32,32,32,32,32
    db 31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,30,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,30,31,31,31,31,31,31,31
A3_QM_8x16:
    db 32,32,36,53,65,87,93,99,31,33,34,49,59,78,86,93,32,34,36,50,59,77,82,89,34,37,42,54,63,79,80,88
    db 36,38,48,60,68,84,86,90,44,43,53,71,79,95,94,97,48,46,56,76,85,102,105,105,58,54,63,87,98,116,112,115
    db 65,58,68,92,105,124,122,124,79,70,79,104,118,141,135,135,82,72,81,106,121,144,149,146,91,80,88,106,130,148,162,159
    db 97,86,94,107,128,157,167,171,103,93,98,114,131,150,174,186,110,100,101,117,138,161,183,193,118,107,105,118,136,157,182,203
    db 32,37,48,52,57,66,68,71,30,40,46,48,52,60,63,66,33,43,47,47,51,59,60,63,42,47,50,50,53,60,59,62
    db 49,48,53,54,57,62,62,62,49,46,53,61,64,69,66,66,50,46,54,64,67,73,72,70,54,49,55,68,73,80,76,75
    db 57,50,56,70,76,84,80,79,63,55,60,75,82,92,87,84,64,56,61,75,83,93,93,89,68,59,64,74,86,94,98,94
    db 70,62,66,73,83,96,99,98,72,64,66,75,83,92,101,104,74,67,66,74,84,94,103,106,76,69,67,73,82,91,101,109
    db 32,32,36,47,65,79,90,96,31,32,35,44,60,72,84,90,32,34,36,45,59,71,80,87,32,35,40,47,60,71,78,85
    db 36,37,48,56,68,78,83,87,39,40,50,60,73,84,91,94,47,45,56,69,84,95,101,101,53,50,60,75,92,103,108,110
    db 61,56,65,81,100,113,116,118,71,64,73,89,111,125,129,129,79,70,79,95,118,133,142,138,86,76,84,100,124,140,153,150
    db 92,82,89,101,121,148,157,161,98,88,93,108,124,141,163,174,104,94,95,110,129,151,171,181,110,100,98,111,127,147,169,188
    db 32,35,48,50,57,63,68,70,30,38,46,46,52,58,63,65,33,41,47,46,51,56,60,63,39,46,48,47,51,55,58,61
    db 49,48,53,54,57,60,61,61,48,46,53,56,60,64,65,65,50,46,54,61,66,70,71,69,52,47,54,63,71,75,75,74
    db 55,49,56,65,74,79,79,78,60,53,58,68,79,85,85,82,63,55,60,70,82,89,91,87,66,58,62,72,84,91,95,91
    db 68,60,64,71,81,94,97,96,70,62,65,73,81,89,98,101,72,65,65,72,82,92,100,103,74,67,65,71,79,89,98,105
    db 32,32,36,44,58,79,88,93,31,32,35,41,54,73,81,88,32,33,36,42,53,71,78,84,32,34,38,42,52,69,76,82
    db 34,36,44,50,59,75,81,84,39,39,50,58,68,84,88,90,44,42,53,63,74,90,97,97,49,46,57,67,81,97,104,105
    db 57,53,63,74,90,108,111,113,65,59,68,79,97,118,123,122,71,64,73,84,102,125,135,131,81,72,80,91,110,135,145,141
    db 87,77,85,96,114,140,148,151,92,83,88,102,117,133,153,163,98,88,89,103,121,141,160,169,103,94,92,103,119,137,158,175
    db 32,34,48,49,54,63,67,69,31,36,46,46,50,58,62,65,33,40,47,46,49,56,59,62,37,44,47,45,48,54,57,60
    db 44,46,51,51,53,59,60,61,48,46,53,56,58,64,64,64,49,45,53,58,62,67,70,68,51,47,54,60,65,71,73,72
    db 54,49,55,62,70,77,77,76,57,51,56,64,73,82,83,81,60,53,58,65,75,85,89,85,64,57,61,68,78,89,93,89
    db 66,59,63,69,79,91,94,93,68,61,63,71,79,87,96,98,70,63,63,70,80,89,97,100,72,65,63,69,77,86,95,102
    db 32,31,35,44,53,65,82,90,31,32,34,41,50,61,76,85,31,33,35,42,49,59,73,81,32,34,37,42,49,58,71,79
    db 34,35,41,48,54,63,76,81,36,36,46,54,60,68,80,87,41,40,49,60,67,76,88,93,47,44,53,66,75,84,97,101
    db 53,50,57,71,82,92,106,108,58,54,61,75,87,98,112,116,65,59,66,79,92,105,120,124,74,67,73,86,100,113,131,134
    db 82,73,79,92,105,120,139,142,87,78,83,96,110,125,144,153,92,83,84,97,114,132,150,157,97,88,86,97,111,128,147,163
    db 32,33,45,49,52,57,64,68,31,34,45,46,49,53,60,64,33,37,46,45,47,51,57,61,37,43,47,45,47,50,55,59
    db 42,44,49,49,50,53,58,60,49,47,52,53,54,57,61,63,48,46,51,57,59,61,66,67,50,46,52,59,63,66,71,71
    db 52,47,53,61,66,71,75,74,54,49,54,62,68,73,79,79,57,51,55,64,70,76,83,83,61,55,58,66,73,80,87,87
    db 64,57,60,68,75,83,91,91,66,59,61,69,77,84,93,95,68,61,61,68,77,86,94,97,70,63,61,67,75,83,92,98
    db 32,31,33,40,51,65,79,87,31,32,33,39,49,61,74,82,31,32,34,38,47,59,71,79,32,33,36,40,48,58,69,77
    db 33,34,38,44,52,62,72,78,36,35,42,51,58,68,78,84,39,38,44,54,63,73,84,89,44,41,46,59,69,79,90,96
    db 48,45,50,62,74,85,96,103,53,49,53,66,79,92,103,111,58,54,57,70,84,98,110,118,66,60,63,75,90,106,119,126
    db 74,67,69,81,97,113,128,134,81,73,75,86,102,120,135,143,86,78,78,90,106,124,140,147,91,82,80,90,103,119,137,151
    db 32,32,40,49,51,57,63,67,31,33,41,47,49,54,59,63,31,35,43,46,47,51,57,60,35,39,46,46,47,50,55,58
    db 41,43,48,49,49,52,57,59,49,47,50,53,54,57,60,62,48,46,49,54,57,60,64,65,49,45,48,56,61,64,67,69
    db 50,46,49,57,63,67,71,73,52,48,50,58,65,71,75,77,54,50,51,59,67,73,78,81,57,52,53,61,69,77,82,85
    db 61,55,56,63,72,80,86,88,64,58,58,65,73,82,89,92,66,59,59,66,75,84,91,94,68,61,59,65,72,81,89,95
    db 32,31,32,36,44,53,65,79,31,32,32,35,42,51,62,75,31,32,33,34,41,49,59,72,32,32,34,36,42,50,59,71
    db 32,33,35,38,42,49,58,69,34,34,37,42,48,54,63,73,36,34,38,48,54,60,68,78,39,37,40,50,58,65,73,84
    db 44,41,43,53,63,71,79,90,48,45,46,56,67,76,85,96,53,49,50,60,71,82,92,103,58,54,54,63,75,87,98,110
    db 65,60,58,68,79,92,105,118,71,65,63,73,84,97,111,125,79,72,70,79,90,104,118,133,82,75,72,81,92,106,121,136
    db 32,31,37,48,49,52,57,63,31,31,38,47,47,50,54,60,30,32,40,46,45,48,52,57,33,36,43,47,46,47,51,56
    db 37,40,47,47,45,47,50,54,42,43,47,50,49,50,53,57,49,46,48,53,53,54,57,60,48,46,47,53,56,57,60,64
    db 49,45,46,53,58,61,64,67,50,46,46,54,59,64,67,71,52,48,47,54,61,66,71,75,54,50,49,55,62,68,73,78
    db 57,52,50,56,64,70,76,82,60,54,52,58,65,72,79,85,63,57,55,60,67,75,82,89,64,59,56,61,68,75,83,90
    db 32,31,32,36,44,53,62,73,31,32,32,35,42,51,59,69,31,32,33,34,41,49,57,66,32,32,34,36,42,50,57,65
    db 32,33,35,38,42,49,56,64,34,34,37,42,48,54,61,69,35,34,38,47,52,59,65,73,38,36,40,49,56,63,69,77
    db 41,39,41,51,60,67,74,81,44,42,43,54,64,72,79,86,48,45,46,56,67,76,83,91,53,49,50,60,71,82,90,99
    db 58,54,54,63,75,87,95,105,65,60,58,68,79,92,102,112,71,65,63,73,84,97,108,119,79,72,70,79,90,104,115,127
    db 32,31,37,48,49,52,56,61,31,31,38,47,47,50,53,57,30,32,40,46,45,48,51,55,33,36,43,47,46,47,50,54
    db 37,40,47,47,45,47,49,52,42,43,47,50,49,50,53,56,47,46,48,52,53,53,55,58,48,46,47,53,55,56,58,61
    db 48,45,46,53,57,59,61,63,49,45,46,53,58,62,64,66,50,46,46,54,59,64,66,69,52,48,47,54,61,66,70,73
    db 54,50,49,55,62,68,72,76,57,52,50,56,64,70,75,79,60,54,52,58,65,72,77,82,63,57,55,60,67,75,80,86
    db 32,31,32,35,39,44,53,65,31,32,32,35,38,42,51,62,31,32,33,34,37,41,49,59,31,32,34,35,38,42,49,59
    db 32,32,34,36,39,42,49,58,32,33,35,37,40,42,49,58,34,34,37,41,44,48,54,63,36,34,38,46,50,54,60,68
    db 38,37,40,47,52,57,64,72,41,39,41,49,54,60,67,76,44,41,43,51,57,63,71,79,48,45,46,54,60,67,76,85
    db 53,49,50,57,64,71,82,92,57,53,53,60,67,74,86,97,61,56,56,63,69,77,89,100,65,60,58,66,72,79,92,105
    db 32,31,37,45,48,49,52,57,31,31,38,45,47,47,50,54,30,32,40,44,45,45,48,52,33,35,42,46,46,45,47,51
    db 35,37,44,46,46,45,47,51,37,40,47,47,47,45,47,50,42,43,47,49,50,49,50,53,49,46,48,52,53,53,54,57
    db 48,46,47,51,54,55,57,59,48,45,46,51,54,57,59,61,49,45,46,51,55,58,61,64,50,46,46,52,56,59,64,67
    db 52,48,47,53,57,61,66,71,54,49,48,54,58,62,68,73,55,51,49,54,58,63,69,74,57,52,50,55,59,64,70,76
    db 32,31,32,32,36,44,47,53,31,32,32,33,35,42,45,51,31,32,32,33,35,41,44,49,31,32,33,33,35,41,44,49
    db 32,32,34,34,36,42,45,50,32,33,35,36,38,42,45,49,32,33,35,36,40,44,47,51,34,34,36,38,42,48,50,54
    db 36,34,37,40,48,54,56,60,38,36,39,41,49,56,58,63,39,37,40,42,50,58,60,65,44,41,42,45,53,63,66,71
    db 47,44,45,47,56,66,69,75,49,46,47,48,57,67,71,77,53,49,50,51,60,71,75,82,58,54,54,55,63,75,79,87
    db 32,31,35,38,48,49,50,52,31,31,37,40,47,47,48,50,30,32,38,40,46,45,46,48,31,33,38,41,46,45,46,48
    db 33,36,41,44,47,46,46,47,37,40,45,47,47,45,46,47,39,41,46,47,48,47,47,48,42,43,46,48,50,49,50,50
    db 49,46,48,49,53,53,54,54,48,46,47,48,53,55,55,56,48,46,46,48,53,56,56,57,49,45,45,47,53,58,59,61
    db 50,46,46,48,54,59,61,63,51,47,47,48,54,60,61,64,52,48,47,48,54,61,63,66,54,50,49,50,55,62,65,68
    db 32,31,31,32,35,36,44,47,31,32,32,32,35,35,42,45,31,32,32,32,34,35,41,45,31,32,32,33,34,34,41,44
    db 31,32,33,34,35,36,42,44,32,32,33,34,36,36,42,45,32,33,34,35,37,38,42,45,32,33,34,36,39,40,44,47
    db 34,34,35,37,41,42,48,50,35,34,36,38,45,47,52,55,36,34,36,38,46,48,54,56,39,37,39,40,48,50,58,60
    db 41,39,40,41,49,51,60,62,44,41,42,43,51,53,63,66,47,44,44,45,53,56,66,69,48,45,45,46,54,56,67,70
    db 32,31,33,37,45,48,49,50,31,31,34,38,45,47,47,48,31,32,34,39,45,46,46,47,30,32,35,40,44,46,45,46
    db 33,35,37,42,46,47,45,46,33,36,38,43,46,47,46,46,37,40,43,47,47,47,45,46,39,41,43,47,48,48,47,47
    db 42,43,44,47,49,50,49,50,47,46,46,48,51,52,53,53,49,46,47,48,52,53,53,54,48,46,46,47,51,53,56,56
    db 48,45,46,46,51,53,57,57,49,45,45,46,51,53,58,59,50,46,46,46,52,54,59,61,50,46,46,46,52,54,59,61
    db 32,31,31,32,32,36,36,44,31,32,32,32,32,35,35,42,31,32,32,32,32,35,35,42,31,32,32,33,33,34,34,41
    db 31,32,32,33,33,34,34,41,32,32,32,34,34,36,36,42,32,32,32,34,34,36,36,42,32,33,33,35,35,38,38,42
    db 32,33,33,35,35,38,38,42,34,34,34,37,37,42,42,48,34,34,34,37,37,42,42,48,36,34,34,38,38,48,48,54
    db 36,34,34,38,38,48,48,54,39,37,37,40,40,50,50,58,39,37,37,40,40,50,50,58,44,41,41,43,43,53,53,63
    db 32,31,31,37,37,48,48,49,31,31,31,38,38,47,47,47,31,31,31,38,38,47,47,47,30,32,32,40,40,46,46,45
    db 30,32,32,40,40,46,46,45,33,36,36,43,43,47,47,46,33,36,36,43,43,47,47,46,37,40,40,47,47,47,47,45
    db 37,40,40,47,47,47,47,45,42,43,43,47,47,50,50,49,42,43,43,47,47,50,50,49,49,46,46,48,48,53,53,53
    db 49,46,46,48,48,53,53,53,48,46,46,47,47,53,53,56,48,46,46,47,47,53,53,56,49,45,45,46,46,53,53,58
    db 32,31,31,31,32,32,35,36,31,32,32,32,32,32,35,35,31,32,32,32,32,32,35,35,31,32,32,32,32,32,34,35
    db 31,32,32,32,33,33,34,34,31,32,32,32,33,33,34,34,31,32,32,33,34,34,35,36,32,32,32,33,34,34,36,36
    db 32,32,32,33,34,34,36,37,32,32,33,34,35,35,37,38,32,32,33,34,35,35,37,38,33,33,33,35,36,36,40,41
    db 34,34,34,35,37,37,41,42,34,34,34,35,37,37,43,44,36,35,34,36,38,38,46,48,36,35,34,36,38,38,46,48
    db 32,31,31,33,37,37,45,48,31,31,31,34,38,38,45,47,31,31,31,34,38,38,45,47,31,31,32,34,39,39,45,46
    db 30,32,32,35,40,40,44,46,30,32,32,35,40,40,44,46,33,34,35,37,42,42,46,47,33,35,36,38,43,43,46,47
    db 35,37,37,40,44,44,46,47,37,39,40,43,47,47,47,47,37,39,40,43,47,47,47,47,41,42,42,44,47,47,49,49
    db 42,42,43,44,47,47,49,50,44,44,44,45,47,47,50,51,49,47,46,47,48,48,52,53,49,47,46,47,48,48,52,53
    db 32,31,31,31,31,32,32,32,31,31,32,32,32,32,32,33,31,32,32,32,32,32,32,33,31,32,32,32,32,32,32,33
    db 31,32,32,32,32,32,32,33,31,32,32,32,32,33,33,33,31,32,32,32,32,33,33,33,31,32,32,32,32,33,33,33
    db 31,32,32,32,33,34,34,34,32,32,32,32,33,34,34,34,32,32,32,32,33,34,34,34,32,32,32,32,33,35,35,35
    db 32,32,33,33,34,35,35,36,32,32,33,33,34,35,35,36,32,33,33,33,34,36,36,36,34,34,34,34,35,37,37,38
    db 32,31,31,31,33,37,37,38,31,31,31,31,33,38,38,39,31,31,31,31,34,38,38,40,31,31,31,31,34,38,38,40
    db 31,31,32,32,34,39,39,40,30,31,32,32,35,40,40,41,30,31,32,32,35,40,40,41,31,32,33,33,35,40,40,41
    db 33,34,35,35,37,42,42,43,33,35,36,36,38,43,43,44,33,35,36,36,38,43,43,44,35,37,38,38,41,45,45,46
    db 37,39,40,40,43,47,47,47,37,39,40,40,43,47,47,47,39,40,41,41,43,47,47,47,42,42,43,43,44,47,47,48
    db 32,31,31,31,31,31,31,32,31,31,31,31,31,31,32,32,31,31,32,32,32,32,32,32,31,32,32,32,32,32,32,32
    db 31,32,32,32,32,32,32,32,31,32,32,32,32,32,32,32,31,32,32,32,32,32,32,32,31,32,32,32,32,32,32,32
    db 31,32,32,32,32,32,32,32,31,32,32,32,32,32,32,32,31,32,32,32,32,32,32,32,31,32,32,32,32,32,33,33
    db 31,32,32,32,32,32,33,33,32,32,32,32,32,32,33,34,32,32,32,32,32,32,33,34,32,32,32,32,32,32,33,34
    db 32,31,31,31,31,31,33,35,31,31,31,31,31,31,33,36,31,31,31,31,31,31,34,36,31,31,31,31,31,31,34,37
    db 31,31,31,31,31,31,34,37,31,31,31,31,31,31,34,37,31,31,31,32,32,32,34,37,30,31,31,32,32,32,34,38
    db 30,31,32,32,32,32,35,38,30,31,32,32,32,32,35,38,30,31,32,32,32,32,35,38,31,32,33,33,33,33,36,39
    db 33,34,34,35,35,35,37,40,33,34,35,36,36,36,38,41,33,34,35,36,36,36,38,41,33,34,35,36,36,36,38,41
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32
    db 31,31,31,32,32,32,32,32,31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32
    db 31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32
    db 31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,32,32,32,31,31,31,31,31,32,32,32,30,31,31,31,31,32,32,32,30,31,31,31,32,32,32,32
A3_QM_8x32:
    db 32,32,36,53,65,87,93,99,31,32,35,51,62,82,88,94,31,33,34,49,59,78,86,93,31,33,35,49,59,78,84,90
    db 32,34,36,50,59,77,82,89,32,35,38,49,58,75,82,89,34,37,42,54,63,79,80,88,35,37,45,57,65,82,84,87
    db 36,38,48,60,68,84,86,90,39,40,50,65,73,89,91,93,44,43,53,71,79,95,94,97,46,44,55,73,82,98,98,99
    db 48,46,56,76,85,102,105,105,53,50,60,82,92,109,107,107,58,54,63,87,98,116,112,115,61,56,66,89,101,120,119,116
    db 65,58,68,92,105,124,122,124,71,63,73,97,111,132,130,127,79,70,79,104,118,141,135,135,81,71,80,105,119,142,140,139
    db 82,72,81,106,121,144,149,146,88,77,85,108,126,149,153,152,91,80,88,106,130,148,162,159,94,83,91,105,131,153,165,166
    db 97,86,94,107,128,157,167,171,100,89,97,111,127,152,173,182,103,93,98,114,131,150,174,186,107,96,100,117,136,155,177,191
    db 110,100,101,117,138,161,183,193,114,104,103,117,137,159,185,201,118,107,105,118,136,157,182,203,122,111,107,119,136,156,179,204
    db 32,37,48,52,57,66,68,71,31,38,47,50,54,63,65,67,30,40,46,48,52,60,63,66,32,41,46,48,51,59,62,64
    db 33,43,47,47,51,59,60,63,37,47,47,47,50,57,60,62,42,47,50,50,53,60,59,62,45,47,51,52,55,61,61,61
    db 49,48,53,54,57,62,62,62,48,47,53,57,60,66,65,64,49,46,53,61,64,69,66,66,49,46,53,62,65,71,68,67
    db 50,46,54,64,67,73,72,70,52,47,54,66,71,77,73,71,54,49,55,68,73,80,76,75,55,49,56,69,75,82,79,76
    db 57,50,56,70,76,84,80,79,60,52,58,72,79,88,84,81,63,55,60,75,82,92,87,84,64,55,61,75,82,92,89,86
    db 64,56,61,75,83,93,93,89,67,58,63,76,85,95,94,91,68,59,64,74,86,94,98,94,69,60,65,72,85,95,99,97
    db 70,62,66,73,83,96,99,98,71,63,67,74,82,93,102,102,72,64,66,75,83,92,101,104,73,65,66,75,84,93,102,106
    db 74,67,66,74,84,94,103,106,75,68,66,74,83,93,103,109,76,69,67,73,82,91,101,109,77,70,67,73,81,90,99,108
    db 32,32,36,47,65,79,90,96,31,32,35,45,62,75,86,91,31,32,35,44,60,72,84,90,31,33,35,44,59,71,82,87
    db 32,34,36,45,59,71,80,87,32,35,38,45,58,69,80,86,32,35,40,47,60,71,78,85,34,36,42,50,63,73,82,84
    db 36,37,48,56,68,78,83,87,38,39,49,58,71,81,88,90,39,40,50,60,73,84,91,94,44,42,53,66,79,90,94,96
    db 47,45,56,69,84,95,101,101,49,47,57,71,86,97,103,102,53,50,60,75,92,103,108,110,58,54,63,79,98,110,114,111
    db 61,56,65,81,100,113,116,118,65,59,68,84,105,118,124,121,71,64,73,89,111,125,129,129,76,68,76,92,115,130,134,132
    db 79,70,79,95,118,133,142,138,82,73,81,97,121,136,145,144,86,76,84,100,124,140,153,150,89,79,87,99,124,145,156,156
    db 92,82,89,101,121,148,157,161,95,85,92,105,120,143,163,171,98,88,93,108,124,141,163,174,101,91,94,110,128,146,166,179
    db 104,94,95,110,129,151,171,181,107,97,96,110,128,149,173,188,110,100,98,111,127,147,169,188,114,104,100,111,127,145,166,190
    db 32,35,48,50,57,63,68,70,31,37,47,48,54,60,64,66,30,38,46,46,52,58,63,65,31,38,46,46,52,57,61,63
    db 33,41,47,46,51,56,60,63,37,45,47,46,50,54,59,62,39,46,48,47,51,55,58,61,42,46,50,50,53,57,60,60
    db 49,48,53,54,57,60,61,61,48,47,53,55,58,62,64,63,48,46,53,56,60,64,65,65,49,45,53,59,64,67,67,66
    db 50,46,54,61,66,70,71,69,51,47,54,61,68,71,72,70,52,47,54,63,71,75,75,74,54,49,55,65,73,78,78,74
    db 55,49,56,65,74,79,79,78,57,50,56,66,76,82,83,79,60,53,58,68,79,85,85,82,62,54,60,69,81,87,87,84
    db 63,55,60,70,82,89,91,87,64,56,61,71,83,90,92,89,66,58,62,72,84,91,95,91,67,59,63,71,83,93,96,94
    db 68,60,64,71,81,94,97,96,69,61,65,72,80,91,99,100,70,62,65,73,81,89,98,101,71,64,65,73,82,90,99,103
    db 72,65,65,72,82,92,100,103,73,66,65,72,81,90,100,105,74,67,65,71,79,89,98,105,75,68,65,71,78,87,96,105
    db 32,32,36,44,58,79,88,93,31,32,35,42,55,75,83,88,31,32,35,41,54,73,81,88,31,32,34,41,53,72,79,84
    db 32,33,36,42,53,71,78,84,32,34,37,42,53,70,77,83,32,34,38,42,52,69,76,82,34,35,42,48,57,73,79,81
    db 34,36,44,50,59,75,81,84,36,37,48,54,63,78,85,86,39,39,50,58,68,84,88,90,40,40,51,59,70,85,91,92
    db 44,42,53,63,74,90,97,97,47,45,56,66,79,95,99,98,49,46,57,67,81,97,104,105,53,50,60,71,86,103,109,106
    db 57,53,63,74,90,108,111,113,59,54,64,75,91,111,119,115,65,59,68,79,97,118,123,122,69,62,71,83,100,122,127,125
    db 71,64,73,84,102,125,135,131,79,71,79,90,109,133,137,136,81,72,80,91,110,135,145,141,82,73,81,92,111,136,147,147
    db 87,77,85,96,114,140,148,151,90,80,87,99,113,135,153,160,92,83,88,102,117,133,153,163,95,85,88,103,120,137,155,168
    db 98,88,89,103,121,141,160,169,100,91,90,103,120,139,161,175,103,94,92,103,119,137,158,175,106,97,93,104,118,135,155,176
    db 32,34,48,49,54,63,67,69,31,35,47,47,51,60,63,65,31,36,46,46,50,58,62,65,30,36,46,45,49,57,60,62
    db 33,40,47,46,49,56,59,62,35,42,47,45,48,55,58,61,37,44,47,45,48,54,57,60,42,45,50,49,51,57,59,59
    db 44,46,51,51,53,59,60,61,49,47,53,53,55,60,63,62,48,46,53,56,58,64,64,64,48,46,53,56,59,65,66,65
    db 49,45,53,58,62,67,70,68,50,46,54,59,65,70,70,68,51,47,54,60,65,71,73,72,52,47,54,61,68,75,76,73
    db 54,49,55,62,70,77,77,76,54,49,55,62,70,78,81,77,57,51,56,64,73,82,83,81,59,52,58,65,74,84,85,82
    db 60,53,58,65,75,85,89,85,63,56,60,67,77,89,90,87,64,57,61,68,78,89,93,89,64,57,61,68,78,90,94,92
    db 66,59,63,69,79,91,94,93,67,60,63,70,78,88,96,97,68,61,63,71,79,87,96,98,69,62,63,71,80,88,96,100
    db 70,63,63,70,80,89,97,100,71,64,63,70,78,88,97,102,72,65,63,69,77,86,95,102,73,66,63,69,76,84,93,101
    db 32,31,35,44,53,65,82,90,31,32,35,42,51,62,78,86,31,32,34,41,50,61,76,85,31,32,34,41,49,59,74,82
    db 31,33,35,42,49,59,73,81,32,33,36,42,50,59,73,80,32,34,37,42,49,58,71,79,32,34,39,44,51,60,73,78
    db 34,35,41,48,54,63,76,81,35,36,45,52,59,67,79,83,36,36,46,54,60,68,80,87,39,39,48,58,65,73,86,88
    db 41,40,49,60,67,76,88,93,44,42,51,63,71,79,92,94,47,44,53,66,75,84,97,101,48,45,54,67,76,85,98,101
    db 53,50,57,71,82,92,106,108,55,51,59,72,84,94,108,110,58,54,61,75,87,98,112,116,63,58,65,78,91,103,118,119
    db 65,59,66,79,92,105,120,124,71,64,71,84,97,111,127,129,74,67,73,86,100,113,131,134,79,71,77,90,104,118,136,139
    db 82,73,79,92,105,120,139,142,82,74,79,92,106,121,139,150,87,78,83,96,110,125,144,153,89,81,83,97,113,128,145,157
    db 92,83,84,97,114,132,150,157,94,85,85,97,112,130,151,163,97,88,86,97,111,128,147,163,99,91,87,97,110,126,144,163
    db 32,33,45,49,52,57,64,68,31,34,45,47,50,54,61,64,31,34,45,46,49,53,60,64,30,35,44,45,48,52,58,61
    db 33,37,46,45,47,51,57,61,33,38,46,46,47,51,57,60,37,43,47,45,47,50,55,59,39,43,48,47,48,51,56,58
    db 42,44,49,49,50,53,58,60,47,46,51,53,53,56,61,61,49,47,52,53,54,57,61,63,48,46,51,56,57,60,64,64
    db 48,46,51,57,59,61,66,67,49,45,51,58,61,64,68,67,50,46,52,59,63,66,71,71,50,46,52,59,64,67,71,71
    db 52,47,53,61,66,71,75,74,53,48,53,61,67,72,77,75,54,49,54,62,68,73,79,79,56,51,55,63,70,76,82,80
    db 57,51,55,64,70,76,83,83,60,54,57,65,72,79,86,85,61,55,58,66,73,80,87,87,63,56,59,67,75,82,90,89
    db 64,57,60,68,75,83,91,91,64,58,60,68,75,83,91,94,66,59,61,69,77,84,93,95,67,60,61,69,78,85,93,97
    db 68,61,61,68,77,86,94,97,69,62,61,68,76,85,94,99,70,63,61,67,75,83,92,98,70,64,61,67,74,82,90,98
    db 32,31,33,40,51,65,79,87,31,32,33,39,49,62,75,83,31,32,33,39,49,61,74,82,31,32,33,38,47,59,72,79
    db 31,32,34,38,47,59,71,79,32,33,35,39,48,59,71,78,32,33,36,40,48,58,69,77,32,33,36,41,48,58,69,75
    db 33,34,38,44,52,62,72,78,34,34,39,45,53,63,73,80,36,35,42,51,58,68,78,84,36,35,42,51,59,68,79,85
    db 39,38,44,54,63,73,84,89,40,39,45,56,65,75,85,90,44,41,46,59,69,79,90,96,46,43,48,60,72,82,93,97
    db 48,45,50,62,74,85,96,103,52,48,52,65,78,90,101,105,53,49,53,66,79,92,103,111,58,53,57,69,83,97,109,113
    db 58,54,57,70,84,98,110,118,65,59,62,74,89,105,118,122,66,60,63,75,90,106,119,126,71,65,67,79,94,111,125,131
    db 74,67,69,81,97,113,128,134,79,72,73,85,101,118,133,141,81,73,75,86,102,120,135,143,82,74,75,87,103,121,136,147
    db 86,78,78,90,106,124,140,147,88,80,80,90,105,122,140,152,91,82,80,90,103,119,137,151,93,85,81,90,103,117,134,152
    db 32,32,40,49,51,57,63,67,31,33,41,47,49,54,60,63,31,33,41,47,49,54,59,63,30,33,42,45,47,52,57,60
    db 31,35,43,46,47,51,57,60,33,37,44,46,47,51,56,59,35,39,46,46,47,50,55,58,37,41,47,46,46,50,54,57
    db 41,43,48,49,49,52,57,59,42,43,48,49,50,53,57,60,49,47,50,53,54,57,60,62,49,47,50,53,54,57,61,63
    db 48,46,49,54,57,60,64,65,48,46,49,55,58,61,65,66,49,45,48,56,61,64,67,69,49,46,49,57,62,65,69,70
    db 50,46,49,57,63,67,71,73,51,47,49,58,64,69,73,74,52,48,50,58,65,71,75,77,54,49,51,59,67,73,77,78
    db 54,50,51,59,67,73,78,81,57,52,52,60,69,76,82,83,57,52,53,61,69,77,82,85,60,54,55,62,71,79,85,87
    db 61,55,56,63,72,80,86,88,63,57,57,64,73,82,89,92,64,58,58,65,73,82,89,92,64,58,58,65,74,83,90,94
    db 66,59,59,66,75,84,91,94,67,60,59,66,74,82,91,96,68,61,59,65,72,81,89,95,68,62,59,65,71,79,87,95
    db 32,31,32,36,44,53,65,79,31,32,32,35,42,51,62,75,31,32,32,35,42,51,62,75,31,32,33,34,41,49,59,72
    db 31,32,33,34,41,49,59,72,32,32,34,36,42,50,59,71,32,32,34,36,42,50,59,71,32,33,35,38,42,49,58,69
    db 32,33,35,38,42,49,58,69,34,34,37,42,48,54,63,73,34,34,37,42,48,54,63,73,36,34,38,48,54,60,68,78
    db 36,34,38,48,54,60,68,78,39,37,40,50,58,65,73,84,39,37,40,50,58,65,73,84,44,41,43,53,63,71,79,90
    db 44,41,43,53,63,71,79,90,48,45,46,56,67,76,85,96,48,45,46,56,67,76,85,96,53,49,50,60,71,82,92,103
    db 53,49,50,60,71,82,92,103,58,54,54,63,75,87,98,110,58,54,54,63,75,87,98,110,65,60,58,68,79,92,105,118
    db 65,60,58,68,79,92,105,118,71,65,63,73,84,97,111,125,71,65,63,73,84,97,111,125,79,72,70,79,90,104,118,133
    db 79,72,70,79,90,104,118,133,82,75,72,81,92,106,121,136,82,75,72,81,92,106,121,136,87,79,76,84,96,109,124,141
    db 32,31,37,48,49,52,57,63,31,31,38,47,47,50,54,60,31,31,38,47,47,50,54,60,30,32,40,46,45,48,52,57
    db 30,32,40,46,45,48,52,57,33,36,43,47,46,47,51,56,33,36,43,47,46,47,51,56,37,40,47,47,45,47,50,54
    db 37,40,47,47,45,47,50,54,42,43,47,50,49,50,53,57,42,43,47,50,49,50,53,57,49,46,48,53,53,54,57,60
    db 49,46,48,53,53,54,57,60,48,46,47,53,56,57,60,64,48,46,47,53,56,57,60,64,49,45,46,53,58,61,64,67
    db 49,45,46,53,58,61,64,67,50,46,46,54,59,64,67,71,50,46,46,54,59,64,67,71,52,48,47,54,61,66,71,75
    db 52,48,47,54,61,66,71,75,54,50,49,55,62,68,73,78,54,50,49,55,62,68,73,78,57,52,50,56,64,70,76,82
    db 57,52,50,56,64,70,76,82,60,54,52,58,65,72,79,85,60,54,52,58,65,72,79,85,63,57,55,60,67,75,82,89
    db 63,57,55,60,67,75,82,89,64,59,56,61,68,75,83,90,64,59,56,61,68,75,83,90,66,60,57,63,69,77,84,92
    db 32,31,32,36,44,53,62,73,31,32,32,35,42,51,60,70,31,32,32,35,42,51,59,69,31,32,32,35,41,50,58,67
    db 31,32,33,34,41,49,57,66,31,32,33,35,41,49,57,66,32,32,34,36,42,50,57,65,32,32,34,37,42,49,56,65
    db 32,33,35,38,42,49,56,64,32,33,35,39,43,50,56,64,34,34,37,42,48,54,61,69,34,34,37,42,48,54,61,69
    db 35,34,38,47,52,59,65,73,36,34,38,48,54,60,66,74,38,36,40,49,56,63,69,77,39,37,40,50,58,65,71,79
    db 41,39,41,51,60,67,74,81,44,41,43,53,63,71,78,85,44,42,43,54,64,72,79,86,48,45,46,56,67,76,83,91
    db 48,45,46,56,67,76,83,91,53,49,49,59,71,81,89,98,53,49,50,60,71,82,90,99,57,52,52,62,74,85,94,103
    db 58,54,54,63,75,87,95,105,61,57,56,66,77,89,98,108,65,60,58,68,79,92,102,112,67,61,60,69,81,94,103,114
    db 71,65,63,73,84,97,108,119,72,66,64,73,85,98,108,119,79,72,70,79,90,104,115,127,79,72,70,79,90,104,115,127
    db 32,31,37,48,49,52,56,61,31,31,38,47,47,50,54,58,31,31,38,47,47,50,53,57,30,32,39,46,46,48,52,56
    db 30,32,40,46,45,48,51,55,32,34,41,46,45,48,51,54,33,36,43,47,46,47,50,54,34,37,44,47,45,47,50,53
    db 37,40,47,47,45,47,49,52,37,40,47,48,46,47,49,53,42,43,47,50,49,50,53,56,42,43,47,50,49,50,53,56
    db 47,46,48,52,53,53,55,58,49,46,48,53,53,54,56,59,48,46,47,53,55,56,58,61,48,46,47,53,56,57,59,62
    db 48,45,46,53,57,59,61,63,49,45,46,53,58,61,63,66,49,45,46,53,58,62,64,66,50,46,46,54,59,64,66,69
    db 50,46,46,54,59,64,66,69,52,48,47,54,61,66,69,72,52,48,47,54,61,66,70,73,53,49,48,55,62,68,71,75
    db 54,50,49,55,62,68,72,76,55,51,49,56,63,69,74,78,57,52,50,56,64,70,75,79,58,53,51,57,64,71,76,80
    db 60,54,52,58,65,72,77,82,60,55,53,59,65,73,78,83,63,57,55,60,67,75,80,86,63,57,55,60,67,75,80,86
    db 32,31,32,35,39,44,53,65,31,32,32,35,38,42,52,63,31,32,32,35,38,42,51,62,31,32,32,34,37,41,50,61
    db 31,32,33,34,37,41,49,59,31,32,33,34,37,41,49,59,31,32,34,35,38,42,49,59,32,32,34,36,38,42,50,59
    db 32,32,34,36,39,42,49,58,32,33,35,37,40,42,49,58,32,33,35,37,40,42,49,58,33,33,36,40,43,46,53,62
    db 34,34,37,41,44,48,54,63,34,34,37,43,46,50,56,65,36,34,38,46,50,54,60,68,36,34,38,46,50,54,60,68
    db 38,37,40,47,52,57,64,72,39,37,40,48,53,58,65,73,41,39,41,49,54,60,67,76,44,41,43,51,57,63,71,79
    db 44,41,43,51,57,63,71,79,47,44,45,53,59,66,75,84,48,45,46,54,60,67,76,85,50,46,47,55,61,68,78,88
    db 53,49,50,57,64,71,82,92,53,49,50,57,64,71,82,92,57,53,53,60,67,74,86,97,58,54,54,61,68,75,87,98
    db 61,56,56,63,69,77,89,100,65,60,58,66,72,79,92,105,65,60,58,66,72,79,92,105,70,64,62,70,76,83,96,109
    db 32,31,37,45,48,49,52,57,31,31,38,45,47,47,50,55,31,31,38,45,47,47,50,54,31,32,39,45,46,46,49,53
    db 30,32,40,44,45,45,48,52,30,32,40,44,45,45,48,52,33,35,42,46,46,45,47,51,33,36,43,46,46,46,47,51
    db 35,37,44,46,46,45,47,51,37,40,47,47,47,45,47,50,37,40,47,47,47,45,47,50,41,42,47,49,49,48,50,52
    db 42,43,47,49,50,49,50,53,44,44,47,50,51,51,52,54,49,46,48,52,53,53,54,57,49,46,48,52,53,53,54,57
    db 48,46,47,51,54,55,57,59,48,46,47,51,54,56,57,60,48,45,46,51,54,57,59,61,49,45,46,51,55,58,61,64
    db 49,45,46,51,55,58,61,64,50,46,46,52,56,59,63,66,50,46,46,52,56,59,64,67,51,47,47,52,56,60,65,68
    db 52,48,47,53,57,61,66,71,52,48,47,53,57,61,66,71,54,49,48,54,58,62,68,73,54,50,49,54,58,62,68,73
    db 55,51,49,54,58,63,69,74,57,52,50,55,59,64,70,76,57,52,50,55,59,64,70,76,59,54,52,57,61,65,72,78
    db 32,31,32,32,36,44,47,53,31,32,32,33,35,43,46,52,31,32,32,33,35,42,45,51,31,32,32,33,35,42,45,51
    db 31,32,32,33,35,41,44,49,31,32,32,33,34,41,44,49,31,32,33,33,35,41,44,49,32,32,33,34,36,42,45,49
    db 32,32,34,34,36,42,45,50,32,32,34,35,37,42,45,49,32,33,35,36,38,42,45,49,32,33,35,36,38,42,45,49
    db 32,33,35,36,40,44,47,51,34,34,36,38,42,48,50,54,34,34,36,38,42,48,50,54,35,34,37,39,45,50,53,57
    db 36,34,37,40,48,54,56,60,36,34,37,40,48,54,56,60,38,36,39,41,49,56,58,63,39,37,40,42,50,58,60,65
    db 39,37,40,42,50,58,60,65,42,40,42,44,52,61,64,69,44,41,42,45,53,63,66,71,44,41,43,45,54,63,66,72
    db 47,44,45,47,56,66,69,75,48,45,46,48,56,67,70,76,49,46,47,48,57,67,71,77,53,49,49,51,59,71,74,81
    db 53,49,50,51,60,71,75,82,55,51,51,53,61,72,76,83,58,54,54,55,63,75,79,87,58,54,54,55,63,75,79,87
    db 32,31,35,38,48,49,50,52,31,31,36,39,47,48,49,50,31,31,37,40,47,47,48,50,31,31,37,40,47,47,48,50
    db 30,32,38,40,46,45,46,48,30,32,38,41,46,45,46,48,31,33,38,41,46,45,46,48,33,35,41,43,47,45,46,47
    db 33,36,41,44,47,46,46,47,34,37,42,45,47,45,46,47,37,40,45,47,47,45,46,47,37,40,45,47,47,45,46,47
    db 39,41,46,47,48,47,47,48,42,43,46,48,50,49,50,50,42,43,46,48,50,49,50,50,45,44,47,48,51,51,52,52
    db 49,46,48,49,53,53,54,54,49,46,48,49,53,53,54,54,48,46,47,48,53,55,55,56,48,46,46,48,53,56,56,57
    db 48,46,46,48,53,56,56,57,49,45,46,47,53,57,58,60,49,45,45,47,53,58,59,61,49,45,46,47,53,58,60,61
    db 50,46,46,48,54,59,61,63,50,46,46,48,54,59,61,64,51,47,47,48,54,60,61,64,52,48,47,48,54,61,63,66
    db 52,48,47,48,54,61,63,66,53,48,48,49,54,61,63,67,54,50,49,50,55,62,65,68,54,50,49,50,55,62,65,68
    db 32,31,31,32,35,36,44,47,31,32,32,32,35,35,43,46,31,32,32,32,35,35,42,45,31,32,32,32,35,35,42,45
    db 31,32,32,32,34,35,41,45,31,32,32,33,34,34,41,44,31,32,32,33,34,34,41,44,31,32,32,33,34,35,41,44
    db 31,32,33,34,35,36,42,44,32,32,33,34,36,36,42,45,32,32,33,34,36,36,42,45,32,32,33,35,37,37,42,45
    db 32,33,34,35,37,38,42,45,32,33,34,35,37,38,42,45,32,33,34,36,39,40,44,47,34,34,35,37,41,42,48,50
    db 34,34,35,37,41,42,48,50,34,34,35,37,42,43,49,51,35,34,36,38,45,47,52,55,36,34,36,38,46,48,54,56
    db 36,34,36,38,46,48,54,56,38,36,37,40,47,49,56,58,39,37,39,40,48,50,58,60,39,37,39,40,48,50,58,60
    db 41,39,40,41,49,51,60,62,44,41,42,43,51,53,63,66,44,41,42,43,51,53,63,66,44,42,42,43,51,54,64,67
    db 47,44,44,45,53,56,66,69,48,45,45,46,54,56,67,70,48,45,45,46,54,56,67,70,51,47,48,48,56,58,69,73
    db 32,31,33,37,45,48,49,50,31,31,33,38,45,47,48,49,31,31,34,38,45,47,47,48,31,31,34,38,45,47,47,48
    db 31,32,34,39,45,46,46,47,30,32,35,40,44,46,45,46,30,32,35,40,44,46,45,46,31,33,35,40,45,46,45,46
    db 33,35,37,42,46,47,45,46,33,36,38,43,46,47,46,46,33,36,38,43,46,47,46,46,35,38,41,45,47,47,45,46
    db 37,40,43,47,47,47,45,46,37,40,43,47,47,47,45,46,39,41,43,47,48,48,47,47,42,43,44,47,49,50,49,50
    db 42,43,44,47,49,50,49,50,43,43,45,47,50,50,50,50,47,46,46,48,51,52,53,53,49,46,47,48,52,53,53,54
    db 49,46,47,48,52,53,53,54,48,46,46,47,52,53,55,55,48,46,46,47,51,53,56,56,48,46,46,47,51,53,56,56
    db 48,45,46,46,51,53,57,57,49,45,45,46,51,53,58,59,49,45,45,46,51,53,58,59,49,45,45,46,52,53,58,60
    db 50,46,46,46,52,54,59,61,50,46,46,46,52,54,59,61,50,46,46,46,52,54,59,61,51,47,47,47,52,54,60,62
    db 32,31,31,32,32,36,36,44,31,31,31,32,32,35,35,43,31,32,32,32,32,35,35,42,31,32,32,32,32,35,35,42
    db 31,32,32,32,32,35,35,42,31,32,32,32,32,35,35,41,31,32,32,33,33,34,34,41,31,32,32,33,33,34,34,41
    db 31,32,32,33,33,34,34,41,31,32,32,33,33,35,35,41,32,32,32,34,34,36,36,42,32,32,32,34,34,36,36,42
    db 32,32,32,34,34,36,36,42,32,32,32,34,34,37,37,42,32,33,33,35,35,38,38,42,32,33,33,35,35,38,38,42
    db 32,33,33,35,35,38,38,42,33,33,33,36,36,40,40,45,34,34,34,37,37,42,42,48,34,34,34,37,37,42,42,48
    db 34,34,34,37,37,42,42,48,35,34,34,37,37,45,45,50,36,34,34,38,38,48,48,54,36,34,34,38,38,48,48,54
    db 36,34,34,38,38,48,48,54,37,36,36,39,39,49,49,56,39,37,37,40,40,50,50,58,39,37,37,40,40,50,50,58
    db 39,37,37,40,40,50,50,58,41,39,39,42,42,52,52,60,44,41,41,43,43,53,53,63,44,41,41,43,43,53,53,63
    db 32,31,31,37,37,48,48,49,31,31,31,37,37,47,47,48,31,31,31,38,38,47,47,47,31,31,31,38,38,47,47,47
    db 31,31,31,38,38,47,47,47,31,32,32,39,39,46,46,46,30,32,32,40,40,46,46,45,30,32,32,40,40,46,46,45
    db 30,32,32,40,40,46,46,45,32,34,34,41,41,46,46,45,33,36,36,43,43,47,47,46,33,36,36,43,43,47,47,46
    db 33,36,36,43,43,47,47,46,35,38,38,45,45,47,47,45,37,40,40,47,47,47,47,45,37,40,40,47,47,47,47,45
    db 37,40,40,47,47,47,47,45,39,41,41,47,47,49,49,47,42,43,43,47,47,50,50,49,42,43,43,47,47,50,50,49
    db 42,43,43,47,47,50,50,49,45,44,44,47,47,51,51,51,49,46,46,48,48,53,53,53,49,46,46,48,48,53,53,53
    db 49,46,46,48,48,53,53,53,48,46,46,47,47,53,53,54,48,46,46,47,47,53,53,56,48,46,46,47,47,53,53,56
    db 48,46,46,47,47,53,53,56,48,45,45,46,46,53,53,57,49,45,45,46,46,53,53,58,49,45,45,46,46,53,53,58
    db 32,31,31,31,32,32,35,36,31,31,31,32,32,32,35,35,31,32,32,32,32,32,35,35,31,32,32,32,32,32,35,35
    db 31,32,32,32,32,32,35,35,31,32,32,32,32,32,35,35,31,32,32,32,32,32,34,35,31,32,32,32,32,32,34,35
    db 31,32,32,32,33,33,34,34,31,32,32,32,33,33,34,34,31,32,32,32,33,33,34,34,31,32,32,33,33,33,35,35
    db 31,32,32,33,34,34,35,36,32,32,32,33,34,34,36,36,32,32,32,33,34,34,36,36,32,32,32,33,34,34,36,36
    db 32,32,32,33,34,34,36,37,32,32,33,33,35,35,37,38,32,32,33,34,35,35,37,38,32,32,33,34,35,35,37,38
    db 32,32,33,34,35,35,37,38,32,33,33,34,36,36,39,40,33,33,33,35,36,36,40,41,34,34,34,35,37,37,41,42
    db 34,34,34,35,37,37,41,42,34,34,34,35,37,37,41,42,34,34,34,35,37,37,43,44,35,34,34,36,38,38,45,47
    db 36,35,34,36,38,38,46,48,36,35,34,36,38,38,46,48,36,35,34,36,38,38,46,48,37,36,36,37,39,39,46,49
    db 32,31,31,33,37,37,45,48,31,31,31,33,37,37,45,48,31,31,31,34,38,38,45,47,31,31,31,34,38,38,45,47
    db 31,31,31,34,38,38,45,47,31,31,31,34,38,38,45,47,31,31,32,34,39,39,45,46,30,31,32,34,39,39,44,46
    db 30,32,32,35,40,40,44,46,30,32,32,35,40,40,44,46,30,32,32,35,40,40,44,46,31,33,33,36,41,41,45,46
    db 33,34,35,37,42,42,46,47,33,35,36,38,43,43,46,47,33,35,36,38,43,43,46,47,33,35,36,38,43,43,46,47
    db 35,37,37,40,44,44,46,47,36,38,39,42,46,46,47,47,37,39,40,43,47,47,47,47,37,39,40,43,47,47,47,47
    db 37,39,40,43,47,47,47,47,39,40,41,43,47,47,48,48,41,42,42,44,47,47,49,49,42,42,43,44,47,47,49,50
    db 42,42,43,44,47,47,49,50,42,42,43,44,47,47,49,50,44,44,44,45,47,47,50,51,47,46,46,46,48,48,51,52
    db 49,47,46,47,48,48,52,53,49,47,46,47,48,48,52,53,49,47,46,47,48,48,52,53,49,47,46,47,47,47,52,53
    db 32,31,31,31,31,32,32,32,31,31,31,31,32,32,32,33,31,31,32,32,32,32,32,33,31,32,32,32,32,32,32,33
    db 31,32,32,32,32,32,32,33,31,32,32,32,32,32,32,33,31,32,32,32,32,32,32,33,31,32,32,32,32,32,32,33
    db 31,32,32,32,32,32,32,33,31,32,32,32,32,32,32,33,31,32,32,32,32,33,33,33,31,32,32,32,32,33,33,33
    db 31,32,32,32,32,33,33,33,31,32,32,32,32,33,33,33,31,32,32,32,32,33,33,33,31,32,32,32,33,33,33,34
    db 31,32,32,32,33,34,34,34,32,32,32,32,33,34,34,34,32,32,32,32,33,34,34,34,32,32,32,32,33,34,34,34
    db 32,32,32,32,33,34,34,34,32,32,32,32,33,34,34,35,32,32,32,32,33,35,35,35,32,32,33,33,33,35,35,36
    db 32,32,33,33,34,35,35,36,32,32,33,33,34,35,35,36,32,32,33,33,34,35,35,36,32,32,33,33,34,35,35,36
    db 32,33,33,33,34,36,36,36,33,33,33,33,34,36,36,37,34,34,34,34,35,37,37,38,34,34,34,34,35,37,37,38
    db 32,31,31,31,33,37,37,38,31,31,31,31,33,37,37,39,31,31,31,31,33,38,38,39,31,31,31,31,34,38,38,40
    db 31,31,31,31,34,38,38,40,31,31,31,31,34,38,38,40,31,31,31,31,34,38,38,40,31,31,31,31,34,38,38,40
    db 31,31,32,32,34,39,39,40,30,31,32,32,34,39,39,40,30,31,32,32,35,40,40,41,30,31,32,32,35,40,40,41
    db 30,31,32,32,35,40,40,41,30,31,32,32,35,40,40,41,31,32,33,33,35,40,40,41,32,33,34,34,36,41,41,42
    db 33,34,35,35,37,42,42,43,33,35,36,36,38,43,43,44,33,35,36,36,38,43,43,44,33,35,36,36,38,43,43,44
    db 33,35,36,36,38,43,43,44,34,36,37,37,39,44,44,45,35,37,38,38,41,45,45,46,36,38,39,39,42,47,47,47
    db 37,39,40,40,43,47,47,47,37,39,40,40,43,47,47,47,37,39,40,40,43,47,47,47,37,39,40,40,43,47,47,47
    db 39,40,41,41,43,47,47,47,40,41,42,42,44,47,47,47,42,42,43,43,44,47,47,48,42,42,43,43,44,47,47,48
    db 32,31,31,31,31,31,31,32,31,31,31,31,31,31,32,32,31,31,31,31,31,31,32,32,31,31,32,32,32,32,32,32
    db 31,31,32,32,32,32,32,32,31,32,32,32,32,32,32,32,31,32,32,32,32,32,32,32,31,32,32,32,32,32,32,32
    db 31,32,32,32,32,32,32,32,31,32,32,32,32,32,32,32,31,32,32,32,32,32,32,32,31,32,32,32,32,32,32,32
    db 31,32,32,32,32,32,32,32,31,32,32,32,32,32,32,32,31,32,32,32,32,32,32,32,31,32,32,32,32,32,32,32
    db 31,32,32,32,32,32,32,32,31,32,32,32,32,32,32,32,31,32,32,32,32,32,32,32,31,32,32,32,32,32,32,32
    db 31,32,32,32,32,32,32,32,31,32,32,32,32,32,32,33,31,32,32,32,32,32,33,33,31,32,32,32,32,32,33,33
    db 31,32,32,32,32,32,33,33,32,32,32,32,32,32,33,34,32,32,32,32,32,32,33,34,32,32,32,32,32,32,33,34
    db 32,32,32,32,32,32,33,34,32,32,32,32,32,32,33,34,32,32,32,32,32,32,33,34,32,32,32,32,32,32,33,34
    db 32,31,31,31,31,31,33,35,31,31,31,31,31,31,33,35,31,31,31,31,31,31,33,36,31,31,31,31,31,31,33,36
    db 31,31,31,31,31,31,34,36,31,31,31,31,31,31,34,37,31,31,31,31,31,31,34,37,31,31,31,31,31,31,34,37
    db 31,31,31,31,31,31,34,37,31,31,31,31,31,31,34,37,31,31,31,31,31,31,34,37,31,31,31,31,31,31,34,37
    db 31,31,31,32,32,32,34,37,31,31,31,32,32,32,34,37,30,31,31,32,32,32,34,38,30,31,32,32,32,32,35,38
    db 30,31,32,32,32,32,35,38,30,31,32,32,32,32,35,38,30,31,32,32,32,32,35,38,30,31,32,32,32,32,35,38
    db 30,31,32,32,32,32,35,38,31,31,32,33,33,33,35,38,31,32,33,33,33,33,36,39,32,33,34,34,34,34,37,40
    db 33,34,34,35,35,35,37,40,33,34,35,36,36,36,38,41,33,34,35,36,36,36,38,41,33,34,35,36,36,36,38,41
    db 33,34,35,36,36,36,38,41,33,34,35,36,36,36,38,41,33,34,35,36,36,36,38,41,34,35,36,36,36,36,39,42
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,31,31,31,32,32,32,32,32
    db 31,31,31,32,32,32,32,32,31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32
    db 31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32
    db 31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32
    db 31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32
    db 31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32
    db 31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32,31,31,32,32,32,32,32,32
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32
    db 31,31,31,31,31,32,32,32,31,31,31,31,31,32,32,32,31,31,31,31,31,32,32,32,30,31,31,31,31,32,32,32
    db 30,31,31,31,31,32,32,32,30,31,31,31,32,32,32,32,30,31,31,31,32,32,32,32,30,31,31,31,32,32,32,32
A3_QM_16x4:
    db 31,32,32,34,34,41,45,54,60,72,75,83,88,94,101,108,44,41,42,48,54,63,67,75,79,90,92,100,100,101,108,115
    db 79,72,71,73,78,90,96,110,118,133,136,142,140,144,141,151,96,90,86,83,89,95,102,111,123,135,149,160,173,180,188,197
    db 31,32,36,43,46,45,46,50,52,57,59,62,63,65,67,69,49,45,46,49,53,58,59,62,64,67,68,71,69,68,70,72
    db 63,57,56,57,60,67,71,78,82,89,90,91,89,89,86,88,69,65,62,60,63,66,70,74,80,85,91,96,101,103,105,107
    db 31,32,32,33,34,37,44,49,56,65,72,78,84,89,95,101,44,41,42,44,54,58,66,71,77,84,90,95,95,95,101,108
    db 73,67,65,66,74,79,90,99,107,119,127,133,132,136,132,141,93,87,83,81,86,92,98,107,117,129,141,151,163,169,175,183
    db 31,32,36,41,46,46,46,48,51,54,57,60,62,64,65,67,49,45,46,47,53,56,59,61,63,65,67,69,67,66,68,70
    db 61,55,54,54,59,62,68,73,77,82,86,88,86,87,83,86,69,64,61,59,62,65,68,73,78,84,89,93,98,100,102,103
    db 31,32,32,33,34,37,41,46,53,60,65,74,79,84,89,94,39,38,39,40,47,54,58,62,68,73,78,85,90,90,95,101
    db 65,60,59,58,65,73,79,86,97,105,111,120,125,128,124,131,90,84,81,78,83,89,94,102,112,123,134,143,154,158,164,170
    db 31,32,36,40,44,46,45,47,49,52,54,58,60,62,64,65,48,46,46,46,51,54,56,57,58,60,62,64,66,64,66,68
    db 57,53,51,50,54,60,64,68,73,76,79,82,84,84,81,83,68,63,60,58,61,64,67,71,77,82,87,91,95,97,99,100
    db 31,32,32,33,34,34,39,44,49,54,60,68,75,79,84,88,36,35,36,38,42,48,51,56,60,63,68,75,81,85,89,94
    db 62,58,57,56,61,66,74,82,90,95,102,110,117,120,116,123,88,82,79,76,81,85,91,98,107,117,127,135,145,148,153,159
    db 31,32,35,40,43,46,45,46,48,50,52,56,58,60,62,63,48,46,47,47,50,53,53,54,54,55,56,59,61,63,64,66
    db 56,52,50,49,53,56,61,65,70,72,75,79,81,82,79,81,67,62,60,57,60,63,66,70,75,80,85,89,93,94,96,97
    db 31,32,32,32,33,34,37,41,45,49,54,61,68,74,78,83,36,35,35,37,41,48,50,53,56,60,63,69,75,80,84,88
    db 53,51,49,49,53,60,65,71,76,82,87,93,100,105,109,114,81,76,73,71,74,80,85,91,98,105,112,121,130,137,142,148
    db 31,31,33,38,42,46,46,45,46,48,50,52,56,58,60,62,48,47,46,47,49,53,53,53,54,54,55,57,59,61,62,64
    db 52,49,48,47,50,54,57,61,64,66,68,71,73,75,76,78,64,60,57,56,57,61,64,68,71,75,78,83,87,90,92,94
    db 31,32,32,32,33,34,34,37,41,45,49,54,60,65,72,75,36,35,34,36,38,42,48,50,53,56,60,63,68,73,79,81
    db 53,51,49,50,49,54,60,65,71,76,82,87,92,97,104,106,79,75,72,71,69,73,78,84,90,96,103,110,118,125,133,136
    db 31,31,32,36,40,43,46,46,45,46,48,50,52,54,57,59,48,47,46,47,47,50,53,53,53,54,54,55,56,58,60,61
    db 52,50,48,47,47,50,54,57,61,64,66,68,70,72,75,75,63,60,57,56,54,57,60,64,67,71,75,78,82,85,89,90
    db 31,32,32,32,32,34,34,36,39,42,45,50,54,60,66,73,34,34,33,35,37,39,42,44,46,48,51,54,58,63,68,74
    db 44,43,41,43,43,48,53,57,60,64,67,72,76,80,85,91,65,62,59,59,58,63,67,71,76,81,85,92,98,105,111,118
    db 31,31,32,35,40,43,46,46,46,46,47,48,50,52,55,58,42,42,42,45,47,48,50,50,49,49,50,50,52,53,55,58
    db 49,47,45,46,46,49,53,55,57,59,60,61,63,64,66,68,57,54,52,51,50,53,56,58,61,64,67,71,73,76,79,82
    db 31,32,32,32,32,32,34,35,37,39,41,45,50,54,57,61,32,32,33,34,34,35,37,38,40,41,43,46,50,53,56,58
    db 44,42,41,42,42,42,48,54,57,60,63,67,71,74,77,79,58,55,53,53,53,52,57,63,67,70,74,79,86,90,93,97
    db 31,31,32,34,37,39,42,47,46,46,46,47,48,50,51,53,37,38,40,42,44,47,47,48,47,46,46,46,47,48,49,50
    db 49,47,45,45,45,45,49,53,55,57,58,59,61,62,63,64,54,51,49,49,48,48,51,55,58,60,62,65,68,70,71,73
    db 31,32,32,32,32,32,33,34,35,37,38,42,45,47,51,55,32,32,32,33,34,35,36,37,38,40,40,43,45,47,50,54
    db 38,37,36,36,38,39,41,44,49,51,52,56,58,60,63,67,53,51,49,49,50,49,51,54,60,63,65,71,75,77,82,87
    db 31,31,31,32,35,39,40,42,47,47,46,46,47,48,49,51,37,38,39,40,43,47,47,47,48,47,47,46,46,47,47,49
    db 48,47,46,46,46,47,48,50,53,53,54,55,55,55,56,57,52,50,48,48,47,47,48,50,54,56,57,61,63,64,66,68
    db 31,32,32,32,32,32,32,33,34,35,35,38,40,42,45,46,32,32,32,33,34,34,35,36,37,38,38,40,41,43,45,46
    db 36,35,35,34,36,36,38,40,42,47,48,50,51,53,56,56,44,42,41,41,42,42,42,44,48,52,54,58,60,63,66,67
    db 31,31,31,31,34,35,39,40,42,46,47,47,47,46,48,48,37,38,39,40,42,43,47,47,47,48,48,47,46,46,46,46
    db 48,47,46,46,47,47,47,48,50,52,53,53,53,53,54,54,49,47,46,45,45,46,45,47,49,53,53,56,57,58,59,59
    db 31,32,32,32,32,32,32,32,32,34,34,35,35,38,38,42,32,32,32,32,32,33,33,34,34,35,35,36,36,39,39,42
    db 34,34,34,33,33,35,35,37,37,39,39,43,43,45,45,48,39,38,38,37,37,39,39,40,40,45,45,51,51,54,54,58
    db 31,31,31,31,31,34,34,38,38,42,42,48,48,47,47,47,33,34,34,35,35,39,39,43,43,45,45,47,47,46,46,45
    db 42,42,42,42,42,45,45,47,47,48,48,50,50,50,50,49,48,47,47,45,45,46,46,46,46,50,50,53,53,54,54,56
    db 31,31,32,32,32,32,32,32,32,32,32,33,34,34,35,35,31,32,32,32,32,32,32,32,32,33,33,33,34,34,34,34
    db 32,32,32,32,33,33,34,34,34,35,35,36,37,37,38,38,36,35,35,35,34,34,36,36,37,38,38,41,42,44,48,48
    db 31,31,31,31,31,31,34,34,36,38,38,41,42,44,48,48,31,31,31,32,32,32,35,36,37,40,40,42,43,44,46,46
    db 37,38,38,39,40,40,42,43,44,47,47,47,47,47,48,48,48,47,47,46,46,46,47,47,47,47,47,49,50,51,53,53
    db 31,31,31,31,31,32,32,32,32,32,32,32,32,32,33,34,31,32,32,32,32,32,32,32,32,32,32,32,33,33,33,34
    db 32,32,32,32,32,32,32,33,33,33,33,34,34,34,35,36,32,32,32,32,32,33,33,33,34,34,34,35,35,35,36,37
    db 31,31,31,31,31,31,31,31,33,34,34,36,38,38,39,42,31,31,31,31,32,32,32,33,35,36,36,38,40,40,41,43
    db 35,35,36,36,36,37,37,38,40,40,40,43,45,45,45,46,37,38,38,38,39,40,40,40,42,43,43,45,47,47,47,47
    db 31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33
    db 31,31,31,31,31,31,31,31,31,31,31,32,33,34,34,34,31,31,31,31,31,31,32,32,32,32,32,33,35,36,36,36
    db 31,31,31,31,31,31,32,32,32,32,32,33,35,36,36,36,34,34,35,35,35,35,36,36,36,36,36,37,39,40,40,40
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,30,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32
A3_QM_16x8:
    db 32,31,32,34,36,44,48,58,65,79,82,91,97,103,110,118,32,33,34,37,38,43,46,54,58,70,72,80,86,93,100,107
    db 36,34,36,42,48,53,56,63,68,79,81,88,94,98,101,105,53,49,50,54,60,71,76,87,92,104,106,106,107,114,117,118
    db 65,59,59,63,68,79,85,98,105,118,121,130,128,131,138,136,87,78,77,79,84,95,102,116,124,141,144,148,157,150,161,157
    db 93,86,82,80,86,94,105,112,122,135,149,162,167,174,183,182,99,93,89,88,90,97,105,115,124,135,146,159,171,186,193,203
    db 32,30,33,42,49,49,50,54,57,63,64,68,70,72,74,76,37,40,43,47,48,46,46,49,50,55,56,59,62,64,67,69
    db 48,46,47,50,53,53,54,55,56,60,61,64,66,66,66,67,52,48,47,50,54,61,64,68,70,75,75,74,73,75,74,73
    db 57,52,51,53,57,64,67,73,76,82,83,86,83,83,84,82,66,60,59,60,62,69,73,80,84,92,93,94,96,92,94,91
    db 68,63,60,59,62,66,72,76,80,87,93,98,99,101,103,101,71,66,63,62,62,66,70,75,79,84,89,94,98,104,106,109
    db 32,31,32,32,36,39,47,53,61,71,79,86,92,98,104,110,32,32,34,35,37,40,45,50,56,64,70,76,82,88,94,100
    db 36,35,36,40,48,50,56,60,65,73,79,84,89,93,95,98,47,44,45,47,56,60,69,75,81,89,95,100,101,108,110,111
    db 65,60,59,60,68,73,84,92,100,111,118,124,121,124,129,127,79,72,71,71,78,84,95,103,113,125,133,140,148,141,151,147
    db 90,84,80,78,83,91,101,108,116,129,142,153,157,163,171,169,96,90,87,85,87,94,101,110,118,129,138,150,161,174,181,188
    db 32,30,33,39,49,48,50,52,55,60,63,66,68,70,72,74,35,38,41,46,48,46,46,47,49,53,55,58,60,62,65,67
    db 48,46,47,48,53,53,54,54,56,58,60,62,64,65,65,65,50,46,46,47,54,56,61,63,65,68,70,72,71,73,72,71
    db 57,52,51,51,57,60,66,71,74,79,82,84,81,81,82,79,63,58,56,55,60,64,70,75,79,85,89,91,94,89,92,89
    db 68,63,60,58,61,65,71,75,79,85,91,95,97,98,100,98,70,65,63,61,61,65,69,74,78,82,87,91,96,101,103,105
    db 32,31,32,32,34,39,44,49,57,65,71,81,87,92,98,103,32,32,33,34,36,39,42,46,53,59,64,72,77,83,88,94
    db 36,35,36,38,44,50,53,57,63,68,73,80,85,88,89,92,44,41,42,42,50,58,63,67,74,79,84,91,96,102,103,103
    db 58,54,53,52,59,68,74,81,90,97,102,110,114,117,121,119,79,73,71,69,75,84,90,97,108,118,125,135,140,133,141,137
    db 88,81,78,76,81,88,97,104,111,123,135,145,148,153,160,158,93,88,84,82,84,90,97,105,113,122,131,141,151,163,169,175
    db 32,31,33,37,44,48,49,51,54,57,60,64,66,68,70,72,34,36,40,44,46,46,45,47,49,51,53,57,59,61,63,65
    db 48,46,47,47,51,53,53,54,55,56,58,61,63,63,63,63,49,46,46,45,51,56,58,60,62,64,65,68,69,71,70,69
    db 54,50,49,48,53,58,62,65,70,73,75,78,79,79,80,77,63,58,56,54,59,64,67,71,77,82,85,89,91,87,89,86
    db 67,62,59,57,60,64,70,73,77,83,89,93,94,96,97,95,69,65,62,60,61,64,68,72,76,81,85,89,93,98,100,102
    db 32,31,31,32,34,36,41,47,53,58,65,74,82,87,92,97,31,32,33,34,35,36,40,44,50,54,59,67,73,78,83,88
    db 35,34,35,37,41,46,49,53,57,61,66,73,79,83,84,86,44,41,42,42,48,54,60,66,71,75,79,86,92,96,97,97
    db 53,50,49,49,54,60,67,75,82,87,92,100,105,110,114,111,65,61,59,58,63,68,76,84,92,98,105,113,120,125,132,128
    db 82,76,73,71,76,80,88,97,106,112,120,131,139,144,150,147,90,85,81,79,81,87,93,101,108,116,124,134,142,153,157,163
    db 32,31,33,37,42,49,48,50,52,54,57,61,64,66,68,70,33,34,37,43,44,47,46,46,47,49,51,55,57,59,61,63
    db 45,45,46,47,49,52,51,52,53,54,55,58,60,61,61,61,49,46,45,45,49,53,57,59,61,62,64,66,68,69,68,67
    db 52,49,47,47,50,54,59,63,66,68,70,73,75,77,77,75,57,53,51,50,53,57,61,66,71,73,76,80,83,84,86,83
    db 64,60,57,55,58,61,66,71,75,79,83,87,91,93,94,92,68,64,61,59,60,63,67,71,74,79,83,87,91,95,97,98
    db 32,31,31,32,33,36,39,44,48,53,58,66,74,81,86,91,31,32,32,33,34,35,38,41,45,49,54,60,67,73,78,82
    db 33,33,34,36,38,42,44,46,50,53,57,63,69,75,78,80,40,39,38,40,44,51,54,59,62,66,70,75,81,86,90,90
    db 51,49,47,48,52,58,63,69,74,79,84,90,97,102,106,103,65,61,59,58,62,68,73,79,85,92,98,106,113,120,124,119
    db 79,74,71,69,72,78,84,90,96,103,110,119,128,135,140,137,87,82,79,77,78,84,89,96,103,111,118,126,134,143,147,151
    db 32,31,31,35,41,49,48,49,50,52,54,57,61,64,66,68,32,33,35,39,43,47,46,45,46,48,50,52,55,58,59,61
    db 40,41,43,46,48,50,49,48,49,50,51,53,56,58,59,59,49,47,46,46,49,53,54,56,57,58,59,61,63,65,66,65
    db 51,49,47,47,49,54,57,61,63,65,67,69,72,73,75,72,57,54,51,50,52,57,60,64,67,71,73,77,80,82,84,81
    db 63,59,57,55,57,60,64,67,71,75,78,82,86,89,91,89,67,63,60,58,59,62,65,69,73,77,81,85,88,92,94,95
    db 32,31,31,32,32,34,36,39,44,48,53,58,65,71,79,82,31,32,32,32,33,34,34,37,41,45,49,54,60,65,72,75
    db 32,32,33,34,35,37,38,40,43,46,50,54,58,63,70,72,36,35,34,36,38,42,48,50,53,56,60,63,68,73,79,81
    db 44,42,41,42,42,48,54,58,63,67,71,75,79,84,90,92,53,51,49,50,49,54,60,65,71,76,82,87,92,97,104,106
    db 65,62,59,59,58,63,68,73,79,85,92,98,105,111,118,121,79,75,72,71,69,73,78,84,90,96,103,110,118,125,133,136
    db 32,31,30,33,37,42,49,48,49,50,52,54,57,60,63,64,31,31,32,36,40,43,46,46,45,46,48,50,52,54,57,59
    db 37,38,40,43,47,47,48,47,46,46,47,49,50,52,55,56,48,47,46,47,47,50,53,53,53,54,54,55,56,58,60,61
    db 49,47,45,46,45,49,53,56,58,59,61,62,64,65,67,68,52,50,48,47,47,50,54,57,61,64,66,68,70,72,75,75
    db 57,54,52,51,50,53,57,60,64,67,71,73,76,79,82,83,63,60,57,56,54,57,60,64,67,71,75,78,82,85,89,90
    db 32,31,31,32,32,34,35,38,41,44,48,53,58,65,71,79,31,32,32,32,33,34,34,36,39,42,45,49,54,60,65,72
    db 32,32,33,34,35,37,38,40,41,43,46,50,54,58,63,70,36,35,34,36,38,42,47,49,51,54,56,60,63,68,73,79
    db 44,42,41,42,42,48,52,56,60,64,67,71,75,79,84,90,53,51,49,50,49,54,59,63,67,72,76,82,87,92,97,104
    db 62,59,57,57,56,61,65,69,74,79,83,90,95,102,108,115,73,69,66,65,64,69,73,77,81,86,91,99,105,112,119,127
    db 32,31,30,33,37,42,47,48,48,49,50,52,54,57,60,63,31,31,32,36,40,43,46,46,45,45,46,48,50,52,54,57
    db 37,38,40,43,47,47,48,47,46,46,46,47,49,50,52,55,48,47,46,47,47,50,52,53,53,53,54,54,55,56,58,60
    db 49,47,45,46,45,49,53,55,57,58,59,61,62,64,65,67,52,50,48,47,47,50,53,56,59,62,64,66,68,70,72,75
    db 56,53,51,50,49,53,55,58,61,64,66,70,72,75,77,80,61,57,55,54,52,56,58,61,63,66,69,73,76,79,82,86
    db 32,31,31,31,32,32,34,36,38,41,44,48,53,57,61,65,31,32,32,32,32,33,34,34,37,39,41,45,49,53,56,60
    db 32,32,33,34,34,35,37,38,40,41,43,46,50,53,56,58,35,35,34,35,36,37,41,46,47,49,51,54,57,60,63,66
    db 39,38,37,38,39,40,44,50,52,54,57,60,64,67,69,72,44,42,41,42,42,42,48,54,57,60,63,67,71,74,77,79
    db 53,51,49,49,49,49,54,60,64,67,71,76,82,86,89,92,65,62,59,59,58,58,63,68,72,76,79,85,92,97,100,105
    db 32,31,30,33,35,37,42,49,48,48,49,50,52,54,55,57,31,31,32,35,37,40,43,46,46,45,45,46,48,49,51,52
    db 37,38,40,42,44,47,47,48,47,46,46,46,47,48,49,50,45,45,44,46,46,47,49,52,51,51,51,52,53,54,54,55
    db 48,47,45,46,46,47,50,53,54,54,55,56,57,58,58,59,49,47,45,45,45,45,49,53,55,57,58,59,61,62,63,64
    db 52,50,48,47,47,47,50,54,57,59,61,64,66,68,69,70,57,54,52,51,51,50,53,57,59,61,64,67,71,73,74,76
    db 32,31,31,31,32,32,32,34,36,38,39,44,47,49,53,58,31,32,32,32,32,33,33,34,34,36,37,41,44,46,49,54
    db 32,32,32,33,34,35,35,36,37,39,40,42,45,47,50,54,32,33,33,33,34,36,36,38,40,41,42,45,47,48,51,55
    db 36,35,35,35,36,38,40,42,48,49,50,53,56,57,60,63,44,42,41,41,42,42,44,48,54,56,58,63,66,67,71,75
    db 47,45,44,44,45,45,47,50,56,58,60,66,69,71,75,79,53,51,49,49,50,49,51,54,60,63,65,71,75,77,82,87
    db 32,31,30,31,33,37,39,42,49,48,48,49,50,51,52,54,31,31,32,33,36,40,41,43,46,46,46,45,46,47,48,50
    db 35,37,38,38,41,45,46,46,48,47,46,45,46,47,47,49,38,40,40,41,44,47,47,48,49,48,48,47,48,48,48,50
    db 48,47,46,46,47,47,48,50,53,53,53,53,54,54,54,55,49,47,45,45,46,45,47,49,53,55,56,58,59,60,61,62
    db 50,48,46,46,46,46,47,50,54,55,56,59,61,61,63,65,52,50,48,48,47,47,48,50,54,56,57,61,63,64,66,68
    db 32,31,31,31,31,32,32,32,34,35,36,39,41,44,47,48,31,32,32,32,32,32,33,33,34,34,34,37,39,41,44,45
    db 31,32,32,32,33,33,34,34,35,36,36,39,40,42,44,45,32,32,32,33,34,34,35,36,37,38,38,40,41,43,45,46
    db 35,35,34,34,35,36,37,39,41,45,46,48,49,51,53,54,36,35,35,34,36,36,38,40,42,47,48,50,51,53,56,56
    db 44,42,41,41,42,42,42,44,48,52,54,58,60,63,66,67,47,45,45,44,44,45,45,47,50,55,56,60,62,66,69,70
    db 32,31,31,30,33,33,37,39,42,47,49,48,48,49,50,50,31,31,32,32,35,36,40,41,43,46,46,46,45,45,46,46
    db 33,34,34,35,37,38,43,43,44,46,47,46,46,45,46,46,37,38,39,40,42,43,47,47,47,48,48,47,46,46,46,46
    db 45,45,45,44,46,46,47,48,49,51,52,51,51,51,52,52,48,47,46,46,47,47,47,48,50,52,53,53,53,53,54,54
    db 49,47,46,45,45,46,45,47,49,53,53,56,57,58,59,59,50,48,47,46,46,46,46,47,50,53,54,56,57,59,61,61
    db 32,31,31,31,31,32,32,32,32,34,34,36,36,39,39,44,31,32,32,32,32,32,32,33,33,34,34,34,34,37,37,41
    db 31,32,32,32,32,32,32,33,33,34,34,34,34,37,37,41,32,32,32,33,33,34,34,35,35,37,37,38,38,40,40,43
    db 32,32,32,33,33,34,34,35,35,37,37,38,38,40,40,43,36,35,35,34,34,36,36,38,38,42,42,48,48,50,50,53
    db 36,35,35,34,34,36,36,38,38,42,42,48,48,50,50,53,44,42,42,41,41,42,42,42,42,48,48,54,54,58,58,63
    db 32,31,31,30,30,33,33,37,37,42,42,49,49,48,48,49,31,31,31,32,32,36,36,40,40,43,43,46,46,46,46,45
    db 31,31,31,32,32,36,36,40,40,43,43,46,46,46,46,45,37,38,38,40,40,43,43,47,47,47,47,48,48,47,47,46
    db 37,38,38,40,40,43,43,47,47,47,47,48,48,47,47,46,48,47,47,46,46,47,47,47,47,50,50,53,53,53,53,53
    db 48,47,47,46,46,47,47,47,47,50,50,53,53,53,53,53,49,47,47,45,45,46,46,45,45,49,49,53,53,56,56,58
    db 32,31,31,31,31,31,31,32,32,32,32,33,34,34,36,36,31,32,32,32,32,32,32,32,32,32,32,33,34,34,35,35
    db 31,32,32,32,32,32,32,32,32,33,33,33,34,34,34,34,31,32,32,32,32,32,33,33,33,34,34,35,35,35,36,36
    db 32,32,32,32,33,33,34,34,34,35,35,36,37,37,38,38,32,32,32,32,33,33,34,34,34,35,35,36,37,37,38,38
    db 35,35,35,34,34,34,35,36,36,37,37,40,41,43,46,46,36,35,35,35,34,34,36,36,37,38,38,41,42,44,48,48
    db 32,31,31,31,30,30,33,33,35,37,37,41,42,44,49,49,31,31,31,31,32,32,34,35,37,39,39,42,42,44,47,47
    db 31,31,31,32,32,32,35,36,37,40,40,42,43,44,46,46,33,34,34,34,35,35,37,38,40,43,43,44,44,45,47,47
    db 37,38,38,39,40,40,42,43,44,47,47,47,47,47,48,48,37,38,38,39,40,40,42,43,44,47,47,47,47,47,48,48
    db 45,45,45,45,44,44,46,46,46,47,47,49,49,50,52,52,48,47,47,46,46,46,47,47,47,47,47,49,50,51,53,53
    db 32,31,31,31,31,31,31,31,31,32,32,32,32,32,32,34,31,31,32,32,32,32,32,32,32,32,32,32,32,32,33,34
    db 31,32,32,32,32,32,32,32,32,32,32,32,33,33,33,34,31,32,32,32,32,32,32,32,32,32,32,32,33,33,33,34
    db 31,32,32,32,32,32,32,32,33,33,33,33,34,34,34,35,32,32,32,32,32,33,33,33,34,34,34,35,35,35,36,37
    db 32,32,32,32,32,33,33,33,34,34,34,35,35,35,36,37,32,33,33,33,33,33,33,33,34,34,34,35,36,36,36,38
    db 32,31,31,31,31,30,30,31,33,33,33,35,37,37,39,42,31,31,31,31,31,31,31,32,34,35,35,37,39,39,40,42
    db 31,31,31,31,32,32,32,33,35,36,36,38,40,40,41,43,31,31,31,31,32,32,32,33,35,36,36,38,40,40,41,43
    db 33,33,34,34,34,35,35,35,37,38,38,41,43,43,43,44,37,38,38,38,39,40,40,40,42,43,43,45,47,47,47,47
    db 37,38,38,38,39,40,40,40,42,43,43,45,47,47,47,47,38,39,40,40,40,41,41,41,43,44,44,46,47,47,47,48
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,32,32,32,32,32,32,32,32,32,32,32,33,33,34,34,34
    db 32,31,31,31,31,31,31,30,30,30,30,31,33,33,33,33,31,31,31,31,31,31,31,31,31,31,31,32,34,34,34,34
    db 31,31,31,31,31,31,31,31,32,32,32,33,34,35,35,35,31,31,31,31,31,31,32,32,32,32,32,33,35,36,36,36
    db 31,31,31,31,31,31,32,32,32,32,32,33,35,36,36,36,31,31,31,31,31,31,32,32,32,32,32,33,35,36,36,36
    db 33,33,34,34,34,34,34,34,35,35,35,36,37,38,38,38,35,36,36,37,37,37,37,38,38,38,38,39,40,41,41,41
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,31,30,30,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32
A3_QM_16x16:
    db 32,31,31,34,36,44,48,59,65,80,83,91,97,104,111,119,31,32,32,33,34,41,44,54,59,72,75,83,90,97,104,112
    db 31,32,33,35,36,42,45,54,59,71,74,81,86,93,100,107,34,33,35,39,42,47,51,58,63,74,76,81,84,90,97,105
    db 36,34,36,42,48,54,57,64,68,79,81,88,91,96,102,105,44,41,42,47,54,63,67,75,79,90,92,95,100,102,109,112
    db 48,44,45,51,57,67,71,80,85,96,99,107,108,111,117,120,59,54,54,58,64,75,80,92,98,110,113,115,116,122,125,130
    db 65,59,59,63,68,79,85,98,105,118,121,127,130,134,135,140,80,72,71,74,79,90,96,110,118,134,137,140,143,144,146,152
    db 83,75,74,76,81,92,99,113,121,137,140,151,152,155,158,165,91,83,81,81,88,95,107,115,127,140,151,159,166,169,173,179
    db 97,90,86,84,91,100,108,116,130,143,152,166,174,182,189,193,104,97,93,90,96,102,111,122,134,144,155,169,182,191,200,210
    db 111,104,100,97,102,109,117,125,135,146,158,173,189,200,210,220,119,112,107,105,105,112,120,130,140,152,165,179,193,210,220,231
    db 32,30,33,41,49,49,50,54,57,63,65,68,70,72,74,76,30,32,35,42,46,45,46,49,52,57,58,62,64,67,70,72
    db 33,35,39,45,47,45,46,49,51,56,57,60,62,64,66,69,41,42,45,48,50,49,50,52,53,57,58,59,60,61,64,67
    db 49,46,47,50,53,53,54,55,56,60,61,64,64,65,66,66,49,45,45,49,53,58,60,62,63,67,68,67,69,68,70,70
    db 50,46,46,50,54,60,61,65,67,71,71,74,73,73,74,74,54,49,49,52,55,62,65,71,73,78,79,78,77,78,78,78
    db 57,52,51,53,56,63,67,73,76,82,83,84,84,84,82,83,63,57,56,57,60,67,71,78,82,89,90,90,89,88,87,88
    db 65,58,57,58,61,68,71,79,83,90,91,94,93,93,92,93,68,62,60,59,64,67,74,78,84,90,94,98,99,98,98,98
    db 70,64,62,60,64,69,73,77,84,89,93,99,102,103,104,104,72,67,64,61,65,68,73,78,84,88,93,98,103,106,108,109
    db 74,70,66,64,66,70,74,78,82,87,92,98,104,108,111,112,76,72,69,67,66,70,74,78,83,88,93,98,104,109,112,116
    db 32,31,31,32,36,39,47,54,61,71,80,86,92,98,104,111,31,32,32,33,34,37,44,50,56,65,73,79,85,91,98,105
    db 31,32,33,34,36,39,45,50,56,64,71,77,82,88,94,100,32,33,34,36,40,42,47,51,57,65,71,76,80,85,91,98
    db 36,34,36,40,48,50,56,60,65,73,79,84,86,90,95,98,39,37,39,42,50,54,60,65,70,78,84,89,95,96,102,105
    db 47,44,45,47,56,60,69,75,81,89,95,100,102,104,109,112,54,50,50,51,60,65,75,82,89,97,104,109,110,114,117,121
    db 61,56,56,57,65,70,81,89,97,106,113,119,122,126,125,130,71,65,64,65,73,78,89,97,106,117,125,131,134,134,136,141
    db 80,73,71,71,79,84,95,104,113,125,134,140,142,145,146,152,86,79,77,76,84,89,100,109,119,131,140,147,154,157,160,165
    db 92,85,82,80,86,95,102,110,122,134,142,154,162,168,174,178,98,91,88,85,90,96,104,114,126,134,145,157,168,176,184,193
    db 104,98,94,91,95,102,109,117,125,136,146,160,174,184,193,201,111,105,100,98,98,105,112,121,130,141,152,165,178,193,201,210
    db 32,30,33,38,49,48,50,52,55,60,63,66,68,70,72,74,30,31,35,41,46,46,46,48,51,55,58,60,63,65,68,70
    db 33,35,39,44,47,46,46,47,50,53,56,58,60,62,65,67,38,41,44,47,49,48,47,48,50,53,55,58,58,60,62,65
    db 49,46,47,49,53,53,54,54,56,58,60,62,62,63,64,64,48,46,46,48,53,54,56,57,59,61,63,65,67,66,68,68
    db 50,46,46,47,54,56,61,63,65,68,70,72,71,71,72,72,52,48,47,48,54,57,63,66,69,72,75,76,75,76,76,76
    db 55,51,50,50,56,59,65,69,73,77,79,81,81,81,80,80,60,55,53,53,58,61,68,72,77,82,85,87,87,85,84,85
    db 63,58,56,55,60,63,70,75,79,85,89,91,91,90,89,90,66,60,58,58,62,65,72,76,81,87,91,94,96,95,95,95
    db 68,63,60,58,62,67,71,75,81,87,91,96,99,100,100,100,70,65,62,60,63,66,71,76,81,85,90,95,100,103,104,105
    db 72,68,65,62,64,68,72,76,80,84,89,95,100,104,107,108,74,70,67,65,64,68,72,76,80,85,90,95,100,105,108,111
    db 32,31,31,32,34,39,44,49,58,65,71,81,87,93,98,104,31,32,32,32,34,38,41,46,54,60,66,75,81,86,92,98
    db 31,32,33,34,36,39,42,46,53,59,64,73,78,83,88,94,32,32,34,35,37,40,42,46,52,58,63,71,75,80,86,92
    db 34,34,36,37,42,47,50,53,59,65,70,77,82,85,89,92,39,38,39,40,47,54,58,62,68,73,78,85,90,90,96,98
    db 44,41,42,42,50,58,63,68,74,79,84,91,96,98,102,104,49,46,46,46,53,62,68,73,81,87,92,99,103,107,109,112
    db 58,54,53,52,59,68,74,81,90,97,102,110,114,118,117,121,65,60,59,58,65,73,79,87,97,105,111,120,125,125,126,130
    db 71,66,64,63,70,78,84,92,102,111,117,127,133,134,136,141,81,75,73,71,77,85,91,99,110,120,127,137,143,145,148,152
    db 87,81,78,75,82,90,96,103,114,125,133,143,150,156,160,163,93,86,83,80,85,90,98,107,118,125,134,145,156,163,169,177
    db 98,92,88,86,89,96,102,109,117,126,136,148,160,169,176,184,104,98,94,92,92,98,104,112,121,130,141,152,163,177,184,191
    db 32,30,33,36,44,48,49,51,54,57,60,64,67,68,70,72,30,31,35,39,44,46,46,47,50,53,55,59,61,64,66,68
    db 33,35,39,43,46,46,45,47,49,51,53,57,59,61,63,65,36,39,43,47,47,46,45,46,48,50,52,55,57,58,61,63
    db 44,44,46,47,50,51,51,51,53,54,56,59,61,61,63,62,48,46,46,46,51,54,55,56,58,60,61,64,65,64,66,66
    db 49,46,45,45,51,55,58,60,62,63,65,68,69,69,69,69,51,47,47,46,51,56,60,62,65,67,69,72,73,74,73,73
    db 54,50,49,48,53,58,62,65,70,73,75,78,79,79,77,77,57,53,51,50,54,60,63,67,73,76,79,82,84,83,82,82
    db 60,55,53,52,56,61,65,69,75,79,82,86,88,87,86,87,64,59,57,55,59,64,68,72,78,82,86,90,93,92,91,92
    db 67,61,59,57,61,65,69,73,79,84,88,93,95,96,96,96,68,64,61,58,61,64,69,74,79,83,87,92,96,99,100,101
    db 70,66,63,61,63,66,69,73,77,82,86,91,96,100,103,104,72,68,65,63,62,66,69,73,77,82,87,92,96,101,104,106
    db 32,31,31,32,34,36,41,47,54,59,65,74,82,87,92,97,31,32,32,32,34,35,39,45,50,55,61,69,76,81,87,92
    db 31,32,33,33,35,36,40,44,49,54,59,67,73,78,83,88,32,32,33,35,37,38,41,45,49,53,58,65,71,75,80,86
    db 34,34,35,37,39,42,46,50,54,58,63,70,76,80,84,85,36,35,36,38,42,48,52,56,60,64,68,75,80,85,90,91
    db 41,39,40,41,46,52,57,62,67,71,75,83,88,92,95,97,47,45,44,45,50,56,62,69,75,79,84,91,97,100,102,104
    db 54,50,49,49,54,60,67,75,82,87,92,100,106,110,109,112,59,55,54,53,58,64,71,79,87,92,98,106,112,117,117,121
    db 65,61,59,58,63,68,75,84,92,98,105,114,120,125,126,130,74,69,67,65,70,75,83,91,100,106,114,123,131,135,137,140
    db 82,76,73,71,76,80,88,97,106,112,120,131,139,144,148,150,87,81,78,75,80,85,92,100,110,117,125,135,144,150,155,162
    db 92,87,83,80,84,90,95,102,109,117,126,137,148,155,162,168,97,92,88,86,85,91,97,104,112,121,130,140,150,162,168,174
    db 32,31,33,36,41,49,49,50,52,54,57,61,64,67,68,70,31,31,34,39,42,47,46,47,49,51,53,57,60,62,64,66
    db 33,34,37,42,44,47,46,46,47,49,51,55,57,59,61,63,36,39,42,47,47,48,46,46,47,48,50,53,55,57,59,61
    db 41,42,44,47,48,50,49,50,50,52,53,56,58,60,61,60,49,47,47,48,50,53,53,54,54,55,56,59,61,63,64,64
    db 49,46,46,46,49,53,55,57,59,60,61,64,66,67,67,67,50,47,46,46,50,54,57,61,63,64,66,69,70,72,71,71
    db 52,49,47,47,50,54,59,63,66,68,70,73,75,77,75,75,54,51,49,48,52,55,60,64,68,71,73,76,79,80,79,79
    db 57,53,51,50,53,56,61,66,70,73,76,80,82,84,83,84,61,57,55,53,56,59,64,69,73,76,80,84,87,89,88,88
    db 64,60,57,55,58,61,66,70,75,79,82,87,91,93,93,93,67,62,59,57,60,63,67,72,77,80,84,89,93,95,96,97
    db 68,64,61,59,61,64,67,71,75,79,83,88,93,96,99,100,70,66,63,61,60,64,67,71,75,79,84,88,93,97,100,102
    db 32,31,31,32,33,36,39,44,48,54,59,66,74,81,86,91,31,32,32,32,33,35,38,42,46,51,56,63,70,77,81,86
    db 31,32,32,33,34,35,38,41,45,49,54,60,67,73,77,82,32,32,33,34,36,37,40,42,45,49,53,59,66,71,75,80
    db 33,33,34,36,38,42,44,46,50,53,57,63,69,74,78,80,36,35,35,37,42,48,50,54,57,60,64,69,75,80,84,85
    db 39,38,38,40,44,50,54,58,61,65,69,74,80,85,89,91,44,42,41,42,46,54,58,63,67,71,75,80,86,91,95,97
    db 48,46,45,45,50,57,61,67,71,76,80,86,93,98,101,104,54,51,49,49,53,60,65,71,76,82,87,93,100,105,109,112
    db 59,56,54,53,57,64,69,75,80,87,92,99,106,112,116,120,66,63,60,59,63,69,74,80,86,93,99,107,115,121,125,129
    db 74,70,67,66,69,75,80,86,93,100,106,115,123,130,135,138,81,77,73,71,74,80,85,91,98,105,112,121,130,137,142,148
    db 86,81,77,75,78,84,89,95,101,109,116,125,135,142,147,153,91,86,82,80,80,85,91,97,104,112,120,129,138,148,153,159
    db 32,31,31,35,40,49,48,49,50,52,54,57,61,64,66,68,31,31,32,37,41,47,47,46,48,49,51,54,57,60,62,64
    db 31,32,34,39,43,46,46,45,46,47,49,52,55,57,59,61,35,37,39,44,46,47,46,45,46,47,48,51,53,56,57,59
    db 40,41,43,46,48,50,49,48,49,49,51,53,55,57,59,59,49,47,46,47,50,53,53,53,54,54,55,57,59,61,62,62
    db 48,47,46,46,49,53,54,55,56,57,58,60,62,64,65,65,49,46,45,45,48,53,55,58,60,61,62,64,66,68,69,69
    db 50,48,46,46,49,54,56,60,61,63,65,67,69,71,72,72,52,49,47,47,49,54,57,61,63,66,68,71,73,75,76,77
    db 54,51,49,48,51,55,58,62,65,68,71,74,76,78,80,81,57,54,52,51,53,57,60,64,67,71,74,77,80,83,84,85
    db 61,57,55,53,55,59,62,66,69,73,76,80,84,87,89,89,64,60,57,56,57,61,64,68,71,75,78,83,87,90,92,94
    db 66,62,59,57,59,62,65,69,72,76,80,84,89,92,94,96,68,64,61,59,59,62,65,69,72,77,81,85,89,94,96,98
    db 32,31,31,31,32,34,36,39,44,48,54,59,65,71,80,83,31,32,32,32,32,34,35,38,42,46,51,56,62,68,76,78
    db 31,32,32,32,32,33,34,37,41,44,49,54,59,65,72,75,31,32,32,33,34,35,36,39,42,45,50,54,59,64,71,74
    db 32,32,32,34,35,37,38,40,42,46,49,53,58,63,69,72,34,34,33,35,37,39,42,45,47,51,54,58,63,68,74,76
    db 36,35,34,36,38,42,48,50,54,57,60,64,68,73,79,81,39,38,37,39,40,45,50,54,58,61,65,69,73,78,84,86
    db 44,42,41,42,42,47,54,58,63,67,71,75,79,84,90,92,48,46,44,45,46,51,57,61,67,71,76,80,85,90,96,99
    db 54,51,49,50,49,54,60,65,71,76,82,87,92,97,104,106,59,56,54,54,53,58,64,69,75,80,87,92,98,103,110,113
    db 65,62,59,59,58,63,68,73,79,85,92,98,105,111,118,121,71,68,65,64,63,68,73,78,84,90,97,103,111,117,125,128
    db 80,76,72,71,69,74,79,84,90,96,104,110,118,125,134,137,83,78,75,74,72,76,81,86,92,99,106,113,121,128,137,140
    db 32,31,30,33,36,41,49,48,49,50,52,54,57,60,63,65,31,31,31,34,38,42,47,47,47,48,50,52,54,57,60,61
    db 30,31,32,35,40,42,46,45,45,46,47,49,52,54,57,58,33,34,35,39,43,45,47,46,45,46,47,49,51,53,56,57
    db 36,38,40,43,47,47,48,46,45,46,47,48,50,52,54,55,41,42,42,45,47,48,50,49,49,50,50,52,53,55,57,58
    db 49,47,46,47,48,50,53,53,53,54,54,55,56,58,60,61,48,47,45,46,46,49,53,54,55,56,57,58,60,61,63,64
    db 49,47,45,45,45,49,53,55,58,60,61,62,63,65,67,68,50,48,46,46,46,50,54,56,60,61,63,65,67,68,71,71
    db 52,50,47,47,47,50,54,57,61,63,66,68,70,72,75,75,54,52,49,49,48,52,55,58,62,65,68,71,73,75,78,79
    db 57,54,52,51,50,53,56,60,63,67,70,73,76,79,82,83,60,57,54,53,52,55,58,61,65,68,72,75,79,82,85,86
    db 63,60,57,56,54,57,60,63,67,71,75,78,82,85,89,90,65,61,58,57,55,58,61,64,68,71,75,79,83,86,90,91
    db 32,31,31,31,32,34,35,38,41,45,48,54,59,65,71,80,31,32,32,32,32,34,35,37,40,43,46,51,56,62,68,76
    db 31,32,32,32,32,33,34,36,38,41,44,49,54,59,65,72,31,32,32,33,34,35,36,38,40,42,45,50,54,59,64,71
    db 32,32,32,34,35,37,38,39,41,43,46,49,53,58,63,69,34,34,33,35,37,39,42,44,46,48,51,54,58,63,68,74
    db 35,35,34,36,38,42,46,48,50,53,55,59,62,67,72,78,38,37,36,38,39,44,48,51,54,57,59,63,67,71,76,82
    db 41,40,38,40,41,46,50,54,57,60,63,67,71,75,80,86,45,43,41,42,43,48,53,57,60,65,68,72,76,81,85,91
    db 48,46,44,45,46,51,55,59,63,68,71,76,80,85,90,96,54,51,49,50,49,54,59,63,67,72,76,82,87,92,97,104
    db 59,56,54,54,53,58,62,67,71,76,80,87,92,98,103,110,65,62,59,59,58,63,67,71,75,81,85,92,98,105,111,118
    db 71,68,65,64,63,68,72,76,80,85,90,97,103,111,117,125,80,76,72,71,69,74,78,82,86,91,96,104,110,118,125,134
    db 32,31,30,33,36,41,47,49,49,49,50,52,54,57,60,63,31,31,31,34,38,42,46,47,47,47,48,50,52,54,57,60
    db 30,31,32,35,40,42,45,46,45,45,46,47,49,52,54,57,33,34,35,39,43,45,47,46,46,45,46,47,49,51,53,56
    db 36,38,40,43,47,47,47,47,46,45,46,47,48,50,52,54,41,42,42,45,47,48,50,50,49,49,50,50,52,53,55,57
    db 47,46,45,47,47,50,52,52,52,52,53,53,55,56,58,60,49,47,46,46,47,50,52,53,54,55,55,56,57,58,60,62
    db 49,47,45,46,46,49,52,54,55,57,58,59,60,61,63,65,49,47,45,45,45,49,52,55,57,59,60,61,63,64,66,68
    db 50,48,46,46,46,50,53,55,58,60,61,63,65,67,68,71,52,50,47,47,47,50,53,56,59,61,63,66,68,70,72,75
    db 54,52,49,49,48,52,55,57,60,63,65,68,71,73,75,78,57,54,52,51,50,53,56,58,61,64,67,70,73,76,79,82
    db 60,57,54,53,52,55,58,60,63,66,68,72,75,79,82,85,63,60,57,56,54,57,60,62,65,68,71,75,78,82,85,89
    db 32,31,31,31,32,32,34,36,38,41,44,48,54,58,61,65,31,32,32,32,32,32,34,35,38,40,42,46,51,55,58,62
    db 31,32,32,32,32,32,33,34,37,38,41,44,49,53,56,59,31,32,32,33,33,33,35,36,38,40,42,45,49,53,56,59
    db 32,32,32,33,34,34,36,37,39,40,42,45,49,53,55,59,32,32,32,33,34,35,37,38,40,41,42,46,49,52,55,58
    db 34,34,33,35,36,37,39,42,44,46,47,51,54,57,60,63,36,35,34,36,37,38,42,48,50,52,54,57,60,63,65,68
    db 38,38,37,38,39,40,44,50,52,54,57,60,64,67,69,72,41,40,38,40,40,41,46,52,54,57,60,63,67,70,73,75
    db 44,42,41,42,42,42,47,54,57,60,63,67,71,74,77,79,48,46,44,45,45,46,51,57,60,63,67,71,76,79,82,85
    db 54,51,49,49,49,49,54,60,64,67,71,76,82,86,89,92,58,55,53,53,53,52,57,63,67,70,74,79,86,90,93,97
    db 61,58,56,56,55,55,60,65,69,73,77,82,89,93,97,101,65,62,59,59,59,58,63,68,72,75,79,85,92,97,101,105
    db 32,31,30,33,34,36,41,49,48,49,49,50,52,54,55,57,31,31,31,34,36,38,42,47,47,47,47,48,50,51,53,54
    db 30,31,32,34,37,40,42,46,45,45,45,46,47,49,50,52,33,34,34,37,40,42,44,47,46,46,45,46,47,49,50,51
    db 34,36,37,40,42,45,46,47,46,46,45,46,47,48,49,50,36,38,40,42,45,47,47,48,47,46,45,46,47,48,49,50
    db 41,42,42,44,46,47,48,50,50,49,49,50,50,51,52,53,49,47,46,47,47,48,50,53,53,53,53,54,54,55,56,56
    db 48,47,45,46,46,47,50,53,54,54,55,56,57,58,58,59,49,47,45,46,46,46,49,53,54,55,57,58,59,60,60,61
    db 49,47,45,45,45,45,49,53,55,57,58,60,61,62,63,63,50,48,46,46,46,46,50,54,56,58,60,61,63,65,66,67
    db 52,50,47,47,47,47,50,54,57,59,61,63,66,68,69,70,54,51,49,49,48,48,51,55,58,60,62,65,68,70,71,73
    db 55,53,50,50,49,49,52,56,58,60,63,66,69,71,73,74,57,54,52,51,50,50,53,56,59,61,63,67,70,73,74,76
    db 32,31,31,31,31,32,32,34,36,38,39,44,47,49,54,59,31,32,32,32,32,32,33,34,35,37,38,42,45,47,51,56
    db 31,32,32,32,32,32,33,33,34,36,37,41,44,46,50,54,31,32,32,32,32,33,33,34,35,36,38,41,44,45,49,54
    db 31,32,32,32,33,34,34,35,36,38,39,42,45,46,50,54,32,32,32,33,34,35,36,37,38,39,40,42,45,46,49,53
    db 32,33,33,33,34,36,36,38,40,41,42,44,47,48,51,55,34,34,33,34,35,37,38,39,42,44,45,47,50,51,54,58
    db 36,35,34,35,36,38,40,42,48,50,50,54,56,57,60,64,38,37,36,36,38,39,41,44,50,51,52,56,58,60,63,67
    db 39,38,37,38,39,40,42,45,50,52,54,58,60,62,65,69,44,42,41,41,42,42,44,47,54,56,58,63,66,68,71,75
    db 47,45,44,44,45,45,47,50,56,58,60,66,69,71,75,79,49,47,46,45,46,46,48,51,57,60,62,68,71,73,77,81
    db 54,51,50,49,50,49,51,54,60,63,65,71,75,77,82,87,59,56,54,54,54,53,55,58,64,67,69,75,79,81,87,92
    db 32,31,30,31,33,36,38,41,49,49,48,49,50,51,52,54,31,31,31,32,34,38,40,42,47,47,47,47,48,48,50,52
    db 30,31,31,32,35,39,41,42,46,46,46,45,46,47,48,50,31,32,32,33,36,40,41,43,46,46,45,45,46,46,47,49
    db 33,34,35,36,39,43,44,45,47,46,46,45,46,47,47,49,36,38,39,40,43,47,47,47,48,47,46,45,46,46,47,48
    db 38,40,41,41,44,47,47,48,49,48,48,47,47,47,48,49,41,42,42,43,45,47,48,48,50,50,49,49,50,50,50,52
    db 49,47,46,46,47,48,49,50,53,53,53,53,54,54,54,55,49,47,46,46,46,47,48,50,53,53,54,55,55,55,56,57
    db 48,47,46,45,46,46,48,49,53,54,54,55,56,56,57,58,49,47,45,45,45,45,47,49,53,55,55,58,59,60,61,62
    db 50,48,46,46,46,46,47,50,54,55,56,59,61,61,63,64,51,48,47,46,47,46,47,50,54,55,56,60,61,62,64,66
    db 52,50,48,47,47,47,48,50,54,56,57,61,63,64,66,68,54,52,50,49,49,48,49,52,55,57,58,62,64,66,68,71
    db 32,31,31,31,31,31,32,32,34,35,36,39,41,44,47,48,31,32,32,32,32,32,32,33,34,35,35,38,40,42,45,46
    db 31,32,32,32,32,32,32,33,34,34,35,38,39,42,45,45,31,32,32,32,32,32,32,33,33,34,34,37,38,41,44,44
    db 31,32,32,32,33,33,33,34,35,36,36,39,40,42,44,45,31,32,32,32,33,33,34,34,35,36,36,39,40,42,45,45
    db 32,32,32,32,33,34,35,36,37,38,38,40,41,42,45,46,32,33,33,33,34,34,36,36,38,39,40,42,43,44,47,47
    db 34,34,34,33,35,35,37,38,39,42,42,45,46,47,50,51,35,35,34,34,36,36,38,39,42,46,47,49,50,52,55,55
    db 36,35,35,34,36,36,38,40,42,47,48,50,52,54,56,57,39,38,38,37,39,39,40,42,45,49,50,54,55,58,60,61
    db 41,40,39,38,40,40,41,43,46,50,52,55,57,60,62,63,44,42,42,41,42,42,42,44,47,52,54,58,60,63,66,67
    db 47,45,45,44,44,45,45,47,50,55,56,60,62,66,69,70,48,46,45,44,45,45,46,47,51,55,57,61,63,67,70,71
    db 32,31,31,30,33,33,36,38,41,47,49,48,49,49,50,50,31,31,31,31,34,34,38,40,42,46,47,47,47,47,48,48
    db 31,31,31,31,34,35,39,40,42,46,47,46,46,46,47,47,30,31,31,32,34,35,40,41,42,45,46,45,45,45,46,46
    db 33,34,34,34,37,38,42,43,44,46,47,46,46,45,46,46,33,34,35,35,38,39,43,44,45,47,47,46,46,45,46,46
    db 36,38,39,40,42,43,47,47,47,47,48,46,46,45,46,46,38,40,40,41,43,44,47,47,48,48,49,48,47,47,47,47
    db 41,42,42,42,44,45,47,48,48,50,50,49,49,49,50,50,47,46,46,45,46,47,47,48,50,52,52,52,52,52,53,53
    db 49,47,47,46,47,47,48,49,50,52,53,53,53,53,54,54,48,47,46,45,46,46,46,48,49,52,53,54,55,55,56,56
    db 49,47,46,45,46,46,46,47,49,52,53,55,55,57,57,58,49,47,46,45,45,45,45,47,49,52,53,55,57,58,59,60
    db 50,48,47,46,46,46,46,47,50,53,54,56,57,59,61,61,50,48,47,46,46,46,46,47,50,53,54,56,58,60,61,61
    db 32,31,31,31,31,31,31,32,32,34,34,36,36,39,39,44,31,32,32,32,32,32,32,32,32,34,34,35,35,38,38,42
    db 31,32,32,32,32,32,32,32,32,34,34,35,35,38,38,42,31,32,32,32,32,32,32,32,32,33,33,34,34,37,37,41
    db 31,32,32,32,32,32,32,32,32,33,33,34,34,37,37,41,31,32,32,32,32,33,33,34,34,35,35,36,36,39,39,42
    db 31,32,32,32,32,33,33,34,34,35,35,36,36,39,39,42,32,32,32,32,32,34,34,35,35,37,37,38,38,40,40,42
    db 32,32,32,32,32,34,34,35,35,37,37,38,38,40,40,42,34,34,34,33,33,35,35,37,37,39,39,42,42,45,45,47
    db 34,34,34,33,33,35,35,37,37,39,39,42,42,45,45,47,36,35,35,34,34,36,36,38,38,42,42,48,48,50,50,54
    db 36,35,35,34,34,36,36,38,38,42,42,48,48,50,50,54,39,38,38,37,37,39,39,40,40,45,45,50,50,54,54,58
    db 39,38,38,37,37,39,39,40,40,45,45,50,50,54,54,58,44,42,42,41,41,42,42,42,42,47,47,54,54,58,58,63
    db 32,31,31,30,30,33,33,36,36,41,41,49,49,48,48,49,31,31,31,31,31,34,34,38,38,42,42,47,47,47,47,47
    db 31,31,31,31,31,34,34,38,38,42,42,47,47,47,47,47,30,31,31,32,32,35,35,40,40,42,42,46,46,45,45,45
    db 30,31,31,32,32,35,35,40,40,42,42,46,46,45,45,45,33,34,34,35,35,39,39,43,43,45,45,47,47,46,46,45
    db 33,34,34,35,35,39,39,43,43,45,45,47,47,46,46,45,36,38,38,40,40,43,43,47,47,47,47,48,48,46,46,45
    db 36,38,38,40,40,43,43,47,47,47,47,48,48,46,46,45,41,42,42,42,42,45,45,47,47,48,48,50,50,49,49,49
    db 41,42,42,42,42,45,45,47,47,48,48,50,50,49,49,49,49,47,47,46,46,47,47,48,48,50,50,53,53,53,53,53
    db 49,47,47,46,46,47,47,48,48,50,50,53,53,53,53,53,48,47,47,45,45,46,46,46,46,49,49,53,53,54,54,55
    db 48,47,47,45,45,46,46,46,46,49,49,53,53,54,54,55,49,47,47,45,45,45,45,45,45,49,49,53,53,55,55,58
    db 32,31,31,31,31,31,31,31,32,32,32,33,34,34,36,36,31,31,31,32,32,32,32,32,32,32,32,33,34,34,35,35
    db 31,31,32,32,32,32,32,32,32,32,32,33,34,34,35,35,31,32,32,32,32,32,32,32,32,32,32,33,34,34,35,35
    db 31,32,32,32,32,32,32,32,32,32,32,33,33,34,34,34,31,32,32,32,32,32,32,32,32,32,32,33,33,34,34,34
    db 31,32,32,32,32,32,33,33,33,33,33,34,35,35,36,36,31,32,32,32,32,32,33,33,33,34,34,35,35,36,36,36
    db 32,32,32,32,32,32,33,33,34,34,34,35,36,36,37,37,32,32,32,32,32,32,33,34,34,35,35,36,37,37,38,38
    db 32,32,32,32,32,32,33,34,34,35,35,36,37,37,38,38,33,33,33,33,33,33,34,35,35,36,36,38,39,40,42,42
    db 34,34,34,34,33,33,35,35,36,37,37,39,39,41,42,42,34,34,34,34,34,34,35,36,36,37,37,40,41,42,45,45
    db 36,35,35,35,34,34,36,36,37,38,38,42,42,45,48,48,36,35,35,35,34,34,36,36,37,38,38,42,42,45,48,48
    db 32,31,31,31,30,30,33,33,34,36,36,40,41,44,49,49,31,31,31,31,31,31,33,34,36,38,38,41,42,44,48,48
    db 31,31,31,31,31,31,34,34,36,38,38,41,42,44,47,47,31,31,31,31,31,31,34,35,36,39,39,41,42,44,47,47
    db 30,31,31,31,32,32,34,35,37,40,40,42,42,44,46,46,30,31,31,31,32,32,34,35,37,40,40,42,42,44,46,46
    db 33,33,34,34,34,34,37,38,40,42,42,44,44,45,47,47,33,34,34,35,35,35,38,39,40,43,43,44,45,46,47,47
    db 34,36,36,36,37,37,40,40,42,45,45,45,46,46,47,47,36,38,38,39,40,40,42,43,45,47,47,47,47,47,48,48
    db 36,38,38,39,40,40,42,43,45,47,47,47,47,47,48,48,40,41,41,41,42,42,44,44,45,47,47,48,48,49,50,50
    db 41,42,42,42,42,42,44,45,46,47,47,48,48,49,50,50,44,44,44,44,44,44,45,46,46,47,47,49,49,50,51,51
    db 49,48,47,47,46,46,47,47,47,48,48,50,50,51,53,53,49,48,47,47,46,46,47,47,47,48,48,50,50,51,53,53
    db 32,31,31,31,31,31,31,31,31,31,31,32,32,32,32,34,31,31,31,31,31,31,31,32,32,32,32,32,32,32,33,34
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,33,34,31,31,32,32,32,32,32,32,32,32,32,32,32,32,33,34
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,33,34,31,31,32,32,32,32,32,32,32,32,32,32,32,32,33,33
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,33,33,31,32,32,32,32,32,32,32,32,32,32,33,33,33,33,34
    db 31,32,32,32,32,32,32,32,33,33,33,33,33,33,34,35,31,32,32,32,32,32,32,32,33,33,33,33,34,34,34,35
    db 31,32,32,32,32,32,32,32,33,33,33,33,34,34,34,35,32,32,32,32,32,32,32,33,33,33,33,34,35,35,35,36
    db 32,32,32,32,32,32,32,33,33,34,34,35,35,35,36,37,32,32,32,32,32,32,32,33,33,34,34,35,35,35,36,37
    db 32,33,33,33,33,33,33,33,34,34,34,35,36,36,36,38,34,34,34,34,34,33,33,34,35,35,35,36,37,37,38,39
    db 32,31,31,31,31,30,30,31,33,33,33,35,36,36,38,41,31,31,31,31,31,31,31,31,33,34,34,36,37,37,39,42
    db 31,31,31,31,31,31,31,32,34,34,34,37,38,38,40,42,31,31,31,31,31,31,31,32,34,34,34,37,38,38,40,42
    db 31,31,31,31,31,31,31,32,34,35,35,37,39,39,40,42,30,31,31,31,31,32,32,32,34,35,35,38,40,40,41,42
    db 30,31,31,31,31,32,32,32,34,35,35,38,40,40,41,42,31,31,32,32,32,32,32,33,35,36,36,38,40,40,41,43
    db 33,33,34,34,34,34,34,35,37,38,38,41,42,42,43,44,33,34,34,34,35,35,35,36,38,39,39,41,43,43,44,45
    db 33,34,34,34,35,35,35,36,38,39,39,41,43,43,44,45,35,36,37,37,37,38,38,38,41,41,41,44,46,46,46,46
    db 36,37,38,38,39,40,40,40,42,43,43,46,47,47,47,47,36,37,38,38,39,40,40,40,42,43,43,46,47,47,47,47
    db 38,39,40,40,40,41,41,41,43,44,44,46,47,47,47,48,41,42,42,42,42,42,42,43,44,45,45,46,47,47,48,48
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32
    db 31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,31,31,32,32,32,32,32,32,32,32,32,32,33,33,33,33
    db 31,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,31,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33
    db 31,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,31,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33
    db 32,31,31,31,31,31,31,30,30,30,30,31,33,33,33,33,31,31,31,31,31,31,31,31,30,30,30,32,33,34,34,34
    db 31,31,31,31,31,31,31,31,31,31,31,32,33,34,34,34,31,31,31,31,31,31,31,31,31,31,31,32,34,34,34,34
    db 31,31,31,31,31,31,31,31,31,31,31,32,34,34,34,34,31,31,31,31,31,31,31,31,31,31,31,32,34,34,34,34
    db 31,31,31,31,31,31,31,31,31,31,31,33,34,35,35,35,30,31,31,31,31,31,31,31,31,31,31,33,34,35,35,35
    db 30,30,31,31,31,31,31,31,32,32,32,33,34,35,35,35,30,30,31,31,31,31,31,31,32,32,32,33,34,35,35,35
    db 30,30,31,31,31,31,31,31,32,32,32,33,34,35,35,35,31,32,32,32,32,32,33,33,33,33,33,34,36,37,37,37
    db 33,33,33,34,34,34,34,34,34,34,34,36,37,38,38,38,33,34,34,34,34,34,35,35,35,35,35,37,38,39,39,39
    db 33,34,34,34,34,34,35,35,35,35,35,37,38,39,39,39,33,34,34,34,34,34,35,35,35,35,35,37,38,39,39,39
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,30,30,30,31,31,31,31,31,31,31,31,31,31,31,31,31,31,30,30
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,30,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,30,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 30,30,31,31,31,31,31,31,31,31,31,31,31,31,31,31,30,30,30,31,31,31,31,31,31,31,31,31,31,31,31,32
A3_QM_16x32:
    db 32,31,32,34,36,44,53,59,65,79,87,90,93,96,99,102,31,32,32,34,35,42,51,56,62,75,82,85,88,91,94,97
    db 31,32,33,33,34,41,49,54,59,72,78,82,86,90,93,97,31,32,33,34,35,41,49,54,59,71,78,81,84,87,90,93
    db 32,32,34,35,36,42,50,54,59,71,77,80,82,86,89,93,32,33,35,37,38,42,49,53,58,69,75,78,82,86,89,92
    db 34,34,37,39,42,48,54,58,63,73,79,78,80,83,88,92,35,34,37,41,45,50,57,61,65,76,82,83,84,84,87,90
    db 36,34,38,43,48,54,60,64,68,78,84,87,86,89,90,90,39,37,40,45,50,58,65,69,73,84,89,89,91,91,93,96
    db 44,41,43,48,53,63,71,75,79,90,95,93,94,95,97,97,46,43,44,49,55,65,73,78,82,93,98,100,98,100,99,103
    db 48,45,46,51,56,67,76,80,85,96,102,102,105,102,105,104,53,49,50,54,60,71,82,87,92,103,109,107,107,110,107,111
    db 58,54,54,58,63,75,87,92,98,110,116,115,112,111,115,112,61,57,56,60,66,77,89,95,101,114,120,118,119,118,116,120
    db 65,60,58,63,68,79,92,98,105,118,124,123,122,123,124,121,71,65,63,68,73,84,97,103,111,125,132,132,130,128,127,130
    db 79,72,70,74,79,90,104,110,118,133,141,136,135,135,135,131,81,74,71,75,80,91,105,112,119,135,142,140,140,138,139,142
    db 82,75,72,76,81,92,106,113,121,136,144,151,149,149,146,143,88,80,77,80,85,97,108,115,126,142,149,153,153,152,152,154
    db 91,83,80,81,88,100,106,114,130,142,148,155,162,160,159,155,94,85,83,82,91,100,105,118,131,137,153,160,165,167,166,168
    db 97,88,86,85,94,100,107,123,128,140,157,161,167,173,171,169,100,91,89,87,97,100,111,121,127,145,152,164,173,178,182,181
    db 103,94,93,90,98,101,114,120,131,144,150,170,174,180,186,183,107,97,96,93,100,104,117,119,136,142,155,168,177,187,191,198
    db 110,101,100,97,101,108,117,123,138,141,161,165,183,188,193,200,114,104,104,100,103,112,117,127,137,146,159,167,185,190,201,206
    db 118,108,107,103,105,115,118,131,136,151,157,172,182,197,203,208,122,111,111,107,107,119,119,136,136,156,156,178,179,203,204,217
    db 32,31,37,42,48,49,52,54,57,63,66,67,68,69,71,72,31,31,38,42,47,47,50,52,54,60,63,64,65,66,67,68
    db 30,32,40,42,46,45,48,50,52,57,60,62,63,65,66,68,32,34,41,44,46,45,48,49,51,57,59,61,62,63,64,65
    db 33,36,43,45,47,46,47,49,51,56,59,60,60,62,63,65,37,40,47,47,47,45,47,48,50,54,57,58,60,61,62,63
    db 42,43,47,48,50,49,50,52,53,57,60,58,59,60,62,63,45,44,47,49,51,51,52,54,55,59,61,61,61,60,61,61
    db 49,46,48,50,53,53,54,55,57,60,62,63,62,63,62,62,48,46,47,50,53,56,57,59,60,64,66,65,65,64,64,65
    db 49,45,46,49,53,58,61,62,64,67,69,67,66,66,66,65,49,46,46,49,53,59,62,64,65,69,71,70,68,68,67,68
    db 50,46,46,50,54,59,64,65,67,71,73,72,72,70,70,69,52,48,47,50,54,61,66,68,71,75,77,74,73,73,71,72
    db 54,50,49,52,55,62,68,71,73,78,80,78,76,74,75,73,55,51,49,52,56,63,69,72,75,80,82,80,79,78,76,77
    db 57,52,50,53,56,64,70,73,76,82,84,82,80,80,79,77,60,54,52,55,58,65,72,75,79,85,88,86,84,82,81,81
    db 63,57,55,58,60,67,75,78,82,89,92,88,87,85,84,81,64,58,55,58,61,68,75,78,82,89,92,90,89,87,86,86
    db 64,59,56,58,61,68,75,79,83,90,93,95,93,91,89,87,67,61,58,60,63,69,76,79,85,92,95,96,94,92,91,91
    db 68,62,59,60,64,71,74,78,86,91,94,96,98,96,94,91,69,62,60,60,65,70,72,79,85,88,95,98,99,98,97,96
    db 70,63,62,60,66,69,73,81,83,89,96,97,99,101,98,97,71,64,63,61,67,68,74,79,82,90,93,98,102,102,102,101
    db 72,65,64,62,66,68,75,78,83,89,92,100,101,103,104,102,73,66,65,63,66,69,75,76,84,87,93,98,102,105,106,107
    db 74,67,67,64,66,70,74,77,84,86,94,96,103,105,106,107,75,68,68,65,66,71,74,78,83,87,93,96,103,105,109,109
    db 76,69,69,66,67,72,73,80,82,88,91,97,101,107,109,110,77,70,70,67,67,73,73,81,81,90,90,99,99,108,108,113
    db 32,31,32,32,36,44,47,53,65,73,79,87,90,93,96,99,31,32,32,33,35,42,45,51,62,69,75,83,86,88,91,94
    db 31,32,32,33,35,41,44,49,60,67,72,80,84,87,90,94,31,32,33,33,35,41,44,49,59,66,71,79,82,84,87,90
    db 32,32,34,34,36,42,45,50,59,65,71,78,80,83,87,90,32,33,35,36,38,42,45,49,58,64,69,76,80,83,86,88
    db 32,33,35,36,40,44,47,51,60,66,71,76,78,81,85,89,34,34,36,38,42,48,50,54,63,69,73,80,82,81,84,86
    db 36,34,37,40,48,54,56,60,68,74,78,84,83,86,87,87,38,36,39,41,49,56,58,63,71,77,81,86,88,88,90,93
    db 39,37,40,42,50,58,60,65,73,79,84,90,91,92,94,93,44,41,42,45,53,63,66,71,79,85,90,96,94,96,96,99
    db 47,44,45,47,56,66,69,75,84,90,95,99,101,98,101,99,49,46,47,48,57,67,71,77,86,93,97,103,103,105,102,106
    db 53,49,50,51,60,71,75,82,92,99,103,111,108,107,110,107,58,54,54,55,63,75,79,87,98,105,110,114,114,113,111,115
    db 61,56,56,57,65,77,81,89,100,107,113,118,116,117,118,116,65,60,59,60,68,79,84,92,105,112,118,126,124,122,121,124
    db 71,65,64,65,73,84,89,97,111,119,125,130,129,129,129,125,76,69,68,69,76,88,92,101,115,123,130,134,134,131,132,135
    db 79,72,70,71,79,90,95,104,118,127,133,143,142,141,138,136,82,75,73,74,81,92,97,106,121,130,136,146,145,144,144,145
    db 86,78,76,77,84,95,100,109,124,133,140,147,153,151,150,146,89,81,79,78,87,95,99,112,124,130,145,152,156,157,156,158
    db 92,84,82,80,89,95,101,116,121,132,148,151,157,163,161,159,95,86,85,83,92,95,105,114,120,136,143,155,163,167,171,170
    db 98,89,88,85,93,95,108,113,124,136,141,160,163,169,174,171,101,92,91,88,94,98,110,112,128,133,146,158,166,175,179,185
    db 104,95,94,91,95,101,110,115,129,132,151,154,171,175,181,186,107,98,97,94,96,105,110,119,128,136,149,156,173,177,188,192
    db 110,101,100,97,98,108,111,123,127,141,147,161,169,183,188,193,114,104,104,100,100,111,111,126,127,145,145,166,166,189,190,201
    db 32,31,35,38,48,49,50,52,57,61,63,67,68,69,70,71,31,31,37,40,47,47,48,50,54,57,60,63,64,65,66,67
    db 30,32,38,40,46,45,46,48,52,55,58,61,63,64,65,67,31,33,38,41,46,45,46,48,52,55,57,60,61,62,63,64
    db 33,36,41,44,47,46,46,47,51,54,56,59,60,61,63,64,37,40,45,47,47,45,46,47,50,52,54,57,59,61,62,62
    db 39,41,46,47,48,47,47,48,51,54,55,57,58,59,61,62,42,43,46,48,50,49,50,50,53,56,57,60,60,59,60,60
    db 49,46,48,49,53,53,54,54,57,59,60,63,61,62,61,61,48,46,47,48,53,55,55,56,58,61,62,64,64,63,63,64
    db 48,46,46,48,53,56,56,57,60,62,64,66,65,65,65,64,49,45,45,47,53,58,59,61,64,66,67,69,67,67,66,67
    db 50,46,46,48,54,59,61,63,66,68,70,71,71,68,69,67,51,47,47,48,54,60,61,64,68,70,71,73,72,72,70,71
    db 52,48,47,48,54,61,63,66,71,73,75,77,75,73,74,71,54,50,49,50,55,62,65,68,73,76,78,79,78,76,74,75
    db 55,51,49,50,56,63,65,69,74,77,79,81,79,78,78,75,57,52,50,51,56,64,66,70,76,79,82,85,83,81,79,79
    db 60,54,53,53,58,65,68,72,79,82,85,87,85,84,82,80,62,56,54,55,60,66,69,74,81,84,87,88,87,85,84,84
    db 63,57,55,56,60,67,70,75,82,86,89,92,91,89,87,84,64,59,56,57,61,68,71,75,83,87,90,93,92,90,89,89
    db 66,60,58,58,62,69,72,76,84,88,91,94,95,93,91,89,67,61,59,58,63,68,71,78,83,86,93,96,96,96,94,94
    db 68,62,60,59,64,67,71,79,81,86,94,95,97,98,96,94,69,63,61,60,65,66,72,77,80,88,91,96,99,99,100,98
    db 70,64,62,60,65,66,73,76,81,87,89,97,98,100,101,99,71,65,64,61,65,67,73,74,82,85,90,95,99,102,103,104
    db 72,65,65,62,65,68,72,75,82,83,92,93,100,102,103,104,73,66,66,63,65,69,72,76,81,85,90,93,100,102,105,106
    db 74,67,67,64,65,70,71,77,79,86,89,94,98,103,105,106,75,68,68,65,65,71,71,78,78,87,87,96,96,105,105,109
    db 32,31,32,32,36,39,44,53,58,65,79,81,88,90,93,96,31,32,32,32,35,38,42,51,55,62,75,77,83,86,88,91
    db 31,32,32,32,35,38,41,50,54,60,73,75,81,84,88,91,31,32,32,33,34,37,41,49,53,59,72,74,79,82,84,87
    db 32,32,33,34,36,39,42,50,53,59,71,72,78,81,84,87,32,32,34,34,37,40,42,49,53,58,70,71,77,80,83,85
    db 32,33,34,35,38,40,42,49,52,58,69,70,76,78,82,86,34,34,35,37,42,45,48,54,57,63,73,75,79,79,81,83
    db 34,34,36,37,44,47,50,56,59,65,75,77,81,83,84,84,36,34,37,38,48,51,54,60,63,68,78,80,85,85,86,89
    db 39,37,39,40,50,54,58,65,68,73,84,85,88,89,90,89,40,38,40,41,51,55,59,67,70,75,85,87,91,92,92,95
    db 44,41,42,43,53,58,63,71,74,79,90,91,97,94,97,95,47,44,45,46,56,61,66,75,79,85,95,97,99,101,98,102
    db 49,46,46,47,57,62,67,77,81,86,97,99,104,102,105,102,53,49,50,50,60,65,71,82,86,92,103,105,109,108,106,110
    db 57,53,53,53,63,68,74,86,90,97,108,110,111,112,113,110,59,54,54,54,64,69,75,87,91,98,111,112,119,117,115,118
    db 65,60,59,58,68,73,79,92,97,105,118,119,123,123,122,119,69,63,62,62,71,76,83,96,100,109,122,124,127,125,125,128
    db 71,65,64,63,73,78,84,97,102,111,125,127,135,134,131,129,79,72,71,70,79,84,90,104,109,118,133,135,137,136,136,137
    db 81,74,72,71,80,85,91,105,110,120,135,137,145,143,141,138,82,75,73,72,81,86,92,106,111,121,136,139,147,148,147,149
    db 87,79,77,76,85,90,96,110,114,125,140,143,148,154,151,149,90,82,80,78,87,89,99,108,113,129,135,146,153,157,160,159
    db 92,84,83,81,88,90,102,106,117,128,133,150,153,158,163,160,95,87,85,83,88,92,103,105,120,125,137,148,155,164,168,173
    db 98,89,88,85,89,95,103,108,121,124,141,144,160,164,169,174,100,92,91,88,90,98,103,111,120,127,139,146,161,165,175,179
    db 103,94,94,90,92,101,103,114,119,131,137,150,158,170,175,180,106,97,97,93,93,104,104,118,118,135,135,154,155,175,176,187
    db 32,31,34,37,48,48,49,52,54,57,63,64,67,68,69,69,31,31,35,38,47,47,47,50,51,54,60,61,63,64,65,66
    db 31,32,36,39,46,46,46,48,50,53,58,59,62,63,65,66,30,32,36,40,46,45,45,48,49,52,57,58,60,61,62,63
    db 33,36,40,43,47,46,46,47,49,51,56,57,59,60,62,63,35,38,42,45,47,46,45,47,48,50,55,56,58,60,61,61
    db 37,40,44,47,47,46,45,47,48,50,54,55,57,58,60,61,42,43,45,47,50,50,49,50,51,53,57,58,59,58,59,59
    db 44,44,46,47,51,51,51,52,53,54,59,59,60,61,61,60,49,46,47,48,53,53,53,54,55,57,60,61,63,62,62,63
    db 48,46,46,47,53,54,56,57,58,60,64,64,64,64,64,63,48,45,46,46,53,55,56,58,59,61,65,65,66,66,65,66
    db 49,45,45,46,53,56,58,61,62,64,67,68,70,67,68,66,50,46,46,46,54,56,59,63,65,66,70,71,70,71,68,70
    db 51,47,47,47,54,57,60,64,65,68,71,72,73,71,72,70,52,48,47,47,54,57,61,66,68,71,75,75,76,75,73,73
    db 54,49,49,48,55,58,62,68,70,73,77,78,77,77,76,74,54,50,49,49,55,59,62,68,70,74,78,79,81,79,77,78
    db 57,52,51,50,56,60,64,70,73,76,82,82,83,82,81,78,59,54,52,52,58,61,65,72,74,78,84,85,85,83,82,82
    db 60,54,53,52,58,62,65,72,75,79,85,86,89,87,85,82,63,57,56,55,60,64,67,75,77,82,89,90,90,88,87,86
    db 64,58,57,55,61,64,68,75,78,82,89,90,93,91,89,87,64,59,57,56,61,65,68,75,78,83,90,91,94,93,92,91
    db 66,60,59,57,63,66,69,77,79,84,91,93,94,95,93,91,67,61,60,58,63,65,70,75,78,85,88,93,96,97,97,95
    db 68,62,61,59,63,64,71,74,79,84,87,94,96,97,98,96,69,63,62,60,63,65,71,72,80,82,88,93,96,99,100,101
    db 70,64,63,60,63,66,70,73,80,81,89,90,97,99,100,101,71,65,64,61,63,67,70,74,78,82,88,90,97,99,102,103
    db 72,65,65,62,63,68,69,75,77,83,86,92,95,100,102,103,73,66,66,63,63,69,69,76,76,84,84,93,93,101,101,105
    db 32,31,31,32,35,36,44,47,53,62,65,79,82,88,90,93,31,32,32,32,35,35,42,45,51,59,62,75,78,83,86,88
    db 31,32,32,32,34,35,41,45,50,58,61,74,76,82,85,88,31,32,32,33,34,34,41,44,49,57,59,72,74,79,82,84
    db 31,32,33,34,35,36,42,44,49,57,59,71,73,79,81,84,32,32,33,34,36,36,42,45,50,57,59,71,73,78,80,82
    db 32,33,34,35,37,38,42,45,49,56,58,69,71,76,79,83,32,33,34,36,39,40,44,47,51,58,60,71,73,76,78,80
    db 34,34,35,37,41,42,48,50,54,61,63,73,76,81,81,80,35,34,36,38,45,47,52,55,59,65,67,77,79,82,83,86
    db 36,34,36,38,46,48,54,56,60,66,68,78,80,85,87,86,39,37,39,40,48,50,58,60,65,71,73,84,86,89,88,91
    db 41,39,40,41,49,51,60,62,67,74,76,86,88,91,93,91,44,41,42,43,51,53,63,66,71,78,79,90,92,97,94,97
    db 47,44,44,45,53,56,66,69,75,82,84,95,97,98,101,98,48,45,45,46,54,56,67,70,76,83,85,96,98,104,101,105
    db 53,49,50,50,57,60,71,75,82,90,92,103,106,107,108,105,55,51,51,51,59,61,72,77,84,92,94,106,108,111,110,112
    db 58,54,54,54,61,63,75,79,87,95,98,110,112,117,116,113,63,58,58,57,65,67,78,83,91,100,103,116,118,119,119,121
    db 65,60,59,58,66,68,79,84,92,102,105,118,120,127,124,122,71,65,64,63,71,73,84,89,97,108,111,125,127,129,129,130
    db 74,68,67,66,73,75,86,91,100,110,113,128,131,135,134,130,79,72,71,70,77,79,90,95,104,115,118,133,136,140,139,140
    db 82,75,73,72,79,81,92,97,105,117,120,136,139,145,142,140,82,75,74,72,79,81,92,97,106,117,121,136,139,148,150,149
    db 87,79,78,76,83,85,96,100,110,120,125,141,144,148,153,150,89,82,81,78,83,87,97,99,113,118,128,139,145,153,157,161
    db 92,84,83,80,84,89,97,101,114,116,132,135,150,153,157,162,94,86,85,82,85,92,97,104,112,119,130,136,151,154,163,166
    db 97,88,88,85,86,94,97,107,111,123,128,140,147,159,163,167,99,91,91,87,87,97,97,110,110,126,126,144,144,163,163,173
    db 32,31,33,37,45,48,49,50,52,56,57,63,64,67,68,68,31,31,34,38,45,47,47,48,50,53,54,60,61,63,64,65
    db 31,32,34,39,45,46,46,47,49,52,53,59,60,62,64,65,30,32,35,40,44,46,45,46,48,51,52,57,58,60,61,62
    db 33,35,37,42,46,47,45,46,47,50,51,56,57,60,61,62,33,36,38,43,46,47,46,46,47,50,51,56,57,59,60,60
    db 37,40,43,47,47,47,45,46,47,49,50,54,55,57,59,61,39,41,43,47,48,48,47,47,48,50,51,55,56,57,58,59
    db 42,43,44,47,49,50,49,50,50,53,53,57,58,60,60,59,47,46,46,48,51,52,53,53,53,55,56,60,61,61,61,62
    db 49,46,47,48,52,53,53,54,54,56,57,60,61,63,63,62,48,46,46,47,51,53,56,56,57,59,60,64,64,65,64,65
    db 48,45,46,46,51,53,57,57,59,61,61,65,66,66,67,65,49,45,45,46,51,53,58,59,61,63,64,67,68,70,67,68
    db 50,46,46,46,52,54,59,61,63,65,66,70,71,70,71,68,50,46,46,46,52,54,59,61,64,66,67,71,71,73,71,72
    db 52,48,47,47,53,54,61,63,66,70,71,75,75,75,74,72,53,49,48,48,53,55,61,64,67,71,72,76,77,77,75,76
    db 54,50,49,49,54,55,62,65,68,72,73,78,79,80,79,76,56,51,51,50,55,56,63,66,70,74,76,81,82,81,80,80
    db 57,52,51,50,55,56,64,66,70,75,76,82,83,85,83,80,60,54,54,52,57,58,65,68,72,77,79,85,86,86,85,84
    db 61,56,55,53,58,59,66,69,73,79,80,86,87,89,87,84,63,57,56,55,59,60,67,70,75,80,82,89,90,91,89,89
    db 64,58,57,56,60,61,68,71,75,81,83,90,91,93,91,89,64,59,58,56,60,61,68,71,75,81,83,90,91,94,94,93
    db 66,60,59,57,61,63,69,72,77,82,84,92,93,94,95,93,67,61,60,58,61,63,69,70,78,80,85,90,93,96,97,97
    db 68,62,61,59,61,64,68,71,77,79,86,88,94,96,97,98,69,63,62,59,61,65,68,72,76,80,85,88,94,95,99,99
    db 70,63,63,60,61,66,67,73,75,81,83,89,92,97,98,99,70,64,64,61,61,67,67,74,74,82,82,90,90,98,98,102
    db 32,31,31,32,33,36,40,44,51,53,65,66,79,81,87,90,31,32,32,32,33,35,39,42,49,51,62,63,75,77,83,85
    db 31,32,32,32,33,35,39,42,49,51,61,62,74,76,82,85,31,32,32,33,33,34,38,41,47,49,59,60,72,74,79,81
    db 31,32,32,33,34,35,38,41,47,49,59,60,71,73,79,81,32,32,33,34,35,36,39,42,48,50,59,60,71,72,78,80
    db 32,32,33,35,36,37,40,42,48,49,58,59,69,71,77,80,32,33,33,35,36,38,41,42,48,49,58,59,69,70,75,77
    db 33,33,34,36,38,41,44,46,52,53,62,63,72,74,78,78,34,34,34,37,39,42,45,48,53,54,63,64,73,75,80,83
    db 36,34,35,38,42,48,51,54,58,60,68,69,78,80,84,83,36,35,35,38,42,48,51,54,59,60,68,69,79,80,85,87
    db 39,37,38,40,44,50,54,58,63,65,73,74,84,85,89,88,40,38,39,41,45,51,56,59,65,67,75,76,85,87,90,93
    db 44,41,41,43,46,53,59,63,69,71,79,80,90,91,96,93,46,43,43,44,48,55,60,65,72,73,82,83,93,94,97,100
    db 48,45,45,46,50,56,62,67,74,76,85,86,96,98,103,100,52,48,48,49,52,59,65,70,78,80,90,91,101,103,105,107
    db 53,49,49,50,53,60,66,71,79,82,92,93,103,105,111,107,58,53,53,53,57,63,69,74,83,86,97,98,109,111,113,115
    db 58,54,54,54,57,63,70,75,84,87,98,99,110,112,118,115,65,60,59,58,62,68,74,79,89,92,105,106,118,119,122,123
    db 66,61,60,59,63,69,75,80,90,93,106,107,119,121,126,123,71,65,65,63,67,73,79,84,94,97,111,112,125,127,131,132
    db 74,68,67,66,69,75,81,86,97,100,113,115,128,130,134,132,79,72,72,70,73,79,85,90,101,104,118,119,133,135,141,140
    db 81,74,73,71,75,80,86,91,102,105,120,121,135,137,143,140,82,75,74,72,75,81,87,92,103,106,121,122,136,139,147,151
    db 86,78,78,75,78,84,90,95,106,109,124,125,140,142,147,151,88,81,80,77,80,86,90,98,105,112,122,127,140,144,152,155
    db 91,83,82,79,80,88,90,100,103,114,119,130,137,148,151,155,93,85,85,81,81,90,90,102,103,117,117,134,134,151,152,160
    db 32,31,32,37,40,48,49,49,51,52,57,58,63,64,67,67,31,31,33,38,41,47,47,47,49,50,54,55,60,61,63,64
    db 31,31,33,38,41,47,47,47,49,49,54,54,59,60,63,64,30,32,33,40,42,46,45,45,47,48,52,52,57,58,60,61
    db 31,33,35,41,43,46,46,45,47,48,51,52,57,57,60,61,33,36,37,43,44,47,46,46,47,47,51,52,56,57,59,60
    db 35,38,39,45,46,47,46,45,47,47,50,51,55,56,58,60,37,40,41,47,47,47,46,45,46,47,50,50,54,55,57,58
    db 41,42,43,47,48,49,49,48,49,50,52,53,57,57,59,58,42,43,43,47,48,50,49,49,50,50,53,54,57,58,60,61
    db 49,46,47,48,50,53,53,53,54,54,57,57,60,61,62,61,49,46,47,48,50,53,53,54,54,55,57,57,61,61,63,64
    db 48,46,46,47,49,53,54,56,57,57,60,60,64,64,65,64,48,45,46,46,49,53,55,56,58,58,61,61,65,65,66,67
    db 49,45,45,46,48,53,56,58,61,61,64,64,67,68,69,67,49,46,46,46,49,53,57,59,62,62,65,66,69,69,70,70
    db 50,46,46,46,49,54,57,59,63,64,67,67,71,71,73,71,51,47,47,47,49,54,58,61,64,66,69,70,73,74,74,74
    db 52,48,48,47,50,54,58,61,65,66,71,71,75,75,77,74,54,50,49,48,51,55,59,62,67,68,73,73,77,78,78,78
    db 54,50,50,49,51,55,59,62,67,68,73,74,78,78,81,78,57,52,52,50,52,56,60,64,69,70,76,77,82,82,83,82
    db 57,52,52,51,53,57,61,64,69,71,77,77,82,83,85,82,60,54,54,52,55,58,62,65,71,72,79,79,85,86,87,86
    db 61,56,55,53,56,59,63,66,72,73,80,81,86,87,88,86,63,57,57,55,57,60,64,67,73,75,82,82,89,90,92,90
    db 64,58,58,55,58,61,65,68,73,75,82,83,89,90,92,90,64,59,58,56,58,61,65,68,74,75,83,83,90,91,94,95
    db 66,60,59,57,59,62,66,69,75,76,84,85,91,92,94,95,67,61,60,58,59,63,66,70,74,77,82,85,91,93,96,96
    db 68,62,61,58,59,64,65,71,72,78,81,86,89,94,95,96,68,62,62,59,59,65,65,71,71,79,79,87,87,95,95,98
    db 32,31,31,32,32,36,36,44,44,53,53,65,65,79,79,87,31,32,32,32,32,35,35,42,42,51,51,62,62,75,75,82
    db 31,32,32,32,32,35,35,42,42,51,51,62,62,75,75,82,31,32,32,33,33,34,34,41,41,49,49,59,59,72,72,78
    db 31,32,32,33,33,34,34,41,41,49,49,59,59,72,72,78,32,32,32,34,34,36,36,42,42,50,50,59,59,71,71,77
    db 32,32,32,34,34,36,36,42,42,50,50,59,59,71,71,77,32,33,33,35,35,38,38,42,42,49,49,58,58,69,69,75
    db 32,33,33,35,35,38,38,42,42,49,49,58,58,69,69,75,34,34,34,37,37,42,42,48,48,54,54,63,63,73,73,79
    db 34,34,34,37,37,42,42,48,48,54,54,63,63,73,73,79,36,34,34,38,38,48,48,54,54,60,60,68,68,78,78,84
    db 36,34,34,38,38,48,48,54,54,60,60,68,68,78,78,84,39,37,37,40,40,50,50,58,58,65,65,73,73,84,84,89
    db 39,37,37,40,40,50,50,58,58,65,65,73,73,84,84,89,44,41,41,43,43,53,53,63,63,71,71,79,79,90,90,95
    db 44,41,41,43,43,53,53,63,63,71,71,79,79,90,90,95,48,45,45,46,46,56,56,67,67,76,76,85,85,96,96,102
    db 48,45,45,46,46,56,56,67,67,76,76,85,85,96,96,102,53,49,49,50,50,60,60,71,71,82,82,92,92,103,103,109
    db 53,49,49,50,50,60,60,71,71,82,82,92,92,103,103,109,58,54,54,54,54,63,63,75,75,87,87,98,98,110,110,116
    db 58,54,54,54,54,63,63,75,75,87,87,98,98,110,110,116,65,60,60,58,58,68,68,79,79,92,92,105,105,118,118,124
    db 65,60,60,58,58,68,68,79,79,92,92,105,105,118,118,124,71,65,65,63,63,73,73,84,84,97,97,111,111,125,125,132
    db 71,65,65,63,63,73,73,84,84,97,97,111,111,125,125,132,79,72,72,70,70,79,79,90,90,104,104,118,118,133,133,141
    db 79,72,72,70,70,79,79,90,90,104,104,118,118,133,133,141,82,75,75,72,72,81,81,92,92,106,106,121,121,136,136,144
    db 82,75,75,72,72,81,81,92,92,106,106,121,121,136,136,144,87,79,79,76,76,84,84,96,96,109,109,124,124,141,141,149
    db 32,31,31,37,37,48,48,49,49,52,52,57,57,63,63,66,31,31,31,38,38,47,47,47,47,50,50,54,54,60,60,63
    db 31,31,31,38,38,47,47,47,47,50,50,54,54,60,60,63,30,32,32,40,40,46,46,45,45,48,48,52,52,57,57,60
    db 30,32,32,40,40,46,46,45,45,48,48,52,52,57,57,60,33,36,36,43,43,47,47,46,46,47,47,51,51,56,56,59
    db 33,36,36,43,43,47,47,46,46,47,47,51,51,56,56,59,37,40,40,47,47,47,47,45,45,47,47,50,50,54,54,57
    db 37,40,40,47,47,47,47,45,45,47,47,50,50,54,54,57,42,43,43,47,47,50,50,49,49,50,50,53,53,57,57,60
    db 42,43,43,47,47,50,50,49,49,50,50,53,53,57,57,60,49,46,46,48,48,53,53,53,53,54,54,57,57,60,60,62
    db 49,46,46,48,48,53,53,53,53,54,54,57,57,60,60,62,48,46,46,47,47,53,53,56,56,57,57,60,60,64,64,66
    db 48,46,46,47,47,53,53,56,56,57,57,60,60,64,64,66,49,45,45,46,46,53,53,58,58,61,61,64,64,67,67,69
    db 49,45,45,46,46,53,53,58,58,61,61,64,64,67,67,69,50,46,46,46,46,54,54,59,59,64,64,67,67,71,71,73
    db 50,46,46,46,46,54,54,59,59,64,64,67,67,71,71,73,52,48,48,47,47,54,54,61,61,66,66,71,71,75,75,77
    db 52,48,48,47,47,54,54,61,61,66,66,71,71,75,75,77,54,50,50,49,49,55,55,62,62,68,68,73,73,78,78,80
    db 54,50,50,49,49,55,55,62,62,68,68,73,73,78,78,80,57,52,52,50,50,56,56,64,64,70,70,76,76,82,82,84
    db 57,52,52,50,50,56,56,64,64,70,70,76,76,82,82,84,60,54,54,52,52,58,58,65,65,72,72,79,79,85,85,88
    db 60,54,54,52,52,58,58,65,65,72,72,79,79,85,85,88,63,57,57,55,55,60,60,67,67,75,75,82,82,89,89,92
    db 63,57,57,55,55,60,60,67,67,75,75,82,82,89,89,92,64,59,59,56,56,61,61,68,68,75,75,83,83,90,90,93
    db 64,59,59,56,56,61,61,68,68,75,75,83,83,90,90,93,66,60,60,57,57,63,63,69,69,77,77,84,84,92,92,95
    db 32,31,31,32,32,34,36,38,44,44,53,53,62,65,73,79,31,32,32,32,32,34,35,37,42,43,51,51,60,62,70,75
    db 31,32,32,32,32,34,35,37,42,43,51,51,59,62,69,75,31,32,32,32,32,33,35,36,41,42,50,50,58,60,67,73
    db 31,32,32,32,33,33,34,36,41,41,49,49,57,59,66,72,31,32,32,33,33,34,35,37,41,42,49,49,57,59,66,71
    db 32,32,32,33,34,35,36,38,42,43,50,50,57,59,65,71,32,32,32,34,34,35,37,38,42,43,49,49,56,59,65,70
    db 32,32,33,34,35,37,38,39,42,43,49,49,56,58,64,69,32,33,33,34,35,37,39,40,43,44,50,50,56,58,64,69
    db 34,34,34,36,37,39,42,44,48,48,54,54,61,63,69,73,34,34,34,36,37,39,42,44,48,48,54,54,61,63,69,73
    db 35,34,34,37,38,42,47,48,52,53,59,59,65,67,73,77,36,35,34,37,38,43,48,49,54,54,60,60,66,68,74,78
    db 38,36,36,38,40,44,49,51,56,57,63,63,69,71,77,81,39,38,37,40,40,45,50,52,58,58,65,65,71,73,79,84
    db 41,39,39,41,41,46,51,54,60,60,67,67,74,76,81,86,44,41,41,42,43,48,53,56,63,64,71,71,78,79,85,90
    db 44,42,42,43,43,48,54,56,64,64,72,72,79,81,86,91,48,45,45,46,46,51,56,59,67,67,76,76,83,85,91,96
    db 48,45,45,46,46,51,56,59,67,67,76,76,83,85,91,96,53,49,49,49,49,54,59,62,71,71,81,81,89,91,98,103
    db 53,50,49,50,50,54,60,63,71,72,82,82,90,92,99,103,57,53,52,52,52,57,62,65,74,75,85,85,94,96,103,108
    db 58,54,54,54,54,58,63,67,75,76,87,87,95,98,105,110,61,57,57,56,56,60,66,69,77,78,89,89,98,101,108,114
    db 65,60,60,59,58,63,68,71,79,80,92,92,102,105,112,118,67,62,61,60,60,64,69,72,81,82,94,94,103,106,114,120
    db 71,66,65,64,63,68,73,76,84,85,97,97,108,111,119,125,72,66,66,64,64,68,73,76,85,86,98,98,108,111,119,125
    db 79,73,72,71,70,74,79,82,90,91,104,104,115,118,127,133,79,73,72,71,70,74,79,82,90,91,104,104,115,118,127,133
    db 32,31,31,35,37,42,48,48,49,49,52,52,56,57,61,63,31,31,31,36,38,42,47,47,47,47,50,50,54,54,58,60
    db 31,31,31,36,38,42,47,47,47,47,50,50,53,54,57,60,30,32,32,37,39,42,46,46,46,46,48,48,52,52,56,58
    db 30,32,32,37,40,42,46,46,45,45,48,48,51,52,55,57,32,33,34,39,41,44,46,46,45,45,48,48,51,51,54,57
    db 33,35,36,40,43,45,47,46,46,46,47,47,50,51,54,56,34,37,37,42,44,45,47,47,45,46,47,47,50,51,53,55
    db 37,40,40,45,47,47,47,47,45,46,47,47,49,50,52,54,37,40,40,45,47,47,48,47,46,46,47,47,49,50,53,55
    db 42,43,43,46,47,48,50,50,49,49,50,50,53,53,56,57,42,43,43,46,47,48,50,50,49,49,50,50,53,53,56,57
    db 47,46,46,47,48,50,52,52,53,53,53,53,55,56,58,60,49,47,46,47,48,50,53,53,53,54,54,54,56,57,59,60
    db 48,46,46,47,47,50,53,53,55,55,56,56,58,58,61,62,48,46,46,46,47,50,53,54,56,56,57,57,59,60,62,64
    db 48,46,45,46,46,49,53,54,57,57,59,59,61,61,63,65,49,45,45,45,46,49,53,55,58,59,61,61,63,64,66,67
    db 49,46,45,46,46,49,53,55,58,59,62,62,64,64,66,68,50,47,46,46,46,50,54,55,59,60,64,64,66,67,69,71
    db 50,47,46,46,46,50,54,55,59,60,64,64,66,67,69,71,52,48,48,47,47,50,54,56,61,61,66,66,69,70,72,74
    db 52,48,48,47,47,50,54,56,61,61,66,66,70,71,73,75,53,50,49,48,48,51,55,57,62,62,68,68,71,72,75,77
    db 54,50,50,49,49,52,55,57,62,63,68,68,72,73,76,78,55,51,51,50,49,52,56,58,63,63,69,69,74,75,78,80
    db 57,52,52,51,50,53,56,58,64,64,70,70,75,76,79,82,58,53,53,51,51,54,57,59,64,65,71,71,76,77,80,83
    db 60,55,54,53,52,55,58,60,65,66,72,72,77,79,82,85,60,55,55,53,53,55,59,60,65,66,73,73,78,79,83,85
    db 63,58,57,56,55,58,60,62,67,68,75,75,80,82,86,89,63,58,57,56,55,58,60,62,67,68,75,75,80,82,86,89
    db 32,31,31,31,32,32,35,36,39,44,44,51,53,58,65,65,31,32,32,32,32,32,35,35,38,42,42,49,52,56,63,63
    db 31,32,32,32,32,32,35,35,38,42,42,49,51,55,62,62,31,32,32,32,32,32,34,35,37,41,41,48,50,54,61,61
    db 31,32,32,32,33,33,34,34,37,41,41,47,49,53,59,59,31,32,32,32,33,33,34,34,37,41,41,47,49,53,59,59
    db 31,32,32,33,34,34,35,36,38,42,42,48,49,53,59,59,32,32,32,33,34,34,36,36,38,42,42,48,50,53,59,59
    db 32,32,32,33,34,34,36,37,39,42,42,48,49,53,58,58,32,32,33,34,35,35,37,38,40,42,42,48,49,52,58,58
    db 32,32,33,34,35,35,37,38,40,42,42,48,49,52,58,58,33,33,33,35,36,36,40,41,43,46,46,52,53,56,62,62
    db 34,34,34,35,37,37,41,42,44,48,48,53,54,57,63,63,34,34,34,35,37,37,43,44,46,50,50,55,56,59,65,65
    db 36,35,34,36,38,38,46,48,50,54,54,58,60,63,68,68,36,35,34,36,38,38,46,48,50,54,54,58,60,63,68,68
    db 38,37,37,38,40,40,47,50,52,57,57,62,64,67,72,72,39,38,37,39,40,40,48,50,53,58,58,63,65,68,73,73
    db 41,39,39,40,41,41,49,51,54,60,60,66,67,70,76,76,44,41,41,42,43,43,51,53,57,63,63,69,71,74,79,79
    db 44,41,41,42,43,43,51,53,57,63,63,69,71,74,79,79,47,44,44,44,45,45,53,56,59,66,66,73,75,78,84,84
    db 48,45,45,45,46,46,54,56,60,67,67,74,76,79,85,85,50,47,46,47,47,47,55,58,61,68,68,76,78,82,88,88
    db 53,50,49,50,50,50,57,60,64,71,71,79,82,86,92,92,53,50,49,50,50,50,57,60,64,71,71,79,82,86,92,92
    db 57,54,53,53,53,53,60,63,67,74,74,83,86,90,97,97,58,55,54,54,54,54,61,63,68,75,75,84,87,91,98,98
    db 61,57,56,56,56,56,63,65,69,77,77,86,89,93,100,100,65,61,60,59,58,58,66,68,72,79,79,89,92,97,105,105
    db 65,61,60,59,58,58,66,68,72,79,79,89,92,97,105,105,70,65,64,63,62,62,70,72,76,83,83,93,96,101,109,109
    db 32,31,31,33,37,37,45,48,48,49,49,51,52,54,57,57,31,31,31,34,38,38,45,47,47,47,47,50,50,52,55,55
    db 31,31,31,34,38,38,45,47,47,47,47,49,50,51,54,54,31,31,32,34,39,39,45,46,46,46,46,48,49,51,53,53
    db 30,32,32,35,40,40,44,46,45,45,45,47,48,49,52,52,30,32,32,35,40,40,44,46,45,45,45,47,48,49,52,52
    db 33,34,35,37,42,42,46,47,46,45,45,47,47,49,51,51,33,35,36,38,43,43,46,47,46,46,46,47,47,49,51,51
    db 35,37,37,40,44,44,46,47,46,45,45,47,47,48,51,51,37,39,40,43,47,47,47,47,47,45,45,46,47,48,50,50
    db 37,39,40,43,47,47,47,47,47,45,45,46,47,48,50,50,41,42,42,44,47,47,49,49,49,48,48,49,50,51,52,52
    db 42,42,43,44,47,47,49,50,50,49,49,50,50,51,53,53,44,44,44,45,47,47,50,51,51,51,51,52,52,53,54,54
    db 49,47,46,47,48,48,52,53,53,53,53,54,54,55,57,57,49,47,46,47,48,48,52,53,53,53,53,54,54,55,57,57
    db 48,46,46,46,47,47,51,53,54,55,55,56,57,58,59,59,48,46,46,46,47,47,51,53,54,56,56,57,57,58,60,60
    db 48,46,45,46,46,46,51,53,54,57,57,58,59,60,61,61,49,46,45,45,46,46,51,53,55,58,58,61,61,62,64,64
    db 49,46,45,45,46,46,51,53,55,58,58,61,61,62,64,64,50,47,46,46,46,46,52,54,56,59,59,62,63,64,66,66
    db 50,47,46,46,46,46,52,54,56,59,59,63,64,65,67,67,51,48,47,47,47,47,52,54,56,60,60,64,65,66,68,68
    db 52,48,48,47,47,47,53,54,57,61,61,65,66,68,71,71,52,48,48,47,47,47,53,54,57,61,61,65,66,68,71,71
    db 54,50,49,49,48,48,54,55,58,62,62,67,68,70,73,73,54,51,50,49,49,49,54,55,58,62,62,67,68,70,73,73
    db 55,51,51,50,49,49,54,56,58,63,63,68,69,71,74,74,57,53,52,51,50,50,55,56,59,64,64,69,70,73,76,76
    db 57,53,52,51,50,50,55,56,59,64,64,69,70,73,76,76,59,55,54,53,52,52,57,58,61,65,65,70,72,74,78,78
    db 32,31,31,31,32,32,32,35,36,38,44,44,47,53,53,59,31,32,32,32,32,32,33,35,35,37,43,43,46,52,52,57
    db 31,32,32,32,32,32,33,35,35,37,42,42,45,51,51,56,31,32,32,32,32,32,33,35,35,37,42,42,45,51,51,56
    db 31,32,32,32,32,32,33,34,35,36,41,41,44,49,49,54,31,32,32,32,32,33,33,34,34,36,41,41,44,49,49,54
    db 31,32,32,32,33,33,33,35,35,36,41,41,44,49,49,54,32,32,32,32,33,34,34,36,36,38,42,42,45,49,49,54
    db 32,32,32,33,34,34,34,36,36,38,42,42,45,50,50,54,32,32,32,33,34,34,35,37,37,38,42,42,45,49,49,54
    db 32,32,33,33,35,35,36,38,38,39,42,42,45,49,49,53,32,32,33,33,35,35,36,38,38,39,42,42,45,49,49,53
    db 32,33,33,33,35,36,36,39,40,41,44,44,47,51,51,55,34,34,34,34,36,37,38,42,42,44,48,48,50,54,54,58
    db 34,34,34,34,36,37,38,42,42,44,48,48,50,54,54,58,35,34,34,34,37,37,39,44,45,46,50,50,53,57,57,61
    db 36,35,34,35,37,38,40,47,48,49,54,54,56,60,60,64,36,35,34,35,37,38,40,47,48,49,54,54,56,60,60,64
    db 38,37,36,37,39,40,41,48,49,51,56,56,58,63,63,67,39,38,37,38,40,40,42,49,50,52,58,58,60,65,65,69
    db 39,38,37,38,40,40,42,49,50,52,58,58,60,65,65,69,42,40,40,40,42,42,44,51,52,55,61,61,64,69,69,73
    db 44,42,41,41,42,43,45,52,53,56,63,63,66,71,71,75,44,42,41,41,43,43,45,52,54,56,63,63,66,72,72,76
    db 47,45,44,44,45,45,47,54,56,58,66,66,69,75,75,79,48,46,45,45,46,46,48,55,56,59,67,67,70,76,76,80
    db 49,47,46,46,47,47,48,56,57,60,67,67,71,77,77,81,53,50,49,49,49,49,51,58,59,62,71,71,74,81,81,86
    db 53,51,49,49,50,50,51,59,60,63,71,71,75,82,82,87,55,52,51,51,51,51,53,60,61,64,72,72,76,83,83,88
    db 58,55,54,54,54,54,55,62,63,67,75,75,79,87,87,92,58,55,54,54,54,54,55,62,63,67,75,75,79,87,87,92
    db 32,31,31,31,35,37,38,47,48,48,49,49,50,52,52,54,31,31,31,32,36,38,39,46,47,47,48,48,49,50,50,53
    db 31,31,31,32,37,38,40,46,47,47,47,47,48,50,50,52,31,31,31,32,37,38,40,46,47,47,47,47,48,50,50,52
    db 30,31,32,32,38,39,40,45,46,46,45,45,46,48,48,50,30,31,32,33,38,40,41,45,46,46,45,45,46,48,48,50
    db 31,32,33,33,38,40,41,45,46,46,45,45,46,48,48,50,33,35,35,36,41,43,43,46,47,46,45,45,46,47,47,49
    db 33,35,36,36,41,43,44,46,47,46,46,46,46,47,47,49,34,36,37,37,42,44,45,47,47,47,45,45,46,47,47,49
    db 37,39,40,41,45,47,47,47,47,47,45,45,46,47,47,48,37,39,40,41,45,47,47,47,47,47,45,45,46,47,47,48
    db 39,40,41,42,46,47,47,48,48,48,47,47,47,48,48,50,42,42,43,43,46,47,48,50,50,50,49,49,50,50,50,52
    db 42,42,43,43,46,47,48,50,50,50,49,49,50,50,50,52,45,45,44,45,47,47,48,51,51,51,51,51,52,52,52,54
    db 49,47,46,47,48,48,49,52,53,53,53,53,54,54,54,55,49,47,46,47,48,48,49,52,53,53,53,53,54,54,54,55
    db 48,47,46,46,47,47,48,52,53,53,55,55,55,56,56,57,48,46,46,46,46,47,48,52,53,54,56,56,56,57,57,59
    db 48,46,46,46,46,47,48,52,53,54,56,56,56,57,57,59,49,46,45,45,46,46,47,52,53,54,57,57,58,60,60,61
    db 49,46,45,45,45,46,47,52,53,55,58,58,59,61,61,62,49,46,45,45,46,46,47,52,53,55,58,58,60,61,61,63
    db 50,47,46,46,46,46,48,53,54,55,59,59,61,63,63,65,50,48,46,46,46,46,48,53,54,55,59,59,61,64,64,65
    db 51,48,47,47,47,47,48,53,54,55,60,60,61,64,64,66,52,49,48,48,47,47,48,53,54,56,61,61,63,66,66,68
    db 52,49,48,48,47,47,48,53,54,56,61,61,63,66,66,68,53,50,48,48,48,48,49,54,54,56,61,61,63,67,67,69
    db 54,51,50,50,49,49,50,55,55,57,62,62,65,68,68,71,54,51,50,50,49,49,50,55,55,57,62,62,65,68,68,71
    db 32,31,31,31,31,32,32,32,35,36,36,40,44,44,47,53,31,31,32,32,32,32,32,33,35,35,35,39,43,43,46,52
    db 31,32,32,32,32,32,32,33,35,35,35,39,42,42,45,51,31,32,32,32,32,32,32,33,35,35,35,39,42,42,45,51
    db 31,32,32,32,32,32,32,33,34,35,35,39,41,41,45,50,31,32,32,32,32,33,33,33,34,34,34,38,41,41,44,49
    db 31,32,32,32,32,33,33,33,34,34,34,38,41,41,44,49,31,32,32,32,32,33,33,33,34,35,35,38,41,41,44,49
    db 31,32,32,32,33,34,34,34,35,36,36,39,42,42,44,49,32,32,32,32,33,34,34,34,36,36,36,39,42,42,45,50
    db 32,32,32,32,33,34,34,34,36,36,36,39,42,42,45,50,32,32,32,32,33,35,35,35,37,37,37,40,42,42,45,49
    db 32,32,33,33,34,35,35,36,37,38,38,41,42,42,45,49,32,32,33,33,34,35,35,36,37,38,38,41,42,42,45,49
    db 32,33,33,33,34,36,36,36,39,40,40,42,44,44,47,51,34,34,34,34,35,37,37,38,41,42,42,45,48,48,50,54
    db 34,34,34,34,35,37,37,38,41,42,42,45,48,48,50,54,34,34,34,34,35,37,37,38,42,43,43,46,49,49,51,55
    db 35,35,34,34,36,38,38,39,45,47,47,50,52,52,55,59,36,35,34,34,36,38,38,40,46,48,48,51,54,54,56,60
    db 36,35,34,34,36,38,38,40,46,48,48,51,54,54,56,60,38,37,36,36,37,40,40,41,47,49,49,53,56,56,58,63
    db 39,38,37,37,39,40,40,42,48,50,50,54,58,58,60,65,39,38,37,37,39,40,40,42,48,50,50,54,58,58,60,65
    db 41,40,39,39,40,41,41,43,49,51,51,56,60,60,62,67,44,42,41,41,42,43,43,45,51,53,53,59,63,63,66,71
    db 44,42,41,41,42,43,43,45,51,53,53,59,63,63,66,71,44,43,42,42,42,43,43,45,51,54,54,59,64,64,67,72
    db 47,45,44,44,44,45,45,47,53,56,56,61,66,66,69,75,48,46,45,45,45,46,46,48,54,56,56,62,67,67,70,76
    db 48,46,45,45,45,46,46,48,54,56,56,62,67,67,70,76,51,49,47,47,48,48,48,50,56,58,58,64,69,69,73,79
    db 32,31,31,31,33,37,37,38,45,48,48,49,49,49,50,52,31,31,31,31,33,38,38,39,45,47,47,48,48,48,49,51
    db 31,31,31,31,34,38,38,40,45,47,47,47,47,47,48,50,31,31,31,31,34,38,38,40,45,47,47,47,47,47,48,50
    db 31,31,32,32,34,39,39,40,45,46,46,46,46,46,47,49,30,31,32,32,35,40,40,41,44,46,46,45,45,45,46,48
    db 30,31,32,32,35,40,40,41,44,46,46,45,45,45,46,48,31,32,33,33,35,40,40,41,45,46,46,45,45,45,46,48
    db 33,34,35,35,37,42,42,43,46,47,47,46,45,45,46,47,33,35,36,36,38,43,43,44,46,47,47,46,46,46,46,47
    db 33,35,36,36,38,43,43,44,46,47,47,46,46,46,46,47,35,37,38,38,41,45,45,46,47,47,47,46,45,45,46,47
    db 37,39,40,40,43,47,47,47,47,47,47,46,45,45,46,47,37,39,40,40,43,47,47,47,47,47,47,46,45,45,46,47
    db 39,40,41,41,43,47,47,47,48,48,48,47,47,47,47,48,42,42,43,43,44,47,47,48,49,50,50,49,49,49,50,50
    db 42,42,43,43,44,47,47,48,49,50,50,49,49,49,50,50,43,43,43,43,45,47,47,48,50,50,50,50,50,50,50,51
    db 47,46,46,46,46,48,48,48,51,52,52,52,53,53,53,53,49,47,46,46,47,48,48,49,52,53,53,53,53,53,54,54
    db 49,47,46,46,47,48,48,49,52,53,53,53,53,53,54,54,48,47,46,46,46,47,47,48,52,53,53,54,55,55,55,56
    db 48,47,46,46,46,47,47,48,51,53,53,54,56,56,56,57,48,47,46,46,46,47,47,48,51,53,53,54,56,56,56,57
    db 48,47,45,45,46,46,46,47,51,53,53,55,57,57,57,59,49,46,45,45,45,46,46,47,51,53,53,56,58,58,59,61
    db 49,46,45,45,45,46,46,47,51,53,53,56,58,58,59,61,49,47,45,45,45,46,46,47,52,53,53,56,58,58,60,62
    db 50,48,46,46,46,46,46,48,52,54,54,57,59,59,61,63,50,48,46,46,46,46,46,48,52,54,54,57,59,59,61,64
    db 50,48,46,46,46,46,46,48,52,54,54,57,59,59,61,64,51,49,47,47,47,47,47,48,52,54,54,58,60,60,62,65
    db 32,31,31,31,31,32,32,32,32,34,36,36,36,39,44,44,31,31,31,31,31,32,32,32,32,34,35,35,35,39,43,43
    db 31,32,32,32,32,32,32,32,32,34,35,35,35,38,42,42,31,32,32,32,32,32,32,32,32,34,35,35,35,38,42,42
    db 31,32,32,32,32,32,32,32,32,34,35,35,35,38,42,42,31,32,32,32,32,32,32,32,32,34,35,35,35,38,41,41
    db 31,32,32,32,32,32,33,33,33,33,34,34,34,37,41,41,31,32,32,32,32,32,33,33,33,33,34,34,34,37,41,41
    db 31,32,32,32,32,32,33,33,33,33,34,34,34,37,41,41,31,32,32,32,32,33,33,33,33,34,35,35,35,38,41,41
    db 32,32,32,32,32,33,34,34,34,35,36,36,36,39,42,42,32,32,32,32,32,33,34,34,34,35,36,36,36,39,42,42
    db 32,32,32,32,32,33,34,34,34,35,36,36,36,39,42,42,32,32,32,32,32,33,34,34,34,36,37,37,37,40,42,42
    db 32,32,33,33,33,34,35,35,35,37,38,38,38,40,42,42,32,32,33,33,33,34,35,35,35,37,38,38,38,40,42,42
    db 32,32,33,33,33,34,35,35,35,37,38,38,38,40,42,42,33,33,33,33,33,34,36,36,36,38,40,40,40,42,45,45
    db 34,34,34,34,34,35,37,37,37,39,42,42,42,45,48,48,34,34,34,34,34,35,37,37,37,39,42,42,42,45,48,48
    db 34,34,34,34,34,35,37,37,37,39,42,42,42,45,48,48,35,34,34,34,34,36,37,37,37,41,45,45,45,47,50,50
    db 36,35,34,34,34,36,38,38,38,43,48,48,48,51,54,54,36,35,34,34,34,36,38,38,38,43,48,48,48,51,54,54
    db 36,35,34,34,34,36,38,38,38,43,48,48,48,51,54,54,37,37,36,36,36,38,39,39,39,44,49,49,49,52,56,56
    db 39,38,37,37,37,39,40,40,40,45,50,50,50,54,58,58,39,38,37,37,37,39,40,40,40,45,50,50,50,54,58,58
    db 39,38,37,37,37,39,40,40,40,45,50,50,50,54,58,58,41,40,39,39,39,40,42,42,42,46,52,52,52,56,60,60
    db 44,42,41,41,41,42,43,43,43,48,53,53,53,58,63,63,44,42,41,41,41,42,43,43,43,48,53,53,53,58,63,63
    db 32,31,31,31,31,33,37,37,37,42,48,48,48,48,49,49,31,31,31,31,31,34,37,37,37,42,47,47,47,48,48,48
    db 31,31,31,31,31,34,38,38,38,42,47,47,47,47,47,47,31,31,31,31,31,34,38,38,38,42,47,47,47,47,47,47
    db 31,31,31,31,31,34,38,38,38,42,47,47,47,47,47,47,31,31,32,32,32,35,39,39,39,42,46,46,46,46,46,46
    db 30,31,32,32,32,35,40,40,40,42,46,46,46,45,45,45,30,31,32,32,32,35,40,40,40,42,46,46,46,45,45,45
    db 30,31,32,32,32,35,40,40,40,42,46,46,46,45,45,45,32,33,34,34,34,37,41,41,41,44,46,46,46,46,45,45
    db 33,34,36,36,36,39,43,43,43,45,47,47,47,46,46,46,33,34,36,36,36,39,43,43,43,45,47,47,47,46,46,46
    db 33,34,36,36,36,39,43,43,43,45,47,47,47,46,46,46,35,36,38,38,38,41,45,45,45,46,47,47,47,46,45,45
    db 37,38,40,40,40,43,47,47,47,47,47,47,47,46,45,45,37,38,40,40,40,43,47,47,47,47,47,47,47,46,45,45
    db 37,38,40,40,40,43,47,47,47,47,47,47,47,46,45,45,39,40,41,41,41,44,47,47,47,48,49,49,49,48,47,47
    db 42,42,43,43,43,45,47,47,47,48,50,50,50,50,49,49,42,42,43,43,43,45,47,47,47,48,50,50,50,50,49,49
    db 42,42,43,43,43,45,47,47,47,48,50,50,50,50,49,49,45,45,44,44,44,46,47,47,47,49,51,51,51,51,51,51
    db 49,48,46,46,46,47,48,48,48,50,53,53,53,53,53,53,49,48,46,46,46,47,48,48,48,50,53,53,53,53,53,53
    db 49,48,46,46,46,47,48,48,48,50,53,53,53,53,53,53,48,47,46,46,46,47,47,47,47,50,53,53,53,54,54,54
    db 48,47,46,46,46,46,47,47,47,50,53,53,53,54,56,56,48,47,46,46,46,46,47,47,47,50,53,53,53,54,56,56
    db 48,47,46,46,46,46,47,47,47,50,53,53,53,54,56,56,48,47,45,45,45,46,46,46,46,49,53,53,53,55,57,57
    db 49,47,45,45,45,45,46,46,46,49,53,53,53,56,58,58,49,47,45,45,45,45,46,46,46,49,53,53,53,56,58,58
    db 32,31,31,31,31,31,31,32,32,32,32,33,35,36,36,36,31,31,31,31,31,31,32,32,32,32,32,33,35,35,35,35
    db 31,31,32,32,32,32,32,32,32,32,32,33,35,35,35,35,31,32,32,32,32,32,32,32,32,32,32,33,35,35,35,35
    db 31,32,32,32,32,32,32,32,32,32,32,33,35,35,35,35,31,32,32,32,32,32,32,32,32,32,32,33,35,35,35,35
    db 31,32,32,32,32,32,32,32,32,32,32,33,34,35,35,35,31,32,32,32,32,32,32,32,32,32,32,33,34,35,35,35
    db 31,32,32,32,32,32,32,32,33,33,33,33,34,34,34,34,31,32,32,32,32,32,32,32,33,33,33,33,34,34,34,34
    db 31,32,32,32,32,32,32,32,33,33,33,33,34,34,34,34,31,32,32,32,32,32,33,33,33,33,33,34,35,35,35,35
    db 31,32,32,32,32,32,33,33,34,34,34,34,35,36,36,36,32,32,32,32,32,32,33,34,34,34,34,35,36,36,36,36
    db 32,32,32,32,32,32,33,34,34,34,34,35,36,36,36,36,32,32,32,32,32,32,33,34,34,34,34,35,36,36,36,36
    db 32,32,32,32,32,32,33,34,34,34,34,35,36,37,37,37,32,32,32,33,33,33,33,34,35,35,35,36,37,38,38,38
    db 32,32,32,33,33,33,34,35,35,35,35,36,37,38,38,38,32,32,32,33,33,33,34,35,35,35,35,36,37,38,38,38
    db 32,32,32,33,33,33,34,35,35,35,35,36,37,38,38,38,32,33,33,33,33,33,34,35,36,36,36,37,39,40,40,40
    db 33,33,33,33,33,33,35,36,36,36,36,38,40,41,41,41,34,34,34,34,34,34,35,36,37,37,37,39,41,42,42,42
    db 34,34,34,34,34,34,35,36,37,37,37,39,41,42,42,42,34,34,34,34,34,34,35,36,37,37,37,39,41,42,42,42
    db 34,34,34,34,34,34,35,37,37,37,37,40,43,44,44,44,35,35,34,34,34,34,36,37,38,38,38,41,45,47,47,47
    db 36,35,35,34,34,34,36,37,38,38,38,42,46,48,48,48,36,35,35,34,34,34,36,37,38,38,38,42,46,48,48,48
    db 36,35,35,34,34,34,36,37,38,38,38,42,46,48,48,48,37,36,36,36,36,36,37,38,39,39,39,42,46,49,49,49
    db 32,31,31,31,31,31,33,35,37,37,37,40,45,48,48,48,31,31,31,31,31,31,33,36,37,37,37,41,45,48,48,48
    db 31,31,31,31,31,31,34,36,38,38,38,41,45,47,47,47,31,31,31,31,31,31,34,37,38,38,38,41,45,47,47,47
    db 31,31,31,31,31,31,34,37,38,38,38,41,45,47,47,47,31,31,31,31,31,31,34,37,38,38,38,41,45,47,47,47
    db 31,31,31,32,32,32,34,37,39,39,39,41,45,46,46,46,30,31,31,32,32,32,34,38,39,39,39,42,44,46,46,46
    db 30,31,32,32,32,32,35,38,40,40,40,42,44,46,46,46,30,31,32,32,32,32,35,38,40,40,40,42,44,46,46,46
    db 30,31,32,32,32,32,35,38,40,40,40,42,44,46,46,46,31,32,33,33,33,33,36,39,41,41,41,43,45,46,46,46
    db 33,34,34,35,35,35,37,40,42,42,42,44,46,47,47,47,33,34,35,36,36,36,38,41,43,43,43,44,46,47,47,47
    db 33,34,35,36,36,36,38,41,43,43,43,44,46,47,47,47,33,34,35,36,36,36,38,41,43,43,43,44,46,47,47,47
    db 35,36,37,37,37,37,40,43,44,44,44,45,46,47,47,47,36,37,38,39,39,39,42,44,46,46,46,47,47,47,47,47
    db 37,38,39,40,40,40,43,45,47,47,47,47,47,47,47,47,37,38,39,40,40,40,43,45,47,47,47,47,47,47,47,47
    db 37,38,39,40,40,40,43,45,47,47,47,47,47,47,47,47,39,39,40,41,41,41,43,46,47,47,47,48,48,48,48,48
    db 41,41,42,42,42,42,44,46,47,47,47,48,49,49,49,49,42,42,42,43,43,43,44,46,47,47,47,48,49,50,50,50
    db 42,42,42,43,43,43,44,46,47,47,47,48,49,50,50,50,42,42,42,43,43,43,44,46,47,47,47,48,49,50,50,50
    db 44,44,44,44,44,44,45,47,47,47,47,49,50,51,51,51,47,46,46,46,46,46,46,47,48,48,48,49,51,52,52,52
    db 49,48,47,46,46,46,47,48,48,48,48,50,52,53,53,53,49,48,47,46,46,46,47,48,48,48,48,50,52,53,53,53
    db 49,48,47,46,46,46,47,48,48,48,48,50,52,53,53,53,49,48,47,46,46,46,47,47,47,47,47,49,52,53,53,53
    db 32,31,31,31,31,31,31,31,31,32,32,32,32,32,32,34,31,31,31,31,31,31,31,31,32,32,32,32,32,32,33,34
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,33,34,31,31,32,32,32,32,32,32,32,32,32,32,32,32,33,34
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,33,34,31,31,32,32,32,32,32,32,32,32,32,32,32,32,33,34
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,33,34,31,31,32,32,32,32,32,32,32,32,32,32,32,32,33,34
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,33,34,31,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33
    db 31,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,31,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33
    db 31,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,31,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33
    db 31,32,32,32,32,32,32,32,32,33,33,33,33,33,33,34,31,32,32,32,32,32,32,32,33,33,33,33,33,33,34,34
    db 31,32,32,32,32,32,32,32,33,33,34,34,34,34,34,35,32,32,32,32,32,32,32,33,33,33,34,34,34,34,34,35
    db 32,32,32,32,32,32,32,33,33,33,34,34,34,34,34,35,32,32,32,32,32,32,32,33,33,33,34,34,34,34,34,35
    db 32,32,32,32,32,32,32,33,33,33,34,34,34,34,34,35,32,32,32,32,32,32,32,33,33,34,34,34,34,34,35,35
    db 32,32,32,32,32,32,32,33,33,34,35,35,35,35,35,36,32,32,32,32,33,33,33,33,33,34,35,35,35,35,36,36
    db 32,32,32,32,33,33,33,33,34,34,35,35,35,35,36,37,32,32,32,32,33,33,33,33,34,34,35,35,35,35,36,37
    db 32,32,32,32,33,33,33,33,34,34,35,35,35,35,36,37,32,32,32,33,33,33,33,33,34,34,35,35,35,35,36,37
    db 32,33,33,33,33,33,33,33,34,35,36,36,36,36,36,38,33,33,33,33,33,33,33,34,34,35,36,36,36,36,37,38
    db 34,34,34,34,34,34,34,34,35,36,37,37,37,37,38,39,34,34,34,34,34,34,34,34,35,36,37,37,37,37,38,39
    db 32,31,31,31,31,31,31,31,33,35,37,37,37,37,38,42,31,31,31,31,31,31,31,31,33,35,37,37,37,37,39,42
    db 31,31,31,31,31,31,31,32,33,35,38,38,38,38,39,42,31,31,31,31,31,31,31,32,34,36,38,38,38,38,40,42
    db 31,31,31,31,31,31,31,32,34,36,38,38,38,38,40,42,31,31,31,31,31,31,31,32,34,36,38,38,38,38,40,42
    db 31,31,31,31,31,31,31,32,34,36,38,38,38,38,40,42,31,31,31,31,31,31,31,32,34,36,38,38,38,38,40,42
    db 31,31,31,31,32,32,32,32,34,36,39,39,39,39,40,42,30,31,31,32,32,32,32,32,34,37,39,39,39,39,40,42
    db 30,31,31,32,32,32,32,33,35,37,40,40,40,40,41,42,30,31,31,32,32,32,32,33,35,37,40,40,40,40,41,42
    db 30,31,31,32,32,32,32,33,35,37,40,40,40,40,41,42,30,31,31,32,32,32,32,33,35,37,40,40,40,40,41,42
    db 31,31,32,32,33,33,33,33,35,38,40,40,40,40,41,43,32,32,33,33,34,34,34,34,36,39,41,41,41,41,42,44
    db 33,33,34,35,35,35,35,35,37,40,42,42,42,42,43,44,33,34,35,35,36,36,36,36,38,40,43,43,43,43,44,45
    db 33,34,35,35,36,36,36,36,38,40,43,43,43,43,44,45,33,34,35,35,36,36,36,36,38,40,43,43,43,43,44,45
    db 33,34,35,35,36,36,36,36,38,40,43,43,43,43,44,45,34,35,36,37,37,37,37,37,39,42,44,44,44,44,45,45
    db 35,36,37,38,38,38,38,39,41,43,45,45,45,45,46,46,36,37,38,39,39,39,39,40,42,44,47,47,47,47,47,47
    db 37,38,39,40,40,40,40,41,43,45,47,47,47,47,47,47,37,38,39,40,40,40,40,41,43,45,47,47,47,47,47,47
    db 37,38,39,40,40,40,40,41,43,45,47,47,47,47,47,47,37,38,39,40,40,40,40,41,43,45,47,47,47,47,47,47
    db 39,39,40,41,41,41,41,42,43,45,47,47,47,47,47,48,40,41,41,42,42,42,42,42,44,45,47,47,47,47,47,48
    db 42,42,42,43,43,43,43,43,44,46,47,47,47,47,48,48,42,42,42,43,43,43,43,43,44,46,47,47,47,47,48,48
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,33
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,33,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,33
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,33,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,33
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,33,31,31,32,32,32,32,32,32,32,32,32,32,32,33,33,33
    db 31,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,31,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33
    db 31,32,32,32,32,32,32,32,32,32,32,33,33,33,33,34,32,32,32,32,32,32,32,32,32,32,32,33,33,33,34,34
    db 32,32,32,32,32,32,32,32,32,32,32,33,33,33,34,34,32,32,32,32,32,32,32,32,32,32,32,33,33,33,34,34
    db 32,32,32,32,32,32,32,32,32,32,32,33,33,33,34,34,32,32,32,32,32,32,32,32,32,32,32,33,33,33,34,34
    db 32,32,32,32,32,32,32,32,32,32,32,33,33,33,34,34,32,32,32,32,32,32,32,32,32,32,32,33,33,33,34,34
    db 32,31,31,31,31,31,31,31,31,31,31,32,33,34,35,37,31,31,31,31,31,31,31,31,31,31,31,32,33,34,35,37
    db 31,31,31,31,31,31,31,31,31,31,31,32,33,34,36,37,31,31,31,31,31,31,31,31,31,31,31,32,33,35,36,38
    db 31,31,31,31,31,31,31,31,31,31,31,32,34,35,36,38,31,31,31,31,31,31,31,31,31,31,31,33,34,35,37,38
    db 31,31,31,31,31,31,31,31,31,31,31,33,34,35,37,38,31,31,31,31,31,31,31,31,31,31,31,33,34,35,37,38
    db 31,31,31,31,31,31,31,31,31,31,31,33,34,35,37,38,31,31,31,31,31,31,31,31,31,31,31,33,34,35,37,38
    db 31,31,31,31,31,31,31,31,31,31,31,33,34,35,37,38,31,31,31,31,31,31,31,31,31,31,31,33,34,35,37,38
    db 31,31,31,31,31,32,32,32,32,32,32,33,34,36,37,39,31,31,31,31,31,32,32,32,32,32,32,33,34,36,37,39
    db 30,31,31,31,31,32,32,32,32,32,32,33,34,36,38,39,30,31,31,31,32,32,32,32,32,32,32,33,35,36,38,40
    db 30,31,31,31,32,32,32,32,32,32,32,33,35,36,38,40,30,31,31,31,32,32,32,32,32,32,32,33,35,36,38,40
    db 30,31,31,31,32,32,32,32,32,32,32,33,35,36,38,40,30,31,31,31,32,32,32,32,32,32,32,33,35,36,38,40
    db 30,31,31,31,32,32,32,32,32,32,32,33,35,36,38,40,31,31,31,32,32,33,33,33,33,33,33,34,35,37,38,40
    db 31,32,32,33,33,33,33,33,33,33,33,35,36,37,39,41,32,32,33,33,34,34,34,34,34,34,34,35,37,38,40,41
    db 33,33,34,34,34,35,35,35,35,35,35,36,37,39,40,42,33,34,34,35,35,36,36,36,36,36,36,37,38,40,41,43
    db 33,34,34,35,35,36,36,36,36,36,36,37,38,40,41,43,33,34,34,35,35,36,36,36,36,36,36,37,38,40,41,43
    db 33,34,34,35,35,36,36,36,36,36,36,37,38,40,41,43,33,34,34,35,35,36,36,36,36,36,36,37,38,40,41,43
    db 33,34,34,35,35,36,36,36,36,36,36,37,38,40,41,43,34,34,35,35,36,36,36,36,36,36,36,38,39,40,42,44
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,30,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32
    db 30,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,30,30,31,31,31,31,31,31,32,32,32,32,32,32,32,32
    db 30,30,31,31,31,31,31,31,32,32,32,32,32,32,32,32,30,30,31,31,31,31,31,31,32,32,32,32,32,32,32,32
A3_QM_32x8:
    db 32,31,31,31,32,32,34,35,36,39,44,46,48,53,58,61,65,71,79,81,82,88,91,94,97,100,103,107,110,114,118,122
    db 32,32,33,33,34,35,37,37,38,40,43,44,46,50,54,56,58,63,70,71,72,77,80,83,86,89,93,96,100,104,107,111
    db 36,35,34,35,36,38,42,45,48,50,53,55,56,60,63,66,68,73,79,80,81,85,88,91,94,97,98,100,101,103,105,107
    db 53,51,49,49,50,49,54,57,60,65,71,73,76,82,87,89,92,97,104,105,106,108,106,105,107,111,114,117,117,117,118,119
    db 65,62,59,59,59,58,63,65,68,73,79,82,85,92,98,101,105,111,118,119,121,126,130,131,128,127,131,136,138,137,136,136
    db 87,82,78,78,77,75,79,82,84,89,95,98,102,109,116,120,124,132,141,142,144,149,148,153,157,152,150,155,161,159,157,156
    db 93,88,86,84,82,82,80,84,86,91,94,98,105,107,112,119,122,130,135,140,149,153,162,165,167,173,174,177,183,185,182,179
    db 99,94,93,90,89,89,88,87,90,93,97,99,105,107,115,116,124,127,135,139,146,152,159,166,171,182,186,191,193,201,203,204
    db 32,31,30,32,33,37,42,45,49,48,49,49,50,52,54,55,57,60,63,64,64,67,68,69,70,71,72,73,74,75,76,77
    db 37,38,40,41,43,47,47,47,48,47,46,46,46,47,49,49,50,52,55,55,56,58,59,60,62,63,64,65,67,68,69,70
    db 48,47,46,46,47,47,50,51,53,53,53,53,54,54,55,56,56,58,60,61,61,63,64,65,66,67,66,66,66,66,67,67
    db 52,50,48,48,47,47,50,52,54,57,61,62,64,66,68,69,70,72,75,75,75,76,74,72,73,74,75,75,74,74,73,73
    db 57,54,52,51,51,50,53,55,57,60,64,65,67,71,73,75,76,79,82,82,83,85,86,85,83,82,83,84,84,83,82,81
    db 66,63,60,59,59,57,60,61,62,66,69,71,73,77,80,82,84,88,92,92,93,95,94,95,96,93,92,93,94,93,91,90
    db 68,65,63,62,60,60,59,61,62,65,66,68,72,73,76,79,80,84,87,89,93,94,98,99,99,102,101,102,103,103,101,99
    db 71,67,66,64,63,62,62,61,62,64,66,67,70,71,75,76,79,81,84,86,89,91,94,97,98,102,104,106,106,109,109,108
    db 32,31,31,31,32,32,32,34,36,38,39,44,47,49,53,58,61,65,71,76,79,82,86,89,92,95,98,101,104,107,110,114
    db 32,32,32,33,34,35,35,36,37,39,40,42,45,47,50,54,56,59,64,68,70,73,76,79,82,85,88,91,94,97,100,104
    db 36,35,35,35,36,38,40,42,48,49,50,53,56,57,60,63,65,68,73,76,79,81,84,87,89,92,93,94,95,96,98,100
    db 47,45,44,44,45,45,47,50,56,58,60,66,69,71,75,79,81,84,89,92,95,97,100,99,101,105,108,110,110,110,111,111
    db 65,62,60,59,59,58,60,63,68,71,73,79,84,86,92,98,100,105,111,115,118,121,124,124,121,120,124,128,129,128,127,127
    db 79,75,72,71,71,69,71,73,78,81,84,90,95,97,103,110,113,118,125,130,133,136,140,145,148,143,141,146,151,149,147,145
    db 90,86,84,82,80,80,78,82,83,88,91,94,101,103,108,114,116,124,129,134,142,145,153,156,157,163,163,166,171,173,169,166
    db 96,91,90,87,87,86,85,84,87,90,94,96,101,102,110,111,118,121,129,132,138,144,150,156,161,171,174,179,181,188,188,190
    db 32,31,30,31,33,37,39,42,49,48,48,49,50,51,52,54,55,57,60,62,63,64,66,67,68,69,70,71,72,73,74,75
    db 35,37,38,38,41,45,46,46,48,47,46,45,46,47,47,49,49,50,53,54,55,56,58,59,60,61,62,64,65,66,67,68
    db 48,47,46,46,47,47,48,50,53,53,53,53,54,54,54,55,56,56,58,60,60,61,62,63,64,65,65,65,65,65,65,65
    db 50,48,46,46,46,46,47,50,54,55,56,59,61,61,63,65,65,66,68,69,70,71,72,71,71,72,73,73,72,72,71,71
    db 57,54,52,52,51,50,51,53,57,58,60,64,66,68,71,73,74,76,79,81,82,83,84,83,81,80,81,82,82,81,79,78
    db 63,60,58,57,56,54,55,57,60,62,64,67,70,71,75,78,79,82,85,87,89,90,91,93,94,91,89,90,92,90,89,87
    db 68,64,63,61,60,59,58,60,61,64,65,67,71,72,75,78,79,83,85,87,91,92,95,96,97,99,98,99,100,100,98,96
    db 70,66,65,63,63,62,61,60,61,63,65,66,69,70,74,74,78,79,82,84,87,89,91,94,96,100,101,103,103,105,105,105
    db 32,31,31,31,32,32,32,34,34,36,39,40,44,47,49,53,57,59,65,69,71,79,81,82,87,90,92,95,98,100,103,106
    db 32,32,32,32,33,34,34,35,36,37,39,40,42,45,46,50,53,54,59,62,64,71,72,73,77,80,83,85,88,91,94,97
    db 36,35,35,34,36,37,38,42,44,48,50,51,53,56,57,60,63,64,68,71,73,79,80,81,85,87,88,88,89,90,92,93
    db 44,42,41,41,42,42,42,48,50,54,58,59,63,66,67,71,74,75,79,83,84,90,91,92,96,99,102,103,103,103,103,104
    db 58,55,54,53,53,53,52,57,59,63,68,70,74,79,81,86,90,91,97,100,102,109,110,111,114,113,117,120,121,120,119,118
    db 79,75,73,72,71,70,69,73,75,78,84,85,90,95,97,103,108,111,118,122,125,133,135,136,140,135,133,137,141,139,137,135
    db 88,83,81,79,78,77,76,79,81,85,88,91,97,99,104,109,111,119,123,127,135,137,145,147,148,153,153,155,160,161,158,155
    db 93,88,88,84,84,83,82,81,84,86,90,92,97,98,105,106,113,115,122,125,131,136,141,147,151,160,163,168,169,175,175,176
    db 32,31,31,30,33,35,37,42,44,49,48,48,49,50,51,52,54,54,57,59,60,63,64,64,66,67,68,69,70,71,72,73
    db 34,35,36,36,40,42,44,45,46,47,46,46,45,46,47,47,49,49,51,52,53,56,57,57,59,60,61,62,63,64,65,66
    db 48,47,46,46,47,47,47,50,51,53,53,53,53,54,54,54,55,55,56,58,58,60,61,61,63,63,63,63,63,63,63,63
    db 49,47,46,45,46,45,45,49,51,53,56,56,58,59,60,61,62,62,64,65,65,67,68,68,69,70,71,71,70,70,69,69
    db 54,51,50,49,49,48,48,51,53,55,58,59,62,65,65,68,70,70,73,74,75,77,78,78,79,78,79,80,80,78,77,76
    db 63,60,58,57,56,55,54,57,59,60,64,65,67,70,71,75,77,78,82,84,85,89,89,90,91,88,87,88,89,88,86,84
    db 67,63,62,60,59,58,57,59,60,63,64,66,70,70,73,76,77,81,83,85,89,90,93,94,94,96,96,96,97,97,95,93
    db 69,65,65,62,62,61,60,59,61,62,64,65,68,68,72,73,76,77,81,82,85,87,89,92,93,97,98,100,100,102,102,101
    db 32,31,31,31,31,32,32,32,34,35,36,39,41,44,47,48,53,55,58,63,65,71,74,79,82,82,87,89,92,94,97,99
    db 31,32,32,32,33,33,34,34,35,36,36,39,40,42,44,45,50,51,54,58,59,64,67,71,73,74,78,81,83,85,88,91
    db 35,35,34,34,35,36,37,39,41,45,46,48,49,51,53,54,57,59,61,65,66,71,73,77,79,79,83,83,84,85,86,87
    db 44,42,41,41,42,42,42,44,48,52,54,58,60,63,66,67,71,72,75,78,79,84,86,90,92,92,96,97,97,97,97,97
    db 53,51,50,49,49,50,49,51,54,59,60,65,67,71,75,76,82,84,87,91,92,97,100,104,105,106,110,113,114,112,111,110
    db 65,62,61,59,59,59,58,60,63,67,68,73,76,79,84,85,92,94,98,103,105,111,113,118,120,121,125,128,132,130,128,126
    db 82,78,76,74,73,73,71,73,76,79,80,86,88,92,97,98,106,108,112,118,120,127,131,136,139,139,144,145,150,151,147,144
    db 90,86,85,82,81,80,79,78,81,83,87,88,93,94,101,101,108,110,116,119,124,129,134,139,142,150,153,157,157,163,163,163
    db 32,31,31,30,33,33,37,39,42,47,49,48,48,49,50,50,52,53,54,56,57,60,61,63,64,64,66,67,68,69,70,70
    db 33,34,34,35,37,38,43,43,44,46,47,46,46,45,46,46,47,48,49,51,51,54,55,56,57,58,59,60,61,62,63,64
    db 45,45,45,44,46,46,47,48,49,51,52,51,51,51,52,52,53,53,54,55,55,57,58,59,60,60,61,61,61,61,61,61
    db 49,47,46,45,45,46,45,47,49,53,53,56,57,58,59,59,61,61,62,63,64,65,66,67,68,68,69,69,68,68,67,67
    db 52,50,49,48,47,47,47,48,50,53,54,57,59,61,63,64,66,67,68,70,70,72,73,75,75,75,77,78,77,76,75,74
    db 57,54,53,52,51,51,50,51,53,56,57,60,61,64,66,67,71,72,73,76,76,79,80,82,83,83,84,85,86,85,83,82
    db 64,61,60,58,57,57,55,56,58,61,61,64,66,68,71,71,75,77,79,82,83,86,87,90,91,91,93,93,94,94,92,90
    db 68,64,64,61,61,60,59,58,60,61,63,64,67,67,71,71,74,75,79,80,83,85,87,89,91,94,95,97,97,99,98,98
    db 32,31,31,31,31,32,32,32,33,34,36,36,39,40,44,46,48,52,53,58,58,65,66,71,74,79,81,82,86,88,91,93
    db 31,32,32,32,32,33,33,33,34,34,35,35,38,39,41,43,45,48,49,53,54,59,60,65,67,72,73,74,78,80,82,85
    db 33,33,33,33,34,35,36,36,38,39,42,42,44,45,46,48,50,52,53,57,57,62,63,67,69,73,75,75,78,80,80,81
    db 40,39,39,38,38,39,40,41,44,45,51,51,54,56,59,60,62,65,66,69,70,74,75,79,81,85,86,87,90,90,90,90
    db 51,49,49,47,47,48,48,48,52,53,58,59,63,65,69,72,74,78,79,83,84,89,90,94,97,101,102,103,106,105,103,103
    db 65,62,61,59,59,59,58,58,62,63,68,68,73,75,79,82,85,90,92,97,98,105,106,111,113,118,120,121,124,122,119,117
    db 79,75,74,72,71,71,69,69,72,73,78,79,84,85,90,93,96,101,103,109,110,118,119,125,128,133,135,136,140,140,137,134
    db 87,83,82,79,79,78,77,75,78,80,84,85,89,90,96,97,103,105,111,113,118,122,126,131,134,141,143,147,147,152,151,152
    db 32,31,31,30,31,33,35,37,41,42,49,49,48,48,49,49,50,51,52,54,54,57,57,60,61,63,64,64,66,67,68,68
    db 32,33,33,33,35,37,39,41,43,43,47,47,46,46,45,46,46,47,48,49,50,52,52,54,55,57,58,58,59,60,61,62
    db 40,41,41,42,43,44,46,47,48,48,50,50,49,49,48,49,49,49,50,51,51,52,53,55,56,57,58,58,59,59,59,59
    db 49,47,47,45,46,46,46,46,49,49,53,53,54,55,56,57,57,58,58,59,59,60,61,62,63,64,65,65,66,66,65,65
    db 51,49,49,47,47,47,47,46,49,50,54,54,57,58,61,62,63,64,65,67,67,69,69,71,72,73,73,74,75,74,72,71
    db 57,54,54,52,51,51,50,50,52,53,57,57,60,61,64,65,67,69,71,73,73,76,77,79,80,82,82,83,84,82,81,79
    db 63,60,59,57,57,56,55,54,57,57,60,61,64,65,67,69,71,73,75,77,78,82,82,85,86,89,89,90,91,91,89,87
    db 67,63,63,60,60,59,58,57,59,60,62,63,65,66,69,70,73,74,77,78,81,83,85,87,88,92,92,94,94,96,95,95
    db 32,31,31,31,31,32,32,32,32,34,34,36,36,39,39,44,44,48,48,53,53,58,58,65,65,71,71,79,79,82,82,87
    db 31,32,32,32,32,32,32,33,33,34,34,34,34,37,37,41,41,45,45,49,49,54,54,60,60,65,65,72,72,75,75,79
    db 32,32,32,33,33,34,34,35,35,37,37,38,38,40,40,43,43,46,46,50,50,54,54,58,58,63,63,70,70,72,72,76
    db 36,35,35,34,34,36,36,38,38,42,42,48,48,50,50,53,53,56,56,60,60,63,63,68,68,73,73,79,79,81,81,84
    db 44,42,42,41,41,42,42,42,42,48,48,54,54,58,58,63,63,67,67,71,71,75,75,79,79,84,84,90,90,92,92,96
    db 53,51,51,49,49,50,50,49,49,54,54,60,60,65,65,71,71,76,76,82,82,87,87,92,92,97,97,104,104,106,106,109
    db 65,62,62,59,59,59,59,58,58,63,63,68,68,73,73,79,79,85,85,92,92,98,98,105,105,111,111,118,118,121,121,124
    db 79,75,75,72,72,71,71,69,69,73,73,78,78,84,84,90,90,96,96,103,103,110,110,118,118,125,125,133,133,136,136,141
    db 32,31,31,30,30,33,33,37,37,42,42,49,49,48,48,49,49,50,50,52,52,54,54,57,57,60,60,63,63,64,64,66
    db 31,31,31,32,32,36,36,40,40,43,43,46,46,46,46,45,45,46,46,48,48,50,50,52,52,54,54,57,57,59,59,60
    db 37,38,38,40,40,43,43,47,47,47,47,48,48,47,47,46,46,46,46,47,47,49,49,50,50,52,52,55,55,56,56,57
    db 48,47,47,46,46,47,47,47,47,50,50,53,53,53,53,53,53,54,54,54,54,55,55,56,56,58,58,60,60,61,61,63
    db 49,47,47,45,45,46,46,45,45,49,49,53,53,56,56,58,58,59,59,61,61,62,62,64,64,65,65,67,67,68,68,69
    db 52,50,50,48,48,47,47,47,47,50,50,54,54,57,57,61,61,64,64,66,66,68,68,70,70,72,72,75,75,75,75,77
    db 57,54,54,52,52,51,51,50,50,53,53,57,57,60,60,64,64,67,67,71,71,73,73,76,76,79,79,82,82,83,83,84
    db 63,60,60,57,57,56,56,54,54,57,57,60,60,64,64,67,67,71,71,75,75,78,78,82,82,85,85,89,89,90,90,92
    db 32,31,31,31,31,31,32,32,32,32,34,34,35,36,38,39,41,44,44,48,48,53,53,57,58,61,65,67,71,72,79,79
    db 31,32,32,32,32,32,32,32,33,33,34,34,34,34,36,37,39,41,42,45,45,49,49,52,54,57,60,61,65,66,72,72
    db 32,32,32,32,33,33,34,34,35,35,37,37,38,38,40,40,41,43,43,46,46,49,50,52,54,56,58,60,63,64,70,70
    db 36,35,35,35,34,35,36,37,38,39,42,42,47,48,49,50,51,53,54,56,56,59,60,62,63,66,68,69,73,73,79,79
    db 44,42,42,41,41,41,42,42,42,43,48,48,52,54,56,58,60,63,64,67,67,71,71,74,75,77,79,81,84,85,90,90
    db 53,51,51,50,49,49,50,49,49,50,54,54,59,60,63,65,67,71,72,76,76,81,82,85,87,89,92,94,97,98,104,104
    db 62,60,59,58,57,57,57,56,56,56,61,61,65,66,69,71,74,78,79,83,83,89,90,94,95,98,102,103,108,108,115,115
    db 73,70,69,67,66,66,65,65,64,64,69,69,73,74,77,79,81,85,86,91,91,98,99,103,105,108,112,114,119,119,127,127
    db 32,31,31,30,30,32,33,34,37,37,42,42,47,49,48,48,48,49,49,50,50,52,52,53,54,55,57,58,60,60,63,63
    db 31,31,31,32,32,34,36,37,40,40,43,43,46,46,46,46,45,45,45,46,46,48,48,49,50,51,52,53,54,55,57,57
    db 37,38,38,39,40,41,43,44,47,47,47,47,48,48,47,47,46,46,46,46,46,47,47,48,49,49,50,51,52,53,55,55
    db 48,47,47,46,46,46,47,47,47,48,50,50,52,53,53,53,53,53,53,54,54,54,54,55,55,56,56,57,58,59,60,60
    db 49,47,47,46,45,45,46,45,45,46,49,49,53,53,55,56,57,58,58,59,59,61,61,62,62,63,64,64,65,65,67,67
    db 52,50,50,48,48,48,47,47,47,47,50,50,53,54,56,57,59,61,62,64,64,66,66,68,68,69,70,71,72,73,75,75
    db 56,54,53,52,51,51,50,50,49,49,53,53,55,56,58,59,61,63,64,66,66,69,70,71,72,74,75,76,77,78,80,80
    db 61,58,57,56,55,54,54,53,52,53,56,56,58,59,61,62,63,66,66,69,69,72,73,75,76,78,79,80,82,83,86,86
    db 32,31,31,31,31,31,31,32,32,32,32,33,34,34,36,36,38,39,41,44,44,47,48,50,53,53,57,58,61,65,65,70
    db 31,32,32,32,32,32,32,32,32,33,33,33,34,34,34,34,37,37,39,41,41,44,45,46,49,49,53,54,56,60,60,64
    db 32,32,32,32,33,33,34,34,34,35,35,36,37,37,38,38,40,40,41,43,43,45,46,47,50,50,53,54,56,58,58,62
    db 35,35,35,34,34,34,35,36,36,37,37,40,41,43,46,46,47,48,49,51,51,53,54,55,57,57,60,61,63,66,66,70
    db 39,38,38,37,37,37,38,38,39,40,40,43,44,46,50,50,52,53,54,57,57,59,60,61,64,64,67,68,69,72,72,76
    db 44,42,42,41,41,41,42,42,42,42,42,46,48,50,54,54,57,58,60,63,63,66,67,68,71,71,74,75,77,79,79,83
    db 53,52,51,50,49,49,49,50,49,49,49,53,54,56,60,60,64,65,67,71,71,75,76,78,82,82,86,87,89,92,92,96
    db 65,63,62,61,59,59,59,59,58,58,58,62,63,65,68,68,72,73,76,79,79,84,85,88,92,92,97,98,100,105,105,109
    db 32,31,31,31,30,30,33,33,35,37,37,41,42,44,49,49,48,48,48,49,49,50,50,51,52,52,54,54,55,57,57,59
    db 31,31,31,32,32,32,35,36,37,40,40,42,43,44,46,46,46,46,45,45,45,46,46,47,48,48,49,50,51,52,52,54
    db 37,38,38,39,40,40,42,43,44,47,47,47,47,47,48,48,47,47,46,46,46,46,46,47,47,47,48,49,49,50,50,52
    db 45,45,45,45,44,44,46,46,46,47,47,49,49,50,52,52,51,51,51,51,51,52,52,52,53,53,54,54,54,55,55,57
    db 48,47,47,46,45,45,46,46,46,47,47,49,50,51,53,53,54,54,54,55,55,56,56,56,57,57,58,58,58,59,59,61
    db 49,47,47,46,45,45,45,46,45,45,45,48,49,51,53,53,55,56,57,58,58,59,59,60,61,61,62,62,63,64,64,65
    db 52,50,50,49,48,48,47,47,47,47,47,50,50,52,54,54,57,57,59,61,61,63,64,65,66,66,68,68,69,70,70,72
    db 57,55,54,53,52,52,51,51,51,50,50,52,53,54,57,57,59,60,61,64,64,66,67,68,71,71,73,73,74,76,76,78
    db 32,31,31,31,31,31,31,32,32,32,32,32,32,34,34,35,36,36,38,39,39,42,44,44,47,48,49,53,53,55,58,58
    db 31,32,32,32,32,32,32,32,32,32,33,33,33,34,34,34,34,34,36,37,37,40,41,41,44,45,46,49,49,51,54,54
    db 32,32,32,32,32,32,33,33,34,34,35,35,35,36,36,37,37,37,39,40,40,42,42,43,45,46,47,49,50,51,54,54
    db 32,33,33,33,33,33,33,34,34,35,36,36,36,38,38,39,40,40,41,42,42,44,45,45,47,48,48,51,51,53,55,55
    db 36,35,35,35,35,34,35,36,36,37,38,38,40,42,42,45,48,48,49,50,50,52,53,54,56,56,57,59,60,61,63,63
    db 44,43,42,42,41,41,41,42,42,42,42,42,44,48,48,50,54,54,56,58,58,61,63,63,66,67,67,71,71,72,75,75
    db 47,46,45,45,44,44,44,45,45,45,45,45,47,50,50,53,56,56,58,60,60,64,66,66,69,70,71,74,75,76,79,79
    db 53,52,51,51,49,49,49,49,50,49,49,49,51,54,54,57,60,60,63,65,65,69,71,72,75,76,77,81,82,83,87,87
    db 32,31,31,31,30,30,31,33,33,34,37,37,39,42,42,45,49,49,48,48,48,49,49,49,50,50,51,52,52,53,54,54
    db 31,31,31,31,32,32,33,35,36,37,40,40,41,43,43,44,46,46,46,46,46,45,45,45,46,46,47,48,48,48,50,50
    db 35,36,37,37,38,38,38,41,41,42,45,45,46,46,46,47,48,48,47,46,46,46,45,46,46,46,47,47,47,48,49,49
    db 38,39,40,40,40,41,41,43,44,45,47,47,47,48,48,48,49,49,48,48,48,47,47,47,48,48,48,48,48,49,50,50
    db 48,47,47,47,46,46,46,47,47,47,47,47,48,50,50,51,53,53,53,53,53,53,53,53,54,54,54,54,54,54,55,55
    db 49,48,47,47,45,45,45,45,46,45,45,45,47,49,49,51,53,53,55,56,56,57,58,58,59,59,60,61,61,61,62,62
    db 50,49,48,48,46,46,46,46,46,46,46,46,47,50,50,52,54,54,55,56,56,58,59,60,61,61,61,63,63,63,65,65
    db 52,50,50,50,48,48,48,47,47,47,47,47,48,50,50,52,54,54,56,57,57,60,61,61,63,64,64,66,66,67,68,68
    db 32,31,31,31,31,31,31,31,31,32,32,32,32,32,32,34,34,34,35,36,36,38,39,39,41,44,44,44,47,48,48,51
    db 31,32,32,32,32,32,32,32,32,32,32,32,33,33,33,34,34,34,34,34,34,36,37,37,39,41,41,42,44,45,45,47
    db 31,32,32,32,32,32,32,32,33,33,33,33,34,34,34,35,35,35,36,36,36,37,39,39,40,42,42,42,44,45,45,48
    db 32,32,32,32,32,33,33,33,34,34,34,35,35,35,36,37,37,37,38,38,38,40,40,40,41,43,43,43,45,46,46,48
    db 35,35,35,35,34,34,34,34,35,36,36,37,37,37,39,41,41,42,45,46,46,47,48,48,49,51,51,51,53,54,54,56
    db 36,35,35,35,35,34,34,35,36,36,36,37,38,38,40,42,42,43,47,48,48,49,50,50,51,53,53,54,56,56,56,58
    db 44,43,42,42,41,41,41,41,42,42,42,42,42,42,44,48,48,49,52,54,54,56,58,58,60,63,63,64,66,67,67,69
    db 47,46,45,45,45,44,44,44,44,45,45,45,45,45,47,50,50,51,55,56,56,58,60,60,62,66,66,67,69,70,70,73
    db 32,31,31,31,31,30,30,31,33,33,33,35,37,37,39,42,42,43,47,49,49,48,48,48,48,49,49,49,50,50,50,51
    db 31,31,31,31,32,32,32,33,35,36,36,38,40,40,41,43,43,43,46,46,46,46,46,46,45,45,45,45,46,46,46,47
    db 33,33,34,34,34,35,35,35,37,38,38,41,43,43,43,44,44,45,46,47,47,46,46,46,46,45,45,45,46,46,46,47
    db 37,38,38,38,39,40,40,40,42,43,43,45,47,47,47,47,47,47,48,48,48,47,47,47,46,46,46,46,46,46,46,47
    db 45,45,45,45,45,44,44,45,46,46,46,47,47,47,48,49,49,50,51,52,52,52,51,51,51,51,51,52,52,52,52,52
    db 48,47,47,47,46,46,46,46,47,47,47,47,47,47,48,50,50,50,52,53,53,53,53,53,53,53,53,53,54,54,54,54
    db 49,48,47,47,46,45,45,45,45,46,46,45,45,45,47,49,49,50,53,53,53,55,56,56,57,58,58,58,59,59,59,60
    db 50,49,48,48,47,46,46,46,46,46,46,46,46,46,47,50,50,50,53,54,54,55,56,56,57,59,59,60,61,61,61,62
    db 32,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,33,34,34,34,35,36,36,36,37,39,39,39,41,44,44
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,34,34,34,34,34,34,34,36,37,37,37,39,41,41
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,34,34,34,34,34,34,34,36,37,37,37,39,41,41
    db 32,32,32,32,32,32,33,33,33,33,34,34,34,34,35,35,35,36,37,37,37,37,38,38,38,39,40,40,40,42,43,43
    db 32,32,32,32,32,32,33,33,33,33,34,34,34,34,35,35,35,36,37,37,37,37,38,38,38,39,40,40,40,42,43,43
    db 36,35,35,35,35,35,34,34,34,35,36,36,36,37,38,38,38,40,42,42,42,45,48,48,48,49,50,50,50,52,53,53
    db 36,35,35,35,35,35,34,34,34,35,36,36,36,37,38,38,38,40,42,42,42,45,48,48,48,49,50,50,50,52,53,53
    db 44,43,42,42,42,41,41,41,41,41,42,42,42,42,42,42,42,45,48,48,48,50,54,54,54,56,58,58,58,60,63,63
    db 32,31,31,31,31,31,30,30,30,32,33,33,33,35,37,37,37,39,42,42,42,45,49,49,49,48,48,48,48,48,49,49
    db 31,31,31,31,31,32,32,32,32,34,36,36,36,38,40,40,40,41,43,43,43,44,46,46,46,46,46,46,46,45,45,45
    db 31,31,31,31,31,32,32,32,32,34,36,36,36,38,40,40,40,41,43,43,43,44,46,46,46,46,46,46,46,45,45,45
    db 37,37,38,38,38,39,40,40,40,41,43,43,43,45,47,47,47,47,47,47,47,47,48,48,48,47,47,47,47,46,46,46
    db 37,37,38,38,38,39,40,40,40,41,43,43,43,45,47,47,47,47,47,47,47,47,48,48,48,47,47,47,47,46,46,46
    db 48,47,47,47,47,46,46,46,46,46,47,47,47,47,47,47,47,49,50,50,50,51,53,53,53,53,53,53,53,53,53,53
    db 48,47,47,47,47,46,46,46,46,46,47,47,47,47,47,47,47,49,50,50,50,51,53,53,53,53,53,53,53,53,53,53
    db 49,48,47,47,47,46,45,45,45,45,46,46,46,45,45,45,45,47,49,49,49,51,53,53,53,54,56,56,56,57,58,58
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,33,34,34,34,34,35,36,36,36,37
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,34,34,34,34,34,35,35,35,36
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,34,34,34,34,34,34,34,34,36
    db 31,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,34,34,34,34,35,35,35,35,35,36,36,36,36,37
    db 32,32,32,32,32,32,32,32,33,33,33,33,34,34,34,34,34,35,35,35,35,36,36,37,37,37,37,38,38,38,38,39
    db 32,32,32,32,32,32,32,32,33,33,33,33,34,34,34,34,34,35,35,35,35,36,36,37,37,37,37,38,38,38,38,39
    db 35,35,35,35,35,35,34,34,34,34,34,35,35,36,36,36,36,37,37,37,37,39,40,41,41,41,43,45,46,46,46,46
    db 36,35,35,35,35,35,35,35,34,34,34,35,36,36,36,36,37,38,38,38,38,40,41,42,42,42,44,47,48,48,48,49
    db 32,31,31,31,31,31,31,30,30,30,30,31,33,33,33,33,35,36,37,37,37,39,41,42,42,42,44,47,49,49,49,49
    db 31,31,31,31,31,31,31,31,32,32,32,33,34,35,35,35,37,38,39,39,39,40,42,42,42,42,44,46,47,47,47,47
    db 31,31,31,31,31,31,32,32,32,32,32,33,35,36,36,36,37,39,40,40,40,41,42,43,43,43,44,46,46,46,46,46
    db 33,33,34,34,34,34,34,34,35,35,35,36,37,38,38,38,40,42,43,43,43,43,44,44,44,44,45,46,47,47,47,47
    db 37,37,38,38,38,38,39,39,40,40,40,41,42,43,43,43,44,46,47,47,47,47,47,47,47,47,47,48,48,48,48,47
    db 37,37,38,38,38,38,39,39,40,40,40,41,42,43,43,43,44,46,47,47,47,47,47,47,47,47,47,48,48,48,48,47
    db 45,45,45,45,45,45,45,44,44,44,44,45,46,46,46,46,46,47,47,47,47,48,49,49,49,49,50,51,52,52,52,52
    db 48,48,47,47,47,47,46,46,46,46,46,46,47,47,47,47,47,47,47,47,47,48,49,50,50,50,51,52,53,53,53,53
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,33,34,34
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,34,34
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,34,34
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,34,34
    db 31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,33,34,34,34,34,34,34,35,35
    db 32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,34,34,34,34,34,34,35,35,35,35,35,35,36,36,37,37
    db 32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,34,34,34,34,34,34,35,35,35,35,35,35,36,36,37,37
    db 32,33,33,33,33,33,33,33,33,33,33,33,33,33,33,34,34,34,34,34,34,35,35,36,36,36,36,36,36,37,38,38
    db 32,31,31,31,31,31,31,31,31,30,30,30,30,30,31,32,33,33,33,33,33,34,35,36,37,37,37,37,39,40,42,42
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,33,34,35,35,35,35,36,37,38,39,39,39,39,40,41,42,42
    db 31,31,31,31,31,31,31,31,32,32,32,32,32,32,33,34,35,36,36,36,36,37,38,39,40,40,40,40,41,42,43,43
    db 31,31,31,31,31,31,31,31,32,32,32,32,32,32,33,34,35,36,36,36,36,37,38,39,40,40,40,40,41,42,43,43
    db 33,33,33,34,34,34,34,34,34,34,35,35,35,35,35,36,37,38,38,38,38,39,41,42,43,43,43,43,43,44,44,44
    db 37,37,38,38,38,38,38,38,39,39,40,40,40,40,40,41,42,43,43,43,43,44,45,47,47,47,47,47,47,47,47,47
    db 37,37,38,38,38,38,38,38,39,39,40,40,40,40,40,41,42,43,43,43,43,44,45,47,47,47,47,47,47,47,47,47
    db 38,39,39,40,40,40,40,40,40,40,41,41,41,41,41,42,43,44,44,44,44,45,46,47,47,47,47,47,47,47,48,48
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32
    db 31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,33,33
    db 32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,34,34,34,34,34,34,34
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,31,30,30,30,30,30,30,30,31,31,32,33,33,33,33,33,33,33,34
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,33,34,34,34,34,34,34,34,35
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,33,34,34,35,35,35,35,35,35,36
    db 31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,33,33,34,35,36,36,36,36,36,36,36
    db 31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,33,33,34,35,36,36,36,36,36,36,36
    db 31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,33,33,34,35,36,36,36,36,36,36,36
    db 33,33,33,33,34,34,34,34,34,34,34,34,34,34,34,35,35,35,35,35,35,35,36,37,37,38,38,38,38,38,38,39
    db 35,35,36,36,36,37,37,37,37,37,37,37,37,37,38,38,38,38,38,38,38,38,39,40,40,41,41,41,41,41,41,42
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,30,30,30,30,30
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32
A3_QM_32x16:
    db 32,31,31,31,32,32,34,35,36,39,44,46,48,53,58,61,65,71,79,81,82,88,91,94,97,100,103,107,110,114,118,122
    db 31,32,32,32,32,33,34,34,34,37,41,43,45,49,54,57,60,65,72,74,75,80,83,85,88,91,94,97,101,104,108,111
    db 32,32,33,33,34,35,37,37,38,40,43,44,46,50,54,56,58,63,70,71,72,77,80,83,86,89,93,96,100,104,107,111
    db 34,34,33,34,35,37,39,41,43,45,48,49,51,54,58,60,63,68,74,75,76,80,81,82,85,87,90,93,97,100,103,107
    db 36,35,34,35,36,38,42,45,48,50,53,55,56,60,63,66,68,73,79,80,81,85,88,91,94,97,98,100,101,103,105,107
    db 44,42,41,41,42,42,48,50,54,58,63,65,67,71,75,77,79,84,90,91,92,97,100,100,100,100,101,104,108,112,115,119
    db 53,51,49,49,50,49,54,57,60,65,71,73,76,82,87,89,92,97,104,105,106,108,106,105,107,111,114,117,117,117,118,119
    db 59,56,54,54,54,53,58,61,64,69,75,78,80,87,92,95,98,103,110,112,113,115,114,118,123,121,120,119,123,127,131,136
    db 65,62,59,59,59,58,63,65,68,73,79,82,85,92,98,101,105,111,118,119,121,126,130,131,128,127,131,136,138,137,136,136
    db 79,75,72,71,71,69,73,76,78,84,90,93,96,103,110,114,118,125,133,135,136,142,142,137,140,145,144,142,141,146,151,156
    db 87,82,78,78,77,75,79,82,84,89,95,98,102,109,116,120,124,132,141,142,144,149,148,153,157,152,150,155,161,159,157,156
    db 90,85,82,81,80,78,78,83,87,89,93,100,102,107,115,118,123,132,136,140,151,153,155,160,161,164,170,168,165,167,172,178
    db 93,88,86,84,82,82,80,84,86,91,94,98,105,107,112,119,122,130,135,140,149,153,162,165,167,173,174,177,183,185,182,179
    db 96,91,90,87,86,86,83,84,89,91,95,100,102,110,111,118,123,128,135,138,149,152,160,167,173,178,180,187,188,190,197,203
    db 99,94,93,90,89,89,88,87,90,93,97,99,105,107,115,116,124,127,135,139,146,152,159,166,171,182,186,191,193,201,203,204
    db 102,97,97,93,93,92,92,90,90,96,97,103,104,111,112,120,121,130,131,142,143,154,155,168,169,181,183,198,200,206,208,217
    db 32,31,30,32,33,37,42,45,49,48,49,49,50,52,54,55,57,60,63,64,64,67,68,69,70,71,72,73,74,75,76,77
    db 31,31,32,34,36,40,43,44,46,46,45,46,46,48,50,51,52,54,57,58,59,61,62,62,63,64,65,66,67,68,69,70
    db 37,38,40,41,43,47,47,47,48,47,46,46,46,47,49,49,50,52,55,55,56,58,59,60,62,63,64,65,67,68,69,70
    db 42,42,42,44,45,47,48,49,50,50,49,49,50,50,52,52,53,55,58,58,58,60,60,60,60,61,62,63,64,65,66,67
    db 48,47,46,46,47,47,50,51,53,53,53,53,54,54,55,56,56,58,60,61,61,63,64,65,66,67,66,66,66,66,67,67
    db 49,47,45,45,46,45,49,51,53,56,58,59,59,61,62,63,64,65,67,68,68,69,71,70,69,68,68,69,70,71,72,73
    db 52,50,48,48,47,47,50,52,54,57,61,62,64,66,68,69,70,72,75,75,75,76,74,72,73,74,75,75,74,74,73,73
    db 54,52,50,49,49,48,52,54,55,59,62,64,65,68,71,72,73,75,78,78,79,79,78,79,81,79,78,76,77,78,80,81
    db 57,54,52,51,51,50,53,55,57,60,64,65,67,71,73,75,76,79,82,82,83,85,86,85,83,82,83,84,84,83,82,81
    db 63,60,57,57,56,54,57,59,60,64,67,69,71,75,78,80,82,85,89,89,90,92,91,88,89,90,89,87,86,87,88,90
    db 66,63,60,59,59,57,60,61,62,66,69,71,73,77,80,82,84,88,92,92,93,95,94,95,96,93,92,93,94,93,91,90
    db 67,64,62,61,60,58,58,61,63,65,67,70,72,74,78,80,82,86,88,90,95,96,96,98,97,98,100,98,96,96,97,99
    db 68,65,63,62,60,60,59,61,62,65,66,68,72,73,76,79,80,84,87,89,93,94,98,99,99,102,101,102,103,103,101,99
    db 69,66,65,63,62,61,60,60,63,64,66,68,70,73,74,78,80,82,85,87,91,92,96,98,101,102,103,105,105,105,107,108
    db 71,67,66,64,63,62,62,61,62,64,66,67,70,71,75,76,79,81,84,86,89,91,94,97,98,102,104,106,106,109,109,108
    db 72,68,68,65,65,63,63,61,62,65,65,68,69,72,73,77,77,81,81,86,87,91,91,96,97,101,102,107,107,109,110,113
    db 32,31,31,31,32,32,32,34,36,38,39,44,47,49,53,58,61,65,71,76,79,82,86,89,92,95,98,101,104,107,110,114
    db 31,32,32,32,32,33,33,34,34,36,37,41,44,46,49,54,56,60,65,69,72,75,78,81,84,86,89,92,95,98,101,104
    db 32,32,32,33,34,35,35,36,37,39,40,42,45,47,50,54,56,59,64,68,70,73,76,79,82,85,88,91,94,97,100,104
    db 32,33,33,33,34,36,36,38,40,41,42,45,47,48,51,55,57,60,65,69,71,74,77,78,80,83,85,88,91,94,97,100
    db 36,35,35,35,36,38,40,42,48,49,50,53,56,57,60,63,65,68,73,76,79,81,84,87,89,92,93,94,95,96,98,100
    db 44,42,41,41,42,42,44,48,54,56,58,63,66,67,71,75,77,79,84,88,90,92,95,95,95,95,95,98,101,105,108,111
    db 47,45,44,44,45,45,47,50,56,58,60,66,69,71,75,79,81,84,89,92,95,97,100,99,101,105,108,110,110,110,111,111
    db 53,51,49,49,50,49,51,54,60,63,65,71,75,77,82,87,89,92,97,101,104,106,109,112,116,114,113,112,115,119,123,126
    db 65,62,60,59,59,58,60,63,68,71,73,79,84,86,92,98,100,105,111,115,118,121,124,124,121,120,124,128,129,128,127,127
    db 73,69,67,66,65,64,66,69,74,77,79,85,90,93,99,105,107,112,119,123,127,130,133,130,132,136,136,133,132,136,141,145
    db 79,75,72,71,71,69,71,73,78,81,84,90,95,97,103,110,113,118,125,130,133,136,140,145,148,143,141,146,151,149,147,145
    db 87,83,80,79,78,76,76,80,84,86,90,96,99,103,111,114,118,126,130,134,143,146,147,152,151,155,160,158,154,156,161,166
    db 90,86,84,82,80,80,78,82,83,88,91,94,101,103,108,114,116,124,129,134,142,145,153,156,157,163,163,166,171,173,169,166
    db 93,88,87,84,83,83,81,81,86,88,92,96,98,105,107,113,117,122,129,131,141,144,151,157,163,167,169,175,175,177,183,189
    db 96,91,90,87,87,86,85,84,87,90,94,96,101,102,110,111,118,121,129,132,138,144,150,156,161,171,174,179,181,188,188,190
    db 99,94,94,90,90,88,89,86,87,93,93,99,99,106,107,115,116,124,125,135,136,145,146,158,159,170,171,185,186,192,193,201
    db 32,31,30,31,33,37,39,42,49,48,48,49,50,51,52,54,55,57,60,62,63,64,66,67,68,69,70,71,72,73,74,75
    db 31,31,32,33,36,40,41,43,46,46,46,45,46,47,48,50,51,52,54,56,57,59,60,61,62,63,64,65,65,66,67,68
    db 35,37,38,38,41,45,46,46,48,47,46,45,46,47,47,49,49,50,53,54,55,56,58,59,60,61,62,64,65,66,67,68
    db 38,40,40,41,44,47,47,48,49,48,48,47,48,48,48,50,50,51,53,55,56,57,58,58,59,60,60,61,62,63,64,65
    db 48,47,46,46,47,47,48,50,53,53,53,53,54,54,54,55,56,56,58,60,60,61,62,63,64,65,65,65,65,65,65,65
    db 49,47,45,45,46,45,47,49,53,55,56,58,59,60,61,62,63,64,65,66,67,68,69,68,67,66,66,67,68,69,70,71
    db 50,48,46,46,46,46,47,50,54,55,56,59,61,61,63,65,65,66,68,69,70,71,72,71,71,72,73,73,72,72,71,71
    db 52,50,48,48,47,47,48,50,54,56,57,61,63,64,66,68,69,70,72,74,75,75,76,78,79,77,76,74,75,76,77,78
    db 57,54,52,52,51,50,51,53,57,58,60,64,66,68,71,73,74,76,79,81,82,83,84,83,81,80,81,82,82,81,79,78
    db 61,57,55,55,54,52,54,56,59,61,62,66,68,70,73,76,77,79,82,84,86,87,88,86,86,88,87,85,83,85,86,87
    db 63,60,58,57,56,54,55,57,60,62,64,67,70,71,75,78,79,82,85,87,89,90,91,93,94,91,89,90,92,90,89,87
    db 67,63,61,60,59,57,57,60,63,64,66,69,71,73,77,79,81,85,87,88,92,93,94,96,95,96,97,95,93,93,94,96
    db 68,64,63,61,60,59,58,60,61,64,65,67,71,72,75,78,79,83,85,87,91,92,95,96,97,99,98,99,100,100,98,96
    db 69,65,64,62,61,61,59,59,62,63,65,67,68,72,73,76,78,81,84,85,89,90,93,96,98,99,100,102,102,102,103,105
    db 70,66,65,63,63,62,61,60,61,63,65,66,69,70,74,74,78,79,82,84,87,89,91,94,96,100,101,103,103,105,105,105
    db 71,67,67,64,64,62,62,60,61,64,64,67,67,71,71,75,75,79,80,84,84,89,89,94,94,98,99,104,104,106,106,109
    db 32,31,31,31,32,32,32,34,34,36,39,40,44,47,49,53,57,59,65,69,71,79,81,82,87,90,92,95,98,100,103,106
    db 31,32,32,32,32,32,33,34,34,34,37,38,41,44,46,49,53,54,60,63,65,72,74,75,79,82,84,87,89,92,94,97
    db 32,32,32,32,33,34,34,35,36,37,39,40,42,45,46,50,53,54,59,62,64,71,72,73,77,80,83,85,88,91,94,97
    db 32,32,32,33,34,34,35,37,37,38,40,41,43,46,47,50,53,54,58,62,63,70,71,72,76,78,81,83,85,88,90,93
    db 36,35,35,34,36,37,38,42,44,48,50,51,53,56,57,60,63,64,68,71,73,79,80,81,85,87,88,88,89,90,92,93
    db 39,38,38,37,39,40,40,45,47,51,54,55,58,61,62,65,68,69,73,76,78,84,85,86,90,89,90,92,95,98,101,104
    db 44,42,41,41,42,42,42,48,50,54,58,59,63,66,67,71,74,75,79,83,84,90,91,92,96,99,102,103,103,103,103,104
    db 53,51,50,49,50,49,49,54,56,60,65,67,71,75,77,82,86,87,92,96,97,104,105,106,110,108,106,105,108,111,114,118
    db 58,55,54,53,53,53,52,57,59,63,68,70,74,79,81,86,90,91,97,100,102,109,110,111,114,113,117,120,121,120,119,118
    db 65,62,60,59,59,58,58,63,65,68,73,75,79,85,86,92,97,98,105,109,111,118,120,121,125,129,128,125,124,127,131,135
    db 79,75,73,72,71,70,69,73,75,78,84,85,90,95,97,103,108,111,118,122,125,133,135,136,140,135,133,137,141,139,137,135
    db 81,77,75,74,72,71,70,75,77,80,85,87,91,97,99,105,110,112,119,124,127,135,137,139,143,146,150,148,144,146,150,154
    db 88,83,81,79,78,77,76,79,81,85,88,91,97,99,104,109,111,119,123,127,135,137,145,147,148,153,153,155,160,161,158,155
    db 90,86,84,82,81,80,78,79,83,85,89,92,94,101,102,108,112,117,123,125,134,136,143,148,154,157,158,164,164,165,170,175
    db 93,88,88,84,84,83,82,81,84,86,90,92,97,98,105,106,113,115,122,125,131,136,141,147,151,160,163,168,169,175,175,176
    db 96,91,91,87,87,85,86,83,84,89,89,95,95,102,102,110,110,118,119,128,129,137,138,149,149,159,160,173,174,179,180,187
    db 32,31,31,30,33,35,37,42,44,49,48,48,49,50,51,52,54,54,57,59,60,63,64,64,66,67,68,69,70,71,72,73
    db 31,31,32,32,36,38,40,43,44,46,46,45,45,46,47,48,49,50,52,54,54,57,58,59,60,61,62,63,64,65,65,66
    db 34,35,36,36,40,42,44,45,46,47,46,46,45,46,47,47,49,49,51,52,53,56,57,57,59,60,61,62,63,64,65,66
    db 37,38,39,40,43,45,47,47,47,48,47,46,46,46,47,47,48,49,50,52,52,55,55,56,57,58,59,60,60,61,62,63
    db 48,47,46,46,47,47,47,50,51,53,53,53,53,54,54,54,55,55,56,58,58,60,61,61,63,63,63,63,63,63,63,63
    db 48,47,46,45,46,46,46,50,51,53,54,55,56,56,57,57,58,59,60,61,62,64,64,65,66,65,64,65,66,67,68,69
    db 49,47,46,45,46,45,45,49,51,53,56,56,58,59,60,61,62,62,64,65,65,67,68,68,69,70,71,71,70,70,69,69
    db 52,50,48,48,47,47,47,50,52,54,57,58,61,63,64,66,68,68,70,72,72,75,75,75,77,75,74,72,73,74,75,76
    db 54,51,50,49,49,48,48,51,53,55,58,59,62,65,65,68,70,70,73,74,75,77,78,78,79,78,79,80,80,78,77,76
    db 57,54,53,52,51,50,50,53,54,57,60,61,64,66,68,71,73,74,76,78,79,82,82,83,84,85,84,82,81,82,83,84
    db 63,60,58,57,56,55,54,57,59,60,64,65,67,70,71,75,77,78,82,84,85,89,89,90,91,88,87,88,89,88,86,84
    db 64,61,59,58,57,56,55,58,59,61,64,65,68,71,72,75,78,79,82,85,86,90,90,91,93,93,94,93,90,90,92,93
    db 67,63,62,60,59,58,57,59,60,63,64,66,70,70,73,76,77,81,83,85,89,90,93,94,94,96,96,96,97,97,95,93
    db 68,64,63,61,60,60,58,58,61,62,64,66,67,71,71,75,77,79,82,83,87,88,91,93,95,97,97,99,99,99,100,101
    db 69,65,65,62,62,61,60,59,61,62,64,65,68,68,72,73,76,77,81,82,85,87,89,92,93,97,98,100,100,102,102,101
    db 69,66,66,63,63,61,61,59,60,63,63,66,66,70,70,73,74,78,78,82,82,86,87,91,91,95,96,101,101,103,103,105
    db 32,31,31,31,31,32,32,32,34,35,36,39,41,44,47,48,53,55,58,63,65,71,74,79,82,82,87,89,92,94,97,99
    db 31,32,32,32,32,32,33,33,34,34,34,37,39,41,44,45,49,51,54,58,60,65,68,72,75,75,79,82,84,86,88,91
    db 31,32,32,32,33,33,34,34,35,36,36,39,40,42,44,45,50,51,54,58,59,64,67,71,73,74,78,81,83,85,88,91
    db 32,32,32,33,34,34,35,36,37,38,38,40,41,43,45,46,50,51,54,57,58,63,66,70,72,72,76,78,80,82,85,87
    db 35,35,34,34,35,36,37,39,41,45,46,48,49,51,53,54,57,59,61,65,66,71,73,77,79,79,83,83,84,85,86,87
    db 36,35,35,34,36,36,38,40,42,47,48,50,51,53,56,56,60,61,63,67,68,73,75,79,81,81,85,87,89,92,94,97
    db 44,42,41,41,42,42,42,44,48,52,54,58,60,63,66,67,71,72,75,78,79,84,86,90,92,92,96,97,97,97,97,97
    db 47,45,45,44,44,45,45,47,50,55,56,60,62,66,69,70,75,77,79,83,84,89,91,95,97,97,100,99,101,104,107,110
    db 53,51,50,49,49,50,49,51,54,59,60,65,67,71,75,76,82,84,87,91,92,97,100,104,105,106,110,113,114,112,111,110
    db 62,59,58,57,57,57,56,58,61,65,66,71,74,78,82,83,90,92,95,100,102,108,110,115,117,117,120,118,116,119,123,126
    db 65,62,61,59,59,59,58,60,63,67,68,73,76,79,84,85,92,94,98,103,105,111,113,118,120,121,125,128,132,130,128,126
    db 79,75,74,72,71,71,69,71,73,77,78,84,86,90,95,96,103,106,110,116,118,125,128,133,136,136,141,139,135,136,140,144
    db 82,78,76,74,73,73,71,73,76,79,80,86,88,92,97,98,106,108,112,118,120,127,131,136,139,139,144,145,150,151,147,144
    db 88,83,82,79,79,78,76,76,81,82,85,89,91,97,98,104,107,111,117,119,127,129,135,140,145,148,148,153,153,154,159,163
    db 90,86,85,82,81,80,79,78,81,83,87,88,93,94,101,101,108,110,116,119,124,129,134,139,142,150,153,157,157,163,163,163
    db 93,88,88,84,84,82,83,80,80,86,86,91,91,97,98,105,105,112,113,121,122,130,130,140,140,149,150,161,162,166,167,173
    db 32,31,31,30,33,33,37,39,42,47,49,48,48,49,50,50,52,53,54,56,57,60,61,63,64,64,66,67,68,69,70,70
    db 31,31,32,32,35,36,40,41,43,46,46,46,45,45,46,46,48,49,50,51,52,54,56,57,58,59,60,61,62,63,63,64
    db 33,34,34,35,37,38,43,43,44,46,47,46,46,45,46,46,47,48,49,51,51,54,55,56,57,58,59,60,61,62,63,64
    db 37,38,39,40,42,43,47,47,47,48,48,47,46,46,46,46,47,48,49,50,50,52,53,55,56,56,57,58,59,59,60,61
    db 45,45,45,44,46,46,47,48,49,51,52,51,51,51,52,52,53,53,54,55,55,57,58,59,60,60,61,61,61,61,61,61
    db 48,47,46,46,47,47,47,48,50,52,53,53,53,53,54,54,54,55,55,56,56,58,59,60,61,61,63,63,64,65,66,67
    db 49,47,46,45,45,46,45,47,49,53,53,56,57,58,59,59,61,61,62,63,64,65,66,67,68,68,69,69,68,68,67,67
    db 50,48,47,46,46,46,46,47,50,53,54,56,57,59,61,61,63,64,65,66,66,68,69,70,71,71,72,70,71,72,73,74
    db 52,50,49,48,47,47,47,48,50,53,54,57,59,61,63,64,66,67,68,70,70,72,73,75,75,75,77,78,77,76,75,74
    db 56,53,52,51,50,50,49,50,53,55,56,59,61,63,65,66,70,71,72,74,75,77,79,80,81,81,82,80,79,80,81,82
    db 57,54,53,52,51,51,50,51,53,56,57,60,61,64,66,67,71,72,73,76,76,79,80,82,83,83,84,85,86,85,83,82
    db 63,60,59,57,56,56,54,55,57,60,60,64,65,67,70,71,75,76,78,81,82,85,86,89,90,90,92,90,88,88,89,90
    db 64,61,60,58,57,57,55,56,58,61,61,64,66,68,71,71,75,77,79,82,83,86,87,90,91,91,93,93,94,94,92,90
    db 67,63,62,60,60,59,57,57,60,61,63,65,66,70,70,73,75,77,80,81,85,86,89,91,93,94,94,96,96,95,97,98
    db 68,64,64,61,61,60,59,58,60,61,63,64,67,67,71,71,74,75,79,80,83,85,87,89,91,94,95,97,97,99,98,98
    db 68,65,65,62,62,60,61,59,59,62,62,65,65,68,68,72,72,76,76,80,80,84,84,89,89,93,93,97,98,99,99,102
    db 32,31,31,31,31,32,32,32,33,34,36,36,39,40,44,46,48,52,53,58,58,65,66,71,74,79,81,82,86,88,91,93
    db 31,32,32,32,32,32,32,33,33,34,34,35,37,38,41,43,45,48,49,53,54,60,61,65,68,72,74,75,78,81,83,85
    db 31,32,32,32,32,33,33,33,34,34,35,35,38,39,41,43,45,48,49,53,54,59,60,65,67,72,73,74,78,80,82,85
    db 32,32,32,33,33,34,35,35,36,37,38,38,40,41,43,44,46,49,50,53,54,58,59,63,66,70,71,72,75,77,79,81
    db 33,33,33,33,34,35,36,36,38,39,42,42,44,45,46,48,50,52,53,57,57,62,63,67,69,73,75,75,78,80,80,81
    db 36,35,35,34,35,36,37,38,41,42,48,48,50,51,53,55,56,59,60,63,63,68,69,73,75,79,80,81,84,86,88,90
    db 40,39,39,38,38,39,40,41,44,45,51,51,54,56,59,60,62,65,66,69,70,74,75,79,81,85,86,87,90,90,90,90
    db 44,42,42,41,41,42,42,42,46,48,54,54,58,59,63,65,67,70,71,74,75,79,80,84,86,90,91,92,95,98,100,102
    db 51,49,49,47,47,48,48,48,52,53,58,59,63,65,69,72,74,78,79,83,84,89,90,94,97,101,102,103,106,105,103,103
    db 53,51,51,49,49,50,49,49,53,54,60,60,65,67,71,73,76,80,82,86,87,92,93,97,100,104,105,106,109,112,114,117
    db 65,62,61,59,59,59,58,58,62,63,68,68,73,75,79,82,85,90,92,97,98,105,106,111,113,118,120,121,124,122,119,117
    db 66,63,62,60,60,60,59,59,63,64,69,69,74,76,80,83,86,91,93,98,99,106,107,112,115,119,121,122,125,127,130,134
    db 79,75,74,72,71,71,69,69,72,73,78,79,84,85,90,93,96,101,103,109,110,118,119,125,128,133,135,136,140,140,137,134
    db 81,77,76,74,73,72,71,70,74,75,80,80,85,87,91,94,98,103,105,111,112,119,121,127,130,135,137,139,142,144,148,151
    db 87,83,82,79,79,78,77,75,78,80,84,85,89,90,96,97,103,105,111,113,118,122,126,131,134,141,143,147,147,152,151,152
    db 90,85,85,81,81,80,80,77,78,83,83,87,88,93,93,100,100,107,107,115,115,123,123,132,132,140,140,151,151,155,155,160
    db 32,31,31,30,31,33,35,37,41,42,49,49,48,48,49,49,50,51,52,54,54,57,57,60,61,63,64,64,66,67,68,68
    db 31,31,31,32,33,36,38,40,42,43,46,46,46,45,45,46,46,47,48,50,50,52,52,54,56,57,58,59,60,61,62,62
    db 32,33,33,33,35,37,39,41,43,43,47,47,46,46,45,46,46,47,48,49,50,52,52,54,55,57,58,58,59,60,61,62
    db 37,38,38,40,41,43,45,47,47,47,48,48,47,46,46,46,46,47,47,48,49,50,51,52,53,55,55,56,57,58,58,59
    db 40,41,41,42,43,44,46,47,48,48,50,50,49,49,48,49,49,49,50,51,51,52,53,55,56,57,58,58,59,59,59,59
    db 48,47,47,46,46,47,47,47,49,50,53,53,53,53,53,53,54,54,54,55,55,56,57,58,59,60,61,61,62,63,64,65
    db 49,47,47,45,46,46,46,46,49,49,53,53,54,55,56,57,57,58,58,59,59,60,61,62,63,64,65,65,66,66,65,65
    db 49,47,47,45,45,46,45,45,48,49,53,54,56,56,58,59,59,61,61,62,62,64,64,65,66,67,68,68,69,70,71,71
    db 51,49,49,47,47,47,47,46,49,50,54,54,57,58,61,62,63,64,65,67,67,69,69,71,72,73,73,74,75,74,72,71
    db 52,50,49,48,48,47,47,47,50,50,54,55,57,58,61,62,64,66,66,68,68,70,71,72,73,75,75,75,76,77,78,79
    db 57,54,54,52,51,51,50,50,52,53,57,57,60,61,64,65,67,69,71,73,73,76,77,79,80,82,82,83,84,82,81,79
    db 58,55,54,52,52,52,51,50,53,54,57,57,60,61,64,66,67,70,71,73,74,77,77,79,81,82,83,83,85,85,86,87
    db 63,60,59,57,57,56,55,54,57,57,60,61,64,65,67,69,71,73,75,77,78,82,82,85,86,89,89,90,91,91,89,87
    db 64,61,60,58,57,57,56,55,57,58,61,61,64,65,68,69,71,74,75,78,78,82,83,86,87,90,90,91,92,93,94,95
    db 67,63,63,60,60,59,58,57,59,60,62,63,65,66,69,70,73,74,77,78,81,83,85,87,88,92,92,94,94,96,95,95
    db 67,64,64,61,61,60,60,58,58,61,61,64,64,67,67,70,71,74,74,78,78,82,82,86,86,90,90,95,95,96,96,98
    db 32,31,31,31,31,32,32,32,32,34,34,36,36,39,39,44,44,48,48,53,53,58,58,65,65,71,71,79,79,82,82,87
    db 31,32,32,32,32,32,32,33,33,34,34,34,34,37,37,41,41,45,45,49,49,54,54,60,60,65,65,72,72,75,75,79
    db 31,32,32,32,32,32,32,33,33,34,34,34,34,37,37,41,41,45,45,49,49,54,54,60,60,65,65,72,72,75,75,79
    db 32,32,32,33,33,34,34,35,35,37,37,38,38,40,40,43,43,46,46,50,50,54,54,58,58,63,63,70,70,72,72,76
    db 32,32,32,33,33,34,34,35,35,37,37,38,38,40,40,43,43,46,46,50,50,54,54,58,58,63,63,70,70,72,72,76
    db 36,35,35,34,34,36,36,38,38,42,42,48,48,50,50,53,53,56,56,60,60,63,63,68,68,73,73,79,79,81,81,84
    db 36,35,35,34,34,36,36,38,38,42,42,48,48,50,50,53,53,56,56,60,60,63,63,68,68,73,73,79,79,81,81,84
    db 44,42,42,41,41,42,42,42,42,48,48,54,54,58,58,63,63,67,67,71,71,75,75,79,79,84,84,90,90,92,92,96
    db 44,42,42,41,41,42,42,42,42,48,48,54,54,58,58,63,63,67,67,71,71,75,75,79,79,84,84,90,90,92,92,96
    db 53,51,51,49,49,50,50,49,49,54,54,60,60,65,65,71,71,76,76,82,82,87,87,92,92,97,97,104,104,106,106,109
    db 53,51,51,49,49,50,50,49,49,54,54,60,60,65,65,71,71,76,76,82,82,87,87,92,92,97,97,104,104,106,106,109
    db 65,62,62,59,59,59,59,58,58,63,63,68,68,73,73,79,79,85,85,92,92,98,98,105,105,111,111,118,118,121,121,124
    db 65,62,62,59,59,59,59,58,58,63,63,68,68,73,73,79,79,85,85,92,92,98,98,105,105,111,111,118,118,121,121,124
    db 79,75,75,72,72,71,71,69,69,73,73,78,78,84,84,90,90,96,96,103,103,110,110,118,118,125,125,133,133,136,136,141
    db 79,75,75,72,72,71,71,69,69,73,73,78,78,84,84,90,90,96,96,103,103,110,110,118,118,125,125,133,133,136,136,141
    db 87,82,82,78,78,77,77,75,75,79,79,84,84,89,89,95,95,102,102,109,109,116,116,124,124,132,132,141,141,144,144,149
    db 32,31,31,30,30,33,33,37,37,42,42,49,49,48,48,49,49,50,50,52,52,54,54,57,57,60,60,63,63,64,64,66
    db 31,31,31,32,32,36,36,40,40,43,43,46,46,46,46,45,45,46,46,48,48,50,50,52,52,54,54,57,57,59,59,60
    db 31,31,31,32,32,36,36,40,40,43,43,46,46,46,46,45,45,46,46,48,48,50,50,52,52,54,54,57,57,59,59,60
    db 37,38,38,40,40,43,43,47,47,47,47,48,48,47,47,46,46,46,46,47,47,49,49,50,50,52,52,55,55,56,56,57
    db 37,38,38,40,40,43,43,47,47,47,47,48,48,47,47,46,46,46,46,47,47,49,49,50,50,52,52,55,55,56,56,57
    db 48,47,47,46,46,47,47,47,47,50,50,53,53,53,53,53,53,54,54,54,54,55,55,56,56,58,58,60,60,61,61,63
    db 48,47,47,46,46,47,47,47,47,50,50,53,53,53,53,53,53,54,54,54,54,55,55,56,56,58,58,60,60,61,61,63
    db 49,47,47,45,45,46,46,45,45,49,49,53,53,56,56,58,58,59,59,61,61,62,62,64,64,65,65,67,67,68,68,69
    db 49,47,47,45,45,46,46,45,45,49,49,53,53,56,56,58,58,59,59,61,61,62,62,64,64,65,65,67,67,68,68,69
    db 52,50,50,48,48,47,47,47,47,50,50,54,54,57,57,61,61,64,64,66,66,68,68,70,70,72,72,75,75,75,75,77
    db 52,50,50,48,48,47,47,47,47,50,50,54,54,57,57,61,61,64,64,66,66,68,68,70,70,72,72,75,75,75,75,77
    db 57,54,54,52,52,51,51,50,50,53,53,57,57,60,60,64,64,67,67,71,71,73,73,76,76,79,79,82,82,83,83,84
    db 57,54,54,52,52,51,51,50,50,53,53,57,57,60,60,64,64,67,67,71,71,73,73,76,76,79,79,82,82,83,83,84
    db 63,60,60,57,57,56,56,54,54,57,57,60,60,64,64,67,67,71,71,75,75,78,78,82,82,85,85,89,89,90,90,92
    db 63,60,60,57,57,56,56,54,54,57,57,60,60,64,64,67,67,71,71,75,75,78,78,82,82,85,85,89,89,90,90,92
    db 66,63,63,60,60,59,59,57,57,60,60,62,62,66,66,69,69,73,73,77,77,80,80,84,84,88,88,92,92,93,93,95
    db 32,31,31,31,31,31,32,32,32,32,34,34,35,36,38,39,41,44,44,48,48,53,53,57,58,61,65,67,71,72,79,79
    db 31,32,32,32,32,32,32,32,32,33,34,34,34,35,36,38,39,41,42,45,45,49,50,53,54,57,60,62,66,66,73,73
    db 31,32,32,32,32,32,32,32,33,33,34,34,34,34,36,37,39,41,42,45,45,49,49,52,54,57,60,61,65,66,72,72
    db 32,32,32,32,32,33,33,34,34,34,36,36,37,37,38,40,41,42,43,46,46,49,50,52,54,56,59,60,64,64,71,71
    db 32,32,32,32,33,33,34,34,35,35,37,37,38,38,40,40,41,43,43,46,46,49,50,52,54,56,58,60,63,64,70,70
    db 34,34,34,33,33,34,35,35,37,37,39,39,42,43,44,45,46,48,48,51,51,54,54,57,58,60,63,64,68,68,74,74
    db 36,35,35,35,34,35,36,37,38,39,42,42,47,48,49,50,51,53,54,56,56,59,60,62,63,66,68,69,73,73,79,79
    db 38,37,37,36,36,37,38,38,39,40,44,44,48,49,51,52,54,56,56,59,59,62,63,65,67,69,71,72,76,76,82,82
    db 44,42,42,41,41,41,42,42,42,43,48,48,52,54,56,58,60,63,64,67,67,71,71,74,75,77,79,81,84,85,90,90
    db 44,43,43,42,41,42,43,43,43,44,48,48,53,54,57,58,60,64,64,67,67,71,72,75,76,78,80,82,85,86,91,91
    db 53,51,51,50,49,49,50,49,49,50,54,54,59,60,63,65,67,71,72,76,76,81,82,85,87,89,92,94,97,98,104,104
    db 53,51,51,50,49,49,50,49,49,50,54,54,59,60,63,65,67,71,72,76,76,81,82,85,87,89,92,94,97,98,104,104
    db 62,60,59,58,57,57,57,56,56,56,61,61,65,66,69,71,74,78,79,83,83,89,90,94,95,98,102,103,108,108,115,115
    db 65,62,62,60,59,59,59,59,58,58,63,63,67,68,71,73,76,79,81,85,85,91,92,96,98,101,105,106,111,111,118,118
    db 73,70,69,67,66,66,65,65,64,64,69,69,73,74,77,79,81,85,86,91,91,98,99,103,105,108,112,114,119,119,127,127
    db 79,75,75,73,72,71,71,70,69,69,73,73,77,78,81,84,86,90,91,96,96,103,103,108,110,114,118,120,125,125,133,133
    db 32,31,31,30,30,32,33,34,37,37,42,42,47,49,48,48,48,49,49,50,50,52,52,53,54,55,57,58,60,60,63,63
    db 31,31,31,32,32,33,35,37,40,40,43,43,46,47,46,46,46,45,46,47,47,48,48,50,50,51,52,53,55,55,58,58
    db 31,31,31,32,32,34,36,37,40,40,43,43,46,46,46,46,45,45,45,46,46,48,48,49,50,51,52,53,54,55,57,57
    db 35,36,36,37,37,39,40,42,45,45,46,46,47,47,47,46,46,45,46,46,46,47,47,48,49,50,51,51,53,53,56,56
    db 37,38,38,39,40,41,43,44,47,47,47,47,48,48,47,47,46,46,46,46,46,47,47,48,49,49,50,51,52,53,55,55
    db 42,42,42,42,42,44,45,45,47,47,48,48,50,50,50,50,49,49,49,50,50,50,50,51,52,52,53,54,55,55,58,58
    db 48,47,47,46,46,46,47,47,47,48,50,50,52,53,53,53,53,53,53,54,54,54,54,55,55,56,56,57,58,59,60,60
    db 48,47,47,46,46,46,46,47,47,47,50,50,52,53,53,54,54,55,55,55,55,56,56,57,57,58,58,59,60,60,62,62
    db 49,47,47,46,45,45,46,45,45,46,49,49,53,53,55,56,57,58,58,59,59,61,61,62,62,63,64,64,65,65,67,67
    db 49,47,47,46,45,45,46,46,46,46,49,49,53,54,55,56,57,59,59,60,60,61,61,62,63,63,64,65,66,66,68,68
    db 52,50,50,48,48,48,47,47,47,47,50,50,53,54,56,57,59,61,62,64,64,66,66,68,68,69,70,71,72,73,75,75
    db 52,50,50,48,48,48,47,47,47,47,50,50,53,54,56,57,59,61,62,64,64,66,66,68,68,69,70,71,72,73,75,75
    db 56,54,53,52,51,51,50,50,49,49,53,53,55,56,58,59,61,63,64,66,66,69,70,71,72,74,75,76,77,78,80,80
    db 57,54,54,52,52,51,51,51,50,50,53,53,56,57,58,60,61,64,64,67,67,70,71,72,73,75,76,77,79,79,82,82
    db 61,58,57,56,55,54,54,53,52,53,56,56,58,59,61,62,63,66,66,69,69,72,73,75,76,78,79,80,82,83,86,86
    db 63,60,60,58,57,57,56,55,54,55,57,57,60,60,62,64,65,67,68,71,71,74,75,77,78,80,82,83,85,85,89,89
    db 32,31,31,31,31,31,31,32,32,32,32,33,34,34,36,36,38,39,41,44,44,47,48,50,53,53,57,58,61,65,65,70
    db 31,32,32,32,32,32,32,32,32,32,32,33,34,34,35,35,37,38,39,41,41,44,45,47,50,50,54,55,57,61,61,65
    db 31,32,32,32,32,32,32,32,32,33,33,33,34,34,34,34,37,37,39,41,41,44,45,46,49,49,53,54,56,60,60,64
    db 31,32,32,32,32,32,33,33,33,34,34,35,35,35,36,36,38,39,40,42,42,44,45,47,50,50,53,54,56,59,59,63
    db 32,32,32,32,33,33,34,34,34,35,35,36,37,37,38,38,40,40,41,43,43,45,46,47,50,50,53,54,56,58,58,62
    db 32,32,32,32,33,33,34,34,34,35,35,36,37,37,38,38,40,40,41,43,43,45,46,47,50,50,53,54,56,58,58,62
    db 35,35,35,34,34,34,35,36,36,37,37,40,41,43,46,46,47,48,49,51,51,53,54,55,57,57,60,61,63,66,66,70
    db 36,35,35,35,34,34,36,36,37,38,38,41,42,44,48,48,50,50,51,53,53,56,56,58,60,60,63,63,65,68,68,72
    db 39,38,38,37,37,37,38,38,39,40,40,43,44,46,50,50,52,53,54,57,57,59,60,61,64,64,67,68,69,72,72,76
    db 44,42,42,41,41,41,42,42,42,42,42,46,48,50,54,54,57,58,60,63,63,66,67,68,71,71,74,75,77,79,79,83
    db 44,42,42,41,41,41,42,42,42,42,42,46,48,50,54,54,57,58,60,63,63,66,67,68,71,71,74,75,77,79,79,83
    db 51,49,49,48,47,47,48,48,48,48,48,52,53,55,58,58,62,63,66,69,69,73,74,76,79,79,83,84,86,89,89,93
    db 53,52,51,50,49,49,49,50,49,49,49,53,54,56,60,60,64,65,67,71,71,75,76,78,82,82,86,87,89,92,92,96
    db 58,56,55,54,53,53,53,53,53,52,52,56,57,59,63,63,67,68,70,74,74,78,79,82,86,86,90,91,93,97,97,101
    db 65,63,62,61,59,59,59,59,58,58,58,62,63,65,68,68,72,73,76,79,79,84,85,88,92,92,97,98,100,105,105,109
    db 65,63,62,61,59,59,59,59,58,58,58,62,63,65,68,68,72,73,76,79,79,84,85,88,92,92,97,98,100,105,105,109
    db 32,31,31,31,30,30,33,33,35,37,37,41,42,44,49,49,48,48,48,49,49,50,50,51,52,52,54,54,55,57,57,59
    db 31,31,31,31,32,32,34,35,37,39,39,42,42,44,47,47,46,46,46,46,46,47,47,48,48,48,50,51,51,53,53,55
    db 31,31,31,32,32,32,35,36,37,40,40,42,43,44,46,46,46,46,45,45,45,46,46,47,48,48,49,50,51,52,52,54
    db 33,34,34,34,35,35,37,38,40,43,43,44,44,45,47,47,46,46,46,45,45,46,46,47,47,47,49,49,50,51,51,53
    db 37,38,38,39,40,40,42,43,44,47,47,47,47,47,48,48,47,47,46,46,46,46,46,47,47,47,48,49,49,50,50,52
    db 37,38,38,39,40,40,42,43,44,47,47,47,47,47,48,48,47,47,46,46,46,46,46,47,47,47,48,49,49,50,50,52
    db 45,45,45,45,44,44,46,46,46,47,47,49,49,50,52,52,51,51,51,51,51,52,52,52,53,53,54,54,54,55,55,57
    db 48,47,47,46,46,46,47,47,47,47,47,49,50,51,53,53,53,53,53,53,53,54,54,54,54,54,55,55,56,56,56,58
    db 48,47,47,46,45,45,46,46,46,47,47,49,50,51,53,53,54,54,54,55,55,56,56,56,57,57,58,58,58,59,59,61
    db 49,47,47,46,45,45,45,46,45,45,45,48,49,51,53,53,55,56,57,58,58,59,59,60,61,61,62,62,63,64,64,65
    db 49,47,47,46,45,45,45,46,45,45,45,48,49,51,53,53,55,56,57,58,58,59,59,60,61,61,62,62,63,64,64,65
    db 51,50,49,48,47,47,47,47,47,46,46,49,50,52,54,54,56,57,58,61,61,62,63,64,65,65,67,67,68,69,69,70
    db 52,50,50,49,48,48,47,47,47,47,47,50,50,52,54,54,57,57,59,61,61,63,64,65,66,66,68,68,69,70,70,72
    db 54,52,51,51,49,49,49,49,48,48,48,51,51,53,55,55,58,58,60,62,62,64,65,66,68,68,70,70,71,73,73,74
    db 57,55,54,53,52,52,51,51,51,50,50,52,53,54,57,57,59,60,61,64,64,66,67,68,71,71,73,73,74,76,76,78
    db 57,55,54,53,52,52,51,51,51,50,50,52,53,54,57,57,59,60,61,64,64,66,67,68,71,71,73,73,74,76,76,78
    db 32,31,31,31,31,31,31,32,32,32,32,32,32,34,34,35,36,36,38,39,39,42,44,44,47,48,49,53,53,55,58,58
    db 31,32,32,32,32,32,32,32,32,32,32,32,33,34,34,34,35,35,37,38,38,40,42,42,45,46,47,50,51,52,55,55
    db 31,32,32,32,32,32,32,32,32,32,33,33,33,34,34,34,34,34,36,37,37,40,41,41,44,45,46,49,49,51,54,54
    db 31,32,32,32,32,32,32,32,33,33,33,33,33,34,34,34,35,35,37,38,38,40,41,41,44,45,46,49,49,51,54,54
    db 32,32,32,32,32,32,33,33,34,34,35,35,35,36,36,37,37,37,39,40,40,42,42,43,45,46,47,49,50,51,54,54
    db 32,32,32,32,32,33,33,34,34,34,35,35,36,37,37,37,38,38,40,40,40,42,43,43,45,46,47,49,50,51,54,54
    db 32,33,33,33,33,33,33,34,34,35,36,36,36,38,38,39,40,40,41,42,42,44,45,45,47,48,48,51,51,53,55,55
    db 35,35,35,35,34,34,35,36,36,37,38,38,39,42,42,44,47,47,48,49,49,51,52,52,54,55,56,58,59,60,62,62
    db 36,35,35,35,35,34,35,36,36,37,38,38,40,42,42,45,48,48,49,50,50,52,53,54,56,56,57,59,60,61,63,63
    db 38,37,37,37,36,36,36,38,38,38,39,39,41,44,44,46,49,49,51,52,52,55,56,56,58,59,60,62,63,64,67,67
    db 44,43,42,42,41,41,41,42,42,42,42,42,44,48,48,50,54,54,56,58,58,61,63,63,66,67,67,71,71,72,75,75
    db 44,43,42,42,41,41,41,42,42,42,42,42,44,48,48,50,54,54,56,58,58,61,63,63,66,67,67,71,71,72,75,75
    db 47,46,45,45,44,44,44,45,45,45,45,45,47,50,50,53,56,56,58,60,60,64,66,66,69,70,71,74,75,76,79,79
    db 53,52,51,51,49,49,49,49,50,49,49,49,51,54,54,57,60,60,63,65,65,69,71,72,75,76,77,81,82,83,87,87
    db 53,52,51,51,49,49,49,49,50,49,49,49,51,54,54,57,60,60,63,65,65,69,71,72,75,76,77,81,82,83,87,87
    db 59,57,56,56,54,54,54,54,54,54,53,53,55,58,58,61,64,64,67,69,69,73,75,76,79,80,81,86,87,88,92,92
    db 32,31,31,31,30,30,31,33,33,34,37,37,39,42,42,45,49,49,48,48,48,49,49,49,50,50,51,52,52,53,54,54
    db 31,31,31,31,31,31,32,35,35,36,39,39,40,42,42,45,47,47,47,46,46,46,46,46,47,48,48,49,49,50,51,51
    db 31,31,31,31,32,32,33,35,36,37,40,40,41,43,43,44,46,46,46,46,46,45,45,45,46,46,47,48,48,48,50,50
    db 31,32,32,32,32,33,33,36,36,37,41,41,42,43,43,45,47,47,46,46,46,45,45,45,46,46,47,48,48,48,50,50
    db 35,36,37,37,38,38,38,41,41,42,45,45,46,46,46,47,48,48,47,46,46,46,45,46,46,46,47,47,47,48,49,49
    db 37,38,38,38,39,40,40,43,43,44,47,47,47,47,47,47,48,48,47,47,47,46,46,46,46,46,47,47,47,48,49,49
    db 38,39,40,40,40,41,41,43,44,45,47,47,47,48,48,48,49,49,48,48,48,47,47,47,48,48,48,48,48,49,50,50
    db 47,46,46,46,45,45,45,46,46,47,47,47,48,50,50,51,52,52,52,52,52,52,52,52,53,53,53,53,53,54,55,55
    db 48,47,47,47,46,46,46,47,47,47,47,47,48,50,50,51,53,53,53,53,53,53,53,53,54,54,54,54,54,54,55,55
    db 48,47,47,47,46,46,46,46,46,47,47,47,48,50,50,51,53,53,53,54,54,54,55,55,55,55,55,56,56,56,57,57
    db 49,48,47,47,45,45,45,45,46,45,45,45,47,49,49,51,53,53,55,56,56,57,58,58,59,59,60,61,61,61,62,62
    db 49,48,47,47,45,45,45,45,46,45,45,45,47,49,49,51,53,53,55,56,56,57,58,58,59,59,60,61,61,61,62,62
    db 50,49,48,48,46,46,46,46,46,46,46,46,47,50,50,52,54,54,55,56,56,58,59,60,61,61,61,63,63,63,65,65
    db 52,50,50,50,48,48,48,47,47,47,47,47,48,50,50,52,54,54,56,57,57,60,61,61,63,64,64,66,66,67,68,68
    db 52,50,50,50,48,48,48,47,47,47,47,47,48,50,50,52,54,54,56,57,57,60,61,61,63,64,64,66,66,67,68,68
    db 54,53,52,52,50,50,50,49,49,49,48,48,50,52,52,54,55,55,57,59,59,61,62,63,65,65,66,68,68,69,71,71
    db 32,31,31,31,31,31,31,31,31,32,32,32,32,32,32,34,34,34,35,36,36,38,39,39,41,44,44,44,47,48,48,51
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,33,34,34,34,35,35,35,37,38,38,40,42,42,43,45,46,46,49
    db 31,32,32,32,32,32,32,32,32,32,32,32,33,33,33,34,34,34,34,34,34,36,37,37,39,41,41,42,44,45,45,47
    db 31,32,32,32,32,32,32,32,32,32,32,32,33,33,33,34,34,34,34,34,34,36,37,37,39,41,41,42,44,45,45,47
    db 31,32,32,32,32,32,32,32,33,33,33,33,34,34,34,35,35,35,36,36,36,37,39,39,40,42,42,42,44,45,45,48
    db 32,32,32,32,32,33,33,33,34,34,34,35,35,35,36,37,37,37,38,38,38,40,40,40,41,43,43,43,45,46,46,48
    db 32,32,32,32,32,33,33,33,34,34,34,35,35,35,36,37,37,37,38,38,38,40,40,40,41,43,43,43,45,46,46,48
    db 32,33,33,33,33,33,33,33,34,34,34,35,36,36,36,38,38,38,39,40,40,41,42,42,43,45,45,45,47,48,48,50
    db 35,35,35,35,34,34,34,34,35,36,36,37,37,37,39,41,41,42,45,46,46,47,48,48,49,51,51,51,53,54,54,56
    db 36,35,35,35,35,34,34,35,36,36,36,37,38,38,40,42,42,43,47,48,48,49,50,50,51,53,53,54,56,56,56,58
    db 36,35,35,35,35,34,34,35,36,36,36,37,38,38,40,42,42,43,47,48,48,49,50,50,51,53,53,54,56,56,56,58
    db 40,39,39,39,39,38,38,38,39,39,39,40,41,41,42,45,45,46,50,51,51,53,54,54,56,59,59,59,61,62,62,64
    db 44,43,42,42,41,41,41,41,42,42,42,42,42,42,44,48,48,49,52,54,54,56,58,58,60,63,63,64,66,67,67,69
    db 44,43,42,42,41,41,41,41,42,42,42,42,42,42,44,48,48,49,52,54,54,56,58,58,60,63,63,64,66,67,67,69
    db 47,46,45,45,45,44,44,44,44,45,45,45,45,45,47,50,50,51,55,56,56,58,60,60,62,66,66,67,69,70,70,73
    db 53,52,51,51,50,49,49,49,49,50,50,49,49,49,51,54,54,55,59,60,60,63,65,65,67,71,71,72,75,76,76,79
    db 32,31,31,31,31,30,30,31,33,33,33,35,37,37,39,42,42,43,47,49,49,48,48,48,48,49,49,49,50,50,50,51
    db 31,31,31,31,31,31,31,32,34,35,35,37,39,39,40,42,42,43,46,47,47,47,47,47,47,46,46,47,48,48,48,49
    db 31,31,31,31,32,32,32,33,35,36,36,38,40,40,41,43,43,43,46,46,46,46,46,46,45,45,45,45,46,46,46,47
    db 31,31,31,31,32,32,32,33,35,36,36,38,40,40,41,43,43,43,46,46,46,46,46,46,45,45,45,45,46,46,46,47
    db 33,33,34,34,34,35,35,35,37,38,38,41,43,43,43,44,44,45,46,47,47,46,46,46,46,45,45,45,46,46,46,47
    db 37,38,38,38,39,40,40,40,42,43,43,45,47,47,47,47,47,47,48,48,48,47,47,47,46,46,46,46,46,46,46,47
    db 37,38,38,38,39,40,40,40,42,43,43,45,47,47,47,47,47,47,48,48,48,47,47,47,46,46,46,46,46,46,46,47
    db 38,39,40,40,40,41,41,41,43,44,44,46,47,47,47,48,48,48,48,49,49,48,48,48,47,47,47,47,48,48,48,48
    db 45,45,45,45,45,44,44,45,46,46,46,47,47,47,48,49,49,50,51,52,52,52,51,51,51,51,51,52,52,52,52,52
    db 48,47,47,47,46,46,46,46,47,47,47,47,47,47,48,50,50,50,52,53,53,53,53,53,53,53,53,53,54,54,54,54
    db 48,47,47,47,46,46,46,46,47,47,47,47,47,47,48,50,50,50,52,53,53,53,53,53,53,53,53,53,54,54,54,54
    db 49,48,47,47,46,45,45,45,46,46,46,46,46,46,47,49,49,50,52,53,53,54,54,54,55,56,56,56,57,57,57,58
    db 49,48,47,47,46,45,45,45,45,46,46,45,45,45,47,49,49,50,53,53,53,55,56,56,57,58,58,58,59,59,59,60
    db 49,48,47,47,46,45,45,45,45,46,46,45,45,45,47,49,49,50,53,53,53,55,56,56,57,58,58,58,59,59,59,60
    db 50,49,48,48,47,46,46,46,46,46,46,46,46,46,47,50,50,50,53,54,54,55,56,56,57,59,59,60,61,61,61,62
    db 52,51,50,50,49,48,48,48,47,47,47,47,47,47,48,50,50,51,53,54,54,56,57,57,59,61,61,62,63,64,64,65
    db 32,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,33,34,34,34,35,36,36,36,37,39,39,39,41,44,44
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,34,34,34,34,35,35,35,37,38,38,38,40,42,42
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,34,34,34,34,34,34,34,36,37,37,37,39,41,41
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,34,34,34,34,34,34,34,36,37,37,37,39,41,41
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,34,34,34,34,34,34,34,36,37,37,37,39,41,41
    db 32,32,32,32,32,32,32,32,32,33,33,33,33,33,34,34,34,34,35,35,35,36,36,36,36,38,39,39,39,40,42,42
    db 32,32,32,32,32,32,33,33,33,33,34,34,34,34,35,35,35,36,37,37,37,37,38,38,38,39,40,40,40,42,43,43
    db 32,32,32,32,32,32,33,33,33,33,34,34,34,34,35,35,35,36,37,37,37,37,38,38,38,39,40,40,40,42,43,43
    db 32,32,32,32,32,32,33,33,33,33,34,34,34,34,35,35,35,36,37,37,37,37,38,38,38,39,40,40,40,42,43,43
    db 34,34,34,34,34,34,33,33,33,34,35,35,35,36,37,37,37,38,39,39,39,41,43,43,43,44,45,45,45,46,48,48
    db 36,35,35,35,35,35,34,34,34,35,36,36,36,37,38,38,38,40,42,42,42,45,48,48,48,49,50,50,50,52,53,53
    db 36,35,35,35,35,35,34,34,34,35,36,36,36,37,38,38,38,40,42,42,42,45,48,48,48,49,50,50,50,52,53,53
    db 36,35,35,35,35,35,34,34,34,35,36,36,36,37,38,38,38,40,42,42,42,45,48,48,48,49,50,50,50,52,53,53
    db 39,39,38,38,38,38,37,37,37,38,39,39,39,40,40,40,40,42,45,45,45,47,51,51,51,52,54,54,54,56,58,58
    db 44,43,42,42,42,41,41,41,41,41,42,42,42,42,42,42,42,45,48,48,48,50,54,54,54,56,58,58,58,60,63,63
    db 44,43,42,42,42,41,41,41,41,41,42,42,42,42,42,42,42,45,48,48,48,50,54,54,54,56,58,58,58,60,63,63
    db 32,31,31,31,31,31,30,30,30,32,33,33,33,35,37,37,37,39,42,42,42,45,49,49,49,48,48,48,48,48,49,49
    db 31,31,31,31,31,31,31,31,31,33,34,34,34,36,38,38,38,40,42,42,42,45,48,48,48,47,47,47,47,47,47,47
    db 31,31,31,31,31,32,32,32,32,34,36,36,36,38,40,40,40,41,43,43,43,44,46,46,46,46,46,46,46,45,45,45
    db 31,31,31,31,31,32,32,32,32,34,36,36,36,38,40,40,40,41,43,43,43,44,46,46,46,46,46,46,46,45,45,45
    db 31,31,31,31,31,32,32,32,32,34,36,36,36,38,40,40,40,41,43,43,43,44,46,46,46,46,46,46,46,45,45,45
    db 33,34,34,34,34,35,35,35,35,37,39,39,39,41,43,43,43,44,45,45,45,46,47,47,47,47,46,46,46,46,45,45
    db 37,37,38,38,38,39,40,40,40,41,43,43,43,45,47,47,47,47,47,47,47,47,48,48,48,47,47,47,47,46,46,46
    db 37,37,38,38,38,39,40,40,40,41,43,43,43,45,47,47,47,47,47,47,47,47,48,48,48,47,47,47,47,46,46,46
    db 37,37,38,38,38,39,40,40,40,41,43,43,43,45,47,47,47,47,47,47,47,47,48,48,48,47,47,47,47,46,46,46
    db 42,42,42,42,42,42,42,42,42,44,45,45,45,46,47,47,47,48,48,48,48,49,50,50,50,50,50,50,50,49,49,49
    db 48,47,47,47,47,46,46,46,46,46,47,47,47,47,47,47,47,49,50,50,50,51,53,53,53,53,53,53,53,53,53,53
    db 48,47,47,47,47,46,46,46,46,46,47,47,47,47,47,47,47,49,50,50,50,51,53,53,53,53,53,53,53,53,53,53
    db 48,47,47,47,47,46,46,46,46,46,47,47,47,47,47,47,47,49,50,50,50,51,53,53,53,53,53,53,53,53,53,53
    db 48,48,47,47,47,46,45,45,45,46,46,46,46,46,46,46,46,48,50,50,50,51,53,53,53,54,54,54,54,55,56,56
    db 49,48,47,47,47,46,45,45,45,45,46,46,46,45,45,45,45,47,49,49,49,51,53,53,53,54,56,56,56,57,58,58
    db 49,48,47,47,47,46,45,45,45,45,46,46,46,45,45,45,45,47,49,49,49,51,53,53,53,54,56,56,56,57,58,58
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,33,34,34,34,34,35,36,36,36,37
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,34,34,34,34,35,35,35,35,36
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,34,34,34,34,34,35,35,35,36
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,34,34,34,34,34,34,34,34,36
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,34,34,34,34,34,34,34,34,36
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,34,34,34,34,34,34,34,34,36
    db 31,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,34,34,34,34,35,35,35,35,35,36,36,36,36,37
    db 32,32,32,32,32,32,32,32,32,32,32,33,33,34,34,34,34,34,35,35,35,35,36,36,36,36,37,37,37,37,37,38
    db 32,32,32,32,32,32,32,32,33,33,33,33,34,34,34,34,34,35,35,35,35,36,36,37,37,37,37,38,38,38,38,39
    db 32,32,32,32,32,32,32,32,33,33,33,33,34,34,34,34,34,35,35,35,35,36,36,37,37,37,37,38,38,38,38,39
    db 32,32,32,32,32,32,32,32,33,33,33,33,34,34,34,34,34,35,35,35,35,36,36,37,37,37,37,38,38,38,38,39
    db 33,33,33,33,33,33,33,33,33,33,33,34,34,35,35,35,35,36,36,36,36,37,38,39,39,39,40,41,42,42,42,42
    db 35,35,35,35,35,35,34,34,34,34,34,35,35,36,36,36,36,37,37,37,37,39,40,41,41,41,43,45,46,46,46,46
    db 36,35,35,35,35,35,35,35,34,34,34,35,36,36,36,36,37,38,38,38,38,40,41,42,42,42,44,47,48,48,48,49
    db 36,35,35,35,35,35,35,35,34,34,34,35,36,36,36,36,37,38,38,38,38,40,41,42,42,42,44,47,48,48,48,49
    db 36,35,35,35,35,35,35,35,34,34,34,35,36,36,36,36,37,38,38,38,38,40,41,42,42,42,44,47,48,48,48,49
    db 32,31,31,31,31,31,31,30,30,30,30,31,33,33,33,33,35,36,37,37,37,39,41,42,42,42,44,47,49,49,49,49
    db 31,31,31,31,31,31,31,31,31,31,31,32,34,34,34,34,36,37,38,38,38,39,41,42,42,42,44,46,48,48,48,48
    db 31,31,31,31,31,31,31,31,32,32,32,33,34,35,35,35,37,38,39,39,39,40,42,42,42,42,44,46,47,47,47,47
    db 31,31,31,31,31,31,32,32,32,32,32,33,35,36,36,36,37,39,40,40,40,41,42,43,43,43,44,46,46,46,46,46
    db 31,31,31,31,31,31,32,32,32,32,32,33,35,36,36,36,37,39,40,40,40,41,42,43,43,43,44,46,46,46,46,46
    db 31,31,31,31,31,31,32,32,32,32,32,33,35,36,36,36,37,39,40,40,40,41,42,43,43,43,44,46,46,46,46,46
    db 33,33,34,34,34,34,34,34,35,35,35,36,37,38,38,38,40,42,43,43,43,43,44,44,44,44,45,46,47,47,47,47
    db 35,36,36,37,37,37,37,38,38,38,38,39,40,41,41,41,43,44,45,45,45,46,46,46,46,46,47,47,48,48,48,47
    db 37,37,38,38,38,38,39,39,40,40,40,41,42,43,43,43,44,46,47,47,47,47,47,47,47,47,47,48,48,48,48,47
    db 37,37,38,38,38,38,39,39,40,40,40,41,42,43,43,43,44,46,47,47,47,47,47,47,47,47,47,48,48,48,48,47
    db 37,37,38,38,38,38,39,39,40,40,40,41,42,43,43,43,44,46,47,47,47,47,47,47,47,47,47,48,48,48,48,47
    db 40,41,41,41,41,41,41,42,42,42,42,43,44,44,44,44,45,47,47,47,47,48,48,48,48,48,49,49,50,50,50,49
    db 45,45,45,45,45,45,45,44,44,44,44,45,46,46,46,46,46,47,47,47,47,48,49,49,49,49,50,51,52,52,52,52
    db 48,48,47,47,47,47,46,46,46,46,46,46,47,47,47,47,47,47,47,47,47,48,49,50,50,50,51,52,53,53,53,53
    db 48,48,47,47,47,47,46,46,46,46,46,46,47,47,47,47,47,47,47,47,47,48,49,50,50,50,51,52,53,53,53,53
    db 48,48,47,47,47,47,46,46,46,46,46,46,47,47,47,47,47,47,47,47,47,48,49,50,50,50,51,52,53,53,53,53
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,33,34,34
    db 31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,34,34
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,34,34
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,34,34
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,34,34
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,34,34
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,34,34
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,33,33,33,33,34,34,34
    db 31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,33,34,34,34,34,34,34,35,35
    db 32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,34,34,34,34,34,34,34,35,35,36,36
    db 32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,34,34,34,34,34,34,35,35,35,35,35,35,36,36,37,37
    db 32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,34,34,34,34,34,34,35,35,35,35,35,35,36,36,37,37
    db 32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,34,34,34,34,34,34,35,35,35,35,35,35,36,36,37,37
    db 32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,34,34,34,34,34,34,35,35,35,35,35,35,36,36,37,37
    db 32,33,33,33,33,33,33,33,33,33,33,33,33,33,33,34,34,34,34,34,34,35,35,36,36,36,36,36,36,37,38,38
    db 34,34,34,34,34,34,34,34,34,33,33,33,33,33,34,34,35,35,35,35,35,35,36,36,37,37,37,37,38,38,39,39
    db 32,31,31,31,31,31,31,31,31,30,30,30,30,30,31,32,33,33,33,33,33,34,35,36,37,37,37,37,39,40,42,42
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,33,34,34,34,34,35,36,37,38,38,38,38,39,41,42,42
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,33,34,35,35,35,35,36,37,38,39,39,39,39,40,41,42,42
    db 31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,33,35,35,35,35,35,37,38,39,40,40,40,40,41,42,43,43
    db 31,31,31,31,31,31,31,31,32,32,32,32,32,32,33,34,35,36,36,36,36,37,38,39,40,40,40,40,41,42,43,43
    db 31,31,31,31,31,31,31,31,32,32,32,32,32,32,33,34,35,36,36,36,36,37,38,39,40,40,40,40,41,42,43,43
    db 31,31,31,31,31,31,31,31,32,32,32,32,32,32,33,34,35,36,36,36,36,37,38,39,40,40,40,40,41,42,43,43
    db 31,31,32,32,32,32,32,32,32,32,33,33,33,33,33,34,35,36,36,36,36,37,39,40,41,41,41,41,42,42,43,43
    db 33,33,33,34,34,34,34,34,34,34,35,35,35,35,35,36,37,38,38,38,38,39,41,42,43,43,43,43,43,44,44,44
    db 35,35,35,36,36,36,36,36,36,37,37,37,37,37,38,39,40,40,40,40,40,42,43,44,45,45,45,45,45,45,46,46
    db 37,37,38,38,38,38,38,38,39,39,40,40,40,40,40,41,42,43,43,43,43,44,45,47,47,47,47,47,47,47,47,47
    db 37,37,38,38,38,38,38,38,39,39,40,40,40,40,40,41,42,43,43,43,43,44,45,47,47,47,47,47,47,47,47,47
    db 37,37,38,38,38,38,38,38,39,39,40,40,40,40,40,41,42,43,43,43,43,44,45,47,47,47,47,47,47,47,47,47
    db 37,37,38,38,38,38,38,38,39,39,40,40,40,40,40,41,42,43,43,43,43,44,45,47,47,47,47,47,47,47,47,47
    db 38,39,39,40,40,40,40,40,40,40,41,41,41,41,41,42,43,44,44,44,44,45,46,47,47,47,47,47,47,47,48,48
    db 42,42,42,42,42,42,42,42,42,42,42,42,42,42,43,44,44,45,45,45,45,45,46,47,47,47,47,47,48,48,48,48
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33
    db 31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,33,33
    db 32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,33,33,33
    db 32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,34,34,34,34,34,34,34
    db 32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,33,34,34,34,34,34,34,34,34
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,31,30,30,30,30,30,30,30,31,31,32,33,33,33,33,33,33,33,34
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,33,34,34,34,34,34,34,34
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,33,34,34,34,34,34,34,34,35
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,33,33,34,35,35,35,35,35,35,35
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,33,34,34,35,35,35,35,35,35,36
    db 31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,33,33,34,35,36,36,36,36,36,36,36
    db 31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,33,33,34,35,36,36,36,36,36,36,36
    db 31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,33,33,34,35,36,36,36,36,36,36,36
    db 31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,33,33,34,35,36,36,36,36,36,36,36
    db 31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,33,33,34,35,36,36,36,36,36,36,36
    db 31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,33,33,34,35,36,36,36,36,36,36,36
    db 32,32,32,32,32,33,33,33,33,33,33,33,33,33,33,33,33,33,33,33,33,34,35,35,36,37,37,37,37,37,37,38
    db 33,33,33,33,34,34,34,34,34,34,34,34,34,34,34,35,35,35,35,35,35,35,36,37,37,38,38,38,38,38,38,39
    db 34,34,34,35,35,35,35,35,35,35,35,35,36,36,36,36,36,36,36,36,36,37,37,38,39,40,40,40,40,40,40,40
    db 35,35,36,36,36,37,37,37,37,37,37,37,37,37,38,38,38,38,38,38,38,38,39,40,40,41,41,41,41,41,41,42
    db 37,37,37,38,38,38,38,38,38,38,38,38,39,39,39,40,40,40,40,40,40,40,41,41,42,43,43,43,43,43,43,44
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,30,30,30,30,30
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,30,30,30
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32
A3_QM_32x32:
    db 32,31,31,31,31,32,34,35,36,39,44,46,48,54,59,62,65,71,80,81,83,88,91,94,97,101,104,107,111,115,119,123
    db 31,32,32,32,32,32,34,34,35,38,42,44,46,51,56,59,62,68,76,77,78,84,86,89,92,95,99,102,105,109,113,116
    db 31,32,32,32,32,32,33,34,34,37,41,42,44,49,54,56,59,65,72,73,75,80,83,86,90,93,97,101,104,108,112,116
    db 31,32,32,32,33,33,34,35,35,38,41,43,45,49,54,56,59,64,72,73,74,79,82,85,88,91,94,97,101,104,107,111
    db 31,32,32,33,33,34,35,36,36,39,42,44,45,50,54,56,59,64,71,72,74,78,81,84,86,89,93,96,100,104,107,111
    db 32,32,32,33,34,35,37,37,38,40,42,44,46,49,53,55,58,63,69,70,72,76,79,82,85,89,93,96,99,102,106,109
    db 34,34,33,34,35,37,39,41,42,45,47,49,51,54,58,60,63,68,74,75,76,80,81,82,84,87,90,93,97,101,105,110
    db 35,34,34,35,36,37,41,43,45,47,50,52,53,57,61,63,65,70,76,77,79,82,84,86,89,91,92,93,96,100,103,107
    db 36,35,34,35,36,38,42,45,48,50,54,55,57,60,64,66,68,73,79,80,81,85,88,90,91,93,96,99,102,103,105,107
    db 39,38,37,38,39,40,45,47,50,54,58,59,61,65,69,71,73,78,84,85,86,91,92,92,95,98,100,101,103,106,110,114
    db 44,42,41,41,42,42,47,50,54,58,63,65,67,71,75,77,79,84,90,91,92,95,95,97,100,101,102,105,109,111,112,114
    db 46,44,42,43,44,44,49,52,55,59,65,67,69,74,78,80,82,87,93,94,95,98,100,103,102,105,108,110,111,113,117,121
    db 48,46,44,45,45,46,51,53,57,61,67,69,71,76,80,83,85,90,96,97,99,103,107,105,108,111,111,113,117,119,120,122
    db 54,51,49,49,50,49,54,57,60,65,71,74,76,82,87,89,92,97,104,105,106,111,110,111,114,113,116,120,120,121,125,130
    db 59,56,54,54,54,53,58,61,64,69,75,78,80,87,92,95,98,103,110,111,113,115,115,119,116,120,122,122,125,129,130,130
    db 62,59,56,56,56,55,60,63,66,71,77,80,83,89,95,98,101,107,114,115,117,119,123,121,125,126,125,129,131,131,135,140
    db 65,62,59,59,59,58,63,65,68,73,79,82,85,92,98,101,105,111,118,119,121,126,127,128,130,130,134,133,135,140,140,140
    db 71,68,65,64,64,63,68,70,73,78,84,87,90,97,103,107,111,117,125,126,128,134,132,136,133,138,137,140,143,142,145,150
    db 80,76,72,72,71,69,74,76,79,84,90,93,96,104,110,114,118,125,134,135,137,139,140,139,143,142,144,146,146,151,152,151
    db 81,77,73,73,72,70,75,77,80,85,91,94,97,105,111,115,119,126,135,137,138,144,147,146,148,149,151,150,156,155,157,163
    db 83,78,75,74,74,72,76,79,81,86,92,95,99,106,113,117,121,128,137,138,140,147,151,156,152,157,155,161,158,162,165,164
    db 88,84,80,79,78,76,80,82,85,91,95,98,103,111,115,119,126,134,139,144,147,152,154,158,163,159,165,163,168,168,169,176
    db 91,86,83,82,81,79,81,84,88,92,95,100,107,110,115,123,127,132,140,147,151,154,159,161,166,171,169,173,173,176,179,177
    db 94,89,86,85,84,82,82,86,90,92,97,103,105,111,119,121,128,136,139,146,156,158,161,166,168,174,179,178,180,183,183,190
    db 97,92,90,88,86,85,84,89,91,95,100,102,108,114,116,125,130,133,143,148,152,163,166,168,174,176,182,187,189,188,193,191
    db 101,95,93,91,89,89,87,91,93,98,101,105,111,113,120,126,130,138,142,149,157,159,171,174,176,183,184,191,195,199,197,204
    db 104,99,97,94,93,93,90,92,96,100,102,108,111,116,122,125,134,137,144,151,155,165,169,179,182,184,191,193,200,204,210,206
    db 107,102,101,97,96,96,93,93,99,101,105,110,113,120,122,129,133,140,146,150,161,163,173,178,187,191,193,200,202,210,214,222
    db 111,105,104,101,100,99,97,96,102,103,109,111,117,120,125,131,135,143,146,156,158,168,173,180,189,195,200,202,210,212,220,224
    db 115,109,108,104,104,102,101,100,103,106,111,113,119,121,129,131,140,142,151,155,162,168,176,183,188,199,204,210,212,220,222,230
    db 119,113,112,107,107,106,105,103,105,110,112,117,120,125,130,135,140,145,152,157,165,169,179,183,193,197,210,214,220,222,231,232
    db 123,116,116,111,111,109,110,107,107,114,114,121,122,130,130,140,140,150,151,163,164,176,177,190,191,204,206,222,224,230,232,242
    db 32,31,30,32,33,36,41,45,49,48,49,50,50,52,54,56,57,60,63,64,65,67,68,69,70,71,72,73,74,75,76,78
    db 31,31,31,33,34,38,42,45,47,47,47,47,48,50,52,53,54,57,60,61,61,63,64,65,66,67,68,69,70,71,72,74
    db 30,31,32,33,35,40,42,44,46,45,45,45,46,47,49,51,52,54,57,58,58,61,62,63,64,66,67,68,70,71,72,74
    db 32,33,33,35,37,41,43,45,47,46,45,46,46,47,49,50,51,54,57,57,58,60,61,62,63,64,65,66,67,68,69,70
    db 33,34,35,37,39,43,45,46,47,46,45,46,46,47,49,50,51,53,56,57,57,59,60,61,62,63,64,65,66,68,69,70
    db 36,38,40,41,43,47,47,47,48,46,45,46,46,47,48,49,50,52,54,55,55,57,58,59,61,62,64,65,66,67,68,69
    db 41,42,42,43,45,47,48,49,50,49,49,49,50,50,52,52,53,55,57,58,58,60,59,59,60,61,61,63,64,66,67,69
    db 45,45,44,45,46,47,49,50,51,51,51,51,52,52,53,54,55,57,59,59,60,61,61,62,63,63,63,63,63,64,65,66
    db 49,47,46,47,47,48,50,51,53,53,53,54,54,54,55,56,56,58,60,61,61,63,64,64,64,64,65,66,66,66,66,66
    db 48,47,45,46,46,46,49,51,53,54,55,56,56,57,58,59,60,61,63,64,64,66,66,65,66,67,67,67,67,68,69,70
    db 49,47,45,45,45,45,49,51,53,55,58,59,60,61,62,63,63,65,67,67,68,69,67,68,69,68,68,69,70,70,70,70
    db 50,47,45,46,46,46,49,51,54,56,59,60,60,62,64,64,65,67,69,69,70,70,71,71,70,70,71,71,71,71,72,74
    db 50,48,46,46,46,46,50,52,54,56,60,60,61,63,65,66,67,68,71,71,71,73,74,72,73,74,73,73,74,74,74,74
    db 52,50,47,47,47,47,50,52,54,57,61,62,63,66,68,69,70,72,75,75,75,77,75,75,76,75,75,76,75,75,76,77
    db 54,52,49,49,49,48,52,53,55,58,62,64,65,68,71,72,73,75,78,78,79,79,78,79,77,78,78,77,78,79,78,78
    db 56,53,51,50,50,49,52,54,56,59,63,64,66,69,72,73,75,77,80,80,81,81,82,80,81,81,79,81,80,79,81,82
    db 57,54,52,51,51,50,53,55,56,60,63,65,67,70,73,75,76,79,82,82,83,85,84,83,84,83,84,82,82,84,83,82
    db 60,57,54,54,53,52,55,57,58,61,65,67,68,72,75,77,79,82,85,85,86,88,86,87,85,86,85,85,86,84,85,86
    db 63,60,57,57,56,54,57,59,60,63,67,69,71,75,78,80,82,85,89,89,90,90,90,89,89,88,88,88,87,88,88,87
    db 64,61,58,57,57,55,58,59,61,64,67,69,71,75,78,80,82,85,89,90,91,92,93,92,92,91,91,90,91,90,90,92
    db 65,61,58,58,57,55,58,60,61,64,68,70,71,75,79,81,83,86,90,91,91,94,94,96,93,94,93,94,92,93,93,92
    db 67,63,61,60,59,57,60,61,63,66,69,70,73,77,79,81,85,88,90,92,94,96,96,97,98,95,97,95,96,95,95,96
    db 68,64,62,61,60,58,59,61,64,66,67,71,74,75,78,82,84,86,90,93,94,96,98,98,99,100,98,99,98,98,98,97
    db 69,65,63,62,61,59,59,62,64,65,68,71,72,75,79,80,83,87,89,92,96,97,98,100,100,101,102,101,101,101,100,102
    db 70,66,64,63,62,61,60,63,64,66,69,70,73,76,77,81,84,85,89,92,93,98,99,100,102,102,103,104,104,103,104,102
    db 71,67,66,64,63,62,61,63,64,67,68,70,74,75,78,81,83,86,88,91,94,95,100,101,102,104,104,105,106,107,105,107
    db 72,68,67,65,64,64,61,63,65,67,68,71,73,75,78,79,84,85,88,91,93,97,98,102,103,104,106,106,108,108,109,107
    db 73,69,68,66,65,65,63,63,66,67,69,71,73,76,77,81,82,85,88,90,94,95,99,101,104,105,106,109,108,110,111,112
    db 74,70,70,67,66,66,64,63,66,67,70,71,74,75,78,80,82,86,87,91,92,96,98,101,104,106,108,108,111,111,112,113
    db 75,71,71,68,68,67,66,64,66,68,70,71,74,75,79,79,84,84,88,90,93,95,98,101,103,107,108,110,111,113,113,115
    db 76,72,72,69,69,68,67,65,66,69,70,72,74,76,78,81,83,85,88,90,93,95,98,100,104,105,109,111,112,113,116,115
    db 78,74,74,70,70,69,69,66,66,70,70,74,74,77,78,82,82,86,87,92,92,96,97,102,102,107,107,112,113,115,115,118
    db 32,31,31,31,31,32,32,34,36,38,39,44,47,49,54,59,61,65,71,76,80,83,86,89,92,95,98,101,104,108,111,114
    db 31,32,32,32,32,32,33,34,35,37,38,42,45,47,51,56,58,62,68,72,76,78,82,85,88,90,93,96,99,102,105,109
    db 31,32,32,32,32,32,33,33,34,36,37,41,44,46,50,54,56,60,65,70,73,76,79,82,85,88,91,95,98,101,105,109
    db 31,32,32,32,32,33,33,34,35,36,38,41,44,45,49,54,56,59,65,69,72,75,78,81,84,86,89,92,95,98,101,104
    db 31,32,32,32,33,34,34,35,36,38,39,42,45,46,50,54,56,59,64,68,71,74,77,79,82,85,88,91,94,97,100,104
    db 32,32,32,33,34,35,36,37,38,39,40,42,45,46,49,53,55,58,63,66,69,72,74,78,81,84,87,90,93,96,99,102
    db 32,33,33,33,34,36,36,38,40,41,42,44,47,48,51,55,57,60,65,68,71,73,76,78,80,82,85,88,91,95,98,102
    db 34,34,33,34,35,37,38,39,42,44,45,47,50,51,54,58,60,63,68,71,74,76,79,82,85,86,87,88,90,93,96,99
    db 36,35,34,35,36,38,40,42,48,50,50,54,56,57,60,64,65,68,73,76,79,81,84,86,86,88,90,93,95,97,98,100
    db 38,37,36,36,38,39,41,44,50,51,52,56,58,60,63,67,68,71,76,79,82,84,87,87,90,93,94,95,96,100,103,106
    db 39,38,37,38,39,40,42,45,50,52,54,58,60,62,65,69,70,73,78,81,84,86,89,92,95,95,96,99,102,104,105,106
    db 44,42,41,41,42,42,44,47,54,56,58,63,66,68,71,75,77,79,84,88,90,92,95,97,97,99,102,103,103,106,109,113
    db 47,45,44,44,45,45,47,50,56,58,60,66,69,71,75,79,81,84,89,92,95,97,100,100,102,105,104,106,109,111,112,113
    db 49,47,46,45,46,46,48,51,57,60,62,68,71,73,77,81,83,87,92,95,98,100,103,105,107,106,109,112,112,113,117,120
    db 54,51,50,49,50,49,51,54,60,63,65,71,75,77,82,87,89,92,97,101,104,106,109,112,110,113,114,114,117,121,121,121
    db 59,56,54,54,54,53,55,58,64,67,69,75,79,81,87,92,94,98,103,107,110,113,116,114,117,118,117,121,122,122,125,129
    db 61,58,56,56,56,55,57,60,65,68,70,77,81,83,89,94,97,101,106,110,113,116,119,120,122,121,126,124,125,130,130,130
    db 65,62,60,59,59,58,60,63,68,71,73,79,84,87,92,98,101,105,111,115,118,121,124,128,125,129,128,131,133,132,135,139
    db 71,68,65,65,64,63,65,68,73,76,78,84,89,92,97,103,106,111,117,122,125,128,131,131,134,132,134,136,136,140,141,140
    db 76,72,70,69,68,66,68,71,76,79,81,88,92,95,101,107,110,115,122,127,130,133,136,136,138,139,141,140,145,143,146,151
    db 80,76,73,72,71,69,71,74,79,82,84,90,95,98,104,110,113,118,125,130,134,137,140,146,142,146,145,149,146,150,152,151
    db 83,78,76,75,74,72,73,76,81,84,86,92,97,100,106,113,116,121,128,133,137,140,144,147,152,148,154,151,156,155,156,162
    db 86,82,79,78,77,74,76,79,84,87,89,95,100,103,109,116,119,124,131,136,140,144,147,150,154,159,157,160,160,162,165,162
    db 89,85,82,81,79,78,78,82,86,87,92,97,100,105,112,114,120,128,131,136,146,147,150,155,156,161,166,165,167,169,169,175
    db 92,88,85,84,82,81,80,85,86,90,95,97,102,107,110,117,122,125,134,138,142,152,154,156,162,163,168,173,174,174,178,176
    db 95,90,88,86,85,84,82,86,88,93,95,99,105,106,113,118,121,129,132,139,146,148,159,161,163,169,170,176,180,183,181,187
    db 98,93,91,89,88,87,85,87,90,94,96,102,104,109,114,117,126,128,134,141,145,154,157,166,168,170,176,178,184,188,193,188
    db 101,96,95,92,91,90,88,88,93,95,99,103,106,112,114,121,124,131,136,140,149,151,160,165,173,176,178,184,186,192,196,203
    db 104,99,98,95,94,93,91,90,95,96,102,103,109,112,117,122,125,133,136,145,146,156,160,167,174,180,184,186,193,194,201,204
    db 108,102,101,98,97,96,95,93,97,100,104,106,111,113,121,122,130,132,140,143,150,155,162,169,174,183,188,192,194,201,202,210
    db 111,105,105,101,100,99,98,96,98,103,105,109,112,117,121,125,130,135,141,146,152,156,165,169,178,181,193,196,201,202,210,211
    db 114,109,109,104,104,102,102,99,100,106,106,113,113,120,121,129,130,139,140,151,151,162,162,175,176,187,188,203,204,210,211,219
    db 32,31,30,31,33,36,38,41,49,49,48,49,50,51,52,54,55,57,60,62,63,65,66,67,68,69,70,71,72,73,74,75
    db 31,31,31,32,34,38,40,42,47,47,47,47,48,48,50,52,53,54,57,59,60,61,63,64,65,66,67,67,68,69,70,71
    db 30,31,31,32,35,39,41,42,46,46,46,45,46,47,48,50,51,52,55,57,58,59,60,62,63,64,65,67,68,69,70,71
    db 31,32,32,33,36,40,41,43,46,46,45,45,46,46,47,49,50,51,54,56,57,58,59,61,62,63,63,64,65,66,67,68
    db 33,34,35,36,39,43,44,45,47,46,46,45,46,47,47,49,50,51,53,55,56,57,58,59,60,61,62,63,65,66,67,68
    db 36,38,39,40,43,47,47,47,48,47,46,45,46,46,47,48,49,50,52,53,54,55,56,58,59,61,62,63,64,65,66,66
    db 38,40,41,41,44,47,47,48,49,48,48,47,47,47,48,49,50,51,53,54,55,56,58,58,58,59,60,61,62,64,65,66
    db 41,42,42,43,45,47,48,48,50,50,49,49,50,50,50,52,52,53,55,56,57,58,59,60,61,61,61,61,62,63,63,64
    db 49,47,46,46,47,48,49,50,53,53,53,53,54,54,54,55,56,56,58,59,60,61,62,63,62,62,63,64,64,64,64,64
    db 49,47,46,46,46,47,48,50,53,53,54,55,55,55,56,57,58,58,60,61,62,63,64,64,64,65,65,65,65,66,67,68
    db 48,47,46,45,46,46,48,49,53,54,54,55,56,56,57,58,59,60,61,63,63,64,65,66,67,66,66,67,68,68,68,68
    db 49,47,45,45,45,45,47,49,53,55,55,58,59,60,61,62,63,63,65,66,67,68,69,69,68,68,69,69,69,69,70,71
    db 50,48,46,46,46,46,47,50,54,55,56,59,61,61,63,64,65,66,68,69,70,71,72,71,71,72,71,71,72,72,72,71
    db 51,48,47,46,47,46,47,50,54,55,56,60,61,62,64,66,66,67,69,70,71,72,73,73,74,73,73,74,73,73,74,75
    db 52,50,48,47,47,47,48,50,54,56,57,61,63,64,66,68,69,70,72,74,75,75,76,77,75,76,76,75,76,77,76,75
    db 54,52,50,49,49,48,49,52,55,57,58,62,64,66,68,71,72,73,75,77,78,79,80,78,79,78,77,78,78,77,78,79
    db 55,53,51,50,50,49,50,52,56,58,59,63,65,66,69,72,73,74,77,78,79,80,81,81,81,80,81,80,80,81,80,79
    db 57,54,52,51,51,50,51,53,56,58,60,63,66,67,70,73,74,76,79,80,82,83,84,85,83,84,83,83,83,82,82,83
    db 60,57,55,54,53,52,53,55,58,60,61,65,68,69,72,75,77,79,82,84,85,86,87,86,87,85,85,85,84,86,85,84
    db 62,59,57,56,55,53,54,56,59,61,63,66,69,70,74,77,78,80,84,86,87,88,90,89,89,88,88,87,88,87,87,88
    db 63,60,58,57,56,54,55,57,60,62,63,67,70,71,75,78,79,82,85,87,89,90,91,93,91,91,90,91,89,90,90,89
    db 65,61,59,58,57,55,56,58,61,63,64,68,71,72,75,79,80,83,86,88,90,91,93,94,95,92,94,92,93,92,91,93
    db 66,63,60,59,58,56,58,59,62,64,65,69,72,73,76,80,81,84,87,90,91,93,94,95,96,97,95,95,95,95,95,93
    db 67,64,62,61,59,58,58,60,63,64,66,69,71,73,77,78,81,85,86,89,93,94,95,97,97,98,99,97,97,97,96,98
    db 68,65,63,62,60,59,58,61,62,64,67,68,71,74,75,79,81,83,87,89,91,95,96,97,99,98,100,100,100,99,100,98
    db 69,66,64,63,61,61,59,61,62,65,66,68,72,73,76,78,80,84,85,88,91,92,97,98,98,101,100,102,102,103,101,102
    db 70,67,65,63,62,62,60,61,63,65,66,69,71,73,76,77,81,83,85,88,90,94,95,99,100,100,103,102,104,104,105,103
    db 71,67,67,64,63,63,61,61,64,65,67,69,71,74,75,78,80,83,85,87,91,92,95,97,100,102,102,105,104,106,106,108
    db 72,68,68,65,65,64,62,62,64,65,68,69,72,73,76,78,80,83,84,88,89,93,95,97,100,102,104,104,107,106,108,108
    db 73,69,69,66,66,65,64,63,64,66,68,69,72,73,77,77,81,82,86,87,90,92,95,97,99,103,104,106,106,109,108,110
    db 74,70,70,67,67,66,65,63,64,67,68,70,72,74,76,78,80,82,85,87,90,91,95,96,100,101,105,106,108,108,111,110
    db 75,71,71,68,68,66,66,64,64,68,68,71,71,75,75,79,79,83,84,88,89,93,93,98,98,102,103,108,108,110,110,113
    db 32,31,31,31,31,32,32,34,34,36,39,41,44,48,49,54,58,59,65,69,71,80,81,83,87,90,93,95,98,101,104,107
    db 31,32,32,32,32,32,32,34,34,35,38,39,42,46,47,51,55,57,62,66,68,76,77,78,83,85,88,90,93,96,99,101
    db 31,32,32,32,32,32,32,33,34,34,38,39,41,45,46,50,54,55,60,64,66,73,75,76,81,83,86,89,92,95,98,101
    db 31,32,32,32,32,32,32,33,34,34,37,38,41,44,45,49,53,54,59,63,65,72,74,75,79,81,84,86,89,91,94,97
    db 31,32,32,32,33,33,34,35,36,36,39,40,42,45,46,50,53,54,59,63,64,71,73,74,78,80,83,85,88,91,94,97
    db 32,32,32,32,33,34,34,36,36,37,40,40,42,45,46,49,53,54,58,62,63,70,72,73,77,79,82,85,87,90,92,95
    db 32,32,32,32,34,34,35,37,37,38,40,41,42,45,46,49,52,54,58,61,63,69,71,72,75,78,80,83,86,89,92,95
    db 34,34,33,33,35,36,37,39,41,42,45,46,47,50,51,54,57,59,63,66,68,74,75,76,80,81,82,83,85,87,90,93
    db 34,34,34,34,36,36,37,41,42,45,47,48,50,53,53,56,59,61,65,68,70,76,77,78,82,83,85,88,89,90,92,93
    db 36,35,34,34,36,37,38,42,45,48,50,51,54,56,57,60,63,64,68,71,73,79,80,81,85,87,89,89,90,93,96,99
    db 39,38,38,37,39,40,40,45,47,50,54,55,58,61,62,65,68,69,73,76,78,84,85,86,90,89,90,93,96,97,98,99
    db 41,39,39,38,40,40,41,46,48,51,55,56,59,62,63,67,70,71,75,78,80,86,87,88,91,93,96,97,97,99,102,105
    db 44,42,41,41,42,42,42,47,50,54,58,59,63,66,68,71,74,75,79,83,84,90,91,92,96,98,98,99,102,104,104,105
    db 48,46,45,44,45,45,45,50,53,56,61,62,66,70,71,76,79,80,85,88,90,96,97,98,101,100,102,105,105,105,109,112
    db 49,47,46,45,46,46,46,51,53,57,62,63,68,71,73,77,81,82,87,90,92,98,99,100,103,106,107,106,109,112,112,112
    db 54,51,50,49,50,49,49,54,56,60,65,67,71,76,77,82,86,87,92,96,97,104,105,106,110,110,109,113,114,113,116,120
    db 58,55,54,53,53,53,52,57,59,63,68,70,74,79,81,86,90,91,97,100,102,109,110,111,114,114,118,116,117,121,121,120
    db 59,57,55,54,54,54,54,59,61,64,69,71,75,80,82,87,91,93,99,102,104,111,112,113,117,121,120,122,124,122,125,129
    db 65,62,60,59,59,58,58,63,65,68,73,75,79,85,87,92,97,99,105,109,111,118,120,121,125,124,125,127,126,130,130,129
    db 69,66,64,63,63,62,61,66,68,71,76,78,83,88,90,96,100,102,109,113,115,123,125,126,129,130,131,130,134,133,135,139
    db 71,68,66,65,64,63,63,68,70,73,78,80,84,90,92,97,102,104,111,115,117,125,127,128,133,136,134,139,136,139,141,140
    db 80,76,73,72,71,70,69,74,76,79,84,86,90,96,98,104,109,111,118,123,125,134,136,137,142,138,143,140,144,144,144,149
    db 81,77,75,74,73,72,71,75,77,80,85,87,91,97,99,105,110,112,120,125,127,136,137,139,143,148,145,148,148,150,152,149
    db 83,78,76,75,74,73,72,76,78,81,86,88,92,98,100,106,111,113,121,126,128,137,139,140,145,149,153,153,154,155,155,161
    db 87,83,81,79,78,77,75,80,82,85,90,91,96,101,103,110,114,117,125,129,133,142,143,145,150,151,156,159,160,160,163,161
    db 90,85,83,81,80,79,78,81,83,87,89,93,98,100,106,110,114,121,124,130,136,138,148,149,151,156,157,162,166,168,166,172
    db 93,88,86,84,83,82,80,82,85,89,90,96,98,102,107,109,118,120,125,131,134,143,145,153,156,157,163,164,169,172,177,172
    db 95,90,89,86,85,85,83,83,88,89,93,97,99,105,106,113,116,122,127,130,139,140,148,153,159,162,164,169,170,176,179,185
    db 98,93,92,89,88,87,86,85,89,90,96,97,102,105,109,114,117,124,126,134,136,144,148,154,160,166,169,170,176,177,184,186
    db 101,96,95,91,91,90,89,87,90,93,97,99,104,105,112,113,121,122,130,133,139,144,150,155,160,168,172,176,177,184,185,191
    db 104,99,98,94,94,92,92,90,92,96,98,102,104,109,112,116,121,125,130,135,141,144,152,155,163,166,177,179,184,185,191,192
    db 107,101,101,97,97,95,95,93,93,99,99,105,105,112,112,120,120,129,129,139,140,149,149,161,161,172,172,185,186,191,192,199
    db 32,31,30,30,33,35,36,41,44,49,48,48,49,50,51,52,54,55,57,59,60,63,64,65,67,68,68,69,70,71,72,73
    db 31,31,31,31,34,36,38,42,44,47,47,47,47,48,48,50,51,52,54,56,57,60,61,61,63,64,65,66,67,67,68,69
    db 30,31,31,31,35,37,39,42,44,47,46,46,46,47,47,48,50,51,53,54,55,58,59,60,61,63,64,65,66,67,68,69
    db 30,31,31,32,35,37,40,42,44,46,45,45,45,46,46,47,49,50,52,53,54,57,58,58,60,61,62,63,63,64,65,66
    db 33,34,35,35,39,41,43,45,46,47,46,46,45,46,47,47,49,49,51,53,53,56,57,57,59,60,61,62,63,64,65,66
    db 35,36,37,37,41,43,45,46,46,47,46,46,45,46,46,47,48,49,50,52,53,55,56,56,58,59,60,61,62,63,64,64
    db 36,38,39,40,43,45,47,47,47,48,46,46,45,46,46,47,48,48,50,51,52,54,55,55,57,58,58,59,61,62,63,64
    db 41,42,42,42,45,46,47,48,49,50,49,49,49,50,50,50,51,52,53,54,55,57,58,58,60,60,59,59,60,61,61,62
    db 44,44,44,44,46,46,47,49,50,51,51,51,51,51,51,52,53,53,54,56,56,59,59,59,61,61,61,62,63,62,62,62
    db 49,47,47,46,47,47,48,50,51,53,53,53,53,54,54,54,55,55,56,58,58,60,61,61,63,63,64,63,63,64,65,66
    db 48,47,46,45,46,46,46,49,51,53,54,54,55,56,56,57,58,59,60,61,61,63,64,64,65,65,64,65,66,66,66,66
    db 48,47,46,45,46,46,46,49,51,53,54,55,56,57,57,58,59,60,61,62,63,65,65,65,66,67,68,67,67,67,68,69
    db 49,47,46,45,45,45,45,49,51,53,55,56,58,59,60,61,62,62,63,65,65,67,68,68,69,70,69,69,69,70,69,69
    db 50,48,47,46,46,46,46,50,51,54,56,57,59,61,62,63,64,65,66,68,68,70,71,71,72,71,71,72,71,71,71,72
    db 51,48,47,46,47,46,46,50,51,54,56,57,60,62,62,64,65,66,67,69,69,71,72,72,73,74,74,72,73,74,73,73
    db 52,50,48,47,47,47,47,50,52,54,57,58,61,63,64,66,68,68,70,72,72,75,75,75,77,76,75,76,76,74,75,76
    db 54,51,50,49,49,48,48,51,53,55,58,59,62,64,65,68,70,70,73,74,75,77,78,78,79,78,79,78,77,78,77,77
    db 55,52,51,50,49,49,48,52,53,55,59,60,62,65,66,68,70,71,73,75,76,78,79,79,80,81,80,80,81,79,79,81
    db 57,54,53,52,51,50,50,53,54,56,60,61,63,66,67,70,73,73,76,78,79,82,82,83,84,83,83,83,82,83,82,81
    db 59,56,54,53,53,52,51,54,56,58,61,62,65,68,69,72,74,75,78,80,81,84,85,85,86,86,86,84,85,84,84,85
    db 60,57,55,54,53,53,52,55,56,58,61,63,65,68,69,72,75,76,79,81,82,85,86,86,88,88,87,88,86,87,87,85
    db 63,60,58,57,56,55,54,57,59,60,63,65,67,70,71,75,77,78,82,84,85,89,89,90,92,89,91,89,90,89,88,89
    db 64,61,59,58,57,56,55,58,59,61,64,65,68,71,72,75,78,79,82,85,86,89,90,91,93,94,92,92,91,91,92,90
    db 65,61,60,58,57,56,55,58,59,61,64,65,68,71,72,75,78,79,83,85,86,90,91,91,93,94,95,94,94,94,93,94
    db 67,63,61,60,59,58,57,60,61,63,65,66,69,72,73,77,79,80,84,86,88,92,93,93,95,95,96,97,96,95,96,94
    db 68,64,63,61,60,59,58,60,61,63,65,67,70,71,74,76,78,81,83,86,88,89,94,94,95,97,97,98,99,99,97,99
    db 68,65,64,62,61,60,58,59,61,64,64,68,69,71,74,75,79,80,83,86,87,91,92,95,96,97,99,99,100,100,101,99
    db 69,66,65,63,62,61,59,59,62,63,65,67,69,72,72,76,78,80,83,84,88,89,92,94,97,98,99,101,100,102,102,104
    db 70,67,66,63,63,62,61,60,63,63,66,67,69,71,73,76,77,81,82,85,86,90,91,94,96,99,100,100,103,102,104,104
    db 71,67,67,64,64,63,62,61,62,64,66,67,70,71,74,74,78,79,83,84,87,89,91,94,95,99,100,102,102,104,104,106
    db 72,68,68,65,65,64,63,61,62,65,66,68,69,71,73,75,77,79,82,84,87,88,92,93,96,97,101,102,104,104,106,106
    db 73,69,69,66,66,64,64,62,62,66,66,69,69,72,73,76,77,81,81,85,85,89,90,94,94,99,99,104,104,106,106,108
    db 32,31,31,31,31,31,32,32,34,35,36,39,41,44,47,48,54,56,59,64,65,71,74,80,82,83,87,90,92,95,97,100
    db 31,32,32,32,32,32,32,33,34,35,35,38,40,42,45,46,51,53,56,61,62,68,71,76,78,78,83,85,88,90,92,95
    db 31,32,32,32,32,32,32,33,34,34,35,38,39,42,45,45,50,52,55,60,61,67,69,74,76,77,81,84,87,89,92,95
    db 31,32,32,32,32,32,32,33,33,34,34,37,38,41,44,44,49,51,54,58,59,65,68,72,74,75,79,81,84,86,88,90
    db 31,32,32,32,33,33,33,34,35,36,36,39,40,42,44,45,49,51,54,58,59,64,67,71,73,74,78,80,83,85,88,90
    db 31,32,32,32,33,33,34,34,35,36,36,39,40,42,45,45,50,51,54,58,59,64,67,71,73,74,78,80,82,84,86,89
    db 32,32,32,32,33,34,35,36,37,38,38,40,41,42,45,46,49,51,53,57,58,63,65,69,71,72,75,78,80,83,86,89
    db 32,33,33,33,34,34,36,36,38,39,40,42,43,44,47,47,51,53,55,59,60,65,67,71,73,73,77,78,80,82,84,86
    db 34,34,34,33,35,35,37,38,39,42,42,45,46,47,50,51,54,56,58,62,63,68,70,74,76,76,80,82,84,85,85,86
    db 35,35,34,34,36,36,38,39,42,46,47,49,50,52,55,55,59,60,62,66,67,72,74,78,79,80,83,84,85,87,90,92
    db 36,35,35,34,36,36,38,40,42,47,48,50,52,54,56,57,60,61,64,67,68,73,75,79,80,81,85,87,90,91,91,92
    db 39,38,38,37,39,39,40,42,45,49,50,54,55,58,60,61,65,66,69,72,73,78,80,84,86,86,90,91,91,92,95,97
    db 41,40,39,38,40,40,41,43,46,50,52,55,57,60,62,63,67,69,71,75,75,80,83,86,88,89,92,93,95,97,97,98
    db 44,42,42,41,42,42,42,44,47,52,54,58,60,63,66,67,71,73,75,79,79,84,86,90,92,92,96,98,98,98,101,104
    db 47,45,45,44,44,45,45,47,50,55,56,60,62,66,69,70,75,77,79,83,84,89,91,95,97,97,100,99,102,105,104,104
    db 48,46,45,44,45,45,46,47,51,55,57,61,63,67,70,71,76,78,80,84,85,90,93,96,98,99,102,106,106,105,108,111
    db 54,51,50,49,49,50,49,51,54,59,60,65,67,71,75,76,82,84,87,91,92,97,100,104,106,106,110,108,109,112,112,111
    db 56,53,52,51,51,51,51,53,56,60,61,66,69,73,77,78,84,86,89,93,94,100,102,106,108,109,112,113,115,114,116,119
    db 59,56,55,54,54,54,53,55,58,62,64,69,71,75,79,80,87,89,92,97,98,103,106,110,112,113,117,118,117,121,121,119
    db 64,61,60,58,58,58,57,59,62,66,67,72,75,79,83,84,91,93,97,102,103,109,112,116,118,119,122,121,125,123,125,128
    db 65,62,61,59,59,59,58,60,63,67,68,73,75,79,84,85,92,94,98,103,105,111,114,118,120,121,125,129,126,129,130,129
    db 71,68,67,65,64,64,63,65,68,72,73,78,80,84,89,90,97,100,103,109,111,117,120,125,127,128,133,130,134,133,133,137
    db 74,71,69,68,67,67,65,67,70,74,75,80,83,86,91,93,100,102,106,112,114,120,123,128,131,131,135,137,137,138,140,137
    db 80,76,74,72,71,71,69,71,74,78,79,84,86,90,95,96,104,106,110,116,118,125,128,134,136,137,142,141,142,143,143,147
    db 82,78,76,74,73,73,71,73,76,79,80,86,88,92,97,98,106,108,112,118,120,127,131,136,139,139,144,147,148,147,150,148
    db 83,78,77,75,74,74,72,73,76,80,81,86,89,92,97,99,106,109,113,119,121,128,131,137,139,140,145,150,152,155,152,157
    db 87,83,81,79,78,78,75,77,80,83,85,90,92,96,100,102,110,112,117,122,125,133,135,142,144,145,150,151,155,158,162,158
    db 90,85,84,81,80,80,78,78,82,84,87,91,93,98,99,106,108,113,118,121,129,130,137,141,147,150,151,156,156,161,164,169
    db 92,88,87,84,83,82,80,80,84,85,90,91,95,98,102,106,109,115,117,125,126,134,137,142,148,152,155,156,162,162,168,170
    db 95,90,89,86,85,84,83,82,85,87,91,92,97,98,105,105,112,114,121,123,129,133,138,143,147,155,158,161,162,168,168,174
    db 97,92,92,88,88,86,86,84,85,90,91,95,97,101,104,108,112,116,121,125,130,133,140,143,150,152,162,164,168,168,174,175
    db 100,95,95,90,90,89,89,86,86,92,92,97,98,104,104,111,111,119,119,128,129,137,137,147,148,157,158,169,170,174,175,181
    db 32,31,31,30,33,33,36,38,41,47,49,48,49,49,50,50,52,53,54,56,57,60,61,63,64,65,67,67,68,69,70,71
    db 31,31,31,31,34,34,38,40,42,46,47,47,47,47,48,48,50,50,52,54,54,57,58,60,61,61,63,64,65,65,66,67
    db 31,31,31,31,34,35,39,40,42,46,47,46,46,46,47,47,49,50,51,53,53,56,57,59,60,60,62,63,64,65,66,67
    db 30,31,31,32,34,35,40,41,42,45,46,45,45,45,46,46,47,48,49,51,52,54,55,57,58,58,60,61,62,62,63,64
    db 33,34,34,34,37,38,42,43,44,46,47,46,46,45,46,46,47,48,49,51,51,53,55,56,57,57,59,60,61,62,63,64
    db 33,34,35,35,38,39,43,44,45,47,47,46,46,45,46,46,47,48,49,51,51,53,54,56,57,57,59,60,60,61,62,62
    db 36,38,39,40,42,43,47,47,47,47,48,46,46,45,46,46,47,47,48,49,50,52,53,54,55,55,57,58,59,60,61,62
    db 38,40,40,41,43,44,47,47,48,48,49,48,47,47,47,47,48,49,49,51,51,53,54,55,56,56,58,58,58,59,60,60
    db 41,42,42,42,44,45,47,48,48,50,50,49,49,49,50,50,50,51,52,53,53,55,56,57,58,58,60,61,61,61,60,60
    db 47,46,46,45,46,47,47,48,50,52,52,52,52,52,53,53,53,54,55,55,56,58,58,60,60,61,62,61,61,62,63,64
    db 49,47,47,46,47,47,48,49,50,52,53,53,53,53,54,54,54,55,55,56,56,58,59,60,61,61,63,63,64,64,64,64
    db 48,47,46,45,46,46,46,48,49,52,53,54,55,55,56,56,57,58,58,59,60,61,62,63,64,64,66,65,65,65,66,67
    db 49,47,46,45,46,46,46,47,49,52,53,55,55,57,57,58,59,59,60,61,61,63,64,65,66,66,67,67,67,68,67,67
    db 49,47,46,45,45,45,45,47,49,52,53,55,57,58,59,60,61,62,62,63,63,65,66,67,68,68,69,70,69,68,69,70
    db 50,48,47,46,46,46,46,47,50,53,54,56,57,59,61,61,63,64,64,66,66,68,69,70,70,71,72,70,71,72,71,70
    db 50,48,47,46,46,46,46,47,50,53,54,56,58,60,61,61,63,64,65,66,67,68,69,71,71,71,73,74,73,72,73,74
    db 52,50,49,47,47,47,47,48,50,53,54,57,59,61,63,63,66,67,68,70,70,72,73,75,75,75,77,75,75,76,75,74
    db 53,50,50,48,48,48,47,49,51,54,55,58,59,62,64,64,67,68,69,71,71,73,74,76,77,77,78,78,78,76,77,78
    db 54,52,51,49,49,49,48,49,52,55,55,58,60,62,64,65,68,69,71,73,73,75,76,78,79,79,80,80,79,80,79,78
    db 56,54,53,51,51,51,49,51,53,55,56,59,61,63,66,66,70,71,73,75,76,78,79,81,82,82,83,81,83,81,81,82
    db 57,54,53,52,51,51,50,51,53,56,56,60,61,63,66,67,70,71,73,76,76,79,80,82,82,83,84,85,83,84,84,82
    db 60,57,56,54,53,53,52,53,55,58,58,61,63,65,68,68,72,73,75,78,79,82,83,85,86,86,88,86,87,86,85,86
    db 61,58,57,55,55,54,53,54,56,58,59,62,64,66,69,69,73,74,76,79,80,83,84,86,87,88,89,89,88,88,88,86
    db 63,60,59,57,56,56,54,55,57,60,60,63,65,67,70,71,75,76,78,81,82,85,86,89,90,90,92,91,91,90,89,91
    db 64,61,60,58,57,57,55,56,58,60,61,64,66,68,70,71,75,77,79,82,82,86,87,90,91,91,93,93,93,92,93,91
    db 65,61,60,58,57,57,55,56,58,61,61,64,66,68,71,71,75,77,79,82,83,86,88,90,91,91,93,94,95,95,93,95
    db 67,63,62,60,59,59,57,58,60,62,63,66,67,69,72,73,77,78,80,83,84,88,89,92,93,93,95,95,96,96,97,95
    db 67,64,63,61,60,60,58,58,61,61,63,65,67,70,70,74,75,78,80,81,85,86,89,91,93,94,95,97,97,98,98,100
    db 68,65,64,62,61,60,59,58,61,61,64,65,67,69,71,73,75,78,79,83,83,87,88,91,93,95,96,97,99,98,100,100
    db 69,65,65,62,62,61,60,59,61,62,64,65,68,68,72,72,76,76,80,81,84,86,88,90,92,95,96,98,98,100,100,101
    db 70,66,66,63,63,62,61,60,60,63,64,66,67,69,71,73,75,77,79,81,84,85,88,89,93,93,97,98,100,100,102,101
    db 71,67,67,64,64,62,62,60,60,64,64,67,67,70,70,74,74,78,78,82,82,86,86,91,91,95,95,100,100,101,101,104
    db 32,31,31,31,31,31,32,32,33,34,36,36,39,41,44,46,48,52,54,58,59,65,66,71,74,80,81,83,86,89,91,93
    db 31,32,32,32,32,32,32,32,33,34,35,35,38,39,42,44,46,50,51,56,56,62,63,68,71,76,77,78,82,84,86,88
    db 31,32,32,32,32,32,32,32,33,34,35,35,38,39,42,44,46,49,51,55,56,61,63,67,70,75,77,78,81,84,86,88
    db 31,32,32,32,32,32,32,32,33,33,34,34,37,38,41,42,44,48,49,53,54,59,60,65,68,72,74,75,78,80,82,84
    db 31,32,32,32,32,33,33,33,34,34,35,35,38,39,41,43,45,48,49,53,54,59,60,65,67,72,73,74,77,80,82,84
    db 31,32,32,32,33,33,33,34,35,35,36,36,39,40,42,44,45,48,50,53,54,59,60,64,67,71,73,74,77,79,81,83
    db 32,32,32,32,33,33,34,35,36,36,37,38,40,40,42,44,45,48,49,53,53,58,59,63,66,70,71,72,75,78,80,83
    db 32,32,32,32,33,34,35,35,36,37,38,38,40,41,42,44,46,48,49,53,53,58,59,63,65,69,71,72,74,77,79,80
    db 33,33,33,33,34,35,36,36,38,39,42,42,44,45,46,48,50,52,53,57,57,62,63,67,69,73,74,75,78,79,80,81
    db 34,34,34,33,34,35,36,37,39,39,42,43,45,46,47,49,51,53,54,58,58,63,64,68,70,74,75,76,79,81,84,86
    db 36,35,35,34,35,36,37,38,42,42,48,48,50,51,54,55,57,59,60,63,64,68,69,73,75,79,80,81,84,85,85,86
    db 36,35,35,34,35,36,38,38,42,43,48,49,51,52,54,55,57,59,60,64,64,68,69,73,75,79,80,81,84,86,88,91
    db 39,38,38,37,38,39,40,40,44,45,50,51,54,55,58,59,61,64,65,68,69,73,74,78,80,84,85,86,89,91,91,91
    db 41,39,39,38,39,40,40,41,45,46,51,52,55,56,59,61,63,65,67,70,70,75,76,80,82,86,87,88,91,92,94,96
    db 44,42,42,41,41,42,42,42,46,47,54,54,58,59,63,65,67,70,71,75,75,79,80,84,86,90,91,92,95,97,97,97
    db 46,44,44,42,43,44,44,44,48,49,55,55,59,61,65,67,69,72,74,77,78,82,83,87,89,93,94,95,98,98,100,103
    db 48,46,46,44,45,45,45,46,50,51,57,57,61,63,67,69,71,74,76,80,80,85,86,90,93,96,98,99,101,104,104,103
    db 52,50,49,48,48,48,48,48,52,53,59,59,64,65,70,72,74,78,80,84,85,90,91,95,97,101,103,104,106,106,107,110
    db 54,51,51,49,49,50,49,49,53,54,60,60,65,67,71,74,76,80,82,86,87,92,93,97,100,104,105,106,109,112,112,110
    db 58,56,55,53,53,53,53,53,57,58,63,64,68,70,75,77,80,84,86,91,91,97,98,103,105,110,111,112,115,114,115,118
    db 59,56,56,54,54,54,53,53,57,58,64,64,69,70,75,78,80,85,87,91,92,98,99,103,106,110,112,113,116,119,120,119
    db 65,62,61,59,59,59,58,58,62,63,68,68,73,75,79,82,85,90,92,97,98,105,106,111,114,118,120,121,124,123,123,126
    db 66,63,63,60,60,60,59,59,63,64,69,69,74,76,80,83,86,91,93,98,99,106,107,112,115,119,121,122,125,128,129,126
    db 71,68,67,65,65,64,63,63,67,68,73,73,78,80,84,87,90,95,97,103,103,111,112,117,120,125,127,128,131,132,132,135
    db 74,71,70,68,67,67,66,65,69,70,75,75,80,82,86,89,93,97,100,105,106,114,115,120,123,128,130,131,135,135,138,136
    db 80,76,75,72,72,71,70,69,73,74,79,79,84,86,90,93,96,101,104,110,110,118,119,125,128,134,136,137,140,142,140,144
    db 81,77,77,74,73,73,71,71,74,75,80,80,85,87,91,94,98,103,105,111,112,120,121,127,130,136,137,139,142,145,148,144
    db 83,78,78,75,74,74,72,72,75,76,81,81,86,88,92,95,99,104,106,112,113,121,122,128,131,137,139,140,144,148,150,155
    db 86,82,81,78,77,77,75,74,78,79,84,84,89,91,95,98,101,106,109,115,116,124,125,131,135,140,142,144,147,149,153,155
    db 89,84,84,80,80,79,78,77,79,81,85,86,91,92,97,98,104,106,112,114,119,123,128,132,135,142,145,148,149,153,154,159
    db 91,86,86,82,82,81,80,79,80,84,85,88,91,94,97,100,104,107,112,115,120,123,129,132,138,140,148,150,153,154,159,159
    db 93,88,88,84,84,83,83,80,81,86,86,91,91,96,97,103,103,110,110,118,119,126,126,135,136,144,144,155,155,159,159,164
    db 32,31,31,30,31,33,35,36,40,41,49,49,48,48,49,50,50,52,52,54,54,57,57,60,61,63,64,65,66,67,68,69
    db 31,31,31,31,32,34,37,38,41,42,47,47,47,47,47,47,48,49,50,52,52,54,55,57,58,60,61,61,63,64,64,65
    db 31,31,31,31,32,35,37,39,41,42,47,47,47,46,46,47,48,49,49,51,51,54,54,56,57,59,60,61,62,63,64,65
    db 30,31,31,32,33,35,38,40,42,42,46,46,45,45,45,45,46,47,47,49,49,52,52,54,55,57,58,58,60,61,61,62
    db 31,32,32,33,34,37,39,41,43,43,46,46,46,45,45,46,46,47,47,49,49,51,52,54,55,57,57,58,59,60,61,62
    db 33,34,35,35,37,39,41,43,44,45,47,47,46,46,45,46,46,47,47,49,49,51,51,53,54,56,57,57,58,59,60,61
    db 35,37,37,38,39,41,44,46,46,46,47,47,46,46,45,46,46,47,47,48,48,50,51,52,53,55,56,56,57,58,59,61
    db 36,38,39,40,41,43,46,47,47,47,48,47,46,46,45,46,46,46,47,48,48,50,50,52,53,54,55,55,56,57,58,58
    db 40,41,41,42,43,44,46,47,48,48,50,49,49,49,48,49,49,49,49,51,51,52,53,54,55,57,57,58,59,59,59,59
    db 41,42,42,42,43,45,46,47,48,48,50,50,49,49,49,49,50,50,50,52,52,53,53,55,56,57,58,58,59,60,61,62
    db 49,47,47,46,46,47,47,48,50,50,53,53,53,53,53,54,54,54,54,55,55,56,57,58,59,60,61,61,62,62,62,62
    db 49,47,47,46,46,47,47,47,49,50,53,53,53,53,54,54,54,54,54,55,56,57,57,59,59,61,61,62,63,63,64,65
    db 48,47,47,45,46,46,46,46,49,49,53,53,54,54,55,56,56,57,57,58,58,60,60,61,62,63,64,64,65,66,65,65
    db 48,47,46,45,45,46,46,46,49,49,53,53,54,55,56,57,57,58,58,59,60,61,61,63,63,65,65,65,66,66,67,68
    db 49,47,46,45,45,45,45,45,48,49,53,54,55,56,58,59,60,61,61,62,62,63,64,65,66,67,68,68,69,70,69,68
    db 50,47,47,45,46,46,46,46,49,49,54,54,56,57,59,60,60,62,62,63,64,65,65,67,68,69,69,70,70,70,71,71
    db 50,48,48,46,46,46,46,46,49,50,54,54,56,57,60,60,61,63,63,65,65,67,67,68,69,71,71,71,72,73,72,71
    db 52,49,49,47,47,47,47,46,49,50,54,54,57,58,61,62,63,65,65,67,67,69,70,71,72,73,74,74,75,74,74,75
    db 52,50,49,47,47,47,47,47,49,50,54,54,57,58,61,62,63,65,66,68,68,70,71,72,73,75,75,75,76,77,77,75
    db 54,52,51,49,49,49,48,48,51,52,55,55,58,59,62,63,65,67,68,70,70,73,73,75,76,78,78,78,79,78,78,79
    db 54,52,51,49,49,49,48,48,51,52,55,56,58,60,62,64,65,67,68,70,71,73,74,75,76,78,78,79,80,81,81,79
    db 57,54,54,52,51,51,50,50,52,53,56,57,60,61,63,65,67,69,70,73,73,76,77,79,80,82,82,83,84,83,82,83
    db 57,55,54,52,52,51,51,50,53,53,57,57,60,61,64,65,67,70,71,73,74,77,77,79,80,82,83,83,84,85,85,83
    db 60,57,56,54,54,53,52,52,54,55,58,59,61,63,65,67,68,71,72,75,75,79,79,82,83,85,86,86,87,87,86,87
    db 61,58,57,55,55,54,53,53,55,56,59,59,62,63,66,68,69,72,73,76,76,80,80,83,84,86,87,88,89,89,89,87
    db 63,60,59,57,57,56,55,54,57,57,60,61,63,65,67,69,71,73,75,78,78,82,82,85,86,89,89,90,91,92,90,91
    db 64,61,60,58,57,57,56,55,57,58,61,61,64,65,68,69,71,74,75,78,78,82,83,86,87,89,90,91,92,93,94,91
    db 65,61,61,58,58,57,56,55,58,58,61,62,64,65,68,70,71,74,75,78,79,83,83,86,88,90,91,91,93,94,94,96
    db 66,63,62,60,59,58,57,56,59,59,62,63,65,66,69,70,72,75,76,79,80,84,84,87,89,91,92,93,94,94,96,96
    db 67,64,63,61,60,59,58,57,59,60,62,63,66,66,70,70,73,74,77,78,81,83,85,87,89,92,93,94,94,96,96,97
    db 68,64,64,61,61,60,59,58,59,61,62,64,65,67,69,71,72,74,77,78,81,82,85,86,89,90,94,94,96,96,98,97
    db 69,65,65,62,62,61,61,58,59,62,62,65,65,68,68,71,71,75,75,79,79,83,83,87,87,91,91,96,96,97,97,99
    db 32,31,31,31,31,31,31,32,32,34,34,36,36,39,39,44,44,48,48,54,54,59,59,65,65,71,71,80,80,83,83,87
    db 31,32,32,32,32,32,32,32,32,34,34,35,35,38,38,42,42,46,46,51,51,56,56,62,62,68,68,76,76,78,78,83
    db 31,32,32,32,32,32,32,32,32,34,34,35,35,38,38,42,42,46,46,51,51,56,56,62,62,68,68,76,76,78,78,83
    db 31,32,32,32,32,32,32,32,32,33,33,34,34,37,37,41,41,44,44,49,49,54,54,59,59,65,65,72,72,75,75,79
    db 31,32,32,32,32,32,32,32,32,33,33,34,34,37,37,41,41,44,44,49,49,54,54,59,59,65,65,72,72,75,75,79
    db 31,32,32,32,32,33,33,34,34,35,35,36,36,39,39,42,42,45,45,50,50,54,54,59,59,64,64,71,71,74,74,77
    db 31,32,32,32,32,33,33,34,34,35,35,36,36,39,39,42,42,45,45,50,50,54,54,59,59,64,64,71,71,74,74,77
    db 32,32,32,32,32,34,34,35,35,37,37,38,38,40,40,42,42,46,46,49,49,53,53,58,58,63,63,69,69,72,72,75
    db 32,32,32,32,32,34,34,35,35,37,37,38,38,40,40,42,42,46,46,49,49,53,53,58,58,63,63,69,69,72,72,75
    db 34,34,34,33,33,35,35,37,37,39,39,42,42,45,45,47,47,51,51,54,54,58,58,63,63,68,68,74,74,76,76,80
    db 34,34,34,33,33,35,35,37,37,39,39,42,42,45,45,47,47,51,51,54,54,58,58,63,63,68,68,74,74,76,76,80
    db 36,35,35,34,34,36,36,38,38,42,42,48,48,50,50,54,54,57,57,60,60,64,64,68,68,73,73,79,79,81,81,84
    db 36,35,35,34,34,36,36,38,38,42,42,48,48,50,50,54,54,57,57,60,60,64,64,68,68,73,73,79,79,81,81,84
    db 39,38,38,37,37,39,39,40,40,45,45,50,50,54,54,58,58,61,61,65,65,69,69,73,73,78,78,84,84,86,86,90
    db 39,38,38,37,37,39,39,40,40,45,45,50,50,54,54,58,58,61,61,65,65,69,69,73,73,78,78,84,84,86,86,90
    db 44,42,42,41,41,42,42,42,42,47,47,54,54,58,58,63,63,67,67,71,71,75,75,79,79,84,84,90,90,92,92,96
    db 44,42,42,41,41,42,42,42,42,47,47,54,54,58,58,63,63,67,67,71,71,75,75,79,79,84,84,90,90,92,92,96
    db 48,46,46,44,44,45,45,46,46,51,51,57,57,61,61,67,67,71,71,76,76,80,80,85,85,90,90,96,96,99,99,102
    db 48,46,46,44,44,45,45,46,46,51,51,57,57,61,61,67,67,71,71,76,76,80,80,85,85,90,90,96,96,99,99,102
    db 54,51,51,49,49,50,50,49,49,54,54,60,60,65,65,71,71,76,76,82,82,87,87,92,92,97,97,104,104,106,106,109
    db 54,51,51,49,49,50,50,49,49,54,54,60,60,65,65,71,71,76,76,82,82,87,87,92,92,97,97,104,104,106,106,109
    db 59,56,56,54,54,54,54,53,53,58,58,64,64,69,69,75,75,80,80,87,87,92,92,98,98,103,103,110,110,113,113,116
    db 59,56,56,54,54,54,54,53,53,58,58,64,64,69,69,75,75,80,80,87,87,92,92,98,98,103,103,110,110,113,113,116
    db 65,62,62,59,59,59,59,58,58,63,63,68,68,73,73,79,79,85,85,92,92,98,98,105,105,111,111,118,118,121,121,124
    db 65,62,62,59,59,59,59,58,58,63,63,68,68,73,73,79,79,85,85,92,92,98,98,105,105,111,111,118,118,121,121,124
    db 71,68,68,65,65,64,64,63,63,68,68,73,73,78,78,84,84,90,90,97,97,103,103,111,111,117,117,125,125,128,128,132
    db 71,68,68,65,65,64,64,63,63,68,68,73,73,78,78,84,84,90,90,97,97,103,103,111,111,117,117,125,125,128,128,132
    db 80,76,76,72,72,71,71,69,69,74,74,79,79,84,84,90,90,96,96,104,104,110,110,118,118,125,125,134,134,137,137,141
    db 80,76,76,72,72,71,71,69,69,74,74,79,79,84,84,90,90,96,96,104,104,110,110,118,118,125,125,134,134,137,137,141
    db 83,78,78,75,75,74,74,72,72,76,76,81,81,86,86,92,92,99,99,106,106,113,113,121,121,128,128,137,137,140,140,144
    db 83,78,78,75,75,74,74,72,72,76,76,81,81,86,86,92,92,99,99,106,106,113,113,121,121,128,128,137,137,140,140,144
    db 87,83,83,79,79,77,77,75,75,80,80,84,84,90,90,96,96,102,102,109,109,116,116,124,124,132,132,141,141,144,144,149
    db 32,31,31,30,30,33,33,36,36,41,41,49,49,48,48,49,49,50,50,52,52,54,54,57,57,60,60,63,63,65,65,67
    db 31,31,31,31,31,34,34,38,38,42,42,47,47,47,47,47,47,48,48,50,50,52,52,54,54,57,57,60,60,61,61,63
    db 31,31,31,31,31,34,34,38,38,42,42,47,47,47,47,47,47,48,48,50,50,52,52,54,54,57,57,60,60,61,61,63
    db 30,31,31,32,32,35,35,40,40,42,42,46,46,45,45,45,45,46,46,47,47,49,49,52,52,54,54,57,57,58,58,60
    db 30,31,31,32,32,35,35,40,40,42,42,46,46,45,45,45,45,46,46,47,47,49,49,52,52,54,54,57,57,58,58,60
    db 33,34,34,35,35,39,39,43,43,45,45,47,47,46,46,45,45,46,46,47,47,49,49,51,51,53,53,56,56,57,57,59
    db 33,34,34,35,35,39,39,43,43,45,45,47,47,46,46,45,45,46,46,47,47,49,49,51,51,53,53,56,56,57,57,59
    db 36,38,38,40,40,43,43,47,47,47,47,48,48,46,46,45,45,46,46,47,47,48,48,50,50,52,52,54,54,55,55,57
    db 36,38,38,40,40,43,43,47,47,47,47,48,48,46,46,45,45,46,46,47,47,48,48,50,50,52,52,54,54,55,55,57
    db 41,42,42,42,42,45,45,47,47,48,48,50,50,49,49,49,49,50,50,50,50,52,52,53,53,55,55,57,57,58,58,60
    db 41,42,42,42,42,45,45,47,47,48,48,50,50,49,49,49,49,50,50,50,50,52,52,53,53,55,55,57,57,58,58,60
    db 49,47,47,46,46,47,47,48,48,50,50,53,53,53,53,53,53,54,54,54,54,55,55,56,56,58,58,60,60,61,61,62
    db 49,47,47,46,46,47,47,48,48,50,50,53,53,53,53,53,53,54,54,54,54,55,55,56,56,58,58,60,60,61,61,62
    db 48,47,47,45,45,46,46,46,46,49,49,53,53,54,54,55,55,56,56,57,57,58,58,60,60,61,61,63,63,64,64,66
    db 48,47,47,45,45,46,46,46,46,49,49,53,53,54,54,55,55,56,56,57,57,58,58,60,60,61,61,63,63,64,64,66
    db 49,47,47,45,45,45,45,45,45,49,49,53,53,55,55,58,58,60,60,61,61,62,62,63,63,65,65,67,67,68,68,69
    db 49,47,47,45,45,45,45,45,45,49,49,53,53,55,55,58,58,60,60,61,61,62,62,63,63,65,65,67,67,68,68,69
    db 50,48,48,46,46,46,46,46,46,50,50,54,54,56,56,60,60,61,61,63,63,65,65,67,67,68,68,71,71,71,71,72
    db 50,48,48,46,46,46,46,46,46,50,50,54,54,56,56,60,60,61,61,63,63,65,65,67,67,68,68,71,71,71,71,72
    db 52,50,50,47,47,47,47,47,47,50,50,54,54,57,57,61,61,63,63,66,66,68,68,70,70,72,72,75,75,75,75,76
    db 52,50,50,47,47,47,47,47,47,50,50,54,54,57,57,61,61,63,63,66,66,68,68,70,70,72,72,75,75,75,75,76
    db 54,52,52,49,49,49,49,48,48,52,52,55,55,58,58,62,62,65,65,68,68,71,71,73,73,75,75,78,78,79,79,80
    db 54,52,52,49,49,49,49,48,48,52,52,55,55,58,58,62,62,65,65,68,68,71,71,73,73,75,75,78,78,79,79,80
    db 57,54,54,52,52,51,51,50,50,53,53,56,56,60,60,63,63,67,67,70,70,73,73,76,76,79,79,82,82,83,83,84
    db 57,54,54,52,52,51,51,50,50,53,53,56,56,60,60,63,63,67,67,70,70,73,73,76,76,79,79,82,82,83,83,84
    db 60,57,57,54,54,53,53,52,52,55,55,58,58,61,61,65,65,68,68,72,72,75,75,79,79,82,82,85,85,86,86,88
    db 60,57,57,54,54,53,53,52,52,55,55,58,58,61,61,65,65,68,68,72,72,75,75,79,79,82,82,85,85,86,86,88
    db 63,60,60,57,57,56,56,54,54,57,57,60,60,63,63,67,67,71,71,75,75,78,78,82,82,85,85,89,89,90,90,92
    db 63,60,60,57,57,56,56,54,54,57,57,60,60,63,63,67,67,71,71,75,75,78,78,82,82,85,85,89,89,90,90,92
    db 65,61,61,58,58,57,57,55,55,58,58,61,61,64,64,68,68,71,71,75,75,79,79,83,83,86,86,90,90,91,91,93
    db 65,61,61,58,58,57,57,55,55,58,58,61,61,64,64,68,68,71,71,75,75,79,79,83,83,86,86,90,90,91,91,93
    db 67,63,63,60,60,59,59,57,57,60,60,62,62,66,66,69,69,72,72,76,76,80,80,84,84,88,88,92,92,93,93,95
    db 32,31,31,31,31,31,31,32,32,32,34,34,35,36,38,39,41,44,45,48,48,53,54,57,59,62,65,67,71,72,80,80
    db 31,31,32,32,32,32,32,32,32,32,34,34,35,35,37,38,40,42,43,46,46,51,52,55,56,59,62,64,68,69,76,76
    db 31,32,32,32,32,32,32,32,32,32,34,34,35,35,37,38,40,42,43,46,46,51,51,55,56,59,62,64,68,69,76,76
    db 31,32,32,32,32,32,32,32,32,32,33,33,34,34,36,38,39,41,42,45,45,49,50,53,54,57,60,62,66,66,73,73
    db 31,32,32,32,32,32,32,32,32,33,33,33,34,34,36,37,38,41,41,44,44,49,49,52,54,56,59,61,65,65,72,72
    db 31,32,32,32,32,32,33,33,33,33,34,34,35,35,37,38,39,41,42,45,45,49,49,52,54,56,59,61,64,65,72,72
    db 31,32,32,32,32,33,33,33,34,34,35,35,36,36,38,39,40,42,42,45,45,49,50,52,54,56,59,60,64,65,71,71
    db 32,32,32,32,32,33,33,34,34,34,35,35,36,37,38,39,40,42,43,45,45,49,49,52,54,56,59,60,64,64,70,70
    db 32,32,32,32,32,33,34,34,35,35,37,37,38,38,39,40,41,42,43,46,46,49,49,52,53,55,58,59,63,63,69,69
    db 32,32,32,32,33,33,34,34,35,35,37,37,38,38,40,41,41,43,43,46,46,49,50,52,54,56,58,60,63,64,70,70
    db 34,34,34,33,33,34,35,35,37,37,39,39,42,42,44,45,46,47,48,51,51,54,54,57,58,60,63,64,68,68,74,74
    db 34,34,34,33,33,34,35,35,37,37,39,39,42,42,44,45,46,47,48,51,51,54,54,57,58,60,63,64,68,68,74,74
    db 35,35,35,34,34,35,36,36,38,38,42,42,46,47,48,49,50,52,53,55,55,58,59,61,62,64,67,68,72,72,78,78
    db 36,35,35,34,34,35,36,37,38,38,42,42,47,48,50,50,52,54,54,57,57,59,60,62,64,66,68,69,73,73,79,79
    db 38,37,37,36,36,37,38,38,39,40,44,44,48,50,51,52,54,56,57,59,59,62,63,65,67,69,71,72,76,76,82,82
    db 39,38,38,38,37,38,39,39,40,41,45,45,49,50,52,54,55,58,58,61,61,64,65,67,69,71,73,74,78,78,84,84
    db 41,40,40,39,38,39,40,40,41,41,46,46,50,52,54,55,57,60,60,63,63,67,67,70,71,73,75,77,80,81,86,86
    db 44,42,42,41,41,41,42,42,42,43,47,47,52,54,56,58,60,63,64,67,67,71,71,74,75,77,79,81,84,85,90,90
    db 45,43,43,42,41,42,42,43,43,43,48,48,53,54,57,58,60,64,65,68,68,72,72,75,76,78,81,82,85,86,91,91
    db 48,46,46,45,44,45,45,45,46,46,51,51,55,57,59,61,63,67,68,71,71,75,76,79,80,83,85,87,90,91,96,96
    db 48,46,46,45,44,45,45,45,46,46,51,51,55,57,59,61,63,67,68,71,71,75,76,79,80,83,85,87,90,91,96,96
    db 53,51,51,49,49,49,49,49,49,49,54,54,58,59,62,64,67,71,72,75,75,81,81,85,86,89,91,93,97,97,103,103
    db 54,52,51,50,49,49,50,49,49,50,54,54,59,60,63,65,67,71,72,76,76,81,82,85,87,89,92,94,97,98,104,104
    db 57,55,55,53,52,52,52,52,52,52,57,57,61,62,65,67,70,74,75,79,79,85,85,89,90,93,96,98,102,102,108,108
    db 59,56,56,54,54,54,54,54,53,54,58,58,62,64,67,69,71,75,76,80,80,86,87,90,92,95,98,99,103,104,110,110
    db 62,59,59,57,56,56,56,56,55,56,60,60,64,66,69,71,73,77,78,83,83,89,89,93,95,98,101,103,107,108,114,114
    db 65,62,62,60,59,59,59,59,58,58,63,63,67,68,71,73,75,79,81,85,85,91,92,96,98,101,105,106,111,111,118,118
    db 67,64,64,62,61,61,60,60,59,60,64,64,68,69,72,74,77,81,82,87,87,93,94,98,99,103,106,108,113,113,120,120
    db 71,68,68,66,65,64,64,64,63,63,68,68,72,73,76,78,80,84,85,90,90,97,97,102,103,107,111,113,117,118,125,125
    db 72,69,69,66,65,65,65,64,63,64,68,68,72,73,76,78,81,85,86,91,91,97,98,102,104,108,111,113,118,119,126,126
    db 80,76,76,73,72,72,71,70,69,70,74,74,78,79,82,84,86,90,91,96,96,103,104,108,110,114,118,120,125,126,134,134
    db 80,76,76,73,72,72,71,70,69,70,74,74,78,79,82,84,86,90,91,96,96,103,104,108,110,114,118,120,125,126,134,134
    db 32,31,31,30,30,32,33,34,36,37,41,41,47,49,49,48,49,49,49,50,50,52,52,54,54,56,57,58,60,60,63,63
    db 31,31,31,31,31,32,34,35,38,38,42,42,46,48,47,47,47,47,47,48,48,50,50,51,52,53,54,55,57,57,60,60
    db 31,31,31,31,31,33,34,35,38,39,42,42,46,47,47,47,47,47,47,48,48,49,50,51,52,53,54,55,57,57,60,60
    db 30,31,31,31,31,33,35,36,39,40,42,42,46,47,46,46,46,45,46,47,47,48,48,50,50,51,52,53,55,55,58,58
    db 30,31,31,31,32,33,35,36,40,40,42,42,45,46,46,45,45,45,45,46,46,47,47,49,49,51,52,52,54,54,57,57
    db 32,32,33,33,33,35,37,38,41,42,43,43,46,47,46,46,45,45,45,46,46,47,47,49,49,50,51,52,54,54,57,57
    db 33,34,34,35,35,37,39,40,43,43,45,45,47,47,46,46,46,45,45,46,46,47,47,49,49,50,51,52,53,54,56,56
    db 34,35,35,36,36,38,40,41,44,44,45,45,47,47,47,46,46,45,45,46,46,47,47,48,49,50,51,51,53,53,55,55
    db 36,38,38,39,40,41,43,44,47,47,47,47,47,48,47,46,46,45,45,46,46,46,47,48,48,49,50,50,52,52,54,54
    db 37,38,39,40,40,42,43,44,47,47,47,47,48,48,47,47,46,45,46,46,46,47,47,48,48,49,50,51,52,52,55,55
    db 41,42,42,42,42,43,45,45,47,47,48,48,50,50,50,49,49,49,49,50,50,50,50,51,52,52,53,54,55,55,57,57
    db 41,42,42,42,42,43,45,45,47,47,48,48,50,50,50,49,49,49,49,50,50,50,50,51,52,52,53,54,55,55,57,57
    db 47,46,46,46,45,46,47,47,47,48,50,50,52,52,52,52,52,52,52,53,53,53,53,54,55,55,56,56,58,58,60,60
    db 49,48,47,47,46,47,47,47,48,48,50,50,52,53,53,53,53,53,53,54,54,54,54,55,55,56,56,57,58,58,60,60
    db 49,47,47,46,46,46,46,47,47,47,50,50,52,53,53,54,54,55,55,55,55,56,56,57,57,58,58,59,60,60,62,62
    db 48,47,47,46,45,46,46,46,46,47,49,49,52,53,54,54,55,55,56,56,56,57,57,58,58,59,60,60,61,62,63,63
    db 49,47,47,46,45,45,46,46,46,46,49,49,52,53,54,55,55,57,57,58,58,59,59,60,60,61,61,62,63,63,65,65
    db 49,47,47,45,45,45,45,45,45,45,49,49,52,53,55,55,57,58,59,60,60,61,61,62,62,63,63,64,65,65,67,67
    db 49,47,47,46,45,45,45,45,45,46,49,49,52,53,55,56,57,59,59,60,60,61,61,62,63,63,64,65,66,66,68,68
    db 50,48,48,47,46,46,46,46,46,46,50,50,53,54,55,56,58,60,60,61,61,63,63,65,65,66,67,67,68,69,71,71
    db 50,48,48,47,46,46,46,46,46,46,50,50,53,54,55,56,58,60,60,61,61,63,63,65,65,66,67,67,68,69,71,71
    db 52,50,49,48,47,47,47,47,46,47,50,50,53,54,56,57,59,61,61,63,63,66,66,67,68,69,70,71,72,72,74,74
    db 52,50,50,48,47,47,47,47,47,47,50,50,53,54,56,57,59,61,61,63,63,66,66,68,68,69,70,71,72,73,75,75
    db 54,51,51,50,49,49,49,48,48,48,51,51,54,55,57,58,60,62,62,65,65,67,68,69,70,71,72,73,74,75,77,77
    db 54,52,52,50,49,49,49,49,48,48,52,52,55,55,57,58,60,62,63,65,65,68,68,70,71,72,73,74,75,76,78,78
    db 56,53,53,51,51,50,50,50,49,49,52,52,55,56,58,59,61,63,63,66,66,69,69,71,72,73,75,75,77,77,80,80
    db 57,54,54,52,52,51,51,51,50,50,53,53,56,56,58,60,61,63,64,67,67,70,70,72,73,75,76,77,79,79,82,82
    db 58,55,55,53,52,52,52,51,50,51,54,54,56,57,59,60,62,64,65,67,67,71,71,73,74,75,77,78,80,80,83,83
    db 60,57,57,55,54,54,53,53,52,52,55,55,58,58,60,61,63,65,66,68,68,72,72,74,75,77,79,80,82,82,85,85
    db 60,57,57,55,54,54,54,53,52,52,55,55,58,58,60,62,63,65,66,69,69,72,73,75,76,77,79,80,82,82,85,85
    db 63,60,60,58,57,57,56,55,54,55,57,57,60,60,62,63,65,67,68,71,71,74,75,77,78,80,82,83,85,85,89,89
    db 63,60,60,58,57,57,56,55,54,55,57,57,60,60,62,63,65,67,68,71,71,74,75,77,78,80,82,83,85,85,89,89
    db 32,31,31,31,31,31,31,31,32,32,32,33,34,34,36,36,38,39,41,44,44,47,48,50,54,54,58,59,61,65,65,70
    db 31,31,31,32,32,32,32,32,32,32,32,33,34,34,35,35,38,38,40,42,42,46,47,49,52,52,56,57,59,63,63,67
    db 31,31,32,32,32,32,32,32,32,32,32,33,34,34,35,35,38,38,40,42,42,45,46,48,51,51,55,56,58,62,62,67
    db 31,32,32,32,32,32,32,32,32,32,32,33,34,34,35,35,37,38,39,42,42,45,45,47,50,50,54,55,57,61,61,65
    db 31,32,32,32,32,32,32,32,32,32,32,33,33,34,34,34,37,37,38,41,41,44,44,46,49,49,53,54,56,59,59,64
    db 31,32,32,32,32,32,32,32,32,32,32,33,33,34,34,34,37,37,38,41,41,44,44,46,49,49,53,54,56,59,59,64
    db 31,32,32,32,32,32,33,33,33,33,33,34,35,35,36,36,38,39,40,42,42,44,45,47,49,49,53,54,56,59,59,63
    db 31,32,32,32,32,32,33,33,33,34,34,35,35,36,36,36,38,39,40,42,42,45,45,47,50,50,53,54,56,59,59,63
    db 32,32,32,32,32,32,33,33,34,34,34,35,36,36,37,37,39,39,40,42,42,45,45,47,49,49,53,54,55,59,59,63
    db 32,32,32,32,32,32,33,34,34,35,35,36,37,37,38,38,40,40,41,42,42,45,46,47,49,49,52,53,55,58,58,62
    db 32,32,32,32,32,32,33,34,34,35,35,36,37,37,38,38,40,40,41,42,42,45,46,47,49,49,52,53,55,58,58,62
    db 33,33,33,33,33,33,34,35,35,36,36,38,39,40,42,42,43,44,45,46,46,49,50,51,53,53,56,57,59,62,62,66
    db 34,34,34,34,33,33,35,35,36,37,37,39,39,41,42,42,44,45,46,47,47,50,51,52,54,54,57,58,60,63,63,67
    db 34,34,34,34,34,34,35,36,36,37,37,40,41,42,45,45,46,47,48,50,50,52,53,54,56,56,59,60,62,65,65,69
    db 36,35,35,35,34,34,36,36,37,38,38,42,42,45,48,48,50,50,52,54,54,56,57,58,60,60,63,64,65,68,68,72
    db 36,35,35,35,34,34,36,36,37,38,38,42,42,45,48,48,50,50,52,54,54,56,57,58,60,60,63,64,65,68,68,72
    db 38,38,38,37,37,37,38,38,39,40,40,43,44,46,50,50,52,53,54,57,57,59,60,61,64,64,67,68,69,72,72,76
    db 39,38,38,38,37,37,39,39,39,40,40,44,45,47,50,50,53,54,55,58,58,60,61,62,65,65,68,69,70,73,73,77
    db 41,40,40,39,38,38,40,40,40,41,41,45,46,48,52,52,54,55,57,60,60,62,63,65,67,67,70,71,73,75,75,79
    db 44,42,42,42,41,41,42,42,42,42,42,46,47,50,54,54,57,58,60,63,63,66,67,68,71,71,74,75,77,79,79,83
    db 44,42,42,42,41,41,42,42,42,42,42,46,47,50,54,54,57,58,60,63,63,66,67,68,71,71,74,75,77,79,79,83
    db 47,46,45,45,44,44,44,45,45,45,45,49,50,52,56,56,59,60,62,66,66,69,70,72,75,75,78,79,81,84,84,88
    db 48,47,46,45,44,44,45,45,45,46,46,50,51,53,57,57,60,61,63,67,67,70,71,73,76,76,79,80,82,85,85,89
    db 50,49,48,47,46,46,47,47,47,47,47,51,52,54,58,58,61,62,65,68,68,72,73,75,78,78,82,83,85,88,88,92
    db 54,52,51,50,49,49,49,50,49,49,49,53,54,56,60,60,64,65,67,71,71,75,76,78,82,82,86,87,89,92,92,96
    db 54,52,51,50,49,49,49,50,49,49,49,53,54,56,60,60,64,65,67,71,71,75,76,78,82,82,86,87,89,92,92,96
    db 58,56,55,54,53,53,53,53,53,52,52,56,57,59,63,63,67,68,70,74,74,78,79,82,86,86,90,91,93,97,97,101
    db 59,57,56,55,54,54,54,54,54,53,53,57,58,60,64,64,68,69,71,75,75,79,80,83,87,87,91,92,94,98,98,102
    db 61,59,58,57,56,56,56,56,55,55,55,59,60,62,65,65,69,70,73,77,77,81,82,85,89,89,93,94,97,101,101,105
    db 65,63,62,61,59,59,59,59,59,58,58,62,63,65,68,68,72,73,75,79,79,84,85,88,92,92,97,98,101,105,105,109
    db 65,63,62,61,59,59,59,59,59,58,58,62,63,65,68,68,72,73,75,79,79,84,85,88,92,92,97,98,101,105,105,109
    db 70,67,67,65,64,64,63,63,63,62,62,66,67,69,72,72,76,77,79,83,83,88,89,92,96,96,101,102,105,109,109,114
    db 32,31,31,31,30,30,33,33,34,36,36,40,41,44,49,49,48,48,49,49,49,50,50,51,52,52,54,54,55,57,57,59
    db 31,31,31,31,31,31,33,34,36,38,38,41,42,44,48,48,47,47,47,47,47,48,49,49,50,50,52,52,53,55,55,57
    db 31,31,31,31,31,31,34,34,36,38,38,41,42,44,47,47,47,47,47,47,47,48,48,49,50,50,51,52,53,54,54,56
    db 31,31,31,31,31,31,34,35,36,39,39,41,42,44,47,47,46,46,46,46,46,47,47,48,49,49,50,51,52,53,53,55
    db 30,31,31,31,32,32,34,35,37,40,40,42,42,44,46,46,45,45,45,45,45,46,46,47,47,47,49,49,50,52,52,54
    db 30,31,31,31,32,32,34,35,37,40,40,42,42,44,46,46,45,45,45,45,45,46,46,47,47,47,49,49,50,52,52,54
    db 33,33,34,34,34,34,37,38,40,42,42,44,44,45,47,47,46,46,46,45,45,46,46,47,47,47,49,49,50,51,51,53
    db 33,34,34,35,35,35,38,39,40,43,43,44,45,46,47,47,46,46,46,45,45,46,46,47,47,47,49,49,50,51,51,53
    db 34,36,36,36,37,37,40,40,42,45,45,45,46,46,47,47,46,46,46,45,45,46,46,47,47,47,48,49,49,50,50,52
    db 36,38,38,39,40,40,42,43,45,47,47,47,47,47,48,48,47,46,46,45,45,46,46,46,47,47,48,48,49,50,50,51
    db 36,38,38,39,40,40,42,43,45,47,47,47,47,47,48,48,47,46,46,45,45,46,46,46,47,47,48,48,49,50,50,51
    db 40,41,41,41,42,42,44,44,45,47,47,48,48,49,50,50,49,49,49,48,48,49,49,49,49,49,51,51,51,52,52,54
    db 41,42,42,42,42,42,44,45,46,47,47,48,48,49,50,50,50,49,49,49,49,50,50,50,50,50,51,52,52,53,53,55
    db 44,44,44,44,44,44,45,46,46,47,47,49,49,50,51,51,51,51,51,51,51,51,51,51,52,52,53,53,54,54,54,56
    db 49,48,47,47,46,46,47,47,47,48,48,50,50,51,53,53,53,53,53,53,53,54,54,54,54,54,55,55,56,56,56,58
    db 49,48,47,47,46,46,47,47,47,48,48,50,50,51,53,53,53,53,53,53,53,54,54,54,54,54,55,55,56,56,56,58
    db 48,47,47,46,45,45,46,46,46,47,47,49,50,51,53,53,54,54,54,55,55,56,56,56,57,57,58,58,58,59,59,60
    db 48,47,47,46,45,45,46,46,46,46,46,49,49,51,53,53,54,54,55,55,55,56,56,57,57,57,58,58,59,60,60,61
    db 49,47,47,46,45,45,46,46,46,46,46,49,49,51,53,53,54,55,55,57,57,57,58,58,59,59,60,60,60,61,61,63
    db 49,47,47,46,45,45,45,45,45,45,45,48,49,51,53,53,55,55,57,58,58,59,60,60,61,61,62,62,63,63,63,65
    db 49,47,47,46,45,45,45,45,45,45,45,48,49,51,53,53,55,55,57,58,58,59,60,60,61,61,62,62,63,63,63,65
    db 50,48,48,47,46,46,46,46,46,46,46,49,50,51,54,54,56,56,57,59,59,61,61,62,63,63,64,64,65,66,66,67
    db 50,49,48,47,46,46,46,46,46,46,46,49,50,51,54,54,56,56,58,60,60,61,61,62,63,63,65,65,66,67,67,68
    db 51,49,49,48,47,47,47,47,47,46,46,49,50,51,54,54,56,57,58,60,60,62,62,63,65,65,66,66,67,68,68,70
    db 52,50,50,49,47,47,47,47,47,47,47,49,50,52,54,54,57,57,59,61,61,63,63,65,66,66,68,68,69,70,70,72
    db 52,50,50,49,47,47,47,47,47,47,47,49,50,52,54,54,57,57,59,61,61,63,63,65,66,66,68,68,69,70,70,72
    db 54,52,51,50,49,49,49,49,48,48,48,51,51,53,55,55,58,58,60,62,62,64,65,66,68,68,70,70,71,73,73,74
    db 54,52,52,51,49,49,49,49,49,48,48,51,52,53,55,55,58,58,60,62,62,64,65,66,68,68,70,71,72,73,73,75
    db 55,53,53,52,50,50,50,50,49,49,49,51,52,54,56,56,58,59,60,63,63,65,66,67,69,69,71,72,73,74,74,76
    db 57,55,54,53,52,52,51,51,50,50,50,52,53,54,56,56,59,60,61,63,63,66,67,68,70,70,73,73,74,76,76,78
    db 57,55,54,53,52,52,51,51,50,50,50,52,53,54,56,56,59,60,61,63,63,66,67,68,70,70,73,73,74,76,76,78
    db 59,57,56,55,54,54,53,53,52,51,51,54,55,56,58,58,60,61,63,65,65,67,68,70,72,72,74,75,76,78,78,80
    db 32,31,31,31,31,31,31,31,31,32,32,32,32,34,34,35,36,36,38,39,39,42,44,44,47,48,49,53,54,55,59,59
    db 31,31,31,31,32,32,32,32,32,32,32,32,33,34,34,34,35,35,37,39,39,41,43,43,46,47,48,51,52,53,57,57
    db 31,31,32,32,32,32,32,32,32,32,32,32,33,34,34,34,35,35,37,38,38,41,42,43,45,46,47,51,51,53,56,56
    db 31,31,32,32,32,32,32,32,32,32,32,32,33,34,34,34,35,35,37,38,38,41,42,42,45,46,47,51,51,52,56,56
    db 31,32,32,32,32,32,32,32,32,32,32,32,33,33,33,34,34,34,36,37,37,40,41,41,44,45,46,49,50,51,54,54
    db 31,32,32,32,32,32,32,32,32,32,32,32,33,33,33,34,34,34,36,37,37,40,41,41,44,44,45,49,49,50,54,54
    db 31,32,32,32,32,32,32,32,32,33,33,33,33,34,34,34,35,35,36,38,38,40,41,41,44,45,45,49,49,50,54,54
    db 31,32,32,32,32,32,32,33,33,33,34,34,34,35,35,35,36,36,38,39,39,41,42,42,44,45,46,49,50,51,54,54
    db 31,32,32,32,32,32,32,33,33,33,34,34,34,35,35,36,36,36,38,39,39,41,42,42,45,45,46,49,50,51,54,54
    db 32,32,32,32,32,32,33,33,33,34,34,34,35,35,35,36,37,37,38,39,39,41,42,42,45,45,46,49,49,51,54,54
    db 32,32,32,32,32,32,33,34,34,34,35,35,36,37,37,37,38,38,39,40,40,42,42,43,45,46,46,49,49,50,53,53
    db 32,32,32,32,32,32,33,34,34,34,35,35,36,37,37,37,38,38,39,40,40,42,42,43,45,46,46,49,49,50,53,53
    db 32,33,33,33,33,33,33,34,34,35,36,36,36,38,38,39,40,40,41,42,42,44,44,45,47,47,48,51,51,52,55,55
    db 34,34,34,34,33,33,34,35,35,35,37,37,38,39,39,41,42,42,44,45,45,47,47,48,50,51,51,54,54,55,58,58
    db 34,34,34,34,33,33,34,35,35,35,37,37,38,39,39,41,42,42,44,45,45,47,47,48,50,51,51,54,54,55,58,58
    db 35,34,34,34,34,34,34,35,36,36,37,37,39,41,41,43,45,45,47,47,47,49,50,51,53,53,54,57,57,58,61,61
    db 36,35,35,35,34,34,35,36,36,37,38,38,40,42,42,45,48,48,50,50,50,53,54,54,56,57,57,59,60,61,64,64
    db 36,35,35,35,34,34,35,36,36,37,38,38,40,42,42,45,48,48,50,50,50,53,54,54,56,57,57,59,60,61,64,64
    db 38,37,37,37,36,36,36,38,38,38,39,39,41,44,44,47,50,50,51,52,52,55,56,56,58,59,60,62,63,64,67,67
    db 39,39,38,38,37,37,38,39,39,39,40,40,42,45,45,47,50,50,52,54,54,56,58,58,60,61,62,64,65,66,69,69
    db 39,39,38,38,37,37,38,39,39,39,40,40,42,45,45,47,50,50,52,54,54,56,58,58,60,61,62,64,65,66,69,69
    db 42,41,41,41,40,40,40,41,41,41,42,42,44,47,47,49,53,53,55,56,56,60,61,62,64,65,66,69,69,70,73,73
    db 44,43,42,42,41,41,41,42,42,42,42,42,44,47,47,50,54,54,56,58,58,61,63,64,66,67,68,71,71,72,75,75
    db 44,43,43,42,41,41,41,42,42,42,43,43,45,48,48,51,54,54,56,58,58,62,64,64,66,67,68,71,72,73,76,76
    db 47,46,45,45,44,44,44,44,45,45,45,45,47,50,50,53,56,56,58,60,60,64,66,66,69,70,71,74,75,76,79,79
    db 48,47,46,46,45,44,45,45,45,45,46,46,47,51,51,53,57,57,59,61,61,65,67,67,70,71,72,75,76,77,80,80
    db 49,48,47,47,46,45,45,46,46,46,46,46,48,51,51,54,57,57,60,62,62,66,68,68,71,72,73,77,77,78,81,81
    db 53,51,51,51,49,49,49,49,49,49,49,49,51,54,54,57,59,59,62,64,64,69,71,71,74,75,77,81,81,83,86,86
    db 54,52,51,51,50,49,49,50,50,49,49,49,51,54,54,57,60,60,63,65,65,69,71,72,75,76,77,81,82,83,87,87
    db 55,53,53,52,51,50,50,51,51,51,50,50,52,55,55,58,61,61,64,66,66,70,72,73,76,77,78,83,83,85,88,88
    db 59,57,56,56,54,54,54,54,54,54,53,53,55,58,58,61,64,64,67,69,69,73,75,76,79,80,81,86,87,88,92,92
    db 59,57,56,56,54,54,54,54,54,54,53,53,55,58,58,61,64,64,67,69,69,73,75,76,79,80,81,86,87,88,92,92
    db 32,31,31,31,30,30,31,33,33,34,36,36,38,41,41,45,49,49,49,48,48,49,49,49,50,50,51,52,52,53,54,54
    db 31,31,31,31,31,31,31,34,34,35,38,38,39,42,42,45,48,48,47,47,47,47,47,47,49,49,49,50,50,51,53,53
    db 31,31,31,31,31,31,32,34,34,35,38,38,40,42,42,45,47,47,47,47,47,47,47,47,48,48,48,49,50,50,52,52
    db 31,31,31,31,31,31,32,34,34,36,38,38,40,42,42,45,47,47,47,47,47,47,46,47,48,48,48,49,49,50,52,52
    db 30,31,31,31,31,31,32,35,35,36,39,39,41,42,42,44,46,46,46,46,46,45,45,45,46,47,47,48,48,48,50,50
    db 30,31,31,31,31,32,32,35,35,36,40,40,41,42,42,44,46,46,46,45,45,45,45,45,46,46,46,47,47,48,49,49
    db 31,31,32,32,32,32,33,35,36,37,40,40,41,43,43,44,46,46,46,45,45,45,45,45,46,46,46,47,47,48,49,49
    db 33,34,34,34,35,35,35,38,38,40,43,43,43,44,44,46,47,47,46,46,46,45,45,45,46,46,47,47,47,48,49,49
    db 33,34,34,34,35,35,36,38,39,40,43,43,44,45,45,46,47,47,46,46,46,45,45,45,46,46,47,47,47,48,49,49
    db 34,35,35,36,36,36,37,40,40,41,44,44,45,45,45,46,47,47,47,46,46,45,45,45,46,46,46,47,47,48,49,49
    db 36,38,38,38,39,40,40,43,43,44,47,47,47,47,47,47,48,48,47,46,46,45,45,45,46,46,46,46,47,47,48,48
    db 36,38,38,38,39,40,40,43,43,44,47,47,47,47,47,47,48,48,47,46,46,45,45,45,46,46,46,46,47,47,48,48
    db 38,39,40,40,41,41,41,43,44,45,47,47,47,48,48,48,49,49,48,48,48,47,47,47,47,47,47,48,48,48,49,49
    db 41,42,42,42,42,42,43,44,45,45,47,47,48,48,48,49,50,50,50,49,49,49,49,49,50,50,50,50,50,51,52,52
    db 41,42,42,42,42,42,43,44,45,45,47,47,48,48,48,49,50,50,50,49,49,49,49,49,50,50,50,50,50,51,52,52
    db 45,45,45,45,44,44,44,46,46,46,47,47,48,49,49,50,51,51,51,51,51,51,51,51,52,52,52,52,52,52,53,53
    db 49,48,47,47,46,46,46,47,47,47,48,48,49,50,50,51,53,53,53,53,53,53,53,53,54,54,54,54,54,54,55,55
    db 49,48,47,47,46,46,46,47,47,47,48,48,49,50,50,51,53,53,53,53,53,53,53,53,54,54,54,54,54,54,55,55
    db 49,47,47,47,46,46,46,46,46,47,47,47,48,50,50,51,53,53,53,54,54,54,55,55,55,55,55,56,56,56,57,57
    db 48,47,47,47,46,45,45,46,46,46,46,46,48,49,49,51,53,53,54,54,54,55,55,56,56,56,56,57,57,58,58,58
    db 48,47,47,47,46,45,45,46,46,46,46,46,48,49,49,51,53,53,54,54,54,55,55,56,56,56,56,57,57,58,58,58
    db 49,47,47,47,45,45,45,45,45,45,45,45,47,49,49,51,53,53,54,55,55,57,57,58,58,59,59,60,60,60,61,61
    db 49,47,47,46,45,45,45,45,45,45,45,45,47,49,49,51,53,53,55,55,55,57,58,58,59,60,60,61,61,61,62,62
    db 49,47,47,47,45,45,45,45,45,45,45,45,47,49,49,51,53,53,55,56,56,58,58,59,59,60,60,61,61,62,63,63
    db 50,49,48,48,46,46,46,46,46,46,46,46,47,50,50,52,54,54,55,56,56,58,59,59,61,61,61,63,63,63,64,64
    db 50,49,48,48,47,46,46,46,46,46,46,46,47,50,50,52,54,54,55,56,56,59,60,60,61,61,62,63,63,64,65,65
    db 51,49,48,48,47,46,46,47,47,46,46,46,47,50,50,52,54,54,55,56,56,59,60,60,61,62,62,64,64,64,66,66
    db 52,50,49,49,48,47,47,47,47,47,46,46,48,50,50,52,54,54,56,57,57,60,61,61,63,63,64,66,66,67,68,68
    db 52,50,50,49,48,47,47,47,47,47,47,47,48,50,50,52,54,54,56,57,57,60,61,61,63,63,64,66,66,67,68,68
    db 53,51,50,50,48,48,48,48,48,48,47,47,48,51,51,52,54,54,56,58,58,60,61,62,63,64,64,67,67,68,69,69
    db 54,53,52,52,50,49,49,49,49,49,48,48,49,52,52,53,55,55,57,58,58,61,62,63,64,65,66,68,68,69,71,71
    db 54,53,52,52,50,49,49,49,49,49,48,48,49,52,52,53,55,55,57,58,58,61,62,63,64,65,66,68,68,69,71,71
    db 32,31,31,31,31,31,31,31,31,31,31,32,32,32,32,34,34,34,35,36,36,38,39,39,41,44,44,45,47,48,48,51
    db 31,31,31,31,31,31,31,32,32,32,32,32,32,32,33,34,34,34,35,35,35,37,39,39,40,43,43,44,46,47,47,50
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,33,34,34,34,35,35,35,37,38,38,40,42,42,43,45,46,46,49
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,33,34,34,34,35,35,35,37,38,38,40,42,42,43,45,46,46,49
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,33,34,34,34,34,35,35,36,38,38,39,42,42,42,45,45,45,48
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,34,34,34,34,36,37,37,38,41,41,41,44,44,44,47
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,34,34,34,34,36,37,37,38,41,41,41,44,44,44,47
    db 31,32,32,32,32,32,32,32,32,32,32,33,33,33,33,34,34,34,34,35,35,36,38,38,39,41,41,42,44,45,45,47
    db 31,32,32,32,32,32,32,32,33,33,33,33,33,33,34,35,35,35,36,36,36,37,39,39,40,42,42,42,44,45,45,48
    db 31,32,32,32,32,32,32,32,33,33,33,33,34,34,34,35,35,35,36,36,36,38,39,39,40,42,42,42,45,45,45,48
    db 31,32,32,32,32,32,32,32,33,33,33,33,34,34,34,35,35,35,36,36,36,38,39,39,40,42,42,42,45,45,45,48
    db 32,32,32,32,32,32,32,33,33,33,33,34,35,35,35,36,36,36,37,37,37,39,40,40,41,42,42,43,45,45,45,48
    db 32,32,32,32,32,32,32,33,33,34,34,35,35,35,36,37,37,37,38,38,38,39,40,40,41,42,42,43,45,46,46,48
    db 32,32,32,32,32,32,32,33,33,34,34,35,35,35,36,37,37,37,38,38,38,39,40,40,41,42,42,43,45,46,46,48
    db 32,33,33,33,33,33,33,33,34,34,34,35,36,36,36,38,38,38,39,40,40,41,42,42,43,44,44,45,47,47,47,50
    db 34,34,34,34,34,33,33,34,35,35,35,36,37,37,38,39,39,40,42,42,42,44,45,45,46,47,47,48,50,51,51,53
    db 34,34,34,34,34,33,33,34,35,35,35,36,37,37,38,39,39,40,42,42,42,44,45,45,46,47,47,48,50,51,51,53
    db 34,34,34,34,34,34,34,34,35,35,35,36,37,37,38,40,40,41,43,44,44,45,46,46,47,49,49,49,51,52,52,54
    db 35,35,35,35,34,34,34,34,36,36,36,37,38,38,39,42,42,43,46,47,47,48,49,49,50,52,52,53,55,55,55,57
    db 36,35,35,35,35,34,34,35,36,36,36,37,38,38,40,42,42,44,47,48,48,50,50,50,52,54,54,54,56,57,57,58
    db 36,35,35,35,35,34,34,35,36,36,36,37,38,38,40,42,42,44,47,48,48,50,50,50,52,54,54,54,56,57,57,58
    db 38,37,37,37,36,36,36,36,37,38,38,39,39,39,41,44,44,45,48,50,50,51,52,52,54,56,56,57,58,59,59,61
    db 39,39,38,38,38,37,37,38,39,39,39,40,40,40,42,45,45,46,49,50,50,52,54,54,55,58,58,58,60,61,61,63
    db 39,39,38,38,38,37,37,38,39,39,39,40,40,40,42,45,45,46,49,50,50,52,54,54,55,58,58,58,60,61,61,63
    db 41,40,40,40,39,38,38,39,40,40,40,41,41,41,43,46,46,47,50,52,52,54,55,55,57,60,60,60,62,63,63,66
    db 44,43,42,42,42,41,41,41,42,42,42,42,42,42,44,47,47,49,52,54,54,56,58,58,60,63,63,64,66,67,67,69
    db 44,43,42,42,42,41,41,41,42,42,42,42,42,42,44,47,47,49,52,54,54,56,58,58,60,63,63,64,66,67,67,69
    db 45,44,43,43,42,41,41,42,42,42,42,43,43,43,45,48,48,49,53,54,54,57,58,58,60,64,64,65,67,68,68,70
    db 47,46,45,45,45,44,44,44,44,45,45,45,45,45,47,50,50,51,55,56,56,58,60,60,62,66,66,67,69,70,70,73
    db 48,47,46,46,45,44,44,45,45,45,45,45,46,46,47,51,51,52,55,57,57,59,61,61,63,67,67,68,70,71,71,74
    db 48,47,46,46,45,44,44,45,45,45,45,45,46,46,47,51,51,52,55,57,57,59,61,61,63,67,67,68,70,71,71,74
    db 51,50,49,49,48,47,47,47,48,48,48,48,48,48,50,53,53,54,57,58,58,61,63,63,66,69,69,70,73,74,74,77
    db 32,31,31,31,31,30,30,31,33,33,33,35,36,36,38,41,41,43,47,49,49,49,48,48,49,49,49,49,50,50,50,51
    db 31,31,31,31,31,31,31,31,33,34,34,36,37,37,39,42,42,43,47,48,48,48,47,47,47,47,47,48,49,49,49,50
    db 31,31,31,31,31,31,31,32,34,34,34,37,38,38,40,42,42,43,46,47,47,47,47,47,47,47,47,47,48,48,48,49
    db 31,31,31,31,31,31,31,32,34,34,34,37,38,38,40,42,42,43,46,47,47,47,47,47,47,47,47,47,48,48,48,49
    db 31,31,31,31,31,31,31,32,34,35,35,37,39,39,40,42,42,43,46,47,47,46,46,46,46,46,46,46,47,47,47,48
    db 30,31,31,31,31,32,32,32,34,35,35,38,40,40,41,42,42,43,45,46,46,46,45,45,45,45,45,45,46,46,46,47
    db 30,31,31,31,31,32,32,32,34,35,35,38,40,40,41,42,42,43,45,46,46,46,45,45,45,45,45,45,46,46,46,47
    db 31,31,32,32,32,32,32,33,35,36,36,38,40,40,41,43,43,43,46,46,46,46,45,45,45,45,45,45,46,46,46,47
    db 33,33,34,34,34,34,34,35,37,38,38,41,42,42,43,44,44,45,46,47,47,46,46,46,46,45,45,45,46,46,46,47
    db 33,34,34,34,35,35,35,36,38,39,39,41,43,43,44,45,45,45,47,47,47,46,46,46,46,45,45,45,46,46,46,47
    db 33,34,34,34,35,35,35,36,38,39,39,41,43,43,44,45,45,45,47,47,47,46,46,46,46,45,45,45,46,46,46,47
    db 35,36,37,37,37,38,38,38,41,41,41,44,46,46,46,46,46,46,47,47,47,47,46,46,46,45,45,45,46,46,46,47
    db 36,37,38,38,39,40,40,40,42,43,43,46,47,47,47,47,47,47,47,48,48,47,46,46,46,45,45,45,46,46,46,46
    db 36,37,38,38,39,40,40,40,42,43,43,46,47,47,47,47,47,47,47,48,48,47,46,46,46,45,45,45,46,46,46,46
    db 38,39,40,40,40,41,41,41,43,44,44,46,47,47,47,48,48,48,48,49,49,48,48,48,47,47,47,47,47,47,47,48
    db 41,42,42,42,42,42,42,43,44,45,45,46,47,47,48,48,48,49,50,50,50,50,49,49,49,49,49,49,50,50,50,50
    db 41,42,42,42,42,42,42,43,44,45,45,46,47,47,48,48,48,49,50,50,50,50,49,49,49,49,49,49,50,50,50,50
    db 43,43,43,43,43,43,43,43,45,45,45,46,47,47,48,49,49,49,50,51,51,50,50,50,50,50,50,50,50,50,50,51
    db 47,47,46,46,46,45,45,46,46,47,47,47,47,47,48,50,50,50,52,52,52,52,52,52,52,52,52,52,53,53,53,53
    db 49,48,47,47,47,46,46,46,47,47,47,47,48,48,49,50,50,51,52,53,53,53,53,53,53,53,53,53,54,54,54,54
    db 49,48,47,47,47,46,46,46,47,47,47,47,48,48,49,50,50,51,52,53,53,53,53,53,53,53,53,53,54,54,54,54
    db 49,48,47,47,46,46,46,46,46,46,46,47,47,47,48,50,50,50,52,53,53,53,54,54,54,55,55,55,55,55,55,56
    db 48,47,47,47,46,45,45,45,46,46,46,46,46,46,48,49,49,50,52,53,53,54,54,54,55,55,55,56,56,56,56,57
    db 48,47,47,47,46,45,45,45,46,46,46,46,46,46,48,49,49,50,52,53,53,54,54,54,55,55,55,56,56,56,56,57
    db 49,47,47,47,46,45,45,45,46,46,46,46,46,46,47,49,49,50,52,53,53,54,55,55,55,57,57,57,57,58,58,58
    db 49,47,47,47,46,45,45,45,45,45,45,45,45,45,47,49,49,50,52,53,53,55,55,55,57,58,58,59,59,60,60,60
    db 49,47,47,47,46,45,45,45,45,45,45,45,45,45,47,49,49,50,52,53,53,55,55,55,57,58,58,59,59,60,60,60
    db 49,48,47,47,46,45,45,45,45,45,45,45,45,45,47,49,49,50,52,53,53,55,56,56,57,59,59,59,60,60,60,61
    db 50,49,48,48,47,46,46,46,46,46,46,46,46,46,47,50,50,50,53,54,54,55,56,56,57,59,59,60,61,61,61,62
    db 50,49,48,48,47,46,46,46,46,46,46,46,46,46,47,50,50,50,53,54,54,55,56,56,58,60,60,60,61,61,61,63
    db 50,49,48,48,47,46,46,46,46,46,46,46,46,46,47,50,50,50,53,54,54,55,56,56,58,60,60,60,61,61,61,63
    db 51,50,49,49,48,47,47,47,47,47,47,47,46,46,48,50,50,51,53,54,54,56,57,57,58,60,60,61,62,63,63,64
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,33,34,34,34,35,36,36,36,37,39,39,39,41,44,44
    db 31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,33,34,34,34,34,35,35,35,37,39,39,39,41,43,43
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,34,34,34,34,35,35,35,37,38,38,38,40,42,42
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,34,34,34,34,35,35,35,37,38,38,38,40,42,42
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,34,34,34,34,35,35,35,37,38,38,38,40,42,42
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,34,34,34,34,35,35,35,36,38,38,38,39,41,41
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,34,34,34,34,36,37,37,37,39,41,41
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,34,34,34,34,36,37,37,37,39,41,41
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,34,34,34,34,36,37,37,37,39,41,41
    db 31,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,34,34,34,34,35,35,35,35,37,38,38,38,40,41,41
    db 31,32,32,32,32,32,32,32,32,33,33,33,33,33,34,34,34,34,35,35,35,36,36,36,36,38,39,39,39,40,42,42
    db 31,32,32,32,32,32,32,32,32,33,33,33,33,33,34,34,34,34,35,35,35,36,36,36,36,38,39,39,39,40,42,42
    db 31,32,32,32,32,32,32,32,32,33,33,33,33,33,34,34,34,34,35,35,35,36,36,36,36,38,39,39,39,40,42,42
    db 32,32,32,32,32,32,32,32,32,33,33,33,33,34,34,34,34,35,36,36,36,36,37,37,37,38,40,40,40,41,42,42
    db 32,32,32,32,32,32,32,32,32,33,34,34,34,34,35,35,35,36,37,37,37,37,38,38,38,39,40,40,40,41,42,42
    db 32,32,32,32,32,32,32,32,32,33,34,34,34,34,35,35,35,36,37,37,37,37,38,38,38,39,40,40,40,41,42,42
    db 32,32,32,32,32,32,32,32,32,33,34,34,34,34,35,35,35,36,37,37,37,37,38,38,38,39,40,40,40,41,42,42
    db 33,33,33,33,33,33,33,33,33,34,34,34,34,35,36,36,36,37,38,38,38,39,40,40,40,41,42,42,42,44,45,45
    db 34,34,34,34,34,34,33,33,33,34,35,35,35,36,37,37,37,38,39,39,39,41,42,42,42,44,45,45,45,46,47,47
    db 34,34,34,34,34,34,33,33,33,34,35,35,35,36,37,37,37,38,39,39,39,41,42,42,42,44,45,45,45,46,47,47
    db 34,34,34,34,34,34,33,33,33,34,35,35,35,36,37,37,37,38,39,39,39,41,42,42,42,44,45,45,45,46,47,47
    db 35,34,34,34,34,34,34,34,34,35,36,36,36,36,37,37,37,39,41,41,41,43,45,45,45,46,47,47,47,49,50,50
    db 36,35,35,35,35,35,34,34,34,35,36,36,36,37,38,38,38,40,42,42,42,45,48,48,48,49,50,50,50,52,54,54
    db 36,35,35,35,35,35,34,34,34,35,36,36,36,37,38,38,38,40,42,42,42,45,48,48,48,49,50,50,50,52,54,54
    db 36,35,35,35,35,35,34,34,34,35,36,36,36,37,38,38,38,40,42,42,42,45,48,48,48,49,50,50,50,52,54,54
    db 37,37,37,37,37,36,36,36,36,37,38,38,38,38,39,39,39,41,44,44,44,46,49,49,49,51,52,52,52,54,56,56
    db 39,39,38,38,38,38,37,37,37,38,39,39,39,40,40,40,40,42,45,45,45,47,50,50,50,52,54,54,54,56,58,58
    db 39,39,38,38,38,38,37,37,37,38,39,39,39,40,40,40,40,42,45,45,45,47,50,50,50,52,54,54,54,56,58,58
    db 39,39,38,38,38,38,37,37,37,38,39,39,39,40,40,40,40,42,45,45,45,47,50,50,50,52,54,54,54,56,58,58
    db 41,41,40,40,40,39,39,39,39,40,40,40,40,41,41,41,41,44,46,46,46,49,52,52,52,54,56,56,56,58,60,60
    db 44,43,42,42,42,41,41,41,41,41,42,42,42,42,42,42,42,45,47,47,47,50,54,54,54,56,58,58,58,60,63,63
    db 44,43,42,42,42,41,41,41,41,41,42,42,42,42,42,42,42,45,47,47,47,50,54,54,54,56,58,58,58,60,63,63
    db 32,31,31,31,31,31,30,30,30,32,33,33,33,35,36,36,36,39,41,41,41,45,49,49,49,49,48,48,48,49,49,49
    db 31,31,31,31,31,31,31,31,31,32,34,34,34,35,37,37,37,39,42,42,42,45,48,48,48,48,48,48,48,48,48,48
    db 31,31,31,31,31,31,31,31,31,33,34,34,34,36,38,38,38,40,42,42,42,45,47,47,47,47,47,47,47,47,47,47
    db 31,31,31,31,31,31,31,31,31,33,34,34,34,36,38,38,38,40,42,42,42,45,47,47,47,47,47,47,47,47,47,47
    db 31,31,31,31,31,31,31,31,31,33,34,34,34,36,38,38,38,40,42,42,42,45,47,47,47,47,47,47,47,47,47,47
    db 31,31,31,31,31,31,31,31,31,33,35,35,35,37,39,39,39,41,42,42,42,44,47,47,47,46,46,46,46,46,46,46
    db 30,31,31,31,31,31,32,32,32,33,35,35,35,37,40,40,40,41,42,42,42,44,46,46,46,46,45,45,45,45,45,45
    db 30,31,31,31,31,31,32,32,32,33,35,35,35,37,40,40,40,41,42,42,42,44,46,46,46,46,45,45,45,45,45,45
    db 30,31,31,31,31,31,32,32,32,33,35,35,35,37,40,40,40,41,42,42,42,44,46,46,46,46,45,45,45,45,45,45
    db 32,32,33,33,33,33,33,33,33,35,37,37,37,39,41,41,41,42,43,43,43,45,47,47,47,46,46,46,46,45,45,45
    db 33,34,34,34,34,35,35,35,35,37,39,39,39,41,43,43,43,44,45,45,45,46,47,47,47,47,46,46,46,46,45,45
    db 33,34,34,34,34,35,35,35,35,37,39,39,39,41,43,43,43,44,45,45,45,46,47,47,47,47,46,46,46,46,45,45
    db 33,34,34,34,34,35,35,35,35,37,39,39,39,41,43,43,43,44,45,45,45,46,47,47,47,47,46,46,46,46,45,45
    db 35,35,36,36,36,37,37,37,37,39,41,41,41,43,45,45,45,45,46,46,46,47,47,47,47,47,46,46,46,46,45,45
    db 36,37,38,38,38,39,40,40,40,41,43,43,43,45,47,47,47,47,47,47,47,47,48,48,48,47,46,46,46,46,45,45
    db 36,37,38,38,38,39,40,40,40,41,43,43,43,45,47,47,47,47,47,47,47,47,48,48,48,47,46,46,46,46,45,45
    db 36,37,38,38,38,39,40,40,40,41,43,43,43,45,47,47,47,47,47,47,47,47,48,48,48,47,46,46,46,46,45,45
    db 39,39,40,40,40,41,41,41,41,42,44,44,44,45,47,47,47,47,48,48,48,48,49,49,49,48,48,48,48,47,47,47
    db 41,42,42,42,42,42,42,42,42,43,45,45,45,46,47,47,47,48,48,48,48,49,50,50,50,50,49,49,49,49,49,49
    db 41,42,42,42,42,42,42,42,42,43,45,45,45,46,47,47,47,48,48,48,48,49,50,50,50,50,49,49,49,49,49,49
    db 41,42,42,42,42,42,42,42,42,43,45,45,45,46,47,47,47,48,48,48,48,49,50,50,50,50,49,49,49,49,49,49
    db 45,45,45,45,45,44,44,44,44,45,46,46,46,47,47,47,47,48,49,49,49,50,51,51,51,51,51,51,51,51,51,51
    db 49,48,47,47,47,47,46,46,46,47,47,47,47,47,48,48,48,49,50,50,50,51,53,53,53,53,53,53,53,53,53,53
    db 49,48,47,47,47,47,46,46,46,47,47,47,47,47,48,48,48,49,50,50,50,51,53,53,53,53,53,53,53,53,53,53
    db 49,48,47,47,47,47,46,46,46,47,47,47,47,47,48,48,48,49,50,50,50,51,53,53,53,53,53,53,53,53,53,53
    db 49,48,47,47,47,46,46,46,46,46,47,47,47,47,47,47,47,48,50,50,50,51,53,53,53,53,53,53,53,54,54,54
    db 48,48,47,47,47,46,45,45,45,46,46,46,46,46,46,46,46,48,49,49,49,51,53,53,53,53,54,54,54,55,55,55
    db 48,48,47,47,47,46,45,45,45,46,46,46,46,46,46,46,46,48,49,49,49,51,53,53,53,53,54,54,54,55,55,55
    db 48,48,47,47,47,46,45,45,45,46,46,46,46,46,46,46,46,48,49,49,49,51,53,53,53,53,54,54,54,55,55,55
    db 49,48,47,47,47,46,45,45,45,45,46,46,46,46,46,46,46,47,49,49,49,51,53,53,53,54,55,55,55,56,57,57
    db 49,48,47,47,47,46,45,45,45,45,45,45,45,45,45,45,45,47,49,49,49,51,53,53,53,54,55,55,55,57,58,58
    db 49,48,47,47,47,46,45,45,45,45,45,45,45,45,45,45,45,47,49,49,49,51,53,53,53,54,55,55,55,57,58,58
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,33,34,34,34,34,35,36,36,36,37
    db 31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,33,34,34,34,34,35,35,35,35,37
    db 31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,34,34,34,34,35,35,35,35,36
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,34,34,34,34,35,35,35,35,36
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,34,34,34,34,35,35,35,35,36
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,34,34,34,34,35,35,35,35,36
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,34,34,34,34,34,35,35,35,36
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,34,34,34,34,34,35
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,34,34,34,34,34,35
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,34,34,34,34,34,35
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,34,34,34,34,34,35
    db 31,31,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,33,33,34,34,34,34,34,35,35,35,35,36
    db 31,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,33,33,34,34,35,35,35,35,36,36,36,36,37
    db 31,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,34,34,34,34,34,35,35,35,35,36,36,36,36,36,37
    db 31,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,34,34,34,34,34,35,35,35,35,36,36,36,36,36,37
    db 31,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,34,34,34,34,34,35,35,35,35,36,36,36,36,36,37
    db 32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,34,34,34,34,34,35,35,36,36,36,36,37,37,37,37,38
    db 32,32,32,32,32,32,32,32,32,32,32,33,33,34,34,34,34,35,35,35,35,35,36,36,36,36,37,37,38,38,38,39
    db 32,32,32,32,32,32,32,32,32,32,32,33,33,34,34,34,34,35,35,35,35,36,36,37,37,37,37,38,38,38,38,39
    db 32,32,32,32,32,32,32,32,32,32,32,33,33,34,34,34,34,35,35,35,35,36,36,37,37,37,37,38,38,38,38,39
    db 32,32,32,32,32,32,32,32,32,32,32,33,33,34,34,34,34,35,35,35,35,36,36,37,37,37,37,38,38,38,38,39
    db 32,32,33,33,33,33,33,33,33,33,33,33,34,34,34,34,35,35,36,36,36,36,37,38,38,38,38,39,40,40,40,41
    db 33,33,33,33,33,33,33,33,33,33,33,34,34,35,35,35,35,36,36,36,36,37,38,39,39,39,40,41,42,42,42,42
    db 34,34,34,34,34,34,34,33,33,33,33,34,35,35,35,35,36,36,37,37,37,38,39,39,39,39,41,42,42,42,42,43
    db 34,34,34,34,34,34,34,33,33,33,33,34,35,35,35,35,36,36,37,37,37,38,39,39,39,39,41,42,42,42,42,43
    db 34,34,34,34,34,34,34,33,33,33,33,34,35,35,35,35,36,36,37,37,37,38,39,39,39,39,41,42,42,42,42,43
    db 34,34,34,34,34,34,34,34,34,34,34,34,35,36,36,36,36,37,37,37,37,38,40,41,41,41,42,44,45,45,45,45
    db 35,35,35,35,35,35,34,34,34,34,34,35,36,36,36,36,37,37,38,38,38,39,41,42,42,42,44,46,47,47,47,48
    db 36,35,35,35,35,35,35,34,34,34,34,35,36,36,36,36,37,38,38,38,38,40,42,42,42,42,45,47,48,48,48,49
    db 36,35,35,35,35,35,35,34,34,34,34,35,36,36,36,36,37,38,38,38,38,40,42,42,42,42,45,47,48,48,48,49
    db 36,35,35,35,35,35,35,34,34,34,34,35,36,36,36,36,37,38,38,38,38,40,42,42,42,42,45,47,48,48,48,49
    db 37,37,36,36,36,36,36,35,35,35,35,36,37,37,37,37,38,39,39,39,39,41,42,43,43,43,45,48,49,49,49,50
    db 32,31,31,31,31,31,31,30,30,30,30,31,33,33,33,33,34,36,36,36,36,38,40,41,41,41,44,47,49,49,49,49
    db 31,31,31,31,31,31,31,31,30,30,30,32,33,34,34,34,35,36,37,37,37,39,41,42,42,42,44,47,48,48,48,48
    db 31,31,31,31,31,31,31,31,31,31,31,32,33,34,34,34,36,37,38,38,38,39,41,42,42,42,44,46,48,48,48,47
    db 31,31,31,31,31,31,31,31,31,31,31,32,34,34,34,34,36,37,38,38,38,40,41,42,42,42,44,46,47,47,47,47
    db 31,31,31,31,31,31,31,31,31,31,31,32,34,34,34,34,36,37,38,38,38,40,41,42,42,42,44,46,47,47,47,47
    db 31,31,31,31,31,31,31,31,31,31,31,32,34,34,34,34,36,37,38,38,38,40,41,42,42,42,44,46,47,47,47,47
    db 31,31,31,31,31,31,31,31,31,31,31,33,34,35,35,35,36,38,39,39,39,40,41,42,42,42,44,46,47,47,47,47
    db 30,31,31,31,31,31,31,31,31,31,31,33,34,35,35,35,37,38,39,39,39,41,42,42,42,42,44,46,46,46,46,46
    db 30,30,31,31,31,31,31,31,32,32,32,33,34,35,35,35,37,39,40,40,40,41,42,42,42,42,44,45,46,46,46,46
    db 30,30,31,31,31,31,31,31,32,32,32,33,34,35,35,35,37,39,40,40,40,41,42,42,42,42,44,45,46,46,46,46
    db 30,30,31,31,31,31,31,31,32,32,32,33,34,35,35,35,37,39,40,40,40,41,42,42,42,42,44,45,46,46,46,46
    db 31,32,32,32,32,32,33,33,33,33,33,34,36,37,37,37,38,40,41,41,41,42,43,43,43,43,44,46,46,46,46,46
    db 33,33,33,34,34,34,34,34,34,34,34,36,37,38,38,38,40,41,42,42,42,43,44,44,44,44,45,46,47,47,47,46
    db 33,34,34,34,34,34,35,35,35,35,35,37,38,39,39,39,40,42,43,43,43,44,44,45,45,45,46,47,47,47,47,47
    db 33,34,34,34,34,34,35,35,35,35,35,37,38,39,39,39,40,42,43,43,43,44,44,45,45,45,46,47,47,47,47,47
    db 33,34,34,34,34,34,35,35,35,35,35,37,38,39,39,39,40,42,43,43,43,44,44,45,45,45,46,47,47,47,47,47
    db 34,35,36,36,36,36,36,37,37,37,37,38,40,40,40,40,42,44,45,45,45,45,45,46,46,46,46,47,47,47,47,47
    db 36,36,37,37,37,37,38,38,39,39,39,40,41,42,42,42,44,46,46,46,46,47,47,47,47,47,47,47,47,47,47,47
    db 36,37,38,38,38,38,39,39,40,40,40,41,42,43,43,43,45,46,47,47,47,47,47,47,47,47,47,47,48,48,48,47
    db 36,37,38,38,38,38,39,39,40,40,40,41,42,43,43,43,45,46,47,47,47,47,47,47,47,47,47,47,48,48,48,47
    db 36,37,38,38,38,38,39,39,40,40,40,41,42,43,43,43,45,46,47,47,47,47,47,47,47,47,47,47,48,48,48,47
    db 38,39,39,40,40,40,40,41,41,41,41,42,43,44,44,44,45,47,47,47,47,47,48,48,48,48,48,48,49,49,49,48
    db 40,41,41,41,41,41,41,42,42,42,42,43,44,44,44,44,45,47,47,47,47,48,48,48,48,48,49,49,50,50,50,49
    db 41,42,42,42,42,42,42,42,42,42,42,43,44,45,45,45,46,47,47,47,47,48,48,48,48,48,49,50,50,50,50,50
    db 41,42,42,42,42,42,42,42,42,42,42,43,44,45,45,45,46,47,47,47,47,48,48,48,48,48,49,50,50,50,50,50
    db 41,42,42,42,42,42,42,42,42,42,42,43,44,45,45,45,46,47,47,47,47,48,48,48,48,48,49,50,50,50,50,50
    db 44,44,44,44,44,44,44,44,44,44,44,44,45,46,46,46,46,47,47,47,47,48,49,49,49,49,50,51,51,51,51,51
    db 47,47,46,46,46,46,46,46,45,45,45,46,46,47,47,47,47,47,47,47,47,48,49,50,50,50,51,52,52,52,52,52
    db 49,48,48,47,47,47,47,46,46,46,46,46,47,47,47,47,47,47,48,48,48,49,50,50,50,50,51,52,53,53,53,53
    db 49,48,48,47,47,47,47,46,46,46,46,46,47,47,47,47,47,47,48,48,48,49,50,50,50,50,51,52,53,53,53,53
    db 49,48,48,47,47,47,47,46,46,46,46,46,47,47,47,47,47,47,48,48,48,49,50,50,50,50,51,52,53,53,53,53
    db 49,48,47,47,47,47,47,46,46,46,46,46,46,47,47,47,47,47,47,47,47,48,49,50,50,50,51,52,53,53,53,53
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,33,34,34
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,33,34,34
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,34,34
    db 31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,34,34
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,34,34
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,34,34
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,34,34
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,34,34
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,34,34
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,33,34,34
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,33,33,33,33,34,34,34,34
    db 31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,33,33,33,33,34,34,34,35,35
    db 31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,34,34,34,34,34,34,35,35,35
    db 31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,34,34,34,34,34,34,35,35,35
    db 31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,34,34,34,34,34,34,35,35,35
    db 31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,34,34,34,34,34,34,35,35,35
    db 32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,34,34,34,34,34,34,34,35,35,35,35
    db 32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,34,34,34,35,35,35,35,35,35,36,36
    db 32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,34,34,34,34,34,34,35,35,35,35,35,35,36,36,36
    db 32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,34,34,34,34,34,35,35,35,35,35,35,36,36,37,37
    db 32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,34,34,34,34,34,35,35,35,35,35,35,36,36,37,37
    db 32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,34,34,34,34,34,35,35,35,35,35,35,36,36,37,37
    db 32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,34,34,34,34,34,34,35,35,35,35,35,35,36,36,37,37
    db 32,32,33,33,33,33,33,33,33,33,33,33,33,33,33,34,34,34,34,34,34,35,35,35,36,36,36,36,36,37,38,38
    db 33,33,33,33,33,33,33,33,33,33,33,33,33,33,33,34,34,35,35,35,35,35,35,36,36,36,36,36,37,38,38,38
    db 34,34,34,34,34,34,34,34,34,33,33,33,33,33,34,34,35,35,35,35,35,35,36,36,37,37,37,37,38,38,39,39
    db 34,34,34,34,34,34,34,34,34,33,33,33,33,33,34,34,35,35,35,35,35,35,36,36,37,37,37,37,38,38,39,39
    db 32,31,31,31,31,31,31,31,31,30,30,30,30,30,31,32,33,33,33,33,33,34,35,36,36,36,36,37,38,40,41,41
    db 31,31,31,31,31,31,31,31,31,31,30,30,30,30,31,32,33,34,34,34,34,35,36,37,37,37,37,37,39,40,42,42
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,33,34,34,34,34,35,36,37,37,37,37,38,39,40,42,42
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,34,34,34,34,34,35,36,38,38,38,38,38,40,41,42,42
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,33,34,34,34,34,34,35,37,38,38,38,38,39,40,41,42,42
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,33,34,34,34,34,34,35,37,38,38,38,38,39,40,41,42,42
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,33,34,34,34,34,34,35,37,38,38,38,38,39,40,41,42,42
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,33,34,34,34,34,34,36,37,38,38,38,38,39,40,41,42,42
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,33,34,35,35,35,35,36,37,38,39,39,39,39,40,41,42,42
    db 30,31,31,31,31,31,31,31,31,31,31,31,31,31,32,33,34,35,35,35,35,36,37,39,39,39,39,40,40,41,42,42
    db 30,30,31,31,31,31,31,31,31,31,32,32,32,32,32,33,34,35,35,35,35,36,38,39,40,40,40,40,41,42,42,42
    db 30,30,31,31,31,31,31,31,31,31,32,32,32,32,32,33,34,35,35,35,35,36,38,39,40,40,40,40,41,42,42,42
    db 30,30,31,31,31,31,31,31,31,31,32,32,32,32,32,33,34,35,35,35,35,36,38,39,40,40,40,40,41,42,42,42
    db 30,30,31,31,31,31,31,31,31,31,32,32,32,32,32,33,34,35,35,35,35,36,38,39,40,40,40,40,41,42,42,42
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,33,34,35,36,36,36,36,37,38,40,40,40,40,41,41,42,43,43
    db 32,32,32,32,33,33,33,33,33,33,33,33,33,33,34,35,36,37,37,37,37,38,39,41,41,41,41,42,42,43,43,43
    db 33,33,33,34,34,34,34,34,34,34,34,34,34,34,35,36,37,38,38,38,38,39,41,42,42,42,42,43,43,44,44,44
    db 33,34,34,34,34,34,34,34,35,35,35,35,35,35,36,37,38,39,39,39,39,40,41,43,43,43,43,43,44,44,45,45
    db 33,34,34,34,34,34,34,34,35,35,35,35,35,35,36,37,38,39,39,39,39,40,41,43,43,43,43,43,44,44,45,45
    db 33,34,34,34,34,34,34,34,35,35,35,35,35,35,36,37,38,39,39,39,39,40,41,43,43,43,43,43,44,44,45,45
    db 33,34,34,34,34,34,34,34,35,35,35,35,35,35,36,37,38,39,39,39,39,40,41,43,43,43,43,43,44,44,45,45
    db 34,35,35,35,35,35,35,36,36,36,36,36,36,36,37,38,39,40,40,40,40,41,42,44,44,44,44,44,45,45,45,45
    db 35,36,36,36,37,37,37,37,37,37,38,38,38,38,38,39,41,41,41,41,41,42,44,45,46,46,46,46,46,46,46,46
    db 36,37,37,38,38,38,38,38,38,39,39,39,39,39,40,41,42,43,43,43,43,44,45,46,47,47,47,47,47,47,47,47
    db 36,37,37,38,38,38,38,38,39,39,40,40,40,40,40,41,42,43,43,43,43,44,46,47,47,47,47,47,47,47,47,47
    db 36,37,37,38,38,38,38,38,39,39,40,40,40,40,40,41,42,43,43,43,43,44,46,47,47,47,47,47,47,47,47,47
    db 36,37,37,38,38,38,38,38,39,39,40,40,40,40,40,41,42,43,43,43,43,44,46,47,47,47,47,47,47,47,47,47
    db 37,37,38,38,39,39,39,39,39,40,40,40,40,40,41,42,43,43,43,43,43,44,46,47,47,47,47,47,47,47,47,47
    db 38,39,39,40,40,40,40,40,40,40,41,41,41,41,41,42,43,44,44,44,44,45,46,47,47,47,47,47,47,48,48,48
    db 40,40,40,41,41,41,41,41,41,41,42,42,42,42,42,43,44,44,44,44,44,45,46,47,47,47,47,47,48,48,48,48
    db 41,42,42,42,42,42,42,42,42,42,42,42,42,42,43,43,44,45,45,45,45,45,46,47,47,47,47,47,48,48,48,48
    db 41,42,42,42,42,42,42,42,42,42,42,42,42,42,43,43,44,45,45,45,45,45,46,47,47,47,47,47,48,48,48,48
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33
    db 31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33
    db 31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,33
    db 31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,33,33
    db 31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,33,33
    db 31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,33,33
    db 31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,33,33
    db 31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,33,33
    db 31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,33,33
    db 31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,33,33
    db 32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,33,33,33
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,30,30,30,30,30,30,30,30,31,31,32,33,33,33,33,33,33,33,34
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,30,30,30,30,30,30,30,31,31,32,33,33,33,33,33,33,33,34
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,30,30,30,30,30,30,31,32,32,33,34,34,34,34,34,34,34
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,33,33,34,34,34,34,34,34,35
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,33,33,34,34,34,34,34,34,35
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,33,34,34,34,34,34,34,34,35
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,33,34,34,34,34,34,34,34,35
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,33,34,34,34,34,34,34,34,35
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,33,34,34,34,34,34,34,34,35
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,33,34,34,34,34,34,34,34,35
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,33,34,34,34,34,34,34,34,35
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,33,34,35,35,35,35,35,35,35
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,33,33,34,35,35,35,35,35,35,35
    db 30,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,33,33,34,35,35,35,35,35,35,36
    db 30,30,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,33,34,34,35,35,35,35,35,35,36
    db 30,30,30,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,33,34,34,35,35,35,35,35,35,36
    db 30,30,30,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,33,34,34,35,35,35,35,35,35,36
    db 30,30,30,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,33,34,34,35,35,35,35,35,35,36
    db 30,30,30,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,33,34,34,35,35,35,35,35,35,36
    db 30,30,30,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,33,34,34,35,35,35,35,35,35,36
    db 30,30,30,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,33,34,34,35,35,35,35,35,35,36
    db 31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,33,34,34,35,36,36,36,36,36,36,37
    db 31,31,32,32,32,32,32,32,32,32,32,32,33,33,33,33,33,33,33,33,33,34,34,35,36,37,37,37,37,37,37,37
    db 32,32,32,33,33,33,33,33,33,33,33,33,33,33,34,34,34,34,34,34,34,34,35,36,37,37,37,37,37,37,37,38
    db 33,33,33,33,33,34,34,34,34,34,34,34,34,34,34,34,34,34,34,34,34,35,36,37,37,38,38,38,38,38,38,39
    db 33,33,34,34,34,34,34,34,34,34,34,35,35,35,35,35,35,35,35,35,35,36,37,37,38,39,39,39,39,39,39,40
    db 33,33,34,34,34,34,34,34,34,34,34,35,35,35,35,35,35,35,35,35,35,36,37,37,38,39,39,39,39,39,39,40
    db 33,33,34,34,34,34,34,34,34,34,34,35,35,35,35,35,35,35,35,35,35,36,37,37,38,39,39,39,39,39,39,40
    db 33,33,34,34,34,34,34,34,34,34,34,35,35,35,35,35,35,35,35,35,35,36,37,37,38,39,39,39,39,39,39,40
    db 33,33,34,34,34,34,34,34,34,34,34,35,35,35,35,35,35,35,35,35,35,36,37,37,38,39,39,39,39,39,39,40
    db 33,33,34,34,34,34,34,34,34,34,34,35,35,35,35,35,35,35,35,35,35,36,37,37,38,39,39,39,39,39,39,40
    db 34,34,34,35,35,35,35,35,35,35,35,35,35,36,36,36,36,36,36,36,36,37,37,38,39,40,40,40,40,40,40,40
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 31,31,31,31,31,31,31,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32,32
    db 32,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,30,30,30,30,30,30
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,30,30,30,30,30,30
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,30,30,30,30,30
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,30,30,30,30
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,30,30,30
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 30,30,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 30,30,30,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 30,30,30,30,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 30,30,30,30,30,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31
    db 30,30,30,30,30,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32
    db 30,30,30,30,30,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,31,32,32
section .text
