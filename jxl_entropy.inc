; =====================================================================
; jxl_entropy.inc - JPEG XL maison, chantier A : headers + entropie.
; 100 % NASM x86-64 (Haswell, scalaire), aucune librairie, aucun code
; tiers copie : syntaxe reimplementee depuis la specification JPEG XL
; (ISO/IEC 18181-1) et la connaissance du format. ffmpeg/libjxl n'ont
; servi que d'oracle de test (corpus + ffprobe), jamais dans ce code.
;
; PERIMETRE (voir RAPPORT-JXL-ENTROPY.md pour la couverture prouvee) :
;   - bit reader LSB-first borne, U32/U64/Enum/F16, extensions, noms
;   - localisation du codestream (nu FF 0A ou conteneur ISOBMFF jxlc ;
;     le conteneur complet releve de jxl_container.inc, chantier D)
;   - SizeHeader, ImageMetadata (extra channels, xyb_encoded, color
;     encoding, tone mapping non defaut REFUSE), CustomTransformData
;   - FrameHeader (VarDCT/modular, crop, blending, passes, restauration)
;   - TOC (tailles, groupes, permutation Lehmer entropy-coded)
;   - entropie : HybridUint, context map / clustering (simple, MTF,
;     entropy-coded recursif borne), distributions ANS + tables alias,
;     rANS, Huffman/prefix code (simple + code lengths), LZ77 hybride
;     (fenetre fournie par l'appelant, distances speciales si
;     multiplicateur != 0).
; PAS de decodage pixel, pas de modular/VarDCT, pas d'ICC (refuse),
; pas de preview decodee (dimensions lues, frame preview non sautee :
; ParseCodestreamHeader refuse proprement si preview presente).
;
; CONVENTION D'APPEL : Win64. rcx, rdx, r8, r9, retour eax = code.
; Registres callee-saved (rbx, rbp, rdi, rsi, r12-r15) preserves par
; toutes les fonctions exportees. Aucune allocation systeme : l'etat,
; le work buffer et la fenetre LZ77 sont fournis par l'appelant.
; Toutes les lectures sont bornees par la longueur d'entree ; aucune
; lecture hors buffer, aucun debordement d'ecriture (work borne).
;
; CODES DE RETOUR (eax) :
;   0 OK            1 EOF (entree tronquee)   2 INVALID (syntaxe)
;   3 UNSUPPORTED   4 WORK (work buffer insuffisant / overflow)
;   5 RANGE (valeur hors bornes imposees)     6 STATE (mauvais usage API)
;   7 FINAL_STATE (etat ANS final != 0x130000)
;
; ---------------------------------------------------------------------
; STRUCT JxlEState (256 octets, zero-initialisee par JxlE_InitReader)
;   +0   qword buf            pointeur codestream (ou section)
;   +8   qword len            longueur en octets (<= 2^31-1)
;   +16  qword bitpos         position courante en bits
;   +24  dword err            dernier code d'erreur
;   +28  dword flags          reserve (0)
;   +32  qword work           work buffer (bump allocator borne)
;   +40  qword work_cap       capacite work en octets
;   +48  qword work_used      octets work consommes
;   +56  qword window         fenetre LZ77 (u32[]), fournie par l'appelant
;   +64  qword window_cap     capacite fenetre en valeurs
;   +72  qword window_pos     valeurs produites depuis InitDecoder
;   +80  qword copy_len       copie LZ77 en attente (valeurs restantes)
;   +88  qword copy_dist      distance de la copie en attente
;   +96  dword dist_mult      multiplicateur distances speciales (0=aucune)
;   +100 dword depth          profondeur recursion context map (interne)
;   +104 .. +255 reserve zero
;
; STRUCT JxlEInfo (1024 octets, zero-initialisee par les Parse*)
;   +0   dword width          +4  dword height
;   +8   dword orientation    (1..8)
;   +12  dword bit_depth      bits/sample image principale
;   +16  dword bit_depth_float 0 entier, 1 flottant
;   +20  dword exponent_bits  (si flottant)
;   +24  dword modular_16     modular_16_bit_buffer_sufficient
;   +28  dword num_extra      nombre d'extra channels (<=16 stockes)
;   +32  dword xyb_encoded
;   +36  dword colour_space   0 RGB, 1 grey, 2 XYB, 3 unknown
;   +40  dword white_point    enum (1 D65, 2 custom, 10 E, 11 DCI)
;   +44  dword primaries      enum (1 sRGB, 2 custom, 9 BT2100, 11 P3)
;   +48  dword transfer       enum (13 sRGB, 8 linear, 16 PQ, 17 DCI, 18 HLG, 1 BT709, 2 unknown)
;   +52  dword rendering_intent
;   +56  dword have_gamma     +60 dword gamma (24 bits, /10^7)
;   +64  dword want_icc       +68 dword extra_fields
;   +72  dword have_animation +76 dword tps_numerator
;   +80  dword tps_denominator +84 dword num_loops
;   +88  dword have_timecodes +92 dword have_preview
;   +96  dword preview_width  +100 dword preview_height
;   +104 dword have_intrinsic +108 dword intrinsic_width
;   +112 dword intrinsic_height
;   +116 dword tone_present   +120 dword tone_all_default
;   +124 word  intensity_target (F16 brut) +126 word min_nits (F16)
;   +128 dword tone_relative  +132 word linear_below (F16) +134 word pad
;   +136 dword custom_transform_all_default
;   +140 dword opsin_custom   +144 dword weights_mask
;   +148 dword colour_custom  1 si white point/primaires custom ou gamma
;   +152 qword meta_extensions masque extensions ImageMetadata
;   +160 dword frame_type     0 regular, 1 LF, 2 reference-only, 3 skip-prog
;   +164 dword encoding       0 VarDCT, 1 modular
;   +168 qword frame_flags    1 noise, 2 patches, 16 splines, 32 use_lf, 128 skip_adaptive
;   +176 dword do_ycbcr       +180 byte chroma_sub[3] +183 pad
;   +184 dword upsampling     +188 dword group_size_shift
;   +192 dword x_qm_scale     +196 dword b_qm_scale
;   +200 dword num_passes     +204 dword num_ds
;   +208 dword lf_level       +212 dword have_crop
;   +216 dword frame_x0 (signe) +220 dword frame_y0 (signe)
;   +224 dword frame_width    +228 dword frame_height
;   +232 dword blending_mode  +236 dword blending_source
;   +240 byte  ec_blending_mode[16]
;   +256 dword is_last        +260 dword save_as_reference
;   +264 dword save_before_ct +268 dword duration
;   +272 dword timecode       +276 dword name_len (reel, tronque a 63 stockes)
;   +280 byte  name[64]       (NUL-termine)
;   +344 dword restoration_all_default +348 dword gab
;   +352 dword gab_custom     +356 dword epf_iters
;   +360 dword epf_sharp_custom +364 dword epf_weight_custom
;   +368 dword epf_sigma_custom +372 word epf_sigma_for_modular (F16)
;   +374 word pad             +376 dword frame_all_default
;   +380 dword toc_entries    +384 dword toc_permuted
;   +392 qword toc_section_start  offset octet de la 1re section (dans buf)
;   +400 qword toc_total_size     somme des tailles de sections
;   +408 dword groups_x       +412 dword groups_y
;   +416 dword lf_groups_x    +420 dword lf_groups_y
;   +424 dword group_dim      +428 dword ec_upsampling[0] (1er ec)
;   +432 extra channels : 16 entrees de 32 octets :
;        +0 dword type, +4 dword bit_depth, +8 dword float,
;        +12 dword exponent_bits, +16 dword dim_shift,
;        +20 dword alpha_associated / cfa_channel,
;        +24 word spot[4] (F16 bruts)
;   +944 qword container_offset  offset codestream dans le fichier
;   +952 qword container_len     longueur codestream
;   +960 .. +1023 reserve zero
;
; STRUCT JxlEEntropyCode (512 octets, fournie par l'appelant)
;   +0   dword num_contexts   contextes utilisateur (hors distance LZ77)
;   +4   dword total_contexts num_contexts + (lz77 ? 1 : 0)
;   +8   dword num_clusters   +12 dword use_prefix
;   +16  dword log_alpha      ANS : 5..8 ; prefix : 15
;   +20  dword lz77           +24 dword min_symbol
;   +28  dword min_length     +32 byte length_config[3] (split,msb,lsb)
;   +35  byte pad             +36 dword degenerate (tous clusters ANS
;                              a un seul symbole : pas d'etat initial)
;   +40  dword ans_state      etat rANS courant
;   +44  dword decoder_init   1 apres JxlE_EntropyInitDecoder
;   +48  qword context_map    u8[total_contexts] dans work
;   +56  qword clusters       JxlECluster[num_clusters] dans work
;   +64 .. +511 reserve zero
;
; STRUCT JxlECluster (64 octets, dans work)
;   +0 byte split_exp, +1 byte msb, +2 byte lsb, +3 pad
;   +4 dword alphabet         ANS : 1<<log_alpha ; prefix : alphabet reel
;   +8 qword table            ANS : alias entries ; prefix : u16 symboles tries
;   +16 word counts[16]       prefix : nombre de codes par longueur
;   +48 dword degenerate_symbol  ANS : symbole unique ou -1
;   +52 dword num_used        prefix : symboles a longueur > 0
;   +56 dword max_len         prefix : longueur max
;   +60 dword single_symbol   prefix : symbole si alphabet==1, sinon -1
;
; Alias entry ANS (16 octets) :
;   +0 word cutoff, +2 word symbol, +4 word offset (signe),
;   +6 word pad, +8 word freq_primary, +10 word freq_alias, +12 dword pad
;
; ---------------------------------------------------------------------
; API EXPORTEE (Win64, retour eax = code sauf mention contraire)
;   JxlE_InitReader(state, buf, len)
;   JxlE_SetWork(state, work, cap)          ; work_used remis a 0
;   JxlE_SetWindow(state, window_u32, cap_values)
;   JxlE_SetDistanceMultiplier(state, mult) ; 0 = distances plaines
;   JxlE_BitPos(state, out_qword)
;   JxlE_ReadBits(state, n, out_u32)        ; n <= 32, LSB-first
;   JxlE_ReadU32(state, dist_ptr, out_u32)  ; dist = 4 paires (nbits,offset)
;   JxlE_ReadU64(state, out_u64)
;   JxlE_ReadEnum(state, out_u32)
;   JxlE_ReadF16(state, out_u16)            ; refuse infini/NaN
;   JxlE_AlignByte(state)                   ; padding doit etre zero
;   JxlE_UnpackSigned(u32) -> eax i32       ; pair u/2, impair -(u+1)/2
;   JxlE_FindCodestream(buf, len, out_offset_qword, out_len_qword)
;   JxlE_ParseCodestreamHeader(state, info) ; signature+size+meta+custom,
;                                           ; laisse bitpos aligne octet
;   JxlE_ParseFrameHeader(state, info)      ; info doit contenir meta
;   JxlE_ParseTOC(state, info, sizes_u32, max_entries, perm_u32_ou_0)
;   JxlE_ReadEntropyHeader(state, code, num_contexts)
;   JxlE_EntropyInitDecoder(state, code)    ; lit l'etat ANS initial
;   JxlE_DecodeValue(state, code, context, out_u32)
;   JxlE_DecodeValues(state, code, contexts_u16_ou_0, count, out_u32)
;        (5e argument sur pile [rsp+40] a l'entree, convention Win64)
;   JxlE_EntropyFinish(state, code, out_state_u32_ou_0)
;   JxlE_ReadHybridUint(state, config_ptr3, token, out_u32)
;   JxlE_BuildAlias(freq_u16, alphabet, log_alpha, alias_out)
;   JxlE_ApplyPermutation(lehmer_u32, n, perm_out_u32)
;
; Bornes imposees : len <= 2^31-1, dimensions <= 2^30, extra channels
; stockes 16 (au-dela refuse RANGE), contextes <= 8192, clusters <= 256,
; alphabet prefix <= 32768, alphabet ANS <= 256, recursion context map
; <= 4, entrees TOC <= 65536, longueur copie LZ77 <= 2^24 par copie.
; =====================================================================

%ifndef JXL_ENTROPY_INC
%define JXL_ENTROPY_INC

; --- codes retour ---
%define JXLE_OK        0
%define JXLE_EOF       1
%define JXLE_INVALID   2
%define JXLE_UNSUPPORTED 3
%define JXLE_WORK      4
%define JXLE_RANGE     5
%define JXLE_STATE     6
%define JXLE_FINAL     7

; --- offsets JxlEState ---
%define JXLE_ST_BUF        0
%define JXLE_ST_LEN        8
%define JXLE_ST_BITPOS     16
%define JXLE_ST_ERR        24
%define JXLE_ST_WORK       32
%define JXLE_ST_WORK_CAP   40
%define JXLE_ST_WORK_USED  48
%define JXLE_ST_WINDOW     56
%define JXLE_ST_WIN_CAP    64
%define JXLE_ST_WIN_POS    72
%define JXLE_ST_COPY_LEN   80
%define JXLE_ST_COPY_DIST  88
%define JXLE_ST_DIST_MULT  96
%define JXLE_ST_DEPTH      100
%define JXLE_STATE_SIZE    256

; --- offsets JxlEInfo (voir en-tete) ---
%define JXLE_IN_WIDTH      0
%define JXLE_IN_HEIGHT     4
%define JXLE_IN_ORIENT     8
%define JXLE_IN_BPS        12
%define JXLE_IN_BPS_FLOAT  16
%define JXLE_IN_EXP_BITS   20
%define JXLE_IN_MOD16      24
%define JXLE_IN_NUM_EXTRA  28
%define JXLE_IN_XYB        32
%define JXLE_IN_CS         36
%define JXLE_IN_WP         40
%define JXLE_IN_PRIM       44
%define JXLE_IN_TF         48
%define JXLE_IN_RI         52
%define JXLE_IN_HAVE_GAMMA 56
%define JXLE_IN_GAMMA      60
%define JXLE_IN_WANT_ICC   64
%define JXLE_IN_EXTRA_FIELDS 68
%define JXLE_IN_HAVE_ANIM  72
%define JXLE_IN_TPS_NUM    76
%define JXLE_IN_TPS_DEN    80
%define JXLE_IN_LOOPS      84
%define JXLE_IN_TIMECODE   88
%define JXLE_IN_HAVE_PREVIEW 92
%define JXLE_IN_PREVIEW_W  96
%define JXLE_IN_PREVIEW_H  100
%define JXLE_IN_HAVE_INTR  104
%define JXLE_IN_INTR_W     108
%define JXLE_IN_INTR_H     112
%define JXLE_IN_TONE_PRESENT 116
%define JXLE_IN_TONE_DEF   120
%define JXLE_IN_INTENSITY  124
%define JXLE_IN_MIN_NITS   126
%define JXLE_IN_TONE_REL   128
%define JXLE_IN_LINEAR_BELOW 132
%define JXLE_IN_CT_DEF     136
%define JXLE_IN_OPSIN_CUSTOM 140
%define JXLE_IN_WEIGHTS_MASK 144
%define JXLE_IN_COLOUR_CUSTOM 148
%define JXLE_IN_META_EXT   152
%define JXLE_IN_FRAME_TYPE 160
%define JXLE_IN_ENCODING   164
%define JXLE_IN_FRAME_FLAGS 168
%define JXLE_IN_DO_YCBCR   176
%define JXLE_IN_CHROMA_SUB 180
%define JXLE_IN_UPSAMPLING 184
%define JXLE_IN_GROUP_SHIFT 188
%define JXLE_IN_X_QM       192
%define JXLE_IN_B_QM       196
%define JXLE_IN_NUM_PASSES 200
%define JXLE_IN_NUM_DS     204
%define JXLE_IN_LF_LEVEL   208
%define JXLE_IN_HAVE_CROP  212
%define JXLE_IN_FRAME_X0   216
%define JXLE_IN_FRAME_Y0   220
%define JXLE_IN_FRAME_W    224
%define JXLE_IN_FRAME_H    228
%define JXLE_IN_BLEND_MODE 232
%define JXLE_IN_BLEND_SRC  236
%define JXLE_IN_EC_BLEND   240
%define JXLE_IN_IS_LAST    256
%define JXLE_IN_SAVE_REF   260
%define JXLE_IN_SAVE_BEFORE_CT 264
%define JXLE_IN_DURATION   268
%define JXLE_IN_TIMECODE_VAL 272
%define JXLE_IN_NAME_LEN   276
%define JXLE_IN_NAME       280
%define JXLE_IN_REST_DEF   344
%define JXLE_IN_GAB        348
%define JXLE_IN_GAB_CUSTOM 352
%define JXLE_IN_EPF_ITERS  356
%define JXLE_IN_EPF_SHARP  360
%define JXLE_IN_EPF_WEIGHT 364
%define JXLE_IN_EPF_SIGMA  368
%define JXLE_IN_EPF_SIGMA_MOD 372
%define JXLE_IN_FRAME_DEF  376
%define JXLE_IN_TOC_ENTRIES 380
%define JXLE_IN_TOC_PERMUTED 384
%define JXLE_IN_TOC_START  392
%define JXLE_IN_TOC_TOTAL  400
%define JXLE_IN_GROUPS_X   408
%define JXLE_IN_GROUPS_Y   412
%define JXLE_IN_LF_GROUPS_X 416
%define JXLE_IN_LF_GROUPS_Y 420
%define JXLE_IN_GROUP_DIM  424
%define JXLE_IN_EC_UPSAMPLING 428
%define JXLE_IN_EXTRA      432
%define JXLE_IN_CONT_OFF   944
%define JXLE_IN_CONT_LEN   952
%define JXLE_INFO_SIZE     1024

; --- offsets JxlEEntropyCode / JxlECluster ---
%define JXLE_CD_NUM_CTX    0
%define JXLE_CD_TOTAL_CTX  4
%define JXLE_CD_NUM_CLUST  8
%define JXLE_CD_USE_PREFIX 12
%define JXLE_CD_LOG_ALPHA  16
%define JXLE_CD_LZ77       20
%define JXLE_CD_MIN_SYMBOL 24
%define JXLE_CD_MIN_LENGTH 28
%define JXLE_CD_LEN_CFG    32
%define JXLE_CD_DEGENERATE 36
%define JXLE_CD_ANS_STATE  40
%define JXLE_CD_INIT       44
%define JXLE_CD_CTX_MAP    48
%define JXLE_CD_CLUSTERS   56
%define JXLE_CODE_SIZE     512
%define JXLE_CL_CFG        0
%define JXLE_CL_ALPHABET   4
%define JXLE_CL_TABLE      8
%define JXLE_CL_COUNTS     16
%define JXLE_CL_DEGEN_SYM  48
%define JXLE_CL_NUM_USED   52
%define JXLE_CL_MAX_LEN    56
%define JXLE_CL_SINGLE     60
%define JXLE_CLUSTER_SIZE  64

; =====================================================================
section .rdata
; Distributions U32 : 4 paires (nbits, offset). nbits=0 => valeur=offset.
align 8
JxlEDistSize:      dd 9,1, 13,1, 18,1, 30,1
JxlEDistEnum:      dd 0,0, 0,1, 4,2, 6,18
JxlEDistBpsInt:    dd 0,8, 0,10, 0,12, 6,1
JxlEDistBpsFloat:  dd 0,32, 0,16, 0,24, 6,1
JxlEDistNumExtra:  dd 0,0, 0,1, 4,2, 12,1
JxlEDistDimShift:  dd 0,0, 0,3, 0,4, 3,1
JxlEDistCfa:       dd 0,1, 2,0, 4,3, 8,19
JxlEDistCustomXY:  dd 19,0, 19,524288, 20,1048576, 21,2097152
JxlEDistPreviewDiv8: dd 0,16, 0,32, 5,1, 9,33
JxlEDistPreview:   dd 6,1, 8,65, 10,321, 12,1345
JxlEDistTpsNum:    dd 0,100, 0,1000, 10,1, 30,1
JxlEDistTpsDen:    dd 0,1, 0,1001, 8,1, 10,1
JxlEDistLoops:     dd 0,0, 3,0, 16,0, 32,0
JxlEDistNameLen:   dd 0,0, 4,0, 5,16, 10,48
JxlEDistFrameType: dd 0,0, 0,1, 0,2, 0,3
JxlEDistUpsampling: dd 0,1, 0,2, 0,4, 0,8
JxlEDistNumPasses: dd 0,1, 0,2, 0,3, 3,4
JxlEDistNumDs:     dd 0,0, 0,1, 0,2, 1,3
JxlEDistDownsample: dd 0,1, 0,2, 0,4, 0,8
JxlEDistLastPass:  dd 0,0, 0,1, 0,2, 3,0
JxlEDistLfLevel:   dd 0,1, 0,2, 0,3, 0,4
JxlEDistCrop:      dd 8,0, 11,256, 14,2304, 30,18688
JxlEDistBlendMode: dd 0,0, 0,1, 0,2, 2,3
JxlEDistAlphaChan: dd 0,0, 0,1, 0,2, 3,3
JxlEDistSource:    dd 0,0, 0,1, 0,2, 0,3
JxlEDistDuration:  dd 0,0, 0,1, 8,0, 32,0
JxlEDistSaveRef:   dd 0,0, 0,1, 0,2, 0,3
JxlEDistTocSize:   dd 10,0, 14,1024, 22,17408, 30,4211712
JxlEDistMinSymbol: dd 0,224, 0,512, 0,4096, 15,8
JxlEDistMinLength: dd 0,3, 0,4, 2,5, 8,9
; ratios largeur/hauteur SizeHeader : paires (num, den), index 0 inutilise
JxlERatios:        dd 0,0, 1,1, 12,10, 4,3, 3,2, 16,9, 5,4, 2,1
; prefix code fixe des log-counts ANS : codes (bits LSB-first) et longueurs
JxlELogCountCodes: db 17,11,15,3,9,7,4,2,5,6,0,33,1,65
JxlELogCountLens:  db 5,4,4,4,4,4,3,3,3,3,3,6,7,7
; ordre des longueurs du code des longueurs Huffman
JxlEHuffOrder:     db 1,2,3,4,0,5,17,6,16,7,8,9,10,11,12,13,14,15
; code fixe des longueurs du code des longueurs : par 4 bits lus (LSB)
JxlEClCodeLens:    db 2,2,2,3,2,2,2,4,2,2,2,3,2,2,2,4
JxlEClCodeVals:    db 0,4,3,2,0,4,3,1,0,4,3,2,0,4,3,5
; distances speciales LZ77 (dx,dy), 120 entrees (table du format,
; heritage WebP lossless). dist = max(1, dx + mult*dy).
JxlESpecialDist:
  db 0,1, 1,0, 1,1, -1,1, 0,2, 2,0, 1,2, -1,2, 2,1, -2,1
  db 2,2, -2,2, 0,3, 3,0, 1,3, -1,3, 3,1, -3,1, 2,3, -2,3
  db 3,2, -3,2, 0,4, 4,0, 1,4, -1,4, 4,1, -4,1, 3,3, -3,3
  db 2,4, -2,4, 4,2, -4,2, 0,5, 3,4, -3,4, 4,3, -4,3, 5,0
  db 1,5, -1,5, 5,1, -5,1, 2,5, -2,5, 5,2, -5,2, 4,4, -4,4
  db 3,5, -3,5, 5,3, -5,3, 0,6, 6,0, 1,6, -1,6, 6,1, -6,1
  db 2,6, -2,6, 6,2, -6,2, 4,5, -4,5, 5,4, -5,4, 3,6, -3,6
  db 6,3, -6,3, 0,7, 7,0, 1,7, -1,7, 5,5, -5,5, 7,1, -7,1
  db 4,6, -4,6, 6,4, -6,4, 2,7, -2,7, 7,2, -7,2, 3,7, -3,7
  db 7,3, -7,3, 5,6, -5,6, 6,5, -6,5, 8,0, 4,7, -4,7, 7,4
  db -7,4, 8,1, 6,6, -6,6, 8,2, 5,7, -5,7, 7,5, -7,5, 8,3
  db 6,7, -6,7, 7,6, -7,6, 8,4, 6,8, -6,8, 8,5, 7,7, -7,7
  ; note : entrees 110..119 ci-dessus, derniere ligne a verifier si
  ; un fichier reel les exerce (voir rapport, limites).

section .text

; =====================================================================
; Helpers internes. Convention : rcx = state, preserves callee-saved,
; retour eax = code, valeur dans edx (ou rdx). Clobber caller-saved.
; =====================================================================

; JxlEi_ReadBits : rcx=state, edx=n (0..32) -> eax code, edx valeur.
; Ne lit jamais hors [buf, buf+len). Avance bitpos de n si succes.
JxlEi_ReadBits:
    test edx, edx
    jnz .nz
    xor edx, edx
    xor eax, eax
    ret
.nz:
    cmp edx, 32
    ja .range
    push rbx
    push rsi
    mov rbx, rcx                ; state
    mov esi, edx                ; n
    mov rax, [rbx+JXLE_ST_BITPOS]
    mov r8, [rbx+JXLE_ST_LEN]
    shl r8, 3
    lea r9, [rax+rsi]
    cmp r9, r8
    ja .eof
    mov r10, rax
    shr r10, 3                  ; bytepos
    lea r11, [r10+8]
    cmp r11, [rbx+JXLE_ST_LEN]
    ja .slow
    mov r8, [rbx+JXLE_ST_BUF]
    mov rax, [r8+r10]
    mov ecx, [rbx+JXLE_ST_BITPOS]
    and ecx, 7
    shr rax, cl
    cmp esi, 32
    je .full
    mov ecx, esi
    mov edx, 1
    shl edx, cl
    dec edx
    and eax, edx
    mov edx, eax
    jmp .advance
.full:
    mov edx, eax
.advance:
    mov eax, esi
    add [rbx+JXLE_ST_BITPOS], rax
    xor eax, eax
    pop rsi
    pop rbx
    ret
.slow:
    ; bit a bit, borne (fin de buffer)
    xor edx, edx                ; valeur
    xor r8d, r8d                ; i
.sloop:
    cmp r8d, esi
    jae .sdone
    mov rax, [rbx+JXLE_ST_BITPOS]
    add rax, r8
    mov r9, rax
    shr r9, 3
    mov r10, [rbx+JXLE_ST_BUF]
    movzx eax, byte [r10+r9]
    mov ecx, [rbx+JXLE_ST_BITPOS]
    add ecx, r8d
    and ecx, 7
    shr eax, cl
    and eax, 1
    mov ecx, r8d
    shl eax, cl
    or edx, eax
    inc r8d
    jmp .sloop
.sdone:
    mov eax, esi
    add [rbx+JXLE_ST_BITPOS], rax
    xor eax, eax
    pop rsi
    pop rbx
    ret
.eof:
    mov eax, JXLE_EOF
    pop rsi
    pop rbx
    ret
.range:
    mov eax, JXLE_RANGE
    ret

; JxlEi_ReadBit : rcx=state -> eax code, edx 0/1
JxlEi_ReadBit:
    mov edx, 1
    jmp JxlEi_ReadBits

; JxlEi_PeekBits : rcx=state, edx=n (1..32) -> eax code, edx valeur
; Sans avancer. EOF si moins de n bits restants.
JxlEi_PeekBits:
    push rbx
    mov rbx, rcx
    mov rax, [rbx+JXLE_ST_BITPOS]
    push rax
    call JxlEi_ReadBits
    pop rcx
    mov [rbx+JXLE_ST_BITPOS], rcx
    pop rbx
    ret

; JxlEi_SkipBits : rcx=state, rdx=n (64 bits) -> eax code
JxlEi_SkipBits:
    mov rax, [rcx+JXLE_ST_LEN]
    shl rax, 3
    sub rax, [rcx+JXLE_ST_BITPOS]
    cmp rdx, rax
    ja .eof
    add [rcx+JXLE_ST_BITPOS], rdx
    xor eax, eax
    ret
.eof:
    mov eax, JXLE_EOF
    ret

; JxlEi_Align : rcx=state -> eax code. Padding jusqu'a l'octet, doit etre 0.
JxlEi_Align:
    mov rax, [rcx+JXLE_ST_BITPOS]
    and eax, 7
    jz .ok
    mov edx, 8
    sub edx, eax
    push rbx
    mov rbx, rcx
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    test edx, edx
    jz .ok2
    mov eax, JXLE_INVALID
    jmp .out
.ok2:
    xor eax, eax
.out:
    pop rbx
    ret
.ok:
    xor eax, eax
    ret

; JxlEi_U32Dist : rcx=state, rdx=dist ptr -> eax code, edx valeur
JxlEi_U32Dist:
    push rbx
    push rsi
    mov rbx, rcx
    mov rsi, rdx
    mov edx, 2
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    lea rsi, [rsi+rdx*8]        ; paire choisie
    mov edx, [rsi]              ; nbits
    test edx, edx
    jz .const
    mov rcx, rbx
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    add edx, [rsi+4]
    xor eax, eax
    jmp .out
.const:
    mov edx, [rsi+4]
    xor eax, eax
.out:
    pop rsi
    pop rbx
    ret

; JxlEi_U64 : rcx=state -> eax code, rdx valeur
JxlEi_U64:
    push rbx
    push rsi
    push rdi
    mov rbx, rcx
    mov edx, 2
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    test edx, edx
    jz .zero
    cmp edx, 1
    je .one
    cmp edx, 2
    je .two
    ; selecteur 3 : 12 bits puis groupes de 8 avec continuation
    mov rcx, rbx
    mov edx, 12
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    mov esi, edx                ; valeur basse
    mov edi, 12                 ; decalage courant
.loop:
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    test edx, edx
    jz .done
    cmp edi, 60
    jae .last4
    mov rcx, rbx
    mov edx, 8
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    mov ecx, edi
    mov rdx, rdx
    shl rdx, cl
    or rsi, rdx
    add edi, 8
    jmp .loop
.last4:
    cmp edi, 60
    jne .invalid
    mov rcx, rbx
    mov edx, 4
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    mov rdx, rdx
    shl rdx, 60
    or rsi, rdx
.done:
    mov rdx, rsi
    xor eax, eax
    jmp .out
.one:
    mov rcx, rbx
    mov edx, 4
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    lea edx, [rdx+1]
    mov rdx, rdx
    xor eax, eax
    jmp .out
.two:
    mov rcx, rbx
    mov edx, 8
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    lea edx, [rdx+17]
    mov rdx, rdx
    xor eax, eax
    jmp .out
.zero:
    xor edx, edx
    xor eax, eax
    jmp .out
.invalid:
    mov eax, JXLE_INVALID
.out:
    pop rdi
    pop rsi
    pop rbx
    ret

; JxlEi_Enum : rcx=state -> eax code, edx valeur
JxlEi_Enum:
    lea rdx, [rel JxlEDistEnum]
    jmp JxlEi_U32Dist

; JxlEi_F16 : rcx=state -> eax code, edx bits F16 (infini/NaN refuses)
JxlEi_F16:
    mov edx, 16
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    mov eax, edx
    and eax, 0x7C00
    cmp eax, 0x7C00
    je .invalid
    xor eax, eax
.out:
    ret
.invalid:
    mov eax, JXLE_INVALID
    ret

; JxlEi_Extensions : rcx=state -> eax code, rdx masque.
; Pour chaque bit du masque : U64 = nombre de bits a sauter.
JxlEi_Extensions:
    push rbx
    push rsi
    push rdi
    mov rbx, rcx
    call JxlEi_U64
    test eax, eax
    jnz .out
    mov rsi, rdx                ; masque
    xor edi, edi                ; index bit
.loop:
    cmp edi, 64
    jae .done
    bt rsi, rdi
    jnc .next
    mov rcx, rbx
    call JxlEi_U64
    test eax, eax
    jnz .out
    mov rcx, rbx
    call JxlEi_SkipBits         ; rdx = compte
    test eax, eax
    jnz .out
.next:
    inc edi
    jmp .loop
.done:
    mov rdx, rsi
    xor eax, eax
.out:
    pop rdi
    pop rsi
    pop rbx
    ret

; JxlEi_Name : rcx=state, rdx=out buf (64 octets), -> eax code, edx longueur reelle.
; Stocke au plus 63 octets + NUL. Consomme toujours tout le nom.
JxlEi_Name:
    push rbx
    push rsi
    push rdi
    mov rbx, rcx
    mov rsi, rdx
    lea rdx, [rel JxlEDistNameLen]
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    mov edi, edx                ; longueur
    xor r8d, r8d                ; i
.loop:
    cmp r8d, edi
    jae .done
    mov rcx, rbx
    mov edx, 8
    push r8
    call JxlEi_ReadBits
    pop r8
    test eax, eax
    jnz .out
    cmp r8d, 63
    jae .nostore
    mov [rsi+r8], dl
.nostore:
    inc r8d
    jmp .loop
.done:
    mov eax, edi
    cmp eax, 63
    jbe .nul
    mov eax, 63
.nul:
    mov byte [rsi+rax], 0
    mov edx, edi
    xor eax, eax
.out:
    pop rdi
    pop rsi
    pop rbx
    ret

; JxlEi_Alloc : rcx=state, rdx=size, r8=align (puissance de 2)
;   -> eax code, rdx ptr. Bump borne, zero-initialise la zone.
JxlEi_Alloc:
    cmp qword [rcx+JXLE_ST_WORK], 0
    je .work
    mov rax, [rcx+JXLE_ST_WORK_USED]
    lea r9, [r8-1]
    add rax, r9
    not r9
    and rax, r9                 ; used aligne
    lea r10, [rax+rdx]
    cmp r10, [rcx+JXLE_ST_WORK_CAP]
    ja .work
    cmp r10, rax
    jb .work
    mov [rcx+JXLE_ST_WORK_USED], r10
    mov rdx, [rcx+JXLE_ST_WORK]
    add rdx, rax
    ; zero fill
    push rcx
    push rdi
    mov rdi, rdx
    mov rcx, r10
    sub rcx, rax
    xor eax, eax
    rep stosb
    pop rdi
    pop rcx
    xor eax, eax
    ret
.work:
    mov eax, JXLE_WORK
    ret

; JxlEi_MemZero : rcx=ptr, rdx=size
JxlEi_MemZero:
    push rdi
    mov rdi, rcx
    mov rcx, rdx
    xor eax, eax
    rep stosb
    pop rdi
    ret

; =====================================================================
; API de base
; =====================================================================
JxlE_InitReader:
    test rcx, rcx
    jz .state
    test rdx, rdx
    jz .state
    cmp r8, 0x7FFFFFFF
    ja .range
    push rbx
    push rsi
    push rdi
    mov rbx, rcx
    mov rsi, rdx
    mov rdi, r8
    mov rcx, rbx
    mov edx, JXLE_STATE_SIZE
    call JxlEi_MemZero
    mov [rbx+JXLE_ST_BUF], rsi
    mov [rbx+JXLE_ST_LEN], rdi
    xor eax, eax
    pop rdi
    pop rsi
    pop rbx
    ret
.state:
    mov eax, JXLE_STATE
    ret
.range:
    mov eax, JXLE_RANGE
    ret

JxlE_SetWork:
    test rcx, rcx
    jz .state
    mov [rcx+JXLE_ST_WORK], rdx
    mov [rcx+JXLE_ST_WORK_CAP], r8
    mov qword [rcx+JXLE_ST_WORK_USED], 0
    xor eax, eax
    ret
.state:
    mov eax, JXLE_STATE
    ret

JxlE_SetWindow:
    test rcx, rcx
    jz .state
    mov [rcx+JXLE_ST_WINDOW], rdx
    mov [rcx+JXLE_ST_WIN_CAP], r8
    xor eax, eax
    ret
.state:
    mov eax, JXLE_STATE
    ret

JxlE_SetDistanceMultiplier:
    test rcx, rcx
    jz .state
    mov [rcx+JXLE_ST_DIST_MULT], edx
    xor eax, eax
    ret
.state:
    mov eax, JXLE_STATE
    ret

JxlE_BitPos:
    test rcx, rcx
    jz .state
    test rdx, rdx
    jz .state
    mov rax, [rcx+JXLE_ST_BITPOS]
    mov [rdx], rax
    xor eax, eax
    ret
.state:
    mov eax, JXLE_STATE
    ret

JxlE_ReadBits:
    test rcx, rcx
    jz .state
    test r8, r8
    jz .state
    push rbx
    mov rbx, r8
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    mov [rbx], edx
    xor eax, eax
.out:
    pop rbx
    ret
.state:
    mov eax, JXLE_STATE
    ret

JxlE_ReadU32:
    test rcx, rcx
    jz .state
    test rdx, rdx
    jz .state
    test r8, r8
    jz .state
    push rbx
    mov rbx, r8
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    mov [rbx], edx
    xor eax, eax
.out:
    pop rbx
    ret
.state:
    mov eax, JXLE_STATE
    ret

JxlE_ReadU64:
    test rcx, rcx
    jz .state
    test rdx, rdx
    jz .state
    push rbx
    mov rbx, rdx
    call JxlEi_U64
    test eax, eax
    jnz .out
    mov [rbx], rdx
    xor eax, eax
.out:
    pop rbx
    ret
.state:
    mov eax, JXLE_STATE
    ret

JxlE_ReadEnum:
    test rcx, rcx
    jz .state
    test rdx, rdx
    jz .state
    push rbx
    mov rbx, rdx
    call JxlEi_Enum
    test eax, eax
    jnz .out
    mov [rbx], edx
    xor eax, eax
.out:
    pop rbx
    ret
.state:
    mov eax, JXLE_STATE
    ret

JxlE_ReadF16:
    test rcx, rcx
    jz .state
    test rdx, rdx
    jz .state
    push rbx
    mov rbx, rdx
    call JxlEi_F16
    test eax, eax
    jnz .out
    mov [rbx], dx
    xor eax, eax
.out:
    pop rbx
    ret
.state:
    mov eax, JXLE_STATE
    ret

JxlE_AlignByte:
    test rcx, rcx
    jz .state
    jmp JxlEi_Align
.state:
    mov eax, JXLE_STATE
    ret

; JxlE_UnpackSigned : ecx = u -> eax signe
JxlE_UnpackSigned:
    mov eax, ecx
    shr eax, 1
    test ecx, 1
    jz .out
    neg eax
    dec eax
.out:
    ret

; =====================================================================
; Localisation du codestream : nu FF 0A ou conteneur ISOBMFF avec une
; seule box jxlc contigue. Les suites jxlp et le conteneur complet
; relevent de jxl_container.inc (chantier D) : refuses ici proprement.
; JxlE_FindCodestream(buf, len, out_off, out_len) -> eax code
; =====================================================================
JxlE_FindCodestream:
    test rcx, rcx
    jz .state
    test r8, r8
    jz .state
    test r9, r9
    jz .state
    cmp rdx, 2
    jb .eof
    cmp byte [rcx], 0xFF
    jne .container
    cmp byte [rcx+1], 0x0A
    jne .invalid
    mov qword [r8], 0
    mov [r9], rdx
    xor eax, eax
    ret
.container:
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    mov rbx, rcx                ; buf
    mov rsi, rdx                ; len
    mov r12, r8                 ; out_off
    mov r13, r9                 ; out_len
    cmp rsi, 12
    jb .eof2
    ; signature box : taille 12, type "JXL ", contenu 0D 0A 87 0A
    cmp dword [rbx], 0x0C000000 ; 12 big-endian
    jne .invalid2
    cmp dword [rbx+4], 0x204C584A ; "JXL " little-endian lu
    jne .invalid2
    cmp dword [rbx+8], 0x0A870A0D
    jne .invalid2
    mov edi, 12                 ; offset courant
    xor r8d, r8d                ; vu ftyp
    xor r9d, r9d                ; vu jxlc
.boxloop:
    lea rax, [rdi+8]
    cmp rax, rsi
    ja .done
    ; taille 32 bits big-endian
    mov eax, [rbx+rdi]
    bswap eax
    mov ecx, [rbx+rdi+4]        ; type
    mov edx, 8                  ; header size
    cmp eax, 1
    je .largesize
    test eax, eax
    jnz .sized
    mov rax, rsi
    sub rax, rdi                ; taille 0 : jusqu'a EOF
    jmp .sized
.largesize:
    lea rax, [rdi+16]
    cmp rax, rsi
    ja .eof2
    mov rax, [rbx+rdi+8]
    bswap rax
    mov edx, 16
.sized:
    cmp rax, rdx
    jb .invalid2
    lea r10, [rdi+rax]
    cmp r10, rsi
    ja .eof2
    ; type ?
    cmp ecx, 0x70797466         ; "ftyp"
    je .ftyp
    cmp ecx, 0x636C786A         ; "jxlc"
    je .jxlc
    cmp ecx, 0x706C786A         ; "jxlp"
    je .unsupported
    jmp .next
.ftyp:
    test r8d, r8d
    jnz .invalid2
    cmp edi, 12
    jne .invalid2               ; ftyp doit etre la 2e box
    cmp rax, 20
    jb .invalid2
    cmp dword [rbx+rdi+8], 0x206C786A ; major "jxl "
    jne .invalid2
    mov r8d, 1
    jmp .next
.jxlc:
    test r9d, r9d
    jnz .invalid2
    mov r9d, 1
    lea rcx, [rdi+rdx]
    mov [r12], rcx
    sub rax, rdx
    mov [r13], rax
    ; restaurer taille totale box pour avancer : rax deja reduit,
    ; recalculer depuis r10
    mov rax, r10
    sub rax, rdi
.next:
    add rdi, rax
    cmp rdi, rsi
    jb .boxloop
.done:
    test r8d, r8d
    jz .invalid2
    test r9d, r9d
    jz .invalid2
    xor eax, eax
    jmp .out
.eof2:
    mov eax, JXLE_EOF
    jmp .out
.invalid2:
    mov eax, JXLE_INVALID
    jmp .out
.unsupported:
    mov eax, JXLE_UNSUPPORTED
.out:
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
.state:
    mov eax, JXLE_STATE
    ret
.eof:
    mov eax, JXLE_EOF
    ret
.invalid:
    mov eax, JXLE_INVALID
    ret

; =====================================================================
; SizeHeader : rcx=state, rdx=&width, r8=&height -> eax code
; =====================================================================
JxlEi_SizeHeader:
    push rbx
    push rsi
    push rdi
    push r12
    mov rbx, rcx
    mov rsi, rdx
    mov rdi, r8
    mov edx, 1
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    mov r12d, edx               ; small
    test edx, edx
    jnz .small_h
    lea rdx, [rel JxlEDistSize]
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    mov [rdi], edx
    jmp .ratio
.small_h:
    mov rcx, rbx
    mov edx, 5
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    lea edx, [rdx+1]
    shl edx, 3
    mov [rdi], edx
.ratio:
    mov rcx, rbx
    mov edx, 3
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    test edx, edx
    jnz .derived
    test r12d, r12d
    jnz .small_w
    lea rdx, [rel JxlEDistSize]
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    mov [rsi], edx
    jmp .validate
.small_w:
    mov rcx, rbx
    mov edx, 5
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    lea edx, [rdx+1]
    shl edx, 3
    mov [rsi], edx
    jmp .validate
.derived:
    lea rax, [rel JxlERatios]
    mov ecx, [rax+rdx*8]        ; num
    mov r8d, [rax+rdx*8+4]      ; den
    mov eax, [rdi]
    imul rax, rcx
    xor edx, edx
    div r8
    mov [rsi], eax
.validate:
    cmp dword [rsi], 1
    jb .range
    cmp dword [rdi], 1
    jb .range
    cmp dword [rsi], 0x40000000
    ja .range
    cmp dword [rdi], 0x40000000
    ja .range
    xor eax, eax
    jmp .out
.range:
    mov eax, JXLE_RANGE
.out:
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret

; PreviewHeader : rcx=state, rdx=&width, r8=&height
JxlEi_PreviewHeader:
    push rbx
    push rsi
    push rdi
    push r12
    mov rbx, rcx
    mov rsi, rdx
    mov rdi, r8
    mov edx, 1
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    mov r12d, edx               ; div8
    test edx, edx
    jnz .div8_h
    lea rdx, [rel JxlEDistPreview]
    jmp .read_h
.div8_h:
    lea rdx, [rel JxlEDistPreviewDiv8]
.read_h:
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    test r12d, r12d
    jz .store_h
    shl edx, 3
.store_h:
    mov [rdi], edx
    mov rcx, rbx
    mov edx, 3
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    test edx, edx
    jnz .derived
    test r12d, r12d
    jnz .div8_w
    lea rdx, [rel JxlEDistPreview]
    jmp .read_w
.div8_w:
    lea rdx, [rel JxlEDistPreviewDiv8]
.read_w:
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    test r12d, r12d
    jz .store_w
    shl edx, 3
.store_w:
    mov [rsi], edx
    xor eax, eax
    jmp .out
.derived:
    lea rax, [rel JxlERatios]
    mov ecx, [rax+rdx*8]
    mov r8d, [rax+rdx*8+4]
    mov eax, [rdi]
    imul rax, rcx
    xor edx, edx
    div r8
    mov [rsi], eax
    xor eax, eax
.out:
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret

; BitDepth : rcx=state, rdx=&bps, r8=&float, r9=&exp_bits
JxlEi_BitDepth:
    push rbx
    push rsi
    push rdi
    push r12
    mov rbx, rcx
    mov rsi, rdx
    mov rdi, r8
    mov r12, r9
    mov edx, 1
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    mov [rdi], edx
    test edx, edx
    jnz .float
    lea rdx, [rel JxlEDistBpsInt]
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    mov [rsi], edx
    mov dword [r12], 0
    jmp .validate
.float:
    lea rdx, [rel JxlEDistBpsFloat]
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    mov [rsi], edx
    mov rcx, rbx
    mov edx, 4
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    inc edx
    mov [r12], edx
    cmp edx, 8
    ja .invalid
.validate:
    cmp dword [rsi], 1
    jb .invalid
    cmp dword [rsi], 32
    ja .invalid
    xor eax, eax
    jmp .out
.invalid:
    mov eax, JXLE_INVALID
.out:
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret

; CustomXY : rcx=state -> eax code (valeurs consommees, non stockees)
JxlEi_CustomXY:
    push rbx
    mov rbx, rcx
    lea rdx, [rel JxlEDistCustomXY]
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    lea rdx, [rel JxlEDistCustomXY]
    mov rcx, rbx
    call JxlEi_U32Dist
.out:
    pop rbx
    ret

; ColourEncoding : rcx=state, rdx=info -> eax code
JxlEi_ColourEncoding:
    push rbx
    push rsi
    mov rbx, rcx
    mov rsi, rdx
    mov edx, 1
    call JxlEi_ReadBits         ; all_default
    test eax, eax
    jnz .out
    test edx, edx
    jz .explicit
    mov dword [rsi+JXLE_IN_CS], 0
    mov dword [rsi+JXLE_IN_WP], 1
    mov dword [rsi+JXLE_IN_PRIM], 1
    mov dword [rsi+JXLE_IN_TF], 13
    mov dword [rsi+JXLE_IN_RI], 1
    xor eax, eax
    jmp .out
.explicit:
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; want_icc
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_WANT_ICC], edx
    test edx, edx
    jz .noicc
    xor eax, eax                ; champs suivants absents si ICC
    jmp .out
.noicc:
    mov rcx, rbx
    call JxlEi_Enum             ; colour_space
    test eax, eax
    jnz .out
    cmp edx, 3
    ja .invalid
    mov [rsi+JXLE_IN_CS], edx
    cmp edx, 2
    je .primaries               ; XYB : pas de white point
    mov rcx, rbx
    call JxlEi_Enum             ; white_point
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_WP], edx
    cmp edx, 1
    je .primaries
    cmp edx, 10
    je .primaries
    cmp edx, 11
    je .primaries
    cmp edx, 2
    jne .invalid
    mov dword [rsi+JXLE_IN_COLOUR_CUSTOM], 1
    mov rcx, rbx
    call JxlEi_CustomXY
    test eax, eax
    jnz .out
.primaries:
    cmp dword [rsi+JXLE_IN_CS], 0
    jne .gamma
    mov rcx, rbx
    call JxlEi_Enum             ; primaries (RGB seulement)
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_PRIM], edx
    cmp edx, 1
    je .gamma
    cmp edx, 9
    je .gamma
    cmp edx, 11
    je .gamma
    cmp edx, 2
    jne .invalid
    mov dword [rsi+JXLE_IN_COLOUR_CUSTOM], 1
    mov rcx, rbx
    call JxlEi_CustomXY
    test eax, eax
    jnz .out
    mov rcx, rbx
    call JxlEi_CustomXY
    test eax, eax
    jnz .out
    mov rcx, rbx
    call JxlEi_CustomXY
    test eax, eax
    jnz .out
.gamma:
    cmp dword [rsi+JXLE_IN_CS], 2
    je .intent                  ; XYB : pas de gamma/transfer
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; have_gamma
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_HAVE_GAMMA], edx
    test edx, edx
    jz .transfer
    mov dword [rsi+JXLE_IN_COLOUR_CUSTOM], 1
    mov rcx, rbx
    mov edx, 24
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_GAMMA], edx
    jmp .intent
.transfer:
    mov rcx, rbx
    call JxlEi_Enum
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_TF], edx
    cmp edx, 1
    je .intent
    cmp edx, 2
    je .intent
    cmp edx, 8
    je .intent
    cmp edx, 13
    je .intent
    cmp edx, 16
    je .intent
    cmp edx, 17
    je .intent
    cmp edx, 18
    je .intent
    jmp .invalid
.intent:
    mov rcx, rbx
    call JxlEi_Enum
    test eax, eax
    jnz .out
    cmp edx, 3
    ja .invalid
    mov [rsi+JXLE_IN_RI], edx
    xor eax, eax
    jmp .out
.invalid:
    mov eax, JXLE_INVALID
.out:
    pop rsi
    pop rbx
    ret

; ExtraChannelInfo : rcx=state, rdx=entree info (32 octets)
JxlEi_ExtraChannel:
    push rbx
    push rsi
    push rdi
    sub rsp, 64                 ; nom temporaire + vars
    mov rbx, rcx
    mov rsi, rdx
    mov edx, 1
    call JxlEi_ReadBits         ; all_default
    test eax, eax
    jnz .out
    test edx, edx
    jz .explicit
    mov dword [rsi], 0          ; alpha
    mov dword [rsi+4], 8
    xor eax, eax
    jmp .out
.explicit:
    mov rcx, rbx
    call JxlEi_Enum             ; type
    test eax, eax
    jnz .out
    cmp edx, 6
    jbe .type_ok
    cmp edx, 15
    je .type_ok
    cmp edx, 16
    je .type_ok
    jmp .invalid
.type_ok:
    mov [rsi], edx
    lea rdx, [rsi+4]
    lea r8, [rsi+8]
    lea r9, [rsi+12]
    mov rcx, rbx
    call JxlEi_BitDepth
    test eax, eax
    jnz .out
    lea rdx, [rel JxlEDistDimShift]
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    mov [rsi+16], edx
    mov rdx, rsp                ; nom (non stocke)
    mov rcx, rbx
    call JxlEi_Name
    test eax, eax
    jnz .out
    mov eax, [rsi]
    test eax, eax
    jz .alpha
    cmp eax, 2
    je .spot
    cmp eax, 5
    je .cfa
    xor eax, eax
    jmp .out
.alpha:
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    mov [rsi+20], edx
    xor eax, eax
    jmp .out
.spot:
    xor edi, edi
.spot_loop:
    cmp edi, 4
    jae .spot_done
    mov rcx, rbx
    call JxlEi_F16
    test eax, eax
    jnz .out
    mov [rsi+24+rdi*2], dx
    inc edi
    jmp .spot_loop
.spot_done:
    xor eax, eax
    jmp .out
.cfa:
    lea rdx, [rel JxlEDistCfa]
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    mov [rsi+20], edx
    xor eax, eax
    jmp .out
.invalid:
    mov eax, JXLE_INVALID
.out:
    add rsp, 64
    pop rdi
    pop rsi
    pop rbx
    ret

; =====================================================================
; JxlE_ParseCodestreamHeader(state, info)
; Signature + SizeHeader + ImageMetadata + CustomTransformData,
; alignement octet final. Refus propres : ICC (UNSUPPORTED, bitpos
; au debut du flux ICC apres custom transform, non aligne), preview
; (UNSUPPORTED apres alignement, dimensions dans info), tone mapping
; non defaut (UNSUPPORTED apres ImageMetadata complet).
; =====================================================================
JxlE_ParseCodestreamHeader:
    test rcx, rcx
    jz .state
    test rdx, rdx
    jz .state
    push rbx
    push rsi
    push rdi
    sub rsp, 32
    mov rbx, rcx
    mov rsi, rdx
    mov rcx, rsi
    mov edx, JXLE_INFO_SIZE
    call JxlEi_MemZero
    mov dword [rsi+JXLE_IN_ORIENT], 1
    mov dword [rsi+JXLE_IN_BPS], 8
    mov dword [rsi+JXLE_IN_XYB], 1
    mov dword [rsi+JXLE_IN_CS], 0
    mov dword [rsi+JXLE_IN_WP], 1
    mov dword [rsi+JXLE_IN_PRIM], 1
    mov dword [rsi+JXLE_IN_TF], 13
    mov dword [rsi+JXLE_IN_RI], 1
    mov dword [rsi+JXLE_IN_TONE_DEF], 1
    ; signature FF 0A
    mov rcx, rbx
    mov edx, 16
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    cmp edx, 0x0AFF
    jne .invalid
    ; SizeHeader
    lea rdx, [rsi+JXLE_IN_WIDTH]
    lea r8, [rsi+JXLE_IN_HEIGHT]
    mov rcx, rbx
    call JxlEi_SizeHeader
    test eax, eax
    jnz .out
    ; ImageMetadata all_default
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    test edx, edx
    jnz .custom_transform
    ; extra_fields
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_EXTRA_FIELDS], edx
    test edx, edx
    jz .bit_depth
    mov rcx, rbx
    mov edx, 3
    call JxlEi_ReadBits         ; orientation-1
    test eax, eax
    jnz .out
    inc edx
    mov [rsi+JXLE_IN_ORIENT], edx
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; have_intrinsic_size
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_HAVE_INTR], edx
    test edx, edx
    jz .preview_flag
    lea rdx, [rsi+JXLE_IN_INTR_W]
    lea r8, [rsi+JXLE_IN_INTR_H]
    mov rcx, rbx
    call JxlEi_SizeHeader
    test eax, eax
    jnz .out
.preview_flag:
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; have_preview
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_HAVE_PREVIEW], edx
    test edx, edx
    jz .anim_flag
    lea rdx, [rsi+JXLE_IN_PREVIEW_W]
    lea r8, [rsi+JXLE_IN_PREVIEW_H]
    mov rcx, rbx
    call JxlEi_PreviewHeader
    test eax, eax
    jnz .out
.anim_flag:
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; have_animation
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_HAVE_ANIM], edx
    test edx, edx
    jz .bit_depth
    lea rdx, [rel JxlEDistTpsNum]
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_TPS_NUM], edx
    lea rdx, [rel JxlEDistTpsDen]
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_TPS_DEN], edx
    lea rdx, [rel JxlEDistLoops]
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_LOOPS], edx
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_TIMECODE], edx
.bit_depth:
    lea rdx, [rsi+JXLE_IN_BPS]
    lea r8, [rsi+JXLE_IN_BPS_FLOAT]
    lea r9, [rsi+JXLE_IN_EXP_BITS]
    mov rcx, rbx
    call JxlEi_BitDepth
    test eax, eax
    jnz .out
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; modular_16_bit_buffer_sufficient
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_MOD16], edx
    lea rdx, [rel JxlEDistNumExtra]
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_NUM_EXTRA], edx
    cmp edx, 16
    ja .range
    xor edi, edi
.ec_loop:
    cmp edi, [rsi+JXLE_IN_NUM_EXTRA]
    jae .ec_done
    mov eax, edi
    shl eax, 5
    lea rdx, [rsi+JXLE_IN_EXTRA+rax]
    mov rcx, rbx
    push rdi
    call JxlEi_ExtraChannel
    pop rdi
    test eax, eax
    jnz .out
    inc edi
    jmp .ec_loop
.ec_done:
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; xyb_encoded
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_XYB], edx
    mov rdx, rsi
    mov rcx, rbx
    call JxlEi_ColourEncoding
    test eax, eax
    jnz .out
    ; tone mapping : present seulement si extra_fields
    cmp dword [rsi+JXLE_IN_EXTRA_FIELDS], 0
    je .meta_extensions
    mov dword [rsi+JXLE_IN_TONE_PRESENT], 1
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; tone all_default
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_TONE_DEF], edx
    test edx, edx
    jnz .meta_extensions
    mov rcx, rbx
    call JxlEi_F16
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_INTENSITY], dx
    mov rcx, rbx
    call JxlEi_F16
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_MIN_NITS], dx
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_TONE_REL], edx
    mov rcx, rbx
    call JxlEi_F16
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_LINEAR_BELOW], dx
.meta_extensions:
    mov rcx, rbx
    call JxlEi_Extensions
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_META_EXT], rdx
    cmp dword [rsi+JXLE_IN_TONE_PRESENT], 0
    je .custom_transform
    cmp dword [rsi+JXLE_IN_TONE_DEF], 0
    jne .custom_transform
    mov eax, JXLE_UNSUPPORTED   ; tone mapping non defaut : refus
    jmp .out
.custom_transform:
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; all_default
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_CT_DEF], edx
    test edx, edx
    jnz .after_ct
    cmp dword [rsi+JXLE_IN_XYB], 0
    je .weights
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; opsin all_default
    test eax, eax
    jnz .out
    test edx, edx
    jnz .weights
    mov dword [rsi+JXLE_IN_OPSIN_CUSTOM], 1
    mov edi, 16                 ; 9 + 3 + 4 F16
.opsin_loop:
    test edi, edi
    jz .weights
    mov rcx, rbx
    push rdi
    call JxlEi_F16
    pop rdi
    test eax, eax
    jnz .out
    dec edi
    jmp .opsin_loop
.weights:
    mov rcx, rbx
    mov edx, 3
    call JxlEi_ReadBits         ; custom_weights_mask
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_WEIGHTS_MASK], edx
    ; comptes F16 : bit0 15, bit1 55, bit2 210
    xor edi, edi
    test edx, 1
    jz .w1
    add edi, 15
.w1:
    test edx, 2
    jz .w2
    add edi, 55
.w2:
    test edx, 4
    jz .w_loop
    add edi, 210
.w_loop:
    test edi, edi
    jz .after_ct
    mov rcx, rbx
    push rdi
    call JxlEi_F16
    pop rdi
    test eax, eax
    jnz .out
    dec edi
    jmp .w_loop
.after_ct:
    cmp dword [rsi+JXLE_IN_WANT_ICC], 0
    je .align
    mov eax, JXLE_UNSUPPORTED   ; ICC entropy-coded : non decode ici
    jmp .out
.align:
    mov rcx, rbx
    call JxlEi_Align
    test eax, eax
    jnz .out
    cmp dword [rsi+JXLE_IN_HAVE_PREVIEW], 0
    je .ok
    mov eax, JXLE_UNSUPPORTED   ; preview frame presente, non sautee
    jmp .out
.ok:
    xor eax, eax
    jmp .out
.invalid:
    mov eax, JXLE_INVALID
    jmp .out
.range:
    mov eax, JXLE_RANGE
.out:
    mov [rbx+JXLE_ST_ERR], eax
    add rsp, 32
    pop rdi
    pop rsi
    pop rbx
    ret
.state:
    mov eax, JXLE_STATE
    ret

; =====================================================================
; BlendingInfo : rcx=state, rdx=info, r8=ec index (-1 = principal)
; =====================================================================
JxlEi_Blending:
    push rbx
    push rsi
    push rdi
    mov rbx, rcx
    mov rsi, rdx
    mov rdi, r8
    lea rdx, [rel JxlEDistBlendMode]
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    cmp edx, 4
    ja .invalid
    cmp rdi, 0
    jl .main_mode
    mov [rsi+JXLE_IN_EC_BLEND+rdi], dl
    jmp .mode_done
.main_mode:
    mov [rsi+JXLE_IN_BLEND_MODE], edx
.mode_done:
    mov r8d, edx                ; mode
    cmp edx, 2
    je .alpha_chan
    cmp edx, 3
    je .alpha_chan
    jmp .clamp
.alpha_chan:
    cmp dword [rsi+JXLE_IN_NUM_EXTRA], 0
    je .clamp
    lea rdx, [rel JxlEDistAlphaChan]
    mov rcx, rbx
    push r8
    call JxlEi_U32Dist
    pop r8
    test eax, eax
    jnz .out
    cmp edx, [rsi+JXLE_IN_NUM_EXTRA]
    jae .invalid
.clamp:
    cmp r8d, 2
    jb .source
    mov rcx, rbx
    mov edx, 1
    push r8
    call JxlEi_ReadBits         ; clamp
    pop r8
    test eax, eax
    jnz .out
.source:
    test r8d, r8d
    jnz .read_source
    cmp dword [rsi+JXLE_IN_HAVE_CROP], 0
    je .done
.read_source:
    lea rdx, [rel JxlEDistSource]
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    cmp rdi, 0
    jl .store_src
    jmp .done
.store_src:
    mov [rsi+JXLE_IN_BLEND_SRC], edx
.done:
    xor eax, eax
    jmp .out
.invalid:
    mov eax, JXLE_INVALID
.out:
    pop rdi
    pop rsi
    pop rbx
    ret

; RestorationFilter : rcx=state, rdx=info
JxlEi_Restoration:
    push rbx
    push rsi
    push rdi
    mov rbx, rcx
    mov rsi, rdx
    mov edx, 1
    call JxlEi_ReadBits         ; all_default
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_REST_DEF], edx
    test edx, edx
    jnz .done
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; gab
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_GAB], edx
    test edx, edx
    jz .epf
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; gab_custom
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_GAB_CUSTOM], edx
    test edx, edx
    jz .epf
    mov edi, 6
    call .f16_loop
    test eax, eax
    jnz .out
.epf:
    mov rcx, rbx
    mov edx, 2
    call JxlEi_ReadBits         ; epf_iters
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_EPF_ITERS], edx
    test edx, edx
    jz .extensions
    cmp dword [rsi+JXLE_IN_ENCODING], 0
    jne .weight                 ; sharp custom : VarDCT seulement
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_EPF_SHARP], edx
    test edx, edx
    jz .weight
    mov edi, 8
    call .f16_loop
    test eax, eax
    jnz .out
.weight:
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_EPF_WEIGHT], edx
    test edx, edx
    jz .sigma
    mov edi, 5
    call .f16_loop
    test eax, eax
    jnz .out
.sigma:
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_EPF_SIGMA], edx
    test edx, edx
    jz .sigma_mod
    mov edi, 3
    cmp dword [rsi+JXLE_IN_ENCODING], 0
    jne .sigma_loop
    mov edi, 4
.sigma_loop:
    call .f16_loop
    test eax, eax
    jnz .out
.sigma_mod:
    cmp dword [rsi+JXLE_IN_ENCODING], 1
    jne .extensions
    mov rcx, rbx
    call JxlEi_F16              ; epf_sigma_for_modular
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_EPF_SIGMA_MOD], dx
.extensions:
    mov rcx, rbx
    call JxlEi_Extensions
    test eax, eax
    jnz .out
.done:
    xor eax, eax
.out:
    pop rdi
    pop rsi
    pop rbx
    ret
; sous-routine : edi = nombre de F16 a consommer (rbx=state)
.f16_loop:
    test edi, edi
    jz .fl_done
    mov rcx, rbx
    push rdi
    call JxlEi_F16
    pop rdi
    test eax, eax
    jnz .fl_out
    dec edi
    jmp .f16_loop
.fl_done:
    xor eax, eax
.fl_out:
    ret

; =====================================================================
; JxlE_ParseFrameHeader(state, info) : info contient deja les meta.
; Reinitialise les champs frame/toc de info (160..431).
; =====================================================================
JxlE_ParseFrameHeader:
    test rcx, rcx
    jz .state
    test rdx, rdx
    jz .state
    push rbx
    push rsi
    push rdi
    sub rsp, 32
    mov rbx, rcx
    mov rsi, rdx
    lea rcx, [rsi+160]
    mov edx, 272
    call JxlEi_MemZero
    mov dword [rsi+JXLE_IN_UPSAMPLING], 1
    mov dword [rsi+JXLE_IN_GROUP_SHIFT], 1
    mov dword [rsi+JXLE_IN_NUM_PASSES], 1
    mov dword [rsi+JXLE_IN_IS_LAST], 1
    mov eax, [rsi+JXLE_IN_WIDTH]
    mov [rsi+JXLE_IN_FRAME_W], eax
    mov eax, [rsi+JXLE_IN_HEIGHT]
    mov [rsi+JXLE_IN_FRAME_H], eax
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; all_default
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_FRAME_DEF], edx
    test edx, edx
    jnz .ok                     ; regular VarDCT, derniere, pleine image
    lea rdx, [rel JxlEDistFrameType]
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_FRAME_TYPE], edx
    mov dword [rsi+JXLE_IN_IS_LAST], 0
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; encoding 0 VarDCT, 1 modular
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_ENCODING], edx
    mov rcx, rbx
    call JxlEi_U64              ; flags
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_FRAME_FLAGS], rdx
    test rdx, ~0xA3             ; bits connus 1,2,16,32,128
    jnz .invalid
    cmp dword [rsi+JXLE_IN_XYB], 0
    jne .upsampling
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; do_YCbCr
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_DO_YCBCR], edx
    test edx, edx
    jz .upsampling
    test qword [rsi+JXLE_IN_FRAME_FLAGS], 32
    jnz .upsampling             ; use_lf_frame : pas de chroma subsampling
    xor edi, edi
.chroma_loop:
    cmp edi, 3
    jae .upsampling
    mov rcx, rbx
    mov edx, 2
    push rdi
    call JxlEi_ReadBits
    pop rdi
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_CHROMA_SUB+rdi], dl
    inc edi
    jmp .chroma_loop
.upsampling:
    test qword [rsi+JXLE_IN_FRAME_FLAGS], 32
    jnz .group_shift
    lea rdx, [rel JxlEDistUpsampling]
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_UPSAMPLING], edx
    xor edi, edi
.ec_up_loop:
    cmp edi, [rsi+JXLE_IN_NUM_EXTRA]
    jae .group_shift
    lea rdx, [rel JxlEDistUpsampling]
    mov rcx, rbx
    push rdi
    call JxlEi_U32Dist
    pop rdi
    test eax, eax
    jnz .out
    test edi, edi
    jnz .ec_up_next
    mov [rsi+JXLE_IN_EC_UPSAMPLING], edx
.ec_up_next:
    inc edi
    jmp .ec_up_loop
.group_shift:
    cmp dword [rsi+JXLE_IN_ENCODING], 1
    jne .qm
    mov rcx, rbx
    mov edx, 2
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_GROUP_SHIFT], edx
.qm:
    cmp dword [rsi+JXLE_IN_ENCODING], 0
    jne .passes
    cmp dword [rsi+JXLE_IN_XYB], 0
    je .passes
    mov rcx, rbx
    mov edx, 3
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_X_QM], edx
    mov rcx, rbx
    mov edx, 3
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_B_QM], edx
.passes:
    cmp dword [rsi+JXLE_IN_FRAME_TYPE], 2
    je .lf_level                ; reference-only : pas de passes
    lea rdx, [rel JxlEDistNumPasses]
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    cmp edx, 11
    ja .invalid
    mov [rsi+JXLE_IN_NUM_PASSES], edx
    cmp edx, 1
    je .lf_level
    lea rdx, [rel JxlEDistNumDs]
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    cmp edx, 4
    ja .invalid
    mov [rsi+JXLE_IN_NUM_DS], edx
    mov edi, [rsi+JXLE_IN_NUM_PASSES]
    dec edi
.shift_loop:
    test edi, edi
    jz .ds_loop_init
    mov rcx, rbx
    mov edx, 2
    push rdi
    call JxlEi_ReadBits
    pop rdi
    test eax, eax
    jnz .out
    dec edi
    jmp .shift_loop
.ds_loop_init:
    xor edi, edi
.ds_loop:
    cmp edi, [rsi+JXLE_IN_NUM_DS]
    jae .lp_loop_init
    lea rdx, [rel JxlEDistDownsample]
    mov rcx, rbx
    push rdi
    call JxlEi_U32Dist
    pop rdi
    test eax, eax
    jnz .out
    inc edi
    jmp .ds_loop
.lp_loop_init:
    xor edi, edi
.lp_loop:
    cmp edi, [rsi+JXLE_IN_NUM_DS]
    jae .lf_level
    lea rdx, [rel JxlEDistLastPass]
    mov rcx, rbx
    push rdi
    call JxlEi_U32Dist
    pop rdi
    test eax, eax
    jnz .out
    inc edi
    jmp .lp_loop
.lf_level:
    cmp dword [rsi+JXLE_IN_FRAME_TYPE], 1
    jne .crop
    lea rdx, [rel JxlEDistLfLevel]
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_LF_LEVEL], edx
.crop:
    cmp dword [rsi+JXLE_IN_FRAME_TYPE], 1
    je .blending                ; LF frame : pas de crop
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; have_crop
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_HAVE_CROP], edx
    test edx, edx
    jz .blending
    mov eax, [rsi+JXLE_IN_FRAME_TYPE]
    test eax, eax
    jz .crop_xy
    cmp eax, 3
    je .crop_xy
    jmp .crop_wh                ; reference-only : taille seulement
.crop_xy:
    lea rdx, [rel JxlEDistCrop]
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    mov ecx, edx
    call JxlE_UnpackSigned
    mov [rsi+JXLE_IN_FRAME_X0], eax
    lea rdx, [rel JxlEDistCrop]
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    mov ecx, edx
    call JxlE_UnpackSigned
    mov [rsi+JXLE_IN_FRAME_Y0], eax
.crop_wh:
    lea rdx, [rel JxlEDistCrop]
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_FRAME_W], edx
    lea rdx, [rel JxlEDistCrop]
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_FRAME_H], edx
    cmp dword [rsi+JXLE_IN_FRAME_W], 0
    je .invalid
    cmp dword [rsi+JXLE_IN_FRAME_H], 0
    je .invalid
    cmp dword [rsi+JXLE_IN_FRAME_W], 0x40000000
    ja .range
    cmp dword [rsi+JXLE_IN_FRAME_H], 0x40000000
    ja .range
.blending:
    mov eax, [rsi+JXLE_IN_FRAME_TYPE]
    test eax, eax
    jz .blend_main
    cmp eax, 3
    jne .duration
.blend_main:
    mov rdx, rsi
    mov r8, -1
    mov rcx, rbx
    call JxlEi_Blending
    test eax, eax
    jnz .out
    xor edi, edi
.ec_blend_loop:
    cmp edi, [rsi+JXLE_IN_NUM_EXTRA]
    jae .duration
    mov rdx, rsi
    mov r8d, edi
    mov rcx, rbx
    push rdi
    call JxlEi_Blending
    pop rdi
    test eax, eax
    jnz .out
    inc edi
    jmp .ec_blend_loop
.duration:
    cmp dword [rsi+JXLE_IN_HAVE_ANIM], 0
    je .is_last
    lea rdx, [rel JxlEDistDuration]
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_DURATION], edx
    cmp dword [rsi+JXLE_IN_TIMECODE], 0
    je .is_last
    mov rcx, rbx
    mov edx, 32
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_TIMECODE_VAL], edx
.is_last:
    mov eax, [rsi+JXLE_IN_FRAME_TYPE]
    test eax, eax
    jz .read_last
    cmp eax, 3
    jne .save_ref
.read_last:
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_IS_LAST], edx
.save_ref:
    cmp dword [rsi+JXLE_IN_FRAME_TYPE], 1
    je .name                    ; LF : pas de save_as_reference
    mov eax, [rsi+JXLE_IN_FRAME_TYPE]
    test eax, eax
    jz .check_last
    cmp eax, 3
    jne .read_save_ref          ; reference-only : toujours lu
.check_last:
    cmp dword [rsi+JXLE_IN_IS_LAST], 0
    jne .name
.read_save_ref:
    lea rdx, [rel JxlEDistSaveRef]
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_SAVE_REF], edx
    ; save_before_ct : reference-only ou frame referencee (save_ref != 0)
    cmp dword [rsi+JXLE_IN_FRAME_TYPE], 2
    je .read_save_before
    test edx, edx
    jz .name
.read_save_before:
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_SAVE_BEFORE_CT], edx
.name:
    lea rdx, [rsi+JXLE_IN_NAME]
    mov rcx, rbx
    call JxlEi_Name
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_NAME_LEN], edx
    mov rdx, rsi
    mov rcx, rbx
    call JxlEi_Restoration
    test eax, eax
    jnz .out
    mov rcx, rbx
    call JxlEi_Extensions
    test eax, eax
    jnz .out
.ok:
    xor eax, eax
    jmp .out
.invalid:
    mov eax, JXLE_INVALID
    jmp .out
.range:
    mov eax, JXLE_RANGE
.out:
    mov [rbx+JXLE_ST_ERR], eax
    add rsp, 32
    pop rdi
    pop rsi
    pop rbx
    ret
.state:
    mov eax, JXLE_STATE
    ret

; =====================================================================
; JxlE_ApplyPermutation(lehmer_u32, n, perm_out_u32) -> eax code
; Lehmer code : perm[i] = i-eme element restant de la liste identite.
; =====================================================================
JxlE_ApplyPermutation:
    test rcx, rcx
    jz .state
    test r8, r8
    jz .state
    cmp edx, 65536
    ja .range
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    mov rbx, rcx                ; lehmer
    mov esi, edx                ; n
    mov rdi, r8                 ; perm out
    sub rsp, 65536              ; bitmap "utilise" (1 octet par index)
    mov rcx, rsp
    mov edx, 65536
    call JxlEi_MemZero
    xor r12d, r12d              ; i
.main:
    cmp r12d, esi
    jae .done
    mov r13d, [rbx+r12*4]       ; lehmer[i]
    mov ecx, esi
    sub ecx, r12d
    cmp r13d, ecx
    jae .invalid
    xor ecx, ecx                ; candidat
    xor edx, edx                ; rang parmi les libres
.find:
    cmp ecx, esi
    jae .invalid                ; ne doit pas arriver
    cmp byte [rsp+rcx], 0
    jne .next_cand
    cmp edx, r13d
    je .found
    inc edx
.next_cand:
    inc ecx
    jmp .find
.found:
    mov [rdi+r12*4], ecx
    mov byte [rsp+rcx], 1
    inc r12d
    jmp .main
.done:
    xor eax, eax
    jmp .out
.invalid:
    mov eax, JXLE_INVALID
.out:
    add rsp, 65536
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
.state:
    mov eax, JXLE_STATE
    ret
.range:
    mov eax, JXLE_RANGE
    ret

; =====================================================================
; Entropie
; =====================================================================

; JxlEi_BitLen : ecx = x -> eax = nombre de bits (0 si x=0)
JxlEi_BitLen:
    test ecx, ecx
    jz .zero
    bsr eax, ecx
    inc eax
    ret
.zero:
    xor eax, eax
    ret

; JxlEi_ReadHybridConfig : rcx=state, edx=log_alpha, r8=cfg ptr (3 octets)
JxlEi_ReadHybridConfig:
    push rbx
    push rsi
    push rdi
    push r12
    mov rbx, rcx
    mov esi, edx                ; log_alpha
    mov rdi, r8                 ; cfg
    mov ecx, esi
    call JxlEi_BitLen
    mov edx, eax
    mov rcx, rbx
    call JxlEi_ReadBits         ; split_exponent
    test eax, eax
    jnz .out
    cmp edx, esi
    ja .invalid
    mov [rdi], dl
    mov byte [rdi+1], 0
    mov byte [rdi+2], 0
    cmp edx, esi
    je .done
    mov r12d, edx               ; split
    mov ecx, edx
    call JxlEi_BitLen
    test eax, eax
    jz .lsb
    mov edx, eax
    mov rcx, rbx
    call JxlEi_ReadBits         ; msb
    test eax, eax
    jnz .out
    mov [rdi+1], dl
.lsb:
    movzx ecx, byte [rdi+1]
    cmp ecx, r12d
    ja .invalid
    mov eax, r12d
    sub eax, ecx
    mov ecx, eax
    call JxlEi_BitLen
    test eax, eax
    jz .validate
    mov edx, eax
    mov rcx, rbx
    call JxlEi_ReadBits         ; lsb
    test eax, eax
    jnz .out
    mov [rdi+2], dl
.validate:
    movzx eax, byte [rdi+1]
    movzx ecx, byte [rdi+2]
    add eax, ecx
    cmp eax, r12d
    ja .invalid
.done:
    xor eax, eax
    jmp .out
.invalid:
    mov eax, JXLE_INVALID
.out:
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret

; JxlEi_Hybrid : rcx=state, rdx=cfg ptr, r8d=token -> eax code, edx valeur
JxlEi_Hybrid:
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    mov rbx, rcx
    mov rsi, rdx
    mov edi, r8d                ; token
    movzx r12d, byte [rsi]      ; split_exp
    movzx r13d, byte [rsi+1]    ; msb
    movzx r8d, byte [rsi+2]     ; lsb (r8)
    cmp r12d, 31
    ja .invalid
    mov ecx, r12d
    mov edx, 1
    shl edx, cl                 ; split_token (split<=31 ; si 31, 0x80000000)
    cmp edi, edx
    jb .direct
    sub edi, edx                ; t
    ; n = split_exp + (t >> (msb+lsb))
    mov ecx, r13d
    add ecx, r8d
    mov eax, edi
    shr eax, cl
    add eax, r12d               ; n
    cmp eax, 31
    ja .range
    ; extra bits = n - msb - lsb
    mov edx, eax
    sub edx, r13d
    sub edx, r8d
    push rax                    ; n
    push r8                     ; lsb
    mov rcx, rbx
    call JxlEi_ReadBits         ; extra (edx bits)
    pop r8
    pop rcx                     ; rcx = n
    test eax, eax
    jnz .out
    ; valeur = (1<<n) | (msb_part << (n-msb)) | (extra << lsb) | lsb_part
    ; lsb_part = t & ((1<<lsb)-1) ; msb_part = (t>>lsb) & ((1<<msb)-1)
    push rdx                    ; extra
    mov edx, 1
    shl edx, cl                 ; 1<<n (n<=31)
    mov eax, edx
    ; lsb_part
    test r8d, r8d
    jz .no_lsb
    mov ecx, r8d
    mov edx, 1
    shl edx, cl
    dec edx
    and edx, edi
    or eax, edx
.no_lsb:
    ; msb_part
    test r13d, r13d
    jz .no_msb
    mov ecx, r8d
    mov edx, edi
    shr edx, cl
    mov ecx, r13d
    mov r9d, 1
    shl r9d, cl
    dec r9d
    and edx, r9d
    ; decalage n-msb : n est dans la pile ? recalcule : eax contient
    ; deja 1<<n, bsr donne n.
    bsr ecx, eax
    sub ecx, r13d
    shl edx, cl
    or eax, edx
.no_msb:
    pop rdx                     ; extra
    mov ecx, r8d
    shl edx, cl
    or eax, edx
    mov edx, eax
    xor eax, eax
    jmp .out
.direct:
    mov edx, edi
    xor eax, eax
    jmp .out
.invalid:
    mov eax, JXLE_INVALID
    jmp .out
.range:
    mov eax, JXLE_RANGE
.out:
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret

JxlE_ReadHybridUint:
    test rcx, rcx
    jz .state
    test rdx, rdx
    jz .state
    test r9, r9
    jz .state
    push rbx
    mov rbx, r9
    mov r8d, r8d
    call JxlEi_Hybrid
    test eax, eax
    jnz .out
    mov [rbx], edx
    xor eax, eax
.out:
    pop rbx
    ret
.state:
    mov eax, JXLE_STATE
    ret

; JxlEi_VarLen8 / VarLen16 : rcx=state -> eax code, edx valeur
JxlEi_VarLen8:
    push rbx
    mov rbx, rcx
    mov edx, 1
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    test edx, edx
    jz .zero
    mov rcx, rbx
    mov edx, 3
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    test edx, edx
    jz .one
    push rdx
    mov rcx, rbx
    call JxlEi_ReadBits         ; edx = n bits
    pop rcx
    test eax, eax
    jnz .out
    mov eax, 1
    shl eax, cl
    add edx, eax
    xor eax, eax
    jmp .out
.zero:
    xor edx, edx
    xor eax, eax
    jmp .out
.one:
    mov edx, 1
    xor eax, eax
.out:
    pop rbx
    ret

JxlEi_VarLen16:
    push rbx
    mov rbx, rcx
    mov edx, 1
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    test edx, edx
    jz .zero
    mov rcx, rbx
    mov edx, 4
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    test edx, edx
    jz .one
    push rdx
    mov rcx, rbx
    call JxlEi_ReadBits
    pop rcx
    test eax, eax
    jnz .out
    mov eax, 1
    shl eax, cl
    add edx, eax
    xor eax, eax
    jmp .out
.zero:
    xor edx, edx
    xor eax, eax
    jmp .out
.one:
    mov edx, 1
    xor eax, eax
.out:
    pop rbx
    ret

; =====================================================================
; JxlE_BuildAlias(freq_u16, alphabet, log_alpha, alias_out) -> eax
; freq : u16[alphabet], somme doit valoir 4096. alphabet <= 1<<log_alpha.
; =====================================================================
JxlE_BuildAlias:
    test rcx, rcx
    jz .state
    test r9, r9
    jz .state
    cmp r8d, 5
    jb .range
    cmp r8d, 8
    ja .range
    test edx, edx
    jz .range
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp, 1024               ; remaining u16[256] @0, under u8[256] @512,
                                ; over u8[256] @768
    mov rbx, rcx                ; freq
    mov esi, edx                ; alphabet
    mov edi, r8d                ; log_alpha
    mov r12, r9                 ; alias out
    mov eax, 1
    mov ecx, edi
    shl eax, cl
    mov r13d, eax               ; size = 1<<log_alpha
    cmp esi, r13d
    ja .range2
    mov eax, 4096
    xor edx, edx
    div r13d
    mov r14d, eax               ; bucket_size
    ; somme freq + init remaining/entrees
    xor r15d, r15d              ; somme
    xor ecx, ecx                ; i
.init:
    cmp ecx, r13d
    jae .init_done
    xor eax, eax
    cmp ecx, esi
    jae .freq0
    movzx eax, word [rbx+rcx*2]
.freq0:
    add r15d, eax
    mov [rsp+rcx*2], ax         ; remaining[i] = freq
    mov rdx, rcx
    shl rdx, 4
    lea rdx, [r12+rdx]          ; entry
    mov [rdx], r14w             ; cutoff = bucket_size
    mov [rdx+2], cx             ; symbol = i
    mov eax, ecx
    imul eax, r14d
    neg eax
    mov [rdx+4], ax             ; offset = -i*bucket_size
    mov word [rdx+6], 0
    xor eax, eax
    cmp ecx, esi
    jae .f0
    movzx eax, word [rbx+rcx*2]
.f0:
    mov [rdx+8], ax             ; freq_primary
    mov [rdx+10], ax            ; freq_alias
    mov dword [rdx+12], 0
    inc ecx
    jmp .init
.init_done:
    cmp r15d, 4096
    jne .invalid
    ; listes under/over (piles, indices croissants)
    xor r8d, r8d                ; n_under
    xor r9d, r9d                ; n_over
    xor ecx, ecx
.classify:
    cmp ecx, r13d
    jae .main
    movzx eax, word [rsp+rcx*2]
    cmp eax, r14d
    jb .under
    ja .over
    jmp .next_c
.under:
    mov [rsp+512+r8], cl
    inc r8d
    jmp .next_c
.over:
    mov [rsp+768+r9], cl
    inc r9d
.next_c:
    inc ecx
    jmp .classify
.main:
    test r8d, r8d
    jz .done
    test r9d, r9d
    jz .invalid                 ; ne doit pas arriver si somme=4096
    dec r8d
    movzx ecx, byte [rsp+512+r8] ; u
    dec r9d
    movzx edx, byte [rsp+768+r9] ; o
    ; entry u : symbol=o, cutoff=remaining[u],
    ; offset = remaining[o] - bucket_size - u*bucket_size
    movzx eax, word [rsp+rcx*2] ; rem_u
    movzx r10d, word [rsp+rdx*2] ; rem_o
    mov r11, rcx
    shl r11, 4
    lea r11, [r12+r11]
    mov [r11+2], dx
    mov [r11], ax
    mov r15d, r10d
    sub r15d, r14d
    mov eax, ecx
    imul eax, r14d
    sub r15d, eax
    mov [r11+4], r15w
    ; freq_alias de u = freq[o]
    xor eax, eax
    cmp edx, esi
    jae .fa0
    movzx eax, word [rbx+rdx*2]
.fa0:
    mov [r11+10], ax
    ; remaining[o] -= bucket_size - rem_u
    movzx eax, word [rsp+rcx*2]
    mov r15d, r14d
    sub r15d, eax
    sub r10d, r15d
    mov [rsp+rdx*2], r10w
    cmp r10d, r14d
    jb .o_under
    ja .o_over
    jmp .main
.o_under:
    mov [rsp+512+r8], dl
    inc r8d
    jmp .main
.o_over:
    mov [rsp+768+r9], dl
    inc r9d
    jmp .main
.done:
    xor eax, eax
    jmp .out
.invalid:
    mov eax, JXLE_INVALID
    jmp .out
.range2:
    mov eax, JXLE_RANGE
.out:
    add rsp, 1024
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
.state:
    mov eax, JXLE_STATE
    ret
.range:
    mov eax, JXLE_RANGE
    ret

; JxlEi_LogCount : rcx=state -> eax code, edx valeur 0..13
; Prefix code fixe, bits LSB-first, appariement bit a bit.
JxlEi_LogCount:
    push rbx
    push rsi
    push rdi
    mov rbx, rcx
    xor esi, esi                ; code courant
    xor edi, edi                ; longueur courante
.loop:
    cmp edi, 7
    jae .invalid
    mov rcx, rbx
    mov edx, 1
    push rsi
    push rdi
    call JxlEi_ReadBits
    pop rdi
    pop rsi
    test eax, eax
    jnz .out
    test edx, edx
    jz .no_bit
    mov ecx, edi
    mov eax, 1
    shl eax, cl
    or esi, eax
.no_bit:
    inc edi
    xor ecx, ecx                ; symbole candidat
.check:
    cmp ecx, 14
    jae .loop
    lea rax, [rel JxlELogCountLens]
    movzx eax, byte [rax+rcx]
    cmp eax, edi
    jne .next
    lea rax, [rel JxlELogCountCodes]
    movzx eax, byte [rax+rcx]
    cmp eax, esi
    je .found
.next:
    inc ecx
    jmp .check
.found:
    mov edx, ecx
    xor eax, eax
    jmp .out
.invalid:
    mov eax, JXLE_INVALID
.out:
    pop rdi
    pop rsi
    pop rbx
    ret

; =====================================================================
; JxlEi_AnsDistribution : rcx=state, rdx=cluster, r8d=log_alpha
; Lit la distribution, alloue et construit la table alias dans work.
; =====================================================================
JxlEi_AnsDistribution:
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp, 1024               ; freq u16[256] @0, logcounts u8[256] @512
    mov rbx, rcx
    mov rsi, rdx                ; cluster
    mov edi, r8d                ; log_alpha
    mov rcx, rsp
    mov edx, 1024
    call JxlEi_MemZero
    mov eax, 1
    mov ecx, edi
    shl eax, cl
    mov [rsi+JXLE_CL_ALPHABET], eax
    mov dword [rsi+JXLE_CL_DEGEN_SYM], -1
    mov dword [rsi+JXLE_CL_SINGLE], -1
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; simple_code
    test eax, eax
    jnz .out
    test edx, edx
    jnz .simple
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; is_flat
    test eax, eax
    jnz .out
    test edx, edx
    jnz .flat
    jmp .general
.simple:
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; num_symbols-1
    test eax, eax
    jnz .out
    lea r12d, [rdx+1]
    mov rcx, rbx
    call JxlEi_VarLen8
    test eax, eax
    jnz .out
    cmp edx, [rsi+JXLE_CL_ALPHABET]
    jae .invalid
    mov r13d, edx               ; sym0
    cmp r12d, 1
    je .simple1
    mov rcx, rbx
    call JxlEi_VarLen8
    test eax, eax
    jnz .out
    cmp edx, [rsi+JXLE_CL_ALPHABET]
    jae .invalid
    cmp edx, r13d
    je .invalid
    mov r14d, edx               ; sym1
    mov rcx, rbx
    mov edx, 12
    call JxlEi_ReadBits         ; freq0
    test eax, eax
    jnz .out
    test edx, edx
    jz .invalid
    cmp edx, 4096
    jae .invalid
    mov [rsp+r13*2], dx
    mov eax, 4096
    sub eax, edx
    mov [rsp+r14*2], ax
    jmp .build
.simple1:
    mov word [rsp+r13*2], 4096
    jmp .build
.flat:
    mov rcx, rbx
    call JxlEi_VarLen8
    test eax, eax
    jnz .out
    inc edx
    cmp edx, [rsi+JXLE_CL_ALPHABET]
    ja .invalid
    mov r12d, edx               ; alphabet reel
    mov eax, 4096
    xor edx, edx
    div r12d                    ; eax base, edx reste
    xor ecx, ecx
.flat_loop:
    cmp ecx, r12d
    jae .build
    mov r8d, eax
    cmp ecx, edx
    jae .flat_store
    inc r8d
.flat_store:
    mov [rsp+rcx*2], r8w
    inc ecx
    jmp .flat_loop
.general:
    ; shift : unaire tronque
    xor r12d, r12d              ; log (nombre de 1)
.shift_loop:
    cmp r12d, 3
    jae .shift_read
    mov rcx, rbx
    mov edx, 1
    push r12
    call JxlEi_ReadBits
    pop r12
    test eax, eax
    jnz .out
    test edx, edx
    jz .shift_read
    inc r12d
    jmp .shift_loop
.shift_read:
    test r12d, r12d
    jz .shift0
    mov rcx, rbx
    mov edx, r12d
    push r12
    call JxlEi_ReadBits
    pop r12
    test eax, eax
    jnz .out
    mov ecx, r12d
    mov eax, 1
    shl eax, cl
    or eax, edx
    dec eax
    mov r13d, eax               ; shift
    jmp .shift_done
.shift0:
    xor r13d, r13d
.shift_done:
    cmp r13d, 13
    ja .invalid
    mov rcx, rbx
    call JxlEi_VarLen8
    test eax, eax
    jnz .out
    lea r12d, [rdx+3]           ; alphabet
    cmp r12d, [rsi+JXLE_CL_ALPHABET]
    ja .invalid
    ; log-counts avec RLE (13 = repete precedent, Bits(2)+3)
    xor edi, edi                ; i (log_alpha retrouve via cluster)
    xor r14d, r14d              ; precedent log-count
.lc_loop:
    cmp edi, r12d
    jae .lc_done
    mov rcx, rbx
    push rdi
    push r14
    call JxlEi_LogCount
    pop r14
    pop rdi
    test eax, eax
    jnz .lc_err
    cmp edx, 13
    je .lc_rle
    mov [rsp+512+rdi], dl
    mov r14d, edx
    inc edi
    jmp .lc_loop
.lc_rle:
    test edi, edi
    jz .lc_invalid              ; repetition sans precedent
    mov rcx, rbx
    push rdi
    push r14
    mov edx, 2
    call JxlEi_ReadBits
    pop r14
    pop rdi
    test eax, eax
    jnz .lc_err
    lea ecx, [rdx+3]            ; repetitions
    lea eax, [rdi+rcx]
    cmp eax, r12d
    ja .lc_invalid
.rle_fill:
    test ecx, ecx
    jz .lc_loop
    mov [rsp+512+rdi], r14b
    inc edi
    dec ecx
    jmp .rle_fill
.lc_done:
    ; omit_pos = premier maximum
    xor ecx, ecx
    xor r14d, r14d              ; omit
    xor r15d, r15d              ; max
.omit_loop:
    cmp ecx, r12d
    jae .omit_done
    movzx eax, byte [rsp+512+rcx]
    cmp eax, r15d
    jbe .omit_next
    mov r15d, eax
    mov r14d, ecx
.omit_next:
    inc ecx
    jmp .omit_loop
.omit_done:
    test r15d, r15d
    jz .invalid                 ; tous zero
    ; frequences
    xor r15d, r15d              ; somme
    xor edi, edi                ; i
.freq_loop:
    cmp edi, r12d
    jae .freq_done
    cmp edi, r14d
    je .freq_next
    movzx eax, byte [rsp+512+rdi] ; code = log_count
    test eax, eax
    jz .freq_next
    ; bitcount = pop_precision(code-1, shift)
    lea ecx, [rax-1]            ; lm1
    mov edx, 12
    sub edx, ecx
    shr edx, 1
    mov r8d, r13d
    sub r8d, edx                ; shift - ((12-lm1)>>1)
    cmp ecx, r8d
    cmovg ecx, r8d              ; min(lm1, ...)
    test ecx, ecx
    jns .bc_ok
    xor ecx, ecx
.bc_ok:                         ; ecx = bitcount
    push rdi
    push rax
    push rcx
    mov edx, ecx
    mov rcx, rbx
    call JxlEi_ReadBits         ; bits de precision
    pop rcx
    pop r8                      ; r8 = code
    pop rdi
    test eax, eax
    jnz .out
    ; freq = (1<<(code-1)) + (bits << (code-1-bitcount))
    lea eax, [r8-1]
    sub eax, ecx
    mov ecx, eax
    shl edx, cl
    lea ecx, [r8-1]
    mov eax, 1
    shl eax, cl
    add eax, edx
    mov [rsp+rdi*2], ax
    add r15d, eax
.freq_next:
    inc edi
    jmp .freq_loop
.freq_done:
    cmp r15d, 4096
    jae .invalid
    mov eax, 4096
    sub eax, r15d
    mov [rsp+r14*2], ax
    jmp .build
.lc_err:
    jmp .out
.lc_invalid:
    jmp .invalid
.build:
    ; symbole degenere ?
    xor ecx, ecx
    xor edx, edx                ; compte non-zero
    xor r8d, r8d                ; dernier symbole non-zero
.degen_loop:
    cmp ecx, [rsi+JXLE_CL_ALPHABET]
    jae .degen_done
    cmp word [rsp+rcx*2], 0
    je .degen_next
    inc edx
    mov r8d, ecx
.degen_next:
    inc ecx
    jmp .degen_loop
.degen_done:
    cmp edx, 1
    jne .alloc
    mov [rsi+JXLE_CL_DEGEN_SYM], r8d
.alloc:
    mov eax, [rsi+JXLE_CL_ALPHABET]
    shl eax, 4                  ; size * 16
    mov rdx, rax
    mov r8, 16
    mov rcx, rbx
    call JxlEi_Alloc
    test eax, eax
    jnz .out
    mov [rsi+JXLE_CL_TABLE], rdx
    mov rcx, rsp                ; freq
    mov edx, [rsi+JXLE_CL_ALPHABET]
    mov eax, edx
    bsr r8d, eax                ; log_alpha
    mov r9, [rsi+JXLE_CL_TABLE]
    call JxlE_BuildAlias
    jmp .out
.invalid:
    mov eax, JXLE_INVALID
.out:
    add rsp, 1024
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret

; =====================================================================
; Huffman / prefix code
; =====================================================================

; JxlEi_HuffBuild : rcx=state, rdx=lengths u8[], r8d=alphabet, r9=cluster
; Valide Kraft, alloue symboles tries (longueur, symbole), remplit counts.
JxlEi_HuffBuild:
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    mov rbx, rcx
    mov rsi, rdx                ; lengths
    mov edi, r8d                ; alphabet
    mov r12, r9                 ; cluster
    mov [r12+JXLE_CL_ALPHABET], edi
    mov dword [r12+JXLE_CL_DEGEN_SYM], -1
    mov dword [r12+JXLE_CL_SINGLE], -1
    lea rcx, [r12+JXLE_CL_COUNTS]
    mov edx, 32
    call JxlEi_MemZero
    cmp edi, 1
    je .single_alpha
    xor ecx, ecx
    xor r13d, r13d              ; espace Kraft consomme (sur 32768)
    xor r14d, r14d              ; num_used
    xor edx, edx                ; max_len
.count_loop:
    cmp ecx, edi
    jae .count_done
    movzx eax, byte [rsi+rcx]
    cmp eax, 15
    ja .invalid
    test eax, eax
    jz .count_next
    inc r14d
    cmp eax, edx
    cmova edx, eax
    lea r8, [r12+JXLE_CL_COUNTS]
    inc word [r8+rax*2]
    mov r9d, 32768
    mov r8d, ecx                ; sauver i (ecx sert au shift)
    mov ecx, eax
    shr r9d, cl
    mov ecx, r8d
    add r13d, r9d
.count_next:
    inc ecx
    jmp .count_loop
.count_done:
    mov [r12+JXLE_CL_NUM_USED], r14d
    mov [r12+JXLE_CL_MAX_LEN], edx
    test r14d, r14d
    jz .invalid
    cmp r14d, 1
    je .single
    cmp r13d, 32768
    jne .invalid                ; code incomplet ou sur-souscrit
    jmp .alloc
.single:
    ; un seul symbole : longueur 0 ou 1 acceptee
    xor ecx, ecx
.single_loop:
    cmp ecx, edi
    jae .alloc
    cmp byte [rsi+rcx], 0
    jne .single_found
    inc ecx
    jmp .single_loop
.single_found:
    mov [r12+JXLE_CL_SINGLE], ecx
    cmp byte [rsi+rcx], 1
    ja .invalid
    jmp .alloc
.alloc:
    cmp edi, 1
    je .single_alpha
    mov eax, r14d
    shl eax, 1
    mov rdx, rax
    mov r8, 2
    mov rcx, rbx
    call JxlEi_Alloc
    test eax, eax
    jnz .out
    mov [r12+JXLE_CL_TABLE], rdx
    ; remplir tries par longueur croissante puis symbole
    xor r13d, r13d              ; position sortie
    mov r14d, 1                 ; longueur
.len_loop:
    cmp r14d, 15
    ja .done
    xor ecx, ecx
.sym_loop:
    cmp ecx, edi
    jae .len_next
    movzx eax, byte [rsi+rcx]
    cmp eax, r14d
    jne .sym_next
    mov rax, [r12+JXLE_CL_TABLE]
    mov [rax+r13*2], cx
    inc r13d
.sym_next:
    inc ecx
    jmp .sym_loop
.len_next:
    inc r14d
    jmp .len_loop
.done:
    xor eax, eax
    jmp .out
.single_alpha:
    mov dword [r12+JXLE_CL_SINGLE], 0
    mov qword [r12+JXLE_CL_TABLE], 0
    xor eax, eax
    jmp .out
.invalid:
    mov eax, JXLE_INVALID
.out:
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret

; JxlEi_HuffDecodeSym : rcx=state, rdx=counts u16[16], r8=symbols u16[],
;                       r9d=max_len -> eax code, edx symbole
; Decodage canonique bit a bit (bits du code MSB d'abord).
JxlEi_HuffDecodeSym:
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    mov rbx, rcx
    mov rsi, rdx
    mov rdi, r8
    mov r12d, r9d               ; max_len
    xor r13d, r13d              ; code
    xor r14d, r14d              ; first
    xor r8d, r8d                ; index
    mov r9d, 1                  ; len
.loop:
    cmp r9d, r12d
    ja .invalid
    mov rcx, rbx
    mov edx, 1
    push r8
    push r9
    call JxlEi_ReadBits
    pop r9
    pop r8
    test eax, eax
    jnz .out
    shl r13d, 1
    or r13d, edx
    movzx ecx, word [rsi+r9*2]  ; count[len]
    mov eax, r13d
    sub eax, r14d
    cmp eax, ecx
    jb .found
    add r8d, ecx
    lea r14d, [r14+rcx]
    shl r14d, 1
    inc r9d
    jmp .loop
.found:
    add eax, r8d
    movzx edx, word [rdi+rax*2]
    xor eax, eax
    jmp .out
.invalid:
    mov eax, JXLE_INVALID
.out:
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret

; JxlEi_PrefixDistribution : rcx=state, rdx=cluster
; Alphabet = VarLenUint16+1, puis code simple ou complexe.
JxlEi_PrefixDistribution:
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    mov rbx, rcx
    mov rsi, rdx                ; cluster
    call JxlEi_VarLen16
    test eax, eax
    jnz .out
    inc edx
    cmp edx, 32768
    ja .invalid
    mov r12d, edx               ; alphabet
    ; longueurs temporaires dans work
    mov rdx, r12
    mov r8, 1
    mov rcx, rbx
    call JxlEi_Alloc
    test eax, eax
    jnz .out
    mov r13, rdx                ; lengths
    cmp r12d, 1
    je .build                   ; symbole unique, aucun bit
    mov rcx, rbx
    mov edx, 2
    call JxlEi_ReadBits         ; kind / hskip
    test eax, eax
    jnz .out
    cmp edx, 1
    je .simple
    mov r14d, edx               ; hskip 0,2,3
    jmp .complex
.simple:
    mov rcx, rbx
    mov edx, 2
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    lea r14d, [rdx+1]           ; num_symbols 1..4
    ; largeur = bit_length(alphabet-1)
    lea ecx, [r12-1]
    call JxlEi_BitLen
    mov r15d, eax
    sub rsp, 32                 ; symboles lus
    xor edi, edi
.simple_read:
    cmp edi, r14d
    jae .simple_lengths
    mov rcx, rbx
    mov edx, r15d
    push rdi
    call JxlEi_ReadBits
    pop rdi
    test eax, eax
    jnz .simple_err
    cmp edx, r12d
    jae .simple_invalid
    ; distinct ?
    xor ecx, ecx
.distinct:
    cmp ecx, edi
    jae .distinct_ok
    cmp [rsp+rcx*4], edx
    je .simple_invalid
    inc ecx
    jmp .distinct
.distinct_ok:
    mov [rsp+rdi*4], edx
    inc edi
    jmp .simple_read
.simple_lengths:
    cmp r14d, 1
    je .sl1
    cmp r14d, 2
    je .sl2
    cmp r14d, 3
    je .sl3
    ; 4 symboles : bit supplementaire
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits
    test eax, eax
    jnz .simple_err
    test edx, edx
    jnz .sl4b
    mov ecx, 4
.sl4a:
    dec ecx
    mov eax, [rsp+rcx*4]
    mov byte [r13+rax], 2
    test ecx, ecx
    jnz .sl4a
    jmp .simple_done
.sl4b:
    mov eax, [rsp]
    mov byte [r13+rax], 1
    mov eax, [rsp+4]
    mov byte [r13+rax], 2
    mov eax, [rsp+8]
    mov byte [r13+rax], 3
    mov eax, [rsp+12]
    mov byte [r13+rax], 3
    jmp .simple_done
.sl1:
    mov eax, [rsp]
    mov byte [r13+rax], 0
    ; marquer utilise via single dans HuffBuild : longueur 0 partout
    ; serait invalide ; on pose longueur 1 puis HuffBuild accepte
    ; le cas single, mais le decodage ne lit aucun bit (single).
    mov byte [r13+rax], 1
    jmp .simple_done
.sl2:
    mov eax, [rsp]
    mov byte [r13+rax], 1
    mov eax, [rsp+4]
    mov byte [r13+rax], 1
    jmp .simple_done
.sl3:
    mov eax, [rsp]
    mov byte [r13+rax], 1
    mov eax, [rsp+4]
    mov byte [r13+rax], 2
    mov eax, [rsp+8]
    mov byte [r13+rax], 2
.simple_done:
    add rsp, 32
    jmp .build
.simple_invalid:
    add rsp, 32
    jmp .invalid
.simple_err:
    add rsp, 32
    jmp .out
.complex:
    ; longueurs du code des longueurs (18 symboles), sur pile
    sub rsp, 256                ; cl_lengths u8[18] @0, cl_counts u16[16] @32,
                                ; cl_symbols u16[18] @64
    mov rcx, rsp
    mov edx, 256
    call JxlEi_MemZero
    mov r15d, 32                ; espace
    xor edi, edi                ; codes non-zero
    mov r8d, r14d               ; index dans l'ordre (hskip)
.cl_read:
    cmp r8d, 18
    jae .cl_done
    test r15d, r15d
    jz .cl_done
    mov rcx, rbx
    mov edx, 4
    push r8
    push rdi
    call JxlEi_PeekBits
    pop rdi
    pop r8
    test eax, eax
    jnz .complex_err
    lea rax, [rel JxlEClCodeLens]
    movzx r9d, byte [rax+rdx]   ; bits a consommer
    lea rax, [rel JxlEClCodeVals]
    movzx r10d, byte [rax+rdx]  ; valeur longueur
    mov rcx, rbx
    mov edx, r9d
    push r8
    push rdi
    push r10
    call JxlEi_ReadBits
    pop r10
    pop rdi
    pop r8
    test eax, eax
    jnz .complex_err
    lea rax, [rel JxlEHuffOrder]
    movzx eax, byte [rax+r8]
    mov [rsp+rax], r10b
    test r10d, r10d
    jz .cl_next
    inc edi
    mov ecx, r10d
    mov eax, 32
    shr eax, cl
    sub r15d, eax
    js .complex_invalid
.cl_next:
    inc r8d
    jmp .cl_read
.cl_done:
    test r15d, r15d
    jnz .complex_invalid
    cmp edi, 1
    jb .complex_invalid
    ; counts + symboles tries du code des longueurs
    xor ecx, ecx
.cl_count:
    cmp ecx, 18
    jae .cl_sort_init
    movzx eax, byte [rsp+rcx]
    test eax, eax
    jz .cl_count_next
    inc word [rsp+32+rax*2]
.cl_count_next:
    inc ecx
    jmp .cl_count
.cl_sort_init:
    xor r8d, r8d                ; position
    mov r9d, 1                  ; longueur
.cl_sort_len:
    cmp r9d, 5
    ja .cl_sorted
    xor ecx, ecx
.cl_sort_sym:
    cmp ecx, 18
    jae .cl_sort_next
    movzx eax, byte [rsp+rcx]
    cmp eax, r9d
    jne .cl_sort_sym_next
    mov [rsp+64+r8*2], cx
    inc r8d
.cl_sort_sym_next:
    inc ecx
    jmp .cl_sort_sym
.cl_sort_next:
    inc r9d
    jmp .cl_sort_len
.cl_sorted:
    ; decoder les longueurs de l'alphabet principal
    xor edi, edi                ; i
    mov r14d, 8                 ; prev_code_len
    mov r15d, 32768             ; espace
    xor r8d, r8d                ; repeat_count
    xor r9d, r9d                ; repeat_code_len
.len_loop:
    cmp edi, r12d
    jae .len_done
    test r15d, r15d
    jz .len_done                ; reste a zero
    mov [rsp+128], r8d
    mov [rsp+132], r9d
    lea rdx, [rsp+32]
    lea r8, [rsp+64]
    mov r9d, 5
    mov rcx, rbx
    push rdi
    push r14
    push r15
    call JxlEi_HuffDecodeSym
    pop r15
    pop r14
    pop rdi
    mov r8d, [rsp+128]
    mov r9d, [rsp+132]
    test eax, eax
    jnz .complex_err
    cmp edx, 16
    jb .direct_len
    ; repetition 16 (prev) ou 17 (zero), extra = edx-14 bits
    lea ecx, [rdx-14]
    push rcx
    push rdx
    mov edx, ecx
    mov rcx, rbx
    push rdi
    push r14
    push r15
    push r8
    push r9
    call JxlEi_ReadBits
    pop r9
    pop r8
    pop r15
    pop r14
    pop rdi
    pop rcx                     ; code 16/17 dans rcx
    pop r10                     ; extra_bits dans r10
    test eax, eax
    jnz .complex_err
    lea edx, [rdx+3]            ; repeat_delta de base
    ; longueur repetee
    xor eax, eax
    cmp ecx, 16
    jne .rep_len_ok
    mov eax, r14d
.rep_len_ok:
    cmp eax, r9d
    je .rep_same
    xor r8d, r8d                ; nouveau type de repetition
    mov r9d, eax
.rep_same:
    test r8d, r8d
    jz .rep_count_ok
    mov ecx, r10d
    lea eax, [r8-2]
    shl eax, cl
    add edx, eax
.rep_count_ok:
    add r8d, edx
    ; bornes : edi + edx <= alphabet
    lea eax, [rdi+rdx]
    cmp eax, r12d
    ja .complex_invalid
    test r9d, r9d
    jz .rep_fill
    mov ecx, 15
    sub ecx, r9d
    mov eax, edx
    shl eax, cl
    sub r15d, eax
    js .complex_invalid
.rep_fill:
    test edx, edx
    jz .len_loop
    mov [r13+rdi], r9b
    inc edi
    dec edx
    jmp .rep_fill
.direct_len:
    xor r8d, r8d
    xor r9d, r9d
    mov [r13+rdi], dl
    inc edi
    test edx, edx
    jz .len_loop
    mov r14d, edx
    mov ecx, edx
    mov eax, 32768
    shr eax, cl
    sub r15d, eax
    js .complex_invalid
    jmp .len_loop
.len_done:
    test r15d, r15d
    jnz .complex_invalid
    add rsp, 256
    jmp .build
.complex_invalid:
    add rsp, 256
    jmp .invalid
.complex_err:
    add rsp, 256
    jmp .out
.build:
    mov rdx, r13
    mov r8d, r12d
    mov r9, rsi
    mov rcx, rbx
    call JxlEi_HuffBuild
    jmp .out
.invalid:
    mov eax, JXLE_INVALID
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret

; =====================================================================
; Context map / clustering
; JxlEi_ContextMap : rcx=state, rdx=code, r8d=total_contexts
; Alloue la map dans work, remplit code.num_clusters, verifie que
; chaque cluster est utilise au moins une fois.
; =====================================================================
JxlEi_ContextMap:
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    mov rbx, rcx
    mov rsi, rdx                ; code
    mov edi, r8d                ; total_contexts
    cmp edi, 1
    je .single_ctx
    mov rdx, rdi
    mov r8, 1
    mov rcx, rbx
    call JxlEi_Alloc
    test eax, eax
    jnz .out
    mov [rsi+JXLE_CD_CTX_MAP], rdx
    mov r12, rdx                ; map
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; is_simple
    test eax, eax
    jnz .out
    test edx, edx
    jnz .simple
    jmp .entropy_coded
.single_ctx:
    mov rdx, 1
    mov r8, 1
    mov rcx, rbx
    call JxlEi_Alloc
    test eax, eax
    jnz .out
    mov [rsi+JXLE_CD_CTX_MAP], rdx
    mov byte [rdx], 0
    mov dword [rsi+JXLE_CD_NUM_CLUST], 1
    xor eax, eax
    jmp .out
.simple:
    mov rcx, rbx
    mov edx, 2
    call JxlEi_ReadBits         ; bits_per_entry
    test eax, eax
    jnz .out
    test edx, edx
    jz .verify                  ; map deja a zero
    mov r13d, edx
    xor edi, edi
.simple_loop:
    cmp edi, [rsi+JXLE_CD_TOTAL_CTX]
    jae .verify
    mov rcx, rbx
    mov edx, r13d
    push rdi
    call JxlEi_ReadBits
    pop rdi
    test eax, eax
    jnz .out
    mov [r12+rdi], dl
    inc edi
    jmp .simple_loop
.entropy_coded:
    cmp dword [rbx+JXLE_ST_DEPTH], 4
    jae .range
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; use_mtf
    test eax, eax
    jnz .out
    push rdx                    ; use_mtf
    ; checkpoint work pour liberer le code imbrique ensuite
    push qword [rbx+JXLE_ST_WORK_USED]
    ; sauver fenetre/copie courantes
    push qword [rbx+JXLE_ST_WINDOW]
    push qword [rbx+JXLE_ST_WIN_CAP]
    push qword [rbx+JXLE_ST_WIN_POS]
    push qword [rbx+JXLE_ST_COPY_LEN]
    push qword [rbx+JXLE_ST_COPY_DIST]
    ; code imbrique dans work
    mov rdx, JXLE_CODE_SIZE
    mov r8, 8
    mov rcx, rbx
    call JxlEi_Alloc
    test eax, eax
    jnz .ec_fail
    mov r13, rdx                ; code imbrique
    ; fenetre temporaire pour le LZ77 imbrique
    mov eax, [rsi+JXLE_CD_TOTAL_CTX]
    lea rdx, [rax*4+64]
    mov r8, 4
    mov rcx, rbx
    call JxlEi_Alloc
    test eax, eax
    jnz .ec_fail
    mov [rbx+JXLE_ST_WINDOW], rdx
    mov eax, [rsi+JXLE_CD_TOTAL_CTX]
    add eax, 16
    mov [rbx+JXLE_ST_WIN_CAP], rax
    ; lire l'entropy header imbrique (1 contexte utilisateur)
    inc dword [rbx+JXLE_ST_DEPTH]
    mov rdx, r13
    mov r8d, 1
    ; LZ77 imbrique interdit si total_contexts <= 2
    xor r9d, r9d
    cmp dword [rsi+JXLE_CD_TOTAL_CTX], 2
    jbe .ec_allow_set
    mov r9d, 1
.ec_allow_set:
    mov rcx, rbx
    call JxlEi_ReadEntropyHeader
    dec dword [rbx+JXLE_ST_DEPTH]
    test eax, eax
    jnz .ec_fail
    mov rdx, r13
    mov rcx, rbx
    call JxlE_EntropyInitDecoder
    test eax, eax
    jnz .ec_fail
    xor edi, edi
.ec_loop:
    cmp edi, [rsi+JXLE_CD_TOTAL_CTX]
    jae .ec_finish
    sub rsp, 16
    mov rdx, r13
    xor r8d, r8d
    lea r9, [rsp]
    mov rcx, rbx
    push rdi
    call JxlE_DecodeValue
    pop rdi
    mov edx, [rsp]
    add rsp, 16
    test eax, eax
    jnz .ec_fail
    cmp edx, 256
    jae .ec_range
    mov [r12+rdi], dl
    inc edi
    jmp .ec_loop
.ec_finish:
    mov rdx, r13
    xor r8d, r8d
    mov rcx, rbx
    call JxlE_EntropyFinish
    test eax, eax
    jnz .ec_fail
    ; restaurer fenetre/copie, liberer work imbrique
    pop qword [rbx+JXLE_ST_COPY_DIST]
    pop qword [rbx+JXLE_ST_COPY_LEN]
    pop qword [rbx+JXLE_ST_WIN_POS]
    pop qword [rbx+JXLE_ST_WIN_CAP]
    pop qword [rbx+JXLE_ST_WINDOW]
    pop qword [rbx+JXLE_ST_WORK_USED]
    pop rdx                     ; use_mtf
    test edx, edx
    jz .verify
    ; inverse MTF
    sub rsp, 256
    xor ecx, ecx
.mtf_init:
    cmp ecx, 256
    jae .mtf_main_init
    mov [rsp+rcx], cl
    inc ecx
    jmp .mtf_init
.mtf_main_init:
    xor edi, edi
.mtf_loop:
    cmp edi, [rsi+JXLE_CD_TOTAL_CTX]
    jae .mtf_done
    movzx eax, byte [r12+rdi]   ; index
    movzx edx, byte [rsp+rax]   ; valeur
    mov [r12+rdi], dl
    test eax, eax
    jz .mtf_next
    mov ecx, eax
.mtf_shift:
    movzx edx, byte [rsp+rcx-1]
    mov [rsp+rcx], dl
    dec ecx
    jnz .mtf_shift
    mov eax, [r12+rdi]
    mov [rsp], al
.mtf_next:
    inc edi
    jmp .mtf_loop
.mtf_done:
    add rsp, 256
    jmp .verify
.ec_range:
    mov eax, JXLE_RANGE
    jmp .ec_fail_code
.ec_fail:
    ; eax = code
.ec_fail_code:
    pop qword [rbx+JXLE_ST_COPY_DIST]
    pop qword [rbx+JXLE_ST_COPY_LEN]
    pop qword [rbx+JXLE_ST_WIN_POS]
    pop qword [rbx+JXLE_ST_WIN_CAP]
    pop qword [rbx+JXLE_ST_WINDOW]
    pop qword [rbx+JXLE_ST_WORK_USED]
    pop rcx                     ; use_mtf jete
    jmp .out
.verify:
    ; num_clusters = max+1, chaque cluster utilise
    xor ecx, ecx
    xor edx, edx                ; max
.max_loop:
    cmp ecx, [rsi+JXLE_CD_TOTAL_CTX]
    jae .max_done
    movzx eax, byte [r12+rcx]
    cmp eax, edx
    cmova edx, eax
    inc ecx
    jmp .max_loop
.max_done:
    lea eax, [rdx+1]
    mov [rsi+JXLE_CD_NUM_CLUST], eax
    cmp eax, 256
    ja .range
    sub rsp, 256
    mov rcx, rsp
    mov edx, 256
    push rax
    call JxlEi_MemZero
    pop rax
    xor ecx, ecx
.used_loop:
    cmp ecx, [rsi+JXLE_CD_TOTAL_CTX]
    jae .used_check
    movzx edx, byte [r12+rcx]
    mov byte [rsp+rdx], 1
    inc ecx
    jmp .used_loop
.used_check:
    xor ecx, ecx
.used_check_loop:
    cmp ecx, eax
    jae .used_ok
    cmp byte [rsp+rcx], 0
    je .used_invalid
    inc ecx
    jmp .used_check_loop
.used_ok:
    add rsp, 256
    xor eax, eax
    jmp .out
.used_invalid:
    add rsp, 256
    mov eax, JXLE_INVALID
    jmp .out
.range:
    mov eax, JXLE_RANGE
.out:
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret

; =====================================================================
; JxlEi_ReadEntropyHeader : rcx=state, rdx=code, r8d=num_contexts,
;                           r9d=allow_lz77
; =====================================================================
JxlEi_ReadEntropyHeader:
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    mov rbx, rcx
    mov rsi, rdx                ; code
    mov edi, r8d                ; num_contexts
    mov r12d, r9d               ; allow_lz77
    cmp edi, 1
    jb .range
    cmp edi, 8192
    ja .range
    mov rcx, rsi
    mov edx, JXLE_CODE_SIZE
    call JxlEi_MemZero
    mov [rsi+JXLE_CD_NUM_CTX], edi
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; use_lz77
    test eax, eax
    jnz .out
    mov [rsi+JXLE_CD_LZ77], edx
    test edx, edx
    jz .no_lz77
    test r12d, r12d
    jz .invalid
    lea rdx, [rel JxlEDistMinSymbol]
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    mov [rsi+JXLE_CD_MIN_SYMBOL], edx
    lea rdx, [rel JxlEDistMinLength]
    mov rcx, rbx
    call JxlEi_U32Dist
    test eax, eax
    jnz .out
    mov [rsi+JXLE_CD_MIN_LENGTH], edx
    lea r8, [rsi+JXLE_CD_LEN_CFG]
    mov edx, 8
    mov rcx, rbx
    call JxlEi_ReadHybridConfig
    test eax, eax
    jnz .out
.no_lz77:
    mov eax, edi
    add eax, [rsi+JXLE_CD_LZ77]
    mov [rsi+JXLE_CD_TOTAL_CTX], eax
    mov rdx, rsi
    mov r8d, eax
    mov rcx, rbx
    call JxlEi_ContextMap
    test eax, eax
    jnz .out
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; use_prefix_code
    test eax, eax
    jnz .out
    mov [rsi+JXLE_CD_USE_PREFIX], edx
    test edx, edx
    jnz .prefix_alpha
    mov rcx, rbx
    mov edx, 2
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    lea eax, [rdx+5]
    mov [rsi+JXLE_CD_LOG_ALPHA], eax
    jmp .clusters
.prefix_alpha:
    mov dword [rsi+JXLE_CD_LOG_ALPHA], 15
.clusters:
    mov eax, [rsi+JXLE_CD_NUM_CLUST]
    shl eax, 6                  ; *64
    mov rdx, rax
    mov r8, 8
    mov rcx, rbx
    call JxlEi_Alloc
    test eax, eax
    jnz .out
    mov [rsi+JXLE_CD_CLUSTERS], rdx
    mov r13, rdx
    xor edi, edi                ; cluster index
.cluster_loop:
    cmp edi, [rsi+JXLE_CD_NUM_CLUST]
    jae .degenerate_check
    mov eax, edi
    shl eax, 6
    lea r12, [r13+rax]          ; cluster
    lea r8, [r12+JXLE_CL_CFG]
    mov edx, [rsi+JXLE_CD_LOG_ALPHA]
    mov rcx, rbx
    push rdi
    call JxlEi_ReadHybridConfig
    pop rdi
    test eax, eax
    jnz .out
    cmp dword [rsi+JXLE_CD_USE_PREFIX], 0
    jne .prefix_dist
    mov rdx, r12
    mov r8d, [rsi+JXLE_CD_LOG_ALPHA]
    mov rcx, rbx
    push rdi
    call JxlEi_AnsDistribution
    pop rdi
    test eax, eax
    jnz .out
    jmp .cluster_next
.prefix_dist:
    mov rdx, r12
    mov rcx, rbx
    push rdi
    call JxlEi_PrefixDistribution
    pop rdi
    test eax, eax
    jnz .out
.cluster_next:
    inc edi
    jmp .cluster_loop
.degenerate_check:
    cmp dword [rsi+JXLE_CD_USE_PREFIX], 0
    jne .done
    xor edi, edi
.degen_loop:
    cmp edi, [rsi+JXLE_CD_NUM_CLUST]
    jae .all_degen
    mov eax, edi
    shl eax, 6
    cmp dword [r13+rax+JXLE_CL_DEGEN_SYM], 0
    jl .done
    inc edi
    jmp .degen_loop
.all_degen:
    mov dword [rsi+JXLE_CD_DEGENERATE], 1
.done:
    xor eax, eax
    jmp .out
.invalid:
    mov eax, JXLE_INVALID
    jmp .out
.range:
    mov eax, JXLE_RANGE
.out:
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret

JxlE_ReadEntropyHeader:
    test rcx, rcx
    jz .state
    test rdx, rdx
    jz .state
    push rbx
    mov rbx, rcx
    mov r9d, 1
    call JxlEi_ReadEntropyHeader
    mov [rbx+JXLE_ST_ERR], eax
    pop rbx
    ret
.state:
    mov eax, JXLE_STATE
    ret

; =====================================================================
; JxlE_EntropyInitDecoder(state, code)
; =====================================================================
JxlE_EntropyInitDecoder:
    test rcx, rcx
    jz .state
    test rdx, rdx
    jz .state
    push rbx
    push rsi
    mov rbx, rcx
    mov rsi, rdx
    mov qword [rbx+JXLE_ST_WIN_POS], 0
    mov qword [rbx+JXLE_ST_COPY_LEN], 0
    mov qword [rbx+JXLE_ST_COPY_DIST], 0
    cmp dword [rsi+JXLE_CD_LZ77], 0
    je .no_window_check
    cmp qword [rbx+JXLE_ST_WINDOW], 0
    je .state2
    cmp qword [rbx+JXLE_ST_WIN_CAP], 0
    je .state2
.no_window_check:
    cmp dword [rsi+JXLE_CD_USE_PREFIX], 0
    jne .degenerate
    cmp dword [rsi+JXLE_CD_DEGENERATE], 0
    jne .degenerate
    mov rcx, rbx
    mov edx, 32
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    mov [rsi+JXLE_CD_ANS_STATE], edx
    cmp edx, 0x10000
    jb .invalid
    jmp .init_done
.degenerate:
    mov dword [rsi+JXLE_CD_ANS_STATE], 0x130000
.init_done:
    mov dword [rsi+JXLE_CD_INIT], 1
    xor eax, eax
    jmp .out
.invalid:
    mov eax, JXLE_INVALID
    jmp .out
.state2:
    mov eax, JXLE_STATE
.out:
    mov [rbx+JXLE_ST_ERR], eax
    pop rsi
    pop rbx
    ret
.state:
    mov eax, JXLE_STATE
    ret

; JxlEi_DecodeToken : rcx=state, rdx=code, r8d=cluster -> eax, edx token
JxlEi_DecodeToken:
    push rbx
    push rsi
    push rdi
    mov rbx, rcx
    mov rsi, rdx
    mov eax, r8d
    shl eax, 6
    mov rdi, [rsi+JXLE_CD_CLUSTERS]
    add rdi, rax                ; cluster
    cmp dword [rsi+JXLE_CD_USE_PREFIX], 0
    jne .prefix
    cmp dword [rdi+JXLE_CL_DEGEN_SYM], 0
    jl .ans
    mov edx, [rdi+JXLE_CL_DEGEN_SYM]
    xor eax, eax
    jmp .out
.ans:
    mov eax, [rsi+JXLE_CD_ANS_STATE]
    mov edx, eax
    and edx, 4095               ; slot
    mov ecx, 12
    sub ecx, [rsi+JXLE_CD_LOG_ALPHA]
    mov r8d, edx
    shr r8d, cl                 ; bucket
    mov r9, [rdi+JXLE_CL_TABLE]
    shl r8, 4
    add r9, r8                  ; entry
    ; pos dans le bucket
    mov ecx, 12
    sub ecx, [rsi+JXLE_CD_LOG_ALPHA]
    mov r10d, 1
    shl r10d, cl
    dec r10d
    and r10d, edx               ; pos
    movzx eax, word [r9]        ; cutoff
    cmp r10d, eax
    jb .primary
    ; alias
    movzx r11d, word [r9+2]     ; symbol
    movzx ecx, word [r9+10]     ; freq_alias
    movsx eax, word [r9+4]      ; offset
    add eax, edx                ; offset dans le symbole
    jmp .update
.primary:
    mov r8d, edx
    mov ecx, 12
    sub ecx, [rsi+JXLE_CD_LOG_ALPHA]
    shr r8d, cl
    mov r11d, r8d               ; symbol = bucket
    movzx ecx, word [r9+8]      ; freq_primary
    mov eax, r10d               ; offset = pos
.update:
    ; state = freq * (state>>12) + offset
    mov edx, [rsi+JXLE_CD_ANS_STATE]
    shr edx, 12
    imul edx, ecx
    add edx, eax
    mov [rsi+JXLE_CD_ANS_STATE], edx
    push r11
.renorm:
    cmp dword [rsi+JXLE_CD_ANS_STATE], 0x10000
    jae .renorm_done
    mov rcx, rbx
    mov edx, 16
    call JxlEi_ReadBits
    test eax, eax
    jnz .renorm_err
    mov eax, [rsi+JXLE_CD_ANS_STATE]
    shl eax, 16
    or eax, edx
    mov [rsi+JXLE_CD_ANS_STATE], eax
    jmp .renorm
.renorm_done:
    pop rdx                     ; token
    xor eax, eax
    jmp .out
.renorm_err:
    pop rcx
    jmp .out
.prefix:
    cmp dword [rdi+JXLE_CL_SINGLE], 0
    jl .prefix_decode
    mov edx, [rdi+JXLE_CL_SINGLE]
    xor eax, eax
    jmp .out
.prefix_decode:
    lea rdx, [rdi+JXLE_CL_COUNTS]
    mov r8, [rdi+JXLE_CL_TABLE]
    mov r9d, [rdi+JXLE_CL_MAX_LEN]
    mov rcx, rbx
    call JxlEi_HuffDecodeSym
.out:
    pop rdi
    pop rsi
    pop rbx
    ret

; JxlEi_WindowAppend : rcx=state, edx=value, r8d=lz77 -> eax code
JxlEi_WindowAppend:
    cmp qword [rcx+JXLE_ST_WINDOW], 0
    je .maybe
    cmp qword [rcx+JXLE_ST_WIN_CAP], 0
    je .maybe
    mov r9d, edx
    mov rax, [rcx+JXLE_ST_WIN_POS]
    xor edx, edx
    div qword [rcx+JXLE_ST_WIN_CAP]
    mov rax, [rcx+JXLE_ST_WINDOW]
    mov [rax+rdx*4], r9d
    inc qword [rcx+JXLE_ST_WIN_POS]
    xor eax, eax
    ret
.maybe:
    test r8d, r8d
    jnz .state
    inc qword [rcx+JXLE_ST_WIN_POS]
    xor eax, eax
    ret
.state:
    mov eax, JXLE_STATE
    ret


; =====================================================================
; JxlE_DecodeValue(state, code, context, out_u32)
; rbx=state, rsi=code, edi=context, r12=out, r13d=token/valeur,
; r14d=cluster, r15d=longueur copie
; =====================================================================
JxlE_DecodeValue:
    test rcx, rcx
    jz .state
    test rdx, rdx
    jz .state
    test r9, r9
    jz .state
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    mov rbx, rcx
    mov rsi, rdx
    mov edi, r8d
    mov r12, r9
    cmp dword [rsi+JXLE_CD_INIT], 0
    je .state2
    cmp edi, [rsi+JXLE_CD_NUM_CTX]
    jae .range
    cmp qword [rbx+JXLE_ST_COPY_LEN], 0
    jne .copy_value
    mov rax, [rsi+JXLE_CD_CTX_MAP]
    movzx r14d, byte [rax+rdi]  ; cluster
    mov r8d, r14d
    mov rdx, rsi
    mov rcx, rbx
    call JxlEi_DecodeToken
    test eax, eax
    jnz .out
    mov r13d, edx               ; token
    cmp dword [rsi+JXLE_CD_LZ77], 0
    je .plain
    cmp r13d, [rsi+JXLE_CD_MIN_SYMBOL]
    jae .lz77_copy
.plain:
    mov eax, r14d
    shl eax, 6
    mov rdx, [rsi+JXLE_CD_CLUSTERS]
    lea rdx, [rdx+rax+JXLE_CL_CFG]
    mov r8d, r13d
    mov rcx, rbx
    call JxlEi_Hybrid
    test eax, eax
    jnz .out
    mov r13d, edx               ; valeur
    mov r8d, [rsi+JXLE_CD_LZ77]
    mov rcx, rbx
    call JxlEi_WindowAppend     ; edx = valeur
    test eax, eax
    jnz .out
    mov [r12], r13d
    xor eax, eax
    jmp .out
.lz77_copy:
    ; longueur = min_length + Hybrid(length_config, token-min_symbol)
    mov r8d, r13d
    sub r8d, [rsi+JXLE_CD_MIN_SYMBOL]
    lea rdx, [rsi+JXLE_CD_LEN_CFG]
    mov rcx, rbx
    call JxlEi_Hybrid
    test eax, eax
    jnz .out
    add edx, [rsi+JXLE_CD_MIN_LENGTH]
    cmp edx, 0x1000000
    ja .range
    test edx, edx
    jz .invalid
    mov r15d, edx               ; longueur
    ; token distance dans le dernier contexte
    mov eax, [rsi+JXLE_CD_TOTAL_CTX]
    dec eax
    mov rcx, [rsi+JXLE_CD_CTX_MAP]
    movzx r14d, byte [rcx+rax]  ; cluster distance
    mov r8d, r14d
    mov rdx, rsi
    mov rcx, rbx
    call JxlEi_DecodeToken
    test eax, eax
    jnz .out
    mov r13d, edx               ; token distance
    mov eax, r14d
    shl eax, 6
    mov rdx, [rsi+JXLE_CD_CLUSTERS]
    lea rdx, [rdx+rax+JXLE_CL_CFG]
    mov r8d, r13d
    mov rcx, rbx
    call JxlEi_Hybrid
    test eax, eax
    jnz .out
    ; edx = valeur distance codee
    cmp dword [rbx+JXLE_ST_DIST_MULT], 0
    je .plain_dist
    cmp edx, 120
    jae .special_rest
    lea rax, [rel JxlESpecialDist]
    movsx ecx, byte [rax+rdx*2]     ; dx
    movsx eax, byte [rax+rdx*2+1]   ; dy
    imul eax, [rbx+JXLE_ST_DIST_MULT]
    add eax, ecx
    cmp eax, 1
    jge .dist_ok
    mov eax, 1
    jmp .dist_ok
.special_rest:
    sub edx, 120
    lea eax, [rdx+1]
    jmp .dist_ok
.plain_dist:
    lea eax, [rdx+1]
.dist_ok:
    ; eax = distance
    test eax, eax
    jz .invalid
    mov rax, rax
    cmp rax, [rbx+JXLE_ST_WIN_POS]
    ja .invalid                 ; distance > valeurs produites
    cmp rax, [rbx+JXLE_ST_WIN_CAP]
    ja .invalid
    mov [rbx+JXLE_ST_COPY_DIST], rax
    mov eax, r15d
    mov [rbx+JXLE_ST_COPY_LEN], rax
    jmp .copy_value
.copy_value:
    ; valeur = window[(pos - dist) % cap]
    mov rax, [rbx+JXLE_ST_WIN_POS]
    sub rax, [rbx+JXLE_ST_COPY_DIST]
    xor edx, edx
    div qword [rbx+JXLE_ST_WIN_CAP]
    mov rax, [rbx+JXLE_ST_WINDOW]
    mov r13d, [rax+rdx*4]
    dec qword [rbx+JXLE_ST_COPY_LEN]
    mov edx, r13d
    mov r8d, 1
    mov rcx, rbx
    call JxlEi_WindowAppend
    test eax, eax
    jnz .out
    mov [r12], r13d
    xor eax, eax
    jmp .out
.state2:
    mov eax, JXLE_STATE
    jmp .out
.range:
    mov eax, JXLE_RANGE
    jmp .out
.invalid:
    mov eax, JXLE_INVALID
.out:
    mov [rbx+JXLE_ST_ERR], eax
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
.state:
    mov eax, JXLE_STATE
    ret

; JxlE_DecodeValues(state, code, contexts_u16_ou_0, count, out_u32)
; 5e argument Win64 sur pile : [rsp+40] a l'entree.
JxlE_DecodeValues:
    mov rax, [rsp+40]
    test rcx, rcx
    jz .state
    test rdx, rdx
    jz .state
    test rax, rax
    jz .state
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    mov rbx, rcx
    mov rsi, rdx
    mov rdi, r8                 ; contexts ou 0
    mov r12d, r9d               ; count
    mov r13, rax                ; out
    xor r14d, r14d              ; i
.loop:
    cmp r14d, r12d
    jae .done
    xor r8d, r8d
    test rdi, rdi
    jz .ctx_done
    movzx r8d, word [rdi+r14*2]
.ctx_done:
    lea r9, [r13+r14*4]
    mov rdx, rsi
    mov rcx, rbx
    push r14
    call JxlE_DecodeValue
    pop r14
    test eax, eax
    jnz .out
    inc r14d
    jmp .loop
.done:
    xor eax, eax
.out:
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
.state:
    mov eax, JXLE_STATE
    ret

; JxlE_EntropyFinish(state, code, out_state_ou_0)
JxlE_EntropyFinish:
    test rcx, rcx
    jz .state
    test rdx, rdx
    jz .state
    test r8, r8
    jz .no_out
    mov eax, [rdx+JXLE_CD_ANS_STATE]
    mov [r8], eax
.no_out:
    cmp dword [rdx+JXLE_CD_USE_PREFIX], 0
    jne .ok
    cmp dword [rdx+JXLE_CD_ANS_STATE], 0x130000
    jne .final
.ok:
    xor eax, eax
    ret
.final:
    mov eax, JXLE_FINAL
    ret
.state:
    mov eax, JXLE_STATE
    ret

; =====================================================================
; JxlE_ParseTOC(state, info, sizes_u32, max_entries, perm_u32_ou_0)
; sizes_out : tailles dans l'ordre stocke dans le fichier.
; perm_out (si non nul) : perm[i] = index logique de la i-eme section
; stockee (identite si non permute). Laisse bitpos au debut des
; sections (aligne octet). Valide somme <= octets restants.
; =====================================================================
JxlE_ParseTOC:
    test rcx, rcx
    jz .state
    test rdx, rdx
    jz .state
    test r8, r8
    jz .state
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp, 64                 ; vars + code imbrique pointeur etc.
    mov rbx, rcx
    mov rsi, rdx                ; info
    mov r12, r8                 ; sizes out
    mov r13d, r9d               ; max_entries
    ; perm out : 5e arg Win64 a [rsp_entree+40], rsp = rsp_entree-120
    mov r14, [rsp+64+56+40]
    ; group_dim
    cmp dword [rsi+JXLE_IN_ENCODING], 1
    je .modular_dim
    mov dword [rsi+JXLE_IN_GROUP_DIM], 256
    jmp .dims
.modular_dim:
    mov ecx, [rsi+JXLE_IN_GROUP_SHIFT]
    mov eax, 128
    shl eax, cl
    mov [rsi+JXLE_IN_GROUP_DIM], eax
.dims:
    ; coded dims = ceil(frame / upsampling)
    mov eax, [rsi+JXLE_IN_FRAME_W]
    mov ecx, [rsi+JXLE_IN_UPSAMPLING]
    test ecx, ecx
    jnz .up_ok
    mov ecx, 1
.up_ok:
    lea eax, [rax+rcx-1]
    xor edx, edx
    div ecx
    mov [rsp], eax              ; coded_w
    mov eax, [rsi+JXLE_IN_FRAME_H]
    lea eax, [rax+rcx-1]
    xor edx, edx
    div ecx
    mov [rsp+4], eax            ; coded_h
    ; groups
    mov eax, [rsp]
    mov ecx, [rsi+JXLE_IN_GROUP_DIM]
    lea eax, [rax+rcx-1]
    xor edx, edx
    div ecx
    mov [rsi+JXLE_IN_GROUPS_X], eax
    mov eax, [rsp+4]
    lea eax, [rax+rcx-1]
    xor edx, edx
    div ecx
    mov [rsi+JXLE_IN_GROUPS_Y], eax
    ; lf groups : group_dim*8
    mov ecx, [rsi+JXLE_IN_GROUP_DIM]
    shl ecx, 3
    mov eax, [rsp]
    lea eax, [rax+rcx-1]
    xor edx, edx
    div ecx
    mov [rsi+JXLE_IN_LF_GROUPS_X], eax
    mov eax, [rsp+4]
    lea eax, [rax+rcx-1]
    xor edx, edx
    div ecx
    mov [rsi+JXLE_IN_LF_GROUPS_Y], eax
    ; entries
    mov eax, [rsi+JXLE_IN_GROUPS_X]
    imul eax, [rsi+JXLE_IN_GROUPS_Y]
    mov [rsp+8], eax            ; num_groups
    cmp eax, 1
    jne .multi
    cmp dword [rsi+JXLE_IN_NUM_PASSES], 1
    jne .multi
    mov dword [rsi+JXLE_IN_TOC_ENTRIES], 1
    jmp .entries_done
.multi:
    mov eax, [rsi+JXLE_IN_LF_GROUPS_X]
    imul eax, [rsi+JXLE_IN_LF_GROUPS_Y]
    lea eax, [rax+2]
    mov ecx, [rsp+8]
    imul ecx, [rsi+JXLE_IN_NUM_PASSES]
    add eax, ecx
    mov [rsi+JXLE_IN_TOC_ENTRIES], eax
.entries_done:
    mov eax, [rsi+JXLE_IN_TOC_ENTRIES]
    cmp eax, r13d
    ja .range
    cmp eax, 65536
    ja .range
    test eax, eax
    jz .invalid
    ; perm out identite par defaut
    test r14, r14
    jz .read_permuted
    xor ecx, ecx
.ident:
    cmp ecx, [rsi+JXLE_IN_TOC_ENTRIES]
    jae .read_permuted
    mov [r14+rcx*4], ecx
    inc ecx
    jmp .ident
.read_permuted:
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; permuted
    test eax, eax
    jnz .out
    mov [rsi+JXLE_IN_TOC_PERMUTED], edx
    test edx, edx
    jz .align1
    ; permutation entropy-coded : Lehmer, contextes ceil_log2
    mov eax, [rsi+JXLE_IN_TOC_ENTRIES]
    dec eax
    mov ecx, eax
    call JxlEi_BitLen           ; ceil_log2(entries) pour entries>1
    lea r15d, [rax+1]           ; num_contexts
    ; lehmer buffer dans work
    mov eax, [rsi+JXLE_IN_TOC_ENTRIES]
    lea rdx, [rax*4]
    mov r8, 4
    mov rcx, rbx
    call JxlEi_Alloc
    test eax, eax
    jnz .out
    mov [rsp+16], rdx           ; lehmer
    ; code dans work
    mov rdx, JXLE_CODE_SIZE
    mov r8, 8
    mov rcx, rbx
    call JxlEi_Alloc
    test eax, eax
    jnz .out
    mov [rsp+24], rdx           ; code
    ; fenetre temporaire (LZ77 eventuel)
    mov eax, [rsi+JXLE_IN_TOC_ENTRIES]
    lea rdx, [rax*4+64]
    mov r8, 4
    mov rcx, rbx
    call JxlEi_Alloc
    test eax, eax
    jnz .out
    push qword [rbx+JXLE_ST_WINDOW]
    push qword [rbx+JXLE_ST_WIN_CAP]
    push qword [rbx+JXLE_ST_WIN_POS]
    push qword [rbx+JXLE_ST_COPY_LEN]
    push qword [rbx+JXLE_ST_COPY_DIST]
    mov [rbx+JXLE_ST_WINDOW], rdx
    mov eax, [rsi+JXLE_IN_TOC_ENTRIES]
    add eax, 16
    mov [rbx+JXLE_ST_WIN_CAP], rax
    mov rdx, [rsp+24+40]
    mov r8d, r15d
    mov rcx, rbx
    call JxlE_ReadEntropyHeader
    test eax, eax
    jnz .perm_fail
    mov rdx, [rsp+24+40]
    mov rcx, rbx
    call JxlE_EntropyInitDecoder
    test eax, eax
    jnz .perm_fail
    xor edi, edi                ; i
.perm_loop:
    mov eax, [rsi+JXLE_IN_TOC_ENTRIES]
    dec eax
    cmp edi, eax
    jae .perm_last
    ; contexte = ceil_log2(entries - i) = bitlen(entries-i-1)
    mov ecx, [rsi+JXLE_IN_TOC_ENTRIES]
    sub ecx, edi
    dec ecx
    call JxlEi_BitLen
    mov r8d, eax
    mov rax, [rsp+16+40]
    lea r9, [rax+rdi*4]
    mov rdx, [rsp+24+40]
    mov rcx, rbx
    push rdi
    call JxlE_DecodeValue
    pop rdi
    test eax, eax
    jnz .perm_fail
    inc edi
    jmp .perm_loop
.perm_last:
    mov rax, [rsp+16+40]
    mov ecx, [rsi+JXLE_IN_TOC_ENTRIES]
    dec ecx
    mov dword [rax+rcx*4], 0
    mov rdx, [rsp+24+40]
    xor r8d, r8d
    mov rcx, rbx
    call JxlE_EntropyFinish
    test eax, eax
    jnz .perm_fail
    pop qword [rbx+JXLE_ST_COPY_DIST]
    pop qword [rbx+JXLE_ST_COPY_LEN]
    pop qword [rbx+JXLE_ST_WIN_POS]
    pop qword [rbx+JXLE_ST_WIN_CAP]
    pop qword [rbx+JXLE_ST_WINDOW]
    ; appliquer
    test r14, r14
    jnz .perm_apply
    ; pas de perm_out : buffer temporaire work
    mov eax, [rsi+JXLE_IN_TOC_ENTRIES]
    lea rdx, [rax*4]
    mov r8, 4
    mov rcx, rbx
    call JxlEi_Alloc
    test eax, eax
    jnz .out
    mov r14, rdx
.perm_apply:
    mov rcx, [rsp+16]
    mov edx, [rsi+JXLE_IN_TOC_ENTRIES]
    mov r8, r14
    call JxlE_ApplyPermutation
    test eax, eax
    jnz .out
    jmp .align1
.perm_fail:
    pop qword [rbx+JXLE_ST_COPY_DIST]
    pop qword [rbx+JXLE_ST_COPY_LEN]
    pop qword [rbx+JXLE_ST_WIN_POS]
    pop qword [rbx+JXLE_ST_WIN_CAP]
    pop qword [rbx+JXLE_ST_WINDOW]
    jmp .out
.align1:
    mov rcx, rbx
    call JxlEi_Align
    test eax, eax
    jnz .out
    xor edi, edi
    xor r15, r15                ; total (64 bits)
.size_loop:
    cmp edi, [rsi+JXLE_IN_TOC_ENTRIES]
    jae .size_done
    lea rdx, [rel JxlEDistTocSize]
    mov rcx, rbx
    push rdi
    push r15
    call JxlEi_U32Dist
    pop r15
    pop rdi
    test eax, eax
    jnz .out
    mov [r12+rdi*4], edx
    mov edx, edx
    add r15, rdx
    inc edi
    jmp .size_loop
.size_done:
    mov rcx, rbx
    push r15
    call JxlEi_Align
    pop r15
    test eax, eax
    jnz .out
    mov rax, [rbx+JXLE_ST_BITPOS]
    shr rax, 3
    mov [rsi+JXLE_IN_TOC_START], rax
    mov [rsi+JXLE_IN_TOC_TOTAL], r15
    mov rax, [rbx+JXLE_ST_LEN]
    sub rax, [rsi+JXLE_IN_TOC_START]
    cmp r15, rax
    ja .eof
    xor eax, eax
    jmp .out
.eof:
    mov eax, JXLE_EOF
    jmp .out
.invalid:
    mov eax, JXLE_INVALID
    jmp .out
.range:
    mov eax, JXLE_RANGE
.out:
    mov [rbx+JXLE_ST_ERR], eax
    add rsp, 64
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
.state:
    mov eax, JXLE_STATE
    ret

%endif ; JXL_ENTROPY_INC
